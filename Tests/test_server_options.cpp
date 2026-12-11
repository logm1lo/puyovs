// puyovs-server's command line and its room password file.

#include "../Server/ServerOptions.h"
#include "check.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>

#ifndef _WIN32
#include <sys/stat.h>
#endif

using pvs::server::parseServerOptions;
using pvs::server::readPasswordFile;
using pvs::server::ServerOptions;

namespace {

std::optional<ServerOptions> parse(QStringList args)
{
	args.prepend(QStringLiteral("puyovs-server"));
	QString error;
	auto o = parseServerOptions(args, &error);
	if (!o && error.isEmpty()) {
		std::fprintf(stderr, "refused without a message: %s\n", qPrintable(args.join(QLatin1Char(' '))));
		g_failures++;
	}
	return o;
}

void refused(const QStringList& args)
{
	if (parse(args)) {
		std::fprintf(stderr, "accepted: %s\n", qPrintable(args.join(QLatin1Char(' '))));
		g_failures++;
	}
}

QString write(const QTemporaryDir& dir, const char* name, const QByteArray& content, int mode = 0600)
{
	const QString path = dir.filePath(QString::fromLatin1(name));
	QFile f(path);
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		std::fprintf(stderr, "cannot write %s\n", qPrintable(path));
		g_failures++;
	}
	f.write(content);
	f.close();
#ifndef _WIN32
	::chmod(QFile::encodeName(path).constData(), static_cast<mode_t>(mode));
#else
	(void)mode;
#endif
	return path;
}

std::optional<QByteArray> read(const QString& path)
{
	QString error;
	auto r = readPasswordFile(path, &error);
	if (!r && error.isEmpty()) {
		std::fprintf(stderr, "refused without a message: %s\n", qPrintable(path));
		g_failures++;
	}
	return r;
}

}

int main()
{
	const QString pass = QStringLiteral("--password-file");
	{
		const auto o = parse({ pass, QStringLiteral("p.txt") });
		CHECK(o.has_value());
		if (o) {
			CHECK(o->listen.isEmpty());
			CHECK(o->port == 24240);
			CHECK(o->passwordFile == QStringLiteral("p.txt"));
			CHECK(!o->noPassword && !o->allowPublic && !o->verbose && !o->help);
			CHECK(o->maxPlayers == 16);
			CHECK(o->dataDir.isEmpty() && o->inviteHost.isEmpty());
		}
	}
	{
		const auto o = parse({ QStringLiteral("--no-password"), QStringLiteral("--listen"), QStringLiteral("127.0.0.1"), QStringLiteral("--listen"),
			QStringLiteral("fd7a:115c:a1e0::1"), QStringLiteral("--port"), QStringLiteral("5000"), QStringLiteral("--max-players"), QStringLiteral("64"),
			QStringLiteral("--allow-public"), QStringLiteral("--verbose"), QStringLiteral("--data-dir"), QStringLiteral("/tmp/x"), QStringLiteral("--invite-host"),
			QStringLiteral("my-pc.tail1234.ts.net") });
		CHECK(o.has_value());
		if (o) {
			CHECK(o->listen.size() == 2);
			CHECK(o->listen.size() == 2 && o->listen[1] == QHostAddress(QStringLiteral("fd7a:115c:a1e0::1")));
			CHECK(o->port == 5000);
			CHECK(o->maxPlayers == 64);
			CHECK(o->noPassword && o->allowPublic && o->verbose);
			CHECK(o->dataDir == QStringLiteral("/tmp/x"));
			CHECK(o->inviteHost == QStringLiteral("my-pc.tail1234.ts.net"));
		}
	}
	{
		const auto o = parse({ QStringLiteral("--help") });
		CHECK(o && o->help && o->helpText.contains(QStringLiteral("--allow-public")));
		CHECK(parse({ QStringLiteral("--version") }) && parse({ QStringLiteral("--version") })->version);
		CHECK(parse({ pass, QStringLiteral("p"), QStringLiteral("--port=1") }).has_value());
		CHECK(parse({ pass, QStringLiteral("p"), QStringLiteral("--invite-host"), QStringLiteral("100.64.0.1") }).has_value());
		CHECK(parse({ pass, QStringLiteral("p"), QStringLiteral("--invite-host"), QStringLiteral("fd00::1") }).has_value());
	}

	// The password: exactly one way, never on the command line.
	refused({});
	refused({ QStringLiteral("--no-password"), pass, QStringLiteral("p") });
	refused({ pass, QString() });
	refused({ pass, QStringLiteral("a"), pass, QStringLiteral("b") });
	refused({ QStringLiteral("--password"), QStringLiteral("secret") });
	refused({ pass });

	// Everything else.
	refused({ pass, QStringLiteral("p"), QStringLiteral("extra") });
	refused({ pass, QStringLiteral("p"), QStringLiteral("--listen"), QStringLiteral("example.org") });
	refused({ pass, QStringLiteral("p"), QStringLiteral("--listen"), QStringLiteral("1.2.3") });
	refused({ pass, QStringLiteral("p"), QStringLiteral("--listen"), QStringLiteral("010.0.0.1") });
	refused({ pass, QStringLiteral("p"), QStringLiteral("--listen"), QStringLiteral("2130706433") });
	for (const char* port : { "0", "65536", "+1", "-1", "08", "1e3", "", "99999999" })
		refused({ pass, QStringLiteral("p"), QStringLiteral("--port"), QString::fromLatin1(port) });
	refused({ pass, QStringLiteral("p"), QStringLiteral("--port"), QStringLiteral("1"), QStringLiteral("--port"), QStringLiteral("2") });
	for (const char* n : { "1", "65", "0", "x", "016" })
		refused({ pass, QStringLiteral("p"), QStringLiteral("--max-players"), QString::fromLatin1(n) });
	for (const char* host : { "", "a b", "user@host", "host:80", "[::1]", "fe80::1%eth0", "0x7f.0.0.1", "host/path" })
		refused({ pass, QStringLiteral("p"), QStringLiteral("--invite-host"), QString::fromLatin1(host) });
	refused({ pass, QStringLiteral("p"), QStringLiteral("--data-dir"), QString() });

	// The password file.
	QTemporaryDir dir;
	CHECK(read(write(dir, "plain", "room pass\n")) == QByteArray("room pass"));
	CHECK(read(write(dir, "crlf", "room pass\r\n")) == QByteArray("room pass"));
	CHECK(read(write(dir, "bare", "room pass")) == QByteArray("room pass"));
	CHECK(read(write(dir, "spaces", " pass ")) == QByteArray(" pass "));
	CHECK(read(write(dir, "utf8", "\xc3\xb1\xc3\xb1\xc3\xb1")) == QByteArray("\xc3\xb1\xc3\xb1\xc3\xb1"));
	CHECK(read(write(dir, "max", QByteArray(pvs::server::kMaxPasswordFileBytes, 'a'))).has_value());
	CHECK(!read(write(dir, "big", QByteArray(pvs::server::kMaxPasswordFileBytes + 1, 'a'))));
	CHECK(!read(write(dir, "two", "one\ntwo\n")));
	CHECK(!read(write(dir, "short", "ab\n")));
	CHECK(!read(write(dir, "empty", "")));
	CHECK(!read(write(dir, "nul-byte", QByteArray("pa\0ss", 5))));
	CHECK(!read(write(dir, "tab", "pa\tss")));
	CHECK(!read(write(dir, "cr", "pass\r")));
	CHECK(!read(write(dir, "bad-utf8", "pass\xff")));
	CHECK(!read(dir.filePath(QStringLiteral("missing"))));
	CHECK(!read(dir.path()));
#ifndef _WIN32
	CHECK(!read(write(dir, "world", "room pass\n", 0644)));
	CHECK(!read(write(dir, "group", "room pass\n", 0640)));
	CHECK(!read(write(dir, "groupw", "room pass\n", 0620)));
	CHECK(read(write(dir, "readonly", "room pass\n", 0400)).has_value());
	const QString target = write(dir, "target", "room pass\n");
	const QString link = dir.filePath(QStringLiteral("link"));
	CHECK(QFile::link(target, link));
	CHECK(!read(link));
	CHECK(!read(QStringLiteral("/dev/null")));
#endif

	TEST_MAIN_END();
}
