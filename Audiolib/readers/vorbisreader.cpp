#include "vorbisreader.h"

#include <vorbis/vorbisfile.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace alib {

#ifdef ALIB_OGG_SUPPORT
namespace {

// Sound and music files come from shared packs. libvorbis puts no limit on the size of a packet
// or a comment, so the file size bounds what it can allocate. Real game music is far smaller.
constexpr long kMaxVorbisFileSize = 64L * 1024 * 1024;

// Holes (lost or damaged pages) and loop seeks give no samples. This many in a row with no
// progress ends the read, so a broken file or loop cannot spin.
constexpr int kMaxStalls = 16;

size_t streamRead(void* ptr, size_t size, size_t nmemb, void* source)
{
	if (size == 0 || nmemb == 0) {
		return 0;
	}
	size_t bytes = nmemb > SIZE_MAX / size ? SIZE_MAX : size * nmemb;
	bytes = std::min(bytes, static_cast<size_t>(INT_MAX));
	const int got = static_cast<BinaryStream*>(source)->read(ptr, bytes);
	return got > 0 ? static_cast<size_t>(got) / size : 0;
}

int streamSeek(void* source, ogg_int64_t offset, int whence)
{
	if (offset < LONG_MIN || offset > LONG_MAX) {
		return -1;
	}
	using Origin = BinaryStream::SeekOrigin;
	const Origin origin = whence == SEEK_SET ? Origin::Beginning
		: whence == SEEK_END                 ? Origin::End
											 : Origin::Current;
	return static_cast<BinaryStream*>(source)->seek(static_cast<long>(offset), origin) ? 0 : -1;
}

long streamTell(void* source)
{
	return static_cast<BinaryStream*>(source)->tell();
}

// A loop point from a comment: a whole non-negative number that fits in an int, else 0 ("none").
// atoi() was used before; its result is undefined when the number does not fit.
int parseLoopPoint(const char* text)
{
	if (!text) {
		return 0;
	}
	while (std::isspace(static_cast<unsigned char>(*text))) {
		++text;
	}
	if (*text < '0' || *text > '9') {
		return 0;
	}
	errno = 0;
	char* end = nullptr;
	const long long v = std::strtoll(text, &end, 10);
	while (std::isspace(static_cast<unsigned char>(*end))) {
		++end;
	}
	if (errno != 0 || v > INT_MAX || *end != '\0') {
		return 0;
	}
	return static_cast<int>(v);
}

}

struct VorbisReader::Priv
{
	explicit Priv(BinaryStream* strm)
		: strm(strm)
	{
		if (strm->seekable() && strm->size() > kMaxVorbisFileSize) {
			ALIB_RETURN_ERROR("Vorbis file larger than %ld bytes\n", kMaxVorbisFileSize);
		}

		ov_callbacks callbacks {};
		callbacks.read_func = streamRead;
		callbacks.seek_func = strm->seekable() ? streamSeek : nullptr;
		callbacks.close_func = nullptr; // the stream is deleted in ~Priv
		callbacks.tell_func = strm->seekable() ? streamTell : nullptr;

		const int err = ov_open_callbacks(strm, &file, nullptr, 0, callbacks);
		if (err < 0) {
			ALIB_RETURN_ERROR("Error loading vorbis stream [%d]\n", err);
		}
		opened = true;

		const vorbis_info* info = ov_info(&file, -1);
		if (!info || info->channels < 1 || info->rate < 1 || info->rate > INT_MAX) {
			ALIB_RETURN_ERROR("Bad vorbis stream format\n");
		}
		numChannels = info->channels;
		sampleRate = static_cast<int>(info->rate);

		// A forged granule position can claim any length; one that does not fit counts as unknown.
		const ogg_int64_t total = strm->seekable() ? ov_pcm_total(&file, -1) : -1;
		numSamples = total > 0 && total <= INT_MAX ? static_cast<int>(total) : 0;

		readLoopPoints();
		error = false;
	}

	~Priv()
	{
		if (opened) {
			ov_clear(&file);
		}
		delete strm;
	}

	BinaryStream* strm = nullptr;
	OggVorbis_File file {};
	bool opened = false;
	bool ended = false;
	// Set after libvorbis reports a decode error (other than a hole) or a failed seek. From then on
	// nothing calls into libvorbis except ov_clear. libvorbis (1.3.7 and master) leaves zeroed
	// codebooks behind when decoder setup fails, and the next setup on the same file, which a
	// seek or the next read does, decodes with them and divides by zero in res0.c. Sound effects
	// are reset and replayed, and music loops, so that second setup always came.
	bool failed = false;
	int loopStart = 0, loopEnd = 0, loopLen = 0, cursor = 0;
	int sampleRate = 0, numChannels = 0, numSamples = 0;
	bool error = true;
	std::vector<float> skipBuffer; // decoded and dropped by seekTo

	void readLoopPoints()
	{
		vorbis_comment* comments = ov_comment(&file, -1);
		if (!comments) {
			return;
		}
		// vorbis_comment_query compares tag names without regard to case.
		loopStart = parseLoopPoint(vorbis_comment_query(comments, "LOOPSTART", 0));
		loopLen = parseLoopPoint(vorbis_comment_query(comments, "LOOPLENGTH", 0));
		if (loopLen == 0) {
			// Older packs spell it LOOP_LENGTH.
			loopLen = parseLoopPoint(vorbis_comment_query(comments, "LOOP_LENGTH", 0));
		}
		if (loopStart == 0) {
			loopStart = parseLoopPoint(vorbis_comment_query(comments, "LOOP_START", 0));
		}

		if (loopLen > 0) {
			const long long end = static_cast<long long>(loopStart) + loopLen;
			loopEnd = end > INT_MAX ? INT_MAX : static_cast<int>(end);
		} else {
			loopEnd = numSamples;
		}

		// A loop must lie inside the stream. LOOPSTART past the end used to make read()
		// recurse without progress until the audio thread's stack overflowed.
		if (loopLen > 0 && numSamples > 0 && (loopStart >= numSamples || loopEnd > numSamples)) {
			loopEnd = loopStart = loopLen = 0;
		}
	}

	// Decodes up to maxFrames frames into out (interleaved). Returns the number of frames, 0 at
	// the end of the stream, or -1 for a hole that gave no samples.
	int decode(float* out, int maxFrames)
	{
		float** pcm = nullptr;
		int link = 0;
		const long got = ov_read_float(&file, &pcm, maxFrames, &link);
		if (got == OV_HOLE) {
			return -1;
		}
		if (got < 0) {
			failed = true;
		}
		if (got <= 0) {
			ended = true;
			return 0;
		}
		// A chained file can change format between links. The output is interleaved for the first
		// link's channel count: a later link with fewer channels has no pcm[c] for the rest, and
		// one with another rate would play at the wrong speed. Stop at such a link.
		const vorbis_info* info = ov_info(&file, -1);
		if (!info || info->channels != numChannels || info->rate != sampleRate || got > maxFrames) {
			ended = true;
			return 0;
		}
		const int frames = static_cast<int>(got);
		for (int f = 0; f < frames; ++f) {
			for (int c = 0; c < numChannels; ++c) {
				out[static_cast<size_t>(f) * numChannels + c] = pcm[c][f];
			}
		}
		return frames;
	}

	void read(float* buffer, int& length)
	{
		if (error || length <= 0) {
			length = 0;
			return;
		}

		const bool looping = loopLen > 0 && numSamples > 0;
		int wantLen = length, total = 0, stalls = 0;
		while (wantLen > 0 && stalls < kMaxStalls && !failed) {
			if (looping && cursor >= loopEnd) {
				if (!seekTo(loopStart)) {
					break;
				}
				++stalls;
				continue;
			}
			if (ended) {
				break;
			}

			int chunk = wantLen;
			if (looping) {
				chunk = std::min(chunk, loopEnd - cursor);
			}
			const int got = decode(buffer, chunk);
			if (got < 0) {
				++stalls;
				continue;
			}
			if (got == 0) {
				if (!looping) {
					break;
				}
				// The stream ended before the loop end it claimed: loop from here.
				loopEnd = cursor;
				continue;
			}
			stalls = 0;
			cursor += got;
			buffer += static_cast<size_t>(got) * numChannels;
			wantLen -= got;
			total += got;
		}

		length = total;
	}

	// Seeks by going back to the start with ov_raw_seek and decoding forward to the sample, as the
	// old stb_vorbis reader did. ov_pcm_seek is not used: when its target lies before the first
	// granule position, ov_pcm_seek_page puts in the last page its bisection read, but that page
	// points into sync buffer data later reads have moved or replaced, and libogg then decodes
	// lacing values that do not match the body (heap over-read, negative memmove; libvorbis 1.3.7
	// and master c2aa86b0, also the system library on Linux). reset() and loops start there.
	// Other paths not to use, unfixed upstream as of 2026-12-09: the *_seek_lap functions and
	// ov_crosslap (stack overflow in _ov_getlap, CVE-2026-137079) and ov_time_tell after a failed
	// seek (heap over-read, CVE-2026-137078).
	bool seekTo(int sample)
	{
		if (failed) {
			return false;
		}
		if (ov_raw_seek(&file, 0) != 0) {
			failed = true;
			ended = true;
			return false;
		}
		cursor = 0;
		ended = false;

		constexpr int kSkipChunk = 4096;
		skipBuffer.resize(static_cast<size_t>(kSkipChunk) * static_cast<size_t>(numChannels));
		int holes = 0;
		while (cursor < sample) {
			const int got = decode(skipBuffer.data(), std::min(kSkipChunk, sample - cursor));
			if (got < 0) {
				if (++holes >= kMaxStalls) {
					ended = true;
					return false;
				}
				continue;
			}
			if (got == 0) {
				return false; // the stream ended or failed before the sample
			}
			holes = 0;
			cursor += got;
		}
		return true;
	}

	void reset()
	{
		if (!error) {
			seekTo(0);
		}
	}

	bool atEnd() const
	{
		if (failed) {
			return true;
		}
		return numSamples > 0 ? cursor >= numSamples && loopLen == 0 : ended;
	}
};

VorbisReader::VorbisReader(BinaryStream* stream)
	: p(new Priv(stream))
{
}

VorbisReader::~VorbisReader()
{
	delete p;
}

void VorbisReader::read(float* buffer, int& bufferFrames)
{
	p->read(buffer, bufferFrames);
}

void VorbisReader::reset()
{
	p->reset();
}

bool VorbisReader::atEnd() const
{
	return p->atEnd();
}

bool VorbisReader::haveEnd() const
{
	return p->numSamples > 0;
}

bool VorbisReader::error() const
{
	return p->error;
}

int VorbisReader::numChannels() const
{
	return p->numChannels;
}

int VorbisReader::sampleRate() const
{
	return p->sampleRate;
}

bool VorbisReader::hasLooped()
{
	return false;
}
#endif

}
