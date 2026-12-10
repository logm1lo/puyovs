#include "TlsClientTransport.h"

#include "Invite.h"
#include "TlsBackend.h"

#include <QSslConfiguration>
#include <QSslSocket>
#include <QTimer>

#include <utility>
#include <vector>

namespace pvs::room {

TlsClientTransport::TlsClientTransport(QByteArray pin)
	: m_pin(std::move(pin))
{
}

TlsClientTransport::~TlsClientTransport()
{
	// Nobody is told: the owner is going away.
	m_sink = nullptr;
	end();
}

bool TlsClientTransport::init()
{
	m_initialized = m_pin.size() == 32 && useOpenSslBackend() && QSslSocket::supportsSsl();
	return m_initialized;
}

std::uint16_t TlsClientTransport::defaultPort() const
{
	return kDefaultRoomPort;
}

bool TlsClientTransport::acceptable(const QList<QSslError>& errors, const QSslCertificate& peer, const QByteArray& pin)
{
	if (!matchesPin(peer, pin))
		return false;
	for (const QSslError& e : errors) {
		switch (e.error()) {
		// What any certificate that no authority signed, and that names no host, produces.
		case QSslError::SelfSignedCertificate:
		case QSslError::CertificateUntrusted:
		case QSslError::HostNameMismatch:
			break;
		default:
			return false;
		}
		if (e.certificate() != peer)
			return false;
	}
	return true;
}

bool TlsClientTransport::open(const std::string& host, std::uint16_t port)
{
	if (!m_initialized || m_socket || host.empty() || port == 0)
		return false;

	QSslConfiguration tls = QSslConfiguration::defaultConfiguration();
	tls.setProtocol(QSsl::TlsV1_3OrLater);
	tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
	// No authority is trusted, and none is fetched on demand: only the pin decides.
	tls.setCaCertificates({});

	auto* socket = new QSslSocket();
	const std::uint64_t attempt = ++m_attempt;
	m_socket = socket;
	m_decoder = FrameDecoder();
	m_up = false;

	socket->setSslConfiguration(tls);
	// Qt's own buffer stays within what the decoder may hold.
	socket->setReadBufferSize(static_cast<qint64>(kMaxBuffered));
	// Direct: the errors must be set aside (or not) before the handshake goes on.
	QObject::connect(socket, &QSslSocket::sslErrors, socket, [this, attempt](const QList<QSslError>& errors) { sslErrors(attempt, errors); });
	QObject::connect(socket, &QSslSocket::encrypted, socket, [this, attempt] { encrypted(attempt); });
	QObject::connect(socket, &QSslSocket::readyRead, socket, [this, attempt] { readable(attempt); });
	// Queued: these can fire from inside a write made on the sink's behalf, and the sink must not
	// be re-entered.
	QObject::connect(socket, &QSslSocket::disconnected, socket, [this, attempt] { lost(attempt); }, Qt::QueuedConnection);
	QObject::connect(socket, &QSslSocket::errorOccurred, socket, [this, attempt](QAbstractSocket::SocketError) { lost(attempt); }, Qt::QueuedConnection);
	QTimer::singleShot(m_handshakeTimeoutMs, socket, [this, attempt] {
		if (attempt == m_attempt && !m_up)
			end();
	});
	socket->connectToHostEncrypted(QString::fromStdString(host), port);
	return true;
}

void TlsClientTransport::sslErrors(std::uint64_t attempt, const QList<QSslError>& errors)
{
	if (attempt != m_attempt || !m_socket)
		return;
	if (acceptable(errors, m_socket->peerCertificate(), m_pin)) {
		// Exactly these errors, for exactly this certificate.
		m_socket->ignoreSslErrors(errors);
		return;
	}
	// Left as they are, the errors fail the handshake; the connection is also dropped on the
	// next turn of the event loop whatever Qt does next.
	QMetaObject::invokeMethod(m_socket, [this, attempt] { lost(attempt); }, Qt::QueuedConnection);
}

void TlsClientTransport::encrypted(std::uint64_t attempt)
{
	if (attempt != m_attempt || !m_socket || m_up)
		return;
	// Checked again here: a handshake that raised no errors still has to present the pinned
	// certificate, over TLS 1.3.
	if (m_socket->sessionProtocol() != QSsl::TlsV1_3 || !matchesPin(m_socket->peerCertificate(), m_pin)) {
		end();
		return;
	}
	m_up = true;
	if (m_sink)
		m_sink->transportConnected();
	readable(attempt);
}

void TlsClientTransport::readable(std::uint64_t attempt)
{
	std::vector<unsigned char> chunk(16 * 1024);
	std::vector<unsigned char> packet;
	while (attempt == m_attempt && m_socket && m_up) {
		const qint64 n = m_socket->read(reinterpret_cast<char*>(chunk.data()), static_cast<qint64>(chunk.size()));
		if (n < 0) {
			end();
			return;
		}
		if (n == 0)
			return;
		if (!m_decoder.append(chunk.data(), static_cast<std::size_t>(n))) {
			end();
			return;
		}
		// The sink may close (or reopen) from inside a callback; stop as soon as this attempt
		// is over.
		while (attempt == m_attempt && m_socket && m_up && m_decoder.next(packet)) {
			if (m_sink)
				m_sink->transportReceived(packet.data(), packet.size());
		}
	}
}

void TlsClientTransport::lost(std::uint64_t attempt)
{
	if (attempt == m_attempt)
		end();
}

void TlsClientTransport::end()
{
	QSslSocket* socket = m_socket;
	if (!socket)
		return;
	m_socket = nullptr;
	m_up = false;
	++m_attempt; // anything still queued for this socket is now stale
	socket->disconnect();
	socket->abort();
	socket->deleteLater();
	if (m_sink)
		m_sink->transportDisconnected();
}

void TlsClientTransport::close()
{
	if (m_socket && m_up)
		m_socket->flush();
	end();
}

bool TlsClientTransport::send(const unsigned char* data, std::size_t size)
{
	if (!m_socket || !m_up)
		return false;
	const std::vector<unsigned char> frame = encodeFrame(data, size);
	if (frame.empty())
		return false;
	const qint64 written = m_socket->write(reinterpret_cast<const char*>(frame.data()), static_cast<qint64>(frame.size()));
	if (m_socket->bytesToWrite() + m_socket->encryptedBytesToWrite() > kMaxUnsentBytes) {
		// A room that stops reading. The sink is told on the next turn of the event loop.
		const std::uint64_t attempt = m_attempt;
		QMetaObject::invokeMethod(m_socket, [this, attempt] { lost(attempt); }, Qt::QueuedConnection);
	}
	return written == static_cast<qint64>(frame.size());
}

}
