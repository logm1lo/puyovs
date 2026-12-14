// The sound device mixes through Device::render(), which the platform output (SDL on desktop,
// AAudio on Android) calls from its audio thread. Checks:
// - render() gives exactly what the stream decodes, scaled by the volume, and silence after stop.
// - Bad frame counts and a null buffer are ignored.
// - With no usable output the device still works and keeps the default format. The old code
//   read the format from SDL's result even when opening failed (uninitialized values).
// - Destroying a device while its output is running returns (the output stops before the mixer
//   goes away).

#include "check.h"

#include <alib/audiolib.h>
#include <alib/stream.h>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>
#include <string>
#include <vector>

static void setEnv(const char* name, const char* value)
{
#ifdef _WIN32
	_putenv_s(name, value);
#else
	setenv(name, value, 1);
#endif
}

static bool allZero(const std::vector<float>& v)
{
	for (float f : v)
		if (f != 0.0f)
			return false;
	return true;
}

int main(int argc, char** argv)
{
	const std::string dataDir = argc > 1 ? argv[1] : ".";
	const std::string ogg = dataDir + "/../../Assets/User/Sounds/Default/allclear.ogg";
	constexpr int kChunk = 512;
	constexpr int kChunks = 16;

	{
		alib::Device dev(false);
		CHECK(!dev.hasOutput());
		CHECK(dev.sampleRate() == 44100);
		CHECK(dev.channels() == 2);

		std::vector<float> out(kChunk * 2, 1.0f);
		dev.render(nullptr, kChunk);
		dev.render(out.data(), 0);
		dev.render(out.data(), -kChunk);
		CHECK(out[0] == 1.0f); // untouched
		dev.render(out.data(), kChunk);
		CHECK(allZero(out)); // nothing playing

		alib::Stream played(ogg.c_str());
		alib::Stream reference(ogg.c_str());
		CHECK(!played.error() && !reference.error());
		CHECK(reference.setFormat(2, 44100));
		reference.reset();
		CHECK(dev.play(played));

		bool heardSomething = false;
		for (int c = 0; c < kChunks; ++c) {
			std::vector<float> want(kChunk * 2, 0.0f);
			int frames = kChunk;
			reference.read(want.data(), frames);
			dev.render(out.data(), kChunk);
			bool same = true;
			for (int i = 0; i < frames * 2; ++i)
				same = same && out[i] == want[i];
			CHECK(same);
			heardSomething = heardSomething || !allZero(out);
		}
		CHECK(heardSomething);

		// Half volume halves every sample.
		dev.setSoundVolume(0.5f);
		{
			std::vector<float> want(kChunk * 2, 0.0f);
			int frames = kChunk;
			reference.read(want.data(), frames);
			dev.render(out.data(), kChunk);
			bool half = true;
			for (int i = 0; i < frames * 2; ++i)
				half = half && std::fabs(out[i] - want[i] * 0.5f) < 1e-6f;
			CHECK(half);
		}

		dev.stop(played);
		dev.render(out.data(), kChunk);
		CHECK(allZero(out));
	}

	{
		// No such SDL driver: no output, but a working device with the default format.
		setEnv("SDL_AUDIODRIVER", "pvs-no-such-driver");
		alib::Device dev;
		CHECK(!dev.hasOutput());
		CHECK(dev.sampleRate() == 44100);
		CHECK(dev.channels() == 2);
		alib::Stream s(ogg.c_str());
		CHECK(dev.play(s));
		std::vector<float> out(kChunk * 2, 0.0f);
		dev.render(out.data(), kChunk);
		dev.stop(s);
	}

	{
		// SDL's dummy driver runs a real audio thread. First make sure that thread really pulls
		// samples through render(): a 37 ms sound must reach its end.
		setEnv("SDL_AUDIODRIVER", "dummy");
		{
			alib::Device dev;
			CHECK(dev.hasOutput());
			alib::Stream s((dataDir + "/../../Assets/User/Sounds/Default/cursor.ogg").c_str());
			CHECK(dev.play(s));
			bool ended = false;
			for (int i = 0; i < 300 && !ended; ++i) {
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
				ended = s.atEnd();
			}
			CHECK(ended);
		}
		// Then destroy devices while they play.
		for (int i = 0; i < 5; ++i) {
			alib::Device dev;
			CHECK(dev.hasOutput());
			CHECK(dev.sampleRate() >= 8000 && dev.sampleRate() <= 384000);
			CHECK(dev.channels() == 2);
			alib::Stream s(ogg.c_str());
			CHECK(dev.play(s));
			std::this_thread::sleep_for(std::chrono::milliseconds(20 * i));
		}
	}

	TEST_MAIN_END();
}
