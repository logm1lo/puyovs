# libvorbis (decoder and vorbisfile) and libogg: Xiph, BSD-3-Clause.
#
# The system libraries are used when pkg-config finds them, so distro security patches apply.
# Otherwise (Windows, or PVS_BUNDLED_VORBIS=ON) they are built from the pinned submodules
# ThirdParty/ogg/ogg (v1.3.6) and ThirdParty/vorbis/vorbis (master c2aa86b0, v1.3.7 plus 21
# commits; the last release is from 2020 and master adds fixes for undefined shifts, one of them
# in codebook setup for every file). libvorbis's own CMake only finds an installed libogg, so the
# sources are listed here, as for ENet. The encoder (vorbisenc), tools and examples are not built.
#
# Either way the result is one target: PVS::vorbisfile.
#
# Builds the project ships itself (the linux-release preset, the Flatpak manifest, Windows) use
# the submodules, so they get the local fixes below. Distro packages keep the default and use the
# system library, as distro policy asks; VorbisReader avoids the two crashes there on its own.
#
# Fuzz builds (PVS_FUZZ) always use the submodules, so libvorbis is built with the same sanitizer
# and coverage instrumentation as the fuzz targets.

option(PVS_BUNDLED_VORBIS "Build libogg and libvorbis from the submodules even if the system has them" OFF)

# pkg_check_modules caches its result, so the choice is kept in a normal variable: turning
# PVS_BUNDLED_VORBIS or PVS_FUZZ on in an existing build tree then switches to the submodules.
set(PVS_VORBIS_SYSTEM OFF)
if(NOT PVS_BUNDLED_VORBIS AND NOT PVS_FUZZ)
  find_package(PkgConfig)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(PVS_VORBISFILE QUIET IMPORTED_TARGET GLOBAL vorbisfile vorbis ogg)
  endif()
  if(PVS_VORBISFILE_FOUND AND TARGET PkgConfig::PVS_VORBISFILE)
    set(PVS_VORBIS_SYSTEM ON)
  endif()
endif()

if(PVS_VORBIS_SYSTEM)
  add_library(PVS::vorbisfile ALIAS PkgConfig::PVS_VORBISFILE)
  message(STATUS "libvorbis/libogg: system (${PVS_VORBISFILE_vorbisfile_VERSION})")
else()
  set(PVS_OGG_DIR ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/ogg/ogg)
  set(PVS_VORBIS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/vorbis/vorbis)
  if(NOT EXISTS ${PVS_OGG_DIR}/src/framing.c OR NOT EXISTS ${PVS_VORBIS_DIR}/lib/vorbisfile.c)
    message(FATAL_ERROR "libvorbis/libogg not found on the system and the submodules are missing: "
      "git submodule update --init ThirdParty/ogg/ogg ThirdParty/vorbis/vorbis")
  endif()

  # ogg/config_types.h, as upstream's CMake makes it.
  include(CheckIncludeFiles)
  check_include_files(inttypes.h INCLUDE_INTTYPES_H)
  check_include_files(stdint.h INCLUDE_STDINT_H)
  check_include_files(sys/types.h INCLUDE_SYS_TYPES_H)
  foreach(v INCLUDE_INTTYPES_H INCLUDE_STDINT_H INCLUDE_SYS_TYPES_H)
    if(${v})
      set(${v} 1)
    else()
      set(${v} 0)
    endif()
  endforeach()
  set(SIZE16 int16_t)
  set(USIZE16 uint16_t)
  set(SIZE32 int32_t)
  set(USIZE32 uint32_t)
  set(SIZE64 int64_t)
  set(USIZE64 uint64_t)
  set(PVS_OGG_GEN ${CMAKE_CURRENT_BINARY_DIR}/ThirdParty/ogg/include)
  configure_file(${PVS_OGG_DIR}/include/ogg/config_types.h.in ${PVS_OGG_GEN}/ogg/config_types.h @ONLY)

  add_library(pvs_ogg STATIC
    ${PVS_OGG_DIR}/src/bitwise.c
    ${PVS_OGG_DIR}/src/framing.c
  )
  target_include_directories(pvs_ogg SYSTEM PUBLIC ${PVS_OGG_DIR}/include ${PVS_OGG_GEN})

  # Fixes for libvorbis bugs found by fuzz_vorbis, present in 1.3.7 and in master c2aa86b0
  # (checked 2026-12-09). Each patched file is copied into the build tree with its replacements;
  # configure stops if an old text is missing, so a submodule update cannot drop a fix silently.
  # The system library on Linux does not get these; VorbisReader works around the crash itself.
  set(PVS_VORBIS_SOURCES)
  function(pvs_patch_vorbis_source file count)
    set(in ${PVS_VORBIS_DIR}/lib/${file}.c)
    set(out ${CMAKE_CURRENT_BINARY_DIR}/ThirdParty/vorbis/${file}.c)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${in})
    file(READ ${in} src)
    foreach(n RANGE 1 ${count})
      string(FIND "${src}" "${PVS_PATCH_OLD${n}}" pos)
      if(pos EQUAL -1)
        message(FATAL_ERROR "libvorbis lib/${file}.c changed: re-check fix ${n} in ${CMAKE_CURRENT_FUNCTION_LIST_FILE}")
      endif()
      string(REPLACE "${PVS_PATCH_OLD${n}}" "${PVS_PATCH_NEW${n}}" src "${src}")
    endforeach()
    file(WRITE ${out}.tmp "${src}")
    configure_file(${out}.tmp ${out} COPYONLY)
    set(PVS_VORBIS_SOURCES ${PVS_VORBIS_SOURCES} ${out} PARENT_SCOPE)
  endfunction()

  # vorbisfile.c: _bisect_forward_serialno leaks next_serialno_list, and vi and vc when the
  # recursive call fails, when opening a chained file fails part way. A crafted file leaks a few
  # bytes per BOS page, once per load. Seed: fuzz/corpus/vorbis/leak_serialno_list.
  set(PVS_PATCH_OLD1 [=[
    ret=_fetch_headers(vf,&vi,&vc,&next_serialno_list,&next_serialnos,NULL);
    if(ret)return(ret);
]=])
  set(PVS_PATCH_NEW1 [=[
    ret=_fetch_headers(vf,&vi,&vc,&next_serialno_list,&next_serialnos,NULL);
    if(ret){
      /* PuyoVS: the list was leaked here */
      if(next_serialno_list)_ogg_free(next_serialno_list);
      return(ret);
    }
]=])
  set(PVS_PATCH_OLD2 [=[
                                 next_serialno_list,next_serialnos,m+1);
    if(ret)return(ret);

    if(next_serialno_list)_ogg_free(next_serialno_list);
]=])
  set(PVS_PATCH_NEW2 [=[
                                 next_serialno_list,next_serialnos,m+1);
    /* PuyoVS: the list, vi and vc were leaked when the recursive call failed */
    if(next_serialno_list)_ogg_free(next_serialno_list);
    if(ret){
      vorbis_info_clear(&vi);
      vorbis_comment_clear(&vc);
      return(ret);
    }
]=])
  pvs_patch_vorbis_source(vorbisfile 2)

  # block.c: when a codebook fails decoder setup, _vds_shared_init frees the source books but
  # keeps ci->fullbooks, zeroed from the failing book on. The next vorbis_synthesis_init on the
  # same stream (vorbisfile retries on the next read or seek) skips the rebuild and decodes with
  # the zeroed books, which divides by zero in res0.c. Free them so the retry fails cleanly.
  # Test: Tests/data/zero_book_reinit.ogg.
  set(PVS_PATCH_OLD1 [=[
 abort_books:
  for(i=0;i<ci->books;i++){
    if(ci->book_param[i]!=NULL){
      vorbis_staticbook_destroy(ci->book_param[i]);
      ci->book_param[i]=NULL;
    }
  }
]=])
  set(PVS_PATCH_NEW1 [=[
 abort_books:
  for(i=0;i<ci->books;i++){
    if(ci->book_param[i]!=NULL){
      vorbis_staticbook_destroy(ci->book_param[i]);
      ci->book_param[i]=NULL;
    }
  }
  /* PuyoVS: do not keep half-built books for the next init to use */
  if(ci->fullbooks){
    for(i=0;i<ci->books;i++)
      vorbis_book_clear(ci->fullbooks+i);
    _ogg_free(ci->fullbooks);
    ci->fullbooks=NULL;
  }
]=])
  pvs_patch_vorbis_source(block 1)

  foreach(f mdct smallft envelope window lsp lpc analysis synthesis psy info floor1 floor0
            res0 mapping0 registry codebook sharedbook lookup bitrate)
    list(APPEND PVS_VORBIS_SOURCES ${PVS_VORBIS_DIR}/lib/${f}.c)
  endforeach()
  add_library(pvs_vorbisfile STATIC ${PVS_VORBIS_SOURCES})
  target_include_directories(pvs_vorbisfile SYSTEM PUBLIC ${PVS_VORBIS_DIR}/include)
  target_include_directories(pvs_vorbisfile PRIVATE ${PVS_VORBIS_DIR}/lib)
  target_link_libraries(pvs_vorbisfile PUBLIC pvs_ogg)
  if(MSVC)
    target_compile_definitions(pvs_vorbisfile PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
  else()
    target_link_libraries(pvs_vorbisfile PRIVATE m)
  endif()
  add_library(PVS::vorbisfile ALIAS pvs_vorbisfile)
  message(STATUS "libvorbis/libogg: bundled submodules (vorbis 1.3.7+21 with PuyoVS fixes, ogg 1.3.6)")
endif()
