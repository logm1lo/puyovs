// Fuzzes the TLS room connection's frame decoder with arbitrary byte streams split at
// arbitrary points.

#include "../PvsServer/FrameCodec.h"

#include <cstddef>
#include <cstdint>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	pvs::room::FrameDecoder decoder;
	std::vector<unsigned char> out;
	size_t pos = 0;
	while (pos < size && !decoder.failed()) {
		// The first byte of each step says how many bytes to feed.
		const size_t step = 1 + data[pos] % 97;
		++pos;
		const size_t take = step < size - pos ? step : size - pos;
		decoder.append(data + pos, take);
		pos += take;
		while (decoder.next(out)) {
			if (out.empty() || out.size() > pvs::room::kMaxFrame)
				__builtin_trap();
		}
		if (decoder.buffered() > pvs::room::kMaxBuffered)
			__builtin_trap();
	}
	return 0;
}
