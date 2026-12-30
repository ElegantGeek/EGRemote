---
name: egremote
description: Autonomously install, configure networking, start, inspect, and troubleshoot EGRemote remote desktop host via CLI.
---

# EGRemote Agent Skill

EGRemote is an open-source (AGPL-3.0) fork of [TailRemote by Lewis Orton](https://github.com/LewisOrton/tailremote), kept under the original AGPL-3.0 license and author attribution. It is an ultra-lightweight, zero-relay P2P remote desktop host for Windows (x64, 10/11); this fork retains only the Windows host and browser viewer. Only controlled hosts install it.

## Principles
- **Reply in the user's language.** Detect OS and CPU arch first; fail fast only on truly unsupported environments.
- **Be fully agentic**: Install, configure, verify, and troubleshoot autonomously. Ask the user only for account login, OS permission/UAC prompts, network choice, or system network changes.
- **ELI5 when needed**: Explain in one sentence that EGRemote has no relay server, so access outside Wi-Fi uses a private "virtual LAN cable" (LAN or a VPN/WireGuard mesh the host and viewer already share).

## 1. Network Choice
- EGRemote uses **Direct networking only**: plain LAN, or an existing VPN / WireGuard mesh (Headscale, NetBird, ZeroTier, custom WireGuard).
- Reuse any active VPN/mesh the host and viewing device are already joined to; otherwise default to **Local LAN only**.
- Configure the host and remind the user to join the viewing device to the same network.

## 2. Install & Configure
- Build from source on Windows (CMake 3.24+, Visual Studio 2022 Build Tools, recent Win10/11 SDK):

  ```powershell
  .\windows\build.ps1 -Architecture x64 -UnitTests
  ```

  The packaged installer is produced by `.\windows\release.ps1 -Architecture x64 -Version <ver>`; the bundle ships `EGRemote.exe` and the `egremote` CLI in `C:\Program Files\EGRemote`, adds the Windows Firewall rule for `EGRemote.exe`, and creates the `EGRemote` service (Remote Unlock) and Start Menu shortcut `EGRemote.lnk`.
- Discover commands via `egremote --help` and read plain-text `Key: Value` output; never hand-edit `settings.json`.
- Authentication uses a **6-digit TOTP code** (authenticator app, 30s period). The local panel shows the pairing QR code and a copy-link button (no plaintext secret) until a 6-digit code is verified; the pending pairing view is restored automatically after closing or restarting the panel, and after it has been bound use **Reset TOTP** to rotate the secret. Sessions invalidate when the active session disconnects.
- Start the host, enable Direct mode, and verify with `egremote status`. On Windows, `egremote wake <mac>` wakes sleeping peers over LAN via magic packet.

## 3. Handoff
- **Open the desktop window** (`EGRemote.exe` / `egremote`) so the user sees the QR code, address, and built-in controls.
- Share the URL/QR: viewers need **no EGRemote app** — just a browser on the same LAN/VPN. The viewer opens the plain address shown in the panel (`http://<ip>:<port>/`) and enters the 6-digit TOTP code.
- Note: launch-at-login is automatic; stream modes are **`Maxxing`** and **`Data Saver`**; optional **Remote Unlock** in the app window enables Lock Screen / UAC control on Windows.

## 4. Troubleshooting (Diagnostics / Lag / Direct)
- **Start with `egremote status`**: Read its self-describing `Key: Value` output (OS/codecs, capture/encoder/ICE/frame state, errors, `Hints`, `Sessions`, and log commands) before hunting OS logs. The viewer's **Copy for AI** button also includes redacted WebRTC transport stats.
- **Browser extensions**: EGRemote opens Chromium in `--app=` mode. If shortcuts (e.g. `Ctrl+A/C/V`) or rendering break, test in Incognito or a clean profile first; extensions (translation, Vimium, Dark Reader) can intercept keys before the page sees them.
- **Page loads but ICE stalls at `checking`**: Web UI uses the direct TCP port, while WebRTC media uses ephemeral UDP (`udp:*`). Check restrictive ACLs/grants or host firewalls to allow viewer-to-host TCP + WebRTC UDP on the shared VPN/LAN subnet.
- **Lag / relayed traffic**: check whether the WebRTC path is relayed; on metered/constrained links, suggest **`Data Saver`**.
- **Network safety**: Ask before changing firewall, proxy/VPN routing, or router settings; only modify personal/home networks (never corporate/managed policies), scope firewall rules narrowly, note prior values, and revert immediately if anything breaks.

## 5. Escalating Suspected Code Bugs
- If environment, network, firewall, and OS permissions all pass and it still looks like a bug:
  1. Offer read-only static inspection of this fork's source to pinpoint the suspected location, or file a redacted report.
  2. **Redact everything sensitive**: Replace all IPs, VPN DNS names, emails, and TOTP secrets/session values with `<redacted>`. Never attach dumps or public cloud-dump links to issues.
  3. This fork does not accept upstream-style clean-room PRs; report against the EGRemote fork repository, and reference [TailRemote by Lewis Orton](https://github.com/LewisOrton/tailremote) when the suspected behavior originates from upstream.
