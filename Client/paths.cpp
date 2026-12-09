#include "paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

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

PathInputs currentPathInputs()
{
	PathInputs in;
	in.appDir = QCoreApplication::applicationDirPath();
	const QString conf = in.appDir + QStringLiteral("/puyovs.conf");
	in.confExists = QFileInfo(conf).isFile();
	if (in.confExists) {
		const QSettings settings(conf, QSettings::IniFormat);
		in.confAssets = settings.value(QStringLiteral("paths/assets")).toString();
		in.confPortable = settings.value(QStringLiteral("paths/portable"), true).toBool();
	}
	in.standardDataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
#ifdef Q_OS_WIN
	// Next to the executable, wherever it was installed; no path fixed at build time.
	in.defaultAssets = in.appDir;
#else
	in.defaultAssets = QStringLiteral(PREFIX "/share/puyovs");
#endif
	return in;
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
