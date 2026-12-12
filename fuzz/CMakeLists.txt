# libFuzzer targets. Configure with clang and -DPVS_FUZZ=ON, for example:
#   CC=clang CXX=clang++ cmake -S . -B .build-fuzz -G Ninja -DPVS_FUZZ=ON -DENABLE_ASAN=ON \
#     -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_POLICY_VERSION_MINIMUM=3.5
#   cmake --build .build-fuzz --target fuzz_message fuzz_packet fuzz_animation_xml fuzz_replay fuzz_release_json fuzz_update_manifest fuzz_vorbis fuzz_room_server fuzz_frame
#   .build-fuzz/fuzz/fuzz_message fuzz/corpus/message -max_total_time=600

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "PVS_FUZZ needs clang (libFuzzer)")
endif()

# OSS-Fuzz and ClusterFuzzLite pass their sanitizer flags in CFLAGS/CXXFLAGS and the engine in
# LIB_FUZZING_ENGINE; .clusterfuzzlite/build.sh hands that over as PVS_FUZZ_ENGINE. Without it,
# the targets use libFuzzer with ASan and UBSan. (PVS_FUZZ_ENGINE is declared in the top-level
# CMakeLists.txt.)

function(pvs_fuzzer name)
  add_executable(${name} ${name}.cpp)
  if(PVS_FUZZ_ENGINE)
    separate_arguments(_engine UNIX_COMMAND "${PVS_FUZZ_ENGINE}")
    target_link_options(${name} PRIVATE ${_engine})
  else()
    target_compile_options(${name} PRIVATE -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined)
    target_link_options(${name} PRIVATE -fsanitize=fuzzer,address,undefined)
  endif()
  target_compile_features(${name} PRIVATE cxx_std_17)
  target_link_libraries(${name} ${ARGN})
  # Same warnings (and -Werror with PVS_WERROR) as the rest of our code.
  pvs_harden(${name})
endfunction()

pvs_fuzzer(fuzz_message Puyolib::Puyolib)
pvs_fuzzer(fuzz_packet PVS_ENet)
pvs_fuzzer(fuzz_room_server PvsServer)
pvs_fuzzer(fuzz_frame PvsServer)
pvs_fuzzer(fuzz_animation_xml Puyolib::Puyolib)
pvs_fuzzer(fuzz_replay Puyolib::Puyolib)
pvs_fuzzer(fuzz_vorbis Audiolib::Audiolib)
target_compile_definitions(fuzz_vorbis PRIVATE ALIB_OGG_SUPPORT)
target_include_directories(fuzz_vorbis PRIVATE ${PROJECT_SOURCE_DIR}/Audiolib ${PROJECT_SOURCE_DIR}/Audiolib/include/alib)

find_package(Qt6 6.4 COMPONENTS Core Network REQUIRED)
pvs_fuzzer(fuzz_release_json Qt6::Core Qt6::Network)
target_sources(fuzz_release_json PRIVATE ../Client/releasecheck.cpp ../Client/releasecheck.h)
set_target_properties(fuzz_release_json PROPERTIES AUTOMOC ON)

find_package(OpenSSL 3.0 REQUIRED)
pvs_fuzzer(fuzz_update_manifest Qt6::Core OpenSSL::Crypto)
target_sources(fuzz_update_manifest PRIVATE ../Client/updatecheck.cpp ../Client/updatecheck.h)
