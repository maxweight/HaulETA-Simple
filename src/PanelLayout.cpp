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

int GMeterColumnWidthFor(GMeterDisplayMode mode) {
    if (mode == GMeterDisplayMode::Compact) return kCompactGMeterColumnWidth;
    if (mode == GMeterDisplayMode::Detailed) return kDetailedGMeterColumnWidth;
    return kClassicGMeterColumnWidth;
}

constexpr PanelSize PanelSizeFor(int width) {
    return PanelSize{width, kPanelHeight, kWindowMargin, width + 2 * kWindowMargin,
        kPanelHeight + 2 * kWindowMargin};
}

bool GMeterCarried(const PanelLayoutChoice& choice) {
    return choice.showGMeter && !choice.gMeterSeparate;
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
    return PanelGeometry{PanelSizeFor(mainWidth), PanelSizeFor(cardWidth), kSpeedColumnWidth,
        gMeterColumnWidth, kCardGap};
}
