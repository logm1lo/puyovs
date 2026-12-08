// The MOTD is HTML from the server: only plain text and http(s) links may survive.

#include "../Client/richtext.h"
#include "check.h"

#include <QGuiApplication>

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
