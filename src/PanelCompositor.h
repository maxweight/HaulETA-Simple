#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

#include "Overlay.h"
#include "Settings.h"

constexpr double kPanelRadius = 18.0;

constexpr int kSpeedSignX = 12;
constexpr int kSpeedSignY = 16;
constexpr int kSpeedSignSize = 48;

constexpr int kGBezelRadius = 31;
constexpr double kGFaceRadius = 28.0;
constexpr int kGCenterX = kSpeedColumnWidth + 6 + kGBezelRadius;
constexpr int kGCenterY = 61;
constexpr int kGTextLeft = kGCenterX + kGBezelRadius + 3;
constexpr int kCompactTextLeft = kGCenterX + kGBezelRadius + 5;
constexpr int kCompactLeftPad = 4;
constexpr int kCompactRightPad = 12;
constexpr int kDetailedTextLeft = kGCenterX + kGBezelRadius + 6;
constexpr double kGFullScale = 0.5;
constexpr double kGComfortGood = 0.15;
constexpr double kGComfortCaution = 0.30;
constexpr int kGTrailLength = 24;

constexpr int kCarbonTextureId = 101;
constexpr int kDiffuserTextureId = 104;
constexpr int kMetalGMeterTextureId = 105;
constexpr int kPaperTextureId = 106;

constexpr Rgb kGood{88, 214, 140};
constexpr Rgb kCaution{255, 184, 64};
constexpr Rgb kWarning{255, 84, 84};

constexpr Rgb kLightFaceTop{250, 250, 253};
constexpr Rgb kLightFaceBottom{234, 233, 243};

class Canvas {
public:
    Canvas() = default;
    ~Canvas() { Reset(); }
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    Canvas(Canvas&& other) noexcept { Adopt(other); }
    Canvas& operator=(Canvas&& other) noexcept {
        if (this != &other) {
            Reset();
            Adopt(other);
        }
        return *this;
    }

    bool Create(int width, int height) {
        if (device && pixelWidth == width && pixelHeight == height) return true;
        Reset();
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC context = CreateCompatibleDC(nullptr);
        HBITMAP buffer = context ? CreateDIBSection(context, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (!context || !buffer || !bits) {
            if (buffer) DeleteObject(buffer);
            if (context) DeleteDC(context);
            return false;
        }
        device = context;
        surface = buffer;
        restore = SelectObject(device, surface);
        pixelData = static_cast<uint32_t*>(bits);
        pixelWidth = width;
        pixelHeight = height;
        SetBkMode(device, TRANSPARENT);
        return true;
    }

    void Reset() {
        if (device) {
            if (restore) SelectObject(device, restore);
            if (surface) DeleteObject(surface);
            DeleteDC(device);
        }
        Forget();
    }

    HDC Dc() const { return device; }
    uint32_t* Pixels() const { return pixelData; }

private:
    void Adopt(Canvas& other) noexcept {
        device = other.device;
        surface = other.surface;
        restore = other.restore;
        pixelData = other.pixelData;
        pixelWidth = other.pixelWidth;
        pixelHeight = other.pixelHeight;
        other.Forget();
    }

    void Forget() noexcept {
        device = nullptr;
        surface = nullptr;
        restore = nullptr;
        pixelData = nullptr;
        pixelWidth = 0;
        pixelHeight = 0;
    }

    HDC device = nullptr;
    HBITMAP surface = nullptr;
    HGDIOBJ restore = nullptr;
    uint32_t* pixelData = nullptr;
    int pixelWidth = 0;
    int pixelHeight = 0;
};

struct Texture {
    int width = 0;
    int height = 0;
    std::vector<uint32_t> pixels;
    bool Valid() const { return width > 0 && height > 0; }
    Rgb At(int x, int y) const {
        const uint32_t p = pixels[static_cast<size_t>(std::clamp(y, 0, height - 1)) * width +
            std::clamp(x, 0, width - 1)];
        return {static_cast<int>((p >> 16) & 255), static_cast<int>((p >> 8) & 255), static_cast<int>(p & 255)};
    }
};

struct PanelFonts {
    HFONT label = nullptr;
    HFONT gForcePeak = nullptr;
    HFONT smallLabel = nullptr;
    HFONT unit = nullptr;
    HFONT limit = nullptr;
    HFONT limitWide = nullptr;
    HFONT gForceValue = nullptr;
    HFONT compactHeader = nullptr;
    HFONT compactHeaderNarrow = nullptr;
    HFONT compactLabel = nullptr;
    HFONT compactValue = nullptr;
    HFONT detailedValue = nullptr;
};

struct PanelPaint {
    Palette palette = kDarkPalette;
    const UiText* text = &kTexts[0];
    bool useMph = false;
    AccelerationUnit accelerationUnit = AccelerationUnit::G;
    GMeterDisplayMode gMeterDisplayMode = GMeterDisplayMode::Classic;
    int compositeWidth = kPanelWidth;
    bool dragMode = false;
    PanelFonts fonts;
    const Texture* carbon = nullptr;
    const Texture* metal = nullptr;
    const Texture* paper = nullptr;
    const Texture* diffuser = nullptr;
    double diffuserMean = 0.0;
};

struct GlowColumn { double level; double r, g, b; double rimR, rimG, rimB; };

struct Surface {
    int width = 0, height = 0;
    int windowWidth = 0, windowHeight = 0;
    std::vector<uint32_t> panel;
    std::vector<uint8_t> mask;
    std::vector<float> inner;
    std::vector<float> halo;
    std::vector<float> shadow;
    std::vector<float> leftSide, rightSide;
    std::vector<GlowColumn> columns;
    bool glowActive = false;
    Canvas frame;
};

struct PixelTarget { uint32_t* pixels = nullptr; int width = 0; int height = 0; };

uint32_t Pack(Rgb c);

void BlendPixel(PixelTarget target, int x, int y, Rgb c, double alpha);

template <typename Sdf, typename Color>
void FillShape(PixelTarget target, double left, double top, double right, double bottom, Sdf sdf, Color color,
    double opacity = 1.0, double soft = 1.0) {
    const int x0 = std::max(0, static_cast<int>(std::floor(left)));
    const int y0 = std::max(0, static_cast<int>(std::floor(top)));
    const int x1 = std::min(target.width, static_cast<int>(std::ceil(right)));
    const int y1 = std::min(target.height, static_cast<int>(std::ceil(bottom)));
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const double px = x + 0.5;
            const double py = y + 0.5;
            const double coverage = std::clamp(0.5 - sdf(px, py) / soft, 0.0, 1.0);
            if (coverage > 0.0) BlendPixel(target, x, y, color(px, py), coverage * opacity);
        }
    }
}

inline auto Solid(Rgb c) { return [c](double, double) { return c; }; }

double SdRoundRect(double px, double py, double left, double top, double right, double bottom, double radius);

double SdCircle(double px, double py, double cx, double cy, double radius);

double SdSegment(double px, double py, double ax, double ay, double bx, double by, double radius);

Rgb Mix(Rgb a, Rgb b, double t);

constexpr Rgb Scale(Rgb c, double factor) {
    return {std::clamp(static_cast<int>(c.r * factor), 0, 255),
        std::clamp(static_cast<int>(c.g * factor), 0, 255),
        std::clamp(static_cast<int>(c.b * factor), 0, 255)};
}

COLORREF Ref(Rgb c);

void DrawTextIn(HDC dc, HFONT font, COLORREF color, const wchar_t* text, RECT rect, UINT format);

void DrawHeading(HDC dc, HFONT font, Rgb color, const wchar_t* text, RECT rect, UINT format);

bool FontInstalled(const wchar_t* face);

HFONT MakeFont(int height, bool semibold);

class SurfaceFrame {
public:
    SurfaceFrame() = default;
    SurfaceFrame(const uint32_t* pixels, PanelSize size, HDC hdc, bool active, bool updated)
        : pixelData(pixels), source(hdc), frameSize(size), shown(active), changed(updated) {}

    const uint32_t* Pixels() const { return pixelData; }
    int PanelWidth() const { return frameSize.width; }
    int PanelHeight() const { return frameSize.height; }
    int WindowWidth() const { return frameSize.windowWidth; }
    int WindowHeight() const { return frameSize.windowHeight; }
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
    SurfaceFrame main;
    SurfaceFrame gCard;

    int PanelWidth() const {
        return gCard.Active() ? main.PanelWidth() + kCardGap + gCard.PanelWidth() : main.PanelWidth();
    }

    int PanelHeight() const { return main.PanelHeight(); }

    void BlitPreview(PixelTarget target, int panelX, int panelY, const std::optional<RECT>& clip) const;
};

class MainPanelCompositor {
public:
    explicit MainPanelCompositor(HINSTANCE module = nullptr);
    ~MainPanelCompositor();
    MainPanelCompositor(const MainPanelCompositor&) = delete;
    MainPanelCompositor& operator=(const MainPanelCompositor&) = delete;
    MainPanelCompositor(MainPanelCompositor&&) = delete;
    MainPanelCompositor& operator=(MainPanelCompositor&&) = delete;

    PanelFrames Render(const MainPanelRequest& request);

private:
    struct PanelBaseKey {
        bool lightTheme;
        bool showGMeter;
        bool gMeterSeparate;
        bool useMph;
        GMeterDisplayMode gMeterDisplayMode;
        int language;
        std::optional<float> speedLimitMps;
        bool operator==(const PanelBaseKey& other) const {
            return lightTheme == other.lightTheme && showGMeter == other.showGMeter &&
                gMeterSeparate == other.gMeterSeparate && useMph == other.useMph &&
                gMeterDisplayMode == other.gMeterDisplayMode &&
                language == other.language && speedLimitMps == other.speedLimitMps;
        }
    };

    PanelPaint MakePaint(const MainPanelRequest& request, int compositeWidth) const;

    Canvas canvas;
    Surface mainSurface;
    Surface cardSurface;
    std::vector<uint32_t> background;
    std::vector<uint32_t> panelBase;
    PanelFonts fonts;
    Texture carbonTexture;
    Texture metalTexture;
    Texture paperTexture;
    Texture diffuserTexture;
    double diffuserMean = 0.0;
    bool backgroundValid = false;
    bool backgroundLight = false;
    int backgroundWidth = 0;
    std::optional<PanelBaseKey> panelBaseKey;
    std::optional<GForceReading> lastReading;
    std::optional<AccelerationUnit> lastAccelerationUnit;
    std::optional<GlowLevels> lastGlow;
    std::optional<bool> lastDragMode;
};
