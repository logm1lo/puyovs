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
		// A binary moved together with its share/puyovs (an AppImage, or another prefix) finds
		// its own game data; without Data/ there, the configured prefix is used.
		const QString root = tmp.filePath("reloc");
		CHECK(QDir().mkpath(root + "/usr/bin"));
		CHECK(installedAssetsDir(root + "/usr/bin", "/usr/local/share/puyovs") == "/usr/local/share/puyovs");
		CHECK(QDir().mkpath(root + "/usr/share/puyovs"));
		CHECK(installedAssetsDir(root + "/usr/bin", "/usr/local/share/puyovs") == "/usr/local/share/puyovs");
		CHECK(QDir().mkpath(root + "/usr/share/puyovs/Data"));
		// Fixed modes, whatever the umask (0002 would make them group-writable).
		const QFileDevice::Permissions plain = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
			| QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
		for (const char* sub : { "/usr", "/usr/share", "/usr/share/puyovs", "/usr/share/puyovs/Data" })
			CHECK(QFile::setPermissions(root + sub, plain));
		CHECK(installedAssetsDir(root + "/usr/bin", "/usr/local/share/puyovs") == QDir::cleanPath(root + "/usr/share/puyovs"));
		CHECK(installedAssetsDir(root + "/usr/bin/", "/x") == QDir::cleanPath(root + "/usr/share/puyovs"));
#ifdef Q_OS_UNIX
		// A folder on the way that others can write is not trusted: someone else could have
		// made it, or could replace what is in it (a binary unpacked under /tmp/x/).
		const QFileDevice::Permissions open = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
			| QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
			| QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
		for (const char* sub : { "/usr", "/usr/share", "/usr/share/puyovs", "/usr/share/puyovs/Data" }) {
			const QString dir = root + sub;
			const QFileDevice::Permissions before = QFile::permissions(dir);
			CHECK(QFile::setPermissions(dir, open));
			CHECK(!isTrustedDir(dir));
			CHECK(installedAssetsDir(root + "/usr/bin", "/x") == "/x");
			CHECK(QFile::setPermissions(dir, before));
		}
		CHECK(installedAssetsDir(root + "/usr/bin", "/x") == QDir::cleanPath(root + "/usr/share/puyovs"));
		CHECK(!isTrustedDir(root + "/missing"));
		CHECK(!isTrustedDir("/tmp")); // world-writable (sticky or not)
		CHECK(isTrustedDir("/usr"));
		// A file named Data is not a folder.
		CHECK(QDir(root + "/usr/share/puyovs/Data").removeRecursively());
		{
			QFile data(root + "/usr/share/puyovs/Data");
			CHECK(data.open(QIODevice::WriteOnly));
		}
		CHECK(installedAssetsDir(root + "/usr/bin", "/x") == "/x");
#endif
	}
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
