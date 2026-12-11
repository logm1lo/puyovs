#include "importdata.h"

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

		// Walk the folder by hand, so nothing is entered that leads elsewhere: every entry must be
		// exactly where it is listed (isWhereListed). Special files (FIFOs, devices) are not listed
		// without QDir::System.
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
				const QFileInfo info = it.fileInfo();
				const QString relative = QDir(source).relativeFilePath(path);
				const QString destination = target + QLatin1Char('/') + relative;
				if (info.isSymLink() || !isWhereListed(path, folder.real, info.fileName()) || !isPlainRelative(relative)
					|| !isInside(target, destination) || isGeneratedMusicFile(sub, relative)) {
					++result.skipped;
					continue;
				}
				if (info.isDir()) {
					if (!QDir().mkpath(destination))
						result.failed = true;
					pending.push_back({ path, realPath(path) });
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
