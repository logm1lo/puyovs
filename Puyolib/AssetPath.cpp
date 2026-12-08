#include "AssetPath.h"

#include <filesystem>
#include <iterator>
#include <system_error>

namespace fs = std::filesystem;

namespace ppvs {

bool isSafeAssetName(const std::string& name)
{
	if (name.empty() || name.size() > 255)
		return false;
	if (name.front() == '/' || name.front() == '\\')
		return false;

	std::size_t componentStart = 0;
	for (std::size_t i = 0; i <= name.size(); ++i) {
		const bool end = i == name.size();
		const unsigned char c = end ? '/' : static_cast<unsigned char>(name[i]);
		if (c < 0x20 || c == 0x7F || c == ':')
			return false;
		if (c == '/' || c == '\\') {
			if (name.compare(componentStart, i - componentStart, "..") == 0 && i - componentStart == 2)
				return false;
			componentStart = i + 1;
		}
	}
	return true;
}

bool isSafeFolderName(const std::string& name)
{
	return isSafeAssetName(name) && name != "." && name.find_first_of("/\\") == std::string::npos;
}

static fs::path toPath(const std::string& u8)
{
#if defined(_WIN32)
	return fs::u8path(u8);
#else
	return fs::path(u8);
#endif
}

bool resolveAssetPath(const std::string& folderU8, const std::string& nameU8, std::string& outU8)
{
	if (folderU8.empty() || !isSafeAssetName(nameU8))
		return false;

	// Symlinks inside the pack could still point outside it: compare resolved paths.
	std::error_code ec;
	const fs::path base = fs::weakly_canonical(toPath(folderU8), ec);
	if (ec)
		return false;
	const fs::path full = fs::weakly_canonical(base / toPath(nameU8), ec);
	if (ec)
		return false;

	auto b = base.begin();
	auto f = full.begin();
	for (; b != base.end(); ++b, ++f) {
		if (b->empty() && std::next(b) == base.end())
			break; // trailing separator gives an empty last element
		if (f == full.end() || *b != *f)
			return false;
	}

	// Keep the caller's spelling (folder plus name) so the frontend's image cache keys and
	// file name encoding do not change.
	const char last = folderU8.back();
	outU8 = (last == '/' || last == '\\') ? folderU8 + nameU8 : folderU8 + "/" + nameU8;
	return true;
}

}
