#include "richtext.h"

#include <QRegularExpression>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QVariant>

namespace {

// Without a resource provider, Qt's HTML importer uses a plain QTextDocument, whose loadResource()
// opens file: URLs while parsing: stylesheets from <link> and @import, and background images.
// On Windows a file://host/share URL sends the user's NTLM hash to that host. This one loads
// nothing.
class NoResourceDocument : public QTextDocument {
protected:
	QVariant loadResource(int, const QUrl&) override { return {}; }
};

}

QString sanitizeMotd(const QString& html)
{
	// Reduce the server's HTML to plain text, then find links in the text before escaping, so
	// URLs with query strings ("?a=1&b=2") stay whole. Text and URLs are escaped separately.
	const NoResourceDocument noLoads;
	const QString text = QTextDocumentFragment::fromHtml(html.left(16 * 1024), &noLoads).toPlainText();
	static const QRegularExpression url(QStringLiteral(R"(https?://[A-Za-z0-9._~:/?#\[\]@!$&'()*+,;=%-]+)"));

	QString out;
	int last = 0;
	auto it = url.globalMatch(text);
	while (it.hasNext()) {
		const QRegularExpressionMatch m = it.next();
		out += text.mid(last, m.capturedStart() - last).toHtmlEscaped();
		const QString link = m.captured().toHtmlEscaped();
		out += QStringLiteral("<a href=\"") + link + QStringLiteral("\">") + link + QStringLiteral("</a>");
		last = m.capturedEnd();
	}
	out += text.mid(last).toHtmlEscaped();
	out.replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
	return out;
}

QString plainTextToolTip(const QString& text)
{
	if (text.isEmpty())
		return {};
	constexpr int kMaxToolTip = 1024;
	return QStringLiteral("<p style=\"white-space:pre-wrap\">") + text.left(kMaxToolTip).toHtmlEscaped()
		+ QStringLiteral("</p>");
}
