# Development, Packaging & Testing

This document covers building EGRemote from source, signing/notarizing macOS releases, and running end-to-end tests.

EGRemote is a fork of [TailRemote](https://github.com/LewisOrton/tailremote) by Lewis Orton, kept under AGPL-3.0; upstream attribution is retained.

---

## Build from Source

### macOS
Requires Xcode Command Line Tools (Swift 5.10+) and CMake on Apple Silicon (arm64):

```sh
./tailrtc/scripts/build_mbedtls_min.sh
./macos/install.sh
open ~/Applications/EGRemote.app
```

This builds `EGRemote.app`, installs it to `~/Applications/EGRemote.app`, and symlinks the CLI to `/opt/homebrew/bin/egremote` (or `~/.local/bin/egremote` when `/opt/homebrew/bin` is unavailable or not writable).

Settings are persisted in `~/Library/Application Support/EGRemote/settings.json`.

### Windows
Requires CMake 3.24+ and Visual Studio 2022 Build Tools. See [windows/README.md](../windows/README.md) for full Windows setup and build instructions:

```powershell
.\windows\build.ps1 -Architecture x64   # x64; arm64: -Architecture arm64 (experimental port)
```

### Omarchy / Arch Linux
Requires CMake, Ninja, GCC, `wayland`, `wayland-protocols`, `libpipewire`, `wl-clipboard`, and `curl`:

```sh
./tailrtc/scripts/build_mbedtls_min.sh
cmake -S linux -B linux/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build linux/build
ctest --test-dir linux/build --output-on-failure
```

### Slim WebRTC Source Build (macOS Benchmark / Receiver Harness Only)
Production macOS, Windows, and Linux builds use the in-tree C `tailrtc/` engine. If you want to run the macOS head-to-head `MediaTransport` benchmark against libwebrtc M158 as a reference receiver:

```sh
# macOS: build slim WebRTC.xcframework for the reference receiver / benchmark harness
./scripts/webrtc/build-macos.sh
TAILREMOTE_WEBRTC_LOCAL_PATH=/path/to/WebRTC.xcframework swift test --package-path macos
```

---

## Packaging & Notarization (macOS Release)

To build a signed `.dmg` for distribution (requires a `Developer ID Application` certificate). Only the `.dmg` installer is produced; no portable `.zip` or `.tar.xz` archive is released:

```sh
# One-time setup for Apple notarization credentials
xcrun notarytool store-credentials egremote-ci \
  --apple-id <your-apple-id> \
  --team-id <YOUR_TEAM_ID> \
  --password <app-specific-password>

# Build, sign with hardened runtime, notarize, and staple
NOTARY_PROFILE=egremote-ci ./macos/release.sh
```

Output artifacts are written to `macos/dist/` (arm64 `.dmg` only).

### Windows packaging

The Windows release step produces only the setup installer per architecture:

```powershell
.\windows\release.ps1 -Architecture x64 -Version <ver>      # EGRemote-<ver>-windows-x64-setup.exe
.\windows\release.ps1 -Architecture arm64 -Version <ver>    # EGRemote-<ver>-windows-arm64-setup.exe (experimental)
```

No portable `.zip` is produced. The arm64 target is an EGRemote self-ported packaging addition; upstream TailRemote has no Windows arm64, and it has not been validated on real Windows ARM64 hardware.

---

## End-to-End Tests

With a virtual display active on macOS, run the visual input fixture on the host:

```sh
swift tests/e2e/input-fixture.swift
```

On the viewer machine (Chrome + Node.js 22+):

```sh
HEADED=1 node tests/e2e/viewer.mjs "$HOST_URL/display/virtual" --fixture
```
