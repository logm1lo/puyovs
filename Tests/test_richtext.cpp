// The MOTD is HTML from the server: only plain text and http(s) links may survive.

#include "../Client/richtext.h"
#include "check.h"

#include <QGuiApplication>
#include <QTemporaryDir>
#include <QUrl>

#ifdef Q_OS_UNIX
#include <atomic>
#include <chrono>
#include <fcntl.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

// True when sanitizeMotd opened the file named in the HTML. The file is a FIFO: opening it for
// reading blocks until a writer comes, and a non-blocking open for writing succeeds only while a
// reader is there. So the writer thread sees any load, and the reader is never left hanging.
static bool motdLoadsFile(const QString& htmlTemplate)
{
	QTemporaryDir dir;
	const QString fifo = dir.filePath(QStringLiteral("res"));
	if (!dir.isValid() || mkfifo(QFile::encodeName(fifo).constData(), 0600) != 0)
		return true; // fail the check rather than pass it untested
	const QString url = QUrl::fromLocalFile(fifo).toString();

	std::atomic<bool> done { false };
	std::atomic<bool> loaded { false };
	std::thread writer([&] {
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(2);
		while (!done && std::chrono::steady_clock::now() < end) {
			const int fd = open(QFile::encodeName(fifo).constData(), O_WRONLY | O_NONBLOCK);
			if (fd >= 0) {
				loaded = true;
				if (write(fd, "p{}", 3) != 3) {
					// The reader then gets an empty file, which still counts as a load.
				}
				close(fd);
				return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
	});
	sanitizeMotd(htmlTemplate.arg(url));
	// Give a load that runs after parsing (none should) time to show up.
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	done = true;
	writer.join();
	return loaded;
}
#endif

int main(int argc, char** argv)
{
	qputenv("QT_QPA_PLATFORM", "offscreen");
	QGuiApplication app(argc, argv);

	CHECK(sanitizeMotd("Hello") == "Hello");
	CHECK(sanitizeMotd("<b>Hi</b> & bye") == "Hi &amp; bye");
	CHECK(!sanitizeMotd("<img src=x onerror=alert(1)>").contains("<img"));
	CHECK(!sanitizeMotd("<a href=\"file:///etc/passwd\">x</a>").contains("file:"));
	CHECK(!sanitizeMotd("javascript:alert(1)").contains("href"));
	CHECK(sanitizeMotd("see https://example.com/a?x=1&y=2 now")
		== "see <a href=\"https://example.com/a?x=1&amp;y=2\">https://example.com/a?x=1&amp;y=2</a> now");
	// A quote ends the link and is escaped as text, so it cannot break out of the attribute.
	const QString quoted = sanitizeMotd("https://a.example/\"onmouseover=x");
	CHECK(quoted.contains("href=\"https://a.example/\""));
	CHECK(quoted.endsWith("</a>&quot;onmouseover=x"));
	CHECK(sanitizeMotd("<p>line1</p><p>line2</p>").contains("<br/>"));
	CHECK(sanitizeMotd(QString(100000, 'a')).size() <= 16 * 1024 + 16);

#ifdef Q_OS_UNIX
	// Parsing the MOTD must not open files: on Windows a file://host/share URL sends the user's
	// NTLM hash to that host, and on Linux file:///dev/zero is read until memory runs out.
	CHECK(!motdLoadsFile(QStringLiteral("<link type=\"text/css\" href=\"%1\">x")));
	CHECK(!motdLoadsFile(QStringLiteral("<style>@import url(%1);</style>x")));
	CHECK(!motdLoadsFile(QStringLiteral("<body background=\"%1\">x</body>")));
	CHECK(!motdLoadsFile(QStringLiteral("<table background=\"%1\"><tr><td>x</td></tr></table>")));
#endif

	// Chat room descriptions in tooltips.
	CHECK(plainTextToolTip("").isEmpty());
	const QString tip = plainTextToolTip("<img src=x> <a href=\"https://evil.example\">click</a> & more");
	CHECK(!tip.contains("<img"));
	CHECK(!tip.contains("<a "));
	CHECK(tip.contains("&lt;img src=x&gt;"));
	CHECK(tip.contains("&amp; more"));
	CHECK(tip.startsWith("<p ") && tip.endsWith("</p>"));
	CHECK(plainTextToolTip(QString(5000, 'a')).size() < 1100);
	TEST_MAIN_END();
}
