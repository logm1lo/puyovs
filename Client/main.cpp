// Puyo Puyo VS
// Copyright (C) 2009-2022 Hernan and the Puyo Puyo VS contributors.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include "main.h"
#include "mainwindow.h"
#include "pvsapplication.h"
#include "qpadefault.h"
#include <QDebug>
#include <QDir>
#include <QSettings>
#include <QSurfaceFormat>
#include <QTextCodec>

#ifdef Q_OS_WIN
#include <windows.h> // for Sleep
#endif

void qSleep(int ms)
{
#ifdef Q_OS_WIN
	Sleep(uint(ms));
#else
	struct timespec ts = { ms / 1000, (ms % 1000) * 1000 * 1000 };
	nanosleep(&ts, NULL);
#endif
}

int main(int argc, char* argv[])
{
	QTextCodec::setCodecForLocale(QTextCodec::codecForName("UTF-8"));
#if QT_VERSION < QT_VERSION_CHECK(5, 0, 0)
	// UTF-8 is now default in Qt 5!
	QTextCodec::setCodecForCStrings(QTextCodec::codecForName("UTF-8"));
	// Qt switched to Xcb in Qt 5, so this is irrelevant now.
	QApplication::setAttribute(Qt::AA_X11InitThreads);
#endif
// Rewrite this using QT_VERSION_CHECK macro.
#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
	QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0) && defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
	// Must happen before the application object picks its platform plugin.
	{
		bool platformArg = false;
		for (int i = 1; i < argc; ++i) {
			const QByteArray arg(argv[i]);
			platformArg = platformArg || arg == "-platform" || arg == "--platform";
		}
		const char* platform = defaultQpaPlatform(qEnvironmentVariableIsSet("QT_QPA_PLATFORM"), platformArg,
			!qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"), !qEnvironmentVariableIsEmpty("DISPLAY"));
		if (platform) {
			qputenv("QT_QPA_PLATFORM", platform);
		}
	}
#endif
	// Every game window has its own OpenGL context; sharing lets them use one set of textures.
	// The renderer uses fixed-function OpenGL, so it needs a compatibility context, and the game
	// draws with depth tests.
	QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
	{
		QSurfaceFormat format;
		format.setRenderableType(QSurfaceFormat::OpenGL);
		format.setProfile(QSurfaceFormat::CompatibilityProfile);
		format.setDepthBufferSize(24);
		QSurfaceFormat::setDefaultFormat(format);
	}
	QApplication::setApplicationName("PuyoVS");
	PVSApplication a(argc, argv);
	QStringList args = a.arguments();

#ifdef PUYOVS_PACKAGED
	QDir::setCurrent(defaultAssetPath);
	QDebug() << "Running in packaged mode. puyovs.conf will be ignored.";
#else
	QString applicationPath = QCoreApplication::applicationDirPath();
	QDir applicationDir(applicationPath);

	// Check if a file named puyovs.conf exists.
	QString binPath = applicationDir.absolutePath();
	QString assetsPath = defaultAssetPath;

	// If puyovs.conf exists, use it.
	if (applicationDir.exists("puyovs.conf")) {
		QDir::setCurrent(binPath);
		QSettings settings("puyovs.conf", QSettings::IniFormat);
		if (settings.contains("paths/bin")) {
			binPath = settings.value("paths/bin").toString();
		}
		if (settings.contains("paths/assets")) {
			assetsPath = settings.value("paths/assets").toString();
		}
	}

	if (!assetsPath.isEmpty()) {
		QDir::setCurrent(assetsPath);
	}

	qDebug() << "Bin Path: " << binPath;
	qDebug() << "Asset Path: " << assetsPath;
#endif

	MainWindow* w = new MainWindow();
	w->showTelemetryPrompt();
	w->exec();
	return 0;
}
