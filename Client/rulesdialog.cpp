#include "rulesdialog.h"
#include "formatmessage.h"

#include <QCoreApplication>
#include <QMessageBox>

QMessageBox* showRulesDialog(QWidget* parent, const ppvs::RuleSetInfo& rs)
{
	// The translator looks this up by its disambiguation, so the context does not matter.
	const QString ruleStr = formatMessage(
		QCoreApplication::translate("MainWindow",
			"Margin Time: %i\nTarget Point: %i\nRequired Chain: %i\n"
			"Initial Fever Count: %i\nFever Power: %i\nPuyo To Clear: %i\n"
			"Quick Drop: %i\nNumber of players: %i\nChoose colors: %i",
			"Messages:ReviewRules"),
		{ QString::number(rs.marginTime), QString::number(rs.targetPoint), QString::number(rs.requiredChain),
			QString::number(rs.initialFeverCount), QString::number(rs.feverPower), QString::number(rs.puyoToClear),
			QString::number(rs.quickDrop), QString::number(rs.numPlayers), QString::number(rs.colors) });

	auto* box = new QMessageBox(parent);
	box->setAttribute(Qt::WA_DeleteOnClose);
	box->setTextFormat(Qt::PlainText);
	box->setText(ruleStr);
	box->setWindowTitle(QStringLiteral("Rules"));
	box->show();
	return box;
}
