// Ogg sound and music files come from shared packs. The Vorbis comment reader of the old
// stb_vorbis copy trusted the length fields: 0xFFFFFFFF wrapped malloc(len + 1) to malloc(0) and
// the rest of the file was copied into it. libvorbis must refuse the same files. Also checks the
// limits VorbisReader adds around libvorbis: chained files that change format, the file size cap
// and loop points that do not fit in an int.

#include "../Audiolib/readers/vorbisreader.h"
#include "check.h"

#include <algorithm>
#include <alib/buffer.h>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

static std::vector<char> readFile(const std::string& path)
{
	std::ifstream in(path, std::ios::binary);
	return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

static bool writeFile(const std::string& path, const std::vector<char>& data)
{
	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	out.write(data.data(), static_cast<std::streamsize>(data.size()));
	return static_cast<bool>(out);
}

static void put32(std::vector<char>& d, size_t at, uint32_t v)
{
	for (int i = 0; i < 4; i++)
		d[at + i] = static_cast<char>((v >> (8 * i)) & 0xFF);
}

// Decodes the whole file (at most 10 M frames) and returns the frame count, or -1 on error.
static long long decodeAll(const std::string& path, int* channels = nullptr)
{
	auto* stream = alib::BinaryStream::openUrl(path.c_str(), "rb");
	if (!stream)
		return -1;
	alib::VorbisReader reader(stream);
	if (reader.error())
		return -1;
	if (channels)
		*channels = reader.numChannels();
	std::vector<float> buf(4096 * static_cast<size_t>(reader.numChannels()));
	long long total = 0;
	while (total < 10000000) {
		int frames = 4096;
		reader.read(buf.data(), frames);
		if (frames <= 0)
			break;
		total += frames;
	}
	return total;
}

// True when VorbisReader accepts the file and decodes at least one frame from it.
static bool opensAndPlays(const std::string& path)
{
	auto* stream = alib::BinaryStream::openUrl(path.c_str(), "rb");
	if (!stream)
		return false;
	alib::VorbisReader reader(stream); // owns the stream
	if (reader.error())
		return false;
	std::vector<float> buf(4096 * static_cast<size_t>(reader.numChannels()));
	int frames = 4096;
	reader.read(buf.data(), frames);
	return frames > 0;
}

int main(int argc, char** argv)
{
	if (argc < 4) {
		std::fprintf(stderr, "usage: %s <sample.ogg> <scratch dir> <Tests/data dir>\n", argv[0]);
		return 2;
	}
	const std::vector<char> original = readFile(argv[1]);
	CHECK(original.size() > 100);

	// Find the comment header packet: 0x03 "vorbis", then the 32-bit vendor length.
	const std::string magic("\x03vorbis", 7);
	const auto it = std::search(original.begin(), original.end(), magic.begin(), magic.end());
	CHECK(it != original.end());
	const size_t vendorLenAt = static_cast<size_t>(it - original.begin()) + 7;
	uint32_t vendorLen = 0;
	for (int i = 0; i < 4; i++)
		vendorLen |= static_cast<uint32_t>(static_cast<unsigned char>(original[vendorLenAt + i])) << (8 * i);
	const size_t numCommentsAt = vendorLenAt + 4 + vendorLen;

	CHECK(opensAndPlays(argv[1]));

	const std::string dir = argv[2];
	struct Case {
		const char* name;
		size_t at;
		uint32_t value;
	} cases[] = {
		{ "vendor_len_max", vendorLenAt, 0xFFFFFFFFu },
		{ "vendor_len_huge", vendorLenAt, 0x7FFFFFFFu },
		{ "num_comments_max", numCommentsAt, 0xFFFFFFFFu },
		{ "num_comments_wrap", numCommentsAt, 0x20000001u }, // * sizeof(char*) wraps on 32-bit
	};
	for (const Case& c : cases) {
		std::vector<char> data = original;
		put32(data, c.at, c.value);
		const std::string path = dir + "/" + c.name + ".ogg";
		CHECK(writeFile(path, data));
		CHECK(!opensAndPlays(path));
		std::remove(path.c_str());
	}

	// Chained files whose second link has another channel count: decoding stops where the
	// second link starts.
	const std::string soundsDir = std::string(argv[1]).substr(0, std::string(argv[1]).rfind('/'));
	const std::vector<char> stereo = readFile(soundsDir + "/lose.ogg");
	CHECK(stereo.size() > 100);
	{
		std::vector<char> chained = original;
		chained.insert(chained.end(), stereo.begin(), stereo.end());
		const std::string path = dir + "/chained_mono_stereo.ogg";
		CHECK(writeFile(path, chained));
		int channels = 0;
		CHECK(decodeAll(path, &channels) == decodeAll(argv[1]));
		CHECK(channels == 1);
		std::remove(path.c_str());
	}
	{
		// Stereo then mono: without the check the reader would read pcm[1] of the mono link,
		// which libvorbis never allocated (ASan reports it).
		std::vector<char> chained = stereo;
		chained.insert(chained.end(), original.begin(), original.end());
		const std::string path = dir + "/chained_stereo_mono.ogg";
		CHECK(writeFile(path, chained));
		int channels = 0;
		CHECK(decodeAll(path, &channels) == decodeAll(soundsDir + "/lose.ogg"));
		CHECK(channels == 2);
		std::remove(path.c_str());
	}

	// Files over the 64 MiB cap are refused before libvorbis sees them.
	{
		const std::string path = dir + "/too_big.ogg";
		CHECK(writeFile(path, original));
		std::FILE* f = std::fopen(path.c_str(), "r+b");
		CHECK(f != nullptr);
		if (f) {
			std::fseek(f, 64L * 1024 * 1024, SEEK_SET); // sparse on most file systems
			std::fputc(0, f);
			std::fclose(f);
		}
		CHECK(!opensAndPlays(path));
		std::remove(path.c_str());
	}

	// Found by fuzz_vorbis: a codebook fails decoder setup on the first read. libvorbis keeps the
	// zeroed books, and the setup after reset() (a replayed sound effect) used them and divided
	// by zero in res0.c (SIGFPE). The reader now stops calling libvorbis after the first error.
	{
		const std::string path = std::string(argv[3]) + "/zero_book_reinit.ogg";
		auto* stream = alib::BinaryStream::openUrl(path.c_str(), "rb");
		CHECK(stream != nullptr);
		if (stream) {
			alib::VorbisReader reader(stream);
			if (!reader.error()) {
				std::vector<float> buf(4096 * static_cast<size_t>(reader.numChannels()));
				for (int pass = 0; pass < 3; ++pass) {
					for (int i = 0; i < 100; ++i) {
						int frames = 4096;
						reader.read(buf.data(), frames);
						if (frames <= 0)
							break;
					}
					reader.reset();
				}
				CHECK(reader.atEnd());
			}
		}
	}

	// Found by fuzz_vorbis: a seek before the first granule position. ov_pcm_seek put in a page
	// whose header had been overwritten in the sync buffer, and libogg then moved a negative
	// number of bytes (ASan: negative-size-param). The reader no longer calls ov_pcm_seek.
	{
		const std::string path = std::string(argv[3]) + "/stale_page_seek.ogg";
		auto* stream = alib::BinaryStream::openUrl(path.c_str(), "rb");
		CHECK(stream != nullptr);
		if (stream) {
			alib::VorbisReader reader(stream);
			if (!reader.error()) {
				std::vector<float> buf(4096 * static_cast<size_t>(reader.numChannels()));
				for (int pass = 0; pass < 3; ++pass) {
					for (int i = 0; i < 100; ++i) {
						int frames = 4096;
						reader.read(buf.data(), frames);
						if (frames <= 0)
							break;
					}
					reader.reset();
				}
			}
		}
	}

	// Seeking decodes forward from the start, and must land on the same samples: the first frames
	// after reset() match the first read, and the frames after the loop end repeat the ones from
	// LOOPSTART (loop_valid.ogg: LOOPSTART=1000, LOOPLENGTH=2000, mono).
	{
		auto readFirst = [](alib::VorbisReader& reader, int count) {
			const size_t channels = static_cast<size_t>(reader.numChannels());
			std::vector<float> out(static_cast<size_t>(count) * channels);
			int got = 0;
			while (got < count) {
				int frames = count - got;
				reader.read(out.data() + static_cast<size_t>(got) * channels, frames);
				if (frames <= 0)
					break;
				got += frames;
			}
			out.resize(static_cast<size_t>(got) * channels);
			return out;
		};
		alib::VorbisReader plain(alib::BinaryStream::openUrl(argv[1], "rb"));
		CHECK(!plain.error());
		const std::vector<float> first = readFirst(plain, 20000);
		plain.reset();
		CHECK(first.size() == 20000 && readFirst(plain, 20000) == first);

		const std::string loopPath = std::string(argv[3]) + "/loop_valid.ogg";
		alib::VorbisReader looped(alib::BinaryStream::openUrl(loopPath.c_str(), "rb"));
		CHECK(!looped.error() && looped.numChannels() == 1);
		const std::vector<float> pcm = readFirst(looped, 6000);
		CHECK(pcm.size() == 6000);
		if (pcm.size() == 6000)
			CHECK(std::equal(pcm.begin() + 3000, pcm.begin() + 5000, pcm.begin() + 1000));
	}

	// LOOPSTART=99999999999 does not fit in an int (atoi was undefined there) and LOOPLENGTH=-5
	// is negative: both count as no loop, so the file plays once, with no hang or crash.
	CHECK(decodeAll(std::string(argv[3]) + "/loop_huge.ogg") == decodeAll(argv[1]));
	TEST_MAIN_END();
}
