// The room host over real loopback sockets: TLS 1.3 only, framed packets, and the limits that
// apply before and during the handshake.

#include "../PvsServer/FrameCodec.h"
#include "../PvsServer/HostIdentity.h"
#include "../PvsServer/TlsRoomHost.h"
#include "../PVS_ENet/PVS_Packet.h"
#include "check.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QNetworkProxy>
#include <QSslSocket>
#include <QTcpSocket>
#include <QTemporaryDir>

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using pvs::room::HostIdentity;
using pvs::room::HostIdentityStore;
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

Bytes serverMessage(unsigned char sub, const std::string& text)
{
	Bytes b { PT_MESSERVER, 0, 0, 0, 0, sub };
	b.insert(b.end(), text.begin(), text.end());
	b.push_back(0);
	return b;
}

Bytes framed(const Bytes& packet)
{
	return pvs::room::encodeFrame(packet.data(), packet.size());
}

// A guest speaking TLS 1.3 (or what it is told to) and reading framed packets.
struct Guest {
	QSslSocket socket;
	pvs::room::FrameDecoder decoder;
	std::vector<Bytes> packets;
	bool encrypted = false;
	bool gone = false;

	explicit Guest(QSsl::SslProtocol protocol = QSsl::TlsV1_3OrLater)
	{
		QSslConfiguration c = QSslConfiguration::defaultConfiguration();
		c.setProtocol(protocol);
		// The host is checked by its fingerprint below, as the client will pin it.
		c.setPeerVerifyMode(QSslSocket::VerifyNone);
		socket.setSslConfiguration(c);
		QObject::connect(&socket, &QSslSocket::encrypted, [this] { encrypted = true; });
		QObject::connect(&socket, &QSslSocket::disconnected, [this] { gone = true; });
		QObject::connect(&socket, &QSslSocket::errorOccurred, [this](QAbstractSocket::SocketError) { gone = true; });
		QObject::connect(&socket, &QSslSocket::readyRead, [this] {
			const QByteArray data = socket.readAll();
			decoder.append(reinterpret_cast<const unsigned char*>(data.constData()), static_cast<std::size_t>(data.size()));
			Bytes p;
			while (decoder.next(p))
				packets.push_back(p);
		});
	}
	void connectTo(quint16 port) { socket.connectToHostEncrypted(QStringLiteral("127.0.0.1"), port); }
	// From another loopback address, which the host counts as another network (127.0.1.0/24).
	void connectFrom(const char* source, quint16 port)
	{
		socket.bind(QHostAddress(QString::fromLatin1(source)));
		connectTo(port);
	}
	void send(const Bytes& packet)
	{
		const Bytes f = framed(packet);
		socket.write(reinterpret_cast<const char*>(f.data()), static_cast<qint64>(f.size()));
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
			// Server replies: type, subchannel, text (no sender id).
			if (p.size() > 2 && p[0] == PT_MESSERVER && p[1] == sub && p.back() == 0)
				text.assign(reinterpret_cast<const char*>(p.data() + 2));
		}
		return text;
	}
};

struct Raw {
	QTcpSocket socket;
	bool gone = false;
	Raw()
	{
		QObject::connect(&socket, &QTcpSocket::disconnected, [this] { gone = true; });
	}
	bool open(quint16 port, const char* source = nullptr)
	{
		if (source)
			socket.bind(QHostAddress(QString::fromLatin1(source)));
		socket.connectToHost(QStringLiteral("127.0.0.1"), port);
		return waitFor([this] { return socket.state() == QAbstractSocket::ConnectedState; }, 3000);
	}
};

QString md5Hex(const char* text)
{
	return QString::fromLatin1(QCryptographicHash::hash(QByteArray(text), QCryptographicHash::Md5).toHex());
}

TlsHostConfig baseConfig(const HostIdentity& id)
{
	TlsHostConfig c;
	c.addresses = { QHostAddress(QHostAddress::LocalHost) };
	c.port = 0;
	c.identity = id;
	c.room.passwordMd5Hex = md5Hex("room pass").toStdString();
	c.tickMs = 50;
	return c;
}

}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	// Loopback only: no system proxy lookup, which libproxy answers with allocations
	// LeakSanitizer reports.
	QNetworkProxyFactory::setUseSystemConfiguration(false);
	QTemporaryDir tmp;
	const auto made = HostIdentityStore::loadOrCreate(tmp.path() + QStringLiteral("/id"));
	CHECK(made.identity.has_value());
	if (!made.identity)
		TEST_MAIN_END();
	const HostIdentity& id = *made.identity;

	{
		// A guest logs in over TLS 1.3 and gets the host's own certificate.
		TlsRoomHost host(baseConfig(id));
		QString error;
		CHECK(host.start(&error));
		CHECK(host.port() != 0);
		Guest g;
		g.connectTo(host.port());
		CHECK(waitFor([&] { return g.encrypted; }, 5000));
		CHECK(g.socket.sessionProtocol() == QSsl::TlsV1_3);
		CHECK(g.socket.peerCertificate().digest(QCryptographicHash::Sha256) == id.fingerprint);
		CHECK(waitFor([&] { return g.has(PT_CONNECT); }, 3000));
		g.send(serverMessage(2, "alice|" + md5Hex("room pass").toStdString()));
		CHECK(waitFor([&] { return g.serverText(2) == "ok:0"; }, 3000));
		Bytes name { PT_NAME, 0, 0, 0, 0, 'a', 'l', 'i', 'c', 'e', 0 };
		g.send(name);
		CHECK(waitFor([&] { return g.has(PT_NAME); }, 3000));
		CHECK(host.room().peerCount() == 1);

		// A frame over 64 KiB closes the connection, and the room forgets the player.
		const Bytes header { 0x00, 0x01, 0x11, 0x70 }; // 70000
		g.socket.write(reinterpret_cast<const char*>(header.data()), 4);
		CHECK(waitFor([&] { return g.gone; }, 3000));
		CHECK(waitFor([&] { return host.room().peerCount() == 0; }, 3000));

		// The wrong password is refused.
		Guest w;
		w.connectTo(host.port());
		CHECK(waitFor([&] { return w.has(PT_CONNECT); }, 5000));
		w.send(serverMessage(2, "mallory|" + md5Hex("guess").toStdString()));
		CHECK(waitFor([&] { return !w.serverText(2).empty(); }, 3000));
		CHECK(w.serverText(2) != "ok:0");
	}
	{
		// A guest that only speaks TLS 1.2 never gets in.
		TlsRoomHost host(baseConfig(id));
		CHECK(host.start(nullptr));
		Guest old(QSsl::TlsV1_2);
		old.connectTo(host.port());
		CHECK(waitFor([&] { return old.gone; }, 5000));
		CHECK(!old.encrypted);
		CHECK(host.room().peerCount() == 0);
	}
	{
		// Plain TCP: garbage is dropped by the failed handshake; silence is dropped by the
		// handshake timeout.
		TlsHostConfig config = baseConfig(id);
		config.handshakeTimeoutMs = 300;
		TlsRoomHost host(config);
		CHECK(host.start(nullptr));
		Raw garbage;
		CHECK(garbage.open(host.port()));
		garbage.socket.write("GET / HTTP/1.0\r\n\r\n");
		CHECK(waitFor([&] { return garbage.gone; }, 3000));
		Raw silent;
		CHECK(silent.open(host.port()));
		CHECK(waitFor([&] { return silent.gone; }, 3000));
		CHECK(waitFor([&] { return host.connectionCount() == 0; }, 1000));
	}
	{
		// At most maxHandshakesPerAddress handshakes from one address at a time.
		TlsHostConfig config = baseConfig(id);
		config.maxHandshakesPerAddress = 2;
		config.handshakeTimeoutMs = 5000;
		TlsRoomHost host(config);
		CHECK(host.start(nullptr));
		Raw a, b, c;
		CHECK(a.open(host.port()));
		CHECK(b.open(host.port()));
		CHECK(waitFor([&] { return host.connectionCount() == 2; }, 2000));
		CHECK(c.open(host.port()) || c.gone);
		CHECK(waitFor([&] { return c.gone; }, 2000));
		CHECK(!a.gone && !b.gone);
		CHECK(host.connectionCount() == 2);
	}
	{
		// Silent connections from one network cannot hold every handshake slot: when all are
		// taken, a guest from another network takes the place of one of them.
		TlsHostConfig config = baseConfig(id);
		config.maxHandshakes = 4;
		config.maxHandshakesPerAddress = 4;
		config.maxHandshakesPerGroup = 4;
		config.handshakeTimeoutMs = 20000;
		config.evictionSeed = 7;
		TlsRoomHost host(config);
		CHECK(host.start(nullptr));
		Raw r1, r2, r3, r4;
		for (Raw* r : { &r1, &r2, &r3, &r4 })
			CHECK(r->open(host.port()));
		CHECK(waitFor([&] { return host.connectionCount() == 4; }, 2000));
		// Another one from the same network is refused: it is already the busiest.
		Raw r5;
		CHECK(r5.open(host.port()) || r5.gone);
		CHECK(waitFor([&] { return r5.gone; }, 2000));
		// A guest from another network gets in, and one silent connection goes.
		Guest g;
		g.connectFrom("127.0.1.1", host.port());
		CHECK(waitFor([&] { return g.has(PT_CONNECT); }, 5000));
		CHECK(waitFor([&] { return int(r1.gone) + int(r2.gone) + int(r3.gone) + int(r4.gone) == 1; }, 2000));
	}
	{
		// At most maxHandshakesPerGroup from one network, whatever the addresses.
		TlsHostConfig config = baseConfig(id);
		config.maxHandshakesPerAddress = 1;
		config.maxHandshakesPerGroup = 2;
		config.handshakeTimeoutMs = 20000;
		TlsRoomHost host(config);
		CHECK(host.start(nullptr));
		Raw a, b, c;
		CHECK(a.open(host.port(), "127.0.0.2"));
		CHECK(b.open(host.port(), "127.0.0.3"));
		CHECK(waitFor([&] { return host.connectionCount() == 2; }, 2000));
		CHECK(c.open(host.port(), "127.0.0.4") || c.gone);
		CHECK(waitFor([&] { return c.gone; }, 2000));
		CHECK(!a.gone && !b.gone);
	}
	{
		// Public and wildcard addresses are refused unless asked for.
		for (const QHostAddress& address : { QHostAddress(QStringLiteral("8.8.8.8")), QHostAddress(QHostAddress::Any), QHostAddress(QHostAddress::AnyIPv6) }) {
			TlsHostConfig config = baseConfig(id);
			config.addresses = { address };
			TlsRoomHost host(config);
			QString error;
			CHECK(!host.start(&error));
			CHECK(error.contains(QStringLiteral("--allow-public")));
			CHECK(!host.isListening());
		}
		// With one good and one refused address, nothing listens.
		TlsHostConfig mixed = baseConfig(id);
		mixed.addresses = { QHostAddress(QHostAddress::LocalHost), QHostAddress(QStringLiteral("8.8.8.8")) };
		TlsRoomHost host(mixed);
		CHECK(!host.start(nullptr));
		CHECK(!host.isListening());
		// A damaged identity is refused.
		TlsHostConfig broken = baseConfig(id);
		broken.identity.privateKeyPem = "not a key";
		TlsRoomHost b(broken);
		CHECK(!b.start(nullptr));
	}

	TEST_MAIN_END();
}
