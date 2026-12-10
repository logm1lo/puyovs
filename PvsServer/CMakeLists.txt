# The private room server: the room protocol (RoomServer) and, later, the TLS host around it.
add_library(PvsServer STATIC
    FrameCodec.cpp
    FrameCodec.h
    RoomServer.cpp
    RoomServer.h
)

target_link_libraries(PvsServer PUBLIC PVS_ENet)
target_include_directories(PvsServer PUBLIC .)
target_compile_features(PvsServer PUBLIC cxx_std_17)
