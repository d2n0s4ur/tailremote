# Development, Packaging & Testing

This document covers building PeerSeat from source, signing macOS builds, and running end-to-end tests.

---

## Build from Source

### macOS
Requires Xcode Command Line Tools (Swift 5.10+) on Apple Silicon (macOS 13.0+):

```sh
./macos/install.sh
open ~/Applications/PeerSeat.app
```

This builds `PeerSeat.app`, installs it to `~/Applications/PeerSeat.app`, and symlinks the CLI to `/opt/homebrew/bin/peerseat`.

#### Signing without an Apple Developer ID

macOS ties Screen Recording and Accessibility permissions to the certificate that signed the app. With no certificate, `build.sh` signs ad hoc and macOS asks for the permissions again after every rebuild. Run this once to create a free self-signed certificate that all later builds use:

```sh
./macos/create-signing-cert.sh
```

It also writes a backup to `~/PeerSeat-signing.p12`. Keep that file and its password private and safe. If you lose them, new builds count as a different app and the permissions must be granted again.

Settings are persisted in `~/Library/Application Support/PeerSeat/settings.json`.

### Windows
Requires CMake 3.24+ and Visual Studio 2022 Build Tools. See [windows/README.md](../windows/README.md) for full Windows setup and build instructions:

```powershell
.\windows\build.ps1 -Architecture x64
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

## Releases

The **Release** workflow (`.github/workflows/release.yml`, started by hand) builds every platform and creates a draft GitHub release. It needs two repository secrets, both printed by `create-signing-cert.sh`: `MACOS_CERT_P12` and `MACOS_CERT_PASSWORD`. Installed apps announce the new version once the draft is published.

To build the macOS packages locally with the self-signed certificate:

```sh
SELF_SIGNED=1 ./macos/release.sh
```

With a paid Apple Developer account you can notarize instead, which removes the first-run warning (requires a `Developer ID Application` certificate):

```sh
# One-time setup for Apple notarization credentials
xcrun notarytool store-credentials peerseat \
  --apple-id <your-apple-id> \
  --team-id <YOUR_TEAM_ID> \
  --password <app-specific-password>

# Build, sign with hardened runtime, notarize, and staple
NOTARY_PROFILE=peerseat ./macos/release.sh
```

Output artifacts are written to `macos/dist/`.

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
