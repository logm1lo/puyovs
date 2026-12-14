#include "audiolib.h"
#include "fast_mutex.h"
#include "mixer.h"
#include "output.h"

#include <mutex>

using namespace tthread;

namespace alib {

Device* device = nullptr;
static int deviceUsers = 0;

Device* open()
{
	if (!device) {
		device = new Device;
	}
	deviceUsers++;
	return device;
}

void close()
{
	// Both music players open and close the shared device; it used to be deleted twice.
	if (deviceUsers > 0 && --deviceUsers == 0) {
		delete device;
		device = nullptr;
	}
}

struct Device::Priv {
	SoftwareMixer mixer;
	fast_mutex mixmutex;
	std::unique_ptr<Output> output;

	static void render(void* self, float* samples, int frames)
	{
		static_cast<Priv*>(self)->renderFrames(samples, frames);
	}

	void renderFrames(float* samples, int frames)
	{
		if (!samples || frames <= 0)
			return;
		std::lock_guard<fast_mutex> lock(mixmutex);
		mixer.read(samples, frames);
	}
};

Device::Device(bool withOutput)
	: p(new Priv)
{
	if (withOutput)
		p->output = openOutput(&Priv::render, p);
	if (p->output) {
		p->mixer.setFormat(p->output->sampleRate(), p->output->channels());
		p->output->start();
	}
}

Device::~Device()
{
	// Stop the output first: after this no audio thread is inside render().
	p->output.reset();
	delete p;
}

void Device::render(float* samples, int frames)
{
	p->renderFrames(samples, frames);
}

bool Device::hasOutput() const
{
	return p->output != nullptr;
}

int Device::sampleRate() const
{
	return p->mixer.sampleRate();
}

int Device::channels() const
{
	return p->mixer.numChannels();
}

void Device::stop(Stream& stm)
{
	p->mixmutex.lock();
	p->mixer.stop(stm);
	stm.releaseReader();
	p->mixmutex.unlock();
}

bool Device::play(const Stream& stm)
{
	p->mixmutex.lock();
	bool playing = p->mixer.play(stm);
	p->mixmutex.unlock();
	return playing;
}

void Device::setVolume(float volume)
{
	p->mixmutex.lock();
	p->mixer.setVolume(volume);
	p->mixmutex.unlock();
}

void Device::setSoundVolume(float volume)
{
	p->mixmutex.lock();
	p->mixer.setSoundVolume(volume);
	p->mixmutex.unlock();
}

void Device::setMusicVolume(float volume)
{
	p->mixmutex.lock();
	p->mixer.setMusicVolume(volume);
	p->mixmutex.unlock();
}

}
