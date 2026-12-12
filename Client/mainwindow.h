#pragma once

#include <QMainWindow>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>

#include <memory>

#include "netclient.h"

class QListWidgetItem;
class LanguageManager;
class Settings;
class GameManager;
class CredentialStore;

namespace Ui {
class MainWindow;
}

namespace ppvs {
class AssetManager;
class AssetBundle;
class Game;
struct GameSettings;
class GameAssetSettings;
struct RuleSetInfo;
}

class GameWidgetGL;
class CreateChatroomDialog;
class PasswordDialog;
class SearchDialog;
class HostRoomDialog;
class QLabel;
class QPushButton;

namespace pvs::room {
class RoomHostThread;
}

class MainWindow : public QMainWindow {
	Q_OBJECT

public:
	explicit MainWindow(QWidget* parent = nullptr);
	~MainWindow() override;

	MainWindow(const MainWindow&) = delete;
	MainWindow& operator=(const MainWindow&) = delete;
	MainWindow(MainWindow&&) = delete;
	MainWindow& operator=(MainWindow&&) = delete;

	void exec();
	void connectToServer();
	void logIn() const;
	void logOut() const;

	bool isLoggedIn() const;


	void updateServerList();
	QNetworkReply* serverListReply = nullptr;
	QNetworkAccessManager* netMan = nullptr;

	// ppvs::AssetManger related
	static ppvs::AssetBundle* generateFolderBundle(const QString& base_path);
	// Generates bundle with only default assets
	static ppvs::AssetBundle* generateDefaultBundle();
	void initAssetManagerTemplate();


protected:
	void closeEvent(QCloseEvent*) override;
	void addMatchRoom(NetChannel channel);
	void removeMatchRoom(NetChannel channel) const;
	NetChannel selectedFriendlyMatch() const;

	void addRankedTsuMatchRoom(NetChannel channel) const;
	void removeRankedTsuMatchRoom(NetChannel channel) const;
	NetChannel selectedRankedTsuMatch() const;
	void addRankedFeverMatchRoom(NetChannel channel) const;
	void removeRankedFeverMatchRoom(NetChannel channel) const;
	NetChannel selectedRankedFeverMatch() const;

public slots:
	void updateActions() const;
	void updateJoinButton() const;
	void showSettings();
	void showTelemetryPrompt() const;
	// Once, on the first start that uses the per-user folder: offers to copy user content from an
	// older Puyo VS folder (Client/importdata.h).
	void offerOldDataImport();
	// Asks for an older Puyo VS folder and copies its user content. Returns true when files were
	// copied. Used at first start and from Settings.
	bool importOldData(QWidget* parent);
	void startupDialogFinished(int result) const;
	void settingsDialogFinished(int result);
	void searchDialogFinished(int result);
	void offlineDialogFinished(int result);
	void createChatroomDialogFinished(CreateChatroomDialog*) const;

	int refreshAssetManagerTemplate();

private slots:
	void getServerList() const;
	void refreshLanguages();
	void networkError(QString e);
	void loginResponse(uchar subchannel, QString message);
	void connected() const;
	void disconnected() const;
	void nameSet(QString u) const;
	void nameDenied(QString u);
	void channelJoined(QString c, NetPeerList peers);
	void channelCreated(NetChannel channel);
	void channelDestroyed(NetChannel channel) const;
	void channelDescriptionReceived(NetChannel channel);
	void channelListReceived(NetChannelList chanList);
	void kickMessageReceived(QString message);
	void motdMessageReceived(QString message);
	void playerCountMessageReceived(QString message) const;
	void updateRankedCount() const;

	void on_ConnectButton_clicked();
	void on_ActionLogOut_triggered() const;
	void on_SettingsToolButton_clicked();
	void on_ChatroomListWidget_itemClicked(QListWidgetItem* item) const;
	void on_CreateChatroomButton_clicked();
	void on_OfflineToolButton_clicked();
	void on_tabWidget_tabCloseRequested(int index) const;
	void on_JoinChatroomButton_clicked() const;
	void on_ChatroomListWidget_currentItemChanged() const;
	void on_JoinFriendlyButton_clicked();
	void on_SpectateFriendlyButton_clicked();
	void on_ReviewRulesFriendlyButton_clicked();
	void on_FriendlyMatchesTreeWidget_itemSelectionChanged() const;
	void on_ReplaysToolButton_clicked();
	void on_PasswordLineEdit_textEdited(const QString& arg1);
	void on_AdminToolButton_clicked() const;
	void on_RankedTsuPlayButton_clicked() const;
	void on_RankedTsuSpectateButton_clicked() const;
	void on_RankedFeverPlayButton_clicked() const;
	void on_RankedFeverSpectateButton_clicked() const;
	void on_ActionSearch_triggered();

private:
	void startReleaseCheck();
	void loggedIn() const;
	void showError(QString message);
	void startRankedMatch(bool tsu) const;
	void showHostRoom();
	void joinOwnRoom(const QString& invite, const QString& password);
	void updateHostRoomButton() const;
	void updateLegacyLoginNote() const;
	void spectateRankedMatch(bool tsu) const;

	int userLevel = 0;
	NetChannel rememberSelectedFriendly {};
	Ui::MainWindow* ui = nullptr;
	NetClient* client = nullptr;
	LanguageManager* languageManager = nullptr;
	GameManager* gameManager = nullptr;
	QString motd;
	bool passEdited = false;
	// The password box shows a placeholder for a saved hash, not a typed password. It must never
	// be hashed: that saved the hash of "*********" for another server or after a refused login.
	bool passPlaceholder = false;
	void clearPasswordPlaceholder();
	std::unique_ptr<CredentialStore> credentials;
	mutable QString passHash; // legacy login hash for the current server and user
	bool showSettingsDlg = false;
	bool importRunning = false;
	bool showSearchDlg = false;
	SearchDialog* searchDlg = nullptr;
	// A room this player hosts (Host room), on its own thread; runs until stopped or quit.
	std::unique_ptr<pvs::room::RoomHostThread> roomHost;
	QPointer<HostRoomDialog> hostRoomDlg;
	QPushButton* hostRoomButton = nullptr;
	// Set while "Join my room" logs in: the room password is not remembered.
	bool joiningOwnRoom = false;
	QLabel* legacyLoginNote = nullptr; // under the server box, for servers that are not invites
	// This object gets imprinted into all Puyolib::Game instances
	ppvs::AssetManager* assetManagerTemplate = nullptr;
	ppvs::GameSettings* mGameSettings = nullptr;
};
