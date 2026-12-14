#include "paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifndef PREFIX
#define PREFIX "/usr/local"
#endif

namespace {

AppPaths gPaths;

QString absoluteIn(const QString& base, const QString& path)
{
	return QDir::cleanPath(QDir(base).absoluteFilePath(path));
}

constexpr QFileDevice::Permissions kPrivateDir = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;

}

AppPaths resolvePaths(const PathInputs& in)
{
	AppPaths out;
	out.assets = in.defaultAssets;
	if (in.confExists && !in.confAssets.isEmpty())
		out.assets = absoluteIn(in.appDir, in.confAssets);
	out.portable = in.confExists && in.confPortable;
	out.data = out.portable ? QDir::cleanPath(in.appDir) : QDir::cleanPath(in.standardDataDir);
	out.assets = QDir::cleanPath(out.assets);
	return out;
}

bool isTrustedDir(const QString& path)
{
#ifdef Q_OS_UNIX
	struct stat st {};
	if (::stat(QFile::encodeName(path).constData(), &st) != 0 || !S_ISDIR(st.st_mode))
		return false;
	if (st.st_uid != 0 && st.st_uid != ::geteuid())
		return false;
	return (st.st_mode & (S_IWGRP | S_IWOTH)) == 0;
#else
	return QFileInfo(path).isDir();
#endif
}

QString installedAssetsDir(const QString& appDir, const QString& prefixAssets)
{
	const QString prefix = QDir::cleanPath(appDir + QStringLiteral("/.."));
	const QString share = prefix + QStringLiteral("/share");
	const QString relocated = share + QStringLiteral("/puyovs");
	for (const QString& dir : { prefix, share, relocated, relocated + QStringLiteral("/Data") }) {
		if (!isTrustedDir(dir))
			return prefixAssets;
	}
	return relocated;
}

PathInputs currentPathInputs()
{
	PathInputs in;
	in.appDir = QCoreApplication::applicationDirPath();
	in.standardDataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
#ifdef Q_OS_ANDROID
	// Everything lives in the app's private folder (/data/data/<app>/files), which other apps,
	// the gallery and music players can't see. No portable mode. The game data is copied there
	// from the APK at startup (assetcopy.h).
	if (!in.standardDataDir.isEmpty())
		in.defaultAssets = QDir::cleanPath(in.standardDataDir) + QStringLiteral("/Assets");
	return in;
#else
	const QString conf = in.appDir + QStringLiteral("/puyovs.conf");
	in.confExists = QFileInfo(conf).isFile();
	if (in.confExists) {
		const QSettings settings(conf, QSettings::IniFormat);
		in.confAssets = settings.value(QStringLiteral("paths/assets")).toString();
		in.confPortable = settings.value(QStringLiteral("paths/portable"), true).toBool();
	}
#ifdef Q_OS_WIN
	// Next to the executable, wherever it was installed; no path fixed at build time.
	in.defaultAssets = in.appDir;
#else
	in.defaultAssets = installedAssetsDir(in.appDir, QStringLiteral(PREFIX "/share/puyovs"));
#endif
	return in;
#endif
}

bool ensureDataRoot(const QString& path, bool tighten)
{
	QDir dir(path);
	if (!dir.exists()) {
		const QString parent = QFileInfo(QDir::cleanPath(path)).path();
		if (!QDir().mkpath(parent) || !QDir().mkdir(path, kPrivateDir))
			return false;
	} else if (tighten && !QFile::setPermissions(path, kPrivateDir)) {
		return false;
	}
	static const char* const subfolders[] = {
		"User/Characters", "User/Backgrounds", "User/Puyo", "User/Sounds",
		"User/Music/Normal", "User/Music/Fever", "User/Replays", "User/Logs"
	};
	for (const char* sub : subfolders) {
		if (!dir.mkpath(QString::fromLatin1(sub)))
			return false;
	}
	return true;
}

QString userPath(const QString& relative)
{
	return gPaths.data + QLatin1Char('/') + relative;
}

void setAppPaths(const AppPaths& paths)
{
	gPaths = paths;
}

const AppPaths& appPaths()
{
	return gPaths;
}
