#include "TestFixtures.h"

namespace {

struct SettingsMenuFixture {
    SettingsMenu menu{nullptr};
    SettingsState settings;
    TelemetrySnapshot snapshot;
    GForceReading reading;

    SettingsMenuFixture() { snapshot.speedLimitMps = 25.0f; }

    MenuView Render() { return menu.Render(settings, snapshot, reading); }

    std::vector<uint32_t> RenderedPixels() {
        const MenuView view = Render();
        if (!view.Valid()) return {};
        return std::vector<uint32_t>(view.Pixels(),
            view.Pixels() + static_cast<size_t>(view.Width()) * view.Height());
    }

    MenuAction Click(MenuTarget target) { return menu.OnPointerDown(settings, target); }
    MenuAction Hover(MenuTarget target) { return menu.OnPointerMove(settings, target); }
    MenuAction ClickField(MenuField field) { return Click(MenuTarget::Field(field)); }
    MenuAction ClickOption(MenuField field, int option) { return Click(MenuTarget::Option(field, option)); }
    MenuAction ClickCheck(MenuCheck check) { return Click(MenuTarget::Check(check)); }
    MenuAction ClickSlider(int transparency) { return Click(MenuTarget::Slider(transparency)); }
};

}

TEST_CASE("the rendered menu changes with theme, visibility, separation and units") {
    SettingsMenuFixture fixture;
    REQUIRE_FALSE(fixture.RenderedPixels().empty());
    const std::vector<uint32_t> dark = fixture.RenderedPixels();

    fixture.settings.lightTheme = true;
    const std::vector<uint32_t> light = fixture.RenderedPixels();
    CHECK(DeltaFrom(dark, light) > 0);
    fixture.settings.lightTheme = false;

    fixture.settings.gMeterSeparate = true;
    const std::vector<uint32_t> separated = fixture.RenderedPixels();
    CHECK(DeltaFrom(dark, separated) > 0);
    fixture.settings.gMeterSeparate = false;

    fixture.settings.showGMeter = false;
    const std::vector<uint32_t> hidden = fixture.RenderedPixels();
    CHECK(DeltaFrom(dark, hidden) > 0);
    fixture.settings.showGMeter = true;

    fixture.settings.useMph = true;
    const std::vector<uint32_t> mph = fixture.RenderedPixels();
    CHECK(DeltaFrom(dark, mph) > 0);
    fixture.settings.useMph = false;

    fixture.settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    const std::vector<uint32_t> ms2 = fixture.RenderedPixels();
    CHECK(DeltaFrom(dark, ms2) > 0);
    fixture.settings.accelerationUnit = AccelerationUnit::G;

    fixture.settings.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    const std::vector<uint32_t> detailed = fixture.RenderedPixels();
    CHECK(DeltaFrom(dark, detailed) > 0);

    bool previewHasCyan = false;
    bool previewHasPurple = false;
    for (const uint32_t p : detailed) {
        if (IsCyanPixel(p)) previewHasCyan = true;
        if (IsPurplePixel(p)) previewHasPurple = true;
    }
    CHECK(previewHasCyan);
    CHECK(previewHasPurple);

    CHECK(fixture.RenderedPixels() == detailed);
}

TEST_CASE("every language renders its own field labels and option text") {
    SettingsMenuFixture fixture;
    std::vector<std::vector<uint32_t>> renders;
    for (int language = 0; language < kLanguageCount; ++language) {
        fixture.settings.language = language;
        const std::vector<uint32_t> pixels = fixture.RenderedPixels();
        REQUIRE_FALSE(pixels.empty());
        for (const std::vector<uint32_t>& earlier : renders) CHECK(DeltaFrom(earlier, pixels) > 0);
        renders.push_back(pixels);
    }
}

TEST_CASE("the g meter display field renders each of its three values distinctly") {
    SettingsMenuFixture fixture;

    using Mode = GMeterDisplayMode;
    fixture.settings.gMeterDisplayMode = Mode::Classic;
    const std::vector<uint32_t> classic = fixture.RenderedPixels();
    fixture.settings.gMeterDisplayMode = Mode::Compact;
    const std::vector<uint32_t> compact = fixture.RenderedPixels();
    fixture.settings.gMeterDisplayMode = Mode::Detailed;
    const std::vector<uint32_t> detailed = fixture.RenderedPixels();

    CHECK(DeltaFrom(classic, compact) > 0);
    CHECK(DeltaFrom(compact, detailed) > 0);
    CHECK(DeltaFrom(classic, detailed) > 0);
}

TEST_CASE("clicking a field opens its dropdown without committing settings") {
    SettingsMenuFixture fixture;
    const std::vector<uint32_t> closed = fixture.RenderedPixels();

    const MenuAction action = fixture.ClickField(MenuField::Theme);

    CHECK(action.repaint);
    CHECK_FALSE(action.commitSettings);
    CHECK_FALSE(action.closeRequested);
    CHECK_FALSE(action.captureMouse);
    CHECK_FALSE(action.releaseMouse);
    CHECK_FALSE(action.applyLiveTransparency);
    CHECK(action.overlay == OverlayEffect::None);
    CHECK(DeltaFrom(closed, fixture.RenderedPixels()) > 0);
}

TEST_CASE("clicking outside an open dropdown collapses it without closing the menu") {
    SettingsMenuFixture fixture;
    const std::vector<uint32_t> idle = fixture.RenderedPixels();

    fixture.ClickField(MenuField::Theme);
    CHECK(DeltaFrom(idle, fixture.RenderedPixels()) > 0);

    const MenuAction outside = fixture.Click(MenuTarget::None());

    CHECK(outside.repaint);
    CHECK_FALSE(outside.closeRequested);
    CHECK_FALSE(outside.commitSettings);
    CHECK(fixture.RenderedPixels() == idle);
    CHECK_FALSE(fixture.settings.lightTheme);
}

TEST_CASE("clicking a second field replaces the open dropdown") {
    SettingsMenuFixture fixture;
    const std::vector<uint32_t> closed = fixture.RenderedPixels();

    fixture.ClickField(MenuField::Theme);
    const std::vector<uint32_t> themeOpen = fixture.RenderedPixels();

    const MenuAction switched = fixture.ClickField(MenuField::SpeedUnits);

    CHECK(switched.repaint);
    CHECK_FALSE(switched.commitSettings);
    const std::vector<uint32_t> unitsOpen = fixture.RenderedPixels();
    CHECK(DeltaFrom(themeOpen, unitsOpen) > 0);
    CHECK(DeltaFrom(closed, unitsOpen) > 0);
}

TEST_CASE("clicking inside an open list but not on an option keeps it open") {
    SettingsMenuFixture fixture;
    fixture.ClickField(MenuField::Theme);

    const MenuAction inside = fixture.Click(MenuTarget::List(MenuField::Theme));

    CHECK_FALSE(inside.repaint);
    CHECK_FALSE(inside.commitSettings);
    CHECK_FALSE(inside.closeRequested);

    const MenuAction option = fixture.ClickOption(MenuField::Theme, 1);
    CHECK(fixture.settings.lightTheme);
    CHECK(option.commitSettings);
}

TEST_CASE("selecting a dropdown option applies it, commits, and keeps the menu open") {
    SettingsMenuFixture fixture;
    fixture.settings.lightTheme = false;

    fixture.ClickField(MenuField::Theme);
    const MenuAction action = fixture.ClickOption(MenuField::Theme, 1);

    CHECK(fixture.settings.lightTheme);
    CHECK(action.commitSettings);
    CHECK(action.repaint);
    CHECK(action.overlay == OverlayEffect::Repaint);
    CHECK_FALSE(action.applyLiveTransparency);
    CHECK_FALSE(action.closeRequested);

    const std::vector<uint32_t> light = fixture.RenderedPixels();
    fixture.menu.ResetForOpen();
    fixture.settings.lightTheme = false;
    const std::vector<uint32_t> dark = fixture.RenderedPixels();
    CHECK(DeltaFrom(light, dark) > 0);
}

TEST_CASE("selecting a language option repaints through a retitle and commits settings") {
    SettingsMenuFixture fixture;

    fixture.ClickField(MenuField::Language);
    const MenuAction action = fixture.ClickOption(MenuField::Language, 2);

    CHECK(fixture.settings.language == 2);
    CHECK(action.overlay == OverlayEffect::RetitleAndRepaint);
    CHECK(action.commitSettings);
}

TEST_CASE("selecting a g meter display option relayouts the overlays") {
    SettingsMenuFixture fixture;

    const MenuAction opened = fixture.ClickField(MenuField::GMeterDisplay);
    CHECK(opened.repaint);
    const MenuAction action = fixture.ClickOption(MenuField::GMeterDisplay, 2);

    CHECK(fixture.settings.gMeterDisplayMode == GMeterDisplayMode::Detailed);
    CHECK(action.overlay == OverlayEffect::Relayout);
    CHECK(action.commitSettings);
}

TEST_CASE("selecting a speed unit option repaints the overlays") {
    SettingsMenuFixture fixture;

    fixture.ClickField(MenuField::SpeedUnits);
    const MenuAction action = fixture.ClickOption(MenuField::SpeedUnits, 1);

    CHECK(fixture.settings.useMph);
    CHECK(action.overlay == OverlayEffect::Repaint);
    CHECK(action.commitSettings);
}

TEST_CASE("selecting an acceleration unit option repaints the overlays") {
    SettingsMenuFixture fixture;

    fixture.ClickField(MenuField::AccelerationUnits);
    const MenuAction action = fixture.ClickOption(MenuField::AccelerationUnits, 1);

    CHECK(fixture.settings.accelerationUnit == AccelerationUnit::MetersPerSecondSquared);
    CHECK(action.overlay == OverlayEffect::Repaint);
    CHECK(action.commitSettings);
}

TEST_CASE("an option whose field is not the open field does nothing") {
    SettingsMenuFixture fixture;

    fixture.ClickField(MenuField::Theme);
    const MenuAction action = fixture.ClickOption(MenuField::SpeedUnits, 1);

    CHECK_FALSE(action.repaint);
    CHECK_FALSE(action.commitSettings);
    CHECK_FALSE(fixture.settings.useMph);
    CHECK_FALSE(fixture.settings.lightTheme);
}

TEST_CASE("an option with no list open does nothing") {
    SettingsMenuFixture fixture;

    const MenuAction action = fixture.ClickOption(MenuField::Theme, 1);

    CHECK_FALSE(action.repaint);
    CHECK_FALSE(action.commitSettings);
    CHECK_FALSE(fixture.settings.lightTheme);
}

TEST_CASE("a field disabled by another setting is never hot and never activates") {
    SettingsMenuFixture fixture;
    fixture.settings.showGMeter = false;
    const std::vector<uint32_t> idle = fixture.RenderedPixels();

    const MenuAction other = fixture.Hover(MenuTarget::Field(MenuField::Language));
    CHECK(other.repaint);
    CHECK(DeltaFrom(idle, fixture.RenderedPixels()) > 0);

    const MenuAction disabled = fixture.Hover(MenuTarget::Field(MenuField::GMeterDisplay));
    CHECK(disabled.repaint);
    CHECK(fixture.RenderedPixels() == idle);

    const MenuAction click = fixture.ClickField(MenuField::GMeterDisplay);
    CHECK_FALSE(click.repaint);
    CHECK_FALSE(click.commitSettings);
    CHECK_FALSE(click.closeRequested);

    const MenuAction option = fixture.ClickOption(MenuField::GMeterDisplay, 2);
    CHECK_FALSE(option.commitSettings);
    CHECK(fixture.settings.gMeterDisplayMode == GMeterDisplayMode::Classic);

    int displayHits = 0;
    for (int y = 0; y < kOpacityMenuHeight; ++y)
        for (int x = 0; x < kOpacityMenuWidth; ++x) {
            const MenuTarget target = fixture.menu.TargetAt(fixture.settings, x, y);
            if (target.kind == MenuTargetKind::Field && target.field == MenuField::GMeterDisplay) ++displayHits;
        }
    CHECK(displayHits == 0);
}

TEST_CASE("toggling the show check hides the g meter, relayouts and raises the menu") {
    SettingsMenuFixture fixture;

    const MenuAction action = fixture.ClickCheck(MenuCheck::ShowG);

    CHECK_FALSE(fixture.settings.showGMeter);
    CHECK(action.commitSettings);
    CHECK(action.overlay == OverlayEffect::RelayoutAndRaise);
    CHECK(action.repaint);
    CHECK_FALSE(action.closeRequested);
}

TEST_CASE("toggling the separation check relayouts and raises the menu") {
    SettingsMenuFixture fixture;

    const MenuAction action = fixture.ClickCheck(MenuCheck::SeparateG);

    CHECK(fixture.settings.gMeterSeparate);
    CHECK(action.commitSettings);
    CHECK(action.overlay == OverlayEffect::RelayoutAndRaise);
    CHECK(action.repaint);
    CHECK_FALSE(action.closeRequested);
}

TEST_CASE("hovering a field makes it hot and leaving it returns the idle frame") {
    SettingsMenuFixture fixture;
    const std::vector<uint32_t> idle = fixture.RenderedPixels();

    const MenuAction hover = fixture.Hover(MenuTarget::Field(MenuField::Language));
    CHECK(hover.repaint);
    CHECK(DeltaFrom(idle, fixture.RenderedPixels()) > 0);

    const MenuAction again = fixture.Hover(MenuTarget::Field(MenuField::Language));
    CHECK_FALSE(again.repaint);

    const MenuAction away = fixture.Hover(MenuTarget::None());
    CHECK(away.repaint);
    CHECK(fixture.RenderedPixels() == idle);
}

TEST_CASE("the close and done controls request that the menu closes") {
    SettingsMenuFixture fixture;

    CHECK(fixture.Click(MenuTarget::Close()).closeRequested);
    CHECK(fixture.Click(MenuTarget::Done()).closeRequested);
}

TEST_CASE("cancelling collapses an open dropdown before it closes the menu") {
    SettingsMenuFixture fixture;

    fixture.ClickField(MenuField::SpeedUnits);
    const std::vector<uint32_t> open = fixture.RenderedPixels();

    const MenuAction collapsed = fixture.menu.OnCancel(fixture.settings);
    CHECK(collapsed.repaint);
    CHECK_FALSE(collapsed.closeRequested);
    const std::vector<uint32_t> closed = fixture.RenderedPixels();
    CHECK(DeltaFrom(open, closed) > 0);

    const MenuAction closedMenu = fixture.menu.OnCancel(fixture.settings);
    CHECK(closedMenu.closeRequested);
    CHECK(closedMenu.repaint);
}

TEST_CASE("deactivation closes an open dropdown") {
    SettingsMenuFixture fixture;

    fixture.ClickField(MenuField::AccelerationUnits);
    const std::vector<uint32_t> open = fixture.RenderedPixels();

    const MenuAction action = fixture.menu.OnDeactivate(fixture.settings);
    CHECK(action.repaint);

    const MenuAction idle = fixture.menu.OnDeactivate(fixture.settings);
    CHECK_FALSE(idle.repaint);

    const std::vector<uint32_t> closed = fixture.RenderedPixels();
    CHECK(DeltaFrom(open, closed) > 0);
}

TEST_CASE("the pointer leaving clears the hot target") {
    SettingsMenuFixture fixture;
    const std::vector<uint32_t> idle = fixture.RenderedPixels();

    const MenuAction hover = fixture.Hover(MenuTarget::Done());
    CHECK(hover.repaint);
    CHECK(DeltaFrom(idle, fixture.RenderedPixels()) > 0);

    const MenuAction leave = fixture.menu.OnPointerLeave(fixture.settings);
    CHECK_FALSE(fixture.menu.Tracking());
    CHECK(leave.repaint);
    CHECK(fixture.RenderedPixels() == idle);

    const MenuAction second = fixture.menu.OnPointerLeave(fixture.settings);
    CHECK_FALSE(second.repaint);
}

TEST_CASE("dragging the slider previews transparency live and commits only on release") {
    SettingsMenuFixture fixture;
    fixture.settings.transparency = 40;

    const MenuAction down = fixture.ClickSlider(0);

    CHECK(down.captureMouse);
    CHECK(down.applyLiveTransparency);
    CHECK_FALSE(down.commitSettings);
    CHECK(down.overlay == OverlayEffect::None);
    CHECK(fixture.settings.transparency == 0);

    const MenuAction unchanged = fixture.ClickSlider(0);
    CHECK_FALSE(unchanged.applyLiveTransparency);

    const MenuAction move = fixture.Hover(MenuTarget::Slider(kMaxTransparency));
    CHECK(move.applyLiveTransparency);
    CHECK(move.repaint);
    CHECK_FALSE(move.commitSettings);
    CHECK(fixture.settings.transparency == kMaxTransparency);

    const MenuAction up = fixture.menu.OnPointerUp(fixture.settings);
    CHECK(up.commitSettings);
    CHECK(up.releaseMouse);
    CHECK(up.repaint);
    CHECK_FALSE(up.applyLiveTransparency);
    CHECK(up.overlay == OverlayEffect::None);
    CHECK(fixture.settings.transparency == kMaxTransparency);
}

TEST_CASE("a slider drag keeps the slider hot until the pointer is released") {
    SettingsMenuFixture fixture;

    fixture.ClickSlider(0);
    const MenuAction move = fixture.Hover(MenuTarget::Slider(0));
    CHECK(move.repaint);
    const std::vector<uint32_t> dragging = fixture.RenderedPixels();

    const MenuAction away = fixture.Hover(MenuTarget::Slider(0));
    CHECK_FALSE(away.repaint);

    fixture.menu.OnPointerUp(fixture.settings);
    const MenuAction released = fixture.Hover(MenuTarget::None());
    CHECK(released.repaint);
    CHECK(DeltaFrom(dragging, fixture.RenderedPixels()) > 0);
}

TEST_CASE("hovering along the slider keeps one highlight and leaves the value alone") {
    SettingsMenuFixture fixture;

    const MenuAction enter = fixture.Hover(MenuTarget::Slider(0));
    CHECK(enter.repaint);

    const MenuAction across = fixture.Hover(MenuTarget::Slider(kMaxTransparency));
    CHECK_FALSE(across.repaint);
    CHECK_FALSE(across.applyLiveTransparency);
    CHECK(fixture.settings.transparency == kDefaultTransparency);
}

TEST_CASE("while the slider is dragged every pointer position resolves to the slider") {
    SettingsMenuFixture fixture;

    fixture.ClickSlider(0);
    const MenuTarget topLeft = fixture.menu.TargetAt(fixture.settings, 0, 0);
    const MenuTarget bottomRight =
        fixture.menu.TargetAt(fixture.settings, kOpacityMenuWidth - 1, kOpacityMenuHeight - 1);

    CHECK(topLeft.kind == MenuTargetKind::Slider);
    CHECK(topLeft.transparency == 0);
    CHECK(bottomRight.kind == MenuTargetKind::Slider);
    CHECK(bottomRight.transparency == kMaxTransparency);
}

TEST_CASE("losing the capture during a slider drag commits the settings once") {
    SettingsMenuFixture fixture;

    fixture.ClickSlider(0);
    fixture.Hover(MenuTarget::Slider(kMaxTransparency));

    const MenuAction lost = fixture.menu.OnCaptureLost(fixture.settings);
    CHECK(lost.commitSettings);
    CHECK_FALSE(lost.releaseMouse);
    CHECK_FALSE(lost.repaint);

    const MenuAction release = fixture.menu.OnPointerUp(fixture.settings);
    CHECK_FALSE(release.commitSettings);
    CHECK_FALSE(release.releaseMouse);
}

TEST_CASE("the caption region covers the header except for the close control") {
    SettingsMenuFixture fixture;

    CHECK(fixture.menu.InCaptionRegion(0, 0));
    CHECK_FALSE(fixture.menu.InCaptionRegion(0, kOpacityMenuHeight - 1));

    int closeTargets = 0;
    int captionOverClose = 0;
    for (int y = 0; y < kOpacityMenuHeight; ++y)
        for (int x = 0; x < kOpacityMenuWidth; ++x) {
            if (fixture.menu.TargetAt(fixture.settings, x, y).kind != MenuTargetKind::Close) continue;
            ++closeTargets;
            if (fixture.menu.InCaptionRegion(x, y)) ++captionOverClose;
        }
    CHECK(closeTargets > 0);
    CHECK(captionOverClose == 0);

    fixture.ClickField(MenuField::Language);
    CHECK_FALSE(fixture.menu.InCaptionRegion(0, 0));
}

TEST_CASE("every field, check and control resolves from some pointer position") {
    SettingsMenuFixture fixture;
    bool fields[static_cast<size_t>(MenuField::GMeterDisplay) + 1]{};
    bool checks[static_cast<size_t>(MenuCheck::SeparateG) + 1]{};
    bool close = false;
    bool done = false;
    bool slider = false;

    for (int y = 0; y < kOpacityMenuHeight; ++y) {
        for (int x = 0; x < kOpacityMenuWidth; ++x) {
            const MenuTarget target = fixture.menu.TargetAt(fixture.settings, x, y);
            switch (target.kind) {
            case MenuTargetKind::Close: close = true; break;
            case MenuTargetKind::Done: done = true; break;
            case MenuTargetKind::Slider: slider = true; break;
            case MenuTargetKind::Field: fields[static_cast<size_t>(target.field)] = true; break;
            case MenuTargetKind::Check: checks[static_cast<size_t>(target.check)] = true; break;
            default: break;
            }
        }
    }

    CHECK(close);
    CHECK(done);
    CHECK(slider);
    for (const bool hit : fields) CHECK(hit);
    for (const bool hit : checks) CHECK(hit);
}

TEST_CASE("an open list resolves its own body and every option") {
    SettingsMenuFixture fixture;
    fixture.ClickField(MenuField::Theme);

    bool list = false;
    bool firstOption = false;
    bool secondOption = false;
    for (int y = 0; y < kOpacityMenuHeight; ++y) {
        for (int x = 0; x < kOpacityMenuWidth; ++x) {
            const MenuTarget target = fixture.menu.TargetAt(fixture.settings, x, y);
            if (target.field != MenuField::Theme) continue;
            if (target.kind == MenuTargetKind::List) list = true;
            if (target.kind != MenuTargetKind::Option) continue;
            if (target.option == 0) firstOption = true;
            if (target.option == 1) secondOption = true;
        }
    }

    CHECK(list);
    CHECK(firstOption);
    CHECK(secondOption);
}

TEST_CASE("reopening the menu clears the open dropdown and the hot target") {
    SettingsMenuFixture fixture;
    const std::vector<uint32_t> idle = fixture.RenderedPixels();

    fixture.ClickField(MenuField::Theme);
    fixture.Hover(MenuTarget::Done());
    const std::vector<uint32_t> before = fixture.RenderedPixels();
    CHECK(DeltaFrom(idle, before) > 0);

    fixture.menu.ResetForOpen();
    CHECK(fixture.RenderedPixels() == idle);
}
