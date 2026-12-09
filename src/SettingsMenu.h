#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <memory>
#include <optional>

#include "Drawing.h"
#include "Overlay.h"
#include "PanelCompositor.h"
#include "Settings.h"
#include "Telemetry.h"

constexpr wchar_t kVersionTitle[] = L"HaulETA Simple 0.2.0";

constexpr int kOpacityMenuWidth = 760;
constexpr int kOpacityMenuHeight = 712;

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

enum class MenuField { Theme, Language, SpeedUnits, AccelerationUnits, GMeterDisplay };

enum class MenuCheck { ShowG, SeparateG };

enum class MenuTargetKind { None, Close, Done, Slider, List, Field, Check, Option };

struct MenuTarget {
    MenuTargetKind kind = MenuTargetKind::None;
    MenuField field = MenuField::Theme;
    MenuCheck check = MenuCheck::ShowG;
    int option = 0;
    int transparency = 0;

    static constexpr MenuTarget None() { return MenuTarget{}; }
    static constexpr MenuTarget Close() { return MenuTarget{MenuTargetKind::Close}; }
    static constexpr MenuTarget Done() { return MenuTarget{MenuTargetKind::Done}; }
    static constexpr MenuTarget Slider(int transparency) {
        MenuTarget target;
        target.kind = MenuTargetKind::Slider;
        target.transparency = transparency;
        return target;
    }
    static constexpr MenuTarget List(MenuField field) {
        MenuTarget target;
        target.kind = MenuTargetKind::List;
        target.field = field;
        return target;
    }
    static constexpr MenuTarget Field(MenuField field) {
        MenuTarget target;
        target.kind = MenuTargetKind::Field;
        target.field = field;
        return target;
    }
    static constexpr MenuTarget Check(MenuCheck check) {
        MenuTarget target;
        target.kind = MenuTargetKind::Check;
        target.check = check;
        return target;
    }
    static constexpr MenuTarget Option(MenuField field, int option) {
        MenuTarget target;
        target.kind = MenuTargetKind::Option;
        target.field = field;
        target.option = option;
        return target;
    }
};

class SettingsMenu {
public:
    explicit SettingsMenu(HINSTANCE module = nullptr);
    ~SettingsMenu();
    SettingsMenu(const SettingsMenu&) = delete;
    SettingsMenu& operator=(const SettingsMenu&) = delete;
    SettingsMenu(SettingsMenu&&) = delete;
    SettingsMenu& operator=(SettingsMenu&&) = delete;

    void ResetForOpen();
    MenuView Render(const SettingsState& settings, const TelemetrySnapshot& snapshot, const GForceReading& gForce);
    bool InCaptionRegion(int x, int y) const;
    bool Tracking() const { return tracking; }
    void SetTracking(bool value) { tracking = value; }
    MenuTarget TargetAt(const SettingsState& settings, int x, int y) const;
    MenuAction OnPointerMove(SettingsState& settings, MenuTarget target);
    MenuAction OnPointerLeave(SettingsState& settings);
    MenuAction OnPointerDown(SettingsState& settings, MenuTarget target);
    MenuAction OnPointerUp(SettingsState& settings);
    MenuAction OnCaptureLost(SettingsState& settings);
    MenuAction OnCancel(SettingsState& settings);
    MenuAction OnDeactivate(SettingsState& settings);

private:
    struct Fonts;

    Canvas canvas;
    MainPanelCompositor previewCompositor;
    std::unique_ptr<Fonts> fonts;
    std::optional<MenuField> openField;
    MenuTarget hotTarget;
    bool sliding = false;
    bool tracking = false;
};
