// The Qt 5 client starts through XWayland on a Wayland session (QGLWidget shows no window under
// native Wayland), unless the user picked a platform.

#include "../Client/qpadefault.h"
#include "check.h"

#include <cstring>

static bool isXcb(const char* p)
{
	return p != nullptr && std::strcmp(p, "xcb") == 0;
}

int main()
{
	// args: QT_QPA_PLATFORM set, -platform given, WAYLAND_DISPLAY set, DISPLAY set
	CHECK(isXcb(defaultQpaPlatform(false, false, true, true)));
	CHECK(defaultQpaPlatform(true, false, true, true) == nullptr); // QT_QPA_PLATFORM=wayland wins
	CHECK(defaultQpaPlatform(false, true, true, true) == nullptr); // -platform wins
	CHECK(defaultQpaPlatform(false, false, true, false) == nullptr); // no XWayland: leave it to Qt
	CHECK(defaultQpaPlatform(false, false, false, true) == nullptr); // plain X11 session
	CHECK(defaultQpaPlatform(false, false, false, false) == nullptr);
	return g_failures == 0 ? 0 : 1;
}
