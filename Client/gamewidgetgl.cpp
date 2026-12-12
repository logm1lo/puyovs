#include <QApplication>
#include <QCloseEvent>
#include <QKeyEvent>
#include <QOpenGLContext>
#include <QOpenGLWidget>

#include <functional>

// Audiolib and Inputlib
#include <alib/audiolib.h>
#include <alib/stream.h>
#include <ilib/driver.h>
#include <ilib/inputevent.h>

// Puyolib hook-back
#include "../PVS_ENet/PVS_Client.h"
#include "../Puyolib/FrameClock.h"
#include "../Puyolib/Frontend.h"
#include "../Puyolib/Game.h"

#include "../Puyolib/global.h"

#include "chatwindow.h"
#include "common.h"
#include "frontendgl.h"
#include "gamewidgetgl.h"
#include "glextensions.h"
#include "glmanager.h"

namespace {

// State the renderer expects in each context it draws with. Called from initializeGL, since every
// game window has its own context (the objects in it are shared, the state is not).
void setupGLState()
{
	glEnable(GL_TEXTURE_2D);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_ALWAYS);

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0, 640, 480, 0, -100, 100);
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
}

}

// The game's drawing surface. Qt creates the context when the widget is first shown and calls
// initializeGL then; paintGL draws one frame at a time, requested with update(), and Qt shows it
// (the game does not swap buffers itself any more).
class GLWidget : public QOpenGLWidget {
public:
	explicit GLWidget(QWidget* parent, std::function<void()> onInit, std::function<void()> onPaint)
		: QOpenGLWidget(parent)
		, mOnInit(std::move(onInit))
		, mOnPaint(std::move(onPaint))
	{
	}

protected:
	void initializeGL() override
	{
		mOnInit();
	}

	void resizeGL(int, int) override
	{
		// Keep the game's 4:3 picture centred, with bars on the long side.
		const qreal scale = devicePixelRatioF();
		const int windowWidth = int(width() * scale);
		const int windowHeight = int(height() * scale);
		float w = float(windowWidth);
		float h = float(windowHeight);
		if (h / w > 0.75f)
			h = 0.75f * w;
		else
			w = h / 0.75f;
		// The old code also had a "snap to 640 x 480" step, but its condition (abs(height) < 32)
		// was never true for a visible window, so it is gone.
		mViewport = QRect((windowWidth - int(w)) / 2, (windowHeight - int(h)) / 2, int(w), int(h));
	}

	void paintGL() override
	{
		// Qt sets the viewport to the whole widget before each paintGL. Clear all of it, so the
		// bars beside the 4:3 picture are black, then draw into the picture.
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		glViewport(mViewport.x(), mViewport.y(), mViewport.width(), mViewport.height());
		mOnPaint();
	}

private:
	std::function<void()> mOnInit;
	std::function<void()> mOnPaint;
	QRect mViewport { 0, 0, 640, 480 };
};

struct GameWidgetGLPriv {
	GLWidget* gl;
	GLExtensions ext;
	GameAudio* audio;
	ppvs::AssetManager* am;
	ilib::Driver* inputDriver;
	ppvs::FeInput inputState;
	ppvs::FrameClock clock;
	bool ready;
};

GameWidgetGL::GameWidgetGL(ppvs::Game* game, NetChannelProxy* proxy, GameAudio* audio, ppvs::AssetManager* am, QWidget* parent)
	: GameWidget(game, proxy, parent)
	, d(new GameWidgetGLPriv)
{
	setAttribute(Qt::WA_DeleteOnClose);
	d->ready = false;
	d->audio = audio;
    // TODO: possibly should use a smart pointer with a move here instead
	d->am = am;
	d->inputDriver = ilib::getDriver();
	d->inputDriver->enableEvents();
	GlobalGLInit();
	memset(&d->inputState, 0, sizeof(ppvs::FeInput));

	d->gl = new GLWidget(
		this, [] { setupGLState(); },
		[this] {
			if (d->ready && mGame)
				mGame->renderGame();
		});

	setCentralWidget(d->gl);
	setFocusProxy(d->gl);
	d->gl->setFocusPolicy(Qt::StrongFocus);

	initialize();
}

// The window's own context once it has been shown, the shared offscreen one before that.
void GameWidgetGL::makeContextCurrent()
{
	if (d->gl->context())
		d->gl->makeCurrent();
	else
		glMan->makeOffscreenCurrent();
}

GameWidgetGL::~GameWidgetGL()
{
	if (!mGame->m_channelName.empty()) {
		// Before leaving the channel, check if you're the last player
		if (mGame->countBoundPlayers() < 2 && mGame->m_network->connected)
			mGame->m_network->requestChannelDescription(mGame->m_channelName, std::string(""));
		mGame->m_network->leaveChannel(mGame->m_channelName);
	}

	d->inputDriver->disableEvents();

	// The game frees its textures and shaders, which needs a context of the share group current.
	makeContextCurrent();
	delete mGame;
	mGame = nullptr;

	delete d->gl;
	delete d->am;
	delete d;
}

void GameWidgetGL::keyPressEvent(QKeyEvent* k)
{
	InputCondition::MatchResult r;
#define HANDLE_KEY(i, button)                         \
	r = mControls[i].match(k);                       \
	if (r == InputCondition::MatchResult::MatchDown) \
	d->inputState.button = true
	HANDLE_KEY(0, up);
	HANDLE_KEY(1, down);
	HANDLE_KEY(2, left);
	HANDLE_KEY(3, right);
	HANDLE_KEY(4, a);
	HANDLE_KEY(5, b);
	HANDLE_KEY(6, start);
#undef HANDLE_KEY

	// I'm putting this here for the moment.
	// This is not part of Puyolib, because it may be hard
	// to notify the client when a replay is changed
	if (mGame->m_settings->recording == ppvs::RecordState::REPLAYING) {
		if (k->key() == Qt::Key_Left)
			mGame->previousReplay();
		else if (k->key() == Qt::Key_Right)
			mGame->nextReplay();
	}

	// Pressing tab opens chatwindow
	if (chatWindow() && k->key() == Qt::Key_Space) {
		chatWindow()->setQuickChat(true);
	}

	// Pressing esc return window in normal state
	if (k->key() == Qt::Key_Escape) {
		showNormal();
	}

	// Replay
	// Replays and computer-only games: Space pauses, Up speeds up, Down slows down (and rewinds
	// a replay).
	if (mGame && mGame->watchOnly() && k->key() == Qt::Key_Space) {
		if (mGame->m_replayState != ReplayState::PAUSED) {
			mGame->m_replayState = ReplayState::PAUSED;
		} else if (mGame->m_replayState == ReplayState::PAUSED) {
			mGame->m_replayState = ReplayState::NORMAL;
		}
	} else if (mGame && mGame->watchOnly() && k->key() == Qt::Key_Up) {
		if (mGame->m_replayState == ReplayState::NORMAL) {
			mGame->m_replayState = ReplayState::FAST_FORWARD;
		} else if (mGame->m_replayState == ReplayState::REWIND) {
			mGame->m_replayState = ReplayState::NORMAL;
		} else if (mGame->m_replayState == ReplayState::FAST_FORWARD) {
			mGame->m_replayState = ReplayState::FAST_FORWARD_X4;
		}
	} else if (mGame && mGame->watchOnly() && k->key() == Qt::Key_Down) {
		if (mGame->m_replayState == ReplayState::NORMAL && mGame->m_settings->recording == ppvs::RecordState::REPLAYING) {
			mGame->m_replayState = ReplayState::REWIND;
		} else if (mGame->m_replayState == ReplayState::FAST_FORWARD) {
			mGame->m_replayState = ReplayState::NORMAL;
		} else if (mGame->m_replayState == ReplayState::FAST_FORWARD_X4) {
			mGame->m_replayState = ReplayState::FAST_FORWARD;
		}
	}
}

void GameWidgetGL::keyReleaseEvent(QKeyEvent* k)
{
	InputCondition::MatchResult r;
#define HANDLE_KEY(i, button)          \
	r = mControls[i].match(k);        \
	if (r == InputCondition::MatchResult::MatchUp) \
	d->inputState.button = false
	HANDLE_KEY(0, up);
	HANDLE_KEY(1, down);
	HANDLE_KEY(2, left);
	HANDLE_KEY(3, right);
	HANDLE_KEY(4, a);
	HANDLE_KEY(5, b);
	HANDLE_KEY(6, start);
#undef HANDLE_KEY
}

void GameWidgetGL::closeEvent(QCloseEvent* event)
{
	if (mGame && mGame->m_settings->rankedMatch && mGame->countBoundPlayers() > 1) {
		// Do not close
		event->ignore();
	} else {
		mGame->m_runGame = false;
		close();
	}
}

void GameWidgetGL::initialize()
{
	if (d->ready)
		return;
	makeContextCurrent();
	QOpenGLContext* context = QOpenGLContext::currentContext();
	if (!context) {
		qWarning("No OpenGL context: the game cannot start.");
		return;
	}
	loadExtensions(context, &d->ext);
	auto frontend = new FrontendGL(d->gl, d->audio, d->inputState, d->ext, this);

	mGame->initGame(frontend, d->am);
	connect(frontend, &FrontendGL::musicStateChanged, this, &GameWidgetGL::setupMusic);
	connect(frontend, &FrontendGL::musicVolumeChanged, this, &GameWidgetGL::changeMusicVolume);

	if (!mGame->m_channelName.empty())
		mGame->m_network->createChannel(mGame->m_channelName, "", false, true);

	d->ready = true;
	d->clock.start(static_cast<std::uint32_t>(timeGetTime()));
}

void GameWidgetGL::process()
{
	if (!d->ready || !mGame->m_runGame)
		return;

	const unsigned frames = d->clock.framesDue(static_cast<std::uint32_t>(timeGetTime()));

	if (frames > 0) {
		makeContextCurrent();
		mGame->playGame();

		if (qApp->activeWindow() == window()) {
			InputCondition::MatchResult r;
			d->inputDriver->process();
			ilib::InputEvent e;
			while (d->inputDriver->getEvent(&e)) {
#define HANDLE_JOY(i, button)                 \
	r = mControls[i].match(e);               \
	if (r == InputCondition::MatchResult::MatchUp)        \
		d->inputState.button = false;        \
	else if (r == InputCondition::MatchResult::MatchDown) \
		d->inputState.button = true;
				HANDLE_JOY(0, up);
				HANDLE_JOY(1, down);
				HANDLE_JOY(2, left);
				HANDLE_JOY(3, right);
				HANDLE_JOY(4, a);
				HANDLE_JOY(5, b);
				HANDLE_JOY(6, start);
#undef HANDLE_JOY
			}
		}

		// Frame skipping
		for (unsigned i = 1; i < frames; ++i)
			mGame->playGame();

		d->gl->update(); // paintGL draws the frame

		if (!mGame->m_runGame) {
			close();
		}
	}
}
