#pragma once
#include "Model.h"
#include "I18n.h"
#include "updater/Updater.h"
#include "VirtualDisplay.h"
#include "SystemCheck.h"
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include "MiniQr.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace panel_ui {

struct QrCode {
    uint8_t modules[MINIQR_BUF_LEN]{};
    int getSize() const { return miniqr_getSize(modules); }
    bool getModule(int x, int y) const { return miniqr_getModule(modules, x, y); }
    static QrCode encodeText(const char *text) {
        QrCode qr;
        if (text && !miniqr_encode(reinterpret_cast<const uint8_t *>(text),
                                   std::strlen(text), qr.modules)) {
            qr.modules[0] = 0;
        }
        return qr;
    }
};

using namespace panel;
using Microsoft::WRL::ComPtr;

constexpr wchar_t mainClass[] = L"EGRemote.NativePanel";
constexpr wchar_t portClass[] = L"EGRemote.PortPopover";
constexpr wchar_t guideClass[] = L"EGRemote.SetupGuide";


constexpr UINT fetched = WM_APP + 1, serviceDone = WM_APP + 3, directDone = WM_APP + 4,
               directToggleStepDone = WM_APP + 8, vddStageMsg = WM_APP + 9, vddInstallDone = WM_APP + 10,
               uiaActivateMsg = WM_APP + 22,
               totpShowDone = WM_APP + 24, totpResetDone = WM_APP + 25, totpVerifyDone = WM_APP + 26,
               showGuideMsg = WM_APP + 27;

enum ID {
    Login = 13,
    RemoteUnlock = 15,
    DirToggle = 22,
    DirPortPill = 23,
    DirAddrCombo = 24,
    DirCopyBtn = 25,
    TotpResetBtn = 26,
    DirQrBtn = 27,
    WinMinBtn = 28,
    WinCloseBtn = 29,
    FooterVersion = 30,
    DirCopyAiBtn = 33,
    TotpShowBtn = 35,
    TotpBoundStatus = 36,
    TotpQr = 39,
    TotpHint = 40,
    TotpCopyBtn = 42,
    TotpCodeEdit = 43,
    TotpVerifyBtn = 44,
    TotpVerifyHint = 45,
    StatusLabel, SectionLabel, DirectTitle, DirectSubtitle, NoInterface, TotpTitle,
    LastControl
};
enum PortPopID { PortEdit = 151, PortApply = 152 };
enum GuideID {
    GuidePrimary = 301, GuideLater = 302, GuideRecheck = 303, GuideDeviceManager = 304, GuideWindowsUpdate = 305,
    GuideClose = 306
};

constexpr int kRowH = 56;
constexpr int kHeaderH = 48;
constexpr int kFooterH = 46;
constexpr int kDefaultW = 520;
constexpr int kMinH = 400;
constexpr int kMaxAutoH = 620;
constexpr int kMaxH = 680;

struct ThemeState {
    ComPtr<ID2D1Factory> d2dFactory;
    ComPtr<ID2D1DCRenderTarget> d2dRT;
    ComPtr<ID2D1DCRenderTarget> panelRT;
    HDC panelDC = nullptr;
    HBITMAP panelBitmap = nullptr;
    HGDIOBJ panelOldBitmap = nullptr;
    SIZE panelSize{};
    ID2D1RenderTarget *drawingTarget() const {
        return drawingPanel ? static_cast<ID2D1RenderTarget *>(panelRT.Get()) : d2dRT.Get();
    }
    bool drawingPanel = false;
    ComPtr<IDWriteFactory> dwFactory;
    ComPtr<IDWriteTextFormat> fmtRegular, fmtMedium, fmtSemiBold, fmtSmall, fmtHost, fmtMono;
    ComPtr<ID2D1Bitmap> cardShadowBmp, btnGlowBmp, greenGlowBmp, compactGlowBmp;
    int shadowDpi = 0;
    bool shadowDark = false;
    HBRUSH surfaceBrush = nullptr;
    bool highContrast = false;
    bool darkMode = false;
    int textScale = 100;
    int dpi = 96;
    COLORREF bg = 0, card = 0, line = 0, dividerLine = 0, ink = 0, muted = 0, accent = 0, accentHover = 0,
             accentText = 0, tint = 0, good = 0, goodPill = 0, goodText = 0, rowHover = 0,
             btnHover = 0, segTrack = 0, segSelected = 0, warnOrange = 0;
};

struct DialogState {
    HWND portWindow = nullptr, portEdit = nullptr, portApplyBtn = nullptr;
    HFONT portMonoFont = nullptr;
    std::wstring portHintText;
    bool portHintError = false;
    bool portApplying = false;

    HWND guideWindow = nullptr, guidePrimaryBtn = nullptr, guideLaterBtn = nullptr, guideRecheckBtn = nullptr,
         guideDevMgrBtn = nullptr, guideWinUpdateBtn = nullptr, guideCloseBtn = nullptr;
    bool guideBusy = false;
    tv::syscheck::Environment guideEnv{};
    std::wstring guideStatus;

    bool totpBusy = false;
};

extern ThemeState theme;
extern DialogState dialogs;
extern Snapshot model;
extern HWND mainWindow;
extern HWND hotButton;
RECT controlScreenRect(int id);

// Posts a heap object to the panel window. On success ownership transfers to
// the UI thread (the message handler wraps it in unique_ptr); on failure the
// payload is destroyed here so no worker can get the ownership backwards.
template <typename T>
bool postHeap(HWND owner, UINT msg, WPARAM wp, std::unique_ptr<T> payload) {
    if (!owner || !PostMessageW(owner, msg, wp, reinterpret_cast<LPARAM>(payload.get()))) return false;
    payload.release();
    return true;
}

// Shared helpers implemented in Panel.cpp
std::wstring T(tv::i18n::Key k);
std::wstring getText(HWND h);
void refresh();
void render(bool forceLayout = false);
void resetRenderCache();
void sendDirectAction(std::string payload);
LRESULT CALLBACK hoverProc(HWND w, UINT msg, WPARAM a, LPARAM b, UINT_PTR, DWORD_PTR);

// Theme & Direct2D rendering implemented in PanelRender.cpp
int px(int n);
float pxf(float n);
D2D1_COLOR_F d2dColor(COLORREF c, float a = 1.0f);
ComPtr<ID2D1SolidColorBrush> makeBrush(COLORREF c, float a = 1.0f);
void ensureD2D();
void discardPanelTarget();
void fillRoundRect(float x, float y, float w, float h, float r, COLORREF fill, COLORREF edge,
                   float edgeAlpha = 1.0f, float stroke = 1.0f);
void fillGradientButton(float x, float y, float w, float h, float r, COLORREF topCol, COLORREF botCol,
                        float highlightAlpha = 0.14f);
void ensureShadows();
void drawNineSliceShadow(ID2D1Bitmap *bmp, float x, float y, float w, float h, int cornerPx, int blurPx, float yOff);
void drawText(const std::wstring &text, IDWriteTextFormat *fmt, float x, float y, float w, float h, COLORREF color,
              DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING, bool underline = false, bool wrap = false);
float measureTextWidth(const std::wstring &text, IDWriteTextFormat *fmt);
float measureWrappedTextHeight(const std::wstring &text, IDWriteTextFormat *fmt, float maxWidth);
ComPtr<ID2D1StrokeStyle> roundStroke();
void drawBrandIcon(float x, float y, float w, float h);
void drawLaptopTile(float x, float y, float w, float h, float radius, bool connectedTint = false, bool isDesktop = false);
void drawLinkIcon(float cx, float cy, COLORREF color);
void drawCheckIcon(float cx, float cy, COLORREF color);
void drawArrowUpRight(float cx, float cy, COLORREF color);
void drawCheckbox(float x, float y, float size, bool checked, bool hot, bool enabled);
void drawToggleSwitch(float x, float y, float w, float h, float t, bool hot, bool enabled);
void initThemeColors();
void initThemeFonts();
void readTextScale();
void applyTextRenderingParams();
void releaseRenderResources();

struct PopupMenuItem {
    UINT id = 0; // 0 = separator
    std::wstring label;
    bool checked = false;
    bool disabled = false;
};

// Dialog window procs & launchers implemented in PanelDialogs.cpp
UINT showPopupMenu(HWND owner, int screenX, int screenY, const std::vector<PopupMenuItem> &items);
LRESULT CALLBACK portProc(HWND w, UINT msg, WPARAM a, LPARAM b);
void openPortPopover();
void applyPortFromPopover();
LRESULT CALLBACK guideProc(HWND w, UINT msg, WPARAM a, LPARAM b);
void openSetupGuide();
void layoutSetupGuide(HWND w);
bool setupGuideCompleted();
void markSetupGuideCompleted();

} // namespace panel_ui
