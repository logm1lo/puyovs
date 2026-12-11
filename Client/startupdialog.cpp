#include "startupdialog.h"
#include "ui_startupdialog.h"
#include "richtext.h"

namespace {

// The MOTD comes from the server as HTML. Keep only its text, escape it, and turn plain
// http(s) URLs back into links, so a server cannot inject markup or links to other schemes.

}

StartupDialog::StartupDialog(QString motd, QWidget* parent)
	: QDialog(parent)
	, ui(new Ui::StartupDialog)
{
	ui->setupUi(this);
	ui->textBrowser->setOpenExternalLinks(false);
	ui->textBrowser->setOpenLinks(false);
	ui->textBrowser->setHtml(sanitizeMotd(motd));
}

StartupDialog::~StartupDialog()
{
	delete ui;
}

void StartupDialog::on_LobbyButton_clicked()
{
	done(1);
}

void StartupDialog::on_TsuButton_clicked()
{
	done(2);
}

void StartupDialog::on_FeverButton_clicked()
{
	done(3);
}

void StartupDialog::on_textBrowser_anchorClicked(const QUrl& arg1)
{
	// Only open web links. Anything else (file:, smb:, custom handlers) is ignored.
	const QString scheme = arg1.scheme().toLower();
	if (arg1.isValid() && (scheme == QLatin1String("https") || scheme == QLatin1String("http")))
		QDesktopServices::openUrl(arg1);
}
