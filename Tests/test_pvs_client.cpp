// PVS_Client handles what the server sends. A PT_CONNECT that arrives once the peer data is gone
// (after a disconnect) used to write the id through a null pointer, so a server could crash the
// client.

#include "../PVS_ENet/PVS_Client.h"
#include "check.h"

#include <enet/enet.h>
#include <vector>

namespace {

struct TestClient final : PVS_Client {
	using PVS_Client::connect;
	using PVS_Client::disconnect;
	using PVS_Client::receive;

	int connects = 0;
	int disconnects = 0;

	void onConnect() override { ++connects; }
	void onDisconnect() override { ++disconnects; }
	void onNameSet() override { }
	void onNameDenied() override { }
	void onChannelJoined() override { }
	void onChannelDenied() override { }
	void onChannelLeft() override { }
	void onGetPeerList(std::vector<std::string>*) override { }
	void onGetChannelList(std::vector<std::string>*, std::vector<std::string>*) override { }
	void onMessageServer() override { }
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

// Delivers {PT_CONNECT, id} the way checkEvent() would.
void receiveConnect(TestClient& client, ENetPeer& peer, unsigned int id)
{
	// Values go over the wire in network byte order.
	const unsigned char bytes[] = { PT_CONNECT, static_cast<unsigned char>(id >> 24), static_cast<unsigned char>(id >> 16),
		static_cast<unsigned char>(id >> 8), static_cast<unsigned char>(id) };
	ENetPacket* packet = enet_packet_create(bytes, sizeof bytes, ENET_PACKET_FLAG_RELIABLE);
	CHECK(packet != nullptr);
	if (!packet)
		return;
	ENetEvent event {};
	event.type = ENET_EVENT_TYPE_RECEIVE;
	event.peer = &peer;
	event.packet = packet;
	client.receive(event);
	enet_packet_destroy(packet);
}

}

int main()
{
	{
		// Normal order: connect, then the server's id.
		TestClient client;
		ENetPeer peer {};
		ENetEvent event {};
		event.type = ENET_EVENT_TYPE_CONNECT;
		event.peer = &peer;
		client.connect(event);
		receiveConnect(client, peer, 42);
		CHECK(client.connects == 1);
		CHECK(client.idSet);
		CHECK(client.getPVS_Peer() != nullptr && client.getPVS_Peer()->id == 42);
		client.disconnect();
		CHECK(client.disconnects == 1);
	}
	{
		// PT_CONNECT after the disconnect cleared the peer data.
		TestClient client;
		ENetPeer peer {};
		ENetEvent event {};
		event.type = ENET_EVENT_TYPE_CONNECT;
		event.peer = &peer;
		client.connect(event);
		client.disconnect();
		CHECK(client.getPVS_Peer() == nullptr);
		receiveConnect(client, peer, 42);
		CHECK(client.connects == 0);
		CHECK(!client.idSet);
		CHECK(client.getID() == 0);
	}
	{
		// PT_CONNECT before any connection.
		TestClient client;
		ENetPeer peer {};
		receiveConnect(client, peer, 7);
		CHECK(client.connects == 0);
		CHECK(!client.idSet);
	}
	TEST_MAIN_END();
}
