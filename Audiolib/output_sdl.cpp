#include "output.h"
#include "common.h"

#include <SDL.h>

namespace alib {

namespace {

class SdlOutput final : public Output {
public:
	SdlOutput(RenderCallback callback, void* user)
		: m_callback(callback)
		, m_user(user)
	{
	}

	~SdlOutput() override
	{
		// SDL_CloseAudioDevice waits for a running callback to return.
		if (m_device != 0)
			SDL_CloseAudioDevice(m_device);
		if (m_initialized)
			SDL_QuitSubSystem(SDL_INIT_AUDIO);
	}

	bool open()
	{
		if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
			ALIB_ERROR("Failed to initialize SDL audio: %s\n", SDL_GetError());
			return false;
		}
		m_initialized = true;

		SDL_AudioSpec want {};
		want.freq = 44100;
		want.format = AUDIO_F32SYS;
		want.channels = 2;
		want.samples = 4096;
		want.callback = &SdlOutput::callback;
		want.userdata = this;

		// Only the rate may differ from what we ask for (the mixer resamples). SDL converts the
		// sample format and channel count, so the callback always gets float stereo.
		SDL_AudioSpec have {};
		m_device = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
		if (m_device == 0) {
			ALIB_ERROR("Failed to open the audio device: %s\n", SDL_GetError());
			return false;
		}
		if (have.freq < 8000 || have.freq > 384000) {
			ALIB_ERROR("Audio device rate %d is out of range\n", have.freq);
			return false;
		}
		m_rate = have.freq;
		return true;
	}

	int sampleRate() const override { return m_rate; }
	int channels() const override { return 2; }
	void start() override { SDL_PauseAudioDevice(m_device, 0); }

private:
	static void callback(void* self, Uint8* stream, int len)
	{
		auto* o = static_cast<SdlOutput*>(self);
		const int frameBytes = static_cast<int>(sizeof(float)) * 2;
		o->m_callback(o->m_user, reinterpret_cast<float*>(stream), len / frameBytes);
	}

	RenderCallback m_callback;
	void* m_user;
	SDL_AudioDeviceID m_device = 0;
	bool m_initialized = false;
	int m_rate = 44100;
};

}

std::unique_ptr<Output> openOutput(RenderCallback callback, void* user)
{
	auto out = std::make_unique<SdlOutput>(callback, user);
	if (!out->open())
		return nullptr;
	return out;
}

}
