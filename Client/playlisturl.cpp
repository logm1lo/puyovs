#include "playlisturl.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>

QUrl playlistEntryUrl(const QString& dir, const QString& path)
{
	static const QRegularExpression scheme(QStringLiteral("^[a-zA-Z][a-zA-Z0-9+.-]{1,15}:"));

	// Windows drive letters ("C:\...", "C:/...") are paths, not schemes.
	static const QRegularExpression drive(QStringLiteral("^[a-zA-Z]:[\\\\/]"));

	if (path.contains(scheme) && !path.contains(drive)) {
		const QUrl url(path);
		if (url.scheme().compare(QLatin1String("file"), Qt::CaseInsensitive) == 0 && url.isLocalFile())
			return QUrl::fromLocalFile(url.toLocalFile());
		return {};
	}
	if (dir.contains(scheme) && !dir.contains(drive))
		return {};

	if (QDir::isRelativePath(path) && !dir.isEmpty())
		return QUrl::fromLocalFile(QDir::cleanPath(QDir(dir).filePath(path)));
	return QUrl::fromLocalFile(QDir::cleanPath(path));
}

QByteArray readPlaylistFile(const QString& fileName)
{
	QFile file(fileName);
	if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxPlaylistSize)
		return {};
	return file.read(kMaxPlaylistSize);
}
