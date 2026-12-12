#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../src/Overlay.h"
#include "../src/PanelCompositor.h"
#include "../src/Settings.h"
#include "../src/SettingsMenu.h"
#include "../src/Telemetry.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <optional>
#include <vector>
#include <wincodec.h>

#pragma comment(lib, "windowscodecs.lib")

namespace {

void FillCheckerboard(std::vector<uint32_t>& canvas, int width, int height) {
    canvas.resize(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const bool even = ((x / 12) + (y / 12)) % 2 == 0;
            const uint32_t c = even ? 0xFFF2F4F7u : 0xFFE4E7ECu;
            canvas[static_cast<size_t>(y) * width + x] = c;
        }
    }
}

bool SavePng(const wchar_t* path, int width, int height, const std::vector<uint32_t>& bgra) {
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory)))) return false;

    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    bool ok = false;

    if (SUCCEEDED(factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(path, GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
        SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height)))) {
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        if (SUCCEEDED(frame->SetPixelFormat(&format))) {
            std::vector<uint8_t> bytes(static_cast<size_t>(width) * height * 4);
            std::memcpy(bytes.data(), bgra.data(), bytes.size());
            if (SUCCEEDED(frame->WritePixels(static_cast<UINT>(height), static_cast<UINT>(width * 4),
                static_cast<UINT>(bytes.size()), bytes.data())) &&
                SUCCEEDED(frame->Commit()) &&
                SUCCEEDED(encoder->Commit())) {
                ok = true;
            }
        }
    }

    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    factory->Release();
    return ok;
}

GForceReading DemoSurfaceGForce() {
    const Vec2 trail[] = {
        {0.0f, 0.0f},
        {-0.014f, 0.007f},
        {-0.040f, 0.018f},
        {-0.075f, 0.030f},
        {-0.112f, 0.037f},
        {-0.147f, 0.038f},
        {-0.177f, 0.036f},
        {-0.193f, 0.030f},
        {-0.193f, 0.027f},
        {-0.183f, 0.025f},
        {-0.173f, 0.027f}
    };
    GForceReading reading;
    reading.available = true;
    reading.bodyG = trail[std::size(trail) - 1];
    reading.magnitude = std::hypot(static_cast<double>(reading.bodyG.x), static_cast<double>(reading.bodyG.z));
    for (const Vec2& point : trail) {
        reading.trail.push_back(point);
        reading.peak = std::max(reading.peak, std::hypot(static_cast<double>(point.x), static_cast<double>(point.z)));
    }
    return reading;
}

bool RenderSurfaceSample(const TelemetrySnapshot& snapshot, const GForceReading& gForce, bool light,
    bool separate, GMeterDisplayMode mode, MainPanelCompositor& compositor,
    std::vector<uint32_t>& out, int outW, int outH, int x, int y) {
    MainPanelRequest request;
    request.lightTheme = light;
    request.showGMeter = true;
    request.gMeterSeparate = separate;
    request.gMeterDisplayMode = mode;
    request.speedLimitMps = snapshot.speedLimitMps;
    request.gForce = gForce;
    request.pedals = PedalInput{snapshot.effectiveThrottle, snapshot.effectiveBrake};

    const PanelFrames frames = compositor.Render(request);
    if (!frames.main.Pixels() || (frames.gCard.Active() && !frames.gCard.Pixels())) return false;
    frames.BlitPreview(out.data(), outW, outH, x + frames.main.Margin(), y + frames.main.Margin(),
        std::nullopt);
    return true;
}

constexpr GMeterDisplayMode kComparisonModes[] = {
    GMeterDisplayMode::Classic,
    GMeterDisplayMode::Compact,
    GMeterDisplayMode::Detailed,
};

constexpr int kComparisonMarginX = 18;
constexpr int kComparisonMarginY = 12;
constexpr int kComparisonColumnGap = 16;
constexpr int kComparisonRowGap = 4;

int ComparisonColumnWidth(GMeterDisplayMode mode) {
    return LayoutPanels(PanelLayoutChoice{true, false, mode}).main.WindowWidth();
}

int ComparisonColumnHeight() {
    return LayoutPanels(PanelLayoutChoice{true, false, GMeterDisplayMode::Classic}).main.WindowHeight();
}

bool RenderComparison(const TelemetrySnapshot& snapshot, const GForceReading& gForce,
    MainPanelCompositor& compositor, const wchar_t* path) {
    constexpr int kModeCount = static_cast<int>(std::size(kComparisonModes));
    const int rowHeight = ComparisonColumnHeight();
    int width = 2 * kComparisonMarginX + kComparisonColumnGap * (kModeCount - 1);
    for (const GMeterDisplayMode mode : kComparisonModes) width += ComparisonColumnWidth(mode);
    const int height = 2 * kComparisonMarginY + 2 * rowHeight + kComparisonRowGap;

    std::vector<uint32_t> canvas;
    FillCheckerboard(canvas, width, height);

    bool rendered = true;
    int x = kComparisonMarginX;
    for (const GMeterDisplayMode mode : kComparisonModes) {
        rendered = RenderSurfaceSample(snapshot, gForce, false, false, mode, compositor,
            canvas, width, height, x, kComparisonMarginY) && rendered;
        rendered = RenderSurfaceSample(snapshot, gForce, true, false, mode, compositor,
            canvas, width, height, x, kComparisonMarginY + rowHeight + kComparisonRowGap) && rendered;
        x += ComparisonColumnWidth(mode) + kComparisonColumnGap;
    }

    return SavePng(path, width, height, canvas) && rendered;
}

}

int wmain(int argc, const wchar_t* const* argv) {
    if (argc < 4) return 2;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;

    const HINSTANCE module = GetModuleHandleW(nullptr);
    SettingsState menuState;
    menuState.transparency = 24;
    MainPanelCompositor compositor(module);

    TelemetrySnapshot snapshot;
    snapshot.speedLimitMps = 25.0f;
    const PedalInput demoPedals = DemoPedalInput();
    snapshot.effectiveThrottle = demoPedals.throttle;
    snapshot.effectiveBrake = demoPedals.brake;

    constexpr int kPreviewW = 492;
    constexpr int kPreviewH = 292;
    std::vector<uint32_t> preview;
    FillCheckerboard(preview, kPreviewW, kPreviewH);

    const GForceReading demoGForce = DemoSurfaceGForce();
    bool samplesRendered =
        RenderSurfaceSample(snapshot, demoGForce, false, false, GMeterDisplayMode::Classic,
            compositor, preview, kPreviewW, kPreviewH, 18, 12);
    samplesRendered = RenderSurfaceSample(snapshot, demoGForce, true, false, GMeterDisplayMode::Classic,
        compositor, preview, kPreviewW, kPreviewH, 18, 148) && samplesRendered;
    samplesRendered = RenderSurfaceSample(snapshot, demoGForce, false, true, GMeterDisplayMode::Classic,
        compositor, preview, kPreviewW, kPreviewH, 250, 12) && samplesRendered;
    samplesRendered = RenderSurfaceSample(snapshot, demoGForce, true, true, GMeterDisplayMode::Classic,
        compositor, preview, kPreviewW, kPreviewH, 250, 148) && samplesRendered;

    const bool previewOk = SavePng(argv[1], kPreviewW, kPreviewH, preview);
    const bool comparisonOk = RenderComparison(snapshot, demoGForce, compositor, argv[3]);

    SettingsMenu menu(module);
    const MenuView view = menu.Render(menuState, snapshot, GForceReading{});
    bool settingsOk = false;
    if (view.Valid()) {
        std::vector<uint32_t> settings(static_cast<size_t>(view.Width()) * view.Height());
        for (size_t i = 0; i < settings.size(); ++i) {
            settings[i] = 0xFF000000u | (view.Pixels()[i] & 0x00FFFFFFu);
        }
        settingsOk = SavePng(argv[2], view.Width(), view.Height(), settings);
    }

    CoUninitialize();
    return (samplesRendered && previewOk && settingsOk && comparisonOk) ? 0 : 1;
}
