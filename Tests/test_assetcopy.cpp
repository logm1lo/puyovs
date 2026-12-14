// Android copies the game data out of the APK into its private folder (Client/assetcopy.cpp).
// Checks: name rules, the copy itself, the version stamp, the size and count limits, symlinks,
// that a failed copy keeps the old one, and the .nomedia marker.

#include "../Client/assetcopy.h"
#include "check.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

static bool writeFile(const QString& path, const QByteArray& bytes)
{
	QDir().mkpath(QFileInfo(path).path());
	QFile f(path);
	return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

static QByteArray readAll(const QString& path)
{
	QFile f(path);
	return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// Same files with the same bytes (dest may also hold the stamp).
static bool sameTree(const QString& a, const QString& b)
{
	int count = 0;
	QDirIterator it(a, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
	while (it.hasNext()) {
		const QString path = it.next();
		const QString rel = QDir(a).relativeFilePath(path);
		if (readAll(path) != readAll(b + "/" + rel))
			return false;
		++count;
	}
	return count > 0;
}

int main(int argc, char** argv)
{
	const QString assets = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral("Assets");

	// Names
	CHECK(isSafeAssetName("Data/Lobby/alert.wav"));
	CHECK(isSafeAssetName("puyovs.conf"));
	CHECK(isSafeAssetName(".hidden"));
	CHECK(!isSafeAssetName(""));
	CHECK(!isSafeAssetName("../x"));
	CHECK(!isSafeAssetName("Data/../../x"));
	CHECK(!isSafeAssetName("Data/./x"));
	CHECK(!isSafeAssetName("/etc/passwd"));
	CHECK(!isSafeAssetName("Data//x"));
	CHECK(!isSafeAssetName("Data/"));
	CHECK(!isSafeAssetName("C:/x"));
	CHECK(!isSafeAssetName("Data\\..\\x"));
	CHECK(!isSafeAssetName(QString("a") + QChar(0) + "b"));
	CHECK(!isSafeAssetName("a\nb"));
	CHECK(!isSafeAssetName(QString(256, 'a')));
	CHECK(isSafeAssetName(QString(255, 'a')));
	CHECK(!isSafeAssetName(QString(4, 'a') + QString("/b").repeated(600)));

	QTemporaryDir tmp;
	CHECK(tmp.isValid());
	const QString data = tmp.path() + "/data";
	const QString dest = data + "/Assets";

	// The real shipped game data copies whole, then is up to date.
	{
		QString error;
		CHECK(syncBundledAssets(assets, dest, "1.0", &error) == AssetCopyResult::Copied);
		CHECK(error.isEmpty());
		CHECK(sameTree(assets, dest));
		CHECK(QFileInfo(dest + "/Data").isDir());
		CHECK(!QFileInfo::exists(dest + ".new"));
		CHECK(syncBundledAssets(assets, dest, "1.0") == AssetCopyResult::UpToDate);
	}
	{
		// A second version swaps in cleanly and leaves nothing beside it.
		CHECK(syncBundledAssets(assets, dest, "1.1") == AssetCopyResult::Copied);
		CHECK(!QFileInfo::exists(dest + ".old"));
		CHECK(!QFileInfo::exists(dest + ".new"));
	}

	// A small source for the rest.
	const QString src = tmp.path() + "/src";
	CHECK(writeFile(src + "/Data/a.txt", "alpha"));
	CHECK(writeFile(src + "/Data/Sub/b.txt", QByteArray(1000, 'b')));
	CHECK(writeFile(src + "/top.txt", "top"));

	// A new stamp replaces the copy; files that are gone from the source go too.
	CHECK(writeFile(dest + "/stale.txt", "old"));
	CHECK(syncBundledAssets(src, dest, "2.0") == AssetCopyResult::Copied);
	CHECK(sameTree(src, dest));
	CHECK(!QFileInfo::exists(dest + "/stale.txt"));
	CHECK(!QFileInfo::exists(dest + "/Data/Lobby"));
	CHECK(syncBundledAssets(src, dest, "2.0") == AssetCopyResult::UpToDate);

	// Same stamp, but a damaged or missing file: copied again.
	CHECK(writeFile(dest + "/Data/a.txt", "al"));
	CHECK(syncBundledAssets(src, dest, "2.0") == AssetCopyResult::Copied);
	CHECK(readAll(dest + "/Data/a.txt") == "alpha");
	QFile::remove(dest + "/top.txt");
	CHECK(syncBundledAssets(src, dest, "2.0") == AssetCopyResult::Copied);
	CHECK(readAll(dest + "/top.txt") == "top");

	// Limits. Each failure keeps the previous copy and leaves no staging folder behind.
	auto keptOld = [&] {
		return readAll(dest + "/Data/a.txt") == "alpha" && !QFileInfo::exists(dest + ".new");
	};
	{
		AssetCopyLimits l;
		l.maxFileBytes = 999; // b.txt is 1000
		QString error;
		CHECK(syncBundledAssets(src, dest, "3.0", &error, l) == AssetCopyResult::Failed);
		CHECK(!error.isEmpty());
		CHECK(keptOld());
	}
	{
		AssetCopyLimits l;
		l.maxTotalBytes = 1007; // 5 + 1000 + 3 = 1008
		CHECK(syncBundledAssets(src, dest, "3.0", nullptr, l) == AssetCopyResult::Failed);
		CHECK(keptOld());
		l.maxTotalBytes = 1008;
		CHECK(syncBundledAssets(src, dest, "3.0", nullptr, l) == AssetCopyResult::Copied);
		CHECK(syncBundledAssets(src, dest, "2.0") == AssetCopyResult::Copied);
	}
	{
		AssetCopyLimits l;
		l.maxFiles = 2;
		CHECK(syncBundledAssets(src, dest, "3.0", nullptr, l) == AssetCopyResult::Failed);
		CHECK(keptOld());
	}

	// No source: fails, keeps the copy.
	CHECK(syncBundledAssets(tmp.path() + "/missing", dest, "3.0") == AssetCopyResult::Failed);
	CHECK(keptOld());

	// A leftover staging folder from an interrupted copy is cleared first.
	CHECK(writeFile(dest + ".new/junk.txt", "junk"));
	CHECK(syncBundledAssets(src, dest, "4.0") == AssetCopyResult::Copied);
	CHECK(!QFileInfo::exists(dest + "/junk.txt"));
	CHECK(!QFileInfo::exists(dest + ".new"));

#ifndef Q_OS_WIN
	{
		// Symlinks in the source are refused, whether they point at a file or a folder.
		const QString outside = tmp.path() + "/outside";
		CHECK(writeFile(outside + "/secret.txt", "secret"));
		const QString linkSrc = tmp.path() + "/linksrc";
		CHECK(writeFile(linkSrc + "/ok.txt", "ok"));
		CHECK(QFile::link(outside + "/secret.txt", linkSrc + "/file-link"));
		CHECK(syncBundledAssets(linkSrc, dest, "5.0") == AssetCopyResult::Failed);
		QFile::remove(linkSrc + "/file-link");
		CHECK(QFile::link(outside, linkSrc + "/dir-link"));
		CHECK(syncBundledAssets(linkSrc, dest, "5.0") == AssetCopyResult::Failed);
		CHECK(keptOld());
		QFile::remove(linkSrc + "/dir-link");

		// A file that can't be read fails mid-copy: the staging folder goes, the old copy stays.
		// (Skipped as root, who can read it anyway.)
		if (geteuid() != 0) {
			CHECK(writeFile(linkSrc + "/locked.txt", "locked"));
			CHECK(QFile::setPermissions(linkSrc + "/locked.txt", QFileDevice::Permissions()));
			CHECK(syncBundledAssets(linkSrc, dest, "5.0") == AssetCopyResult::Failed);
			CHECK(keptOld());
			QFile::setPermissions(linkSrc + "/locked.txt", QFileDevice::ReadOwner | QFileDevice::WriteOwner);
			QFile::remove(linkSrc + "/locked.txt");
		}

		// Names a Windows or Android path could misread.
		CHECK(writeFile(linkSrc + "/a\\b.txt", "x"));
		CHECK(syncBundledAssets(linkSrc, dest, "5.0") == AssetCopyResult::Failed);
		QFile::remove(linkSrc + "/a\\b.txt");
		CHECK(writeFile(linkSrc + "/c:d.txt", "x"));
		CHECK(syncBundledAssets(linkSrc, dest, "5.0") == AssetCopyResult::Failed);
		QFile::remove(linkSrc + "/c:d.txt");
		CHECK(keptOld());

		// Symlinks planted inside an existing copy (and a symlinked "<dest>.old") are removed
		// with it, not followed.
		CHECK(QFile::link(outside, dest + "/Data/planted-dir"));
		CHECK(QFile::link(outside + "/secret.txt", dest + "/planted-file"));
		CHECK(QFile::link(outside, dest + ".old"));
		CHECK(syncBundledAssets(src, dest, "5.1") == AssetCopyResult::Copied);
		CHECK(!QFileInfo(dest + "/Data/planted-dir").isSymLink());
		CHECK(!QFileInfo::exists(dest + ".old"));
		CHECK(!QFileInfo(dest + ".old").isSymLink());
		CHECK(readAll(outside + "/secret.txt") == "secret");
		CHECK(sameTree(src, dest));

		// A destination (or staging folder) that is a symlink is replaced, never written
		// through: the folder it points at stays as it was.
		const QString linkedDest = tmp.path() + "/linked/Assets";
		QDir().mkpath(tmp.path() + "/linked");
		CHECK(QFile::link(outside, linkedDest));
		CHECK(QFile::link(outside, linkedDest + ".new"));
		CHECK(syncBundledAssets(src, linkedDest, "6.0") == AssetCopyResult::Copied);
		CHECK(!QFileInfo(linkedDest).isSymLink());
		CHECK(sameTree(src, linkedDest));
		CHECK(readAll(outside + "/secret.txt") == "secret");
		CHECK(QDir(outside).entryList(QDir::Files | QDir::Hidden).size() == 1);
	}
#endif

	// .nomedia
	CHECK(writeNoMediaMarker(data));
	CHECK(QFileInfo(data + "/.nomedia").isFile());
	CHECK(writeNoMediaMarker(data));
	CHECK(!writeNoMediaMarker(tmp.path() + "/missing-folder"));

	TEST_MAIN_END();
}
