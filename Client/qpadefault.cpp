#include "qpadefault.h"

const char* defaultQpaPlatform(bool qpaSet, bool platformArg, bool wayland, bool x11)
{
	if (qpaSet || platformArg || !wayland || !x11) {
		return nullptr;
	}
	return "xcb";
}
