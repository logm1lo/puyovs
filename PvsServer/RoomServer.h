#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <random>
#include <string>
#include <vector>

// The room protocol a private PuyoVS room server speaks, on abstract connections. It knows
// nothing about sockets: the host feeds it whole packets per connection and carries out what it
// asks for through Output. Everything a connection sends is untrusted. Unlike the reference
// PVS_Server, the sender of every packet is the connection it came from; ids written in packets
// are read and ignored.

namespace pvs::room {

using ConnId = std::uint64_t;

struct RoomConfig {
	std::string roomName = "PuyoVS room";
	// Lower-case hex MD5 of the room password, as the client sends it at login. Empty: any
	// password is accepted.
	std::string passwordMd5Hex;
	std::size_t maxPeers = 16; // logged-in players
	// Connections that have not logged in yet are counted on their own, so they can never take
	// a player's place, and must log in within loginTimeoutMs. Each address may have
	// maxPendingPerAddress waiting; a new one from that address replaces its oldest. When
	// maxPendingLogins are waiting, one of the network group holding the most goes, picked at
	// random: one network (an IPv6 /48 can hold 65536 /64s) competes as one group and cannot
	// evict players still logging in from other networks, and a guest with many addresses in
	// a group cannot count on pushing out the others in it.
	std::size_t maxPendingLogins = 64;
	std::size_t maxPendingPerAddress = 1;
	std::size_t maxConnectionsPerAddress = 8;
	std::int64_t loginTimeoutMs = 10 * 1000;
	std::size_t maxChannels = 64;
	std::size_t maxChannelsPerPeer = 16;
	std::size_t maxChannelNameBytes = 128;
	std::size_t maxDescriptionBytes = 2048;
	int maxLoginAttempts = 3; // per connection, then it is closed
	int maxFailuresPerAddress = 10; // within addressWindowMs, then the address waits
	std::int64_t addressWindowMs = 10 * 60 * 1000;
	double burstPackets = 300; // token bucket per connection
	double packetsPerSecond = 120;
	std::int64_t idleTimeoutMs = 5 * 60 * 1000;
	std::uint32_t evictionSeed = 0; // 0: seeded from std::random_device; tests fix it
	std::uint32_t firstId = 1; // first peer id handed out (tests use it to reach the wrap)
};

class RoomServer {
public:
	class Output {
	public:
		virtual void send(ConnId conn, const unsigned char* data, std::size_t size) = 0;
		// Closes the connection. The server has already forgotten it; a later closed() for it
		// is ignored.
		virtual void close(ConnId conn) = 0;
		// Neither send() nor close() may call back into the RoomServer (received, closed,
		// opened, tick): the server is in the middle of walking its peers and rooms. A host
		// that sees a write error queues it and reports closed() afterwards.

	protected:
		~Output() = default;
	};

	// Name rule for players: 3 to 16 of A-Z a-z 0-9 _ -.
	static bool isValidName(const std::string& name);
	static constexpr std::size_t kMinNameLength = 3;
	static constexpr std::size_t kMaxNameLength = 16;

	RoomServer(RoomConfig config, Output& out);

	// address identifies where the connection comes from for the per-address limits: the bare
	// IP for IPv4, and the /64 prefix for IPv6 (one host usually has a whole /64). group is the
	// wider network for fair eviction: the /24 for IPv4, the /48 for IPv6. Both are required;
	// a connection without them is closed.
	void opened(ConnId conn, const std::string& address, std::int64_t nowMs, const std::string& group);
	void received(ConnId conn, const unsigned char* data, std::size_t size, std::int64_t nowMs);
	void closed(ConnId conn);
	// Closes connections that have been silent longer than the idle timeout.
	void tick(std::int64_t nowMs);

	std::size_t peerCount() const { return m_peers.size(); }
	std::size_t channelCount() const { return m_channels.size(); }
	bool hasChannel(const std::string& name) const { return m_channels.count(name) != 0; }

private:
	struct Peer {
		std::uint32_t id = 0;
		std::string address;
		std::string group;
		bool loggedIn = false;
		std::string user; // from the login
		std::string name; // set by PT_NAME, empty until then
		int loginFailures = 0;
		std::vector<std::string> channels;
		double tokens = 0;
		std::int64_t lastRefillMs = 0;
		std::int64_t openedMs = 0;
		std::int64_t lastActivityMs = 0; // last packet after login
	};
	struct Member {
		std::uint32_t id;
		unsigned char status;
	};
	struct Channel {
		std::string description;
		bool locked = false;
		std::vector<Member> members; // in join order
	};
	struct AddressFailures {
		int count = 0;
		std::int64_t firstMs = 0;
	};

	using Bytes = std::vector<unsigned char>;

	Peer* peer(ConnId conn);
	ConnId connOf(std::uint32_t id) const;
	void drop(ConnId conn);
	void sendTo(ConnId conn, const Bytes& packet);
	void sendToLoggedIn(const Bytes& packet);
	void sendToMembers(const Channel& channel, const Bytes& packet, std::uint32_t except);
	void sendServer(ConnId conn, unsigned char sub, const std::string& text);
	void sendChannelList(ConnId conn);
	bool takeToken(Peer& p, std::int64_t nowMs);
	bool addressBlocked(const std::string& address, std::int64_t nowMs);
	void addressFailed(const std::string& address, std::int64_t nowMs);
	bool validChannelName(const std::string& name) const;

	void onServerMessage(ConnId conn, Peer& p, unsigned char sub, const std::string& text, std::int64_t nowMs);
	void onLogin(ConnId conn, Peer& p, const std::string& text, std::int64_t nowMs);
	void onName(ConnId conn, Peer& p, const std::string& name);
	void onCreate(ConnId conn, Peer& p, const std::string& name, const std::string& description, unsigned char status, bool locked);
	void onJoin(ConnId conn, Peer& p, const std::string& name, unsigned char status);
	void leave(Peer& p, const std::string& name);

	RoomConfig m_config;
	Output& m_out;
	std::map<ConnId, Peer> m_peers;
	std::map<std::string, Channel> m_channels;
	std::map<std::string, AddressFailures> m_addressFailures;
	std::uint32_t m_nextId = 1;
	std::mt19937 m_rng;

	std::uint32_t allocateId();
};

}
