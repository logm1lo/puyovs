// Fuzzes the replay file parser (replays are shared between players).

#include "../Puyolib/ReplayFile.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	ppvs::ReplayData r;
	if (!ppvs::parseReplay(data, size, r))
		return 0;

	// What Game::loadReplay() relies on.
	if (r.rules.numPlayers < 1 || r.rules.numPlayers > 50 || r.players.size() != static_cast<size_t>(r.rules.numPlayers))
		__builtin_trap();
	for (const auto& p : r.players) {
		if (std::memchr(p.header.name, 0, sizeof(p.header.name)) == nullptr)
			__builtin_trap();
		if (static_cast<int>(p.header.character) >= ppvs::kNumCharacters)
			__builtin_trap();
		if (p.header.colors < 3 || p.header.colors > 5)
			__builtin_trap();
		for (const auto& m : p.messages) {
			if (std::memchr(m.message, 0, sizeof(m.message)) == nullptr)
				__builtin_trap();
		}
	}
	return 0;
}
