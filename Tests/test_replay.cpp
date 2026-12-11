// Replay files are shared between players. parseReplay() must accept what the game writes and
// refuse anything inconsistent without reading or writing out of bounds.
//
// usage: test_replay [--write-seed <file>]   (writes the valid sample replay, for fuzz seeds)

#include "check.h"

#include "../Puyolib/AssetPath.h"
#include "../Puyolib/ReplayFile.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <zlib.h>

using namespace ppvs;

static std::vector<unsigned char> compressBlock(const void* data, size_t size)
{
	uLongf len = compressBound(static_cast<uLong>(size));
	std::vector<unsigned char> out(len);
	compress(out.data(), &len, static_cast<const Bytef*>(data), static_cast<uLong>(size));
	out.resize(len);
	encode("pvs2424", reinterpret_cast<char*>(out.data()), static_cast<int>(out.size()));
	return out;
}

template <typename T>
static void append(std::vector<unsigned char>& buf, const T& v)
{
	const auto* p = reinterpret_cast<const unsigned char*>(&v);
	buf.insert(buf.end(), p, p + sizeof(T));
}

struct Sample {
	std::vector<unsigned char> bytes;
	size_t firstPlayerHeader = 0;
};

// Builds a replay the way Game::saveReplay() lays it out.
static Sample makeReplay(int players = 2, int extraMovementBytes = 0)
{
	Sample s;
	ReplayHeader rh {};
	std::memcpy(rh.mw, "RPVS", 4);
	rh.versionNumber = kReplayVersion;
	rh.duration = 600;
	rh.numberOfActivePlayers = static_cast<char>(players);
	rh.randomSeed = 1234;
	append(s.bytes, rh);

	ReplayRuleSetHeader rr {};
	rr.ruleSetType = Rules::TSU_ONLINE;
	rr.marginTime = 192;
	rr.targetPoint = 70;
	rr.puyoToClear = 4;
	rr.numPlayers = players;
	append(s.bytes, rr);
	s.firstPlayerHeader = s.bytes.size();

	for (int i = 0; i < players; ++i) {
		std::vector<ControllerEvent> ev;
		for (int t = 0; t < 100; ++t)
			ev.emplace_back(t * 3, static_cast<char>(t % 7));
		std::vector<MessageEvent> me(2);
		me[0].time = 10;
		std::memcpy(me[0].message, "hello", 6);
		me[1].time = 20;
		std::memset(me[1].message, 'x', sizeof(me[1].message)); // not terminated

		// extraMovementBytes pads the block with zeros, so it inflates to more than the header
		// below claims. The padding is part of this buffer; compressing past the end of `ev`
		// was a heap over-read in the test itself.
		std::vector<unsigned char> movement(ev.size() * sizeof(ControllerEvent) + static_cast<size_t>(extraMovementBytes));
		std::memcpy(movement.data(), ev.data(), ev.size() * sizeof(ControllerEvent));
		const auto movComp = compressBlock(movement.data(), movement.size());
		const auto mesComp = compressBlock(me.data(), me.size() * sizeof(MessageEvent));

		ReplayPlayerHeader ph {};
		std::memset(ph.name, 'n', sizeof(ph.name)); // not terminated
		ph.onlineId = i;
		ph.playerNum = static_cast<char>(i + 1);
		ph.playerType = i == 0 ? HUMAN : ONLINE;
		ph.character = static_cast<PuyoCharacter>(i);
		ph.active = 1;
		ph.colors = 4;
		ph.vectorSizeMovement = static_cast<int>(ev.size() * sizeof(ControllerEvent));
		ph.vectorSizeMessage = static_cast<int>(me.size() * sizeof(MessageEvent));
		ph.vectorSizeCompressedMovement = static_cast<int>(movComp.size());
		ph.vectorSizeCompressedMessage = static_cast<int>(mesComp.size());
		append(s.bytes, ph);
		s.bytes.insert(s.bytes.end(), movComp.begin(), movComp.end());
		s.bytes.insert(s.bytes.end(), mesComp.begin(), mesComp.end());
	}
	return s;
}

static ReplayPlayerHeader* firstHeader(Sample& s)
{
	return reinterpret_cast<ReplayPlayerHeader*>(s.bytes.data() + s.firstPlayerHeader);
}

static bool parses(const std::vector<unsigned char>& b)
{
	ReplayData r;
	return parseReplay(b.data(), b.size(), r);
}

int main(int argc, char** argv)
{
	if (argc == 3 && std::string(argv[1]) == "--write-seed") {
		const Sample s = makeReplay();
		std::ofstream f(argv[2], std::ios::binary);
		f.write(reinterpret_cast<const char*>(s.bytes.data()), static_cast<std::streamsize>(s.bytes.size()));
		return f ? 0 : 1;
	}

	{
		// A replay as the game writes it round-trips; strings come back terminated.
		Sample s = makeReplay();
		ReplayData r;
		CHECK(parseReplay(s.bytes.data(), s.bytes.size(), r));
		CHECK(r.players.size() == 2);
		CHECK(r.players[1].events.size() == 100);
		CHECK(r.players[1].events[99].time == 297);
		CHECK(r.players[0].messages.size() == 2);
		CHECK(std::string(r.players[0].messages[0].message) == "hello");
		CHECK(std::strlen(r.players[0].messages[1].message) == sizeof(MessageEvent::message) - 1);
		CHECK(std::strlen(r.players[0].header.name) == sizeof(ReplayPlayerHeader::name) - 1);
	}
	{
		// Every truncation is refused.
		const Sample s = makeReplay();
		bool anyAccepted = false;
		for (size_t n = 0; n < s.bytes.size(); ++n) {
			std::vector<unsigned char> cut(s.bytes.begin(), s.bytes.begin() + static_cast<long>(n));
			anyAccepted = anyAccepted || parses(cut);
		}
		CHECK(!anyAccepted);
	}
	{
		Sample s = makeReplay();
		s.bytes[0] = 'X';
		CHECK(!parses(s.bytes));
	}
	{
		Sample s = makeReplay();
		reinterpret_cast<ReplayHeader*>(s.bytes.data())->versionNumber = kReplayVersion + 1;
		CHECK(!parses(s.bytes));
		reinterpret_cast<ReplayHeader*>(s.bytes.data())->versionNumber = 0;
		CHECK(!parses(s.bytes));
	}
	{
		Sample s = makeReplay();
		auto* rr = reinterpret_cast<ReplayRuleSetHeader*>(s.bytes.data() + sizeof(ReplayHeader));
		rr->numPlayers = 0;
		CHECK(!parses(s.bytes));
		rr->numPlayers = 51;
		CHECK(!parses(s.bytes));
		rr->numPlayers = 3; // more players than the file holds
		CHECK(!parses(s.bytes));
	}
	{
		// The compressed block inflates to more than the header claims: this was the heap
		// overflow fixed in f372c3a (uncompress wrote past the vector).
		Sample s = makeReplay(1, 4096);
		CHECK(!parses(s.bytes));
	}
	{
		Sample s = makeReplay();
		firstHeader(s)->vectorSizeMovement = 8; // smaller than the data
		CHECK(!parses(s.bytes));
	}
	{
		Sample s = makeReplay();
		firstHeader(s)->vectorSizeMovement = kMaxReplayVectorSize + 1;
		CHECK(!parses(s.bytes));
		s = makeReplay();
		firstHeader(s)->vectorSizeMessage = -1;
		CHECK(!parses(s.bytes));
		s = makeReplay();
		firstHeader(s)->vectorSizeCompressedMovement = 0x7fffffff;
		CHECK(!parses(s.bytes));
		s = makeReplay();
		firstHeader(s)->vectorSizeCompressedMessage = -5;
		CHECK(!parses(s.bytes));
	}
	{
		Sample s = makeReplay();
		reinterpret_cast<unsigned char*>(&firstHeader(s)->playerType)[0] = 7;
		CHECK(!parses(s.bytes));
		s = makeReplay();
		reinterpret_cast<unsigned char*>(&firstHeader(s)->character)[0] = kNumCharacters;
		CHECK(!parses(s.bytes));
	}
	{
		// Decompression bomb: three players claiming 32 MiB each pass the per-vector limit but
		// exceed the total (file-parser-findings 11). Headers are enough to trigger the check.
		Sample s = makeReplay(3);
		auto* h = firstHeader(s);
		h->vectorSizeMovement = 32 * 1024 * 1024;
		CHECK(!parses(s.bytes)); // also inconsistent with its block, but the budget comes first
		std::vector<unsigned char> zeros(32u * 1024 * 1024, 0);
		const auto bomb = compressBlock(zeros.data(), zeros.size());
		CHECK(bomb.size() < 64 * 1024); // the point: tiny on disk
		std::vector<unsigned char> file(s.bytes.begin(), s.bytes.begin() + static_cast<long>(s.firstPlayerHeader));
		for (int i = 0; i < 3; ++i) {
			ReplayPlayerHeader ph {};
			ph.playerType = HUMAN;
			ph.colors = 4;
			ph.vectorSizeMovement = static_cast<int>(zeros.size());
			ph.vectorSizeCompressedMovement = static_cast<int>(bomb.size());
			append(file, ph);
			file.insert(file.end(), bomb.begin(), bomb.end());
		}
		CHECK(!parses(file));
	}
	{
		Sample s = makeReplay();
		firstHeader(s)->colors = 100;
		ReplayData r;
		CHECK(parseReplay(s.bytes.data(), s.bytes.size(), r));
		CHECK(r.players[0].header.colors == 5);
	}
	{
		// A replay in a folder named outside the ANSI code page loads on Windows too: the path is
		// UTF-8, and a narrow std::ifstream name would be read in the ANSI code page.
		const std::filesystem::path dir = std::filesystem::temp_directory_path() / ppvs::pathFromUtf8("pvs_test_replay_\xc3\xb1_\xe3\x83\x86\xe3\x82\xb9\xe3\x83\x88");
		std::filesystem::create_directories(dir);
		const std::string fileU8 = ppvs::utf8FromPath(dir) + "/\xe3\x83\xaa\xe3\x83\x97\xe3\x83\xac\xe3\x82\xa4.rvs";
		const Sample s = makeReplay();
		{
			std::ofstream f(ppvs::pathFromUtf8(fileU8), std::ios::binary | std::ios::trunc);
			f.write(reinterpret_cast<const char*>(s.bytes.data()), static_cast<std::streamsize>(s.bytes.size()));
		}
		ReplayData r;
		CHECK(readReplayFile(fileU8, r));
		CHECK(r.players.size() == 2);
		std::error_code ec;
		std::filesystem::remove_all(dir, ec);
	}
	{
		// Where a new replay is saved. The opponent's name comes from the network.
		const std::string base = "/home/u/.local/share/PuyoVS/User/Replays/";
		CHECK(replayFolderFor(base, false, 2, "Arle", "2026-12-09") == base + "Arle/2026-12-09/");
		CHECK(replayFolderFor(base, true, 2, "Arle", "2026-12-09") == base + "Spectator/2026-12-09/");
		CHECK(replayFolderFor(base, false, 4, "Arle", "2026-12-09") == base + "4p/2026-12-09/");
		CHECK(replayFolderFor("/data/User/Replays", false, 2, "Arle", "d") == "/data/User/Replays/Arle/d/");
		for (const char* evil : { "../../.config/autostart", "/etc", "C:\\Windows", "\\\\host\\share", "", "CON" }) {
			const std::string folder = replayFolderFor(base, false, 2, evil, "2026-12-09");
			CHECK(folder.rfind(base, 0) == 0);
			CHECK(folder.find("..") == std::string::npos);
			const std::string name = folder.substr(base.size(), folder.size() - base.size() - std::string("/2026-12-09/").size());
			CHECK(!name.empty() && name.find_first_of("/\\:") == std::string::npos);
		}
	}
	TEST_MAIN_END();
}
