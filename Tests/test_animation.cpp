// animation.xml / ready.xml from character and background packs (file-parser-findings 5, 6, 8).
// Each case writes a script into its own folder, loads it with Animation::init() and plays it
// for 200 frames. The old TinyXML loader crashed, recursed forever or hung on these, or opened
// files outside the pack.
//
// usage: test_animation <Assets dir> [case]   (no case: run all)

#include "check.h"
#include "stub_frontend.h"

#include "../Puyolib/Animation.h"
#include "../Puyolib/AssetBundle.h"
#include "../Puyolib/AssetPath.h"
#include "../Puyolib/FrameClock.h"
#include "../Puyolib/global.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <list>
#include <map>
#include <vector>
#include <set>
#include <string>

namespace fs = std::filesystem;

static fs::path gRoot;
static std::string gAssets;

struct Run {
	StubFrontend front;
	ppvs::GameData data;
	ppvs::Animation anim;
	fs::path folder;
};

static void writeBytes(const fs::path& p, const std::string& bytes)
{
	std::ofstream f(p, std::ios::binary | std::ios::trunc);
	f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

static void play(Run& r, const std::string& name, const std::string& xml, const std::string& animation = "go")
{
	r.folder = gRoot / name / "Animation";
	fs::create_directories(r.folder);
	writeBytes(r.folder / "animation.xml", xml);
	r.data.front = &r.front;
	r.data.playSounds = true;
	r.data.windowFocus = true;
	r.anim.init(&r.data, ppvs::PosVectorFloat(320, 240), 1.f, r.folder.string() + "/", "animation.xml", 120);
	r.anim.prepareAnimation(animation);
	for (int i = 0; i < 200; ++i) {
		r.anim.playAnimation();
		r.anim.draw();
	}
}

// Every path handed to the frontend must stay inside the pack folder.
static bool allInside(const Run& r)
{
	const fs::path base = fs::weakly_canonical(r.folder);
	for (const std::string& p : r.front.requested) {
		const fs::path full = fs::weakly_canonical(fs::path(p));
		auto [b, f] = std::mismatch(base.begin(), base.end(), full.begin(), full.end());
		if (b != base.end()) {
			std::fprintf(stderr, "  outside the pack: %s\n", p.c_str());
			return false;
		}
	}
	return true;
}

// The old loader asked for each image twice; compare distinct paths.
static std::size_t distinctRequests(const Run& r)
{
	std::set<std::string> u(r.front.requested.begin(), r.front.requested.end());
	return u.size();
}

static const char* kHead = "<animations><init>"
						   "<sprite name=\"a\"><image>a.png</image></sprite>";

static std::map<std::string, std::function<void()>> cases()
{
	std::map<std::string, std::function<void()>> c;

	c["comment_in_event"] = [] {
		Run r;
		play(r, "comment_in_event", std::string(kHead) + "</init><go><event start=\"0\"><!-- x --><position name=\"a\" x=\"1\" y=\"1\" duration=\"5\"/></event></go></animations>");
		CHECK(r.front.draws > 0);
	};
	c["empty_image"] = [] {
		Run r;
		play(r, "empty_image", "<animations><init><sprite name=\"a\"><image/></sprite></init><go/></animations>");
		CHECK(r.front.requested.empty());
	};
	c["unknown_sound"] = [] {
		Run r;
		play(r, "unknown_sound", std::string(kHead) + "</init><go><event start=\"0\"><playSound name=\"nope\"/></event></go></animations>");
		CHECK(r.front.draws > 0);
	};
	c["bind_undefined_parent"] = [] {
		Run r;
		play(r, "bind_undefined_parent", std::string(kHead) + "<sprite name=\"b\"><image>b.png</image><bind parent=\"ghost\" x=\"0\" y=\"0\"/></sprite></init><go/></animations>");
		CHECK(r.front.draws > 0);
	};
	c["before_undefined"] = [] {
		Run r;
		play(r, "before_undefined", std::string(kHead) + "<sprite name=\"b\" before=\"ghost\"><image>b.png</image></sprite></init><go/></animations>");
		CHECK(r.front.draws > 0);
	};
	c["self_bind"] = [] {
		Run r;
		play(r, "self_bind", std::string(kHead) + "<sprite name=\"b\"><image>b.png</image><bind parent=\"a\" x=\"1\" y=\"1\"/><bind parent=\"b\" x=\"1\" y=\"1\"/></sprite></init><go/></animations>");
		CHECK(r.front.draws > 0);
	};
	c["bind_cycle"] = [] {
		Run r;
		play(r, "bind_cycle", std::string(kHead) + "<sprite name=\"b\"><image>b.png</image><bind parent=\"a\" x=\"1\" y=\"1\"/></sprite>"
														 "<sprite name=\"a\"><bind parent=\"b\" x=\"1\" y=\"1\"/></sprite></init><go/></animations>");
		CHECK(r.front.draws > 0);
	};
	c["path_traversal"] = [] {
		Run r;
		writeBytes(gRoot / "secret.png", "x");
		play(r, "path_traversal", "<animations><init>"
								  "<sprite name=\"a\"><image>../../secret.png</image></sprite>"
								  "<sprite name=\"b\"><image>sub/../../../secret.png</image></sprite>"
								  "<sprite name=\"c\"><image>/etc/passwd</image></sprite>"
								  "<sprite name=\"d\"><image>C:\\Windows\\win.ini</image></sprite>"
								  "<sprite name=\"e\"><image>..\\..\\secret.png</image></sprite>"
								  "<sound name=\"s\"><file>../../secret.wav</file></sound>"
								  "<sprite name=\"ok\"><image>ok.png</image></sprite>"
								  "</init><go/></animations>");
		CHECK(allInside(r));
		CHECK(distinctRequests(r) == 1);
	};
	c["symlink_out"] = [] {
		Run r;
		const fs::path outside = gRoot / "outside";
		fs::create_directories(outside);
		writeBytes(outside / "x.png", "x");
		fs::create_directories(gRoot / "symlink_out" / "Animation");
		std::error_code ec;
		fs::create_directory_symlink(outside, gRoot / "symlink_out" / "Animation" / "link", ec);
		play(r, "symlink_out", "<animations><init><sprite name=\"a\"><image>link/x.png</image></sprite></init><go/></animations>");
		CHECK(allInside(r));
	};
	c["ignore_case"] = [] {
		// Packs made on Windows: "Field.PNG" for field.png, "voice" for Voice.
		const fs::path base = gRoot / "case";
		const std::string b = base.string() + "/";
		fs::create_directories(base / "User" / "Characters" / "Amitie" / "voice");
		writeBytes(base / "User" / "Characters" / "Amitie" / "Field.PNG", "x");
		writeBytes(base / "User" / "Characters" / "Amitie" / "voice" / "Chain1.WAV", "x");
		// On a case-insensitive filesystem (Windows, macOS) the name as typed already opens the
		// file, so it comes back unchanged; elsewhere it is rewritten to the name on disk.
		const bool caseInsensitive = fs::exists(base / "User" / "Characters" / "Amitie" / "FIELD.png");
		if (caseInsensitive) {
			CHECK(ppvs::findIgnoringCase(b, b + "./User/Characters/Amitie/field.png") == b + "./User/Characters/Amitie/field.png");
			CHECK(ppvs::findIgnoringCase(b, b + "./User/Characters/amitie/Voice/chain1.wav") == b + "./User/Characters/amitie/Voice/chain1.wav");
		} else {
			CHECK(ppvs::findIgnoringCase(b, b + "./User/Characters/Amitie/field.png") == b + "User/Characters/Amitie/Field.PNG");
			CHECK(ppvs::findIgnoringCase(b, b + "./User/Characters/amitie/Voice/chain1.wav") == b + "User/Characters/Amitie/voice/Chain1.WAV");
		}
		// Nothing matches, or the path is not under the base: unchanged.
		CHECK(ppvs::findIgnoringCase(b, b + "./User/Characters/Amitie/icon.png") == b + "./User/Characters/Amitie/icon.png");
		CHECK(ppvs::findIgnoringCase(b, "/etc/passwd") == "/etc/passwd");
		CHECK(ppvs::findIgnoringCase(b, b + "../case/User/characters/Amitie/Field.PNG") == b + "../case/User/characters/Amitie/Field.PNG");
		// An exact name wins over a case variant.
		writeBytes(base / "User" / "Characters" / "Amitie" / "field.png", "y");
		CHECK(ppvs::findIgnoringCase(b, b + "./User/Characters/Amitie/field.png") == b + "./User/Characters/Amitie/field.png");
		// A symlinked folder that leads out of the base is not followed.
		const fs::path outside = gRoot / "case_outside";
		fs::create_directories(outside);
		writeBytes(outside / "Select.png", "x");
		std::error_code ec;
		fs::create_directory_symlink(outside, base / "User" / "Characters" / "Evil", ec);
		if (!ec) {
			const std::string request = b + "./User/Characters/evil/select.png";
			CHECK(ppvs::findIgnoringCase(b, request) == request);
		}
	};
	c["deep_nesting"] = [] {
		Run r;
		std::string xml = "<animations><init>";
		for (int i = 0; i < 200000; ++i)
			xml += "<a>";
		play(r, "deep_nesting", xml);
		CHECK(r.front.requested.empty());
	};
	c["utf8_lead_at_end"] = [] {
		// A UTF-8 document whose text ends in a 3-byte lead (0xEF) plus one byte. TinyXML 2.6.2
		// read past the end of its buffer here (ASan heap-buffer-overflow in ReadText); the same
		// input class is behind CVE-2021-42260 (Stamp() loop).
		Run r;
		play(r, "utf8_lead_at_end", std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?><animations>\xEFx"));
		CHECK(r.front.requested.empty());
	};
	c["entities"] = [] {
		Run r;
		play(r, "entities", "<?xml version=\"1.0\"?><!DOCTYPE a [<!ENTITY x \"xxxxxxxxxx\"><!ENTITY y \"&x;&x;&x;&x;&x;&x;&x;&x;&x;&x;\">]>"
							"<animations><init><sprite name=\"&y;\"><image>a.png</image></sprite></init><go/></animations>");
		CHECK(r.front.requested.empty());
	};
	c["bad_numbers"] = [] {
		Run r;
		play(r, "bad_numbers", std::string(kHead) + "<path name=\"p\"><node x=\"0\" y=\"0\"/><node x=\"0\" y=\"0\"/></path></init><go>"
														"<event start=\"-2147483648\"><transparency name=\"a\" duration=\"2147483647\" type=\"exponential\" alpha=\"0\" startVal=\"0\" endVal=\"1\"/></event>"
														"<event start=\"0\"><scaleX name=\"a\" duration=\"0\" type=\"linear\" startVal=\"1e300\" endVal=\"1e308\"/>"
														"<move name=\"a\" path=\"p\" duration=\"10\" type=\"linear\" startVal=\"0\" endVal=\"2\"/>"
														"<color name=\"a\" rgb=\"#zz\" duration=\"10\" type=\"linear\" startVal=\"0\" endVal=\"1\"/>"
														"<loop t=\"2147483647\"/></event></go></animations>");
		CHECK(r.front.draws > 0);
	};
	c["huge_rect"] = [] {
		// Found by fuzz_animation_xml: an int clamped to INT_MAX became 2^31 as a float, and
		// setRect() converted it back to int (undefined behaviour).
		Run r;
		play(r, "huge_rect", "<animations><init><sprite name=\"a\"><image>a.png</image>"
							 "<rect x=\"0\" y=\"-99999999999\" width=\"64\" height=\"999999999999964\"/>"
							 "<center x=\"99999999999\" y=\"32\"/></sprite></init>"
							 "<go><event start=\"0\"><rect name=\"a\" x=\"2147483647\" y=\"0\" width=\"1\" height=\"1\"/></event></go></animations>");
		CHECK(r.front.draws > 0);
	};
	c["latin1_comment"] = [] {
		Run r;
		play(r, "latin1_comment", std::string(kHead) + "</init><!-- caf\xE9 --><go><event start=\"0\"><position name=\"a\" x=\"1\" y=\"1\"/></event></go></animations>");
		CHECK(distinctRequests(r) == 1);
	};
	c["ready_xml"] = [] {
		// The shipped Forest ready.xml still loads and plays the same way.
		std::ifstream in(gAssets + "/User/Backgrounds/Forest/Animation/ready.xml", std::ios::binary);
		const std::string xml((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		CHECK(!xml.empty());
		Run r;
		play(r, "ready_xml", xml, "readygo");
		CHECK(distinctRequests(r) == 4);
		CHECK(r.front.draws > 0);
		long long plays = 0;
		for (const auto& s : r.front.sounds)
			plays += s->plays;
		CHECK(plays == 2);
	};
	c["settings_names"] = [] {
		// Settings.json folder names are pasted into asset paths (file-parser-findings 8).
		ppvs::GameAssetSettings gs;
		gs.baseAssetDir = "/base/";
		gs.background = "../../../../home/user";
		gs.puyo = "..";
		gs.sfx = "C:\\x";
		gs.characterSetup[ppvs::ARLE] = "../../etc";
		gs.language = "../../x";
		ppvs::TokenFnTranslator t(&gs);
		const std::string bg = t.token2fn(ppvs::AnimationToken::bg);
		const std::string ch = t.token2fn(ppvs::AnimationToken::characterPack, ppvs::ARLE);
		const std::string sfx = t.token2fn(ppvs::SoundEffectToken::chain1);
		CHECK(bg.find("..") == std::string::npos);
		CHECK(bg.find("Forest") != std::string::npos);
		CHECK(ch.find("..") == std::string::npos);
		CHECK(sfx.find("Default") != std::string::npos);
		CHECK(sfx.find(':') == std::string::npos);
		// %lang is not used by any asset path yet; it must not let a folder name escape either.
		const std::string lang = t.token2fn(std::string("%lang/a.png"));
		CHECK(lang.find("..") == std::string::npos);
		CHECK(lang == "EN/a.png");

		CHECK(ppvs::isSafeFolderName("Forest"));
		CHECK(ppvs::isSafeFolderName("Puyo Puyo 20th"));
		CHECK(!ppvs::isSafeFolderName(""));
		CHECK(!ppvs::isSafeFolderName("."));
		CHECK(!ppvs::isSafeFolderName(".."));
		CHECK(!ppvs::isSafeFolderName("a/b"));
		CHECK(!ppvs::isSafeFolderName("a\\b"));
		CHECK(ppvs::isSafeAssetName("sub/a.png"));
		CHECK(!ppvs::isSafeAssetName("sub/../a.png"));
		CHECK(!ppvs::isSafeAssetName("\\\\server\\share\\a.png"));
		CHECK(!ppvs::isSafeAssetName("a.png:stream"));

		// Character folders picked automatically for empty slots (fresh profiles).
		const std::vector<std::string> pp20 = { "[PP20] Ms. Accord", "[PP20] Amitie", "[PP20] Onion Pixy",
			"[PP20] Yu & Rei", "[PP20] Draco Centauros" };
		CHECK(ppvs::defaultCharacterFolder(ppvs::AMITIE, pp20) == "[PP20] Amitie");
		CHECK(ppvs::defaultCharacterFolder(ppvs::ACCORD, pp20) == "[PP20] Ms. Accord");
		CHECK(ppvs::defaultCharacterFolder(ppvs::YU_REI, pp20) == "[PP20] Yu & Rei");
		CHECK(ppvs::defaultCharacterFolder(ppvs::DRACO, pp20) == "[PP20] Draco Centauros");
		CHECK(ppvs::defaultCharacterFolder(ppvs::OSHARE_BONES, pp20).empty());
		CHECK(ppvs::defaultCharacterFolder(ppvs::AMITIE, { "[PP20] Amitie", "amitie" }) == "amitie");
		CHECK(ppvs::defaultCharacterFolder(ppvs::AMITIE, { "[PP20] Amitie", "[Fan] Amitie" }) == "[Fan] Amitie");
		CHECK(ppvs::defaultCharacterFolder(ppvs::AMITIE, { "../Amitie", "[x/y] Amitie", "[PP20 Amitie" }).empty());
		CHECK(ppvs::defaultCharacterFolder(ppvs::AMITIE, {}).empty());
		CHECK(ppvs::defaultCharacterFolder(static_cast<ppvs::PuyoCharacter>(99), pp20).empty());

		// Colour key frames (rgb attribute from character packs).
		unsigned int rgb[6] = {};
		CHECK(ppvs::parseColorPair("#FF8000#00ff7f", rgb));
		CHECK(rgb[0] == 255 && rgb[1] == 128 && rgb[2] == 0 && rgb[3] == 0 && rgb[4] == 255 && rgb[5] == 127);
		CHECK(!ppvs::parseColorPair("", rgb));
		CHECK(!ppvs::parseColorPair("#FF8000", rgb));
		CHECK(!ppvs::parseColorPair("#FF8000#00FF7F0", rgb));
		CHECK(!ppvs::parseColorPair("#FF8000#00FF7", rgb));
		CHECK(!ppvs::parseColorPair("#GG8000#00FF7F", rgb));
		CHECK(!ppvs::parseColorPair("# F8000#00FF7F", rgb));
		CHECK(!ppvs::parseColorPair("#-F8000#00FF7F", rgb));
		CHECK(!ppvs::parseColorPair("#FF8000 00FF7F", rgb));
		std::string withNul = "#FF8000#00FF7F";
		withNul[3] = '\0';
		CHECK(!ppvs::parseColorPair(withNul, rgb));

		// toInt (single digits from built-in patterns).
		CHECK(ppvs::toInt("0") == 0 && ppvs::toInt("5") == 5 && ppvs::toInt("9") == 9);
		CHECK(ppvs::toInt("") == 0 && ppvs::toInt("x") == 0 && ppvs::toInt("-") == 0);

		// Lower (the blend attribute from animation.xml): ASCII is lowered, other bytes kept.
		CHECK(ppvs::Lower("ADD") == "add");
		CHECK(ppvs::Lower("Mul\xc3\x89\xff\x80") == "mul\xc3\x89\xff\x80");
	};
	c["list_utf8_names"] = [] {
		// Pack folders named outside the ANSI code page. On Windows path::string() threw
		// std::system_error for these (uncaught), and a narrow base path was read in the ANSI code
		// page. PuyoVS.exe's manifest sets the UTF-8 code page, the test binaries have none.
		const std::string baseU8 = ppvs::utf8FromPath(gRoot) + "/\xc3\xb1_\xe3\x83\x86\xe3\x82\xb9\xe3\x83\x88/";
		const std::string character = "[PP20] \xe3\x82\xa2\xe3\x83\x9f\xe3\x83\x86\xe3\x82\xa3";
		const std::string background = "For\xc3\xaat";
		const std::string sounds = "\xe9\x9f\xb3";
		const std::string puyo = "\xe3\x81\xb7\xe3\x82\x88";
		fs::create_directories(ppvs::pathFromUtf8(baseU8 + "User/Characters/" + character));
		fs::create_directories(ppvs::pathFromUtf8(baseU8 + "User/Backgrounds/" + background));
		fs::create_directories(ppvs::pathFromUtf8(baseU8 + "User/Sounds/" + sounds));
		fs::create_directories(ppvs::pathFromUtf8(baseU8 + "User/Puyo"));
		writeBytes(ppvs::pathFromUtf8(baseU8 + "User/Puyo/" + puyo + ".png"), "x");

		ppvs::GameAssetSettings gs;
		gs.baseAssetDir = baseU8;
		ppvs::FolderAssetBundle bundle(nullptr, &gs);
		CHECK(bundle.listCharacterSkins() == std::list<std::string> { character });
		CHECK(bundle.listBackgrounds() == std::list<std::string> { background });
		CHECK(bundle.listSfx() == std::list<std::string> { sounds });
		CHECK(bundle.listPuyoSkins() == std::list<std::string> { puyo });
		// A missing folder gives an empty list, not an exception.
		gs.baseAssetDir = baseU8 + "missing/";
		ppvs::FolderAssetBundle empty(nullptr, &gs);
		CHECK(empty.listCharacterSkins().empty());
	};
	c["frame_clock"] = [] {
		using ppvs::FrameClock;
		const std::uint32_t step = FrameClock::kStepMs;
		{
			// Across the 32-bit wrap of timeGetTime() (49.7 days of uptime on Windows). The old
			// GameWidgetGL loop kept its next-frame time in 64 bits, so after the wrap `now` was
			// always smaller and the game stopped advancing.
			FrameClock fc;
			std::uint32_t now = 0xFFFFFFE0u;
			fc.start(now);
			CHECK(fc.framesDue(now) == 0);
			int ran = 0;
			for (int i = 0; i < 10; ++i) {
				now += step; // wraps to 0x00000000 on the second step
				ran += static_cast<int>(fc.framesDue(now));
			}
			CHECK(ran == 10);
			CHECK(fc.framesDue(now) == 0);
			CHECK(fc.framesDue(now + step) == 1);
		}
		{
			// A short stall is caught up in one call, then pacing goes on as before. A frame due
			// exactly now runs on the next call, as in the old loop (`while (now > next)`).
			FrameClock fc;
			fc.start(1000);
			CHECK(fc.framesDue(1000 + 10 * step) == 9);
			CHECK(fc.framesDue(1000 + 10 * step) == 1);
			CHECK(fc.framesDue(1000 + 11 * step - 1) == 0);
			CHECK(fc.framesDue(1000 + 11 * step) == 1);
		}
		{
			// A long stall (an hour) runs at most kMaxFrames, then the backlog is dropped.
			FrameClock fc;
			fc.start(5000);
			const std::uint32_t later = 5000 + 3600u * 1000u;
			CHECK(fc.framesDue(later) == FrameClock::kMaxFrames);
			CHECK(fc.framesDue(later) == 0);
			CHECK(fc.framesDue(later + step) == 1);
		}
	};
	return c;
}

int main(int argc, char** argv)
{
	if (argc < 2) {
		std::fprintf(stderr, "usage: %s <Assets dir> [case]\n", argv[0]);
		return 2;
	}
	gAssets = argv[1];
	gRoot = fs::temp_directory_path() / ("pvs_test_animation_" + std::to_string(std::hash<std::string>()(argc > 2 ? argv[2] : "all")));
	std::error_code ec;
	fs::remove_all(gRoot, ec);
	fs::create_directories(gRoot);

	auto all = cases();
	for (auto& [name, fn] : all) {
		if (argc > 2 && name != argv[2])
			continue;
		std::fprintf(stderr, "case %s\n", name.c_str());
		fn();
	}
	fs::remove_all(gRoot, ec);
	TEST_MAIN_END();
}
