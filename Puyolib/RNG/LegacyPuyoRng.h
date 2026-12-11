#pragma once

#include "PuyoRng.h"

#include <memory>

class MersenneTwister;

class LegacyPuyoRng final : public PuyoRng {
public:
	LegacyPuyoRng(uint32_t seed, int index);
	~LegacyPuyoRng() override;

	Piece next(int colors) override;

private:
	std::unique_ptr<MersenneTwister> m_mt;
};
