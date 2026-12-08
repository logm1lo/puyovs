#pragma once

#include "common.h"
#include <string>

namespace alib {

class Stream;
class Device;
extern Device* device;

// Reference counted: every open() needs one close(); the device is deleted on the last one.
Device* open();
void close();

class Device : NonCopyable {
	ALIB_DECLARE_PRIV;

public:
	Device();
	~Device();

	bool play(const Stream& stm);
	// Removes the stream from the mixer and frees its reader, under the mixer lock.
	void stop(Stream& stm);
	void setVolume(float volume);
	void setSoundVolume(float volume);
	void setMusicVolume(float volume);
};

}
