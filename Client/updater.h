#pragma once

#include "updatecheck.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QProgressDialog;
class QSaveFile;
class QWidget;

// Downloads and installs a signed update (docs/security/updater-design.md). The checks live in
// updatecheck.h; this class only moves bytes and asks the player.
//
// Flow: ask, fetch update.json and update.json.sig from the release, check the signature and the
// version rules, download the one file this install needs with a size cap, check its size and
// SHA-256, then install: an AppImage is swapped in place, a Windows setup is run silently. On any
// failure the player gets the release page instead.
class Updater : public QObject {
	Q_OBJECT

public:
	// True when this build and this install can update themselves: the feature is compiled in,
	// keys are compiled in, and the running copy is an AppImage or the Windows installer.
	static bool available();

	// Housekeeping on start: removes the previous AppImage kept by the last swap and old Windows
	// setup downloads.
	static void cleanUp();

	// tag and releasePage come from ReleaseCheck (already checked to be this repository's).
	Updater(QWidget* window, const QString& tag, const QUrl& releasePage);
	~Updater() override;

	// Asks the player and runs the update. Deletes itself when done.
	void start();

private:
	using Done = std::function<void(const QByteArray&)>;
	void fetchSmall(const QString& file, qint64 maxSize, const Done& done);
	void manifestFetched(const QByteArray& manifest, const QByteArray& signature);
	void download();
	void downloadFinished();
	void install();
	void fail(const QString& message);
	void finish();
	QUrl assetUrl(const QString& file) const;

	QPointer<QWidget> m_window;
	QString m_tag;
	QUrl m_releasePage;
	update::InstallKind m_kind = update::InstallKind::None;
	update::InstallFacts m_facts;
	update::ManifestFile m_file;
	QString m_target; // where the downloaded file is saved
	QNetworkAccessManager* m_manager = nullptr;
	QPointer<QNetworkReply> m_reply;
	std::unique_ptr<QSaveFile> m_save;
	qint64 m_received = 0;
	bool m_failed = false;
	QPointer<QProgressDialog> m_progress;
};
