#include "importdata.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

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

ImportResult importUserContent(const QString& oldRoot, const QString& dataRoot, const ImportLimits& limits,
	const std::function<bool(qint64)>& progress)
{
	ImportResult result;
	const QFileInfo oldUser(oldRoot + QStringLiteral("/User"));
	if (!oldUser.isDir() || oldUser.isSymLink())
		return result;

	for (const char* sub : kFolders) {
		const QString source = oldRoot + QStringLiteral("/User/") + QLatin1String(sub);
		const QString target = dataRoot + QStringLiteral("/User/") + QLatin1String(sub);
		const QFileInfo sourceInfo(source);
		if (!sourceInfo.isDir() || sourceInfo.isSymLink())
			continue;
		const QString canonicalSource = sourceInfo.canonicalFilePath();
		if (canonicalSource.isEmpty())
			continue;

		// Walk the folder by hand so nothing is entered that leads elsewhere. Qt 6 does not report
		// an NTFS junction as a symlink, and a recursive QDirIterator descends into it, so every
		// entry must also resolve (canonicalFilePath follows symlinks, junctions and mount points)
		// to a path inside the source folder. Special files (FIFOs, devices) are not listed
		// without QDir::System.
		QStringList pending { source };
		while (!pending.isEmpty()) {
			QDirIterator it(pending.takeLast(), QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
			while (it.hasNext()) {
				const QString path = it.next();
				const QFileInfo info = it.fileInfo();
				const QString relative = QDir(source).relativeFilePath(path);
				const QString destination = target + QLatin1Char('/') + relative;
				const QString resolved = info.canonicalFilePath();
				if (info.isSymLink() || resolved.isEmpty() || !isInside(canonicalSource, resolved)
					|| !isPlainRelative(relative) || !isInside(target, destination) || isGeneratedMusicFile(sub, relative)) {
					++result.skipped;
					continue;
				}
				if (info.isDir()) {
					if (!QDir().mkpath(destination))
						result.failed = true;
					pending.append(path);
					continue;
				}
				if (!info.isFile() || QFileInfo::exists(destination)) {
					++result.skipped;
					continue;
				}
				if (result.copied + 1 > limits.maxFiles || result.bytes + info.size() > limits.maxBytes) {
					result.limitReached = true;
					return result;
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
					return result;
				}
			}
		}
	}
	return result;
}
