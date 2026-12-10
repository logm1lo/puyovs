#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

// The command line of puyovs-server, and the file that holds the room password.

namespace pvs::server {

struct ServerOptions {
	QList<QHostAddress> listen; // empty: every allowed local address
	quint16 port = 0; // set to the default room port by the parser
	QString passwordFile;
	bool noPassword = false;
	int maxPlayers = 16;
	bool allowPublic = false;
	bool verbose = false;
	QString dataDir; // empty: the game's data folder
	QString inviteHost; // empty: one invite per address
	bool help = false;
	bool version = false;
	QString helpText;
};

constexpr int kMinPlayers = 2;
constexpr int kMaxPlayers = 64;
constexpr qint64 kMaxPasswordFileBytes = 1024;
constexpr int kMinPasswordLength = 3; // what the game asks for

// args includes the program name first, as QCoreApplication::arguments() gives it.
std::optional<ServerOptions> parseServerOptions(const QStringList& args, QString* error);

// The password, exactly as a player types it: one line, the line ending removed and nothing
// else. The file must be a plain file (not a link); on Unix it must be the user's own and closed
// to group and others.
std::optional<QByteArray> readPasswordFile(const QString& path, QString* error);

}
