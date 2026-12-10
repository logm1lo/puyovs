#pragma once

#include <QDialog>
#include <QList>
#include <QString>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;

namespace pvs::room {
class RoomHostThread;
}

// Hosts a private room from the game: a room password, a port, a player limit and the local
// addresses to listen on (loopback, private LAN and VPN only; a public address needs
// puyovs-server --allow-public). While the room runs it shows one invite per address with a
// Copy button. The room keeps running when the dialog is closed; MainWindow owns it.
class HostRoomDialog final : public QDialog {
	Q_OBJECT

public:
	HostRoomDialog(pvs::room::RoomHostThread& room, QWidget* parent = nullptr);

signals:
	// The host asked to join their own room: the loopback invite and the room password.
	void joinRequested(const QString& invite, const QString& password);
	void roomStateChanged();

private:
	void startRoom();
	void stopRoom();
	void showRunning();
	void showSetup();
	void clearInvites();

	pvs::room::RoomHostThread& m_room;
	QStackedWidget* m_pages = nullptr;

	// Setup
	QLineEdit* m_password = nullptr;
	QCheckBox* m_open = nullptr;
	QSpinBox* m_port = nullptr;
	QSpinBox* m_players = nullptr;
	QVBoxLayout* m_addressBox = nullptr;
	QList<QCheckBox*> m_addresses;
	QLabel* m_error = nullptr;

	// Running
	QLabel* m_status = nullptr;
	QVBoxLayout* m_inviteBox = nullptr;
	QList<QWidget*> m_inviteRows;
	QString m_ownInvite; // the loopback invite, for "Join my room"
	QString m_roomPassword; // in memory only, while the room runs
	QPushButton* m_join = nullptr;
};
