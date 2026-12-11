# Compiler and linker hardening for our own targets.
#
# pvs_harden(<target>) adds the flags below to one target. Third-party code under ThirdParty/
# keeps its own flags. Every flag is probed first, so older compilers simply skip what they lack.
# tools/check-hardening.sh and tools/check-hardening.ps1 verify the result on the built binaries.

include_guard(GLOBAL)
include(CheckCXXCompilerFlag)
include(CheckLinkerFlag)
include(CheckPIESupported)

option(PVS_HARDENING "Build our own code with hardening flags" ON)
# Off by default so a newer compiler's new warning cannot break a distro or user build. The Linux
# presets in CMakePresets.json turn it on for development and CI. Only applies with PVS_HARDENING,
# since that is what turns the warnings on.
option(PVS_WERROR "Treat warnings in our own code as errors" OFF)

# Position independent executables everywhere (also needed for static libs linked into a PIE).
check_pie_supported(LANGUAGES C CXX)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(_pvs_compile_flags)
set(_pvs_link_flags)
set(_pvs_definitions)

function(_pvs_try_compile_flag flag)
  string(MAKE_C_IDENTIFIER "PVS_CXX_HAS${flag}" var)
  check_cxx_compiler_flag("${flag}" ${var})
  if(${var})
    list(APPEND _pvs_compile_flags "${flag}")
    set(_pvs_compile_flags "${_pvs_compile_flags}" PARENT_SCOPE)
  endif()
endfunction()

function(_pvs_try_link_flag flag)
  string(MAKE_C_IDENTIFIER "PVS_LD_HAS${flag}" var)
  check_linker_flag(CXX "${flag}" ${var})
  if(${var})
    list(APPEND _pvs_link_flags "${flag}")
    set(_pvs_link_flags "${_pvs_link_flags}" PARENT_SCOPE)
  endif()
endfunction()

if(PVS_HARDENING)
  if(MSVC)
    # /sdl: extra security checks and warnings as errors for banned CRT use.
    # /guard:cf: Control Flow Guard. /permissive-: standard conformance (Qt 6 needs it anyway).
    list(APPEND _pvs_compile_flags /W4 /sdl /GS /guard:cf /permissive- /Zc:__cplusplus)
    list(APPEND _pvs_link_flags /DYNAMICBASE /NXCOMPAT /GUARD:CF)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
      list(APPEND _pvs_link_flags /HIGHENTROPYVA)
    endif()
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
      # Hardware-enforced stack protection (shadow stack) on CPUs that support it.
      list(APPEND _pvs_link_flags /CETCOMPAT)
    endif()
  else()
    # Warnings that catch the bug classes fixed in Phase 1.
    list(APPEND _pvs_compile_flags -Wall -Wextra -Wformat=2 -Wimplicit-fallthrough)
    list(APPEND _pvs_compile_flags -Werror=format-security)

    _pvs_try_compile_flag(-fstack-protector-strong)
    _pvs_try_compile_flag(-fstack-clash-protection)
    _pvs_try_compile_flag(-ftrivial-auto-var-init=zero)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|i.86")
      _pvs_try_compile_flag(-fcf-protection=full)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
      _pvs_try_compile_flag(-mbranch-protection=standard)
    endif()

    # Bounds checks in libstdc++ containers (operator[] on vector, string...). Cheap, and turns
    # silent out-of-bounds access into an abort.
    list(APPEND _pvs_definitions _GLIBCXX_ASSERTIONS)

    # _FORTIFY_SOURCE needs optimization and conflicts with ASan. Distros often pass their own
    # value in CFLAGS, so undefine first.
    if(NOT ENABLE_ASAN)
      # Both go in compile options: CMake puts definitions before options, so a -D in
      # definitions would be cancelled by the -U here.
      list(APPEND _pvs_compile_flags "$<$<NOT:$<CONFIG:Debug>>:-U_FORTIFY_SOURCE;-D_FORTIFY_SOURCE=3>")
    endif()

    if(WIN32)
      # MinGW
      _pvs_try_link_flag(-Wl,--dynamicbase)
      _pvs_try_link_flag(-Wl,--nxcompat)
      _pvs_try_link_flag(-Wl,--high-entropy-va)
    elseif(NOT APPLE)
      _pvs_try_link_flag(-Wl,-z,relro)
      _pvs_try_link_flag(-Wl,-z,now)
      _pvs_try_link_flag(-Wl,-z,noexecstack)
      _pvs_try_link_flag(-Wl,--as-needed)
    endif()
  endif()
  # Code generation flags (no warnings, no FORTIFY) also go to third-party code built after this
  # file is included. CET marking needs every linked object to have it.
  if(NOT MSVC)
    foreach(flag -fstack-protector-strong -fstack-clash-protection -fcf-protection=full -mbranch-protection=standard)
      if("${flag}" IN_LIST _pvs_compile_flags)
        add_compile_options(${flag})
      endif()
    endforeach()
  endif()
  if(PVS_WERROR)
    if(MSVC)
      list(APPEND _pvs_compile_flags /WX)
    else()
      list(APPEND _pvs_compile_flags -Werror)
    endif()
  endif()
  message(STATUS "Hardening flags: ${_pvs_compile_flags} ${_pvs_definitions}")
  message(STATUS "Hardening link flags: ${_pvs_link_flags}")
endif()

function(pvs_harden target)
  if(NOT PVS_HARDENING)
    return()
  endif()
  target_compile_options(${target} PRIVATE ${_pvs_compile_flags})
  target_compile_definitions(${target} PRIVATE ${_pvs_definitions})
  get_target_property(type ${target} TYPE)
  if(type STREQUAL "EXECUTABLE" OR type STREQUAL "SHARED_LIBRARY" OR type STREQUAL "MODULE_LIBRARY")
    target_link_options(${target} PRIVATE ${_pvs_link_flags})
  endif()
endfunction()
