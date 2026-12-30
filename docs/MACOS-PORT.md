# Porting todi18n to Apple Silicon Macs (arm64)

Status: **plan only, nothing implemented** (2026-12-29). Written after reading the code and the SDL3 3.4.18 sources; no Mac was available, so
everything about macOS behaviour below is **(from the sources)** or **(estimate)**, never measured. The first job of the port is to turn the
estimates into measurements.

Decisions already taken:

- Target: **Apple Silicon (arm64) only**, macOS 13 or newer. No Intel build, no universal binary.
- **Unsigned and not notarized.** There is no Apple Developer account. Users get the Gatekeeper warning (see [Distribution](#distribution)).
- Like the other platforms the port needs the user's own pristine US install of The Typing of the Dead (`Tod_e.exe` and its folders). It is
  read only, never modified or shipped.

## Summary

| Area | State today | Work |
| --- | --- | --- |
| CI | `release.yml` builds amd64 / arm64 deb, msi, apk | one more job on `macos-15` (an Apple Silicon runner, free for public repos) |
| Build system | CMake + FetchContent SDL3, no Apple branches | probably small: SDL3 builds on macOS by itself; check `-ffp-contract=off` and the 64-bit switch |
| Renderer | SDL_GPU on non-Windows is **SPIR-V only** | **the big item**: Metal needs MSL or metallib shaders |
| Platform code | no `__APPLE__` anywhere | a handful of places (below), mostly the first-run setup |
| Packaging | none | `.app` bundle + `.dmg` (or zip), launcher / first-run step |
| Verification | none | CI compiles and runs unit tests; **a person with an M-series Mac must play it** |

## 1. Renderer: the one real obstacle

There are three renderer backends: D3D11 (Windows), SDL_GPU, and GLES2 (Pi, Android).

**SDL_GPU is the right target on a Mac**, because SDL3's SDL_GPU has a Metal driver (`src/gpu/metal/SDL_gpu_metal.m`). But:

- `SdlGpuDevice::Init` (`src/port/render/sdl_gpu_device.cpp:308`) asks for `SDL_GPU_SHADERFORMAT_DXBC` on Windows and `SDL_GPU_SHADERFORMAT_SPIRV`
  everywhere else. The Metal driver reports `SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB` only (`SDL_gpu_metal.m:4675`), so
  `SDL_CreateGPUDevice` fails on a Mac as the code stands. `ProbeSdlGpu` in `platform_sdl.cpp:205` has the same SPIR-V assumption and says
  "Vulkan".
- `CreateShaders` on non-Windows uses the six checked-in SPIR-V blobs in `spirv_shaders.h` (`ModelVs/Ps`, `SpriteVs/Ps`, `PresentVs/Ps`), generated
  by `tools/gen_spirv_shaders.py` from the HLSL in `hlsl_shaders.h`. These cover **only the base game**. The non-Windows branch of `Init`
  (`sdl_gpu_device.cpp:365`) switches off temporal AA, SMAA, FSR1, soft particles, material maps, ambient occlusion, shadow maps, scene effects
  and CMAA2.

So a first Mac build would look like the Linux SDL_GPU build: the base game, none of the optional graphics effects. That is an acceptable first
milestone. The effects are a second milestone.

### Options for the shaders

| Option | Notes |
| --- | --- |
| **A. SPIR-V to MSL with SPIRV-Cross, checked in** (recommended) | Same workflow as `gen_spirv_shaders.py`: a new `tools/gen_msl_shaders.py` (or an extra output of the same script) turns the SPIR-V that is already generated into `msl_shaders.h`, string constants, `SDL_GPU_SHADERFORMAT_MSL`. The generated header is checked in, so neither CI nor a user needs a shader compiler. MSL is compiled by the Metal driver at run time, so the build does not need Xcode's `metal` tool. |
| B. Precompiled metallib | Needs `xcrun metal` / `metallib`, i.e. a Mac in the loop for every shader change. No. |
| C. SDL_shadercross at run time | A second dependency (and DXC / SPIRV-Cross inside it) shipped in the app. No. |
| D. GLES2 renderer on a Mac | macOS has only deprecated desktop GL (2.1 / 4.1 core) and no GLES. `gles2_device.cpp` creates an `SDL_GL_CONTEXT_PROFILE_ES` context, which on a Mac needs ANGLE. A dependency we would have to build and ship, on a deprecated API. Not recommended; at most a fallback. |

Things option A has to get right (known pitfalls, to be checked on a real Mac, **(estimate)**):

- **Descriptor-set layout to Metal argument indices.** The HLSL macros select register spaces (vertex uniforms `b0 space1`, fragment
  textures/samplers `t0/s0 space2`, fragment uniforms `b0 space3`), which `gen_spirv_shaders.py` maps to Vulkan descriptor sets. SDL's Metal
  driver instead expects a fixed `[[buffer(n)]]`, `[[texture(n)]]`, `[[sampler(n)]]` order (uniform buffers after the vertex buffers, and so on).
  SPIRV-Cross lets this be set per binding (`--msl-*` options / `--msl-resource-binding`); the exact numbers must be taken from the SDL source
  and the SDL_GPU documentation for shader resource layout, not guessed.
- **Entry point name.** SPIRV-Cross renames `main` to `main0` in MSL by default; `si.entrypoint` has to match (or use `--rename-entry-point`).
- **Vertex input** is declared by the pipeline (`SDL_GPUVertexAttribute`), so it should carry over; check the attribute locations.
- **Y flip / clip space.** Metal's clip space and texture origin match D3D, not Vulkan. The Vulkan path may already compensate somewhere; the Metal
  path probably wants none. Look at how `SdlGpuDevice` handles the Vulkan viewport and `SV_Position`.
- **Swap chain format.** `CreatePresentPipeline` already takes `SDL_GetGPUSwapchainTextureFormat`; Metal's is typically BGRA8, check the post
  and present passes for hard-coded RGBA.
- **Present mode.** `ProbeSdlGpu` tests `SDL_GPU_PRESENTMODE_VSYNC`; this is supported on Metal. Immediate / mailbox are the ones that vary.

### The optional effects (second milestone)

The HLSL sources for SMAA, FSR1, AO, TAA, motion vectors, shadow maps, scene effects and CMAA2 exist (`postprocess_shaders.h`, `ao_shaders.h`,
`taa_shaders.h`, `motion_shaders.h`, `shadow_*`, `cmaa_shaders.h`, `depth_shaders.h`), and Windows compiles them at run time with
`D3DCompile`. A non-Windows port of them needs the same SPIR-V (then MSL) generation for each, plus the Vulkan-side code. This is shared work with
Linux, which has the same limitation, so **do it once for both**. CMAA2 is the hardest: it is compute (`cs_5_1`, `SDL_CreateGPUComputePipeline`
with read/write storage textures and buffers); the Metal driver supports compute pipelines, but the SPIR-V route for CMAA2 has never been tried.
Until then the settings screen must not offer an effect the device reports as unsupported (that already holds on Linux via `capabilities_`).

## 2. Platform code that needs a look

The tree has `_WIN32`, `__ANDROID__` and a POSIX `#else` everywhere and no `__APPLE__`. macOS is POSIX, so most of the `#else` branches should
compile as they are. What I found by reading:

| File | Issue | Likely fix |
| --- | --- | --- |
| `src/setup/todi18n_setup.cpp:43` | `fs::read_symlink("/proc/self/exe")` (Linux only) finds the program's folder to locate `voice/` | `SDL_GetBasePath()` or `_NSGetExecutablePath`; also where the shipped files live inside an `.app` |
| `src/game/install_config.h` | per-user folders follow XDG (`~/.config/todi18n/todi18n.ini`, `~/.local/share/todi18n`) | decide: keep XDG-style paths (simplest, same code as Linux) or use `~/Library/Application Support/todi18n`. Recommendation: **Application Support**, via one new branch in `UserXdgDir` |
| `src/port/tools/keychron_hid.h` | hidraw (`/dev/hidraw*`, `/sys/class/hidraw`) | it should compile (POSIX calls, `std::filesystem`) and simply never find a device. Keychron LEDs stay Linux / Windows / Android only. Compile-check it; do not port it (IOHIDManager) unless somebody asks |
| `src/port/tools/ctl_server.h`, `led_sink.h` | `AF_UNIX` sockets (`sys/un.h`) | exists on macOS; sun_path limit 104 bytes (not 108), check any long path |
| `src/net/socket.cpp` | BSD sockets | fine: it already guards `MSG_NOSIGNAL` with `#ifdef` (macOS has none; needs `SO_NOSIGPIPE` or ignoring `SIGPIPE`, check which the `#else` does) |
| `src/port/tools/led_sink.h:192`, `ctl_server.h:72` | `send(..., MSG_NOSIGNAL)` **unguarded**: does not compile on macOS | `#ifndef MSG_NOSIGNAL #define MSG_NOSIGNAL 0` plus `SO_NOSIGPIPE` on the socket |
| `src/port/platform/platform_sdl.cpp` | non-Windows window and renderer selection, `ProbeSdlGpu` (see above) | add the Metal device format; log "Metal" rather than "Vulkan" |
| `src/port/audio/sdl_audio_backend.cpp` | SDL audio | should work, check the device format negotiation (Core Audio is usually 48 kHz float) |
| keyboard layouts (`key_layout.cpp`, `typing_keys.cpp`) | scancode to key mapping and Shift/AltGr handling for the typing game | the largest unknown for gameplay: macOS maps Option as the AltGr-like layer and reports different keys for the language layouts. Test every language's layout on a Mac keyboard (and an ISO one) |
| `CMakeLists.txt` | `TOD_ALLOW_64BIT` must be on (arm64 is 64-bit); `-ffp-contract=off` is already applied when the compiler supports it | add `-DTOD_ALLOW_64BIT=ON` to the CI job. Apple Clang accepts `-ffp-contract=off` |
| `src/port/CMakeLists.txt` | the `else` of `if(WIN32)` is assumed to be Linux in places (X11 / KMSDRM options are SDL's) | configure once and see; SDL picks Cocoa and Metal on its own |

### Determinism (network play)

Network play is lock-step and relies on bit-identical simulation (`docs/NETWORK-DETERMINISM.md`): `-ffp-contract=off` (the reason: FMA fuses on
ARM64 and changes results) and the platform-independent `dmath` / fdlibm. arm64 Linux and Android are already in that setup, so arm64 macOS is not
a new kind of risk, but **a Mac has to run `tools/check_determinism.sh`** (record on one machine, replay on the Mac) before anybody plays a
network game across a Mac and another platform. Until that has been done, say in the release notes that network play with a Mac is untested.
Also check the denormals / flush-to-zero default of Apple Silicon, which the determinism document lists as an open question for ARM.

## 3. Build and CI

A new job in `.github/workflows/release.yml`, modelled on `deb-arm64`:

```yaml
  dmg-arm64:
    needs: verify
    runs-on: macos-15        # Apple Silicon (arm64) runner; check the label when this is implemented
    steps:
      - uses: actions/checkout@<pinned sha, as the other jobs>
      - uses: ./.github/actions/fetch-voice
        with: { key: ${{ secrets.VOICE_DEPLOY_KEY }}, ref: ${{ env.VOICE_TAG }} }
      - run: |
          cmake -S . -B build-mac -DCMAKE_BUILD_TYPE=Release -DTOD_ALLOW_64BIT=ON -DCMAKE_OSX_ARCHITECTURES=arm64 \
                -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0
          cmake --build build-mac --target tod todi18n-setup -j"$(sysctl -n hw.ncpu)"
      - run: installer/macos/build-dmg.sh -b build-mac -v game/voice -V "${{ needs.verify.outputs.version }}" -o "todi18n_${{ needs.verify.outputs.version }}_arm64.dmg"
      - uses: actions/upload-artifact@<pinned sha>
        with: { name: dmg-arm64, path: todi18n_*_arm64.dmg, if-no-files-found: error }
```

Further workflow edits:

- `release.needs` gains `dmg-arm64`, and the `[ "$(ls | wc -l)" -eq 4 ]` check becomes 5.
- `verify` checks the versions in the sources against the tag; the new packaging script needs a default-version line like `build-deb.sh`
  (`version=X.Y.Z `) and a matching `grep` in `verify`, or the macOS script takes the version only from `-V`.
- Action versions are pinned by SHA in this repository; keep doing that.
- Unit tests: a first job step that runs `ctest --test-dir build-mac` (most tests are platform independent). The Linux jobs do not run them
  today, so this is optional.

**A build-only job comes first** (before any porting): a `macos-15` job on `workflow_dispatch` or on `pull_request` that only configures and
compiles, so the compiler lists the real porting work. It must not be a prerequisite of `release` until it is green. Mac runners are billed at a
multiple of Linux minutes for private repositories, but the repository is public, so it costs nothing.

## 4. Packaging and distribution

Same shape as the `.deb` (`installer/linux/`): the binaries, `lang/`, `scenes/` and the voice lines go into a bundle; the per-user part (game
folder check, `typing_reference.bank`, `todi18n.ini`) happens on first start.

- **`todi18n.app`**: `Contents/MacOS/todi18n` (the game), `Contents/MacOS/todi18n-setup`, `Contents/Resources/{lang,scenes,voice}`, an
  `Info.plist` (bundle id, version = the release version, `LSMinimumSystemVersion` 13.0, `NSHighResolutionCapable`) and an icon (`.icns` made from
  `installer/linux/todi18n.png`). The code looks for `lang/` and `scenes/` next to the executable today, so either symlink them next to the binary
  or teach the lookup about `Resources` (using `SDL_GetBasePath()`).
- **First start**: Linux uses a shell launcher with zenity / kdialog. On a Mac the launcher can use `osascript` (`choose folder`) to ask for the
  folder with `Tod_e.exe` and then run `todi18n-setup setup GAMEDIR`, which needs the `/proc/self/exe` fix above. The same launcher script is the
  bundle's `CFBundleExecutable`.
- **Format**: a `.dmg` made with `hdiutil create -srcfolder` (available on the runner, no extra tools), or a zip if the dmg gives trouble.
  `SHA256SUMS` already covers any file in the draft release.
- **The game folder**: the user's US install is a Windows install; on a Mac they copy the folder (or mount an image). Their files are only read.
  The setup step has to cope with macOS's case-insensitive default file system (fine, the manifest names match) and with the
  `~/Documents` / `~/Desktop` / external volume permission prompts (TCC): a folder chosen through the system `choose folder` dialog is
  readable for the process, a typed path may trigger a prompt.

### Unsigned means Gatekeeper warnings

Without a Developer ID certificate and notarization (no account), macOS 15 and later no longer offer "Open Anyway" through right-click; the user must go to
**System Settings → Privacy & Security → "Open Anyway"** after the first blocked start, or run `xattr -dr com.apple.quarantine /Applications/todi18n.app`.
Every download through a browser gets the quarantine attribute, so every user sees this once. Plan for it:

- the release notes and a short `docs/MACOS-INSTALL.md` (modelled on `ANDROID-INSTALL.md`) describe the two ways to open it;
- **ad-hoc sign the bundle in CI** (`codesign --force --deep -s - todi18n.app`, no account needed). Apple Silicon refuses to run completely
  unsigned arm64 code, and the linker already ad-hoc signs Mach-O binaries, but a bundle with resources should be signed as a whole so that it
  is internally consistent. An ad-hoc signature does not remove the Gatekeeper prompt;
- the notes say plainly that the app is not signed or notarized, and that the SHA256SUMS can be used to check the download.

## 5. Testing

- **In CI**: compile, run `ctest`, run `todi18n-setup verify` against nothing (it should print its usage), start `tod --help` if there is such a
  flag. None of this proves it draws.
- **On a Mac**, by a person (the runner has no usable GPU for a window, and no game data): the checklist from `ANDROID-HANDOFF.md` adapted
  - starts, shows the title screen, the menus draw correctly (check colours, i.e. RGBA / BGRA, and orientation);
  - arcade level 1 plays; sound and voice lines play;
  - full-screen toggle (F11 / Alt+Enter exist today; consider a Cmd+Ctrl+F or Cmd+Enter alias; Mac keyboards need Fn for F11), window resize, Retina scaling (`SDL_WINDOW_HIGH_PIXEL_DENSITY`, check the HUD sizes);
  - typing with a US and an ISO keyboard, and every language's layout (Option as AltGr);
  - first-run setup from the `.app` and a second start;
  - network play within two Macs, then Mac against Linux / Windows with `tools/check_network.sh` and the determinism check;
  - game controllers (SDL handles them; the game's own mapping is untested).
- Apple's Metal validation (`MTL_DEBUG_LAYER=1`) catches the binding-index mistakes of the MSL conversion early; use it for the first runs.

## 6. Suggested order

1. **Build-only CI job** (`macos-15`, `TOD_ALLOW_64BIT=ON`, `tod` and `todi18n-setup`), on `workflow_dispatch`. Record every compile / link error here.
2. **`__APPLE__` fixes** from the table in section 2 (setup's executable path, user folders, any socket flag), so that the binaries compile.
3. **MSL shaders** for the six base shaders and the Metal device format in `SdlGpuDevice::Init` and `ProbeSdlGpu`. Verify with someone's Mac
   (one screenshot of the title screen is already worth a lot).
4. **Packaging**: `installer/macos/build-dmg.sh`, `Info.plist`, icon, launcher, ad-hoc signing; `docs/MACOS-INSTALL.md`.
5. **Wire into `release.yml`** (`needs`, file count 4 to 5) and do a `vX.Y.Z-ciN` test tag as for the other packages.
6. Later, shared with Linux: the optional effects (SMAA, FSR1, AO, TAA, shadows, scene effects, CMAA2) as SPIR-V and MSL.

## 7. Open questions

- Which macOS versions must work? The runner is macOS 15; the deployment target 13 is a guess. SDL 3.4.18 itself deploys to macOS 10.13 or newer (its `README-macos.md`), but SDL_GPU's
  Metal driver and Apple Silicon are newer than that; the real floor is unknown. Test on the oldest Mac a tester has.
- Is a **universal** (arm64 + x86_64) build ever wanted? It would double the `dmg` size (the voice lines dominate it anyway, about 45 MB) and
  needs an Intel tester. Not now.
- Does the user want a Homebrew cask later? It needs a stable download URL and, in practice, notarization; Homebrew has been phasing out casks for unsigned apps (verify the current rule). Out of scope.
- Who tests? The repository owner has no Mac; the first real run depends on a volunteer with an M-series machine.
