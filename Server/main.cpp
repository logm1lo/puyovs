// puyovs-server: hosts a private room over TLS and prints the invites guests join with.
//
// stdout carries only the room's details and invites; everything else goes to stderr. The room
// password and its hash are never printed or logged.

#include "ServerOptions.h"

#include "../PvsServer/HostIdentity.h"
#include "../PvsServer/Invite.h"
#include "../PvsServer/NetPolicy.h"
#include "../PvsServer/TlsBackend.h"
#include "../PvsServer/TlsRoomHost.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QStandardPaths>

#include <cstdio>

namespace {

void out(const QString& line)
{
	std::fputs(qUtf8Printable(line + QLatin1Char('\n')), stdout);
	std::fflush(stdout);
}

void err(const QString& line)
{
	std::fputs(qUtf8Printable(QStringLiteral("puyovs-server: ") + line + QLatin1Char('\n')), stderr);
	std::fflush(stderr);
}

QString invite(const QString& host, quint16 port, const QByteArray& pin)
{
	pvs::room::Invite i;
	i.host = host;
	i.port = port;
	i.pin = pin;
	return pvs::room::formatInvite(i);
}

}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	// The same data folder as the game, so its Host room button and this program give the same
	// invite.
	QCoreApplication::setApplicationName(QStringLiteral("PuyoVS"));
	QCoreApplication::setApplicationVersion(QStringLiteral("room protocol 32"));

	QString error;
	const auto options = pvs::server::parseServerOptions(QCoreApplication::arguments(), &error);
	if (!options) {
		err(error);
		err(QStringLiteral("see puyovs-server --help"));
		return 1;
	}
	if (options->help) {
		out(options->helpText.trimmed());
		return 0;
	}
	if (options->version) {
		out(QStringLiteral("puyovs-server (%1)").arg(QCoreApplication::applicationVersion()));
		return 0;
	}

	pvs::room::TlsHostConfig config;
	config.port = options->port;
	config.allowPublic = options->allowPublic;
	config.verbose = options->verbose;
	config.room.maxPeers = static_cast<std::size_t>(options->maxPlayers);
	if (!options->noPassword) {
		const auto password = pvs::server::readPasswordFile(options->passwordFile, &error);
		if (!password) {
			err(error);
			return 1;
		}
		// What the game sends at login: the lower-case hex MD5 of the password as typed.
		config.room.passwordMd5Hex = QCryptographicHash::hash(*password, QCryptographicHash::Md5).toHex().toStdString();
	}

	// The bind policy is checked again by TlsRoomHost; checking it here first means a refused
	// address never creates a room identity.
	if (!options->allowPublic) {
		for (const QHostAddress& address : std::as_const(options->listen)) {
			if (!pvs::room::isAllowedBindAddress(address)) {
				err(QStringLiteral("%1 is not a private, VPN or loopback address; a room only listens there with --allow-public").arg(address.toString()));
				return 2;
			}
		}
	}

	if (!pvs::room::useOpenSslBackend()) {
		err(QStringLiteral("Qt's OpenSSL TLS backend is not available"));
		return 2;
	}

	const QString dataDir = options->dataDir.isEmpty()
		? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/Server")
		: options->dataDir;
	const auto identity = pvs::room::HostIdentityStore::loadOrCreate(dataDir);
	if (!identity.identity) {
		err(QStringLiteral("room identity in %1: %2").arg(dataDir, identity.error));
		return 2;
	}
	if (identity.created)
		err(QStringLiteral("made a new room key and certificate in %1").arg(dataDir));
	config.identity = *identity.identity;

	if (options->listen.isEmpty()) {
		// Every allowed local address, except IPv6 link-local ones: an invite carries no zone id,
		// so no guest could use them, and they would only be open for nothing.
		for (const QHostAddress& address : pvs::room::defaultBindAddresses()) {
			if (!(address.isLinkLocal() && address.protocol() == QAbstractSocket::IPv6Protocol))
				config.addresses.push_back(address);
		}
	} else {
		config.addresses = options->listen;
	}
	if (config.addresses.isEmpty()) {
		err(QStringLiteral("this machine has no loopback, private or VPN address to listen on; name one with --listen"));
		return 2;
	}
	if (options->allowPublic)
		err(QStringLiteral("warning: --allow-public is set; anyone who can reach the port can try the password"));
	if (options->noPassword)
		err(QStringLiteral("warning: --no-password is set; anyone with the invite can join"));

	pvs::room::TlsRoomHost host(config);
	QObject::connect(&host, &pvs::room::TlsRoomHost::logMessage, &host, [](const QString& message) { err(message); });
	if (!host.start(&error)) {
		err(error);
		return 2;
	}

	out(QStringLiteral("Room: %1").arg(QString::fromStdString(config.room.roomName)));
	out(QStringLiteral("Certificate SHA-256: %1").arg(config.identity.fingerprintHex()));
	if (!options->inviteHost.isEmpty()) {
		out(QStringLiteral("Invite: %1").arg(invite(options->inviteHost, host.port(), config.identity.fingerprint)));
	} else {
		for (const QHostAddress& address : std::as_const(config.addresses)) {
			if (address == QHostAddress(QHostAddress::Any) || address == QHostAddress(QHostAddress::AnyIPv6) || address == QHostAddress(QHostAddress::AnyIPv4)) {
				err(QStringLiteral("listening on every address; print an invite with --invite-host"));
				continue;
			}
			if (address.isLinkLocal() && address.protocol() == QAbstractSocket::IPv6Protocol) {
				// An invite carries no zone id, so a guest could not reach this address with it.
				err(QStringLiteral("listening on %1, which has no invite (link-local)").arg(address.toString()));
				continue;
			}
			const QString text = invite(address.toString(), host.port(), config.identity.fingerprint);
			if (address.isLoopback())
				out(QStringLiteral("Invite (this machine only): %1").arg(text));
			else
				out(QStringLiteral("Invite: %1").arg(text));
		}
	}
	err(QStringLiteral("listening on port %1; stop with Ctrl+C").arg(host.port()));
	return app.exec();
}
