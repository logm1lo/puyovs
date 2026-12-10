#include "FrameCodec.h"

namespace pvs::room {

namespace {
std::uint32_t readLength(const unsigned char* p)
{
	return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) | (static_cast<std::uint32_t>(p[2]) << 8)
		| static_cast<std::uint32_t>(p[3]);
}
}

std::vector<unsigned char> encodeFrame(const unsigned char* packet, std::size_t size)
{
	if (!packet || size == 0 || size > kMaxFrame)
		return {};
	std::vector<unsigned char> frame;
	frame.reserve(size + 4);
	frame.push_back(static_cast<unsigned char>(size >> 24));
	frame.push_back(static_cast<unsigned char>(size >> 16));
	frame.push_back(static_cast<unsigned char>(size >> 8));
	frame.push_back(static_cast<unsigned char>(size));
	frame.insert(frame.end(), packet, packet + size);
	return frame;
}

// Refuses a bad length as soon as its 4 bytes are in, before any of its body is buffered.
bool FrameDecoder::checkHeader()
{
	if (buffered() < 4)
		return true;
	const std::uint32_t length = readLength(m_buffer.data() + m_start);
	if (length == 0 || length > kMaxFrame)
		m_failed = true;
	return !m_failed;
}

bool FrameDecoder::append(const unsigned char* data, std::size_t size)
{
	if (m_failed)
		return false;
	if (size == 0)
		return true;
	if (!data || size > kMaxBuffered - buffered()) {
		m_failed = true;
		return false;
	}
	// Drop consumed bytes before growing.
	if (m_start > 0 && m_start >= m_buffer.size() / 2) {
		m_buffer.erase(m_buffer.begin(), m_buffer.begin() + static_cast<std::ptrdiff_t>(m_start));
		m_start = 0;
	}
	m_buffer.insert(m_buffer.end(), data, data + size);
	return checkHeader();
}

bool FrameDecoder::next(std::vector<unsigned char>& out)
{
	if (m_failed || buffered() < 4)
		return false;
	const std::size_t length = readLength(m_buffer.data() + m_start);
	if (buffered() - 4 < length)
		return false;
	const auto begin = m_buffer.begin() + static_cast<std::ptrdiff_t>(m_start + 4);
	out.assign(begin, begin + static_cast<std::ptrdiff_t>(length));
	m_start += 4 + length;
	if (m_start == m_buffer.size()) {
		m_buffer.clear();
		m_start = 0;
	}
	checkHeader();
	return true;
}

}
