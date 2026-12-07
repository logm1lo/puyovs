#pragma once

// Release version, set by CMake from project(VERSION).
#ifndef PUYOVS_VERSION_STR
#define PUYOVS_VERSION_STR "32.0.0"
#endif

// User agent for HTTP requests (honest, no browser spoofing)
#define PUYOVS_USER_AGENT "PuyoVS/" PUYOVS_VERSION_STR
