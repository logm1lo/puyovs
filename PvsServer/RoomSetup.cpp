#include "RoomSetup.h"

#include "Invite.h"
#include "NetPolicy.h"

#include <QCryptographicHash>

namespace pvs::room {

namespace {

bool isLinkLocalV6(const QHostAddress& address)
{
	return address.protocol() == QAbstractSocket::IPv6Protocol && address.isLinkLocal();
}

bool isWildcard(const QHostAddress& address)
{
	return address == QHostAddress(QHostAddress::Any) || address == QHostAddress(QHostAddress::AnyIPv6)
		|| address == QHostAddress(QHostAddress::AnyIPv4);
}

}

QList<QHostAddress> defaultRoomAddresses()
{
	QList<QHostAddress> out;
	for (const QHostAddress& address : defaultBindAddresses()) {
		if (!isLinkLocalV6(address))
			out.push_back(address);
	}
	return out;
}

std::string roomPasswordHash(const QByteArray& password)
{
	return QCryptographicHash::hash(password, QCryptographicHash::Md5).toHex().toStdString();
}

QList<RoomInvite> roomInvites(const QList<QHostAddress>& addresses, quint16 port, const QByteArray& pin)
{
	QList<RoomInvite> out;
	for (const QHostAddress& address : addresses) {
		if (isWildcard(address) || isLinkLocalV6(address))
			continue;
		Invite invite;
		invite.host = address.toString();
		invite.port = port;
		invite.pin = pin;
		RoomInvite r;
		r.address = address;
		r.text = formatInvite(invite);
		r.thisMachineOnly = address.isLoopback();
		out.push_back(r);
	}
	return out;
}

}
