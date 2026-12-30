// What the session layer (session.h) needs from the network: one reliable ordered message channel and one unreliable datagram channel
// to a single peer. Session never touches sockets; it talks to a Transport. Implementations:
//   native_transport.h  TCP + UDP sockets (Linux, Windows, Android, Pi)
//   memory_transport.h  in-process pair, for tests
// A browser (wasm) port would add a WebRTC implementation (docs/NETWORK-WASM.md); nothing above this interface changes.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace net {

class Transport {
public:
    enum class Status { Idle, Pending, Ready, Failed };
    virtual ~Transport() = default;

    // Host: start accepting exactly one peer. Join: connect to `address` (the text the player typed; the transport defines the syntax and
    // returns false for a malformed one). Both return at once; Poll() reports progress.
    virtual bool Host() = 0;
    virtual bool Join(const std::string& address) = 0;
    // Advance connecting; Ready = both channels usable. Failed is final (the channels are closed). Cheap, called every frame.
    virtual Status Poll() = 0;

    // Reliable channel: whole messages (at most 4000 bytes), in order, each delivered once.
    virtual bool SendReliable(const std::vector<uint8_t>& msg) = 0;
    // 1 = a message was stored in `msg`, 0 = none yet, -1 = the peer closed or the link broke.
    virtual int RecvReliable(std::vector<uint8_t>& msg) = 0;

    // Datagram channel: may lose, duplicate or reorder (at most 512 bytes). Only the peer's datagrams are delivered.
    virtual bool SendDatagram(const uint8_t* data, size_t n) = 0;
    // Size of one datagram (cut to `cap`), 0 = none waiting, -1 = broken.
    virtual int RecvDatagram(uint8_t* buf, size_t cap) = 0;

    // Close both channels; the peer's RecvReliable then returns -1.
    virtual void Close() = 0;
};

}  // namespace net
