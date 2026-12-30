# Network play in a browser (wasm): what it needs

Status 2026-12-28: **no wasm port exists and none of this is implemented.** This note records what a browser build of the network layer needs, so
the work can start from here once there is a wasm port. `src/net` was shaped for it: `Session` (handshake, settings, lock-step, resend,
time-out) talks only to the `Transport` interface (`src/net/transport.h`); a browser build adds one more `Transport`.

## Why the native transport cannot be used

A browser page cannot open raw TCP or UDP sockets and cannot listen. Emscripten's POSIX socket emulation only tunnels through a WebSocket to a
proxy, so it never reaches another browser directly. The options are:

| Option | Reaches another browser | Datagram-like channel | Needs |
|---|---|---|---|
| **WebRTC data channels** | yes, peer to peer (on a LAN the traffic stays on the LAN) | yes (unordered, `maxRetransmits: 0`) | a way to swap the connection offers (signalling) |
| WebSocket to a relay | only through the relay | no, TCP only: a lost packet stalls all later ones | a relay server somewhere |

WebRTC is the choice: two data channels per connection map onto the two channels of `Transport`.

| `Transport` | WebRTC |
|---|---|
| `SendReliable` / `RecvReliable` | a channel with defaults (ordered, reliable); one message per `send()` |
| `SendDatagram` / `RecvDatagram` | a second channel with `ordered: false, maxRetransmits: 0` |
| `Host()` / `Join(address)` | creating the offer / applying a pasted or received offer, see "Signalling" |
| `Poll()` | `Pending` until both channels are open, `Failed` on ICE failure or close |
| `Close()` | `RTCPeerConnection.close()`; the peer's reliable channel reports closed (-1) |

## Signalling: how two browsers find each other

A WebRTC connection starts with each side handing the other a small text blob (SDP offer, then answer, with ICE candidates). Something has to carry
those two blobs. Choices, cheapest first:

1. **Copy and paste.** The host's Create screen shows a code (the offer, deflated and base64-encoded, one screen of text or a QR code); the
   client pastes it into Join and gets an answer code to read back to the host. No server at all, and works on a LAN with no internet. Awkward but
   dependable; a good first version.
2. **A tiny signalling server** that maps a short room code (four letters) to the blobs. Any HTTPS host can run it (a few dozen lines); it sees
   only the blobs, never the game traffic. Needed for a pleasant Join screen.
3. Same-origin tabs can use `BroadcastChannel`, which is only useful for testing two tabs on one machine.

The original's INPUT IP ADDRESS screen does not fit: a browser cannot connect to an IP. `Join(address)` takes whatever text the screen collects
(a room code or a pasted blob). The NETWORK CONNECTION screen would need an extra step for option 1 (show the offer, accept the answer) and a
different text field. The screen's art stays the same; typed characters would be letters instead of digits.

## Same network, two browsers

- ICE finds the direct LAN path by itself when both browsers are on the same subnet. Browsers hide local IPs behind **mDNS names**
  (`xxxx.local`); both machines must resolve each other's through multicast DNS. That fails on networks that block multicast or isolate clients
  (many guest Wi-Fi setups). Then a STUN server is needed, which means internet access, and with a symmetric NAT even that fails (a TURN relay).
- The page must be served over HTTPS (or from `localhost`) for WebRTC and for several storage APIs.
- Both pages must load the same build: the version in the hello message already rejects a mismatch ("DIFFERENT VERSION."), and the lock-step needs
  identical simulation code.
- A native todi18n client could join a browser host only through a native WebRTC library (libdatachannel is the usual choice, with the same two
  channels). Not planned; browser-to-browser is the goal.

## Determinism in wasm

WebAssembly floating point is IEEE-754 with no fused multiply-add and no x87 extended precision, so it has the property `-ffp-contract=off`
enforces natively. `game::dm` supplies the transcendental functions (Emscripten would otherwise use its own libm, as bionic differed from glibc).
Before shipping, the replay in `docs/NETWORK-DETERMINISM.md` (`tools/check_determinism.sh`) must be run in the wasm build and compared with the
desktop's state log. The digest exchange (planned step 2) is the safety net.

## What else a wasm port changes for the session layer

- **No blocking and no threads.** `Session` is already non-blocking and is polled once per frame, which fits the browser's main loop. The wasm
  `Transport` must be driven by the browser's event callbacks (`onmessage`, `onopen`, `onclose`) that fill queues which `Recv*` drain; build with
  Emscripten's `EM_JS`/`EM_ASYNC_JS` or JavaScript glue through `emscripten::val`.
- **Time.** `Session` uses `std::chrono::steady_clock`, which Emscripten maps to `performance.now()`. A background tab is throttled to about one
  frame per second: a paused tab looks like a stalled peer, so keep the 10 s time-out and add a visible "waiting for the other player" message.
- **Packet sizes.** Datagrams stay under 512 bytes and reliable messages under 4000, inside the data channel limits (about 16 KiB reliably across
  browsers; unreliable messages should stay below the path MTU, about 1200 bytes).
- **Game data.** The wasm port needs its own answer for the user's game installation (the app reads a pristine US install); the network layer is
  unaffected.

## Work list when the wasm port starts

1. A `WebRtcTransport : Transport` (one file, JavaScript glue plus a queue class). Implementing it against `transport.h` is the whole job for the
   session layer; `Session` does not change.
2. Signalling: copy and paste first, a room-code server later.
3. Adapt the NETWORK CONNECTION screen's Join and Create flows for offer / answer text (in `src/game/world_tod_network.cpp`).
4. Run the determinism replay in wasm and in two browsers.
5. A `net_test` variant that runs the same session tests over the WebRTC transport (headless Chromium), after the memory-transport tests in
   `tests/net_test.cpp` already pin down the `Session` behaviour.
