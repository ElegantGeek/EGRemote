# EGRemote
> Windows x64 直连远程桌面宿主（基于 TailRemote 的 EGRemote 分支，AGPL-3.0）：无账号、无中继，经局域网或既有 VPN/虚拟组网直连，浏览器即可观看，6 位 TOTP 登录

## 功能
- Windows x64 专属分支：仅保留 Windows 宿主与浏览器观看端，移除 Tailscale/Tailnet、远程更新与 mDNS 广播；保留 TailRemote 原作者署名、AGPL-3.0 许可证与第三方声明
- Direct 直连网络：列出全部活动 IPv4 网卡地址（LAN、EasyTier、其他 VPN/虚拟网卡），无中继，默认 TCP 6666
- 6 位 TOTP（RFC 6238，HMAC-SHA1，±1 步）登录；面板显示二维码 + 复制链接 + 6 位码验证，不显示明文密钥；连接断开即失效
- 浏览器观看端（无需安装客户端）：WebRTC DTLS/SRTP，优先 H.265/H.264 硬件编码，软件回退；Opus 音频、剪切板、拖放文件传输
- Windows 服务 EGRemote（LocalSystem）提供 Remote Unlock（锁屏 / Ctrl+Alt+Del / UAC）；托盘常驻
- 虚拟显示器支持：初始设置引导一键下载、SHA-256 校验并安装固定版本 Virtual Display Driver；兼容 Spacedesk 等第三方虚拟显示器
- 首次启动初始设置引导：安装器预检显卡驱动与虚拟显示器，引导卡片展示状态并一键安装；点击面板版本徽章可重新打开
- Windows 服务自动恢复（v1.0.9）：安装/升级时配置 SCM 失败恢复动作（5s / 15s / 60s 重启，24h 重置失败计数）；配置失败返回 ServiceConfig 错误
- 默认直连端口 6666（v1.1.0）：新安装及未保存端口配置默认监听 TCP 6666（原 7444）；已有保存配置保持原端口
- 多语言：面板/安装器/浏览器观看端 9 种语言，含 i18n 占位符一致性测试
- 文档：README/RELEASE 由 EGR 维护；docs/DEVELOPMENT.md、windows/README.md 记录构建/打包/测试；SECURITY.md 安全模型；SKILL.md Agent 操作说明
- 许可证与署名：基于 TailRemote by Lewis Orton（https://github.com/LewisOrton/tailremote），AGPL-3.0（LICENSE），第三方声明见 THIRD_PARTY_LICENSES.md；安全模型见 SECURITY.md；Agent 安装/排障说明见 SKILL.md
- 版本与发布约定：开发分支 `egremote-v1` 已快进到默认分支 `main`；发布标签与 GitHub Release 使用 `egremote-v` 加版本号（例如 `egremote-v1.1.0`），历史版本沿用此格式；本地构建产物在 `dist/`（不进 Git）；EGR 发布集规范与已知扫描阻断见 docs/DEVELOPMENT.md

## 技术栈 / 目录
- 技术栈：C++20 / Win32、CMake 3.24+ / Visual Studio 2022 Build Tools / Ninja、Windows Media Foundation（H.264 / H.265 硬件编码）、TailRTC（内置 C 核心）/ Mbed TLS 3.6.4、浏览器观看端（原生 JS，9 种语言 i18n）、Python 3 + zopfli（发布打包）
- 关键目录：windows/（host、panel、installer、tests、构建与打包脚本）、web/（浏览器观看端与语言包）、tailrtc/（内置传输/编解码库）、shared/、docs/、scripts/、tests/

## 构建与运行
```bash
# 安装依赖
运行 windows\release.ps1 产出的 EGRemote-1.1.0-windows-x64-setup.exe（需管理员权限；安装 EGRemote 服务、C:\Program Files\EGRemote、EGRemote.exe --tray 登录项、防火墙规则与开始菜单快捷方式），按安装器/首次启动初始设置引导完成配置

# 构建
Windows x64：在 VS 2022 开发者环境（cmd/PowerShell）运行 .\windows\build.ps1 -Architecture x64 -UnitTests，或 cmake -S windows -B out -G Ninja -DCMAKE_BUILD_TYPE=Release -DEGREMOTE_BUILD_TESTS=ON -DEGREMOTE_VERSION=1.1.0 && cmake --build out --parallel；发布包：.\windows\release.ps1 -Architecture x64 -Version 1.1.0

# 运行
安装后自动启动托盘与 EGRemote 服务；面板显示直连地址与 TOTP 配对二维码。CLI：egremote status / egremote help；观看端：浏览器访问 http://<ip>:6666/ 并输入 6 位 TOTP 验证码

# 测试 / 校验
ctest --test-dir out --output-on-failure；发布包一致性：python windows\tests\verify_packaged_release.py setup.exe portable.zip。1.1.0 结果：CTest 22/23 通过（test_package_payload 需带 zopfli 的 Python 3.12，单独运行通过；test_direct_network 的 refreshLocalKeyAcl 需管理员权限，1.0.8 同机同样失败，默认端口 6666 断言已在 main 开头执行通过）；verify_packaged_release.py 38 个文件 SHA-256 一致
```

## 使用
1) 运行 setup 或便携版 EGRemote.exe；无实体显示器时按首次启动初始设置引导安装虚拟显示器（EGRemote VDD 或 Spacedesk）。2) 在面板选择直连网卡地址（LAN / EasyTier / 其他 VPN，默认 TCP 6666）。3) 另一台设备浏览器打开 http://<ip>:6666/，扫描面板 TOTP 二维码或复制 otpauth 链接绑定验证器，输入 6 位验证码。4) 观看端支持画面、码率、剪切板、拖放文件传输与远程控制；面板可重置 TOTP、重开设置引导、查看版本徽章。5) v1.0.9 起服务异常崩溃由 Windows SCM 在 5s / 15s / 60s 后自动重启，24h 重置失败计数；v1.1.0 起新安装及未保存配置默认直连端口为 6666。

## 版本与发布
- 当前版本：1.1.0
- 产物 / 下载：GitHub Releases：https://github.com/ElegantGeek/EGRemote/releases
