# Changelog

All notable changes to EGRemote are documented in this file.
Each release section is the single source of truth for GitHub Release notes (extracted via `python3 scripts/extract-changelog.py <version>`).

EGRemote is a fork of [TailRemote](https://github.com/LewisOrton/tailremote) by Lewis Orton, kept under AGPL-3.0. Sections below `v2.6.1` and earlier are inherited upstream history and retain their original wording and release dates; the EGRemote-specific changes start here.

## v2.4.1 (2027-01-02)

### Highlights
- Windows EasyTier detection now mirrors Tailscale's live probe: the executable is resolved on every status read instead of cached with a separate rescan hook, so uninstalling or installing is reflected on the next poll without stale state.
- EasyTier's Windows installer now targets the logged-in user's default per-user directory (`%LOCALAPPDATA%\Programs\EasyTier`) instead of the SYSTEM service profile, while detection still recognizes machine-wide and legacy SYSTEM-profile installs.
- Tab order is now Tailscale → EasyTier → LAN / VPN on Windows, macOS, and Linux, including Windows layout, hit/focus order, UIA tree, pill animation, and tab status dots.
- Removed duplicated uninstalled-link layout code in the Windows panel.

## v2.4.0 (2027-01-02)

### Highlights
- One-click dependency installers: Tailscale and EasyTier can now be installed directly from the panel on Windows, macOS, and Linux without visiting download pages manually. Clicking "Get Tailscale" / "Get EasyTier" switches the button into a loading control with a progress bar and percentage below it; failures show "Install failed", the reason, a Retry button, and an Official Site button; successful installs refresh automatically without restarting the host.
- Official download sources: Tailscale uses the official architecture MSI metadata (with latest-exe fallback) and Authenticode verification on Windows, the official `Tailscale-latest-macos.pkg` with signature check and admin installer on macOS, and the official `install.sh` on Linux; EasyTier resolves the latest official GitHub release (API with `releases/latest` HTML fallback), verifies `SHA256SUMS`, and installs per-user on every platform.
- Native downloaders: Windows reuses the WinHTTP streaming downloader, macOS uses URLSession download tasks with progress, and Linux uses the system libcurl loaded dynamically. Downloads are retried on transient Linux failures and progress reporting is throttled.
- Windows download proxy: added a footer "System proxy" checkbox (on by default) so WinHTTP downloads follow the active Windows user's Internet Options proxy (manual proxy or PAC/auto-detect), including when the host runs as SYSTEM. Turning it off makes downloads connect directly; applies to dependency installers, virtual-display downloads, and updates. This fixes EasyTier failing with "Could not download EasyTier SHA256SUMS" on networks where GitHub is only reachable through the system proxy.
- Fixes: EasyTier is re-detected immediately after installation on all platforms (fixing Windows showing "not installed" even when configured), stale macOS progress callbacks can no longer roll the UI back to downloading, GitHub HTML fallback parsing skips the `*name` route template, and Tailscale status is re-probed once after installation.
- Version metadata: Windows/macOS/Linux version fields, installer defaults, README/RELEASE and the installer workflow are bumped to 2.4.0.

## v2.3.0 (2027-01-01)

### Highlights
- Viewer toolbar layout: the shutdown button now sits directly right of the pin button, and the fullscreen button sits directly left of the display button.
- Shutdown confirmation: tapping the shutdown button opens a confirmation dialog instead of requiring a 1.5 second long press; confirming shuts down the remote host immediately. Cancel, Escape, and outside clicks dismiss the dialog, and the toolbar stays visible while it is open.
- Localization: all 9 viewer language packs include the shutdown confirmation strings and updated accessibility labels, with a bumped i18n version hash.
- Version metadata: Windows/macOS/Linux version fields, installer defaults, README/RELEASE and the installer workflow are bumped to 2.3.0.

## v2.2.0 (2027-01-01)

### Cross-platform TOTP pairing flow
- macOS 面板同步 TOTP 绑定流程：连接二维码固定使用直连 shareUrl，TOTP 独立展示 otpauth 二维码、复制 TOTP 链接、6 位动态码输入与“验证并绑定”；待绑定状态常驻，校验成功（窗口期与防重放）后收起绑定通道，已绑定时提供二次确认的“重置 TOTP”。
- Linux 主机新增 `POST /api/direct` 的 `verifyTotp` 分支（已绑定 409、重放 400、无效/过期 400、成功后持久化并清空配对状态），响应同步返回配对状态与 `qrUrl`。
- Linux 面板同步 TOTP 绑定交互：分离连接二维码与 TOTP 配对二维码，新增复制 TOTP 链接、6 位验证码输入/键盘输入、验证绑定、错误提示、已绑定说明与二次确认重置。
- macOS/Windows/Linux 的 TOTP 绑定二维码与连接二维码彻底解耦，已绑定后不再显示或下发配对 `qrUrl`。

### EasyTier page aligned with Tailscale
- Windows/macOS/Linux 的 EasyTier 页面统一为与 Tailscale 相同的 40×40 图标块、标题/副标题布局；未安装时显示橙色“尚未安装 EasyTier”并在同一行提供“获取 EasyTier”行内链接，隐藏配置与启停控件。
- Windows EasyTier 文案纳入本地化范围（含简繁中文翻译，其余语言保持英文回退）。
- Linux EasyTier 页面补充图标块、分隔线、配置路径与按钮布局，未安装提示与行内链接与 Tailscale 页面一致。

## v2.1.0 (2027-01-01)

### Windows TOTP pairing flow
- Windows 面板将连接二维码与 TOTP 绑定二维码分离：连接二维码固定使用直连 `shareUrl`，TOTP 绑定二维码使用 `otpauth://` 的 `qrUrl`，不再回退复用同一槽位。
- 待绑定状态常驻展示 TOTP 卡片：`otpauth://` 二维码、复制 TOTP 链接、6 位动态码输入框与“验证并绑定”；6 位码校验成功（窗口期与防重放）后才切换为已绑定并收起绑定通道；重置 TOTP 需二次确认并重新生成密钥回到待绑定。
- `POST /api/direct` 本地接口新增 `verifyTotp`，共享 `bindDirectTotp` 校验逻辑；未绑定配置始终导出配对二维码，已绑定配置不再下发 `qrUrl`。
- Windows GUI smoke 与单元测试补充 TOTP 输入、绑定和确认重置流程覆盖。

### Notes
- 本版 TOTP 新交互仅覆盖 Windows 面板；macOS/Linux 面板同步与 EasyTier 页对齐将在后续版本完成。

## v2.7.0 (2027-01-01)

EGRemote fork baseline on top of upstream TailRemote v2.6.1. Network, authentication, viewer controls, packaging, and release artifacts are reworked as described below.

### Highlights
- **TOTP Direct authentication**: Replaced the static Direct Network token / access code with TOTP: 6-digit numeric code, 30-second time step, ±1 step window. Per IP, at most 5 failed attempts within 30 seconds, then escalating lockout (30 s, 60 s, 120 s, …) capped at 1 hour. A successful code is one-time and invalidated (anti-replay); the session ends on disconnect. The panel shows an `otpauth://` pairing QR; resetting TOTP invalidates the secret and requires rebinding.
- **Normal shutdown from the authenticated session**: Added `POST /api/power` accepting JSON `{"action":"shutdown"}` to perform a normal host shutdown.
- **Viewer controls**: Mobile viewer gains a fullscreen button; long-pressing the viewer top bar for 1.5 seconds triggers a normal host shutdown.
- **EasyTier integration**: Each host panel has a first-level EasyTier page alongside Tailscale. EGRemote does not bundle `easytier-core`; a missing install links to the official releases, a TOML config can be imported, and the process is started/stopped with `easytier-core -c <toml>`; the page shows running status and exit code.
- **Direct listener default port**: Direct mode listens on port `7444` (Tailscale Serve remains `7443`).
- **Installer-only release artifacts**: No portable `.zip`, `.tar.xz`, or `.tar.gz` host archives are published.

### Release artifacts (this version)
- **macOS**: `EGRemote-<version>-arm64.dmg` (Apple Silicon, arm64 only).
- **Windows**: `EGRemote-<version>-windows-x64-setup.exe` (x64) and `EGRemote-<version>-windows-arm64-setup.exe` (arm64). The arm64 target is an EGRemote self-ported build/packaging addition; upstream TailRemote has no Windows arm64, and arm64 has not been validated on real Windows ARM64 hardware (experimental).
- **Linux**: `egremote_<version>_amd64.deb`, `egremote_<version>_arm64.deb`; Arch `egremote-<version>-x86_64.pkg.tar.zst` (official Arch build is x86_64 only).

### Notes
- Fork attribution, original author copyright, upstream repository reference, and third-party license notices are retained in `LICENSE`, `THIRD_PARTY_LICENSES.md`, and source headers.

## v2.6.1 (2026-12-31)

A focused macOS update that fixes Apple M1 TailVision video startup, sharpens static text on Apple Silicon, and adds connected stream diagnostics.

### Highlights
- **Apple M1 TailVision fix**: Worked around an Apple M1 hardware encoder bug so M1 Macs keep the full TailVision experience without disabling it (#455, #459).
- **Automatic standard HEVC fallback**: Automatically falls back to standard HEVC encoding if VideoToolbox quality probing or setup ever stalls (#455).
- **Sharper static text and keyframes**: Fixed blurry text on static screens after scrolling stops or keyframe refreshes on macOS HEVC (#464, #465).
- **Higher default macOS bitrate cap**: Raised the default macOS stream bitrate cap from 25 Mbps to 50 Mbps to match Windows and Linux (#457).
- **Connected Copy for AI diagnostics**: Added one-click Copy for AI under Stream Settings > Advanced while connected, including resolution, codec, bitrate, and TailVision telemetry.

### Fixes
- **Display resolution codec-level reconnect**: Automatically reconnects viewers when raising Host Resolution exceeds the negotiated codec level (#461).

## v2.6.0 (2026-12-31)

In 2.6, the sharpest image gets sharper. I introduce **TailVision**, a built-from-scratch image quality engine that keeps image crisp and scrolling smooth with less bandwidth and even lower latency on NVIDIA GPUs, even on weak connections. [Behind the scenes: how TailVision works](https://lewiso.com/writing/tailvision-for-human-eyes)

### Highlights
- **TailVision image quality engine**: Closed-loop content-aware quality control across macOS (VideoToolbox), Windows (NVENC / AMF / QuickSync), and Linux (VA-API / NVENC) that adapts every frame to screen activity, live bandwidth, and GPU load (#445). For debugging only (not recommended for normal use), set `TAILREMOTE_TAILVISION=0` before launching the host to fall back to legacy rate control; `tailremote status` reports `TailVision: on` or `off`, and the web HUD marks when it is disabled.
- **One-tap Direct Network approval & single-port TLS**: Direct Network on port `7444` now serves pinned TLS 1.2 alongside plaintext HTTP on the same port, replaces legacy access-code cookies with random session cookies, and pops up native 3-choice approval prompts (`Allow Once`, `Always Trust`, `Deny`) in parallel with the 6-character code.
- **Lower-latency direct LAN media path for Tailscale sessions**: Tailscale sessions automatically advertise and prefer direct LAN UDP paths when both devices share a local network and Direct Network is enabled.
- **Draggable top control bar & touch gestures**: Drag the web viewer top bar horizontally with center snap; touch long-press splits cleanly into right-click on release or left-click drag on move, with tap-to-resume when a browser blocks autoplay (#374).
- **Linux Wayland tray & portal clipboard**: Added native StatusNotifierItem / DBusMenu system tray support to the Linux Wayland panel (#395) and Desktop Portal bidirectional clipboard sync for RemoteDesktop sessions (#382).
- **Windows 10 WGC fallback & NixOS support**: Added post-DXGI Windows Graphics Capture fallback on Windows 10 (#392), automatic rotated-display DXGI frame rotation (#411, #437), and NixOS Tailscale CLI / `/nix/store` support (#399).

### Fixes
- **HDR color & mobile rendering**: Aligned macOS HDR10 desktop white levels in Chromium, fixed Android Chrome HDR washout and zoom/keyboard overlay flicker, and injected missing Windows HEVC colour metadata (#416).
- **Video & transport stability**: Fixed macOS high-resolution/high-fps H.264 output, stabilized live Windows HEVC resolution/fps changes, fixed WebKit `jitterBufferTarget` freezes (#307), viewer refresh-rate re-probing (#389), OpenSSL 3.0.2 SRTP HMAC-SHA1 tags (#378), OpenSSL 4.1.1 builds, NACK frame boundaries, Linux idle frame delivery, and updater SHA-256 verification (#418).
- **Input, IME & cursors**: Aligned 21 system cursor shapes across macOS, Windows, Linux, and web (#428); fixed Android pinch-zoom falsely pausing muted autoplay video, zoomed soft-keyboard viewport shifts (#404), SwiftKey/Android composition and latched modifier shortcuts (#397, #400, #401), Japanese JIS IME mode switching (#415), macOS paired mouse event numbers (#434), GNOME Wayland portal restore retries (#409), and Wayland scroll axis events.
- **Hub, files & Windows setup**: Fixed Windows active Explorer tab file drop targets (#435), user-session clipboard fallback (#426), Windows Setup warning and disabling Remote Unlock for unprotected install folders (#433), `.webmanifest` MIME type (#450), custom firewall scope preservation (#444), interactive relaunch after SYSTEM updates (#398), Direct Network port error reporting (#384), Linux standalone Direct `/api/status` auth (#385), macOS download FD cleanup (#402), and macOS Hub hover bounds plus Direct-tab peer recovery.

## v2.5.1 (2026-12-27)

> Native apps for iPad, Android, Desktop & Steam Deck: [tailremote.com/apps](https://tailremote.com/apps/) (feedback: [#179](https://github.com/LewisOrton/tailremote/issues/179)).

### Highlights
- **Automatic HDR10 in Maxxing mode**: HDR10 is now negotiated automatically when both host display and viewer browser support HEVC Main10, with a live `H.265 HDR` indicator in the Stats HUD (removing the manual HDR toggle).
- **Smoother LAN audio and lower input latency**: Bounded LAN video keyframe bursts so Opus audio stays uninterrupted alongside 4K video, improved SCTP latency, and improved Windows timer precision.
- **Cleaner controls**: Removed the Wake-on-LAN device list from the web stream settings panel, simplified desktop panel wake status to `Waking up...`, allowed dragging the Linux panel window from any empty background area, and kept the Diagnostics panel open when clicking the remote screen.

### Fixes
- **Windows Intel QSV hardware encoding**: Fixed async Media Foundation stream-change handling so Intel QSV hardware H.264 encoders no longer fail startup negotiation and fall back to software encoding (#377).
- **iPhone paste reliability**: Read plain text directly from clipboard items before falling back so dismissing the iOS paste prompt reliably syncs text to the remote host (#376).
- **Linux Wayland focus stealing**: Only poll the Wayland clipboard when shared data-control is available so active sessions no longer steal window focus on GNOME and KDE (#365).
- **Linux GNOME lock screen and first frame**: Automatically wake the idle GNOME shield before starting capture, guide viewers when no desktop session is active, and replay the last cached frame on RTCP PLI/FIR requests (#354, #359).
- **Linux VA-API compatibility**: Check `DRM_PRIME_2` support before DMA-BUF import to prevent hardware capture failures on unsupported GPU drivers (#353).
- **macOS Korean input**: Toggle Korean and ASCII input sources properly on `HangulMode` key presses (#251).
- **Host identity and macOS performance**: Added stable `deviceId` advertising over mDNS/LAN and cached macOS Tailscale executable signature checks.

## v2.5.0 (2026-12-25)

Merry Christmas! Here is v2.5.0, my Christmas gift release 🎄

> Native apps for iPad, Android, Desktop & Steam Deck: [tailremote.com/apps](https://tailremote.com/apps/) (feedback: [#179](https://github.com/LewisOrton/tailremote/issues/179)).

### Highlights
- **3-OS 10-bit HDR10 & wide-gamut streaming**: Added 10-bit HEVC HDR10 streaming on macOS and Linux (PipeWire / VA-API / NVENC / Wayland) alongside Windows, with accurate CICP / VUI colorimetry and SDR/HDR capability negotiation (#255, #308).
- **Linux GPU scaling & lower host CPU**: Offloaded Linux capture scaling and format conversion to GPU pipelines (VA-API / Vulkan / CUDA), significantly reducing host CPU usage during high-resolution sessions.
- **Redesigned access code card, QR reveal & unified Tailscale install prompt**: Updated the Direct Network QR card with interactive tap/hover reveal, streamlined the 3-OS Hub panels with a unified inline Tailscale install link, and polished typography, hover bars, and light/dark mode contrast (#273, #277).
- **Smoother mobile mouse, scroll & keyboard feel**: Refined iOS Safari mouse-dock drag precision, softened Android touch haptics, calibrated Linux Wayland/portal scroll sensitivity, and fixed Android Bluetooth keyboard input and Korean/CJK IME handling (#320).

### Fixes
- **Audio smoothness & RTP clock stability**: Fixed Windows WASAPI loopback and Linux PipeWire audio RTP timestamp jitter that caused muddy or doubled playback, and hardened macOS ScreenCaptureKit audio fallback and multi-channel audio mixing (#252, #253, #254, #288).
- **macOS host, virtual display & input reliability**: Fixed virtual display lifecycle and resolution persistence across reconnects, prevented display sleep loops, hardened Screen Recording and privileged input daemon checks, and fixed modifier/keyboard edge cases (#223, #243, #246, #248, #249, #262, #264, #266, #284, #285, #303, #304, #306).
- **Windows Remote Unlock, file transfer & installer fixes**: Fixed mapped network drive (`\\?\UNC\`) folder uploads (#343), hardened Session 0 tray bridge, virtual display recovery, and Wake-on-LAN subnet broadcast (#108, #235, #292, #296, #312).
- **Linux Wayland, portal & packaging fixes**: Fixed portal/EIS duplicate key press suppression, PipeWire 1.0 header compatibility, GNOME/KDE portal reconnects, cursor theme sizing, and updated Arch `PKGBUILD` version metadata (#330).
- **Web viewer, TailRTC & security polish**: Added safe `localStorage`/`sessionStorage` fallbacks for restricted browsers (#324), enforced RFC 9260 `SCTP_CHUNK_ABORT` verification-tag checks (#329), lowered idle top reveal-bar opacity, and fixed stale overlay/reconnect edge cases (#327).

## v2.4.0 (2026-12-21)

> Native apps for iPad, Android, Desktop & Steam Deck: [tailremote.com/apps](https://tailremote.com/apps/) (feedback: [#179](https://github.com/LewisOrton/tailremote/issues/179)).

### Highlights
- **Ubuntu & Debian Linux support (`.deb`, amd64 / arm64) and broader Wayland desktop support**: Added `.deb` packages with in-app update support, `xdg-desktop-portal` + PipeWire capture and RemoteDesktop/EIS input for GNOME and KDE Plasma 6, Sway headless virtual displays, native portal virtual displays with dynamic resolution resizing, and runtime software H.264 fallback.
- **Map-like mobile touch gestures**: Added momentum pan and scroll inertia, rubber-band edge bounce, one-handed tap-and-drag thumb zoom with deferred single-tap clicks, velocity-based touch mouse-mode pointer acceleration, crisper click feedback, and faster PWA shell startup.
- **On-demand 120 Hz macOS virtual displays**: Enabled native 120 Hz virtual display mode on macOS hosts with capped HEVC PTS stepping.
- **Direct Network default when Tailscale is absent & persistent auth**: Automatically enables Direct Network on macOS, Windows, and Linux when Tailscale is not installed, persists Direct Network session cookies across restarts, and advertises `_tailremote._tcp` over mDNS for native apps.
- **Binary WebRTC DataChannel protocol**: Migrated all uplink and downlink DataChannel control and input frames across macOS, Windows, Linux, and Web to compact binary opcodes with zero JSON parsing on the DataChannel.
- **Leaner OTA & Linux packages**: Switched macOS OTA archives to ARM64 BCJ `.tar.xz` (macOS 14+) and enabled `-Oz` / `DT_RELR` / extreme xz compression for Linux packages.
- **Signed installer sizes**: macOS `595 KB` `.dmg` (`499 KB` ARM64 `.tar.xz` OTA), Windows `558 KB` EV-signed `setup.exe` (`695 KB` `.zip`), Linux `312 KB` amd64 `.deb` / `300 KB` arm64 `.deb` / `324 KB` Arch `.pkg.tar.zst`.

### Fixes
- **Windows Remote Unlock & panel reliability**: Guarded Windows Graphics Capture initialization with an SEH fallback to DXGI Desktop Duplication to prevent `0xc0000409` crashes under the SYSTEM service on Windows 10 (#233, #236), added Direct2D software render target fallback for blank white panels (#171), added cooldown expiry to tray bridge PID suppression (#216), and hardened updater drain, installer COM launch, and software NV12 buffer reuse.
- **Linux GPU, VA-API & panel fixes**: Aligned linear DMA-BUF strides for Intel `iHD` VA-VPP to eliminate diagonal skew on non-64-byte-aligned virtual display resolutions, honored required VA-API HEVC AMP flags on Intel Iris Xe (#187), selected the compositor's DRM render node on multi-GPU hosts (#221), fixed idle panel CPU spin (#230), enabled Linux text input injection for mobile keyboards (#185), added fractional scale rendering and CSD to the Wayland panel, and fixed portal reconnects and DMA-BUF-to-SHM PipeWire renegotiation.
- **macOS daemon, input & status fixes**: Auto-refreshed the privileged input daemon after app updates (#234), added ASCII hardware key mapping so mobile keyboards work on the macOS lock screen (#184), cached Screen Recording and Login Items status off the HTTP request path (#205), preferred renamed Tailscale machine names in My Devices (#173), and stabilized CoreGraphics display enumeration.
- **iOS, iPadOS & Web viewer fixes**: Enabled automatic H.265 selection with explicit `fmtp` level-id on iOS/iPadOS WebKit (#192, #198), added a two-stage stalled video presentation watchdog for iPad Safari PWAs (#193), preserved 1:1 scroll position on display panel refresh (#201), restored touch cursor scale after tapping (#202), and failed folder drops cleanly on read error instead of reporting partial uploads as success (#200).
- **Transport, audio & LAN pacing**: Unified the desktop Opus audio packet ceiling at 1200 bytes to eliminate stereo peak dropouts, expanded the TailRTC TX slab to 2048 slots, raised LAN path impairment thresholds and pacer burst headroom, paced hover settle retransmits past 60 Hz, and hardened SDP, SCTP, and session teardown paths.

## v2.3.2 (2026-12-19)

> Windows hotfix release (macOS remains on v2.3.1, Linux remains on v2.3.0).

### Fixes
- **Windows remote cursor visibility (#199)**: Kept the remote cursor visible when Windows reports touch-suppressed cursor state, runs without a physical mouse attached, or runs in Remote Unlock SYSTEM service mode.

## v2.3.1 (2026-12-19)

> macOS hotfix release (Windows and Linux remain on v2.3.0).

### Fixes
- **macOS Tailscale Serve 403 regression (#188)**: Accepted Mac App Store Tailscale code signatures alongside Developer ID builds in loopback proxy verification, and handled restricted kernel socket table lookups on macOS 27 so both Mac App Store and standalone Tailscale Serve connections work reliably.

## v2.3.0 (2026-12-19)

> Native apps for iOS, Android & Steam: [tailremote.com/apps](https://tailremote.com/apps/) (feedback: [#179](https://github.com/LewisOrton/tailremote/issues/179)).

### Highlights
- **Color-accurate wide-gamut & HDR10 streaming (ITU-T H.273 / CICP)**: Added native Display P3 wide-gamut streaming on macOS, opt-in 10-bit HDR10 (BT.2020 / PQ) streaming on Windows (#12), and accurate sRGB BT.709 VUI colorimetry signaling on Linux NVENC and VA-API encoders.
- **Cross-OS Swap Ctrl / Cmd & fullscreen system key lock**: Added an optional Swap Ctrl / Cmd toggle in Advanced & diagnostics for macOS <-> Windows/Linux workflows (#15), plus full system shortcut locking in fullscreen mode with automatic key release on exit.
- **Per-device multi-window coexistence & automatic takeover**: Multiple viewer windows on the same device now coexist cleanly, while connecting from a different device smoothly takes over the active session (#81).
- **In-app release notes & 8-language native copy polish**: macOS and Windows update prompts now show concise release notes before installing, alongside a full localization polish across all 8 non-English languages and updated READMEs.
- **Opus stereo audio & cross-platform trackpad magnify**: Negotiated stereo Opus audio end-to-end, followed Windows default playback device changes automatically, and added pinch-to-zoom magnify gesture handling on Windows and Linux hosts.
- **Signed installer sizes**: macOS `.dmg` `567 KB` (`550 KB` `.tar.xz` OTA), Windows `setup.exe` `542 KB`, Arch Linux `.pkg.tar.zst` `272 KB`.

### Fixes
- **Windows encoding, capture & Remote Unlock reliability**: Switched Windows MFT encoding to async callbacks with bounded teardown (#157), fixed 120 Hz WGC capture cadence and encoder shutdown crashes (#46, #60), added AMD AMF zero-frame hardware fallback and BT.709 SDR transfer, ran clipboard file reads and downloads in the active session user context under Remote Unlock (#65), and improved locked-session and virtual display driver diagnostics (#147, #148).
- **macOS Tailscale, appearance & app polish**: Preserved active Tailscale Serve routes across transient reconnects (#145), added a main menu so Command+Q quits from the Hub window (#168), aligned the macOS app icon padding to standard squircle bounds (#165), fixed light-mode status badge contrast (#143), restored virtual display modes cleanly after all viewers disconnect, and surfaced non-modal feedback for Launch at Login and Remote Unlock failures.
- **Linux VA-API & Tailscale reliability**: Selected 32x32 default HEVC CTU geometry for Intel Gen9 `EncSlice` VA-API (#117), isolated `tailscale status --json` stderr and logged `tailscale serve` errors (#163, #164), and preserved startup headless display ownership across mode changes.
- **Web & mobile viewer fixes**: Added manual Display Match/Restore controls on phone viewers (#128, #129), auto-resumed unexpectedly paused video on iPadOS/iOS (#149), probed H.264 Main levels in viewer offers (#139), fixed dual-stack ICE/DTLS handshakes for Firefox (#146), resolved `169.254.x.x` link-local Direct Network ICE candidates, and fixed Ctrl+Wheel routing, fractional wheel deltas, and disconnect input release.
- **Security hardening across hosts and transport**: Enforced per-boot loopback management capability keys, verified loopback Tailscale proxy peers on macOS and Linux, enforced macOS session route ownership and console-user validation in the privileged input daemon, hardened Windows service install paths, named pipes, WinHTTP redirects, and uninstaller env passing, stripped bidi control characters from uploaded filenames, and hardened TailRTC SDP, DTLS, SRTCP, and SCTP parsing.

## v2.2.0 (2026-12-17)

### Highlights
- **Phone-matched macOS virtual displays**: Create a dedicated macOS virtual display matched to your iPhone or Android screen aspect ratio straight from your phone browser, giving you a macOS desktop monitor fit to your phone.
- **1-click inline display switcher and iPad/mobile Match Screen polish**: Added a flat inline display switcher in the viewer toolbar for 2 to 4 displays (#28), streamlined the Display popover with aligned action controls, and added orientation-aware and standalone PWA stage matching for iPad and mobile viewers (#91, #92).
- **Default Chromium browser support**: Launch the frameless viewer in your default Chromium-based browser (such as Brave, Edge, Vivaldi, Arc, or Helium) across macOS, Windows, and Linux instead of forcing Chrome (#32).
- **Linux update notifications and 1-click terminal upgrade**: Added automatic update checks, a footer update pill, and a 1-click terminal upgrade launcher to the Linux Wayland panel.
- **Weak-network pacing, on-demand viewer locales, and leaner builds**: Improved low-RTT weak-network congestion pacing and playout delay, switched non-English viewer language packs to load on demand with local caching, simplified user-facing error copy across web, macOS, Windows, and Linux, rendered the app icon in the Windows installer header, and trimmed binary overhead across platforms.
- **Signed installer sizes**: macOS `.dmg` `541 KB` (`524 KB` `.tar.xz` OTA), Windows `setup.exe` `512 KB`, Arch Linux `.pkg.tar.zst` `262 KB`.

### Fixes
- **macOS auto-hide Dock reveal**: Preserve exact screen-edge pointer coordinates and deltas so the macOS auto-hide Dock reveals reliably from remote browsers (#39).
- **macOS display wake after unlock**: Keep the macOS user-activity power assertion alive across display wake and active remote sessions so unlocked displays do not immediately turn off again (#107).
- **macOS Tailscale detection and readiness**: Detect the Tailscale binary inside localized macOS application bundles (#82) and report a clear readiness error when Tailscale is running in userspace networking mode (#84).
- **iPad hardware keyboard shortcuts**: Release modifier-chord keys omitted by Apple browsers and restore stage focus so hardware keyboard shortcuts keep working (#88).
- **International keyboards and IME keys**: Sync the Wayland virtual keyboard keymap and active layout group with the Linux host (#73), map Korean Han/Eng (`Lang1` / `HangulMode`) to `VK_HANGUL` on Windows (#93), and map remaining IME, media, context menu, and `IntlHash` key codes across hosts.
- **Web viewer clipboard and foreground watchdog**: Restore the missing decoded-frame helper in the foreground watchdog (#65) and add HTTP and Safari clipboard sync fallbacks in the web viewer.
- **Windows virtual display and Remote Unlock diagnostics**: Detect when the virtual display driver is disabled in status and display creation (#67), report structured Remote Unlock setup failures including unconfigured stopped services (#69), and refresh secure desktop state cleanly after blocking capture reads.
- **Direct Network custom port visibility**: Keep the Direct Network port editor visible while Direct Network is disabled on macOS and Windows so you can configure a custom port before enabling it (#105).
- **Release, packaging, and security hardening**: Remove Arch package UFW hook mutations and pin `esbuild` across release builds (#56), document plain HTTP transport for LAN and VPN Direct Network mode in `SECURITY.md` (#61), and enforce fail-closed macOS Developer ID signing and notarization in release workflows (#62).

## v2.1.0 (2026-12-15)

### Highlights
- **Faster trans-Pacific WAN and Wi-Fi frame pacing**: Aligned Windows and macOS capture cadence with RTT-adaptive playout delay, PeakConstrainedVBR, and congestion pacing for smoother 60 fps browser streaming with zero freezes.
- **Windows Ctrl+Alt+Del (SAS) support**: Added a Ctrl+Alt+Del button in the viewer toolbar backed by the Windows Remote Unlock service (#24, #51).
- **Native file drag-and-drop and Linux Direct Network persistence**: Improved macOS/Windows drop-target handling and native drag injection, plus Linux Direct Network persistence, Wake-on-LAN relay, and XDG Omarchy theme support.
- **Linux system OpenSSL 3 and leaner binaries**: Switched Linux `tailrtc` builds to system OpenSSL 3 with leaner macOS, Windows, and Arch Linux packages.
- **Signed installer sizes**: macOS `.dmg` `540 KB` (`522 KB` `.tar.xz` OTA), Windows `setup.exe` `512 KB`, Arch Linux `.pkg.tar.zst` `258 KB`.

### Fixes
- **macOS self-updater bundle validation**: Resolve symlinks via `realpath` and verify bundle ID and app structure before replacing the installed app (#27), and fix menu bar update click handling (#19).
- **Linux Xwayland startup crash**: Added XKB lock indicator definitions to the Linux virtual keyboard keymap so `fcitx5` and Xwayland no longer crash on host startup (#30).
- **Windows lock screen and display switching**: Respawn the Windows capture thread on secure desktop switches (#33), preserve virtual display refresh rate across mode changes, and keep WebRTC sessions connected during display mode switches (#42).
- **Direct Network adapter ranking**: Prioritize physical LAN interfaces over virtual/host-only adapters on Windows and exclude `198.18.0.0/15` on macOS (#38).
- **Notch-aware Match Screen and display mode sync**: Use usable fullscreen viewport dimensions on notched MacBooks (#40) and prevent stale status refreshes from overwriting applied display modes.
- **Input and wake reliability**: Forward mouse Back/Forward side buttons instead of triggering browser navigation (#25), preserve physical key forwarding with active CJK IMEs (#26), and recover macOS capture cleanly after sleep/wake.
- **Release pipeline hardening**: Pin build tool and action versions and restrict release asset overwrites to drafts (#56).

## v2.0.0 (2026-12-12)

### Highlights
- **Native Linux / Omarchy (Arch Linux & Hyprland) host**: Pure-C11 host packaged as a `~293 KB` Arch `.pkg.tar.zst` with a native Wayland control panel, hardware VA-API (AMD & Intel) and NVENC H.264/HEVC encoding, PipeWire Opus stereo audio, virtual displays, Wayland drag-and-drop and clipboard sync, automatic DPMS display wake and sleep inhibit, Wake-on-LAN (`/api/wake`), and automatic `ufw` `tailscale0` rule setup on package install.
- **Cross-platform file drag-and-drop & clipboard polish**: Seamless file drag-and-drop, file-manager drop targeting, and clipboard sync across macOS, Windows, and Linux.
- **Streaming, TailHTTP & visual polish**: Streaming and latency improvements, TailHTTP static file and bundled web asset optimizations, automatic system and browser language detection across all 9 locales, updated 3D app icons, and mobile touch viewer refinements (one-handed mouse dock hold-and-slide drag, responsive dock scaling, grouped arrow keys, **Maxxing** and **Data Saver** stream modes, and compact WebRTC stats in **Copy for AI** diagnostics).
- **Reliability & updates**: Windows GPU-less VM software capture and H.264 fallback, more reliable automatic Windows Firewall setup across all network profiles, independent per-platform update version tracking, and improved Hub window stability across platforms.

## v1.2.2 (2026-12-10)

### Fixes
- **macOS launch crash fix**: Fixed an Objective-C runtime crash (`SIGABRT`) that could occur when opening or resizing the TailRemote Hub window in `v1.2.1`. Windows binaries are unchanged from the signed `v1.2.1` release.

## v1.2.1 (2026-12-10)

### Highlights
- **Both installers back under 500 KB**: Trimmed binary and packaging overhead across both platforms and added a strict `< 500 KB` CI size gate on every release.
- **Windows hardware encoder sharpness & bitrate control**: Improved NVIDIA NVENC, Intel Quick Sync, and AMD AMF rate control and post-scroll text refinement across 1080p, 1440p, and 4K.
- **High-RTT weak-network recovery**: Improved TailRTC congestion recovery, NACK/RTX pacing, and static-frame refinement on 150-240 ms links.

### Fixes
- **macOS Spaces & Mission Control shortcuts (#14)**: Preserved native CoreGraphics arrow and function key classification flags so `Ctrl+Arrow` switches Spaces and triggers Mission Control reliably from remote browsers.
- **Windows hybrid-GPU Remote Unlock Lock Screen (#16)**: Hardened secure desktop capture with cross-adapter DXGI output fallback and a safe secure-desktop fallback path on hybrid-GPU laptops running in SYSTEM service mode.

## v1.2.0 (2026-12-10)

### Highlights
- **Razor-sharp 1440p60 / 4K60 text clarity & weak-network recovery**: Overhauled TailRTC pacing, congestion recovery, and post-scroll refinement across macOS and Windows. Cuts 1440p60 HEVC full p99 latency by 85% (17.2 ms vs. 113.0 ms), cuts 4K60 HEVC CPU usage by 50%, snaps dense text sharp within half a second of stopping, and keeps high-RTT / lossy links crisp and responsive.
- **Wake-on-LAN & Tailnet relay wake**: Wake sleeping machines on your LAN directly from the macOS/Windows panel, browser viewer, or `tailremote wake` CLI, automatically relaying magic packets through any online peer on the same network.
- **Self-contained Windows `TailOpus` (128 kbps) & `MiniQr`**: Replaced third-party `libopus` and `qrcodegen` with zero-dependency in-tree encoders for cleaner 128 kbps stereo audio and a leaner Windows host.
- **Folder drag-and-drop & instant clipboard transfer**: Drop full folders recursively with independent transfer jobs, live progress queue, and immediate remote clipboard upload.
- **Windows HDR-to-SDR tone-mapping**: Automatically captures Windows HDR desktops in FP16 and tone-maps to BT.709 SDR so colors stay accurate instead of washed out.
- **Chrome-first frameless Connect**: Clicking Connect on macOS or Windows now prioritizes Chrome (`--app` frameless window) for the best WebRTC hardware HEVC experience, falling back cleanly to Edge, Brave, or the system browser.

### Fixes
- **Non-US keyboards & dead keys**: Inject Windows Set-1 hardware scan codes and forward dead keys accurately across international layouts.
- **Windows reliability**: Skip background Tailscale peer discovery in LAN-only mode (#8), fix WGC `FrameArrivedHandler` COM marshaling (#10), accept Tailscale `/subproc` in non-elevated Serve checks (#11), and fix Win10 WGC stalls and cross-GPU readback.
- **Web & mobile viewer**: Click-to-expand top bar, 120s auto-reconnect across host reboots, iPad Safari pinch-zoom and Magic Keyboard cursor fixes, Android Chrome tab-switcher zoom preservation, English-only diagnostic telemetry, and hardened viewer state transitions.
- **macOS virtual displays & viewport scaling**: Retry virtual display activation cleanly and cap ScreenCaptureKit capture size to the viewer's physical display resolution.
- **Release integrity**: Added SLSA build-provenance attestations and pinned all release workflow actions to immutable commit SHAs.

## v1.1.0 (2026-12-08)

### Highlights
- **Both installers under 500 KB**: Offloaded DTLS/SRTP crypto to native OS libraries (`CommonCrypto`/`Security.framework` on macOS, Windows CNG on Windows), trimmed DTLS client code and unused dependencies, bringing both signed installers below 500 KB (macOS notarized `.dmg` 474 KB, Windows EV-signed `setup.exe` 484 KB, `TailRemote.exe` under 1 MB).
- **10-byte binary input protocol**: Replaced JSON on the high-frequency mouse, wheel, and keyboard DataChannel hot path with fixed-size binary frames (-92% payload size).
- **Streamlined zero-JSON CLI**: Removed `--json`, `devices`, and `open` (run `tailremote` with no arguments to open the window). `tailremote status` now expands version, displays, active sessions, and Tailnet peers in one plain-text view, and `tailremote update` upgrades in place.

### Fixes
- **Android Chrome + Retina macOS**: Probe and upgrade HEVC `level-id` so Android Chrome no longer clamps Retina Mac capture down to 922x598.
- **Windows audio**: Auto-reopen WASAPI loopback on `AUDCLNT_E_DEVICE_INVALIDATED` (display wake / resolution switch) and keep web Sound button state in sync.
- **macOS**: Fixed background Tailscale peer refresh flicker in LAN-only Direct Network mode (#8).
- **Windows**: Fixed physical display adapter resolution via CCD on hybrid-GPU laptops (#7).
- **Windows**: Direct-launch the user's default browser via `AssocQueryStringW(ASSOCF_IS_PROTOCOL)` to avoid the Windows 11 "Select an app to open this 'https' link" prompt with Firefox and other non-Chromium browsers.
- **macOS & Windows**: Added a brief grace window on wake / network switch so transient Tailscale blips do not flash disconnect errors.
- **Web**: Stripped dangling `<link rel="modulepreload">` tags from release bundles (eliminating console 404s on load).

## v1.0.2 (2026-12-07)

### Highlights
- **Instant sharp Frame 0 & overhauled congestion control**: 12 Mbps LAN startup with crisp idle keyframes on macOS, 72% lower P95 queue delay, and eliminated 4K semi-idle bitrate starvation.
- **Native image & rich HTML clipboard**: Preserved images and rich HTML across macOS, Windows, and web viewer paste without breaking remote clipboard ownership.
- **One-click "Copy for AI" troubleshooting**: Concise plain-language error cards across macOS, Windows, and web with a sanitized diagnostic bundle referencing `SKILL.md`.

### Fixes
- **macOS & Web**: Fixed >4K Retina codec negotiation so high-DPI displays no longer fall back to 720p.
- **Windows**: Fixed Tailscale Serve 403 errors for non-admin users via Win32 SCM status checks and `net.selfIps`.
- **Windows**: Restored the fullscreen button in Chromium `--app=` standalone windows and replaced raster badges with crisp Direct2D vectors.
- **macOS**: Handled stale `/usr/local/bin/tailscale` wrapper scripts cleanly.

## v1.0.1 (2026-12-07)

### Highlights
- **Lower end-to-end latency**: Decoupled A/V sync, 1 ms Windows capture/pacing, and split hover mouse movement onto an unreliable unordered DataChannel (`PR-SCTP`) to eliminate head-of-line blocking on lossy Wi-Fi.
- **Smarter large-file transfer pacing**: Dynamically throttles HTTP file uploads (`HTTPTransferPacer`) when TailRTC GCC detects congestion during an active desktop session, restoring full speed once clear.
- **Native image & file paste**: Browser `paste` event now handles images (including TIFF) and Finder/Explorer file paste cleanly.

### Fixes
- **Web**: Instant sharp recovery when returning to a backgrounded browser tab or macOS fullscreen Space.
- **macOS**: Fixed bottom-bar updater layout bounce and refreshed `latest.json` before retrying failed updates.

## v1.0.0 (2026-12-06)

### Highlights
- **Custom pure-C WebRTC engine (`TailRTC`)**: Hardware-accelerated HEVC/H.264 video (`VideoToolbox`, NVENC, AMF, QuickSync), Opus audio, congestion control, and data channels with zero `libwebrtc` dependency.
- **Zero-framework native hosts**: Pure AppKit + `Network.framework` (`TailHTTP`) on macOS (signed & notarized `.dmg`), and pure Win32/Direct2D + Winsock2 (`TailHTTP`) on Windows (GlobalSign EV-signed installer).
- **In-session hot display switching & virtual displays**: Native HiDPI virtual displays on headless Macs, 1-click signed virtual display driver on Windows, and seamless display switching without reconnecting.
- **Desktop & touch viewer**: Frameless desktop app window, GPU local cursor and touch dock on phones/tablets, 3-zone drag-and-drop file transfer, and optional Lock Screen / UAC unlock helper.
- **CLI & AI agent ready**: `tailremote` CLI and `SKILL.md`.
