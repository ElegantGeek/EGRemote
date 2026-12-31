#include "PanelState.h"
#include <shellapi.h>
#include <thread>
#include <cmath>
#include <memory>

namespace panel_ui {
namespace {

constexpr wchar_t kGuideRegKey[] = L"Software\\EGRemote";
constexpr wchar_t kGuideCompletedValue[] = L"SetupGuideCompleted";

bool gpuIsOk(const tv::syscheck::Environment& env) {
    return env.gpu == tv::syscheck::GpuState::Ok;
}

bool vddIsReady(const tv::syscheck::Environment& env) {
    return env.vddInstalled && !env.vddDisabled;
}

std::wstring guideGpuBody(const tv::syscheck::Environment& env) {
    if (env.gpu == tv::syscheck::GpuState::Ok) {
        const std::wstring name = env.gpuName.empty() ? L"GPU" : env.gpuName;
        return tv::i18n::format(T(tv::i18n::Key::GuideGpuOkFmt), L"{name}", name);
    }
    return T(env.gpu == tv::syscheck::GpuState::BasicDisplay ? tv::i18n::Key::GuideGpuBasic
                                                             : tv::i18n::Key::GuideGpuMissing);
}

std::wstring guideVddBody(const tv::syscheck::Environment& env) {
    if (env.vddInstalled && !env.vddDisabled) return T(tv::i18n::Key::GuideVddReady);
    if (env.vddInstalled && env.vddDisabled) return T(tv::i18n::Key::GuideVddDisabled);
    if (!env.hasPhysicalDisplay) return T(tv::i18n::Key::GuideVddRequired);
    return T(tv::i18n::Key::GuideVddRecommended);
}

std::wstring guideSecondaryLabel(const tv::syscheck::Environment& env) {
    return T(env.hasPhysicalDisplay ? tv::i18n::Key::GuideSkipBtn : tv::i18n::Key::GuideLaterBtn);
}

int textHeightPx(const std::wstring& text, IDWriteTextFormat* fmt, int widthPx) {
    if (text.empty() || !fmt || widthPx <= 0) return std::max(1, px(20));
    const float h = measureWrappedTextHeight(text, fmt, float(widthPx));
    return std::max(px(18), int(std::ceil(h)));
}

int textWidthPx(const std::wstring& text, IDWriteTextFormat* fmt, int extraPx) {
    const float w = fmt ? measureTextWidth(text, fmt) : 0.0f;
    return int(std::ceil(w)) + extraPx;
}

struct GuideMetrics {
    int cw = 0, ch = 0, margin = 0;
    int titleY = 0, titleH = 0, subY = 0, subH = 0;
    int gpuCardX = 0, gpuCardY = 0, gpuCardW = 0, gpuCardH = 0;
    int gpuIconX = 0, gpuIconY = 0, gpuIconS = 0, gpuLabelX = 0, gpuLabelY = 0, gpuLabelH = 0;
    int gpuBodyX = 0, gpuBodyY = 0, gpuBodyW = 0, gpuBodyH = 0;
    int gpuBtnY = 0, gpuBtnH = 0, devBtnX = 0, devBtnW = 0, winBtnX = 0, winBtnW = 0;
    int vddCardX = 0, vddCardY = 0, vddCardW = 0, vddCardH = 0;
    int vddIconX = 0, vddIconY = 0, vddIconS = 0, vddLabelX = 0, vddLabelY = 0, vddLabelH = 0;
    int vddBodyX = 0, vddBodyY = 0, vddBodyW = 0, vddBodyH = 0;
    int vddStatusY = 0, vddStatusH = 0;
    int recheckX = 0, recheckY = 0, recheckW = 0, recheckH = 0;
    int laterX = 0, laterY = 0, laterW = 0, laterH = 0;
    int primaryX = 0, primaryY = 0, primaryW = 0, primaryH = 0;
    int closeX = 0, closeY = 0, closeS = 0;
};

GuideMetrics computeGuideMetrics() {
    GuideMetrics m;
    const auto& env = dialogs.guideEnv;
    m.cw = px(540);
    m.margin = px(24);
    const int cardX = m.margin;
    const int cardW = m.cw - m.margin * 2;
    const int pad = px(16);
    const int iconS = px(22);
    const int textGap = px(10);
    const int contentX = cardX + pad + iconS + textGap;
    const int bodyW = cardX + cardW - pad - contentX;

    m.titleY = px(22);
    m.titleH = px(30);
    m.closeS = px(28);
    m.closeX = m.cw - m.margin - m.closeS;
    m.closeY = px(18);
    m.subY = px(58);
    m.subH = textHeightPx(T(tv::i18n::Key::GuideSubtitle), theme.fmtSmall.Get(), cardW);
    int y = m.subY + m.subH + px(18);

    // GPU status card
    m.gpuCardX = cardX;
    m.gpuCardY = y;
    m.gpuCardW = cardW;
    m.gpuIconX = cardX + pad;
    m.gpuIconY = y + px(14);
    m.gpuIconS = iconS;
    m.gpuLabelX = contentX;
    m.gpuLabelY = y + px(14);
    m.gpuLabelH = px(22);
    m.gpuBodyX = contentX;
    m.gpuBodyY = m.gpuLabelY + m.gpuLabelH + px(6);
    m.gpuBodyW = bodyW;
    m.gpuBodyH = textHeightPx(guideGpuBody(env), theme.fmtRegular.Get(), bodyW);
    int gpuH = px(14) + px(22) + px(6) + m.gpuBodyH + px(14);
    if (!gpuIsOk(env)) {
        m.gpuBtnH = px(28);
        m.gpuBtnY = m.gpuBodyY + m.gpuBodyH + px(10);
        m.devBtnW = std::max(px(88), textWidthPx(T(tv::i18n::Key::GuideDeviceManagerBtn), theme.fmtSmall.Get(), px(24)));
        m.winBtnW = std::max(px(96), textWidthPx(T(tv::i18n::Key::GuideWindowsUpdateBtn), theme.fmtSmall.Get(), px(24)));
        if (m.devBtnW + px(8) + m.winBtnW > bodyW && bodyW > px(16)) {
            const int avail = std::max(px(40), bodyW - px(8));
            const int total = m.devBtnW + m.winBtnW;
            m.devBtnW = std::max(px(48), int(double(m.devBtnW) * avail / total));
            m.winBtnW = std::max(px(48), avail - m.devBtnW);
        }
        m.devBtnX = contentX;
        m.winBtnX = m.devBtnX + m.devBtnW + px(8);
        gpuH += px(10) + m.gpuBtnH;
    }
    m.gpuCardH = gpuH;

    // Virtual display card
    y = m.gpuCardY + m.gpuCardH + px(12);
    m.vddCardX = cardX;
    m.vddCardY = y;
    m.vddCardW = cardW;
    m.vddIconX = cardX + pad;
    m.vddIconY = y + px(14);
    m.vddIconS = iconS;
    m.vddLabelX = contentX;
    m.vddLabelY = y + px(14);
    m.vddLabelH = px(22);
    m.vddBodyX = contentX;
    m.vddBodyY = m.vddLabelY + m.vddLabelH + px(6);
    m.vddBodyW = bodyW;
    m.vddBodyH = textHeightPx(guideVddBody(env), theme.fmtRegular.Get(), bodyW);
    int vddH = px(14) + px(22) + px(6) + m.vddBodyH + px(14);
    if (!dialogs.guideStatus.empty()) {
        m.vddStatusY = m.vddBodyY + m.vddBodyH + px(8);
        m.vddStatusH = px(38);
        vddH += px(8) + m.vddStatusH;
    }
    m.vddCardH = vddH;

    // Footer buttons
    const int footerY = m.vddCardY + m.vddCardH + px(16);
    const int gap = px(8);
    m.primaryH = px(34);
    m.primaryY = footerY;
    const bool needsInstall = !vddIsReady(env);
    const std::wstring primaryLabel =
        T(needsInstall ? tv::i18n::Key::GuideInstallVddBtn : tv::i18n::Key::GuideFinishBtn);
    m.primaryW = std::max(px(150), textWidthPx(primaryLabel, theme.fmtSemiBold.Get(), px(28)));

    m.recheckH = px(34);
    m.recheckY = footerY;
    m.recheckW = std::max(px(88), textWidthPx(T(tv::i18n::Key::GuideRecheckBtn), theme.fmtSemiBold.Get(), px(24)));
    m.recheckX = m.margin;

    // Keep the whole footer inside the card even for long translations: Recheck stays on the left,
    // the primary action stays pinned to the right, and the secondary action shrinks between them.
    const int minPrimary = px(96);
    if (m.recheckW > cardW - minPrimary - gap) m.recheckW = std::max(px(48), cardW - minPrimary - gap);
    if (needsInstall) {
        m.laterH = px(34);
        m.laterY = footerY;
        m.laterW = std::max(px(84), textWidthPx(guideSecondaryLabel(env), theme.fmtSemiBold.Get(), px(24)));
        m.primaryW = std::min(m.primaryW, cardW);
        int avail = cardW - m.recheckW - gap * 2;
        int over = m.laterW + gap + m.primaryW - avail;
        if (over > 0) {
            const int laterMin = px(56);
            int cut = std::min(over, std::max(0, m.laterW - laterMin));
            m.laterW -= cut;
            over -= cut;
        }
        if (over > 0) {
            int cut = std::min(over, std::max(0, m.primaryW - minPrimary));
            m.primaryW -= cut;
            over -= cut;
        }
        if (over > 0) m.laterW = std::max(px(32), m.laterW - over);
        m.primaryX = m.cw - m.margin - m.primaryW;
        m.laterX = m.primaryX - gap - m.laterW;
        if (m.laterX < m.recheckX + m.recheckW + gap) m.laterX = m.recheckX + m.recheckW + gap;
    } else {
        m.primaryW = std::min(m.primaryW, std::max(px(48), cardW - m.recheckW - gap));
        m.primaryX = m.cw - m.margin - m.primaryW;
    }

    m.ch = footerY + m.primaryH + px(20);
    return m;
}

bool guideMarkerDone() {
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, kGuideRegKey, kGuideCompletedValue, RRF_RT_REG_DWORD,
                        nullptr, &value, &size) == ERROR_SUCCESS && value != 0;
}

void setGuideMarkerDone() {
    const DWORD one = 1;
    RegSetKeyValueW(HKEY_CURRENT_USER, kGuideRegKey, kGuideCompletedValue, REG_DWORD, &one, sizeof(one));
}

std::wstring windowLabel(HWND h) {
    wchar_t buf[512]{};
    GetWindowTextW(h, buf, 512);
    return buf;
}

void drawGuideStatusIcon(float left, float top, float size, bool ok) {
    const D2D1_POINT_2F center = D2D1::Point2F(left + size * 0.5f, top + size * 0.5f);
    const float radius = size * 0.5f;
    auto bg = makeBrush(ok ? theme.good : theme.warnOrange, 0.16f);
    theme.drawingTarget()->FillEllipse(D2D1::Ellipse(center, radius, radius), bg.Get());
    if (ok) {
        drawCheckIcon(center.x, center.y, theme.good);
    } else {
        drawText(L"!", theme.fmtSemiBold.Get(), left, top, size, size, theme.warnOrange,
                 DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

void drawGuideCard(float x, float y, float w, float h) {
    fillRoundRect(x, y, w, h, pxf(12.0f), theme.bg, theme.line, theme.highContrast ? 1.0f : 0.82f, 1.0f);
}

void paintSetupGuide(HWND w) {
    ensureD2D();
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(w, &ps);
    RECT cr{};
    GetClientRect(w, &cr);
    const int cw = std::max<int>(1, cr.right);
    const int ch = std::max<int>(1, cr.bottom);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    if (theme.d2dRT) {
        RECT target{0, 0, cw, ch};
        theme.d2dRT->BindDC(mem, &target);
        theme.d2dRT->BeginDraw();
        theme.d2dRT->SetTransform(D2D1::Matrix3x2F::Identity());
        theme.d2dRT->Clear(d2dColor(theme.card));
        fillRoundRect(0.5f, 0.5f, float(cw) - 1.0f, float(ch) - 1.0f, pxf(16.0f), theme.card, theme.line,
                      theme.highContrast ? 1.0f : 0.7f, 1.0f);

        const GuideMetrics m = computeGuideMetrics();
        const auto& env = dialogs.guideEnv;
        drawText(T(tv::i18n::Key::GuideTitle), theme.fmtHost.Get(), float(m.margin), float(m.titleY),
                 float(m.closeX - m.margin - px(8)), float(m.titleH), theme.ink);
        drawText(T(tv::i18n::Key::GuideSubtitle), theme.fmtSmall.Get(), float(m.margin), float(m.subY),
                 float(m.cw - m.margin * 2), float(m.subH), theme.muted, DWRITE_TEXT_ALIGNMENT_LEADING, false, true);

        // GPU driver card
        drawGuideCard(float(m.gpuCardX), float(m.gpuCardY), float(m.gpuCardW), float(m.gpuCardH));
        const bool gpuOk = gpuIsOk(env);
        drawGuideStatusIcon(float(m.gpuIconX), float(m.gpuIconY), float(m.gpuIconS), gpuOk);
        drawText(T(tv::i18n::Key::GuideGpuLabel), theme.fmtSemiBold.Get(), float(m.gpuLabelX), float(m.gpuLabelY),
                 float(m.gpuBodyW), float(m.gpuLabelH), theme.ink);
        drawText(guideGpuBody(env), theme.fmtRegular.Get(), float(m.gpuBodyX), float(m.gpuBodyY),
                 float(m.gpuBodyW), float(m.gpuBodyH), theme.muted, DWRITE_TEXT_ALIGNMENT_LEADING, false, true);

        // Virtual display card
        drawGuideCard(float(m.vddCardX), float(m.vddCardY), float(m.vddCardW), float(m.vddCardH));
        const bool vddOk = vddIsReady(env);
        drawGuideStatusIcon(float(m.vddIconX), float(m.vddIconY), float(m.vddIconS), vddOk);
        drawText(T(tv::i18n::Key::GuideVddLabel), theme.fmtSemiBold.Get(), float(m.vddLabelX), float(m.vddLabelY),
                 float(m.vddBodyW), float(m.vddLabelH), theme.ink);
        drawText(guideVddBody(env), theme.fmtRegular.Get(), float(m.vddBodyX), float(m.vddBodyY),
                 float(m.vddBodyW), float(m.vddBodyH), theme.muted, DWRITE_TEXT_ALIGNMENT_LEADING, false, true);
        if (!dialogs.guideStatus.empty()) {
            drawText(dialogs.guideStatus, theme.fmtSmall.Get(), float(m.vddBodyX), float(m.vddStatusY),
                     float(m.vddBodyW), float(m.vddStatusH), theme.accent, DWRITE_TEXT_ALIGNMENT_LEADING, false, true);
        }

        theme.d2dRT->EndDraw();
    }
    BitBlt(dc, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(w, &ps);
}

void drawGuideButton(const DRAWITEMSTRUCT* d) {
    if (!d || d->CtlType != ODT_BUTTON) return;
    const int w = std::max<int>(1, int(d->rcItem.right - d->rcItem.left));
    const int h = std::max<int>(1, int(d->rcItem.bottom - d->rcItem.top));
    const int id = int(d->CtlID);
    const bool primary = id == GuidePrimary;
    const bool compact = id == GuideDeviceManager || id == GuideWindowsUpdate || id == GuideClose;
    const bool disabled = (d->itemState & ODS_DISABLED) != 0;
    const bool pressed = (d->itemState & ODS_SELECTED) != 0;
    const bool hot = d->hwndItem == hotButton && !disabled;
    HDC mem = CreateCompatibleDC(d->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(d->hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    if (theme.d2dRT) {
        RECT target{0, 0, w, h};
        theme.d2dRT->BindDC(mem, &target);
        theme.d2dRT->BeginDraw();
        theme.d2dRT->SetTransform(D2D1::Matrix3x2F::Identity());
        theme.d2dRT->Clear(d2dColor(compact ? theme.bg : theme.card));
        const float r = pxf(compact ? 7.0f : 9.0f);
        if (primary) {
            const COLORREF fill = disabled ? theme.line : (pressed || hot) ? theme.accentHover : theme.accent;
            fillRoundRect(0.5f, 0.5f, float(w) - 1.0f, float(h) - 1.0f, r, fill, fill, 0.0f, 0.0f);
        } else {
            const COLORREF fill = hot ? theme.rowHover : theme.card;
            fillRoundRect(0.5f, 0.5f, float(w) - 1.0f, float(h) - 1.0f, r, fill, theme.line,
                          theme.highContrast ? 1.0f : 0.7f, 1.0f);
        }
        const COLORREF fg = primary ? (disabled ? theme.muted : theme.accentText)
                                    : (disabled ? theme.muted : theme.ink);
        drawText(windowLabel(d->hwndItem), compact ? theme.fmtSmall.Get() : theme.fmtSemiBold.Get(), 0.0f, 0.0f,
                 float(w), float(h), fg, DWRITE_TEXT_ALIGNMENT_CENTER);
        theme.d2dRT->EndDraw();
    }
    BitBlt(d->hDC, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

HWND makeGuideButton(HWND parent, int id) {
    HWND btn = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | BS_FLAT, 0, 0, 10, 10,
                               parent, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
    if (btn) SetWindowSubclass(btn, hoverProc, 1, 0);
    return btn;
}

void openSystemTool(HWND owner, const wchar_t* what) {
    if (wcscmp(what, L"devmgmt.msc") == 0) {
        wchar_t dir[MAX_PATH]{};
        GetSystemDirectoryW(dir, MAX_PATH);
        const std::wstring path = std::wstring(dir) + L"\\devmgmt.msc";
        ShellExecuteW(owner, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    ShellExecuteW(owner, L"open", what, nullptr, nullptr, SW_SHOWNORMAL);
}

void startVirtualDisplayInstall(HWND owner) {
    if (dialogs.guideBusy || !mainWindow) return;
    dialogs.guideBusy = true;
    dialogs.guideStatus = T(tv::i18n::Key::VddDownloading);
    layoutSetupGuide(owner);
    // `owner` (the guide window) is only the parent for UAC/driver UI. Progress and completion messages
    // always go to the main panel window, which owns handlePanelAppMessage() and the guide state.
    const HWND notify = mainWindow;
    std::thread([owner, notify]() {
        auto res = std::make_unique<tv::vdd::InstallResult>(tv::vdd::downloadAndInstallDriver(
            owner, 1920, 1080, true, [notify](const std::string& stage) {
                const WPARAM code = stage == "downloading" ? 0 : stage == "verifying" ? 1 : 2;
                if (notify) PostMessageW(notify, vddStageMsg, code, 0);
            }));
        postHeap(notify, vddInstallDone, 0, std::move(res));
    }).detach();
}

} // namespace

bool setupGuideCompleted() { return guideMarkerDone(); }
void markSetupGuideCompleted() { setGuideMarkerDone(); }

void layoutSetupGuide(HWND w) {
    if (!w || !IsWindow(w)) return;
    const GuideMetrics m = computeGuideMetrics();
    RECT wr{};
    GetWindowRect(w, &wr);
    RECT mr{};
    const bool hasMain = mainWindow && IsWindow(mainWindow) && !IsIconic(mainWindow) &&
                         GetWindowRect(mainWindow, &mr) && mr.right > mr.left;
    HMONITOR mon = MonitorFromWindow(hasMain ? mainWindow : w, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    const int workW = mi.rcWork.right - mi.rcWork.left;
    const int workH = mi.rcWork.bottom - mi.rcWork.top;
    int ww = m.cw, wh = m.ch;
    if (ww > workW) ww = workW;
    if (wh > workH) wh = workH;
    int x = hasMain ? (mr.left + mr.right - ww) / 2 : mi.rcWork.left + (workW - ww) / 2;
    int y = hasMain ? (mr.top + mr.bottom - wh) / 2 : mi.rcWork.top + (workH - wh) / 2;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    if (x + ww > mi.rcWork.right) x = mi.rcWork.right - ww;
    if (y + wh > mi.rcWork.bottom) y = mi.rcWork.bottom - wh;
    if (wr.left != x || wr.top != y || wr.right - wr.left != ww || wr.bottom - wr.top != wh)
        SetWindowPos(w, nullptr, x, y, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);

    const bool needsInstall = !vddIsReady(dialogs.guideEnv);
    const bool busy = dialogs.guideBusy;
    if (dialogs.guidePrimaryBtn) {
        SetWindowTextW(dialogs.guidePrimaryBtn,
                       T(needsInstall ? tv::i18n::Key::GuideInstallVddBtn : tv::i18n::Key::GuideFinishBtn).c_str());
        MoveWindow(dialogs.guidePrimaryBtn, m.primaryX, m.primaryY, m.primaryW, m.primaryH, TRUE);
        EnableWindow(dialogs.guidePrimaryBtn, !busy);
    }
    if (dialogs.guideLaterBtn) {
        SetWindowTextW(dialogs.guideLaterBtn, guideSecondaryLabel(dialogs.guideEnv).c_str());
        ShowWindow(dialogs.guideLaterBtn, needsInstall ? SW_SHOWNA : SW_HIDE);
        if (needsInstall) MoveWindow(dialogs.guideLaterBtn, m.laterX, m.laterY, m.laterW, m.laterH, TRUE);
        EnableWindow(dialogs.guideLaterBtn, !busy);
    }
    if (dialogs.guideRecheckBtn) {
        MoveWindow(dialogs.guideRecheckBtn, m.recheckX, m.recheckY, m.recheckW, m.recheckH, TRUE);
        EnableWindow(dialogs.guideRecheckBtn, !busy);
    }
    if (dialogs.guideCloseBtn) {
        MoveWindow(dialogs.guideCloseBtn, m.closeX, m.closeY, m.closeS, m.closeS, TRUE);
        EnableWindow(dialogs.guideCloseBtn, !busy);
    }
    if (dialogs.guideDevMgrBtn) {
        const bool show = !gpuIsOk(dialogs.guideEnv);
        ShowWindow(dialogs.guideDevMgrBtn, show ? SW_SHOWNA : SW_HIDE);
        if (show) MoveWindow(dialogs.guideDevMgrBtn, m.devBtnX, m.gpuBtnY, m.devBtnW, m.gpuBtnH, TRUE);
        EnableWindow(dialogs.guideDevMgrBtn, !busy);
    }
    if (dialogs.guideWinUpdateBtn) {
        const bool show = !gpuIsOk(dialogs.guideEnv);
        ShowWindow(dialogs.guideWinUpdateBtn, show ? SW_SHOWNA : SW_HIDE);
        if (show) MoveWindow(dialogs.guideWinUpdateBtn, m.winBtnX, m.gpuBtnY, m.winBtnW, m.gpuBtnH, TRUE);
        EnableWindow(dialogs.guideWinUpdateBtn, !busy);
    }
    InvalidateRect(w, nullptr, FALSE);
}

void openSetupGuide() {
    if (dialogs.guideWindow && IsWindow(dialogs.guideWindow)) {
        if (!dialogs.guideBusy) {
            dialogs.guideEnv = tv::syscheck::check();
            dialogs.guideStatus.clear();
            layoutSetupGuide(dialogs.guideWindow);
        }
        ShowWindow(dialogs.guideWindow, SW_SHOW);
        SetForegroundWindow(dialogs.guideWindow);
        return;
    }
    dialogs.guideEnv = tv::syscheck::check();
    dialogs.guideBusy = false;
    dialogs.guideStatus.clear();
    const GuideMetrics m = computeGuideMetrics();
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW, guideClass, L"EGRemote", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
                             0, 0, m.cw, m.ch, mainWindow, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (w) {
        ShowWindow(w, SW_SHOW);
        SetForegroundWindow(w);
    }
}

LRESULT CALLBACK guideProc(HWND w, UINT msg, WPARAM a, LPARAM b) {
    switch (msg) {
    case WM_CREATE: {
        dialogs.guideWindow = w;
        dialogs.guidePrimaryBtn = makeGuideButton(w, GuidePrimary);
        dialogs.guideLaterBtn = makeGuideButton(w, GuideLater);
        dialogs.guideRecheckBtn = makeGuideButton(w, GuideRecheck);
        dialogs.guideDevMgrBtn = makeGuideButton(w, GuideDeviceManager);
        dialogs.guideWinUpdateBtn = makeGuideButton(w, GuideWindowsUpdate);
        dialogs.guideCloseBtn = makeGuideButton(w, GuideClose);
        SetWindowTextW(dialogs.guideCloseBtn, L"\u00D7");
        SetWindowTextW(dialogs.guideRecheckBtn, T(tv::i18n::Key::GuideRecheckBtn).c_str());
        SetWindowTextW(dialogs.guideLaterBtn, T(tv::i18n::Key::GuideLaterBtn).c_str());
        SetWindowTextW(dialogs.guideDevMgrBtn, T(tv::i18n::Key::GuideDeviceManagerBtn).c_str());
        SetWindowTextW(dialogs.guideWinUpdateBtn, T(tv::i18n::Key::GuideWindowsUpdateBtn).c_str());
        layoutSetupGuide(w);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paintSetupGuide(w);
        return 0;
    case WM_DRAWITEM:
        drawGuideButton(reinterpret_cast<const DRAWITEMSTRUCT*>(b));
        return TRUE;
    case WM_DPICHANGED: {
        const UINT newDpi = HIWORD(a);
        if (newDpi >= 96) dpi = int(newDpi);
        fonts();
        layoutSetupGuide(w);
        return 0;
    }
    case WM_NCHITTEST:
        return HTCAPTION;
    case WM_NCLBUTTONDOWN:
        if (a == HTCAPTION) {
            ReleaseCapture();
            SendMessageW(w, WM_SYSCOMMAND, SC_MOVE | 0x0002, 0);
            return 0;
        }
        break;
    case WM_COMMAND: {
        const int id = LOWORD(a);
        if (HIWORD(a) != BN_CLICKED || dialogs.guideBusy) return 0;
        if (id == GuidePrimary) {
            if (vddIsReady(dialogs.guideEnv)) {
                markSetupGuideCompleted();
                DestroyWindow(w);
            } else {
                startVirtualDisplayInstall(w);
            }
        } else if (id == GuideLater) {
            // Optional on PCs with a physical display: let the user dismiss it for good.
            // Without a physical display the virtual display is required, so only defer.
            if (dialogs.guideEnv.hasPhysicalDisplay) markSetupGuideCompleted();
            DestroyWindow(w);
        } else if (id == GuideRecheck) {
            dialogs.guideEnv = tv::syscheck::check();
            dialogs.guideStatus.clear();
            layoutSetupGuide(w);
        } else if (id == GuideDeviceManager) {
            openSystemTool(w, L"devmgmt.msc");
        } else if (id == GuideWindowsUpdate) {
            openSystemTool(w, L"ms-settings:windowsupdate");
        } else if (id == GuideClose) {
            // Closing the guide never records completion; the guide returns on the next launch
            // unless the user finishes the setup (Done / Skip on a desktop with a physical display).
            DestroyWindow(w);
        }
        return 0;
    }
    case WM_CLOSE:
        if (dialogs.guideBusy) return 0;
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        if (dialogs.guideWindow == w) {
            dialogs.guideWindow = nullptr;
            dialogs.guidePrimaryBtn = nullptr;
            dialogs.guideLaterBtn = nullptr;
            dialogs.guideRecheckBtn = nullptr;
            dialogs.guideDevMgrBtn = nullptr;
            dialogs.guideWinUpdateBtn = nullptr;
            dialogs.guideCloseBtn = nullptr;
            dialogs.guideBusy = false;
            dialogs.guideStatus.clear();
        }
        return 0;
    default:
        if (msg >= WM_APP && mainWindow && IsWindow(mainWindow)) {
            return SendMessageW(mainWindow, msg, a, b);
        }
        break;
    }
    return DefWindowProcW(w, msg, a, b);
}

} // namespace panel_ui
