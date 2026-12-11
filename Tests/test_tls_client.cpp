// The room client's TLS transport: it connects only to the certificate pinned by the invite,
// only over TLS 1.3, and reports exactly one disconnect for every attempt.

#include "../PvsServer/HostIdentity.h"
#include "../PvsServer/TlsClientTransport.h"
#include "../PvsServer/TlsRoomHost.h"
#include "../PVS_ENet/PVS_Packet.h"
#include "check.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTemporaryDir>

#include <functional>
#include <memory>
#include <string>
#include <vector>

using pvs::room::HostIdentity;
using pvs::room::HostIdentityStore;
using pvs::room::TlsClientTransport;
using pvs::room::TlsHostConfig;
using pvs::room::TlsRoomHost;
using Bytes = std::vector<unsigned char>;

namespace {

bool waitFor(const std::function<bool()>& done, int ms)
{
	QElapsedTimer t;
	t.start();
	while (!done()) {
		if (t.elapsed() > ms)
			return false;
		QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
	}
	return true;
}

void settle(int ms)
{
	waitFor([] { return false; }, ms);
}

struct Sink final : ClientTransportSink {
	int connected = 0;
	int disconnected = 0;
	std::vector<Bytes> packets;
	std::function<void()> onPacket;

	void transportConnected() override { ++connected; }
	void transportDisconnected() override { ++disconnected; }
	void transportReceived(const unsigned char* data, std::size_t size) override
	{
		packets.emplace_back(data, data + size);
		if (onPacket)
			onPacket();
	}
	bool has(unsigned char type) const
	{
		for (const Bytes& p : packets) {
			if (!p.empty() && p[0] == type)
				return true;
		}
		return false;
	}
	std::string serverText(unsigned char sub) const
	{
		std::string text;
		for (const Bytes& p : packets) {
			if (p.size() > 2 && p[0] == PT_MESSERVER && p[1] == sub && p.back() == 0)
				text.assign(reinterpret_cast<const char*>(p.data() + 2));
		}
		return text;
	}
};

struct Client {
	Sink sink;
	TlsClientTransport transport;
	explicit Client(const QByteArray& pin)
		: transport(pin)
	{
		transport.setSink(&sink);
	}
};

QString md5Hex(const char* text)
{
	return QString::fromLatin1(QCryptographicHash::hash(QByteArray(text), QCryptographicHash::Md5).toHex());
}

TlsHostConfig hostConfig(const HostIdentity& id)
{
	TlsHostConfig c;
	c.addresses = { QHostAddress(QHostAddress::LocalHost) };
	c.port = 0;
	c.identity = id;
	c.room.passwordMd5Hex = md5Hex("room pass").toStdString();
	c.tickMs = 50;
	return c;
}

// A listener that is not a room: says nothing, sends garbage, or speaks only TLS 1.2.
class FakeServer final : public QTcpServer {
public:
	enum class Mode { Silent, Garbage, Tls12 };
	FakeServer(Mode mode, const HostIdentity* id)
		: m_mode(mode)
		, m_id(id)
	{
		listen(QHostAddress(QHostAddress::LocalHost), 0);
	}

protected:
	void incomingConnection(qintptr descriptor) override
	{
		auto socket = std::make_unique<QSslSocket>();
		socket->setSocketDescriptor(descriptor);
		if (m_mode == Mode::Garbage) {
			socket->write("HTTP/1.0 200 OK\r\n\r\nhello");
		} else if (m_mode == Mode::Tls12) {
			QSslConfiguration c = QSslConfiguration::defaultConfiguration();
			c.setLocalCertificate(QSslCertificate(m_id->certificatePem, QSsl::Pem));
			c.setPrivateKey(QSslKey(m_id->privateKeyPem, QSsl::Ec, QSsl::Pem, QSsl::PrivateKey));
			c.setProtocol(QSsl::TlsV1_2);
			c.setPeerVerifyMode(QSslSocket::VerifyNone);
			socket->setSslConfiguration(c);
			socket->startServerEncryption();
		}
		m_sockets.push_back(std::move(socket));
	}

private:
	Mode m_mode;
	const HostIdentity* m_id;
	std::vector<std::unique_ptr<QSslSocket>> m_sockets;
};

Bytes serverMessage(unsigned char sub, const std::string& text)
{
	Bytes b { PT_MESSERVER, 0, 0, 0, 0, sub };
	b.insert(b.end(), text.begin(), text.end());
	b.push_back(0);
	return b;
}

}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QTemporaryDir tmp;
	const auto made = HostIdentityStore::loadOrCreate(tmp.path() + QStringLiteral("/a"));
	const auto other = HostIdentityStore::loadOrCreate(tmp.path() + QStringLiteral("/b"));
	CHECK(made.identity && other.identity);
	if (!made.identity || !other.identity)
		TEST_MAIN_END();
	const HostIdentity& id = *made.identity;
	const QSslCertificate cert(id.certificatePem, QSsl::Pem);
	const QSslCertificate otherCert(other.identity->certificatePem, QSsl::Pem);

	{
		// Which certificate errors may be set aside.
		const QByteArray pin = id.fingerprint;
		CHECK(TlsClientTransport::acceptable({ QSslError(QSslError::SelfSignedCertificate, cert), QSslError(QSslError::HostNameMismatch, cert) }, cert, pin));
		CHECK(TlsClientTransport::acceptable({ QSslError(QSslError::CertificateUntrusted, cert) }, cert, pin));
		CHECK(!TlsClientTransport::acceptable({ QSslError(QSslError::SelfSignedCertificate, cert) }, otherCert, pin));
		CHECK(!TlsClientTransport::acceptable({ QSslError(QSslError::SelfSignedCertificate, otherCert) }, cert, pin));
		CHECK(!TlsClientTransport::acceptable({ QSslError(QSslError::CertificateExpired, cert) }, cert, pin));
		CHECK(!TlsClientTransport::acceptable({ QSslError(QSslError::CertificateRevoked, cert) }, cert, pin));
		CHECK(!TlsClientTransport::acceptable({ QSslError(QSslError::SelfSignedCertificate, cert) }, cert, QByteArray()));
		CHECK(!TlsClientTransport::acceptable({ QSslError(QSslError::SelfSignedCertificate, cert) }, QSslCertificate(), pin));
		QByteArray flipped = pin;
		flipped[31] = static_cast<char>(flipped[31] ^ 1);
		CHECK(!TlsClientTransport::acceptable({ QSslError(QSslError::SelfSignedCertificate, cert) }, cert, flipped));
	}
	{
		// A pin of the wrong size is refused before anything connects.
		TlsClientTransport t(QByteArray(31, 'x'));
		CHECK(!t.init());
		CHECK(!t.open("127.0.0.1", 1));
	}

	TlsRoomHost host(hostConfig(id));
	CHECK(host.start(nullptr));
	const std::string loopback = "127.0.0.1";

	{
		// The right pin: connected over TLS 1.3, the room speaks, a login works, close() reports
		// one disconnect.
		Client c(id.fingerprint);
		CHECK(c.transport.init());
		CHECK(c.transport.defaultPort() == 24240);
		CHECK(!c.transport.send(reinterpret_cast<const unsigned char*>("x"), 1)); // not open
		CHECK(c.transport.open(loopback, host.port()));
		CHECK(!c.transport.open(loopback, host.port())); // one attempt at a time
		CHECK(waitFor([&] { return c.sink.connected == 1; }, 5000));
		CHECK(waitFor([&] { return c.sink.has(PT_CONNECT); }, 3000));
		const Bytes login = serverMessage(2, "alice|" + md5Hex("room pass").toStdString());
		CHECK(c.transport.send(login.data(), login.size()));
		CHECK(waitFor([&] { return c.sink.serverText(2) == "ok:0"; }, 3000));
		CHECK(host.room().peerCount() == 1);
		c.transport.close();
		CHECK(c.sink.disconnected == 1);
		CHECK(!c.transport.isOpen());
		c.transport.close(); // nothing open: nothing to report
		CHECK(c.sink.disconnected == 1);
		CHECK(waitFor([&] { return host.room().peerCount() == 0; }, 3000));
		settle(200);
		CHECK(c.sink.disconnected == 1);
		CHECK(c.sink.connected == 1);

		// The same transport can open again.
		CHECK(c.transport.open(loopback, host.port()));
		CHECK(waitFor([&] { return c.sink.connected == 2; }, 5000));
		c.transport.close();
		CHECK(c.sink.disconnected == 2);
	}
	{
		// The room closing the connection is one disconnect.
		Client c(id.fingerprint);
		CHECK(c.transport.init());
		CHECK(c.transport.open(loopback, host.port()));
		CHECK(waitFor([&] { return c.sink.has(PT_CONNECT); }, 5000));
		const Bytes huge { 0x00, 0x01, 0x11, 0x70 }; // a 70000-byte frame header, refused by the room
		CHECK(!c.transport.send(huge.data(), 0));
		// Three wrong passwords and the room drops the connection.
		for (int i = 0; i < 3; ++i) {
			const Bytes bad = serverMessage(2, "mallory|" + md5Hex("guess").toStdString());
			c.transport.send(bad.data(), bad.size());
		}
		CHECK(waitFor([&] { return c.sink.disconnected == 1; }, 5000));
		settle(200);
		CHECK(c.sink.disconnected == 1);
		CHECK(!c.transport.isOpen());
	}
	{
		// A wrong pin never connects, and the room never sees a player.
		QByteArray pin = id.fingerprint;
		pin[0] = static_cast<char>(pin[0] ^ 0x80);
		Client c(pin);
		CHECK(c.transport.init());
		CHECK(c.transport.open(loopback, host.port()));
		CHECK(waitFor([&] { return c.sink.disconnected == 1; }, 5000));
		settle(200);
		CHECK(c.sink.connected == 0);
		CHECK(c.sink.disconnected == 1);
		CHECK(c.sink.packets.empty());
		CHECK(host.room().peerCount() == 0);
	}
	{
		// Another room's certificate, even a valid one, is not the pinned one.
		TlsRoomHost impostor(hostConfig(*other.identity));
		CHECK(impostor.start(nullptr));
		Client c(id.fingerprint);
		CHECK(c.transport.init());
		CHECK(c.transport.open(loopback, impostor.port()));
		CHECK(waitFor([&] { return c.sink.disconnected == 1; }, 5000));
		settle(200);
		CHECK(c.sink.connected == 0);
		CHECK(impostor.room().peerCount() == 0);
	}
	{
		// The right certificate over TLS 1.2 is refused.
		FakeServer old(FakeServer::Mode::Tls12, &id);
		Client c(id.fingerprint);
		CHECK(c.transport.init());
		CHECK(c.transport.open(loopback, old.serverPort()));
		CHECK(waitFor([&] { return c.sink.disconnected == 1; }, 5000));
		CHECK(c.sink.connected == 0);
	}
	{
		// Not TLS at all.
		FakeServer garbage(FakeServer::Mode::Garbage, nullptr);
		Client c(id.fingerprint);
		CHECK(c.transport.init());
		CHECK(c.transport.open(loopback, garbage.serverPort()));
		CHECK(waitFor([&] { return c.sink.disconnected == 1; }, 5000));
		CHECK(c.sink.connected == 0);
	}
	{
		// A listener that never answers: the handshake times out.
		FakeServer silent(FakeServer::Mode::Silent, nullptr);
		Client c(id.fingerprint);
		c.transport.setHandshakeTimeout(300);
		CHECK(c.transport.init());
		CHECK(c.transport.open(loopback, silent.serverPort()));
		CHECK(waitFor([&] { return c.sink.disconnected == 1; }, 3000));
		CHECK(c.sink.connected == 0);

		// close() while connecting reports the one disconnect at once, and nothing after.
		Client d(id.fingerprint);
		CHECK(d.transport.init());
		CHECK(d.transport.open(loopback, silent.serverPort()));
		settle(50);
		d.transport.close();
		CHECK(d.sink.disconnected == 1);
		settle(300);
		CHECK(d.sink.disconnected == 1);
		CHECK(d.sink.connected == 0);
	}
	{
		// Nothing listening.
		quint16 unused = 0;
		{
			QTcpServer probe;
			probe.listen(QHostAddress(QHostAddress::LocalHost), 0);
			unused = probe.serverPort();
		}
		Client c(id.fingerprint);
		CHECK(c.transport.init());
		CHECK(c.transport.open(loopback, unused));
		CHECK(waitFor([&] { return c.sink.disconnected == 1; }, 5000));
		settle(200);
		CHECK(c.sink.disconnected == 1);
	}
	{
		// A sink that closes from inside a packet callback.
		Client c(id.fingerprint);
		c.sink.onPacket = [&] { c.transport.close(); };
		CHECK(c.transport.init());
		CHECK(c.transport.open(loopback, host.port()));
		CHECK(waitFor([&] { return c.sink.disconnected == 1; }, 5000));
		settle(200);
		CHECK(c.sink.connected == 1);
		CHECK(c.sink.disconnected == 1);
		CHECK(c.sink.packets.size() == 1);
	}
	{
		// Destroying an open transport tells nobody and leaves nothing behind.
		auto c = std::make_unique<Client>(id.fingerprint);
		CHECK(c->transport.init());
		CHECK(c->transport.open(loopback, host.port()));
		CHECK(waitFor([&] { return c->sink.connected == 1; }, 5000));
		c.reset();
		CHECK(waitFor([&] { return host.room().peerCount() == 0; }, 3000));
	}

	host.stop();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	TEST_MAIN_END();
}
