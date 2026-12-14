cmake_minimum_required(VERSION 3.21)
project(puyovs VERSION 32.4.0)

set(CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/CMakeModules/" ${CMAKE_MODULE_PATH})

# Improves IDE support.
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# Automatically set up compile_commands.json
option(SETUP_COMPILE_COMMANDS "Automatically set up compile_commands.json" ON)
if(SETUP_COMPILE_COMMANDS)
  set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E create_symlink
      ${CMAKE_BINARY_DIR}/compile_commands.json
      ${CMAKE_CURRENT_SOURCE_DIR}/compile_commands.json
  )
endif()

# Path setup.
if(WIN32)
  # Per user, no admin rights: only that user can change the files. C:\PuyoVS, the old default,
  # let every signed-in user replace PuyoVS.exe or its DLLs. The game finds its data next to the
  # executable at runtime, so the prefix is not compiled in on Windows.
  if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT AND DEFINED ENV{LOCALAPPDATA})
    file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}/Programs/PuyoVS" _pvs_default_prefix)
    set(CMAKE_INSTALL_PREFIX "${_pvs_default_prefix}" CACHE PATH "default install path" FORCE)
  endif()
endif()
# Relative to the install prefix, so `cmake --install --prefix <dir>` (the release packaging)
# can put the game somewhere else than the prefix it was configured with.
if(WIN32)
  set(bindir  "."            CACHE STRING "Executables, relative to the install prefix")
  set(datadir "."            CACHE STRING "Game data, relative to the install prefix")
else()
  set(bindir  "bin"          CACHE STRING "Executables, relative to the install prefix")
  set(datadir "share/puyovs" CACHE STRING "Game data, relative to the install prefix")
endif()

add_definitions("-DPREFIX=\"${CMAKE_INSTALL_PREFIX}\"")

# Options
option(PVS_RELEASE_CHECK "Show a notice when a newer release of this fork is on GitHub (never downloads anything)" ON)
set(PVS_RELEASE_REPO "logm1lo/puyovs" CACHE STRING "GitHub owner/repo used by the release check")
option(ENABLE_ASAN "Enables AddressSanitizer" OFF)
include(Hardening)

if(PVS_RELEASE_CHECK)
  add_definitions(-DPUYOVS_RELEASE_CHECK=1 "-DPUYOVS_RELEASE_REPO=\"${PVS_RELEASE_REPO}\"")
endif()
add_definitions("-DPUYOVS_VERSION_STR=\"${PROJECT_VERSION}\"")

if(ENABLE_ASAN)
  message(STATUS "Enabling ASAN")

  if(MSVC)
    # Disable <vector> ASAN. Otherwise Qt needs ASAN too.
    add_definitions(-D_DISABLE_VECTOR_ANNOTATION)

    set(ASAN_LIB_ARCH ${MSVC_CXX_ARCHITECTURE_ID})
    string(TOLOWER ${ASAN_LIB_ARCH} ASAN_LIB_ARCH)
    if(ASAN_LIB_ARCH STREQUAL "x86")
      set(ASAN_LIB_ARCH "i386")
    elseif(ASAN_LIB_ARCH STREQUAL "x64")
      set(ASAN_LIB_ARCH "x86_64")
    endif()

    link_libraries(clang_rt.asan_dynamic-${ASAN_LIB_ARCH} clang_rt.asan_dynamic_runtime_thunk-${ASAN_LIB_ARCH})
    add_link_options(/incremental:no /wholearchive:clang_rt.asan_dynamic_runtime_thunk-${ASAN_LIB_ARCH}.lib)
  else()
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address)
  endif()
endif()

if(MSVC)
  # Disable inactionable warnings.
  # Secure CRT functions are not portable, so we won't use them.
  add_definitions(-D_CRT_SECURE_NO_WARNINGS)
endif()

set(OPT_DEF_LIBC ON)

# Fuzz builds: coverage instrumentation (and UBSan) for every library the harnesses link, not just
# the harness files. Without this libFuzzer gets no feedback from the parsers it is testing.
# Under ClusterFuzzLite (PVS_FUZZ_ENGINE set, see fuzz/CMakeLists.txt) CFLAGS and CXXFLAGS already
# carry the sanitizer and coverage flags for the run, so nothing is added here.
option(PVS_FUZZ "Build libFuzzer targets in fuzz/" OFF)
set(PVS_FUZZ_ENGINE "" CACHE STRING "Fuzzing engine link flags from the environment (empty: libFuzzer + ASan + UBSan)")
if(PVS_FUZZ AND NOT PVS_FUZZ_ENGINE)
  add_compile_options(-fsanitize=fuzzer-no-link,undefined -fno-sanitize-recover=undefined)
  add_link_options(-fsanitize=undefined)
endif()

include(ThirdParty/zlib-ng/config.cmake)
include(ThirdParty/glm/config.cmake)
include(ThirdParty/jsoncpp/config.cmake)
include(ThirdParty/libspng/config.cmake)
if(NOT ANDROID)
  # Android has its own sound (AAudio) and no SDL.
  include(ThirdParty/sdl/config.cmake)
  include(ThirdParty/sdl-ttf/config.cmake)
endif()
include(ThirdParty/vgmstream/config.cmake)
include(ThirdParty/enet/config.cmake)
include(ThirdParty/vorbis/config.cmake)

# Add sub-projects.
add_subdirectory(Audiolib)
add_subdirectory(Client)
add_subdirectory(Inputlib)
add_subdirectory(Puyolib)
add_subdirectory(PVS_ENet)
add_subdirectory(PvsServer)
if(NOT ANDROID)
  # Desktop-only tools: the SDL test programs, the experimental SDL client and the server.
  add_subdirectory(Audiotest)
  add_subdirectory(ClientNG)
  add_subdirectory(Inputtest)
  add_subdirectory(Server)
endif()

# Tests (they run on the build machine, so not in a cross build for Android)
if(ANDROID)
  set(PVS_BUILD_TESTS_DEFAULT OFF)
else()
  set(PVS_BUILD_TESTS_DEFAULT ON)
endif()
option(PVS_BUILD_TESTS "Build the regression tests" ${PVS_BUILD_TESTS_DEFAULT})
if(PVS_BUILD_TESTS)
  enable_testing()
  add_subdirectory(Tests)
endif()

# Fuzzing (clang only)
if(PVS_FUZZ)
  add_subdirectory(fuzz)
endif()

# Hardening for our own targets only (ThirdParty keeps its flags).
foreach(t PuyoVS puyovs-server PvsServerCli Puyolib Inputlib Audiolib PVS_ENet PvsServer test_audio_device test_assetcopy
          test_netmessage test_packet test_releasecheck test_updater test_formatmessage test_credentialstore test_playlisturl test_vorbis_comments test_richtext test_enet_limits test_audio_stream test_json_files test_animation test_replay test_gameaudio test_rulesdialog test_chatlogpath
          test_paths test_importdata test_imageload test_pvs_client test_room_server test_frame test_tls_backend test_host_identity test_net_policy test_tls_host test_invite test_tls_client test_tls_room test_room_thread test_server_options)
  if(TARGET ${t})
    pvs_harden(${t})
    if(WIN32)
      # windows.h otherwise defines min and max as macros, which breaks std::min/std::max.
      target_compile_definitions(${t} PRIVATE NOMINMAX)
    endif()
  endif()
endforeach()

# CPack support.
set(CPACK_SET_DESTDIR                 ON)
set(CPACK_PACKAGE_NAME                "puyovs")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A Puyo Puyo fan game")
set(CPACK_PACKAGE_VENDOR              "Puyo Nexus")
set(CPACK_PACKAGE_VERSION_MAJOR       "32")
set(CPACK_PACKAGE_VERSION_MINOR       "0")
set(CPACK_PACKAGE_VERSION_PATCH       "0")
set(CPACK_RPM_PACKAGE_GROUP           "Amusements/Games")
set(CPACK_RPM_PACKAGE_LICENSE         "GPLv3")
set(CPACK_DEBIAN_PACKAGE_SECTION      "Games")
set(CPACK_SOURCE_GENERATOR            "TGZ;TBZ2;ZIP")
set(CPACK_SOURCE_IGNORE_FILES         "\\\\.#;/#;.*~;\\\\.swp;/\\\\.git")
list(APPEND CPACK_SOURCE_IGNORE_FILES "${CMAKE_BINARY_DIR}")
include(CPack)
