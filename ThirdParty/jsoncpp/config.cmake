# jsoncpp: the system library when there is one, so distribution security fixes apply. Its CMake
# package first, then pkg-config (Arch and some others ship only jsoncpp.pc), then the pinned
# submodule.
find_package(jsoncpp CONFIG QUIET)
if(NOT jsoncpp_FOUND)
  find_package(PkgConfig QUIET)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(PVS_JSONCPP QUIET IMPORTED_TARGET GLOBAL jsoncpp)
  endif()
  if(PVS_JSONCPP_FOUND)
    add_library(JsonCpp::JsonCpp ALIAS PkgConfig::PVS_JSONCPP)
    message(STATUS "jsoncpp ${PVS_JSONCPP_VERSION} from pkg-config")
  else()
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/jsoncpp/jsoncpp EXCLUDE_FROM_ALL)
    add_library(JsonCpp::JsonCpp ALIAS jsoncpp_static)
    message(STATUS "jsoncpp: bundled submodule")
  endif()
endif()
