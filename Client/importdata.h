#pragma once

#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <functional>

// Copies user content from an older Puyo VS folder (the 2014 b29 release kept it next to the
// executable, under User/) into the data folder.
//
// The old folder can hold packs from anyone, so the copy only reads files and never parses
// them: only User/{Characters,Backgrounds,Puyo,Sounds,Music,Replays}, regular files only,
// symlinks, junctions and anything else that resolves outside its folder skipped and never
// entered, every destination checked to stay inside its folder, existing files never overwritten, and hard limits on file count and total size. Copies are
// readable by the user only. The playlists and playlist cache directly in User/Music are made
// by the game and hold paths into their own folder, so they are neither imported nor counted as
// user content. Settings.json is not imported: b29's predates the folder name
// checks, and its login hash records no account.

struct ImportLimits {
	qint64 maxFiles = 50000;
	qint64 maxBytes = 8LL * 1024 * 1024 * 1024;
	qint64 maxEntries = 500000; // files and folders looked at, copied or not
};

struct ImportResult {
	qint64 copied = 0;
	qint64 skipped = 0; // links and junctions, special files, files already there, names that would leave
	qint64 bytes = 0;
	qint64 visited = 0; // entries looked at
	bool limitReached = false;
	bool cancelled = false;
	bool failed = false; // a copy or folder creation failed
};

// True when folder looks like an older Puyo VS folder: it has at least one of the User/
// subfolders above.
bool looksLikeOldInstall(const QString& folder);

// True when the data folder has no user content yet: its User/ subfolders hold no files other
// than the ones the game makes itself.
bool hasNoUserContent(const QString& dataRoot);

// progress is called after each copied file with the count so far; returning false cancels.
ImportResult importUserContent(const QString& oldRoot, const QString& dataRoot, const ImportLimits& limits = {},
	const std::function<bool(qint64)>& progress = {});

// Character packs, such as the PP20 pack once it is unzipped: a folder of character folders, or
// one character folder. A character folder holds field.png, icon.png, name.png or select.png
// (any case), or a Voice or Animation folder. Each one is copied to User/Characters/<its name>
// with the same rules as above, and only the file types the game reads from a character are
// copied (png, jpg, jpeg, wav, ogg, xml). Folder names must pass ppvs::isSafeFolderName and
// must not end in a dot or space or be a Windows device name (CON, NUL, COM1, ...).
constexpr int kMaxPackCharacters = 200;
constexpr int kMaxPackEntries = 4096;

// The folder name rule above.
bool isPackFolderName(const QString& name);

bool isCharacterFolder(const QString& folder);

// The character folders in `folder`: its direct subfolders that are character folders (links and
// junctions skipped, at most kMaxPackCharacters, from the first kMaxPackEntries entries), or,
// when it has none, the folder itself if it is one. Empty when `folder` is not a character pack.
QStringList characterPackFolders(const QString& folder);

ImportResult importCharacterPack(const QString& folder, const QString& dataRoot, const ImportLimits& limits = {},
	const std::function<bool(qint64)>& progress = {});
