#include "AI.h"
#include "Player.h"

#include <algorithm>

namespace ppvs {

namespace {
constexpr int kNoPlace = -1000000;
}

AiLevel aiLevelFromInt(const int level)
{
	switch (level) {
	case static_cast<int>(AiLevel::EASY):
		return AiLevel::EASY;
	case static_cast<int>(AiLevel::HARD):
		return AiLevel::HARD;
	default:
		return AiLevel::NORMAL;
	}
}

AI::AI(Player* pl, const AiLevel level)
	: m_level(level)
	, m_player(pl)
{
}

int AI::moveDelay() const
{
	switch (m_level) {
	case AiLevel::EASY:
		return 25;
	case AiLevel::HARD:
		return 4;
	default:
		return 10;
	}
}

int AI::dropDelay() const
{
	switch (m_level) {
	case AiLevel::EASY:
		return 60;
	case AiLevel::HARD:
		return 12;
	default:
		return 30;
	}
}

void AI::prepare(const MovePuyoType mpt, const int color1, const int color2)
{
	m_type = mpt;
	m_color1 = color1;
	m_color2 = color2;
	m_bigColor = color1;
	m_timer = 0;
	m_player->m_controls.m_down = 0;
}

void AI::findLargest()
{
	// Try all positions and rotations
	const FieldProp prop = m_player->m_activeField->getProperties();
	// A big puyo's "rotation" is its color, which cycles through the player's colors only.
	const int choices = m_type == MovePuyoType::BIG ? std::clamp(m_player->m_colors, 1, 4) : 4;
	int remember = 0;
	for (int i = 0; i < prop.gridX; i++) {
		m_pos[0].x = i;
		m_pos[0].y = prop.gridY;
		for (int j = 0; j < choices; j++) { // Set rotation
			if (m_type != MovePuyoType::BIG)
				m_rotation = j;
			else
				m_color1 = j;
			setRotation();

			if (const int current = predictChain(); current > remember) {
				m_bestPos = i;
				m_bestRot = j;
				remember = current;
			}
		}
	}

	// Easy notices only a third of the attacks against it, and misses about two thirds of the
	// chains it could fire when it is not defending.
	if (m_level == AiLevel::EASY && m_pinch && getRandom(3) != 0)
		m_pinch = false;
	if (m_level == AiLevel::EASY && remember > 1 && !m_pinch && getRandom(3) != 0)
		remember = 0;

	if ((remember == 0 || remember == 1) && !m_pinch) {
		if (m_level == AiLevel::HARD) {
			// Build instead of placing at random: put colors next to the same colors, keep the
			// stack low and the spawn column free.
			int bestScore = 0;
			bool found = false;
			for (int i = 0; i < prop.gridX; i++) {
				m_pos[0].x = i;
				m_pos[0].y = prop.gridY;
				for (int j = 0; j < choices; j++) {
					if (m_type != MovePuyoType::BIG)
						m_rotation = j;
					else
						m_color1 = j;
					setRotation();
					const int score = buildScore();
					if (score == kNoPlace)
						continue;
					if (!found || score > bestScore) {
						bestScore = score;
						m_bestPos = i;
						m_bestRot = j;
						found = true;
					}
				}
			}
			if (m_type == MovePuyoType::BIG)
				m_color1 = m_bigColor;
			if (found) {
				m_bestChain = remember;
				return;
			}
		}

		// Randomize
		m_bestPos = getRandom(prop.gridX);
		m_bestRot = getRandom(choices);

		// Reduce chances of bestpos being 2 or 3 (the middle, where the field tops out). Easy
		// does not care.
		for (int i = 0; i < 2 && m_level != AiLevel::EASY; i++)
			if (m_bestPos == 2 || m_bestPos == 3)
				m_bestPos = getRandom(prop.gridX);
	}
	m_bestChain = remember;
}

void AI::setRotation()
{
	// Refresh
	m_pos[1].x = 0;
	m_pos[1].y = 0;
	m_pos[2].x = 0;
	m_pos[2].y = 0;
	m_pos[3].x = 0;
	m_pos[3].y = 0;

	if (m_type == MovePuyoType::DOUBLET || m_type == MovePuyoType::TRIPLET) {
		// Set variables
		if (m_rotation == 0) {
			m_pos[1].x = m_pos[0].x;
			m_pos[1].y = m_pos[0].y + 1;
		} else if (m_rotation == 1) {
			m_pos[1].x = m_pos[0].x + 1;
			m_pos[1].y = m_pos[0].y;
		} else if (m_rotation == 2) {
			m_pos[1].x = m_pos[0].x;
			m_pos[1].y = m_pos[0].y - 1;
		} else if (m_rotation == 3) {
			m_pos[1].x = m_pos[0].x - 1;
			m_pos[1].y = m_pos[0].y;
		}
	}
	if (m_type == MovePuyoType::TRIPLET) {
		// Set variables
		if (m_rotation == 1) {
			m_pos[2].x = m_pos[0].x;
			m_pos[2].y = m_pos[0].y + 1;
		} else if (m_rotation == 2) {
			m_pos[2].x = m_pos[0].x + 1;
			m_pos[2].y = m_pos[0].y;
		} else if (m_rotation == 3) {
			m_pos[2].x = m_pos[0].x;
			m_pos[2].y = m_pos[0].y - 1;
		} else if (m_rotation == 0) {
			m_pos[2].x = m_pos[0].x - 1;
			m_pos[2].y = m_pos[0].y;
		}
	}
	if (m_type == MovePuyoType::QUADRUPLET || m_type == MovePuyoType::BIG) {
		// Quadruplet and big simply stay in pos==1 state
		m_pos[1].x = m_pos[0].x + 1;
		m_pos[1].y = m_pos[0].y;
		m_pos[2].x = m_pos[0].x;
		m_pos[2].y = m_pos[0].y + 1;
		m_pos[3].x = m_pos[0].x + 1;
		m_pos[3].y = m_pos[0].y + 1;
	}
}

// Where the current piece would come to rest for the trial position in m_pos, with its colors.
// Returns the number of puyos in the piece, or 0 if a puyo would be outside the field.
int AI::land(PosVectorInt tempPos[4], int colors[4])
{
	const FieldProp prop = m_player->m_activeField->getProperties();
	const int maxHeight = prop.gridY;
	bool moveUp[4] {};

	// Check if any puyo is stuck in wall
	for (const auto& pos : m_pos) {
		if (pos.x < 0 || pos.x >= prop.gridX) {
			return 0;
		}
	}

	int n = 2;
	if (m_type == MovePuyoType::TRIPLET || m_type == MovePuyoType::TRIPLET_R) {
		n = 3;
		tempPos[3].x = -1;
		tempPos[3].y = -1;
	} else if (m_type == MovePuyoType::QUADRUPLET || m_type == MovePuyoType::BIG) {
		n = 4;
	} else {
		tempPos[2].x = -1;
		tempPos[2].y = -1;
		tempPos[3].x = -1;
		tempPos[3].y = -1;
	}

	// Compare colors: which are on the bottom, which are on top?
	for (int k = 0; k < n; k++) {
		moveUp[k] = false;
		for (int j = 1; j < 5; j++) {
			// Compare m_pos with rest
			if (m_pos[k].y > m_pos[(k + j) % 4].y && m_pos[k].x == m_pos[(k + j) % 4].x)
				moveUp[k] = true;
		}
	}

	// Project every color downwards. Start inside the field: above it the outer columns count as
	// walls, so a puyo starting there would never move and keep a made-up position. moveUp still
	// stacks the upper puyo of a vertical piece. A puyo with no free cell means no placement.
	for (int k = 0; k < n; k++) {
		const int startY = std::min(m_pos[k].y, maxHeight - 1);
		bool landed = false;
		int i = 0;
		while (m_player->m_activeField->isEmpty(m_pos[k].x, startY - i) && i < maxHeight) {
			tempPos[k].x = m_pos[k].x;
			tempPos[k].y = startY - i;
			landed = true;

			i++;
		}
		if (!landed) {
			return 0;
		}
		if (moveUp[k]) {
			tempPos[k].y += 1;
		}
	}

	// Set colors
	colors[0] = m_color1;
	colors[1] = m_color2;
	if (m_type == MovePuyoType::TRIPLET_R) {
		colors[1] = m_color1;
		colors[2] = m_color2;
	} else if (m_type == MovePuyoType::QUADRUPLET) {
		if (m_rotation == 0) {
			colors[0] = m_color2;
			colors[1] = m_color2;
			colors[2] = m_color1;
			colors[3] = m_color1;
		} else if (m_rotation == 1) {
			colors[0] = m_color2;
			colors[1] = m_color1;
			colors[2] = m_color2;
			colors[3] = m_color1;
		} else if (m_rotation == 2) {
			colors[0] = m_color1;
			colors[1] = m_color1;
			colors[2] = m_color2;
			colors[3] = m_color2;
		} else if (m_rotation == 3) {
			colors[0] = m_color1;
			colors[1] = m_color2;
			colors[2] = m_color1;
			colors[3] = m_color2;
		}
	} else if (m_type == MovePuyoType::BIG) {
		colors[0] = m_color1;
		colors[1] = m_color1;
		colors[2] = m_color1;
		colors[3] = m_color1;
	}
	return n;
}

int AI::predictChain()
{
	PosVectorInt tempPos[4] {};
	int colors[4] {};
	const int n = land(tempPos, colors);
	if (n == 0)
		return 0;
	return m_player->m_activeField->virtualChain(tempPos, n, colors);
}

// Hard: how good a resting place is for building. Same colors touching score, height and the
// spawn column cost. kNoPlace if the piece cannot go there.
int AI::buildScore()
{
	PosVectorInt tempPos[4] {};
	int colors[4] {};
	const int n = land(tempPos, colors);
	if (n == 0)
		return kNoPlace;

	const Field* field = m_player->m_activeField;
	const FieldProp prop = field->getProperties();
	constexpr int kSpawnColumn = 2;
	const PosVectorInt around[4] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
	int score = 0;
	for (int k = 0; k < n; k++) {
		const PosVectorInt p = tempPos[k];
		if (p.x < 0 || p.y < 0 || p.y >= prop.gridY)
			return kNoPlace;
		for (const PosVectorInt& d : around) {
			if (field->getColor(p.x + d.x, p.y + d.y) == colors[k])
				score += 4;
		}
		// The other puyos of the same piece
		for (int other = k + 1; other < n; other++) {
			const int dx = tempPos[other].x - p.x;
			const int dy = tempPos[other].y - p.y;
			if (colors[other] == colors[k] && dx * dx + dy * dy == 1)
				score += 2;
		}
		score -= p.y;
		if (p.x == kSpawnColumn && p.y >= prop.gridY - 6)
			score -= 40;
	}
	return score;
}

}
