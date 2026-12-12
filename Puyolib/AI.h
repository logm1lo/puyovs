#pragma once

#include "DropPattern.h"
#include "FieldProp.h"

namespace ppvs {

class Player;

// How well a computer player plays. Stored in GameSettings::cpuLevels as an int.
enum class AiLevel : int {
	EASY = 0,
	NORMAL = 1,
	HARD = 2,
};

// Clamps a stored level (from settings) to a valid AiLevel; anything unknown plays NORMAL.
AiLevel aiLevelFromInt(int level);

class AI final {
public:
	explicit AI(Player* pl, AiLevel level = AiLevel::NORMAL);
	~AI() = default;

	AI(const AI&) = delete;
	AI& operator=(const AI&) = delete;
	AI(AI&&) = delete;
	AI& operator=(AI&&) = delete;

	void prepare(MovePuyoType mpt, int color1, int color2);
	void findLargest();

	// Frames the CPU waits before it starts moving and before it holds down.
	[[nodiscard]] int moveDelay() const;
	[[nodiscard]] int dropDelay() const;

	int m_bestPos = 0;
	int m_bestRot = 0;
	int m_bestChain = 0;
	int m_timer = 0;
	bool m_pinch = false;

private:
	int predictChain();
	int buildScore();
	int land(PosVectorInt tempPos[4], int colors[4]);
	AiLevel m_level = AiLevel::NORMAL;
	void setRotation();
	MovePuyoType m_type = MovePuyoType::DOUBLET;
	PosVectorInt m_pos[4] = {};
	unsigned int m_rotation = 0u;
	int m_color1 = 0, m_color2 = 0;
	unsigned int m_bigColor = 0;

	Player* m_player;
};

}
