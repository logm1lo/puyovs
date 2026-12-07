# libFuzzer targets. Configure with clang and -DPVS_FUZZ=ON, for example:
#   CC=clang CXX=clang++ cmake -S . -B .build-fuzz -G Ninja -DPVS_FUZZ=ON -DENABLE_ASAN=ON \
#     -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_POLICY_VERSION_MINIMUM=3.5
#   cmake --build .build-fuzz --target fuzz_message fuzz_packet
#   .build-fuzz/fuzz/fuzz_message fuzz/corpus/message -max_total_time=600

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "PVS_FUZZ needs clang (libFuzzer)")
endif()

function(pvs_fuzzer name)
  add_executable(${name} ${name}.cpp)
  target_compile_options(${name} PRIVATE -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined)
  target_link_options(${name} PRIVATE -fsanitize=fuzzer,address,undefined)
  target_compile_features(${name} PRIVATE cxx_std_17)
  target_link_libraries(${name} ${ARGN})
endfunction()

pvs_fuzzer(fuzz_message Puyolib::Puyolib)
pvs_fuzzer(fuzz_packet PVS_ENet)
