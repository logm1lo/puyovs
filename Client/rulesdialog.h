#pragma once

#include "../Puyolib/GameSettings.h" // ppvs::RuleSetInfo

class QMessageBox;
class QWidget;

// Shows the rules of a match in a non-modal message box owned by parent, which deletes it when it
// closes. The text comes from the language pack, so the box shows it as plain text.
QMessageBox* showRulesDialog(QWidget* parent, const ppvs::RuleSetInfo& rs);
