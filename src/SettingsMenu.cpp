#include "SettingsMenu.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace {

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

constexpr int kMenuOptionStep = 42;
constexpr int kFieldCount = 5;
constexpr int kMenuShowLabelY = 88;

constexpr int kHitNone = -1, kHitClose = 0, kHitSlider = 1, kHitDone = 2, kHitList = 3;
constexpr int kHitField = 10, kHitCheck = 20, kHitOption = 100;

constexpr RECT MenuBadgeRect() { return {kOpacityMenuWidth - 76 - 96, 24, kOpacityMenuWidth - 76, 48}; }

bool InRect(const RECT& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

const wchar_t* ThemeOptionText(const UiText& text, int i) { return i ? text.themeLight : text.themeDark; }
const wchar_t* LanguageOptionText(const UiText&, int i) {
    return kTexts[(i >= 0 && i < kLanguageCount) ? i : 0].languageName;
}
const wchar_t* SpeedUnitOptionText(const UiText& text, int i) { return i ? text.unitMphOption : text.unitKmhOption; }
const wchar_t* DisplayModeOptionText(const UiText& text, int i) {
    const int index = (i >= 0 && i < kGMeterDisplayModeCount) ? i : 0;
    return text.*(kGMeterDisplayModes[index].label);
}
const wchar_t* AccelerationUnitOptionText(const UiText& text, int i) {
    return i ? text.unitMps2Option : text.unitGOption;
}

int ThemeSelected(const SettingsState& settings) { return settings.lightTheme ? 1 : 0; }
int LanguageSelected(const SettingsState& settings) { return LanguageIndex(settings); }
int SpeedUnitSelected(const SettingsState& settings) { return settings.useMph ? 1 : 0; }
int DisplayModeSelected(const SettingsState& settings) {
    for (int i = 0; i < kGMeterDisplayModeCount; ++i)
        if (kGMeterDisplayModes[i].mode == settings.gMeterDisplayMode) return i;
    return 0;
}
int AccelerationUnitSelected(const SettingsState& settings) {
    return settings.accelerationUnit == AccelerationUnit::MetersPerSecondSquared ? 1 : 0;
}

bool AlwaysEnabled(const SettingsState&) { return true; }
bool GMeterDisplayEnabled(const SettingsState& settings) { return settings.showGMeter; }

OverlayEffect ApplyTheme(SettingsState& settings, int option) {
    settings.lightTheme = option == 1;
    return OverlayEffect::Repaint;
}
OverlayEffect ApplyLanguage(SettingsState& settings, int option) {
    settings.language = std::clamp(option, 0, kLanguageCount - 1);
    return OverlayEffect::RetitleAndRepaint;
}
OverlayEffect ApplySpeedUnit(SettingsState& settings, int option) {
    settings.useMph = option == 1;
    return OverlayEffect::Repaint;
}
OverlayEffect ApplyDisplayMode(SettingsState& settings, int option) {
    const int index = (option >= 0 && option < kGMeterDisplayModeCount) ? option : 0;
    settings.gMeterDisplayMode = kGMeterDisplayModes[index].mode;
    return OverlayEffect::Relayout;
}
OverlayEffect ApplyAccelerationUnit(SettingsState& settings, int option) {
    settings.accelerationUnit = option == 1 ? AccelerationUnit::MetersPerSecondSquared : AccelerationUnit::G;
    return OverlayEffect::Repaint;
}

struct MenuFieldSpec {
    const wchar_t* UiText::* label;
    int optionCount;
    const wchar_t* (*optionText)(const UiText& text, int i);
    int (*selected)(const SettingsState& settings);
    bool (*enabled)(const SettingsState& settings);
    OverlayEffect (*apply)(SettingsState& settings, int option);
};

constexpr MenuFieldSpec kMenuFields[] = {
    {&UiText::background, 2, ThemeOptionText, ThemeSelected, AlwaysEnabled, ApplyTheme},
    {&UiText::language, kLanguageCount, LanguageOptionText, LanguageSelected, AlwaysEnabled, ApplyLanguage},
    {&UiText::units, 2, SpeedUnitOptionText, SpeedUnitSelected, AlwaysEnabled, ApplySpeedUnit},
    {&UiText::accelerationUnits, 2, AccelerationUnitOptionText, AccelerationUnitSelected, AlwaysEnabled,
        ApplyAccelerationUnit},
    {&UiText::gMeterDisplay, kGMeterDisplayModeCount, DisplayModeOptionText, DisplayModeSelected, GMeterDisplayEnabled,
        ApplyDisplayMode},
};
static_assert(sizeof(kMenuFields) / sizeof(kMenuFields[0]) == static_cast<size_t>(kFieldCount),
    "one menu field descriptor per field");

const MenuFieldSpec& MenuField(int f) { return kMenuFields[f]; }
int MenuOptionCount(int f) { return MenuField(f).optionCount; }
bool MenuFieldEnabled(const SettingsState& settings, int f) { return MenuField(f).enabled(settings); }

const wchar_t* MenuFieldLabel(const UiText* text, int f) { return text->*(MenuField(f).label); }
const wchar_t* MenuOptionText(const UiText* text, int f, int i) { return MenuField(f).optionText(*text, i); }
int MenuSelected(const SettingsState& settings, int f) { return MenuField(f).selected(settings); }
bool MenuCheckValue(const SettingsState& settings, int c) {
    return c == kCheckShowG ? settings.showGMeter : settings.gMeterSeparate;
}
const wchar_t* MenuCheckText(const SettingsState& settings, int c) {
    const UiText* text = TextFor(settings);
    return c == kCheckShowG ? text->showGMeter : text->gMeterSeparate;
}

struct MenuHitTest {
    const SettingsState& settings;
    int open;

    int operator()(int x, int y) const {
        if (open >= 0 && MenuFieldEnabled(settings, open) && InRect(MenuListRect(open), x, y)) {
            for (int i = 0; i < MenuOptionCount(open); ++i)
                if (InRect(MenuOptionRect(open, i), x, y)) return kHitOption + i;
            return kHitList;
        }
        if (InRect(MenuCloseRect(), x, y)) return kHitClose;
        if (InRect(MenuSliderRect(), x, y)) return kHitSlider;
        for (int f = 0; f < kFieldCount; ++f)
            if (MenuFieldEnabled(settings, f) && InRect(MenuFieldRect(f), x, y)) return kHitField + f;
        for (int c = 0; c < kCheckCount; ++c)
            if (InRect(MenuCheckRect(c), x, y)) return kHitCheck + c;
        if (InRect(MenuDoneRect(), x, y)) return kHitDone;
        return kHitNone;
    }
};

std::wstring MenuUpper(const wchar_t* locale, const wchar_t* text) {
    constexpr DWORD flags = LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING;
    const int n = LCMapStringEx(locale, flags, text, -1, nullptr, 0, nullptr, nullptr, 0);
    if (n <= 0) return text;
    std::wstring out(static_cast<size_t>(n), L'\0');
    LCMapStringEx(locale, flags, text, -1, &out[0], n, nullptr, nullptr, 0);
    while (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

void MenuFill(PixelTarget target, double l, double t, double r, double b, double radius, Rgb c, double alpha = 1.0) {
    FillShape(target, l - 1, t - 1, r + 1, b + 1,
        [=](double px, double py) { return SdRoundRect(px, py, l, t, r, b, radius); }, Solid(c), alpha);
}

void MenuFill(PixelTarget target, const RECT& r, double radius, Rgb c) {
    MenuFill(target, r.left, r.top, r.right, r.bottom, radius, c);
}

void MenuBox(PixelTarget target, const RECT& r, double radius, Rgb border, Rgb fill) {
    MenuFill(target, r, radius, border);
    MenuFill(target, r.left + 1.0, r.top + 1.0, r.right - 1.0, r.bottom - 1.0, radius - 1.0, fill);
}

void MenuStroke(PixelTarget target, double ax, double ay, double bx, double by, double width, Rgb c) {
    FillShape(target, std::min(ax, bx) - width, std::min(ay, by) - width, std::max(ax, bx) + width, std::max(ay, by) + width,
        [=](double px, double py) { return SdSegment(px, py, ax, ay, bx, by, width / 2.0); }, Solid(c));
}

void MenuChevron(PixelTarget target, double cx, double cy, bool up, Rgb c) {
    const double d = up ? -2.5 : 2.5;
    MenuStroke(target, cx - 5, cy - d, cx, cy + d, 2.0, c);
    MenuStroke(target, cx, cy + d, cx + 5, cy - d, 2.0, c);
}

void MenuTick(PixelTarget target, double x, double y, double size, Rgb c) {
    MenuStroke(target, x, y + 0.52 * size, x + 0.38 * size, y + 0.88 * size, 2.2, c);
    MenuStroke(target, x + 0.38 * size, y + 0.88 * size, x + size, y + 0.12 * size, 2.2, c);
}

void MenuLabel(HDC dc, const Fonts& fonts, const wchar_t* locale, const wchar_t* text, RECT r,
    Rgb color = kMenuMuted) {
    const int previous = SetTextCharacterExtra(dc, 1);
    DrawTextIn(dc, fonts.menuSmall, Ref(color), MenuUpper(locale, text).c_str(), r, DT_LEFT | DT_END_ELLIPSIS);
    SetTextCharacterExtra(dc, previous);
}

}

void Fonts::Create() {
    menuTitle = MakeFont(20, true);
    menuLabel = MakeFont(16, false);
    menuValue = MakeFont(16, true);
    menuSmall = MakeFont(13, true);
    menuHint = MakeFont(14, false);
}

void Fonts::Destroy() {
    HFONT* all[] = {&menuTitle, &menuLabel, &menuValue, &menuSmall, &menuHint};
    for (HFONT* font : all) {
        if (*font) DeleteObject(*font);
        *font = nullptr;
    }
}

RECT MenuFieldRect(int f) {
    if (f == kFieldGMeterDisplay)
        return {kMenuRightX, kMenuGMeterDisplayTop, kMenuRightX + kMenuColumnWidth, kMenuGMeterDisplayTop + kMenuFieldHeight};
    const int top = 190 + 92 * f;
    return {kMenuPad, top, kMenuPad + kMenuColumnWidth, top + kMenuFieldHeight};
}

RECT MenuListRect(int f) {
    const RECT box = MenuFieldRect(f);
    return {box.left, box.bottom + 6, box.right, box.bottom + 6 + 12 + MenuOptionCount(f) * kMenuOptionStep - 2};
}
RECT MenuOptionRect(int f, int i) {
    const RECT list = MenuListRect(f);
    const int top = list.top + 6 + i * kMenuOptionStep;
    return {list.left + 6, top, list.right - 6, top + kMenuOptionStep - 2};
}

GForceReading DemoGForceReading() {
    GForceReading demo;
    demo.available = true;
    demo.bodyG = Vec2{-0.16f, 0.06f};
    demo.magnitude = 0.17;
    demo.peak = 0.20;
    demo.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.06f, 0.02f}, Vec2{-0.11f, 0.04f}, Vec2{-0.16f, 0.06f}};
    return demo;
}

PedalInput DemoPedalInput() {
    return PedalInput{std::nullopt, 0.28f};
}

SettingsMenu::SettingsMenu(HINSTANCE module) : previewCompositor(module), openField(kHitNone), hotTarget(kHitNone) {
    fonts.Create();
}

void SettingsMenu::ResetForOpen() {
    openField = kHitNone;
    hotTarget = kHitNone;
}

bool SettingsMenu::InCaptionRegion(int x, int y) const {
    return y < kMenuHeaderHeight && openField < 0 && !InRect(MenuCloseRect(), x, y);
}

int SettingsMenu::TransparencyAt(int x) {
    const RECT slider = MenuSliderRect();
    const double trackL = slider.left + 10.0, trackR = slider.right - 10.0;
    return std::clamp(static_cast<int>(std::lround((x - trackL) / (trackR - trackL) * kMaxTransparency)),
        0, kMaxTransparency);
}

OverlayEffect SettingsMenu::Choose(SettingsState& settings, int field, int option) {
    return MenuField(field).apply(settings, option);
}

MenuAction SettingsMenu::OnMouseMove(SettingsState& settings, int x, int y) {
    MenuAction action;
    if (sliding) {
        const int value = TransparencyAt(x);
        if (value != settings.transparency) {
            settings.transparency = value;
            action.applyLiveTransparency = true;
            action.repaint = true;
        }
    }
    const int hot = sliding ? kHitSlider : MenuHitTest{settings, openField}(x, y);
    if (hot != hotTarget) {
        hotTarget = hot;
        action.repaint = true;
    }
    return action;
}

MenuAction SettingsMenu::OnMouseLeave(SettingsState&) {
    MenuAction action;
    tracking = false;
    if (hotTarget != kHitNone && !sliding) {
        hotTarget = kHitNone;
        action.repaint = true;
    }
    return action;
}

MenuAction SettingsMenu::OnLButtonDown(SettingsState& settings, int x, int y) {
    MenuAction action;
    const int hit = MenuHitTest{settings, openField}(x, y);
    if (openField >= 0 && MenuFieldEnabled(settings, openField)) {
        const int open = openField;
        if (hit == kHitList) return action;
        openField = kHitNone;
        if (hit >= kHitOption) {
            action.overlay = Choose(settings, open, hit - kHitOption);
            action.commitSettings = true;
        } else if (hit >= kHitField && hit < kHitField + kFieldCount && hit - kHitField != open) {
            openField = hit - kHitField;
        }
        action.repaint = true;
        return action;
    }
    if (hit == kHitClose || hit == kHitDone) {
        action.closeRequested = true;
    } else if (hit == kHitSlider) {
        sliding = true;
        action.captureMouse = true;
        const int value = TransparencyAt(x);
        if (value != settings.transparency) {
            settings.transparency = value;
            action.applyLiveTransparency = true;
        }
    } else if (hit >= kHitField && hit < kHitField + kFieldCount) {
        openField = hit - kHitField;
    } else if (hit >= kHitCheck && hit < kHitCheck + kCheckCount) {
        const int check = hit - kHitCheck;
        bool& flag = check == kCheckShowG ? settings.showGMeter : settings.gMeterSeparate;
        flag = !flag;
        if (!settings.showGMeter && openField == kFieldGMeterDisplay) openField = kHitNone;
        action.overlay = OverlayEffect::RelayoutAndRaise;
        action.commitSettings = true;
    }
    action.repaint = true;
    return action;
}

MenuAction SettingsMenu::OnLButtonUp(SettingsState&) {
    MenuAction action;
    if (!sliding) return action;
    sliding = false;
    action.releaseMouse = true;
    action.commitSettings = true;
    action.repaint = true;
    return action;
}

MenuAction SettingsMenu::OnCaptureChanged(SettingsState&) {
    MenuAction action;
    if (!sliding) return action;
    sliding = false;
    action.commitSettings = true;
    return action;
}

MenuAction SettingsMenu::OnKeyDown(SettingsState&, int virtualKey) {
    MenuAction action;
    if (virtualKey != VK_ESCAPE) return action;
    if (openField >= 0) openField = kHitNone;
    else action.closeRequested = true;
    action.repaint = true;
    return action;
}

MenuAction SettingsMenu::OnDeactivate(SettingsState&) {
    MenuAction action;
    if (openField < 0) return action;
    openField = kHitNone;
    action.repaint = true;
    return action;
}

MenuView SettingsMenu::Render(const SettingsState& settings, const TelemetrySnapshot& snapshot,
    const GForceReading& gForce) {
    constexpr int W = kOpacityMenuWidth, H = kOpacityMenuHeight;
    const UiText* text = TextFor(settings);
    const wchar_t* locale = kLanguageCodes[LanguageIndex(settings)];
    if (!canvas.Create(W, H)) return MenuView(nullptr, 0, 0, nullptr);
    const PixelTarget target{canvas.Pixels(), W, H};
    HDC dc = canvas.Dc();
    std::fill(canvas.Pixels(), canvas.Pixels() + static_cast<size_t>(W) * H, Pack(kMenuGround));

    MenuFill(target, 0, 0, W, 1, 0, kMenuLine);
    MenuFill(target, 0, H - 1.0, W, H, 0, kMenuLine);
    MenuFill(target, 0, 0, 1, H, 0, kMenuLine);
    MenuFill(target, W - 1.0, 0, W, H, 0, kMenuLine);
    MenuFill(target, kMenuPad, 22, kMenuPad + 8.0, 50, 2, kMenuYellow);
    MenuFill(target, 0, kMenuHeaderHeight - 1.0, W, kMenuHeaderHeight, 0, kMenuLine);
    const RECT badge = MenuBadgeRect();
    MenuBox(target, badge, 6, kMenuYellow, kMenuGround);
    const RECT close = MenuCloseRect();
    if (hotTarget == kHitClose) MenuFill(target, close, 8, kMenuHover);
    {
        const double cx = (static_cast<double>(close.left) + close.right) / 2.0, cy = (static_cast<double>(close.top) + close.bottom) / 2.0;
        MenuStroke(target, cx - 7, cy - 7, cx + 7, cy + 7, 2.0, kMenuText);
        MenuStroke(target, cx + 7, cy - 7, cx - 7, cy + 7, 2.0, kMenuText);
    }

    const RECT slider = MenuSliderRect();
    const double trackL = slider.left + 10.0, trackR = slider.right - 10.0;
    const double trackY = (static_cast<double>(slider.top) + slider.bottom) / 2.0;
    const double thumbX = trackL + (trackR - trackL) * settings.transparency / static_cast<double>(kMaxTransparency);
    MenuFill(target, trackL - 3, trackY - 3, trackR + 3, trackY + 3, 3, kMenuBorder);
    MenuFill(target, trackL - 3, trackY - 3, thumbX + 3, trackY + 3, 3, kMenuYellow);
    const double thumbR = sliding || hotTarget == kHitSlider ? 10.5 : 9.0;
    FillShape(target, thumbX - thumbR - 1, trackY - thumbR - 1, thumbX + thumbR + 1, trackY + thumbR + 1,
        [=](double px, double py) { return SdCircle(px, py, thumbX, trackY, thumbR); }, Solid(kMenuYellow));
    FillShape(target, thumbX - 4, trackY - 4, thumbX + 4, trackY + 4,
        [=](double px, double py) { return SdCircle(px, py, thumbX, trackY, 3.0); }, Solid(kMenuInk));

    for (int f = 0; f < kFieldCount; ++f) {
        const RECT box = MenuFieldRect(f);
        const bool enabled = MenuFieldEnabled(settings, f);
        const bool open = enabled && openField == f;
        const Rgb border = !enabled ? kMenuLine : (open || hotTarget == kHitField + f ? kMenuYellow : kMenuBorder);
        const Rgb chevron = enabled ? kMenuYellow : Mix(kMenuMuted, kMenuGround, 0.5);
        MenuBox(target, box, 10, border, kMenuField);
        MenuChevron(target, box.right - 22.0, (static_cast<double>(box.top) + box.bottom) / 2.0, open, chevron);
    }

    for (int c = 0; c < kCheckCount; ++c) {
        const RECT row = MenuCheckRect(c);
        const int top = (row.top + row.bottom) / 2 - 10;
        const RECT box{row.left, top, row.left + 20, top + 20};
        if (MenuCheckValue(settings, c)) {
            MenuFill(target, box, 4, hotTarget == kHitCheck + c ? kMenuYellowHot : kMenuYellow);
            MenuTick(target, box.left + 4.0, box.top + 4.0, 12.0, kMenuInk);
        } else {
            MenuBox(target, box, 4, hotTarget == kHitCheck + c ? kMenuYellow : kMenuMuted, kMenuField);
        }
    }

    const RECT previewBox{kMenuRightX, kMenuTileTop, kMenuRightX + kMenuColumnWidth, kMenuTileBottom};
    const Rgb previewFill = PaletteFor(settings).light ? Rgb{228, 232, 238} : kMenuField;
    MenuBox(target, previewBox, 10, kMenuLine, previewFill);

    MenuFill(target, 0, kMenuFooterTop, W, kMenuFooterTop + 1.0, 0, kMenuLine);
    const RECT done = MenuDoneRect();
    MenuFill(target, done, 10, hotTarget == kHitDone ? kMenuYellowHot : kMenuYellow);
    GdiFlush();

    MainPanelRequest previewReq = MainPanelRequestFor(settings);
    previewReq.speedLimitMps = snapshot.speedLimitMps;
    previewReq.gForce = gForce;
    previewReq.pedals = (snapshot.effectiveThrottle.has_value() || snapshot.effectiveBrake.has_value())
        ? PedalInput{snapshot.effectiveThrottle, snapshot.effectiveBrake}
        : DemoPedalInput();
    const PanelFrames previewFrames = previewCompositor.Render(previewReq);
    const int panelX = previewBox.left + (kMenuColumnWidth - previewFrames.PanelWidth()) / 2;
    const int panelY = previewBox.top + ((kMenuTileBottom - kMenuTileTop) - previewFrames.PanelHeight()) / 2;
    const RECT previewClip{previewBox.left + 2, previewBox.top + 2, previewBox.right - 2, previewBox.bottom - 2};
    previewFrames.BlitPreview(target, panelX, panelY, previewClip);

    DrawTextIn(dc, fonts.menuTitle, Ref(kMenuText), MenuUpper(locale, text->settingsTitle).c_str(),
        RECT{kMenuPad + 22, 14, badge.left - 12, 38}, DT_LEFT | DT_END_ELLIPSIS);
    DrawTextIn(dc, fonts.menuHint, Ref(kMenuMuted), kVersionTitle, RECT{kMenuPad + 22, 38, badge.left - 12, 58}, DT_LEFT | DT_END_ELLIPSIS);
    DrawTextIn(dc, fonts.menuSmall, Ref(kMenuYellow), L"CTRL+F12", badge, DT_CENTER);

    MenuLabel(dc, fonts, locale, text->transparencyTitle, RECT{kMenuPad, 88, kMenuPad + kMenuColumnWidth - 80, 112});
    wchar_t amount[16]{};
    _snwprintf_s(amount, _countof(amount), _TRUNCATE, L"%d %%", settings.transparency);
    DrawTextIn(dc, fonts.menuTitle, Ref(kMenuYellow), amount, RECT{kMenuPad + kMenuColumnWidth - 80, 86, kMenuPad + kMenuColumnWidth, 114}, DT_RIGHT);

    for (int f = 0; f < kFieldCount; ++f) {
        const RECT box = MenuFieldRect(f);
        const bool enabled = MenuFieldEnabled(settings, f);
        const Rgb labelColor = enabled ? kMenuMuted : Mix(kMenuMuted, kMenuGround, 0.5);
        const Rgb valueColor = enabled ? kMenuText : Mix(kMenuMuted, kMenuGround, 0.5);
        MenuLabel(dc, fonts, locale, MenuFieldLabel(text, f), RECT{box.left, box.top - 26, box.right, box.top - 6}, labelColor);
        DrawTextIn(dc, fonts.menuLabel, Ref(valueColor), MenuOptionText(text, f, MenuSelected(settings, f)),
            RECT{box.left + 16, box.top, box.right - 40, box.bottom}, DT_LEFT | DT_END_ELLIPSIS);
    }

    MenuLabel(dc, fonts, locale, text->showTitle, RECT{kMenuRightX, kMenuShowLabelY, kMenuRightX + kMenuColumnWidth, kMenuShowLabelY + 24});
    MenuLabel(dc, fonts, locale, text->separateTitle, RECT{kMenuRightX, kMenuSeparateLabelY, kMenuRightX + kMenuColumnWidth, kMenuSeparateLabelY + 24});
    MenuLabel(dc, fonts, locale, text->preview, RECT{kMenuRightX, kMenuPreviewLabelY, kMenuRightX + kMenuColumnWidth, kMenuPreviewLabelY + 22});
    for (int c = 0; c < kCheckCount; ++c) {
        const RECT row = MenuCheckRect(c);
        DrawTextIn(dc, fonts.menuLabel, Ref(kMenuText), MenuCheckText(settings, c), RECT{row.left + 32, row.top, row.right, row.bottom},
            DT_LEFT | DT_END_ELLIPSIS);
    }

    DrawTextIn(dc, fonts.menuHint, Ref(kMenuMuted), text->moveHint, RECT{kMenuPad, kMenuFooterTop + 14, done.left - 16, kMenuFooterTop + 58},
        DT_LEFT | DT_END_ELLIPSIS);
    {
        const int previous = SetTextCharacterExtra(dc, 1);
        DrawTextIn(dc, fonts.menuValue, Ref(kMenuInk), MenuUpper(locale, text->done).c_str(), done, DT_CENTER);
        SetTextCharacterExtra(dc, previous);
    }

    if (openField >= 0 && MenuFieldEnabled(settings, openField)) {
        GdiFlush();
        const RECT list = MenuListRect(openField);
        FillShape(target, list.left - 14.0, list.top - 8.0, list.right + 14.0, list.bottom + 22.0,
            [=](double px, double py) { return SdRoundRect(px, py, list.left, list.top + 4.0, list.right, list.bottom + 4.0, 10); },
            Solid(kMenuInk), 0.6, 12.0);
        MenuBox(target, list, 10, kMenuYellow, kMenuField);
        const int selected = MenuSelected(settings, openField);
        for (int i = 0; i < MenuOptionCount(openField); ++i) {
            const RECT o = MenuOptionRect(openField, i);
            if (i == selected) {
                MenuFill(target, o, 7, kMenuYellow);
                MenuTick(target, o.right - 26.0, (static_cast<double>(o.top) + o.bottom) / 2.0 - 6.0, 12.0, kMenuInk);
            } else if (hotTarget == kHitOption + i) {
                MenuFill(target, o, 7, kMenuHover);
            }
        }
        GdiFlush();
        for (int i = 0; i < MenuOptionCount(openField); ++i) {
            const RECT o = MenuOptionRect(openField, i);
            DrawTextIn(dc, i == selected ? fonts.menuValue : fonts.menuLabel, Ref(i == selected ? kMenuInk : kMenuText),
                MenuOptionText(text, openField, i), RECT{o.left + 12, o.top, o.right - 36, o.bottom}, DT_LEFT | DT_END_ELLIPSIS);
        }
    }
    GdiFlush();
    return MenuView(canvas.Pixels(), W, H, canvas.Dc());
}
