// Regression tests for parsing of game messages received from other players.

#include "../Puyolib/NetMessage.h"
#include "../Puyolib/global.h"
#include "../Puyolib/RNG/PuyoRng.h"
#include "check.h"

#include <memory>

#include <string>

using namespace ppvs::net;

static void testParseInt()
{
	int v = 0;
	CHECK(parseInt("42", v) && v == 42);
	CHECK(parseInt(" -7 ", v) && v == -7);
	CHECK(parseInt("+3", v) && v == 3);
	CHECK(parseInt("4294967295", v) && v == -1); // unsigned seeds wrap like sscanf("%i")
	CHECK(!parseInt("", v));
	CHECK(!parseInt("-", v));
	CHECK(!parseInt("12a", v));
	CHECK(!parseInt("0x10", v));
	CHECK(!parseInt("99999999999", v));
	CHECK(!parseInt("4294967296", v));
}

static void testSplit()
{
	CHECK(splitFields("a|b|c").size() == 3);
	CHECK(splitFields("").size() == 1);
	CHECK(splitFields("a|", '|').size() == 2);
	std::string many(1000, '|');
	CHECK(splitFields(many, '|', 10).size() == 10);
}

static std::string spectate(const std::string& normal, const std::string& fever, const std::string& rest)
{
	return "spectate|10|" + normal + " |0|" + fever + " |" + rest;
}

static void testSpectate()
{
	SpectateUpdate u;
	// Layout produced by Game::sendUpdate(): 15 values after "spectate".
	CHECK(parseSpectate(spectate("1234560", "", "3|12345|2|7|4|0|1|5|0|0|0|"), u));
	CHECK(u.phase == 10);
	CHECK(u.normalField == "1234560");
	CHECK(u.feverField.empty());
	CHECK(u.feverCount == 3);
	CHECK(u.rngSeed == 12345);
	CHECK(u.rngCalled == 2);
	CHECK(u.turns == 7);
	CHECK(u.colors == 4);
	CHECK(u.chain == 1);
	CHECK(u.currentFeverChain == 5);

	// Old parser: sscanf("%s") into char[500]. A 600-character field overflowed the stack.
	CHECK(!parseSpectate(spectate(std::string(600, '1'), "", "0|0|0|0|4|0|0|0|0|0|0|"), u));
	// A field with anything but cell values is rejected.
	CHECK(!parseSpectate(spectate("12x", "", "0|0|0|0|4|0|0|0|0|0|0|"), u));
	// Unknown phase is rejected.
	CHECK(!parseSpectate("spectate|12345| |0| |0|0|0|0|4|0|0|0|0|0|0|", u));
	// Values that index arrays, drive loops or divide are clamped.
	CHECK(parseSpectate(spectate("", "", "99|0|2147483647|2147483647|0|0|-5|-5|0|0|-1|"), u));
	CHECK(u.feverCount == kMaxFeverCount);
	CHECK(u.rngCalled == kMaxRngReplay);
	CHECK(u.turns == kMaxRngReplay);
	CHECK(u.colors == kMinColors); // 0 colors used to divide by zero
	CHECK(u.chain == 0);
	CHECK(u.currentFeverChain == 0);
	CHECK(u.predictedChain == 0);
	// GQ and margin timer feed signed sums in updateTray(); keep them far from INT_MAX.
	CHECK(parseSpectate(spectate("", "", "0|0|0|0|4|2147483647|0|0|2147483647|2147483647|0|"), u));
	CHECK(u.marginTimer == kMaxMarginTimer);
	CHECK(u.normalGQ == kMaxGarbageQueue);
	CHECK(u.feverGQ == kMaxGarbageQueue);
	CHECK(parseSpectate(spectate("", "", "0|0|0|0|4|-5|0|0|-5|-5|0|"), u));
	CHECK(u.marginTimer == 0 && u.normalGQ == 0 && u.feverGQ == 0);
	// Not a spectate message at all.
	CHECK(!parseSpectate("spectat|10", u));
	CHECK(!parseSpectate(std::string(kMaxMessageLength + 1, '1'), u));
}

static void testSpice()
{
	int v = -1;
	CHECK(parseSpiceSelect("s|0", 's', v) && v == 0);
	CHECK(parseSpiceSelect("c|4", 'c', v) && v == 4);
	// Old parser wrote m_spice[5] out of bounds with these.
	CHECK(!parseSpiceSelect("s|5", 's', v));
	CHECK(!parseSpiceSelect("s|99", 's', v));
	CHECK(!parseSpiceSelect("s|-1", 's', v));
	CHECK(!parseSpiceSelect("s|", 's', v));
	CHECK(!parseSpiceSelect("c|1", 's', v));
}

static void testAcceptable()
{
	for (const char* ok : { "d", "o", "n", "l", "fo", "fe", "fc", "exit", "g|12", "s|2", "c|0", "q|1|2|3|4" }) {
		CHECK(isAcceptablePlayerMessage(ok));
	}
	CHECK(isAcceptablePlayerMessage("m|100|2|11|2|12|-1|-1|-1|-1|0|0|0|50|0|0|3|0"));
	CHECK(isAcceptablePlayerMessage("p|0|1|0|2|1|2|2|0|0|0|0|10|3|1200|2|0"));

	CHECK(!isAcceptablePlayerMessage(""));
	CHECK(!isAcceptablePlayerMessage("x"));
	CHECK(!isAcceptablePlayerMessage("zz|1"));
	CHECK(!isAcceptablePlayerMessage("s|99"));
	CHECK(!isAcceptablePlayerMessage("g|"));
	CHECK(!isAcceptablePlayerMessage("g|1|2"));
	CHECK(!isAcceptablePlayerMessage("q|1|2|3"));
	CHECK(!isAcceptablePlayerMessage("m|1|2|3"));
	CHECK(!isAcceptablePlayerMessage("m|100|2|11|2|12|-1|-1|-1|-1|0|0|0|50|0|0|3|zz"));
	// Colors outside 0..4 in a placement message.
	CHECK(!isAcceptablePlayerMessage("p|9|1|0|2|1|2|2|0|0|0|0|10|3|1200|2|0"));
	CHECK(!isAcceptablePlayerMessage("p|0|-1|0|2|1|2|2|0|0|0|0|10|3|1200|2|0"));
	CHECK(!isAcceptablePlayerMessage(std::string(kMaxMessageLength + 1, 'd')));
}

static void testPosition()
{
	// Positions from 'm', 'q' and 'p' messages were used raw: x * grid width and the q drop loop
	// (y--) overflowed int with values like these.
	const std::vector<std::string> f = { "m", "2147483647", "-2147483648", "-10", "5", "zz" };
	CHECK(positionField(f, 1) == kMaxNetPosition);
	CHECK(positionField(f, 2) == -kMaxNetPosition);
	CHECK(positionField(f, 3) == -10); // unused slots in a doublet
	CHECK(positionField(f, 4) == 5);
	CHECK(positionField(f, 5) == 0);
	CHECK(positionField(f, 9) == 0);
}

static void testCharacter()
{
	int c = -1;
	CHECK(parseCharacter("0", c) && c == 0);
	CHECK(parseCharacter("23", c) && c == 23);
	CHECK(!parseCharacter("24", c)); // chainBonusNormal[24][24] was indexed with this
	CHECK(!parseCharacter("-1", c));
	CHECK(!parseCharacter("255", c));
	CHECK(!parseCharacter("abc", c));
}

static void testSanitizeCharacter()
{
	// Settings.json "defaultcharacter" went straight into imgCharField[24] and friends.
	using ppvs::sanitizeCharacter;
	CHECK(sanitizeCharacter(0) == ppvs::ACCORD);
	CHECK(sanitizeCharacter(2) == ppvs::ARLE);
	CHECK(sanitizeCharacter(23) == static_cast<ppvs::PuyoCharacter>(23));
	CHECK(sanitizeCharacter(24) == ppvs::ARLE);
	CHECK(sanitizeCharacter(97) == ppvs::ARLE);
	CHECK(sanitizeCharacter(-1) == ppvs::ARLE);
	CHECK(sanitizeCharacter(1LL << 40) == ppvs::ARLE);
	CHECK(sanitizeCharacter(255, static_cast<ppvs::PuyoCharacter>(2)) == static_cast<ppvs::PuyoCharacter>(2));
}

static void testFileComponent()
{
	CHECK(sanitizeFileComponent("Arle_123") == "Arle_123");
	CHECK(sanitizeFileComponent("../../../.bashrc") == "__________bashrc");
	CHECK(sanitizeFileComponent("..") == "__");
	CHECK(sanitizeFileComponent("C:\\Windows") == "C__Windows");
	CHECK(sanitizeFileComponent("/etc/passwd") == "_etc_passwd");
	CHECK(sanitizeFileComponent("") == "player");
	CHECK(sanitizeFileComponent("con") == "con_");
	CHECK(sanitizeFileComponent("LPT1") == "LPT1_");
	CHECK(sanitizeFileComponent(std::string(100, 'a')).size() == 32);
	CHECK(sanitizeFileComponent("a\nb") == "a_b");
}

int main()
{
	testParseInt();
	testSplit();
	testSpectate();
	testSpice();
	testAcceptable();
	testPosition();
	testCharacter();
	testFileComponent();
	testSanitizeCharacter();
	{
		// Every new seed makes a randomizer; the legacy one leaked its Mersenne Twister (LSan
		// reports it at exit in the ASan build).
		for (const char* kind : { "legacy", "classic" }) {
			std::unique_ptr<PuyoRng> rng(makePuyoRng(kind, 12345, 0));
			CHECK(rng != nullptr);
			const Piece p = rng->next(4);
			CHECK(p == Red || p == Green || p == Blue || p == Yellow);
		}
	}
	TEST_MAIN_END();
}
