# The private room server: the room protocol (RoomServer), the host's TLS identity
# (HostIdentity) and, later, the TLS host around them.
add_library(PvsServer STATIC
    FrameCodec.cpp
    FrameCodec.h
    HostIdentity.cpp
    HostIdentity.h
    RoomServer.cpp
    RoomServer.h
)

# OpenSSL: the room host makes its key and certificate with libcrypto (Qt has no key
# generation API), and Qt's OpenSSL TLS backend carries the connections. 3.0 or newer; only
# APIs present in both 3.x and 4.x are allowed.
find_package(OpenSSL 3.0 REQUIRED)
find_package(Qt6 6.4 COMPONENTS Core REQUIRED)

target_link_libraries(PvsServer PUBLIC PVS_ENet Qt6::Core PRIVATE OpenSSL::Crypto)
target_compile_definitions(PvsServer PRIVATE OPENSSL_API_COMPAT=30000 OPENSSL_NO_DEPRECATED)
target_include_directories(PvsServer PUBLIC .)
target_compile_features(PvsServer PUBLIC cxx_std_17)
