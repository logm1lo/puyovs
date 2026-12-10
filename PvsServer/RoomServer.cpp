#include "RoomServer.h"

#include "FrameCodec.h"
#include "PVS_Packet.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace pvs::room {

namespace {

// Server subchannels, as the client numbers them (Client/netclient.h).
constexpr unsigned char kSubUserInfo = 1;
constexpr unsigned char kSubLogin = 2;
constexpr unsigned char kSubRegister = 3;
constexpr unsigned char kSubModerator = 5;
constexpr unsigned char kSubAdmin = 6;
constexpr unsigned char kSubMotd = 8;
constexpr unsigned char kSubMatch = 9;
constexpr unsigned char kSubSearch = 10;
constexpr unsigned char kSubInfo = 11;

const char* const kNotAvailable = "Not available on a private room.";

// The client retries a refused name with up to three '_' appended (mainwindow.cpp nameDenied).
constexpr std::size_t kMaxNameRetrySuffix = 3;

struct Builder {
	std::vector<unsigned char> b;
	explicit Builder(unsigned char type) { b.push_back(type); }
	Builder& u8(unsigned char v)
	{
		b.push_back(v);
		return *this;
	}
	Builder& u32(std::uint32_t v)
	{
		b.push_back(static_cast<unsigned char>(v >> 24));
		b.push_back(static_cast<unsigned char>(v >> 16));
		b.push_back(static_cast<unsigned char>(v >> 8));
		b.push_back(static_cast<unsigned char>(v));
		return *this;
	}
	Builder& str(const std::string& s)
	{
		b.insert(b.end(), s.begin(), s.end());
		b.push_back(0);
		return *this;
	}
};

bool equalsIgnoringCase(const std::string& a, const std::string& b)
{
	if (a.size() != b.size())
		return false;
	for (std::size_t i = 0; i < a.size(); ++i) {
		if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
			return false;
	}
	return true;
}

// Constant-time comparison of two equal-length strings.
bool sameSecret(const std::string& a, const std::string& b)
{
	if (a.size() != b.size())
		return false;
	unsigned char diff = 0;
	for (std::size_t i = 0; i < a.size(); ++i)
		diff |= static_cast<unsigned char>(a[i] ^ b[i]);
	return diff == 0;
}

bool isLowerHex32(const std::string& s)
{
	if (s.size() != 32)
		return false;
	return std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// A player name as it may appear in the room: the name rule, plus the client's '_' retries.
bool looksLikeName(const std::string& s)
{
	std::size_t end = s.size();
	while (end > 0 && s.size() - end < kMaxNameRetrySuffix && s[end - 1] == '_')
		--end;
	return RoomServer::isValidName(s.substr(0, end)) || RoomServer::isValidName(s);
}

std::string escapeHtml(const std::string& s)
{
	std::string out;
	for (char c : s) {
		switch (c) {
		case '<': out += "&lt;"; break;
		case '>': out += "&gt;"; break;
		case '&': out += "&amp;"; break;
		case '"': out += "&quot;"; break;
		default: out += c; break;
		}
	}
	return out;
}

}

bool RoomServer::isValidName(const std::string& name)
{
	if (name.size() < kMinNameLength || name.size() > kMaxNameLength)
		return false;
	return std::all_of(name.begin(), name.end(), [](char c) {
		return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
	});
}

RoomServer::RoomServer(RoomConfig config, Output& out)
	: m_config(std::move(config))
	, m_out(out)
	, m_nextId(m_config.firstId)
	, m_rng(m_config.evictionSeed != 0 ? m_config.evictionSeed : std::random_device {}())
{
	for (char& c : m_config.passwordMd5Hex)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

RoomServer::Peer* RoomServer::peer(ConnId conn)
{
	auto it = m_peers.find(conn);
	return it == m_peers.end() ? nullptr : &it->second;
}

ConnId RoomServer::connOf(std::uint32_t id) const
{
	for (const auto& [conn, p] : m_peers) {
		if (p.id == id)
			return conn;
	}
	return 0;
}

void RoomServer::sendTo(ConnId conn, const Bytes& packet)
{
	m_out.send(conn, packet.data(), packet.size());
}

void RoomServer::sendToLoggedIn(const Bytes& packet)
{
	for (const auto& [conn, p] : m_peers) {
		if (p.loggedIn)
			sendTo(conn, packet);
	}
}

void RoomServer::sendToMembers(const Channel& channel, const Bytes& packet, std::uint32_t except)
{
	for (const Member& m : channel.members) {
		if (m.id == except)
			continue;
		if (ConnId conn = connOf(m.id))
			sendTo(conn, packet);
	}
}

void RoomServer::sendServer(ConnId conn, unsigned char sub, const std::string& text)
{
	sendTo(conn, Builder(PT_MESSERVER).u8(sub).str(text).b);
}

void RoomServer::sendChannelList(ConnId conn)
{
	// As many rooms as fit in one frame; with the default limits the full list could not.
	Builder entries(0);
	entries.b.clear();
	std::uint32_t count = 0;
	for (const auto& [name, channel] : m_channels) {
		const std::size_t entry = name.size() + 1 + channel.description.size() + 1;
		if (1 + 4 + entries.b.size() + entry > kMaxFrame)
			break;
		entries.str(name).str(channel.description);
		++count;
	}
	Builder b(PT_CHANNELLIST);
	b.u32(count);
	b.b.insert(b.b.end(), entries.b.begin(), entries.b.end());
	sendTo(conn, b.b);
}

bool RoomServer::takeToken(Peer& p, std::int64_t nowMs)
{
	if (nowMs > p.lastRefillMs) {
		p.tokens = std::min(m_config.burstPackets, p.tokens + static_cast<double>(nowMs - p.lastRefillMs) * m_config.packetsPerSecond / 1000.0);
		p.lastRefillMs = nowMs;
	}
	if (p.tokens < 1.0)
		return false;
	p.tokens -= 1.0;
	return true;
}

bool RoomServer::addressBlocked(const std::string& address, std::int64_t nowMs)
{
	auto it = m_addressFailures.find(address);
	if (it == m_addressFailures.end())
		return false;
	if (nowMs - it->second.firstMs > m_config.addressWindowMs) {
		m_addressFailures.erase(it);
		return false;
	}
	return it->second.count >= m_config.maxFailuresPerAddress;
}

void RoomServer::addressFailed(const std::string& address, std::int64_t nowMs)
{
	AddressFailures& f = m_addressFailures[address];
	if (f.count == 0 || nowMs - f.firstMs > m_config.addressWindowMs) {
		f.count = 0;
		f.firstMs = nowMs;
	}
	++f.count;
	// Bound the table: forget the oldest entries if many addresses fail.
	while (m_addressFailures.size() > 4096) {
		auto oldest = std::min_element(m_addressFailures.begin(), m_addressFailures.end(),
			[](const auto& a, const auto& b) { return a.second.firstMs < b.second.firstMs; });
		m_addressFailures.erase(oldest);
	}
}

bool RoomServer::validChannelName(const std::string& name) const
{
	if (name.empty() || name.size() > m_config.maxChannelNameBytes)
		return false;
	return std::none_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20; });
}

// Ids go up to 2^32 - 1, then wrap, skipping 0 and ids still in use.
std::uint32_t RoomServer::allocateId()
{
	for (;;) {
		const std::uint32_t id = m_nextId++;
		if (id != 0 && connOf(id) == 0)
			return id;
	}
}

void RoomServer::opened(ConnId conn, const std::string& address, std::int64_t nowMs, const std::string& group)
{
	if (conn == 0 || m_peers.count(conn) || address.empty() || group.empty()) {
		m_out.close(conn);
		return;
	}
	if (m_config.maxPendingPerAddress == 0 || m_config.maxPendingLogins == 0) {
		m_out.close(conn);
		return;
	}

	std::size_t fromAddress = 0;
	ConnId oldestSameAddress = 0;
	std::size_t pendingSameAddress = 0;
	std::size_t pending = 0;
	std::map<std::string, std::size_t> pendingPerGroup;
	for (const auto& [other, q] : m_peers) {
		const bool same = q.address == address;
		fromAddress += same ? 1 : 0;
		if (q.loggedIn)
			continue;
		++pending;
		++pendingPerGroup[q.group];
		if (same) {
			++pendingSameAddress;
			if (oldestSameAddress == 0 || q.openedMs < m_peers.at(oldestSameAddress).openedMs)
				oldestSameAddress = other;
		}
	}
	// An address that already has its share is refused outright, before anything of its is
	// replaced.
	if (fromAddress >= m_config.maxConnectionsPerAddress) {
		m_out.close(conn);
		return;
	}
	if (pendingSameAddress >= m_config.maxPendingPerAddress) {
		// The newest attempt from an address replaces its oldest waiting one.
		--pendingPerGroup[m_peers.at(oldestSameAddress).group];
		drop(oldestSameAddress);
		--pending;
	}
	if (pending >= m_config.maxPendingLogins) {
		// Make room: a random waiting connection from the group(s) with the most waiting.
		std::size_t most = 0;
		for (const auto& entry : pendingPerGroup)
			most = std::max(most, entry.second);
		std::vector<ConnId> candidates;
		for (const auto& [other, q] : m_peers) {
			if (!q.loggedIn && most != 0 && pendingPerGroup[q.group] == most)
				candidates.push_back(other);
		}
		if (candidates.empty()) {
			m_out.close(conn);
			return;
		}
		std::uniform_int_distribution<std::size_t> pick(0, candidates.size() - 1);
		drop(candidates[pick(m_rng)]);
	}
	Peer p;
	p.id = allocateId();
	p.address = address;
	p.group = group;
	p.tokens = m_config.burstPackets;
	p.lastRefillMs = nowMs;
	p.openedMs = nowMs;
	p.lastActivityMs = nowMs;
	const std::uint32_t id = p.id;
	m_peers.emplace(conn, std::move(p));
	sendTo(conn, Builder(PT_CONNECT).u32(id).b);
}

void RoomServer::closed(ConnId conn)
{
	Peer* p = peer(conn);
	if (!p)
		return;
	while (!p->channels.empty()) {
		// A copy: leave() erases this entry from p->channels.
		const std::string name = p->channels.back();
		leave(*p, name);
	}
	m_peers.erase(conn);
}

void RoomServer::drop(ConnId conn)
{
	closed(conn);
	m_out.close(conn);
}

void RoomServer::tick(std::int64_t nowMs)
{
	std::vector<ConnId> idle;
	for (const auto& [conn, p] : m_peers) {
		const bool late = p.loggedIn ? nowMs - p.lastActivityMs > m_config.idleTimeoutMs : nowMs - p.openedMs > m_config.loginTimeoutMs;
		if (late)
			idle.push_back(conn);
	}
	for (ConnId conn : idle)
		drop(conn);
}

void RoomServer::received(ConnId conn, const unsigned char* data, std::size_t size, std::int64_t nowMs)
{
	Peer* pp = peer(conn);
	if (!pp)
		return;
	Peer& p = *pp;
	if (!takeToken(p, nowMs)) {
		drop(conn);
		return;
	}
	// Only a logged-in player's packets keep the connection alive; before that the login
	// deadline applies.
	if (p.loggedIn)
		p.lastActivityMs = nowMs;

	packetReader pr(data, size);
	unsigned char type = 0;
	if (!pr.getValue(type))
		return;

	// Every client packet but PT_CHANGEDESCRIPTION starts with the sender's id. It is read so
	// the fields after it line up, and never used: the sender is the connection.
	unsigned int ignoredId = 0;
	if (type != PT_CHANGEDESCRIPTION && !pr.getValue(ignoredId))
		return;

	if (type == PT_MESSERVER) {
		unsigned char sub = 0;
		std::string text;
		if (pr.getValue(sub) && pr.getString(text))
			onServerMessage(conn, p, sub, text, nowMs);
		return;
	}
	if (!p.loggedIn)
		return;
	if (type == PT_NAME) {
		std::string name;
		if (pr.getString(name))
			onName(conn, p, name);
		return;
	}
	// Everything else needs a name.
	if (p.name.empty())
		return;

	switch (type) {
	case PT_CHANNELLIST:
		sendChannelList(conn);
		break;
	case PT_REQUESTNEWCHANNEL: {
		std::string name, description;
		unsigned char status = 0;
		char lock = 0, autoDestroy = 0;
		if (pr.getString(name) && pr.getString(description) && pr.getValue(status) && pr.getValue(lock) && pr.getValue(autoDestroy))
			onCreate(conn, p, name, description, status, lock != 0);
		break;
	}
	case PT_REQUESTJOINCHANNEL: {
		std::string name;
		unsigned char status = 0;
		if (pr.getString(name) && pr.getValue(status))
			onJoin(conn, p, name, status);
		break;
	}
	case PT_REQUESTLEAVECHANNEL: {
		std::string name;
		if (pr.getString(name))
			leave(p, name);
		break;
	}
	case PT_MESCHANNEL: {
		unsigned char sub = 0;
		std::string channelName, message;
		if (!pr.getValue(sub) || !pr.getString(channelName) || !pr.getString(message))
			break;
		auto it = m_channels.find(channelName);
		if (it == m_channels.end())
			break;
		Channel& channel = it->second;
		const bool member = std::any_of(channel.members.begin(), channel.members.end(), [&](const Member& m) { return m.id == p.id; });
		if (!member)
			break;
		sendToMembers(channel, Builder(PT_MESCHANNEL).u32(p.id).u8(sub).str(channelName).str(message).b, p.id);
		break;
	}
	case PT_MESCHANNELPEER: {
		unsigned char sub = 0;
		unsigned int target = 0;
		std::string channelName, message;
		if (!pr.getValue(sub) || !pr.getValue(target) || !pr.getString(channelName) || !pr.getString(message))
			break;
		auto it = m_channels.find(channelName);
		if (it == m_channels.end() || target == p.id)
			break;
		const Channel& channel = it->second;
		const auto isMember = [&](std::uint32_t id) {
			return std::any_of(channel.members.begin(), channel.members.end(), [&](const Member& m) { return m.id == id; });
		};
		if (!isMember(p.id) || !isMember(target))
			break;
		if (ConnId to = connOf(target))
			sendTo(to, Builder(PT_MESCHANNELPEER).u32(p.id).u8(sub).str(channelName).str(message).b);
		break;
	}
	case PT_CHANGEDESCRIPTION: {
		std::string channelName, description;
		if (!pr.getString(channelName) || !pr.getString(description))
			break;
		auto it = m_channels.find(channelName);
		if (it == m_channels.end() || it->second.locked || description.size() > m_config.maxDescriptionBytes)
			break;
		Channel& channel = it->second;
		const bool member = std::any_of(channel.members.begin(), channel.members.end(), [&](const Member& m) { return m.id == p.id; });
		if (!member)
			break;
		channel.description = description;
		sendToLoggedIn(Builder(PT_CHANGEDESCRIPTION).str(channelName).str(description).b);
		break;
	}
	case PT_CHANGESTATUS: {
		std::string channelName;
		unsigned char status = 0;
		if (!pr.getString(channelName) || !pr.getValue(status))
			break;
		auto it = m_channels.find(channelName);
		if (it == m_channels.end())
			break;
		Channel& channel = it->second;
		auto m = std::find_if(channel.members.begin(), channel.members.end(), [&](const Member& x) { return x.id == p.id; });
		if (m == channel.members.end())
			break;
		const unsigned char old = m->status;
		m->status = status;
		// Members, the sender included: the game waits for its own status to come back.
		sendToMembers(channel, Builder(PT_CHANGESTATUS).u32(p.id).str(channelName).u8(status).u8(old).b, 0);
		break;
	}
	default:
		// PT_CONNECT, PT_PEERLIST, the raw types and anything unknown: ignored.
		break;
	}
}

void RoomServer::onServerMessage(ConnId conn, Peer& p, unsigned char sub, const std::string& text, std::int64_t nowMs)
{
	if (sub == kSubLogin) {
		onLogin(conn, p, text, nowMs);
		return;
	}
	if (sub == kSubRegister) {
		if (!p.loggedIn)
			sendServer(conn, kSubRegister, "countfail");
		return;
	}
	if (!p.loggedIn)
		return;
	switch (sub) {
	case kSubMotd:
		sendServer(conn, kSubMotd, "Private room: " + escapeHtml(m_config.roomName));
		break;
	case kSubUserInfo:
		// The client matches the reply by its first line, the name it asked about.
		if (looksLikeName(text))
			sendServer(conn, kSubUserInfo, text + "\n" + kNotAvailable);
		break;
	case kSubMatch:
		if (text.rfind("new", 0) == 0 || text.rfind("find", 0) == 0)
			sendServer(conn, kSubMatch, "empty");
		break;
	case kSubSearch:
		sendServer(conn, kSubSearch, kNotAvailable);
		break;
	case kSubInfo:
		sendServer(conn, kSubInfo, "x|0|0");
		break;
	case kSubModerator:
	case kSubAdmin:
		sendServer(conn, sub, kNotAvailable);
		break;
	default:
		break;
	}
}

void RoomServer::onLogin(ConnId conn, Peer& p, const std::string& text, std::int64_t nowMs)
{
	if (p.loggedIn)
		return;
	if (addressBlocked(p.address, nowMs)) {
		sendServer(conn, kSubLogin, "tempBanned|600");
		drop(conn);
		return;
	}
	const std::size_t bar = text.find('|');
	const std::string user = bar == std::string::npos ? std::string() : text.substr(0, bar);
	std::string hash = bar == std::string::npos ? std::string() : text.substr(bar + 1);
	for (char& c : hash)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

	if (!isValidName(user)) {
		sendServer(conn, kSubLogin, "namefail");
		return;
	}
	const bool passwordOk = m_config.passwordMd5Hex.empty() || (isLowerHex32(hash) && sameSecret(hash, m_config.passwordMd5Hex));
	if (!passwordOk) {
		addressFailed(p.address, nowMs);
		sendServer(conn, kSubLogin, "passfail");
		if (++p.loginFailures >= m_config.maxLoginAttempts)
			drop(conn);
		return;
	}
	std::size_t players = 0;
	for (const auto& [other, q] : m_peers)
		players += q.loggedIn ? 1 : 0;
	if (players >= m_config.maxPeers) {
		sendServer(conn, kSubLogin, "tempBanned|60");
		drop(conn);
		return;
	}
	p.loggedIn = true;
	p.user = user;
	p.lastActivityMs = nowMs;
	sendServer(conn, kSubLogin, "ok:0");
	sendChannelList(conn);
}

void RoomServer::onName(ConnId conn, Peer& p, const std::string& name)
{
	// The name is the login name, possibly with the '_' the client adds when it is taken.
	bool allowed = !name.empty() && p.name.empty() && name.compare(0, p.user.size(), p.user) == 0;
	if (allowed) {
		const std::string suffix = name.substr(p.user.size());
		allowed = suffix.size() <= kMaxNameRetrySuffix && std::all_of(suffix.begin(), suffix.end(), [](char c) { return c == '_'; });
	}
	if (allowed) {
		for (const auto& [other, q] : m_peers) {
			if (other != conn && equalsIgnoringCase(q.name, name)) {
				allowed = false;
				break;
			}
		}
	}
	if (!allowed) {
		sendTo(conn, Builder(PT_NAME).u8(0).b);
		return;
	}
	p.name = name;
	sendTo(conn, Builder(PT_NAME).u8(1).str(name).str(std::string()).b);
}

void RoomServer::onCreate(ConnId conn, Peer& p, const std::string& name, const std::string& description, unsigned char status, bool locked)
{
	if (m_channels.count(name)) {
		// The game enters existing rooms (the lobby, match rooms) by creating them.
		onJoin(conn, p, name, status);
		return;
	}
	if (!validChannelName(name) || description.size() > m_config.maxDescriptionBytes || m_channels.size() >= m_config.maxChannels
		|| p.channels.size() >= m_config.maxChannelsPerPeer) {
		sendTo(conn, Builder(PT_REQUESTJOINCHANNEL).u8(0).b);
		return;
	}
	// Every channel goes away when its last member leaves, whatever the client asked for, so
	// rooms cannot pile up.
	Channel channel;
	channel.description = description;
	channel.locked = locked;
	m_channels.emplace(name, std::move(channel));
	sendToLoggedIn(Builder(PT_NEWCHANNEL).u8(1).str(name).str(description).b);
	onJoin(conn, p, name, status);
}

void RoomServer::onJoin(ConnId conn, Peer& p, const std::string& name, unsigned char status)
{
	auto it = m_channels.find(name);
	const bool already = std::find(p.channels.begin(), p.channels.end(), name) != p.channels.end();
	if (it == m_channels.end() || already || p.channels.size() >= m_config.maxChannelsPerPeer) {
		sendTo(conn, Builder(PT_REQUESTJOINCHANNEL).u8(0).b);
		return;
	}
	Channel& channel = it->second;
	channel.members.push_back({ p.id, status });
	p.channels.push_back(name);

	Builder reply(PT_REQUESTJOINCHANNEL);
	reply.u8(1).str(name).str(channel.description).u32(static_cast<std::uint32_t>(channel.members.size()));
	for (const Member& m : channel.members) {
		const Peer* q = peer(connOf(m.id));
		reply.u32(m.id).str(q ? q->name : std::string()).u8(m.status);
	}
	sendTo(conn, reply.b);
	sendToMembers(channel, Builder(PT_PEERJOINCHANNEL).u8(1).str(name).u32(p.id).str(p.name).u8(status).b, p.id);
}

void RoomServer::leave(Peer& p, const std::string& name)
{
	// name must not refer into p.channels, which this changes.
	auto own = std::find(p.channels.begin(), p.channels.end(), name);
	if (own == p.channels.end())
		return;
	p.channels.erase(own);
	auto it = m_channels.find(name);
	if (it == m_channels.end())
		return;
	Channel& channel = it->second;
	auto m = std::find_if(channel.members.begin(), channel.members.end(), [&](const Member& x) { return x.id == p.id; });
	if (m == channel.members.end())
		return;
	const unsigned char status = m->status;
	channel.members.erase(m);
	if (channel.members.empty()) {
		m_channels.erase(it);
		sendToLoggedIn(Builder(PT_NEWCHANNEL).u8(0).str(name).b);
		return;
	}
	sendToMembers(channel, Builder(PT_PEERJOINCHANNEL).u8(0).str(name).u32(p.id).str(p.name).u8(status).b, p.id);
}

}
