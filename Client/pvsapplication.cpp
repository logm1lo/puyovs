#include "pvsapplication.h"
#include "common.h"
#include "paths.h"
#ifdef Q_OS_ANDROID
#include "assetcopy.h"
#include "version.h"
#endif
#include "musicplayer.h"
#include "playlist.h"
#include "../Puyolib/AssetManager.h"
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <alib/audiolib.h>

PVSApplication* pvsApp = nullptr;

struct PVSApplication::Priv {
	Settings* settings;
	// Opened once and deliberately never closed: this reference keeps the device (and its volume
	// settings) alive for the whole program, between games and music tracks.
	alib::Device* device = nullptr;

	Playlist normalPlaylist, feverPlaylist;
	MusicPlayer normalPlayer, feverPlayer;

	Priv()
		: normalPlaylist(userPath("User/Music/Normal.m3u"))
		, feverPlaylist(userPath("User/Music/Fever.m3u"))
		, normalPlayer(normalPlaylist)
		, feverPlayer(feverPlaylist)
	{
		normalPlaylist.discover(userPath("User/Music/Normal"));
		feverPlaylist.discover(userPath("User/Music/Fever"));
	}
};

PVSApplication::PVSApplication(int& argc, char** argv)
	: QApplication(argc, argv)
	, p(nullptr)
{
	// Folders first: everything below, the playlists included, reads and writes through them.
	const PathInputs inputs = currentPathInputs();
	const AppPaths paths = resolvePaths(inputs);
	setAppPaths(paths);
	if (!ensureDataRoot(paths.data, !paths.portable))
		qWarning() << "Could not create the data folder" << paths.data;
#ifdef Q_OS_ANDROID
	// Keep the game's pictures and sounds out of the gallery and music apps, and copy the game
	// data out of the APK (once per version).
	if (!writeNoMediaMarker(paths.data))
		qWarning() << "Could not write .nomedia in" << paths.data;
	{
		QString error;
		if (syncBundledAssets(QStringLiteral("assets:/Assets"), paths.assets, QStringLiteral(PUYOVS_VERSION_STR), &error)
			== AssetCopyResult::Failed)
			qWarning() << "Could not copy the game data:" << error;
	}
#endif
	if (!QDir::setCurrent(paths.assets))
		qWarning() << "Game data folder not found:" << paths.assets;

	// A portable folder that has no Settings.json yet takes the per-user one once, so a setup
	// that used to keep its settings there (they always went to the per-user folder) keeps them.
	const QString settingsFile = paths.data + QStringLiteral("/Settings.json");
	const QString standardSettings = QDir::cleanPath(inputs.standardDataDir) + QStringLiteral("/Settings.json");
	if (paths.portable && !QFileInfo::exists(settingsFile) && QFileInfo(standardSettings).isFile()
		&& QDir::cleanPath(standardSettings) != QDir::cleanPath(settingsFile)) {
		if (QFile::copy(standardSettings, settingsFile))
			QFile::setPermissions(settingsFile, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
	}

	p = new Priv;
	p->settings = new Settings(this);

	pvsApp = this;

	p->device = alib::open();
	reloadSettings();
	connect(p->settings, &Settings::saved, this, &PVSApplication::reloadSettings);
}

PVSApplication::~PVSApplication()
{
}

Settings& PVSApplication::settings() const
{
	return *p->settings;
}

void PVSApplication::setMusicMode(PVSApplication::MusicMode mode, bool advance) const
{
	if (!p->settings->boolean("launcher", "enablemusic", true)) {
		p->normalPlayer.stop();
		p->feverPlayer.stop();
		return;
	}

	switch (mode) {
	case MusicMode::MusicOff:
		p->normalPlayer.stop();
		p->feverPlayer.stop();
		break;
	case MusicMode::MusicPause:
		p->normalPlayer.pause();
		p->feverPlayer.pause();
		break;
	case MusicMode::MusicNormal:
		if (advance) {
			if (p->settings->boolean("music", "looponce", true)) {
				if (p->normalPlayer.numberOfTimesLooped() > 0)
					p->normalPlayer.next();
				else
					p->normalPlayer.resume();
			} else
				p->normalPlayer.next();
		} else
			p->normalPlayer.resume();

		p->feverPlayer.stop();
		break;
	case MusicMode::MusicFever:
		p->normalPlayer.pause();

		if (advance)
			p->feverPlayer.next();
		else
			p->feverPlayer.resume();
		break;
	}

	if (p->normalPlaylist.isEmpty())
		p->normalPlayer.stop();
	if (p->feverPlaylist.isEmpty())
		p->feverPlayer.stop();
}

void PVSApplication::setMusicVolume(float volume, bool fever) const
{
	if (!fever)
		p->normalPlayer.setVolume(volume);
	else
		p->feverPlayer.setVolume(volume);
}

MusicPlayer& PVSApplication::musicPlayer() const
{
	return p->normalPlayer;
}

MusicPlayer& PVSApplication::feverMusicPlayer() const
{
	return p->feverPlayer;
}

Playlist& PVSApplication::playlist() const
{
	return p->normalPlaylist;
}

Playlist& PVSApplication::feverPlaylist() const
{
	return p->feverPlaylist;
}

void PVSApplication::reloadSettings() const
{
	if (!p->settings->boolean("launcher", "enablemusic", true))
		setMusicMode(MusicMode::MusicOff);

	if (p->settings->integer("music", "loopmode", 0) == 0)
		p->normalPlayer.setLoopMode(MusicPlayer::LoopMode::LoopSingle);
	else
		p->normalPlayer.setLoopMode(MusicPlayer::LoopMode::LoopAll);

	// Runs after every settings save; only the volumes change, the device stays open once.
	const int soundVolume = int(qBound(qint64(0), p->settings->integer("music", "soundvolume", 100), qint64(100)));
	const int musicVolume = int(qBound(qint64(0), p->settings->integer("music", "musicvolume", 100), qint64(100)));
	p->device->setSoundVolume(soundVolume / 100.0f);
	p->device->setMusicVolume(musicVolume / 100.0f);
}
