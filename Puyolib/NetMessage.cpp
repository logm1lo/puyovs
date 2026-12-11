#include "NetMessage.h"

#include "RuleSet/RuleSet.h"
#include "global.h"

#include <cstdint>
#include <limits>

namespace ppvs::net {

std::vector<std::string> splitFields(const std::string& msg, const char sep, const size_t maxFields)
{
	std::vector<std::string> fields;
	if (maxFields == 0) {
		return fields;
	}
	size_t start = 0;
	while (fields.size() < maxFields) {
		const size_t pos = msg.find(sep, start);
		if (pos == std::string::npos) {
			fields.emplace_back(msg.substr(start));
			break;
		}
		fields.emplace_back(msg.substr(start, pos - start));
		start = pos + 1;
	}
	return fields;
}

std::string trimSpaces(const std::string& s)
{
	const size_t first = s.find_first_not_of(' ');
	if (first == std::string::npos) {
		return {};
	}
	const size_t last = s.find_last_not_of(' ');
	return s.substr(first, last - first + 1);
}

bool parseInt(const std::string& text, int& out)
{
	const std::string s = trimSpaces(text);
	if (s.empty() || s.size() > 11) {
		return false;
	}

	size_t i = 0;
	bool negative = false;
	if (s[0] == '-' || s[0] == '+') {
		negative = s[0] == '-';
		i = 1;
		if (s.size() == 1) {
			return false;
		}
	}

	int64_t value = 0;
	for (; i < s.size(); i++) {
		if (s[i] < '0' || s[i] > '9') {
			return false;
		}
		value = value * 10 + (s[i] - '0');
	}
	if (negative) {
		value = -value;
	}

	if (value < std::numeric_limits<int32_t>::min() || value > std::numeric_limits<uint32_t>::max()) {
		return false;
	}
	// Same wrap-around the old sscanf("%i") call produced for unsigned seeds.
	out = static_cast<int>(static_cast<uint32_t>(value));
	return true;
}

int positionField(const std::vector<std::string>& fields, const size_t index)
{
	return clampInt(intField(fields, index), -kMaxNetPosition, kMaxNetPosition);
}

int intField(const std::vector<std::string>& fields, const size_t index, const int fallback)
{
	int v = fallback;
	if (index < fields.size() && parseInt(fields[index], v)) {
		return v;
	}
	return fallback;
}

bool isFieldString(const std::string& s, const size_t maxLen)
{
	if (s.size() > maxLen) {
		return false;
	}
	for (const char c : s) {
		if (c < '0' || c > '6') {
			return false;
		}
	}
	return true;
}

bool isKnownPhase(const int phase)
{
	switch (static_cast<Phase>(phase)) {
	case Phase::PICKCOLORS:
	case Phase::IDLE:
	case Phase::GETREADY:
	case Phase::PREPARE:
	case Phase::MOVE:
	case Phase::CREATEPUYO:
	case Phase::DROPPUYO:
	case Phase::FALLPUYO:
	case Phase::SEARCHCHAIN:
	case Phase::DESTROYPUYO:
	case Phase::GARBAGE:
	case Phase::CHECKALLCLEAR:
	case Phase::DROPGARBAGE:
	case Phase::FALLGARBAGE:
	case Phase::CHECKLOSER:
	case Phase::WAITGARBAGE:
	case Phase::WAITCONFIRMGARBAGE:
	case Phase::CHECKFEVER:
	case Phase::PREPAREFEVER:
	case Phase::DROPFEVER:
	case Phase::CHECKENDFEVER:
	case Phase::ENDFEVER:
	case Phase::CHECKENDFEVERONLINE:
	case Phase::LOSEDROP:
	case Phase::WIN_IDLE:
	case Phase::WAITLOSE:
		return true;
	}
	return false;
}

bool parseSpectate(const std::string& msg, SpectateUpdate& out)
{
	// Layout written by Game::sendUpdate():
	// 0[spectate]1[phase]2[normal field + ' ']3[fever mode]4[fever field + ' ']5[fever count]
	// 6[rng seed]7[fever rng called]8[turns]9[colors]10[margin timer]11[chain]
	// 12[current fever chain]13[normal GQ]14[fever GQ]15[predicted chain]16[all clear]
	// The sender writes 15 values after "spectate" and the receiver always read 16 by position;
	// that mapping is kept as is so both sides keep agreeing.
	if (msg.size() > kMaxMessageLength) {
		return false;
	}
	const std::vector<std::string> f = splitFields(msg, '|', 32);
	if (f.size() < 2 || f[0] != "spectate") {
		return false;
	}

	SpectateUpdate u;
	if (!parseInt(f[1], u.phase) || !isKnownPhase(u.phase)) {
		return false;
	}

	u.normalField = f.size() > 2 ? trimSpaces(f[2]) : std::string();
	u.feverField = f.size() > 4 ? trimSpaces(f[4]) : std::string();
	if (!isFieldString(u.normalField) || !isFieldString(u.feverField)) {
		return false;
	}

	u.feverMode = intField(f, 3) != 0 ? 1 : 0;
	u.feverCount = clampInt(intField(f, 5), 0, kMaxFeverCount);
	u.rngSeed = intField(f, 6);
	u.rngCalled = clampInt(intField(f, 7), 0, kMaxRngReplay);
	u.turns = clampInt(intField(f, 8), 0, kMaxRngReplay);
	u.colors = clampInt(intField(f, 9, 4), kMinColors, kMaxColors);
	u.marginTimer = clampInt(intField(f, 10), 0, kMaxMarginTimer);
	u.chain = clampInt(intField(f, 11), 0, kMaxChain);
	u.currentFeverChain = clampInt(intField(f, 12), 0, kMaxChain);
	u.normalGQ = clampInt(intField(f, 13), 0, kMaxGarbageQueue);
	u.feverGQ = clampInt(intField(f, 14), 0, kMaxGarbageQueue);
	u.predictedChain = clampInt(intField(f, 15), 0, kMaxChain);
	u.allClear = intField(f, 16) != 0 ? 1 : 0;

	out = u;
	return true;
}

bool parseSpiceSelect(const std::string& msg, const char prefix, int& out)
{
	if (msg.size() > 32 || msg.size() < 3 || msg[0] != prefix || msg[1] != '|') {
		return false;
	}
	int v = 0;
	if (!parseInt(msg.substr(2), v) || v < 0 || v > kMaxSpiceSelect) {
		return false;
	}
	out = v;
	return true;
}

namespace {

// True when fields[1..count] all parse as ints and there are exactly count of them
// (a single trailing empty field is tolerated, as sprintf-built messages never add one but
// some senders might).
bool allInts(const std::vector<std::string>& fields, const size_t count)
{
	size_t n = fields.size() - 1;
	if (n == count + 1 && fields.back().empty()) {
		n = count;
	}
	if (n != count) {
		return false;
	}
	for (size_t i = 1; i <= count; i++) {
		int v = 0;
		if (!parseInt(fields[i], v)) {
			return false;
		}
	}
	return true;
}

bool isPuyoColor(const std::vector<std::string>& fields, const size_t index)
{
	const int v = intField(fields, index, -1);
	return v >= 0 && v <= kMaxPuyoColor;
}

}

bool isAcceptablePlayerMessage(const std::string& msg)
{
	if (msg.empty() || msg.size() > kMaxMessageLength) {
		return false;
	}

	if (msg == "d" || msg == "o" || msg == "n" || msg == "l" || msg == "fo" || msg == "fe" || msg == "fc"
		|| msg == "exit") {
		return true;
	}

	if (msg.size() < 3 || msg[1] != '|') {
		return false;
	}

	const std::vector<std::string> f = splitFields(msg, '|', 24);
	switch (msg[0]) {
	case 'g':
		return allInts(f, 1);
	case 's':
	case 'c': {
		int v = 0;
		return parseSpiceSelect(msg, msg[0], v);
	}
	case 'q':
		return allInts(f, 4);
	case 'm':
		// 0[m]1[timestamp]2-9[positions]10[big color]11[rotation]...17[button down]
		return allInts(f, 17);
	case 'p':
		// 0[p]1[color1]2[color2]3[big color]4-11[positions]12[score]13[drop bonus]
		// 14[margin time]15[divider]16[bonus eq]
		return allInts(f, 16) && isPuyoColor(f, 1) && isPuyoColor(f, 2) && isPuyoColor(f, 3);
	default:
		return false;
	}
}

std::string sanitizeFileComponent(const std::string& name, const char* fallback)
{
	std::string out;
	for (const char c : name) {
		if (out.size() >= 32) {
			break;
		}
		const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
		out += ok ? c : '_';
	}
	if (out.empty()) {
		out = fallback;
	}

	static const char* const kReserved[] = {
		"CON", "PRN", "AUX", "NUL",
		"COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
		"LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"
	};
	std::string upper;
	for (const char c : out) {
		upper += (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
	}
	for (const char* r : kReserved) {
		if (upper == r) {
			out += '_';
			break;
		}
	}
	return out;
}

bool parseCharacter(const std::string& text, int& out)
{
	int v = 0;
	if (!parseInt(text, v) || v < 0 || v >= kNumCharacters) {
		return false;
	}
	out = v;
	return true;
}

}
