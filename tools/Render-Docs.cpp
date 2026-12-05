#include "../HaulETA.cpp"
#include <cstring>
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

void BlitPremultiplied(std::vector<uint32_t>& dst, int dstW, int dstH,
    const uint32_t* src, int srcW, int srcH, int dx, int dy) {
    for (int y = 0; y < srcH; ++y) {
        const int ty = dy + y;
        if (ty < 0 || ty >= dstH) continue;
        for (int x = 0; x < srcW; ++x) {
            const int tx = dx + x;
            if (tx < 0 || tx >= dstW) continue;
            const uint32_t p = src[static_cast<size_t>(y) * srcW + x];
            const uint32_t pa = p >> 24;
            if (pa == 0) continue;
            const uint32_t pr = (p >> 16) & 255;
            const uint32_t pg = (p >> 8) & 255;
            const uint32_t pb = p & 255;
            const uint32_t d = dst[static_cast<size_t>(ty) * dstW + tx];
            const uint32_t dr = (d >> 16) & 255;
            const uint32_t dg = (d >> 8) & 255;
            const uint32_t db = d & 255;
            const uint32_t keep = 255 - pa;
            const uint32_t r = std::min(255u, pr + dr * keep / 255);
            const uint32_t g = std::min(255u, pg + dg * keep / 255);
            const uint32_t b = std::min(255u, pb + db * keep / 255);
            dst[static_cast<size_t>(ty) * dstW + tx] = 0xFF000000u | (r << 16) | (g << 8) | b;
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
    request.glow = glow;

    const PanelFrames frames = compositor.Render(request);
    if (!frames.main.Pixels()) return false;
    BlitPremultiplied(out, outW, outH, frames.main.Pixels(),
        frames.main.WindowWidth(), frames.main.WindowHeight(), x, y);
    if (frames.gCard.Active()) {
        if (!frames.gCard.Pixels()) return false;
        const MainPanelLayout layout(request.showGMeter, request.gMeterSeparate);
        const int gx = x + frames.main.PanelWidth() + layout.CardGap();
        BlitPremultiplied(out, outW, outH, frames.gCard.Pixels(),
            frames.gCard.WindowWidth(), frames.gCard.WindowHeight(), gx, y);
    }
    return true;
}

}

int wmain(int argc, const wchar_t* const* argv) {
    if (argc < 3) return 2;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;

    g_module = GetModuleHandleW(nullptr);
    g_language = 0;
    g_txt = &kTexts[0];
    g_useMph = false;
    g_transparency = 0;
    CreateFonts();
    MainPanelCompositor compositor(g_module);

    TelemetrySnapshot snapshot;
    snapshot.speedLimitMps = 25.0f;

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

    g_pal = kDarkPalette;
    g_gmeterSeparate = false;
    g_showGMeter = true;
    g_transparency = 24;
    g_language = 0;
    g_txt = &kTexts[0];
    g_useMph = false;
    RenderMenu(snapshot);
    std::vector<uint32_t> settings(static_cast<size_t>(kOpacityMenuWidth) * kOpacityMenuHeight);
    for (size_t i = 0; i < settings.size(); ++i) {
        settings[i] = 0xFF000000u | (g_menuCanvas.pixels[i] & 0x00FFFFFFu);
    }
    const bool settingsOk = SavePng(argv[2], kOpacityMenuWidth, kOpacityMenuHeight, settings);

    DestroyCanvas(g_menuCanvas);
    DestroyFonts();
    CoUninitialize();
    return (samplesRendered && previewOk && settingsOk) ? 0 : 1;
}
