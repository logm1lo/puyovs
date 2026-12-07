#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

// Playlist entries are played from local files only. Playlists are shared between players, so an
// entry with a network scheme (http, ftp, smb...) is turned into an invalid URL instead of being
// fetched.
QUrl playlistEntryUrl(const QString& dir, const QString& path);

// Reads a playlist file. Returns an empty array for missing files or files over kMaxPlaylistSize.
constexpr qint64 kMaxPlaylistSize = 1024 * 1024;
QByteArray readPlaylistFile(const QString& fileName);
