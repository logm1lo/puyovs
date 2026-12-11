// The game's client (PVS_Client) in a private room over TLS: two players log in, take names,
// meet in the lobby and chat. A wrong pin or password gets nobody in.

#include "../PVS_ENet/PVS_Client.h"
#include "../PvsServer/HostIdentity.h"
#include "../PvsServer/TlsClientTransport.h"
#include "../PvsServer/TlsRoomHost.h"
#include "check.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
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

namespace {

constexpr unsigned char kLogin = 2; // SUBCHANNEL_SERVERREQ_LOGIN
const char* const kLobby = "PVSL0032Main";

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

std::string md5Hex(const char* text)
{
	return QCryptographicHash::hash(QByteArray(text), QCryptographicHash::Md5).toHex().toStdString();
}

struct Player final : PVS_Client {
	int connects = 0;
	int disconnects = 0;
	int namesSet = 0;
	int joined = 0;
	std::string loginReply;
	std::vector<std::string> chat;

	Player(const QByteArray& pin)
	{
		setTransport(std::make_unique<TlsClientTransport>(pin));
	}
	bool join(quint16 port) { return requestConnect("127.0.0.1", port); }

	void onConnect() override { ++connects; }
	void onDisconnect() override { ++disconnects; }
	void onNameSet() override { ++namesSet; }
	void onNameDenied() override { }
	void onChannelJoined() override { ++joined; }
	void onChannelDenied() override { }
	void onChannelLeft() override { }
	void onGetPeerList(std::vector<std::string>*) override { }
	void onGetChannelList(std::vector<std::string>*, std::vector<std::string>*) override { }
	void onMessageServer() override
	{
		if (subChannel == kLogin)
			loginReply = currentString;
	}
	void onMessageChannel() override { chat.push_back(currentString); }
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

TlsHostConfig hostConfig(const HostIdentity& id)
{
	TlsHostConfig c;
	c.addresses = { QHostAddress(QHostAddress::LocalHost) };
	c.port = 0;
	c.identity = id;
	c.room.passwordMd5Hex = md5Hex("room pass");
	c.tickMs = 50;
	return c;
}

// Connects, logs in with the room password and takes a name.
bool enter(Player& p, quint16 port, const char* name)
{
	if (!p.join(port) || !waitFor([&] { return p.connects == 1 && p.getID() != 0; }, 5000))
		return false;
	p.sendToServer(kLogin, std::string(name) + "|" + md5Hex("room pass"));
	if (!waitFor([&] { return !p.loginReply.empty(); }, 3000) || p.loginReply != "ok:0")
		return false;
	p.requestName(name);
	return waitFor([&] { return p.namesSet == 1; }, 3000);
}

}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QTemporaryDir tmp;
	const auto made = HostIdentityStore::loadOrCreate(tmp.path() + QStringLiteral("/id"));
	CHECK(made.identity.has_value());
	if (!made.identity)
		TEST_MAIN_END();
	const HostIdentity& id = *made.identity;

	TlsRoomHost host(hostConfig(id));
	CHECK(host.start(nullptr));

	{
		// Two players meet in the lobby and chat.
		Player alice(id.fingerprint);
		Player bob(id.fingerprint);
		CHECK(alice.networkInitialized && bob.networkInitialized);
		CHECK(enter(alice, host.port(), "alice"));
		CHECK(enter(bob, host.port(), "bob"));
		CHECK(alice.getUserName() == "alice");
		CHECK(host.room().peerCount() == 2);

		alice.createChannel(kLobby, "", false, false);
		CHECK(waitFor([&] { return alice.joined == 1; }, 3000));
		bob.createChannel(kLobby, "", false, false); // an existing channel is joined
		CHECK(waitFor([&] { return bob.joined == 1; }, 3000));

		alice.sendToChannel(0, "hello bob", kLobby);
		CHECK(waitFor([&] { return !bob.chat.empty(); }, 3000));
		CHECK(!bob.chat.empty() && bob.chat.back() == "hello bob");

		alice.requestDisconnect();
		CHECK(alice.disconnects == 1);
		CHECK(!alice.connected);
		CHECK(waitFor([&] { return host.room().peerCount() == 1; }, 3000));
		settle(200);
		CHECK(alice.disconnects == 1);
		CHECK(bob.disconnects == 0);
	}
	CHECK(waitFor([&] { return host.room().peerCount() == 0; }, 3000));
	{
		// A wrong pin never connects, and the room never sees the player.
		QByteArray pin = id.fingerprint;
		pin[7] = static_cast<char>(pin[7] ^ 0x01);
		Player mallory(pin);
		CHECK(mallory.join(host.port()));
		CHECK(waitFor([&] { return mallory.disconnects == 1; }, 5000));
		settle(200);
		CHECK(mallory.connects == 0);
		CHECK(mallory.disconnects == 1);
		CHECK(host.room().peerCount() == 0);
	}
	{
		// The right pin and the wrong password: refused.
		Player guess(id.fingerprint);
		CHECK(guess.join(host.port()));
		CHECK(waitFor([&] { return guess.connects == 1 && guess.getID() != 0; }, 5000));
		guess.sendToServer(kLogin, "guess|" + md5Hex("not it"));
		CHECK(waitFor([&] { return !guess.loginReply.empty(); }, 3000));
		CHECK(guess.loginReply != "ok:0");
		guess.requestName("guess");
		settle(300);
		CHECK(guess.namesSet == 0);
	}
	{
		// Back to a legacy server: setTransport replaces the room transport cleanly.
		Player p(id.fingerprint);
		CHECK(enter(p, host.port(), "carol"));
		CHECK(p.connected);
		p.setTransport(std::make_unique<TlsClientTransport>(id.fingerprint));
		CHECK(!p.connected);
		CHECK(p.disconnects == 1);
		CHECK(waitFor([&] { return host.room().peerCount() == 0; }, 3000));
	}

	host.stop();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	TEST_MAIN_END();
}
