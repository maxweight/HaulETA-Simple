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

constexpr int kMenuPad = 24;
constexpr int kMenuColumnWidth = 340;
constexpr int kMenuRightX = kOpacityMenuWidth - kMenuPad - kMenuColumnWidth;
constexpr int kMenuHeaderHeight = 72;
constexpr int kMenuFooterTop = 640;

constexpr int kFieldCount = 5;
constexpr int kMenuCheckCount = 2;
constexpr int kMenuFirstFieldTop = 190;
constexpr int kMenuFieldStep = 92;
constexpr int kMenuFieldHeight = 48;
constexpr int kMenuShowLabelY = 88;
constexpr int kMenuShowCheckTop = 114;
constexpr int kMenuCheckStep = 44;
constexpr int kMenuSectionGap = 16;
constexpr int kMenuLabelLead = 26;
constexpr int kMenuGMeterDisplayTop = kMenuShowCheckTop + kMenuCheckStep + kMenuSectionGap + kMenuLabelLead;
constexpr int kMenuSeparateCheckTop = kMenuGMeterDisplayTop + kMenuFieldHeight + kMenuSectionGap + kMenuLabelLead;
constexpr int kMenuSeparateLabelY = kMenuSeparateCheckTop - kMenuLabelLead;
constexpr int kMenuPreviewLabelY = kMenuSeparateCheckTop + kMenuCheckStep + kMenuSectionGap;
constexpr int kMenuTileTop = kMenuPreviewLabelY + 28;
constexpr int kMenuTileBottom = kMenuTileTop + 156;
constexpr int kMenuOptionStep = 42;

struct MenuCheckSpec {
    int top;
    bool SettingsState::* value;
    const wchar_t* UiText::* label;
};

constexpr MenuCheckSpec kMenuChecks[kMenuCheckCount] = {
    {kMenuShowCheckTop, &SettingsState::showGMeter, &UiText::showGMeter},
    {kMenuSeparateCheckTop, &SettingsState::gMeterSeparate, &UiText::gMeterSeparate},
};
static_assert(static_cast<size_t>(MenuCheck::SeparateG) == kMenuCheckCount - 1,
    "one menu check descriptor per check, laid out in check order");

constexpr const MenuCheckSpec& CheckSpec(MenuCheck check) { return kMenuChecks[static_cast<size_t>(check)]; }

constexpr int FieldIndex(MenuField field) { return static_cast<int>(field); }
constexpr MenuField FieldAt(int index) { return static_cast<MenuField>(index); }
constexpr MenuCheck CheckAt(int index) { return static_cast<MenuCheck>(index); }

static_assert(FieldIndex(MenuField::GMeterDisplay) == kFieldCount - 1,
    "the g meter display field is laid out in its own row below the other fields");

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

const MenuFieldSpec& FieldSpec(MenuField field) { return kMenuFields[static_cast<size_t>(field)]; }

int MenuOptionCount(MenuField field) { return FieldSpec(field).optionCount; }
bool MenuFieldEnabled(const SettingsState& settings, MenuField field) { return FieldSpec(field).enabled(settings); }
const wchar_t* MenuFieldLabel(const UiText* text, MenuField field) { return text->*(FieldSpec(field).label); }
const wchar_t* MenuOptionText(const UiText* text, MenuField field, int option) {
    return FieldSpec(field).optionText(*text, option);
}
int MenuSelected(const SettingsState& settings, MenuField field) { return FieldSpec(field).selected(settings); }
bool MenuCheckValue(const SettingsState& settings, MenuCheck check) {
    return settings.*(CheckSpec(check).value);
}
const wchar_t* MenuCheckText(const SettingsState& settings, MenuCheck check) {
    return TextFor(settings)->*(CheckSpec(check).label);
}

constexpr RECT MenuCloseRect() { return {kOpacityMenuWidth - 64, 14, kOpacityMenuWidth - 20, 58}; }

constexpr RECT MenuSliderRect() { return {kMenuPad, 116, kMenuPad + kMenuColumnWidth, 148}; }

constexpr RECT MenuCheckRect(MenuCheck check) {
    const int top = CheckSpec(check).top;
    return {kMenuRightX, top, kMenuRightX + kMenuColumnWidth, top + kMenuCheckStep};
}

constexpr RECT MenuDoneRect() {
    return {kOpacityMenuWidth - kMenuPad - 120, kMenuFooterTop + 14, kOpacityMenuWidth - kMenuPad, kMenuFooterTop + 58};
}

constexpr RECT MenuFieldRect(MenuField field) {
    if (field == MenuField::GMeterDisplay)
        return {kMenuRightX, kMenuGMeterDisplayTop, kMenuRightX + kMenuColumnWidth, kMenuGMeterDisplayTop + kMenuFieldHeight};
    const int top = kMenuFirstFieldTop + kMenuFieldStep * FieldIndex(field);
    return {kMenuPad, top, kMenuPad + kMenuColumnWidth, top + kMenuFieldHeight};
}

RECT MenuListRect(MenuField field) {
    const RECT box = MenuFieldRect(field);
    return {box.left, box.bottom + 6, box.right, box.bottom + 6 + 12 + MenuOptionCount(field) * kMenuOptionStep - 2};
}

RECT MenuOptionRect(MenuField field, int option) {
    const RECT list = MenuListRect(field);
    const int top = list.top + 6 + option * kMenuOptionStep;
    return {list.left + 6, top, list.right - 6, top + kMenuOptionStep - 2};
}

constexpr RECT MenuBadgeRect() { return {kOpacityMenuWidth - 76 - 96, 24, kOpacityMenuWidth - 76, 48}; }

int TransparencyAt(int x) {
    const RECT slider = MenuSliderRect();
    const double trackL = slider.left + 10.0, trackR = slider.right - 10.0;
    return std::clamp(static_cast<int>(std::lround((x - trackL) / (trackR - trackL) * kMaxTransparency)),
        0, kMaxTransparency);
}

bool MenuTargetActionable(const SettingsState& settings, const MenuTarget& target) {
    switch (target.kind) {
    case MenuTargetKind::Field:
    case MenuTargetKind::List:
    case MenuTargetKind::Option:
        return MenuFieldEnabled(settings, target.field);
    default:
        return true;
    }
}

MenuTarget HitTarget(const SettingsState& settings, const std::optional<MenuField>& open, int x, int y) {
    if (open.has_value() && MenuTargetActionable(settings, MenuTarget::List(*open)) &&
        InRect(MenuListRect(*open), x, y)) {
        for (int option = 0; option < MenuOptionCount(*open); ++option)
            if (InRect(MenuOptionRect(*open, option), x, y)) return MenuTarget::Option(*open, option);
        return MenuTarget::List(*open);
    }
    if (InRect(MenuCloseRect(), x, y)) return MenuTarget::Close();
    if (InRect(MenuSliderRect(), x, y)) return MenuTarget::Slider(TransparencyAt(x));
    for (int index = 0; index < kFieldCount; ++index) {
        const MenuField field = FieldAt(index);
        if (InRect(MenuFieldRect(field), x, y)) return MenuTarget::Field(field);
    }
    for (int index = 0; index < kMenuCheckCount; ++index) {
        const MenuCheck check = CheckAt(index);
        if (InRect(MenuCheckRect(check), x, y)) return MenuTarget::Check(check);
    }
    if (InRect(MenuDoneRect(), x, y)) return MenuTarget::Done();
    return MenuTarget::None();
}

OverlayEffect ApplyOption(SettingsState& settings, MenuField field, int option) {
    return FieldSpec(field).apply(settings, option);
}

bool SameHighlight(const MenuTarget& a, const MenuTarget& b) {
    if (a.kind != b.kind) return false;
    if (a.kind == MenuTargetKind::Slider) return true;
    return a.field == b.field && a.check == b.check && a.option == b.option;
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

void MenuLabel(HDC dc, HFONT font, const wchar_t* locale, const wchar_t* text, RECT r, Rgb color = kMenuMuted) {
    const int previous = SetTextCharacterExtra(dc, 1);
    DrawTextIn(dc, font, Ref(color), MenuUpper(locale, text).c_str(), r, DT_LEFT | DT_END_ELLIPSIS);
    SetTextCharacterExtra(dc, previous);
}

}

PedalInput DemoPedalInput() {
    return PedalInput{std::nullopt, 0.28f};
}

struct SettingsMenu::Fonts {
    HFONT menuTitle = MakeFont(20, true);
    HFONT menuLabel = MakeFont(16, false);
    HFONT menuValue = MakeFont(16, true);
    HFONT menuSmall = MakeFont(13, true);
    HFONT menuHint = MakeFont(14, false);

    Fonts() = default;
    Fonts(const Fonts&) = delete;
    Fonts& operator=(const Fonts&) = delete;
    Fonts(Fonts&&) = delete;
    Fonts& operator=(Fonts&&) = delete;
    ~Fonts();
};

SettingsMenu::Fonts::~Fonts() {
    HFONT* all[] = {&menuTitle, &menuLabel, &menuValue, &menuSmall, &menuHint};
    for (HFONT* font : all)
        if (*font) DeleteObject(*font);
}

SettingsMenu::SettingsMenu(HINSTANCE module) : previewCompositor(module), fonts(std::make_unique<Fonts>()) {}

SettingsMenu::~SettingsMenu() = default;

void SettingsMenu::ResetForOpen() {
    openField.reset();
    hotTarget = MenuTarget::None();
}

bool SettingsMenu::InCaptionRegion(int x, int y) const {
    return y < kMenuHeaderHeight && !openField.has_value() && !InRect(MenuCloseRect(), x, y);
}

MenuTarget SettingsMenu::TargetAt(const SettingsState& settings, int x, int y) const {
    if (sliding) return MenuTarget::Slider(TransparencyAt(x));
    const MenuTarget target = HitTarget(settings, openField, x, y);
    return MenuTargetActionable(settings, target) ? target : MenuTarget::None();
}

MenuAction SettingsMenu::OnPointerMove(SettingsState& settings, MenuTarget target) {
    MenuAction action;
    if (!MenuTargetActionable(settings, target)) target = MenuTarget::None();
    if (sliding && target.kind == MenuTargetKind::Slider && target.transparency != settings.transparency) {
        settings.transparency = target.transparency;
        action.applyLiveTransparency = true;
        action.repaint = true;
    }
    if (!SameHighlight(target, hotTarget)) {
        hotTarget = target;
        action.repaint = true;
    }
    return action;
}

MenuAction SettingsMenu::OnPointerLeave(SettingsState&) {
    MenuAction action;
    tracking = false;
    if (hotTarget.kind != MenuTargetKind::None && !sliding) {
        hotTarget = MenuTarget::None();
        action.repaint = true;
    }
    return action;
}

MenuAction SettingsMenu::OnPointerDown(SettingsState& settings, MenuTarget target) {
    MenuAction action;
    if (!MenuTargetActionable(settings, target)) return action;
    if (openField.has_value() && MenuFieldEnabled(settings, *openField)) {
        const MenuField open = *openField;
        if (target.kind == MenuTargetKind::List) return action;
        if (target.kind == MenuTargetKind::Option) {
            if (target.field != open) return action;
            openField.reset();
            action.overlay = ApplyOption(settings, open, target.option);
            action.commitSettings = true;
            action.repaint = true;
            return action;
        }
        openField.reset();
        if (target.kind == MenuTargetKind::Field && target.field != open) openField = target.field;
        action.repaint = true;
        return action;
    }
    switch (target.kind) {
    case MenuTargetKind::Close:
    case MenuTargetKind::Done:
        action.closeRequested = true;
        break;
    case MenuTargetKind::Slider:
        sliding = true;
        action.captureMouse = true;
        if (target.transparency != settings.transparency) {
            settings.transparency = target.transparency;
            action.applyLiveTransparency = true;
        }
        break;
    case MenuTargetKind::Field:
        openField = target.field;
        break;
    case MenuTargetKind::Check: {
        bool& flag = settings.*(CheckSpec(target.check).value);
        flag = !flag;
        if (!settings.showGMeter && openField == MenuField::GMeterDisplay) openField.reset();
        action.overlay = OverlayEffect::RelayoutAndRaise;
        action.commitSettings = true;
        break;
    }
    case MenuTargetKind::None:
        break;
    case MenuTargetKind::List:
    case MenuTargetKind::Option:
        return action;
    }
    action.repaint = true;
    return action;
}

MenuAction SettingsMenu::OnPointerUp(SettingsState&) {
    MenuAction action;
    if (!sliding) return action;
    sliding = false;
    action.releaseMouse = true;
    action.commitSettings = true;
    action.repaint = true;
    return action;
}

MenuAction SettingsMenu::OnCaptureLost(SettingsState&) {
    MenuAction action;
    if (!sliding) return action;
    sliding = false;
    action.commitSettings = true;
    return action;
}

MenuAction SettingsMenu::OnCancel(SettingsState&) {
    MenuAction action;
    if (openField.has_value()) openField.reset();
    else action.closeRequested = true;
    action.repaint = true;
    return action;
}

MenuAction SettingsMenu::OnDeactivate(SettingsState&) {
    MenuAction action;
    if (!openField.has_value()) return action;
    openField.reset();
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
    if (hotTarget.kind == MenuTargetKind::Close) MenuFill(target, close, 8, kMenuHover);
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
    const double thumbR = sliding || hotTarget.kind == MenuTargetKind::Slider ? 10.5 : 9.0;
    FillShape(target, thumbX - thumbR - 1, trackY - thumbR - 1, thumbX + thumbR + 1, trackY + thumbR + 1,
        [=](double px, double py) { return SdCircle(px, py, thumbX, trackY, thumbR); }, Solid(kMenuYellow));
    FillShape(target, thumbX - 4, trackY - 4, thumbX + 4, trackY + 4,
        [=](double px, double py) { return SdCircle(px, py, thumbX, trackY, 3.0); }, Solid(kMenuInk));

    for (int index = 0; index < kFieldCount; ++index) {
        const MenuField field = FieldAt(index);
        const RECT box = MenuFieldRect(field);
        const bool enabled = MenuFieldEnabled(settings, field);
        const bool open = enabled && openField == field;
        const bool hot = hotTarget.kind == MenuTargetKind::Field && hotTarget.field == field;
        const Rgb border = !enabled ? kMenuLine : (open || hot ? kMenuYellow : kMenuBorder);
        const Rgb chevron = enabled ? kMenuYellow : Mix(kMenuMuted, kMenuGround, 0.5);
        MenuBox(target, box, 10, border, kMenuField);
        MenuChevron(target, box.right - 22.0, (static_cast<double>(box.top) + box.bottom) / 2.0, open, chevron);
    }

    for (int index = 0; index < kMenuCheckCount; ++index) {
        const MenuCheck check = CheckAt(index);
        const RECT row = MenuCheckRect(check);
        const int top = (row.top + row.bottom) / 2 - 10;
        const RECT box{row.left, top, row.left + 20, top + 20};
        const bool hot = hotTarget.kind == MenuTargetKind::Check && hotTarget.check == check;
        if (MenuCheckValue(settings, check)) {
            MenuFill(target, box, 4, hot ? kMenuYellowHot : kMenuYellow);
            MenuTick(target, box.left + 4.0, box.top + 4.0, 12.0, kMenuInk);
        } else {
            MenuBox(target, box, 4, hot ? kMenuYellow : kMenuMuted, kMenuField);
        }
    }

    const RECT previewBox{kMenuRightX, kMenuTileTop, kMenuRightX + kMenuColumnWidth, kMenuTileBottom};
    const Rgb previewFill = PaletteFor(settings).light ? Rgb{228, 232, 238} : kMenuField;
    MenuBox(target, previewBox, 10, kMenuLine, previewFill);

    MenuFill(target, 0, kMenuFooterTop, W, kMenuFooterTop + 1.0, 0, kMenuLine);
    const RECT done = MenuDoneRect();
    MenuFill(target, done, 10, hotTarget.kind == MenuTargetKind::Done ? kMenuYellowHot : kMenuYellow);
    GdiFlush();

    MainPanelRequest previewReq = BaseMainPanelRequest(snapshot, settings);
    previewReq.gForce = gForce.available ? gForce : DemoGForceReading();
    if (!snapshot.effectiveThrottle.has_value() && !snapshot.effectiveBrake.has_value())
        previewReq.pedals = DemoPedalInput();
    const PanelFrames previewFrames = previewCompositor.Render(previewReq);
    const int panelX = previewBox.left + (kMenuColumnWidth - previewFrames.PanelWidth()) / 2;
    const int panelY = previewBox.top + ((kMenuTileBottom - kMenuTileTop) - previewFrames.PanelHeight()) / 2;
    const RECT previewClip{previewBox.left + 2, previewBox.top + 2, previewBox.right - 2, previewBox.bottom - 2};
    previewFrames.BlitPreview(target.pixels, target.width, target.height, panelX, panelY, previewClip);

    DrawTextIn(dc, fonts->menuTitle, Ref(kMenuText), MenuUpper(locale, text->settingsTitle).c_str(),
        RECT{kMenuPad + 22, 14, badge.left - 12, 38}, DT_LEFT | DT_END_ELLIPSIS);
    DrawTextIn(dc, fonts->menuHint, Ref(kMenuMuted), kVersionTitle, RECT{kMenuPad + 22, 38, badge.left - 12, 58}, DT_LEFT | DT_END_ELLIPSIS);
    DrawTextIn(dc, fonts->menuSmall, Ref(kMenuYellow), L"CTRL+F12", badge, DT_CENTER);

    MenuLabel(dc, fonts->menuSmall, locale, text->transparencyTitle, RECT{kMenuPad, 88, kMenuPad + kMenuColumnWidth - 80, 112});
    wchar_t amount[16]{};
    _snwprintf_s(amount, _countof(amount), _TRUNCATE, L"%d %%", settings.transparency);
    DrawTextIn(dc, fonts->menuTitle, Ref(kMenuYellow), amount, RECT{kMenuPad + kMenuColumnWidth - 80, 86, kMenuPad + kMenuColumnWidth, 114}, DT_RIGHT);

    for (int index = 0; index < kFieldCount; ++index) {
        const MenuField field = FieldAt(index);
        const RECT box = MenuFieldRect(field);
        const bool enabled = MenuFieldEnabled(settings, field);
        const Rgb labelColor = enabled ? kMenuMuted : Mix(kMenuMuted, kMenuGround, 0.5);
        const Rgb valueColor = enabled ? kMenuText : Mix(kMenuMuted, kMenuGround, 0.5);
        MenuLabel(dc, fonts->menuSmall, locale, MenuFieldLabel(text, field), RECT{box.left, box.top - 26, box.right, box.top - 6}, labelColor);
        DrawTextIn(dc, fonts->menuLabel, Ref(valueColor), MenuOptionText(text, field, MenuSelected(settings, field)),
            RECT{box.left + 16, box.top, box.right - 40, box.bottom}, DT_LEFT | DT_END_ELLIPSIS);
    }

    MenuLabel(dc, fonts->menuSmall, locale, text->showTitle, RECT{kMenuRightX, kMenuShowLabelY, kMenuRightX + kMenuColumnWidth, kMenuShowLabelY + 24});
    MenuLabel(dc, fonts->menuSmall, locale, text->separateTitle, RECT{kMenuRightX, kMenuSeparateLabelY, kMenuRightX + kMenuColumnWidth, kMenuSeparateLabelY + 24});
    MenuLabel(dc, fonts->menuSmall, locale, text->preview, RECT{kMenuRightX, kMenuPreviewLabelY, kMenuRightX + kMenuColumnWidth, kMenuPreviewLabelY + 22});
    for (int index = 0; index < kMenuCheckCount; ++index) {
        const MenuCheck check = CheckAt(index);
        const RECT row = MenuCheckRect(check);
        DrawTextIn(dc, fonts->menuLabel, Ref(kMenuText), MenuCheckText(settings, check), RECT{row.left + 32, row.top, row.right, row.bottom},
            DT_LEFT | DT_END_ELLIPSIS);
    }

    DrawTextIn(dc, fonts->menuHint, Ref(kMenuMuted), text->moveHint, RECT{kMenuPad, kMenuFooterTop + 14, done.left - 16, kMenuFooterTop + 58},
        DT_LEFT | DT_END_ELLIPSIS);
    {
        const int previous = SetTextCharacterExtra(dc, 1);
        DrawTextIn(dc, fonts->menuValue, Ref(kMenuInk), MenuUpper(locale, text->done).c_str(), done, DT_CENTER);
        SetTextCharacterExtra(dc, previous);
    }

    if (openField.has_value() && MenuFieldEnabled(settings, *openField)) {
        const MenuField open = *openField;
        GdiFlush();
        const RECT list = MenuListRect(open);
        FillShape(target, list.left - 14.0, list.top - 8.0, list.right + 14.0, list.bottom + 22.0,
            [=](double px, double py) { return SdRoundRect(px, py, list.left, list.top + 4.0, list.right, list.bottom + 4.0, 10); },
            Solid(kMenuInk), 0.6, 12.0);
        MenuBox(target, list, 10, kMenuYellow, kMenuField);
        const int selected = MenuSelected(settings, open);
        for (int option = 0; option < MenuOptionCount(open); ++option) {
            const RECT o = MenuOptionRect(open, option);
            const bool hot = hotTarget.kind == MenuTargetKind::Option && hotTarget.field == open &&
                hotTarget.option == option;
            if (option == selected) {
                MenuFill(target, o, 7, kMenuYellow);
                MenuTick(target, o.right - 26.0, (static_cast<double>(o.top) + o.bottom) / 2.0 - 6.0, 12.0, kMenuInk);
            } else if (hot) {
                MenuFill(target, o, 7, kMenuHover);
            }
        }
        GdiFlush();
        for (int option = 0; option < MenuOptionCount(open); ++option) {
            const RECT o = MenuOptionRect(open, option);
            DrawTextIn(dc, option == selected ? fonts->menuValue : fonts->menuLabel,
                Ref(option == selected ? kMenuInk : kMenuText), MenuOptionText(text, open, option),
                RECT{o.left + 12, o.top, o.right - 36, o.bottom}, DT_LEFT | DT_END_ELLIPSIS);
        }
    }
    GdiFlush();
    return MenuView(canvas.Pixels(), W, H, canvas.Dc());
}
