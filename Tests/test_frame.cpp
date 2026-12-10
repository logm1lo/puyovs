// Length-prefixed framing used by the TLS room connection.

#include "../PvsServer/FrameCodec.h"
#include "check.h"

#include <vector>

using namespace pvs::room;
using Bytes = std::vector<unsigned char>;

namespace {

Bytes header(std::uint32_t n)
{
	return { static_cast<unsigned char>(n >> 24), static_cast<unsigned char>(n >> 16), static_cast<unsigned char>(n >> 8),
		static_cast<unsigned char>(n) };
}

}

int main()
{
	{
		const Bytes packet { 3, 0, 0, 0, 1, 'h', 'i', 0 };
		const Bytes frame = encodeFrame(packet.data(), packet.size());
		CHECK(frame.size() == packet.size() + 4 && frame[3] == packet.size());

		// Two frames delivered one byte at a time come out whole and in order.
		FrameDecoder d;
		Bytes out;
		for (int round = 0; round < 2; ++round) {
			for (unsigned char byte : frame) {
				CHECK(!d.next(out));
				CHECK(d.append(&byte, 1));
			}
			CHECK(d.next(out) && out == packet);
		}
		CHECK(!d.next(out) && d.buffered() == 0);

		// Several frames in one read.
		Bytes many;
		for (int i = 0; i < 3; ++i)
			many.insert(many.end(), frame.begin(), frame.end());
		CHECK(d.append(many.data(), many.size()));
		int count = 0;
		while (d.next(out))
			++count;
		CHECK(count == 3 && !d.failed());
	}
	{
		// The largest frame passes; one byte more is refused when encoding and decoding.
		const Bytes big(kMaxFrame, 0x41);
		CHECK(encodeFrame(big.data(), big.size()).size() == kMaxFrame + 4);
		const Bytes tooBig(kMaxFrame + 1, 0x41);
		CHECK(encodeFrame(tooBig.data(), tooBig.size()).empty());
		CHECK(encodeFrame(big.data(), 0).empty());

		FrameDecoder d;
		const Bytes h = header(kMaxFrame + 1);
		CHECK(!d.append(h.data(), h.size()));
		CHECK(d.failed());
		const unsigned char more = 0;
		CHECK(!d.append(&more, 1));
	}
	{
		// Length 0, and a huge length announced in the first bytes: refused before any body.
		for (std::uint32_t n : { 0u, 0xFFFFFFFFu, 0x80000000u }) {
			FrameDecoder d;
			const Bytes h = header(n);
			CHECK(!d.append(h.data(), h.size()));
		}
	}
	{
		// A bad length after a good frame: the good one is still delivered, then it stops.
		const Bytes packet { 1, 2, 3 };
		Bytes stream = encodeFrame(packet.data(), packet.size());
		const Bytes bad = header(0);
		stream.insert(stream.end(), bad.begin(), bad.end());
		FrameDecoder d;
		d.append(stream.data(), stream.size());
		Bytes out;
		CHECK(d.next(out) && out == packet);
		CHECK(!d.next(out) && d.failed());
	}
	{
		// Unread data is bounded: a reader that never takes frames out gets refused.
		const Bytes big(kMaxFrame, 0x41);
		const Bytes frame = encodeFrame(big.data(), big.size());
		FrameDecoder d;
		int accepted = 0;
		while (d.append(frame.data(), frame.size()))
			++accepted;
		CHECK(accepted == 4 && d.failed());
	}
	TEST_MAIN_END();
}
