#include "TestFixtures.h"

namespace {

struct SettingsMenuFixture {
    SettingsMenu menu{nullptr};
    SettingsState settings;
    TelemetrySnapshot snapshot;
    GForceReading reading = DemoGForceReading();

    SettingsMenuFixture() { snapshot.speedLimitMps = 25.0f; }

    MenuView Render() { return menu.Render(settings, snapshot, reading); }

    std::vector<uint32_t> RenderedPixels() {
        const MenuView view = Render();
        if (!view.Valid()) return {};
        return std::vector<uint32_t>(view.Pixels(),
            view.Pixels() + static_cast<size_t>(view.Width()) * view.Height());
    }

    MenuAction ClickField(int field) {
        const RECT box = MenuFieldRect(field);
        return menu.OnLButtonDown(settings, CenterX(box), CenterY(box));
    }

    MenuAction ClickOption(int field, int option) {
        const RECT box = MenuOptionRect(field, option);
        return menu.OnLButtonDown(settings, CenterX(box), CenterY(box));
    }

    MenuAction ClickCheck(int check) {
        const RECT box = MenuCheckRect(check);
        return menu.OnLButtonDown(settings, CenterX(box), CenterY(box));
    }

    MenuAction ClickControl(const RECT& box) { return menu.OnLButtonDown(settings, CenterX(box), CenterY(box)); }

    MenuAction ClickSlider(int x) { return menu.OnLButtonDown(settings, x, CenterY(MenuSliderRect())); }

    MenuAction MoveTo(int x, int y) { return menu.OnMouseMove(settings, x, y); }
};

}

TEST_CASE("settings preview reflects theme, visibility, separation, display mode, and units") {
    SettingsMenuFixture fixture;
    const RECT preview{kMenuRightX + 2, kMenuTileTop + 2, kMenuRightX + kMenuColumnWidth - 2, kMenuTileBottom - 2};

    auto capturePreview = [&]() {
        return RegionPixels(fixture.RenderedPixels(), kOpacityMenuWidth, preview);
    };

    const std::vector<uint32_t> base = capturePreview();

    fixture.settings.lightTheme = true;
    const std::vector<uint32_t> light = capturePreview();
    CHECK(light != base);

    fixture.settings.lightTheme = false;
    fixture.settings.gMeterDisplayMode = GMeterDisplayMode::Compact;
    const std::vector<uint32_t> compact = capturePreview();
    CHECK(compact != base);

    fixture.settings.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    const std::vector<uint32_t> detailed = capturePreview();
    CHECK(detailed != compact);
    CHECK(detailed != base);

    bool previewHasCyan = false;
    bool previewHasPurple = false;
    for (const uint32_t p : detailed) {
        if (IsCyanPixel(p)) previewHasCyan = true;
        if (IsPurplePixel(p)) previewHasPurple = true;
    }
    CHECK(previewHasCyan);
    CHECK(previewHasPurple);

    fixture.settings.gMeterSeparate = true;
    const std::vector<uint32_t> detailedSeparated = capturePreview();
    CHECK(detailedSeparated != detailed);

    fixture.settings.lightTheme = true;
    const std::vector<uint32_t> detailedLightSeparated = capturePreview();
    CHECK(detailedLightSeparated != detailedSeparated);

    fixture.settings.lightTheme = false;
    fixture.settings.gMeterSeparate = false;
    fixture.settings.gMeterDisplayMode = GMeterDisplayMode::Compact;
    fixture.settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    const std::vector<uint32_t> ms2 = capturePreview();
    CHECK(ms2 != compact);

    fixture.settings.useMph = true;
    const std::vector<uint32_t> mph = capturePreview();
    CHECK(mph != ms2);

    fixture.settings.gMeterSeparate = true;
    const std::vector<uint32_t> separated = capturePreview();
    CHECK(separated != mph);

    fixture.settings.showGMeter = false;
    const std::vector<uint32_t> hidden = capturePreview();
    CHECK(hidden != separated);
}

TEST_CASE("every language renders its own field labels and option text") {
    SettingsMenuFixture fixture;
    std::vector<std::vector<uint32_t>> renders;
    for (int language = 0; language < kLanguageCount; ++language) {
        fixture.settings.language = language;
        const std::vector<uint32_t> pixels = fixture.RenderedPixels();
        REQUIRE_FALSE(pixels.empty());
        for (const std::vector<uint32_t>& earlier : renders) CHECK(pixels != earlier);
        renders.push_back(pixels);
    }
}

TEST_CASE("the acceleration unit field renders a different value for each option") {
    SettingsMenuFixture fixture;
    const RECT field = MenuFieldRect(kFieldAccelerationUnits);
    const RECT valueBox{field.left + 16, field.top, field.right - 40, field.bottom};

    fixture.settings.accelerationUnit = AccelerationUnit::G;
    const std::vector<uint32_t> g = fixture.RenderedPixels();
    fixture.settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    const std::vector<uint32_t> ms2 = fixture.RenderedPixels();

    CHECK(DeltaFrom(RegionPixels(g, kOpacityMenuWidth, valueBox), RegionPixels(ms2, kOpacityMenuWidth, valueBox)) > 0);
}

TEST_CASE("the g meter display field renders three distinct values and disables while the g meter is hidden") {
    SettingsMenuFixture fixture;
    const RECT field = MenuFieldRect(kFieldGMeterDisplay);
    const RECT valueBox{field.left + 16, field.top, field.right - 40, field.bottom};

    std::vector<std::vector<uint32_t>> values;
    for (const GMeterDisplayMode mode : {GMeterDisplayMode::Classic, GMeterDisplayMode::Compact,
             GMeterDisplayMode::Detailed}) {
        fixture.settings.gMeterDisplayMode = mode;
        values.push_back(RegionPixels(fixture.RenderedPixels(), kOpacityMenuWidth, valueBox));
    }
    CHECK(DeltaFrom(values[0], values[1]) > 0);
    CHECK(DeltaFrom(values[1], values[2]) > 0);
    CHECK(DeltaFrom(values[0], values[2]) > 0);

    fixture.settings.gMeterDisplayMode = GMeterDisplayMode::Classic;
    const std::vector<uint32_t> enabled = fixture.RenderedPixels();
    fixture.settings.showGMeter = false;
    const std::vector<uint32_t> disabled = fixture.RenderedPixels();
    const RECT enabledField = MenuFieldRect(kFieldGMeterDisplay);
    CHECK(DeltaFrom(RegionPixels(enabled, kOpacityMenuWidth, enabledField),
        RegionPixels(disabled, kOpacityMenuWidth, enabledField)) > 0);
}

TEST_CASE("clicking a dropdown opens it without committing settings") {
    SettingsMenuFixture fixture;

    const MenuAction action = fixture.ClickField(kFieldTheme);

    CHECK(action.repaint);
    CHECK_FALSE(action.commitSettings);
    CHECK_FALSE(action.closeRequested);
    CHECK_FALSE(action.captureMouse);
    CHECK_FALSE(action.releaseMouse);
    CHECK_FALSE(action.applyLiveTransparency);
    CHECK(action.overlay == OverlayEffect::None);
}

TEST_CASE("an open dropdown renders over its field and another field replaces it") {
    SettingsMenuFixture fixture;

    const std::vector<uint32_t> closed = fixture.RenderedPixels();
    fixture.ClickField(kFieldTheme);
    const std::vector<uint32_t> opened = fixture.RenderedPixels();
    const RECT list = MenuListRect(kFieldTheme);
    CHECK(DeltaFrom(RegionPixels(closed, kOpacityMenuWidth, list),
        RegionPixels(opened, kOpacityMenuWidth, list)) > 0);

    const MenuAction switched = fixture.ClickField(kFieldUnits);
    CHECK(switched.repaint);
    CHECK_FALSE(switched.commitSettings);
    const std::vector<uint32_t> switchedPixels = fixture.RenderedPixels();
    CHECK(DeltaFrom(RegionPixels(opened, kOpacityMenuWidth, MenuListRect(kFieldTheme)),
        RegionPixels(switchedPixels, kOpacityMenuWidth, MenuListRect(kFieldTheme))) > 0);
    CHECK(DeltaFrom(RegionPixels(closed, kOpacityMenuWidth, MenuListRect(kFieldUnits)),
        RegionPixels(switchedPixels, kOpacityMenuWidth, MenuListRect(kFieldUnits))) > 0);
}

TEST_CASE("selecting a dropdown option applies it and commits settings") {
    SettingsMenuFixture fixture;
    fixture.settings.lightTheme = false;

    fixture.ClickField(kFieldTheme);
    const MenuAction action = fixture.ClickOption(kFieldTheme, 1);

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
    const RECT preview{kMenuRightX + 2, kMenuTileTop + 2, kMenuRightX + kMenuColumnWidth - 2, kMenuTileBottom - 2};
    CHECK(DeltaFrom(RegionPixels(dark, kOpacityMenuWidth, preview),
        RegionPixels(light, kOpacityMenuWidth, preview)) > 0);
}

TEST_CASE("selecting a language option repaints through a retitle and commits settings") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldLanguage);
    const MenuAction action = fixture.ClickOption(kFieldLanguage, 2);

    CHECK(fixture.settings.language == 2);
    CHECK(action.overlay == OverlayEffect::RetitleAndRepaint);
    CHECK(action.commitSettings);
}

TEST_CASE("selecting a g meter display option relayouts the overlays") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldGMeterDisplay);
    const MenuAction action = fixture.ClickOption(kFieldGMeterDisplay, 2);

    CHECK(fixture.settings.gMeterDisplayMode == GMeterDisplayMode::Detailed);
    CHECK(action.overlay == OverlayEffect::Relayout);
    CHECK(action.commitSettings);
}

TEST_CASE("selecting a speed unit option repaints the overlays") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldUnits);
    const MenuAction action = fixture.ClickOption(kFieldUnits, 1);

    CHECK(fixture.settings.useMph);
    CHECK(action.overlay == OverlayEffect::Repaint);
    CHECK(action.commitSettings);
}

TEST_CASE("selecting an acceleration unit option repaints the overlays") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldAccelerationUnits);
    const MenuAction action = fixture.ClickOption(kFieldAccelerationUnits, 1);

    CHECK(fixture.settings.accelerationUnit == AccelerationUnit::MetersPerSecondSquared);
    CHECK(action.overlay == OverlayEffect::Repaint);
    CHECK(action.commitSettings);
}

TEST_CASE("the g meter display field is unresponsive while the g meter is hidden") {
    SettingsMenuFixture fixture;
    fixture.settings.showGMeter = false;

    const MenuAction action = fixture.ClickField(kFieldGMeterDisplay);

    CHECK_FALSE(action.commitSettings);
    CHECK_FALSE(action.closeRequested);

    fixture.ClickOption(kFieldGMeterDisplay, 2);
    CHECK(fixture.settings.gMeterDisplayMode == GMeterDisplayMode::Classic);
}

TEST_CASE("clicking outside an open dropdown only closes the dropdown") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldGMeterDisplay);
    const MenuAction action = fixture.ClickCheck(kCheckShowG);

    CHECK(fixture.settings.showGMeter);
    CHECK_FALSE(action.commitSettings);
    CHECK(action.repaint);
}

TEST_CASE("toggling the show check hides the g meter, relayouts and raises the menu") {
    SettingsMenuFixture fixture;

    const MenuAction action = fixture.ClickCheck(kCheckShowG);

    CHECK_FALSE(fixture.settings.showGMeter);
    CHECK(action.commitSettings);
    CHECK(action.overlay == OverlayEffect::RelayoutAndRaise);
    CHECK(action.repaint);
    CHECK_FALSE(action.closeRequested);
}

TEST_CASE("toggling the separation check relayouts and raises the menu") {
    SettingsMenuFixture fixture;

    const MenuAction action = fixture.ClickCheck(kCheckSeparateG);

    CHECK(fixture.settings.gMeterSeparate);
    CHECK(action.commitSettings);
    CHECK(action.overlay == OverlayEffect::RelayoutAndRaise);
}

TEST_CASE("dragging the slider previews transparency live and commits only on release") {
    SettingsMenuFixture fixture;
    fixture.settings.transparency = 40;

    const RECT slider = MenuSliderRect();
    const int pressed = slider.left + 10;
    const MenuAction down = fixture.ClickSlider(pressed);

    CHECK(down.captureMouse);
    CHECK(down.applyLiveTransparency);
    CHECK_FALSE(down.commitSettings);
    CHECK(down.overlay == OverlayEffect::None);
    CHECK(fixture.settings.transparency == 0);

    const MenuAction unchanged = fixture.ClickSlider(pressed);
    CHECK_FALSE(unchanged.applyLiveTransparency);

    const MenuAction move = fixture.MoveTo(slider.right - 10, CenterY(slider));
    CHECK(move.applyLiveTransparency);
    CHECK(move.repaint);
    CHECK_FALSE(move.commitSettings);
    CHECK(fixture.settings.transparency == kMaxTransparency);

    const MenuAction up = fixture.menu.OnLButtonUp(fixture.settings);
    CHECK(up.commitSettings);
    CHECK(up.releaseMouse);
    CHECK(up.repaint);
    CHECK_FALSE(up.applyLiveTransparency);
    CHECK(up.overlay == OverlayEffect::None);
    CHECK(fixture.settings.transparency == kMaxTransparency);
}

TEST_CASE("a slider drag keeps the thumb hot until the pointer is released") {
    SettingsMenuFixture fixture;

    const RECT slider = MenuSliderRect();
    fixture.ClickSlider(slider.left + 10);
    const MenuAction move = fixture.MoveTo(slider.left + 10, slider.top - 200);
    CHECK(move.repaint);
    const std::vector<uint32_t> dragging = fixture.RenderedPixels();

    const MenuAction away = fixture.MoveTo(slider.left + 10, slider.top - 200);
    CHECK_FALSE(away.repaint);

    fixture.menu.OnLButtonUp(fixture.settings);
    const MenuAction released = fixture.MoveTo(slider.left + 10, slider.top - 200);
    CHECK(released.repaint);
    const std::vector<uint32_t> releasedPixels = fixture.RenderedPixels();

    const RECT thumb{slider.left - 2, slider.top - 14, slider.left + 46, slider.bottom + 14};
    CHECK(DeltaFrom(RegionPixels(dragging, kOpacityMenuWidth, thumb),
        RegionPixels(releasedPixels, kOpacityMenuWidth, thumb)) > 0);
}

TEST_CASE("losing the capture during a slider drag commits the settings once") {
    SettingsMenuFixture fixture;

    const RECT slider = MenuSliderRect();
    fixture.ClickSlider(slider.left + 10);
    fixture.MoveTo(slider.right - 10, CenterY(slider));

    const MenuAction lost = fixture.menu.OnCaptureChanged(fixture.settings);
    CHECK(lost.commitSettings);
    CHECK_FALSE(lost.releaseMouse);
    CHECK_FALSE(lost.repaint);

    const MenuAction release = fixture.menu.OnLButtonUp(fixture.settings);
    CHECK_FALSE(release.commitSettings);
    CHECK_FALSE(release.releaseMouse);
}

TEST_CASE("escape closes an open dropdown before it closes the menu") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldUnits);
    const std::vector<uint32_t> open = fixture.RenderedPixels();

    const MenuAction closedDropdown = fixture.menu.OnKeyDown(fixture.settings, VK_ESCAPE);
    CHECK(closedDropdown.repaint);
    CHECK_FALSE(closedDropdown.closeRequested);
    const std::vector<uint32_t> closed = fixture.RenderedPixels();
    const RECT list = MenuListRect(kFieldUnits);
    CHECK(DeltaFrom(RegionPixels(open, kOpacityMenuWidth, list),
        RegionPixels(closed, kOpacityMenuWidth, list)) > 0);

    const MenuAction closedMenu = fixture.menu.OnKeyDown(fixture.settings, VK_ESCAPE);
    CHECK(closedMenu.closeRequested);
    CHECK(closedMenu.repaint);
}

TEST_CASE("a key other than escape leaves the menu untouched") {
    SettingsMenuFixture fixture;

    const MenuAction action = fixture.menu.OnKeyDown(fixture.settings, VK_RETURN);
    CHECK_FALSE(action.repaint);
    CHECK_FALSE(action.closeRequested);
}

TEST_CASE("the close and done controls request that the menu closes") {
    SettingsMenuFixture fixture;

    const MenuAction closeAction = fixture.ClickControl(MenuCloseRect());
    CHECK(closeAction.closeRequested);

    const MenuAction doneAction = fixture.ClickControl(MenuDoneRect());
    CHECK(doneAction.closeRequested);
}

TEST_CASE("deactivation closes an open dropdown") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldAccelerationUnits);
    const std::vector<uint32_t> open = fixture.RenderedPixels();
    const MenuAction action = fixture.menu.OnDeactivate(fixture.settings);
    CHECK(action.repaint);

    const MenuAction idle = fixture.menu.OnDeactivate(fixture.settings);
    CHECK_FALSE(idle.repaint);

    const std::vector<uint32_t> closed = fixture.RenderedPixels();
    const RECT list = MenuListRect(kFieldAccelerationUnits);
    CHECK(DeltaFrom(RegionPixels(open, kOpacityMenuWidth, list),
        RegionPixels(closed, kOpacityMenuWidth, list)) > 0);
}

TEST_CASE("mouse leave clears the hot target") {
    SettingsMenuFixture fixture;

    const RECT done = MenuDoneRect();
    const std::vector<uint32_t> idle = fixture.RenderedPixels();
    const MenuAction hover = fixture.MoveTo(CenterX(done), CenterY(done));
    CHECK(hover.repaint);
    const std::vector<uint32_t> hot = fixture.RenderedPixels();
    CHECK(DeltaFrom(RegionPixels(idle, kOpacityMenuWidth, done), RegionPixels(hot, kOpacityMenuWidth, done)) > 0);

    const MenuAction leave = fixture.menu.OnMouseLeave(fixture.settings);
    CHECK_FALSE(fixture.menu.Tracking());
    CHECK(leave.repaint);
    const std::vector<uint32_t> left = fixture.RenderedPixels();
    CHECK(DeltaFrom(RegionPixels(hot, kOpacityMenuWidth, done), RegionPixels(left, kOpacityMenuWidth, done)) > 0);

    const MenuAction second = fixture.menu.OnMouseLeave(fixture.settings);
    CHECK_FALSE(second.repaint);
}

TEST_CASE("mouse leave keeps the slider dragging until the pointer is released") {
    SettingsMenuFixture fixture;

    const RECT slider = MenuSliderRect();
    fixture.ClickSlider(slider.left + 10);
    const MenuAction away = fixture.MoveTo(kMenuPad, 62);
    CHECK(away.repaint);
    const std::vector<uint32_t> dragging = fixture.RenderedPixels();

    const MenuAction leave = fixture.menu.OnMouseLeave(fixture.settings);
    CHECK_FALSE(leave.repaint);

    fixture.menu.OnLButtonUp(fixture.settings);
    const MenuAction afterRelease = fixture.menu.OnMouseLeave(fixture.settings);
    CHECK(afterRelease.repaint);
    const std::vector<uint32_t> released = fixture.RenderedPixels();

    const RECT thumb{slider.left - 2, slider.top - 14, slider.left + 46, slider.bottom + 14};
    CHECK(DeltaFrom(RegionPixels(dragging, kOpacityMenuWidth, thumb),
        RegionPixels(released, kOpacityMenuWidth, thumb)) > 0);
}

TEST_CASE("the caption region excludes the close control and closes over an open dropdown") {
    SettingsMenuFixture fixture;

    CHECK(fixture.menu.InCaptionRegion(kMenuPad, 20));
    CHECK_FALSE(fixture.menu.InCaptionRegion(CenterX(MenuCloseRect()), CenterY(MenuCloseRect())));
    CHECK_FALSE(fixture.menu.InCaptionRegion(kMenuPad, kMenuHeaderHeight + 4));

    fixture.ClickField(kFieldLanguage);
    CHECK_FALSE(fixture.menu.InCaptionRegion(kMenuPad, 20));
}

TEST_CASE("reopening the menu clears the open dropdown and the hot target") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldTheme);
    fixture.MoveTo(CenterX(MenuDoneRect()), CenterY(MenuDoneRect()));
    const std::vector<uint32_t> before = fixture.RenderedPixels();

    fixture.menu.ResetForOpen();
    const std::vector<uint32_t> after = fixture.RenderedPixels();

    CHECK(DeltaFrom(RegionPixels(before, kOpacityMenuWidth, MenuListRect(kFieldTheme)),
        RegionPixels(after, kOpacityMenuWidth, MenuListRect(kFieldTheme))) > 0);
    CHECK(DeltaFrom(RegionPixels(before, kOpacityMenuWidth, MenuDoneRect()),
        RegionPixels(after, kOpacityMenuWidth, MenuDoneRect())) > 0);
}
