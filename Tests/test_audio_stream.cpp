// Sound and music files come from shared packs. Checks:
// - LOOPSTART past the end of the stream used to make VorbisReader::read() recurse without
//   progress until the audio thread's stack overflowed (memory-findings R2).
// - A sample rate of 0x80000000 became INT_MIN and gave a negative buffer size (R3).
// - A valid loop still loops.
// - stop() frees the reader, even with no audio device (L3).

#include "check.h"

#include <alib/stream.h>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

static std::string dataDir;

// A UTF-8 path that stays UTF-8 on Windows too, where a narrow path means the ANSI code page.
static std::filesystem::path utf8Path(const std::string& s)
{
#if defined(__cpp_char8_t)
	return std::filesystem::path(std::u8string(s.begin(), s.end()));
#else
	return std::filesystem::u8path(s);
#endif
}

// Little-endian WAV builder for the vgmstream RIFF cases.
static void put32(std::string& b, uint32_t v)
{
	for (int i = 0; i < 4; ++i)
		b.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}
static void put16(std::string& b, uint16_t v)
{
	b.push_back(static_cast<char>(v & 0xFF));
	b.push_back(static_cast<char>(v >> 8));
}
static std::string fmtChunk(uint16_t format, uint16_t channels, uint32_t rate, uint16_t blockAlign, uint16_t bits)
{
	std::string c = "fmt ";
	put32(c, 16);
	put16(c, format);
	put16(c, channels);
	put32(c, rate);
	put32(c, rate * blockAlign);
	put16(c, blockAlign);
	put16(c, bits);
	return c;
}
static std::string wav(const std::string& chunks)
{
	std::string b = "RIFF";
	put32(b, static_cast<uint32_t>(4 + chunks.size()));
	b += "WAVE" + chunks;
	return b;
}
static std::string dataChunk(uint32_t size)
{
	std::string c = "data";
	put32(c, size);
	c.append(size, '\0');
	return c;
}
// Writes bytes to dataDir/fileName and returns whether alib accepted it (and set a format).
static bool fileAccepted(const std::string& fileName, const std::string& bytes)
{
	const std::string path = dataDir + "/" + fileName;
	const std::filesystem::path fsPath = utf8Path(path);
	{
		std::ofstream f(fsPath, std::ios::binary);
		if (!f.write(bytes.data(), static_cast<std::streamsize>(bytes.size())))
			return false;
	}
	bool ok = false;
	{
		alib::Stream s(path.c_str());
		ok = !s.error() && s.setFormat(2, 44100);
		if (ok) {
			std::vector<float> buf(4096 * 2);
			int frames = 4096;
			s.read(buf.data(), frames);
		}
	}
	std::error_code ec;
	std::filesystem::remove(fsPath, ec);
	return ok;
}
static std::string readFile(const std::string& path)
{
	std::ifstream f(utf8Path(path), std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
static bool wavAccepted(const std::string& name, const std::string& bytes)
{
	return fileAccepted(name + ".wav", bytes);
}
// A mono PS2 VAGp file of silence. Mono VAGp is one of the types vgmstream pairs with a
// left/right companion file (try_dual_file_stereo).
static std::string monoVag()
{
	std::string b = "VAGp";
	auto be32 = [&b](uint32_t v) {
		for (int i = 3; i >= 0; --i)
			b.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
	};
	be32(0x20); // version; 4 would mean stereo
	be32(0);
	be32(0x100); // data size
	be32(22050); // sample rate
	b.append(0x30 - b.size(), '\0');
	b.append(0x100, '\0');
	return b;
}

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
		// A second setFormat that needs no conversion. allclear.ogg is 48 kHz mono, so the first
		// call creates a resampler and the second one drops it. The old code deleted it without
		// clearing the pointer, so the destructor freed it a second time.
		alib::Stream s((dataDir + "/../../Assets/User/Sounds/Default/allclear.ogg").c_str());
		CHECK(s.setFormat(2, 44100));
		CHECK(s.setFormat(1, 48000));
		CHECK(readFrames(s, 10) > 0);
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
		// An Ogg page with no segments (RFC 3533 allows it). The old stb_vorbis searched the
		// segment table backwards with an unsigned index, so it started at 4294967295 and read far
		// outside segments[255]; once that stopped, it read a stale segments[0] as the next packet.
		alib::Stream plain((dataDir + "/../../Assets/User/Sounds/Default/allclear.ogg").c_str());
		CHECK(plain.setFormat(2, 44100));
		const long long expected = readFrames(plain, 1000);

		// One file has the empty page between the header pages, the other between audio pages.
		for (const char* name : { "/empty_page.ogg", "/empty_page_audio.ogg" }) {
			alib::Stream s((dataDir + name).c_str());
			CHECK(!s.error());
			CHECK(s.setFormat(2, 44100));
			CHECK(readFrames(s, 1000) == expected);
		}
	}
	{
		// A floor1 X value of 0 repeats the implicit first point, which the Vorbis spec forbids.
		// The old stb_vorbis then found no lower neighbour for it and stored an uninitialised stack
		// value in the floor's neighbour table, later used as an index while decoding. libvorbis
		// refuses the file in floor1_unpack.
		alib::Stream s((dataDir + "/floor1_dup_x.ogg").c_str());
		s.setFormat(2, 44100);
		CHECK(s.error());
		CHECK(readFrames(s, 10) == 0);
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
	{
		// vgmstream only sees the extensions the music dialog offers. The same RIFF file plays as
		// .wav and is refused as .lwav (another vgmstream RIFF extension).
		const std::string wav = dataDir + "/../../Assets/Data/Lobby/alert.wav";
		alib::Stream ok(wav.c_str());
		CHECK(!ok.error());
		CHECK(ok.setFormat(2, 44100));

		const std::string lwav = dataDir + "/alert_copy.lwav";
		{
			const std::string bytes = readFile(wav);
			CHECK(!bytes.empty());
			std::ofstream out(utf8Path(lwav), std::ios::binary);
			CHECK(out.write(bytes.data(), static_cast<std::streamsize>(bytes.size())).good());
		}
		alib::Stream refused(lwav.c_str());
		CHECK(refused.error());
		std::remove(lwav.c_str());
	}
	{
		// vgmstream RIFF parser (file-parser-findings 3). Character voices are .wav files.
		const std::string pcm = fmtChunk(1, 1, 22050, 2, 16);
		CHECK(wavAccepted("riff_ok", wav(pcm + dataChunk(64))));

		// Chunk size 0xFFFFFFF8: the chunk loop added 0 forever (hang).
		std::string loop = pcm + dataChunk(64) + "junk";
		put32(loop, 0xFFFFFFF8u);
		CHECK(!wavAccepted("riff_negative_chunk", wav(loop)));

		// vgmstream keeps file names in 260-byte buffers. Names that do not fit are refused before
		// vgmstream sees them (it used to get a cut name, which in practice lost its extension and
		// was refused anyway); 259 characters still play. wavAccepted builds
		// dataDir + "/" + name + ".wav".
		const size_t fixed = dataDir.size() + 1 + 4;
		if (fixed + 1 < 259 && 259 - fixed <= 250) {
			CHECK(wavAccepted(std::string(259 - fixed, 'a'), wav(pcm + dataChunk(64))));
			CHECK(!wavAccepted(std::string(260 - fixed, 'b'), wav(pcm + dataChunk(64))));
		}

		// 0 channels: division by zero while counting samples.
		CHECK(!wavAccepted("riff_zero_channels", wav(fmtChunk(1, 0, 22050, 2, 16) + dataChunk(64))));

		// MS IMA with block_size == 4 * channels: division by zero in the decoder.
		CHECK(!wavAccepted("riff_ima_block", wav(fmtChunk(0x11, 1, 22050, 4, 4) + dataChunk(1))));

		// adtl label shorter than "Marker " and not terminated: read past the buffer.
		std::string list = "LIST";
		put32(list, 4 + 8 + 4 + 2);
		list += "adtl";
		list += "labl";
		put32(list, 4 + 2);
		put32(list, 1);
		list += "Ma";
		CHECK(wavAccepted("riff_short_label", wav(pcm + list + dataChunk(64))));

		// Sizes near the top of the range. Where off_t is 32 bits (MSVC), current_chunk + 8 +
		// chunk_size wrapped negative and passed the end check; riff_size + 8 wraps in 32-bit
		// unsigned arithmetic everywhere. On 64-bit Linux these were refused before too.
		std::string huge = pcm + dataChunk(64) + "junk";
		put32(huge, 0x7FFFFFF8u);
		CHECK(!wavAccepted("riff_huge_chunk", wav(huge)));
		std::string bigRiff = wav(pcm + dataChunk(64));
		bigRiff.replace(4, 4, "\xF8\xFF\xFF\xFF", 4); // riff_size 0xFFFFFFF8
		CHECK(!wavAccepted("riff_size_wraps", bigRiff));
		// Inside adtl the bad chunk only ends the loop-point search; the file still plays.
		std::string bigLabel = "LIST";
		put32(bigLabel, 4 + 8);
		bigLabel += "adtl";
		bigLabel += "labl";
		put32(bigLabel, 0x7FFFFFF8u);
		CHECK(wavAccepted("riff_huge_label", wav(pcm + bigLabel + dataChunk(64))));

		// try_dual_file_stereo turns ...left.vag into ...right.vag in a 260-byte buffer. A
		// 259-byte path put the terminator one byte past it (ASan: stack-buffer-overflow). The
		// file still plays as mono when there is no right file.
		CHECK(fileAccepted("song_left.vag", monoVag()));
		CHECK(fileAccepted("left.vag", monoVag()));
		const size_t prefix = dataDir.size() + 1; // dataDir + "/"
		const std::string tail = "left.vag";
		if (prefix + tail.size() < 259) {
			CHECK(fileAccepted(std::string(259 - prefix - tail.size(), 'a') + tail, monoVag()));
			CHECK(fileAccepted(std::string(258 - prefix - tail.size(), 'a') + tail, monoVag()));
			CHECK(fileAccepted(std::string(259 - prefix - tail.size(), 'a') + "Left.vag", monoVag()));
		}
	}
	{
		// Audiolib gets UTF-8 file names. On Windows they used to go to fopen, which reads them
		// in the ANSI code page, so a name outside it never opened. Written with byte escapes
		// so the source encoding doesn't matter: "\u00f1_\u30c6\u30b9\u30c8.ogg".
		const std::string ogg = readFile(dataDir + "/../../Assets/User/Sounds/Default/allclear.ogg");
		CHECK(!ogg.empty());
		CHECK(fileAccepted("\xc3\xb1_\xe3\x83\x86\xe3\x82\xb9\xe3\x83\x88.ogg", ogg));
	}
	TEST_MAIN_END();
}
