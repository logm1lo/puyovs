// Fuzzes the private room server with packet sequences from several connections.
//
// Input: records of [connection byte][length byte][that many packet bytes]. Connection 0..4;
// a byte with the high bit set instead opens, closes or ticks. Four players are logged in and
// named first, so the fuzzer starts inside the room protocol.

#include "../PvsServer/RoomServer.h"
#include "../PVS_ENet/PVS_Packet.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

struct Sink final : pvs::room::RoomServer::Output {
	std::size_t bytes = 0;
	void send(pvs::room::ConnId, const unsigned char*, std::size_t size) override { bytes += size; }
	void close(pvs::room::ConnId) override { }
};

std::vector<unsigned char> serverMessage(unsigned char sub, const std::string& text)
{
	std::vector<unsigned char> b { PT_MESSERVER, 0, 0, 0, 0, sub };
	b.insert(b.end(), text.begin(), text.end());
	b.push_back(0);
	return b;
}

std::vector<unsigned char> namePacket(const std::string& name)
{
	std::vector<unsigned char> b { PT_NAME, 0, 0, 0, 0 };
	b.insert(b.end(), name.begin(), name.end());
	b.push_back(0);
	return b;
}

}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	Sink sink;
	pvs::room::RoomConfig config;
	config.maxPeers = 6;
	config.maxChannels = 8;
	config.evictionSeed = 1; // reproducible runs
	pvs::room::RoomServer server(config, sink);
	std::int64_t now = 1000;

	const char* const names[] = { "alice", "bob_1", "carol", "dave-" };
	for (pvs::room::ConnId c = 1; c <= 4; ++c) {
		server.opened(c, "10.0.0." + std::to_string(c), now, "10.0.0");
		const auto login = serverMessage(2, std::string(names[c - 1]) + "|x");
		server.received(c, login.data(), login.size(), now);
		const auto name = namePacket(names[c - 1]);
		server.received(c, name.data(), name.size(), now);
	}

	size_t pos = 0;
	while (pos + 2 <= size) {
		const unsigned char op = data[pos];
		const size_t length = data[pos + 1];
		pos += 2;
		const pvs::room::ConnId conn = (op & 0x07) + 1;
		now += op >> 4;
		if (op & 0x80) {
			switch (op & 0x18) {
			case 0x00: server.opened(conn, "10.0.1." + std::to_string(length & 7), now, "10.0." + std::to_string(length >> 6)); break;
			case 0x08: server.closed(conn); break;
			default: server.tick(now); break;
			}
			continue;
		}
		const size_t take = length < size - pos ? length : size - pos;
		server.received(conn, data + pos, take, now);
		pos += take;
	}
	if (server.peerCount() > config.maxPeers + config.maxPendingLogins || server.channelCount() > config.maxChannels)
		__builtin_trap();
	return 0;
}
