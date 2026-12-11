#pragma once

#include <QByteArray>
#include <QString>
#include <QtGlobal>

#include <optional>

// A room invite: pvs://<host>[:<port>][/]#<SHA-256 of the room's certificate, 64 hex digits>.
// The host prints it, a guest pastes it into the server box. The pin is what makes the
// connection trustworthy: a room presenting any other certificate is never joined.

namespace pvs::room {

constexpr quint16 kDefaultRoomPort = 24240;
constexpr int kMaxInviteLength = 512;

struct Invite {
	QString host; // a DNS name, an IPv4 address, or an IPv6 address (without brackets)
	quint16 port = kDefaultRoomPort;
	QByteArray pin; // 32 bytes
};

// Strict: lower-case "pvs://", no user name, query or path, a port of 1 to 65535 written
// without leading zeros, and exactly 64 hex digits after '#'. Anything else is refused.
std::optional<Invite> parseInvite(const QString& text);

// The canonical form (lower-case pin; the port only when it is not the default).
QString formatInvite(const Invite& invite);

bool looksLikeInvite(const QString& text);

}
