#pragma once

#include <QString>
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
};

struct ImportResult {
	qint64 copied = 0;
	qint64 skipped = 0; // links and junctions, special files, files already there, names that would leave
	qint64 bytes = 0;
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
