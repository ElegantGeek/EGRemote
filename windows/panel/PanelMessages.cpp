#include "PanelState.h"
#include "WinFs.h"

namespace panel_ui {

namespace {
void collapseTotpToBound() {
    model.totpBound = true;
    model.totpQrShown = false;
    totpQr.reset();
    totpOtpauth.clear();
    totpCode.clear();
    totpHint.clear();
    totpCopied = false;
    render();
    refresh();
}
} // namespace

LRESULT handlePanelTimer(HWND w, UINT_PTR timer) {
    if (timer == 1)
        refresh();
    if (timer == 4) {
        directCopied = false;
        KillTimer(w, 4);
        render();
    }
    if (timer == 13) {
        dirAiCopied = false;
        KillTimer(w, 13);
        render();
    }
    if (timer == 14) {
        totpCopied = false;
        KillTimer(w, 14);
        render();
    }
    if (timer == 7) {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        double dtSec = (animQpcFreq.QuadPart > 0 && animLastQpc.QuadPart > 0)
                           ? double(now.QuadPart - animLastQpc.QuadPart) / double(animQpcFreq.QuadPart)
                           : (1.0 / 60.0);
        animLastQpc = now;
        dtSec = std::clamp(dtSec, 0.001, 0.05);

        const float alphaH = 1.0f - std::exp(float(-dtSec * 22.0));
        const float alphaT = 1.0f - std::exp(float(-dtSec * 26.0));
        float targetT = model.directEnabled ? 1.0f : 0.0f;
        float dh = targetCardH - currentCardH;
        float dt = targetT - toggleAnim;
        bool doneH = std::fabs(dh) < 0.5f;
        bool doneT = std::fabs(dt) < 0.01f;
        currentCardH = doneH ? targetCardH : (currentCardH + dh * alphaH);
        toggleAnim = doneT ? targetT : (toggleAnim + dt * alphaT);
        if (scrollY > maxContentScroll())
            layout();
        else
            InvalidateRect(w, nullptr, FALSE);
        if (doneH && doneT)
            KillTimer(w, 7);
    }
    if (timer == 5) {
        KillTimer(w, 5);
        if (startupShowGuide) {
            startupShowGuide = false;
            openSetupGuide();
        }
    }
    return 0;
}

LRESULT handlePanelAppMessage(HWND w, UINT msg, WPARAM a, LPARAM b) {
    switch (msg) {
    case showGuideMsg: {
        openSetupGuide();
        return 0;
    }
    case vddStageMsg: {
        if (dialogs.guideWindow) {
            auto key = (a == 0) ? tv::i18n::Key::VddDownloading
                     : (a == 1) ? tv::i18n::Key::VddVerifying
                                : tv::i18n::Key::VddInstalling;
            dialogs.guideStatus = T(key);
            InvalidateRect(dialogs.guideWindow, nullptr, FALSE);
        }
        return 0;
    }
    case vddInstallDone: {
        std::unique_ptr<tv::vdd::InstallResult> res((tv::vdd::InstallResult *)b);
        dialogs.guideBusy = false;
        dialogs.guideStatus.clear();
        if (!window || !IsWindow(w))
            return 0;
        bool installSucceeded = false;
        if (res && res->ok) {
            refresh();
            dialogs.guideEnv = tv::syscheck::check();
            const bool envReady = dialogs.guideEnv.gpu == tv::syscheck::GpuState::Ok &&
                                  dialogs.guideEnv.vddInstalled && !dialogs.guideEnv.vddDisabled;
            if (envReady) {
                // Everything the guide checks is ready after a successful install: record completion
                // now so closing the guide later cannot make it reappear on the next launch.
                markSetupGuideCompleted();
                installSucceeded = true;
            }
        }
        if (dialogs.guideWindow && IsWindow(dialogs.guideWindow)) {
            if (!installSucceeded) dialogs.guideEnv = tv::syscheck::check();
            layoutSetupGuide(dialogs.guideWindow);
        }
        if (res && !res->ok && !res->cancelled) {
            auto body = tv::i18n::format(T(tv::i18n::Key::VddFailedBodyFmt), L"{error}",
                                         tv::i18n::toWide(res->error));
            MessageBoxW(dialogs.guideWindow ? dialogs.guideWindow : window, body.c_str(),
                        T(tv::i18n::Key::VddFailedTitle).c_str(), MB_ICONWARNING);
        }
        return 0;
    }
    case totpShowDone: {
        std::unique_ptr<TotpShowResult> res((TotpShowResult *)b);
        dialogs.totpBusy = false;
        if (!window || !IsWindow(w) || !res)
            return 0;
        if (!res->ok) {
            // Fall back to the idle state instead of leaving qrShown=true: render() auto-restores a
            // pending panel, so keeping qrShown=true here would retry requestTotpShow() forever when
            // the host keeps failing (e.g. settings save error). The user can retry with the button.
            model.totpQrShown = false;
            totpHint = T(tv::i18n::Key::TotpShowFailed);
            render();
            return 0;
        }
        if (res->alreadyShown) {
            // Host reports TOTP is already bound (409): collapse to bound state.
            collapseTotpToBound();
            return 0;
        }
        model.totpQrShown = true;
        model.totpBound = false;
        totpOtpauth = res->otpauth;
        totpQr = QrCode::encodeText(totpOtpauth.c_str());
        totpHint.clear();
        totpCopied = false;
        render();
        return 0;
    }
    case totpResetDone: {
        std::unique_ptr<std::pair<bool, std::wstring>> payload(
            reinterpret_cast<std::pair<bool, std::wstring> *>(b));
        dialogs.totpBusy = false;
        if (!window || !IsWindow(w) || !payload)
            return 0;
        if (payload->first) {
            model.totpQrShown = false;
            model.totpBound = false;
            totpQr.reset();
            totpOtpauth.clear();
            totpCode.clear();
            totpHint.clear();
            totpCopied = false;
            render();
            refresh();
        } else {
            totpHint = T(tv::i18n::Key::TotpResetFailed);
            render();
        }
        return 0;
    }
    case totpVerifyDone: {
        std::unique_ptr<panel::TotpVerifyResult> res(
            reinterpret_cast<panel::TotpVerifyResult *>(b));
        dialogs.totpBusy = false;
        if (!window || !IsWindow(w) || !res)
            return 0;
        if (res->ok) {
            collapseTotpToBound();
        } else if (res->status == 409) {
            // Pairing was completed elsewhere (e.g. browser /api/auth login) while this panel was pending.
            collapseTotpToBound();
        } else if (res->status == 401) {
            totpHint = T(tv::i18n::Key::TotpVerifyFailed);
            render();
        } else {
            // 500/403/transport failures are not a wrong code; keep the input and show a generic failure.
            totpHint = T(tv::i18n::Key::TotpVerifyServerFailed);
            render();
        }
        return 0;
    }
    case uiaActivateMsg: {
        activate(int(a));
        return 0;
    }
    case fetched: {
        std::unique_ptr<Snapshot> result((Snapshot *)b);
        busy = false;
        if (a)
            settingsBusy = false;
        if (!window || !IsWindow(w) || !result)
            return 0;
        apply(std::move(*result));
        if (pending)
            refresh();
        return 0;
    }
    case directToggleStepDone: {
        std::unique_ptr<std::wstring> err((std::wstring *)b);
        directToggleInFlight = false;
        if (!window || !IsWindow(w))
            return 0;
        if (desiredDirectEnabled.has_value()) {
            pumpDirectToggleQueue();
        } else {
            if (err && !err->empty()) {
                model.directError = *err;
                render();
            }
            refresh();
        }
        return 0;
    }
    case directDone: {
        std::unique_ptr<std::wstring> err((std::wstring *)b);
        portApplying = false;
        if (!window || !IsWindow(w))
            return 0;
        if (err && !err->empty()) {
            MessageBoxW(window, err->c_str(), T(tv::i18n::Key::AppTitle).c_str(), MB_ICONWARNING);
        }
        refresh();
        return 0;
    }
    case serviceDone: {
        serviceBusy = false;
        if (!window || !IsWindow(w))
            return 0;
        bool enabling = a != 0;
        DWORD err = DWORD(b);
        if (err == 0) {
            wchar_t selfPath[MAX_PATH]{};
            GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
            auto hostExe = tv::fs::join(tv::fs::parentPath(selfPath), L"EGRemote.exe");
            if (tv::fs::exists(hostExe))
                ShellExecuteW(nullptr, L"open", hostExe.c_str(), L"--tray", nullptr, SW_SHOWNORMAL);
        }
        model.remoteUnlock = serviceInstalled();
        render();
        if (err != 0 && err != ERROR_CANCELLED) {
            MessageBoxW(window,
                        T(enabling ? tv::i18n::Key::ErrEnableRemoteUnlock : tv::i18n::Key::ErrDisableRemoteUnlock)
                            .c_str(),
                        T(tv::i18n::Key::AppTitle).c_str(), MB_ICONWARNING);
        }
        refresh();
        return 0;
    }
    }
    return DefWindowProcW(w, msg, a, b);
}

} // namespace panel_ui
