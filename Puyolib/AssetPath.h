#pragma once

#include "global.h"

#include <filesystem>
#include <string>
#include <vector>

namespace ppvs {

// File names inside packs (animation.xml <image> and <file>, names from Settings.json) are
// attacker controlled. A safe name is relative, has no ".." component, no drive letter, no
// colon (also blocks NTFS streams), no control characters and is at most 255 bytes.
bool isSafeAssetName(const std::string& name);

// One folder name (background, puyo skin, sound set, character from Settings.json): a safe
// asset name with no separators and not "." or "..".
bool isSafeFolderName(const std::string& name);

// A filesystem path from UTF-8. On Windows a narrow string would be read in the ANSI code page.
std::filesystem::path pathFromUtf8(const std::string& u8);

// The UTF-8 name of a filesystem path. path::string() would convert to the ANSI code page on
// Windows, and throws std::system_error for a name that code page can't represent.
std::string utf8FromPath(const std::filesystem::path& p);

// Joins folderU8 and nameU8 into outU8 if the name is safe and the result, with symlinks
// resolved, stays inside the folder. folderU8 must not be empty.
bool resolveAssetPath(const std::string& folderU8, const std::string& nameU8, std::string& outU8);

// Packs are often made on Windows, where "Field.PNG" and "field.png" are the same file. pathU8 is
// a file or folder under baseU8 (as AssetTranslator builds them). If it does not exist, each
// missing part after baseU8 is matched against the folder's entries without ASCII case. The
// result must pass resolveAssetPath (safe names, symlinks staying inside baseU8). Returns pathU8
// unchanged when it exists or nothing matches.
std::string findIgnoringCase(const std::string& baseU8, const std::string& pathU8);

// The character folder to use when the player has not picked one: the folder in folders (names
// from User/Characters) whose name, without an optional leading "[tag]" such as "[PP20] ", is
// one of the character's names, compared without ASCII case. An untagged match wins, then the
// first in sorted order. Names that fail isSafeFolderName are skipped. Returns "" if none match.
std::string defaultCharacterFolder(PuyoCharacter character, std::vector<std::string> folders);

}
