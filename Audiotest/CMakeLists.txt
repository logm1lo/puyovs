find_package(Qt6 6.4 COMPONENTS Network REQUIRED)
add_executable(Audiotest main.cpp)
target_link_libraries(Audiotest Audiolib::Audiolib Qt6::Network)
target_compile_features(Audiotest PUBLIC cxx_std_17)
