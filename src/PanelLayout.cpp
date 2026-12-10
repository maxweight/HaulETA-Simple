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

constexpr int kCompactLeftPad = 4;
constexpr int kCompactRightPad = 12;
constexpr int kCompactTextLead = 5;
constexpr int kCompactHeaderTop = 6;
constexpr int kCompactHeaderBottom = 24;
constexpr int kCompactCaptionTop = 29;
constexpr int kCompactCaptionBottom = 41;
constexpr int kCompactValueTop = 40;
constexpr int kCompactValueBottom = 59;
constexpr int kCompactRowPitch = 32;

constexpr int kClassicTextLead = 3;
constexpr int kClassicHeaderLead = 2;
constexpr int kClassicHeaderTop = 6;
constexpr int kClassicHeaderBottom = 24;
constexpr int kClassicHeaderRightInset = 6;
constexpr int kClassicValueRightInset = 6;
constexpr int kClassicCurrentTop = 34;
constexpr int kClassicCurrentBottom = 58;
constexpr int kClassicPeakCaptionTop = 62;
constexpr int kClassicPeakCaptionBottom = 76;
constexpr int kClassicPeakCaptionRightInset = 8;
constexpr int kClassicPeakTop = 75;
constexpr int kClassicPeakBottom = 93;

constexpr int kDetailedTextLead = 6;
constexpr int kDetailedRightInset = 8;
constexpr int kDetailedHeaderInset = 4;
constexpr int kDetailedHeaderTop = 6;
constexpr int kDetailedHeaderBottom = 24;
constexpr int kDetailedRowPitch = 25;
constexpr int kDetailedCaptionTop = 27;
constexpr int kDetailedCaptionBottom = 41;
constexpr int kDetailedCaptionWidth = 40;
constexpr int kDetailedValueLeftInset = 30;
constexpr int kDetailedValueTop = 25;
constexpr int kDetailedValueBottom = 41;
constexpr int kDetailedBandTop = 43;
constexpr int kDetailedBandBottom = 48;
constexpr int kDetailedDividerTop = 76;
constexpr int kDetailedDividerBottom = 77;
constexpr int kDetailedPeakValueLeftInset = 44;
constexpr int kDetailedPeakValueTop = 78;
constexpr int kDetailedPeakValueBottom = 94;
constexpr int kDetailedPeakCaptionTop = 80;
constexpr int kDetailedPeakCaptionBottom = 94;
constexpr int kDetailedPeakCaptionWidth = 46;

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

PanelRegions RegionsFor(const PanelLayoutChoice& choice, const PanelGeometry& geometry) {
    PanelRegions regions;
    regions.speedSign = kSpeedSignRegion;
    regions.unitLabel = PanelRegion{kUnitLabelInset, kUnitLabelTop, geometry.speedColumnWidth - kUnitLabelInset,
        kUnitLabelTop + kUnitLabelHeight};
    regions.gMeterDial = PanelRegion{geometry.speedColumnWidth + kDialLeftLead, kDialTop,
        geometry.speedColumnWidth + kDialLeftLead + kDialDiameter, kDialTop + kDialDiameter};
    regions.interior = kInteriorRegion;
    if (choice.gMeterDisplayMode == GMeterDisplayMode::Compact) {
        const int compactRight = geometry.CompositeWidth() - kCompactRightPad;
        const int textLeft = regions.gMeterDial.right + kCompactTextLead;
        regions.header = PanelRegion{geometry.CardColumnLeft() + kCompactLeftPad, kCompactHeaderTop, compactRight,
            kCompactHeaderBottom};
        regions.latitudeCaption = PanelRegion{textLeft, kCompactCaptionTop, compactRight,
            kCompactCaptionBottom};
        regions.longitudeCaption = PanelRegion{textLeft, kCompactCaptionTop + kCompactRowPitch, compactRight,
            kCompactCaptionBottom + kCompactRowPitch};
        regions.latitudeValue = PanelRegion{textLeft, kCompactValueTop, compactRight, kCompactValueBottom};
        regions.longitudeValue = PanelRegion{textLeft, kCompactValueTop + kCompactRowPitch, compactRight,
            kCompactValueBottom + kCompactRowPitch};
    }
    if (choice.gMeterDisplayMode == GMeterDisplayMode::Classic) {
        const int compositeWidth = geometry.CompositeWidth();
        const int textLeft = regions.gMeterDial.right + kClassicTextLead;
        regions.header = PanelRegion{geometry.speedColumnWidth + kClassicHeaderLead, kClassicHeaderTop,
            compositeWidth - kClassicHeaderRightInset, kClassicHeaderBottom};
        regions.currentValue = PanelRegion{textLeft, kClassicCurrentTop,
            compositeWidth - kClassicValueRightInset, kClassicCurrentBottom};
        regions.peakCaption = PanelRegion{textLeft, kClassicPeakCaptionTop,
            compositeWidth - kClassicPeakCaptionRightInset, kClassicPeakCaptionBottom};
        regions.peakValue = PanelRegion{textLeft, kClassicPeakTop,
            compositeWidth - kClassicValueRightInset, kClassicPeakBottom};
    }
    if (choice.gMeterDisplayMode == GMeterDisplayMode::Detailed) {
        const int compositeWidth = geometry.CompositeWidth();
        const int detailedRight = compositeWidth - kDetailedRightInset;
        const int textLeft = regions.gMeterDial.right + kDetailedTextLead;
        regions.header = PanelRegion{geometry.CardColumnLeft() + kDetailedHeaderInset, kDetailedHeaderTop,
            compositeWidth - kDetailedHeaderInset, kDetailedHeaderBottom};
        regions.latitudeCaption = PanelRegion{textLeft, kDetailedCaptionTop, textLeft + kDetailedCaptionWidth,
            kDetailedCaptionBottom};
        regions.longitudeCaption = PanelRegion{textLeft, kDetailedCaptionTop + kDetailedRowPitch,
            textLeft + kDetailedCaptionWidth, kDetailedCaptionBottom + kDetailedRowPitch};
        regions.latitudeValue = PanelRegion{textLeft + kDetailedValueLeftInset, kDetailedValueTop, detailedRight,
            kDetailedValueBottom};
        regions.longitudeValue = PanelRegion{textLeft + kDetailedValueLeftInset,
            kDetailedValueTop + kDetailedRowPitch, detailedRight, kDetailedValueBottom + kDetailedRowPitch};
        regions.peakCaption = PanelRegion{textLeft, kDetailedPeakCaptionTop,
            textLeft + kDetailedPeakCaptionWidth, kDetailedPeakCaptionBottom};
        regions.peakValue = PanelRegion{textLeft + kDetailedPeakValueLeftInset, kDetailedPeakValueTop,
            detailedRight, kDetailedPeakValueBottom};
        regions.latitudeBand = PanelRegion{textLeft, kDetailedBandTop, detailedRight, kDetailedBandBottom};
        regions.longitudeBand = PanelRegion{textLeft, kDetailedBandTop + kDetailedRowPitch, detailedRight,
            kDetailedBandBottom + kDetailedRowPitch};
        regions.divider = PanelRegion{textLeft, kDetailedDividerTop, detailedRight, kDetailedDividerBottom};
    }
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
    geometry.regions = RegionsFor(choice, geometry);
    return geometry;
}
