#include "assetcopy.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <vector>

namespace {

const QString kStampName = QStringLiteral(".pvs-assets-stamp");
constexpr qint64 kMaxStampBytes = 256;

struct SourceFile {
	QString relative;
	qint64 size;
};

void setError(QString* error, const QString& message)
{
	if (error)
		*error = message;
}

QString readStamp(const QString& dest)
{
	QFile f(dest + QLatin1Char('/') + kStampName);
	if (!f.open(QIODevice::ReadOnly))
		return QString();
	return QString::fromUtf8(f.read(kMaxStampBytes));
}

// Lists the source files, checking names and limits. Sizes here are only for the up-to-date check
// and the early limit check; the copy counts the bytes it really reads.
bool listSource(const QString& source, const AssetCopyLimits& limits, std::vector<SourceFile>& files, QString* error)
{
	const QDir root(source);
	if (!root.exists()) {
		setError(error, QStringLiteral("no bundled game data at %1").arg(source));
		return false;
	}
	const QString base = root.path() + QLatin1Char('/');
	qint64 total = 0;
	QDirIterator it(root.path(), QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
		QDirIterator::Subdirectories);
	while (it.hasNext()) {
		it.next();
		const QFileInfo info = it.fileInfo();
		// The iterator builds each path from `base`, so the name is what follows it. (Not
		// QDir::relativeFilePath, which gives "../x" names for a relative source.)
		const QString path = info.filePath();
		if (!path.startsWith(base)) {
			setError(error, QStringLiteral("unexpected path in the bundled game data: %1").arg(path));
			return false;
		}
		const QString relative = path.mid(base.size());
		if (info.isSymLink()) {
			setError(error, QStringLiteral("symlink in the bundled game data: %1").arg(relative));
			return false;
		}
		if (!isSafeAssetName(relative)) {
			setError(error, QStringLiteral("bad name in the bundled game data: %1").arg(relative));
			return false;
		}
		if (info.isDir())
			continue;
		if (!info.isFile()) {
			setError(error, QStringLiteral("not a plain file: %1").arg(relative));
			return false;
		}
		if (static_cast<int>(files.size()) >= limits.maxFiles) {
			setError(error, QStringLiteral("more than %1 files in the bundled game data").arg(limits.maxFiles));
			return false;
		}
		const qint64 size = info.size();
		if (size < 0 || size > limits.maxFileBytes || size > limits.maxTotalBytes - total) {
			setError(error, QStringLiteral("bundled game data too large at %1").arg(relative));
			return false;
		}
		total += size;
		files.push_back({ relative, size });
	}
	return true;
}

// Deletes a folder of ours. A symlink is unlinked, never followed (removeRecursively does not
// follow links inside the tree either).
bool removeOurs(const QString& path)
{
	const QFileInfo info(path);
	if (info.isSymLink())
		return QFile::remove(path);
	return !info.exists() || QDir(path).removeRecursively();
}

bool upToDate(const QString& dest, const QString& stamp, const std::vector<SourceFile>& files)
{
	if (readStamp(dest) != stamp)
		return false;
	for (const SourceFile& f : files) {
		const QFileInfo info(dest + QLatin1Char('/') + f.relative);
		if (info.isSymLink() || !info.isFile() || info.size() != f.size)
			return false;
	}
	return true;
}

// Copies one file, stopping at the per-file and total limits whatever the file claims its size is.
bool copyFile(const QString& from, const QString& to, qint64& total, const AssetCopyLimits& limits, QString* error)
{
	QFile in(from);
	if (!in.open(QIODevice::ReadOnly)) {
		setError(error, QStringLiteral("cannot read %1").arg(from));
		return false;
	}
	QFile out(to);
	if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
		setError(error, QStringLiteral("cannot write %1").arg(to));
		return false;
	}
	qint64 written = 0;
	char buffer[64 * 1024];
	for (;;) {
		const qint64 n = in.read(buffer, sizeof(buffer));
		if (n < 0) {
			setError(error, QStringLiteral("read error in %1").arg(from));
			return false;
		}
		if (n == 0)
			break;
		if (n > limits.maxFileBytes - written || n > limits.maxTotalBytes - total) {
			setError(error, QStringLiteral("bundled game data too large at %1").arg(from));
			return false;
		}
		if (out.write(buffer, n) != n) {
			setError(error, QStringLiteral("write error in %1").arg(to));
			return false;
		}
		written += n;
		total += n;
	}
	return out.flush();
}

}

bool isSafeAssetName(const QString& relative)
{
	if (relative.isEmpty() || relative.size() > 1024 || relative.startsWith(QLatin1Char('/')))
		return false;
	for (const QChar c : relative) {
		if (c.unicode() < 0x20 || c.unicode() == 0x7f || c == QLatin1Char('\\') || c == QLatin1Char(':'))
			return false;
	}
	const QStringList parts = relative.split(QLatin1Char('/'));
	for (const QString& part : parts) {
		if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String("..") || part.size() > 255)
			return false;
	}
	return true;
}

AssetCopyResult syncBundledAssets(const QString& source, const QString& dest, const QString& stamp,
	QString* error, const AssetCopyLimits& limits)
{
	std::vector<SourceFile> files;
	if (!listSource(source, limits, files, error))
		return AssetCopyResult::Failed;
	if (upToDate(dest, stamp, files))
		return AssetCopyResult::UpToDate;

	const QString cleanDest = QDir::cleanPath(dest);
	const QString staging = cleanDest + QStringLiteral(".new");
	// Left over from an interrupted copy. Ours, inside the private data folder.
	if (!removeOurs(staging)) {
		setError(error, QStringLiteral("cannot clear %1").arg(staging));
		return AssetCopyResult::Failed;
	}
	auto fail = [&] {
		QDir(staging).removeRecursively();
		return AssetCopyResult::Failed;
	};
	if (!QDir().mkpath(staging)) {
		setError(error, QStringLiteral("cannot create %1").arg(staging));
		return fail();
	}

	qint64 total = 0;
	for (const SourceFile& f : files) {
		const QString target = staging + QLatin1Char('/') + f.relative;
		if (!QDir().mkpath(QFileInfo(target).path())) {
			setError(error, QStringLiteral("cannot create the folder for %1").arg(f.relative));
			return fail();
		}
		if (!copyFile(source + QLatin1Char('/') + f.relative, target, total, limits, error))
			return fail();
	}
	{
		QSaveFile stampFile(staging + QLatin1Char('/') + kStampName);
		if (!stampFile.open(QIODevice::WriteOnly) || stampFile.write(stamp.toUtf8()) < 0 || !stampFile.commit()) {
			setError(error, QStringLiteral("cannot write the stamp"));
			return fail();
		}
	}

	// Swap: move the old copy aside, move the new one in, then delete the old one. If the move
	// in fails the old copy goes back. If the process dies in between, the next start finds no
	// stamp and copies again.
	const QString retired = cleanDest + QStringLiteral(".old");
	if (!removeOurs(retired)) {
		setError(error, QStringLiteral("cannot clear %1").arg(retired));
		return fail();
	}
	const QFileInfo old(cleanDest);
	bool movedAside = false;
	if (old.isSymLink()) {
		if (!QFile::remove(cleanDest)) {
			setError(error, QStringLiteral("cannot remove the link at %1").arg(cleanDest));
			return fail();
		}
	} else if (old.exists()) {
		if (!QDir().rename(cleanDest, retired)) {
			setError(error, QStringLiteral("cannot move the old copy at %1 aside").arg(cleanDest));
			return fail();
		}
		movedAside = true;
	}
	if (!QDir().rename(staging, cleanDest)) {
		setError(error, QStringLiteral("cannot move %1 into place").arg(staging));
		if (movedAside)
			QDir().rename(retired, cleanDest);
		return fail();
	}
	removeOurs(retired);
	return AssetCopyResult::Copied;
}

bool writeNoMediaMarker(const QString& dir)
{
	const QString path = dir + QStringLiteral("/.nomedia");
	if (QFileInfo(path).isFile())
		return true;
	QFile f(path);
	return f.open(QIODevice::WriteOnly) && f.flush();
}
