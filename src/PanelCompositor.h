#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "Overlay.h"
#include "Settings.h"

struct Texture {
    int width = 0;
    int height = 0;
    std::vector<uint32_t> pixels;
    bool Valid() const {
        return width > 0 && height > 0 &&
            pixels.size() == static_cast<size_t>(width) * static_cast<size_t>(height);
    }
    Rgb At(int x, int y) const {
        const uint32_t p = pixels[static_cast<size_t>(std::clamp(y, 0, height - 1)) * width +
            std::clamp(x, 0, width - 1)];
        return {static_cast<int>((p >> 16) & 255), static_cast<int>((p >> 8) & 255), static_cast<int>(p & 255)};
    }
};

class SurfaceFrame {
public:
    SurfaceFrame() = default;
    SurfaceFrame(const uint32_t* pixels, PanelSize size, HDC hdc, bool active, bool updated)
        : pixelData(pixels), source(hdc), frameSize(size), shown(active), changed(updated) {}

    const uint32_t* Pixels() const { return pixelData; }
    int PanelWidth() const { return frameSize.width; }
    int PanelHeight() const { return frameSize.height; }
    int WindowWidth() const { return frameSize.WindowWidth(); }
    int WindowHeight() const { return frameSize.WindowHeight(); }
    int Margin() const { return frameSize.margin; }
    HDC Dc() const { return source; }
    bool Active() const { return shown; }
    bool Updated() const { return changed; }

private:
    const uint32_t* pixelData = nullptr;
    PanelSize frameSize;
    HDC source = nullptr;
    bool shown = false;
    bool changed = false;
};

struct PanelFrames {
    PanelGeometry geometry;
    SurfaceFrame main;
    SurfaceFrame gCard;

    int PanelWidth() const {
        return gCard.Active() ? main.PanelWidth() + geometry.cardGap + gCard.PanelWidth() : main.PanelWidth();
    }

    int PanelHeight() const { return main.PanelHeight(); }

    void BlitPreview(uint32_t* pixels, int width, int height, int panelX, int panelY,
        const std::optional<RECT>& clip) const;
};

struct PanelTextures {
    Texture carbon;
    Texture metal;
};

class MainPanelCompositor {
public:
    explicit MainPanelCompositor(HINSTANCE module);
    explicit MainPanelCompositor(PanelTextures textures);
    ~MainPanelCompositor();
    MainPanelCompositor(const MainPanelCompositor&) = delete;
    MainPanelCompositor& operator=(const MainPanelCompositor&) = delete;
    MainPanelCompositor(MainPanelCompositor&&) = delete;
    MainPanelCompositor& operator=(MainPanelCompositor&&) = delete;

    PanelFrames Render(const MainPanelRequest& request);

private:
    struct CompositorState;

    std::unique_ptr<CompositorState> state;
};
