#include "offlinedialog.h"
#include "../Puyolib/Game.h"
#include "../Puyolib/GameSettings.h"
#include "common.h"
#include "settings.h"
#include "ui_offlinedialog.h"
#include <QComboBox>
#include <algorithm>

OfflineDialog::OfflineDialog(ppvs::GameSettings* gameSettings, QWidget* parent)
	: QDialog(parent)
	, ui(new Ui::OfflineDialog)
	, mModeList(getModeList())
	, mGameSettings(gameSettings)
{
	Settings& settings = pvsApp->settings();
	ui->setupUi(this);

	GameModeListIterator modeIterator(mModeList);
	while (modeIterator.hasNext()) {
		GameModePair mode = modeIterator.next();
		ui->ModeComboBox->addItem(mode.second, static_cast<int>(mode.first));
	}

	// Player 1: you, or a computer player at one of the levels (index 1 to 3 = level 0 to 2).
	ui->PlayerOneComboBox->addItem(tr("You"));
	ui->PlayerOneComboBox->addItem(tr("Computer (easy)"));
	ui->PlayerOneComboBox->addItem(tr("Computer (normal)"));
	ui->PlayerOneComboBox->addItem(tr("Computer (hard)"));
	ui->OpponentsComboBox->addItem(tr("Computer (easy)"));
	ui->OpponentsComboBox->addItem(tr("Computer (normal)"));
	ui->OpponentsComboBox->addItem(tr("Computer (hard)"));
	// Settings.json is untrusted: out-of-range values fall back to the defaults.
	const qint64 playerOne = settings.integer("offline", "playerone", 0);
	const qint64 opponents = settings.integer("offline", "opponents", 1);
	ui->PlayerOneComboBox->setCurrentIndex(playerOne >= 0 && playerOne <= 3 ? int(playerOne) : 0);
	ui->OpponentsComboBox->setCurrentIndex(opponents >= 0 && opponents <= 2 ? int(opponents) : 1);

	mGameSettings->playMusic = settings.boolean("launcher", "enablemusic", true);
	mGameSettings->playSound = settings.boolean("launcher", "enablesound", true);
	ui->ColorsSpinBox->setEnabled(ui->ColorsCheckBox->checkState() == Qt::Checked);
}

OfflineDialog::~OfflineDialog()
{
	delete ui;
}

void OfflineDialog::on_PlayButton_clicked()
{
	mGameSettings->ruleSetInfo.setRules(static_cast<ppvs::Rules>(ui->ModeComboBox->itemData(ui->ModeComboBox->currentIndex(), Qt::UserRole).toInt()));

	if (ui->ColorsCheckBox->checkState() == Qt::Checked)
		mGameSettings->ruleSetInfo.colors = ui->ColorsSpinBox->value();
	else
		mGameSettings->ruleSetInfo.colors = 0;

	mGameSettings->ruleSetInfo.numPlayers = mGameSettings->ruleSetInfo.ruleSetType == ppvs::Rules::ENDLESS ? 1 : ui->PlayersSpinBox->value();
	// With no human, the computer players pick their own characters and rematch on their own.
	const int playerOne = ui->PlayerOneComboBox->currentIndex();
	const int opponents = ui->OpponentsComboBox->currentIndex();
	mGameSettings->numHumans = playerOne == 0 ? 1 : 0;
	mGameSettings->startWithCharacterSelect = mGameSettings->numHumans > 0;
	mGameSettings->useCpuPlayers = true;
	mGameSettings->cpuLevels.assign(size_t(std::max(mGameSettings->ruleSetInfo.numPlayers, 1)), opponents);
	if (playerOne > 0)
		mGameSettings->cpuLevels[0] = playerOne - 1;

	Settings& settings = pvsApp->settings();
	settings.setInteger("offline", "playerone", playerOne);
	settings.setInteger("offline", "opponents", opponents);

	accept();
}

void OfflineDialog::on_CancelButton_clicked()
{
	reject();
}

void OfflineDialog::on_ColorsCheckBox_toggled(bool checked) const
{
	ui->ColorsSpinBox->setEnabled(checked);
}
