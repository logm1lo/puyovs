// Translated strings come from user-installed JSON files and must never act as printf formats.

#include "../Client/formatmessage.h"
#include "check.h"

int main()
{
	CHECK(formatMessage("Player %s left.", { "Arle" }) == "Player Arle left.");
	CHECK(formatMessage("%s was set to player %i", { "Arle", "2" }) == "Arle was set to player 2");
	CHECK(formatMessage("100%% done", {}) == "100% done");
	// Hostile or broken translations: extra placeholders, %n, %x, %p, width specifiers.
	CHECK(formatMessage("%s %s %s %s", { "a" }) == "a   ");
	CHECK(formatMessage("%n%n%n", { "a" }) == "%n%n%n");
	CHECK(formatMessage("%x %p %08x", { "a" }) == "%x %p %08x");
	CHECK(formatMessage("trailing %", { "a" }) == "trailing %");
	// Arguments are inserted literally, even if they contain placeholders themselves.
	CHECK(formatMessage("%s and %s", { "%s", "b" }) == "%s and b");
	CHECK(formatMessage("%sに設定", { "アルル" }) == QString::fromUtf8("アルルに設定"));
	TEST_MAIN_END();
}
