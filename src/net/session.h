// todi18n network session layer: two todi18n clients, lock-step like the original's DirectPlay game (docs/NETWORK.md).
// TCP carries the one-time handshake and the host's settings packet; UDP carries one input packet per frame in each direction.
// The session talks to a Transport (transport.h), never to sockets. Everything is non-blocking: the game calls Poll() / Exchange() once per frame and shows PLEASE WAIT while they say Wait.
// No game types here: the caller converts WorldInput <-> FrameInput and applies Settings.
#pragma once
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "net/transport.h"

namespace net {

// The host's one-time settings packet (the original's 0x18-byte packet: seed counter + Life / Difficulty / Continue).
// The rules both machines must share for the simulation to be the same: the original's Life / Difficulty / Continue plus what a todi18n
// game adds (word size, the dictionary language).
struct Settings {
    uint32_t seedCounter = 0;      // the original's frame / seed counter; todi18n starts every network game from a fresh boot and does not use it
    uint8_t life = 2, difficulty = 2, cont = 5, wordSize = 0;
    std::string language;          // dictionary code ("" = English), at most 15 bytes
    std::string dictionary;        // the host's edits of that language (typing_dictionary.h DictionaryUserJson), at most kMaxDictionary bytes; "" = none
};

// One player's input for one frame: the fields of game::WorldInput.
struct FrameInput {
    uint32_t held = 0, pressed = 0;
    std::string typingText;  // at most 255 bytes
    bool typingCancel = false;
    uint8_t typingItems = 0, typingMods = 0;
    std::string pauseKeys;  // at most 16 bytes
    bool operator==(const FrameInput& o) const {
        return held == o.held && pressed == o.pressed && typingText == o.typingText && typingCancel == o.typingCancel &&
               typingItems == o.typingItems && typingMods == o.typingMods && pauseKeys == o.pauseKeys;
    }
};

struct Options {
    int delayFrames = 0;            // host: a fixed input delay in frames instead of the measured one (0 = negotiate)
    int handshakeMs = 10000;        // hello / settings after the transport is connected (the transport has its own connect time-out)
    int resendMs = 100;             // no packet for the current frame after this long: ask the peer again
    int timeoutMs = 10000;          // the original's wait; after `timeouts` of them in a row the session fails
    int timeouts = 3;
};

constexpr size_t kMaxDictionary = 4 << 20;

class Session {
public:
    enum class State { Idle, Connecting, Handshake, Review, Ready, Failed, Closed };
    enum class Step { Wait, Ready, Failed };

    explicit Session(std::unique_ptr<Transport> t, const Options& o = Options());
    ~Session() { Close(); }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Host: wait for one client; `s` is sent to it. The transport decides where to listen.
    bool Host(const Settings& s);
    // Client: connect to the host's address as the player typed it (the transport's syntax). Fails at once only for a malformed address.
    bool Join(const std::string& address);
    // Advance the connection (accept, handshake, timeouts). Safe to call every frame in any state.
    void Poll();

    State state() const { return state_; }
    bool ready() const { return state_ == State::Ready; }
    // Client only: the host's settings and dictionary have arrived, and the session waits for the player's go-ahead (the player may be asked
    // first whether the host's word lists may replace their own). Accept() tells the host to start; Close() declines.
    bool reviewing() const { return state_ == State::Review; }
    bool Accept();
    bool failed() const { return state_ == State::Failed; }
    bool isHost() const { return host_; }
    // Slot of this machine's player: the host is slot 0, the client slot 1 (on both machines).
    int localSlot() const { return host_ ? 0 : 1; }
    const std::string& error() const { return error_; }      // set when failed(): the text the screen shows
    const Settings& settings() const { return settings_; }   // the host's (valid when ready())
    uint32_t frame() const { return frame_; }                // next frame to exchange

    // Input delay: the input sent with frame f is applied on both machines at frame f + kInputDelay (the first kInputDelay frames are
    // neutral), so a frame never waits for the peer's packet of the same frame, only for one sent kInputDelay frames earlier (a LAN round
    // trip fits easily). Exchange() therefore returns the peer's input of frame `frame - kInputDelay`; the caller applies its own the same way.
    // The delay is negotiated: the host measures the round trip to the guest in the handshake (kPings pings over the reliable channel) and
    // announces the delay in the settings, so both machines use the same one. A LAN gets 2 frames, a slow link up to kMaxDelay.
    static constexpr uint32_t kMinDelay = 1, kMaxDelay = 8;
    uint32_t inputDelay() const { return delay_; }
    // How long the exchange waited for the peer in this session: frames that had to wait at least once / frames exchanged, the worst single wait.
    uint64_t waitedFrames() const { return waitedFrames_; }
    uint32_t worstWaitMs() const { return worstWaitMs_; }
    int rttMs() const { return rttMs_; }   // host: the measured round trip (guest: -1)
    static uint32_t DelayForRtt(int rttMs);   // the rule: frames of 16.7 ms for half the round trip, one frame of clock phase and 10 ms of jitter

    // One lock-step frame. Call every game frame until it returns Ready with the same `local` (it is sent once per frame, later calls
    // only wait); `peer` is then the other player's input for this frame and the frame counter moves on. Failed: see error().
    Step Exchange(const FrameInput& local, FrameInput& peer);

    // Desync detection. After stepping the world for the frame Exchange just completed (`frame() - 1`), the caller may report a digest of the
    // simulation state (game::WorldDigest) every few seconds. The digests cross the reliable channel; a difference fails both sessions with
    // "OUT OF SYNC." and records the frame in desyncFrame(). The caller decides the cadence; both machines must report the same frames.
    void ReportDigest(uint32_t frame, uint64_t digest);
    uint32_t desyncFrame() const { return desyncFrame_; }

    void Close();  // tells the peer (its next Poll fails with "PLAYER DISCONNECTED.")

private:
    void Fail(const char* why);
    void Reset();
    void Enter(State s);
    void PollConnecting();
    void PollHandshake();
    bool HandshakeMessage(const std::vector<uint8_t>& m);
    void SendDictionary();
    void SendPing();
    void SendSettings();
    void StartPlaying();
    void PumpTcp();
    void CompareDigest(uint32_t frame);
    void PumpUdp();
    void SendPacket(uint8_t type, uint32_t frame, const std::vector<uint8_t>& body);
    void SendFrame(uint32_t frame, bool resent);
    int64_t Now() const;

    std::unique_ptr<Transport> t_;
    Options opt_;
    State state_ = State::Idle;
    bool host_ = false;
    std::string error_;
    Settings settings_;
    uint32_t token_ = 0;
    int64_t stateSince_ = 0, progress_ = 0;
    bool helloSeen_ = false, settingsSeen_ = false, dictDone_ = false;
    uint32_t delay_ = 3, pingsLeft_ = 0, pingSeq_ = 0, worstWaitMs_ = 0;
    int rttMs_ = -1;
    std::vector<int> rtts_;
    int64_t pingSent_ = 0;
    uint64_t waitedFrames_ = 0;
    bool waiting_ = false;
    bool peerGone_ = false;   // the reliable channel closed: the peer's input already received is still played (the peer may leave first on a clean exit)
    uint32_t dictTotal_ = 0, dictSent_ = 0, dictAcked_ = 0;   // host: bytes sent / acknowledged; client: total announced
    // lock-step
    uint32_t frame_ = 0;
    uint32_t desyncFrame_ = 0;
    std::map<uint32_t, uint64_t> myDigest_, peerDigest_;
    bool sent_ = false;
    int64_t waitSince_ = 0, lastRequest_ = 0;
    int timeoutCount_ = 0;
    std::map<uint32_t, FrameInput> inbox_;                     // peer packets for frames >= frame_
    std::deque<std::pair<uint32_t, std::vector<uint8_t>>> history_;  // our last packets (body), for resend requests
};

// Wire format helpers, exposed for the tests.
std::vector<uint8_t> EncodeInput(const FrameInput& in);
bool DecodeInput(const uint8_t* p, size_t n, FrameInput& out);

}  // namespace net
