#pragma once

#include "Settings.h"

struct PanelSize {
    int width = 0;
    int height = 0;
    int margin = 0;
    int windowWidth = 0;
    int windowHeight = 0;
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
