#ifdef ALIB_VGMSTREAM_SUPPORT

#include "vgmreader.h"
#include "buffer.h"

extern "C" {
#include <vgmstream.h>
#include <streamfile.h>
}
#include <cstring>
#include <string>
#include <cmath>
#include <vector>

namespace alib {

struct ALibStreamFile;
static ALibStreamFile *new_alib_streamfile(BinaryStream *alibStream);
static size_t alib_streamfile_read(STREAMFILE *sf, uint8_t *dest, off_t offset, size_t length);
static size_t alib_streamfile_get_size(STREAMFILE* sf);
static off_t alib_streamfile_get_offset(STREAMFILE* sf);
static void alib_streamfile_get_name(STREAMFILE* sf,char *buffer,size_t length);
static void alib_streamfile_get_realname(STREAMFILE* sf,char *buffer,size_t length);
static STREAMFILE *alib_streamfile_open(STREAMFILE* sf, const char * const filename, size_t buffersize);
static void alib_streamfile_close(STREAMFILE* sf);
static void alib_streamfile_reset(STREAMFILE* sf);
static void free_alib_streamfile(ALibStreamFile* sf, bool deleteStream);
static size_t alib_dir_length(const char* path);

struct VgmReader::Priv
{
	VGMSTREAM* vgmstream = nullptr;
	ALibStreamFile* stmfile = nullptr;
	int freq = 0, channels = 0, length = 0, position = 0;
	int playposition = 0;

	Priv(BinaryStream* stream)
	{
		if (!stream)
			return;
		stream->rewind();
		stmfile = new_alib_streamfile(stream);
		if (!stmfile)
			return;
		vgmstream = init_vgmstream_from_STREAMFILE(reinterpret_cast<STREAMFILE*>(stmfile));

		if (!vgmstream)
			return;

		if (vgmstream->channels <= 0)
		{
			close_vgmstream(vgmstream);
			vgmstream = nullptr;
			return;
		}

		freq = vgmstream->sample_rate;
		channels = vgmstream->channels;
		length = get_vgmstream_play_samples(0, 0, 0, vgmstream);
		position = 0;
		playposition = 0;
	}

	~Priv()
	{
		// A VgmReader that recognised the file owns the stream, like the other readers. One that
		// did not leaves it to the caller, which hands it to the next reader (Ogg).
		const bool ownsStream = vgmstream != nullptr;
		close_vgmstream(vgmstream);
		free_alib_streamfile(stmfile, ownsStream);
	}
};

VgmReader::VgmReader(BinaryStream* stream)
	: p(new Priv(stream))
{
}

VgmReader::~VgmReader()
{
	delete p;
}

void VgmReader::read(float* buffer, int& bufferFrames)
{
	int32_t finalLength = bufferFrames;
	if (!p->vgmstream->loop_flag)
	{
		finalLength = std::min(p->length - p->position, bufferFrames);
	}

	if (finalLength < 0)
		finalLength = 0;

	// Rendering, -> 32-bit float. finalLength is at most bufferFrames.
	const size_t samples = static_cast<size_t>(finalLength) * static_cast<size_t>(p->channels);
	std::vector<short> sbuffer(samples);
	if (finalLength > 0)
		render_vgmstream(sbuffer.data(), finalLength, p->vgmstream);

	for (size_t i = 0; i < samples; ++i)
	{
		buffer[i] = static_cast<float>(sbuffer[i]) / 32768.f;
	}

	// Done.
	p->position += finalLength;
	p->playposition += std::min(p->length - p->position, bufferFrames);
	bufferFrames = finalLength;
}

void VgmReader::reset()
{
	p->position = 0;
	p->playposition = 0;
	reset_vgmstream(p->vgmstream);
	alib_streamfile_reset(reinterpret_cast<STREAMFILE*>(p->stmfile));
}

bool VgmReader::atEnd() const
{
	if (p->vgmstream->loop_flag)
	{
		return false;
	}

	return p->position >= p->length;
}

bool VgmReader::haveEnd() const
{
	return !p->vgmstream->loop_flag;
}

bool VgmReader::error() const
{
	return !p->vgmstream;
}

int VgmReader::numChannels() const
{
	return p->channels;
}

int VgmReader::sampleRate() const
{
	return p->freq;
}

bool VgmReader::hasLooped()
{
	return p->playposition >= p->length;
}

struct ALibStreamFile
{
	STREAMFILE sf;
	BinaryStream* alibStream;
	off_t offset;
	char name[260];
	char realname[260];
};

#ifdef _WIN32
#include <stdlib.h>
#include <cmath>

using namespace std;
#endif

// Copies a whole name into a fixed buffer. vgmstream keeps names in 260-byte buffers. A cut name
// would also give the companion-file check below a cut folder to compare against, so names that
// do not fit are refused instead.
static bool alib_copy_name(char* dst, size_t size, const std::string& src)
{
	if (size == 0)
		return false;
	if (src.size() >= size || src.find('\0') != std::string::npos)
	{
		dst[0] = '\0';
		return false;
	}
	memcpy(dst, src.data(), src.size());
	dst[src.size()] = '\0';
	return true;
}

// Copies as much of src as fits into a buffer vgmstream gave us, always terminated.
static void alib_copy_truncated(char* dst, size_t size, const char* src)
{
	if (size == 0)
		return;
	const size_t n = strnlen(src, size - 1);
	memcpy(dst, src, n);
	dst[n] = '\0';
}

static ALibStreamFile* new_alib_streamfile(BinaryStream* alibStream)
{
	if (!alibStream)
	{
		return nullptr;
	}

	auto streamfile = static_cast<ALibStreamFile*>(malloc(sizeof(ALibStreamFile)));

	if (!streamfile)
	{
		return nullptr;
	}

	memset(streamfile, 0, sizeof(ALibStreamFile));

	streamfile->sf.read = alib_streamfile_read;
	streamfile->sf.get_size = alib_streamfile_get_size;
	streamfile->sf.get_offset = alib_streamfile_get_offset;
	streamfile->sf.get_name = alib_streamfile_get_name;
	streamfile->sf.get_realname = alib_streamfile_get_realname;
	streamfile->sf.open = alib_streamfile_open;
	streamfile->sf.close = alib_streamfile_close;

	streamfile->alibStream = alibStream;
	streamfile->offset = 0;

	if (!alib_copy_name(streamfile->name, sizeof(streamfile->name), alibStream->url()))
	{
		// The caller still owns alibStream.
		free(streamfile);
		return nullptr;
	}
	// The real name is the file name without its folder (same separators as alib_dir_length).
	const char* base = streamfile->name + alib_dir_length(streamfile->name);
	alib_copy_truncated(streamfile->realname, sizeof(streamfile->realname), base);

	return streamfile;
}

static size_t alib_streamfile_read(STREAMFILE* sf, uint8_t* dest, off_t offset, size_t length)
{
	auto streamfile = reinterpret_cast<ALibStreamFile*>(sf);

	if (streamfile->offset != offset)
	{
		streamfile->alibStream->seek(offset, BinaryStream::SeekOrigin::Beginning);
		streamfile->offset = offset;
	}

	size_t sz = streamfile->alibStream->read(dest, length);
	streamfile->offset += static_cast<off_t>(sz);

	return sz;
}

static size_t alib_streamfile_get_size(STREAMFILE* sf)
{
	auto streamfile = reinterpret_cast<ALibStreamFile*>(sf);
	return streamfile->alibStream->size();
}

static off_t alib_streamfile_get_offset(STREAMFILE* sf)
{
	auto streamfile = reinterpret_cast<ALibStreamFile*>(sf);
	return streamfile->offset;
}

static void alib_streamfile_get_name(STREAMFILE* sf, char* buffer, size_t length)
{
	auto streamfile = reinterpret_cast<ALibStreamFile*>(sf);
	alib_copy_truncated(buffer, length, streamfile->name);
}

static void alib_streamfile_get_realname(STREAMFILE* sf, char* buffer, size_t length)
{
	auto streamfile = reinterpret_cast<ALibStreamFile*>(sf);
	alib_copy_truncated(buffer, length, streamfile->realname);
}

// Length of the directory part of a path, including the last separator (0 if none).
static size_t alib_dir_length(const char* path)
{
	size_t dir = 0;
	for (size_t i = 0; path[i]; ++i)
	{
		if (path[i] == '/' || path[i] == '\\')
		{
			dir = i + 1;
		}
	}
	return dir;
}

static STREAMFILE* alib_streamfile_open(STREAMFILE* sf, const char* const filename, size_t /* buffersize */)
{
	if (!filename || !filename[0])
		return nullptr;

	// vgmstream opens companion files (the other channel of a stereo pair, .mus playlists).
	// Some formats take those names from file contents, so only allow files in the same folder
	// as the file being played.
	if (sf)
	{
		const char* original = reinterpret_cast<ALibStreamFile*>(sf)->name;
		const size_t dir = alib_dir_length(original);
		if (alib_dir_length(filename) != dir || strncmp(filename, original, dir) != 0
			|| strcmp(filename + dir, "..") == 0 || strcmp(filename + dir, ".") == 0)
		{
			return nullptr;
		}
	}

	// A missing companion file is normal: return NULL instead of dereferencing it.
	BinaryStream* stream = BinaryStream::openUrl(filename);
	if (!stream)
		return nullptr;
	ALibStreamFile* streamfile = new_alib_streamfile(stream);
	if (!streamfile)
	{
		delete stream;
		return nullptr;
	}
	return &streamfile->sf;
}

static void free_alib_streamfile(ALibStreamFile* sf, const bool deleteStream)
{
	if (!sf)
		return;
	if (deleteStream)
		delete sf->alibStream;
	free(sf);
}

static void alib_streamfile_close(STREAMFILE* sf)
{
	auto streamfile = reinterpret_cast<ALibStreamFile*>(sf);

	delete streamfile->alibStream;

	free(streamfile);
}

static void alib_streamfile_reset(STREAMFILE* sf)
{
	auto streamfile = reinterpret_cast<ALibStreamFile*>(sf);
	streamfile->offset = 0;
	streamfile->alibStream->rewind();
}

}

#endif
