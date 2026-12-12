#include "updater.h"
#include "paths.h"
#include "pvsapplication.h"
#include "settings.h"
#include "version.h"

#include <QCoreApplication>
#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QVersionNumber>

#ifdef Q_OS_WIN
#include <string>
#include <windows.h>
#endif

namespace {

// Only tags shaped like a release version go into a download URL.
bool isReleaseTag(const QString& tag)
{
	static const QRegularExpression re(QStringLiteral("^v(0|[1-9][0-9]{0,5})\\.(0|[1-9][0-9]{0,5})\\.(0|[1-9][0-9]{0,5})$"));
	return re.match(tag).hasMatch();
}

QString updatesDir()
{
	return userPath(QStringLiteral("Updates"));
}

}

bool Updater::available()
{
#ifdef PUYOVS_RELEASE_CHECK
	return !update::trustedKeys().isEmpty() && update::installKind(update::currentInstallFacts()) != update::InstallKind::None;
#else
	return false;
#endif
}

void Updater::cleanUp()
{
	const update::InstallFacts facts = update::currentInstallFacts();
	switch (update::installKind(facts)) {
	case update::InstallKind::AppImage:
		update::removeOldAppImage(facts.appImage);
		break;
	case update::InstallKind::WindowsSetup: {
		// The setup that installed this version is done; drop downloaded setups.
		const QDir dir(updatesDir());
		const QStringList setups = dir.entryList({ QStringLiteral("PuyoVS-*-windows-x64-setup.exe") }, QDir::Files);
		for (const QString& name : setups)
			QFile::remove(dir.filePath(name));
		break;
	}
	case update::InstallKind::None:
		break;
	}
}

Updater::Updater(QWidget* window, const QString& tag, const QUrl& releasePage)
	: QObject(window)
	, m_window(window)
	, m_tag(tag)
	, m_releasePage(releasePage)
{
}

Updater::~Updater()
{
	if (m_save)
		m_save->cancelWriting();
}

QUrl Updater::assetUrl(const QString& file) const
{
#ifdef PUYOVS_RELEASE_CHECK
	return QUrl(QStringLiteral("https://github.com/" PUYOVS_RELEASE_REPO "/releases/download/") + m_tag + QLatin1Char('/') + file);
#else
	Q_UNUSED(file);
	return {}; // never reached: available() is false in these builds
#endif
}

void Updater::start()
{
	m_facts = update::currentInstallFacts();
	m_kind = update::installKind(m_facts);
	if (!available() || m_kind == update::InstallKind::None || !isReleaseTag(m_tag)) {
		finish();
		return;
	}

	QMessageBox box(QMessageBox::Information, m_window ? m_window->windowTitle() : QString(),
		tr("Puyo VS %1 is out. Update now?\nThe game downloads the new version, checks its signature and restarts.", "Messages:UpdateAsk").arg(m_tag),
		QMessageBox::NoButton, m_window);
	box.setTextFormat(Qt::PlainText);
	QPushButton* updateButton = box.addButton(tr("Update", "Messages:UpdateButton"), QMessageBox::AcceptRole);
	QPushButton* notesButton = box.addButton(tr("Release notes", "Messages:UpdateNotes"), QMessageBox::HelpRole);
	box.addButton(tr("Later", "Messages:UpdateLater"), QMessageBox::RejectRole);
	box.setDefaultButton(updateButton);
	box.exec();
	if (box.clickedButton() == notesButton)
		QDesktopServices::openUrl(m_releasePage); // checked to be https://github.com/<repo>/releases/...
	if (box.clickedButton() != updateButton) {
		finish();
		return;
	}

	m_manager = new QNetworkAccessManager(this);
	fetchSmall(QStringLiteral("update.json"), update::kMaxManifestSize, [this](const QByteArray& manifest) {
		fetchSmall(QStringLiteral("update.json.sig"), update::kMaxSignatureSize, [this, manifest](const QByteArray& signature) {
			manifestFetched(manifest, signature);
		});
	});
}

void Updater::fetchSmall(const QString& file, qint64 maxSize, const Done& done)
{
	QNetworkRequest request(assetUrl(file));
	request.setRawHeader("User-Agent", PUYOVS_USER_AGENT);
	// https only: a redirect may go to another https host (GitHub's file storage), never to http.
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(15000);
	m_reply = m_manager->get(request);
	connect(m_reply, &QNetworkReply::downloadProgress, this, [this, maxSize](qint64 received, qint64) {
		if (received > maxSize && m_reply)
			fail(tr("The update information is larger than expected.", "Messages:UpdateTooLarge"));
	});
	connect(m_reply, &QNetworkReply::finished, this, [this, maxSize, done]() {
		QNetworkReply* reply = m_reply;
		m_reply = nullptr;
		if (!reply)
			return;
		reply->deleteLater();
		if (reply->error() != QNetworkReply::NoError || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200
			|| reply->url().scheme() != QLatin1String("https")) {
			fail(tr("This release has no signed update. Download it from the release page.", "Messages:UpdateNoManifest"));
			return;
		}
		const QByteArray body = reply->read(maxSize + 1);
		if (body.size() > maxSize) {
			fail(tr("The update information is larger than expected.", "Messages:UpdateTooLarge"));
			return;
		}
		done(body);
	});
}

void Updater::manifestFetched(const QByteArray& manifestJson, const QByteArray& signature)
{
	Settings& settings = pvsApp->settings();
	const QString highestSeen = settings.string(QStringLiteral("launcher"), QStringLiteral("highestseen"), QString());
	// Signature, then parse, then the version rules (tested in Tests/test_updater.cpp).
	const std::optional<update::Manifest> manifest = update::checkManifest(manifestJson, signature, update::trustedKeys(), m_tag,
		QStringLiteral(PUYOVS_VERSION_STR), highestSeen, QDate::currentDate());
	if (!manifest) {
		if (!update::verifySignature(manifestJson, signature, update::trustedKeys()))
			fail(tr("The update is not signed by the Puyo VS release key, so it was not installed.", "Messages:UpdateBadSignature"));
		else
			fail(tr("The update information is out of date or not for this release.", "Messages:UpdateRejected"));
		return;
	}
	// Remember the newest signed version, so an older signed manifest is never accepted later.
	const QString raised = update::raisedHighestSeen(highestSeen, manifest->version);
	if (raised != highestSeen) {
		settings.setString(QStringLiteral("launcher"), QStringLiteral("highestseen"), raised);
		settings.save();
	}

	if (m_kind == update::InstallKind::AppImage) {
		m_file = manifest->appImage;
		// Next to the AppImage, so the swap is a rename within one folder.
		const QFileInfo current(m_facts.appImage);
		m_target = current.absolutePath() + QStringLiteral("/.") + m_file.name + QStringLiteral(".part");
	} else {
		m_file = manifest->windowsSetup;
		if (!QDir().mkpath(updatesDir())) {
			fail(tr("Could not create the folder for the download.", "Messages:UpdateNoFolder"));
			return;
		}
		QFile::setPermissions(updatesDir(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
		m_target = updatesDir() + QLatin1Char('/') + m_file.name;
	}
	download();
}

void Updater::download()
{
	QFile::remove(m_target);
	m_save = std::make_unique<QSaveFile>(m_target);
	m_save->setDirectWriteFallback(false);
	if (!m_save->open(QIODevice::WriteOnly)) {
		fail(tr("Could not save the download.", "Messages:UpdateSaveFailed"));
		return;
	}
	m_received = 0;

	QNetworkRequest request(assetUrl(m_file.name));
	request.setRawHeader("User-Agent", PUYOVS_USER_AGENT);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(30000);
	m_reply = m_manager->get(request);

	m_progress = new QProgressDialog(tr("Downloading Puyo VS %1...", "Messages:UpdateDownloading").arg(m_tag), tr("Cancel", "Messages:UpdateCancel"), 0, 1000, m_window);
	// Not modal: a modal progress dialog runs the event loop inside setValue(), which would let
	// downloadFinished() or fail() run in the middle of the readyRead handler.
	m_progress->setWindowModality(Qt::NonModal);
	m_progress->setMinimumDuration(0);
	m_progress->setAttribute(Qt::WA_DeleteOnClose);
	connect(m_progress, &QProgressDialog::canceled, this, [this]() { fail(QString()); });

	connect(m_reply, &QNetworkReply::readyRead, this, [this]() {
		if (!m_reply || !m_save)
			return;
		const QByteArray chunk = m_reply->readAll();
		m_received += chunk.size();
		if (m_received > m_file.size) {
			fail(tr("The download is larger than the signed size, so it was stopped.", "Messages:UpdateOversize"));
			return;
		}
		if (m_save->write(chunk) != chunk.size()) {
			fail(tr("Could not save the download.", "Messages:UpdateSaveFailed"));
			return;
		}
		if (m_progress)
			m_progress->setValue(int(m_received * 1000 / m_file.size));
	});
	connect(m_reply, &QNetworkReply::finished, this, &Updater::downloadFinished);
}

void Updater::downloadFinished()
{
	QNetworkReply* reply = m_reply;
	m_reply = nullptr;
	if (!reply)
		return;
	reply->deleteLater();
	if (reply->error() != QNetworkReply::NoError || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200
		|| reply->url().scheme() != QLatin1String("https")) {
		fail(tr("The download failed. Try again later, or download the new version from the release page.", "Messages:UpdateDownloadFailed"));
		return;
	}
	if (m_received != m_file.size || !m_save || !m_save->commit()) {
		fail(tr("The download is incomplete.", "Messages:UpdateIncomplete"));
		return;
	}
	m_save.reset();
	if (m_progress) {
		// Closing a progress dialog emits canceled().
		m_progress->disconnect(this);
		m_progress->close();
	}
	install();
}

void Updater::install()
{
	if (!update::verifyFile(m_target, m_file.size, m_file.sha256)) {
		QFile::remove(m_target);
		fail(tr("The downloaded file does not match the signed update, so it was deleted.", "Messages:UpdateHashMismatch"));
		return;
	}

	if (m_kind == update::InstallKind::AppImage) {
		QFile::setPermissions(m_target,
			QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup
				| QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther);
		if (!update::swapAppImage(m_facts.appImage, m_target)) {
			QFile::remove(m_target);
			fail(tr("Could not replace the AppImage.", "Messages:UpdateSwapFailed"));
			return;
		}
		QMessageBox box(QMessageBox::Information, m_window ? m_window->windowTitle() : QString(),
			tr("Puyo VS %1 is installed. Restart now?", "Messages:UpdateRestart").arg(m_tag), QMessageBox::Yes | QMessageBox::No, m_window);
		box.setTextFormat(Qt::PlainText);
		if (box.exec() == QMessageBox::Yes) {
			QProcess process;
			process.setProgram(m_facts.appImage);
			process.setProcessEnvironment(update::restartEnvironment(QProcessEnvironment::systemEnvironment(), m_facts.appDir));
			if (process.startDetached())
				QCoreApplication::quit();
		}
		finish();
		return;
	}

#ifdef Q_OS_WIN
	// Hold the setup open with write sharing denied, so it can't change between the check below
	// and the installer reading it. The handle is closed when the game quits.
	const std::wstring path = QDir::toNativeSeparators(m_target).toStdWString();
	HANDLE lock = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (lock == INVALID_HANDLE_VALUE) {
		fail(tr("Could not open the downloaded setup.", "Messages:UpdateOpenSetupFailed"));
		return;
	}
	if (!update::verifyFile(m_target, m_file.size, m_file.sha256)) {
		CloseHandle(lock);
		QFile::remove(m_target);
		fail(tr("The downloaded file does not match the signed update, so it was deleted.", "Messages:UpdateHashMismatch"));
		return;
	}
	// Per-user installer, no admin rights. It closes the game, updates it and starts it again.
	const QStringList args { QStringLiteral("/SILENT"), QStringLiteral("/SP-"), QStringLiteral("/SUPPRESSMSGBOXES"),
		QStringLiteral("/NOCANCEL"), QStringLiteral("/CLOSEAPPLICATIONS"), QStringLiteral("/NORESTART"), QStringLiteral("/UPDATEDBYGAME=1") };
	if (!QProcess::startDetached(m_target, args)) {
		CloseHandle(lock);
		fail(tr("Could not start the setup.", "Messages:UpdateStartSetupFailed"));
		return;
	}
	QCoreApplication::quit();
	finish();
#else
	fail(QString());
#endif
}

void Updater::fail(const QString& message)
{
	if (m_failed)
		return;
	m_failed = true;
	if (m_reply) {
		QNetworkReply* reply = m_reply;
		m_reply = nullptr;
		reply->disconnect(this);
		reply->abort();
		reply->deleteLater();
	}
	if (m_save) {
		m_save->cancelWriting();
		m_save.reset();
	}
	if (m_progress) {
		m_progress->disconnect(this);
		m_progress->close();
	}
	if (!message.isEmpty()) {
		QMessageBox box(QMessageBox::Warning, m_window ? m_window->windowTitle() : QString(), message,
			QMessageBox::Open | QMessageBox::Close, m_window);
		box.setTextFormat(Qt::PlainText);
		box.button(QMessageBox::Open)->setText(tr("Open release page", "Messages:UpdateOpenPage"));
		if (box.exec() == QMessageBox::Open)
			QDesktopServices::openUrl(m_releasePage);
	}
	finish();
}

void Updater::finish()
{
	deleteLater();
}
