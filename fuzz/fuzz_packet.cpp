// Fuzzes the PVS_ENet packet reader with arbitrary packet bytes.

#include "../PVS_ENet/PVS_Packet.h"

#include <cstddef>
#include <cstdint>
#include <enet/enet.h>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	ENetPacket* packet = enet_packet_create(data, size, 0);
	if (!packet) {
		return 0;
	}
	packetReader pr(packet);
	// Read the way PVS_Client does: a type byte then a mix of ints and strings, until it fails.
	unsigned char type = 0;
	unsigned int value = 0;
	unsigned short shortValue = 0;
	std::string str;
	if (pr.getValue(type)) {
		for (int i = 0; i < 64; i++) {
			bool ok = false;
			switch ((type + i) % 3) {
			case 0: ok = pr.getValue(value); break;
			case 1: ok = pr.getString(str); break;
			default: ok = pr.getValue(shortValue); break;
			}
			if (!ok) {
				break;
			}
			if (pr.ppos > packet->dataLength) {
				__builtin_trap();
			}
		}
	}
	enet_packet_destroy(packet);
	return 0;
}
