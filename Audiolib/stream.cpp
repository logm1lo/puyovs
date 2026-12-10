#include "stream.h"
#include "audiolib.h"
#include "resampler.h"
#include "samplereader.h"
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include <stdio.h>
#include <stdlib.h>

#include "readers/pcmreader.h"
#include "readers/vgmreader.h"
#include "readers/vorbisreader.h"

namespace alib {

namespace {

bool vgmstreamAllowed(const std::string& url)
{
	const size_t slash = url.find_last_of("/\\");
	const size_t dot = url.rfind('.');
	if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
		return false;
	std::string ext = url.substr(dot + 1);
	for (char& c : ext)
		c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
	static const char* const allowed[] = { "wav", "vag", "dsp", "stm", "adx", "xa" };
	for (const char* a : allowed) {
		if (ext == a)
			return true;
	}
	return false;
}

}

struct Stream::Priv {
	Priv() = default;
	~Priv()
	{
		delete reader;
	}

	static constexpr int kMinSampleRate = 1000;
	static constexpr int kMaxSampleRate = 384000;
	static constexpr int kMaxChannels = 16;

	int inNumChannels = 2, inSampleRate = 44100;
	int outNumChannels = 2, outSampleRate = 44100;
	bool needConversion = false, error = false, paused = false;
	float volume = 1.0f;
	bool music = false;
	StreamObserver* observer = nullptr;
	SampleReader* reader = nullptr;
	std::unique_ptr<Resampler> resampler;
	Buffer resamplingBuffer {};

	// Takes ownership of dataStream: a reader that gets created owns it (and deletes it), and
	// if no reader takes it, it is deleted here.
	void loadFromStream(BinaryStream* dataStream)
	{
		if (!dataStream || dataStream->error()) {
			delete dataStream;
			error = true;
			return;
		}

		// vgmstream (2012 code, hundreds of formats) only sees the formats the music dialog offers.
		// Everything else goes to the Ogg reader, which checks the content itself.
		if (vgmstreamAllowed(dataStream->url())) {
			ALIB_VGM_DETECT(reader, dataStream, dataStream);
		}
		ALIB_OGG_DETECT(reader, dataStream, dataStream);

		if (!reader) {
			delete dataStream;
			error = true;
		} else if (reader->error()) {
			error = true;
		}
	}

	void loadFromBuffer(Buffer& buffer)
	{
		// The stream used to be deleted here on error even when a reader owned it (double free).
		loadFromStream(new MemoryStream(buffer));
	}

	bool setFormat(int numChannels, int sampleRate)
	{
		if (!reader || error) {
			return false;
		}

		if (numChannels > 0) {
			outNumChannels = numChannels;
		}

		if (sampleRate > 1000) {
			outSampleRate = sampleRate;
		}

		inNumChannels = reader->numChannels();
		inSampleRate = reader->sampleRate();

		// Both come from the file header. A rate of 0x80000000 used to become INT_MIN and
		// produce a negative buffer size in read().
		if (inNumChannels < 1 || inNumChannels > kMaxChannels || inSampleRate < kMinSampleRate || inSampleRate > kMaxSampleRate) {
			error = true;
			return false;
		}

		needConversion = inNumChannels != outNumChannels || inSampleRate != outSampleRate;

		// A stream can be given a new format; the old resampler must not outlive it.
		resampler.reset();
		if (needConversion) {
			resampler = std::make_unique<Resampler>(inNumChannels, inSampleRate, outNumChannels, outSampleRate);
		}

		return true;
	}

	void read(float* buffer, int& length)
	{
		if (!reader || error || reader->atEnd()) {
			length = 0;
			return;
		}

		// If we're paused, just return an empty frame.
		if (paused) {
			const int numSamples = length * outNumChannels;
			for (int i = 0; i < numSamples; ++i) {
				buffer[i] = 0;
			}
			return;
		}

		if (!needConversion || !resampler) {
			reader->read(buffer, length);
			return;
		}

		if (inSampleRate == outSampleRate) {
			// The sample rates are the same, but the number of channels differs;
			// we need to upmix/downmix.
			// TODO: this "works" but it's non-sense. Upmix/downmix needs actual logic.
			std::vector<float> bufferIn(static_cast<size_t>(length) * static_cast<size_t>(inNumChannels));
			reader->read(bufferIn.data(), length);

			for (int i = 0; i < length; ++i) {
				for (int j = 0; j < outNumChannels; ++j) {
					buffer[i * outNumChannels + j] = bufferIn[static_cast<size_t>(i) * inNumChannels + j % inNumChannels];
				}
			}
		} else {
			// Rates and channel counts were range-checked in setFormat(), so this stays far
			// below INT_MAX; sizes are computed in size_t anyway.
			int fullLengthIn = static_cast<int>(static_cast<long long>(length) * inSampleRate / outSampleRate);
			int neededLengthIn = fullLengthIn;
			std::vector<float> bufferIn(static_cast<size_t>(fullLengthIn) * static_cast<size_t>(inNumChannels), 0.0f);
			memset(buffer, 0, sizeof(float) * static_cast<size_t>(length) * static_cast<size_t>(outNumChannels));

			const int recalled = resamplingBuffer.read(bufferIn.data(), static_cast<size_t>(neededLengthIn) * static_cast<size_t>(inNumChannels) * sizeof(float), 0) / (sizeof(float));
			neededLengthIn -= recalled / inNumChannels;
			int lengthInRecv = neededLengthIn;
			reader->read(bufferIn.data() + recalled, lengthInRecv);

			resamplingBuffer.append(bufferIn.data() + recalled, static_cast<size_t>(neededLengthIn) * static_cast<size_t>(inNumChannels) * sizeof(float));
			resampler->resample(bufferIn.data(), &fullLengthIn, buffer, &length);
			resamplingBuffer.removeFront(static_cast<size_t>(fullLengthIn) * static_cast<size_t>(inNumChannels) * sizeof(float));
		}
	}

	void reset()
	{
		if (reader && !error) {
			reader->reset();
		}
	}

	void stop()
	{
		// Callers hold the device mixer lock (Device::stop), so the audio thread is not
		// inside read() for this stream.
		delete reader;
		reader = nullptr;
		resampler.reset();
		error = true;
		observer = nullptr;
	}

	void pause()
	{
		paused = true;
	}

	void resume()
	{
		paused = false;
	}

	void signalEnd()
	{
		if (observer)
			observer->reachedEnd();
	}

	void signalLoop()
	{
		if (observer)
			observer->reachedLoop();
	}
};

Stream::Stream()
	: p(new Priv)
{
	p->error = true;
}

Stream::Stream(Buffer& buffer)
	: p(new Priv)
{
	p->loadFromBuffer(buffer);
}

Stream::Stream(BinaryStream* dataStream)
	: p(new Priv)
{
	p->loadFromStream(dataStream);
}

Stream::Stream(const char* filename)
	: p(new Priv)
{
	p->loadFromStream(new alib::FileStream(filename, "rb"));
}

Stream::Stream(const Stream& other)
	: p(other.p)
{
}

Stream::~Stream() = default;

Stream Stream::fromRaw(BinaryStream* dataStream, int channels, int freq)
{
	Stream stream = Stream();

	stream.p->error = false;
	stream.p->reader = new PCMReader(dataStream, channels, freq);

	return stream;
}

Buffer Stream::toRaw()
{
	constexpr int kChunkFrames = 4096;
	const size_t channels = numChannels() > 0 ? static_cast<size_t>(numChannels()) : 0;
	std::vector<float> buffer(kChunkFrames * channels);
	Buffer finalBuffer;

	while (channels > 0 && !atEnd()) {
		int frames = kChunkFrames;
		read(buffer.data(), frames);

		if (frames > 0) {
			finalBuffer.append(buffer.data(), static_cast<size_t>(frames) * channels * sizeof(float));
		}
	}

	return finalBuffer;
}

bool Stream::setFormat(int numChannels, int sampleRate)
{
	return p->setFormat(numChannels, sampleRate);
}

void Stream::read(float* buffer, int& bufferFrames)
{
	p->read(buffer, bufferFrames);
}

void Stream::reset()
{
	p->reset();
}

void Stream::stop()
{
	// Through the device, which takes the mixer lock and removes the stream from the mixer
	// first. Clearing the reader here directly raced with the audio thread.
	if (device)
		device->stop(*this);
	else
		p->stop();
}

void Stream::releaseReader()
{
	p->stop();
}

void Stream::pause()
{
	p->pause();
}

void Stream::resume()
{
	p->resume();
}

bool Stream::atEnd() const
{
	if (p->reader && !p->error) {
		return p->reader->atEnd();
	}

	return true;
}

void Stream::signalEnd()
{
	p->signalEnd();
}

void Stream::signalLoop()
{
	p->signalLoop();
}

bool Stream::hasLooped() const
{
	if (p->reader && !p->error) {
		return p->reader->hasLooped();
	}

	return false;
}

bool Stream::haveEnd() const
{
	if (p->reader && !p->error) {
		return p->reader->haveEnd();
	}

	return true;
}

bool Stream::error() const
{
	return p->error || p->reader->error();
}

int Stream::sampleRate() const
{
	return p->outSampleRate;
}

int Stream::numChannels() const
{
	return p->outNumChannels;
}

void Stream::setObserver(StreamObserver* observer)
{
	p->observer = observer;
}

float Stream::volume() const
{
	return p->volume;
}

bool Stream::isMusic() const
{
	return p->music;
}

void Stream::identifyAsMusic()
{
	p->music = true;
	p->volume = 0;
}

void Stream::setVolume(float volume)
{
	p->volume = volume;
}

}
