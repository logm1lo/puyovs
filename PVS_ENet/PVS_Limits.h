#pragma once

#include <cstddef>

struct _ENetHost;

// Limits for ENet hosts. Everything a peer sends is untrusted: without these, ENet 1.3 accepts a
// fragmented packet of up to 32 MiB (1 GiB in the old vendored copy) and allocates it as soon as
// the first fragment arrives, then aborts the process if the allocation fails.
namespace pvs {

// Largest packet we accept. A join reply for a full lobby (1000 peers with names) is far below.
constexpr size_t kMaxPacketSize = 1024 * 1024;
// Most data one peer may have buffered while waiting for missing fragments or ordering.
constexpr size_t kMaxWaitingData = 4 * 1024 * 1024;

// enet_initialize() with a no_memory callback that does not abort: ENet then sees a failed
// allocation and drops the packet or peer instead of killing the game.
bool initializeEnet();

// Applies kMaxPacketSize and kMaxWaitingData to a host.
void applyHostLimits(_ENetHost* host);

}
