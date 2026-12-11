// ENet used to allocate a fragmented packet of up to 1 GiB as soon as its first fragment
// arrived and abort() if that failed. With pvs::applyHostLimits() a peer can no longer make us
// accept a packet larger than pvs::kMaxPacketSize; normal packets still arrive.
//
// Also: PVS_Client over its default ENet transport against a bare ENet server on loopback.

#include "../PVS_ENet/PVS_Client.h"
#include "../PVS_ENet/PVS_Limits.h"
#include "check.h"

#include <cstring>
#include <enet/enet.h>
#include <vector>

namespace {

struct Loopback {
	ENetHost* server = nullptr;
	ENetHost* client = nullptr;
	ENetPeer* toServer = nullptr;
	ENetPeer* toClient = nullptr;
	size_t received = 0;
	bool receivedBig = false;
	bool serverSawDisconnect = false;

	bool open()
	{
		ENetAddress bind {};
		bind.host = ENET_HOST_ANY;
		enet_address_set_host_ip(&bind, "127.0.0.1");
		bind.port = 0; // any free port
		server = enet_host_create(&bind, 4, 2, 0, 0);
		client = enet_host_create(nullptr, 1, 2, 0, 0);
		if (!server || !client)
			return false;
		pvs::applyHostLimits(server);

		ENetAddress actual {};
		if (enet_socket_get_address(server->socket, &actual) != 0)
			return false;
		enet_address_set_host_ip(&actual, "127.0.0.1");
		toServer = enet_host_connect(client, &actual, 2, 0);
		return toServer && pump([this] { return toClient != nullptr; });
	}

	template <class Done>
	bool pump(Done done, int rounds = 400)
	{
		for (int i = 0; i < rounds && !done(); i++) {
			ENetEvent ev;
			while (enet_host_service(client, &ev, 0) > 0) {
				if (ev.type == ENET_EVENT_TYPE_RECEIVE)
					enet_packet_destroy(ev.packet);
			}
			while (enet_host_service(server, &ev, 5) > 0) {
				if (ev.type == ENET_EVENT_TYPE_CONNECT)
					toClient = ev.peer;
				else if (ev.type == ENET_EVENT_TYPE_DISCONNECT)
					serverSawDisconnect = true;
				else if (ev.type == ENET_EVENT_TYPE_RECEIVE) {
					received++;
					if (ev.packet->dataLength > pvs::kMaxPacketSize)
						receivedBig = true;
					enet_packet_destroy(ev.packet);
				}
			}
		}
		return done();
	}

	~Loopback()
	{
		if (client)
			enet_host_destroy(client);
		if (server)
			enet_host_destroy(server);
	}
};

struct CountingClient final : PVS_Client {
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

void clientOverEnet()
{
	ENetAddress bind {};
	enet_address_set_host_ip(&bind, "127.0.0.1");
	bind.port = 0;
	ENetHost* server = enet_host_create(&bind, 4, 10, 0, 0);
	CHECK(server != nullptr);
	if (!server)
		return;
	ENetAddress actual {};
	CHECK(enet_socket_get_address(server->socket, &actual) == 0);

	CountingClient client;
	CHECK(client.initNetwork());
	CHECK(client.requestConnect("127.0.0.1", actual.port));

	ENetPeer* peer = nullptr;
	std::vector<unsigned char> got;
	bool serverSawDisconnect = false;
	auto pump = [&](auto done) {
		for (int i = 0; i < 400 && !done(); i++) {
			client.checkEvent();
			ENetEvent ev;
			while (enet_host_service(server, &ev, 5) > 0) {
				if (ev.type == ENET_EVENT_TYPE_CONNECT) {
					peer = ev.peer;
					// The server's first packet: PT_CONNECT with the client's id.
					const unsigned char hello[] = { PT_CONNECT, 0, 0, 0, 5 };
					ENetPacket* p = enet_packet_create(hello, sizeof hello, ENET_PACKET_FLAG_RELIABLE);
					if (p && enet_peer_send(peer, 0, p) != 0)
						enet_packet_destroy(p);
				} else if (ev.type == ENET_EVENT_TYPE_RECEIVE) {
					got.assign(ev.packet->data, ev.packet->data + ev.packet->dataLength);
					enet_packet_destroy(ev.packet);
				} else if (ev.type == ENET_EVENT_TYPE_DISCONNECT) {
					serverSawDisconnect = true;
				}
			}
		}
		return done();
	};

	CHECK(pump([&] { return client.connects == 1; }));
	CHECK(client.getID() == 5);
	client.sendToServer(8, "");
	CHECK(pump([&] { return !got.empty(); }));
	const std::vector<unsigned char> motd { PT_MESSERVER, 0, 0, 0, 5, 8, 0 };
	CHECK(got == motd);

	// requestDisconnect() blocks while ENet says goodbye, so the server side is serviced after.
	client.requestDisconnect();
	CHECK(client.disconnects == 1);
	CHECK(!client.connected);
	CHECK(pump([&] { return serverSawDisconnect; }));
	enet_host_destroy(server);
}

bool send(ENetPeer* peer, size_t size)
{
	std::vector<unsigned char> data(size, 0x5A);
	ENetPacket* p = enet_packet_create(data.data(), data.size(), ENET_PACKET_FLAG_RELIABLE);
	return p && enet_peer_send(peer, 0, p) == 0;
}

}

int main()
{
	CHECK(pvs::initializeEnet());
	{
		Loopback lb;
		CHECK(lb.open());
		if (lb.toClient) {
			// A normal message, then a few KiB (fragmented), both delivered.
			CHECK(send(lb.toServer, 64));
			CHECK(send(lb.toServer, 8000));
			CHECK(lb.pump([&] { return lb.received >= 2; }));

			// 2 MiB: over the limit. Must never be delivered.
			CHECK(send(lb.toServer, 2 * 1024 * 1024));
			lb.pump([&] { return lb.receivedBig || lb.serverSawDisconnect; }, 600);
			CHECK(!lb.receivedBig);
		}
	}
	clientOverEnet();
	enet_deinitialize();
	TEST_MAIN_END();
}
