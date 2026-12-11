// A room on its own thread (RoomHostThread), as the game's Host room button runs it, and the
// helpers puyovs-server and the game share to set a room up.

#include "../PVS_ENet/PVS_Client.h"
#include "../PvsServer/HostIdentity.h"
#include "../PvsServer/Invite.h"
#include "../PvsServer/RoomHostThread.h"
#include "../PvsServer/RoomSetup.h"
#include "../PvsServer/TlsClientTransport.h"
#include "check.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QNetworkProxyFactory>
#include <QTemporaryDir>
#include <QThread>

#include <functional>
#include <memory>
#include <string>

using namespace pvs::room;

namespace {

constexpr unsigned char kLogin = 2; // SUBCHANNEL_SERVERREQ_LOGIN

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

struct Player final : PVS_Client {
	int connects = 0;
	int disconnects = 0;
	int namesSet = 0;
	std::string loginReply;

	explicit Player(const QByteArray& pin) { setTransport(std::make_unique<TlsClientTransport>(pin)); }

	void onConnect() override { ++connects; }
	void onDisconnect() override { ++disconnects; }
	void onNameSet() override { ++namesSet; }
	void onNameDenied() override { }
	void onChannelJoined() override { }
	void onChannelDenied() override { }
	void onChannelLeft() override { }
	void onGetPeerList(std::vector<std::string>*) override { }
	void onGetChannelList(std::vector<std::string>*, std::vector<std::string>*) override { }
	void onMessageServer() override
	{
		if (subChannel == kLogin)
			loginReply = currentString;
	}
	void onMessageChannel() override { }
	void onMessageChannelPeer() override { }
	void onRawMessageChannel() override { }
	void onRawMessageChannelPeer() override { }
	void onPeerJoinedChannel() override { }
	void onPeerLeftChannel() override { }
	void onChannelCreated() override { }
	void onChannelDestroyed() override { }
	void onChannelDescription() override { }
	void onPeerStatus() override { }
	void onError() override { }
};

TlsHostConfig config(const HostIdentity& id, quint16 port = 0)
{
	TlsHostConfig c;
	c.addresses = { QHostAddress(QHostAddress::LocalHost) };
	c.port = port;
	c.identity = id;
	c.room.passwordMd5Hex = roomPasswordHash("room pass");
	c.tickMs = 50;
	c.verbose = true;
	return c;
}

bool enter(Player& p, quint16 port, const char* name)
{
	if (!p.requestConnect("127.0.0.1", port) || !waitFor([&] { return p.connects == 1 && p.getID() != 0; }, 5000))
		return false;
	p.sendToServer(kLogin, std::string(name) + "|" + roomPasswordHash("room pass"));
	if (!waitFor([&] { return !p.loginReply.empty(); }, 3000) || p.loginReply != "ok:0")
		return false;
	p.requestName(name);
	return waitFor([&] { return p.namesSet == 1; }, 3000);
}

void setupHelpers()
{
	// The hash the game sends: lower-case hex MD5 of the bytes (RFC 1321 test vector).
	CHECK(roomPasswordHash("abc") == "900150983cd24fb0d6963f7d28e17f72");

	const QByteArray pin(32, '\x11');
	const QList<QHostAddress> addresses = {
		QHostAddress(QStringLiteral("127.0.0.1")),
		QHostAddress(QHostAddress::Any),
		QHostAddress(QStringLiteral("fe80::1%1")),
		QHostAddress(QStringLiteral("100.101.102.103")),
		QHostAddress(QStringLiteral("fd7a:115c:a1e0::1")),
	};
	const QList<RoomInvite> invites = roomInvites(addresses, 5000, pin);
	CHECK(invites.size() == 3);
	if (invites.size() == 3) {
		CHECK(invites[0].thisMachineOnly && !invites[1].thisMachineOnly && !invites[2].thisMachineOnly);
		CHECK(invites[0].text == QStringLiteral("pvs://127.0.0.1:5000#") + QString::fromLatin1(pin.toHex()));
		for (const RoomInvite& i : invites) {
			const auto parsed = parseInvite(i.text);
			CHECK(parsed && parsed->port == 5000 && parsed->pin == pin && QHostAddress(parsed->host) == i.address);
		}
	}
	for (const QHostAddress& a : defaultRoomAddresses())
		CHECK(!(a.protocol() == QAbstractSocket::IPv6Protocol && a.isLinkLocal()));
}

}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QNetworkProxyFactory::setUseSystemConfiguration(false);
	setupHelpers();

	QTemporaryDir tmp;
	const auto made = HostIdentityStore::loadOrCreate(tmp.path() + QStringLiteral("/id"));
	CHECK(made.identity.has_value());
	if (!made.identity)
		TEST_MAIN_END();
	const HostIdentity& id = *made.identity;

	{
		// Started, joined, and stopped while a player is in: the player is told once.
		RoomHostThread room;
		QStringList logs;
		Qt::HANDLE logThread = nullptr;
		QObject::connect(&room, &RoomHostThread::logMessage, &room, [&](const QString& m) {
			logs.push_back(m);
			logThread = QThread::currentThreadId();
		});
		QString error;
		CHECK(room.start(config(id), &error));
		CHECK(error.isEmpty());
		CHECK(room.isRunning() && room.port() != 0);

		Player p(id.fingerprint);
		CHECK(enter(p, room.port(), "alice"));
		CHECK(waitFor([&] { return !logs.isEmpty(); }, 3000));
		CHECK(logThread == QThread::currentThreadId()); // log lines arrive on the owner's thread

		room.stop();
		CHECK(!room.isRunning() && room.port() == 0);
		CHECK(waitFor([&] { return p.disconnects == 1; }, 5000));
		room.stop(); // twice is nothing
		CHECK(p.disconnects == 1);

		// Started again, with a new port.
		CHECK(room.start(config(id), &error));
		Player q(id.fingerprint);
		CHECK(enter(q, room.port(), "bob"));

		// A second room on the same port: refused with a reason, and nothing keeps running.
		RoomHostThread other;
		QString otherError;
		CHECK(!other.start(config(id, room.port()), &otherError));
		CHECK(!otherError.isEmpty());
		CHECK(!other.isRunning() && other.port() == 0);
		// The first room is unaffected.
		q.sendToServer(kLogin, "x");
		CHECK(q.connected);
	} // destroyed while bob is connected: stops cleanly
	{
		// A public address is refused before anything listens.
		RoomHostThread room;
		TlsHostConfig c = config(id);
		c.addresses = { QHostAddress(QStringLiteral("8.8.8.8")) };
		QString error;
		CHECK(!room.start(c, &error));
		CHECK(error.contains(QStringLiteral("8.8.8.8")));
		CHECK(!room.isRunning());
	}
	{
		// A bad identity is refused.
		RoomHostThread room;
		TlsHostConfig c = config(id);
		c.identity.privateKeyPem = "not a key";
		QString error;
		CHECK(!room.start(c, &error));
		CHECK(!error.isEmpty());
	}

	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	TEST_MAIN_END();
}
