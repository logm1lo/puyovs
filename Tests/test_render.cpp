// Renders fixed game frames with the client's OpenGL renderer and compares them with reference
// images in Tests/data/render. The games are computer-only with a fixed random seed, so every
// run draws the same frames.
//
// usage: test_render <Assets folder> <reference folder> <output folder> [--write]
//
// With --write the frames are saved as the new references. Without it, each frame is compared
// with its reference; the frames and difference images go to the output folder.
//
// Exits with 77 (skipped) when no OpenGL 2.0 context can be made, as on a machine without a
// display or a GPU driver, unless PVS_REQUIRE_GL=1. PVS_TEST_GLES=1 draws with OpenGL ES.

#include "check.h"

#include "../Client/ffontgl.h"
#include "../Client/frontendgl.h"
#include "../Client/gameaudio.h"
#include "../Client/glmanager.h"

#include "../Puyolib/AssetBundle.h"
#include "../Puyolib/AssetManager.h"
#include "../Puyolib/DebugLog.h"
#include "../Puyolib/Game.h"
#include "../Puyolib/GameSettings.h"
#include "../Puyolib/Player.h"
#include "../Puyolib/global.h"

#include <QApplication>
#include <QDir>
#include <QImage>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLWidget>
#include <QPainter>
#include <QSurfaceFormat>

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace ppvs;

namespace {

constexpr int kSkip = 77;
constexpr int kWidth = 640;
constexpr int kHeight = 480;

AssetManager* makeAssets(const std::string& assetDir)
{
	auto* manager = new AssetManager(nullptr, nullptr);
	auto* settings = new GameAssetSettings();
	settings->baseAssetDir = assetDir + "/";
	settings->background = "Forest";
	settings->puyo = "Default";
	settings->sfx = "Default";
	manager->loadBundle(new FolderAssetBundle(nullptr, settings));
	manager->init();
	return manager;
}

// What the window would show. The alpha channel the game leaves in the framebuffer is not part
// of the picture; QOpenGLFramebufferObject::toImage() would use it to un-premultiply the colours.
QImage readFrame()
{
	QImage raw(kWidth, kHeight, QImage::Format_RGBX8888);
	glPixelStorei(GL_PACK_ALIGNMENT, 4);
	glReadPixels(0, 0, kWidth, kHeight, GL_RGBA, GL_UNSIGNED_BYTE, raw.bits());
	QImage frame(kWidth, kHeight, QImage::Format_RGB32);
	for (int y = 0; y < kHeight; ++y) {
		// OpenGL rows go bottom to top.
		const uchar* src = raw.constScanLine(kHeight - 1 - y);
		auto* dst = reinterpret_cast<QRgb*>(frame.scanLine(y));
		for (int x = 0; x < kWidth; ++x)
			dst[x] = qRgb(src[4 * x], src[4 * x + 1], src[4 * x + 2]);
	}
	return frame;
}

// OpenGL ES rejects some desktop calls with an error instead of drawing wrongly; catch those.
void checkNoGLError(const char* what)
{
	int errors = 0;
	for (GLenum e = glGetError(); e != GL_NO_ERROR && errors < 16; e = glGetError(), ++errors)
		std::fprintf(stderr, "OpenGL error 0x%04x after %s\n", unsigned(e), what);
	CHECK(errors == 0);
}

struct Shot {
	std::string name;
	QImage image;
};

struct Scenario {
	const char* name;
	Rules rules;
	bool shaders;
	int feverStart; // initial fever count, 0 for the rule's default
	unsigned seed;
	// Frame numbers to capture, counted from the first frame. A negative number counts from
	// the first frame a player is in fever mode.
	std::vector<int> frames;
};

class Renderer {
public:
	Renderer(QOpenGLWidget* widget, GameAudio* audio, QOpenGLFramebufferObject* fbo)
		: mWidget(widget)
		, mAudio(audio)
		, mFbo(fbo)
	{
	}

	std::vector<Shot> run(const Scenario& sc, const std::string& assets)
	{
		std::vector<Shot> shots;
		useShaders = sc.shaders;

		auto* gs = new GameSettings(RuleSetInfo(sc.rules));
		if (sc.feverStart > 0)
			gs->ruleSetInfo.initialFeverCount = sc.feverStart;
		gs->numPlayers = 2;
		gs->ruleSetInfo.numPlayers = 2;
		gs->numHumans = 0;
		gs->useCpuPlayers = true;
		gs->startWithCharacterSelect = false;
		gs->pickColors = false;
		gs->cpuLevels = { 1, 2 };
		gs->playMusic = false;
		gs->playSound = false;

		// The game draws from the global random generator (characters, effects, AI choices).
		initGlobal();
		gRng.init_genrand(sc.seed);

		// The game owns the settings, the frontend and the log, and deletes them.
		ppvs::FeInput input {};
		auto* game = new Game(gs, new DebugLog);
		std::unique_ptr<AssetManager> am(makeAssets(assets));
		game->initGame(new FrontendGL(mWidget, mAudio, input), am.get());
		// The game's own shader sources build (they would be left out silently otherwise).
		if (sc.shaders)
			CHECK(game->m_data->glowShader && game->m_data->tunnelShader);

		int feverFrame = -1;
		const int limit = 60 * 60 * 10;
		for (int frame = 1; frame <= limit; ++frame) {
			game->playGame();
			if (feverFrame < 0) {
				for (const Player* p : game->m_players) {
					if (p->m_feverMode) {
						feverFrame = frame;
						break;
					}
				}
			}
			bool done = true;
			for (int f : sc.frames) {
				const int at = f >= 0 ? f : (feverFrame < 0 ? -1 : feverFrame - f);
				if (at == frame)
					shots.push_back({ std::string(sc.name) + "-" + (f >= 0 ? "f" : "fever") + std::to_string(f >= 0 ? f : -f), draw(game) });
				if (at < 0 || at > frame)
					done = false;
			}
			if (done)
				break;
		}
		if (shots.size() != sc.frames.size())
			std::fprintf(stderr, "%s: captured %zu of %zu frames (fever started at frame %d)\n", sc.name, shots.size(), sc.frames.size(), feverFrame);
		CHECK(shots.size() == sc.frames.size());

		delete game;
		useShaders = false;
		return shots;
	}

private:
	QImage draw(Game* game)
	{
		mFbo->bind();
		glViewport(0, 0, kWidth, kHeight);
		glClearColor(0, 0, 0, 1);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		game->renderGame();
		glFinish();
		checkNoGLError("drawing a frame");
		return readFrame();
	}

	QOpenGLWidget* mWidget;
	GameAudio* mAudio;
	QOpenGLFramebufferObject* mFbo;
};

struct Difference {
	double mean = 0; // mean absolute difference per channel, 0..255
	int bad = 0; // pixels where a channel differs by more than kBadChannel
};

constexpr int kBadChannel = 48;

Difference compare(const QImage& a, const QImage& b, QImage* diff)
{
	Difference d;
	*diff = QImage(a.size(), QImage::Format_RGB32);
	diff->fill(Qt::black);
	double sum = 0;
	for (int y = 0; y < a.height(); ++y) {
		const auto* ra = reinterpret_cast<const QRgb*>(a.constScanLine(y));
		const auto* rb = reinterpret_cast<const QRgb*>(b.constScanLine(y));
		auto* rd = reinterpret_cast<QRgb*>(diff->scanLine(y));
		for (int x = 0; x < a.width(); ++x) {
			const int dr = std::abs(qRed(ra[x]) - qRed(rb[x]));
			const int dg = std::abs(qGreen(ra[x]) - qGreen(rb[x]));
			const int db = std::abs(qBlue(ra[x]) - qBlue(rb[x]));
			sum += dr + dg + db;
			const int worst = std::max({ dr, dg, db });
			if (worst > kBadChannel) {
				++d.bad;
				rd[x] = qRgb(255, 0, 0);
			} else if (worst > 0) {
				rd[x] = qRgb(worst * 4, worst * 4, worst * 4);
			}
		}
	}
	d.mean = sum / (3.0 * a.width() * a.height());
	return d;
}

// Every drawing operation the game uses, on one frame: rotation, scaling and flipping, each
// blend mode, colour tints, untextured quads, the alpha test and the depth mask the fields use.
QImage drawPrimitives(QOpenGLWidget* widget, GameAudio* audio, QOpenGLFramebufferObject* fbo, const std::string& assets)
{
	ppvs::FeInput input {};
	FrontendGL front(widget, audio, input);
	FrontendGL* f = &front;
	std::unique_ptr<FeImage> back(f->loadImage(assets + "/User/Backgrounds/Forest/back.png"));
	std::unique_ptr<FeImage> puyo(f->loadImage(assets + "/User/Puyo/Default.png"));
	std::unique_ptr<FeImage> light(f->loadImage(assets + "/Data/Light.png"));
	std::unique_ptr<FeImage> allClear(f->loadImage(assets + "/User/Backgrounds/Forest/allclear.png"));
	CHECK(!back->error() && !puyo->error() && !light->error() && !allClear->error());

	fbo->bind();
	glViewport(0, 0, kWidth, kHeight);
	glClearColor(0, 0, 0, 1);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	f->identity();
	f->setDepthFunction(DepthFunction::Always);
	f->setBlendMode(BlendingMode::AlphaBlending);
	f->unsetColor();
	f->drawRect(back.get(), 0, 0, 640, 480);

	// Rotated and scaled, then flipped.
	f->pushMatrix();
	f->translate(80, 60, 0);
	f->rotate(30, 0, 0, 1);
	f->scale(2.f, 1.5f, 1.f);
	f->drawRect(puyo.get(), 0, 0, 32, 32);
	f->pushMatrix();
	f->translate(60, 0, 0);
	f->scale(-1.f, 1.f, 1.f);
	f->drawRect(puyo.get(), 32, 0, 32, 32);
	f->popMatrix();
	f->popMatrix();

	// Additive and multiplied, with a tint.
	f->pushMatrix();
	f->translate(220, 20, 0);
	f->setBlendMode(BlendingMode::AdditiveBlending);
	f->drawRect(light.get(), 0, 0, light->width(), light->height());
	f->popMatrix();
	f->pushMatrix();
	f->translate(420, 40, 0);
	f->setBlendMode(BlendingMode::MultiplyBlending);
	f->setColor(255, 128, 64, 255);
	f->drawRect(allClear.get(), 0, 0, allClear->width(), allClear->height());
	f->popMatrix();
	f->setBlendMode(BlendingMode::AlphaBlending);

	// Untextured and half transparent.
	f->pushMatrix();
	f->translate(40, 300, 0);
	f->setColor(200, 30, 30, 128);
	f->drawRect(nullptr, 0, 0, 120, 60);
	f->popMatrix();
	f->unsetColor();

	// Alpha test: only the solid middle of the light is drawn.
	f->pushMatrix();
	f->translate(180, 260, 0);
	f->enableAlphaTesting(0.5f);
	f->drawRect(light.get(), 0, 0, light->width(), light->height());
	f->disableAlphaTesting();
	f->popMatrix();

	// The depth mask the fields use: an invisible square marks where the next draw may go.
	f->clearDepth();
	f->setDepthFunction(DepthFunction::LessOrEqual);
	f->setColor(0, 0, 0, 0);
	f->pushMatrix();
	f->translate(400, 300, 0);
	f->drawRect(nullptr, 0, 0, 100, 100);
	f->popMatrix();
	f->setDepthFunction(DepthFunction::Equal);
	f->unsetColor();
	f->pushMatrix();
	f->translate(370, 270, 0);
	f->scale(5.f, 5.f, 1.f);
	f->drawRect(puyo.get(), 0, 0, 32, 32);
	f->popMatrix();
	f->setDepthFunction(DepthFunction::Always);

	// A game shader (the glow on puyos, which the game turns on with useShaders).
	{
		std::unique_ptr<FeShader> glow(f->loadShader("uniform sampler2D tex;"
													 "uniform float color;"
													 "void main()"
													 "{"
													 "   gl_FragColor=texture2D(tex,v_texCoord)+vec4(color,color,color,0);"
													 "}"));
		CHECK(glow != nullptr);
		if (glow) {
			CHECK(glow->setCurrentTexture("tex"));
			CHECK(glow->setParameter("color", 0.4));
			f->pushMatrix();
			f->translate(560, 200, 0);
			f->scale(2.f, 2.f, 1.f);
			glow->bind();
			f->drawRect(puyo.get(), 0, 0, 32, 32);
			glow->unbind();
			f->popMatrix();
		}
	}

	// No blending: the transparent parts come out black.
	f->pushMatrix();
	f->translate(520, 380, 0);
	f->setBlendMode(BlendingMode::NoBlending);
	f->drawRect(allClear.get(), 0, 0, allClear->width(), allClear->height());
	f->setBlendMode(BlendingMode::AlphaBlending);
	f->popMatrix();

	glFinish();
	checkNoGLError("drawing primitives");
	return readFrame();
}

// Text is drawn from an image the client paints with QPainter. Whatever font the system picks,
// the frame must show that image blended over the background, at the given place.
void checkText(QOpenGLWidget* widget, GameAudio* audio, QOpenGLFramebufferObject* fbo, const QString& outDir)
{
	ppvs::FeInput input {};
	FrontendGL front(widget, audio, input);
	std::unique_ptr<FFontGL> font(static_cast<FFontGL*>(front.loadFont("Arial", 14)));
	const char* text = "Score 0123\nPuyoVS";
	std::unique_ptr<ppvs::FeText> rendered(font->render(text));

	fbo->bind();
	glViewport(0, 0, kWidth, kHeight);
	glClearColor(0.2f, 0.4f, 0.6f, 1);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	front.identity();
	front.setDepthFunction(DepthFunction::Always);
	front.setBlendMode(BlendingMode::AlphaBlending);
	front.unsetColor();
	rendered->draw(100.f, 50.f);
	glFinish();
	checkNoGLError("drawing text");
	const QImage got = readFrame();

	// The same picture made on the CPU.
	QImage block(1, 1, QImage::Format_ARGB32);
	{
		const QStringList lines = QString(text).split('\n');
		const QFontMetrics fm(QFont("Arial", 14));
		std::vector<QImage> images;
		int width = 0;
		for (const QString& line : lines) {
			images.push_back(font->renderTextline(line));
			width = std::max(width, images.back().width());
		}
		block = QImage(width, int(lines.size()) * fm.lineSpacing(), QImage::Format_ARGB32);
		block.fill(0);
		QPainter p(&block);
		for (size_t i = 0; i < images.size(); ++i)
			p.drawImage(0, int(i) * fm.lineSpacing(), images[i]);
	}
	QImage want(kWidth, kHeight, QImage::Format_RGB32);
	want.fill(QColor::fromRgbF(0.2f, 0.4f, 0.6f));
	{
		QPainter p(&want);
		p.drawImage(100, 50, block);
	}

	QImage diff;
	const Difference d = compare(got, want, &diff);
	got.save(outDir + "/text.png");
	want.save(outDir + "/text-want.png");
	diff.save(outDir + "/text-diff.png");
	std::printf("text: mean difference %.3f, %d pixels off by more than %d\n", d.mean, d.bad, kBadChannel);
	CHECK(d.mean < 0.5);
	CHECK(d.bad == 0);
	// Something was drawn: the text is not empty.
	QImage plain(kWidth, kHeight, QImage::Format_RGB32);
	plain.fill(QColor::fromRgbF(0.2f, 0.4f, 0.6f));
	CHECK(compare(got, plain, &diff).bad > 100);
}

} // namespace

int main(int argc, char** argv)
{
	if (argc < 4) {
		std::fprintf(stderr, "usage: %s <Assets folder> <reference folder> <output folder> [--write]\n", argv[0]);
		return EXIT_FAILURE;
	}
	const std::string assets = argv[1];
	const QString refDir = QString::fromLocal8Bit(argv[2]);
	const QString outDir = QString::fromLocal8Bit(argv[3]);
	const bool write = argc > 4 && std::strcmp(argv[4], "--write") == 0;

	QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
	{
		QSurfaceFormat format;
		format.setDepthBufferSize(24);
		// PVS_TEST_GLES=1 asks for OpenGL ES 2.0, as phones have (on Linux, Mesa provides it
		// through EGL: QT_XCB_GL_INTEGRATION=xcb_egl with the xcb platform).
		if (qEnvironmentVariableIntValue("PVS_TEST_GLES") == 1) {
			format.setRenderableType(QSurfaceFormat::OpenGLES);
			format.setVersion(2, 0);
		}
		QSurfaceFormat::setDefaultFormat(format);
	}
	QApplication app(argc, argv);

	GlobalGLInit();
	// CI sets PVS_REQUIRE_GL=1 where it provides a display and Mesa, so a broken setup fails
	// instead of skipping.
	const int skip = qEnvironmentVariableIntValue("PVS_REQUIRE_GL") == 1 ? EXIT_FAILURE : kSkip;
	if (!glMan->makeOffscreenCurrent()) {
		std::puts("skipped: no OpenGL context");
		return skip;
	}
	QOpenGLContext* context = QOpenGLContext::currentContext();
	const auto version = context->format().version();
	std::printf("OpenGL %d.%d %s: %s\n", version.first, version.second,
		context->isOpenGLES() ? "ES" : "desktop",
		reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
	if (version < qMakePair(2, 0)) {
		std::puts("skipped: OpenGL 2.0 is needed");
		return skip;
	}

	QOpenGLFramebufferObjectFormat fboFormat;
	fboFormat.setAttachment(QOpenGLFramebufferObject::Depth);
	QOpenGLFramebufferObject fbo(kWidth, kHeight, fboFormat);
	CHECK(fbo.isValid());
	fbo.bind();
	FrontendGL::setupContextState();

	// Only gives the frontend its size. It is never shown, so it has no context of its own and
	// makeCurrent() leaves the test's context current.
	QOpenGLWidget widget;
	widget.resize(kWidth, kHeight);
	GameAudio audio;

	const std::vector<Scenario> scenarios = {
		{ "tsu", Rules::TSU, false, 0, 1234u, { 2, 90, 600, 1500 } },
		{ "fever", Rules::FEVER, false, 6, 4321u, { 200, -60 } },
		{ "fever-shaders", Rules::FEVER, true, 6, 4321u, { -60, -300 } },
	};

	QDir().mkpath(outDir);
	checkText(&widget, &audio, &fbo, outDir);

	Renderer renderer(&widget, &audio, &fbo);
	std::vector<Shot> shots;
	shots.push_back({ "primitives", drawPrimitives(&widget, &audio, &fbo, assets) });
	for (const Scenario& sc : scenarios) {
		for (Shot& s : renderer.run(sc, assets))
			shots.push_back(std::move(s));
	}

	// The same game drawn twice gives the same picture: the run is deterministic.
	{
		const std::vector<Shot> again = renderer.run({ "repeat", Rules::TSU, false, 0, 1234u, { 600 } }, assets);
		const auto first = std::find_if(shots.begin(), shots.end(), [](const Shot& s) { return s.name == "tsu-f600"; });
		CHECK(!again.empty() && first != shots.end() && again[0].image == first->image);
	}

	QDir().mkpath(outDir);
	if (write)
		QDir().mkpath(refDir);
	for (const Shot& s : shots) {
		const QString file = QString::fromStdString(s.name) + ".png";
		s.image.save(outDir + "/" + file);
		if (write) {
			CHECK(s.image.save(refDir + "/" + file));
			std::printf("wrote %s\n", s.name.c_str());
			continue;
		}
		const QImage ref = QImage(refDir + "/" + file).convertToFormat(QImage::Format_RGB32);
		CHECK(!ref.isNull());
		if (ref.isNull() || ref.size() != s.image.size()) {
			std::fprintf(stderr, "%s: no reference image of the right size\n", s.name.c_str());
			g_failures++;
			continue;
		}
		QImage diff;
		const Difference d = compare(s.image, ref, &diff);
		diff.save(outDir + "/" + QString::fromStdString(s.name) + "-diff.png");
		std::printf("%s: mean difference %.3f, %d pixels off by more than %d\n", s.name.c_str(), d.mean, d.bad, kBadChannel);
		// Drivers round and filter slightly differently (Mesa's software renderer differs from a
		// GPU by about 0.2 on average, with a handful of pixels off); a broken renderer changes
		// far more than this.
		CHECK(d.mean < 1.0);
		CHECK(d.bad < 100);
	}

	GlobalGLDeInit();
	TEST_MAIN_END();
}
