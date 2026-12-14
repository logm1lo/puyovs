#pragma once

#include <QString>
#include <QtGlobal>

// Android keeps the shipped game data inside the APK (assets:/Assets), where the game's normal
// file code can't read it. On start the client copies it to a private folder and runs from there.
//
// The source is our own signed APK, but the copy still treats it as data: only plain relative
// names, no symlinks, and hard limits on file size, total size and file count. Nothing is written
// outside the destination.

struct AssetCopyLimits {
	qint64 maxFileBytes = 16 * 1024 * 1024;
	qint64 maxTotalBytes = 128 * 1024 * 1024;
	int maxFiles = 4000;
};

enum class AssetCopyResult {
	UpToDate, // the destination already holds this version
	Copied,
	Failed, // the destination was left as it was
};

// True for "Data/x.png"-style names: no empty, "." or ".." parts, no leading "/", no "\", ":"
// or control characters, at most 255 characters a part and 1024 in all.
bool isSafeAssetName(const QString& relative);

// Copies the files under `source` to `dest`, replacing what was there, unless dest's stamp file
// already says `stamp` and every source file is present in dest with the same size. The copy is
// built in "<dest>.new" and moved into place at the end, so a failure keeps the old copy.
AssetCopyResult syncBundledAssets(const QString& source, const QString& dest, const QString& stamp,
	QString* error = nullptr, const AssetCopyLimits& limits = AssetCopyLimits());

// Writes an empty ".nomedia" file in `dir`, which tells Android's media scanner (and gallery and
// music apps) to skip the folder and everything below it.
bool writeNoMediaMarker(const QString& dir);
