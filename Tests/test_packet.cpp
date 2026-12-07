// Regression tests for PVS_ENet packet reading with real ENet packets.

#include "../PVS_ENet/PVS_Packet.h"
#include "check.h"

#include <enet/enet.h>
#include <string>

static ENetPacket* makePacket(const std::string& bytes)
{
	return enet_packet_create(bytes.data(), bytes.size(), 0);
}

static void testStringNeedsTerminator()
{
	// Old getString() called strlen() before checking for a terminator and read past the end.
	ENetPacket* p = makePacket(std::string("abc", 3));
	packetReader pr(p);
	std::string s;
	CHECK(!pr.getString(s));
	CHECK(pr.ppos == 0);
	enet_packet_destroy(p);
}

static void testStringOk()
{
	ENetPacket* p = makePacket(std::string("abc\0de\0", 7));
	packetReader pr(p);
	std::string s;
	CHECK(pr.getString(s) && s == "abc");
	CHECK(pr.getString(s) && s == "de");
	CHECK(!pr.getString(s));
	enet_packet_destroy(p);
}

static void testValueBounds()
{
	ENetPacket* p = makePacket(std::string("\x01\x00\x00\x00\x02\x09", 6));
	packetReader pr(p);
	unsigned char type = 0;
	unsigned int value = 0;
	CHECK(pr.getValue(type) && type == 1);
	CHECK(pr.getValue(value) && value == 2); // big-endian on the wire
	CHECK(pr.getValue(type) && type == 9);
	CHECK(!pr.getValue(type));
	enet_packet_destroy(p);

	ENetPacket* shortPacket = makePacket(std::string("\x00\x01", 2));
	packetReader pr2(shortPacket);
	CHECK(!pr2.getValue(value));
	CHECK(pr2.ppos == 0);
	enet_packet_destroy(shortPacket);
}

static void testUnalignedRead()
{
	// getValue used to dereference a misaligned int pointer.
	ENetPacket* p = makePacket(std::string("\x07\x00\x00\x01\x00", 5));
	packetReader pr(p);
	unsigned char type = 0;
	unsigned int value = 0;
	CHECK(pr.getValue(type) && type == 7);
	CHECK(pr.getValue(value) && value == 256);
	enet_packet_destroy(p);
}

int main()
{
	if (enet_initialize() != 0) {
		return 1;
	}
	testStringNeedsTerminator();
	testStringOk();
	testValueBounds();
	testUnalignedRead();
	enet_deinitialize();
	TEST_MAIN_END();
}
