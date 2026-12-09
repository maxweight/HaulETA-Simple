#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../src/Drawing.h"
#include "../src/Overlay.h"
#include "../src/PanelCompositor.h"
#include "../src/Settings.h"
#include "../src/SettingsMenu.h"
#include "../src/Telemetry.h"

#include "doctest/doctest.h"

#include <common/scssdk_telemetry_truck_common_channels.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

struct ChannelCall {
    std::string name;
    scs_u32_t index = 0;
    scs_value_type_t type = SCS_VALUE_TYPE_INVALID;
    scs_u32_t flags = 0;
    scs_telemetry_channel_callback_t callback = nullptr;
    scs_context_t context = nullptr;
};

struct EventCall {
    scs_event_t event = 0;
    scs_telemetry_event_callback_t callback = nullptr;
    scs_context_t context = nullptr;
};

struct FakeScsApi;

FakeScsApi* g_fakeApi = nullptr;

SCSAPI_RESULT SCSAPIFUNC FakeRegisterForChannel(const scs_string_t name, const scs_u32_t index,
    const scs_value_type_t type, const scs_u32_t flags, const scs_telemetry_channel_callback_t callback,
    const scs_context_t context);
SCSAPI_RESULT SCSAPIFUNC FakeRegisterForEvent(const scs_event_t event,
    const scs_telemetry_event_callback_t callback, const scs_context_t context);
SCSAPI_VOID SCSAPIFUNC FakeLog(const scs_log_type_t type, const scs_string_t message);

struct LogCall {
    scs_log_type_t type = SCS_LOG_TYPE_message;
    std::string message;
};

struct FakeScsApi {
    std::vector<ChannelCall> channels;
    std::vector<EventCall> events;
    std::vector<LogCall> logs;
    std::vector<std::string> rejectNames;
    std::vector<scs_event_t> rejectEventTypes;
    bool rejectChannels = false;
    bool rejectEvents = false;

    ScsApi Value() const {
        return ScsApi{FakeRegisterForChannel, FakeRegisterForEvent, FakeLog};
    }

    const ChannelCall* FindChannel(const std::string& name) const {
        for (const ChannelCall& channel : channels)
            if (channel.name == name) return &channel;
        return nullptr;
    }

    const EventCall* FindEvent(scs_event_t event) const {
        for (const EventCall& entry : events)
            if (entry.event == event) return &entry;
        return nullptr;
    }
};

SCSAPI_RESULT SCSAPIFUNC FakeRegisterForChannel(const scs_string_t name, const scs_u32_t index,
    const scs_value_type_t type, const scs_u32_t flags, const scs_telemetry_channel_callback_t callback,
    const scs_context_t context) {
    if (!g_fakeApi) return SCS_RESULT_generic_error;
    g_fakeApi->channels.push_back(ChannelCall{name, index, type, flags, callback, context});
    for (const std::string& rejected : g_fakeApi->rejectNames)
        if (rejected == name) return SCS_RESULT_not_found;
    return g_fakeApi->rejectChannels ? SCS_RESULT_not_found : SCS_RESULT_ok;
}

SCSAPI_RESULT SCSAPIFUNC FakeRegisterForEvent(const scs_event_t event,
    const scs_telemetry_event_callback_t callback, const scs_context_t context) {
    if (!g_fakeApi) return SCS_RESULT_generic_error;
    g_fakeApi->events.push_back(EventCall{event, callback, context});
    if (g_fakeApi->rejectEvents) return SCS_RESULT_not_found;
    for (const scs_event_t rejected : g_fakeApi->rejectEventTypes)
        if (rejected == event) return SCS_RESULT_not_found;
    return SCS_RESULT_ok;
}

SCSAPI_VOID SCSAPIFUNC FakeLog(const scs_log_type_t type, const scs_string_t message) {
    if (g_fakeApi) g_fakeApi->logs.push_back(LogCall{type, message});
}

constexpr scs_value_t FloatValue(float value) {
    scs_value_t result{};
    result.type = SCS_VALUE_TYPE_float;
    result.value_float.value = value;
    return result;
}

constexpr scs_value_t U32Value(scs_u32_t value) {
    scs_value_t result{};
    result.type = SCS_VALUE_TYPE_u32;
    result.value_u32.value = value;
    return result;
}

void Publish(const ChannelCall& channel, const scs_value_t* value) {
    channel.callback(channel.name.c_str(), channel.index, value, channel.context);
}

void PublishEvent(const FakeScsApi& fake, scs_event_t event) {
    const EventCall* entry = fake.FindEvent(event);
    REQUIRE(entry != nullptr);
    REQUIRE(entry->callback != nullptr);
    entry->callback(entry->event, nullptr, entry->context);
}

const ChannelCall* ArrangeChannel(FakeScsApi& fake, Telemetry& telemetry, const std::string& name) {
    g_fakeApi = &fake;
    if (!telemetry.Register(fake.Value())) return nullptr;
    return fake.FindChannel(name);
}

bool RegisterTelemetry(FakeScsApi& fake, Telemetry& telemetry) {
    g_fakeApi = &fake;
    return telemetry.Register(fake.Value());
}

constexpr scs_value_t BoolValue(bool value) {
    scs_value_t result{};
    result.type = SCS_VALUE_TYPE_bool;
    result.value_bool.value = value ? 1 : 0;
    return result;
}

struct LampChannel {
    const char* name;
    bool TelemetrySnapshot::*field;
};

const LampChannel kLampChannels[] = {
    {"truck.light.lblinker", &TelemetrySnapshot::leftBlinker},
    {"truck.light.rblinker", &TelemetrySnapshot::rightBlinker},
    {"truck.light.parking", &TelemetrySnapshot::parkingLights},
    {"truck.light.beam.low", &TelemetrySnapshot::lowBeam},
    {"truck.light.beam.high", &TelemetrySnapshot::highBeam},
};

struct ChannelExpectation {
    std::string name;
    scs_value_type_t type = SCS_VALUE_TYPE_INVALID;
    scs_u32_t flags = 0;
    bool failsRegistration = false;
};

std::vector<ChannelExpectation> ExpectedChannels() {
    std::vector<ChannelExpectation> expected = {
        {"truck.navigation.speed.limit", SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value, true},
        {"truck.local.velocity.linear", SCS_VALUE_TYPE_fvector,
            SCS_TELEMETRY_CHANNEL_FLAG_each_frame | SCS_TELEMETRY_CHANNEL_FLAG_no_value, true},
        {"truck.world.placement", SCS_VALUE_TYPE_dplacement,
            SCS_TELEMETRY_CHANNEL_FLAG_each_frame | SCS_TELEMETRY_CHANNEL_FLAG_no_value, true},
        {"truck.effective.throttle", SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value, true},
        {"truck.effective.brake", SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value, true},
    };
    for (const LampChannel& lamp : kLampChannels)
        expected.push_back(ChannelExpectation{lamp.name, SCS_VALUE_TYPE_bool, SCS_TELEMETRY_CHANNEL_FLAG_none, false});
    return expected;
}

const ChannelExpectation* FindExpectedChannel(const std::vector<ChannelExpectation>& expected, const std::string& name) {
    for (const ChannelExpectation& entry : expected)
        if (entry.name == name) return &entry;
    return nullptr;
}

void CheckWarnings(const FakeScsApi& fake, size_t expectedCount) {
    REQUIRE(fake.logs.size() == expectedCount);
    for (const LogCall& log : fake.logs) CHECK(log.type == SCS_LOG_TYPE_warning);
}

constexpr scs_event_t kSubscribedEvents[] = {
    SCS_TELEMETRY_EVENT_started,
    SCS_TELEMETRY_EVENT_paused,
    SCS_TELEMETRY_EVENT_frame_start,
    SCS_TELEMETRY_EVENT_frame_end,
};

struct LampGroupExpectation {
    std::vector<const char*> channels;
};

const std::vector<LampGroupExpectation> kLampGroups = {
    {{"truck.light.lblinker", "truck.light.rblinker"}},
    {{"truck.light.parking", "truck.light.beam.low", "truck.light.beam.high"}},
};

constexpr std::chrono::milliseconds kSnapshotReadBound{5000};

bool ReadSnapshotWithinBound(const Telemetry& telemetry, TelemetrySnapshot& observed) {
    std::packaged_task<TelemetrySnapshot()> read{[&telemetry] { return telemetry.Read(); }};
    std::future<TelemetrySnapshot> pending = read.get_future();
    std::thread worker{std::move(read)};
    if (pending.wait_for(kSnapshotReadBound) == std::future_status::timeout) {
        worker.detach();
        return false;
    }
    observed = pending.get();
    worker.join();
    return true;
}

struct LampObserver {
    int calls = 0;
    bool readInsideCallback = false;
    bool readTimedOut = false;
    TelemetrySnapshot observedInsideCallback;
    Telemetry* telemetry = nullptr;

    void operator()() {
        ++calls;
        if (!telemetry) return;
        readTimedOut = !ReadSnapshotWithinBound(*telemetry, observedInsideCallback);
        readInsideCallback = true;
    }
};

struct MotionStep {
    scs_timestamp_t physicsMicroseconds = 0;
    bool timerRestart = false;
    bool hasVelocity = true;
    bool mistypedVelocity = false;
    float velocityX = 0.0f;
    float velocityY = 0.0f;
    float velocityZ = 0.0f;
    bool hasOrientation = true;
    float heading = 0.0f;
    float pitch = 0.0f;
    float roll = 0.0f;

    MotionStep At(scs_timestamp_t microseconds) const {
        MotionStep copy = *this;
        copy.physicsMicroseconds = microseconds;
        return copy;
    }
    MotionStep Moving(float x, float y, float z) const {
        MotionStep copy = *this;
        copy.velocityX = x;
        copy.velocityY = y;
        copy.velocityZ = z;
        return copy;
    }
    MotionStep Turned(float headingTurns) const {
        MotionStep copy = *this;
        copy.heading = headingTurns;
        return copy;
    }
    MotionStep Rolled(float pitchTurns, float rollTurns) const {
        MotionStep copy = *this;
        copy.pitch = pitchTurns;
        copy.roll = rollTurns;
        return copy;
    }
    MotionStep Restarted() const {
        MotionStep copy = *this;
        copy.timerRestart = true;
        return copy;
    }
    MotionStep WithoutVelocity() const {
        MotionStep copy = *this;
        copy.hasVelocity = false;
        return copy;
    }
    MotionStep WithoutOrientation() const {
        MotionStep copy = *this;
        copy.hasOrientation = false;
        return copy;
    }
    MotionStep Mistyped() const {
        MotionStep copy = *this;
        copy.mistypedVelocity = true;
        return copy;
    }
};

constexpr scs_value_t FVectorValue(float x, float y, float z) {
    scs_value_t result{};
    result.type = SCS_VALUE_TYPE_fvector;
    result.value_fvector.x = x;
    result.value_fvector.y = y;
    result.value_fvector.z = z;
    return result;
}

constexpr scs_value_t DPlacementValue(float heading, float pitch, float roll) {
    scs_value_t result{};
    result.type = SCS_VALUE_TYPE_dplacement;
    result.value_dplacement.position.x = 0.0;
    result.value_dplacement.position.y = 0.0;
    result.value_dplacement.position.z = 0.0;
    result.value_dplacement.orientation.heading = heading;
    result.value_dplacement.orientation.pitch = pitch;
    result.value_dplacement.orientation.roll = roll;
    return result;
}

void PublishEvent(const FakeScsApi& fake, scs_event_t event, const void* eventInfo) {
    const EventCall* entry = fake.FindEvent(event);
    REQUIRE(entry != nullptr);
    REQUIRE(entry->callback != nullptr);
    entry->callback(entry->event, eventInfo, entry->context);
}

void DriveFrame(const FakeScsApi& fake, const MotionStep& step) {
    scs_telemetry_frame_start_t start{};
    start.flags = step.timerRestart ? SCS_TELEMETRY_FRAME_START_FLAG_timer_restart : 0;
    start.paused_simulation_time = step.physicsMicroseconds;
    PublishEvent(fake, SCS_TELEMETRY_EVENT_frame_start, &start);
    const ChannelCall* velocity = fake.FindChannel("truck.local.velocity.linear");
    const ChannelCall* placement = fake.FindChannel("truck.world.placement");
    REQUIRE(velocity != nullptr);
    REQUIRE(placement != nullptr);
    const scs_value_t velocityValue = step.mistypedVelocity ? U32Value(70)
        : FVectorValue(step.velocityX, step.velocityY, step.velocityZ);
    Publish(*velocity, step.hasVelocity ? &velocityValue : nullptr);
    const scs_value_t placementValue = DPlacementValue(step.heading, step.pitch, step.roll);
    Publish(*placement, step.hasOrientation ? &placementValue : nullptr);
    PublishEvent(fake, SCS_TELEMETRY_EVENT_frame_end);
}

constexpr int BarRunFloor = 16;
constexpr int RimClearance = 4;
constexpr int AmberOverBlue = 20;
constexpr int InkChannelSeparation = 25;
constexpr int DominantChannelFloor = 150;
constexpr int PlateHighlightFloor = 400;
constexpr int DarkInkFloor = 75;
constexpr int FaceInkFloor = 200;
constexpr int SignInkCeiling = 120;
constexpr int MicroDotInkCeiling = 225;
constexpr int DotPitchCeiling = 32;
constexpr int StripSampleWidth = 16;
constexpr int StripSampleHeight = 9;
constexpr int ComfortTierDominance = 60;
constexpr int ComfortTierBalance = 8;

constexpr size_t PixelIndex(int x, int y, int width) {
    return static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x);
}

constexpr int RedOf(uint32_t p) { return static_cast<int>((p >> 16) & 255); }

constexpr int GreenOf(uint32_t p) { return static_cast<int>((p >> 8) & 255); }

constexpr int BlueOf(uint32_t p) { return static_cast<int>(p & 255); }

constexpr int AlphaOf(uint32_t p) { return static_cast<int>(p >> 24); }

constexpr int BrightnessOf(uint32_t p) { return RedOf(p) + GreenOf(p) + BlueOf(p); }

constexpr bool PlateHighlight(uint32_t p) { return BrightnessOf(p) >= PlateHighlightFloor; }

int ChannelGap(uint32_t a, uint32_t b) {
    return std::max({std::abs(RedOf(a) - RedOf(b)), std::abs(GreenOf(a) - GreenOf(b)),
        std::abs(BlueOf(a) - BlueOf(b))});
}

int ColourDistance(uint32_t a, uint32_t b) {
    return std::abs(RedOf(a) - RedOf(b)) + std::abs(GreenOf(a) - GreenOf(b)) +
        std::abs(BlueOf(a) - BlueOf(b));
}

bool IsPremultiplied(const SurfaceFrame& frame) {
    if (!frame.Pixels()) return false;
    for (int y = 0; y < frame.WindowHeight(); ++y) {
        for (int x = 0; x < frame.WindowWidth(); ++x) {
            const uint32_t p = frame.Pixels()[PixelIndex(x, y, frame.WindowWidth())];
            const uint32_t a = p >> 24;
            if (((p >> 16) & 255) > a || ((p >> 8) & 255) > a || (p & 255) > a) return false;
        }
    }
    return true;
}

uint32_t WindowPixel(const SurfaceFrame& frame, int x, int y) {
    return frame.Pixels()[PixelIndex(x, y, frame.WindowWidth())];
}

uint32_t PanelPixel(const SurfaceFrame& frame, int x, int y) {
    return WindowPixel(frame, kWindowMargin + x, kWindowMargin + y);
}

struct PanelRegion {
    int left;
    int top;
    int right;
    int bottom;
};

struct RowBand {
    int top;
    int bottom;
    int MidRow() const { return (top + bottom) / 2; }
};

struct ColumnSpan {
    int left;
    int right;
    int Width() const { return right - left + 1; }
    bool Empty() const { return right < left; }
};

struct PixelBounds {
    int left;
    int top;
    int right;
    int bottom;
    bool Empty() const { return right < left; }
    int Width() const { return right - left + 1; }
    int Height() const { return bottom - top + 1; }
};

struct PixelSnapshot {
    std::vector<uint32_t> pixels;
    int width;
    int height;

    explicit PixelSnapshot(const SurfaceFrame& frame)
        : pixels(frame.Pixels(),
            frame.Pixels() + static_cast<size_t>(frame.WindowWidth()) * frame.WindowHeight()),
          width(frame.WindowWidth()),
          height(frame.WindowHeight()) {}
    PixelSnapshot(const PixelSnapshot&) = delete;
    PixelSnapshot& operator=(const PixelSnapshot&) = delete;

    uint32_t At(int x, int y) const { return pixels[PixelIndex(x, y, width)]; }
    uint32_t PanelAt(int x, int y) const { return At(kWindowMargin + x, kWindowMargin + y); }
};

bool SamePixels(const PixelSnapshot& snapshot, const SurfaceFrame& frame) {
    return frame.Pixels() != nullptr && snapshot.width == frame.WindowWidth() &&
        snapshot.height == frame.WindowHeight() &&
        std::equal(snapshot.pixels.begin(), snapshot.pixels.end(), frame.Pixels());
}

PanelRegion SpeedColumn(const SurfaceFrame& frame) {
    return PanelRegion{0, 0, kSpeedColumnWidth, frame.PanelHeight()};
}

PanelRegion GMeterColumn(const SurfaceFrame& frame) {
    return PanelRegion{kSpeedColumnWidth, 0, frame.PanelWidth(), frame.PanelHeight()};
}

PanelRegion InsideRim(const SurfaceFrame& frame) {
    return PanelRegion{RimClearance, RimClearance, frame.PanelWidth() - RimClearance,
        frame.PanelHeight() - RimClearance};
}

PanelRegion BelowPanel(const SurfaceFrame& frame) {
    return PanelRegion{-kWindowMargin, frame.PanelHeight(), frame.PanelWidth() + kWindowMargin,
        frame.PanelHeight() + kWindowMargin};
}

PanelRegion HeaderSearch(const SurfaceFrame& frame) {
    return PanelRegion{kSpeedColumnWidth, RimClearance, frame.PanelWidth() - RimClearance,
        frame.PanelHeight() / 4};
}

PanelRegion BarSearch(const SurfaceFrame& frame) {
    return PanelRegion{kSpeedColumnWidth + (frame.PanelWidth() - kSpeedColumnWidth) / 2, 0,
        frame.PanelWidth(), frame.PanelHeight()};
}

PanelRegion ValueTailSearch(const SurfaceFrame& frame) {
    return PanelRegion{frame.PanelWidth() * 3 / 4, 0, frame.PanelWidth(), frame.PanelHeight()};
}

constexpr bool FaceInkPixel(uint32_t p) {
    return std::min({RedOf(p), GreenOf(p), BlueOf(p)}) >= FaceInkFloor;
}

constexpr bool UnitInkPixel(uint32_t p) { return std::max({RedOf(p), GreenOf(p), BlueOf(p)}) > DarkInkFloor; }

int VisibleIn(const SurfaceFrame& frame, const PanelRegion& region) {
    int visible = 0;
    for (int y = region.top; y < region.bottom; ++y)
        for (int x = region.left; x < region.right; ++x)
            if (AlphaOf(PanelPixel(frame, x, y)) > 0) ++visible;
    return visible;
}

int MaxAlphaIn(const SurfaceFrame& frame, const PanelRegion& region) {
    int widest = 0;
    for (int y = region.top; y < region.bottom; ++y)
        for (int x = region.left; x < region.right; ++x)
            widest = std::max(widest, AlphaOf(PanelPixel(frame, x, y)));
    return widest;
}

int MaxBlueOverRed(const SurfaceFrame& frame, const PanelRegion& region) {
    int widest = 0;
    for (int y = region.top; y < region.bottom; ++y)
        for (int x = region.left; x < region.right; ++x)
            widest = std::max(widest, BlueOf(PanelPixel(frame, x, y)) - RedOf(PanelPixel(frame, x, y)));
    return widest;
}

bool MarginPixel(const SurfaceFrame& frame, int x, int y) {
    return x < kWindowMargin || y < kWindowMargin ||
        x >= kWindowMargin + frame.PanelWidth() || y >= kWindowMargin + frame.PanelHeight();
}

struct MarginMeasure {
    int visible;
    int tinted;
    long long alpha;
};

MarginMeasure MeasureMargin(const SurfaceFrame& frame, int fromX, int toX) {
    MarginMeasure measure{0, 0, 0};
    for (int y = 0; y < frame.WindowHeight(); ++y) {
        for (int x = fromX; x < toX; ++x) {
            if (!MarginPixel(frame, x, y)) continue;
            const uint32_t p = WindowPixel(frame, x, y);
            measure.alpha += AlphaOf(p);
            if (AlphaOf(p) == 0) continue;
            ++measure.visible;
            if (RedOf(p) > BlueOf(p) + AmberOverBlue) ++measure.tinted;
        }
    }
    return measure;
}

int ChangedPixels(const PixelSnapshot& before, const SurfaceFrame& after, const PanelRegion& region) {
    int changed = 0;
    for (int y = region.top; y < region.bottom; ++y)
        for (int x = region.left; x < region.right; ++x)
            if (before.PanelAt(x, y) != PanelPixel(after, x, y)) ++changed;
    return changed;
}

constexpr bool IsLatitudeInk(uint32_t p) {
    return BlueOf(p) - RedOf(p) >= InkChannelSeparation && GreenOf(p) - RedOf(p) >= InkChannelSeparation;
}

constexpr bool IsLongitudinalInk(uint32_t p) {
    return BlueOf(p) - GreenOf(p) >= InkChannelSeparation && RedOf(p) - GreenOf(p) >= InkChannelSeparation;
}

constexpr bool IsThrottleInk(uint32_t p) {
    return GreenOf(p) - RedOf(p) >= InkChannelSeparation && GreenOf(p) - BlueOf(p) >= InkChannelSeparation;
}

constexpr bool IsBrakeInk(uint32_t p) {
    return RedOf(p) - GreenOf(p) >= InkChannelSeparation && RedOf(p) - BlueOf(p) >= InkChannelSeparation;
}

bool HasTextInk(uint32_t p, bool light) {
    if (light) return std::min({RedOf(p), GreenOf(p), BlueOf(p)}) < MicroDotInkCeiling;
    return std::max({RedOf(p), GreenOf(p), BlueOf(p)}) > DarkInkFloor;
}

constexpr bool IsCyanPixel(uint32_t p) {
    return BlueOf(p) > RedOf(p) + InkChannelSeparation && GreenOf(p) > RedOf(p) + InkChannelSeparation;
}

constexpr bool IsPurplePixel(uint32_t p) { return BlueOf(p) > GreenOf(p) + InkChannelSeparation; }

enum class ComfortTier { None, Green, Yellow, Red };

constexpr int ChannelSpread(uint32_t p) {
    return std::max({RedOf(p), GreenOf(p), BlueOf(p)}) - std::min({RedOf(p), GreenOf(p), BlueOf(p)});
}

constexpr ComfortTier ComfortTierOf(uint32_t p) {
    if (std::max({RedOf(p), GreenOf(p), BlueOf(p)}) < DominantChannelFloor) return ComfortTier::None;
    const int redDominance = 2 * RedOf(p) - GreenOf(p) - BlueOf(p);
    const int greenDominance = 2 * GreenOf(p) - RedOf(p) - BlueOf(p);
    if (greenDominance >= 2 * ComfortTierDominance) return ComfortTier::Green;
    if (redDominance < 2 * ComfortTierDominance) return ComfortTier::None;
    return greenDominance >= 2 * ComfortTierBalance ? ComfortTier::Yellow : ComfortTier::Red;
}

constexpr bool IsComfortInk(uint32_t p) { return ChannelSpread(p) >= ComfortTierDominance; }

void AppendBandRow(std::vector<RowBand>& bands, int row) {
    if (!bands.empty() && row == bands.back().bottom) {
        bands.back().bottom = row + 1;
    } else {
        bands.push_back(RowBand{row, row + 1});
    }
}

int LongestChangeRun(const PixelSnapshot& before, const SurfaceFrame& after, int row,
    const PanelRegion& region) {
    int longest = 0;
    int run = 0;
    for (int x = region.left; x < region.right; ++x) {
        run = before.PanelAt(x, row) != PanelPixel(after, x, row) ? run + 1 : 0;
        longest = std::max(longest, run);
    }
    return longest;
}

std::vector<RowBand> FilledBands(const PixelSnapshot& before, const SurfaceFrame& after,
    const PanelRegion& region) {
    std::vector<RowBand> bands;
    for (int y = region.top; y < region.bottom; ++y) {
        if (LongestChangeRun(before, after, y, region) < BarRunFloor) continue;
        AppendBandRow(bands, y);
    }
    return bands;
}

std::vector<RowBand> ChangedRowBands(const PixelSnapshot& before, const SurfaceFrame& after,
    const PanelRegion& region) {
    std::vector<RowBand> bands;
    for (int y = region.top; y < region.bottom; ++y) {
        bool changed = false;
        for (int x = region.left; x < region.right && !changed; ++x)
            changed = before.PanelAt(x, y) != PanelPixel(after, x, y);
        if (!changed) continue;
        AppendBandRow(bands, y);
    }
    return bands;
}

template <typename Ink>
std::vector<RowBand> InkRowBands(const SurfaceFrame& frame, const PanelRegion& region, Ink ink) {
    std::vector<RowBand> bands;
    for (int y = region.top; y < region.bottom; ++y) {
        bool inked = false;
        for (int x = region.left; x < region.right && !inked; ++x) inked = ink(PanelPixel(frame, x, y));
        if (inked) AppendBandRow(bands, y);
    }
    return bands;
}

template <typename Ink>
ColumnSpan WidestInkSpan(const SurfaceFrame& frame, int row, const PanelRegion& region, Ink ink) {
    ColumnSpan best{-1, -1};
    int start = -1;
    for (int x = region.left; x <= region.right; ++x) {
        const bool lit = x < region.right && ink(PanelPixel(frame, x, row));
        if (lit) {
            if (start < 0) start = x;
            continue;
        }
        if (start >= 0) {
            if (x - start > best.Width()) best = ColumnSpan{start, x - 1};
            start = -1;
        }
    }
    return best;
}

template <typename Ink>
PixelBounds InkBounds(const SurfaceFrame& frame, const PanelRegion& region, Ink ink) {
    PixelBounds bounds{region.right, region.bottom, -1, -1};
    for (int y = region.top; y < region.bottom; ++y) {
        for (int x = region.left; x < region.right; ++x) {
            if (!ink(PanelPixel(frame, x, y))) continue;
            bounds.left = std::min(bounds.left, x);
            bounds.top = std::min(bounds.top, y);
            bounds.right = std::max(bounds.right, x);
            bounds.bottom = std::max(bounds.bottom, y);
        }
    }
    return bounds;
}

ComfortTier RepresentativeComfortTier(const SurfaceFrame& frame, const PanelRegion& region) {
    long long red = 0;
    long long green = 0;
    long long blue = 0;
    long long count = 0;
    for (int y = region.top; y < region.bottom; ++y)
        for (int x = region.left; x < region.right; ++x) {
            const uint32_t p = PanelPixel(frame, x, y);
            if (ComfortTierOf(p) == ComfortTier::None) continue;
            red += RedOf(p);
            green += GreenOf(p);
            blue += BlueOf(p);
            ++count;
        }
    if (count == 0) return ComfortTier::None;
    const auto channel = [count](long long total) { return static_cast<int>(total / count); };
    return ComfortTierOf((static_cast<uint32_t>(channel(red)) << 16) |
        (static_cast<uint32_t>(channel(green)) << 8) | static_cast<uint32_t>(channel(blue)));
}

template <typename Ink>
int CountInk(const SurfaceFrame& frame, const PanelRegion& region, Ink ink) {
    int count = 0;
    for (int y = region.top; y < region.bottom; ++y)
        for (int x = region.left; x < region.right; ++x)
            if (ink(PanelPixel(frame, x, y))) ++count;
    return count;
}

template <typename Ink>
int CountInkGroups(const SurfaceFrame& frame, const PanelRegion& region, Ink ink) {
    int groups = 0;
    bool inside = false;
    for (int x = region.left; x < region.right; ++x) {
        bool inked = false;
        for (int y = region.top; y < region.bottom && !inked; ++y) inked = ink(PanelPixel(frame, x, y));
        if (inked && !inside) ++groups;
        inside = inked;
    }
    return groups;
}

template <typename Ink>
ColumnSpan WidestEmptyGap(const SurfaceFrame& frame, const PanelRegion& region, Ink ink) {
    ColumnSpan best{-1, -1};
    const PixelBounds bounds = InkBounds(frame, region, ink);
    if (bounds.Empty()) return best;
    int start = -1;
    for (int x = bounds.left; x <= bounds.right + 1; ++x) {
        bool inked = true;
        if (x <= bounds.right) {
            inked = false;
            for (int y = region.top; y < region.bottom && !inked; ++y)
                inked = ink(PanelPixel(frame, x, y));
        }
        if (!inked) {
            if (start < 0) start = x;
            continue;
        }
        if (start >= 0) {
            if (x - start > best.Width()) best = ColumnSpan{start, x - 1};
            start = -1;
        }
    }
    return best;
}

ColumnSpan WidestRowDifference(const SurfaceFrame& frame, const PanelRegion& region) {
    ColumnSpan best{-1, -1};
    for (int y = region.top + 1; y < region.bottom; ++y) {
        int start = -1;
        for (int x = region.left; x <= region.right; ++x) {
            const bool shifted = x < region.right &&
                PanelPixel(frame, x, y) != PanelPixel(frame, x, y - 1);
            if (shifted) {
                if (start < 0) start = x;
                continue;
            }
            if (start >= 0) {
                if (x - start > best.Width()) best = ColumnSpan{start, x - 1};
                start = -1;
            }
        }
    }
    return best;
}

struct ValueRows {
    std::vector<RowBand> bands;
    PixelBounds latitude{0, 0, -1, -1};
    PixelBounds longitudinal{0, 0, -1, -1};
};

ValueRows MeasureValueRows(const PixelSnapshot& before, const SurfaceFrame& flipped, const PanelRegion& tail) {
    ValueRows rows;
    rows.bands = ChangedRowBands(before, flipped, tail);
    if (rows.bands.size() != 2) return rows;
    const PanelRegion latitudeRows{tail.left, rows.bands.front().top, tail.right, rows.bands.front().bottom};
    const PanelRegion longitudinalRows{tail.left, rows.bands.back().top, tail.right, rows.bands.back().bottom};
    rows.latitude = InkBounds(flipped, latitudeRows, IsLatitudeInk);
    rows.longitudinal = InkBounds(flipped, longitudinalRows, IsLongitudinalInk);
    return rows;
}

uint32_t MedianRowColour(const SurfaceFrame& frame, int row, const PanelRegion& region) {
    std::vector<int> red;
    std::vector<int> green;
    std::vector<int> blue;
    for (int x = region.left; x < region.right; ++x) {
        const uint32_t p = PanelPixel(frame, x, row);
        red.push_back(RedOf(p));
        green.push_back(GreenOf(p));
        blue.push_back(BlueOf(p));
    }
    auto median = [](std::vector<int>& values) {
        std::sort(values.begin(), values.end());
        return values[values.size() / 2];
    };
    const int r = median(red);
    const int g = median(green);
    const int b = median(blue);
    return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

int ColourDeparture(const SurfaceFrame& frame, int row, const PanelRegion& region, uint32_t reference) {
    int column = region.left;
    int widest = -1;
    for (int x = region.left; x < region.right; ++x) {
        const int distance = ColourDistance(PanelPixel(frame, x, row), reference);
        if (distance > widest) {
            widest = distance;
            column = x;
        }
    }
    return column;
}

int CornerInset(const SurfaceFrame& frame) {
    for (int x = 0; x < frame.PanelWidth(); ++x)
        if (AlphaOf(PanelPixel(frame, x, 0)) == 255) return x;
    return 0;
}

PanelRegion PanelInterior(const SurfaceFrame& frame) {
    const int inset = CornerInset(frame);
    return PanelRegion{inset, inset, frame.PanelWidth() - inset, frame.PanelHeight() - inset};
}

int ParityMismatch(const PixelSnapshot& combined, const SurfaceFrame& card, int inset) {
    int mismatch = 0;
    for (int y = inset; y < card.PanelHeight() - inset; ++y)
        for (int x = inset; x < card.PanelWidth() - inset; ++x)
            if (PanelPixel(card, x, y) != combined.PanelAt(kGCardLeft + x, y)) ++mismatch;
    return mismatch;
}

bool PanelRegionsMatch(const PixelSnapshot& a, const PixelSnapshot& b, const PanelRegion& region) {
    if (a.width != b.width || a.height != b.height) return false;
    for (int y = region.top; y < region.bottom; ++y)
        for (int x = region.left; x < region.right; ++x)
            if (a.PanelAt(x, y) != b.PanelAt(x, y)) return false;
    return true;
}

int MeanPanelBrightness(const SurfaceFrame& frame, const PanelRegion& region) {
    long long total = 0;
    for (int y = region.top; y < region.bottom; ++y)
        for (int x = region.left; x < region.right; ++x) total += BrightnessOf(PanelPixel(frame, x, y));
    const long long pixels = (static_cast<long long>(region.right) - region.left) *
        (static_cast<long long>(region.bottom) - region.top);
    return static_cast<int>(total / pixels);
}

uint32_t ModePanelPixel(const SurfaceFrame& frame, const PanelRegion& region) {
    if (region.right <= region.left || region.bottom <= region.top) return 0;
    std::vector<uint32_t> values;
    values.reserve((static_cast<size_t>(region.right) - static_cast<size_t>(region.left)) *
        (static_cast<size_t>(region.bottom) - static_cast<size_t>(region.top)));
    for (int y = region.top; y < region.bottom; ++y)
        for (int x = region.left; x < region.right; ++x) {
            const uint32_t p = PanelPixel(frame, x, y);
            if (AlphaOf(p) == 255) values.push_back(p);
        }
    if (values.empty()) return 0;
    std::sort(values.begin(), values.end());
    uint32_t best = values.front();
    size_t bestCount = 0;
    size_t runStart = 0;
    for (size_t i = 1; i <= values.size(); ++i) {
        if (i == values.size() || values[i] != values[runStart]) {
            const size_t count = i - runStart;
            if (count > bestCount) {
                bestCount = count;
                best = values[runStart];
            }
            runStart = i;
        }
    }
    return best;
}

PanelRegion FindClearInteriorStrip(const SurfaceFrame& frame, int stripWidth, int stripHeight) {
    const PanelRegion search = InsideRim(frame);
    const uint32_t modePixel = ModePanelPixel(frame, search);
    PanelRegion best{search.left, search.top, search.left + stripWidth, search.top + stripHeight};
    long long bestDistance = -1;
    for (int y0 = search.top; y0 + stripHeight <= search.bottom; ++y0) {
        for (int x0 = search.left; x0 + stripWidth <= search.right; ++x0) {
            long long totalDistance = 0;
            bool allOpaque = true;
            for (int y = y0; y < y0 + stripHeight && allOpaque; ++y) {
                for (int x = x0; x < x0 + stripWidth; ++x) {
                    const uint32_t p = PanelPixel(frame, x, y);
                    if (AlphaOf(p) != 255) {
                        allOpaque = false;
                        break;
                    }
                    totalDistance += ColourDistance(p, modePixel);
                }
            }
            if (allOpaque && (bestDistance < 0 || totalDistance < bestDistance)) {
                bestDistance = totalDistance;
                best = PanelRegion{x0, y0, x0 + stripWidth, y0 + stripHeight};
            }
        }
    }
    return best;
}

int HorizontalRepeat(const SurfaceFrame& frame, const PanelRegion& region) {
    for (int period = 2; period <= DotPitchCeiling; ++period) {
        bool repeats = true;
        for (int y = region.top; y < region.bottom && repeats; ++y)
            for (int x = region.left; x + period < region.right && repeats; ++x)
                repeats = PanelPixel(frame, x, y) == PanelPixel(frame, x + period, y);
        if (repeats) return period;
    }
    return 0;
}

bool RepeatsVertically(const SurfaceFrame& frame, const PanelRegion& region, int period) {
    for (int y = region.top; y + period < region.bottom; ++y)
        for (int x = region.left; x < region.right; ++x)
            if (PanelPixel(frame, x, y) != PanelPixel(frame, x, y + period)) return false;
    return true;
}

int MaxHorizontalStep(const SurfaceFrame& frame, const PanelRegion& region) {
    int maxStep = 0;
    for (int y = region.top; y < region.bottom; ++y) {
        for (int x = region.left; x + 1 < region.right; ++x) {
            maxStep = std::max(maxStep, ChannelGap(PanelPixel(frame, x, y), PanelPixel(frame, x + 1, y)));
        }
    }
    return maxStep;
}

Texture UniformTexture(Rgb color) {
    Texture texture;
    texture.width = 4;
    texture.height = 4;
    texture.pixels.assign(16, Pack(color));
    return texture;
}

Texture SplitTexture(int width, int height, Rgb leftHalf, Rgb rightHalf) {
    Texture texture;
    texture.width = width;
    texture.height = height;
    texture.pixels.resize(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            texture.pixels[PixelIndex(x, y, width)] = Pack(x < width / 2 ? leftHalf : rightHalf);
    return texture;
}

constexpr bool IsSignInk(uint32_t p) {
    return RedOf(p) < SignInkCeiling && GreenOf(p) < SignInkCeiling && BlueOf(p) < SignInkCeiling;
}

constexpr uint32_t CenterTickInk(bool light) { return light ? 0x00000000u : 0x00FFFFFFu; }

PanelRegion RegionOf(const PixelBounds& bounds) {
    if (bounds.Empty()) return PanelRegion{0, 0, -1, 0};
    return PanelRegion{bounds.left, bounds.top, bounds.right + 1, bounds.bottom + 1};
}

PanelRegion SignFace(const SurfaceFrame& frame) {
    return RegionOf(InkBounds(frame, SpeedColumn(frame), FaceInkPixel));
}

PanelRegion PlateBrightRegion(const SurfaceFrame& frame) {
    const PanelRegion column = GMeterColumn(frame);
    const PixelBounds lit = InkBounds(frame, column, PlateHighlight);
    if (lit.Empty()) return column;
    return RegionOf(lit);
}

PanelRegion SpeedUnitBand(const SurfaceFrame& frame) {
    const PanelRegion face = SignFace(frame);
    const PanelRegion below{0, face.bottom, kSpeedColumnWidth, frame.PanelHeight()};
    return RegionOf(InkBounds(frame, below, UnitInkPixel));
}

PixelBounds ChangedBounds(const PixelSnapshot& before, const SurfaceFrame& after, const PanelRegion& region) {
    PixelBounds bounds{region.right, region.bottom, -1, -1};
    for (int y = region.top; y < region.bottom; ++y) {
        for (int x = region.left; x < region.right; ++x) {
            if (before.PanelAt(x, y) == PanelPixel(after, x, y)) continue;
            bounds.left = std::min(bounds.left, x);
            bounds.top = std::min(bounds.top, y);
            bounds.right = std::max(bounds.right, x);
            bounds.bottom = std::max(bounds.bottom, y);
        }
    }
    return bounds;
}

constexpr int SignTextAlignmentTolerance = 4;

struct SignText {
    PixelBounds ink{-1, -1, -1, -1};
    PixelBounds disc{-1, -1, -1, -1};
    int centreX = 0;
    int centreY = 0;
    int faceRadius = 0;

    bool Rendered() const { return ink.left >= 0; }
    int Width() const { return ink.Width(); }
    int Height() const { return ink.Height(); }
    bool Centred() const {
        return Rendered() && std::abs(ink.left + ink.right - (disc.left + disc.right)) <= SignTextAlignmentTolerance;
    }
    bool FitsInsideFace() const {
        if (!Rendered()) return false;
        const int farX = std::max(std::abs(ink.left - centreX), std::abs(ink.right - centreX));
        const int farY = std::max(std::abs(ink.top - centreY), std::abs(ink.bottom - centreY));
        return farX * farX + farY * farY <= faceRadius * faceRadius;
    }
};

SignText MeasureSignText(const SurfaceFrame& frame) {
    SignText text;
    const PanelRegion face = SignFace(frame);
    if (face.right <= face.left || face.bottom <= face.top) return text;
    text.centreX = face.left + (face.right - face.left) / 2;
    text.centreY = face.top + (face.bottom - face.top) / 2;
    text.faceRadius = std::min(face.right - face.left, face.bottom - face.top) / 2;
    text.disc = PixelBounds{face.left, face.top, face.right - 1, face.bottom - 1};
    text.ink = PixelBounds{face.right, face.bottom, -1, -1};
    for (int y = face.top; y < face.bottom; ++y) {
        for (int x = face.left; x < face.right; ++x) {
            const int dx = x - text.centreX;
            const int dy = y - text.centreY;
            if (dx * dx + dy * dy > text.faceRadius * text.faceRadius) continue;
            if (!IsSignInk(PanelPixel(frame, x, y))) continue;
            text.ink.left = std::min(text.ink.left, x);
            text.ink.top = std::min(text.ink.top, y);
            text.ink.right = std::max(text.ink.right, x);
            text.ink.bottom = std::max(text.ink.bottom, y);
        }
    }
    if (!text.Rendered()) text.ink = PixelBounds{-1, -1, -1, -1};
    return text;
}

int SignDigitGroups(const SurfaceFrame& frame, const SignText& text) {
    if (!text.Rendered()) return 0;
    return CountInkGroups(frame, RegionOf(text.ink), IsSignInk);
}

int CenterX(const RECT& r) { return (r.left + r.right) / 2; }
int CenterY(const RECT& r) { return (r.top + r.bottom) / 2; }

std::wstring TemporaryFilePath(const wchar_t* name) {
    wchar_t tempDir[MAX_PATH]{};
    const DWORD length = GetTempPathW(MAX_PATH, tempDir);
    REQUIRE(length != 0);
    REQUIRE(length < MAX_PATH);
    return std::wstring(tempDir) + name;
}

class TemporaryFile {
public:
    explicit TemporaryFile(const wchar_t* name) : path(TemporaryFilePath(name)) { DeleteFileW(path.c_str()); }
    ~TemporaryFile() { DeleteFileW(path.c_str()); }
    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;
    TemporaryFile(TemporaryFile&&) = delete;
    TemporaryFile& operator=(TemporaryFile&&) = delete;

    const std::wstring& Path() const { return path; }
    const wchar_t* Text() const { return path.c_str(); }

private:
    std::wstring path;
};

std::function<std::wstring()> AtPath(std::wstring path) {
    return [path] { return path; };
}

std::vector<uint32_t> RegionPixels(const std::vector<uint32_t>& pixels, int width, const RECT& region) {
    std::vector<uint32_t> out;
    if (pixels.empty()) return out;
    for (int y = region.top; y < region.bottom; ++y)
        for (int x = region.left; x < region.right; ++x)
            out.push_back(pixels[static_cast<size_t>(y) * width + x]);
    return out;
}

int DeltaFrom(const std::vector<uint32_t>& before, const std::vector<uint32_t>& after) {
    if (before.size() != after.size()) return -1;
    int changed = 0;
    for (size_t i = 0; i < before.size(); ++i)
        if (before[i] != after[i]) ++changed;
    return changed;
}

}
