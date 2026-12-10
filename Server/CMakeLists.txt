# puyovs-server: a private room without the game, on the command line.

# The option and password-file parsing, shared with its test.
add_library(PvsServerCli STATIC
    ServerOptions.cpp
    ServerOptions.h
)
target_link_libraries(PvsServerCli PUBLIC PvsServer)
target_include_directories(PvsServerCli PUBLIC .)
target_compile_features(PvsServerCli PUBLIC cxx_std_17)

add_executable(puyovs-server main.cpp)
target_link_libraries(puyovs-server PRIVATE PvsServerCli)
target_compile_features(puyovs-server PRIVATE cxx_std_17)

include(GNUInstallDirs)
install(TARGETS puyovs-server DESTINATION ${CMAKE_INSTALL_BINDIR})
