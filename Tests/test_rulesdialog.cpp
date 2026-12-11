// The rules dialog shows text from the language pack, so it must be plain text (the MainWindow
// copy rendered it as rich text) and must not leak (that copy had no parent).

#include "check.h"

#include "../Client/rulesdialog.h"

#include <QApplication>
#include <QMessageBox>
#include <QPointer>
#include <QWidget>

int main(int argc, char** argv)
{
	QApplication app(argc, argv);

	QWidget parent;
	ppvs::RuleSetInfo rs;
	rs.marginTime = 96;
	rs.targetPoint = 70;
	rs.requiredChain = 3;
	rs.numPlayers = 2;
	rs.colors = 4;

	QPointer<QMessageBox> box = showRulesDialog(&parent, rs);
	CHECK(box);
	if (box) {
		CHECK(box->textFormat() == Qt::PlainText);
		CHECK(box->parent() == &parent);
		CHECK(box->testAttribute(Qt::WA_DeleteOnClose));
		CHECK(box->text().contains(QStringLiteral("Margin Time: 96")));
		CHECK(box->text().contains(QStringLiteral("Target Point: 70")));
		CHECK(box->text().contains(QStringLiteral("Choose colors: 4")));

		// Closing it deletes it.
		box->close();
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		CHECK(box.isNull());
	}

	TEST_MAIN_END();
}
