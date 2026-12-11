// The private room server's protocol, packet by packet, without sockets. Several cases guard
// against bugs of the reference PVS_Server: it took the sender from the id written in the packet
// (H1 in docs/security/network-findings.md), crashed on PT_NAME with an unknown id, let anyone
// change any room's description or status, and answered joins with a stale description.

#include "../PvsServer/FrameCodec.h"
#include "../PvsServer/RoomServer.h"
#include "../PVS_ENet/PVS_Packet.h"
#include "check.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

using pvs::room::ConnId;
using pvs::room::RoomConfig;
using pvs::room::RoomServer;
using Bytes = std::vector<unsigned char>;

namespace {

// md5("secret")
const char* const kSecretMd5 = "5ebe2294ecd0e0f08eab7690d2a6ee69"; // gitleaks:allow (test fixture, not a credential)

struct Recorder final : RoomServer::Output {
	std::vector<std::pair<ConnId, Bytes>> sent;
	std::set<ConnId> closedConns;

	void send(ConnId conn, const unsigned char* data, std::size_t size) override { sent.emplace_back(conn, Bytes(data, data + size)); }
	void close(ConnId conn) override { closedConns.insert(conn); }

	std::vector<Bytes> to(ConnId conn) const
	{
		std::vector<Bytes> out;
		for (const auto& [c, b] : sent) {
			if (c == conn)
				out.push_back(b);
		}
		return out;
	}
	void clear() { sent.clear(); }
};

struct Packet {
	Bytes b;
	explicit Packet(unsigned char type, bool withId = true, unsigned int id = 0)
	{
		b.push_back(type);
		if (withId)
			u32(id);
	}
	Packet& u8(unsigned char v)
	{
		b.push_back(v);
		return *this;
	}
	Packet& u32(unsigned int v)
	{
		for (int shift = 24; shift >= 0; shift -= 8)
			b.push_back(static_cast<unsigned char>(v >> shift));
		return *this;
	}
	Packet& str(const std::string& s)
	{
		b.insert(b.end(), s.begin(), s.end());
		b.push_back(0);
		return *this;
	}
};

// Reads a packet from its own copy of the bytes.
struct Parsed {
	Bytes bytes;
	unsigned char type = 0;
	packetReader pr;
	explicit Parsed(const Bytes& b)
		: bytes(b)
		, pr(bytes.data(), bytes.size())
	{
		pr.getValue(type);
	}
	unsigned int u32()
	{
		unsigned int v = 0;
		pr.getValue(v);
		return v;
	}
	unsigned char u8()
	{
		unsigned char v = 0;
		pr.getValue(v);
		return v;
	}
	std::string str()
	{
		std::string s;
		pr.getString(s);
		return s;
	}
};

struct Room {
	Recorder out;
	RoomServer server;
	std::int64_t now = 1000;

	explicit Room(RoomConfig config = {})
		: server(config, out)
	{
	}

	void open(ConnId c, const std::string& address = "10.0.0.1", const std::string& group = {}) { server.opened(c, address, now, group.empty() ? address : group); }
	void send(ConnId c, const Packet& p) { server.received(c, p.b.data(), p.b.size(), now); }
	void serverMessage(ConnId c, unsigned char sub, const std::string& text, unsigned int id = 0)
	{
		send(c, Packet(PT_MESSERVER, true, id).u8(sub).str(text));
	}
	void login(ConnId c, const std::string& user, const std::string& hash = kSecretMd5) { serverMessage(c, 2, user + "|" + hash); }
	void name(ConnId c, const std::string& n) { send(c, Packet(PT_NAME).str(n)); }
	void create(ConnId c, const std::string& ch, const std::string& desc = "", unsigned char status = 0)
	{
		send(c, Packet(PT_REQUESTNEWCHANNEL).str(ch).str(desc).u8(status).u8(0).u8(1));
	}
	// Opens, logs in and names a player.
	void player(ConnId c, const std::string& n, const std::string& address = "10.0.0.1")
	{
		open(c, address);
		login(c, n);
		name(c, n);
	}

	// The last server message (PT_MESSERVER) sent to c on subchannel sub, or "<none>".
	std::string lastServerText(ConnId c, unsigned char sub) const
	{
		std::string text = "<none>";
		for (const Bytes& b : out.to(c)) {
			Parsed p(b);
			if (p.type == PT_MESSERVER && p.u8() == sub)
				text = p.str();
		}
		return text;
	}
	int count(ConnId c, unsigned char type) const
	{
		const auto packets = out.to(c);
		return static_cast<int>(std::count_if(packets.begin(), packets.end(), [&](const Bytes& b) { return !b.empty() && b[0] == type; }));
	}
	Bytes last(ConnId c, unsigned char type) const
	{
		Bytes found;
		for (const Bytes& b : out.to(c)) {
			if (!b.empty() && b[0] == type)
				found = b;
		}
		return found;
	}
};

RoomConfig withPassword()
{
	RoomConfig config;
	config.passwordMd5Hex = kSecretMd5;
	return config;
}

void ids_and_login()
{
	Room r(withPassword());
	r.open(1);
	r.open(2, "10.0.0.2");
	Parsed a(r.out.to(1).at(0));
	Parsed b(r.out.to(2).at(0));
	CHECK(a.type == PT_CONNECT && a.u32() == 1);
	CHECK(b.type == PT_CONNECT && b.u32() == 2);

	// Nothing but login before login: no name, no rooms, no channel list.
	r.name(1, "alice");
	r.create(1, "PVSL0032Main");
	r.send(1, Packet(PT_CHANNELLIST));
	CHECK(r.count(1, PT_NAME) == 0 && r.count(1, PT_REQUESTJOINCHANNEL) == 0 && r.count(1, PT_CHANNELLIST) == 0);
	CHECK(!r.server.hasChannel("PVSL0032Main"));
	r.serverMessage(1, 8, "");
	CHECK(r.lastServerText(1, 8) == "<none>");

	r.login(1, "bad name!");
	CHECK(r.lastServerText(1, 2) == "namefail");
	r.serverMessage(1, 3, "alice|x");
	CHECK(r.lastServerText(1, 3) == "countfail");

	// Upper-case hex is accepted too; the client sends lower case.
	r.login(1, "alice", "5EBE2294ECD0E0F08EAB7690D2A6EE69");
	CHECK(r.lastServerText(1, 2) == "ok:0");
	CHECK(r.count(1, PT_CHANNELLIST) == 1);
	r.serverMessage(1, 8, "");
	CHECK(r.lastServerText(1, 8).find("Private room") == 0);
	r.serverMessage(1, 11, "getrankedcount|32");
	CHECK(r.lastServerText(1, 11) == "x|0|0");
	r.serverMessage(1, 9, "new|32|0");
	CHECK(r.lastServerText(1, 9) == "empty");
	r.serverMessage(1, 6, "newadmin|bob");
	CHECK(r.lastServerText(1, 6) == "Not available on a private room.");
	r.serverMessage(1, 1, "bob");
	CHECK(r.lastServerText(1, 1) == "bob\nNot available on a private room.");
	r.serverMessage(1, 1, "<script>");
	CHECK(r.lastServerText(1, 1) == "bob\nNot available on a private room.");
}

void wrong_password()
{
	Room r(withPassword());
	r.open(1);
	r.login(1, "alice", "00000000000000000000000000000000");
	r.login(1, "alice", "not even hex");
	CHECK(r.lastServerText(1, 2) == "passfail");
	CHECK(r.out.closedConns.empty());
	r.login(1, "alice", "");
	CHECK(r.out.closedConns.count(1) == 1);
	CHECK(r.server.peerCount() == 0);
	r.server.closed(1); // the host reports it later: ignored

	// Ten failures from one address within the window: that address waits.
	Room s(withPassword());
	for (ConnId c = 1; c <= 4; ++c) {
		s.open(c, "192.168.1.9");
		for (int i = 0; i < 3; ++i)
			s.login(c, "alice", "00000000000000000000000000000000");
	}
	CHECK(s.lastServerText(4, 2) == "tempBanned|600");
	s.open(5, "192.168.1.9");
	s.login(5, "alice");
	CHECK(s.lastServerText(5, 2) == "tempBanned|600");
	s.open(6, "192.168.1.10");
	s.login(6, "alice");
	CHECK(s.lastServerText(6, 2) == "ok:0");
	// After the window it is allowed again.
	s.now += 11 * 60 * 1000;
	s.open(7, "192.168.1.9");
	s.login(7, "carol");
	CHECK(s.lastServerText(7, 2) == "ok:0");

	// No password configured: anything goes.
	Room open;
	open.open(1);
	open.login(1, "alice", "whatever");
	CHECK(open.lastServerText(1, 2) == "ok:0");
}

void names()
{
	Room r;
	r.open(1);
	r.login(1, "alice");
	r.name(1, "mallory"); // not the login name
	CHECK(Parsed(r.last(1, PT_NAME)).u8() == 0);
	r.name(1, "alice");
	Parsed ok(r.last(1, PT_NAME));
	CHECK(ok.u8() == 1 && ok.str() == "alice");
	r.name(1, "alice_"); // no renaming once set
	CHECK(Parsed(r.last(1, PT_NAME)).u8() == 0);

	// A second "alice" gets the name refused, and the client's retry with '_' works.
	r.open(2);
	r.login(2, "Alice");
	r.name(2, "Alice");
	CHECK(Parsed(r.last(2, PT_NAME)).u8() == 0);
	r.name(2, "Alice_");
	CHECK(Parsed(r.last(2, PT_NAME)).u8() == 1);
	r.open(3);
	r.login(3, "alice");
	r.name(3, "alice____"); // four: more than the client ever adds
	CHECK(Parsed(r.last(3, PT_NAME)).u8() == 0);

	CHECK(RoomServer::isValidName("abc") && RoomServer::isValidName("A-b_9") && RoomServer::isValidName("sixteen_chars_ok"));
	CHECK(!RoomServer::isValidName("ab") && !RoomServer::isValidName("seventeen_chars__") && !RoomServer::isValidName("a b")
		&& !RoomServer::isValidName("a|bc") && !RoomServer::isValidName("caf\xc3\xa9"));
}

void channels_and_relay()
{
	Room r;
	r.player(1, "alice");
	r.player(2, "bob");
	r.player(3, "carol");
	r.out.clear();

	r.create(1, "PVSL0032Main", "lobby");
	CHECK(r.count(2, PT_NEWCHANNEL) == 1 && r.count(3, PT_NEWCHANNEL) == 1);
	Parsed j1(r.last(1, PT_REQUESTJOINCHANNEL));
	CHECK(j1.u8() == 1 && j1.str() == "PVSL0032Main" && j1.str() == "lobby" && j1.u32() == 1);
	CHECK(j1.u32() == 1 && j1.str() == "alice");

	// Creating an existing room joins it, with the room's own description.
	r.create(2, "PVSL0032Main", "something else", 0);
	Parsed j2(r.last(2, PT_REQUESTJOINCHANNEL));
	CHECK(j2.u8() == 1 && j2.str() == "PVSL0032Main" && j2.str() == "lobby" && j2.u32() == 2);
	CHECK(r.count(1, PT_PEERJOINCHANNEL) == 1);
	// Joining twice is refused.
	r.send(2, Packet(PT_REQUESTJOINCHANNEL).str("PVSL0032Main").u8(0));
	CHECK(Parsed(r.last(2, PT_REQUESTJOINCHANNEL)).u8() == 0);
	r.send(3, Packet(PT_REQUESTJOINCHANNEL).str("PVSL0032Nope").u8(0));
	CHECK(Parsed(r.last(3, PT_REQUESTJOINCHANNEL)).u8() == 0);
	r.out.clear();

	// bob writes alice's id into the packet: it is relayed as bob's, to alice only.
	r.send(2, Packet(PT_MESCHANNEL, true, 1).u8(0).str("PVSL0032Main").str("hi"));
	CHECK(r.out.to(2).empty() && r.out.to(3).empty());
	Parsed m(r.last(1, PT_MESCHANNEL));
	CHECK(m.u32() == 2 && m.u8() == 0 && m.str() == "PVSL0032Main" && m.str() == "hi");

	// carol is not a member: her messages go nowhere.
	r.out.clear();
	r.send(3, Packet(PT_MESCHANNEL, true, 1).u8(0).str("PVSL0032Main").str("spam"));
	r.send(3, Packet(PT_MESCHANNELPEER, true, 1).u8(1).u32(1).str("PVSL0032Main").str("spam"));
	CHECK(r.out.sent.empty());

	// To one member; not to a non-member, not to oneself.
	r.send(1, Packet(PT_MESCHANNELPEER).u8(1).u32(2).str("PVSL0032Main").str("room|rules"));
	Parsed pm(r.last(2, PT_MESCHANNELPEER));
	CHECK(pm.u32() == 1 && pm.u8() == 1 && pm.str() == "PVSL0032Main" && pm.str() == "room|rules");
	r.out.clear();
	r.send(1, Packet(PT_MESCHANNELPEER).u8(1).u32(3).str("PVSL0032Main").str("x"));
	r.send(1, Packet(PT_MESCHANNELPEER).u8(1).u32(1).str("PVSL0032Main").str("x"));
	CHECK(r.out.sent.empty());

	// Descriptions: members only, then to everyone logged in.
	r.send(3, Packet(PT_CHANGEDESCRIPTION, false).str("PVSL0032Main").str("hijacked"));
	CHECK(r.out.sent.empty());
	r.send(1, Packet(PT_CHANGEDESCRIPTION, false).str("PVSL0032Main").str("type:friendly"));
	CHECK(r.count(1, PT_CHANGEDESCRIPTION) == 1 && r.count(2, PT_CHANGEDESCRIPTION) == 1 && r.count(3, PT_CHANGEDESCRIPTION) == 1);
	r.send(3, Packet(PT_REQUESTJOINCHANNEL).str("PVSL0032Main").u8(2));
	Parsed j3(r.last(3, PT_REQUESTJOINCHANNEL));
	CHECK(j3.u8() == 1 && j3.str() == "PVSL0032Main" && j3.str() == "type:friendly" && j3.u32() == 3);
	r.out.clear();

	// Status: a member's change goes to all members, the sender included, with its own id.
	r.send(2, Packet(PT_CHANGESTATUS, true, 1).str("PVSL0032Main").u8(1));
	for (ConnId c : { 1, 2, 3 }) {
		Parsed st(r.last(c, PT_CHANGESTATUS));
		CHECK(st.u32() == 2 && st.str() == "PVSL0032Main" && st.u8() == 1 && st.u8() == 0);
	}
	r.out.clear();
	r.send(2, Packet(PT_CHANGESTATUS).str("PVSL0032Other").u8(1));
	CHECK(r.out.sent.empty());

	// Leaving: others are told; a leave without membership does nothing.
	r.send(3, Packet(PT_REQUESTLEAVECHANNEL).str("PVSL0032Main"));
	Parsed left(r.last(1, PT_PEERJOINCHANNEL));
	CHECK(left.u8() == 0 && left.str() == "PVSL0032Main" && left.u32() == 3);
	r.out.clear();
	r.send(3, Packet(PT_REQUESTLEAVECHANNEL).str("PVSL0032Main"));
	CHECK(r.out.sent.empty());

	// A disconnect leaves every room; the last one out destroys it for everyone.
	r.server.closed(1);
	CHECK(Parsed(r.last(2, PT_PEERJOINCHANNEL)).u8() == 0);
	r.send(2, Packet(PT_REQUESTLEAVECHANNEL).str("PVSL0032Main"));
	CHECK(!r.server.hasChannel("PVSL0032Main"));
	Parsed gone(r.last(3, PT_NEWCHANNEL));
	CHECK(gone.u8() == 0 && gone.str() == "PVSL0032Main");
}

void limits()
{
	{
		RoomConfig config;
		config.maxPeers = 2;
		Room r(config);
		r.player(1, "alice");
		r.player(2, "bob", "10.0.0.2");
		r.open(3, "10.0.0.3");
		r.login(3, "carol");
		CHECK(r.lastServerText(3, 2) == "tempBanned|60");
		CHECK(r.out.closedConns.count(3) == 1 && r.server.peerCount() == 2);
	}
	{
		// Connections that never log in cannot keep players out (found by review, twice: 16
		// silent connections took every slot, then 4 cycling ones held the shared pending
		// cap). Pending connections never count as players, each address may have one at a
		// time, the oldest is closed when the pending cap is full, they must log in within 10
		// seconds, and junk before login does not keep them alive.
		RoomConfig config;
		config.maxPeers = 4;
		config.maxPendingLogins = 4;
		Room r(config);
		for (ConnId c = 1; c <= 4; ++c)
			r.open(c, "10.0.0." + std::to_string(c));
		r.open(5, "10.0.0.1"); // a second pending connection from one address replaces the first
		CHECK(r.out.closedConns.count(1) == 1 && r.out.closedConns.count(5) == 0);
		r.server.closed(5);

		// The attacker keeps 4 pending connections cycling; a player still gets in, because
		// the oldest pending one makes room.
		ConnId next = 10;
		for (int round = 0; round < 3; ++round) {
			r.now += 1000;
			const ConnId player = next++;
			r.player(player, "user" + std::to_string(round), "10.1.0." + std::to_string(round));
			CHECK(r.lastServerText(player, 2) == "ok:0");
			for (ConnId c = 1; c <= 4; ++c) {
				r.server.closed(c);
				r.open(c, "10.0.0." + std::to_string(c));
			}
		}
		CHECK(r.out.closedConns.count(1) == 1); // evicted at least once

		// One network cycling through many addresses (found by the third review: about 64
		// IPv6 /64s from one /48 evicted every player still logging in). A player who waits a
		// second between connecting and logging in still gets in, because eviction picks the
		// network with the most waiting connections.
		RoomConfig wide;
		wide.maxPendingLogins = 64;
		Room w(wide);
		w.open(500, "2001:db8:aaaa:1::", "2001:db8:bbbb::"); // the player, its own /48
		for (int i = 0; i < 300; ++i) {
			w.now += 3;
			char a[64];
			std::snprintf(a, sizeof a, "2001:db8:1:%x::", i);
			w.open(static_cast<ConnId>(1000 + i), a, "2001:db8:1::");
		}
		w.login(500, "player");
		CHECK(w.out.closedConns.count(500) == 0);
		CHECK(w.lastServerText(500, 2) == "ok:0");

		// The login deadline; packets before login do not extend it.
		Room d(config);
		d.open(1, "10.0.0.1");
		d.now += 9 * 1000;
		d.send(1, Packet(PT_CHANNELLIST));
		d.now += 2 * 1000;
		d.server.tick(d.now);
		CHECK(d.out.closedConns.count(1) == 1 && d.server.peerCount() == 0);
		d.player(6, "alice", "10.0.0.6");
		CHECK(d.lastServerText(6, 2) == "ok:0");
		// A logged-in player is not subject to the login deadline.
		d.now += 60 * 1000;
		d.server.tick(d.now);
		CHECK(d.out.closedConns.count(6) == 0);

		// One address: at most eight connections at once.
		Room s;
		for (ConnId c = 1; c <= 8; ++c)
			s.player(c, "user" + std::to_string(c), "10.9.9.9");
		s.open(9, "10.9.9.9");
		CHECK(s.out.closedConns.count(9) == 1 && s.server.peerCount() == 8);
	}
	{
		// The channel list always fits in one frame, however many big rooms exist.
		RoomConfig config;
		config.maxChannelsPerPeer = 64;
		Room r(config);
		r.player(1, "alice");
		for (int i = 0; i < 64; ++i)
			r.create(1, std::string(100, 'a') + std::to_string(i), std::string(2000, 'd'));
		CHECK(r.server.channelCount() == 64);
		r.out.clear();
		r.send(1, Packet(PT_CHANNELLIST));
		const Bytes list = r.last(1, PT_CHANNELLIST);
		CHECK(!list.empty() && list.size() <= pvs::room::kMaxFrame);
		Parsed p(list);
		const unsigned int n = p.u32();
		CHECK(n > 0 && n < 64);
		for (unsigned int i = 0; i < n; ++i)
			CHECK(!p.str().empty() && p.str().size() == 2000);
	}
	{
		// A locked room keeps its description.
		Room r;
		r.player(1, "alice");
		r.send(1, Packet(PT_REQUESTNEWCHANNEL).str("fixed").str("keep").u8(0).u8(1).u8(1));
		r.out.clear();
		r.send(1, Packet(PT_CHANGEDESCRIPTION, false).str("fixed").str("changed"));
		CHECK(r.out.sent.empty());
	}
	{
		RoomConfig config;
		config.maxChannelsPerPeer = 2;
		config.maxChannels = 3;
		Room r(config);
		r.player(1, "alice");
		r.player(2, "bob");
		r.create(1, "a");
		r.create(1, "b");
		r.create(1, "c");
		CHECK(r.server.channelCount() == 2);
		r.create(2, "c");
		r.create(2, "d");
		CHECK(r.server.channelCount() == 3);
		std::string longName(129, 'x');
		r.create(2, longName);
		r.create(2, std::string("bad\nname"));
		CHECK(!r.server.hasChannel(longName) && !r.server.hasChannel("bad\nname"));
		r.send(1, Packet(PT_CHANGEDESCRIPTION, false).str("a").str(std::string(2049, 'd')));
		CHECK(Parsed(r.last(2, PT_CHANGEDESCRIPTION)).type != PT_CHANGEDESCRIPTION);
	}
	{
		// Flooding closes the connection; a normal rate does not.
		Room r;
		r.player(1, "alice");
		r.player(2, "bob");
		for (int i = 0; i < 100; ++i) {
			r.now += 10; // 100 packets per second
			r.send(2, Packet(PT_CHANNELLIST));
		}
		CHECK(r.out.closedConns.empty());
		for (int i = 0; i < 400; ++i)
			r.send(1, Packet(PT_CHANNELLIST));
		CHECK(r.out.closedConns.count(1) == 1);
		CHECK(r.server.peerCount() == 1);
	}
	{
		Room r;
		r.player(1, "alice");
		r.player(2, "bob");
		r.now += 4 * 60 * 1000;
		r.send(2, Packet(PT_CHANNELLIST));
		r.now += 2 * 60 * 1000;
		r.server.tick(r.now);
		CHECK(r.out.closedConns.count(1) == 1 && r.out.closedConns.count(2) == 0);
	}
	{
		// A player in several rooms with long (heap-allocated) names disconnects. closed() used
		// to pass leave() a reference into the list leave() erases from (found by
		// fuzz_room_server; ASan reports a heap-use-after-free on the old code).
		Room r;
		r.player(1, "alice");
		r.player(2, "bob");
		const std::string a = "PVSM0032alice00001001:averylongroompasswordhash";
		const std::string b = "PVSL0032Another lobby with a long name";
		r.create(1, a);
		r.create(1, b);
		r.create(2, a);
		r.out.clear();
		r.server.closed(1);
		CHECK(r.server.hasChannel(a) && !r.server.hasChannel(b));
		Parsed left(r.last(2, PT_PEERJOINCHANNEL));
		CHECK(left.u8() == 0 && left.str() == a && left.u32() == 1);
		Parsed gone(r.last(2, PT_NEWCHANNEL));
		CHECK(gone.u8() == 0 && gone.str() == b);
	}
	{
		// Junk of every kind is ignored without a crash.
		Room r;
		r.player(1, "alice");
		const Bytes junk[] = { {}, { 0 }, { PT_MESCHANNEL }, { PT_NAME, 0, 0 }, { 200, 1, 2, 3 }, { PT_RAWMESCHANNEL, 0, 0, 0, 1, 0 } };
		for (const Bytes& b : junk)
			r.server.received(1, b.data(), b.size(), r.now);
		r.server.received(99, junk[1].data(), junk[1].size(), r.now); // unknown connection
		CHECK(r.server.peerCount() == 1);
	}
}

}

// Found by the fourth review, below its bar: the order of the per-address checks, the
// eviction tie-break, and the id wrap had no tests.
void eviction_and_ids()
{
	{
		// An address at its connection limit is refused before its waiting connection is
		// replaced: 7 players and 1 waiting from one address, then a ninth attempt.
		Room r;
		for (ConnId c = 1; c <= 7; ++c)
			r.player(c, "user" + std::to_string(c), "10.9.9.9");
		r.open(8, "10.9.9.9");
		r.out.clear();
		r.open(9, "10.9.9.9");
		CHECK(r.out.closedConns.count(9) == 1);
		CHECK(r.out.closedConns.count(8) == 0);
		CHECK(r.server.peerCount() == 8);
	}
	{
		// The victim is picked at random among the groups with the most waiting, not always
		// the oldest of the first group by name: two groups of two waiting, the cap full.
		std::set<ConnId> victims;
		for (std::uint32_t seed = 1; seed <= 32; ++seed) {
			RoomConfig config;
			config.maxPendingLogins = 4;
			config.evictionSeed = seed;
			Room r(config);
			r.open(1, "10.0.1.1", "10.0.1");
			r.open(2, "10.0.1.2", "10.0.1");
			r.open(3, "10.0.2.1", "10.0.2");
			r.open(4, "10.0.2.2", "10.0.2");
			r.now += 1;
			r.open(5, "10.0.3.1", "10.0.3");
			CHECK(r.out.closedConns.size() == 1 && r.out.closedConns.count(5) == 0);
			if (r.out.closedConns.size() == 1)
				victims.insert(*r.out.closedConns.begin());
		}
		CHECK(victims.size() >= 3);

		// A lone connection in its own group is never the one picked while a bigger group
		// waits.
		for (std::uint32_t seed = 1; seed <= 32; ++seed) {
			RoomConfig config;
			config.maxPendingLogins = 4;
			config.evictionSeed = seed;
			Room r(config);
			r.open(1, "10.5.0.1", "10.5.0"); // the player
			r.open(2, "10.0.1.1", "10.0.1");
			r.open(3, "10.0.1.2", "10.0.1");
			r.open(4, "10.0.1.3", "10.0.1");
			r.open(5, "10.0.1.4", "10.0.1");
			CHECK(r.out.closedConns.count(1) == 0);
		}
	}
	{
		// Ids wrap past 0xFFFFFFFF and never hand out 0.
		RoomConfig config;
		config.firstId = 0xFFFFFFFEu;
		Room r(config);
		r.open(1, "10.0.0.1");
		r.open(2, "10.0.0.2");
		r.open(3, "10.0.0.3");
		CHECK(Parsed(r.out.to(1).at(0)).u32() == 0xFFFFFFFEu);
		CHECK(Parsed(r.out.to(2).at(0)).u32() == 0xFFFFFFFFu);
		CHECK(Parsed(r.out.to(3).at(0)).u32() == 1);
	}
	{
		// A host that forgets the address or the group gets the connection closed.
		Room r;
		r.server.opened(1, "10.0.0.1", r.now, "");
		r.server.opened(2, "", r.now, "10.0.0");
		CHECK(r.out.closedConns.count(1) == 1 && r.out.closedConns.count(2) == 1);
		CHECK(r.server.peerCount() == 0);
	}
}

int main()
{
	ids_and_login();
	wrong_password();
	names();
	channels_and_relay();
	limits();
	eviction_and_ids();
	TEST_MAIN_END();
}
