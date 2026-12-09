// Fuzzes VorbisReader (libvorbis and the limits around it). Ogg sound and music files come from
// shared character and sound packs.

#include "../Audiolib/readers/vorbisreader.h"

#include <cstddef>
#include <cstdint>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	alib::Buffer buffer;
	buffer.append(data, size);

	// The reader owns and deletes the stream.
	alib::VorbisReader reader(new alib::MemoryStream(buffer));
	if (reader.error())
		return 0;

	const int channels = reader.numChannels();
	if (channels < 1 || reader.sampleRate() < 1)
		__builtin_trap();

	// Stream checks the format the same way before it sizes its buffers (1 to 16 channels).
	if (channels > 16)
		return 0;

	constexpr int kChunk = 1024;
	std::vector<float> pcm(static_cast<size_t>(kChunk) * static_cast<size_t>(channels));

	// Reads until the end or the limit, so a looping file stops too.
	auto readUpTo = [&](long long limit) {
		long long total = 0;
		while (total < limit) {
			int frames = kChunk;
			reader.read(pcm.data(), frames);
			if (frames < 0 || frames > kChunk)
				__builtin_trap();
			if (frames == 0)
				break;
			total += frames;
		}
	};

	// The whole file through any loop, then again from the start after a reset (a seek).
	readUpTo(200000);
	reader.reset();
	readUpTo(50000);
	(void)reader.atEnd();
	return 0;
}
