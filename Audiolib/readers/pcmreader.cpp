#include "pcmreader.h"

namespace alib
{

struct PCMReader::Priv
{
	BinaryStream* dataStream;
	int channels, freq;
};

PCMReader::PCMReader(BinaryStream* dataStream, int channels, int freq)
	: p(new Priv)
{
	p->dataStream = dataStream;
	p->channels = channels;
	p->freq = freq;
}

PCMReader::~PCMReader()
{
	delete p->dataStream;
	delete p;
}

void PCMReader::read(float* buffer, int& bufferFrames)
{
	const size_t frameSize = static_cast<size_t>(p->channels) * sizeof(float);
	if (frameSize == 0 || bufferFrames <= 0) {
		bufferFrames = 0;
		return;
	}

	const int bytesRead = p->dataStream->read(buffer, static_cast<size_t>(bufferFrames) * frameSize);

	bufferFrames = bytesRead > 0 ? static_cast<int>(static_cast<size_t>(bytesRead) / frameSize) : 0;
}

void PCMReader::reset()
{
	p->dataStream->rewind();
}

bool PCMReader::atEnd() const
{
	return p->dataStream->eof();
}

bool PCMReader::haveEnd() const
{
	return p->dataStream->hasEof();
}

bool PCMReader::error() const
{
	return p->dataStream->error();
}

int PCMReader::numChannels() const
{
	return p->channels;
}

int PCMReader::sampleRate() const
{
	return p->freq;
}

bool PCMReader::hasLooped()
{
	return false;
}

}
