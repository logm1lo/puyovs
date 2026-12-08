#include "playlisturl.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>

// Two leading separators in any mix (\\host\share, //host/share, \\?\UNC\..., /\host) name a
// network share or a device on Windows. Opening one sends the Windows login (NTLM) to that host.
static bool startsWithTwoSeparators(const QString& path)
{
	auto sep = [](QChar c) { return c == QLatin1Char('/') || c == QLatin1Char('\\'); };
	return path.size() >= 2 && sep(path.at(0)) && sep(path.at(1));
}

QUrl playlistEntryUrl(const QString& dir, const QString& path)
{
	if (startsWithTwoSeparators(path))
		return {};

	static const QRegularExpression scheme(QStringLiteral("^[a-zA-Z][a-zA-Z0-9+.-]{1,15}:"));

	// Windows drive letters ("C:\...", "C:/...") are paths, not schemes.
	static const QRegularExpression drive(QStringLiteral("^[a-zA-Z]:[\\\\/]"));

	if (path.contains(scheme) && !path.contains(drive)) {
		QUrl url(path);
		if (url.scheme().compare(QLatin1String("file"), Qt::CaseInsensitive) != 0 || !url.isLocalFile())
			return {};
		// file://host/share/x is a network share; only file:///x and file://localhost/x are local.
		if (!url.host().isEmpty() && url.host().compare(QLatin1String("localhost"), Qt::CaseInsensitive) != 0)
			return {};
		url.setHost(QString()); // Qt keeps "localhost" as //localhost/... in toLocalFile()
		const QString local = url.toLocalFile();
		if (startsWithTwoSeparators(local))
			return {};
		return QUrl::fromLocalFile(local);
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
