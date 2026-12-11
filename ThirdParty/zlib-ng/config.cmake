find_package(ZLIB)
if(NOT ZLIB_FOUND)
  set(ZLIB_ENABLE_TESTS OFF)
  set(ZLIB_COMPAT ON)
  option(BUILD_SHARED_LIBS "Build shared library" OFF)
  set(PVS_ZLIB_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/zlib-ng/zlib-ng)
  set(PVS_ZLIB_BINARY_DIR ${CMAKE_BINARY_DIR}/ThirdParty/zlib-ng/zlib-ng)
  add_subdirectory(${PVS_ZLIB_SOURCE_DIR} ${PVS_ZLIB_BINARY_DIR} EXCLUDE_FROM_ALL)
  # Needed so that other projects will use this version
  add_library(ZLIB::ZLIB ALIAS zlib)
  # zlib.h is in the source folder, the generated zconf.h in the build folder.
  set(ZLIB_INCLUDE_DIRS ${PVS_ZLIB_SOURCE_DIR} ${PVS_ZLIB_BINARY_DIR})
  set(ZLIB_LIBRARIES ZLIB::ZLIB)
  # Every later find_package(ZLIB) (libspng, FreeType in SDL_ttf) takes the early return in
  # CMakeModules/FindZLIB.cmake and uses this copy. A normal variable, not a cache entry: the
  # find_package(ZLIB) above leaves a normal ZLIB_FOUND=FALSE that would hide a cache entry
  # (policy CMP0126), and a cached TRUE would skip this block on the next configure run,
  # leaving no ZLIB::ZLIB target.
  set(ZLIB_FOUND TRUE)
endif()
