# Development, Packaging & Testing

This document covers building EGRemote for Windows from source, packaging releases, and running tests. This fork ships only the Windows x64 host and browser viewer.

---

## Build from Source (Windows)

Requires CMake 3.24+, Ninja or Visual Studio 2022 Build Tools, and Python 3 for packaging scripts. See [windows/README.md](../windows/README.md) for full Windows setup and build instructions:

```powershell
.\windows\build.ps1 -Architecture x64 -UnitTests
```

The build uses the in-tree C `tailrtc/` engine and the `tailrtc` Mbed TLS minimum build script (`tailrtc/scripts/build_mbedtls_min.ps1`).

For an isolated Ninja build, configure from a Visual Studio x64 developer prompt:

```powershell
cmake -S windows -B out -G Ninja -DCMAKE_BUILD_TYPE=Release -DEGREMOTE_BUILD_TESTS=ON -DEGREMOTE_VERSION=1.0.1
cmake --build out --parallel
ctest --test-dir out --output-on-failure
```

---

## Packaging (Windows Release)

Release scripts package the native installer and portable ZIP:

```powershell
.\windows\release.ps1 -Architecture x64 -Version 1.0.1
```

Output artifacts are written to `dist/`:
- `EGRemote-<version>-windows-x64.zip` (portable bundle)
- `EGRemote-<version>-windows-x64-setup.exe` (native installer)

Requirements: Python 3 with `zopfli` (installed via `pip install -r windows/requirements-release.txt`). `-SkipBuild` reuses an existing Release build cache.

---

## Tests

Run the Windows unit test suite through CMake/CTest (built with `-DEGREMOTE_BUILD_TESTS=ON`):

```powershell
ctest --test-dir out --output-on-failure
```

Packaging self-checks:
- `python windows/package_payload.py` — EGL1/EGL2 payload round-trip
- `python scripts/minify-web.py` — web asset minifier check
- `tests/windows/test_http_contract.py` — raw TCP HTTP contract fixture (requires `-DEGREMOTE_HTTP_TESTS=ON`)

Some Direct Network ACL tests require an elevated (Administrator) shell on Windows.

---

## EGR release workflow

This repository is onboarded to the EGR release workflow:

- `README.md` is rendered from EGR facts; `RELEASE.md` is the local-only release manual (gitignored, mode 600).
- The working branch `egremote-v1` is fast-forwarded into the repository default branch `main`.
- Release tags and GitHub Releases use the historical `egremote-v<version>` form (for example `egremote-v1.0.9`), not the EGR default `v<version>` form.
- Release bundles are meant to live under `versions/<version>/` (N artifacts + source tarball + changelog + SHA256SUMS), produced with `egr bundle`; local build outputs live under `dist/` and are not committed.
- If the local EGR facts file is unavailable on a new machine, rebuild it from `RELEASE.md`/this document with `egr schema` and verify it with `egr render --dir . --facts <facts.json>` (dry-run) before writing.
- **Known blocker (EGR 0.2.0, as of 2026-12-31):** `egr bundle` and `egr check` exit 3 with `generic_credential` false positives on four files: `windows/installer/app.manifest` and `windows/panel/app.manifest` (the standard Common-Controls `publicKeyToken` manifest attribute), `windows/tests/test_miniqr.cpp` (QR test URLs containing a `token` query parameter), and `windows/tests/test_totp.cpp` (RFC 6238 test vectors and otpauth test URI). EGR 0.2.0 has no scan-ignore configuration. Do not rewrite production manifests or test vectors just to silence the scanner; when EGR adds an allowlist/ignore mechanism, regenerate `versions/<then-current-version>/` with `egr bundle`. The v1.0.9 and v1.1.0 GitHub Releases were published from their `egremote-v<version>` tags with assets in `dist/` and currently use the legacy asset names `EGRemote-<version>-windows-x64-setup.exe` / `.zip`; no `versions/<version>/` directory was produced.

## Default Direct port change (1.1.0)

- `DirectConfig::kDefaultPort` is now `6666` (was `7444`), and the Windows panel's fallback port defaults use `6666`.
- Existing installations with a saved port in `direct.json` are not migrated; new installations and configs without a saved port use `6666`.
- `test_direct_network` asserts the new default port at the start of `main()` (before the administrator-only ACL checks). The valid port range is still 1024–65535 excluding 7443 and 17581.

## Verified Windows x64 build/release flow (1.0.9)

Run commands from a shell where the Visual Studio 2022 Build Tools x64 environment is initialized (`vcvars64.bat`), with a Python 3 that has `zopfli` first in `PATH` for packaging.

```cmd
cmake -S windows -B out109 -G Ninja -DCMAKE_BUILD_TYPE=Release -DEGREMOTE_BUILD_TESTS=ON -DEGREMOTE_VERSION=1.0.9
cmake --build out109 --parallel
ctest --test-dir out109 --output-on-failure
```

Packaging uses `windows\release.ps1 -Architecture x64 -Version 1.0.9` (add `-SkipBuild -Cache <dir>` to package an existing Ninja build by staging `EGRemote.exe`, `EGRemote.Setup.exe`, `egremote.com` and `Web\` under `<dir>\build-x64\Release`). Verify the setup and portable ZIP with `python windows\tests\verify_packaged_release.py <setup.exe> <portable.zip>` (expects 38 matching SHA-256 entries).

1.0.9 results: 149 build targets passed; CTest 22/23 passed. `test_package_payload` needs a Python with `zopfli`; `test_direct_network` fails only in the administrator-only `refreshLocalKeyAcl` assertion (reproduced identically on 1.0.8 on the same machine). `verify_packaged_release.py` passed with 38 SHA-256 matches. Builds are unsigned; publish SHA-256 values in release notes.

1.1.0 results (2026-12-31): 149 build targets passed; CTest 22/23 passed. `test_package_payload` passed when run separately with Python 3.12 and the staged `zopfli` dependency; `test_direct_network` fails only in the administrator-only `refreshLocalKeyAcl` assertion, and the default-port assertion at the start of `main()` passed before that point. `verify_packaged_release.py` passed with 38 SHA-256 matches (`setup.exe` 538624 B, portable ZIP 680878 B). Silent upgrade on the local Windows machine verified EGRemote 1.1.0 running with `0.0.0.0:6666` listening (7444 not listening), HTTP 6666 returning 200, firewall TCP rule 6666, TOTP bound, virtual display on NVIDIA GeForce RTX 3060, and the SCM recovery policy retained.
