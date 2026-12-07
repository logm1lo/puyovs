// Ogg sound and music files come from shared packs. The Vorbis comment reader used to trust the
// length fields: 0xFFFFFFFF wrapped malloc(len + 1) to malloc(0) and the rest of the file was
// copied into it.

#include "../Audiolib/minivorbis.h"
#include "check.h"

#include <alib/buffer.h>
#include <algorithm>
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

static stb_vorbis* openPath(const std::string& path, int& err)
{
	auto* stream = alib::BinaryStream::openUrl(path.c_str(), "rb");
	if (!stream)
		return nullptr;
	err = 0;
	return stb_vorbis_open_file(stream, 1, &err, nullptr);
}

int main(int argc, char** argv)
{
	if (argc < 3) {
		std::fprintf(stderr, "usage: %s <sample.ogg> <scratch dir>\n", argv[0]);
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

	int err = 0;
	stb_vorbis* v = openPath(argv[1], err);
	CHECK(v != nullptr);
	if (v) {
		CHECK(stb_vorbis_get_comment(v, static_cast<int>(stb_vorbis_get_num_comments(v))) == nullptr);
		CHECK(stb_vorbis_get_comment_by_field(v, "NO_SUCH_FIELD", nullptr) == nullptr);
		stb_vorbis_close(v);
	}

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
		stb_vorbis* bad = openPath(path, err);
		CHECK(bad == nullptr);
		if (bad)
			stb_vorbis_close(bad);
		std::remove(path.c_str());
	}
	TEST_MAIN_END();
}
