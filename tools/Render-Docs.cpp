#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../src/Overlay.h"
#include "../src/PanelCompositor.h"
#include "../src/Settings.h"
#include "../src/SettingsMenu.h"
#include "../src/Telemetry.h"

#include <cstring>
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

void SeedDemoGMeter(GMeter& meter) {
    const Vec2 samples[] = {
        {0.0f, 0.0f},
        {-0.4f, 0.2f},
        {-0.9f, 0.4f},
        {-1.4f, 0.5f},
        {-1.8f, 0.5f},
        {-2.1f, 0.4f},
        {-2.3f, 0.3f},
        {-2.2f, 0.2f},
        {-1.9f, 0.2f},
        {-1.6f, 0.2f},
        {-1.5f, 0.3f}
    };
    for (const Vec2& s : samples) {
        meter.Advance(s, 0.05);
    }
}

bool RenderSurfaceSample(const TelemetrySnapshot& snapshot, const GMeter& meter, bool light,
    bool separate, const GlowLevels& glow, MainPanelCompositor& compositor,
    std::vector<uint32_t>& out, int outW, int outH, int x, int y) {
    MainPanelRequest request;
    request.lightTheme = light;
    request.showGMeter = true;
    request.gMeterSeparate = separate;
    request.speedLimitMps = snapshot.speedLimitMps;
    request.gForce = meter.Read();
    request.pedals = PedalInput{snapshot.effectiveThrottle, snapshot.effectiveBrake};
    request.glow = glow;

    const PanelFrames frames = compositor.Render(request);
    if (!frames.main.Pixels() || (frames.gCard.Active() && !frames.gCard.Pixels())) return false;
    frames.BlitPreview(PixelTarget{out.data(), outW, outH}, x + kGlowMargin, y + kGlowMargin, std::nullopt);
    return true;
}

}

int wmain(int argc, const wchar_t* const* argv) {
    if (argc < 3) return 2;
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

    GMeter demoMeter;
    SeedDemoGMeter(demoMeter);

    constexpr int kPreviewW = 492;
    constexpr int kPreviewH = 292;
    std::vector<uint32_t> preview;
    FillCheckerboard(preview, kPreviewW, kPreviewH);

    bool samplesRendered =
        RenderSurfaceSample(snapshot, demoMeter, false, false, GlowLevels{kLowBeamGlow, 0.0, 0.0, 0.0},
            compositor, preview, kPreviewW, kPreviewH, 18, 12);
    samplesRendered = RenderSurfaceSample(snapshot, demoMeter, true, false, GlowLevels{},
        compositor, preview, kPreviewW, kPreviewH, 18, 148) && samplesRendered;
    samplesRendered = RenderSurfaceSample(snapshot, demoMeter, false, true,
        GlowLevels{0.0, kHighBeamGlow, 0.0, 0.85}, compositor, preview, kPreviewW, kPreviewH, 250, 12) &&
        samplesRendered;
    samplesRendered = RenderSurfaceSample(snapshot, demoMeter, true, true, GlowLevels{},
        compositor, preview, kPreviewW, kPreviewH, 250, 148) && samplesRendered;

    const bool previewOk = SavePng(argv[1], kPreviewW, kPreviewH, preview);

    SettingsMenu menu(module);
    const MenuView view = menu.Render(menuState, snapshot, DemoGForceReading());
    bool settingsOk = false;
    if (view.Valid()) {
        std::vector<uint32_t> settings(static_cast<size_t>(view.Width()) * view.Height());
        for (size_t i = 0; i < settings.size(); ++i) {
            settings[i] = 0xFF000000u | (view.Pixels()[i] & 0x00FFFFFFu);
        }
        settingsOk = SavePng(argv[2], view.Width(), view.Height(), settings);
    }

    CoUninitialize();
    return (samplesRendered && previewOk && settingsOk) ? 0 : 1;
}
