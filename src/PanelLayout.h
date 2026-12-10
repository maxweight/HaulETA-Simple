#pragma once

#include "Settings.h"

struct PanelSize {
    int width = 0;
    int height = 0;
    int margin = 0;
    int WindowWidth() const { return width + 2 * margin; }
    int WindowHeight() const { return height + 2 * margin; }
    bool operator==(const PanelSize& other) const {
        return width == other.width && height == other.height && margin == other.margin;
    }
};

struct PanelRegion {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
    bool operator==(const PanelRegion& other) const {
        return left == other.left && top == other.top && right == other.right && bottom == other.bottom;
    }
};

struct PanelRegions {
    PanelRegion speedSign;
    PanelRegion gMeterDial;
    PanelRegion unitLabel;
    PanelRegion interior;
    PanelRegion header;
    PanelRegion latitudeCaption;
    PanelRegion longitudeCaption;
    PanelRegion latitudeValue;
    PanelRegion longitudeValue;
    PanelRegion peakCaption;
    PanelRegion peakValue;
    PanelRegion currentValue;
    PanelRegion latitudeBand;
    PanelRegion longitudeBand;
    PanelRegion divider;
};

struct PanelLayoutChoice {
    bool showGMeter = true;
    bool gMeterSeparate = false;
    GMeterDisplayMode gMeterDisplayMode = GMeterDisplayMode::Classic;
    bool CardShown() const;
};

struct PanelGeometry {
    PanelSize main;
    PanelSize card;
    int speedColumnWidth = 0;
    int gMeterColumnWidth = 0;
    int cardGap = 0;
    PanelRegions regions;
    int CardColumnLeft() const;
    int CompositeWidth() const;
};

PanelGeometry LayoutPanels(const PanelLayoutChoice& choice);
