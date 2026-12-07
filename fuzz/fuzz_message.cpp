// Fuzzes the game message parsers that handle text sent by other players.

#include "../Puyolib/NetMessage.h"

#include <cstddef>
#include <cstdint>
#include <string>

using namespace ppvs::net;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	const std::string msg(reinterpret_cast<const char*>(data), size);

	SpectateUpdate u;
	if (parseSpectate(msg, u)) {
		// Every value the game uses as an index, loop count or divisor must be in range.
		if (u.feverCount < 0 || u.feverCount > kMaxFeverCount) __builtin_trap();
		if (u.colors < kMinColors || u.colors > kMaxColors) __builtin_trap();
		if (u.rngCalled < 0 || u.rngCalled > kMaxRngReplay) __builtin_trap();
		if (u.turns < 0 || u.turns > kMaxRngReplay) __builtin_trap();
		if (u.chain < 0 || u.chain > kMaxChain) __builtin_trap();
		if (u.normalField.size() > kMaxFieldStringLength) __builtin_trap();
		if (u.feverField.size() > kMaxFieldStringLength) __builtin_trap();
	}

	int v = 0;
	if (parseSpiceSelect(msg, 's', v) && (v < 0 || v > kMaxSpiceSelect)) __builtin_trap();
	if (parseCharacter(msg, v) && (v < 0 || v > 23)) __builtin_trap();

	(void)isAcceptablePlayerMessage(msg);
	(void)splitFields(msg, '|');

	const std::string name = sanitizeFileComponent(msg);
	if (name.empty() || name.size() > 33) __builtin_trap();
	for (const char c : name) {
		const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
		if (!ok) __builtin_trap();
	}
	return 0;
}
