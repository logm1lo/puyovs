// Fuzzes animation.xml handling: the QXmlStreamReader loader, then Animation playing the result
// (sprites, binds, paths, easing curves) for a few seconds of frames against a stub frontend.

#include "../Puyolib/Animation.h"
#include "../Puyolib/global.h"
#include "../Tests/stub_frontend.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

static std::string packFolder()
{
	// Asset names are resolved against a real folder; it stays empty, so nothing is read.
	static const std::string folder = [] {
		const auto dir = std::filesystem::temp_directory_path() / "pvs_fuzz_animation" / "Animation";
		std::filesystem::create_directories(dir);
		return dir.string() + "/";
	}();
	return folder;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	StubFrontend front;
	ppvs::GameData game;
	game.front = &front;
	game.playSounds = true;
	game.windowFocus = true;

	ppvs::ScriptElement script;
	const bool parsed = ppvs::parseAnimationScript(reinterpret_cast<const char*>(data), size, script);

	ppvs::Animation anim;
	anim.initFromData(&game, ppvs::PosVectorFloat(320, 240), 1.f, packFolder(), reinterpret_cast<const char*>(data), size, 120);

	// Play every animation the script defines (up to 4), 150 frames each.
	int played = 0;
	if (parsed) {
		for (const ppvs::ScriptElement& child : script.children) {
			if (child.name == "init" || played == 4)
				continue;
			++played;
			anim.prepareAnimation(child.name);
			for (int i = 0; i < 150; ++i) {
				anim.playAnimation();
				anim.draw();
			}
		}
	}
	return 0;
}
