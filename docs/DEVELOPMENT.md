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
