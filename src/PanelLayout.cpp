#include "PanelLayout.h"

namespace {

constexpr int kSpeedColumnWidth = 72;
constexpr int kClassicGMeterColumnWidth = 116;
constexpr int kCompactGMeterColumnWidth = 128;
constexpr int kDetailedGMeterColumnWidth = 176;
constexpr int kPanelHeight = 104;
constexpr int kWindowMargin = 14;
constexpr int kCardGap = 24;
constexpr int kCardLead = 2;

constexpr PanelRegion kSpeedSignRegion{12, 16, 60, 64};
constexpr PanelRegion kInteriorRegion{10, 3, 26, 13};
constexpr int kUnitLabelInset = 4;
constexpr int kUnitLabelTop = 68;
constexpr int kUnitLabelHeight = 22;

constexpr int kDialLeftLead = 6;
constexpr int kDialDiameter = 62;
constexpr int kDialTop = 30;

int GMeterColumnWidthFor(GMeterDisplayMode mode) {
    if (mode == GMeterDisplayMode::Compact) return kCompactGMeterColumnWidth;
    if (mode == GMeterDisplayMode::Detailed) return kDetailedGMeterColumnWidth;
    return kClassicGMeterColumnWidth;
}

constexpr PanelSize PanelSizeFor(int width) {
    return PanelSize{width, kPanelHeight, kWindowMargin};
}

bool GMeterCarried(const PanelLayoutChoice& choice) {
    return choice.showGMeter && !choice.gMeterSeparate;
}

PanelRegions RegionsFor(const PanelGeometry& geometry) {
    PanelRegions regions;
    regions.speedSign = kSpeedSignRegion;
    regions.unitLabel = PanelRegion{kUnitLabelInset, kUnitLabelTop, geometry.speedColumnWidth - kUnitLabelInset,
        kUnitLabelTop + kUnitLabelHeight};
    regions.gMeterDial = PanelRegion{geometry.speedColumnWidth + kDialLeftLead, kDialTop,
        geometry.speedColumnWidth + kDialLeftLead + kDialDiameter, kDialTop + kDialDiameter};
    regions.interior = kInteriorRegion;
    return regions;
}

}

bool PanelLayoutChoice::CardShown() const {
    return showGMeter && gMeterSeparate;
}

int PanelGeometry::CardColumnLeft() const {
    return speedColumnWidth + gMeterColumnWidth - card.width;
}

int PanelGeometry::CompositeWidth() const {
    return CardColumnLeft() + card.width;
}

PanelGeometry LayoutPanels(const PanelLayoutChoice& choice) {
    const int gMeterColumnWidth = GMeterColumnWidthFor(choice.gMeterDisplayMode);
    const int cardWidth = gMeterColumnWidth - kCardLead;
    const int mainWidth = GMeterCarried(choice) ? kSpeedColumnWidth + gMeterColumnWidth : kSpeedColumnWidth;
    PanelGeometry geometry{PanelSizeFor(mainWidth), PanelSizeFor(cardWidth), kSpeedColumnWidth,
        gMeterColumnWidth, kCardGap};
    geometry.regions = RegionsFor(geometry);
    return geometry;
}
