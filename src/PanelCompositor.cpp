#include "PanelCompositor.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <optional>
#include <utility>
#include <vector>

#include "Drawing.h"

namespace {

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

struct Surface {
    PanelSize size;
    std::vector<uint32_t> panel;
    std::vector<uint8_t> mask;
    std::vector<float> shadow;
    Canvas frame;
};

constexpr int ClampedLanguage(int language) { return std::clamp(language, 0, kLanguageCount - 1); }

constexpr bool SameLayout(const PanelLayoutChoice& left, const PanelLayoutChoice& right) {
    return left.showGMeter == right.showGMeter && left.gMeterSeparate == right.gMeterSeparate &&
        left.gMeterDisplayMode == right.gMeterDisplayMode;
}

bool SameGeometry(const PanelGeometry& left, const PanelGeometry& right) {
    return left.main == right.main && left.card == right.card &&
        left.speedColumnWidth == right.speedColumnWidth && left.gMeterColumnWidth == right.gMeterColumnWidth &&
        left.cardGap == right.cardGap;
}

struct BackgroundInput {
    bool lightTheme = false;
    int width = 0;
    int height = 0;
    bool operator==(const BackgroundInput& other) const {
        return lightTheme == other.lightTheme && width == other.width && height == other.height;
    }
};

struct BaseInput {
    PanelLayoutChoice layout;
    PanelGeometry geometry;
    bool lightTheme = false;
    int language = 0;
    bool useMph = false;
    std::optional<float> speedLimitMps;
    bool operator==(const BaseInput& other) const {
        return SameLayout(layout, other.layout) && SameGeometry(geometry, other.geometry) &&
            lightTheme == other.lightTheme && language == other.language && useMph == other.useMph &&
            speedLimitMps == other.speedLimitMps;
    }
};

struct DynamicInput {
    GForceReading reading;
    PedalInput pedals;
    AccelerationUnit accelerationUnit = AccelerationUnit::G;
    GMeterDisplayMode gMeterDisplayMode = GMeterDisplayMode::Classic;
    bool lightTheme = false;
    int language = 0;
    PanelGeometry geometry;
    bool operator==(const DynamicInput& other) const {
        return reading == other.reading && pedals == other.pedals &&
            accelerationUnit == other.accelerationUnit && gMeterDisplayMode == other.gMeterDisplayMode &&
            lightTheme == other.lightTheme && language == other.language &&
            SameGeometry(geometry, other.geometry);
    }
};

struct SurfaceInput {
    PanelSize size;
    bool lightTheme = false;
    bool dragMode = false;
    bool operator==(const SurfaceInput& other) const {
        return size == other.size && lightTheme == other.lightTheme && dragMode == other.dragMode;
    }
};

struct PanelLayerInputs {
    BackgroundInput background;
    BaseInput base;
    DynamicInput dynamic;
    SurfaceInput mainSurface;
    SurfaceInput cardSurface;
};

struct LayerChanges {
    bool background = false;
    bool base = false;
    bool dynamic = false;
};

struct LayerSet {
    bool background = false;
    bool base = false;
    bool dynamic = false;
    bool surface = false;
};

constexpr double kPanelRadius = 18.0;

constexpr double kGFaceRadius = 28.0;
constexpr int kCompactLeftPad = 4;
constexpr int kCompactRightPad = 12;
constexpr int kCompactTextInset = 5;

constexpr RECT RegionRect(const PanelRegion& region) {
    return RECT{region.left, region.top, region.right, region.bottom};
}

constexpr double RegionCentreX(const PanelRegion& region) {
    return (static_cast<double>(region.left) + static_cast<double>(region.right)) / 2.0;
}

constexpr double RegionCentreY(const PanelRegion& region) {
    return (static_cast<double>(region.top) + static_cast<double>(region.bottom)) / 2.0;
}

constexpr double RegionLeft(const PanelRegion& region) { return static_cast<double>(region.left); }

constexpr double RegionTop(const PanelRegion& region) { return static_cast<double>(region.top); }

constexpr double RegionRight(const PanelRegion& region) { return static_cast<double>(region.right); }

constexpr double RegionBottom(const PanelRegion& region) { return static_cast<double>(region.bottom); }

constexpr int DialTextLeft(const PanelRegion& dial, int inset) { return dial.right + inset; }
constexpr double kGFullScale = 0.5;
constexpr double kGComfortGood = 0.15;
constexpr double kGComfortCaution = 0.30;

constexpr int kCarbonTextureId = 101;
constexpr int kMetalGMeterTextureId = 105;

constexpr Rgb kGood{88, 214, 140};
constexpr Rgb kCaution{255, 184, 64};
constexpr Rgb kWarning{255, 84, 84};

constexpr Rgb kLightFaceTop{250, 250, 253};
constexpr Rgb kLightFaceBottom{234, 233, 243};

constexpr Rgb kLightCardBase{244, 245, 246};
constexpr Rgb kLightRim{255, 255, 255};

constexpr int kMicroDotTile = 8;
constexpr double kMicroDotCenterX = 4.0;
constexpr double kMicroDotCenterY = 4.0;
constexpr double kMicroDotInkAlpha = 0.025;
constexpr double kMicroDotHighlightAlpha = 0.70;
constexpr double kMicroDotRadius = 1.0;
constexpr double kMicroDotSoftness = 1.0;

constexpr int kPanelRimWidth = 1;
constexpr double kDragRimWidth = 2.0;
constexpr double kDragRimAlpha = 0.95;
constexpr double kTopHighlightAlpha = 0.95;

constexpr double kShadowNearOffset = 2.0;
constexpr double kShadowNearAlpha = 0.08;
constexpr double kShadowNearSpread = 3.0;
constexpr double kShadowFarOffset = 8.0;
constexpr double kShadowFarAlpha = 0.16;
constexpr double kShadowFarSpread = 10.0;
constexpr double kShadowEdgeFade = 3.0;

constexpr Rgb Scale(Rgb c, double factor) {
    return {std::clamp(static_cast<int>(c.r * factor), 0, 255),
        std::clamp(static_cast<int>(c.g * factor), 0, 255),
        std::clamp(static_cast<int>(c.b * factor), 0, 255)};
}

constexpr double kMetresPerSecondToMph = 2.2369362921;
constexpr double kMetresPerSecondToKmh = 3.6;

constexpr double SpeedInUnits(double metresPerSecond, bool useMph) {
    return metresPerSecond * (useMph ? kMetresPerSecondToMph : kMetresPerSecondToKmh);
}

const wchar_t* SpeedUnitText(const UiText* text, bool useMph) { return useMph ? text->mph : text->kmh; }

constexpr double AccelerationInUnits(double g, AccelerationUnit unit) {
    return unit == AccelerationUnit::MetersPerSecondSquared ? g * kGravity : g;
}

void FormatAccelerationValue(wchar_t* buffer, std::size_t count, double g, AccelerationUnit unit) {
    _snwprintf_s(buffer, count, _TRUNCATE, L"%.2f", AccelerationInUnits(g, unit));
}

void FormatSignedAccelerationValue(wchar_t* buffer, std::size_t count, double g, AccelerationUnit unit) {
    const double value = AccelerationInUnits(g, unit);
    wchar_t digits[16]{};
    _snwprintf_s(digits, _countof(digits), _TRUNCATE, L"%.2f", std::abs(value));
    if (wcscmp(digits, L"0.00") == 0) {
        _snwprintf_s(buffer, count, _TRUNCATE, L"0.00");
        return;
    }
    _snwprintf_s(buffer, count, _TRUNCATE, L"%c%ls", value < 0.0 ? L'-' : L'+', digits);
}

void DrawHeading(HDC dc, HFONT font, Rgb color, const wchar_t* text, RECT rect, UINT format) {
    const int previous = SetTextCharacterExtra(dc, 1);
    DrawTextIn(dc, font, Ref(color), text, rect, format | DT_END_ELLIPSIS);
    SetTextCharacterExtra(dc, previous);
}

Texture LoadTexture(HINSTANCE module, int resourceId) {
    Texture texture;
    HBITMAP bitmap = static_cast<HBITMAP>(LoadImageW(module, MAKEINTRESOURCEW(resourceId),
        IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
    if (!bitmap) return texture;
    BITMAP info{};
    if (GetObjectW(bitmap, sizeof(info), &info) && info.bmWidth > 0 && info.bmHeight > 0) {
        BITMAPINFO request{};
        request.bmiHeader.biSize = sizeof(request.bmiHeader);
        request.bmiHeader.biWidth = info.bmWidth;
        request.bmiHeader.biHeight = -info.bmHeight;
        request.bmiHeader.biPlanes = 1;
        request.bmiHeader.biBitCount = 32;
        request.bmiHeader.biCompression = BI_RGB;
        texture.pixels.resize(static_cast<size_t>(info.bmWidth) * info.bmHeight);
        HDC screen = GetDC(nullptr);
        const int lines = screen ? GetDIBits(screen, bitmap, 0, info.bmHeight, texture.pixels.data(),
            &request, DIB_RGB_COLORS) : 0;
        if (screen) ReleaseDC(nullptr, screen);
        if (lines == info.bmHeight) {
            texture.width = info.bmWidth;
            texture.height = info.bmHeight;
        } else {
            texture.pixels.clear();
        }
    }
    DeleteObject(bitmap);
    return texture;
}

PanelTextures LoadPanelTextures(HINSTANCE module) {
    PanelTextures textures;
    if (!module) return textures;
    textures.carbon = LoadTexture(module, kCarbonTextureId);
    textures.metal = LoadTexture(module, kMetalGMeterTextureId);
    return textures;
}

double DotCoverage(double offsetX, double offsetY) {
    const double distance = std::hypot(offsetX, offsetY);
    return std::clamp(0.5 - (distance - kMicroDotRadius) / kMicroDotSoftness, 0.0, 1.0);
}

Rgb LightCardPixel(int x, int y) {
    const double tileX = static_cast<double>(x % kMicroDotTile) + 0.5;
    const double tileY = static_cast<double>(y % kMicroDotTile) + 0.5;
    const double centerX = tileX - kMicroDotCenterX;
    const double centerY = tileY - kMicroDotCenterY;
    const double cornerX = std::min(tileX, kMicroDotTile - tileX);
    const double cornerY = std::min(tileY, kMicroDotTile - tileY);
    const Rgb highlighted = Mix(kLightCardBase, kLightRim,
        kMicroDotHighlightAlpha * DotCoverage(cornerX, cornerY));
    return Mix(highlighted, Rgb{0, 0, 0}, kMicroDotInkAlpha * DotCoverage(centerX, centerY));
}

double WindowEdgeFade(const PanelSize& size, int wx, int wy, double fade) {
    return std::clamp(std::min({static_cast<double>(wx), static_cast<double>(wy),
        static_cast<double>(size.WindowWidth()) - 1.0 - wx,
        static_cast<double>(size.WindowHeight()) - 1.0 - wy}) / fade, 0.0, 1.0);
}

constexpr bool PedalsDrawn(GMeterDisplayMode mode) { return mode == GMeterDisplayMode::Detailed; }

PanelLayerInputs BuildLayerInputs(const MainPanelRequest& request, const PanelLayoutChoice& layout,
    const PanelGeometry& geometry) {
    PanelLayerInputs inputs;
    inputs.background.lightTheme = request.lightTheme;
    inputs.background.width = geometry.CompositeWidth();
    inputs.background.height = geometry.main.height;
    inputs.base.layout = layout;
    inputs.base.geometry = geometry;
    inputs.base.lightTheme = request.lightTheme;
    inputs.base.language = ClampedLanguage(request.language);
    inputs.base.useMph = request.useMph;
    inputs.base.speedLimitMps = request.speedLimitMps;
    inputs.dynamic.reading = request.gForce;
    inputs.dynamic.pedals = PedalsDrawn(request.gMeterDisplayMode) ? request.pedals : PedalInput{};
    inputs.dynamic.accelerationUnit = request.accelerationUnit;
    inputs.dynamic.gMeterDisplayMode = request.gMeterDisplayMode;
    inputs.dynamic.lightTheme = request.lightTheme;
    inputs.dynamic.language = ClampedLanguage(request.language);
    inputs.dynamic.geometry = geometry;
    inputs.mainSurface.size = geometry.main;
    inputs.mainSurface.lightTheme = request.lightTheme;
    inputs.mainSurface.dragMode = request.dragMode;
    inputs.cardSurface.size = geometry.card;
    inputs.cardSurface.lightTheme = request.lightTheme;
    inputs.cardSurface.dragMode = request.dragMode;
    return inputs;
}

constexpr LayerSet MainLayerSet(const PanelLayoutChoice& layout) {
    return LayerSet{true, true, layout.showGMeter && !layout.gMeterSeparate, true};
}

constexpr LayerSet CardLayerSet(const PanelLayoutChoice& layout) {
    return LayerSet{false, true, layout.showGMeter, true};
}

constexpr bool FrameUpdated(const LayerSet& layers, const LayerChanges& changes, bool surfaceChanged) {
    return (layers.background && changes.background) || (layers.base && changes.base) ||
        (layers.dynamic && changes.dynamic) || (layers.surface && surfaceChanged);
}

constexpr const Palette& PaletteFor(bool lightTheme) { return lightTheme ? kLightPalette : kDarkPalette; }

constexpr const UiText* TextFor(int language) { return &kTexts[ClampedLanguage(language)]; }

std::vector<uint32_t> BuildPanelBackground(const BackgroundInput& input, const Texture* carbon) {
    const int width = input.width;
    const int height = input.height;
    const bool woven = carbon && carbon->Valid();
    std::vector<uint32_t> background(static_cast<size_t>(width) * height, 0);
    for (int y = 0; y < height; ++y) {
        const double t = static_cast<double>(y) / (height - 1.0);
        for (int x = 0; x < width; ++x) {
            if (input.lightTheme) {
                background[static_cast<size_t>(y) * width + x] = Pack(LightCardPixel(x, y));
                continue;
            }
            const Rgb weave = woven ? carbon->At(x % carbon->width, y % carbon->height) : Rgb{52, 56, 60};
            const double dx = std::abs(x - width / 2.0) / (width / 2.0);
            const double light = (0.50 + 0.24 * (1.0 - t)) * (1.0 - 0.16 * dx * dx);
            const Rgb tinted{static_cast<int>(weave.r * light) + 5, static_cast<int>(weave.g * light) + 8,
                static_cast<int>(weave.b * light) + 12};
            background[static_cast<size_t>(y) * width + x] = Pack(Scale(tinted, 1.0));
        }
    }
    return background;
}

bool BuildPanelSurface(Surface& s, const SurfaceInput& input) {
    const PanelSize& size = input.size;
    if (s.size == size && !s.mask.empty()) return false;
    s.size = size;
    const int width = size.width;
    const int height = size.height;
    const int margin = size.margin;
    s.panel.assign(static_cast<size_t>(width) * height, 0);
    s.frame.Create(size.WindowWidth(), size.WindowHeight());

    s.mask.assign(static_cast<size_t>(width) * height, 0);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const size_t i = static_cast<size_t>(y) * width + x;
            const double d = SdRoundRect(x + 0.5, y + 0.5, 0, 0, width, height, kPanelRadius);
            s.mask[i] = static_cast<uint8_t>(std::lround(std::clamp(0.5 - d, 0.0, 1.0) * 255.0));
        }
    auto shadowLayer = [width, height, margin](int wx, int wy, double yOffset, double opacity, double spread) {
        const double d = SdRoundRect(wx + 0.5, wy + 0.5, margin, margin + yOffset,
            margin + static_cast<double>(width), margin + static_cast<double>(height) + yOffset, kPanelRadius);
        return opacity * std::exp(-std::max(d, 0.0) / spread);
    };
    s.shadow.assign(static_cast<size_t>(size.WindowWidth()) * size.WindowHeight(), 0.0f);
    for (int wy = 0; wy < size.WindowHeight(); ++wy)
        for (int wx = 0; wx < size.WindowWidth(); ++wx) {
            const double farAlpha = shadowLayer(wx, wy, kShadowFarOffset, kShadowFarAlpha, kShadowFarSpread);
            const double nearAlpha = shadowLayer(wx, wy, kShadowNearOffset, kShadowNearAlpha, kShadowNearSpread);
            const double combined = 1.0 - (1.0 - farAlpha) * (1.0 - nearAlpha);
            s.shadow[static_cast<size_t>(wy) * size.WindowWidth() + wx] =
                static_cast<float>(combined * WindowEdgeFade(size, wx, wy, kShadowEdgeFade));
        }
    return true;
}

Rgb VioletFrame(double t) { return Mix(Rgb{136, 108, 255}, Rgb{84, 54, 214}, t); }

void DrawSpeedLimitSign(HDC dc, PixelTarget target, const BaseInput& input, const PanelFonts& fonts,
    const PanelRegion& region) {
    const double cx = RegionCentreX(region);
    const double cy = RegionCentreY(region);
    const double r = region.Width() / 2.0;
    FillShape(target, cx - r - 5, cy - r - 3, cx + r + 5, cy + r + 7,
        [=](double px, double py) { return SdCircle(px, py, cx, cy + 1.5, r); }, Solid({0, 0, 0}),
        std::min(1.0, PaletteFor(input.lightTheme).shadowAlpha * 1.1), 3.0);
    FillShape(target, cx - r, cy - r, cx + r, cy + r,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, r); },
        [=](double, double py) { return Mix(Rgb{240, 62, 62}, Rgb{196, 28, 36}, (py - (cy - r)) / (2 * r)); });
    const double inner = r - 5.0;
    FillShape(target, cx - inner, cy - inner, cx + inner, cy + inner,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, inner); },
        [=](double, double py) { return Mix(Rgb{252, 252, 250}, Rgb{226, 230, 232}, (py - (cy - inner)) / (2 * inner)); });

    const bool hasLimit = input.speedLimitMps.has_value();
    const long limitKmh = hasLimit ?
        std::lround(SpeedInUnits(static_cast<double>(*input.speedLimitMps), input.useMph)) : 0;
    wchar_t limitText[16] = L"--";
    if (hasLimit) _snwprintf_s(limitText, _countof(limitText), _TRUNCATE, L"%ld", limitKmh);
    const int icx = static_cast<int>(cx), icy = static_cast<int>(cy);
    DrawTextIn(dc, limitKmh >= 100 ? fonts.limitWide : fonts.limit, RGB(22, 26, 30), limitText,
        RECT{icx - 20, icy - 13, icx + 20, icy + 14}, DT_CENTER);
}

Rgb GComfortColor(double g) {
    return g < kGComfortGood ? kGood : (g < kGComfortCaution ? kCaution : kWarning);
}

constexpr Rgb LatAxisColor(bool light) { return light ? Rgb{26, 115, 232} : Rgb{86, 194, 255}; }
constexpr Rgb LonAxisColor(bool light) { return light ? Rgb{103, 65, 217} : Rgb{177, 151, 252}; }

constexpr double kDividerAlpha = 0.12;

void DrawBidirectionalCenterTick(PixelTarget target, const PanelRegion& band, bool light) {
    const double top = RegionTop(band);
    const double bottom = RegionBottom(band);
    const double cx = (RegionLeft(band) + RegionRight(band)) / 2.0;
    const Rgb color = light ? Rgb{0, 0, 0} : Rgb{255, 255, 255};
    const double alpha = light ? 0.35 : 0.45;
    FillShape(target, cx - 2.0, top - 1.0, cx + 2.0, bottom + 1.0,
        [=](double px, double py) {
            return std::max(std::abs(px - cx) - 0.75, std::max(top - py, py - bottom));
        }, Solid(color), alpha);
}

void DrawBidirectionalTrack(PixelTarget target, const PanelRegion& band, bool light) {
    const double left = RegionLeft(band);
    const double top = RegionTop(band);
    const double right = RegionRight(band);
    const double bottom = RegionBottom(band);
    const double radius = (bottom - top) / 2.0;
    const Rgb color = light ? Rgb{0, 0, 0} : Rgb{255, 255, 255};
    FillShape(target, left - 1.0, top - 1.0, right + 1.0, bottom + 1.0,
        [=](double px, double py) { return SdRoundRect(px, py, left, top, right, bottom, radius); },
        Solid(color), 0.10);
}

constexpr double kPedalDeadzone = 0.005;
constexpr double kCursorHalfWidth = 1.25;
constexpr double kCursorOutsetY = 2.0;
constexpr double kCursorRadius = 1.0;

void DrawPedalCursor(PixelTarget target, const PanelRegion& band, double cursorX, Rgb coreColor, Rgb glowColor, bool light) {
    const double left = cursorX - kCursorHalfWidth;
    const double right = cursorX + kCursorHalfWidth;
    const double top = RegionTop(band) - kCursorOutsetY;
    const double bottom = RegionBottom(band) + kCursorOutsetY;
    FillShape(target, left - 4.0, top - 4.0, right + 4.0, bottom + 4.0,
        [=](double px, double py) { return SdRoundRect(px, py, left, top, right, bottom, kCursorRadius); },
        Solid(glowColor), light ? 0.45 : 0.70, 3.0);
    if (!light) {
        FillShape(target, left - 2.0, top - 2.0, right + 2.0, bottom + 2.0,
            [=](double px, double py) { return SdRoundRect(px, py, left, top, right, bottom, kCursorRadius); },
            Solid(Rgb{255, 255, 255}), 0.45, 1.0);
    }
    FillShape(target, left - 1.0, top - 1.0, right + 1.0, bottom + 1.0,
        [=](double px, double py) { return SdRoundRect(px, py, left, top, right, bottom, kCursorRadius); },
        Solid(coreColor), 1.0);
}

void DrawPedalCursors(PixelTarget target, const PanelRegion& band, const PedalInput& pedals, bool light) {
    const double cx = (RegionLeft(band) + RegionRight(band)) / 2.0;
    const double halfSpan = (RegionRight(band) - RegionLeft(band)) / 2.0;
    struct CursorSpec {
        std::optional<float> input;
        double direction;
        Rgb core;
        Rgb glow;
    };
    const CursorSpec specs[] = {
        {pedals.brake, -1.0, light ? Rgb{220, 38, 38} : Rgb{255, 82, 82}, light ? Rgb{220, 38, 38} : Rgb{255, 23, 68}},
        {pedals.throttle, 1.0, light ? Rgb{22, 163, 74} : Rgb{74, 222, 128}, light ? Rgb{22, 163, 74} : Rgb{34, 197, 94}},
    };
    for (const CursorSpec& spec : specs) {
        if (!spec.input || static_cast<double>(*spec.input) <= kPedalDeadzone) continue;
        const double ratio = std::clamp(static_cast<double>(*spec.input), 0.0, 1.0);
        DrawPedalCursor(target, band, cx + spec.direction * ratio * halfSpan, spec.core, spec.glow, light);
    }
}

void DrawBidirectionalBar(PixelTarget target, const PanelRegion& band,
    double valueG, bool available, Rgb startColor, Rgb endColor, bool light) {
    if (available && valueG != 0.0) {
        const double left = RegionLeft(band);
        const double top = RegionTop(band);
        const double right = RegionRight(band);
        const double bottom = RegionBottom(band);
        const double ratio = std::clamp(std::abs(valueG) / kGFullScale, 0.0, 1.0);
        const double cx = (left + right) / 2.0;
        const double span = ((right - left) / 2.0) * ratio;
        if (span >= 0.5) {
            const double fillLeft = valueG > 0.0 ? cx : cx - span;
            const double fillRight = valueG > 0.0 ? cx + span : cx;
            const double radius = (bottom - top) / 2.0;
            const bool positive = valueG > 0.0;
            const double pillLeft = positive ? std::min(fillLeft - radius, fillRight - 2.0 * radius) : fillLeft;
            const double pillRight = positive ? fillRight : std::max(fillRight + radius, fillLeft + 2.0 * radius);
            FillShape(target, fillLeft - 1.0, top - 1.0, fillRight + 1.0, bottom + 1.0,
                [=](double px, double py) {
                    const double capD = SdRoundRect(px, py, pillLeft, top, pillRight, bottom, radius);
                    const double centerClip = positive ? (fillLeft - px) : (px - fillRight);
                    return std::max(capD, centerClip);
                },
                [=](double px, double) {
                    const double width = std::max(1.0, fillRight - fillLeft);
                    const double t = positive ? (px - fillLeft) / width : (fillRight - px) / width;
                    return Mix(startColor, endColor, t);
                });
        }
    }
    DrawBidirectionalCenterTick(target, band, light);
}

int MeasureTextWidth(HDC dc, HFONT font, const wchar_t* text) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text, static_cast<int>(wcslen(text)), &size);
    SelectObject(dc, oldFont);
    return size.cx;
}

constexpr double DialRightAxis(double bodyRight) { return -bodyRight; }

constexpr double LongitudinalForwardAxis(double bodyBackward) { return -bodyBackward; }

void GDialPoint(double centerX, double centerY, double right, double forward, double& x, double& y) {
    constexpr double scale = (kGFaceRadius - 4.0) / kGFullScale;
    double dx = right * scale, dy = -forward * scale;
    const double length = std::hypot(dx, dy);
    constexpr double limit = kGFaceRadius - 4.0;
    if (length > limit) { dx *= limit / length; dy *= limit / length; }
    x = centerX + dx;
    y = centerY + dy;
}

void DrawGMeterDial(HDC dc, PixelTarget target, const BaseInput& input, const PanelFonts& fonts,
    const Texture* metal) {
    GdiFlush();
    const Palette& pal = PaletteFor(input.lightTheme);
    const UiText* text = TextFor(input.language);
    const PanelRegion& dial = input.geometry.regions.gMeterDial;
    const int compositeWidth = input.geometry.CompositeWidth();
    const double cx = RegionCentreX(dial);
    const double cy = RegionCentreY(dial);
    const double R = dial.Height() / 2.0;
    constexpr double F = kGFaceRadius;
    FillShape(target, cx - R - 5, cy - R - 3, cx + R + 5, cy + R + 7,
        [=](double px, double py) { return SdCircle(px, py, cx, cy + 1.5, R); }, Solid({0, 0, 0}), pal.shadowAlpha, 3.0);
    FillShape(target, cx - R, cy - R, cx + R, cy + R,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, R); },
        [=](double px, double py) {
            if (pal.light) return VioletFrame((py - (cy - R)) / (2 * R));
            const bool woven = metal && metal->Valid();
            const Rgb base = woven ?
                metal->At(static_cast<int>(px - (cx - R)), static_cast<int>(py - (cy - R))) : Rgb{150, 156, 162};
            return Scale(base, 1.12 - 0.38 * (py - (cy - R)) / (2 * R));
        });
    const Rgb faceTop = pal.light ? kLightFaceTop : Rgb{34, 39, 45};
    const Rgb faceBottom = pal.light ? kLightFaceBottom : Rgb{12, 14, 17};
    FillShape(target, cx - F, cy - F, cx + F, cy + F,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, F); },
        [=](double, double py) { return Mix(faceTop, faceBottom, (py - (cy - F)) / (2 * F)); });
    FillShape(target, cx - F, cy - F, cx + F, cy + F,
        [=](double px, double py) { const double d = SdCircle(px, py, cx, cy, F); return std::max(d, -(d + 1.0)); },
        Solid({0, 0, 0}), pal.light ? 0.18 : 0.6);
    constexpr double scale = (F - 4.0) / kGFullScale;
    FillShape(target, cx - F, cy - F, cx + F, cy + F,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, kGComfortGood * scale); }, Solid(kGood), 0.10);
    for (const double g : {kGFullScale / 2.0, kGFullScale}) {
        const double r = g * scale;
        FillShape(target, cx - r - 2, cy - r - 2, cx + r + 2, cy + r + 2,
            [=](double px, double py) { return std::abs(SdCircle(px, py, cx, cy, r)) - 0.5; },
            Solid(pal.tick), g == kGFullScale ? 0.35 : 0.22);
    }
    FillShape(target, cx - F, cy - 1, cx + F, cy + 1,
        [=](double px, double py) { return SdSegment(px, py, cx - F + 3, cy, cx + F - 3, cy, 0.5); }, Solid(pal.tick), 0.22);
    FillShape(target, cx - 1, cy - F, cx + 1, cy + F,
        [=](double px, double py) { return SdSegment(px, py, cx, cy - F + 3, cx, cy + F - 3, 0.5); }, Solid(pal.tick), 0.22);

    if (input.layout.gMeterDisplayMode == GMeterDisplayMode::Compact) {
        const int rightEdge = compositeWidth - kCompactRightPad;
        DrawTextIn(dc, fonts.compactLabel, Ref(pal.textLabel), L"LAT",
            RECT{DialTextLeft(dial, kCompactTextInset), 29, rightEdge, 41}, DT_RIGHT);
        DrawTextIn(dc, fonts.compactLabel, Ref(pal.textLabel), L"LON",
            RECT{DialTextLeft(dial, kCompactTextInset), 61, rightEdge, 73}, DT_RIGHT);
    } else if (input.layout.gMeterDisplayMode == GMeterDisplayMode::Detailed) {
        const PanelRegions& regions = input.geometry.regions;
        DrawBidirectionalTrack(target, regions.latitudeBand, pal.light);
        DrawBidirectionalTrack(target, regions.longitudeBand, pal.light);
        const PanelRegion& divider = regions.divider;
        const Rgb dividerColor = pal.light ? Rgb{0, 0, 0} : Rgb{255, 255, 255};
        for (int y = divider.top; y < divider.bottom; ++y)
            for (int x = divider.left; x < divider.right; ++x)
                BlendPixel(target, x, y, dividerColor, kDividerAlpha);
        DrawHeading(dc, fonts.label, pal.textLabel, text->gForce, RegionRect(regions.header), DT_CENTER);
        DrawTextIn(dc, fonts.compactLabel, Ref(pal.textLabel), L"LAT",
            RegionRect(regions.latitudeCaption), DT_LEFT);
        DrawTextIn(dc, fonts.compactLabel, Ref(pal.textLabel), L"LON",
            RegionRect(regions.longitudeCaption), DT_LEFT);
        DrawHeading(dc, fonts.compactLabel, pal.textLabel, text->peak, RegionRect(regions.peakCaption),
            DT_LEFT);
    } else {
        const PanelRegions& regions = input.geometry.regions;
        DrawHeading(dc, fonts.label, pal.textLabel, text->gForce, RegionRect(regions.header), DT_CENTER);
        DrawHeading(dc, fonts.smallLabel, pal.textLabel, text->peak, RegionRect(regions.peakCaption), DT_LEFT);
    }
}

void DrawGMeterDynamic(HDC dc, PixelTarget target, const DynamicInput& input, const PanelFonts& fonts) {
    const GForceReading& reading = input.reading;
    const bool available = reading.available;
    const PanelRegion& dial = input.geometry.regions.gMeterDial;
    const double dialCentreX = RegionCentreX(dial);
    const double dialCentreY = RegionCentreY(dial);
    const int compositeWidth = input.geometry.CompositeWidth();
    const Palette& pal = PaletteFor(input.lightTheme);
    const UiText* text = TextFor(input.language);
    const bool light = pal.light;
    if (available) {
        const int sampleCount = static_cast<int>(reading.trail.size());
        for (int index = 0; index < sampleCount - 1; ++index) {
            const Vec2& sample = reading.trail[static_cast<size_t>(index)];
            double x = 0.0, y = 0.0;
            GDialPoint(dialCentreX, dialCentreY, DialRightAxis(sample.x), sample.z, x, y);
            const double age = (static_cast<double>(sampleCount) - 1.0 - index) / kGTrailLength;
            FillShape(target, x - 3, y - 3, x + 3, y + 3, [=](double px, double py) { return SdCircle(px, py, x, y, 1.6); },
                Solid(pal.accent), 0.45 * (1.0 - age));
        }
        double x = 0.0, y = 0.0;
        GDialPoint(dialCentreX, dialCentreY, DialRightAxis(reading.bodyG.x), reading.bodyG.z, x, y);
        const Rgb color = GComfortColor(reading.magnitude);
        FillShape(target, x - 9, y - 9, x + 9, y + 9, [=](double px, double py) { return SdCircle(px, py, x, y, 4.5); },
            Solid(color), 0.35, 4.0);
        FillShape(target, x - 6, y - 6, x + 6, y + 6, [=](double px, double py) { return SdCircle(px, py, x, y, 4.2); },
            [=](double, double py) { return Mix(Scale(color, 1.2), Scale(color, 0.8), (py - (y - 4.2)) / 8.4); });
    }

    if (input.gMeterDisplayMode == GMeterDisplayMode::Compact) {
        wchar_t peakValue[16] = L"--";
        wchar_t latValue[16] = L"--";
        wchar_t lonValue[16] = L"--";
        if (available) {
            FormatAccelerationValue(peakValue, _countof(peakValue), reading.peak, input.accelerationUnit);
            FormatSignedAccelerationValue(latValue, _countof(latValue),
                static_cast<double>(reading.bodyG.x), input.accelerationUnit);
            FormatSignedAccelerationValue(lonValue, _countof(lonValue),
                LongitudinalForwardAxis(static_cast<double>(reading.bodyG.z)), input.accelerationUnit);
        }
        wchar_t maxText[32]{};
        _snwprintf_s(maxText, _countof(maxText), _TRUNCATE, L"%ls %ls", text->peak, peakValue);
        const int leftEdge = input.geometry.CardColumnLeft() + kCompactLeftPad;
        const int rightEdge = compositeWidth - kCompactRightPad;
        const int headerSpan = rightEdge - leftEdge;
        constexpr int kHeaderGap = 5;
        HFONT headerFont = fonts.compactHeader;
        if (MeasureTextWidth(dc, headerFont, text->gForce) +
            MeasureTextWidth(dc, headerFont, maxText) + kHeaderGap > headerSpan) {
            headerFont = fonts.compactHeaderNarrow;
        }
        const int maxWidth = MeasureTextWidth(dc, headerFont, maxText);
        const int maxLeft = std::max(leftEdge + 24, rightEdge - maxWidth - 1);
        DrawTextIn(dc, headerFont, Ref(pal.textLabel), text->gForce,
            RECT{leftEdge, 6, maxLeft - 3, 24}, DT_LEFT | DT_END_ELLIPSIS);
        const Rgb peakColor = available ? GComfortColor(reading.peak) : pal.textLabel;
        DrawTextIn(dc, headerFont, Ref(peakColor), maxText,
            RECT{maxLeft, 6, rightEdge, 24}, DT_RIGHT);
        const Rgb latColor = available ? LatAxisColor(light) : pal.textLabel;
        const Rgb lonColor = available ? LonAxisColor(light) : pal.textLabel;
        const int valueSpan = rightEdge - DialTextLeft(dial, kCompactTextInset);
        HFONT latFont = MeasureTextWidth(dc, fonts.compactValue, latValue) > valueSpan
            ? fonts.smallLabel : fonts.compactValue;
        HFONT lonFont = MeasureTextWidth(dc, fonts.compactValue, lonValue) > valueSpan
            ? fonts.smallLabel : fonts.compactValue;
        DrawTextIn(dc, latFont, Ref(latColor), latValue,
            RECT{DialTextLeft(dial, kCompactTextInset), 40, rightEdge, 59}, DT_RIGHT);
        DrawTextIn(dc, lonFont, Ref(lonColor), lonValue,
            RECT{DialTextLeft(dial, kCompactTextInset), 72, rightEdge, 91}, DT_RIGHT);
        GdiFlush();
        return;
    }

    if (input.gMeterDisplayMode == GMeterDisplayMode::Detailed) {
        const PanelRegions& regions = input.geometry.regions;
        const double longitudinalG = LongitudinalForwardAxis(static_cast<double>(reading.bodyG.z));
        wchar_t latValue[16] = L"--";
        wchar_t lonValue[16] = L"--";
        wchar_t peakValue[16] = L"--";
        if (available) {
            FormatSignedAccelerationValue(latValue, _countof(latValue),
                static_cast<double>(reading.bodyG.x), input.accelerationUnit);
            FormatSignedAccelerationValue(lonValue, _countof(lonValue),
                longitudinalG, input.accelerationUnit);
            FormatAccelerationValue(peakValue, _countof(peakValue), reading.peak, input.accelerationUnit);
        }
        const Rgb latColor = available ? LatAxisColor(light) : pal.textLabel;
        const Rgb lonColor = available ? LonAxisColor(light) : pal.textLabel;
        const Rgb peakColor = available ? GComfortColor(reading.peak) : pal.textLabel;
        DrawTextIn(dc, fonts.detailedValue, Ref(latColor), latValue, RegionRect(regions.latitudeValue),
            DT_RIGHT);
        DrawTextIn(dc, fonts.detailedValue, Ref(lonColor), lonValue, RegionRect(regions.longitudeValue),
            DT_RIGHT);
        DrawTextIn(dc, fonts.detailedValue, Ref(peakColor), peakValue, RegionRect(regions.peakValue),
            DT_RIGHT);
        GdiFlush();
        DrawBidirectionalBar(target, regions.latitudeBand,
            static_cast<double>(reading.bodyG.x), available,
            light ? Rgb{26, 115, 232} : Rgb{43, 142, 255},
            light ? Rgb{77, 171, 247} : Rgb{86, 194, 255}, light);
        DrawBidirectionalBar(target, regions.longitudeBand,
            longitudinalG, available,
            light ? Rgb{91, 61, 245} : Rgb{124, 92, 255},
            light ? Rgb{132, 94, 247} : Rgb{177, 151, 252}, light);
        DrawPedalCursors(target, regions.longitudeBand, input.pedals, light);
        GdiFlush();
        return;
    }

    wchar_t current[16] = L"--";
    wchar_t peak[16] = L"--";
    Rgb currentColor = pal.textLabel;
    if (available) {
        FormatAccelerationValue(current, _countof(current), reading.magnitude, input.accelerationUnit);
        FormatAccelerationValue(peak, _countof(peak), reading.peak, input.accelerationUnit);
        currentColor = GComfortColor(reading.magnitude);
    }
    const PanelRegions& regions = input.geometry.regions;
    DrawTextIn(dc, fonts.gForceValue, Ref(currentColor), current, RegionRect(regions.currentValue), DT_LEFT);
    DrawTextIn(dc, fonts.gForcePeak,
        Ref(available ? GComfortColor(reading.peak) : pal.textLabel), peak, RegionRect(regions.peakValue),
        DT_LEFT);
    GdiFlush();
}

void PaintPanelBase(HDC dc, uint32_t* canvasPixels, const BaseInput& input, const PanelFonts& fonts,
    const Texture* metal, std::vector<uint32_t>& panelBase) {
    const int width = input.geometry.CompositeWidth();
    const int height = input.geometry.main.height;
    const PixelTarget target{canvasPixels, width, height};
    const PanelRegion& unitLabel = input.geometry.regions.unitLabel;

    DrawSpeedLimitSign(dc, target, input, fonts, input.geometry.regions.speedSign);
    DrawGMeterDial(dc, target, input, fonts, metal);

    DrawTextIn(dc, fonts.unit, Ref(PaletteFor(input.lightTheme).textLabel),
        SpeedUnitText(TextFor(input.language), input.useMph),
        RECT{unitLabel.left, unitLabel.top, unitLabel.right, unitLabel.bottom}, DT_CENTER);

    GdiFlush();

    panelBase.assign(canvasPixels, canvasPixels + static_cast<size_t>(width) * height);
}

void CopyPanelColumns(Surface& s, const uint32_t* source, int sourceWidth, int x0, int x1, int to) {
    for (int y = 0; y < s.size.height; ++y)
        std::copy(source + static_cast<size_t>(y) * sourceWidth + x0,
            source + static_cast<size_t>(y) * sourceWidth + x1,
            s.panel.begin() + static_cast<size_t>(y) * s.size.width + to);
}

void FinishPanelSurface(Surface& s, const SurfaceInput& input) {
    const Palette& pal = PaletteFor(input.lightTheme);
    const PixelTarget target{s.panel.data(), s.size.width, s.size.height};
    const double rimWidth = input.dragMode ? kDragRimWidth : static_cast<double>(kPanelRimWidth);
    const double w = s.size.width, h = s.size.height;
    FillShape(target, 0, 0, w, h,
        [=](double px, double py) {
            const double d = SdRoundRect(px, py, 0, 0, w, h, kPanelRadius);
            return std::max(d, -(d + rimWidth));
        }, Solid(input.dragMode ? pal.accent : pal.rim),
        input.dragMode ? kDragRimAlpha : pal.rimAlpha);
    if (input.lightTheme && !input.dragMode) {
        constexpr double highlightTop = static_cast<double>(kPanelRimWidth);
        constexpr double highlightBottom = highlightTop + 1.0;
        FillShape(target, 0, highlightTop, w, highlightBottom,
            [=](double px, double py) { return SdRoundRect(px, py, 0, 0, w, h, kPanelRadius); },
            Solid(kLightRim), kTopHighlightAlpha);
    }

    for (size_t i = 0; i < s.mask.size(); ++i) {
        const uint32_t a = s.mask[i];
        const uint32_t p = s.panel[i];
        const uint32_t r = ((p >> 16) & 255) * a / 255;
        const uint32_t g = ((p >> 8) & 255) * a / 255;
        const uint32_t b = (p & 255) * a / 255;
        s.panel[i] = (a << 24) | (r << 16) | (g << 8) | b;
    }
}

void ComposePanelFrame(Surface& s, const SurfaceInput& input) {
    if (!s.frame.Pixels()) return;
    const PanelSize& size = input.size;
    const int margin = size.margin;
    for (int wy = 0; wy < size.WindowHeight(); ++wy) {
        uint32_t* row = s.frame.Pixels() + static_cast<size_t>(wy) * size.WindowWidth();
        const int py = wy - margin;
        for (int wx = 0; wx < size.WindowWidth(); ++wx) {
            uint32_t a = 0, r = 0, g = 0, b = 0;
            if (input.lightTheme)
                a = static_cast<uint32_t>(std::lround(s.shadow[static_cast<size_t>(wy) * size.WindowWidth() + wx] * 255.0));
            const int px = wx - margin;
            if (px >= 0 && py >= 0 && px < size.width && py < size.height) {
                const uint32_t p = s.panel[static_cast<size_t>(py) * size.width + px];
                const uint32_t pa = p >> 24;
                const uint32_t keep = 255 - pa;
                a = pa + a * keep / 255;
                r = ((p >> 16) & 255) + r * keep / 255;
                g = ((p >> 8) & 255) + g * keep / 255;
                b = (p & 255) + b * keep / 255;
            }
            row[wx] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
}

void UpdateSurfaceFrame(Surface& s, const uint32_t* source, int sourceWidth, const SurfaceInput& input,
    int x0, int x1) {
    CopyPanelColumns(s, source, sourceWidth, x0, x1, 0);
    FinishPanelSurface(s, input);
    ComposePanelFrame(s, input);
}

void BlendPremultiplied(PixelTarget target, const SurfaceFrame& source, int x, int y,
    const std::optional<RECT>& clip) {
    const uint32_t* src = source.Pixels();
    if (!src || !target.pixels) return;
    const int srcW = source.WindowWidth();
    const int srcH = source.WindowHeight();
    for (int sy = 0; sy < srcH; ++sy) {
        const int ty = y + sy;
        if (ty < 0 || ty >= target.height || (clip && (ty < clip->top || ty >= clip->bottom))) continue;
        for (int sx = 0; sx < srcW; ++sx) {
            const int tx = x + sx;
            if (tx < 0 || tx >= target.width || (clip && (tx < clip->left || tx >= clip->right))) continue;
            const uint32_t p = src[static_cast<size_t>(sy) * srcW + sx];
            const uint32_t alpha = p >> 24;
            if (alpha == 0) continue;
            uint32_t& destination = target.pixels[static_cast<size_t>(ty) * target.width + tx];
            const uint32_t keep = 255 - alpha;
            const uint32_t r = std::min(255u, ((p >> 16) & 255) + ((destination >> 16) & 255) * keep / 255);
            const uint32_t g = std::min(255u, ((p >> 8) & 255) + ((destination >> 8) & 255) * keep / 255);
            const uint32_t b = std::min(255u, (p & 255) + (destination & 255) * keep / 255);
            destination = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    }
}

SurfaceFrame MakeSurfaceFrame(const Surface& surface, bool active, bool updated) {
    return SurfaceFrame(surface.frame.Pixels(), surface.size, surface.frame.Dc(), active, updated);
}

}

void PanelFrames::BlitPreview(uint32_t* pixels, int width, int height, int panelX, int panelY,
    const std::optional<RECT>& clip) const {
    const PixelTarget target{pixels, width, height};
    const int margin = geometry.main.margin;
    BlendPremultiplied(target, main, panelX - margin, panelY - margin, clip);
    if (!gCard.Active()) return;
    BlendPremultiplied(target, gCard, panelX + main.PanelWidth() + geometry.cardGap - margin, panelY - margin, clip);
}

struct MainPanelCompositor::CompositorState {
    explicit CompositorState(PanelTextures panelTextures);
    ~CompositorState();
    CompositorState(const CompositorState&) = delete;
    CompositorState& operator=(const CompositorState&) = delete;
    CompositorState(CompositorState&&) = delete;
    CompositorState& operator=(CompositorState&&) = delete;

    PanelFrames Render(const MainPanelRequest& request);

    Canvas canvas;
    Surface mainSurface;
    Surface cardSurface;
    std::vector<uint32_t> background;
    std::vector<uint32_t> panelBase;
    PanelFonts fonts;
    PanelTextures textures;
    std::optional<BackgroundInput> backgroundInput;
    std::optional<BaseInput> baseInput;
    std::optional<DynamicInput> dynamicInput;
    std::optional<SurfaceInput> mainSurfaceInput;
    std::optional<SurfaceInput> cardSurfaceInput;
};

MainPanelCompositor::CompositorState::CompositorState(PanelTextures panelTextures)
    : textures(std::move(panelTextures)) {
    fonts.label = MakeFont(14, true);
    fonts.gForcePeak = MakeFont(16, false);
    fonts.smallLabel = MakeFont(13, true);
    fonts.unit = MakeFont(14, true);
    fonts.limit = MakeFont(23, true);
    fonts.limitWide = MakeFont(18, true);
    fonts.gForceValue = MakeFont(20, true);
    fonts.compactHeader = MakeFont(11, true);
    fonts.compactHeaderNarrow = MakeFont(10, true);
    fonts.compactLabel = MakeFont(11, true);
    fonts.compactValue = MakeFont(16, true);
    fonts.detailedValue = MakeFont(15, true);
}

MainPanelCompositor::CompositorState::~CompositorState() {
    for (HFONT font : {fonts.label, fonts.gForcePeak, fonts.smallLabel, fonts.unit, fonts.limit,
             fonts.limitWide, fonts.gForceValue, fonts.compactHeader, fonts.compactHeaderNarrow,
             fonts.compactLabel, fonts.compactValue, fonts.detailedValue}) {
        if (font) DeleteObject(font);
    }
}

PanelFrames MainPanelCompositor::CompositorState::Render(const MainPanelRequest& request) {
    const PanelLayoutChoice choice{request.showGMeter, request.gMeterSeparate, request.gMeterDisplayMode};
    const PanelGeometry geometry = LayoutPanels(choice);
    const PanelLayerInputs inputs = BuildLayerInputs(request, choice, geometry);
    const int compositeWidth = geometry.CompositeWidth();
    const int panelHeight = geometry.main.height;
    if (!canvas.Create(compositeWidth, panelHeight)) return PanelFrames{};

    BuildPanelSurface(mainSurface, inputs.mainSurface);
    BuildPanelSurface(cardSurface, inputs.cardSurface);

    LayerChanges changes;
    changes.background = !backgroundInput || !(*backgroundInput == inputs.background);
    changes.base = !baseInput || !(*baseInput == inputs.base);
    changes.dynamic = !dynamicInput || !(*dynamicInput == inputs.dynamic);

    if (changes.background) background = BuildPanelBackground(inputs.background, &textures.carbon);
    if (changes.base) {
        std::copy(background.begin(), background.end(), canvas.Pixels());
        PaintPanelBase(canvas.Dc(), canvas.Pixels(), inputs.base, fonts, &textures.metal, panelBase);
    }

    const bool mainSurfaceChanged = !mainSurfaceInput || !(*mainSurfaceInput == inputs.mainSurface);
    const bool cardSurfaceChanged = !cardSurfaceInput || !(*cardSurfaceInput == inputs.cardSurface);
    const bool mainUpdated = FrameUpdated(MainLayerSet(choice), changes, mainSurfaceChanged);
    const bool cardUpdated =
        choice.CardShown() && FrameUpdated(CardLayerSet(choice), changes, cardSurfaceChanged);

    if (mainUpdated || cardUpdated) {
        std::copy(panelBase.begin(), panelBase.end(), canvas.Pixels());
        if (request.showGMeter) {
            const PixelTarget target{canvas.Pixels(), compositeWidth, panelHeight};
            DrawGMeterDynamic(canvas.Dc(), target, inputs.dynamic, fonts);
        }
    }

    if (mainUpdated)
        UpdateSurfaceFrame(mainSurface, canvas.Pixels(), compositeWidth, inputs.mainSurface, 0,
            geometry.main.width);
    if (cardUpdated)
        UpdateSurfaceFrame(cardSurface, canvas.Pixels(), compositeWidth, inputs.cardSurface,
            geometry.CardColumnLeft(), compositeWidth);

    backgroundInput = inputs.background;
    baseInput = inputs.base;
    dynamicInput = inputs.dynamic;
    mainSurfaceInput = inputs.mainSurface;
    cardSurfaceInput = inputs.cardSurface;

    PanelFrames frames;
    frames.geometry = geometry;
    frames.main = MakeSurfaceFrame(mainSurface, true, mainUpdated);
    frames.gCard = MakeSurfaceFrame(cardSurface, choice.CardShown(), cardUpdated);
    return frames;
}

MainPanelCompositor::MainPanelCompositor(HINSTANCE module)
    : state(std::make_unique<CompositorState>(LoadPanelTextures(module))) {}

MainPanelCompositor::MainPanelCompositor(PanelTextures textures)
    : state(std::make_unique<CompositorState>(std::move(textures))) {}

MainPanelCompositor::~MainPanelCompositor() = default;

PanelFrames MainPanelCompositor::Render(const MainPanelRequest& request) { return state->Render(request); }
