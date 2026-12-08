// GameAudio shares the alib device with the music players. Destroying it must leave the device
// usable for them; it used to delete the device and leave alib::device dangling.

#include "../Client/gameaudio.h"
#include "check.h"

#include <alib/stream.h>
#include <string>

int main(int argc, char** argv)
{
	const std::string dataDir = argc > 1 ? argv[1] : ".";
	const std::string ogg = dataDir + "/loop_valid.ogg";

	alib::Device* music = alib::open(); // what MusicPlayer holds
	{
		GameAudio audio;
		audio.play(QString::fromStdString(ogg));
	}
	CHECK(alib::device == music);

	// What MusicPlayer does next: play and stop a track through the shared device. With the old
	// destructor this is a heap-use-after-free under ASan.
	{
		alib::Stream track(ogg.c_str());
		CHECK(!track.error());
		CHECK(music->play(track));
		track.stop();
	}
	alib::close();
	CHECK(alib::device == nullptr);
	TEST_MAIN_END();
}
