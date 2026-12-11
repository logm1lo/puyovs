// Importing user content from an older Puyo VS folder (Client/importdata.h). The old folder can
// hold packs from anyone: only regular files under the known User/ folders are copied, symlinks
// are never followed, nothing is overwritten, and the limits hold.

#include "../Client/importdata.h"
#include "check.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

#include <cstdio>
#include <filesystem>
#include <system_error>

namespace {

void write(const QString& path, const QByteArray& data)
{
	QDir().mkpath(QFileInfo(path).path());
	QFile f(path);
	if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
		std::abort();
}

QByteArray read(const QString& path)
{
	QFile f(path);
	return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

std::filesystem::path fsPath(const QString& path)
{
#ifdef _WIN32
	return std::filesystem::path(path.toStdWString());
#else
	return std::filesystem::path(path.toStdString());
#endif
}

// A real symlink. QFile::link makes a .lnk shortcut file on Windows, which is not one. On Windows
// creating a symlink needs admin or developer mode; without it the caller skips its checks.
bool symlink(const QString& target, const QString& link, bool directory)
{
	std::error_code ec;
	if (directory)
		std::filesystem::create_directory_symlink(fsPath(target), fsPath(link), ec);
	else
		std::filesystem::create_symlink(fsPath(target), fsPath(link), ec);
	if (ec)
		std::fprintf(stderr, "could not create symlink %s: %s; its checks are skipped\n", qPrintable(link), ec.message().c_str());
	return !ec;
}

#ifdef _WIN32
// An NTFS junction. Any user can make one without a privilege, and Qt 6 does not report it as a
// symlink.
bool junction(const QString& target, const QString& link)
{
	return QProcess::execute(QStringLiteral("cmd"),
			   { QStringLiteral("/c"), QStringLiteral("mklink"), QStringLiteral("/J"), QDir::toNativeSeparators(link), QDir::toNativeSeparators(target) })
		== 0;
}
#endif

}

int main()
{
	QTemporaryDir tmp;
	CHECK(tmp.isValid());
	// The folder names differ in more than case, so they are two folders on Windows too.
	const QString old = tmp.filePath("old/puyovs");
	const QString data = tmp.filePath("new/PuyoVS");
	const QString outside = tmp.filePath("outside");

	write(old + "/User/Characters/[PP20] Amitie/field.png", "png");
	write(old + "/User/Music/Normal/track.ogg", "ogg");
	write(old + "/User/Replays/Arle/2014-01-01/r.rvs", "rvs");
	write(old + "/User/Logs/chat.txt", "not imported");
	write(old + "/Settings.json", "{}");
	write(outside + "/secret.txt", "secret");
	write(data + "/User/Music/Normal/track.ogg", "mine");
	const bool fileLink = symlink(outside + "/secret.txt", old + "/User/Characters/link.png", false);
	CHECK(QDir().mkpath(old + "/User/Backgrounds"));
	const bool dirLink = symlink(outside, old + "/User/Backgrounds/linked", true);
	// A link back to its own folder: the walk must not go round it.
	CHECK(QDir().mkpath(old + "/User/Sounds"));
	symlink(old + "/User/Sounds", old + "/User/Sounds/loop", true);
#ifdef _WIN32
	CHECK(QDir().mkpath(old + "/User/Puyo"));
	CHECK(junction(outside, old + "/User/Puyo/junction"));
	CHECK(junction(old + "/User/Sounds", old + "/User/Sounds/junction_loop"));
#endif

	CHECK(looksLikeOldInstall(old));
	CHECK(!looksLikeOldInstall(outside));
	CHECK(!hasNoUserContent(data));

	const ImportResult r = importUserContent(old, data);
	CHECK(!r.failed && !r.limitReached && !r.cancelled);
	CHECK(read(data + "/User/Characters/[PP20] Amitie/field.png") == "png");
	CHECK(read(data + "/User/Replays/Arle/2014-01-01/r.rvs") == "rvs");
	// Existing files are kept.
	CHECK(read(data + "/User/Music/Normal/track.ogg") == "mine");
	// Symlinks are not followed, other folders and Settings.json are not imported.
	CHECK(!QFileInfo::exists(data + "/User/Characters/link.png"));
	CHECK(!QFileInfo::exists(data + "/User/Backgrounds/linked"));
	CHECK(!QFileInfo::exists(data + "/User/Backgrounds/linked/secret.txt"));
	CHECK(!QFileInfo::exists(data + "/User/Puyo/junction/secret.txt"));
	CHECK(!QFileInfo::exists(data + "/User/Logs/chat.txt"));
	CHECK(!QFileInfo::exists(data + "/Settings.json"));
	CHECK(r.copied == 2);
	CHECK(r.skipped >= 1 + (fileLink ? 1 : 0) + (dirLink ? 1 : 0)); // the existing track, the links
#ifdef Q_OS_UNIX
	CHECK((QFile::permissions(data + "/User/Replays/Arle/2014-01-01/r.rvs")
			  & (QFileDevice::ReadGroup | QFileDevice::ReadOther | QFileDevice::WriteGroup | QFileDevice::WriteOther))
		== 0);
#endif

	// Limits and cancel stop the copy.
	{
		const QString fresh = tmp.filePath("fresh");
		ImportLimits limits;
		limits.maxFiles = 1;
		const ImportResult limited = importUserContent(old, fresh, limits);
		CHECK(limited.limitReached);
		CHECK(limited.copied == 1);

		const QString fresh2 = tmp.filePath("fresh2");
		limits = ImportLimits();
		limits.maxBytes = 2;
		CHECK(importUserContent(old, fresh2, limits).limitReached);

		const QString fresh3 = tmp.filePath("fresh3");
		const ImportResult cancelled = importUserContent(old, fresh3, ImportLimits(), [](qint64) { return false; });
		CHECK(cancelled.cancelled && cancelled.copied == 1);
	}

	// An old folder whose User/ is a symlink is not read.
	{
		const QString linkedOld = tmp.filePath("linked_old");
		QDir().mkpath(linkedOld);
		if (symlink(old + "/User", linkedOld + "/User", true)) {
			const ImportResult none = importUserContent(linkedOld, tmp.filePath("fresh4"));
			CHECK(none.copied == 0);
		}
	}
#ifdef _WIN32
	// The same with junctions: User itself, or one of its folders.
	{
		const QString junctionOld = tmp.filePath("junction_old");
		QDir().mkpath(junctionOld);
		CHECK(junction(old + "/User", junctionOld + "/User"));
		CHECK(importUserContent(junctionOld, tmp.filePath("fresh5")).copied == 0);

		const QString junctionSub = tmp.filePath("junction_sub");
		QDir().mkpath(junctionSub + "/User");
		CHECK(junction(old + "/User/Characters", junctionSub + "/User/Characters"));
		CHECK(importUserContent(junctionSub, tmp.filePath("fresh6")).copied == 0);
	}
#endif
	CHECK(hasNoUserContent(tmp.filePath("empty")));

	// The files the game makes in User/Music before the import is offered are not user content,
	// and an old folder's copies of them are not imported.
	{
		const QString made = tmp.filePath("made");
		write(made + "/User/Music/Normal.m3u", "playlist");
		write(made + "/User/Music/Fever.m3u", "playlist");
		write(made + "/User/Music/cache.db", "cache");
		CHECK(QDir().mkpath(made + "/User/Characters"));
		CHECK(hasNoUserContent(made));
		write(made + "/User/Music/Normal/song.ogg", "ogg");
		CHECK(!hasNoUserContent(made));

		const QString oldMusic = tmp.filePath("old_music");
		write(oldMusic + "/User/Music/Normal.m3u", "/old/path/song.ogg");
		write(oldMusic + "/User/Music/cache.db", "old cache");
		write(oldMusic + "/User/Music/Normal/song.ogg", "ogg");
		write(oldMusic + "/User/Music/Normal/Normal.m3u", "inside a subfolder: copied");
		const QString target = tmp.filePath("music_target");
		const ImportResult m = importUserContent(oldMusic, target);
		CHECK(!m.failed && m.copied == 2 && m.skipped == 2);
		CHECK(!QFileInfo::exists(target + "/User/Music/Normal.m3u"));
		CHECK(!QFileInfo::exists(target + "/User/Music/cache.db"));
		CHECK(read(target + "/User/Music/Normal/song.ogg") == "ogg");
		CHECK(QFileInfo::exists(target + "/User/Music/Normal/Normal.m3u"));
	}
	TEST_MAIN_END();
}
