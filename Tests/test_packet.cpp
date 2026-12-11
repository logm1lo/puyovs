// Regression tests for PVS_ENet packet reading.

#include "../PVS_ENet/PVS_Packet.h"
#include "check.h"

#include <string>

static const unsigned char* u(const std::string& bytes)
{
	return reinterpret_cast<const unsigned char*>(bytes.data());
}

static void testStringNeedsTerminator()
{
	// Old getString() called strlen() before checking for a terminator and read past the end.
	const std::string p = std::string("abc", 3);
	packetReader pr(u(p), p.size());
	std::string s;
	CHECK(!pr.getString(s));
	CHECK(pr.ppos == 0);
}

static void testStringOk()
{
	const std::string p = std::string("abc\0de\0", 7);
	packetReader pr(u(p), p.size());
	std::string s;
	CHECK(pr.getString(s) && s == "abc");
	CHECK(pr.getString(s) && s == "de");
	CHECK(!pr.getString(s));
}

static void testValueBounds()
{
	const std::string p = std::string("\x01\x00\x00\x00\x02\x09", 6);
	packetReader pr(u(p), p.size());
	unsigned char type = 0;
	unsigned int value = 0;
	CHECK(pr.getValue(type) && type == 1);
	CHECK(pr.getValue(value) && value == 2); // big-endian on the wire
	CHECK(pr.getValue(type) && type == 9);
	CHECK(!pr.getValue(type));

	const std::string shortPacket = std::string("\x00\x01", 2);
	packetReader pr2(u(shortPacket), shortPacket.size());
	CHECK(!pr2.getValue(value));
	CHECK(pr2.ppos == 0);
}

static void testUnalignedRead()
{
	// getValue used to dereference a misaligned int pointer.
	const std::string p = std::string("\x07\x00\x00\x01\x00", 5);
	packetReader pr(u(p), p.size());
	unsigned char type = 0;
	unsigned int value = 0;
	CHECK(pr.getValue(type) && type == 7);
	CHECK(pr.getValue(value) && value == 256);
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

	const std::string p = bytes;
	packetReader pr(u(p), p.size());
	unsigned char a = 0;
	unsigned int b = 0;
	unsigned short c = 0;
	int d = 0;
	CHECK(pr.getValue(a) && pr.getValue(b) && pr.getValue(c) && pr.getValue(d));
	CHECK(a == 7 && b == 0x01020304 && c == 0x0506 && d == -2);
	CHECK(pr.getChars(1) == nullptr);
}

static void testByteOrder()
{
	// pvs_htons/htonl no longer come from ENet; they must give big-endian bytes on any host.
	const unsigned int l = pvs_htonl(0x0A0B0C0Du);
	const unsigned short s = pvs_htons(0x0A0Bu);
	unsigned char lb[4];
	unsigned char sb[2];
	memcpy(lb, &l, 4);
	memcpy(sb, &s, 2);
	CHECK(lb[0] == 0x0A && lb[1] == 0x0B && lb[2] == 0x0C && lb[3] == 0x0D);
	CHECK(sb[0] == 0x0A && sb[1] == 0x0B);
	CHECK(pvs_htonl(pvs_htonl(0x12345678u)) == 0x12345678u);
	packetReader none(nullptr, 5);
	std::string str;
	CHECK(!none.getString(str) && none.getChars(0) == nullptr);
}

int main()
{
	testStringNeedsTerminator();
	testStringOk();
	testValueBounds();
	testUnalignedRead();
	testWriterRoundTrip();
	testByteOrder();
	TEST_MAIN_END();
}
