// Transport over TCP (handshake, settings, liveness) and UDP (the per-frame datagrams), as the original's DirectPlay used TCP and UDP 2300.
// The host listens on `port` for TCP and uses the same number for UDP; the client's UDP port is any free one. Both sides swap their UDP port
// as the first TCP message. Join addresses are dotted IPv4 with an optional ":port".
#pragma once
#include <memory>

#include "net/transport.h"

namespace net {

constexpr uint16_t kDefaultPort = 2300;

struct NativeOptions {
    uint16_t port = kDefaultPort;   // host: 0 = any free port (see LocalPort())
    int connectTimeoutMs = 10000;   // TCP connect plus the port exchange
};

class NativeTransport : public Transport {
public:
    explicit NativeTransport(const NativeOptions& o = NativeOptions());
    ~NativeTransport() override;
    bool Host() override;
    bool Join(const std::string& address) override;
    Status Poll() override;
    bool SendReliable(const std::vector<uint8_t>& msg) override;
    int RecvReliable(std::vector<uint8_t>& msg) override;
    bool SendDatagram(const uint8_t* data, size_t n) override;
    int RecvDatagram(uint8_t* buf, size_t cap) override;
    void Close() override;

    uint16_t LocalPort() const;  // the host's TCP port once Host() succeeded

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

}  // namespace net
