// NextPuyo's constructor used to read m_orientation and m_sign before setting them. Building it
// over memory full of a non-boolean byte makes UBSan (the ASan + UBSan build) stop on such a read.

#include "check.h"

#include "../Puyolib/NextPuyo.h"

#include <cstring>
#include <new>

int main()
{
	alignas(ppvs::NextPuyo) unsigned char storage[sizeof(ppvs::NextPuyo)];
	std::memset(storage, 0x1e, sizeof storage);
	auto* next = new (storage) ppvs::NextPuyo;
	CHECK(next->getOrientation() == 1);
	next->~NextPuyo();
	TEST_MAIN_END();
}
