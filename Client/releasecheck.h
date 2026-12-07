#pragma once

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

// Notify-only release check. Asks the GitHub Releases API for the latest release of this fork
// and emits newReleaseAvailable() when it is newer than the running build. Nothing is ever
// downloaded or installed: the user gets a link to the release page.
//
// Disabled when built with PVS_RELEASE_CHECK=OFF (distro packages) or when the user turns it
// off in Settings.
class ReleaseCheck : public QObject {
	Q_OBJECT

public:
	explicit ReleaseCheck(QObject* parent = nullptr);

	// Starts one check. Does nothing when the feature is compiled out.
	void start();

	// Parses a GitHub "latest release" JSON document. Returns false on anything unexpected.
	// The URL must be an https://github.com/<repo>/releases/... page of this repository.
	static bool parseLatestRelease(const QByteArray& json, const QString& repo, QString& tag, QUrl& url);

	// True when tag (e.g. "v32.1.0") is a newer version than current (e.g. "32.0.0").
	static bool isNewer(const QString& tag, const QString& current);

	static constexpr qint64 kMaxResponseSize = 256 * 1024;

signals:
	void newReleaseAvailable(QString tag, QUrl url);

private slots:
	void replyFinished();

private:
	QNetworkAccessManager* m_manager = nullptr;
	QPointer<QNetworkReply> m_reply;
};
