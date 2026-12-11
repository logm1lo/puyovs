#pragma once

#include <cstddef>
#include <cstring>

#include <string>

// Host to network byte order (big-endian) and back; the same function both ways, like htons/htonl.
unsigned short pvs_htons(unsigned short);
unsigned int pvs_htonl(unsigned int);

#define PT_CONNECT 1
#define PT_MESSERVER 2
#define PT_MESCHANNEL 3
#define PT_MESCHANNELPEER 4
#define PT_RAWMESCHANNEL 5
#define PT_RAWMESCHANNELPEER 6
#define PT_NAME 7
#define PT_REQUESTNEWCHANNEL 8
#define PT_REQUESTJOINCHANNEL 9
#define PT_REQUESTLEAVECHANNEL 10
#define PT_PEERJOINCHANNEL 11
#define PT_PEERLIST 12
#define PT_CHANNELLIST 13
#define PT_NEWCHANNEL 14
#define PT_CHANGEDESCRIPTION 15
#define PT_CHANGESTATUS 16

// packetWriter writes char arrays
// Define packet size in constructor, or pass a char array
class packetWriter {
	size_t ppos;
	size_t arraySize;
	char* charArray;
	bool initialized;
	bool dynSize;

public:
	packetWriter();
	packetWriter(char* p);
	packetWriter(size_t size);
	~packetWriter();
	// Set & get
	void set(char* p);
	char* getArray() const { return charArray; }
	int getLength() const { return static_cast<int>(ppos); }
	// Write value
	template <class T>
	bool writeValue(T in)
	{
		if (!initialized)
			return false;
		// Passes array size
		if (dynSize && ppos + sizeof(T) > arraySize)
			return false;
		// Endianness
		if constexpr (sizeof(T) == 2)
			in = static_cast<T>(pvs_htons(static_cast<unsigned short>(in)));
		else if constexpr (sizeof(T) == 4)
			in = static_cast<T>(pvs_htonl(static_cast<unsigned int>(in)));
		// Put in array (memcpy: charArray + ppos is not aligned for T)
		memcpy(charArray + ppos, &in, sizeof(T));
		ppos += sizeof(T);
		return true;
	}
	// Write string
	bool writeString(const char* str);
	bool writeString(std::string& str) { return writeString(str.c_str()); }
	// Copy packet
	bool copyChars(const char* pack, unsigned int n);
};

// packetReader reads one received packet: size bytes at data. It does not own the bytes, which
// must stay valid while it is used.
class packetReader {
public:
	size_t ppos;
	const unsigned char* data;
	size_t size;
	bool initialized;
	packetReader();
	packetReader(const unsigned char* d, size_t n);
	// Set
	void set(const unsigned char* d, size_t n);
	void reset() { ppos = 0; }
	// Read
	// Copies n bytes from the current position. Fails without moving when fewer remain.
	bool readRaw(void* out, size_t n);

	template <class T>
	bool getValue(T& in)
	{
		// Bounds-checked, alignment-safe read of a value from the packet.
		T value;
		if (!readRaw(&value, sizeof(T)))
			return false;
		in = value;

		// Endianness
		if constexpr (sizeof(T) == 2)
			in = static_cast<T>(pvs_htons(static_cast<unsigned short>(in)));
		else if constexpr (sizeof(T) == 4)
			in = static_cast<T>(pvs_htonl(static_cast<unsigned int>(in)));
		return true;
	}
	bool getString(std::string& in);
	const char* getChars(unsigned int n);
};
