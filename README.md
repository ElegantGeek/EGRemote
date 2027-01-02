# EGRemote
> 轻量原生跨平台远程桌面宿主（macOS · Windows · Linux），通过 Tailscale、EasyTier 或 LAN/VPN 直连，浏览器观看，Direct 使用 6 位 TOTP 认证

## 功能
- 以上游 TailRemote v2.6.1（提交 322f71e）为基线做薄 fork，恢复 Tailscale/Tailnet、mDNS 广播、三端宿主面板、远程更新与远程语言包下载等上游能力
- 品牌与包名统一为 EGRemote：应用名、安装包、桌面文件、服务名、bundle id（com.elegantgeek.egremote）、图标与 9 种语言 README/文案；保留原作者 Lewis Orton 署名、AGPL-3.0 许可与上游来源说明
- Direct（LAN/VPN）认证由静态码替换为 6 位数字 TOTP（RFC 6238 HMAC-SHA1，30 秒周期，±1 步窗口，防重放），三端面板显示 otpauth 二维码并支持重置 TOTP；macOS/Windows/Linux 均提供待绑定二维码/复制 TOTP 链接/6 位动态码验证绑定与二次确认重置，连接二维码与绑定二维码分离
- 三端按 IP 失败限流：30 秒窗口内 5 次失败触发锁定，锁定时长 30s→60s→120s…递增封顶 1 小时，成功登录清零
- 观看端顶栏关机按钮点击后弹出确认弹窗，确认后立即通过 POST /api/power 执行正常关机（支持取消、Esc 与点击外部关闭，弹窗期间顶栏不自动收起）；三端实现优雅关机（Windows ExitWindowsEx 非强制、Linux systemctl/loginctl poweroff、macOS osascript shut down）
- 观看端新增手机触屏全屏按钮（含 iOS webkitEnterFullscreen 回退）与 6 位数字 TOTP 输入，9 份语言包同步
- 三端宿主面板新增与 Tailscale 并列的 EasyTier 一级页面：检测官方 easytier-core（PATH/常见路径）、未安装引导到官方发布页、导入并持久化 TOML、启停 easytier-core -c <toml>、显示运行状态与退出码；不内置或分发 core；Windows/macOS/Linux 的 EasyTier 页面统一为 Tailscale 同款图标块、橙色未安装提示与“获取 EasyTier”行内链接，隐藏未安装时的配置和启停控件
- 三端仅交付安装器：Windows x64/arm64 setup.exe、macOS arm64 dmg、Linux amd64/arm64 deb 与 Arch x86_64 pkg.tar.zst；不再发布便携 zip/tar 包
- Windows ARM64 由 EGRemote 自行移植构建与打包（上游仅支持 Windows x64；官方 VDD 虚拟显示器驱动仅 x64，ARM64 下明确提示不可用）；ARM64 安装器标注 experimental
- 更新源、VDD 下载白名单、远程语言包与文档链接切换到 EGRemote 自有 GitHub 地址，避免沿用 TailRemote 更新链
- 发布标签沿用 egremote-v 加版本号，由 EGR 维护 README/RELEASE 并通过 GitHub Releases 发布

## 技术栈 / 目录
- 技术栈：C++20 / Win32（Windows 宿主与面板），C11 / Wayland / OpenGL（Linux 宿主与面板，OpenSSL、PipeWire、libei），Swift / AppKit / VideoToolbox（macOS 宿主与面板），TailRTC / Mbed TLS（WebRTC 与传输），原生 JavaScript 浏览器观看端（9 种语言 i18n），CMake / Ninja / Swift Package Manager / Python 3
- 关键目录：windows/（host、panel、installer、tests、build.ps1、release.ps1）、linux/（src host/panel/cli、packaging、tests、CMakeLists.txt）、macos/（Sources/EGRemote、Tests、build.sh、release.sh）、web/（浏览器观看端、语言包、全屏与快捷关机）、tailrtc/（传输/编解码库）、shared/、docs/、scripts/、tests/、.github/workflows/（三端构建与发布工作流）

## 构建与运行
```bash
# 安装依赖
macOS 运行 EGRemote-<ver>-arm64.dmg；Windows 运行 EGRemote-<ver>-windows-x64-setup.exe 或 EGRemote-<ver>-windows-arm64-setup.exe；Linux 安装 egremote_<ver>_amd64.deb / egremote_<ver>_arm64.deb 或 Arch egremote-<ver>-x86_64.pkg.tar.zst

# 构建
Windows：.\windows\release.ps1 -Architecture x64|arm64 -Version <ver>（或 windows/build.ps1）；macOS：./macos/build.sh --release 与 ./macos/release.sh；Linux：cmake -S linux -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DEGREMOTE_VERSION=<ver> && cmake --build build-linux --parallel，并用 linux/packaging/deb/build-deb.sh 或 Arch PKGBUILD 打包

# 运行
安装后启动 EGRemote 宿主：面板选择 Tailscale、EasyTier 或 Direct（LAN/VPN，默认 tcp 7444）；浏览器打开观看地址并输入 6 位 TOTP；EasyTier 页面检测官方 easytier-core、导入 TOML 并启停

# 测试 / 校验
Linux：ctest --test-dir build-linux --output-on-failure；macOS：swift test（macos 包）；Windows：windows/build.ps1 -UnitTests -HttpTests 后 ctest 及 windows/tests/verify_packaged_release.py；Web：node --check web/*.js、python3 web/check-i18n-keys.py；发布前由 EGR check 与三端各自 CI/真机验证
```

## 使用
1) 在目标机器安装对应平台安装器并启动宿主。2) Tailscale 模式使用 Tailnet HTTPS 地址；Direct 模式在面板查看 LAN/VPN 地址（默认 7444），在面板 TOTP 区块扫描绑定二维码或复制 TOTP 链接，输入 6 位验证码完成绑定后登录；已绑定时可二次确认重置 TOTP。3) EasyTier 模式在 EasyTier 一级页面检测/安装官方 easytier-core、导入 TOML 配置并启停。4) 浏览器观看端顶栏依次为钉住、关机、全屏、显示器等按钮；点击关机按钮弹出确认弹窗，确认后立即正常关机；手机触屏支持全屏按钮，桌面端可远程控制、剪贴板与文件传输。5) 三端只发布安装器，Windows ARM64 为自移植实验目标。

## 版本与发布
- 当前版本：2.4.2
- 产物 / 下载：GitHub Releases：https://github.com/ElegantGeek/EGRemote/releases
