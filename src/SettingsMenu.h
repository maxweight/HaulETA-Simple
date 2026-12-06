#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdint>

#include "Drawing.h"
#include "Overlay.h"
#include "PanelCompositor.h"
#include "Settings.h"
#include "Telemetry.h"

constexpr wchar_t kVersionTitle[] = L"HaulETA Simple 0.2.0";

constexpr int kOpacityMenuWidth = 760;
constexpr int kOpacityMenuHeight = 712;
constexpr int kMenuPad = 24;
constexpr int kMenuColumnWidth = 340;
constexpr int kMenuRightX = kOpacityMenuWidth - kMenuPad - kMenuColumnWidth;
constexpr int kMenuHeaderHeight = 72;
constexpr int kMenuFooterTop = 640;

constexpr int kFieldTheme = 0;
constexpr int kFieldLanguage = 1;
constexpr int kFieldUnits = 2;
constexpr int kFieldAccelerationUnits = 3;
constexpr int kFieldGMeterDisplay = 4;
constexpr int kCheckShowG = 0;
constexpr int kCheckSeparateG = 1;
constexpr int kCheckCount = 2;
constexpr int kMenuCheckTop = 114;
constexpr int kMenuCheckStep = 44;
constexpr int kMenuSectionGap = 16;
constexpr int kMenuLabelLead = 26;
constexpr int kMenuFieldHeight = 48;
constexpr int kMenuShowRows = kCheckSeparateG - kCheckShowG;
constexpr int kMenuGMeterDisplayLabelY = kMenuCheckTop + kMenuShowRows * kMenuCheckStep + kMenuSectionGap;
constexpr int kMenuGMeterDisplayTop = kMenuGMeterDisplayLabelY + kMenuLabelLead;
constexpr int kMenuSeparateLabelY = kMenuGMeterDisplayTop + kMenuFieldHeight + kMenuSectionGap;
constexpr int kMenuSeparateTop = kMenuSeparateLabelY + kMenuLabelLead;
constexpr int kMenuSeparateRows = kCheckCount - kCheckSeparateG;
constexpr int kMenuPreviewLabelY = kMenuSeparateTop + kMenuSeparateRows * kMenuCheckStep + kMenuSectionGap;
constexpr int kMenuTileTop = kMenuPreviewLabelY + 28;
constexpr int kMenuTileBottom = kMenuTileTop + 156;

constexpr RECT MenuCloseRect() { return {kOpacityMenuWidth - 64, 14, kOpacityMenuWidth - 20, 58}; }

constexpr RECT MenuSliderRect() { return {kMenuPad, 116, kMenuPad + kMenuColumnWidth, 148}; }

constexpr RECT MenuCheckRect(int c) {
    const int top = c < kCheckSeparateG ? kMenuCheckTop + kMenuCheckStep * (c - kCheckShowG)
        : kMenuSeparateTop + kMenuCheckStep * (c - kCheckSeparateG);
    return {kMenuRightX, top, kMenuRightX + kMenuColumnWidth, top + kMenuCheckStep};
}

constexpr RECT MenuDoneRect() {
    return {kOpacityMenuWidth - kMenuPad - 120, kMenuFooterTop + 14, kOpacityMenuWidth - kMenuPad, kMenuFooterTop + 58};
}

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

GForceReading DemoGForceReading();
PedalInput DemoPedalInput();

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
    explicit SettingsMenu(HINSTANCE module = nullptr);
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
    int openField;
    int hotTarget;
    bool sliding = false;
    bool tracking = false;
};
