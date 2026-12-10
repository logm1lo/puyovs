// PVS_Client over a fake transport: what it sends, and how it handles what the server sends.
//
// A PT_CONNECT that arrives once the peer data is gone (after a disconnect) used to write the id
// through a null pointer, so a server could crash the client; those cases are kept.

#include "../PVS_ENet/PVS_Client.h"
#include "check.h"

#include <memory>
#include <string>
#include <vector>

namespace {

using Bytes = std::vector<unsigned char>;

class FakeTransport final : public ClientTransport {
public:
	std::vector<Bytes> sent;
	std::string openedHost;
	std::uint16_t openedPort = 0;
	int closes = 0;
	bool initResult = true;

	bool init() override { return initResult; }
	bool open(const std::string& host, std::uint16_t port) override
	{
		openedHost = host;
		openedPort = port;
		return true;
	}
	void close() override
	{
		++closes;
		if (m_sink)
			m_sink->transportDisconnected();
	}
	void poll() override { }
	bool send(const unsigned char* data, std::size_t size) override
	{
		sent.emplace_back(data, data + size);
		return true;
	}
	std::uint16_t defaultPort() const override { return 4242; }

	// What a real transport would report.
	void up()
	{
		if (m_sink)
			m_sink->transportConnected();
	}
	void down()
	{
		if (m_sink)
			m_sink->transportDisconnected();
	}
	void deliver(const Bytes& packet)
	{
		if (m_sink)
			m_sink->transportReceived(packet.data(), packet.size());
	}
};

struct TestClient final : PVS_Client {
	int connects = 0;
	int disconnects = 0;
	int joined = 0;
	int channelMessages = 0;
	int raw = 0;

	void onConnect() override { ++connects; }
	void onDisconnect() override { ++disconnects; }
	void onNameSet() override { }
	void onNameDenied() override { }
	void onChannelJoined() override { ++joined; }
	void onChannelDenied() override { }
	void onChannelLeft() override { }
	void onGetPeerList(std::vector<std::string>*) override { }
	void onGetChannelList(std::vector<std::string>*, std::vector<std::string>*) override { }
	void onMessageServer() override { }
	void onMessageChannel() override { ++channelMessages; }
	void onMessageChannelPeer() override { }
	void onRawMessageChannel() override { ++raw; }
	void onRawMessageChannelPeer() override { }
	void onPeerJoinedChannel() override { }
	void onPeerLeftChannel() override { }
	void onChannelCreated() override { }
	void onChannelDestroyed() override { }
	void onChannelDescription() override { }
	void onPeerStatus() override { }
	void onError() override { }
};

void put32(Bytes& b, unsigned int v)
{
	b.push_back(static_cast<unsigned char>(v >> 24));
	b.push_back(static_cast<unsigned char>(v >> 16));
	b.push_back(static_cast<unsigned char>(v >> 8));
	b.push_back(static_cast<unsigned char>(v));
}

void putString(Bytes& b, const std::string& s)
{
	b.insert(b.end(), s.begin(), s.end());
	b.push_back(0);
}

Bytes connectPacket(unsigned int id)
{
	Bytes b { PT_CONNECT };
	put32(b, id);
	return b;
}

// Sets up a client on a fake transport; the returned pointer stays owned by the client.
FakeTransport* attach(TestClient& client)
{
	auto transport = std::make_unique<FakeTransport>();
	FakeTransport* fake = transport.get();
	CHECK(client.setTransport(std::move(transport)));
	CHECK(client.networkInitialized);
	return fake;
}

}

int main()
{
	{
		// Normal order: connect, then the server's id; requests go through the transport.
		TestClient client;
		FakeTransport* t = attach(client);
		CHECK(client.requestConnect("room.example"));
		CHECK(t->openedHost == "room.example" && t->openedPort == 4242);
		CHECK(client.requestConnect("room.example", 5000));
		CHECK(t->openedPort == 5000);

		client.sendToServer(2, "before"); // not connected: nothing goes out
		CHECK(t->sent.empty());

		t->up();
		t->deliver(connectPacket(42));
		CHECK(client.connects == 1);
		CHECK(client.idSet);
		CHECK(client.getID() == 42);

		client.sendToServer(2, "user|hash");
		CHECK(t->sent.size() == 1);
		Bytes expected { PT_MESSERVER };
		put32(expected, 42);
		expected.push_back(2);
		putString(expected, "user|hash");
		CHECK(!t->sent.empty() && t->sent.back() == expected);

		// Join reply: ok, channel, description, 2 peers.
		Bytes join { PT_REQUESTJOINCHANNEL, 1 };
		putString(join, "PVSL0032Main");
		putString(join, "lobby");
		put32(join, 2);
		put32(join, 42);
		putString(join, "me");
		join.push_back(0);
		put32(join, 7);
		putString(join, "friend");
		join.push_back(0);
		t->deliver(join);
		CHECK(client.joined == 1);
		CHECK(client.channelManager.channelExists("PVSL0032Main"));

		// A relayed chat message from peer 7.
		Bytes chat { PT_MESCHANNEL };
		put32(chat, 7);
		chat.push_back(0);
		putString(chat, "PVSL0032Main");
		putString(chat, "hello");
		t->deliver(chat);
		CHECK(client.channelMessages == 1);
		CHECK(client.currentString == "hello" && client.currentPVS_PeerName == "friend");

		// A raw message keeps its own copy of exactly `length` bytes.
		Bytes raw { PT_RAWMESCHANNEL };
		put32(raw, 7);
		raw.push_back(0);
		putString(raw, "PVSL0032Main");
		put32(raw, 3);
		raw.insert(raw.end(), { 'a', 'b', 'c' });
		t->deliver(raw);
		CHECK(client.raw == 1 && client.currentRaw == "abc");
		// A length past the end of the packet is refused.
		Bytes shortRaw { PT_RAWMESCHANNEL };
		put32(shortRaw, 7);
		shortRaw.push_back(0);
		putString(shortRaw, "PVSL0032Main");
		put32(shortRaw, 100);
		shortRaw.insert(shortRaw.end(), { 'x' });
		t->deliver(shortRaw);
		CHECK(client.raw == 1);

		client.requestDisconnect();
		CHECK(t->closes == 1);
		CHECK(client.disconnects == 1);
		CHECK(!client.connected);
		CHECK(!client.channelManager.channelExists("PVSL0032Main"));
	}
	{
		// A client destroyed while it is still in a channel frees the channel and its peers
		// (LeakSanitizer reports them otherwise).
		TestClient client;
		FakeTransport* t = attach(client);
		t->up();
		t->deliver(connectPacket(42));
		Bytes join { PT_REQUESTJOINCHANNEL, 1 };
		putString(join, "PVSL0032Main");
		putString(join, "lobby");
		put32(join, 2);
		put32(join, 42);
		putString(join, "me");
		join.push_back(0);
		put32(join, 7);
		putString(join, "friend");
		join.push_back(0);
		t->deliver(join);
		CHECK(client.joined == 1);
		CHECK(client.channelManager.globalChannelList.size() == 1);
	}
	{
		// PT_CONNECT after the disconnect cleared the peer data.
		TestClient client;
		FakeTransport* t = attach(client);
		t->up();
		t->down();
		CHECK(client.disconnects == 1);
		CHECK(client.getPVS_Peer() == nullptr);
		t->deliver(connectPacket(42));
		CHECK(client.connects == 0);
		CHECK(!client.idSet);
		CHECK(client.getID() == 0);
	}
	{
		// PT_CONNECT before any connection.
		TestClient client;
		FakeTransport* t = attach(client);
		t->deliver(connectPacket(7));
		CHECK(client.connects == 0);
		CHECK(!client.idSet);
	}
	{
		// A transport that cannot start leaves the client uninitialized and inert.
		TestClient client;
		auto transport = std::make_unique<FakeTransport>();
		transport->initResult = false;
		CHECK(!client.setTransport(std::move(transport)));
		CHECK(!client.networkInitialized);
		CHECK(!client.requestConnect("room.example"));
	}
	{
		// The default transport is ENet; it initializes without a network.
		TestClient client;
		CHECK(client.initNetwork());
		CHECK(client.getTransport() != nullptr && client.getTransport()->defaultPort() == 2424);
	}
	TEST_MAIN_END();
}
