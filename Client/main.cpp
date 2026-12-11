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

#include "paths.h"
#include "mainwindow.h"
#include "pvsapplication.h"
#include <QDebug>
#include <QDir>
#include <QSurfaceFormat>

#ifdef Q_OS_WIN
#include <QFileInfo>
#include <vector>
#include <windows.h> // Sleep, DLL search, module path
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
#ifdef Q_OS_WIN
	// Before anything loads a DLL at runtime: search the application folder and System32 only,
	// never the current directory or PATH, where a planted DLL could be picked up.
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
	// Qt plugins (platform, styles, image formats) only from next to the executable. Otherwise
	// Qt also looks in the plugin folder compiled into the build, such as C:\Qt\6.x\..., and any
	// signed-in user can create folders in C:\.
	{
		std::vector<wchar_t> exe(32768);
		const DWORD n = GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size()));
		if (n > 0 && n < exe.size()) {
			const QString dir = QFileInfo(QString::fromWCharArray(exe.data(), int(n))).absolutePath();
			QCoreApplication::setLibraryPaths({ dir + QStringLiteral("/plugins"), dir });
		}
	}
#endif
	// Qt 6 uses UTF-8 and high-DPI scaling by default, and runs natively on Wayland.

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

	// PVSApplication has resolved the folders and made the asset folder current (Client/paths.h).
	qDebug() << "Asset Path:" << appPaths().assets;
	qDebug() << "Data Path:" << appPaths().data << (appPaths().portable ? "(portable)" : "");

	MainWindow* w = new MainWindow();
	w->offerOldDataImport();
	w->showTelemetryPrompt();
	w->exec();
	return 0;
}
