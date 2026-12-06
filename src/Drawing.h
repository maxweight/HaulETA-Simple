#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Settings.h"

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

COLORREF Ref(Rgb c);

void DrawTextIn(HDC dc, HFONT font, COLORREF color, const wchar_t* text, RECT rect, UINT format);

HFONT MakeFont(int height, bool semibold);
