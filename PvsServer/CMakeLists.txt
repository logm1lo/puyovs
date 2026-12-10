# The private room server: the room protocol (RoomServer), the host's TLS identity
# (HostIdentity), where it may listen (NetPolicy), the TLS host around them (TlsRoomHost), and
# the invites guests join with (Invite) and the client side of the connection
# (TlsClientTransport). RoomSetup and RoomHostThread are what puyovs-server and the game's
# Host room button share.
add_library(PvsServer STATIC
    FrameCodec.cpp
    FrameCodec.h
    HostIdentity.cpp
    HostIdentity.h
    Invite.cpp
    Invite.h
    NetPolicy.cpp
    NetPolicy.h
    RoomHostThread.cpp
    RoomHostThread.h
    RoomServer.cpp
    RoomServer.h
    RoomSetup.cpp
    RoomSetup.h
    TlsBackend.cpp
    TlsBackend.h
    TlsClientTransport.cpp
    TlsClientTransport.h
    TlsRoomHost.cpp
    TlsRoomHost.h
)
set_target_properties(PvsServer PROPERTIES AUTOMOC ON)

# OpenSSL: the room host makes its key and certificate with libcrypto (Qt has no key
# generation API), and Qt's OpenSSL TLS backend carries the connections. 3.0 or newer; only
# APIs present in both 3.x and 4.x are allowed.
find_package(OpenSSL 3.0 REQUIRED)
find_package(Qt6 6.4 COMPONENTS Core Network REQUIRED)

target_link_libraries(PvsServer PUBLIC PVS_ENet Qt6::Core Qt6::Network PRIVATE OpenSSL::Crypto)
if(WIN32)
  target_link_libraries(PvsServer PRIVATE ws2_32)
endif()
target_compile_definitions(PvsServer PRIVATE OPENSSL_API_COMPAT=30000 OPENSSL_NO_DEPRECATED)
target_include_directories(PvsServer PUBLIC .)
target_compile_features(PvsServer PUBLIC cxx_std_17)
