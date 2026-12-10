#include "ServerOptions.h"

#include "../PvsServer/Invite.h"

#include <QCommandLineParser>
#include <QFile>
#include <QFileInfo>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace pvs::server {

namespace {

bool fail(QString* error, const QString& message)
{
	if (error)
		*error = message;
	return false;
}

// Digits only, no sign and no leading zero, within [low, high].
std::optional<int> parseNumber(const QString& text, int low, int high)
{
	if (text.isEmpty() || text.size() > 5 || (text.size() > 1 && text.front() == QLatin1Char('0')))
		return std::nullopt;
	int value = 0;
	for (QChar c : text) {
		if (c.unicode() < '0' || c.unicode() > '9')
			return std::nullopt;
		value = value * 10 + (c.unicode() - '0');
	}
	if (value < low || value > high)
		return std::nullopt;
	return value;
}

bool validInviteHost(const QString& host, quint16 port)
{
	pvs::room::Invite probe;
	probe.host = host;
	probe.port = port;
	probe.pin = QByteArray(32, '\0');
	return pvs::room::parseInvite(pvs::room::formatInvite(probe)).has_value();
}

}

std::optional<ServerOptions> parseServerOptions(const QStringList& args, QString* error)
{
	QCommandLineParser parser;
	parser.setApplicationDescription(QStringLiteral(
		"Hosts a private PuyoVS room over TLS. Guests join with the invite it prints.\n"
		"By default it listens only on loopback, private LAN and VPN addresses."));
	const QCommandLineOption help({ QStringLiteral("h"), QStringLiteral("help") }, QStringLiteral("Show this help."));
	const QCommandLineOption version(QStringLiteral("version"), QStringLiteral("Show the version."));
	const QCommandLineOption listen(QStringLiteral("listen"),
		QStringLiteral("Listen on this address (repeat for more). Default: every loopback, private and VPN address of this machine."),
		QStringLiteral("address"));
	const QCommandLineOption port(QStringLiteral("port"), QStringLiteral("TCP port (default %1).").arg(pvs::room::kDefaultRoomPort), QStringLiteral("port"));
	const QCommandLineOption passwordFile(QStringLiteral("password-file"),
		QStringLiteral("Read the room password from this file (one line; mode 600 on Unix)."), QStringLiteral("file"));
	const QCommandLineOption noPassword(QStringLiteral("no-password"), QStringLiteral("Let anyone with the invite in, with any password."));
	const QCommandLineOption maxPlayers(QStringLiteral("max-players"),
		QStringLiteral("Most players at once, %1 to %2 (default 16).").arg(kMinPlayers).arg(kMaxPlayers), QStringLiteral("n"));
	const QCommandLineOption allowPublic(QStringLiteral("allow-public"),
		QStringLiteral("Also listen on public or wildcard addresses. Anyone who can reach the port can then try the password."));
	const QCommandLineOption verbose(QStringLiteral("verbose"), QStringLiteral("Log connections with their addresses."));
	const QCommandLineOption dataDir(QStringLiteral("data-dir"),
		QStringLiteral("Folder for the room's key and certificate (default: the game's data folder, Server/)."), QStringLiteral("dir"));
	const QCommandLineOption inviteHost(QStringLiteral("invite-host"),
		QStringLiteral("Print one invite naming this host (for example a VPN name) instead of one per address."), QStringLiteral("host"));
	for (const QCommandLineOption* o : { &help, &version, &listen, &port, &passwordFile, &noPassword, &maxPlayers, &allowPublic, &verbose, &dataDir, &inviteHost })
		parser.addOption(*o);

	ServerOptions out;
	out.port = pvs::room::kDefaultRoomPort;
	if (!parser.parse(args)) {
		fail(error, parser.errorText());
		return std::nullopt;
	}
	if (!parser.positionalArguments().isEmpty()) {
		fail(error, QStringLiteral("unexpected argument: %1").arg(parser.positionalArguments().front()));
		return std::nullopt;
	}
	out.helpText = parser.helpText();
	out.help = parser.isSet(help);
	out.version = parser.isSet(version);
	if (out.help || out.version)
		return out;

	for (const QString& text : parser.values(listen)) {
		QHostAddress address;
		// IPv4 only as a plain dotted quad: QHostAddress also takes "1.2.3" and other inet_aton
		// forms, which name an address the user did not mean.
		const bool ipv4 = !text.contains(QLatin1Char(':'));
		if (!address.setAddress(text) || (ipv4 && address.toString() != text)) {
			fail(error, QStringLiteral("not an IP address: %1").arg(text));
			return std::nullopt;
		}
		out.listen.push_back(address);
	}
	if (parser.isSet(port)) {
		const QStringList values = parser.values(port);
		const auto value = values.size() == 1 ? parseNumber(values.front(), 1, 65535) : std::nullopt;
		if (!value) {
			fail(error, QStringLiteral("--port takes one number from 1 to 65535"));
			return std::nullopt;
		}
		out.port = static_cast<quint16>(*value);
	}
	if (parser.isSet(maxPlayers)) {
		const QStringList values = parser.values(maxPlayers);
		const auto value = values.size() == 1 ? parseNumber(values.front(), kMinPlayers, kMaxPlayers) : std::nullopt;
		if (!value) {
			fail(error, QStringLiteral("--max-players takes one number from %1 to %2").arg(kMinPlayers).arg(kMaxPlayers));
			return std::nullopt;
		}
		out.maxPlayers = *value;
	}

	out.noPassword = parser.isSet(noPassword);
	if (parser.isSet(passwordFile)) {
		const QStringList values = parser.values(passwordFile);
		if (values.size() != 1 || values.front().isEmpty()) {
			fail(error, QStringLiteral("--password-file takes one file"));
			return std::nullopt;
		}
		out.passwordFile = values.front();
	}
	if (out.noPassword == !out.passwordFile.isEmpty()) {
		fail(error, QStringLiteral("give either --password-file FILE or --no-password"));
		return std::nullopt;
	}

	out.allowPublic = parser.isSet(allowPublic);
	out.verbose = parser.isSet(verbose);
	if (parser.isSet(dataDir)) {
		const QStringList values = parser.values(dataDir);
		if (values.size() != 1 || values.front().isEmpty()) {
			fail(error, QStringLiteral("--data-dir takes one folder"));
			return std::nullopt;
		}
		out.dataDir = values.front();
	}
	if (parser.isSet(inviteHost)) {
		const QStringList values = parser.values(inviteHost);
		if (values.size() != 1 || !validInviteHost(values.front(), out.port)) {
			fail(error, QStringLiteral("--invite-host takes one host name, IPv4 address or IPv6 address (without a zone)"));
			return std::nullopt;
		}
		out.inviteHost = values.front();
	}
	return out;
}

std::optional<QByteArray> readPasswordFile(const QString& path, QString* error)
{
	QByteArray data;
#ifndef _WIN32
	// Opened without following a link, then checked on the open file, so what is checked is
	// what is read.
	const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
	if (fd < 0) {
		fail(error, QStringLiteral("cannot open %1 (a link is not followed)").arg(path));
		return std::nullopt;
	}
	struct stat st {};
	QString problem;
	if (::fstat(fd, &st) != 0)
		problem = QStringLiteral("cannot read the attributes of %1").arg(path);
	else if (!S_ISREG(st.st_mode))
		problem = QStringLiteral("%1 is not a plain file").arg(path);
	else if (st.st_uid != ::getuid())
		problem = QStringLiteral("%1 belongs to another user").arg(path);
	else if ((st.st_mode & 077) != 0)
		problem = QStringLiteral("%1 can be read or changed by other users (mode %2); set it to 600").arg(path, QString::number(st.st_mode & 0777, 8));
	if (problem.isEmpty()) {
		char buffer[kMaxPasswordFileBytes + 1];
		qint64 total = 0;
		while (total < static_cast<qint64>(sizeof buffer)) {
			const ssize_t n = ::read(fd, buffer + total, sizeof buffer - static_cast<std::size_t>(total));
			if (n < 0 && errno == EINTR)
				continue;
			if (n < 0) {
				problem = QStringLiteral("cannot read %1").arg(path);
				break;
			}
			if (n == 0)
				break;
			total += n;
		}
		data = QByteArray(buffer, static_cast<qsizetype>(total));
	}
	::close(fd);
	if (!problem.isEmpty()) {
		fail(error, problem);
		return std::nullopt;
	}
#else
	const QFileInfo info(path);
	if (info.isSymLink() || info.isJunction() || !info.isFile()) {
		fail(error, QStringLiteral("%1 is not a plain file").arg(path));
		return std::nullopt;
	}
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		fail(error, QStringLiteral("cannot open %1").arg(path));
		return std::nullopt;
	}
	data = file.read(kMaxPasswordFileBytes + 1);
#endif
	if (data.size() > kMaxPasswordFileBytes) {
		fail(error, QStringLiteral("%1 is larger than %2 bytes").arg(path).arg(kMaxPasswordFileBytes));
		return std::nullopt;
	}
	if (data.endsWith("\r\n"))
		data.chop(2);
	else if (data.endsWith('\n'))
		data.chop(1);
	for (char c : std::as_const(data)) {
		const auto u = static_cast<unsigned char>(c);
		if (u < 0x20 || u == 0x7F) {
			fail(error, QStringLiteral("the password in %1 must be one line of printable characters").arg(path));
			return std::nullopt;
		}
	}
	const QString text = QString::fromUtf8(data);
	if (text.toUtf8() != data) {
		fail(error, QStringLiteral("the password in %1 is not valid UTF-8").arg(path));
		return std::nullopt;
	}
	if (text.size() < kMinPasswordLength) {
		fail(error, QStringLiteral("the password in %1 is shorter than %2 characters").arg(path).arg(kMinPasswordLength));
		return std::nullopt;
	}
	return data;
}

}
