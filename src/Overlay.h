#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Settings.h"
#include "Telemetry.h"

struct PedalInput {
    std::optional<float> throttle;
    std::optional<float> brake;
    bool operator==(const PedalInput& other) const {
        return throttle == other.throttle && brake == other.brake;
    }
};

struct GForceReading {
    bool available = false;
    Vec2 bodyG;
    double magnitude = 0.0;
    double peak = 0.0;
    std::vector<Vec2> trail;
    bool operator==(const GForceReading& other) const {
        return available == other.available && bodyG == other.bodyG && magnitude == other.magnitude &&
            peak == other.peak && trail == other.trail;
    }
};

struct GlowLevels {
    double white = 0.0;
    double blue = 0.0;
    double left = 0.0;
    double right = 0.0;
    bool operator==(const GlowLevels& other) const {
        return white == other.white && blue == other.blue && left == other.left && right == other.right;
    }
    bool Active() const { return white > 0.0 || blue > 0.0 || left > 0.0 || right > 0.0; }
};

constexpr int kSpeedColumnWidth = 72;
constexpr int kGMeterColumnWidth = 116;
constexpr int kPanelWidth = kSpeedColumnWidth + kGMeterColumnWidth;
constexpr int kGCardLeft = kSpeedColumnWidth + 2;
constexpr int kGTrailLength = 36;
constexpr int kWindowMargin = 14;
constexpr int kCardGap = 24;
constexpr int kPanelHeight = 104;

struct PanelSize {
    int width = 0;
    int height = 0;
    int windowWidth = 0;
    int windowHeight = 0;
};

struct MainPanelRequest {
    bool lightTheme = false;
    bool showGMeter = true;
    bool gMeterSeparate = false;
    bool useMph = false;
    AccelerationUnit accelerationUnit = AccelerationUnit::G;
    GMeterDisplayMode gMeterDisplayMode = GMeterDisplayMode::Classic;
    int language = 0;
    bool dragMode = false;
    std::optional<float> speedLimitMps;
    GForceReading gForce;
    PedalInput pedals;
    GlowLevels glow;

    PanelSize MainSize() const;
    PanelSize CardSize() const;
    bool CardShown() const;
};

MainPanelRequest BaseMainPanelRequest(const TelemetrySnapshot& snapshot, const SettingsState& settings);

enum class TimerCommand { Unchanged, Start, Stop };

struct OverlayPlacement {
    bool place = false;
    bool showMain = false;
    bool showCard = false;
    PanelSize main;
    PanelSize card;
    int mainX = 0;
    int mainY = 0;
    int cardX = 0;
    int cardY = 0;
};

struct OverlayActions {
    std::optional<OverlayPlacement> placement;
    std::optional<bool> movable;
    bool persistPositions = false;
    bool retitle = false;
    bool raiseMenu = false;
    TimerCommand glowTimer = TimerCommand::Unchanged;
    TimerCommand gMeterTimer = TimerCommand::Unchanged;
    std::optional<MainPanelRequest> render;
};

struct GameViewport {
    bool hasClient = false;
    bool minimized = false;
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
};

enum class OverlayEffect { None, Repaint, Relayout, RelayoutAndRaise, RetitleAndRepaint };

class OverlayController {
public:
    OverlayController();
    ~OverlayController();
    OverlayController(const OverlayController&) = delete;
    OverlayController& operator=(const OverlayController&) = delete;
    OverlayController(OverlayController&&) noexcept;
    OverlayController& operator=(OverlayController&&) noexcept;
    OverlayActions Refresh(const TelemetrySnapshot& snapshot, const SettingsState& settings,
        const GameViewport& viewport, bool onFoot, long long nowMs, bool force);
    OverlayActions ToggleDragMode(const TelemetrySnapshot& snapshot, const SettingsState& settings,
        const GameViewport& viewport, bool onFoot, long long nowMs);
    OverlayActions Shutdown();
    OverlayActions StepGMeter(const TelemetrySnapshot& snapshot, const SettingsState& settings, long long nowMs);
    OverlayActions WakeGlow(const TelemetrySnapshot& snapshot, long long nowMs);
    OverlayActions StepGlow(const TelemetrySnapshot& snapshot, const SettingsState& settings, long long nowMs);
    OverlayActions ApplyMenuEffect(OverlayEffect effect, const TelemetrySnapshot& snapshot,
        const SettingsState& settings, const GameViewport& viewport, bool onFoot, long long nowMs);
    GForceReading CurrentGForce() const;
    bool DragMode() const { return dragMode; }

private:
    struct MeterFilter;

    bool Throttled(long long nowMs, bool force) const;
    bool Live() const { return overlayVisible || dragMode; }
    MainPanelRequest BuildRequest(const TelemetrySnapshot& snapshot, const SettingsState& settings) const;
    void ResetAll();
    TimerCommand SyncGMeterTimer(bool live);
    void AdvanceMeter(std::optional<Vec2> bodyAcceleration, double wallSeconds);
    GForceReading ReadMeter() const;
    void ClearMeter();

    bool dragMode = false;
    bool overlayVisible = false;
    long long refreshMs = 0;
    bool refreshed = false;
    long long meterMs = 0;
    long long glowMs = 0;
    bool glowRunning = false;
    bool glowStartPending = false;
    bool gMeterTimerArmed = false;
    bool gMeterStartPending = false;
    bool meterAvailable = false;
    std::unique_ptr<MeterFilter> meterFilter;
    double meterPeak = 0.0;
    double meterPeakWallSeconds = 0.0;
    double meterWallSeconds = 0.0;
    std::vector<Vec2> meterTrail;
    GlowLevels glow;
};

class GameLogWatcher {
public:
    GameLogWatcher() = default;
    explicit GameLogWatcher(std::function<std::wstring()> resolvePath) : resolvePath(std::move(resolvePath)) {}
    ~GameLogWatcher() { Close(); }
    GameLogWatcher(const GameLogWatcher&) = delete;
    GameLogWatcher& operator=(const GameLogWatcher&) = delete;
    GameLogWatcher(GameLogWatcher&& other) noexcept { Take(other); }
    GameLogWatcher& operator=(GameLogWatcher&& other) noexcept {
        if (this != &other) {
            Close();
            Take(other);
        }
        return *this;
    }

    void Poll();
    bool OnFoot() const { return onFoot; }

private:
    void Close();
    void Take(GameLogWatcher& other) noexcept;
    void ScanLine(const std::string& line);

    std::function<std::wstring()> resolvePath;
    std::wstring path;
    HANDLE file = INVALID_HANDLE_VALUE;
    LONGLONG offset = 0;
    std::string partial;
    std::vector<char> buffer;
    bool onFoot = false;
};

