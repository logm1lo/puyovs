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

	// Character packs: a folder of character folders, as an unzipped pack gives.
	{
		const QString pack = tmp.filePath("pack");
		write(pack + "/[PP20] A/field.png", "field");
		write(pack + "/[PP20] A/Voice/win.wav", "wav");
		write(pack + "/[PP20] A/notes.exe", "exe");
		write(pack + "/[PP20] A/run.sh", "sh");
		write(pack + "/[PP20] A/README", "text");
		write(pack + "/B/Field.PNG", "upper case marker");
		write(pack + "/not a character/readme.txt", "nothing the game reads");
		write(pack + "/loose.png", "a file next to the folders");
		const QString packOutside = tmp.filePath("pack_outside");
		write(packOutside + "/icon.png", "secret");
		const bool linked = symlink(packOutside, pack + "/linked", true);
#ifdef _WIN32
		CHECK(junction(packOutside, pack + "/junctioned"));
#endif
		CHECK(isCharacterFolder(pack + "/[PP20] A"));
		CHECK(isCharacterFolder(pack + "/B"));
		CHECK(!isCharacterFolder(pack + "/not a character"));
		CHECK(!isCharacterFolder(pack));
		const QStringList found = characterPackFolders(pack);
		CHECK(found.size() == 2);

		const QString packData = tmp.filePath("pack_data");
		write(packData + "/User/Characters/B/Field.PNG", "already there");
		const ImportResult packResult = importCharacterPack(pack, packData);
		CHECK(!packResult.failed && !packResult.limitReached);
		CHECK(packResult.copied == 2);
		CHECK(read(packData + "/User/Characters/[PP20] A/field.png") == "field");
		CHECK(read(packData + "/User/Characters/[PP20] A/Voice/win.wav") == "wav");
		CHECK(!QFileInfo::exists(packData + "/User/Characters/[PP20] A/notes.exe"));
		CHECK(!QFileInfo::exists(packData + "/User/Characters/[PP20] A/run.sh"));
		CHECK(!QFileInfo::exists(packData + "/User/Characters/[PP20] A/README"));
		CHECK(read(packData + "/User/Characters/B/Field.PNG") == "already there");
		CHECK(!QFileInfo::exists(packData + "/User/Characters/not a character"));
		CHECK(!QFileInfo::exists(packData + "/User/Characters/loose.png"));
		CHECK(!QFileInfo::exists(packData + "/User/Characters/linked"));
		CHECK(!QFileInfo::exists(packData + "/User/Characters/junctioned"));
		(void)linked;
		CHECK(importCharacterPack(pack, packData).copied == 0);

		// One character folder chosen directly is copied under its own name.
		const QString single = tmp.filePath("single_data");
		CHECK(characterPackFolders(pack + "/[PP20] A").size() == 1);
		CHECK(importCharacterPack(pack + "/[PP20] A", single).copied == 2);
		CHECK(read(single + "/User/Characters/[PP20] A/field.png") == "field");

		// A folder with no character folders is not a pack.
		CHECK(characterPackFolders(pack + "/not a character").isEmpty());
		CHECK(characterPackFolders(tmp.filePath("does_not_exist")).isEmpty());

		// The file limit stops the copy.
		ImportLimits one;
		one.maxFiles = 1;
		const ImportResult limited = importCharacterPack(pack, tmp.filePath("limited_data"), one);
		CHECK(limited.limitReached && limited.copied == 1);
	}

	// The pack folder name rule, on every system (Windows can't create most of these names, so the
	// copy below only tries them elsewhere).
	CHECK(isPackFolderName("[PP20] Amitie"));
	CHECK(isPackFolderName("Arle"));
	CHECK(isPackFolderName("CONSOLE"));
	CHECK(isPackFolderName("v1.2"));
	CHECK(!isPackFolderName("Arle."));
	CHECK(!isPackFolderName("Arle "));
	CHECK(!isPackFolderName("CON"));
	CHECK(!isPackFolderName("con.x"));
	CHECK(!isPackFolderName("Lpt9"));
	CHECK(!isPackFolderName("NUL.txt"));
	CHECK(!isPackFolderName("a:b"));
	CHECK(!isPackFolderName(".."));
	CHECK(!isPackFolderName("a/b"));
	CHECK(!isPackFolderName("a\\b"));
	CHECK(!isPackFolderName(""));

	// Pack names Windows would change or refuse, a stray marker at the pack root, folders that
	// would end up empty, and bounded work on packs full of skipped entries.
	{
		const QString pack = tmp.filePath("pack2");
		write(pack + "/icon.png", "stray marker at the root");
		write(pack + "/[PP20] A/field.png", "field");
		write(pack + "/[PP20] A/tools/x.exe", "exe");
		write(pack + "/CON.x/field.png", "device name");
#ifndef _WIN32
		// Windows itself strips a trailing dot or space ("Arle." becomes "Arle") and refuses a
		// colon, so these names only exist on other systems. isPackFolderName is tested for them
		// on every system above.
		write(pack + "/Arle./field.png", "trailing dot");
		write(pack + "/Arle /field.png", "trailing space");
		write(pack + "/a:b/field.png", "colon");
#endif
		const QStringList found = characterPackFolders(pack);
		CHECK(found.size() == 1 && found.value(0).endsWith(QLatin1String("/[PP20] A")));
		const QString pack2Data = tmp.filePath("pack2_data");
		const ImportResult pack2Result = importCharacterPack(pack, pack2Data);
		CHECK(pack2Result.copied == 1);
		CHECK(!QFileInfo::exists(pack2Data + "/User/Characters/[PP20] A/tools"));
		CHECK(!QFileInfo::exists(pack2Data + "/User/Characters/icon.png"));
		CHECK(!QFileInfo::exists(pack2Data + "/User/Characters/pack2"));
		CHECK(!QFileInfo::exists(pack2Data + "/User/Characters/CON.x"));
#ifndef _WIN32
		CHECK(!QFileInfo::exists(pack2Data + "/User/Characters/Arle."));
		CHECK(!QFileInfo::exists(pack2Data + "/User/Characters/Arle "));
		CHECK(!QFileInfo::exists(pack2Data + "/User/Characters/a:b"));
#endif

		const QString noisy = tmp.filePath("noisy");
		write(noisy + "/C/icon.png", "icon");
		for (int i = 0; i < 50; ++i)
			write(noisy + QStringLiteral("/C/junk%1.txt").arg(i), "x");
		ImportLimits few;
		few.maxEntries = 10;
		CHECK(importCharacterPack(noisy, tmp.filePath("noisy_data"), few).limitReached);
		// Only skipped files (a Voice folder makes it a character): Cancel must still work.
		const QString skipOnly = tmp.filePath("skip_only");
		CHECK(QDir().mkpath(skipOnly + "/D/Voice"));
		for (int i = 0; i < 300; ++i)
			write(skipOnly + QStringLiteral("/D/junk%1.txt").arg(i), "x");
		const ImportResult cancelled = importCharacterPack(skipOnly, tmp.filePath("skip_only_data"), {}, [](qint64) { return false; });
		CHECK(cancelled.cancelled && cancelled.copied == 0);
	}

	// Old install: a folder named like a generated music file is not entered.
	{
		const QString oldMusic = tmp.filePath("old_music_dir");
		write(oldMusic + "/User/Music/cache.db/inside.ogg", "ogg");
		const QString target = tmp.filePath("music_dir_target");
		importUserContent(oldMusic, target);
		CHECK(!QFileInfo::exists(target + "/User/Music/cache.db/inside.ogg"));
	}
	TEST_MAIN_END();
}
