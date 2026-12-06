#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <functional>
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

class GMeter {
public:
    void Advance(std::optional<Vec2> bodyAcceleration, double wallSeconds);
    GForceReading Read() const;

private:
    void Clear();

    bool available = false;
    double bodyGx = 0.0;
    double bodyGz = 0.0;
    double peak = 0.0;
    double peakWallSeconds = 0.0;
    double wallClockSeconds = 0.0;
    std::vector<Vec2> trail;
};

constexpr double kLowBeamGlow = 0.78;
constexpr double kHighBeamGlow = 0.90;

constexpr int kGTrailLength = 24;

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

class GlowState {
public:
    void Advance(const TelemetrySnapshot& snapshot, double dt);
    bool Settled(const TelemetrySnapshot& snapshot) const;
    GlowLevels Levels() const { return levels; }
    void Reset();

private:
    static GlowLevels Targets(const TelemetrySnapshot& snapshot);
    static void Step(double& level, double target, double riseSeconds, double fallSeconds, double dt);

    GlowLevels levels;
};

constexpr int kSpeedColumnWidth = 72;
constexpr int kGMeterColumnWidth = 116;
constexpr int kCompactGMeterColumnWidth = 128;
constexpr int kDetailedGMeterColumnWidth = 176;
constexpr int kPanelWidth = kSpeedColumnWidth + kGMeterColumnWidth;
constexpr int kCompactPanelWidth = kSpeedColumnWidth + kCompactGMeterColumnWidth;
constexpr int kDetailedPanelWidth = kSpeedColumnWidth + kDetailedGMeterColumnWidth;
constexpr int kPanelHeight = 104;

constexpr int kGCardLeft = kSpeedColumnWidth + 2;
constexpr int kGCardWidth = kGMeterColumnWidth - 2;
constexpr int kCompactCardWidth = kCompactGMeterColumnWidth - 2;
constexpr int kDetailedCardWidth = kDetailedGMeterColumnWidth - 2;
constexpr int kCardGap = 24;
constexpr int kGlowMargin = 14;

struct PanelSize {
    int width = 0;
    int height = 0;
    int windowWidth = 0;
    int windowHeight = 0;
};

class MainPanelLayout {
public:
    MainPanelLayout(bool showGMeter, bool separate, GMeterDisplayMode mode = GMeterDisplayMode::Classic)
        : mainWidth(showGMeter && !separate ? ModePanelWidth(mode) : kSpeedColumnWidth),
          cardWidth(ModeCardWidth(mode)),
          cardShown(showGMeter && separate) {}

    PanelSize Main() const { return PanelSizeFor(mainWidth); }
    PanelSize Card() const { return PanelSizeFor(cardWidth); }
    bool CardShown() const { return cardShown; }
    int CardGap() const { return kCardGap; }
    int CardOffset() const { return kGCardLeft; }
    int GlowMargin() const { return kGlowMargin; }

private:
    static constexpr int ModePanelWidth(GMeterDisplayMode mode) {
        if (mode == GMeterDisplayMode::Compact) return kCompactPanelWidth;
        if (mode == GMeterDisplayMode::Detailed) return kDetailedPanelWidth;
        return kPanelWidth;
    }

    static constexpr int ModeCardWidth(GMeterDisplayMode mode) {
        if (mode == GMeterDisplayMode::Compact) return kCompactCardWidth;
        if (mode == GMeterDisplayMode::Detailed) return kDetailedCardWidth;
        return kGCardWidth;
    }

    static constexpr PanelSize PanelSizeFor(int width) {
        return PanelSize{width, kPanelHeight, width + 2 * kGlowMargin, kPanelHeight + 2 * kGlowMargin};
    }

    int mainWidth = kSpeedColumnWidth;
    int cardWidth = kGCardWidth;
    bool cardShown = false;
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
};

MainPanelRequest MainPanelRequestFor(const SettingsState& settings);

struct GameViewport {
    bool hasClient = false;
    bool minimized = false;
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
};

enum class PersistPositions { Keep, Save };
enum class GMeterAdvance { Skipped, Advanced, AdvancedAndShown };
enum class GlowPresentation { RePresent, Settled };

struct OverlayRefresh {
    bool throttled = false;
    bool showMain = false;
    bool showCard = false;
    bool place = false;
    bool startGlow = false;
    PanelSize main;
    PanelSize card;
    int mainX = 0;
    int mainY = 0;
    int cardX = 0;
    int cardY = 0;
};

class OverlayController {
public:
    OverlayRefresh Refresh(const TelemetrySnapshot& snapshot, const SettingsState& settings,
        const GameViewport& viewport, bool onFoot, long long nowMs, bool force);
    bool Throttled(long long nowMs, bool force = false) const;
    PersistPositions ToggleDragMode();
    PersistPositions ShouldPersistPositions() const;
    GMeterAdvance StepGMeter(std::optional<Vec2> acceleration, bool showGMeter, long long nowMs);
    bool StartGlow(long long nowMs, std::function<bool()> armTimer);
    GlowPresentation StepGlow(const TelemetrySnapshot& snapshot, long long nowMs);
    MainPanelRequest BuildRequest(const TelemetrySnapshot& snapshot, const SettingsState& settings) const;
    GForceReading CurrentGForce() const;
    bool DragMode() const { return dragMode; }
    bool OverlaysLive() const { return overlayVisible || dragMode; }
    void Reset();

private:
    GMeter meter;
    GlowState glow;
    bool dragMode = false;
    bool overlayVisible = false;
    long long refreshMs = 0;
    bool refreshed = false;
    long long meterMs = 0;
    long long glowMs = 0;
    bool glowRunning = false;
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

enum class OverlayEffect { None, Repaint, Relayout, RelayoutAndRaise, RetitleAndRepaint };
