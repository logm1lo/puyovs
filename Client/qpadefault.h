#pragma once

// The Qt platform plugin to force at startup, or nullptr to let Qt choose. The client showed no
// window under native Wayland (upstream #44), so on a Wayland session with XWayland available it
// starts through XWayland ("xcb"). A QT_QPA_PLATFORM the user set, or a -platform argument,
// always wins. Remove this once native Wayland is confirmed to work.
const char* defaultQpaPlatform(bool qpaSet, bool platformArg, bool wayland, bool x11);
