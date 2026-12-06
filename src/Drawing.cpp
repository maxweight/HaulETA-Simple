#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>

#include "Drawing.h"

namespace {

bool FontInstalled(const wchar_t* face) {
    LOGFONTW query{};
    query.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(query.lfFaceName, face, _TRUNCATE);
    bool found = false;
    HDC screen = GetDC(nullptr);
    if (!screen) return false;
    EnumFontFamiliesExW(screen, &query,
        [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM found) -> int {
            *reinterpret_cast<bool*>(found) = true;
            return 0;
        }, reinterpret_cast<LPARAM>(&found), 0);
    ReleaseDC(nullptr, screen);
    return found;
}

}

uint32_t Pack(Rgb c) {
    return (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | static_cast<uint32_t>(c.b);
}

void BlendPixel(PixelTarget target, int x, int y, Rgb c, double alpha) {
    if (alpha <= 0.0 || !target.pixels || x < 0 || y < 0 || x >= target.width || y >= target.height) return;
    uint32_t& p = target.pixels[static_cast<size_t>(y) * target.width + x];
    const Rgb under{static_cast<int>((p >> 16) & 255), static_cast<int>((p >> 8) & 255), static_cast<int>(p & 255)};
    p = Pack(Mix(under, c, std::min(alpha, 1.0)));
}

double SdRoundRect(double px, double py, double left, double top, double right, double bottom, double radius) {
    const double hx = (right - left) / 2.0 - radius;
    const double hy = (bottom - top) / 2.0 - radius;
    const double qx = std::abs(px - (left + right) / 2.0) - hx;
    const double qy = std::abs(py - (top + bottom) / 2.0) - hy;
    const double ox = std::max(qx, 0.0);
    const double oy = std::max(qy, 0.0);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0) - radius;
}

double SdCircle(double px, double py, double cx, double cy, double radius) {
    return std::hypot(px - cx, py - cy) - radius;
}

double SdSegment(double px, double py, double ax, double ay, double bx, double by, double radius) {
    const double pax = px - ax, pay = py - ay, bax = bx - ax, bay = by - ay;
    const double length2 = bax * bax + bay * bay;
    const double h = length2 > 0.0 ? std::clamp((pax * bax + pay * bay) / length2, 0.0, 1.0) : 0.0;
    return std::hypot(pax - bax * h, pay - bay * h) - radius;
}

Rgb Mix(Rgb a, Rgb b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return {static_cast<int>(std::lround(a.r + (static_cast<double>(b.r) - a.r) * t)),
        static_cast<int>(std::lround(a.g + (static_cast<double>(b.g) - a.g) * t)),
        static_cast<int>(std::lround(a.b + (static_cast<double>(b.b) - a.b) * t))};
}

COLORREF Ref(Rgb c) { return RGB(c.r, c.g, c.b); }

void DrawTextIn(HDC dc, HFONT font, COLORREF color, const wchar_t* text, RECT rect, UINT format) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &rect, format | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SelectObject(dc, oldFont);
}

HFONT MakeFont(int height, bool semibold) {
    static const bool hasBahnschrift = FontInstalled(L"Bahnschrift");
    static const bool hasBahnschriftSemiBold = FontInstalled(L"Bahnschrift SemiBold");
    const wchar_t* face = L"Segoe UI";
    int weight = semibold ? FW_SEMIBOLD : FW_NORMAL;
    if (semibold && hasBahnschriftSemiBold) {
        face = L"Bahnschrift SemiBold";
        weight = FW_NORMAL;
    } else if (hasBahnschrift) {
        face = L"Bahnschrift";
    }
    return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, face);
}
