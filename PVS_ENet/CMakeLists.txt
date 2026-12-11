add_library(PVS_ENet STATIC
    PVS_Channel.cpp
    PVS_Channel.h
    PVS_Client.cpp
    PVS_Client.h
    EnetTransport.cpp
    EnetTransport.h
    PVS_Limits.cpp
    PVS_Limits.h
    PVS_Packet.cpp
    PVS_Packet.h
    PVS_Peer.cpp
    PVS_Peer.h
    PVS_Server.cpp
    PVS_Server.h
    PVS_Transport.h
)

target_link_libraries(PVS_ENet ENet)
target_include_directories(PVS_ENet PUBLIC .)

target_compile_features(PVS_ENet PUBLIC cxx_std_17)
