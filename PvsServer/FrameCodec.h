#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Framing for PVS packets over a byte stream (TLS over TCP): a 4-byte big-endian length, then
// that many bytes holding one packet. Lengths of 0 or above kMaxFrame are a protocol error.

namespace pvs::room {

constexpr std::size_t kMaxFrame = 64 * 1024;
// Most bytes a decoder holds before the reader takes complete frames out.
constexpr std::size_t kMaxBuffered = 4 * (kMaxFrame + 4);

// One frame for a packet; empty if the packet is empty or larger than kMaxFrame.
std::vector<unsigned char> encodeFrame(const unsigned char* packet, std::size_t size);

class FrameDecoder {
public:
	// Adds received bytes. False (and failed() from then on) on a bad length or when more
	// than kMaxBuffered bytes would be held; the connection must then be closed.
	bool append(const unsigned char* data, std::size_t size);
	// Moves the next complete packet into out. False when none is complete yet.
	bool next(std::vector<unsigned char>& out);
	bool failed() const { return m_failed; }
	std::size_t buffered() const { return m_buffer.size() - m_start; }

private:
	bool checkHeader();

	std::vector<unsigned char> m_buffer;
	std::size_t m_start = 0; // first unread byte
	bool m_failed = false;
};

}
