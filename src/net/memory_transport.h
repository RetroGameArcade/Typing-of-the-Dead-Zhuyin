// In-process Transport pair for tests: no sockets, and the datagram channel can lose packets deterministically.
#pragma once
#include <memory>
#include <utility>

#include "net/transport.h"

namespace net {

struct MemoryOptions {
    int dropPercent = 0;  // share of datagrams lost, per direction
    uint32_t seed = 1;
};

// The two ends are Ready as soon as one calls Host() and the other Join() (the address is ignored).
std::pair<std::unique_ptr<Transport>, std::unique_ptr<Transport>> MakeMemoryPair(const MemoryOptions& o = MemoryOptions());

}  // namespace net
