#include "../src/PanelLayout.h"

#include "doctest/doctest.h"

namespace {

constexpr PanelLayoutChoice PanelChoice(GMeterDisplayMode mode, bool showGMeter, bool gMeterSeparate) {
    PanelLayoutChoice choice;
    choice.showGMeter = showGMeter;
    choice.gMeterSeparate = gMeterSeparate;
    choice.gMeterDisplayMode = mode;
    return choice;
}

}

TEST_CASE("the main panel is as wide as its columns when it carries the g meter") {
    for (const GMeterDisplayModeEntry& entry : kGMeterDisplayModes) {
        const PanelGeometry carried = LayoutPanels(PanelChoice(entry.mode, true, false));
        CHECK(carried.main.width == carried.speedColumnWidth + carried.gMeterColumnWidth);

        const PanelGeometry hidden = LayoutPanels(PanelChoice(entry.mode, false, false));
        CHECK(hidden.main.width == hidden.speedColumnWidth);

        const PanelGeometry detached = LayoutPanels(PanelChoice(entry.mode, true, true));
        CHECK(detached.main.width == detached.speedColumnWidth);
    }
}

TEST_CASE("a panel window is its panel plus the margin on every side") {
    for (const GMeterDisplayModeEntry& entry : kGMeterDisplayModes) {
        const PanelGeometry geometry = LayoutPanels(PanelChoice(entry.mode, true, false));
        CHECK(geometry.main.margin > 0);
        CHECK(geometry.main.WindowWidth() == geometry.main.width + 2 * geometry.main.margin);
        CHECK(geometry.main.WindowHeight() == geometry.main.height + 2 * geometry.main.margin);
        CHECK(geometry.card.WindowWidth() == geometry.card.width + 2 * geometry.card.margin);
        CHECK(geometry.card.WindowHeight() == geometry.card.height + 2 * geometry.card.margin);
    }
}

TEST_CASE("the card occupies the main panel to the right of its column") {
    for (const GMeterDisplayModeEntry& entry : kGMeterDisplayModes) {
        const PanelGeometry geometry = LayoutPanels(PanelChoice(entry.mode, true, false));
        CHECK(geometry.CardColumnLeft() > geometry.speedColumnWidth);
        CHECK(geometry.main.width - geometry.CardColumnLeft() == geometry.card.width);
        CHECK(geometry.CompositeWidth() == geometry.main.width);
    }
}
