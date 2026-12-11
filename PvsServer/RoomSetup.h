#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QString>

#include <string>

// What puyovs-server and the game's Host room button both need to set up a room, so the two
// build the same room and print the same invites.

namespace pvs::room {

// The allowed local addresses (defaultBindAddresses) without IPv6 link-local ones: an invite
// carries no zone id, so no guest could use them.
QList<QHostAddress> defaultRoomAddresses();

// What the game sends at login for this password: the lower-case hex MD5 of the bytes typed.
std::string roomPasswordHash(const QByteArray& password);

struct RoomInvite {
	QHostAddress address;
	QString text;
	bool thisMachineOnly = false; // a loopback address
};

// One invite per address. Wildcard and IPv6 link-local addresses have none and are skipped.
QList<RoomInvite> roomInvites(const QList<QHostAddress>& addresses, quint16 port, const QByteArray& pin);

}
