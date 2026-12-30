<div align="center">

<br />

<img src="docs/assets/logo.png" width="88" height="88" alt="EGRemote" />

# EGRemote

**Zero-relay direct remote desktop over LAN / VPN. No account, no relay.**

> **Based on TailRemote by Lewis Orton** ([https://github.com/LewisOrton/tailremote](https://github.com/LewisOrton/tailremote)) — retained under the original AGPL-3.0 license and author attribution.

<sub>
[Security](SECURITY.md) · [Third-Party Licenses](THIRD_PARTY_LICENSES.md) · [SKILL.md](SKILL.md) · [Development](docs/DEVELOPMENT.md)
</sub>

</div>

<br />

## Overview

EGRemote is a fork of TailRemote. It keeps the ultra-lightweight native host and the browser-only viewer experience, but ships **only a Windows host** and replaces the shared static token with a rotating TOTP code.

- **Windows host only**: this fork retains the Windows x64 host and browser viewer; the upstream Linux/macOS hosts and their CI are removed.
- **Direct networking only**: plain LAN, or an existing VPN / WireGuard mesh (NetBird, ZeroTier, custom WireGuard).
- **TOTP login**: 6-digit authenticator code (RFC 6238, HMAC-SHA1, 30s period, ±1 step); the web/host session dies the moment the active session disconnects, and the secret can be reset from the local panel.
- **No remote update**: the host does not check for upgrades or download remote i18n language packs.
- **No mDNS broadcast**: local discovery is not advertised; the LAN/VPN address shown in the panel is what viewers connect to.
- **Original attribution preserved**: AGPL-3.0 license, third-party license list, and upstream author credits are kept intact.

<br />

## Quick Start (Windows)

Ask your agent to build and install it:

```text
Read SKILL.md and install EGRemote on this machine
```

Or build from source:

```powershell
# Windows (CMake 3.24+ / Visual Studio 2022 Build Tools)
.\windows\build.ps1 -Architecture x64 -UnitTests
```

Package the installer and portable `.zip` (see [windows/README.md](windows/README.md) for details):

```powershell
.\windows\release.ps1 -Architecture x64 -Version <version>
```

The Windows bundle ships `EGRemote.exe` and the `egremote` CLI, installs to `C:\Program Files\EGRemote`, registers the `EGRemote` Remote Unlock service, the `EGRemote` Firewall rule, and the Start Menu shortcut `EGRemote.lnk`.

1. **Run the host** on the machine you want to control; open the panel to see the direct address and the TOTP pairing QR code (the pairing view stays available until verification completes; no plaintext secret is shown).
2. **Connect** from any browser on the same LAN/VPN: open the plain `http://<ip>:<port>/` address shown in the panel and enter the 6-digit authenticator code. No viewer app is required.

<br />

## Features

- **Browser viewer, no app**: any modern desktop or mobile browser decodes hardware HEVC over WebRTC; no client install on the viewing device.
- **P2P transport**: encrypted DTLS/SRTP WebRTC with Opus audio, bidirectional clipboard, drag-and-drop file transfer, and congestion control.
- **Virtual displays & remote unlock**: optional virtual display support on Windows; the optional local background helper lets you unlock the Lock Screen (Ctrl+Alt+Del) and answer UAC prompts remotely.
- **CLI**: the `egremote` CLI exposes plain-text status, Direct network control, virtual display and Wake-on-LAN for humans and AI agents (see [SKILL.md](SKILL.md)).

<br />

## License

EGRemote is licensed under **AGPL-3.0** — see [LICENSE](LICENSE). It is based on [TailRemote by Lewis Orton](https://github.com/LewisOrton/tailremote); the original copyright, license and third-party attributions in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) are preserved unchanged.

---

<div align="center">

<sub>
Licensed under <a href="LICENSE">AGPL-3.0</a> · <a href="SECURITY.md">Security</a> · <a href="THIRD_PARTY_LICENSES.md">Third-Party Licenses</a><br />
Based on <a href="https://github.com/LewisOrton/tailremote">TailRemote</a> by <a href="https://lewiso.com/about">Lewis Orton</a> · Upstream support: <a href="https://buymeacoffee.com/lewisorton">Buy Me a Coffee</a>
</sub>

</div>
