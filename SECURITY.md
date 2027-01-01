# Security Policy

## Security Model

EGRemote is designed around peer-to-peer, end-to-end encrypted remote access:

- **Tailscale / EasyTier tunnel mode**: All signaling and media run directly over your private encrypted tailnet/mesh via Tailscale Serve HTTPS (`7443`) or the EasyTier tunnel, with WebRTC DTLS/SRTP, no third-party relay servers and no EGRemote account.
- **Direct Mode (LAN / VPN)**: Serves the web UI, authentication, and signaling over plain HTTP (no built-in TLS) on port `7444`, authenticating viewers with TOTP (6-digit code, 30-second step, ±1 step), per-IP rate limiting and escalating lockout, and `HttpOnly`/`SameSite` session cookies, with WebRTC DTLS/SRTP for media and data. Because HTTP authentication and WebRTC signaling are unencrypted, an active or passive attacker on an untrusted LAN can intercept the TOTP secret or session cookie, or perform a man-in-the-middle attack on signaling SDP (including DTLS fingerprints). Use Direct Mode only on a trusted private LAN or inside an encrypted VPN/mesh tunnel, and never expose the Direct Mode port to the public internet or untrusted networks.
- **Privileged input (Remote Unlock)**: On macOS, uses a minimal local-only `SMAppService` LaunchDaemon that accepts input only from the authenticated local host process for the active console user. On Windows, runs via a `LocalSystem` Windows Service that launches the host in the active console session for Session 0, lock-screen capture, and SAS (`Ctrl+Alt+Del`) access, and requires a protected admin-only installation directory (such as the standard installer).

## Direct Mode Authentication Details (TOTP)

- **Algorithm**: 6-digit numeric TOTP, 30-second time step, ±1 step window.
- **Per-IP lockout**: At most 5 failed attempts within 30 seconds from an IP; afterwards the IP is locked with escalating backoff (30 s, 60 s, 120 s, …) capped at 1 hour.
- **One-time use**: a successful code is single-use and invalidated (anti-replay). The session is destroyed when the connection drops; reconnecting requires a fresh code.
- **Binding**: the panel shows an `otpauth://` QR code. Resetting TOTP invalidates the old secret and requires the viewer to rebind.
- **Authenticated actions**: the authenticated session exposes `POST /api/power` with JSON `{"action":"shutdown"}` for a normal system shutdown.

## Explicitly Out of Scope

The following are intentional design boundaries and are not treated as security vulnerabilities:

- **Tailnet peer trust**: In Tailscale/EasyTier mode, access control is delegated to the tunnel's ACLs and node sharing. EGRemote is designed for unattended access and intentionally does not add per-session approval prompts or secondary account matching on top of the tunnel.
- **Direct Mode transport and TOTP**: Direct Mode is for trusted LAN/VPN networks only (plain HTTP signaling with TOTP and per-source exponential backoff).
- **Authorized viewer actions**: Once a viewer is authorized to control the remote desktop, normal desktop actions (such as file uploads, clipboard sync, the normal shutdown action, or triggering an official signed host update) are expected behavior, not privilege escalation.
- **Personal file transfers**: Files transferred between your own devices intentionally omit forced Mark-of-the-Web or quarantine attributes.
- **Update checks and unsigned test builds**: On-demand update checks (when opening the UI, connecting a viewer, or running a manual check) contact `https://github.com/ElegantGeek/EGRemote/releases/latest/download/latest.json` (no analytics or user tracking). Self-built or unsigned development builds intentionally skip release signature pinning.
- **Unverified static/automated scans**: Reports must include a concrete, reproducible proof of concept against a running current release rather than unverified static-analysis or automated checklist output.

## Release Integrity & Privacy

- Official published releases on `github.com/ElegantGeek/EGRemote/releases` are built directly from public source on GitHub-hosted Actions runners and ship with SHA-256 checksums (`SHA256SUMS.txt`), GitHub build provenance attestations, and OS code signatures (Apple Developer ID signing and notarization on macOS; Authenticode on Windows when signing is configured; unsigned CI or fork builds are for testing only).
- EGRemote collects zero telemetry, analytics, or user data (aside from standard HTTPS requests to `https://github.com/ElegantGeek/EGRemote/releases/latest/download/latest.json` for update checks). All video, audio, and input stays peer-to-peer on your own network.

## Supported Versions

Security fixes are released for the latest version of EGRemote.

| Version | Supported |
| :--- | :--- |
| Latest release | Yes |
| Older releases | No (please update to the latest release) |

## Crash Dump & Diagnostic Privacy

- **Do not attach `.dmp` process/memory dumps or public cloud-drive dump links to public GitHub issues**, as memory dumps may contain private paths, clipboard contents, or session data.
- For public bug reports, share only redacted `egremote status` output, `Copy for AI` diagnostics, or plain-text stack traces.
- If a raw crash dump is requested for investigation, send it privately through the private vulnerability report flow below. Dumps are deleted immediately after investigation.

## Reporting a Vulnerability

**Please do not report security vulnerabilities through public GitHub issues.**

Instead, use **[GitHub Private Vulnerability Reporting (Security Advisories)](https://github.com/ElegantGeek/EGRemote/security/advisories/new)** to send a private report.

Please include:
- A clear description of the vulnerability and potential impact
- Steps to reproduce or a minimal proof of concept
- Affected platform (macOS, Windows, Linux / Omarchy, or Web viewer) and EGRemote version

We aim to acknowledge reports within 48 hours and coordinate a fix before public disclosure.

## Security Acknowledgments

The upstream project recorded the following community reports for earlier releases; EGRemote retains them as inherited history:

- **v2.3.0**: @ATTILA-KRB, @BenjaminJornet, @gavinmcfall, @imateusdev, @Laertees, @Liam-G, @sancri430-dev, @stilwellj1983, @sudoBrandino
