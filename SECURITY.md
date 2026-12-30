# Security Policy

## Security Model

EGRemote is a Windows-hosted, browser-viewed remote desktop built around peer-to-peer, end-to-end encrypted WebRTC:

- **Direct Network only (LAN / VPN)**: The Windows host serves the web UI, authentication, and signaling over plain HTTP on a LAN or VPN interface (no built-in TLS). Login uses a rotating **TOTP** code (RFC 6238, HMAC-SHA1, 6 digits, 30-second period, ±1 step, replay-protected) and an `HttpOnly` / `SameSite` session cookie. Authentication failures are rate-limited per source IP with exponential backoff (5 failures before lockout). Media and input use WebRTC DTLS/SRTP.
- **Trusted networks only**: Because HTTP authentication and WebRTC signaling are unencrypted, an active or passive attacker on an untrusted LAN can intercept the TOTP session or perform a man-in-the-middle attack on signaling SDP (including DTLS fingerprints). Use EGRemote only on a trusted private LAN or inside an encrypted VPN/mesh tunnel, and never expose the Direct Network port to the public internet.
- **TOTP pairing secret**: The pairing QR code and copy-link `otpauth://` URI are available from the local Windows panel only while pairing is pending (until a 6-digit code is verified or TOTP is reset); the UI does not display the plaintext secret. Resetting TOTP generates a new secret and invalidates all existing browser sessions. Sessions are destroyed when the active host/client session disconnects.
- **Privileged input (Remote Unlock)**: Remote Unlock runs as a `LocalSystem` Windows Service that launches the host in the active console session for Session 0, lock-screen capture, and SAS (`Ctrl+Alt+Del`) access. It requires the protected admin-only installation directory installed by the standard setup.
- **Windows host only**: This fork ships only the Windows x64 host and browser viewer. Linux and macOS hosts from upstream are not included.

## Explicitly Out of Scope

The following are intentional design boundaries and are not treated as security vulnerabilities:

- **Direct Network transport**: Direct Network is for trusted LAN/VPN networks only (plain HTTP signaling with TOTP, per-IP exponential backoff, and session invalidation on disconnect).
- **Authorized viewer actions**: Once a viewer is authenticated and authorized to control the remote desktop, normal desktop actions (such as file uploads, clipboard sync, or input injection) are expected behavior, not privilege escalation.
- **Personal file transfers**: Files transferred between your own devices intentionally omit forced Mark-of-the-Web or quarantine attributes.
- **No remote updates or locale downloads**: EGRemote does not check for updates, download remote language packs, or broadcast mDNS discovery records. There are no analytics or user-tracking endpoints.
- **Unverified static/automated scans**: Reports must include a concrete, reproducible proof of concept against a running current release rather than unverified static-analysis or automated checklist output.

## Release Integrity & Privacy

- Published releases on `github.com/ElegantGeek/EGRemote/releases` are built from public source. Release assets include SHA-256 checksums in the release notes; unsigned fork builds are provided as-is for testing and self-hosting.
- EGRemote collects zero telemetry, analytics, or user data. All video, audio, input, and clipboard traffic stays peer-to-peer on your own network.

## Supported Versions

Security fixes are released for the latest version of EGRemote.

| Version | Supported |
| :--- | :--- |
| Latest release | Yes |
| Older releases | No (please update to the latest release) |

## Crash Dump & Diagnostic Privacy

- **Do not attach `.dmp` process/memory dumps or public cloud-drive dump links to public GitHub issues**, as memory dumps may contain private paths, clipboard contents, or session data.
- For public bug reports, share only redacted `egremote status` output, `Copy for AI` diagnostics, or plain-text stack traces.
- If a raw crash dump is requested for investigation, send it privately via a GitHub security advisory rather than a public issue. Dumps are deleted immediately after investigation.

## Reporting a Vulnerability

**Please do not report security vulnerabilities through public GitHub issues.**

Instead, use **[GitHub Private Vulnerability Reporting (Security Advisories)](https://github.com/ElegantGeek/EGRemote/security/advisories/new)** to send a private report to the EGRemote maintainer.

Please include:
- A clear description of the vulnerability and potential impact
- Steps to reproduce or a minimal proof of concept
- Affected component (Windows host, panel, web viewer, installer, or CLI) and EGRemote version

I aim to acknowledge reports within 48 hours and coordinate a fix before public disclosure.

## Attribution

EGRemote is based on TailRemote by Lewis Orton (https://github.com/LewisOrton/tailremote), licensed under AGPL-3.0. The original copyright, license, and author attribution are preserved.
