#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cwchar>
#include <memory>
#include <string>
#include <thread>

#include "src/Overlay.h"
#include "src/PanelCompositor.h"
#include "src/Settings.h"
#include "src/SettingsMenu.h"
#include "src/Telemetry.h"

#pragma comment(lib, "dwmapi.lib")

namespace {

constexpr UINT_PTR kGMeterTimerId = 3;
constexpr UINT kGMeterIntervalMs = 50;

constexpr UINT kGlowMessage = WM_APP + 1;
constexpr UINT_PTR kGlowTimerId = 2;

constexpr UINT_PTR kTimerId = 1;
constexpr UINT kMoveHotkeyId = 1;
constexpr UINT kOpacityHotkeyId = 2;

OverlayController g_overlay;

std::atomic<bool> g_running{false};

scs_log_t g_log = nullptr;

void LogWarning(const char* message) {
    if (g_log) g_log(SCS_LOG_TYPE_warning, message);
}

std::thread g_windowThread;
std::atomic<HWND> g_window{nullptr};
HWND g_opacityMenu = nullptr;
HINSTANCE g_module = nullptr;
HWND g_gameWindow = nullptr;

SettingsState g_settings;

HWND g_gWindow = nullptr;

long long SteadyMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::wstring SettingsPath() {
    wchar_t base[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (!n || n >= MAX_PATH) return L"";
    std::wstring folder = std::wstring(base) + L"\\HaulETA-Simple";
    CreateDirectoryW(folder.c_str(), nullptr);
    return folder + L"\\settings.ini";
}

SettingsStore& HostSettingsStore() {
    static SettingsStore store(SettingsPath());
    return store;
}

void SavePositions(SettingsState& settings) {
    auto capture = [](HWND window, WindowPosition fallback) {
        RECT r{};
        if (!window || !GetWindowRect(window, &r)) return fallback;
        return WindowPosition{r.left + kGlowMargin, r.top + kGlowMargin, true};
    };
    if (HWND main = g_window.load()) settings.position = capture(main, settings.position);
    if (GMeterCardShown(settings) && g_gWindow && IsWindowVisible(g_gWindow))
        settings.gMeterPosition = capture(g_gWindow, settings.gMeterPosition);
    HostSettingsStore().Save(settings);
}

void WakeGlowAnimation() {
    if (HWND window = g_window.load()) PostMessageW(window, kGlowMessage, 0, 0);
}

Telemetry g_telemetry(WakeGlowAnimation);

std::unique_ptr<MainPanelCompositor> g_compositor;
std::unique_ptr<SettingsMenu> g_menu;

struct RetainedFrame {
    HDC source = nullptr;
    int width = 0;
    int height = 0;
    bool active = false;
};

RetainedFrame g_retainedMain;
RetainedFrame g_retainedCard;

BYTE PresentAlpha(const SettingsState& settings) {
    return static_cast<BYTE>((100 - settings.transparency) * 255 / 100);
}

void PresentLayered(HWND window, HDC source, int width, int height, const SettingsState& settings) {
    if (!window || !source) return;
    POINT origin{0, 0};
    SIZE size{width, height};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, PresentAlpha(settings), AC_SRC_ALPHA};
    UpdateLayeredWindow(window, nullptr, nullptr, &size, source, &origin, 0, &blend, ULW_ALPHA);
}

void PresentFrame(HWND window, const SurfaceFrame& frame, const SettingsState& settings) {
    if (!window || !frame.Active() || !frame.Dc()) return;
    PresentLayered(window, frame.Dc(), frame.WindowWidth(), frame.WindowHeight(), settings);
}

RetainedFrame Retain(const SurfaceFrame& frame) {
    return RetainedFrame{frame.Dc(), frame.WindowWidth(), frame.WindowHeight(), frame.Active()};
}

void PresentRequest(const MainPanelRequest& request, const SettingsState& settings) {
    if (!g_compositor) return;
    const PanelFrames frames = g_compositor->Render(request);
    g_retainedMain = Retain(frames.main);
    g_retainedCard = Retain(frames.gCard);
    if (frames.main.Active() && frames.main.Updated()) PresentFrame(g_window.load(), frames.main, settings);
    if (frames.gCard.Active() && frames.gCard.Updated()) PresentFrame(g_gWindow, frames.gCard, settings);
}

void PresentAll(const SettingsState& settings) {
    PresentRequest(g_overlay.BuildRequest(g_telemetry.Read(), settings), settings);
}

void ApplyWindowTransparency(const SettingsState& settings) {
    if (g_retainedMain.active)
        PresentLayered(g_window.load(), g_retainedMain.source, g_retainedMain.width, g_retainedMain.height, settings);
    if (g_retainedCard.active)
        PresentLayered(g_gWindow, g_retainedCard.source, g_retainedCard.width, g_retainedCard.height, settings);
}

void StartGlowAnimation(HWND window) {
    if (!window) return;
    g_overlay.StartGlow(SteadyMillis(), [window] { return SetTimer(window, kGlowTimerId, 16, nullptr) != 0; });
}

void StopGlowAnimation(HWND window) {
    if (!window) return;
    KillTimer(window, kGlowTimerId);
}

void OnGlowTimer(HWND window, const SettingsState& settings) {
    const GlowPresentation presentation = g_overlay.StepGlow(g_telemetry.Read(), SteadyMillis());
    if (g_overlay.OverlaysLive()) PresentAll(settings);
    if (presentation == GlowPresentation::Settled) KillTimer(window, kGlowTimerId);
}

struct GameWindowSearch {
    HWND window = nullptr;
    long long area = 0;
};

bool IsGameExecutable(const wchar_t* executable) {
    return _wcsicmp(executable, L"eurotrucks2.exe") == 0 || _wcsicmp(executable, L"amtrucks.exe") == 0;
}

BOOL CALLBACK FindGameWindowCallback(HWND hwnd, LPARAM parameter) {
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
    DWORD processId = 0;
    GetWindowThreadProcessId(hwnd, &processId);
    if (processId != GetCurrentProcessId()) return TRUE;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process) return TRUE;
    wchar_t imagePath[MAX_PATH]{};
    DWORD pathLength = _countof(imagePath);
    const bool gotPath = QueryFullProcessImageNameW(process, 0, imagePath, &pathLength) != FALSE;
    CloseHandle(process);
    if (!gotPath) return TRUE;
    const wchar_t* executable = std::wcsrchr(imagePath, L'\\');
    executable = executable ? executable + 1 : imagePath;
    if (!IsGameExecutable(executable)) return TRUE;
    RECT bounds{};
    if (!GetWindowRect(hwnd, &bounds)) return TRUE;
    const long long area = (static_cast<long long>(bounds.right) - bounds.left) * (static_cast<long long>(bounds.bottom) - bounds.top);
    auto* search = reinterpret_cast<GameWindowSearch*>(parameter);
    if (area > search->area) {
        search->window = hwnd;
        search->area = area;
    }
    return TRUE;
}

HWND FindGameWindow() {
    GameWindowSearch search{};
    EnumWindows(FindGameWindowCallback, reinterpret_cast<LPARAM>(&search));
    return search.window;
}

void PlaceWindow(HWND window, const PanelSize& size, int x, int y, bool place, bool show) {
    if (!window) return;
    if (place) {
        const int windowX = x - kGlowMargin;
        const int windowY = y - kGlowMargin;
        RECT current{};
        GetWindowRect(window, &current);
        if (current.left != windowX || current.top != windowY ||
            current.right - current.left != size.windowWidth || current.bottom - current.top != size.windowHeight)
            SetWindowPos(window, HWND_TOPMOST, windowX, windowY, size.windowWidth, size.windowHeight, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    if ((IsWindowVisible(window) != FALSE) != show) ShowWindow(window, show ? SW_SHOWNOACTIVATE : SW_HIDE);
}

std::wstring GameLogPath() {
    wchar_t custom[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"HAULETA_GAMELOG", custom, MAX_PATH);
    if (n && n < MAX_PATH) return custom;
    PWSTR docs = nullptr;
    std::wstring path;
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const wchar_t* exeName = std::wcsrchr(exe, L'\\');
    const bool ats = _wcsicmp(exeName ? exeName + 1 : exe, L"amtrucks.exe") == 0;
    const wchar_t* folder = ats ? L"\\American Truck Simulator\\game.log.txt" : L"\\Euro Truck Simulator 2\\game.log.txt";
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs)) && docs) path = std::wstring(docs) + folder;
    CoTaskMemFree(docs);
    return path;
}

GameLogWatcher g_gameLog;

GameViewport CaptureGameViewport() {
    GameViewport viewport;
    if (!g_gameWindow) return viewport;
    viewport.minimized = IsIconic(g_gameWindow) != FALSE;
    if (!IsWindowVisible(g_gameWindow) || viewport.minimized) return viewport;
    RECT client{};
    if (!GetClientRect(g_gameWindow, &client)) return viewport;
    POINT origin{client.left, client.top};
    if (!ClientToScreen(g_gameWindow, &origin)) return viewport;
    viewport.left = static_cast<int>(origin.x);
    viewport.top = static_cast<int>(origin.y);
    viewport.width = static_cast<int>(client.right - client.left);
    viewport.height = static_cast<int>(client.bottom - client.top);
    viewport.hasClient = true;
    return viewport;
}

void SetWindowMovable(bool movable, const SettingsState& settings) {
    for (HWND window : {g_window.load(), g_gWindow}) {
        if (!window) continue;
        LONG_PTR ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if (movable) ex &= ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
        else ex |= WS_EX_TRANSPARENT;
        SetWindowLongPtrW(window, GWL_EXSTYLE, ex);
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    PresentAll(settings);
}

void ApplyOverlayActions(HWND window, const OverlayActions& actions, const SettingsState& settings) {
    if (actions.placement) {
        const OverlayPlacement& placement = *actions.placement;
        HWND main = g_window.load();
        if (main) PlaceWindow(main, placement.main, placement.mainX, placement.mainY, placement.place, placement.showMain);
        PlaceWindow(g_gWindow, placement.card, placement.cardX, placement.cardY, placement.place, placement.showCard);
    }
    if (actions.movable) SetWindowMovable(*actions.movable, settings);
    if (actions.persistPositions) SavePositions(g_settings);
    if (actions.glowTimer == TimerCommand::Start) StartGlowAnimation(window);
    else if (actions.glowTimer == TimerCommand::Stop) StopGlowAnimation(window);
    if (actions.gMeterTimer == TimerCommand::Start) SetTimer(window, kGMeterTimerId, kGMeterIntervalMs, nullptr);
    else if (actions.gMeterTimer == TimerCommand::Stop) KillTimer(window, kGMeterTimerId);
    if (actions.render) PresentRequest(*actions.render, settings);
}

void RefreshOverlayState(const SettingsState& settings, bool force = false) {
    g_gameLog.Poll();
    g_gameWindow = FindGameWindow();
    const GameViewport viewport = CaptureGameViewport();
    const OverlayActions actions = g_overlay.Refresh(g_telemetry.Read(), settings, viewport,
        g_gameLog.OnFoot(), SteadyMillis(), force);
    ApplyOverlayActions(g_window.load(), actions, settings);
}

std::wstring WindowTitle(const wchar_t* caption) {
    return std::wstring(kVersionTitle) + L" - " + caption;
}

void ApplyMenuOverlay(OverlayEffect effect, const SettingsState& settings, HWND hwnd) {
    if (effect == OverlayEffect::RetitleAndRepaint) {
        const UiText* text = TextFor(settings);
        if (g_opacityMenu) SetWindowTextW(g_opacityMenu, WindowTitle(text->settingsTitle).c_str());
        if (g_gWindow) SetWindowTextW(g_gWindow, WindowTitle(text->showGMeter).c_str());
        PresentAll(settings);
    } else if (effect == OverlayEffect::Relayout || effect == OverlayEffect::RelayoutAndRaise) {
        RefreshOverlayState(settings, true);
        PresentAll(settings);
    } else if (effect == OverlayEffect::Repaint) {
        PresentAll(settings);
    }
    if (effect == OverlayEffect::RelayoutAndRaise) {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void ApplyMenuAction(HWND hwnd, const MenuAction& action, const SettingsState& settings) {
    if (action.releaseMouse) ReleaseCapture();
    if (action.captureMouse) SetCapture(hwnd);
    if (action.overlay != OverlayEffect::None) ApplyMenuOverlay(action.overlay, settings, hwnd);
    else if (action.applyLiveTransparency) ApplyWindowTransparency(settings);
    if (action.commitSettings) HostSettingsStore().Save(settings);
    if (action.closeRequested) ShowWindow(hwnd, SW_HIDE);
    if (action.repaint) InvalidateRect(hwnd, nullptr, FALSE);
}

LRESULT CALLBACK OpacityMenuProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!g_menu) return DefWindowProcW(hwnd, msg, wParam, lParam);
    SettingsMenu& menu = *g_menu;
    switch (msg) {
    case WM_NCHITTEST: {
        const LRESULT hit = DefWindowProcW(hwnd, msg, wParam, lParam);
        if (hit != HTCLIENT) return hit;
        POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(hwnd, &p);
        return menu.InCaptionRegion(p.x, p.y) ? HTCAPTION : HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        if (!menu.Tracking()) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            menu.SetTracking(TrackMouseEvent(&track) != FALSE);
        }
        const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
        ApplyMenuAction(hwnd, menu.OnMouseMove(g_settings, x, y), g_settings);
        return 0;
    }
    case WM_MOUSELEAVE:
        ApplyMenuAction(hwnd, menu.OnMouseLeave(g_settings), g_settings);
        return 0;
    case WM_LBUTTONDOWN:
        ApplyMenuAction(hwnd, menu.OnLButtonDown(g_settings, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)), g_settings);
        return 0;
    case WM_LBUTTONUP:
        ApplyMenuAction(hwnd, menu.OnLButtonUp(g_settings), g_settings);
        return 0;
    case WM_CAPTURECHANGED:
        ApplyMenuAction(hwnd, menu.OnCaptureChanged(g_settings), g_settings);
        return 0;
    case WM_KEYDOWN: {
        const MenuAction action = menu.OnKeyDown(g_settings, static_cast<int>(wParam));
        if (!action.repaint && !action.closeRequested) break;
        ApplyMenuAction(hwnd, action, g_settings);
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) ApplyMenuAction(hwnd, menu.OnDeactivate(g_settings), g_settings);
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        const GForceReading live = g_overlay.CurrentGForce();
        const MenuView view = menu.Render(g_settings, g_telemetry.Read(),
            live.available ? live : DemoGForceReading());
        if (view.Valid()) BitBlt(dc, 0, 0, view.Width(), view.Height(), view.Dc(), 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ToggleOpacityMenu() {
    if (!g_opacityMenu || !g_menu) return;
    if (IsWindowVisible(g_opacityMenu)) {
        ShowWindow(g_opacityMenu, SW_HIDE);
        return;
    }
    RECT target{};
    if (!g_gameWindow || !GetWindowRect(g_gameWindow, &target)) {
        target.left = 0;
        target.top = 0;
        target.right = GetSystemMetrics(SM_CXSCREEN);
        target.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    const int x = std::max(static_cast<int>(target.left), static_cast<int>(target.left + ((target.right - target.left) - kOpacityMenuWidth) / 2));
    const int y = std::max(static_cast<int>(target.top), static_cast<int>(target.top + ((target.bottom - target.top) - kOpacityMenuHeight) / 2));
    g_menu->ResetForOpen();
    SetWindowPos(g_opacityMenu, HWND_TOPMOST, x, y, kOpacityMenuWidth, kOpacityMenuHeight, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    ShowWindow(g_opacityMenu, SW_SHOWNOACTIVATE);
    InvalidateRect(g_opacityMenu, nullptr, FALSE);
}

LRESULT CALLBACK CardProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCHITTEST:
        return g_overlay.DragMode() ? HTCAPTION : HTTRANSPARENT;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        if (!RegisterHotKey(hwnd, kMoveHotkeyId, MOD_CONTROL | MOD_NOREPEAT, VK_F11))
            LogWarning("HaulETA: Ctrl+F11 is already used by another program; panel moving is unavailable.");
        if (!RegisterHotKey(hwnd, kOpacityHotkeyId, MOD_CONTROL | MOD_NOREPEAT, VK_F12))
            LogWarning("HaulETA: Ctrl+F12 is already used by another program; the transparency slider is unavailable.");
        SetTimer(hwnd, kTimerId, 250, nullptr);
        return 0;
    }
    case WM_HOTKEY:
        if (wParam == kMoveHotkeyId) {
            ApplyOverlayActions(hwnd, g_overlay.ToggleDragMode(), g_settings);
        } else if (wParam == kOpacityHotkeyId) {
            ToggleOpacityMenu();
        }
        return 0;
    case WM_NCHITTEST:
        return g_overlay.DragMode() ? HTCAPTION : HTTRANSPARENT;
    case WM_TIMER:
        if (wParam == kGlowTimerId) {
            OnGlowTimer(hwnd, g_settings);
            return 0;
        }
        if (wParam == kGMeterTimerId) {
            ApplyOverlayActions(hwnd, g_overlay.StepGMeter(g_telemetry.Read(), g_settings, SteadyMillis()), g_settings);
            return 0;
        }
        RefreshOverlayState(g_settings);
        PresentAll(g_settings);
        if (g_opacityMenu && IsWindowVisible(g_opacityMenu)) {
            SetWindowPos(g_opacityMenu, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            InvalidateRect(g_opacityMenu, nullptr, FALSE);
        }
        return 0;
    case kGlowMessage:
        StartGlowAnimation(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, kTimerId);
        KillTimer(hwnd, kGlowTimerId);
        KillTimer(hwnd, kGMeterTimerId);
        UnregisterHotKey(hwnd, kMoveHotkeyId);
        UnregisterHotKey(hwnd, kOpacityHotkeyId);
        ApplyOverlayActions(hwnd, g_overlay.Shutdown(), g_settings);
        g_window = nullptr;
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void WindowMain() {
    g_settings = HostSettingsStore().Load();
    g_gameLog = GameLogWatcher(GameLogPath);
    g_menu = std::make_unique<SettingsMenu>(g_module);
    g_compositor = std::make_unique<MainPanelCompositor>(g_module);
    g_retainedMain = RetainedFrame{};
    g_retainedCard = RetainedFrame{};

    MainPanelRequest panelLayout;
    panelLayout.showGMeter = g_settings.showGMeter;
    panelLayout.gMeterSeparate = g_settings.gMeterSeparate;
    panelLayout.gMeterDisplayMode = g_settings.gMeterDisplayMode;
    const PanelSize main = panelLayout.MainSize();
    const PanelSize card = panelLayout.CardSize();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = g_module;
    wc.lpfnWndProc = WindowProc;
    wc.lpszClassName = L"HaulETASimpleOverlayWindow01";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc)) {
        g_compositor.reset();
        g_menu.reset();
        return;
    }

    WNDCLASSEXW cardClass{};
    cardClass.cbSize = sizeof(cardClass);
    cardClass.hInstance = g_module;
    cardClass.lpfnWndProc = CardProc;
    cardClass.lpszClassName = L"HaulETASimpleCardWindow01";
    cardClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    const bool cardClassRegistered = RegisterClassExW(&cardClass) != 0;

    WNDCLASSEXW menuClass{};
    menuClass.cbSize = sizeof(menuClass);
    menuClass.hInstance = g_module;
    menuClass.lpfnWndProc = OpacityMenuProc;
    menuClass.lpszClassName = L"HaulETASimpleOpacityMenu01";
    menuClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    const bool menuClassRegistered = RegisterClassExW(&menuClass) != 0;

    g_gameWindow = FindGameWindow();
    const std::wstring menuTitle = WindowTitle(TextFor(g_settings)->settingsTitle);
    if (menuClassRegistered) {
        g_opacityMenu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            menuClass.lpszClassName, menuTitle.c_str(),
            WS_POPUP, CW_USEDEFAULT, CW_USEDEFAULT,
            kOpacityMenuWidth, kOpacityMenuHeight, nullptr, nullptr, g_module, nullptr);
        if (g_opacityMenu) {
            constexpr DWORD roundCorners = 2;
            DwmSetWindowAttribute(g_opacityMenu, 33, &roundCorners, sizeof(roundCorners));
        }
    }

    constexpr DWORD kLayeredStyle = WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    if (cardClassRegistered) {
        g_gWindow = CreateWindowExW(kLayeredStyle, cardClass.lpszClassName,
            WindowTitle(TextFor(g_settings)->showGMeter).c_str(), WS_POPUP,
            g_settings.gMeterPosition.x - kGlowMargin, g_settings.gMeterPosition.y - kGlowMargin,
            card.windowWidth, card.windowHeight, nullptr, nullptr, g_module, nullptr);
    }

    HWND window = CreateWindowExW(kLayeredStyle,
        wc.lpszClassName, kVersionTitle, WS_POPUP, g_settings.position.x - kGlowMargin,
        g_settings.position.y - kGlowMargin, main.windowWidth, main.windowHeight,
        nullptr, nullptr, g_module, nullptr);
    if (window) {
        g_window = window;
        PresentAll(g_settings);
        ShowWindow(window, SW_HIDE);
        RefreshOverlayState(g_settings, true);
        MSG msg{};
        while (g_running.load() && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (HWND remaining = g_window.load()) DestroyWindow(remaining);
    }

    if (g_gWindow) DestroyWindow(g_gWindow);
    g_gWindow = nullptr;
    if (g_opacityMenu) {
        DestroyWindow(g_opacityMenu);
        g_opacityMenu = nullptr;
    }
    g_compositor.reset();
    g_retainedMain = RetainedFrame{};
    g_retainedCard = RetainedFrame{};
    if (menuClassRegistered) UnregisterClassW(menuClass.lpszClassName, g_module);
    if (cardClassRegistered) UnregisterClassW(cardClass.lpszClassName, g_module);
    UnregisterClassW(wc.lpszClassName, g_module);
    g_gameLog = GameLogWatcher{};
    g_menu.reset();
    g_overlay.Reset();
}

void StopWindow() {
    g_running = false;
    if (HWND window = g_window.load()) PostMessageW(window, WM_CLOSE, 0, 0);
    if (g_windowThread.joinable()) g_windowThread.join();
}

}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}

extern "C" __declspec(dllexport) SCSAPI_RESULT scs_telemetry_init(
    const scs_u32_t version, const scs_telemetry_init_params_t* const params) {
    if (version != SCS_TELEMETRY_VERSION_1_00 && version != SCS_TELEMETRY_VERSION_1_01)
        return SCS_RESULT_unsupported;
    if (!params) return SCS_RESULT_invalid_parameter;
    const auto* p = static_cast<const scs_telemetry_init_params_v101_t*>(params);
    g_log = p->common.log;

    g_telemetry.Register({p->register_for_channel, p->register_for_event, p->common.log});

    g_running = true;
    if (!g_windowThread.joinable()) g_windowThread = std::thread(WindowMain);
    return SCS_RESULT_ok;
}

extern "C" __declspec(dllexport) SCSAPI_VOID scs_telemetry_shutdown(void) {
    StopWindow();
    g_log = nullptr;
    g_telemetry.Reset();
}
