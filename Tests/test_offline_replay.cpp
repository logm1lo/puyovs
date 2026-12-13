// Offline replays: a match against the computer is recorded, and playing the file back gives the
// same match. The engine runs headless here (a frontend that draws nothing).
//
// usage: test_offline_replay <Assets folder> <scratch folder>

#include "check.h"

#include "../Puyolib/AI.h"
#include "../Puyolib/AssetBundle.h"
#include "../Puyolib/AssetManager.h"
#include "../Puyolib/DebugLog.h"
#include "../Puyolib/Field.h"
#include "../Puyolib/Game.h"
#include "../Puyolib/GameSettings.h"
#include "../Puyolib/Player.h"
#include "../Puyolib/global.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

using namespace ppvs;
namespace fs = std::filesystem;

namespace {

class NullImage final : public FeImage {
public:
	int width() override { return 64; }
	int height() override { return 64; }
	FePixel pixel(int, int) override { return FePixel(0, 0, 0, 0); }
	bool error() override { return false; }
	void setFilter(FilterType) override { }
};

class NullText final : public FeText {
public:
	void draw(float, float) override { }
};

class NullFont final : public FeFont {
public:
	FeText* render(const char*) override { return new NullText; }
};

class NullSound final : public FeSound {
public:
	void play() override { }
	void stop() override { }
};

class NullFrontend final : public Frontend {
public:
	FeImage* loadImage(const char*) override { return new NullImage; }
	FeImage* loadImage(const std::string&) override { return new NullImage; }
	FeFont* loadFont(const char*, double) override { return new NullFont; }
	void pushMatrix() override { }
	void popMatrix() override { }
	void identity() override { }
	void translate(float, float, float) override { }
	void rotate(float, float, float, float) override { }
	void scale(float, float, float) override { }
	ViewportGeometry viewport() override { return ViewportGeometry(640, 480); }
	bool hasShaders() override { return false; }
	FeShader* loadShader(const char*) override { return nullptr; }
	void setBlendMode(BlendingMode) override { }
	void setColor(int, int, int, int) override { }
	void unsetColor() override { }
	void setDepthFunction(DepthFunction) override { }
	void clearDepth() override { }
	void enableAlphaTesting(float) override { }
	void disableAlphaTesting() override { }
	void drawRect(FeImage*, double, double, double, double) override { }
	void clear() override { }
	void swapBuffers() override { }
	FeSound* loadSound(const char*) override { return new NullSound; }
	FeSound* loadSound(const std::string&) override { return new NullSound; }
	void musicEvent(FeMusicEvent) override { }
	void musicVolume(float, bool) override { }
	FeInput inputState(int) override { return FeInput {}; }
};

// What a finished match looks like, per player: result, score, turns and the final field.
struct Outcome {
	std::vector<int> loseWin, score, turns;
	std::vector<std::string> fields;
	bool operator==(const Outcome& o) const
	{
		return loseWin == o.loseWin && score == o.score && turns == o.turns && fields == o.fields;
	}
};

std::string fieldText(Player* p)
{
	const Field* field = p->getNormalField();
	const FieldProp props = field->getProperties();
	std::string text;
	for (int y = 0; y < props.gridY; ++y) {
		for (int x = 0; x < props.gridX; ++x)
			text += field->isPuyo(x, y) ? char('a' + field->getColor(x, y) % 26) : '.';
	}
	return text;
}

Outcome outcomeOf(const Game& game)
{
	Outcome o;
	for (Player* p : game.m_players) {
		o.loseWin.push_back(int(p->m_loseWin));
		o.score.push_back(p->m_currentScore);
		o.turns.push_back(p->m_turns);
		o.fields.push_back(fieldText(p));
	}
	return o;
}

// A match is over once one player won.
bool decided(const Game& game)
{
	for (const Player* p : game.m_players) {
		if (p->m_loseWin == LoseWinState::WIN)
			return true;
	}
	return false;
}

void print(const char* label, const Outcome& o)
{
	std::printf("%s:", label);
	for (size_t i = 0; i < o.score.size(); ++i)
		std::printf(" [p%zu lw=%d score=%d turns=%d]", i + 1, o.loseWin[i], o.score[i], o.turns[i]);
	std::printf("\n");
}

std::vector<fs::path> replaysIn(const fs::path& folder)
{
	std::vector<fs::path> found;
	if (!fs::exists(folder))
		return found;
	for (const auto& entry : fs::recursive_directory_iterator(folder)) {
		if (entry.path().extension() == ".rvs")
			found.push_back(entry.path());
	}
	return found;
}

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

// Records one offline match under the given rules, plays the file back and checks that the
// replay ends the same way. With humans = 1, player 1 is a local human who never presses a key,
// so its pairs just fall; the other player is a CPU. Returns how many player frames were spent
// in fever mode.
int recordAndReplay(Rules rules, int humans, int feverStart, const char* name, const std::string& assets, const fs::path& scratch, DebugLog* debug)
{
	std::printf("== %s\n", name);
	constexpr int kMaxFrames = 60 * 60 * 30;
	const fs::path folder = scratch / name;

	// 1. The offline match, recorded.
	auto* gs = new GameSettings(RuleSetInfo(rules));
	gs->ruleSetInfo.initialFeverCount = feverStart;
	gs->numPlayers = 2;
	gs->ruleSetInfo.numPlayers = 2;
	gs->numHumans = humans;
	gs->useCpuPlayers = true;
	gs->startWithCharacterSelect = false;
	gs->recording = RecordState::RECORDING;
	gs->replayFolder = (folder / "Replays").string() + "/";
	gs->playMusic = false;
	gs->playSound = false;

	auto* game = new Game(gs, debug);
	game->initGame(new NullFrontend, makeAssets(assets));
	game->resetPlayers();
	// Each player gets its own fever and nuisance patterns, as online.
	CHECK(game->m_players[0]->m_randomSeedFever != game->m_players[1]->m_randomSeedFever);

	Outcome recorded;
	int frames = 0;
	int feverFrames = 0;
	for (; frames < kMaxFrames; ++frames) {
		game->playGame();
		for (const Player* p : game->m_players)
			feverFrames += p->m_feverMode ? 1 : 0;
		if (decided(*game)) {
			recorded = outcomeOf(*game);
			break;
		}
	}
	// The replay is written when the winner is decided.
	const std::vector<fs::path> files = replaysIn(folder / "Replays");
	std::printf("recorded match: %d frames (%d in fever), %zu replay file(s)\n", frames, feverFrames, files.size());
	print("recorded", recorded);
	CHECK(frames < kMaxFrames);
	CHECK(files.size() == 1);
	if (files.size() != 1)
		return feverFrames;

	// 2. Play the file back.
	auto* rs = new GameSettings();
	rs->recording = RecordState::REPLAYING;
	rs->numHumans = 0;
	rs->spectating = true;
	rs->useCpuPlayers = false;
	rs->startWithCharacterSelect = false;
	rs->pickColors = false;
	rs->playMusic = false;
	rs->playSound = false;
	rs->replayPlayList.push_back(files[0].string());

	auto* replay = new Game(rs, debug);
	replay->initGame(new NullFrontend, makeAssets(assets));
	replay->nextReplay();

	Outcome played;
	int replayFrames = 0;
	for (; replayFrames < kMaxFrames; ++replayFrames) {
		replay->playGame();
		if (decided(*replay)) {
			played = outcomeOf(*replay);
			break;
		}
	}
	std::printf("replayed match: %d frames\n", replayFrames);
	if (replayFrames >= kMaxFrames) {
		// Where the replay is stuck: each player's phase and the message it waits on.
		for (const Player* p : replay->m_players) {
			std::printf("stuck: phase %d, turn %d, fever %d, %zu message(s) left, next %s\n", int(p->m_currentPhase), p->m_turns,
				int(p->m_feverMode), p->m_messages.size(), p->m_messages.empty() ? "-" : p->m_messages.front().c_str());
		}
	}
	print("replayed", played);
	CHECK(replayFrames < kMaxFrames);
	CHECK(played == recorded);
	return feverFrames;
}

// A computer-only game (no human): it starts without character select and rematches on its
// own. Plays `matches` matches and returns how many each player won.
std::vector<int> computerOnly(int level1, int level2, int matches, const char* name, const std::string& assets, const fs::path& scratch, DebugLog* debug)
{
	const fs::path folder = scratch / name;
	auto* gs = new GameSettings(RuleSetInfo(Rules::TSU));
	gs->numPlayers = 2;
	gs->ruleSetInfo.numPlayers = 2;
	gs->numHumans = 0;
	gs->useCpuPlayers = true;
	gs->startWithCharacterSelect = false;
	gs->pickColors = false;
	gs->cpuLevels = { level1, level2 };
	gs->recording = RecordState::RECORDING;
	gs->replayFolder = (folder / "Replays").string() + "/";
	gs->playMusic = false;
	gs->playSound = false;

	auto* game = new Game(gs, debug);
	game->initGame(new NullFrontend, makeAssets(assets));
	CHECK(game->computerOnly());

	std::vector<int> wins(2, 0);
	int played = 0;
	bool inMatch = false;
	for (int frame = 0; frame < matches * 60 * 60 * 30 && played < matches; ++frame) {
		game->playGame();
		const bool over = decided(*game);
		if (over && inMatch) {
			for (size_t i = 0; i < 2; ++i)
				wins[i] += game->m_players[i]->m_loseWin == LoseWinState::WIN ? 1 : 0;
			++played;
		}
		inMatch = !over;
	}
	std::printf("%s: %d matches, wins %d-%d, %zu replay file(s)\n", name, played, wins[0], wins[1], replaysIn(folder / "Replays").size());
	CHECK(played == matches);
	CHECK(replaysIn(folder / "Replays").size() == size_t(played));
	return wins;
}

// The AI must see moves into the edge columns. Pieces start above the field, where the outer
// columns count as walls; they used to be scored at (0,0) instead of where they land, so a group
// in column 5 could never be popped on purpose.
void checkAiSeesEdgeColumns(const std::string& assets, DebugLog* debug)
{
	for (const AiLevel level : { AiLevel::NORMAL, AiLevel::HARD }) {
		auto* gs = new GameSettings(RuleSetInfo(Rules::TSU));
		gs->numPlayers = 2;
		gs->ruleSetInfo.numPlayers = 2;
		gs->numHumans = 0;
		gs->useCpuPlayers = true;
		gs->startWithCharacterSelect = false;
		gs->pickColors = false;
		gs->cpuLevels = { int(level), int(level) };
		gs->playMusic = false;
		gs->playSound = false;
		auto* game = new Game(gs, debug);
		game->initGame(new NullFrontend, makeAssets(assets));
		Player* p = game->m_players[0];
		CHECK(p->m_cpuAi != nullptr);
		if (!p->m_cpuAi)
			return;
		Field* field = p->m_activeField;
		field->clearField();
		// Column 4 is four high in colors 2 and 3; column 5 is color 0, then two of color 1.
		// Only a pair of color 1 standing upright in column 5 makes four and pops.
		for (int y = 0; y < 4; ++y)
			field->addColorPuyo(4, y, 2 + y % 2);
		field->addColorPuyo(5, 0, 0);
		for (int y = 1; y < 3; ++y)
			field->addColorPuyo(5, y, 1);
		p->m_cpuAi->prepare(MovePuyoType::DOUBLET, 1, 1);
		p->m_cpuAi->m_pinch = true; // under attack: it takes any pop it finds
		p->m_cpuAi->findLargest();
		const int pos = p->m_cpuAi->m_bestPos;
		const int rot = p->m_cpuAi->m_bestRot;
		const bool pops = pos == 5 && (rot == 0 || rot == 2);
		if (!pops)
			std::printf("level %d: picked column %d rotation %d, chain %d\n", int(level), pos, rot, p->m_cpuAi->m_bestChain);
		CHECK(pops);
		CHECK(p->m_cpuAi->m_bestChain >= 1);
	}
}

// Player::endPhase routes replayed (ONLINE) players through the message-waiting phases under the
// offline rule sets. Under the online rule sets it must give the same answer as the rule set.
void checkPhaseRouting(const std::string& assets, DebugLog* debug)
{
	const Phase phases[] = { Phase::GETREADY, Phase::PREPARE, Phase::MOVE, Phase::CREATEPUYO, Phase::DROPPUYO,
		Phase::FALLPUYO, Phase::SEARCHCHAIN, Phase::DESTROYPUYO, Phase::GARBAGE, Phase::CHECKALLCLEAR,
		Phase::DROPGARBAGE, Phase::FALLGARBAGE, Phase::CHECKLOSER, Phase::WAITGARBAGE, Phase::WAITCONFIRMGARBAGE,
		Phase::CHECKFEVER, Phase::PREPAREFEVER, Phase::DROPFEVER, Phase::CHECKENDFEVER, Phase::ENDFEVER,
		Phase::CHECKENDFEVERONLINE, Phase::LOSEDROP, Phase::WIN_IDLE, Phase::WAITLOSE };

	const auto makeGame = [&](Rules rules) {
		auto* gs = new GameSettings(RuleSetInfo(rules));
		gs->numPlayers = 2;
		gs->ruleSetInfo.numPlayers = 2;
		gs->numHumans = 0;
		gs->useCpuPlayers = false; // so both players are ONLINE, as in a replay
		gs->startWithCharacterSelect = false;
		gs->playMusic = false;
		gs->playSound = false;
		auto* game = new Game(gs, debug);
		game->initGame(new NullFrontend, makeAssets(assets));
		return game;
	};

	// The state the rule sets read; set the same before each call, since some calls change it.
	const auto setState = [](Player* p, Phase phase, bool fever) {
		p->m_currentPhase = phase;
		p->m_feverMode = fever;
		p->m_feverEnd = false;
		p->m_poppedChain = false;
		p->m_foundChain = false;
		p->m_allClear = 0;
	};

	for (Rules rules : { Rules::TSU_ONLINE, Rules::FEVER_ONLINE, Rules::FEVER15_ONLINE, Rules::ENDLESSFEVERVS_ONLINE }) {
		Game* game = makeGame(rules);
		Player* p = game->m_players[1];
		CHECK(p->getPlayerType() == ONLINE);
		for (const bool fever : { false, true }) {
			for (const Phase phase : phases) {
				// TsuOnline has no fever, so it never reaches CHECKENDFEVERONLINE, and endPhase is
				// only called from WAITLOSE at the end of fever.
				if (rules == Rules::TSU_ONLINE && (phase == Phase::CHECKENDFEVERONLINE || phase == Phase::WAITLOSE))
					continue;
				setState(p, phase, fever);
				const Phase expected = game->m_currentRuleSet->endPhase(phase, p);
				setState(p, phase, fever);
				p->endPhase();
				if (p->m_currentPhase != expected)
					std::printf("rules %d phase %d fever %d: rule set %d, Player::endPhase %d\n", int(rules), int(phase), int(fever), int(expected), int(p->m_currentPhase));
				CHECK(p->m_currentPhase == expected);
			}
		}
	}

	// Offline Fever: a replayed player that topped out at the end of fever waits for its l.
	Game* fever = makeGame(Rules::FEVER);
	Player* p = fever->m_players[1];
	setState(p, Phase::WAITLOSE, true);
	p->endPhase();
	CHECK(p->m_currentPhase == Phase::WAITLOSE);
	// And its garbage and fever end come from messages.
	setState(p, Phase::CHECKALLCLEAR, false);
	p->endPhase();
	CHECK(p->m_currentPhase == Phase::WAITGARBAGE);
	setState(p, Phase::CHECKALLCLEAR, true);
	p->endPhase();
	CHECK(p->m_currentPhase == Phase::CHECKENDFEVERONLINE);
}

}

// The client closes a game window by deleting the game (which deletes its log) and then the
// asset manager. The asset manager used to log its own end through the deleted log; the ASan
// build catches that use after free.
void checkAssetManagerOutlivesGame(const std::string& assets)
{
	int logged = 0;
	auto* debug = new DebugLog;
	debug->setLogHandler([&logged](std::string, DebugMessageType) { ++logged; });
	auto* gs = new GameSettings(RuleSetInfo(Rules::TSU));
	gs->numPlayers = 2;
	gs->ruleSetInfo.numPlayers = 2;
	gs->numHumans = 0;
	gs->useCpuPlayers = true;
	gs->startWithCharacterSelect = false;
	gs->playMusic = false;
	gs->playSound = false;
	AssetManager* am = makeAssets(assets);
	auto* game = new Game(gs, debug);
	game->initGame(new NullFrontend, am);
	for (int frame = 0; frame < 10; ++frame)
		game->playGame();
	delete game;
	const int before = logged;
	delete am;
	CHECK(logged == before);
}

int main(int argc, char** argv)
{
	if (argc != 3) {
		std::fprintf(stderr, "usage: test_offline_replay <Assets folder> <scratch folder>\n");
		return 2;
	}
	const std::string assets = argv[1];
	const fs::path scratch = argv[2];
	fs::remove_all(scratch);
	fs::create_directories(scratch);
	auto* debug = new DebugLog;

	// The matches depend on the global random generator. Each run uses a new seed, printed so a
	// failure can be replayed with PVS_TEST_SEED.
	initGlobal();
	unsigned seed = unsigned(std::time(nullptr));
	if (const char* fixed = std::getenv("PVS_TEST_SEED"))
		seed = unsigned(std::strtoul(fixed, nullptr, 10));
	gRng.init_genrand(seed);
	std::printf("seed %u\n", seed);

	checkAssetManagerOutlivesGame(assets);
	checkPhaseRouting(assets, debug);
	checkAiSeesEdgeColumns(assets, debug);
	computerOnly(1, 1, 3, "computer-only", assets, scratch, debug);
	if (std::getenv("PVS_AI_LEVELS")) {
		computerOnly(2, 0, 20, "hard-vs-easy", assets, scratch, debug);
		computerOnly(2, 1, 20, "hard-vs-normal", assets, scratch, debug);
		computerOnly(1, 0, 20, "normal-vs-easy", assets, scratch, debug);
	}
	recordAndReplay(Rules::TSU, 0, 0, "tsu", assets, scratch, debug);
	// Fever starts one count short of full, so the CPUs usually reach fever mode early. A match
	// without fever proves nothing about it, so try again a few times.
	int feverFrames = 0;
	for (int attempt = 1; attempt <= 5 && feverFrames == 0; ++attempt)
		feverFrames = recordAndReplay(Rules::FEVER, 0, 6, ("fever" + std::to_string(attempt)).c_str(), assets, scratch, debug);
	CHECK(feverFrames > 0);
	recordAndReplay(Rules::TSU, 1, 0, "human-tsu", assets, scratch, debug);

	TEST_MAIN_END();
}
