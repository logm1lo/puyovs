// Importing user content from an older Puyo VS folder (Client/importdata.h). The old folder can
// hold packs from anyone: only regular files under the known User/ folders are copied, symlinks
// are never followed, nothing is overwritten, and the limits hold.

#include "../Client/importdata.h"
#include "check.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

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

}

int main()
{
	QTemporaryDir tmp;
	CHECK(tmp.isValid());
	const QString old = tmp.filePath("puyovs");
	const QString data = tmp.filePath("PuyoVS");
	const QString outside = tmp.filePath("outside");

	write(old + "/User/Characters/[PP20] Amitie/field.png", "png");
	write(old + "/User/Music/Normal/track.ogg", "ogg");
	write(old + "/User/Replays/Arle/2014-01-01/r.rvs", "rvs");
	write(old + "/User/Logs/chat.txt", "not imported");
	write(old + "/Settings.json", "{}");
	write(outside + "/secret.txt", "secret");
	write(data + "/User/Music/Normal/track.ogg", "mine");
	CHECK(QFile::link(outside + "/secret.txt", old + "/User/Characters/link.png"));
	CHECK(QDir().mkpath(old + "/User/Backgrounds"));
	CHECK(QFile::link(outside, old + "/User/Backgrounds/linked"));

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
	CHECK(!QFileInfo::exists(data + "/User/Logs/chat.txt"));
	CHECK(!QFileInfo::exists(data + "/Settings.json"));
	CHECK(r.copied == 2);
	CHECK(r.skipped >= 3);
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
		CHECK(QFile::link(old + "/User", linkedOld + "/User"));
		const ImportResult none = importUserContent(linkedOld, tmp.filePath("fresh4"));
		CHECK(none.copied == 0);
	}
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
