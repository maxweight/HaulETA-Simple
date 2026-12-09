#include "Overlay.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr double kGMinCutoffHz = 1.3;
constexpr double kGDerivativeCutoffHz = 1.1;
constexpr double kGResponseBeta = 1.8;
constexpr double kGPeakHoldSeconds = 5.0;
constexpr double kGPeakDecayPerSecond = 0.1;
constexpr double kGMaxSmoothingStepSeconds = 0.5;
constexpr double kTwoPi = 6.283185307179586;
constexpr double kGForceToStandardGravity = 1.0 / kGravity;

constexpr double kParkingGlow = 0.32;
constexpr double kLowBeamGlow = 0.78;
constexpr double kHighBeamGlow = 0.90;
constexpr double kLightRiseSeconds = 0.18;
constexpr double kLightFallSeconds = 0.35;
constexpr double kBlinkerRiseSeconds = 0.06;
constexpr double kBlinkerFallSeconds = 0.22;
constexpr double kGlowMaxStepSeconds = 0.10;

constexpr long long kOverlayRefreshMs = 250;

constexpr int kCompactGMeterColumnWidth = 128;
constexpr int kDetailedGMeterColumnWidth = 176;
constexpr int kGCardInset = 2;

constexpr int GMeterColumnWidthFor(GMeterDisplayMode mode) {
    if (mode == GMeterDisplayMode::Compact) return kCompactGMeterColumnWidth;
    if (mode == GMeterDisplayMode::Detailed) return kDetailedGMeterColumnWidth;
    return kGMeterColumnWidth;
}

constexpr PanelSize PanelSizeFor(int width) {
    return PanelSize{width, kPanelHeight, width + 2 * kWindowMargin, kPanelHeight + 2 * kWindowMargin};
}

constexpr PanelSize MainSizeFor(bool showGMeter, bool separate, GMeterDisplayMode mode) {
    return PanelSizeFor(showGMeter && !separate ? kSpeedColumnWidth + GMeterColumnWidthFor(mode) : kSpeedColumnWidth);
}

constexpr PanelSize CardSizeFor(GMeterDisplayMode mode) {
    return PanelSizeFor(GMeterColumnWidthFor(mode) - kGCardInset);
}

int ClampPanelAxis(int position, int origin, int extent, int size) {
    return std::clamp(position, origin, std::max(origin, origin + extent - size));
}

GlowLevels GlowTargets(const TelemetrySnapshot& snapshot) {
    GlowLevels targets;
    if (snapshot.highBeam) targets.blue = kHighBeamGlow;
    else if (snapshot.lowBeam) targets.white = kLowBeamGlow;
    else if (snapshot.parkingLights) targets.white = kParkingGlow;
    targets.left = snapshot.leftBlinker ? 1.0 : 0.0;
    targets.right = snapshot.rightBlinker ? 1.0 : 0.0;
    return targets;
}

void StepGlowLevel(double& level, double target, double riseSeconds, double fallSeconds, double dt) {
    if (level < target) level = std::min(target, level + dt / riseSeconds);
    else if (level > target) level = std::max(target, level - dt / fallSeconds);
}

double OneEuroBlend(double cutoffHz, double stepSeconds) {
    if (stepSeconds <= 0.0) return 1.0;
    const double timeConstant = 1.0 / (kTwoPi * cutoffHz);
    return 1.0 / (1.0 + timeConstant / stepSeconds);
}

struct BodyG {
    double x = 0.0;
    double z = 0.0;
};

constexpr BodyG operator-(const BodyG& left, const BodyG& right) {
    return BodyG{left.x - right.x, left.z - right.z};
}

constexpr BodyG operator*(const BodyG& value, double factor) {
    return BodyG{value.x * factor, value.z * factor};
}

constexpr BodyG operator+(const BodyG& left, const BodyG& right) {
    return BodyG{left.x + right.x, left.z + right.z};
}

constexpr BodyG Lerp(const BodyG& from, const BodyG& to, double factor) {
    return from + (to - from) * factor;
}

class OneEuroFilter2D {
public:
    BodyG Step(const BodyG& target, double stepSeconds) {
        if (!ready) {
            ready = true;
            raw = target;
            derivative = BodyG{};
            filtered = target;
            return filtered;
        }
        if (stepSeconds <= 0.0) {
            filtered = target;
            return filtered;
        }
        derivative =
            Lerp(derivative, (target - raw) * (1.0 / stepSeconds), OneEuroBlend(kGDerivativeCutoffHz, stepSeconds));
        const double speed = std::hypot(derivative.x, derivative.z);
        const double blend = OneEuroBlend(kGMinCutoffHz + kGResponseBeta * speed, stepSeconds);
        filtered = Lerp(filtered, target, blend);
        raw = target;
        return filtered;
    }

    void Reset() { *this = OneEuroFilter2D{}; }

    const BodyG& Filtered() const { return filtered; }

private:
    BodyG raw;
    BodyG derivative;
    BodyG filtered;
    bool ready = false;
};

}

struct OverlayController::MeterFilter {
    OneEuroFilter2D oneEuro;
};

OverlayController::OverlayController() : meterFilter(std::make_unique<MeterFilter>()) {}

OverlayController::~OverlayController() = default;

OverlayController::OverlayController(OverlayController&&) noexcept = default;

OverlayController& OverlayController::operator=(OverlayController&&) noexcept = default;

PanelSize MainPanelRequest::MainSize() const {
    return MainSizeFor(showGMeter, gMeterSeparate, gMeterDisplayMode);
}

PanelSize MainPanelRequest::CardSize() const {
    return CardSizeFor(gMeterDisplayMode);
}

bool MainPanelRequest::CardShown() const {
    return showGMeter && gMeterSeparate;
}

MainPanelRequest BaseMainPanelRequest(const TelemetrySnapshot& snapshot, const SettingsState& settings) {
    MainPanelRequest request;
    request.lightTheme = settings.lightTheme;
    request.showGMeter = settings.showGMeter;
    request.gMeterSeparate = settings.gMeterSeparate;
    request.useMph = settings.useMph;
    request.accelerationUnit = settings.accelerationUnit;
    request.gMeterDisplayMode = settings.gMeterDisplayMode;
    request.language = LanguageIndex(settings);
    request.speedLimitMps = snapshot.speedLimitMps;
    request.pedals = PedalInput{snapshot.effectiveThrottle, snapshot.effectiveBrake};
    return request;
}

void OverlayController::AdvanceMeter(std::optional<Vec2> bodyAcceleration, double wallSeconds) {
    const double wallStep = std::max(wallSeconds, 0.0);
    meterWallSeconds += wallStep;
    if (!bodyAcceleration) {
        ClearMeter();
        return;
    }
    const double step = std::min(wallStep, kGMaxSmoothingStepSeconds);
    meterAvailable = true;
    const BodyG filtered = meterFilter->oneEuro.Step(
        BodyG{static_cast<double>(bodyAcceleration->x) * kGForceToStandardGravity,
            static_cast<double>(bodyAcceleration->z) * kGForceToStandardGravity},
        step);

    const double magnitude = std::hypot(filtered.x, filtered.z);
    if (meterTrail.size() == static_cast<size_t>(kGTrailLength)) meterTrail.erase(meterTrail.begin());
    meterTrail.push_back(Vec2{static_cast<float>(filtered.x), static_cast<float>(filtered.z)});

    if (magnitude >= meterPeak) {
        meterPeak = magnitude;
        meterPeakWallSeconds = meterWallSeconds;
    } else if (meterWallSeconds - meterPeakWallSeconds > kGPeakHoldSeconds) {
        meterPeak = std::max(magnitude, meterPeak - step * kGPeakDecayPerSecond);
    }
}

GForceReading OverlayController::ReadMeter() const {
    GForceReading reading;
    reading.available = meterAvailable;
    if (!meterAvailable) return reading;
    const BodyG shown = meterFilter->oneEuro.Filtered();
    reading.bodyG = Vec2{static_cast<float>(shown.x), static_cast<float>(shown.z)};
    reading.magnitude = std::hypot(shown.x, shown.z);
    reading.peak = meterPeak;
    reading.trail = meterTrail;
    return reading;
}

void OverlayController::ClearMeter() {
    meterAvailable = false;
    meterFilter->oneEuro.Reset();
    meterPeak = 0.0;
    meterPeakWallSeconds = 0.0;
    meterTrail.clear();
}

bool OverlayController::Throttled(long long nowMs, bool force) const {
    if (force) return false;
    if (!refreshed) return false;
    return nowMs - refreshMs < kOverlayRefreshMs;
}

OverlayActions OverlayController::Refresh(const TelemetrySnapshot& snapshot, const SettingsState& settings,
    const GameViewport& viewport, bool onFoot, long long nowMs, bool force) {
    OverlayActions actions = WakeGlow(snapshot, nowMs);
    if (Throttled(nowMs, force)) return actions;
    refreshMs = nowMs;
    refreshed = true;

    OverlayPlacement placement;
    placement.showMain = snapshot.driverActive && (!onFoot || dragMode) && !viewport.minimized;
    placement.showCard = placement.showMain && GMeterCardShown(settings);
    placement.place = placement.showMain && !dragMode && viewport.hasClient;
    overlayVisible = placement.showMain;
    actions.gMeterTimer = SyncGMeterTimer(Live());

    placement.main = MainSizeFor(settings.showGMeter, settings.gMeterSeparate, settings.gMeterDisplayMode);
    placement.card = CardSizeFor(settings.gMeterDisplayMode);
    placement.mainX = settings.position.saved ? settings.position.x
        : viewport.left + static_cast<int>(viewport.width * 0.3125f);
    placement.mainY = settings.position.saved ? settings.position.y
        : viewport.top + static_cast<int>(viewport.height * 0.56f);
    if (placement.place) {
        placement.mainX = ClampPanelAxis(placement.mainX, viewport.left, viewport.width, placement.main.width);
        placement.mainY = ClampPanelAxis(placement.mainY, viewport.top, viewport.height, placement.main.height);
    }
    placement.cardX = settings.gMeterPosition.saved ? settings.gMeterPosition.x : placement.mainX + kGCardLeft;
    placement.cardY = settings.gMeterPosition.saved ? settings.gMeterPosition.y
        : placement.mainY - placement.main.height - kCardGap;
    if (placement.place) {
        placement.cardX = ClampPanelAxis(placement.cardX, viewport.left, viewport.width, placement.card.width);
        placement.cardY = ClampPanelAxis(placement.cardY, viewport.top, viewport.height, placement.card.height);
    }
    actions.placement = placement;
    if (Live()) actions.render = BuildRequest(snapshot, settings);
    return actions;
}

OverlayActions OverlayController::ToggleDragMode(const TelemetrySnapshot& snapshot, const SettingsState& settings,
    const GameViewport& viewport, bool onFoot, long long nowMs) {
    dragMode = !dragMode;
    OverlayActions actions = Refresh(snapshot, settings, viewport, onFoot, nowMs, true);
    actions.movable = dragMode;
    actions.persistPositions = dragMode;
    return actions;
}

OverlayActions OverlayController::Shutdown() {
    OverlayActions actions;
    actions.persistPositions = dragMode;
    actions.gMeterTimer = SyncGMeterTimer(false);
    if (glowRunning) actions.glowTimer = TimerCommand::Stop;
    ResetAll();
    return actions;
}

OverlayActions OverlayController::ApplyMenuEffect(OverlayEffect effect, const TelemetrySnapshot& snapshot,
    const SettingsState& settings, const GameViewport& viewport, bool onFoot, long long nowMs) {
    OverlayActions actions;
    switch (effect) {
    case OverlayEffect::Repaint:
        if (Live()) actions.render = BuildRequest(snapshot, settings);
        break;
    case OverlayEffect::Relayout:
        actions = Refresh(snapshot, settings, viewport, onFoot, nowMs, true);
        break;
    case OverlayEffect::RelayoutAndRaise:
        actions = Refresh(snapshot, settings, viewport, onFoot, nowMs, true);
        actions.raiseMenu = true;
        break;
    case OverlayEffect::RetitleAndRepaint:
        actions.retitle = true;
        if (Live()) actions.render = BuildRequest(snapshot, settings);
        break;
    case OverlayEffect::None:
        break;
    }
    return actions;
}

TimerCommand OverlayController::SyncGMeterTimer(bool live) {
    if (live != gMeterTimerArmed) {
        gMeterTimerArmed = live;
        gMeterStartPending = live;
        return live ? TimerCommand::Start : TimerCommand::Stop;
    }
    if (gMeterStartPending) return TimerCommand::Start;
    return TimerCommand::Unchanged;
}

OverlayActions OverlayController::StepGMeter(const TelemetrySnapshot& snapshot, const SettingsState& settings,
    long long nowMs) {
    OverlayActions actions;
    if (!Live()) return actions;
    gMeterStartPending = false;
    const double dt = meterMs ? static_cast<double>(nowMs - meterMs) / 1000.0 : 0.0;
    meterMs = nowMs;
    AdvanceMeter(snapshot.acceleration, dt);
    if (settings.showGMeter) actions.render = BuildRequest(snapshot, settings);
    return actions;
}

OverlayActions OverlayController::WakeGlow(const TelemetrySnapshot& snapshot, long long nowMs) {
    OverlayActions actions;
    if (glowRunning) {
        if (glowStartPending) actions.glowTimer = TimerCommand::Start;
        return actions;
    }
    if (glow == GlowTargets(snapshot)) return actions;
    glowRunning = true;
    glowStartPending = true;
    glowMs = nowMs;
    actions.glowTimer = TimerCommand::Start;
    return actions;
}

OverlayActions OverlayController::StepGlow(const TelemetrySnapshot& snapshot, const SettingsState& settings,
    long long nowMs) {
    OverlayActions actions;
    if (!glowRunning) return actions;
    glowStartPending = false;
    const double dt = std::clamp(static_cast<double>(nowMs - glowMs) / 1000.0, 0.0, kGlowMaxStepSeconds);
    glowMs = nowMs;
    const GlowLevels target = GlowTargets(snapshot);
    StepGlowLevel(glow.white, target.white, kLightRiseSeconds, kLightFallSeconds, dt);
    StepGlowLevel(glow.blue, target.blue, kLightRiseSeconds, kLightFallSeconds, dt);
    StepGlowLevel(glow.left, target.left, kBlinkerRiseSeconds, kBlinkerFallSeconds, dt);
    StepGlowLevel(glow.right, target.right, kBlinkerRiseSeconds, kBlinkerFallSeconds, dt);
    if (glow == target) {
        glowRunning = false;
        actions.glowTimer = TimerCommand::Stop;
    }
    if (Live()) actions.render = BuildRequest(snapshot, settings);
    return actions;
}

MainPanelRequest OverlayController::BuildRequest(const TelemetrySnapshot& snapshot, const SettingsState& settings) const {
    MainPanelRequest request = BaseMainPanelRequest(snapshot, settings);
    request.dragMode = dragMode;
    request.gForce = ReadMeter();
    request.glow = glow;
    return request;
}

GForceReading OverlayController::CurrentGForce() const {
    return ReadMeter();
}

void OverlayController::ResetAll() {
    ClearMeter();
    glow = GlowLevels{};
    dragMode = false;
    overlayVisible = false;
    refreshMs = 0;
    refreshed = false;
    meterMs = 0;
    meterWallSeconds = 0.0;
    glowMs = 0;
    glowRunning = false;
    glowStartPending = false;
    gMeterTimerArmed = false;
    gMeterStartPending = false;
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
