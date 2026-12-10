#include "buffer.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>

#ifdef _WIN32
#include <process.h>
#define getpid _getpid
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <share.h>
#include <string>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace alib {

namespace {

#ifdef _WIN32
// UTF-8 to UTF-16. Invalid UTF-8 gives an empty string, which no file matches.
std::wstring widen(const char* utf8)
{
	const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, nullptr, 0);
	if (n <= 0)
		return {};
	std::wstring out(static_cast<size_t>(n), L'\0');
	if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, out.data(), n) != n)
		return {};
	out.resize(static_cast<size_t>(n) - 1); // drop the terminator MultiByteToWideChar counted
	return out;
}
#endif

// File names reach Audiolib as UTF-8 (QString::toUtf8() in the client). On Windows, fopen reads
// them in the process code page. PuyoVS.exe sets that to UTF-8 in its manifest, which Windows
// honours from 10 1903 on; other programs that link Audiolib (tests, vs2) and older Windows
// builds use the ANSI code page, where names outside it don't open. The wide-character API
// works in all of them.
FILE* openUtf8(const char* fn, const char* mode)
{
#ifdef _WIN32
	const std::wstring wfn = widen(fn);
	const std::wstring wmode = widen(mode);
	if (wfn.empty() || wmode.empty())
		return nullptr;
	return _wfsopen(wfn.c_str(), wmode.c_str(), _SH_DENYNO);
#else
	return std::fopen(fn, mode);
#endif
}

}

////////////////////////////////////////////////////////////////////////////////
// Buffer

struct Buffer::Priv {
	char* data;
	size_t size;
	bool locked;

	Priv()
		: data(nullptr)
		, size(0)
		, locked(false)
	{
	}
	Priv(char* data, size_t size)
		: data(nullptr)
		, size(0)
		, locked(false)
	{
		copy(data, size);
	}
	Priv(const Priv& other)
	{
		if (other.locked)
			abort();
		copy(other.data, other.size);
		locked = false;
	}
	~Priv()
	{
		if (locked)
			abort();
		if (data)
			free(data);
		data = nullptr;
	}

	int read(char* buffer, size_t amount, long offset)
	{
		if (amount > size - offset) {
			amount = size - offset;
		}

		if (amount < 1) {
			return 0;
		}

		memcpy(buffer, data + offset, amount);

		return static_cast<int>(amount);
	}

	void append(const char* d, size_t s)
	{
		data = static_cast<char*>(realloc(data, size + s));
		memcpy(data + size, d, s);
		size += s;
	}

	void copy(const char* d, size_t s)
	{
		data = static_cast<char*>(malloc(s));
		memcpy(data, d, s);
		size = s;
	}

	void removeFront(size_t s)
	{
		if (s >= size) {
			size = 0;
		} else {
			size -= s;
			memmove(data, data + s, size);
			data = static_cast<char*>(realloc(data, size));
		}
	}

	void truncate(size_t s)
	{
		if (s > size) {
			return;
		}

		data = static_cast<char*>(realloc(data, s));
		size = s;
	}
};

Buffer::Buffer()
	: p(new Priv)
{
}

Buffer::Buffer(char* data, size_t size)
	: p(new Priv(data, size))
{
}

Buffer::Buffer(const Buffer& other)
	: p(other.p)
{
}

Buffer::~Buffer() = default;

int Buffer::read(void* buffer, size_t amount, long offset)
{
	return p->read(static_cast<char*>(buffer), amount, offset);
}

void Buffer::append(const void* data, size_t size)
{
	p->append(static_cast<const char*>(data), size);
}

void Buffer::removeFront(size_t size)
{
	p->removeFront(size);
}

void Buffer::truncate(size_t size)
{
	p->truncate(size);
}

void Buffer::clear()
{
	p->truncate(0);
}

bool Buffer::isEmpty() const
{
	return !p->size;
}

const char* Buffer::data() const
{
	return p->data;
}

size_t Buffer::size() const
{
	return p->size;
}

char* Buffer::lock(int* size)
{
	p.detach();
	if (size)
		*size = static_cast<int>(p->size);
	p->locked = true;
	return p->data;
}

void Buffer::unlock()
{
	p->locked = false;
}

////////////////////////////////////////////////////////////////////////////////
// BinaryStream

BinaryStream::~BinaryStream() = default;

int BinaryStream::readChar()
{
	unsigned char value;
	const int bRead = read((char*)&value, 1);

	return bRead < 1 ? EOF : value;
}

long BinaryStream::size()
{
	if (!seekable())
		return 0;
	const long pos = tell();
	seek(0, SeekOrigin::End);
	const long size = tell();
	seek(pos, SeekOrigin::Beginning);
	return size;
}

std::string BinaryStream::url() const
{
	std::ostringstream ss;
	ss << "BinaryStream://" << std::hex << getpid() << "/" << this;

	return ss.str();
}

BinaryStream* BinaryStream::openUrl(const char* url, const char* mode)
{
	// Try FileStream (stdio)
	auto fileStream = new FileStream(url, mode);
	if (!fileStream->error())
		return fileStream;
	delete fileStream;
	return nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// FileStream

struct FileStream::Priv {
	FILE* file = nullptr;
	std::string fn;
};

FileStream::FileStream(const char* fn, const char* mode)
	: p(new FileStream::Priv)
{
	p->file = openUtf8(fn, mode);
	p->fn = fn;

	if (!p->file) {
		ALIB_ERROR("Error loading %s.\n", fn);
	}
}

FileStream::~FileStream()
{
	if (p && p->file) {
		::fclose(p->file);
	}

	delete p;
}

int FileStream::read(void* ptr, size_t size)
{
	return static_cast<int>(::fread(ptr, 1, size, p->file));
}

int FileStream::readChar()
{
	return ::fgetc(p->file);
}

int FileStream::write(const void* ptr, size_t size)
{
	return static_cast<int>(::fwrite(ptr, 1, size, p->file));
}

bool FileStream::seekable()
{
	return true;
}

bool FileStream::seek(long to, SeekOrigin origin)
{
	return ::fseek(p->file, to, (origin == SeekOrigin::Beginning ? SEEK_SET : (origin == SeekOrigin::End ? SEEK_END : SEEK_CUR))) == 0;
}

long FileStream::tell()
{
	return ::ftell(p->file);
}

bool FileStream::eof()
{
	return ::feof(p->file);
}

bool FileStream::hasEof()
{
	// Not if you open /dev/random, i guess
	return true;
}

void FileStream::rewind()
{
	::rewind(p->file);
}

bool FileStream::error()
{
	return !p->file;
}

long FileStream::size()
{
	const long pos = ftell(p->file);
	fseek(p->file, 0, SEEK_END);
	const long size = ftell(p->file);
	fseek(p->file, pos, SEEK_SET);
	return size;
}

std::string FileStream::url() const
{
	return p->fn;
}

////////////////////////////////////////////////////////////////////////////////
// MemoryStream

struct MemoryStream::Priv {
	Priv(Buffer buffer)
		: buffer(buffer)
		, c(0)
	{
	}

	Buffer buffer;
	long c;

	int read(void* ptr, size_t size)
	{
		if (size > buffer.size() - c) {
			size = buffer.size() - c;
		}

		if (size < 1) {
			return 0;
		}

		int read = buffer.read((char*)ptr, size, c);
		c += static_cast<long>(size);
		return read;
	}

	bool seek(long to, MemoryStream::SeekOrigin origin)
	{
		const int bufSize = static_cast<int>(buffer.size());

		switch (origin) {
		case MemoryStream::SeekOrigin::Beginning:
			c = to;
			break;
		case MemoryStream::SeekOrigin::Current:
			c += to;
			break;
		case MemoryStream::SeekOrigin::End:
			c = bufSize + to;
			break;
		}

		if (c < 0)
			c = 0;
		if (c > bufSize)
			c = bufSize;

		return true;
	}
};

MemoryStream::MemoryStream(Buffer& buffer)
	: p(new Priv(buffer))
{
}

MemoryStream::~MemoryStream()
{
	delete p;
}

int MemoryStream::read(void* ptr, size_t size)
{
	return p->read(ptr, size);
}

int MemoryStream::write(const void*, size_t)
{
	return 0;
}

bool MemoryStream::seekable()
{
	return true;
}

bool MemoryStream::seek(long to, SeekOrigin origin)
{
	return p->seek(to, origin);
}

long MemoryStream::tell()
{
	return p->c;
}

bool MemoryStream::eof()
{
	return p->c == static_cast<long>(p->buffer.size());
}

bool MemoryStream::hasEof()
{
	return true;
}

void MemoryStream::rewind()
{
	p->seek(0, SeekOrigin::Beginning);
}

bool MemoryStream::error()
{
	// No known error condition!
	return false;
}

long MemoryStream::size()
{
	return static_cast<long>(p->buffer.size());
}

}
