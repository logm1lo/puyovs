#pragma once

#include "Controller.h"
#include "GameSettings.h"
#include "Player.h"

#include <cstddef>
#include <string>
#include <vector>

namespace ppvs {

constexpr int kReplayVersion = 3;
// Limits for replay files, which are shared between players and therefore untrusted.
constexpr std::size_t kMaxReplayFileSize = 64 * 1024 * 1024;
constexpr int kMaxReplayVectorSize = 64 * 1024 * 1024;
// Sum of all decompressed blocks: 50 players x 2 x 64 MiB of zeros used to compress into a
// 6.5 MB file and allocate 6.4 GiB.
constexpr std::size_t kMaxReplayDecompressedTotal = 64 * 1024 * 1024;

struct ReplayHeader {
	char mw[4]; // = {'R','P','V','S'}
	short versionNumber;
	char date[11]; // = "YYYY:MM:DD"
	char time[9]; // = "HH:MM:SS"
	int duration; // (number of frames)
	char numberOfActivePlayers;
	unsigned int randomSeed;
};

struct ReplayPlayerData {
	ReplayPlayerHeader header {}; // name is NUL-terminated, type/character/colors validated
	std::vector<ControllerEvent> events;
	std::vector<MessageEvent> messages; // every message NUL-terminated
};

struct ReplayData {
	ReplayHeader header {};
	ReplayRuleSetHeader rules {}; // numPlayers validated; ruleSetType is not (never used as an index)
	std::vector<ReplayPlayerData> players;
};

// Parses a whole replay file held in memory. Returns false, leaving out unspecified, unless
// every header and block is valid: magic and version, 1..50 players, each compressed block
// inside the file and inflating to exactly the size its header claims (at most 64 MiB).
bool parseReplay(const unsigned char* data, std::size_t size, ReplayData& out);

// Reads at most kMaxReplayFileSize bytes from pathU8 and parses them.
bool readReplayFile(const std::string& pathU8, ReplayData& out);

// The folder a new replay goes in, as UTF-8: base/Spectator/, base/<N>p/ for more than two
// players, or base/<opponent>/, then the date (YYYY-MM-DD). The opponent's name comes from the
// network and goes through net::sanitizeFileComponent, so it cannot shape the path.
std::string replayFolderFor(const std::string& base, bool spectating, std::size_t numPlayers, const std::string& opponent, const std::string& date);

// XOR obfuscation used by replay blocks (not encryption).
void encode(const char* key, char* in, int length);

}
