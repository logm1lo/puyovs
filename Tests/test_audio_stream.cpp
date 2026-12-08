// Sound and music files come from shared packs. Checks:
// - LOOPSTART past the end of the stream used to make VorbisReader::read() recurse without
//   progress until the audio thread's stack overflowed (memory-findings R2).
// - A sample rate of 0x80000000 became INT_MIN and gave a negative buffer size (R3).
// - A valid loop still loops.
// - stop() frees the reader, even with no audio device (L3).

#include "check.h"

#include <alib/stream.h>
#include <string>
#include <vector>

static std::string dataDir;

static long long readFrames(alib::Stream& s, int calls)
{
	std::vector<float> buf(4096 * 2);
	long long total = 0;
	for (int i = 0; i < calls; ++i) {
		int frames = 4096;
		s.read(buf.data(), frames);
		if (frames <= 0)
			break;
		total += frames;
	}
	return total;
}

int main(int argc, char** argv)
{
	if (argc < 2) {
		std::fprintf(stderr, "usage: %s <Tests/data dir>\n", argv[0]);
		return 2;
	}
	dataDir = argv[1];

	{
		// Loop outside the stream: looping is dropped, the read ends.
		alib::Stream s((dataDir + "/loop_past_end.ogg").c_str());
		CHECK(!s.error());
		CHECK(s.setFormat(2, 44100));
		const long long frames = readFrames(s, 1000);
		CHECK(frames > 0);
		CHECK(frames < 4096LL * 1000);
	}
	{
		// A valid loop keeps producing audio for longer than the file is.
		alib::Stream plain((dataDir + "/../../Assets/User/Sounds/Default/allclear.ogg").c_str());
		CHECK(plain.setFormat(2, 44100));
		const long long once = readFrames(plain, 1000);

		alib::Stream s((dataDir + "/loop_valid.ogg").c_str());
		CHECK(s.setFormat(2, 44100));
		const long long looped = readFrames(s, 50);
		CHECK(once > 0);
		CHECK(looped > once * 3);
	}
	{
		// Header sample rate 0x80000000 is refused.
		alib::Stream s((dataDir + "/rate_int_min.ogg").c_str());
		CHECK(!s.setFormat(2, 44100));
		CHECK(s.error());
		std::vector<float> buf(4096 * 2);
		int frames = 4096;
		s.read(buf.data(), frames);
		CHECK(frames == 0);
	}
	{
		// stop() with no device frees the reader; the stream reports an error afterwards.
		alib::Stream s((dataDir + "/loop_valid.ogg").c_str());
		CHECK(s.setFormat(2, 44100));
		s.stop();
		CHECK(s.error());
		std::vector<float> buf(4096 * 2);
		int frames = 4096;
		s.read(buf.data(), frames);
		CHECK(frames == 0);
	}
	TEST_MAIN_END();
}
