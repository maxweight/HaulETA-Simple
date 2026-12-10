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

PanelRegion SpeedColumnArea(const PanelGeometry& geometry) {
    return PanelRegion{0, 0, geometry.speedColumnWidth, geometry.main.height};
}

PanelRegion GMeterColumnArea(const PanelGeometry& geometry) {
    return PanelRegion{geometry.speedColumnWidth, 0, geometry.speedColumnWidth + geometry.gMeterColumnWidth,
        geometry.main.height};
}

PanelRegion CardColumnArea(const PanelGeometry& geometry) {
    return PanelRegion{geometry.CardColumnLeft(), 0, geometry.CompositeWidth(), geometry.main.height};
}

PanelRegion MainPanelArea(const PanelGeometry& geometry) {
    return PanelRegion{0, 0, geometry.main.width, geometry.main.height};
}

PanelRegion CardArea(const PanelGeometry& geometry) {
    return PanelRegion{0, 0, geometry.card.width, geometry.card.height};
}

bool Within(const PanelRegion& region, const PanelRegion& area) {
    return region.left >= area.left && region.top >= area.top && region.right <= area.right &&
        region.bottom <= area.bottom;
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
        CHECK(geometry.main.margin == geometry.card.margin);
        CHECK(geometry.main.WindowWidth() > geometry.main.width);
        CHECK(geometry.main.WindowHeight() > geometry.main.height);
        CHECK(geometry.card.WindowWidth() > geometry.card.width);
        CHECK(geometry.card.WindowHeight() > geometry.card.height);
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

TEST_CASE("the speed limit sign and the unit label lie inside the speed column") {
    for (const GMeterDisplayModeEntry& entry : kGMeterDisplayModes) {
        for (const bool showGMeter : {false, true}) {
            for (const bool gMeterSeparate : {false, true}) {
                const PanelGeometry geometry = LayoutPanels(PanelChoice(entry.mode, showGMeter, gMeterSeparate));
                const PanelRegion sign = geometry.regions.speedSign;
                const PanelRegion unitLabel = geometry.regions.unitLabel;
                CHECK(sign.Width() > 0);
                CHECK(sign.Height() > 0);
                CHECK(Within(sign, SpeedColumnArea(geometry)));
                CHECK(unitLabel.Width() > 0);
                CHECK(unitLabel.Height() > 0);
                CHECK(Within(unitLabel, SpeedColumnArea(geometry)));
                CHECK(sign.bottom <= unitLabel.top);
                CHECK(Within(sign, MainPanelArea(geometry)));
                CHECK(Within(unitLabel, MainPanelArea(geometry)));
            }
        }
    }
}

TEST_CASE("the g meter dial lies inside the g meter column and inside the card") {
    for (const GMeterDisplayModeEntry& entry : kGMeterDisplayModes) {
        for (const bool showGMeter : {false, true}) {
            for (const bool gMeterSeparate : {false, true}) {
                const PanelGeometry geometry = LayoutPanels(PanelChoice(entry.mode, showGMeter, gMeterSeparate));
                const PanelRegion dial = geometry.regions.gMeterDial;
                const PanelRegion dialInCard{dial.left - geometry.CardColumnLeft(), dial.top,
                    dial.right - geometry.CardColumnLeft(), dial.bottom};
                CHECK(dial.Width() > 0);
                CHECK(dial.Height() > 0);
                CHECK(Within(dial, GMeterColumnArea(geometry)));
                CHECK(Within(dial, CardColumnArea(geometry)));
                CHECK(Within(dialInCard, CardArea(geometry)));
            }
        }
    }
}

TEST_CASE("the classic header, reading and peak lie inside the g meter column") {
    for (const bool showGMeter : {false, true}) {
        for (const bool gMeterSeparate : {false, true}) {
            const PanelGeometry geometry =
                LayoutPanels(PanelChoice(GMeterDisplayMode::Classic, showGMeter, gMeterSeparate));
            const PanelRegion column = GMeterColumnArea(geometry);
            const PanelRegion card = CardArea(geometry);
            const PanelRegion header = geometry.regions.header;
            const PanelRegion current = geometry.regions.currentValue;
            const PanelRegion caption = geometry.regions.peakCaption;
            const PanelRegion peak = geometry.regions.peakValue;
            for (const PanelRegion& region : {header, current, caption, peak}) {
                CHECK(region.Width() > 0);
                CHECK(region.Height() > 0);
                CHECK(Within(region, column));
                const PanelRegion inCard{region.left - geometry.CardColumnLeft(), region.top,
                    region.right - geometry.CardColumnLeft(), region.bottom};
                CHECK(Within(inCard, card));
            }
            CHECK(header.bottom <= current.top);
            CHECK(current.bottom <= caption.top);
            CHECK(caption.top < peak.top);
            CHECK(current.left == caption.left);
            CHECK(caption.left == peak.left);
            CHECK(header.left > geometry.speedColumnWidth);
        }
    }
}

TEST_CASE("the compact header, captions and values lie inside the g meter column") {
    for (const bool showGMeter : {false, true}) {
        for (const bool gMeterSeparate : {false, true}) {
            const PanelGeometry geometry =
                LayoutPanels(PanelChoice(GMeterDisplayMode::Compact, showGMeter, gMeterSeparate));
            const PanelRegion column = GMeterColumnArea(geometry);
            const PanelRegion card = CardArea(geometry);
            const PanelRegion header = geometry.regions.header;
            const PanelRegion latitudeCaption = geometry.regions.latitudeCaption;
            const PanelRegion longitudeCaption = geometry.regions.longitudeCaption;
            const PanelRegion latitudeValue = geometry.regions.latitudeValue;
            const PanelRegion longitudeValue = geometry.regions.longitudeValue;
            for (const PanelRegion& region :
                {header, latitudeCaption, longitudeCaption, latitudeValue, longitudeValue}) {
                CHECK(region.Width() > 0);
                CHECK(region.Height() > 0);
                CHECK(Within(region, column));
                const PanelRegion inCard{region.left - geometry.CardColumnLeft(), region.top,
                    region.right - geometry.CardColumnLeft(), region.bottom};
                CHECK(Within(inCard, card));
            }
            CHECK(header.bottom <= latitudeCaption.top);
            CHECK(latitudeCaption.bottom <= longitudeCaption.top);
            CHECK(longitudeCaption.top - latitudeCaption.top == longitudeValue.top - latitudeValue.top);
            CHECK(latitudeCaption.left == latitudeValue.left);
            CHECK(longitudeCaption.left == longitudeValue.left);
            CHECK(latitudeValue.top < latitudeCaption.bottom);
            CHECK(longitudeValue.top < longitudeCaption.bottom);
            CHECK(header.left < latitudeValue.left);
        }
    }
}

TEST_CASE("the detailed readouts, bands and divider lie inside the g meter column") {
    for (const bool showGMeter : {false, true}) {
        for (const bool gMeterSeparate : {false, true}) {
            const PanelGeometry geometry =
                LayoutPanels(PanelChoice(GMeterDisplayMode::Detailed, showGMeter, gMeterSeparate));
            const PanelRegion column = GMeterColumnArea(geometry);
            const PanelRegion card = CardArea(geometry);
            const PanelRegion header = geometry.regions.header;
            const PanelRegion latitudeCaption = geometry.regions.latitudeCaption;
            const PanelRegion longitudeCaption = geometry.regions.longitudeCaption;
            const PanelRegion latitudeValue = geometry.regions.latitudeValue;
            const PanelRegion longitudeValue = geometry.regions.longitudeValue;
            const PanelRegion peakCaption = geometry.regions.peakCaption;
            const PanelRegion peakValue = geometry.regions.peakValue;
            const PanelRegion latitudeBand = geometry.regions.latitudeBand;
            const PanelRegion longitudeBand = geometry.regions.longitudeBand;
            const PanelRegion divider = geometry.regions.divider;
            for (const PanelRegion& region :
                {header, latitudeCaption, longitudeCaption, latitudeValue, longitudeValue, peakCaption,
                    peakValue, latitudeBand, longitudeBand, divider}) {
                CHECK(region.Width() > 0);
                CHECK(region.Height() > 0);
                CHECK(Within(region, column));
                const PanelRegion inCard{region.left - geometry.CardColumnLeft(), region.top,
                    region.right - geometry.CardColumnLeft(), region.bottom};
                CHECK(Within(inCard, card));
            }
            CHECK(header.bottom <= latitudeCaption.top);
            CHECK(latitudeCaption.bottom <= longitudeCaption.top);
            CHECK(longitudeCaption.bottom <= peakCaption.top);
            CHECK(longitudeCaption.top - latitudeCaption.top == longitudeValue.top - latitudeValue.top);
            CHECK(longitudeBand.top - latitudeBand.top == longitudeCaption.top - latitudeCaption.top);
            CHECK(latitudeCaption.left == longitudeCaption.left);
            CHECK(longitudeCaption.left == peakCaption.left);
            CHECK(latitudeValue.left == longitudeValue.left);
            CHECK(header.left < latitudeCaption.left);
            CHECK(latitudeCaption.left < latitudeValue.left);
            CHECK(latitudeValue.left < peakValue.left);
            CHECK(latitudeValue.right == longitudeValue.right);
            CHECK(longitudeValue.right == peakValue.right);
            CHECK(latitudeCaption.top < latitudeCaption.bottom);
            CHECK(latitudeValue.top < latitudeCaption.bottom);
            CHECK(peakValue.top < peakCaption.bottom);
            CHECK(latitudeBand.bottom <= longitudeBand.top);
            CHECK(latitudeBand.top > latitudeValue.bottom);
            CHECK(longitudeBand.top > longitudeValue.bottom);
            CHECK(latitudeBand.bottom <= divider.top);
            CHECK(longitudeBand.bottom <= divider.top);
            CHECK(divider.bottom <= peakCaption.top);
            CHECK(latitudeBand.left < latitudeValue.left);
            CHECK(latitudeBand.right == latitudeValue.right);
            CHECK(longitudeBand.right == divider.right);
            CHECK(longitudeBand.left == divider.left);
        }
    }
}

TEST_CASE("the panel interior lies inside the rim of the main panel and of the card") {
    for (const GMeterDisplayModeEntry& entry : kGMeterDisplayModes) {
        for (const bool showGMeter : {false, true}) {
            for (const bool gMeterSeparate : {false, true}) {
                const PanelGeometry geometry = LayoutPanels(PanelChoice(entry.mode, showGMeter, gMeterSeparate));
                const PanelRegion interior = geometry.regions.interior;
                CHECK(interior.Width() > 0);
                CHECK(interior.Height() > 0);
                CHECK(interior.left > 0);
                CHECK(interior.top > 0);
                CHECK(interior.right < geometry.main.width);
                CHECK(interior.bottom < geometry.main.height);
                CHECK(interior.right <= geometry.card.width);
                CHECK(interior.bottom <= geometry.card.height);
            }
        }
    }
}
