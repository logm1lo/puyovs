#pragma once

// Parsing helpers for game messages received from other players.
//
// Everything that arrives here came through the server from another client, or from a replay
// file, so it is attacker-controlled. These functions never read past the input, never write to
// fixed-size buffers, and keep the positional field layout of the original sscanf() parsers so
// that older clients (b31) stay compatible.

#include <cstddef>
#include <string>
#include <vector>

namespace ppvs::net {

// Hard limits on received game messages.
constexpr size_t kMaxMessageLength = 2048;
constexpr size_t kMaxFields = 64;
constexpr size_t kMaxQueuedMessages = 1024;
constexpr size_t kMaxFieldStringLength = 512;

// Valid ranges for values that index arrays, drive loops or act as divisors.
constexpr int kMinColors = 3;
constexpr int kMaxColors = 5;
constexpr int kMaxSpiceSelect = 4; // Player::m_spice has 5 entries
constexpr int kMaxFeverCount = 7; // 0..7; FeverCounter::getPos() clamps its index to its 7 sprites
constexpr int kMaxChain = 99;
constexpr int kMaxRngReplay = 100000; // upper bound for rngcalled / turns replay loops
constexpr int kMaxPuyoColor = 4; // colors are 0..4
constexpr int kMaxGarbageQueue = 100000; // nuisance counts; keeps gq + cq sums far from INT_MAX
constexpr int kMaxMarginTimer = 60 * 60 * 60; // one hour of frames
constexpr int kMaxOnlinePlayers = 50; // same limit as the room creation dialog
// Piece positions from other players. The field is 6 x 15 and unused slots hold -10; the bound
// only keeps position * grid size and the drop loops far from INT_MIN/INT_MAX.
constexpr int kMaxNetPosition = 256;
// Most nuisance puyo dropped at once (Field::dropGarbage); a peer's g|N count is clamped to it.
constexpr int kMaxGarbageDrop = 30;

// Splits msg on sep. Returns at most maxFields fields; anything beyond is dropped.
std::vector<std::string> splitFields(const std::string& msg, char sep = '|', size_t maxFields = kMaxFields);

// Strict decimal integer parser: optional surrounding spaces, optional sign, digits only.
// Accepts values in [INT32_MIN, UINT32_MAX] and wraps them into int the same way the old
// sscanf("%i") call did on glibc, so random seeds sent as unsigned still round-trip.
bool parseInt(const std::string& text, int& out);

// Returns field index as int, or fallback when it is missing or not a number.
int intField(const std::vector<std::string>& fields, size_t index, int fallback = 0);

// Clamps v into [lo, hi].
constexpr int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// A piece position: intField() clamped to [-kMaxNetPosition, kMaxNetPosition]. Field accessors
// check the grid bounds themselves.
int positionField(const std::vector<std::string>& fields, size_t index);

// True when s only holds field cells ('0' to '6') and is at most maxLen long.
bool isFieldString(const std::string& s, size_t maxLen = kMaxFieldStringLength);

// Removes leading and trailing spaces.
std::string trimSpaces(const std::string& s);

// True when phase is one of the values of ppvs::Phase.
bool isKnownPhase(int phase);

// Decoded "spectate|..." update. Values are already range-checked.
struct SpectateUpdate {
	int phase = -1;
	std::string normalField;
	int feverMode = 0;
	std::string feverField;
	int feverCount = 0;
	int rngSeed = 0;
	int rngCalled = 0;
	int turns = 0;
	int colors = 4;
	int marginTimer = 0;
	int chain = 0;
	int currentFeverChain = 0;
	int normalGQ = 0;
	int feverGQ = 0;
	int predictedChain = 0;
	int allClear = 0;
};

// Parses a spectate update. Returns false (and leaves out untouched) when the message is not a
// spectate message, is too long, has a bad field string or an unknown phase.
bool parseSpectate(const std::string& msg, SpectateUpdate& out);

// Parses "s|N" or "c|N" (spice / color selection). Returns false when malformed or out of range.
bool parseSpiceSelect(const std::string& msg, char prefix, int& out);

// Checks a message before it is queued for a player. Rejects oversized messages, unknown
// formats and messages whose numeric fields are malformed or out of range.
bool isAcceptablePlayerMessage(const std::string& msg);

// Turns a name received from the network into something safe to use as one path component:
// only [A-Za-z0-9_-] survive (everything else becomes '_'), at most 32 characters, never empty,
// never "." or "..", and Windows device names (CON, NUL, COM1...) get a trailing '_'.
// An empty name gives fallback, which must itself be a safe component.
std::string sanitizeFileComponent(const std::string& name, const char* fallback = "player");

// Parses a character id received from the network. Returns false when it is not a valid
// ppvs::PuyoCharacter.
bool parseCharacter(const std::string& text, int& out);

}
