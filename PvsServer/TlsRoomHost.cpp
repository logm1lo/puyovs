#include "TlsRoomHost.h"

#include "NetPolicy.h"

#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTimer>

#include <functional>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <unistd.h>
#endif

namespace pvs::room {

namespace {

// Hands accepted descriptors to the host instead of making QTcpSockets, so the host decides
// what to do with a connection before any TLS work is done for it.
class Listener final : public QTcpServer {
public:
	explicit Listener(std::function<void(qintptr)> onIncoming)
		: m_onIncoming(std::move(onIncoming))
	{
	}

protected:
	void incomingConnection(qintptr descriptor) override { m_onIncoming(descriptor); }

private:
	std::function<void(qintptr)> m_onIncoming;
};

void closeDescriptor(qintptr descriptor)
{
#ifdef _WIN32
	::closesocket(static_cast<SOCKET>(descriptor));
#else
	::close(static_cast<int>(descriptor));
#endif
}

bool useOpenSsl()
{
	const QString openssl = QStringLiteral("openssl");
	if (QSslSocket::activeBackend() == openssl)
		return true;
	return QSslSocket::availableBackends().contains(openssl) && QSslSocket::setActiveBackend(openssl);
}

}

TlsRoomHost::TlsRoomHost(TlsHostConfig config, QObject* parent)
	: QObject(parent)
	, m_config(std::move(config))
	, m_room(std::make_unique<RoomServer>(m_config.room, static_cast<RoomServer::Output&>(*this)))
{
	m_clock.start();
}

TlsRoomHost::~TlsRoomHost()
{
	stop();
}

bool TlsRoomHost::start(QString* error)
{
	auto fail = [&](const QString& message) {
		stop();
		if (error)
			*error = message;
		return false;
	};
	stop();

	if (!useOpenSsl())
		return fail(QStringLiteral("Qt's OpenSSL TLS backend is not available"));
	const QSslCertificate cert(m_config.identity.certificatePem, QSsl::Pem);
	const QSslKey key(m_config.identity.privateKeyPem, QSsl::Ec, QSsl::Pem, QSsl::PrivateKey);
	if (cert.isNull() || key.isNull())
		return fail(QStringLiteral("the room identity could not be read"));
	m_tls = QSslConfiguration::defaultConfiguration();
	m_tls.setLocalCertificate(cert);
	m_tls.setPrivateKey(key);
	m_tls.setProtocol(QSsl::TlsV1_3OrLater);
	m_tls.setPeerVerifyMode(QSslSocket::VerifyNone); // guests are checked by the room password
	m_tls.setCaCertificates({});

	if (m_config.addresses.isEmpty())
		return fail(QStringLiteral("no address to listen on"));
	for (const QHostAddress& address : std::as_const(m_config.addresses)) {
		if (!m_config.allowPublic && !isAllowedBindAddress(address)) {
			return fail(QStringLiteral("%1 is not a private, VPN or loopback address; a room only "
			                           "listens there with --allow-public")
			                .arg(address.toString()));
		}
	}

	quint16 port = m_config.port;
	for (const QHostAddress& address : std::as_const(m_config.addresses)) {
		auto listener = std::make_unique<Listener>([this](qintptr d) { incoming(d); });
		listener->setMaxPendingConnections(m_config.maxHandshakes);
		if (!listener->listen(address, port))
			return fail(QStringLiteral("cannot listen on %1 port %2: %3").arg(address.toString()).arg(port).arg(listener->errorString()));
		port = listener->serverPort();
		m_listeners.push_back(std::move(listener));
	}
	m_port = port;

	m_ticker = new QTimer(this);
	connect(m_ticker, &QTimer::timeout, this, &TlsRoomHost::tick);
	m_ticker->start(m_config.tickMs);
	return true;
}

void TlsRoomHost::stop()
{
	if (m_ticker) {
		m_ticker->stop();
		m_ticker->deleteLater();
		m_ticker = nullptr;
	}
	for (auto& listener : m_listeners)
		listener->close();
	m_listeners.clear();
	std::vector<ConnId> ids;
	for (const auto& entry : m_conns)
		ids.push_back(entry.first);
	for (ConnId id : ids) {
		Connection& c = m_conns.at(id);
		if (c.encrypted && !c.closing)
			m_room->closed(id);
		if (c.socket) {
			c.socket->disconnect(this);
			c.socket->abort();
			c.socket->deleteLater();
		}
	}
	m_conns.clear();
	m_port = 0;
}

void TlsRoomHost::incoming(qintptr descriptor)
{
	auto* socket = new QSslSocket(this);
	if (!socket->setSocketDescriptor(descriptor)) {
		closeDescriptor(descriptor);
		socket->deleteLater();
		return;
	}
	const QHostAddress peer = socket->peerAddress();
	const std::string key = addressKey(peer);

	int handshaking = 0;
	int fromAddress = 0;
	for (const auto& entry : m_conns) {
		if (entry.second.encrypted || entry.second.closing)
			continue;
		++handshaking;
		fromAddress += entry.second.addressKey == key ? 1 : 0;
	}
	if (key.empty() || handshaking >= m_config.maxHandshakes || fromAddress >= m_config.maxHandshakesPerAddress) {
		socket->abort();
		socket->deleteLater();
		if (m_config.verbose)
			log(QStringLiteral("refused a connection from %1: too many handshakes").arg(peer.toString()));
		return;
	}

	const ConnId id = m_nextConn++;
	Connection c;
	c.socket = socket;
	c.peer = peer;
	c.addressKey = key;
	c.groupKey = groupKey(peer);
	c.openedMs = m_clock.elapsed();
	m_conns.emplace(id, std::move(c));

	// Qt's own buffer stays within what one decoder may hold.
	socket->setReadBufferSize(static_cast<qint64>(kMaxBuffered));
	socket->setSslConfiguration(m_tls);
	connect(socket, &QSslSocket::encrypted, this, [this, id] { handshakeDone(id); });
	connect(socket, &QSslSocket::readyRead, this, [this, id] { readable(id); });
	// Queued: these can fire from inside a write made on RoomServer's behalf, and the room must
	// not be re-entered.
	connect(socket, &QSslSocket::disconnected, this, [this, id] { lost(id); }, Qt::QueuedConnection);
	connect(socket, &QSslSocket::errorOccurred, this, [this, id](QAbstractSocket::SocketError) { lost(id); }, Qt::QueuedConnection);
	socket->startServerEncryption();
}

void TlsRoomHost::handshakeDone(ConnId id)
{
	auto it = m_conns.find(id);
	if (it == m_conns.end() || it->second.closing || !it->second.socket)
		return;
	Connection& c = it->second;
	if (c.socket->sessionProtocol() != QSsl::TlsV1_3) {
		teardown(id);
		return;
	}
	c.encrypted = true;
	if (m_config.verbose)
		log(QStringLiteral("connection %1 from %2").arg(id).arg(c.peer.toString()));
	m_room->opened(id, c.addressKey, m_clock.elapsed(), c.groupKey);
	readable(id);
}

void TlsRoomHost::readable(ConnId id)
{
	auto it = m_conns.find(id);
	if (it == m_conns.end() || it->second.closing || !it->second.encrypted || !it->second.socket)
		return;
	std::vector<unsigned char> chunk(16 * 1024);
	std::vector<unsigned char> packet;
	while (true) {
		it = m_conns.find(id);
		if (it == m_conns.end() || it->second.closing || !it->second.socket)
			return;
		Connection& c = it->second;
		const qint64 n = c.socket->read(reinterpret_cast<char*>(chunk.data()), static_cast<qint64>(chunk.size()));
		if (n < 0) {
			lost(id);
			return;
		}
		if (n == 0)
			return;
		if (!c.decoder.append(chunk.data(), static_cast<std::size_t>(n))) {
			lost(id);
			return;
		}
		while (true) {
			auto again = m_conns.find(id);
			if (again == m_conns.end() || again->second.closing)
				return;
			if (!again->second.decoder.next(packet))
				break;
			m_room->received(id, packet.data(), packet.size(), m_clock.elapsed());
		}
	}
}

void TlsRoomHost::lost(ConnId id)
{
	auto it = m_conns.find(id);
	if (it == m_conns.end() || it->second.closing)
		return;
	const bool known = it->second.encrypted;
	it->second.closing = true;
	if (known)
		m_room->closed(id);
	teardown(id);
}

void TlsRoomHost::teardown(ConnId id)
{
	auto it = m_conns.find(id);
	if (it == m_conns.end())
		return;
	it->second.closing = true;
	if (QSslSocket* socket = it->second.socket) {
		socket->disconnect(this);
		socket->abort();
		socket->deleteLater();
	}
	it->second.socket = nullptr;
	QMetaObject::invokeMethod(this, [this, id] { m_conns.erase(id); }, Qt::QueuedConnection);
}

void TlsRoomHost::send(ConnId conn, const unsigned char* data, std::size_t size)
{
	auto it = m_conns.find(conn);
	if (it == m_conns.end() || it->second.closing || !it->second.encrypted || !it->second.socket)
		return;
	Connection& c = it->second;
	const std::vector<unsigned char> frame = encodeFrame(data, size);
	if (frame.empty())
		return;
	c.socket->write(reinterpret_cast<const char*>(frame.data()), static_cast<qint64>(frame.size()));
	if (c.socket->bytesToWrite() + c.socket->encryptedBytesToWrite() > m_config.maxUnsentBytes) {
		// A reader that does not keep up. The room is told on the next turn of the event loop.
		QMetaObject::invokeMethod(this, [this, conn] { lost(conn); }, Qt::QueuedConnection);
	}
}

void TlsRoomHost::close(ConnId conn)
{
	// The room has already forgotten this connection.
	auto it = m_conns.find(conn);
	if (it == m_conns.end() || it->second.closing)
		return;
	if (QSslSocket* socket = it->second.socket)
		socket->flush();
	teardown(conn);
}

void TlsRoomHost::tick()
{
	const qint64 now = m_clock.elapsed();
	std::vector<ConnId> late;
	for (const auto& [id, c] : m_conns) {
		if (!c.encrypted && !c.closing && now - c.openedMs > m_config.handshakeTimeoutMs)
			late.push_back(id);
	}
	for (ConnId id : late)
		teardown(id);
	m_room->tick(now);
}

void TlsRoomHost::log(const QString& message)
{
	emit logMessage(message);
}

}
