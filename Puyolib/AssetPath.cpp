#include "AssetPath.h"

#include <algorithm>
#include <cctype>
#include <cstring>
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

fs::path pathFromUtf8(const std::string& u8)
{
#if defined(_WIN32) && defined(__cpp_char8_t)
	return fs::path(std::u8string(u8.begin(), u8.end()));
#elif defined(_WIN32)
	return fs::u8path(u8);
#else
	return fs::path(u8);
#endif
}

std::string utf8FromPath(const fs::path& p)
{
#if defined(__cpp_char8_t)
	const std::u8string s = p.u8string();
	return std::string(s.begin(), s.end());
#else
	return p.u8string();
#endif
}

bool resolveAssetPath(const std::string& folderU8, const std::string& nameU8, std::string& outU8)
{
	if (folderU8.empty() || !isSafeAssetName(nameU8))
		return false;

	// Symlinks inside the pack could still point outside it: compare resolved paths.
	std::error_code ec;
	const fs::path base = fs::weakly_canonical(pathFromUtf8(folderU8), ec);
	if (ec)
		return false;
	const fs::path full = fs::weakly_canonical(base / pathFromUtf8(nameU8), ec);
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

namespace {

bool equalsNoCase(const std::string& a, const char* b)
{
	const std::size_t n = std::strlen(b);
	if (a.size() != n)
		return false;
	for (std::size_t i = 0; i < n; ++i) {
		if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
			return false;
	}
	return true;
}

// The names character packs use for each character, in PuyoCharacter order. The first is the
// GameSettings default folder name.
const std::vector<const char*>& characterNames(PuyoCharacter character)
{
	static const std::vector<const char*> names[kNumCharacters] = {
		{ "Accord", "Ms. Accord" },
		{ "Amitie" },
		{ "Arle" },
		{ "Dongurigaeru" },
		{ "Draco", "Draco Centauros" },
		{ "Carbuncle" },
		{ "Ecolo" },
		{ "Feli" },
		{ "Klug" },
		{ "Lemres" },
		{ "Maguro" },
		{ "Ocean Prince" },
		{ "Oshare Bones" },
		{ "Raffine" },
		{ "Rider" },
		{ "Risukuma" },
		{ "Ringo" },
		{ "Rulue" },
		{ "Satan" },
		{ "Schezo" },
		{ "Sig" },
		{ "Suketoudara" },
		{ "Witch" },
		{ "Yu", "Yu & Rei", "Yu and Rei" },
	};
	static const std::vector<const char*> none;
	const int index = static_cast<int>(character);
	return index >= 0 && index < kNumCharacters ? names[index] : none;
}

}

std::string defaultCharacterFolder(PuyoCharacter character, std::vector<std::string> folders)
{
	std::sort(folders.begin(), folders.end());
	const std::vector<const char*>& names = characterNames(character);

	std::string tagged;
	for (const std::string& folder : folders) {
		if (!isSafeFolderName(folder))
			continue;
		std::string bare = folder;
		bool hasTag = false;
		if (!bare.empty() && bare.front() == '[') {
			const std::size_t close = bare.find(']');
			if (close == std::string::npos)
				continue;
			bare.erase(0, close + 1);
			bare.erase(0, bare.find_first_not_of(' '));
			hasTag = true;
		}
		for (const char* name : names) {
			if (!equalsNoCase(bare, name))
				continue;
			if (!hasTag)
				return folder;
			if (tagged.empty())
				tagged = folder;
		}
	}
	return tagged;
}

namespace {

constexpr int kMaxEntriesPerFolder = 4096;

bool sameIgnoringCase(const std::string& a, const std::string& b)
{
	return a.size() == b.size() && equalsNoCase(a, b.c_str());
}

}

std::string findIgnoringCase(const std::string& baseU8, const std::string& pathU8)
{
	std::error_code ec;
	if (baseU8.empty() || pathU8.size() <= baseU8.size() || pathU8.compare(0, baseU8.size(), baseU8) != 0)
		return pathU8;
	if (fs::exists(pathFromUtf8(pathU8), ec))
		return pathU8;

	// The parts after the base, without empty and "." parts. ".." is never matched.
	std::vector<std::string> parts;
	std::string part;
	for (const char c : pathU8.substr(baseU8.size()) + "/") {
		if (c != '/' && c != '\\') {
			part += c;
			continue;
		}
		if (part == "..")
			return pathU8;
		if (!part.empty() && part != ".")
			parts.push_back(part);
		part.clear();
	}
	if (parts.empty())
		return pathU8;

	fs::path dir = pathFromUtf8(baseU8);
	std::string found;
	for (const std::string& name : parts) {
		std::string actual;
		if (fs::exists(dir / pathFromUtf8(name), ec)) {
			actual = name;
		} else {
			int seen = 0;
			fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
			for (; !ec && it != fs::directory_iterator() && seen < kMaxEntriesPerFolder; it.increment(ec), ++seen) {
				const std::string entry = utf8FromPath(it->path().filename());
				if (sameIgnoringCase(entry, name)) {
					actual = entry;
					break;
				}
			}
			if (actual.empty())
				return pathU8;
		}
		dir /= pathFromUtf8(actual);
		found += found.empty() ? actual : "/" + actual;
	}

	std::string out;
	if (!resolveAssetPath(baseU8, found, out))
		return pathU8;
	return out;
}

}
