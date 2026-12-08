#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace ppvs {

// animation.xml and ready.xml come from character and background packs that players share.
// They are parsed once into this tree; Animation reads only the tree. Comments, processing
// instructions and DTDs are not kept (a DTD makes the file fail to load).
struct ScriptElement {
	std::string name;
	std::vector<std::pair<std::string, std::string>> attributes;
	std::string text; // character data directly inside the element, whitespace trimmed
	std::vector<ScriptElement> children;

	[[nodiscard]] const std::string* attribute(const char* key) const;
	// Number attributes read the way TinyXML did (atoi/atof on a present attribute: "12px" is 12,
	// "abc" is 0), but locale independent and clamped to +-2^24 (exact in a float, which is how
	// Animation passes geometry on). False if missing.
	bool intAttribute(const char* key, int& out) const;
	bool doubleAttribute(const char* key, double& out) const;
	[[nodiscard]] const ScriptElement* firstChild(const char* childName) const;
};

namespace script {
constexpr std::size_t kMaxFileSize = 1024 * 1024;
constexpr int kMaxDepth = 16; // real files use 4
constexpr std::size_t kMaxElements = 20000;
constexpr std::size_t kMaxAttributes = 64; // per element
constexpr std::size_t kMaxTextLength = 4096; // per element, also per attribute value
}

// Parses a whole document into root (the document element). Fails on malformed XML, a DTD, or
// any limit above. Files that are not valid UTF-8 and fail to parse are retried as Latin-1,
// since older packs have comments in legacy encodings.
bool parseAnimationScript(const char* data, std::size_t size, ScriptElement& root, std::string* error = nullptr);

// Reads pathU8 (at most kMaxFileSize bytes, regular files only) and parses it.
bool loadAnimationScript(const std::string& pathU8, ScriptElement& root, std::string* error = nullptr);

}
