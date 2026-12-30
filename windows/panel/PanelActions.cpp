#include "PanelState.h"
#include "WinFs.h"

namespace panel_ui {

namespace {
// Posts a heap object to the panel window. On success ownership transfers to
// the UI thread (which deletes it in the message handler); on failure the
// object is deleted here so no caller can get the ownership backwards.
template <typename T>
bool postHeap(HWND owner, UINT msg, WPARAM wp, std::unique_ptr<T> payload) {
    if (PostMessageW(owner, msg, wp, reinterpret_cast<LPARAM>(payload.get()))) {
        payload.release();
        return true;
    }
    return false;
}
} // namespace

LRESULT CALLBACK hoverProc(HWND w, UINT msg, WPARAM a, LPARAM b, UINT_PTR subclassId, DWORD_PTR) {
    if (msg == WM_ERASEBKGND)
        return 1;
    if (msg == WM_MOUSEMOVE && hotButton != w) {
        auto old = hotButton;
        hotButton = w;
        if (old)
            InvalidateRect(old, nullptr, FALSE);
        TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, w, 0};
        TrackMouseEvent(&track);
        InvalidateRect(w, nullptr, FALSE);
    }
    if ((msg == WM_MOUSELEAVE || msg == WM_NCDESTROY) && hotButton == w) {
        hotButton = nullptr;
        if (msg == WM_MOUSELEAVE)
            InvalidateRect(w, nullptr, FALSE);
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(w, hoverProc, subclassId);
    }
    return DefSubclassProc(w, msg, a, b);
}

void refresh() {
    if (busy || IsIconic(window))
        return;
    busy = true;
    auto change = pending;
    pending.reset();
    HWND owner = window;
    std::thread([owner, change] {
        auto result = std::make_unique<Snapshot>(fetch(change));
        postHeap(owner, fetched, change.has_value(), std::move(result));
    }).detach();
}

int resolveDirectAddrIndex() {
    if (model.directAddresses.empty())
        return 0;
    if (!selectedAddr.empty()) {
        for (size_t i = 0; i < model.directAddresses.size(); ++i) {
            if (model.directAddresses[i].address == selectedAddr)
                return int(i);
        }
    }
    return 0;
}

std::wstring currentDirectUrl() {
    if (model.directAddresses.empty())
        return {};
    int idx = std::clamp(resolveDirectAddrIndex(), 0, int(model.directAddresses.size()) - 1);
    return model.directAddresses[idx].url;
}

void copyTextToClipboard(const std::wstring &text, UINT timerId, UINT durationMs) {
    if (text.empty())
        return;
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    auto mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem) {
        if (auto p = GlobalLock(mem)) {
            memcpy(p, text.c_str(), bytes);
            GlobalUnlock(mem);
            if (OpenClipboard(window)) {
                bool ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, mem);
                CloseClipboard();
                if (ok) {
                    if (timerId == 4)
                        directCopied = true;
                    if (timerId == 13)
                        dirAiCopied = true;
                    if (timerId == 14)
                        totpCopied = true;
                    if (timerId) {
                        SetTimer(window, timerId, durationMs, nullptr);
                        render();
                    }
                    return;
                }
            }
        }
        GlobalFree(mem);
    }
    MessageBoxW(window, T(tv::i18n::Key::ErrClipboardBusy).c_str(), T(tv::i18n::Key::AppTitle).c_str(),
                MB_ICONINFORMATION);
}

static std::wstring redactTokens(const std::wstring &input) {
    std::wstring out;
    out.reserve(input.size());
    auto isWord = [](wchar_t c) {
        return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'_';
    };
    auto isDelim = [](wchar_t c) {
        return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == L'&' || c == L'\'' || c == L'"' ||
               c == L'`' || c == L',' || c == L';' || c == L')' || c == L']';
    };
    const size_t n = input.size();
    for (size_t i = 0; i < n;) {
        bool boundary = (i == 0) || !isWord(input[i - 1]);
        if (boundary && i + 6 <= n &&
            (input[i] == L't' || input[i] == L'T') &&
            (input[i + 1] == L'o' || input[i + 1] == L'O') &&
            (input[i + 2] == L'k' || input[i + 2] == L'K') &&
            (input[i + 3] == L'e' || input[i + 3] == L'E') &&
            (input[i + 4] == L'n' || input[i + 4] == L'N') &&
            input[i + 5] == L'=') {
            out += L"token=<redacted>";
            i += 6;
            while (i < n && !isDelim(input[i])) ++i;
            continue;
        }
        out.push_back(input[i++]);
    }
    return out;
}

void copyAiPrompt(const std::wstring &context, const std::wstring &rawError, const std::wstring &status,
                  UINT timerId) {
    const bool isZh = (appliedLanguage == "zh-Hans" || appliedLanguage == "zh-Hant");
    const std::wstring ver = tv::i18n::toWide(tv::updater::currentVersion());
    const std::wstring cleanCtx = redactTokens(context);
    const std::wstring cleanErr = redactTokens(rawError);
    const std::wstring cleanStatus = redactTokens(status);
    std::wstring prompt;
    if (isZh) {
        prompt = L"参考 https://github.com/ElegantGeek/EGRemote/blob/egremote-v1/SKILL.md 排查以下问题：\r\n"
                 L"平台: Windows\r\n"
                 L"版本: " + ver + L"\r\n"
                 L"场景: " + cleanCtx + L"\r\n"
                 L"错误: " + cleanErr + L"\r\n"
                 L"状态: " + cleanStatus;
    } else {
        prompt = L"Troubleshoot this issue using https://github.com/ElegantGeek/EGRemote/blob/egremote-v1/SKILL.md:\r\n"
                 L"Platform: Windows\r\n"
                 L"Version: " + ver + L"\r\n"
                 L"Context: " + cleanCtx + L"\r\n"
                 L"Error: " + cleanErr + L"\r\n"
                 L"Status: " + cleanStatus;
    }
    copyTextToClipboard(prompt, timerId, 2000);
}

void pumpDirectToggleQueue() {
    if (directToggleInFlight || !desiredDirectEnabled.has_value())
        return;
    bool target = *desiredDirectEnabled;
    desiredDirectEnabled.reset();
    directToggleInFlight = true;
    HWND owner = window;
    std::thread([owner, target] {
        auto doc = tv::MutJsonDoc::object();
        doc.root().set("enabled", target);
        auto err = updateDirect(doc.dump());
        std::unique_ptr<std::wstring> ptr(err ? new std::wstring(*err) : nullptr);
        postHeap(owner, directToggleStepDone, target ? 1 : 0, std::move(ptr));
    }).detach();
}

void toggleDirectOptimistic(bool next) {
    model.directEnabled = next;
    model.directError.clear();
    desiredDirectEnabled = next;
    if (!next && portWindow)
        DestroyWindow(portWindow);
    render();
    pumpDirectToggleQueue();
}

void sendDirectAction(std::string payload) {
    HWND owner = window;
    std::thread([owner, payload = std::move(payload)] {
        auto err = updateDirect(payload);
        std::unique_ptr<std::wstring> ptr(err ? new std::wstring(*err) : nullptr);
        postHeap(owner, directDone, 0, std::move(ptr));
    }).detach();
}

void requestTotpShow() {
    if (dialogs.totpBusy || !model.reachable)
        return;
    dialogs.totpBusy = true;
    render();
    HWND owner = window;
    std::thread([owner] {
        auto res = std::make_unique<TotpShowResult>(panel::postTotpShow());
        postHeap(owner, totpShowDone, 0, std::move(res));
    }).detach();
}

void requestTotpVerify() {
    if (dialogs.totpBusy || !model.reachable || !model.totpQrShown || model.totpBound)
        return;
    if (totpCode.size() != 6) {
        totpHint = T(tv::i18n::Key::TotpCodeIncomplete);
        render();
        return;
    }
    const std::string codeUtf8 = tv::i18n::toUtf8(totpCode);
    dialogs.totpBusy = true;
    render();
    HWND owner = window;
    std::thread([owner, codeUtf8] {
        std::string err;
        bool ok = panel::postTotpVerify(codeUtf8, &err);
        std::unique_ptr<std::pair<bool, std::wstring>> payload(
            new std::pair<bool, std::wstring>{ok, tv::i18n::toWide(err)});
        postHeap(owner, totpVerifyDone, ok ? 1 : 0, std::move(payload));
    }).detach();
}

void requestTotpReset() {
    if (dialogs.totpBusy || !model.reachable)
        return;
    dialogs.totpBusy = true;
    render();
    HWND owner = window;
    std::thread([owner] {
        std::string err;
        bool ok = panel::postTotpReset(&err);
        std::unique_ptr<std::pair<bool, std::wstring>> payload(
            new std::pair<bool, std::wstring>{ok, tv::i18n::toWide(err)});
        postHeap(owner, totpResetDone, ok ? 1 : 0, std::move(payload));
    }).detach();
}

static void confirmAndResetTotp() {
    // Keep every localized string alive for the whole TaskDialog call; passing
    // T(...).c_str() directly here leaves dangling pointers after the full
    // expression completes and TaskDialogIndirect silently fails.
    const std::wstring appTitle = T(tv::i18n::Key::AppTitle);
    const std::wstring yesText = T(tv::i18n::Key::TotpResetButton);
    const std::wstring noText = T(tv::i18n::Key::VddCancelBtn);
    const std::wstring instruction = T(tv::i18n::Key::TotpResetConfirmTitle);
    const std::wstring content = T(tv::i18n::Key::TotpResetConfirmBody);
    constexpr int kBtnYes = 1001, kBtnNo = 1002;
    TASKDIALOG_BUTTON buttons[2] = {
        {kBtnYes, yesText.c_str()},
        {kBtnNo, noText.c_str()},
    };
    TASKDIALOGCONFIG cfg{};
    cfg.cbSize = sizeof(cfg);
    cfg.hwndParent = mainWindow;
    cfg.hInstance = GetModuleHandleW(nullptr);
    cfg.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
    cfg.pszWindowTitle = appTitle.c_str();
    cfg.pszMainIcon = MAKEINTRESOURCEW(101);
    cfg.pszMainInstruction = instruction.c_str();
    cfg.pszContent = content.c_str();
    cfg.cButtons = 2;
    cfg.pButtons = buttons;
    cfg.nDefaultButton = kBtnNo;
    int pressed = 0;
    const HRESULT hr = TaskDialogIndirect(&cfg, &pressed, nullptr, nullptr);
    if (FAILED(hr)) {
        const int fallback = MessageBoxW(mainWindow, content.c_str(), instruction.c_str(),
                                         MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
        if (fallback == IDYES)
            requestTotpReset();
        return;
    }
    if (pressed == kBtnYes)
        requestTotpReset();
}

void activate(int id) {
    if (!id || !controls[id].visible || !controls[id].enabled)
        return;
    switch (id) {
    case RemoteUnlock: {
        bool enable = !model.remoteUnlock;
        serviceBusy = true;
        render();
        HWND owner = window;
        std::thread([owner, enable] {
            wchar_t selfPath[MAX_PATH]{};
            GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
            auto hostExe = tv::fs::join(tv::fs::parentPath(selfPath), L"EGRemote.exe");
            SHELLEXECUTEINFOW sei{sizeof sei};
            sei.fMask = SEE_MASK_NOCLOSEPROCESS;
            sei.hwnd = owner;
            sei.lpVerb = L"runas";
            sei.lpFile = hostExe.c_str();
            sei.lpParameters = enable ? L"--install-service" : L"--uninstall-service";
            sei.nShow = SW_HIDE;
            DWORD err = 0;
            if (!ShellExecuteExW(&sei)) {
                err = GetLastError();
            } else if (sei.hProcess) {
                WaitForSingleObject(sei.hProcess, 15000);
                DWORD code = 1;
                if (GetExitCodeProcess(sei.hProcess, &code) && code != 0)
                    err = code;
                CloseHandle(sei.hProcess);
            }
            PostMessageW(owner, serviceDone, enable ? 1 : 0, LPARAM(err));
        }).detach();
        return;
    }
    case WinMinBtn: {
        ShowWindow(window, SW_MINIMIZE);
        return;
    }
    case WinCloseBtn: {
        PostMessageW(window, WM_CLOSE, 0, 0);
        return;
    }
    case DirCopyAiBtn: {
        if (!model.directError.empty()) {
            std::wstring st = L"enabled=" + std::wstring(model.directEnabled ? L"true" : L"false") +
                              L", port=" + std::to_wstring(model.directPort) +
                              L", interfaces=" + std::to_wstring(model.directAddresses.size());
            copyAiPrompt(L"Direct Network (port " + std::to_wstring(model.directPort) + L")",
                         model.directError, st, 13);
        }
        return;
    }
    case DirToggle: {
        toggleDirectOptimistic(!model.directEnabled);
        return;
    }
    case DirPortPill: {
        openPortPopover();
        return;
    }
    case DirAddrCombo: {
        const int cur = resolveDirectAddrIndex();
        std::vector<PopupMenuItem> items;
        for (size_t i = 0; i < model.directAddresses.size(); ++i) {
            items.push_back({UINT(3000 + i), model.directAddresses[i].label, int(i) == cur, false});
        }
        RECT r = controlScreenRect(DirAddrCombo);
        UINT choice = showPopupMenu(window, r.left, r.bottom + px(4), items);
        if (!window || !IsWindow(window))
            return;
        if (choice >= 3000 && choice < 3000 + model.directAddresses.size()) {
            const int idx = int(choice - 3000);
            selectedAddr = model.directAddresses[idx].address;
            directAddrIndex = idx;
            render();
        }
        return;
    }
    case DirCopyBtn: {
        copyTextToClipboard(currentDirectUrl(), 4);
        return;
    }
    case TotpShowBtn: {
        requestTotpShow();
        return;
    }
    case TotpResetBtn: {
        confirmAndResetTotp();
        return;
    }
    case TotpCopyBtn: {
        if (!totpOtpauth.empty())
            copyTextToClipboard(tv::i18n::toWide(totpOtpauth), 14);
        return;
    }
    case TotpCodeEdit: {
        focused = TotpCodeEdit;
        keyboardFocus = true;
        SetFocus(window);
        InvalidateRect(window, &controls[TotpCodeEdit].rect, FALSE);
        return;
    }
    case TotpVerifyBtn: {
        requestTotpVerify();
        return;
    }
    case Login: {
        pending = !model.login;
        settingsBusy = true;
        render();
        refresh();
        return;
    }
    }
}

} // namespace panel_ui
