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

static void testWriterRoundTrip()
{
	// The writer used to store through a misaligned T*; values must round-trip big-endian.
	packetWriter pw(1 + 4 + 2 + 4);
	CHECK(pw.writeValue(static_cast<unsigned char>(7)));
	CHECK(pw.writeValue(static_cast<unsigned int>(0x01020304)));
	CHECK(pw.writeValue(static_cast<unsigned short>(0x0506)));
	CHECK(pw.writeValue(static_cast<int>(-2)));
	CHECK(!pw.writeValue(static_cast<unsigned char>(1))); // full
	const std::string bytes(pw.getArray(), static_cast<size_t>(pw.getLength()));
	CHECK(bytes == std::string("\x07\x01\x02\x03\x04\x05\x06\xff\xff\xff\xfe", 11));

	ENetPacket* p = makePacket(bytes);
	packetReader pr(p);
	unsigned char a = 0;
	unsigned int b = 0;
	unsigned short c = 0;
	int d = 0;
	CHECK(pr.getValue(a) && pr.getValue(b) && pr.getValue(c) && pr.getValue(d));
	CHECK(a == 7 && b == 0x01020304 && c == 0x0506 && d == -2);
	CHECK(pr.getChars(1) == nullptr);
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
	testWriterRoundTrip();
	enet_deinitialize();
	TEST_MAIN_END();
}
