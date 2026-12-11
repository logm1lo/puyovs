#include "hostroomdialog.h"

#include "common.h"

#include "../PvsServer/HostIdentity.h"
#include "../PvsServer/Invite.h"
#include "../PvsServer/RoomHostThread.h"
#include "../PvsServer/RoomSetup.h"
#include "../PvsServer/TlsBackend.h"

#include <QCheckBox>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkInterface>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {

constexpr int kMinPassword = 3; // what the login page accepts

QLabel* plainLabel(const QString& text, QWidget* parent)
{
	auto* label = new QLabel(parent);
	label->setTextFormat(Qt::PlainText);
	label->setWordWrap(true);
	label->setText(text);
	return label;
}

// "192.168.1.20 (wlan0)". The interface name comes from the OS; it is shown as plain text.
QString addressLabel(const QHostAddress& address)
{
	const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
	for (const QNetworkInterface& i : interfaces) {
		for (const QNetworkAddressEntry& e : i.addressEntries()) {
			if (e.ip().isEqual(address, QHostAddress::StrictConversion))
				return QStringLiteral("%1 (%2)").arg(address.toString(), i.humanReadableName());
		}
	}
	return address.toString();
}

}

HostRoomDialog::HostRoomDialog(pvs::room::RoomHostThread& room, QWidget* parent)
	: QDialog(parent)
	, m_room(room)
{
	setWindowTitle(tr("Host a room", "HostRoom:Title"));
	auto* layout = new QVBoxLayout(this);
	m_pages = new QStackedWidget(this);
	layout->addWidget(m_pages);

	// Setup page.
	auto* setup = new QWidget(m_pages);
	auto* setupLayout = new QVBoxLayout(setup);
	setupLayout->addWidget(plainLabel(tr("Friends join with the invite this shows. The room only listens on this computer, your local network and VPNs such as Tailscale.", "HostRoom:Intro"), setup));
	auto* form = new QFormLayout;
	m_password = new QLineEdit(setup);
	m_password->setEchoMode(QLineEdit::Password);
	m_password->setMaxLength(255);
	form->addRow(plainLabel(tr("Room password", "HostRoom:Password"), setup), m_password);
	m_open = new QCheckBox(tr("Anyone with the invite can join, with any password", "HostRoom:NoPassword"), setup);
	form->addRow(QString(), m_open);
	m_port = new QSpinBox(setup);
	m_port->setRange(1024, 65535);
	m_port->setValue(pvs::room::kDefaultRoomPort);
	form->addRow(plainLabel(tr("Port", "HostRoom:Port"), setup), m_port);
	m_players = new QSpinBox(setup);
	m_players->setRange(2, 64);
	m_players->setValue(16);
	form->addRow(plainLabel(tr("Most players", "HostRoom:Players"), setup), m_players);
	setupLayout->addLayout(form);
	auto* addresses = new QGroupBox(tr("Listen on", "HostRoom:Addresses"), setup);
	m_addressBox = new QVBoxLayout(addresses);
	setupLayout->addWidget(addresses);
	m_error = plainLabel(QString(), setup);
	m_error->hide();
	setupLayout->addWidget(m_error);
	auto* start = new QPushButton(tr("Start room", "HostRoom:Start"), setup);
	start->setDefault(true);
	setupLayout->addWidget(start);
	m_pages->addWidget(setup);
	connect(m_open, &QCheckBox::toggled, m_password, &QWidget::setDisabled);
	connect(start, &QPushButton::clicked, this, &HostRoomDialog::startRoom);

	// Running page.
	auto* running = new QWidget(m_pages);
	auto* runningLayout = new QVBoxLayout(running);
	m_status = plainLabel(QString(), running);
	runningLayout->addWidget(m_status);
	m_inviteBox = new QVBoxLayout;
	runningLayout->addLayout(m_inviteBox);
	auto* buttons = new QHBoxLayout;
	m_join = new QPushButton(tr("Join my room", "HostRoom:Join"), running);
	auto* stop = new QPushButton(tr("Stop room", "HostRoom:Stop"), running);
	buttons->addWidget(m_join);
	buttons->addStretch();
	buttons->addWidget(stop);
	runningLayout->addLayout(buttons);
	m_pages->addWidget(running);
	connect(m_join, &QPushButton::clicked, this, [this] { emit joinRequested(m_ownInvite, m_roomPassword); });
	connect(stop, &QPushButton::clicked, this, &HostRoomDialog::stopRoom);

	auto* close = new QDialogButtonBox(QDialogButtonBox::Close, this);
	layout->addWidget(close);
	connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);

	if (m_room.isRunning())
		showRunning();
	else
		showSetup();
}

void HostRoomDialog::startRoom()
{
	auto fail = [this](const QString& message) {
		m_error->setText(message);
		m_error->show();
	};
	const bool open = m_open->isChecked();
	const QString password = m_password->text();
	if (!open && password.size() < kMinPassword) {
		fail(tr("The room password needs at least 3 characters.", "HostRoom:ErrorPassword"));
		return;
	}
	QList<QHostAddress> addresses;
	for (QCheckBox* box : std::as_const(m_addresses)) {
		if (box->isChecked())
			addresses.push_back(QHostAddress(box->property("address").toString()));
	}
	if (addresses.isEmpty()) {
		fail(tr("Choose at least one address to listen on.", "HostRoom:ErrorAddress"));
		return;
	}
	if (!pvs::room::useOpenSslBackend()) {
		fail(tr("Rooms need Qt's OpenSSL TLS backend, which is not available.", "HostRoom:ErrorTls"));
		return;
	}
	// The same folder puyovs-server uses by default, so both give the same invite.
	const QString dir = getDataLocation() + QStringLiteral("/Server");
	const auto identity = pvs::room::HostIdentityStore::loadOrCreate(dir);
	if (!identity.identity) {
		fail(tr("The room's key and certificate in %1 could not be used: %2", "HostRoom:ErrorIdentity").arg(dir, identity.error));
		return;
	}

	pvs::room::TlsHostConfig config;
	config.addresses = addresses;
	config.port = static_cast<quint16>(m_port->value());
	config.identity = *identity.identity;
	config.room.maxPeers = static_cast<std::size_t>(m_players->value());
	if (!open)
		config.room.passwordMd5Hex = pvs::room::roomPasswordHash(password.toUtf8());
	QString error;
	if (!m_room.start(config, &error)) {
		fail(tr("The room could not start: %1", "HostRoom:ErrorStart").arg(error));
		return;
	}
	m_roomPassword = open ? QStringLiteral("any") : password;
	m_password->clear();
	m_error->hide();

	clearInvites();
	m_ownInvite.clear();
	for (const pvs::room::RoomInvite& invite : pvs::room::roomInvites(addresses, m_room.port(), identity.identity->fingerprint)) {
		auto* row = new QWidget(this);
		auto* rowLayout = new QHBoxLayout(row);
		rowLayout->setContentsMargins(0, 0, 0, 0);
		auto* text = new QLineEdit(row);
		text->setReadOnly(true);
		text->setText(invite.text);
		text->setCursorPosition(0);
		auto* copy = new QPushButton(tr("Copy", "HostRoom:Copy"), row);
		rowLayout->addWidget(text, 1);
		rowLayout->addWidget(copy);
		if (invite.thisMachineOnly) {
			rowLayout->addWidget(plainLabel(tr("this computer only", "HostRoom:Loopback"), row));
			if (m_ownInvite.isEmpty())
				m_ownInvite = invite.text;
		}
		connect(copy, &QPushButton::clicked, this, [value = invite.text] { QGuiApplication::clipboard()->setText(value); });
		m_inviteBox->addWidget(row);
		m_inviteRows.push_back(row);
	}
	showRunning();
	emit roomStateChanged();
}

void HostRoomDialog::stopRoom()
{
	m_room.stop();
	m_roomPassword.clear();
	m_ownInvite.clear();
	clearInvites();
	showSetup();
	emit roomStateChanged();
}

void HostRoomDialog::clearInvites()
{
	for (QWidget* row : std::as_const(m_inviteRows))
		row->deleteLater();
	m_inviteRows.clear();
}

void HostRoomDialog::showRunning()
{
	m_status->setText(tr("The room is running on port %1. Send a friend one of these invites; they paste it into the server box and type the room password.", "HostRoom:Running").arg(m_room.port()));
	m_join->setEnabled(!m_ownInvite.isEmpty());
	m_pages->setCurrentIndex(1);
}

void HostRoomDialog::showSetup()
{
	// Listed again each time: a VPN may have come up since.
	for (QCheckBox* box : std::as_const(m_addresses))
		box->deleteLater();
	m_addresses.clear();
	QWidget* group = m_addressBox->parentWidget();
	for (const QHostAddress& address : pvs::room::defaultRoomAddresses()) {
		auto* box = new QCheckBox(group);
		box->setText(addressLabel(address));
		box->setChecked(true);
		box->setProperty("address", address.toString());
		m_addressBox->addWidget(box);
		m_addresses.push_back(box);
	}
	m_pages->setCurrentIndex(0);
}
