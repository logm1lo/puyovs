#pragma once

// Release version, set by CMake from project(VERSION).
#ifndef PUYOVS_VERSION_STR
#define PUYOVS_VERSION_STR "32.1.1"
#endif

// User agent for HTTP requests (honest, no browser spoofing)
#define PUYOVS_USER_AGENT "PuyoVS/" PUYOVS_VERSION_STR
