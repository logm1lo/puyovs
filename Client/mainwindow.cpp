#include <QCloseEvent>
#include <QCryptographicHash>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QScopeGuard>
#include <QProgressDialog>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>
#include <QTreeWidgetItem>

#include "credentialstore.h"
#include "formatmessage.h"
#include "importdata.h"
#include "rulesdialog.h"
#include "mainwindow.h"
#include "paths.h"
#include "richtext.h"
#include "ui_mainwindow.h"

#include "../PvsServer/Invite.h"
#include "../PvsServer/RoomHostThread.h"
#include "hostroomdialog.h"
#include "../Puyolib/AssetPath.h"
#include "../Puyolib/GameSettings.h"
#include "admindialog.h"
#include "chatroomform.h"
#include "chatwindow.h"
#include "common.h"
#include "createchatroomdialog.h"
#include "gamemanager.h"
#include "gamewidget.h"
#include "glmanager.h"
#include "language.h"
#include "offlinedialog.h"
#include "passworddialog.h"
#include "pvsapplication.h"
#include "replaydialog.h"
#include "searchdialog.h"
#include "settings.h"
#include "settingsdialog.h"
#include "startupdialog.h"
#include "telemetrydialog.h"
#include "releasecheck.h"
#include "updater.h"
#include <QDesktopServices>
#include <QRegularExpression>

constexpr static Qt::ItemDataRole kRulesRole = static_cast<Qt::ItemDataRole>(Qt::UserRole + 1);
constexpr static Qt::ItemDataRole kScoreRole = static_cast<Qt::ItemDataRole>(Qt::UserRole + 2);

MainWindow::MainWindow(QWidget* parent)
	: QMainWindow(parent)
	, ui(new Ui::MainWindow)
{
	setAttribute(Qt::WA_DeleteOnClose);

	// Get settings manager
	Settings& settings = pvsApp->settings();

	// Language system
	languageManager = new LanguageManager(this);

	// UI
	languageManager->setLanguageFromFilename(settings.string("launcher", "language", ""));
	ui->setupUi(this);
	// Text that other players or the server control is never rendered as rich text.
	ui->ChatroomDescriptionLabel->setTextFormat(Qt::PlainText);
	ui->FriendlyMatchScore->setTextFormat(Qt::PlainText);
	QPixmap titlePixmap;
	if (titlePixmap.load("Data/Lobby/title2x.png")) {
		titlePixmap.setDevicePixelRatio(2.0);
	} else {
		titlePixmap.load("Data/Lobby/title.png");
	}
	ui->LogoLabel->setPixmap(titlePixmap);
	ui->UsernameLineEdit->setFocus();
	ui->statusBar->showMessage("Developed by Hernan and contributors. https://puyovs.com");

	// Profile Menu
	const auto profileMenu = new QMenu(this);
	profileMenu->addAction(ui->ActionSearch);
	profileMenu->addAction(ui->ActionLogOut);
	ui->ProfileToolButton->setMenu(profileMenu);

	// Show admin console when
	ui->AdminToolButton->hide();
	userLevel = 0;

	// The first two tabs cannot be closed.
	QTabBar* tabBar = ui->tabWidget->tabBar();
	tabBar->setTabButton(0, QTabBar::RightSide, nullptr);
	tabBar->setTabButton(1, QTabBar::RightSide, nullptr);

	// Client
	client = new NetClient;
	connect(client, &NetClient::connected, this, &MainWindow::connected);
	connect(client, &NetClient::disconnected, this, &MainWindow::disconnected);
	connect(client, &NetClient::nameSet, this, &MainWindow::nameSet);
	connect(client, &NetClient::nameDenied, this, &MainWindow::nameDenied);
	connect(client, &NetClient::channelJoined, this, &MainWindow::channelJoined);
	connect(client, &NetClient::channelCreated, this, &MainWindow::channelCreated);
	connect(client, &NetClient::channelDestroyed, this, &MainWindow::channelDestroyed);
	connect(client, &NetClient::channelDescriptionReceived, this, &MainWindow::channelDescriptionReceived);
	connect(client, &NetClient::channelListReceived, this, &MainWindow::channelListReceived);
	connect(client, &NetClient::error, this, &MainWindow::networkError);
	connect(client, &NetClient::loginResponse, this, &MainWindow::loginResponse);
	connect(client, &NetClient::kickMessageReceived, this, &MainWindow::kickMessageReceived);
	connect(client, &NetClient::motdMessageReceived, this, &MainWindow::motdMessageReceived);
	connect(client, &NetClient::updateRankedPlayerCount, this, &MainWindow::playerCountMessageReceived);

	// Update ranked counter every 10 seconds
	const auto timer = new QTimer(this);
	connect(timer, &QTimer::timeout, this, &MainWindow::updateRankedCount);
	timer->start(10000); // Time specified in ms

	// Setup languages
	connect(languageManager, &LanguageManager::languagesModified, this, &MainWindow::refreshLanguages);
	refreshLanguages();

	// UI settings
	ui->UsernameLineEdit->setText(settings.string("account", "name", ""));
	ui->ServerComboBox->addItem(settings.string("account", "server", PUYOVS_DEFAULT_SERVER));
	ui->ServerComboBox->lineEdit()->setText(settings.string("account", "server", PUYOVS_DEFAULT_SERVER));
	credentials = std::make_unique<CredentialStore>(settings);
	credentials->migrate();
	passHash = credentials->load(ui->ServerComboBox->currentText().trimmed(), ui->UsernameLineEdit->text());
	if (!passHash.isEmpty()) {
		ui->PasswordLineEdit->setText("*********");
		passPlaceholder = true;
	}
	ui->AutoLoginCheckbox->setChecked(settings.boolean("launcher", "autologin", false));
	passEdited = false;

	// Host room: next to Connect on the login page.
	roomHost = std::make_unique<pvs::room::RoomHostThread>();
	hostRoomButton = new QPushButton(ui->ConnectGroupBox);
	ui->ConnectButtonHorizontalLayout->insertWidget(1, hostRoomButton);
	connect(hostRoomButton, &QPushButton::clicked, this, &MainWindow::showHostRoom);
	updateHostRoomButton();

	// Legacy servers get the login in the clear; say so under the server box.
	legacyLoginNote = new QLabel(ui->ConnectGroupBox);
	legacyLoginNote->setTextFormat(Qt::PlainText);
	legacyLoginNote->setWordWrap(true);
	legacyLoginNote->setText(tr("Unencrypted login. Use a password you use nowhere else.", "Messages:LegacyLogin"));
	ui->verticalLayout_2->insertWidget(ui->verticalLayout_2->indexOf(ui->ServerComboBox) + 1, legacyLoginNote);
	connect(ui->ServerComboBox, &QComboBox::currentTextChanged, this, &MainWindow::updateLegacyLoginNote);
	updateLegacyLoginNote();
	mGameSettings = nullptr;
	showSettingsDlg = false;
	showSearchDlg = false;

	// Update the actions.
	updateActions();
	updateJoinButton();

	// Update server list
	updateServerList();
	startReleaseCheck();

	assetManagerTemplate = new ppvs::AssetManager(nullptr, nullptr);
	initAssetManagerTemplate();

	// Install game timer
	gameManager = new GameManager(client, assetManagerTemplate, this);
	connect(gameManager, &GameManager::refreshAssetManagerTemplate, this, &MainWindow::refreshAssetManagerTemplate);

	// Fix friendly match columns.
	// I really wish the UI editor had something for this.
	ui->FriendlyMatchesTreeWidget->setColumnHidden(0, true);

	// Initialize OpenGL.
	GlobalGLInit();
}

MainWindow::~MainWindow()
{
	delete gameManager;
	delete assetManagerTemplate;
	delete netMan;
	credentials.reset();
	// The room's connections close before the game's client goes.
	roomHost.reset();

	GlobalGLDeInit();

	delete client;
	delete ui;
	delete languageManager;
}

void MainWindow::exec()
{
	show();
	if (ui->AutoLoginCheckbox->isChecked() && !ui->UsernameLineEdit->text().isEmpty())
		connectToServer();
	gameManager->exec();
}

void MainWindow::connectToServer()
{
	QString reqUsername = ui->UsernameLineEdit->text();
	if (reqUsername.size() < 3 || reqUsername.size() > 255) {
		showError(tr("Invalid username.", "Messages:ErrorName"));
		return;
	}
	for (int i = 0; i < reqUsername.size(); ++i) {
		ushort unichar = reqUsername.at(i).unicode();
		if (unichar <= 32 || unichar > 122 || unichar == '|') {
			showError(tr("Invalid username.", "Messages:ErrorName"));
			return;
		}
	}

	const QString server = ui->ServerComboBox->currentText().trimmed();
	if (server.isEmpty()) {
		showError("Enter server address");
		return;
	}
	// A room invite (pvs://...#pin) connects over TLS to the pinned certificate; anything else is
	// a legacy server. The login is saved under the whole invite, so a room with another
	// certificate never gets a saved password.
	std::optional<pvs::room::Invite> invite;
	if (pvs::room::looksLikeInvite(server)) {
		invite = pvs::room::parseInvite(server);
		if (!invite) {
			showError(tr("This is not a valid room invite.", "Messages:ErrorInvite"));
			return;
		}
	}

	// A saved login is only used for the server and user it was saved for.
	if (!passEdited)
		passHash = credentials->load(server, reqUsername);
	if (passHash.isEmpty() && passPlaceholder) {
		// Nothing is saved for this server and user, and the box holds no real password.
		clearPasswordPlaceholder();
		showError(tr("Enter your password for this server.", "Messages:ErrorPasswordNeeded"));
		return;
	}

	if (passHash.isEmpty() || passEdited) {
		// Check password length
		QString password = ui->PasswordLineEdit->text();
		if (password.size() < 3) {
			showError(tr("Password too short.", "Messages:ErrorPassword"));
			return;
		}
		// The legacy protocol wants an unsalted MD5; it cannot be changed without a new server.
		passHash = QString(QCryptographicHash::hash(password.toUtf8(), QCryptographicHash::Md5).toHex());
		if (!joiningOwnRoom)
			credentials->save(server, reqUsername, passHash);
	}

	if (invite ? client->connectToRoom(*invite) : client->connectToHost(server)) {
		ui->ConnectButton->setEnabled(false);
		ui->AutoLoginCheckbox->setEnabled(false);
	} else {
		showError("Unknown error...");
	}
}

bool MainWindow::isLoggedIn() const
{
	if (!client)
		return false;

	return client->isConnected() && client->isInitialized();
}

void MainWindow::closeEvent(QCloseEvent* e)
{
	Settings& settings = pvsApp->settings();
	if (roomHost->isRunning() && !client->isConnected()) {
		if (QMessageBox(QMessageBox::Question, windowTitle(), tr("Your room is still running. Exit and close it?", "Messages:ExitRoom"), QMessageBox::Yes | QMessageBox::No, this).exec() != QMessageBox::Yes) {
			e->ignore();
			return;
		}
	}
	if (client->isConnected()) {
		if (QMessageBox(QMessageBox::Question, windowTitle(), tr("Are you sure you want to exit?", "Messages:Exit"), QMessageBox::Yes | QMessageBox::No, this).exec() == QMessageBox::Yes)
			client->disconnectFromHost();
		else {
			e->ignore();
			return;
		}
	}

	settings.setString("account", "name", ui->UsernameLineEdit->text());
	settings.setString("account", "server", ui->ServerComboBox->currentText());
	QString password = ui->PasswordLineEdit->text();
	if (passHash.isEmpty() && !password.isEmpty() && !passPlaceholder) {
		passHash = QString(QCryptographicHash::hash(password.toUtf8(), QCryptographicHash::Md5).toHex());
		credentials->save(ui->ServerComboBox->currentText().trimmed(), ui->UsernameLineEdit->text(), passHash);
	}
	settings.setBoolean("launcher", "autologin", ui->AutoLoginCheckbox->isChecked());
	settings.save();

	// Destroy tabs to force destructor
	while (ui->tabWidget->count() > 0)
		delete ui->tabWidget->widget(ui->tabWidget->count() - 1);
	roomHost->stop();

	close();
}

void MainWindow::addMatchRoom(NetChannel channel)
{
	rememberSelectedFriendly = selectedFriendlyMatch();

	removeMatchRoom(channel);

	if (channel.description.isEmpty())
		return;
	if (!channel.name.startsWith(client->matchRoomPrefix()))
		return;

	bool friendly = true;

	QTreeWidgetItem* item = new QTreeWidgetItem();
	item->setData(0, Qt::DisplayRole, channel.name);
	item->setData(0, kRulesRole, channel.description);

	// Room descriptions are written by whoever created the room: treat them as untrusted.
	QStringList items = channel.description.split('|');
	if (items.count() > 64)
		items = items.mid(0, 64);

	for (int i = 0; i < items.count(); i++) {
		QStringList subitem = items.at(i).split(':');
		if (subitem.count() < 2)
			continue;

		if (subitem[0] == "type") {
			if (subitem[1] != "friendly")
				friendly = false;
		} else if (subitem[0] == "rules") {
			item->setData(1, Qt::DisplayRole, subitem[1]);
		} else if (subitem[0] == "custom") {
			if (subitem[1] == "1")
				item->setData(2, Qt::DisplayRole, tr("Custom"));
			else
				item->setData(2, Qt::DisplayRole, tr("Default"));
		} else if (subitem[0] == "Nplayers") {
			item->setData(3, Qt::DisplayRole, subitem[1]);
		} else if (subitem[0] == "current") {
			if (subitem.at(1).toInt() <= 0) {
				delete item;

				return;
			}
			item->setData(4, Qt::DisplayRole, subitem[1]);
		} else if (subitem[0] == "currentscore") {
			item->setData(0, kScoreRole, subitem[1]);
		} else if (subitem[0] == "channelname") {
			// WHY WOULD YOU TELL US THAT
		}
	}

	if (friendly)
		ui->FriendlyMatchesTreeWidget->addTopLevelItem(item);

	// Reselected
	if (!rememberSelectedFriendly.isNull()) {
		QList<QTreeWidgetItem*> matches = ui->FriendlyMatchesTreeWidget->findItems(rememberSelectedFriendly.name, Qt::MatchCaseSensitive, 0);
		if (!matches.empty()) {
			QTreeWidgetItem* olditem = matches.at(0);
			// Select that one
			ui->FriendlyMatchesTreeWidget->setCurrentItem(olditem);
		}
	}
	return;
}

void MainWindow::removeMatchRoom(NetChannel channel) const
{
	QList<QTreeWidgetItem*> oldItems = ui->FriendlyMatchesTreeWidget->findItems(channel.name, Qt::MatchCaseSensitive, 0);

	if (!oldItems.isEmpty())
		qDeleteAll(oldItems);

	return;
}

NetChannel MainWindow::selectedFriendlyMatch() const
{
	NetChannel result;

	if (ui->FriendlyMatchesTreeWidget->selectedItems().isEmpty())
		return result;

	QTreeWidgetItem* item = ui->FriendlyMatchesTreeWidget->selectedItems().at(0);

	result.name = item->data(0, Qt::DisplayRole).toString();
	result.description = item->data(0, kRulesRole).toString();

	return result;
}

void MainWindow::addRankedTsuMatchRoom(NetChannel channel) const
{
	removeRankedTsuMatchRoom(channel);

	if (channel.description.isEmpty())
		return;
	if (!channel.name.startsWith(client->rankedTsuRoomPrefix()))
		return;

	QTreeWidgetItem* item = new QTreeWidgetItem();
	item->setData(0, Qt::DisplayRole, channel.description);
	item->setData(0, Qt::UserRole, channel.name);
	ui->RankedTsuTreeWidget->addTopLevelItem(item);
}

void MainWindow::removeRankedTsuMatchRoom(NetChannel channel) const
{
	QList<QTreeWidgetItem*> oldItems;
	QTreeWidgetItemIterator it(ui->RankedTsuTreeWidget);
	while (*it) {
		if ((*it)->data(0, Qt::UserRole) == channel.name)
			oldItems.append(*it);
		++it;
	}

	if (!oldItems.isEmpty())
		qDeleteAll(oldItems);

	return;
}

NetChannel MainWindow::selectedRankedTsuMatch() const
{
	NetChannel result;

	if (ui->RankedTsuTreeWidget->selectedItems().isEmpty())
		return result;

	QTreeWidgetItem* item = ui->RankedTsuTreeWidget->selectedItems().at(0);
	result.name = item->data(0, Qt::UserRole).toString();
	return result;
}

void MainWindow::addRankedFeverMatchRoom(NetChannel channel) const
{
	removeRankedFeverMatchRoom(channel);

	if (channel.description.isEmpty())
		return;
	if (!channel.name.startsWith(client->rankedFeverRoomPrefix()))
		return;

	QTreeWidgetItem* item = new QTreeWidgetItem();
	item->setData(0, Qt::DisplayRole, channel.description);
	item->setData(0, Qt::UserRole, channel.name);
	ui->RankedFeverTreeWidget->addTopLevelItem(item);
}

void MainWindow::removeRankedFeverMatchRoom(NetChannel channel) const
{
	QList<QTreeWidgetItem*> oldItems;
	QTreeWidgetItemIterator it(ui->RankedFeverTreeWidget);
	while (*it) {
		if ((*it)->data(0, Qt::UserRole) == channel.name)
			oldItems.append(*it);
		++it;
	}

	if (!oldItems.isEmpty())
		qDeleteAll(oldItems);

	return;
}

NetChannel MainWindow::selectedRankedFeverMatch() const
{
	NetChannel result;

	if (ui->RankedFeverTreeWidget->selectedItems().isEmpty())
		return result;

	QTreeWidgetItem* item = ui->RankedFeverTreeWidget->selectedItems().at(0);
	result.name = item->data(0, Qt::UserRole).toString();
	return result;
}

void MainWindow::logIn() const
{
	client->sendMessageToServer(SUBCHANNEL_SERVERREQ_LOGIN, ui->UsernameLineEdit->text() + "|" + passHash);
}

void MainWindow::logOut() const
{
	ui->stackedWidget->setCurrentWidget(ui->LoginPage);

	if (client->isConnected())
		client->disconnectFromHost();

	while (ui->tabWidget->count() > 2) {
		QWidget* w = ui->tabWidget->widget(ui->tabWidget->count() - 1);
		ui->tabWidget->removeTab(ui->tabWidget->count() - 1);
		delete w;
	}
	gameManager->closeAll();
	ui->FriendlyMatchesTreeWidget->clear();
	ui->RankedTsuTreeWidget->clear();
	ui->RankedFeverTreeWidget->clear();

	ui->ConnectButton->setEnabled(true);
	ui->AutoLoginCheckbox->setEnabled(true);
	ui->AdminToolButton->hide();
}

// Public slots

void MainWindow::updateActions() const
{
	ui->ActionSearch->setEnabled(isLoggedIn());
	ui->ActionLogOut->setEnabled(isLoggedIn());
}

void MainWindow::updateJoinButton() const
{
	ui->JoinChatroomButton->setEnabled(false);

	QListWidgetItem* item = ui->ChatroomListWidget->currentItem();

	if (!item)
		return;

	ui->JoinChatroomButton->setEnabled(true);
}

void MainWindow::showSettings()
{
	if (!showSettingsDlg) {
		SettingsDialog* settingsDlg = new SettingsDialog(languageManager, assetManagerTemplate);
		connect(settingsDlg, &QDialog::finished, this, &MainWindow::settingsDialogFinished);
		connect(settingsDlg, &SettingsDialog::importRequested, this, [this, settingsDlg] {
			// The import runs its own dialogs and event loops; the settings dialog could be gone
			// when it returns.
			const QPointer<SettingsDialog> dialog(settingsDlg);
			if (importOldData(settingsDlg) && dialog)
				dialog->reloadFileLists();
		});
		settingsDlg->show();
		showSettingsDlg = true;
	}
}

void MainWindow::showTelemetryPrompt() const
{
	QPointer<TelemetryDialog> telemetryDialog = new TelemetryDialog(languageManager);
	if (telemetryDialog->shouldShow()) {
		if (telemetryDialog->exec() == QDialog::Accepted) {
			telemetryDialog->save();
		}
	}
	delete telemetryDialog;
}

namespace {

// The folder where the 2014 Linux release was commonly unpacked, when it is there.
QString oldInstallSuggestion()
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
	const QString old = QDir::homePath() + "/.local/share/puyovs";
	if (looksLikeOldInstall(old))
		return old;
#endif
	return {};
}

} // namespace

void MainWindow::offerOldDataImport()
{
#ifdef Q_OS_ANDROID
	return; // no older Puyo VS folder on a phone, and no folder picker that gives a real path
#endif
	Settings& settings = pvsApp->settings();
	if (appPaths().portable || settings.boolean("launcher", "importasked", false) || !hasNoUserContent(appPaths().data))
		return;

	// Asked once, whatever the answer. Settings, Customization has the same import later.
	settings.setBoolean("launcher", "importasked", true);
	settings.save();

	importOldData(this);
}

bool MainWindow::importOldData(QWidget* parent)
{
	// The copy runs event loops; never start a second import inside the first.
	if (importRunning)
		return false;
	importRunning = true;
	const auto done = qScopeGuard([this] { importRunning = false; });

	const QString suggestion = oldInstallSuggestion();

	QMessageBox box(QMessageBox::Question, windowTitle(),
		suggestion.isEmpty()
			? tr("Copy your characters, music, backgrounds and replays from an older Puyo VS folder, or characters from an unzipped character pack?", "Messages:ImportAskPack")
			: tr("Copy your characters, music, backgrounds and replays from the older Puyo VS folder %1?", "Messages:ImportAskFolder").arg(suggestion),
		QMessageBox::NoButton, parent);
	box.setTextFormat(Qt::PlainText);
	QPushButton* copyButton = suggestion.isEmpty() ? nullptr : box.addButton(tr("Copy", "Messages:ImportCopy"), QMessageBox::AcceptRole);
	QPushButton* chooseButton = box.addButton(tr("Choose folder...", "Messages:ImportChoose"), QMessageBox::ActionRole);
	box.addButton(tr("Skip", "Messages:ImportSkip"), QMessageBox::RejectRole);
	box.exec();

	const auto warn = [this, parent](const QString& text) {
		QMessageBox error(QMessageBox::Warning, windowTitle(), text, QMessageBox::Ok, parent);
		error.setTextFormat(Qt::PlainText);
		error.exec();
	};

	QString source;
	bool isPack = false; // a folder of character folders, not an old install
	if (copyButton && box.clickedButton() == copyButton) {
		source = suggestion;
	} else if (box.clickedButton() == chooseButton) {
		source = QFileDialog::getExistingDirectory(parent, tr("Older Puyo VS folder", "Messages:ImportFolderTitle"), QDir::homePath());
		if (source.isEmpty())
			return false;
		if (!looksLikeOldInstall(source)) {
			if (characterPackFolders(source).isEmpty()) {
				warn(tr("That folder has no User folder from Puyo VS and no character folders. Unzip a character pack first, then choose its folder.", "Messages:ImportNothing"));
				return false;
			}
			isPack = true;
		}
	} else {
		return false;
	}

	// In portable mode the data folder is itself an old-style folder. Copying it onto itself, or
	// between folders inside each other, would copy nothing useful or copy copies, so refuse.
	const QString sourceReal = QDir(source).canonicalPath();
	const QString dataReal = QDir(appPaths().data).canonicalPath();
	const auto within = [](const QString& inner, const QString& outer) {
		return inner == outer || inner.startsWith(outer.endsWith('/') ? outer : outer + '/');
	};
	if (sourceReal.isEmpty() || dataReal.isEmpty() || within(sourceReal, dataReal) || within(dataReal, sourceReal)) {
		warn(tr("That folder is, contains or is inside the data folder this Puyo VS already uses.", "Messages:ImportSameFolder"));
		return false;
	}

	QProgressDialog progress(tr("Copying...", "Messages:ImportProgress"), tr("Cancel"), 0, 0, parent);
	// Application modal and shown at once: nothing else in the game (another import, a game that
	// uses the asset list, closing the main window) can run while the copy pumps events.
	progress.setWindowModality(Qt::ApplicationModal);
	progress.setMinimumDuration(0);
	const auto onProgress = [&progress](qint64 copied) {
		progress.setLabelText(tr("Copying... %1 files", "Messages:ImportProgressCount").arg(copied));
		QCoreApplication::processEvents();
		return !progress.wasCanceled();
	};
	const ImportResult result = isPack ? importCharacterPack(source, appPaths().data, ImportLimits(), onProgress)
									   : importUserContent(source, appPaths().data, ImportLimits(), onProgress);
	progress.close();

	QString summary = tr("Copied %1 files.", "Messages:ImportDone").arg(result.copied);
	if (result.limitReached)
		summary += " " + tr("Stopped at the size limit; copy the rest by hand.", "Messages:ImportLimit");
	if (result.failed)
		summary += " " + tr("Some files could not be copied.", "Messages:ImportFailed");
	QMessageBox summaryBox(QMessageBox::Information, windowTitle(), summary, QMessageBox::Ok, parent);
	summaryBox.setTextFormat(Qt::PlainText);
	summaryBox.exec();
	if (result.copied == 0)
		return false;
	refreshAssetManagerTemplate();
	return true;
}

void MainWindow::startupDialogFinished(int result) const
{
	if (result == 1)
		client->createChannel(client->chatRoomPrefix() + "Main", "PuyoVS main lobby.", false, true);
	else if (result == 2)
		startRankedMatch(true);
	else if (result == 3)
		startRankedMatch(false);
}

void MainWindow::settingsDialogFinished(int result)
{
	if (result == QDialog::Accepted) {
		// Update chatroomforms
		for (int i = 0; i < ui->tabWidget->count(); ++i) {
			ChatroomForm* chatroom = qobject_cast<ChatroomForm*>(ui->tabWidget->widget(i));
			if (chatroom) {
				chatroom->loadSettings();
			}
		}
	}
	showSettingsDlg = false;
}

void MainWindow::searchDialogFinished(int /*result*/)
{
	showSearchDlg = false;
}

void MainWindow::refreshLanguages()
{
	if (languageManager->error()) {
		showError(languageManager->errorString());
	} else {
		ui->retranslateUi(this);

		for (int i = 0; i < ui->tabWidget->count(); ++i) {
			ChatroomForm* chatroom = qobject_cast<ChatroomForm*>(ui->tabWidget->widget(i));

			if (chatroom) {
				chatroom->refreshLanguages();
			}
		}

		setWindowTitle(tr("Puyo Puyo VS %1", "Title").arg(PUYOVS_BUILD_STR));
	}
}

// Private slots

void MainWindow::networkError(QString e)
{
	showError(e);
}

void MainWindow::loginResponse(uchar subchannel, QString message)
{
	if (subchannel == SUBCHANNEL_SERVERREQ_LOGIN) {
		// Successful login
		if (message == "ok:0") {
			loggedIn();
		} else if (message == "ok:1" || message == "ok:2") {
			// You are admin or moderator
			loggedIn();
			ui->AdminToolButton->show();
			if (message == "ok:1")
				userLevel = 1;
			else
				userLevel = 2;
		} else if (message == "passfail") {
			// Do not keep a hash the server refused.
			credentials->forget(ui->ServerComboBox->currentText().trimmed(), ui->UsernameLineEdit->text());
			passHash.clear();
			clearPasswordPlaceholder();
			QMessageBox(QMessageBox::Critical, windowTitle(), tr("Password incorrect.", "Messages:ErrorIncorrectPassword"), QMessageBox::Ok, this).exec();
			logOut();
		} else if (message == "namefail") {
			if (QMessageBox(QMessageBox::Question, windowTitle(), tr("Account not found. Register this account?", "Messages:Register"), QMessageBox::Yes | QMessageBox::No, this).exec() == QMessageBox::Yes) {
				client->sendMessageToServer(SUBCHANNEL_SERVERREQ_REGISTER, ui->UsernameLineEdit->text() + "|" + passHash);
			} else {
				logOut();
			}
		} else if (message.startsWith("tempBanned")) {
			QStringList tokens = message.split("|");
			QTime time = QTime::currentTime();
			if (tokens.length() > 1) {
				// 2nd parameter is the time left in seconds
				int secs = tokens.last().toInt();
				time = time.addSecs(secs);
				const QLocale locale;
				const QString timeStr = time.toString(locale.dateTimeFormat(QLocale::LongFormat));
				QMessageBox(QMessageBox::Question, windowTitle(), tr("This account is temporarily blocked. It will be unblocked on %1", "Messages:TempBanned").arg(timeStr), QMessageBox::Ok, this).exec();
				logOut();
			}
		}
	} else // Register
	{
		if (message == "ok") {
			if (QMessageBox(QMessageBox::NoIcon, windowTitle(), tr("Registration success!", "Messages:Registered"), QMessageBox::Ok, this).exec() == QMessageBox::Ok) {
				client->sendMessageToServer(SUBCHANNEL_SERVERREQ_LOGIN, ui->UsernameLineEdit->text() + "|" + passHash);
			}
		} else if (message == "countfail") {
			QMessageBox(QMessageBox::Question, windowTitle(), tr("Too many accounts.", "Messages:RegistrationTooMany"), QMessageBox::Ok, this).exec();
			logOut();
		} else {
			if (QMessageBox(QMessageBox::Critical, windowTitle(), tr("Registration failed! Name is taken or illegal character.", "Messages:RegistrationFail"), QMessageBox::Ok, this).exec() == QMessageBox::Ok) {
				logOut();
			}
		}
	}
}

void MainWindow::loggedIn() const
{
	client->setUsername(ui->UsernameLineEdit->text());
	ui->statusBar->clearMessage();
}

void MainWindow::connected() const
{
	logIn();
}

void MainWindow::disconnected() const
{
	logOut();
}

void MainWindow::nameSet(QString) const
{
	ui->stackedWidget->setCurrentWidget(ui->LobbyPage);
	ui->ConnectButton->setEnabled(true);
	updateActions();

	// Request motd
	client->sendMessageToServer(SUBCHANNEL_SERVERREQ_MOTD, "");
}

void MainWindow::nameDenied(QString u)
{
	if (u.endsWith("___")) {
		logOut();
		showError(tr("Name not accepted. The name must be at least 3 letters and 32 letters max. It must contain only ASCII characters (0-9, a-z, A-Z or @[]^_`)", "ErrorName"));
	} else {
		client->setUsername(u + '_');
	}
}

void MainWindow::channelJoined(QString channel, NetPeerList peers)
{
	if (channel.startsWith(client->chatRoomPrefix())) {
		QString channelName = channel.mid(CHANNEL_PREFIX_LENGTH);
		ChatroomForm* chat = new ChatroomForm(peers, new NetChannelProxy(channel, client), gameManager, this);
		ui->tabWidget->setCurrentIndex(ui->tabWidget->addTab(chat, "#" + channelName));
	} else if (channel.startsWith(client->matchRoomPrefix())) {
		QString channelName = channel.mid(CHANNEL_PREFIX_LENGTH);
	}
}

void MainWindow::channelCreated(NetChannel channel)
{
	if (channel.isMatchRoom()) {
		addMatchRoom(channel);
	} else if (channel.isRankedTsuRoom()) {
		addRankedTsuMatchRoom(channel);
	} else if (channel.isRankedFeverRoom()) {
		addRankedFeverMatchRoom(channel);
	} else if (channel.isChatRoom() && channel.name.startsWith(client->chatRoomPrefix())) {
		if (ui->ChatroomListWidget->findItems(channel.friendlyName(), Qt::MatchExactly).count() == 0) {
			QListWidgetItem* item = new QListWidgetItem(channel.friendlyName());
			ui->ChatroomListWidget->addItem(item);
			item->setData(Qt::UserRole, channel.description);
			item->setData(Qt::ToolTipRole, plainTextToolTip(channel.description));
		}
		updateJoinButton();
	}
}

void MainWindow::channelDestroyed(NetChannel channel) const
{
	if (channel.isMatchRoom()) {
		removeMatchRoom(channel);
	} else if (channel.isRankedTsuRoom()) {
		removeRankedTsuMatchRoom(channel);
	} else if (channel.isRankedFeverRoom()) {
		removeRankedFeverMatchRoom(channel);
	} else if (channel.isChatRoom()) {
		QList<QListWidgetItem*> list = ui->ChatroomListWidget->findItems(channel.friendlyName(), Qt::MatchExactly);

		foreach (QListWidgetItem* item, list)
			delete item;

		updateJoinButton();
	}
}

void MainWindow::channelDescriptionReceived(NetChannel channel)
{
	if (channel.isMatchRoom()) {
		addMatchRoom(channel);
	} else if (channel.isChatRoom()) {
		QList<QListWidgetItem*> list = ui->ChatroomListWidget->findItems(channel.friendlyName(), Qt::MatchExactly);
		if (list.isEmpty())
			return;

		list.at(0)->setData(Qt::UserRole, channel.description);
		list.at(0)->setData(Qt::ToolTipRole, plainTextToolTip(channel.description));
	} else if (channel.isRankedTsuRoom()) {
		removeRankedTsuMatchRoom(channel);
	} else if (channel.isRankedFeverRoom()) {
		removeRankedFeverMatchRoom(channel);
	}
}

void MainWindow::channelListReceived(NetChannelList chanList)
{
	ui->ChatroomListWidget->clear();
	ui->FriendlyMatchesTreeWidget->clear();

	foreach (NetChannel channel, chanList) {
		channelCreated(channel);
	}

	updateJoinButton();
}

void MainWindow::kickMessageReceived(QString message)
{
	// Server-supplied text: never render it as rich text.
	QMessageBox box(QMessageBox::Critical, windowTitle(), message, QMessageBox::Ok, this);
	box.setTextFormat(Qt::PlainText);
	box.exec();
}

void MainWindow::motdMessageReceived(QString message)
{
	motd = message;

	StartupDialog* dlg = new StartupDialog(motd, this);
	connect(dlg, &QDialog::finished, this, &MainWindow::startupDialogFinished);
	dlg->show();
}

void MainWindow::playerCountMessageReceived(QString message) const
{
	QStringList strings = message.split("|");
	if (strings.count() < 3)
		return;
	ui->RankedTsuGroupBox->setTitle(tr("Ranked Matches: Tsu", "TitleRankedTsu") + " (" + strings[1] + ")");
	ui->RankedFeverGroupBox->setTitle(tr("Ranked Matches: Fever", "TitleRankedFever") + " (" + strings[2] + ")");
}

void MainWindow::updateRankedCount() const
{
	if (client->isConnected()) {
		client->sendMessageToServer(SUBCHANNEL_SERVERREQ_INFO, QString("getrankedcount|%1").arg(PVSVERSION));
	}
}

void MainWindow::showHostRoom()
{
	if (!hostRoomDlg) {
		hostRoomDlg = new HostRoomDialog(*roomHost, this);
		connect(hostRoomDlg, &HostRoomDialog::joinRequested, this, &MainWindow::joinOwnRoom);
		connect(hostRoomDlg, &HostRoomDialog::roomStateChanged, this, &MainWindow::updateHostRoomButton);
	}
	hostRoomDlg->show();
	hostRoomDlg->raise();
	hostRoomDlg->activateWindow();
}

void MainWindow::updateHostRoomButton() const
{
	hostRoomButton->setText(roomHost->isRunning() ? tr("Room running", "ButtonRoomRunning") : tr("Host room", "ButtonHostRoom"));
}

void MainWindow::updateLegacyLoginNote() const
{
	legacyLoginNote->setVisible(!pvs::room::looksLikeInvite(ui->ServerComboBox->currentText().trimmed()));
}

void MainWindow::joinOwnRoom(const QString& invite, const QString& password)
{
	if (client->isConnected()) {
		showError(tr("Log out first to join your room.", "Messages:ErrorJoinOwnRoom"));
		return;
	}
	ui->ServerComboBox->lineEdit()->setText(invite);
	ui->PasswordLineEdit->setText(password);
	passHash.clear();
	passEdited = true;
	passPlaceholder = false;
	if (hostRoomDlg)
		hostRoomDlg->hide();
	if (ui->UsernameLineEdit->text().isEmpty()) {
		ui->UsernameLineEdit->setFocus();
		return;
	}
	joiningOwnRoom = true;
	connectToServer();
	joiningOwnRoom = false;
}

void MainWindow::on_ConnectButton_clicked()
{
	connectToServer();
}

void MainWindow::on_ActionLogOut_triggered() const
{
	logOut();
}

void MainWindow::on_SettingsToolButton_clicked()
{
	showSettings();
}

void MainWindow::on_ChatroomListWidget_itemClicked(QListWidgetItem* item) const
{
	ui->ChatroomDescriptionLabel->setText(item->data(Qt::UserRole).value<QString>());
}

void MainWindow::on_CreateChatroomButton_clicked()
{
	CreateChatroomDialog* createChatDlg = new CreateChatroomDialog(this);
	connect(createChatDlg, &CreateChatroomDialog::createChatroom, this, &MainWindow::createChatroomDialogFinished);
	createChatDlg->show();
}

// Private

void MainWindow::showError(QString message)
{
	// Server-supplied text: never render it as rich text.
	QMessageBox box(QMessageBox::Critical, windowTitle(), message, QMessageBox::Ok, this);
	box.setTextFormat(Qt::PlainText);
	box.exec();
}

void MainWindow::startRankedMatch(bool tsu) const
{
	if (gameManager->rankedMatch())
		return;

	ppvs::GameSettings* settings;
	if (tsu)
		settings = new ppvs::GameSettings(ppvs::RuleSetInfo(ppvs::Rules::TSU_ONLINE));
	else
		settings = new ppvs::GameSettings(ppvs::RuleSetInfo(ppvs::Rules::FEVER_ONLINE));
	settings->rankedMatch = true;
	GameWidget* game = gameManager->createGame(settings, "");

	if (!game)
		return;

	game->show();
	game->raise();
	ChatWindow* chatWindow = game->chatWindow();
	chatWindow->setChatEnabled(false);
}

void MainWindow::spectateRankedMatch(bool tsu) const
{
	NetChannel chan;
	if (tsu)
		chan = selectedRankedTsuMatch();
	else
		chan = selectedRankedFeverMatch();

	if (chan.isNull())
		return;

	GameWidget* existing = gameManager->findGame(chan.name);
	if (existing) {
		existing->raise();
		return;
	}

	ppvs::GameSettings* settings;
	if (tsu)
		settings = new ppvs::GameSettings(ppvs::RuleSetInfo(ppvs::Rules::TSU_ONLINE));
	else
		settings = new ppvs::GameSettings(ppvs::RuleSetInfo(ppvs::Rules::FEVER_ONLINE));

	GameWidget* game = gameManager->createGame(settings, chan.name, true);

	if (!game)
		return;

	game->show();
	game->raise();
	ChatWindow* chatWindow = game->chatWindow();
	chatWindow->setChatEnabled(false);
}

#include "../Puyolib/Game.h"
#include "../Puyolib/AssetPath.h"
#include "../Puyolib/GameSettings.h"

void MainWindow::on_OfflineToolButton_clicked()
{
	if (mGameSettings) {
		// Dialog already opened
		return;
	}
	mGameSettings = new ppvs::GameSettings();
	OfflineDialog* dlg = new OfflineDialog(mGameSettings);
	connect(dlg, &QDialog::finished, this, &MainWindow::offlineDialogFinished);
	dlg->show();
}

void MainWindow::on_tabWidget_tabCloseRequested(int index) const
{
	QWidget* tab = ui->tabWidget->widget(index);

	if (!tab)
		return;

	bool closed = tab->close();
	if (closed)
		delete tab;
}

void MainWindow::on_JoinChatroomButton_clicked() const
{
	QListWidgetItem* item = ui->ChatroomListWidget->currentItem();

	if (item)
		client->joinChannel(client->chatRoomPrefix() + item->text());
}

void MainWindow::on_ChatroomListWidget_currentItemChanged() const
{
	updateJoinButton();
}

void MainWindow::on_JoinFriendlyButton_clicked()
{
	NetChannel chan = selectedFriendlyMatch();

	if (chan.isNull())
		return;

	GameWidget* existing = gameManager->findGame(chan.name);
	if (existing) {
		existing->raise();
		return;
	}

	QStringList items = chan.name.split(':');
	if (items.count() > 1) {
		QString item = items.at(1);
		if (!item.isEmpty()) {
			PasswordDialog* dlg = new PasswordDialog(this, gameManager, chan);
			dlg->show();
			dlg->raise();
			dlg->activateWindow();
			return;
		}
	}

	GameWidget* game = gameManager->createGame(chan.description, chan.name);

	if (!game)
		return;

	game->show();
	game->raise();
}

void MainWindow::on_SpectateFriendlyButton_clicked()
{
	NetChannel chan = selectedFriendlyMatch();

	if (chan.isNull())
		return;

	GameWidget* existing = gameManager->findGame(chan.name);
	if (existing) {
		existing->raise();
		return;
	}

	// Ask for password (if any)
	QStringList items = chan.name.split(':');
	if (items.count() > 1) {
		QString item = items.at(1);
		if (!item.isEmpty()) {
			PasswordDialog* dlg = new PasswordDialog(this, gameManager, chan, true);
			dlg->show();
			dlg->raise();
			dlg->activateWindow();
			return;
		}
	}

	GameWidget* game = gameManager->createGame(chan.description, chan.name, true);

	if (!game)
		return;

	game->show();
	game->raise();
}

void MainWindow::on_ReviewRulesFriendlyButton_clicked()
{
	NetChannel chan = selectedFriendlyMatch();

	if (chan.isNull())
		return;

	ppvs::RuleSetInfo rs;
	readRulesetString(chan.description, &rs);
	showRulesDialog(this, rs);
}

void MainWindow::on_FriendlyMatchesTreeWidget_itemSelectionChanged() const
{
	NetChannel chan = selectedFriendlyMatch();
	bool validSelection = !chan.isNull();

	ui->JoinFriendlyButton->setEnabled(validSelection);
	ui->SpectateFriendlyButton->setEnabled(validSelection);
	ui->ReviewRulesFriendlyButton->setEnabled(validSelection);

	if (validSelection) {
		ui->FriendlyMatchScore->setText(ui->FriendlyMatchesTreeWidget->selectedItems().at(0)->data(0, kScoreRole).toString());
	} else {
		ui->FriendlyMatchScore->setText(tr("Click an item to show scores.", "ShowScores"));
	}
}

void MainWindow::on_ReplaysToolButton_clicked()
{
	ReplayDialog* dlg = new ReplayDialog(this, gameManager);
	dlg->show();
	dlg->raise();
	dlg->activateWindow();
}

void MainWindow::startReleaseCheck()
{
	// Old AppImage and downloaded setups from the last update, even with checks now off.
	Updater::cleanUp();
	if (!pvsApp->settings().boolean("launcher", "checkreleases", true))
		return;

	auto* check = new ReleaseCheck(this);
	connect(check, &ReleaseCheck::newReleaseAvailable, this, [this](const QString& tag, const QUrl& url) {
		// A signed update where this install can replace itself; the notice everywhere else.
		if (Updater::available()) {
			(new Updater(this, tag, url))->start();
			return;
		}
		QMessageBox box(QMessageBox::Information, windowTitle(),
			tr("A newer version of Puyo VS (%1) is available.\nOpen the download page?").arg(tag),
			QMessageBox::Open | QMessageBox::Close, this);
		box.setTextFormat(Qt::PlainText);
		if (box.exec() == QMessageBox::Open)
			QDesktopServices::openUrl(url); // checked to be https://github.com/<repo>/releases/...
	});
	check->start();
}

void MainWindow::updateServerList()
{
	// Download list from puyovs.com
	netMan = new QNetworkAccessManager(this);
	QNetworkRequest request;
	request.setUrl(QUrl("https://puyovs.com/files/servers.txt"));
	request.setRawHeader("User-Agent", PUYOVS_USER_AGENT);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(10000);
	serverListReply = netMan->get(request);
	connect(serverListReply, &QNetworkReply::finished, this, &MainWindow::getServerList);
}

ppvs::AssetBundle* MainWindow::generateFolderBundle(const QString& base_path)
{
	Settings& settings = pvsApp->settings(); // We need this to access settings
	auto* assetSettings = new ppvs::GameAssetSettings();

	assetSettings->baseAssetDir = base_path.toStdString();
	assetSettings->background = settings.string("custom", "background", "Forest").toUtf8().data();
	assetSettings->puyo = settings.string("custom", "puyo", "Default").toUtf8().data();
	assetSettings->sfx = settings.string("custom", "sound", "Default").toUtf8().data();
	auto* bundle = new ppvs::FolderAssetBundle(nullptr, assetSettings);

	// A character the player has not picked a folder for (every one on a fresh profile) gets
	// the installed folder that matches its name, such as "[PP20] Amitie". The bundle keeps
	// assetSettings, so filling it in now is seen by the bundle.
	const QStringList characters(settings.charMap());
	const std::list<std::string> listed = bundle->listCharacterSkins();
	const std::vector<std::string> installed(listed.begin(), listed.end());
	for (int i = 0; i < ppvs::kNumCharacters; i++) {
		auto ch = ppvs::PuyoCharacter(i);
		const std::string chosen = i < characters.count() ? characters.at(i).toStdString() : std::string();
		assetSettings->characterSetup[ch] = chosen.empty() ? ppvs::defaultCharacterFolder(ch, installed) : chosen;
	}

	return bundle;
}

ppvs::AssetBundle* MainWindow::generateDefaultBundle()
{
	Settings& settings = pvsApp->settings();
	auto* assetSettings = new ppvs::GameAssetSettings();
	assetSettings->baseAssetDir = appPaths().assets.toStdString() + "/";
	assetSettings->background = "Forest";
	assetSettings->puyo = "Default";
	assetSettings->sfx = "Default";
	QStringList characters(settings.charMap());
	for (int i = 0; i < characters.count() && i < ppvs::kNumCharacters; i++) {
		auto ch = ppvs::PuyoCharacter(i);
		assetSettings->characterSetup[ch] = "";
	}
	return new ppvs::FolderAssetBundle(nullptr, assetSettings);
}

void MainWindow::initAssetManagerTemplate()
{
	// Each load tries the bundles in order: the user's own content in the data folder, then the
	// shipped game data with the same choices, then the shipped defaults (Forest, Default) in case
	// a chosen folder is gone. In portable mode the data and asset folders are the same.
	const QString dataDir = QDir(appPaths().data).canonicalPath();
	const QString assetDir = QDir(appPaths().assets).canonicalPath();
	assetManagerTemplate->loadBundle(generateFolderBundle(appPaths().data + "/"));
	if (!assetDir.isEmpty() && assetDir != dataDir) {
		assetManagerTemplate->loadBundle(generateFolderBundle(appPaths().assets + "/"));
	}
	if (!assetDir.isEmpty()) {
		assetManagerTemplate->loadBundle(generateDefaultBundle());
	}
	assetManagerTemplate->init(); // Allow others interact with the object
}

int MainWindow::refreshAssetManagerTemplate()
{
	assetManagerTemplate->deInit(); // Prevent others from reading AM
	if (assetManagerTemplate != nullptr) {
		assetManagerTemplate->unloadAll();
		initAssetManagerTemplate();
		return assetManagerTemplate->reloadBundles();
	}
	return 1;
}

void MainWindow::on_PasswordLineEdit_textEdited(const QString& arg1)
{
	Q_UNUSED(arg1)
	passHash.clear();
	passEdited = true;
	passPlaceholder = false;
}

void MainWindow::clearPasswordPlaceholder()
{
	if (!passPlaceholder)
		return;
	passPlaceholder = false;
	ui->PasswordLineEdit->clear();
	ui->PasswordLineEdit->setFocus();
}

void MainWindow::on_AdminToolButton_clicked() const
{
	AdminDialog* dlg = new AdminDialog(client);
	dlg->show();
}

void MainWindow::on_RankedTsuPlayButton_clicked() const
{
	startRankedMatch(true);
	for (int i = 0; i < ui->tabWidget->count(); ++i) {
		ChatroomForm* chatroom = qobject_cast<ChatroomForm*>(ui->tabWidget->widget(i));
		if (chatroom) {
			chatroom->setAutoreject();
		}
	}
}

void MainWindow::on_RankedTsuSpectateButton_clicked() const
{
	spectateRankedMatch(true);
}

void MainWindow::on_RankedFeverPlayButton_clicked() const
{
	startRankedMatch(false);
	for (int i = 0; i < ui->tabWidget->count(); ++i) {
		ChatroomForm* chatroom = qobject_cast<ChatroomForm*>(ui->tabWidget->widget(i));
		if (chatroom) {
			chatroom->setAutoreject();
		}
	}
}

void MainWindow::on_RankedFeverSpectateButton_clicked() const
{
	spectateRankedMatch(false);
}

void MainWindow::offlineDialogFinished(int result)
{
	if (!mGameSettings)
		return;

	mGameSettings->playSound = true;
	mGameSettings->playMusic = true;

	switch (result) {
	case QDialog::Accepted:
		if (mGameSettings) {
			GameWidget* g = gameManager->createGame(mGameSettings, QString());
			g->show();
			mGameSettings = nullptr;
		}
		break;
	default:
	case QDialog::Rejected:
		delete mGameSettings;
		mGameSettings = nullptr;
		break;
	}
}

void MainWindow::createChatroomDialogFinished(CreateChatroomDialog* createChatDlg) const
{
	client->createChannel(client->chatRoomPrefix() + createChatDlg->name(), createChatDlg->description(), false, true);
}

void MainWindow::getServerList() const
{
	QNetworkReply* reply = serverListReply;
	if (!reply)
		return;
	reply->deleteLater();
	if (reply->error() != QNetworkReply::NoError)
		return;

	// Small plain-text list of host names, one per line. Anything else is ignored.
	const QByteArray replyArray = reply->read(16 * 1024);
	const QStringList lines = QString::fromUtf8(replyArray).split(QRegularExpression(QStringLiteral("\r\n|\n|\r")));
	static const QRegularExpression hostPattern(QStringLiteral("^[A-Za-z0-9](?:[A-Za-z0-9.-]{0,251}[A-Za-z0-9])?$"));

	int added = 0;
	for (const QString& line : lines) {
		const QString server = line.trimmed();
		if (server.isEmpty() || !hostPattern.match(server).hasMatch())
			continue;
		if (ui->ServerComboBox->findText(server, Qt::MatchFixedString) >= 0)
			continue;
		ui->ServerComboBox->addItem(server);
		if (++added >= 32)
			break;
	}
}

void MainWindow::on_ActionSearch_triggered()
{
	if (!showSearchDlg) {
		searchDlg = new SearchDialog(this, client);
		connect(searchDlg, &QDialog::finished, this, &MainWindow::searchDialogFinished);
		searchDlg->show();
		showSearchDlg = true;
	}
}
