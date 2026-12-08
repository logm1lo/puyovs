#pragma once

#include <string>

namespace ppvs {

// File names inside packs (animation.xml <image> and <file>, names from Settings.json) are
// attacker controlled. A safe name is relative, has no ".." component, no drive letter, no
// colon (also blocks NTFS streams), no control characters and is at most 255 bytes.
bool isSafeAssetName(const std::string& name);

// One folder name (background, puyo skin, sound set, character from Settings.json): a safe
// asset name with no separators and not "." or "..".
bool isSafeFolderName(const std::string& name);

// Joins folderU8 and nameU8 into outU8 if the name is safe and the result, with symlinks
// resolved, stays inside the folder. folderU8 must not be empty.
bool resolveAssetPath(const std::string& folderU8, const std::string& nameU8, std::string& outU8);

}
