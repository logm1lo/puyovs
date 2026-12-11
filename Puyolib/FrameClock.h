#pragma once

#include <cstdint>

namespace ppvs {

// Paces fixed-length game frames from a millisecond counter such as timeGetTime().
//
// On Windows timeGetTime() is a 32-bit count that wraps every 49.7 days of uptime. Every
// comparison here uses the 32-bit difference between two readings, which stays correct across
// the wrap as long as the readings are less than 24.8 days apart. The Linux stand-in in global.h
// returns 64-bit epoch milliseconds; truncating it to 32 bits gives the same differences.
class FrameClock {
public:
	// 1000 / 60 in whole milliseconds, as the game has always used (62.5 frames per second).
	static constexpr std::uint32_t kStepMs = 1000 / 60;
	// The most frames one call runs to catch up after a stall (about one second). Past that the
	// backlog is dropped, so a suspended laptop or a debugger pause doesn't make the next call
	// run the game once for every frame it missed.
	static constexpr unsigned kMaxFrames = 60;

	void start(std::uint32_t now) { m_next = now + kStepMs; }

	// How many frames to run at `now`: 0 while the next frame isn't due yet.
	unsigned framesDue(std::uint32_t now)
	{
		if (behind(now) < 0)
			return 0;
		unsigned frames = 1;
		m_next += kStepMs;
		while (behind(now) > 0) {
			if (frames == kMaxFrames) {
				m_next = now + kStepMs;
				break;
			}
			++frames;
			m_next += kStepMs;
		}
		return frames;
	}

private:
	// Milliseconds `now` is past the next frame's time; negative when it is still ahead.
	std::int32_t behind(std::uint32_t now) const { return static_cast<std::int32_t>(now - m_next); }

	std::uint32_t m_next = 0;
};

} // namespace ppvs
