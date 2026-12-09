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
    int CardColumnLeft() const;
    int CompositeWidth() const;
};

PanelGeometry LayoutPanels(const PanelLayoutChoice& choice);
