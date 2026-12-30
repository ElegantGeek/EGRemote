#include "PanelState.h"

namespace panel_ui {

void invalidateControl(int id) {
    if (!window || id < 0 || id >= int(controls.size()))
        return;
    InvalidateRect(window, &controls[id].rect, FALSE);
}

static void showIfChanged(int id, bool show) {
    if (controls[id].visible != show) {
        controls[id].visible = show;
        invalidateControl(id);
    }
}

static void enableIfChanged(int id, bool enable) {
    if (controls[id].enabled != enable) {
        controls[id].enabled = enable;
        invalidateControl(id);
    }
}

RECT controlScreenRect(int id) {
    RECT r = controls[id].rect;
    MapWindowPoints(window, nullptr, reinterpret_cast<POINT *>(&r), 2);
    return r;
}

std::string utf8(const std::wstring &w) { return tv::i18n::toUtf8(w); }
std::wstring T(tv::i18n::Key k) { return tv::i18n::tr(model.language, k); }
void colors() { initThemeColors(); }
void readScale() { readTextScale(); }
RECT box(int x, int y, int w, int h) { return {px(x), px(y), px(x + w), px(y + h)}; }

void put(int id, int x, int y, int w, int h) {
    controls[id].rect = box(x, y, w, h);
}
void putScrollable(int id, int x, int y, int w, int h) {
    put(id, x, y, w, h);
    controls[id].scrollable = true;
    OffsetRect(&controls[id].rect, 0, -scrollY);
}
void set(int id, const std::wstring &s) {
    if (controls[id].text != s) {
        controls[id].text = s;
        invalidateControl(id);
    }
}

std::wstring getText(HWND h) {
    int len = GetWindowTextLengthW(h);
    if (len <= 0)
        return {};
    std::wstring s(len + 1, L'\0');
    GetWindowTextW(h, s.data(), len + 1);
    s.resize(wcslen(s.c_str()));
    return s;
}

static int wrappedTextHeightDip(const std::wstring &text, int widthDip) {
    if (text.empty() || !fmtSmall || widthDip <= 0)
        return 18;
    const float scaleF = float(dpi * textScale) / 9600.0f;
    if (scaleF <= 0.0f)
        return 18;
    const float h = measureWrappedTextHeight(text, fmtSmall.Get(), float(px(widthDip)));
    return std::max(18, int(std::ceil(h / scaleF)));
}

struct PanelMetrics {
    int errShift = 0;
    bool warnVisible = false;
    int warnH = 0;
    int warnY = 0;
    int copyY = 0, qrY = 0, directRowBottom = 0, secY = 0;
    int totpTitleY = 0, totpBoundStatusY = 0;
    int showBtnY = 0;
    int hintY = 0, hintH = 0; // TotpHint in idle/bound/pending-error
    int pendingRowY = 0, pendingQrY = 0, pendingCopyY = 0;
    int inputY = 0, inputW = 170, verifyX = 214, verifyW = 80;
    int verifyHintY = 0, verifyHintH = 0;
    int resetBtnY = 0, resetBtnW = 150;
    int cardBottom = 0;
    bool idle = false, pending = false, bound = false;
};

static PanelMetrics computeMetrics() {
    PanelMetrics m;
    m.errShift = model.directError.empty() ? 0 : 42;
    if (!model.directEnabled) {
        m.cardBottom = 72 + m.errShift;
        return m;
    }
    const int cardTop = 82;
    const int hintW = std::max(120, width - 72);
    m.warnVisible = controls[DirectAddrWarn].visible && !controls[DirectAddrWarn].text.empty();
    m.warnH = m.warnVisible ? wrappedTextHeightDip(controls[DirectAddrWarn].text, hintW) : 0;
    m.warnY = cardTop + 120 + m.errShift;
    const int warnShift = m.warnVisible ? m.warnH + 6 : 0;
    m.copyY = cardTop + 127 + m.errShift + warnShift;
    m.qrY = cardTop + 78 + m.errShift + warnShift;
    if (m.warnVisible)
        m.qrY = std::max(m.qrY, m.warnY + m.warnH + 6);
    m.directRowBottom = std::max(m.copyY + 30, m.qrY + 88);
    m.secY = m.directRowBottom + 10;
    m.totpTitleY = m.secY;
    m.totpBoundStatusY = m.secY;
    m.bound = model.totpBound;
    m.pending = model.totpQrShown && !model.totpBound;
    m.idle = !m.pending && !m.bound;
    if (m.idle) {
        m.showBtnY = m.secY + 28;
        m.hintY = m.secY + 60;
        m.hintH = std::max(18, wrappedTextHeightDip(controls[TotpHint].text, hintW));
        m.cardBottom = m.hintY + m.hintH + 12;
    } else if (m.pending) {
        m.pendingRowY = m.secY + 24;
        m.pendingCopyY = m.pendingRowY;
        m.pendingQrY = m.pendingRowY;
        m.inputY = m.pendingRowY + 38;
        const int leftAvail = std::max(120, width - 36 - 88 - 36 - 12);
        m.verifyW = 80;
        m.inputW = std::clamp(leftAvail - 8 - m.verifyW, 90, 170);
        m.verifyX = 36 + m.inputW + 8;
        const int rowBottom = std::max(m.pendingRowY + 88, m.inputY + 30);
        int y = rowBottom + 8;
        if (!totpHint.empty()) {
            m.hintY = rowBottom + 6;
            m.hintH = std::max(18, wrappedTextHeightDip(controls[TotpHint].text, hintW));
            y = m.hintY + m.hintH + 4;
        }
        m.verifyHintY = y;
        m.verifyHintH = std::max(18, wrappedTextHeightDip(controls[TotpVerifyHint].text, hintW));
        m.resetBtnY = m.verifyHintY + m.verifyHintH + 8;
        m.resetBtnW = 150;
        m.cardBottom = m.resetBtnY + 30 + 12;
    } else {
        m.resetBtnY = m.secY + 28;
        m.resetBtnW = 150;
        int y = m.resetBtnY + 30;
        if (!totpHint.empty()) {
            m.hintY = y + 8;
            m.hintH = std::max(18, wrappedTextHeightDip(controls[TotpHint].text, hintW));
            y = m.hintY + m.hintH;
        }
        m.cardBottom = y + 12;
    }
    return m;
}

float desiredCardHeight() {
    return float(computeMetrics().cardBottom);
}

void fitWindowHeight() {
    if (!window || IsIconic(window))
        return;
    RECT outer{}, client{};
    GetWindowRect(window, &outer);
    GetClientRect(window, &client);
    int curOuterH = outer.bottom - outer.top;
    int curOuterW = outer.right - outer.left;
    int curClientH = client.bottom - client.top;
    int frameY = GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);

    MONITORINFO mi{sizeof mi};
    RECT work{0, 0, 1920, 1080};
    if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi))
        work = mi.rcWork;
    int workH = std::max(1, int(work.bottom - work.top));
    int minClientPx = px(kMinH);
    int maxAutoPx = std::min(px(kMaxAutoH), std::max(minClientPx, workH - frameY - px(48)));

    int desiredClientDip = 82 + int(std::round(desiredCardHeight())) + 18 + kFooterH;
    int targetClientPx = std::clamp(px(desiredClientDip), minClientPx, maxAutoPx);
    if (userResized && targetClientPx < curClientH)
        return;

    int targetOuterPx = targetClientPx + frameY;
    int newTop = outer.top;
    if (newTop + targetOuterPx > work.bottom)
        newTop = std::max<int>(work.top, work.bottom - targetOuterPx);
    if (std::abs(targetOuterPx - curOuterH) < 2 && newTop == outer.top)
        return;
    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | (newTop == outer.top ? SWP_NOMOVE : 0);
    SetWindowPos(window, nullptr, outer.left, newTop, curOuterW, targetOuterPx, flags);
}

void startCardAnimation() {
    if (targetCardH != desiredCardHeight()) {
        targetCardH = desiredCardHeight();
        fitWindowHeight();
        layout();
    }
    float targetT = model.directEnabled ? 1.0f : 0.0f;
    bool needAnim = std::fabs(targetCardH - currentCardH) >= 0.5f || std::fabs(targetT - toggleAnim) >= 0.01f;
    if (window && needAnim) {
        if (animQpcFreq.QuadPart == 0)
            QueryPerformanceFrequency(&animQpcFreq);
        QueryPerformanceCounter(&animLastQpc);
        SetTimer(window, 7, 8, nullptr);
    } else {
        currentCardH = targetCardH;
        toggleAnim = targetT;
        if (window)
            KillTimer(window, 7);
    }
}

bool compact() { return width < 448; }
int totalContentHeight() {
    return (82 + int(std::round(currentCardH)) + 16) - kHeaderH;
}
int maxContentScroll() {
    int viewH = std::max(1, height - kHeaderH - kFooterH);
    return std::max(0, px(totalContentHeight()) - px(viewH));
}

RECT scrollThumbHitRect() {
    const int maxSc = maxContentScroll();
    if (maxSc <= 0)
        return RECT{0, 0, 0, 0};
    const float topY = float(px(kHeaderH));
    const float botY = float(px(height - kFooterH));
    const float viewH = std::max(1.0f, botY - topY);
    const float totalH = std::max(1.0f, pxf(float(totalContentHeight())));
    const float trackPad = pxf(6.0f);
    const float trackH = std::max(pxf(18.0f), viewH - trackPad * 2.0f);
    const float thumbH = std::max(pxf(26.0f), trackH * (viewH / totalH));
    const float thumbTop = topY + trackPad + (float(scrollY) / float(maxSc)) * (trackH - thumbH);
    const float thumbCy = thumbTop + thumbH * 0.5f;
    const int hitH = std::max(int(pxf(16.0f)), int(std::ceil(thumbH)) + int(pxf(8.0f)));
    const int x0 = std::max(0, int(pxf(float(width)) - pxf(22.0f)));
    return RECT{x0, int(thumbCy) - hitH / 2, px(width), int(thumbCy) + hitH / 2};
}

void layout() {
    RECT r{};
    GetClientRect(window, &r);
    width = std::max(360, MulDiv(r.right, 9600, dpi * textScale));
    height = std::max(380, MulDiv(r.bottom, 9600, dpi * textScale));
    scrollY = std::clamp(scrollY, 0, maxContentScroll());

    // Fixed header: Left status pill | Right minimize & close
    constexpr int statusX = 16;
    float stateTw = measureTextWidth(controls[StatusLabel].text, fmtSemiBold.Get()) / (float(dpi * textScale) / 9600.0f);
    int maxStateW = std::max(68, width - statusX - 90);
    int statePillW = std::clamp(int(std::ceil(stateTw)) + 34, 68, std::min(compact() ? 104 : 124, maxStateW));
    put(StatusLabel, statusX, 12, statePillW, 25);
    put(WinMinBtn, width - 82, 8, 36, 32);
    put(WinCloseBtn, width - 44, 8, 36, 32);

    // Scrollable middle content (Direct Network card)
    putScrollable(SectionLabel, 22, 54, width - 44, 20);

    const int cardTop = 82;
    const PanelMetrics m = computeMetrics();
    const int errShift = m.errShift;
    float scaleF = float(dpi * textScale) / 9600.0f;
    const int hintW = std::max(120, width - 72);

    float dirTitleW = std::min(float(width - 190), measureTextWidth(controls[DirectTitle].text, fmtHost.Get()) /
                                                       scaleF + 6.0f);
    int dirTitleDip = std::max(40, int(std::ceil(dirTitleW)));
    putScrollable(DirectTitle, 36, cardTop + 14, dirTitleDip, 21);
    putScrollable(DirPortPill, 36 + dirTitleDip + 6, cardTop + 14, 58, 20);
    putScrollable(DirToggle, width - 36 - 38, cardTop + 22, 38, 22);
    putScrollable(DirectSubtitle, 36, cardTop + 37, width - 122, 18);

    {
        int dirAiW = std::clamp(
            int(std::ceil(measureTextWidth(controls[DirCopyAiBtn].text, fmtSemiBold.Get()) / scaleF)) + 36, 116,
            std::max(116, width - 72));
        putScrollable(DirCopyAiBtn, 36, cardTop + 68, dirAiW, 30);
    }
    putScrollable(DirAddrCombo, 36, cardTop + 88 + errShift, std::min(220, width - 170), 28);
    putScrollable(NoInterface, 36, cardTop + 92 + errShift, std::min(260, width - 160), 20);
    putScrollable(DirectAddrWarn, 36, m.warnY, hintW, m.warnH > 0 ? m.warnH : 18);
    putScrollable(DirCopyBtn, 36, m.copyY, 116, 30);
    putScrollable(DirQrBtn, width - 36 - 88, m.qrY, 88, 88);

    // TOTP section: layout driven by the same metrics as desiredCardHeight()
    putScrollable(TotpTitle, 36, m.totpTitleY, width - 150, 21);
    putScrollable(TotpBoundStatus, width - 150, m.totpBoundStatusY, 114, 21);
    putScrollable(TotpShowBtn, 36, m.showBtnY, 150, 30);
    putScrollable(TotpCopyBtn, 36, m.pendingCopyY, 116, 30);
    putScrollable(TotpQr, width - 36 - 88, m.pendingQrY, 88, 88);
    putScrollable(TotpCodeEdit, 36, m.inputY, m.inputW, 30);
    putScrollable(TotpVerifyBtn, m.verifyX, m.inputY, m.verifyW, 30);
    putScrollable(TotpVerifyHint, 36, m.verifyHintY, hintW, m.verifyHintH);
    putScrollable(TotpResetBtn, 36, m.resetBtnY, m.resetBtnW, 30);
    if (m.hintY > 0)
        putScrollable(TotpHint, 36, m.hintY, hintW, m.hintH);
    else
        putScrollable(TotpHint, 36, m.secY + 60, hintW, 18);

    // Fixed footer: measure checkbox widths dynamically for right alignment.
    int loginW = std::clamp(int(std::ceil(measureTextWidth(controls[Login].text, fmtRegular.Get()) / scaleF)) + 23, 68, 150);
    int unlockW =
        std::clamp(int(std::ceil(measureTextWidth(controls[RemoteUnlock].text, fmtRegular.Get()) / scaleF)) + 23, 68, 150);
    int gap = 16;
    int loginX = width - 20 - loginW;
    int unlockX = loginX - gap - unlockW;
    int verW = std::clamp(
        int(std::ceil(measureTextWidth(controls[FooterVersion].text, fmtMono ? fmtMono.Get() : fmtSmall.Get()) / scaleF)) + 16,
        48, std::max(48, unlockX - 32));
    put(FooterVersion, 20, height - 35, verW, 24);
    put(RemoteUnlock, unlockX, height - 35, unlockW, 24);
    put(Login, loginX, height - 35, loginW, 24);

    for (int id : {RemoteUnlock, DirPortPill, TotpResetBtn, FooterVersion}) {
        TOOLINFOW tool{sizeof tool};
        tool.hwnd = window;
        tool.uId = id;
        if (controls[id].visible) {
            tool.rect = controls[id].rect;
            if (controls[id].scrollable) {
                RECT middle{0, px(kHeaderH), r.right, px(height - kFooterH)};
                IntersectRect(&tool.rect, &controls[id].rect, &middle);
            }
        }
        SendMessageW(tooltipHwnd, TTM_NEWTOOLRECTW, 0, LPARAM(&tool));
    }
    InvalidateRect(window, nullptr, FALSE);
}

void fonts() {
    initThemeFonts();
}

namespace {
struct RenderCache {
    bool initialized = false;
    std::string language;
    bool directError = false;
    bool directEnabled = false;
    bool totpQrShown = false;
    bool totpBound = false;
    bool login = false;
    bool remoteUnlock = false;
    bool fastPoll = false;
    bool dirAiCopied = false;
    bool directAddrWarn = false;
    std::wstring directAddrWarnText;
};
RenderCache renderCache{};
} // namespace

void resetRenderCache() {
    renderCache = {};
}

void updateTooltipText(int target, const std::wstring &tipText) {
    if (!tooltipHwnd || !window || !target)
        return;
    std::wstring copy = tipText;
    TOOLINFOW ti{sizeof ti};
    ti.hwnd = window;
    ti.uId = (UINT_PTR)target;
    ti.lpszText = copy.data();
    SendMessageW(tooltipHwnd, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
}

void render(bool forceLayout) {
    if (!window || !IsWindow(window))
        return;

    auto &c = renderCache;
    bool needLayout = forceLayout || !c.initialized;
    bool needHeaderRedraw = false;

    if (!c.initialized || c.language != model.language) {
        c.language = model.language;
        appliedLanguage = model.language;
        fonts();
        set(SectionLabel, T(tv::i18n::Key::SectionShareThisPc));
        set(RemoteUnlock, T(tv::i18n::Key::RemoteUnlockLabel));
        set(Login, T(tv::i18n::Key::LaunchAtLoginLabel));
        set(NoInterface, T(tv::i18n::Key::DirectStatusNoInterface));
        set(TotpTitle, T(tv::i18n::Key::TotpTitle));
        set(TotpShowBtn, T(tv::i18n::Key::TotpShowButton));
        set(TotpResetBtn, T(tv::i18n::Key::TotpResetButton));
        set(TotpBoundStatus, T(tv::i18n::Key::TotpBoundStatus));
        updateTooltipText(RemoteUnlock, T(tv::i18n::Key::RemoteUnlockTooltip));
        updateTooltipText(DirPortPill, T(tv::i18n::Key::DirectPortTooltip));
        updateTooltipText(TotpResetBtn, T(tv::i18n::Key::TotpResetButton));
        needLayout = true;
    }

    const bool showExpanded = model.directEnabled;
    const bool hasDirectErr = !model.directError.empty();

    // Drop cached pairing state whenever the host says pairing is no longer pending.
    if (model.totpBound || !model.totpQrShown) {
        if (totpQr.has_value() || !totpOtpauth.empty() || !totpCode.empty() || totpCopied) {
            totpQr.reset();
            totpOtpauth.clear();
            totpCode.clear();
            totpHint.clear();
            totpCopied = false;
            needLayout = true;
        }
    }
    set(DirectTitle, T(tv::i18n::Key::DirectCardTitle));
    set(DirPortPill, L":" + std::to_wstring(model.directPort));
    std::wstring sub = hasDirectErr        ? T(tv::i18n::Key::AiDirectFailed)
                     : model.directEnabled ? T(tv::i18n::Key::DirectSubtitleActive)
                                           : T(tv::i18n::Key::DirectSubtitleInactive);
    set(DirectSubtitle, sub);
    set(DirCopyAiBtn, T(dirAiCopied ? tv::i18n::Key::AiCopiedBtn : tv::i18n::Key::AiCopyBtn));
    set(DirCopyBtn, T(directCopied ? tv::i18n::Key::BtnCopied : tv::i18n::Key::BtnCopyLink));
    if (dirAiCopied != c.dirAiCopied) {
        c.dirAiCopied = dirAiCopied;
        needLayout = true;
    }
    if (hasDirectErr != c.directError) {
        c.directError = hasDirectErr;
        invalidateControl(DirectSubtitle);
        needLayout = true;
    }

    bool addrWarnVisible = false;
    std::wstring addrWarnText;
    if (!model.directAddresses.empty()) {
        directAddrIndex = std::clamp(resolveDirectAddrIndex(), 0, int(model.directAddresses.size()) - 1);
        const auto &selAddr = model.directAddresses[directAddrIndex];
        set(DirAddrCombo, selAddr.label);
        addrWarnVisible = showExpanded && !selAddr.label.starts_with(L"LAN");
        if (addrWarnVisible) {
            std::wstring firstLanIp;
            for (const auto &a : model.directAddresses) {
                if (a.label.starts_with(L"LAN")) {
                    firstLanIp = a.address;
                    break;
                }
            }
            addrWarnText = tv::i18n::format(T(tv::i18n::Key::DirectAddrWarnFmt), L"{ip}",
                                            firstLanIp.empty() ? selAddr.address : firstLanIp);
        }
    } else {
        set(DirAddrCombo, L"");
    }
    if (addrWarnVisible != c.directAddrWarn || addrWarnText != c.directAddrWarnText) {
        c.directAddrWarn = addrWarnVisible;
        c.directAddrWarnText = addrWarnText;
        needLayout = true;
    }
    set(DirectAddrWarn, addrWarnText);
    showIfChanged(DirectAddrWarn, addrWarnVisible);

    auto share = showExpanded ? currentDirectUrl() : L"";
    if (directQrText != share) {
        directQrText = share;
        directQr.reset();
        if (!share.empty())
            directQr = QrCode::encodeText(utf8(share).c_str());
        invalidateControl(DirQrBtn);
    }

    showIfChanged(DirectTitle, true);
    showIfChanged(DirectSubtitle, true);
    showIfChanged(DirToggle, true);
    showIfChanged(DirCopyAiBtn, showExpanded && hasDirectErr);
    showIfChanged(DirPortPill, true);
    showIfChanged(DirAddrCombo, showExpanded && !model.directAddresses.empty());
    showIfChanged(NoInterface, showExpanded && model.directAddresses.empty());
    showIfChanged(DirCopyBtn, showExpanded);
    showIfChanged(DirQrBtn, showExpanded && directQr.has_value());

    enableIfChanged(DirToggle, model.reachable);
    enableIfChanged(DirCopyAiBtn, showExpanded && hasDirectErr);
    enableIfChanged(DirPortPill, model.reachable);
    enableIfChanged(DirCopyBtn, showExpanded && !share.empty());
    enableIfChanged(DirQrBtn, showExpanded && directQr.has_value());

    // TOTP section: idle (no QR yet) / pending verification / bound.
    const bool totpBound = showExpanded && model.totpBound;
    const bool totpPending = showExpanded && model.totpQrShown && !model.totpBound;
    const bool totpIdle = showExpanded && !model.totpQrShown && !model.totpBound;
    const bool totpBusy = dialogs.totpBusy;
    set(TotpCopyBtn, T(totpCopied ? tv::i18n::Key::BtnCopied : tv::i18n::Key::BtnCopyLink));
    set(TotpVerifyBtn, T(tv::i18n::Key::TotpVerifyButton));
    set(TotpCodeEdit, totpCode.empty() ? T(tv::i18n::Key::TotpCodePlaceholder) : totpCode);
    set(TotpVerifyHint, T(tv::i18n::Key::TotpVerifyHint));

    showIfChanged(TotpTitle, showExpanded);
    showIfChanged(TotpBoundStatus, totpBound);
    showIfChanged(TotpShowBtn, totpIdle);
    showIfChanged(TotpCopyBtn, totpPending);
    showIfChanged(TotpQr, totpPending && totpQr.has_value());
    showIfChanged(TotpCodeEdit, totpPending);
    showIfChanged(TotpVerifyBtn, totpPending);
    showIfChanged(TotpVerifyHint, totpPending);
    showIfChanged(TotpResetBtn, totpPending || totpBound);

    std::wstring totpHintText;
    bool showTotpHint = false;
    if (totpIdle) {
        totpHintText = totpHint.empty() ? T(tv::i18n::Key::TotpShowButtonHint) : totpHint;
        showTotpHint = true;
    } else if ((totpPending || totpBound) && !totpHint.empty()) {
        totpHintText = totpHint;
        showTotpHint = true;
    }
    if (controls[TotpHint].text != totpHintText || controls[TotpHint].visible != showTotpHint)
        needLayout = true;
    set(TotpHint, totpHintText);
    showIfChanged(TotpHint, showTotpHint);

    enableIfChanged(TotpShowBtn, totpIdle && !totpBusy && model.reachable);
    enableIfChanged(TotpResetBtn, (totpPending || totpBound) && !totpBusy && model.reachable);
    enableIfChanged(TotpCopyBtn, totpPending && !totpBusy && !totpOtpauth.empty());
    enableIfChanged(TotpCodeEdit, totpPending && !totpBusy);
    enableIfChanged(TotpVerifyBtn, totpPending && !totpBusy && model.reachable);

    if (model.totpQrShown != c.totpQrShown) {
        c.totpQrShown = model.totpQrShown;
        needLayout = true;
    }
    if (model.totpBound != c.totpBound) {
        c.totpBound = model.totpBound;
        needLayout = true;
    }
    if (model.directEnabled != c.directEnabled) {
        c.directEnabled = model.directEnabled;
        invalidateControl(DirToggle);
    }

    const bool dirActive = model.directEnabled && model.directError.empty();
    const bool online = dirActive;
    const std::wstring nextState = !hasFetched         ? T(tv::i18n::Key::StatusStarting)
                                   : !online           ? T(tv::i18n::Key::StatusOffline)
                                   : !model.displays   ? T(tv::i18n::Key::StatusNoDisplay)
                                   : model.connections ? tv::i18n::format(T(tv::i18n::Key::StatusConnectedFmt), L"{n}",
                                                                          std::to_wstring(model.connections))
                                                       : T(tv::i18n::Key::StatusReady);
    if (controls[StatusLabel].text != nextState) {
        set(StatusLabel, nextState);
        needLayout = true;
        needHeaderRedraw = true;
    }

    set(FooterVersion, L"v" + tv::i18n::toWide(tv::updater::currentVersion()));
    updateTooltipText(FooterVersion, L"");

    enableIfChanged(Login, model.reachable && !settingsBusy);
    enableIfChanged(RemoteUnlock, !serviceBusy);
    if (!c.initialized || model.login != c.login) {
        c.login = model.login;
        invalidateControl(Login);
    }
    if (!c.initialized || model.remoteUnlock != c.remoteUnlock) {
        c.remoteUnlock = model.remoteUnlock;
        invalidateControl(RemoteUnlock);
    }

    const bool wantFastPoll = model.reachable;
    if (wantFastPoll != c.fastPoll) {
        c.fastPoll = wantFastPoll;
        SetTimer(window, 1, c.fastPoll ? 300 : 2000, nullptr);
    }

    c.initialized = true;
    startCardAnimation();
    if (needLayout)
        layout();
    if (needHeaderRedraw) {
        RECT hdr{0, 0, px(width), px(kHeaderH)};
        RedrawWindow(window, &hdr, nullptr, RDW_INVALIDATE);
    }
    // Restore the pending pairing UI automatically after a panel restart or crash. If the previous
    // show only failed because its response was lost (host already persisted pending), the hint is
    // TotpShowFailed and the next /api/status refresh reports totpQrShown=true again: allow exactly that
    // case to auto-recover so the user is not stuck in pending without a QR code or retry button. Any
    // other hint (invalid code, server), or a failed show that rolled back on the host (status refresh
    // reports qrShown=false -> idle with the Show button), suppresses auto-retry.
    if (showExpanded && model.totpQrShown && !model.totpBound && !totpQr.has_value() && !dialogs.totpBusy &&
        model.reachable && (totpHint.empty() || totpHint == T(tv::i18n::Key::TotpShowFailed))) {
        requestTotpShow();
    }
}

void apply(Snapshot next) {
    if (directToggleInFlight || desiredDirectEnabled.has_value()) {
        next.directEnabled = desiredDirectEnabled.value_or(model.directEnabled);
    }
    hasFetched = true;
    model = std::move(next);
    render();
    if (model.writeFailed)
        MessageBoxW(window, T(tv::i18n::Key::ErrUpdateLogin).c_str(), T(tv::i18n::Key::AppTitle).c_str(),
                    MB_ICONWARNING);
}

} // namespace panel_ui
