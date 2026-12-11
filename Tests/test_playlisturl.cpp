// Shared playlists may only point at local files.

#include "../Client/playlisturl.h"
#include "check.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

int main()
{
	// Local entries resolve against the playlist folder.
	const QUrl rel = playlistEntryUrl("/music/", "song.ogg");
	CHECK(rel.isLocalFile() && rel.toLocalFile() == "/music/song.ogg");
	CHECK(playlistEntryUrl("/music/", "/other/song.ogg").toLocalFile() == "/other/song.ogg");
	CHECK(playlistEntryUrl("/music/", "file:///other/song.ogg").toLocalFile() == "/other/song.ogg");
	CHECK(playlistEntryUrl("C:/music/", "C:\\music\\song.ogg").isValid());

	// Network schemes are never fetched.
	CHECK(!playlistEntryUrl("/music/", "http://example.com/a.ogg").isValid());
	CHECK(!playlistEntryUrl("/music/", "https://example.com/a.ogg").isValid());
	CHECK(!playlistEntryUrl("/music/", "ftp://example.com/a.ogg").isValid());
	CHECK(!playlistEntryUrl("/music/", "smb://server/share/a.ogg").isValid());
	CHECK(playlistEntryUrl("/music/", "file://localhost/other/a.ogg").toLocalFile() == "/other/a.ogg");

	// Network shares: on Windows these send the user's NTLM hash to the host.
	CHECK(!playlistEntryUrl("/music/", "file://server/share/a.ogg").isValid());
	CHECK(!playlistEntryUrl("/music/", "FILE://server/share/a.ogg").isValid());
	CHECK(!playlistEntryUrl("/music/", "file:////server/share/a.ogg").isValid());
	CHECK(!playlistEntryUrl("/music/", "\\\\server\\share\\a.ogg").isValid());
	CHECK(!playlistEntryUrl("/music/", "//server/share/a.ogg").isValid());
	CHECK(!playlistEntryUrl("/music/", "/\\server\\share\\a.ogg").isValid());
	CHECK(!playlistEntryUrl("/music/", "\\\\?\\UNC\\server\\share\\a.ogg").isValid());
	CHECK(!playlistEntryUrl("C:/music/", "\\\\server\\share\\a.ogg").isValid());
	CHECK(!playlistEntryUrl("https://example.com/", "a.ogg").isValid());

	// Playlist files: size cap, missing files.
	QTemporaryDir tmp;
	CHECK(tmp.isValid());
	const QString small = tmp.filePath("small.m3u");
	{
		QFile f(small);
		CHECK(f.open(QIODevice::WriteOnly));
		f.write("a.ogg\nb.ogg\n");
	}
	CHECK(readPlaylistFile(small) == "a.ogg\nb.ogg\n");
	const QString big = tmp.filePath("big.m3u");
	{
		QFile f(big);
		CHECK(f.open(QIODevice::WriteOnly));
		f.write(QByteArray(kMaxPlaylistSize + 1, 'a'));
	}
	CHECK(readPlaylistFile(big).isEmpty());
	CHECK(readPlaylistFile(tmp.filePath("missing.m3u")).isEmpty());
	TEST_MAIN_END();
}
