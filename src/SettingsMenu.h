#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "Overlay.h"
#include "PanelCompositor.h"
#include "Settings.h"
#include "Telemetry.h"

constexpr wchar_t kVersionTitle[] = L"HaulETA Simple 0.2.0-beta.1";

constexpr int kOpacityMenuWidth = 760;
constexpr int kOpacityMenuHeight = 712;

constexpr Rgb kMenuGround{20, 20, 20};
constexpr Rgb kMenuField{14, 14, 14};
constexpr Rgb kMenuLine{42, 42, 42};
constexpr Rgb kMenuBorder{58, 58, 58};
constexpr Rgb kMenuHover{34, 34, 34};
constexpr Rgb kMenuYellow{255, 212, 0};
constexpr Rgb kMenuYellowHot{255, 226, 77};
constexpr Rgb kMenuText{242, 242, 242};
constexpr Rgb kMenuMuted{163, 163, 163};
constexpr Rgb kMenuInk{10, 10, 10};
constexpr int kMenuPad = 24;
constexpr int kMenuColumnWidth = 340;
constexpr int kMenuRightX = kOpacityMenuWidth - kMenuPad - kMenuColumnWidth;
constexpr int kMenuHeaderHeight = 72;
constexpr int kMenuFooterTop = 640;
constexpr int kMenuOptionStep = 42;

constexpr int kFieldTheme = 0;
constexpr int kFieldLanguage = 1;
constexpr int kFieldUnits = 2;
constexpr int kFieldAccelerationUnits = 3;
constexpr int kFieldGMeterDisplay = 4;
constexpr int kFieldCount = 5;
constexpr int kCheckShowG = 0;
constexpr int kCheckSeparateG = 1;
constexpr int kCheckCount = 2;
constexpr int kMenuCheckTop = 114;
constexpr int kMenuCheckStep = 44;
constexpr int kMenuSectionGap = 16;
constexpr int kMenuLabelLead = 26;
constexpr int kMenuFieldHeight = 48;
constexpr int kMenuShowLabelY = 88;
constexpr int kMenuShowRows = kCheckSeparateG - kCheckShowG;
constexpr int kMenuGMeterDisplayLabelY = kMenuCheckTop + kMenuShowRows * kMenuCheckStep + kMenuSectionGap;
constexpr int kMenuGMeterDisplayTop = kMenuGMeterDisplayLabelY + kMenuLabelLead;
constexpr int kMenuSeparateLabelY = kMenuGMeterDisplayTop + kMenuFieldHeight + kMenuSectionGap;
constexpr int kMenuSeparateTop = kMenuSeparateLabelY + kMenuLabelLead;
constexpr int kMenuSeparateRows = kCheckCount - kCheckSeparateG;
constexpr int kMenuPreviewLabelY = kMenuSeparateTop + kMenuSeparateRows * kMenuCheckStep + kMenuSectionGap;
constexpr int kMenuTileTop = kMenuPreviewLabelY + 28;
constexpr int kMenuTileBottom = kMenuTileTop + 156;
constexpr int kHitNone = -1, kHitClose = 0, kHitSlider = 1, kHitDone = 2, kHitList = 3;
constexpr int kHitField = 10, kHitCheck = 20, kHitOption = 100;

constexpr RECT MenuCloseRect() { return {kOpacityMenuWidth - 64, 14, kOpacityMenuWidth - 20, 58}; }
constexpr RECT MenuBadgeRect() { return {kOpacityMenuWidth - 76 - 96, 24, kOpacityMenuWidth - 76, 48}; }
constexpr RECT MenuSliderRect() { return {kMenuPad, 116, kMenuPad + kMenuColumnWidth, 148}; }

constexpr RECT MenuCheckRect(int c) {
    const int top = c < kCheckSeparateG ? kMenuCheckTop + kMenuCheckStep * (c - kCheckShowG)
        : kMenuSeparateTop + kMenuCheckStep * (c - kCheckSeparateG);
    return {kMenuRightX, top, kMenuRightX + kMenuColumnWidth, top + kMenuCheckStep};
}
constexpr RECT MenuDoneRect() { return {kOpacityMenuWidth - kMenuPad - 120, kMenuFooterTop + 14, kOpacityMenuWidth - kMenuPad, kMenuFooterTop + 58}; }

RECT MenuFieldRect(int f);

RECT MenuListRect(int f);

RECT MenuOptionRect(int f, int i);

struct Fonts {
    HFONT menuTitle = nullptr;
    HFONT menuLabel = nullptr;
    HFONT menuValue = nullptr;
    HFONT menuSmall = nullptr;
    HFONT menuHint = nullptr;

    void Create();
    void Destroy();
};

void MenuFill(PixelTarget target, double l, double t, double r, double b, double radius, Rgb c, double alpha = 1.0);

void MenuFill(PixelTarget target, const RECT& r, double radius, Rgb c);

void MenuBox(PixelTarget target, const RECT& r, double radius, Rgb border, Rgb fill);

void MenuStroke(PixelTarget target, double ax, double ay, double bx, double by, double width, Rgb c);

void MenuChevron(PixelTarget target, double cx, double cy, bool up, Rgb c);

void MenuTick(PixelTarget target, double x, double y, double size, Rgb c);

void MenuLabel(HDC dc, const Fonts& fonts, const wchar_t* locale, const wchar_t* text, RECT r, Rgb color = kMenuMuted);

GForceReading DemoGForceReading();

struct MenuAction {
    bool repaint = false;
    bool applyLiveTransparency = false;
    bool commitSettings = false;
    bool closeRequested = false;
    bool captureMouse = false;
    bool releaseMouse = false;
    OverlayEffect overlay = OverlayEffect::None;
};

class MenuView {
public:
    MenuView(const uint32_t* pixelData, int viewWidth, int viewHeight, HDC source)
        : data(pixelData), width(viewWidth), height(viewHeight), dc(source) {}

    const uint32_t* Pixels() const { return data; }
    int Width() const { return width; }
    int Height() const { return height; }
    HDC Dc() const { return dc; }
    bool Valid() const { return data != nullptr && dc != nullptr; }

private:
    const uint32_t* data = nullptr;
    int width = 0;
    int height = 0;
    HDC dc = nullptr;
};

class SettingsMenu {
public:
    explicit SettingsMenu(HINSTANCE module = nullptr) : previewCompositor(module) { fonts.Create(); }
    ~SettingsMenu() { fonts.Destroy(); }
    SettingsMenu(const SettingsMenu&) = delete;
    SettingsMenu& operator=(const SettingsMenu&) = delete;
    SettingsMenu(SettingsMenu&&) = delete;
    SettingsMenu& operator=(SettingsMenu&&) = delete;

    void ResetForOpen();
    MenuView Render(const SettingsState& settings, const TelemetrySnapshot& snapshot, const GForceReading& gForce);
    bool InCaptionRegion(int x, int y) const;
    bool Tracking() const { return tracking; }
    void SetTracking(bool value) { tracking = value; }
    MenuAction OnMouseMove(SettingsState& settings, int x, int y);
    MenuAction OnMouseLeave(SettingsState& settings);
    MenuAction OnLButtonDown(SettingsState& settings, int x, int y);
    MenuAction OnLButtonUp(SettingsState& settings);
    MenuAction OnCaptureChanged(SettingsState& settings);
    MenuAction OnKeyDown(SettingsState& settings, int virtualKey);
    MenuAction OnDeactivate(SettingsState& settings);

private:
    static int TransparencyAt(int x);
    static OverlayEffect Choose(SettingsState& settings, int field, int option);

    Canvas canvas;
    MainPanelCompositor previewCompositor;
    Fonts fonts;
    int openField = kHitNone;
    int hotTarget = kHitNone;
    bool sliding = false;
    bool tracking = false;
};
