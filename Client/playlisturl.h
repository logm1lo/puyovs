#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

// Playlist entries are played from local files only. Playlists are shared between players, so an
// entry with a network scheme (http, ftp, smb...), a UNC path (\\host\share, //host/share) or a
// file:// URL with a host is turned into an invalid URL instead of being fetched. Relative entries
// resolve against the playlist's own folder.
QUrl playlistEntryUrl(const QString& dir, const QString& path);

// Reads a playlist file. Returns an empty array for missing files or files over kMaxPlaylistSize.
constexpr qint64 kMaxPlaylistSize = 1024 * 1024;
QByteArray readPlaylistFile(const QString& fileName);
