#include "gameaudio.h"
#include "common.h"
#include <alib/audiolib.h>
#include <alib/stream.h>

GameAudio::GameAudio(QObject* parent)
	: QObject(parent)
{
	init();
}

GameAudio::~GameAudio()
{
	// Cached streams stop through the device, so they go first. The device is shared with the
	// music players (reference counted); deleting it here left alib::device dangling for them.
	sampleCache.clear();
	audioDevice = nullptr;
	alib::close();
}

// false is okay
bool GameAudio::test(const QString& path)
{
	if(sampleCache.contains(path)) {
		return false;
	} else {
		alib::Stream stm(path.toUtf8().data());
		if (stm.error()) {
			return true;
		}
		sampleCache.insert(path,stm);
		return false;
	}
}

void GameAudio::play(const QString& path)
{
	if (sampleCache.contains(path)) {
		audioDevice->play(sampleCache[path]);
	} else {
		alib::Stream stm(path.toUtf8().data());
		sampleCache.insert(path, stm);
		audioDevice->play(stm);
	}
}

void GameAudio::init()
{
	audioDevice = alib::open();
}
