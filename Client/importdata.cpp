#include "importdata.h"

#include "../Puyolib/AssetPath.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <filesystem>
#include <system_error>
#include <vector>

namespace {

const char* const kFolders[] = { "Characters", "Backgrounds", "Puyo", "Sounds", "Music", "Replays" };

// Files the game makes itself directly in User/Music: the playlists (PVSApplication, built
// before the main window) and the playlist cache (playlist.cpp). They are not user content, and
// an old folder's copies list paths into that folder, so they are never imported.
const char* const kGeneratedMusicFiles[] = { "cache.db", "Normal.m3u", "Fever.m3u" };

bool isGeneratedMusicFile(const char* folder, const QString& relative)
{
	if (qstrcmp(folder, "Music") != 0)
		return false;
	for (const char* name : kGeneratedMusicFiles) {
		if (relative == QLatin1String(name))
			return true;
	}
	return false;
}

// relative must be a plain path below its folder: not absolute, no "." or ".." parts.
bool isPlainRelative(const QString& relative)
{
	if (relative.isEmpty() || QDir::isAbsolutePath(relative) || relative.contains(QLatin1Char('\\')) || relative.contains(QLatin1Char(':')))
		return false;
	const QStringList parts = relative.split(QLatin1Char('/'));
	for (const QString& part : parts) {
		if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String(".."))
			return false;
	}
	return true;
}

bool isInside(const QString& folder, const QString& path)
{
	const QString base = QDir::cleanPath(folder) + QLatin1Char('/');
	return QDir::cleanPath(path).startsWith(base);
}

// Where a path really is, with every symlink, NTFS junction and mount point on the way resolved;
// empty on error. QFileInfo::canonicalFilePath is not enough here: on Windows Qt resolves only
// the components it reports as symlinks (slowCanonicalized checks isSymLink()), and a junction
// is reported as a junction, not a symlink, so its name stays in the "canonical" path. MSVC's
// std::filesystem::canonical opens the path and asks Windows for its final name
// (GetFinalPathNameByHandleW), which resolves all of them.
std::filesystem::path realPath(const QString& path)
{
#ifdef _WIN32
	const std::filesystem::path p(path.toStdWString());
#else
	const std::filesystem::path p(QFile::encodeName(path).toStdString());
#endif
	std::error_code ec;
	std::filesystem::path real = std::filesystem::canonical(p, ec);
	return ec ? std::filesystem::path() : real;
}

// True when `path` is exactly where it says it is: its real path is its folder's real path plus
// its own name. Anything that redirects (a symlink, a junction, a mount point, a link back to a
// parent folder) fails this, even when it points inside the folder being copied.
bool isWhereListed(const QString& path, const std::filesystem::path& realFolder, const QString& name)
{
	if (realFolder.empty())
		return false;
	const std::filesystem::path real = realPath(path);
#ifdef _WIN32
	const std::filesystem::path expected = realFolder / std::filesystem::path(name.toStdWString());
#else
	const std::filesystem::path expected = realFolder / std::filesystem::path(QFile::encodeName(name).toStdString());
#endif
	return !real.empty() && real == expected;
}

}

bool looksLikeOldInstall(const QString& folder)
{
	for (const char* sub : kFolders) {
		const QFileInfo info(folder + QStringLiteral("/User/") + QLatin1String(sub));
		if (info.isDir() && !info.isSymLink())
			return true;
	}
	return false;
}

bool hasNoUserContent(const QString& dataRoot)
{
	for (const char* sub : kFolders) {
		const QString folder = dataRoot + QStringLiteral("/User/") + QLatin1String(sub);
		QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
		while (it.hasNext()) {
			if (!isGeneratedMusicFile(sub, QDir(folder).relativeFilePath(it.next())))
				return false;
		}
	}
	return true;
}

namespace {

// Copies the folder `source` into `target`, walking it by hand so nothing is entered that leads
// elsewhere: every entry must be exactly where it is listed (isWhereListed), symlinks and
// junctions are skipped, special files (FIFOs, devices) are not listed without QDir::System,
// nothing is overwritten, and copies are readable by the user only. Folders are only created
// for files that are copied. `accept` gets each entry's path relative to `source` and whether it
// is a folder, and can turn it down (a folder turned down is not entered). Every entry visited,
// copied or not, counts toward limits.maxEntries, and progress is asked every
// kProgressEvery entries, so a pack full of skipped entries can still be cancelled. Returns
// false when the import must stop (a limit or a cancel, recorded in `result`).
constexpr qint64 kProgressEvery = 256;

bool copyTree(const QString& source, const QString& target, const std::function<bool(const QString&, bool)>& accept,
	const ImportLimits& limits, const std::function<bool(qint64)>& progress, ImportResult& result)
{
	struct Folder {
		QString path;
		std::filesystem::path real;
	};
	std::vector<Folder> pending { { source, realPath(source) } };
	while (!pending.empty()) {
		const Folder folder = pending.back();
		pending.pop_back();
		QDirIterator it(folder.path, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
		while (it.hasNext()) {
			const QString path = it.next();
			if (++result.visited > limits.maxEntries) {
				result.limitReached = true;
				return false;
			}
			if (progress && result.visited % kProgressEvery == 0 && !progress(result.copied)) {
				result.cancelled = true;
				return false;
			}
			const QFileInfo info = it.fileInfo();
			const QString relative = QDir(source).relativeFilePath(path);
			const QString destination = target + QLatin1Char('/') + relative;
			if (info.isSymLink() || !isWhereListed(path, folder.real, info.fileName()) || !isPlainRelative(relative)
				|| !isInside(target, destination) || (accept && !accept(relative, info.isDir()))) {
				++result.skipped;
				continue;
			}
			if (info.isDir()) {
				pending.push_back({ path, realPath(path) });
				continue;
			}
			if (!info.isFile() || QFileInfo::exists(destination)) {
				++result.skipped;
				continue;
			}
			if (result.copied + 1 > limits.maxFiles || result.bytes + info.size() > limits.maxBytes) {
				result.limitReached = true;
				return false;
			}
			if (!QDir().mkpath(QFileInfo(destination).path()) || !QFile::copy(path, destination)) {
				result.failed = true;
				continue;
			}
			QFile::setPermissions(destination, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
			++result.copied;
			result.bytes += info.size();
			if (progress && !progress(result.copied)) {
				result.cancelled = true;
				return false;
			}
		}
	}
	return true;
}

// Files a character folder can hold that the game reads: images, voices, animation scripts.
// Folders are entered.
bool isCharacterFile(const QString& relative, bool isDir)
{
	if (isDir)
		return true;
	static const char* const kTypes[] = { ".png", ".jpg", ".jpeg", ".wav", ".ogg", ".xml" };
	for (const char* type : kTypes) {
		if (relative.endsWith(QLatin1String(type), Qt::CaseInsensitive))
			return true;
	}
	return false;
}

}

ImportResult importUserContent(const QString& oldRoot, const QString& dataRoot, const ImportLimits& limits,
	const std::function<bool(qint64)>& progress)
{
	ImportResult result;
	const QString userFolder = oldRoot + QStringLiteral("/User");
	const QFileInfo oldUser(userFolder);
	if (!oldUser.isDir() || oldUser.isSymLink() || !isWhereListed(userFolder, realPath(oldRoot), QStringLiteral("User")))
		return result;
	const std::filesystem::path realUser = realPath(userFolder);

	for (const char* sub : kFolders) {
		const QString source = userFolder + QLatin1Char('/') + QLatin1String(sub);
		const QString target = dataRoot + QStringLiteral("/User/") + QLatin1String(sub);
		const QFileInfo sourceInfo(source);
		if (!sourceInfo.isDir() || sourceInfo.isSymLink() || !isWhereListed(source, realUser, QLatin1String(sub)))
			continue;
		const auto notGenerated = [sub](const QString& relative, bool) { return !isGeneratedMusicFile(sub, relative); };
		if (!copyTree(source, target, notGenerated, limits, progress, result))
			return result;
	}
	return result;
}

namespace {

// isSafeFolderName, plus what Windows would change or refuse: a trailing dot or space (Win32
// drops them, so "Arle." would merge into "Arle") and the reserved device names.
bool isPackFolderName(const QString& name)
{
	if (!ppvs::isSafeFolderName(name.toStdString()) || name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
		return false;
	const QString stem = name.section(QLatin1Char('.'), 0, 0).toUpper();
	static const char* const kReserved[] = { "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6",
		"COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9" };
	for (const char* reserved : kReserved) {
		if (stem == QLatin1String(reserved))
			return false;
	}
	return true;
}

}

bool isCharacterFolder(const QString& folder)
{
	const QFileInfo info(folder);
	if (!info.isDir() || info.isSymLink())
		return false;
	static const char* const kMarkers[] = { "field.png", "icon.png", "name.png", "select.png" };
	QDirIterator it(folder, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
	int seen = 0;
	while (it.hasNext() && seen++ < 4096) {
		it.next();
		const QFileInfo entry = it.fileInfo();
		if (entry.isSymLink())
			continue;
		const QString name = entry.fileName();
		if (entry.isDir()) {
			if (name.compare(QLatin1String("Voice"), Qt::CaseInsensitive) == 0 || name.compare(QLatin1String("Animation"), Qt::CaseInsensitive) == 0)
				return true;
			continue;
		}
		for (const char* marker : kMarkers) {
			if (name.compare(QLatin1String(marker), Qt::CaseInsensitive) == 0)
				return true;
		}
	}
	return false;
}

QStringList characterPackFolders(const QString& folder)
{
	const std::filesystem::path realFolder = realPath(folder);
	if (realFolder.empty() || QFileInfo(folder).isSymLink())
		return {};

	// Character folders inside it come first, so a stray icon.png next to them does not turn the
	// whole pack into one character. Only the first kMaxPackEntries entries are looked at.
	QStringList found;
	QDirIterator it(folder, QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
	int seen = 0;
	while (it.hasNext() && found.size() < kMaxPackCharacters && seen++ < kMaxPackEntries) {
		const QString path = it.next();
		const QFileInfo info = it.fileInfo();
		if (info.isSymLink() || !isPackFolderName(info.fileName()) || !isWhereListed(path, realFolder, info.fileName()))
			continue;
		if (isCharacterFolder(path))
			found.append(path);
	}
	if (found.isEmpty() && isCharacterFolder(folder) && isPackFolderName(QFileInfo(folder).fileName()))
		return { folder };
	found.sort();
	return found;
}

ImportResult importCharacterPack(const QString& folder, const QString& dataRoot, const ImportLimits& limits,
	const std::function<bool(qint64)>& progress)
{
	ImportResult result;
	const QString characters = dataRoot + QStringLiteral("/User/Characters");
	for (const QString& source : characterPackFolders(folder)) {
		const QString name = QFileInfo(source).fileName();
		if (!isPackFolderName(name)) {
			++result.skipped;
			continue;
		}
		const QString target = characters + QLatin1Char('/') + name;
		if (!isInside(characters, target)) {
			++result.skipped;
			continue;
		}
		if (!copyTree(source, target, isCharacterFile, limits, progress, result))
			return result;
	}
	return result;
}
