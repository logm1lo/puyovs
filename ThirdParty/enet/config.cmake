# ENet, pinned as a submodule (github.com/lsalzman/enet, MIT). Built here instead of through
# upstream's CMakeLists so nothing of ENet is installed and no definitions leak to other targets.
set(PVS_ENET_DIR ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/enet/enet)

include(CheckFunctionExists)
include(CheckStructHasMember)
include(CheckTypeSize)
include(CheckCSourceCompiles)

set(PVS_ENET_DEFS)
foreach(fn fcntl poll getaddrinfo getnameinfo gethostbyname_r gethostbyaddr_r inet_pton inet_ntop)
  string(TOUPPER "HAS_${fn}" var)
  check_function_exists("${fn}" PVS_ENET_${var})
  if(PVS_ENET_${var})
    list(APPEND PVS_ENET_DEFS ${var}=1)
  endif()
endforeach()
check_c_source_compiles("
  #include <stddef.h>
  struct S { int a; double b; };
  int main(void) { return (int)offsetof(struct S, b); }
" PVS_ENET_HAS_OFFSETOF)
if(PVS_ENET_HAS_OFFSETOF)
  list(APPEND PVS_ENET_DEFS HAS_OFFSETOF=1)
endif()
if(NOT WIN32)
  check_struct_has_member("struct msghdr" "msg_flags" "sys/types.h;sys/socket.h" PVS_ENET_HAS_MSGHDR_FLAGS)
  if(PVS_ENET_HAS_MSGHDR_FLAGS)
    list(APPEND PVS_ENET_DEFS HAS_MSGHDR_FLAGS=1)
  endif()
  set(CMAKE_EXTRA_INCLUDE_FILES "sys/types.h" "sys/socket.h")
  check_type_size("socklen_t" PVS_ENET_HAS_SOCKLEN_T BUILTIN_TYPES_ONLY)
  unset(CMAKE_EXTRA_INCLUDE_FILES)
  if(PVS_ENET_HAS_SOCKLEN_T)
    list(APPEND PVS_ENET_DEFS HAS_SOCKLEN_T=1)
  endif()
endif()

add_library(ENet STATIC
  ${PVS_ENET_DIR}/callbacks.c
  ${PVS_ENET_DIR}/compress.c
  ${PVS_ENET_DIR}/host.c
  ${PVS_ENET_DIR}/list.c
  ${PVS_ENET_DIR}/packet.c
  ${PVS_ENET_DIR}/peer.c
  ${PVS_ENET_DIR}/protocol.c
)
if(WIN32)
  target_sources(ENet PRIVATE ${PVS_ENET_DIR}/win32.c)
  target_link_libraries(ENet PUBLIC winmm ws2_32)
else()
  target_sources(ENet PRIVATE ${PVS_ENET_DIR}/unix.c)
endif()
target_compile_definitions(ENet PRIVATE ${PVS_ENET_DEFS})
target_include_directories(ENet PUBLIC ${PVS_ENET_DIR}/include)
set_target_properties(ENet PROPERTIES FOLDER ThirdParty)
