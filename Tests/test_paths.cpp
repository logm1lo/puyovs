// Where the client keeps game data and user data (Client/paths.h). A puyovs.conf next to the
// executable means portable; otherwise user data goes in the per-user folder, created readable
// by the user only.

#include "../Client/paths.h"
#include "check.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

namespace {

PathInputs inputs()
{
	PathInputs in;
	in.appDir = "/opt/pvs";
	in.standardDataDir = "/home/u/.local/share/PuyoVS";
	in.defaultAssets = "/usr/share/puyovs";
	return in;
}

}

int main()
{
	{
		// Installed: no conf.
		const AppPaths p = resolvePaths(inputs());
		CHECK(!p.portable);
		CHECK(p.data == "/home/u/.local/share/PuyoVS");
		CHECK(p.assets == "/usr/share/puyovs");
	}
	{
		// Portable: a conf with assets = "." keeps everything next to the executable.
		PathInputs in = inputs();
		in.confExists = true;
		in.confAssets = ".";
		const AppPaths p = resolvePaths(in);
		CHECK(p.portable);
		CHECK(p.data == "/opt/pvs");
		CHECK(p.assets == "/opt/pvs");
	}
	{
		// Relative asset path, resolved against the executable's folder.
		PathInputs in = inputs();
		in.confExists = true;
		in.confAssets = "../share/game/";
		const AppPaths p = resolvePaths(in);
		CHECK(p.assets == "/opt/share/game");
		CHECK(p.data == "/opt/pvs");
	}
	{
		// A conf without an asset path uses the installed data; portable=false uses the
		// per-user folder.
		PathInputs in = inputs();
		in.confExists = true;
		in.confPortable = false;
		const AppPaths p = resolvePaths(in);
		CHECK(!p.portable);
		CHECK(p.assets == "/usr/share/puyovs");
		CHECK(p.data == "/home/u/.local/share/PuyoVS");
	}
	{
		// The conf only counts when it exists.
		PathInputs in = inputs();
		in.confAssets = "/somewhere";
		CHECK(resolvePaths(in).assets == "/usr/share/puyovs");
	}

	QTemporaryDir tmp;
	CHECK(tmp.isValid());
	const QFileDevice::Permissions others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
		| QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
	{
		// A new data folder (and missing parents) is created private, with its User/ folders.
		const QString root = tmp.filePath("a/b/PuyoVS");
		CHECK(ensureDataRoot(root, true));
		CHECK(QDir(root + "/User/Replays").exists());
		CHECK(QDir(root + "/User/Music/Fever").exists());
		CHECK(QDir(root + "/User/Logs").exists());
#ifdef Q_OS_UNIX
		CHECK((QFile::permissions(root) & others) == 0);
#endif
	}
	{
		// An existing per-user folder is tightened; a portable one keeps its mode.
		const QString open = tmp.filePath("open");
		const QString portable = tmp.filePath("portable");
		const QFileDevice::Permissions wide = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
			| QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
		CHECK(QDir().mkdir(open, wide));
		CHECK(QDir().mkdir(portable, wide));
		CHECK(ensureDataRoot(open, true));
		CHECK(ensureDataRoot(portable, false));
#ifdef Q_OS_UNIX
		CHECK((QFile::permissions(open) & others) == 0);
		CHECK((QFile::permissions(portable) & others) != 0);
#endif
		CHECK(QDir(portable + "/User/Characters").exists());
	}
	TEST_MAIN_END();
}
