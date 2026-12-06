#include "Overlay.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr double kGSmoothingSeconds = 0.12;
constexpr double kGPeakHoldSeconds = 5.0;
}

void GMeter::Advance(std::optional<Vec2> bodyAcceleration, double wallSeconds) {
    const double wallStep = std::max(wallSeconds, 0.0);
    wallClockSeconds += wallStep;
    if (!bodyAcceleration) {
        Clear();
        return;
    }
    const double step = std::min(wallStep, 0.5);
    available = true;
    const double targetX = bodyAcceleration->x / kGravity;
    const double targetZ = bodyAcceleration->z / kGravity;
    const double blend = step > 0.0 ? 1.0 - std::exp(-step / kGSmoothingSeconds) : 1.0;
    bodyGx += (targetX - bodyGx) * blend;
    bodyGz += (targetZ - bodyGz) * blend;

    const double magnitude = std::hypot(bodyGx, bodyGz);
    if (trail.size() == static_cast<size_t>(kGTrailLength)) trail.erase(trail.begin());
    trail.push_back(Vec2{static_cast<float>(bodyGx), static_cast<float>(bodyGz)});

    if (magnitude >= peak) {
        peak = magnitude;
        peakWallSeconds = wallClockSeconds;
    } else if (wallClockSeconds - peakWallSeconds > kGPeakHoldSeconds) {
        peak = std::max(magnitude, peak - step * 0.1);
    }
}

GForceReading GMeter::Read() const {
    GForceReading reading;
    reading.available = available;
    if (!available) return reading;
    reading.bodyG = Vec2{static_cast<float>(bodyGx), static_cast<float>(bodyGz)};
    reading.magnitude = std::hypot(bodyGx, bodyGz);
    reading.peak = peak;
    reading.trail = trail;
    return reading;
}

void GMeter::Clear() {
    available = false;
    bodyGx = 0.0;
    bodyGz = 0.0;
    peak = 0.0;
    peakWallSeconds = 0.0;
    trail.clear();
}

namespace {
constexpr double kParkingGlow = 0.32;
constexpr double kLightRiseSeconds = 0.18;
constexpr double kLightFallSeconds = 0.35;
constexpr double kGlowRiseSeconds = 0.06;
constexpr double kGlowFallSeconds = 0.22;
constexpr double kGlowMaxStepSeconds = 0.10;
}

void GlowState::Advance(const TelemetrySnapshot& snapshot, double dt) {
    const double step = std::clamp(dt, 0.0, kGlowMaxStepSeconds);
    const GlowLevels target = Targets(snapshot);
    Step(levels.white, target.white, kLightRiseSeconds, kLightFallSeconds, step);
    Step(levels.blue, target.blue, kLightRiseSeconds, kLightFallSeconds, step);
    Step(levels.left, target.left, kGlowRiseSeconds, kGlowFallSeconds, step);
    Step(levels.right, target.right, kGlowRiseSeconds, kGlowFallSeconds, step);
}

bool GlowState::Settled(const TelemetrySnapshot& snapshot) const {
    const GlowLevels target = Targets(snapshot);
    return levels == target;
}

void GlowState::Reset() {
    levels = GlowLevels{};
}

GlowLevels GlowState::Targets(const TelemetrySnapshot& snapshot) {
    GlowLevels targets;
    if (snapshot.highBeam) targets.blue = kHighBeamGlow;
    else if (snapshot.lowBeam) targets.white = kLowBeamGlow;
    else if (snapshot.parkingLights) targets.white = kParkingGlow;
    targets.left = snapshot.leftBlinker ? 1.0 : 0.0;
    targets.right = snapshot.rightBlinker ? 1.0 : 0.0;
    return targets;
}

void GlowState::Step(double& level, double target, double riseSeconds, double fallSeconds, double dt) {
    if (level < target) level = std::min(target, level + dt / riseSeconds);
    else if (level > target) level = std::max(target, level - dt / fallSeconds);
}

MainPanelRequest MainPanelRequestFor(const SettingsState& settings) {
    MainPanelRequest request;
    request.lightTheme = settings.lightTheme;
    request.showGMeter = settings.showGMeter;
    request.gMeterSeparate = settings.gMeterSeparate;
    request.useMph = settings.useMph;
    request.accelerationUnit = settings.accelerationUnit;
    request.gMeterDisplayMode = settings.gMeterDisplayMode;
    request.language = LanguageIndex(settings);
    return request;
}

namespace {
constexpr long long kOverlayRefreshMs = 250;

int ClampPanelAxis(int position, int origin, int extent, int size) {
    return std::clamp(position, origin, std::max(origin, origin + extent - size));
}
}

bool OverlayController::Throttled(long long nowMs, bool force) const {
    if (force) return false;
    if (!refreshed) return false;
    return nowMs - refreshMs < kOverlayRefreshMs;
}

OverlayRefresh OverlayController::Refresh(const TelemetrySnapshot& snapshot, const SettingsState& settings,
    const GameViewport& viewport, bool onFoot, long long nowMs, bool force) {
    OverlayRefresh refresh;
    refresh.startGlow = !glowRunning && !glow.Settled(snapshot);
    if (Throttled(nowMs, force)) {
        refresh.throttled = true;
        return refresh;
    }
    refreshMs = nowMs;
    refreshed = true;
    refresh.showMain = snapshot.driverActive && (!onFoot || dragMode) && !viewport.minimized;
    refresh.showCard = refresh.showMain && GMeterCardShown(settings);
    refresh.place = refresh.showMain && !dragMode && viewport.hasClient;
    overlayVisible = refresh.showMain;

    const MainPanelLayout layout(settings.showGMeter, settings.gMeterSeparate, settings.gMeterDisplayMode);
    refresh.main = layout.Main();
    refresh.card = layout.Card();
    refresh.mainX = settings.position.saved ? settings.position.x
        : viewport.left + static_cast<int>(viewport.width * 0.3125f);
    refresh.mainY = settings.position.saved ? settings.position.y
        : viewport.top + static_cast<int>(viewport.height * 0.56f);
    if (refresh.place) {
        refresh.mainX = ClampPanelAxis(refresh.mainX, viewport.left, viewport.width, refresh.main.width);
        refresh.mainY = ClampPanelAxis(refresh.mainY, viewport.top, viewport.height, refresh.main.height);
    }
    refresh.cardX = settings.gMeterPosition.saved ? settings.gMeterPosition.x
        : refresh.mainX + layout.CardOffset();
    refresh.cardY = settings.gMeterPosition.saved ? settings.gMeterPosition.y
        : refresh.mainY - refresh.main.height - layout.CardGap();
    if (refresh.place) {
        refresh.cardX = ClampPanelAxis(refresh.cardX, viewport.left, viewport.width, refresh.card.width);
        refresh.cardY = ClampPanelAxis(refresh.cardY, viewport.top, viewport.height, refresh.card.height);
    }
    return refresh;
}

PersistPositions OverlayController::ToggleDragMode() {
    dragMode = !dragMode;
    return ShouldPersistPositions();
}

PersistPositions OverlayController::ShouldPersistPositions() const {
    return dragMode ? PersistPositions::Save : PersistPositions::Keep;
}

GMeterAdvance OverlayController::StepGMeter(std::optional<Vec2> acceleration, bool showGMeter, long long nowMs) {
    if (!overlayVisible && !dragMode) return GMeterAdvance::Skipped;
    const double dt = meterMs ? static_cast<double>(nowMs - meterMs) / 1000.0 : 0.0;
    meterMs = nowMs;
    meter.Advance(acceleration, dt);
    return showGMeter ? GMeterAdvance::AdvancedAndShown : GMeterAdvance::Advanced;
}

bool OverlayController::StartGlow(long long nowMs, std::function<bool()> armTimer) {
    if (glowRunning) return false;
    glowMs = nowMs;
    glowRunning = armTimer();
    return glowRunning;
}

GlowPresentation OverlayController::StepGlow(const TelemetrySnapshot& snapshot, long long nowMs) {
    const double dt = static_cast<double>(nowMs - glowMs) / 1000.0;
    glowMs = nowMs;
    glow.Advance(snapshot, dt);
    if (!glow.Settled(snapshot)) return GlowPresentation::RePresent;
    glowRunning = false;
    return GlowPresentation::Settled;
}

MainPanelRequest OverlayController::BuildRequest(const TelemetrySnapshot& snapshot, const SettingsState& settings) const {
    MainPanelRequest request = MainPanelRequestFor(settings);
    request.dragMode = dragMode;
    request.speedLimitMps = snapshot.speedLimitMps;
    request.gForce = meter.Read();
    request.pedals = PedalInput{snapshot.effectiveThrottle, snapshot.effectiveBrake};
    request.glow = glow.Levels();
    return request;
}

GForceReading OverlayController::CurrentGForce() const {
    return meter.Read();
}

void OverlayController::Reset() {
    meter = GMeter{};
    glow.Reset();
    dragMode = false;
    overlayVisible = false;
    refreshMs = 0;
    refreshed = false;
    meterMs = 0;
    glowMs = 0;
    glowRunning = false;
}

namespace {
constexpr size_t kLogReadChunkBytes = 1 << 20;
constexpr size_t kLogPartialLineLimit = 65536;
}

void GameLogWatcher::Close() {
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    file = INVALID_HANDLE_VALUE;
    offset = 0;
    partial.clear();
    buffer.clear();
    onFoot = false;
}

void GameLogWatcher::Take(GameLogWatcher& other) noexcept {
    resolvePath = std::move(other.resolvePath);
    path = std::move(other.path);
    file = other.file;
    offset = other.offset;
    partial = std::move(other.partial);
    buffer = std::move(other.buffer);
    onFoot = other.onFoot;
    other.file = INVALID_HANDLE_VALUE;
    other.offset = 0;
    other.partial.clear();
    other.buffer.clear();
    other.onFoot = false;
    other.path.clear();
    other.resolvePath = nullptr;
}

void GameLogWatcher::ScanLine(const std::string& line) {
    if (line.find("[TMRealWalk]") == std::string::npos) return;
    if (line.find("[walker] enter at world") != std::string::npos) onFoot = true;
    else if (line.find("[walker] exit at world") != std::string::npos) onFoot = false;
}

void GameLogWatcher::Poll() {
    if (file == INVALID_HANDLE_VALUE) {
        if (path.empty() && resolvePath) path = resolvePath();
        if (path.empty()) return;
        file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        offset = 0;
        partial.clear();
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) return;
    if (size.QuadPart < offset) {
        offset = 0;
        partial.clear();
        onFoot = false;
    }
    if (buffer.empty()) buffer.resize(kLogReadChunkBytes);
    while (offset < size.QuadPart) {
        LARGE_INTEGER position{};
        position.QuadPart = offset;
        if (!SetFilePointerEx(file, position, nullptr, FILE_BEGIN)) return;
        DWORD read = 0;
        const DWORD want = static_cast<DWORD>(std::min<LONGLONG>(static_cast<LONGLONG>(buffer.size()), size.QuadPart - offset));
        if (!ReadFile(file, buffer.data(), want, &read, nullptr) || read == 0) return;
        offset += read;
        size_t start = 0;
        for (size_t i = 0; i < read; ++i) {
            if (buffer[i] != '\n') continue;
            partial.append(buffer.data() + start, i - start);
            ScanLine(partial);
            partial.clear();
            start = i + 1;
        }
        partial.append(buffer.data() + start, read - start);
        if (partial.size() > kLogPartialLineLimit) partial.clear();
    }
}
