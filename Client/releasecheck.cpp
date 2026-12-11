#include "releasecheck.h"
#include "version.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QVersionNumber>

ReleaseCheck::ReleaseCheck(QObject* parent)
	: QObject(parent)
{
}

void ReleaseCheck::start()
{
#ifdef PUYOVS_RELEASE_CHECK
	if (m_reply)
		return;
	if (!m_manager)
		m_manager = new QNetworkAccessManager(this);

	QNetworkRequest request(QUrl(QStringLiteral("https://api.github.com/repos/" PUYOVS_RELEASE_REPO "/releases/latest")));
	request.setRawHeader("User-Agent", PUYOVS_USER_AGENT);
	request.setRawHeader("Accept", "application/vnd.github+json");
	// Never follow a redirect from https to http.
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(10000);

	m_reply = m_manager->get(request);
	connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64) {
		if (received > kMaxResponseSize && m_reply)
			m_reply->abort();
	});
	connect(m_reply, &QNetworkReply::finished, this, &ReleaseCheck::replyFinished);
#endif
}

void ReleaseCheck::replyFinished()
{
	QNetworkReply* reply = m_reply;
	m_reply = nullptr;
	if (!reply)
		return;
	reply->deleteLater();

#ifdef PUYOVS_RELEASE_CHECK
	if (reply->error() != QNetworkReply::NoError)
		return;
	if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
		return;

	const QByteArray body = reply->read(kMaxResponseSize + 1);
	if (body.size() > kMaxResponseSize)
		return;

	QString tag;
	QUrl url;
	if (!parseLatestRelease(body, QStringLiteral(PUYOVS_RELEASE_REPO), tag, url))
		return;
	if (isNewer(tag, QStringLiteral(PUYOVS_VERSION_STR)))
		emit newReleaseAvailable(tag, url);
#endif
}

bool ReleaseCheck::parseLatestRelease(const QByteArray& json, const QString& repo, QString& tag, QUrl& url)
{
	if (json.size() > kMaxResponseSize)
		return false;

	QJsonParseError error {};
	const QJsonDocument doc = QJsonDocument::fromJson(json, &error);
	if (error.error != QJsonParseError::NoError || !doc.isObject())
		return false;

	const QJsonObject obj = doc.object();
	if (obj.value(QStringLiteral("draft")).toBool() || obj.value(QStringLiteral("prerelease")).toBool())
		return false;

	const QString tagName = obj.value(QStringLiteral("tag_name")).toString();
	if (tagName.isEmpty() || tagName.size() > 64)
		return false;

	const QUrl page(obj.value(QStringLiteral("html_url")).toString(), QUrl::StrictMode);
	if (!page.isValid() || page.scheme() != QLatin1String("https") || page.host() != QLatin1String("github.com")
		|| !page.userInfo().isEmpty() || page.port() != -1
		|| !page.path().startsWith(QLatin1Char('/') + repo + QLatin1String("/releases/")))
		return false;
	// The prefix check alone lets a path climb back out of the repository: a browser opens
	// /<repo>/releases/../../other/repo as /other/repo. Refuse dot segments and backslashes in the
	// decoded path, which also covers %2e%2e and %5c.
	const QString decoded = page.path(QUrl::FullyDecoded);
	if (decoded.contains(QLatin1Char('\\')))
		return false;
	for (const QString& segment : decoded.split(QLatin1Char('/'))) {
		if (segment == QLatin1String(".") || segment == QLatin1String(".."))
			return false;
	}

	tag = tagName;
	url = page;
	return true;
}

bool ReleaseCheck::isNewer(const QString& tag, const QString& current)
{
	QString t = tag;
	if (t.startsWith(QLatin1Char('v')) || t.startsWith(QLatin1Char('V')))
		t.remove(0, 1);
	qsizetype suffix = -1;
	const QVersionNumber latest = QVersionNumber::fromString(t, &suffix);
	if (latest.isNull() || suffix != t.size())
		return false;
	return QVersionNumber::compare(latest, QVersionNumber::fromString(current)) > 0;
}
