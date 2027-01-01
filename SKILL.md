---
name: egremote
description: Autonomously install, configure networking, start, inspect, and troubleshoot EGRemote remote desktop host via CLI.
---

# EGRemote Agent Skill

EGRemote is an open-source (AGPL-3.0, `https://github.com/ElegantGeek/EGRemote`) lightweight, zero-relay P2P remote desktop host for macOS (Apple Silicon, arm64), Windows (x64, and an experimental arm64 port), and Linux Wayland (Ubuntu 24.04+, Debian, Arch / Omarchy; Hyprland, Sway, GNOME, KDE Plasma 6; x64 & ARM64). It is a fork of [TailRemote](https://github.com/LewisOrton/tailremote) by Lewis Orton, kept under AGPL-3.0; original author attribution and upstream references are retained. Releases publish installers only — no portable `.zip` / `.tar.xz` host archives. Only controlled hosts install it.

## Principles
- **Reply in the user's language.** Detect OS, CPU arch, and Linux display server first; fail fast only on truly unsupported environments (X11-only Linux sessions or 32-bit OS). On Linux Wayland distros without prebuilt packages, tell the user prebuilt binaries are unavailable and offer to build locally from source (see `README.md` and `docs/DEVELOPMENT.md`) if build tools are present and they agree.
- **Be fully agentic**: Install, configure, verify, and troubleshoot autonomously. Ask the user only for account login, OS permission/UAC prompts, network choice, or system network changes.
- **ELI5 when needed**: Explain in one sentence that EGRemote has no relay server, so access outside Wi-Fi uses a free private "virtual LAN cable".

## 1. Network Choice
- Reuse any active VPN/mesh (Tailscale -> Tailscale mode; EasyTier -> EasyTier page; others -> Direct Network).
- Otherwise, **ask the user to choose**: (1) **Local LAN only** (Direct Network, no VPN) or (2) **Remote access via Tailscale** (free personal tier, automatic HTTPS) or EasyTier.
- Configure the host and remind the user to join their viewing device to the same network.

## 2. Install & Configure
- Inspect live release assets and `SHA256SUMS.txt` at `https://api.github.com/repos/ElegantGeek/EGRemote/releases/latest`, pick the installer matching OS/arch, and verify SHA256 + OS signature (`codesign --verify` on macOS, `Get-AuthenticodeSignature` on Windows) before installing; abort immediately if verification fails:
  - **macOS (arm64)**: Install `EGRemote-arm64.dmg` (Apple Silicon). Install `EGRemote.app` to `/Applications` and symlink `EGRemote.app/Contents/MacOS/EGRemote` onto `PATH`.
  - **Windows (x64)**: Run `EGRemote-<ver>-windows-x64-setup.exe /VERYSILENT` (may prompt UAC; automatically adds `egremote` to `PATH` and creates the Windows Firewall rule for `EGRemote.exe`).
  - **Windows (arm64, experimental)**: Run `EGRemote-<ver>-windows-arm64-setup.exe` the same way. Note this is an EGRemote self-ported target with no real-arm64-hardware verification; flag that it is unvalidated on ARM64 devices.
  - **Linux (Wayland)**: Install the matching `.deb` (`sudo apt install ./egremote*amd64.deb` or `egremote*arm64.deb`) or Arch `.pkg.tar.zst` (`sudo pacman -U egremote-*.pkg.tar.zst`), then run `systemctl --user enable --now egremote-host.service` (host firewall is left untouched; GNOME/KDE prompts a one-time `xdg-desktop-portal` approval).
- Discover commands via `egremote --help` and read plain-text `Key: Value` output; never hand-edit `settings.json`.
- Start host, enable `direct` mode if not using Tailscale/EasyTier, add a HiDPI virtual display on headless macOS if `Displays` is `0` (or `--headless` on Hyprland/Sway), and verify `egremote status`. On macOS/Windows, `egremote wake <peer|mac>` wakes sleeping peers locally or via any online tunnel peer on the target's LAN.

## 3. Direct Network Authentication (TOTP)
- Direct mode uses TOTP, not a static token or access code: 6-digit code, 30-second step, ±1 step.
- Per IP: max 5 failures in 30 seconds, then escalating lockout 30 s / 60 s / 120 s / … capped at 1 hour.
- A successful code is one-time and invalidated (anti-replay); session ends on disconnect, reconnect needs a fresh code.
- The panel shows an `otpauth://` QR for pairing; resetting TOTP rebinds the viewer. Do not paste or cache `?token=` values in diagnostics.
- The authenticated session exposes `POST /api/power` with `{"action":"shutdown"}` for a normal host shutdown.

## 4. EasyTier
- Each panel has a first-level EasyTier page alongside Tailscale. EGRemote does **not** bundle `easytier-core`; if it is missing, guide the user to the official releases: <https://github.com/EasyTier/EasyTier/releases>.
- Import a TOML config, start/stop with `easytier-core -c <toml>`; read the page for running status and exit code.

## 5. Handoff
- **Open the desktop window** (`open -a EGRemote` / `EGRemote.exe` / `egremote`) so the user sees the QR code, status, and built-in approval / console buttons.
- Share the URL/QR and explain viewer requirements: viewers need **no EGRemote app** (just a browser on the same LAN/VPN, or signed into the same Tailscale/EasyTier network).
- Briefly note: launch-at-login is automatic; viewer stream modes are **`Maxxing`** and **`Data Saver`**; optional **Remote Unlock** in the app window enables Lock Screen / UAC control (macOS, Windows, and Linux GNOME). The mobile viewer has a fullscreen button; tapping the power button in the viewer top bar opens a confirmation dialog, and confirming performs a normal host shutdown.
- **Windows Remote Unlock over Tailscale**: Always check and offer to enable Tailscale **Unattended Mode** (`tailscale set --unattended` or Preferences -> Run unattended) together with Remote Unlock so Tailscale stays online before Windows login after a reboot.

## 6. Troubleshooting (Diagnostics / Lag / Relay / Direct)
- **Start with `egremote status`**: Read its self-describing `Key: Value` output (OS/codecs, capture/encoder/ICE/frame state, errors, `Hints`, `Sessions`, `Peers`, and log commands) before hunting OS logs. The viewer's **Copy for AI** button also includes redacted WebRTC transport stats.
- **Browser extensions**: EGRemote opens Chromium in `--app=` mode. If shortcuts (e.g. `Ctrl+A/C/V`) or rendering break, test in Incognito or a clean profile first; extensions (translation, Vimium, Dark Reader) can intercept keys before the page sees them (`chrome://extensions` -> Details -> Site access -> On click, or exclude `*.ts.net` / LAN IP).
- **Page loads but ICE stalls at `checking`**: Tailscale Serve web UI uses `tcp:7443`; the Direct listener uses `tcp:7444`; WebRTC media uses ephemeral UDP (`udp:*`). Check restrictive tunnel ACLs/grants or host firewalls (including Linux `ufw`/`nftables`) to allow viewer-to-host `tcp:7443` / `tcp:7444` + `udp:*`.
- **Lag / DERP relay**: A split top grab-handle (`━━━ • ━━━`) or `DERP (<region>)` means relayed traffic. Run `tailscale status` and `tailscale netcheck` (or `easytier-cli peer`, `wg show`, `netbird status -d`, `zerotier-cli peers` for other VPNs). On metered/constrained links, suggest **`Data Saver`**.
- **Network safety**: Ask before changing firewall, proxy/VPN routing, or router settings; only modify personal/home networks (never corporate/managed policies), scope firewall rules narrowly, note prior values, and revert immediately if anything breaks.
- Fix in order (local before router):
  1. **Proxy / TUN / VPN conflict**: Bypass the mesh/VPN process and route its virtual subnet + UDP port directly (Tailscale: `100.64.0.0/10`, `fd7a:115c:a1e0::/48`, UDP `41641`, may float).
  2. **IPv6**: Enable locally if off; if no LAN IPv6 prefix, help enable IPv6 on the home router to bypass double NAT/CGNAT.
  3. **Router UPnP / NAT-PMP**: If still Hard NAT without IPv6, share gateway URL + host LAN IP (`UDP 41641` or VPN port) and help enable UPnP / NAT-PMP.
- Re-run `egremote status` and the VPN CLI to confirm direct P2P.

## 7. Escalating Suspected Code Bugs
- If environment, network, firewall, and OS permissions all pass and it still looks like an EGRemote bug:
  1. **Ask before reading source**: Offer (a) read-only static inspection of `https://github.com/ElegantGeek/EGRemote` via GitHub API to pinpoint the suspected location, or (b) file the redacted report immediately. **Never** clone, build, or write/attach code patches or PRs (clean-room repo; external PRs auto-close).
  2. **Redact everything sensitive**: Replace all IPs, Tailnet DNS names, emails, and TOTP secrets with `<redacted>`. **Never** attach `.dmp` dumps or public cloud-drive dump links to GitHub issues (use redacted stack traces; route raw dumps through the private vulnerability flow).
  3. **Submit**: For GitHub users, search existing open/recent issues first (`https://github.com/ElegantGeek/EGRemote/issues`) and comment if a match exists, else file via `https://github.com/ElegantGeek/EGRemote/issues/new?template=bug_report.yml`.
