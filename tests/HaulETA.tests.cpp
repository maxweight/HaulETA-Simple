#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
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

}

TEST_CASE("registration subscribes every reading and gameplay event by name") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));

    const std::vector<ChannelExpectation> expected = ExpectedChannels();
    for (const ChannelExpectation& entry : expected) {
        CAPTURE(entry.name);
        const ChannelCall* channel = fake.FindChannel(entry.name);
        REQUIRE(channel != nullptr);
        CHECK(channel->index == SCS_U32_NIL);
        CHECK(channel->type == entry.type);
        CHECK(channel->flags == entry.flags);
        CHECK(channel->context == &telemetry);
    }
    CHECK(fake.channels.size() == expected.size());
    for (const ChannelCall& channel : fake.channels) {
        CAPTURE(channel.name);
        CHECK(FindExpectedChannel(expected, channel.name) != nullptr);
        CHECK(channel.context == &telemetry);
    }
    for (const scs_event_t event : kSubscribedEvents) {
        CAPTURE(static_cast<int>(event));
        const EventCall* entry = fake.FindEvent(event);
        REQUIRE(entry != nullptr);
        CHECK(entry->context == &telemetry);
    }
    CHECK(fake.events.size() == _countof(kSubscribedEvents));
}

TEST_CASE("driving activity follows the gameplay events") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    CHECK_FALSE(telemetry.Read().driverActive);

    PublishEvent(fake, SCS_TELEMETRY_EVENT_started);
    CHECK(telemetry.Read().driverActive);

    PublishEvent(fake, SCS_TELEMETRY_EVENT_paused);
    CHECK_FALSE(telemetry.Read().driverActive);
}

TEST_CASE("a channel reading reaches only the instance that registered it") {
    FakeScsApi fake;
    Telemetry owner;
    Telemetry other;
    const ChannelCall* channel = ArrangeChannel(fake, owner, "truck.navigation.speed.limit");
    REQUIRE(channel != nullptr);
    const scs_value_t value = FloatValue(25.5f);
    Publish(*channel, &value);
    CHECK(owner.Read().speedLimitMps.has_value());
    CHECK_FALSE(other.Read().speedLimitMps.has_value());
}

TEST_CASE("speed limit value") {
    FakeScsApi fake;
    Telemetry telemetry;
    const ChannelCall* channel = ArrangeChannel(fake, telemetry, "truck.navigation.speed.limit");
    REQUIRE(channel != nullptr);
    const scs_value_t value = FloatValue(25.5f);
    Publish(*channel, &value);
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.speedLimitMps.has_value());
    CHECK(*snapshot.speedLimitMps == doctest::Approx(25.5f));
    CHECK_FALSE(snapshot.acceleration.has_value());
}

TEST_CASE("acceleration value") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(-3.0f, 0.0f, -4.0f));
    DriveFrame(fake, MotionStep{}.At(1100000).Moving(-4.5f, 0.0f, -1.75f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(-15.0f));
    CHECK(snapshot.acceleration->z == doctest::Approx(22.5f));
    CHECK_FALSE(snapshot.speedLimitMps.has_value());
}

TEST_CASE("effective throttle and brake values") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    const ChannelCall* throttle = fake.FindChannel("truck.effective.throttle");
    const ChannelCall* brake = fake.FindChannel("truck.effective.brake");
    REQUIRE(throttle != nullptr);
    REQUIRE(brake != nullptr);

    const scs_value_t throttleVal = FloatValue(0.75f);
    const scs_value_t brakeVal = FloatValue(0.35f);
    Publish(*throttle, &throttleVal);
    Publish(*brake, &brakeVal);

    TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.effectiveThrottle.has_value());
    REQUIRE(snapshot.effectiveBrake.has_value());
    CHECK(*snapshot.effectiveThrottle == doctest::Approx(0.75f));
    CHECK(*snapshot.effectiveBrake == doctest::Approx(0.35f));

    Publish(*throttle, nullptr);
    const scs_value_t wrongType = U32Value(1);
    Publish(*brake, &wrongType);
    snapshot = telemetry.Read();
    CHECK_FALSE(snapshot.effectiveThrottle.has_value());
    CHECK_FALSE(snapshot.effectiveBrake.has_value());

    Publish(*throttle, &throttleVal);
    Publish(*brake, &brakeVal);
    telemetry.Reset();
    snapshot = telemetry.Read();
    CHECK_FALSE(snapshot.effectiveThrottle.has_value());
    CHECK_FALSE(snapshot.effectiveBrake.has_value());
}

TEST_CASE("absent value") {
    FakeScsApi fake;
    Telemetry telemetry;
    const ChannelCall* speedLimit = ArrangeChannel(fake, telemetry, "truck.navigation.speed.limit");
    REQUIRE(speedLimit != nullptr);
    const scs_value_t wrongType = U32Value(70);

    SUBCASE("null value") {
        Publish(*speedLimit, nullptr);
        DriveFrame(fake, MotionStep{}.At(1000000).WithoutVelocity());
        DriveFrame(fake, MotionStep{}.At(1100000));
        const TelemetrySnapshot snapshot = telemetry.Read();
        CHECK_FALSE(snapshot.speedLimitMps.has_value());
        CHECK_FALSE(snapshot.acceleration.has_value());
    }

    SUBCASE("wrongly typed value") {
        Publish(*speedLimit, &wrongType);
        DriveFrame(fake, MotionStep{}.At(1000000));
        DriveFrame(fake, MotionStep{}.At(1100000).Mistyped());
        const TelemetrySnapshot snapshot = telemetry.Read();
        CHECK_FALSE(snapshot.speedLimitMps.has_value());
        CHECK_FALSE(snapshot.acceleration.has_value());
    }
}

TEST_CASE("value then absence") {
    FakeScsApi fake;
    Telemetry telemetry;
    const ChannelCall* speedLimit = ArrangeChannel(fake, telemetry, "truck.navigation.speed.limit");
    REQUIRE(speedLimit != nullptr);

    const scs_value_t limit = FloatValue(30.0f);
    Publish(*speedLimit, &limit);
    DriveFrame(fake, MotionStep{}.At(1000000));
    DriveFrame(fake, MotionStep{}.At(1100000).Moving(0.5f, 0.0f, -0.25f));
    TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.speedLimitMps.has_value());
    REQUIRE(snapshot.acceleration.has_value());

    Publish(*speedLimit, nullptr);
    DriveFrame(fake, MotionStep{}.At(1200000).WithoutOrientation());
    snapshot = telemetry.Read();
    CHECK_FALSE(snapshot.speedLimitMps.has_value());
    CHECK_FALSE(snapshot.acceleration.has_value());
}

TEST_CASE("reset") {
    FakeScsApi fake;
    Telemetry telemetry;
    const ChannelCall* speedLimit = ArrangeChannel(fake, telemetry, "truck.navigation.speed.limit");
    REQUIRE(speedLimit != nullptr);

    const scs_value_t limit = FloatValue(20.0f);
    Publish(*speedLimit, &limit);
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.1f, 0.0f, 0.2f));
    DriveFrame(fake, MotionStep{}.At(1100000).Moving(0.2f, 0.0f, 0.4f));
    PublishEvent(fake, SCS_TELEMETRY_EVENT_started);
    REQUIRE(telemetry.Read().speedLimitMps.has_value());
    REQUIRE(telemetry.Read().acceleration.has_value());
    REQUIRE(telemetry.Read().driverActive);

    telemetry.Reset();

    const TelemetrySnapshot snapshot = telemetry.Read();
    CHECK_FALSE(snapshot.speedLimitMps.has_value());
    CHECK_FALSE(snapshot.acceleration.has_value());
    CHECK_FALSE(telemetry.Read().driverActive);

    DriveFrame(fake, MotionStep{}.At(1200000).Moving(0.3f, 0.0f, 0.6f));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1300000).Moving(0.4f, 0.0f, 0.8f));
    const TelemetrySnapshot resumed = telemetry.Read();
    REQUIRE(resumed.acceleration.has_value());
    CHECK(resumed.acceleration->x == doctest::Approx(1.0f));
}

TEST_CASE("lamp channels reach the snapshot") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));

    for (const LampChannel& lamp : kLampChannels) {
        CAPTURE(lamp.name);
        const ChannelCall* channel = fake.FindChannel(lamp.name);
        REQUIRE(channel != nullptr);
        CHECK(channel->index == SCS_U32_NIL);
        CHECK(channel->type == SCS_VALUE_TYPE_bool);
        CHECK(channel->context == &telemetry);
        const scs_value_t on = BoolValue(true);
        Publish(*channel, &on);
        CHECK(telemetry.Read().*(lamp.field));
        const scs_value_t off = BoolValue(false);
        Publish(*channel, &off);
        CHECK_FALSE(telemetry.Read().*(lamp.field));
    }
}

TEST_CASE("an unreported lamp channel stays off") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));

    for (const LampChannel& lamp : kLampChannels) {
        CAPTURE(lamp.name);
        const ChannelCall* channel = fake.FindChannel(lamp.name);
        REQUIRE(channel != nullptr);

        SUBCASE("null value") {
            Publish(*channel, nullptr);
        }

        SUBCASE("wrongly typed value") {
            const scs_value_t mistyped = U32Value(1);
            Publish(*channel, &mistyped);
        }
        CHECK_FALSE(telemetry.Read().*(lamp.field));
    }
}

TEST_CASE("a lamp transition wakes the glow animation") {
    FakeScsApi fake;
    LampObserver observer;
    Telemetry telemetry([&observer] { observer(); });
    observer.telemetry = &telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));

    for (const LampChannel& lamp : kLampChannels) {
        CAPTURE(lamp.name);
        const ChannelCall* channel = fake.FindChannel(lamp.name);
        REQUIRE(channel != nullptr);
        const int before = observer.calls;
        const scs_value_t on = BoolValue(true);
        Publish(*channel, &on);
        CHECK(observer.calls == before + 1);
        const scs_value_t off = BoolValue(false);
        Publish(*channel, &off);
        CHECK(observer.calls == before + 2);
    }
}

TEST_CASE("re-publishing the same lamp state stays silent") {
    FakeScsApi fake;
    LampObserver observer;
    Telemetry telemetry([&observer] { observer(); });
    const ChannelCall* channel = ArrangeChannel(fake, telemetry, "truck.light.beam.high");
    REQUIRE(channel != nullptr);

    const scs_value_t on = BoolValue(true);
    Publish(*channel, &on);
    REQUIRE(observer.calls == 1);

    Publish(*channel, &on);
    CHECK(observer.calls == 1);

    Publish(*channel, nullptr);
    CHECK(observer.calls == 2);
    Publish(*channel, nullptr);
    CHECK(observer.calls == 2);

    const scs_value_t mistyped = U32Value(1);
    Publish(*channel, &mistyped);
    CHECK(observer.calls == 2);

    const scs_value_t off = BoolValue(false);
    Publish(*channel, &off);
    CHECK(observer.calls == 2);
}

TEST_CASE("reset clears every lamp without waking the glow animation") {
    FakeScsApi fake;
    LampObserver observer;
    Telemetry telemetry([&observer] { observer(); });
    REQUIRE(RegisterTelemetry(fake, telemetry));
    const scs_value_t on = BoolValue(true);
    for (const LampChannel& lamp : kLampChannels) {
        CAPTURE(lamp.name);
        const ChannelCall* channel = fake.FindChannel(lamp.name);
        REQUIRE(channel != nullptr);
        Publish(*channel, &on);
    }
    const int wakeups = observer.calls;
    REQUIRE(wakeups == static_cast<int>(_countof(kLampChannels)));
    REQUIRE(telemetry.Read().parkingLights);

    telemetry.Reset();

    const TelemetrySnapshot snapshot = telemetry.Read();
    CHECK_FALSE(snapshot.leftBlinker);
    CHECK_FALSE(snapshot.rightBlinker);
    CHECK_FALSE(snapshot.parkingLights);
    CHECK_FALSE(snapshot.lowBeam);
    CHECK_FALSE(snapshot.highBeam);
    CHECK(observer.calls == wakeups);
}

TEST_CASE("the lamp callback can read the snapshot without deadlocking") {
    FakeScsApi fake;
    LampObserver observer;
    Telemetry telemetry([&observer] { observer(); });
    observer.telemetry = &telemetry;
    const ChannelCall* channel = ArrangeChannel(fake, telemetry, "truck.light.lblinker");
    REQUIRE(channel != nullptr);

    const scs_value_t on = BoolValue(true);
    Publish(*channel, &on);

    REQUIRE_FALSE(observer.readTimedOut);
    REQUIRE(observer.readInsideCallback);
    CHECK(observer.observedInsideCallback.leftBlinker);
}

TEST_CASE("a telemetry without a lamp observer tolerates lamp updates") {
    FakeScsApi fake;
    Telemetry telemetry;
    const ChannelCall* channel = ArrangeChannel(fake, telemetry, "truck.light.rblinker");
    REQUIRE(channel != nullptr);

    const scs_value_t on = BoolValue(true);
    Publish(*channel, &on);
    CHECK(telemetry.Read().rightBlinker);
}

TEST_CASE("a rejected reading channel fails registration and warns once") {
    for (const ChannelExpectation& entry : ExpectedChannels()) {
        if (!entry.failsRegistration) continue;
        CAPTURE(entry.name);
        FakeScsApi fake;
        fake.rejectNames = {entry.name};
        Telemetry telemetry;

        CHECK_FALSE(RegisterTelemetry(fake, telemetry));
        CheckWarnings(fake, 1);
    }
}

TEST_CASE("a rejected lamp channel warns once per lamp group and keeps registration successful") {
    for (const LampGroupExpectation& group : kLampGroups) {
        for (const char* rejected : group.channels) {
            CAPTURE(rejected);
            FakeScsApi fake;
            fake.rejectNames = {rejected};
            Telemetry telemetry;

            CHECK(RegisterTelemetry(fake, telemetry));
            CheckWarnings(fake, 1);
        }

        FakeScsApi fake;
        fake.rejectNames.assign(group.channels.begin(), group.channels.end());
        Telemetry telemetry;

        CHECK(RegisterTelemetry(fake, telemetry));
        CheckWarnings(fake, 1);
    }

    std::vector<std::string> rejectedAcrossGroups;
    for (const LampGroupExpectation& group : kLampGroups) rejectedAcrossGroups.push_back(group.channels.front());
    FakeScsApi fake;
    fake.rejectNames = rejectedAcrossGroups;
    Telemetry telemetry;

    CHECK(RegisterTelemetry(fake, telemetry));
    CheckWarnings(fake, kLampGroups.size());
}

TEST_CASE("a rejected event group warns without failing registration") {
    const std::vector<std::vector<scs_event_t>> eventGroups = {
        {SCS_TELEMETRY_EVENT_started, SCS_TELEMETRY_EVENT_paused},
        {SCS_TELEMETRY_EVENT_frame_start, SCS_TELEMETRY_EVENT_frame_end},
    };
    for (const std::vector<scs_event_t>& group : eventGroups) {
        for (const scs_event_t rejected : group) {
            CAPTURE(static_cast<int>(rejected));
            FakeScsApi fake;
            fake.rejectEventTypes = {rejected};
            Telemetry telemetry;

            CHECK(RegisterTelemetry(fake, telemetry));
            CheckWarnings(fake, 1);
        }
    }

    FakeScsApi fake;
    fake.rejectEvents = true;
    Telemetry telemetry;

    CHECK(RegisterTelemetry(fake, telemetry));
    CheckWarnings(fake, eventGroups.size());
}

TEST_CASE("registration without SDK callback pointers fails without contacting the game") {
    FakeScsApi fake;
    g_fakeApi = &fake;
    Telemetry telemetry;

    SUBCASE("missing channel registration") {
        CHECK_FALSE(telemetry.Register(ScsApi{nullptr, FakeRegisterForEvent, FakeLog}));
    }

    SUBCASE("missing event registration") {
        CHECK_FALSE(telemetry.Register(ScsApi{FakeRegisterForChannel, nullptr, FakeLog}));
    }
    CHECK(fake.channels.empty());
    CHECK(fake.events.empty());
    CHECK(fake.logs.empty());
}

TEST_CASE("a failed reading channel without a log sink still fails registration") {
    FakeScsApi fake;
    fake.rejectChannels = true;
    g_fakeApi = &fake;
    Telemetry telemetry;

    CHECK_FALSE(telemetry.Register(ScsApi{FakeRegisterForChannel, FakeRegisterForEvent, nullptr}));
}

TEST_CASE("the first motion frame has no acceleration and the second one has") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(2000));
    CHECK(telemetry.Read().acceleration.has_value());
}

TEST_CASE("a frame start without event info has no acceleration") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(1.0f, 0.0f, 0.0f));
    DriveFrame(fake, MotionStep{}.At(1100000).Moving(2.0f, 0.0f, 0.0f));
    REQUIRE(telemetry.Read().acceleration.has_value());

    PublishEvent(fake, SCS_TELEMETRY_EVENT_frame_start, nullptr);
    PublishEvent(fake, SCS_TELEMETRY_EVENT_frame_end);
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1200000).Moving(3.0f, 0.0f, 0.0f));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1300000).Moving(4.0f, 0.0f, 0.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(10.0f));
}

TEST_CASE("a motion frame without orientation has no acceleration") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000));
    DriveFrame(fake, MotionStep{}.At(2000).WithoutOrientation());
    CHECK_FALSE(telemetry.Read().acceleration.has_value());
}

TEST_CASE("a motion frame without body velocity has no acceleration") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000));
    DriveFrame(fake, MotionStep{}.At(2000).WithoutVelocity());
    CHECK_FALSE(telemetry.Read().acceleration.has_value());
}

TEST_CASE("a gap between complete motion frames widens the measured interval") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.0f, 0.0f, 0.0f));
    DriveFrame(fake, MotionStep{}.At(1100000).WithoutOrientation());
    DriveFrame(fake, MotionStep{}.At(1200000).Moving(4.0f, 0.0f, 0.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(20.0f));
    CHECK(snapshot.acceleration->z == doctest::Approx(0.0f));
}

TEST_CASE("the restart flag yields no acceleration and rebases the pair") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(1.0f, 0.0f, 0.0f));
    DriveFrame(fake, MotionStep{}.At(1100000).Moving(2.0f, 0.0f, 0.0f));
    REQUIRE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1100000).Moving(3.0f, 0.0f, 0.0f).Restarted());
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1200000).Moving(4.0f, 0.0f, 0.0f));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1300000).Moving(5.0f, 0.0f, 0.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(10.0f));
}

TEST_CASE("the restart flag on an incomplete frame still clears the history") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(1.0f, 0.0f, 0.0f));
    DriveFrame(fake, MotionStep{}.At(1100000).Moving(2.0f, 0.0f, 0.0f));
    REQUIRE(telemetry.Read().acceleration.has_value());

    SUBCASE("missing orientation") {
        DriveFrame(fake, MotionStep{}.At(1200000).Moving(3.0f, 0.0f, 0.0f).Restarted().WithoutOrientation());
    }

    SUBCASE("missing body velocity") {
        DriveFrame(fake, MotionStep{}.At(1200000).Restarted().WithoutVelocity());
    }
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1300000).Moving(4.0f, 0.0f, 0.0f));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1400000).Moving(5.0f, 0.0f, 0.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(10.0f));
}

TEST_CASE("a non-increasing physics timestamp yields no acceleration") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(2000000).Moving(1.0f, 0.0f, 0.0f));
    DriveFrame(fake, MotionStep{}.At(2000000).Moving(2.0f, 0.0f, 0.0f));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1000000).Moving(3.0f, 0.0f, 0.0f));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(2000000).Moving(4.0f, 0.0f, 0.0f));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(2100000).Moving(5.0f, 0.0f, 0.0f));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(2200000).Moving(6.0f, 0.0f, 0.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(10.0f));
}

TEST_CASE("an interval above the timeout yields no acceleration") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(1.0f, 0.0f, 0.0f));
    DriveFrame(fake, MotionStep{}.At(1260000).Moving(2.0f, 0.0f, 0.0f));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1270000).Moving(3.0f, 0.0f, 0.0f));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1370000).Moving(4.0f, 0.0f, 0.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(10.0f));
}

TEST_CASE("sub-forty-millisecond frames anchor on the oldest retained frame") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(1.0f, 0.0f, 0.0f));
    DriveFrame(fake, MotionStep{}.At(1010000).Moving(2.0f, 0.0f, 0.0f));
    REQUIRE(telemetry.Read().acceleration.has_value());
    CHECK(telemetry.Read().acceleration->x == doctest::Approx(100.0f));

    DriveFrame(fake, MotionStep{}.At(1020000).Moving(4.0f, 0.0f, 0.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(150.0f));
}

TEST_CASE("a sliding forty millisecond window follows a steady velocity ramp") {
    constexpr float kRampPerFrame = 1.0f;
    constexpr scs_timestamp_t kFrameStep = 10000;
    constexpr scs_timestamp_t kFirstFrame = 1000000;
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    for (int index = 0; index <= 6; ++index) {
        CAPTURE(index);
        const float velocity = kRampPerFrame * static_cast<float>(index);
        DriveFrame(fake, MotionStep{}.At(kFirstFrame + kFrameStep * static_cast<scs_timestamp_t>(index))
            .Moving(velocity, 0.0f, 0.0f));
        if (index == 0) {
            CHECK_FALSE(telemetry.Read().acceleration.has_value());
            continue;
        }
        const TelemetrySnapshot snapshot = telemetry.Read();
        REQUIRE(snapshot.acceleration.has_value());
        CHECK(snapshot.acceleration->x == doctest::Approx(100.0f));
    }
}

TEST_CASE("a single-frame velocity spike stays below the acceleration it would imply over one frame") {
    constexpr float kSpikeVelocity = 50.0f;
    constexpr scs_timestamp_t kFrameStep = 10000;
    constexpr scs_timestamp_t kFirstFrame = 1000000;
    constexpr int kSpikeIndex = 4;
    constexpr int kSettledIndex = 9;
    constexpr float kSingleFrameAcceleration =
        kSpikeVelocity / (static_cast<float>(kFrameStep) / 1000000.0f);
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    float widest = 0.0f;
    float settled = 0.0f;
    for (int index = 0; index <= kSettledIndex; ++index) {
        CAPTURE(index);
        const float velocity = index == kSpikeIndex ? kSpikeVelocity : 0.0f;
        DriveFrame(fake, MotionStep{}.At(kFirstFrame + kFrameStep * static_cast<scs_timestamp_t>(index))
            .Moving(velocity, 0.0f, 0.0f));
        const TelemetrySnapshot snapshot = telemetry.Read();
        if (!snapshot.acceleration.has_value()) continue;
        widest = std::max(widest, std::abs(snapshot.acceleration->x));
        if (index == kSettledIndex) settled = std::abs(snapshot.acceleration->x);
    }
    CAPTURE(widest);
    CHECK(widest > 0.0f);
    CHECK(widest < kSingleFrameAcceleration);
    CHECK(settled < widest);
}

TEST_CASE("a sustained turn over the forty millisecond window keeps the centripetal reading") {
    constexpr float kSpeed = 20.0f;
    constexpr float kHeadingPerFrame = 0.005f;
    constexpr scs_timestamp_t kFrameStep = 10000;
    constexpr scs_timestamp_t kFirstFrame = 1000000;
    constexpr int kFrameCount = 8;
    const double turnsToRadians = 2.0 * std::acos(-1.0);
    const double yawRadiansPerSecond =
        static_cast<double>(kHeadingPerFrame) * turnsToRadians / (static_cast<double>(kFrameStep) / 1000000.0);
    const float kExpectedMagnitude = static_cast<float>(static_cast<double>(kSpeed) * yawRadiansPerSecond);
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    for (int index = 0; index <= kFrameCount; ++index) {
        CAPTURE(index);
        DriveFrame(fake, MotionStep{}.At(kFirstFrame + kFrameStep * static_cast<scs_timestamp_t>(index))
            .Moving(0.0f, 0.0f, -kSpeed).Turned(kHeadingPerFrame * static_cast<float>(index)));
        const TelemetrySnapshot snapshot = telemetry.Read();
        if (!snapshot.acceleration.has_value()) continue;
        const float magnitude = std::hypot(snapshot.acceleration->x, snapshot.acceleration->z);
        CHECK(magnitude == doctest::Approx(kExpectedMagnitude).epsilon(0.01));
    }
}

TEST_CASE("an incomplete frame keeps the earlier window frames alive") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.0f, 0.0f, 0.0f));
    DriveFrame(fake, MotionStep{}.At(1010000).WithoutVelocity());
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(1020000).Moving(2.0f, 0.0f, 0.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(100.0f));
    CHECK(snapshot.acceleration->z == doctest::Approx(0.0f));
}

TEST_CASE("a timer restart discards the retained window history") {
    constexpr scs_timestamp_t kFrameStep = 10000;
    constexpr scs_timestamp_t kFirstFrame = 1000000;
    constexpr int kPreRestartFrames = 6;
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    for (int index = 0; index < kPreRestartFrames; ++index) {
        CAPTURE(index);
        DriveFrame(fake, MotionStep{}.At(kFirstFrame + kFrameStep * static_cast<scs_timestamp_t>(index))
            .Moving(static_cast<float>(index), 0.0f, 0.0f));
    }
    REQUIRE(telemetry.Read().acceleration.has_value());

    constexpr scs_timestamp_t restarted = kFirstFrame + kFrameStep * static_cast<scs_timestamp_t>(kPreRestartFrames);
    DriveFrame(fake, MotionStep{}.At(restarted).Moving(0.0f, 0.0f, 0.0f).Restarted());
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(restarted + kFrameStep).Moving(3.0f, 0.0f, 0.0f));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());

    DriveFrame(fake, MotionStep{}.At(restarted + 2 * kFrameStep).Moving(4.0f, 0.0f, 0.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(100.0f));
    CHECK(snapshot.acceleration->z == doctest::Approx(0.0f));
}

TEST_CASE("a straight line at constant speed has no acceleration") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.0f, 0.0f, -20.0f));
    DriveFrame(fake, MotionStep{}.At(1100000).Moving(0.0f, 0.0f, -20.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(0.0f));
    CHECK(snapshot.acceleration->z == doctest::Approx(0.0f));
}

TEST_CASE("straight-line acceleration matches the velocity change over the measured interval") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.0f, 0.0f, -10.0f));
    DriveFrame(fake, MotionStep{}.At(1100000).Moving(0.0f, 0.0f, -14.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(0.0f));
    CHECK(snapshot.acceleration->z == doctest::Approx(-40.0f));
}

namespace {

struct MotionTruthRow {
    float earlierHeading;
    float currentHeading;
    float currentVelocityZ;
    float expectedRight;
    float expectedBack;
};

constexpr MotionTruthRow kMotionTruth[] = {
    {0.00f, 0.25f, -20.0f, -200.0f, -200.0f},
    {0.50f, 0.25f, -20.0f, 200.0f, -200.0f},
    {0.00f, 0.25f, 0.00f, -200.0f, 0.0f},
};

}

TEST_CASE("a turn produces the truth-table body accelerations") {
    for (const MotionTruthRow& row : kMotionTruth) {
        CAPTURE(row.earlierHeading);
        CAPTURE(row.currentHeading);
        CAPTURE(row.currentVelocityZ);
        FakeScsApi fake;
        Telemetry telemetry;
        REQUIRE(RegisterTelemetry(fake, telemetry));
        DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.0f, 0.0f, -20.0f).Turned(row.earlierHeading));
        DriveFrame(fake, MotionStep{}.At(1100000).Moving(0.0f, 0.0f, row.currentVelocityZ).Turned(row.currentHeading));
        const TelemetrySnapshot snapshot = telemetry.Read();
        REQUIRE(snapshot.acceleration.has_value());
        CHECK(snapshot.acceleration->x == doctest::Approx(row.expectedRight));
        CHECK(snapshot.acceleration->z == doctest::Approx(row.expectedBack));
    }
}

TEST_CASE("a pitch change rotates the earlier velocity about the right axis") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.0f, 10.0f, -20.0f).Rolled(0.0f, 0.0f));
    DriveFrame(fake, MotionStep{}.At(1100000).Moving(0.0f, 10.0f, 0.0f).Rolled(0.25f, 0.0f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(0.0f));
    CHECK(snapshot.acceleration->z == doctest::Approx(100.0f));
}

TEST_CASE("a roll change rotates the earlier velocity about the back axis") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.0f, 10.0f, -20.0f).Rolled(0.0f, 0.0f));
    DriveFrame(fake, MotionStep{}.At(1100000).Moving(0.0f, 10.0f, -20.0f).Rolled(0.0f, 0.25f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(-100.0f));
    CHECK(snapshot.acceleration->z == doctest::Approx(0.0f));
}

TEST_CASE("a sustained turn sampled in body axes reports a steady reading") {
    constexpr float kHeadingStep = 0.125f;
    constexpr int kQuarterFrames = 4;
    constexpr float kExpectedRight = -141.4214f;
    constexpr float kExpectedBack = -58.5786f;

    float earlierHeading = 0.0f;
    float currentHeading = kHeadingStep;
    for (int step = 0; step < kQuarterFrames; ++step) {
        CAPTURE(earlierHeading);
        CAPTURE(currentHeading);
        FakeScsApi fake;
        Telemetry telemetry;
        REQUIRE(RegisterTelemetry(fake, telemetry));
        DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.0f, 0.0f, -20.0f).Turned(earlierHeading));
        DriveFrame(fake, MotionStep{}.At(1100000).Moving(0.0f, 0.0f, -20.0f).Turned(currentHeading));
        const TelemetrySnapshot snapshot = telemetry.Read();
        REQUIRE(snapshot.acceleration.has_value());
        CHECK(snapshot.acceleration->x == doctest::Approx(kExpectedRight));
        CHECK(snapshot.acceleration->z == doctest::Approx(kExpectedBack));
        earlierHeading = currentHeading;
        currentHeading += kHeadingStep;
    }
}

TEST_CASE("a shape draws only into the target it is given") {
    std::vector<uint32_t> first(6 * 5, 0);
    std::vector<uint32_t> second(6 * 5, 0);
    const PixelTarget firstTarget{first.data(), 6, 5};
    const PixelTarget secondTarget{second.data(), 6, 5};

    FillShape(firstTarget, 1.0, 1.0, 2.0, 2.0,
        [](double, double) { return -1.0; }, Solid(Rgb{255, 0, 0}));
    CHECK(first[1 * 6 + 1] == 0x00FF0000u);
    CHECK(std::count(second.begin(), second.end(), 0u) == static_cast<long>(second.size()));

    FillShape(firstTarget, 3.0, 3.0, 5.0, 5.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 0, 255}));
    CHECK(first[3 * 6 + 3] == 0x000000FFu);
    CHECK(std::count(second.begin(), second.end(), 0u) == static_cast<long>(second.size()));

    FillShape(secondTarget, 0.0, 0.0, 2.0, 2.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 255, 0}));
    CHECK(second[0] == 0x0000FF00u);
    CHECK(first[0] == 0u);
}

TEST_CASE("a shape clips against the size of its target") {
    std::vector<uint32_t> wide(3 * 41, 0xA5A5A5A5u);
    const PixelTarget wideTarget{wide.data(), 3, 2};
    FillShape(wideTarget, 0.0, 0.0, 40.0, 1.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 0, 255}));
    CHECK(wide[0] == 0x000000FFu);
    CHECK(wide[2] == 0x000000FFu);
    CHECK(wide[3] == 0xA5A5A5A5u);
    CHECK(wide[6] == 0xA5A5A5A5u);

    std::vector<uint32_t> tall(3 * 41, 0xA5A5A5A5u);
    const PixelTarget tallTarget{tall.data(), 3, 2};
    FillShape(tallTarget, 0.0, 0.0, 1.0, 40.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 0, 255}));
    CHECK(tall[0] == 0x000000FFu);
    CHECK(tall[3] == 0x000000FFu);
    CHECK(tall[1] == 0xA5A5A5A5u);
    CHECK(tall[6] == 0xA5A5A5A5u);
}

TEST_CASE("the compositor reports the frames it presents") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;

    const PanelFrames combined = compositor.Render(request);
    CHECK(combined.main.Active());
    CHECK(combined.main.Updated());
    CHECK_FALSE(combined.gCard.Active());
    CHECK(combined.main.WindowWidth() > combined.main.PanelWidth());
    CHECK(combined.main.WindowHeight() > combined.main.PanelHeight());
    CHECK(combined.main.Pixels() != nullptr);
    CHECK(combined.main.Dc() != nullptr);

    request.gMeterSeparate = true;
    const PanelFrames separated = compositor.Render(request);
    CHECK(separated.main.Updated());
    CHECK(separated.main.PanelWidth() < combined.main.PanelWidth());
    CHECK(separated.gCard.Active());
    CHECK(separated.gCard.Updated());
    CHECK(separated.gCard.PanelWidth() < combined.main.PanelWidth());
    CHECK(separated.gCard.PanelHeight() == combined.main.PanelHeight());
    CHECK(separated.gCard.WindowWidth() > separated.gCard.PanelWidth());
    CHECK(separated.gCard.WindowHeight() > separated.gCard.PanelHeight());
    CHECK(separated.gCard.Pixels() != nullptr);
    CHECK(separated.gCard.Dc() != nullptr);

    request.gMeterSeparate = false;
    request.showGMeter = false;
    const PanelFrames hidden = compositor.Render(request);
    CHECK(hidden.main.Updated());
    CHECK_FALSE(hidden.gCard.Active());
    CHECK(hidden.main.PanelWidth() < combined.main.PanelWidth());
    CHECK(hidden.main.PanelHeight() == combined.main.PanelHeight());

    const PanelFrames hiddenRepeat = compositor.Render(request);
    CHECK_FALSE(hiddenRepeat.main.Updated());

    request.showGMeter = true;
    request.gMeterDisplayMode = GMeterDisplayMode::Classic;
    const PanelFrames classic = compositor.Render(request);
    request.gMeterDisplayMode = GMeterDisplayMode::Compact;
    const PanelFrames compact = compositor.Render(request);
    request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    const PanelFrames detailed = compositor.Render(request);
    CHECK(hidden.main.PanelWidth() < classic.main.PanelWidth());
    CHECK(classic.main.PanelWidth() < compact.main.PanelWidth());
    CHECK(compact.main.PanelWidth() < detailed.main.PanelWidth());
    CHECK(classic.main.PanelHeight() == detailed.main.PanelHeight());

    request.gMeterSeparate = true;
    request.gMeterDisplayMode = GMeterDisplayMode::Classic;
    const PanelFrames separatedCardClassic = compositor.Render(request);
    request.gMeterDisplayMode = GMeterDisplayMode::Compact;
    const PanelFrames separatedCardCompact = compositor.Render(request);
    request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    const PanelFrames separatedCardDetailed = compositor.Render(request);
    CHECK(separatedCardClassic.gCard.Active());
    CHECK(separatedCardClassic.gCard.PanelWidth() < separatedCardCompact.gCard.PanelWidth());
    CHECK(separatedCardCompact.gCard.PanelWidth() < separatedCardDetailed.gCard.PanelWidth());
    CHECK(separatedCardDetailed.gCard.PanelWidth() < detailed.main.PanelWidth());
    CHECK(separatedCardDetailed.main.PanelWidth() == separatedCardClassic.main.PanelWidth());
    CHECK(separatedCardDetailed.main.PanelWidth() == separated.main.PanelWidth());
}

namespace {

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
    return WindowPixel(frame, kGlowMargin + x, kGlowMargin + y);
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
    uint32_t PanelAt(int x, int y) const { return At(kGlowMargin + x, kGlowMargin + y); }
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
    return PanelRegion{-kGlowMargin, frame.PanelHeight(), frame.PanelWidth() + kGlowMargin,
        frame.PanelHeight() + kGlowMargin};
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
    return x < kGlowMargin || y < kGlowMargin ||
        x >= kGlowMargin + frame.PanelWidth() || y >= kGlowMargin + frame.PanelHeight();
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

}

TEST_CASE("every composited pixel stays premultiplied") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;

    const PanelFrames combined = compositor.Render(request);
    CHECK(IsPremultiplied(combined.main));
    CHECK(AlphaOf(PanelPixel(combined.main, combined.main.PanelWidth() / 2,
        combined.main.PanelHeight() / 2)) == 255);

    request.lightTheme = true;
    const PanelFrames light = compositor.Render(request);
    CHECK(IsPremultiplied(light.main));
    CHECK(AlphaOf(PanelPixel(light.main, light.main.PanelWidth() / 2,
        light.main.PanelHeight() / 2)) == 255);

    request.lightTheme = false;
    request.gMeterSeparate = true;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.4f, 0.2f};
    request.gForce.magnitude = 0.45;
    request.gForce.peak = 0.6;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.4f, 0.2f}};
    const PanelFrames separated = compositor.Render(request);
    CHECK(IsPremultiplied(separated.main));
    CHECK(IsPremultiplied(separated.gCard));
    CHECK(AlphaOf(PanelPixel(separated.main, separated.main.PanelWidth() / 2,
        separated.main.PanelHeight() / 2)) == 255);
    CHECK(AlphaOf(PanelPixel(separated.gCard, separated.gCard.PanelWidth() / 2,
        separated.gCard.PanelHeight() / 2)) == 255);

    request.showGMeter = false;
    const PanelFrames hidden = compositor.Render(request);
    CHECK(IsPremultiplied(hidden.main));
    CHECK(AlphaOf(PanelPixel(hidden.main, hidden.main.PanelWidth() / 2,
        hidden.main.PanelHeight() / 2)) == 255);
}

TEST_CASE("repeated composition does not compound premultiplication") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{0.3f, -0.2f};
    request.gForce.magnitude = 0.36;
    request.gForce.peak = 0.5;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{0.3f, -0.2f}};
    request.glow = GlowLevels{0.4, 0.0, 0.0, 0.6};

    const PanelFrames first = compositor.Render(request);
    const PixelSnapshot before(first.main);
    const PanelFrames second = compositor.Render(request);
    CHECK(SamePixels(before, second.main));
    CHECK(IsPremultiplied(second.main));

    request.gMeterSeparate = true;
    const PanelFrames third = compositor.Render(request);
    const PixelSnapshot cardBefore(third.gCard);
    const PanelFrames fourth = compositor.Render(request);
    CHECK(SamePixels(cardBefore, fourth.gCard));
    CHECK(IsPremultiplied(fourth.gCard));
}

TEST_CASE("the panel glow tints the outer margin only while it is lit") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    const PanelFrames dark = compositor.Render(request);
    CHECK(MeasureMargin(dark.main, 0, dark.main.WindowWidth()).visible == 0);

    request.glow = GlowLevels{0.0, 0.0, 1.0, 0.0};
    const PanelFrames lit = compositor.Render(request);
    const MarginMeasure margins = MeasureMargin(lit.main, 0, lit.main.WindowWidth());
    CHECK(margins.visible > 0);
    CHECK(margins.tinted > 0);

    request.glow = GlowLevels{};
    const PanelFrames unlit = compositor.Render(request);
    CHECK(MeasureMargin(unlit.main, 0, unlit.main.WindowWidth()).visible == 0);
}

TEST_CASE("drag mode marks the panel rim with the accent colour") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        const PanelFrames still = compositor.Render(request);
        const PanelRegion rim{0, 0, still.main.PanelWidth(), RimClearance / 2};
        const PixelSnapshot stillPixels(still.main);
        const int stillAccent = MaxBlueOverRed(still.main, rim);

        request.dragMode = true;
        const PanelFrames dragging = compositor.Render(request);
        CHECK(ChangedPixels(stillPixels, dragging.main, rim) > 0);
        CHECK(ChangedPixels(stillPixels, dragging.main, PanelInterior(dragging.main)) == 0);
        CHECK(MaxBlueOverRed(dragging.main, rim) > stillAccent + 40);
    }
}

TEST_CASE("a light theme panel casts a shadow below the panel") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.lightTheme = true;
    request.gMeterSeparate = true;
    const PanelFrames light = compositor.Render(request);
    REQUIRE(light.main.Active());
    REQUIRE(light.gCard.Active());

    auto checkLightShadow = [](const SurfaceFrame& frame) {
        CHECK(VisibleIn(frame, BelowPanel(frame)) > 0);
        CHECK(MaxAlphaIn(frame, BelowPanel(frame)) < 255);
        const int cx = frame.WindowWidth() / 2;
        constexpr int panelTop = kGlowMargin;
        const int panelBottom = kGlowMargin + frame.PanelHeight();
        const uint32_t* pixels = frame.Pixels();
        REQUIRE(pixels != nullptr);
        const int nearBelow = AlphaOf(pixels[PixelIndex(cx, panelBottom + 1, frame.WindowWidth())]);
        const int farBelow = AlphaOf(pixels[PixelIndex(cx, panelBottom + 8, frame.WindowWidth())]);
        const int above = AlphaOf(pixels[PixelIndex(cx, panelTop - 2, frame.WindowWidth())]);
        const int topBoundary = AlphaOf(pixels[PixelIndex(cx, 0, frame.WindowWidth())]);
        const int bottomBoundary = AlphaOf(pixels[PixelIndex(cx, frame.WindowHeight() - 1, frame.WindowWidth())]);
        CHECK(nearBelow > above);
        CHECK(farBelow > 0);
        CHECK(nearBelow > farBelow);
        CHECK(topBoundary == 0);
        CHECK(bottomBoundary == 0);
        for (int y = 0; y < frame.WindowHeight(); ++y) {
            for (int x = 0; x < frame.WindowWidth(); ++x) {
                const uint32_t p = pixels[PixelIndex(x, y, frame.WindowWidth())];
                const int a = AlphaOf(p);
                CHECK(RedOf(p) <= a);
                CHECK(GreenOf(p) <= a);
                CHECK(BlueOf(p) <= a);
            }
        }
    };
    checkLightShadow(light.main);
    checkLightShadow(light.gCard);

    request.lightTheme = false;
    const PanelFrames dark = compositor.Render(request);
    CHECK(VisibleIn(dark.main, BelowPanel(dark.main)) == 0);
}

TEST_CASE("light theme renders a staggered micro-dot surface on main panel and g-meter card") {
    constexpr int ContrastFloor = 3;
    constexpr int DesignDotPitch = 8;
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.lightTheme = true;
    request.gMeterSeparate = true;
    const PanelFrames frames = compositor.Render(request);
    REQUIRE(frames.main.Active());
    REQUIRE(frames.gCard.Active());

    auto checkMicroDotSurface = [&](const SurfaceFrame& frame) {
        const uint32_t modePixel = ModePanelPixel(frame, InsideRim(frame));
        const int modeSum = BrightnessOf(modePixel);
        const PanelRegion strip = FindClearInteriorStrip(frame, StripSampleWidth, StripSampleHeight);
        const int period = HorizontalRepeat(frame, strip);
        CHECK(period == DesignDotPitch);
        if (period < 2) return;
        CHECK(RepeatsVertically(frame, strip, period));
        int minSum = 255 * 3;
        int maxSum = 0;
        int modeCount = 0;
        for (int y = strip.top; y < strip.bottom; ++y) {
            for (int x = strip.left; x < strip.right; ++x) {
                const uint32_t p = PanelPixel(frame, x, y);
                REQUIRE(AlphaOf(p) == 255);
                const int sum = BrightnessOf(p);
                minSum = std::min(minSum, sum);
                maxSum = std::max(maxSum, sum);
                if (p == modePixel) ++modeCount;
            }
        }
        CHECK(modeCount > 0);
        CHECK(minSum < modeSum);
        CHECK(maxSum > modeSum);
        CHECK(maxSum - minSum >= ContrastFloor);
    };

    checkMicroDotSurface(frames.main);
    checkMicroDotSurface(frames.gCard);
}

TEST_CASE("light theme renders a white outer rim and top inner highlight while preserving drag rim and panel glow") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.lightTheme = true;
    request.gMeterSeparate = true;
    const PanelFrames normal = compositor.Render(request);
    REQUIRE(normal.main.Active());
    REQUIRE(normal.gCard.Active());

    auto checkWhiteRimAndTopHighlight = [&](const SurfaceFrame& frame) {
        const PanelRegion interior = PanelInterior(frame);
        const int baselineBrightness = BrightnessOf(ModePanelPixel(frame, interior));
        const int bottomInnerY = frame.PanelHeight() - 2;
        for (int x = interior.left; x < interior.right; ++x) {
            const uint32_t outerRim = PanelPixel(frame, x, 0);
            const uint32_t topInner = PanelPixel(frame, x, 1);
            const uint32_t bottomInner = PanelPixel(frame, x, bottomInnerY);
            CHECK(BrightnessOf(outerRim) > baselineBrightness);
            CHECK(BrightnessOf(topInner) > baselineBrightness);
            CHECK(BrightnessOf(topInner) > BrightnessOf(bottomInner));
        }
    };
    checkWhiteRimAndTopHighlight(normal.main);
    checkWhiteRimAndTopHighlight(normal.gCard);

    const PixelSnapshot normalMainPixels(normal.main);
    const PixelSnapshot normalCardPixels(normal.gCard);
    const PanelRegion dragRimRegion{0, 0, normal.main.PanelWidth(), RimClearance / 2};
    const int normalRimBlueOverRed = MaxBlueOverRed(normal.main, dragRimRegion);

    request.dragMode = true;
    const PanelFrames dragging = compositor.Render(request);
    CHECK(ChangedPixels(normalMainPixels, dragging.main, PanelInterior(dragging.main)) == 0);
    CHECK(ChangedPixels(normalCardPixels, dragging.gCard, PanelInterior(dragging.gCard)) == 0);
    CHECK(MaxBlueOverRed(dragging.main, dragRimRegion) > normalRimBlueOverRed + 40);

    request.dragMode = false;
    request.glow = GlowLevels{0.8, 0.0, 0.8, 0.0};
    const PanelFrames lit = compositor.Render(request);
    CHECK(MeasureMargin(lit.main, 0, lit.main.WindowWidth()).visible > 0);
    CHECK(MeasureMargin(lit.gCard, 0, lit.gCard.WindowWidth()).visible > 0);
}

TEST_CASE("the separated card updates only for a new g force reading") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gMeterSeparate = true;
    request.gForce.available = true;
    request.gForce.magnitude = 0.2;
    request.gForce.peak = 0.3;
    request.gForce.trail = {Vec2{0.1f, 0.0f}};

    const PanelFrames first = compositor.Render(request);
    CHECK(first.main.Updated());
    CHECK(first.gCard.Updated());

    const PanelFrames repeat = compositor.Render(request);
    CHECK_FALSE(repeat.main.Updated());
    CHECK_FALSE(repeat.gCard.Updated());

    request.gForce.magnitude = 0.35;
    request.gForce.trail.push_back(Vec2{0.2f, 0.1f});
    const PanelFrames reading = compositor.Render(request);
    CHECK_FALSE(reading.main.Updated());
    CHECK(reading.gCard.Updated());

    request.useMph = true;
    const PanelFrames units = compositor.Render(request);
    CHECK(units.main.Updated());
    CHECK(units.gCard.Updated());

    const PanelFrames settled = compositor.Render(request);
    CHECK_FALSE(settled.main.Updated());
    CHECK_FALSE(settled.gCard.Updated());

    request.glow = GlowLevels{0.0, 0.0, 0.4, 0.0};
    const PanelFrames glow = compositor.Render(request);
    CHECK(glow.main.Updated());
    CHECK(glow.gCard.Updated());

    request.glow = GlowLevels{};
    const PanelFrames unlit = compositor.Render(request);
    CHECK(unlit.main.Updated());
    CHECK(unlit.gCard.Updated());

    request.glow = GlowLevels{0.0, 0.0, 0.4, 0.0};
    const PanelFrames relit = compositor.Render(request);
    CHECK(relit.main.Updated());
    CHECK(relit.gCard.Updated());

    request.speedLimitMps = 25.0f;
    const PanelFrames limit = compositor.Render(request);
    CHECK(limit.main.Updated());
    CHECK(limit.gCard.Updated());

    request.lightTheme = true;
    const PanelFrames theme = compositor.Render(request);
    CHECK(theme.main.Updated());
    CHECK(theme.gCard.Updated());
}

TEST_CASE("a separated reading change leaves the main panel frame untouched") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gMeterSeparate = true;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.3f, 0.1f};
    request.gForce.magnitude = 0.32;
    request.gForce.peak = 0.4;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.3f, 0.1f}};

    const PanelFrames first = compositor.Render(request);
    CHECK(first.main.Updated());
    CHECK(first.gCard.Updated());
    const PixelSnapshot mainPixels(first.main);

    request.gForce.magnitude = 0.41;
    request.gForce.trail.push_back(Vec2{-0.35f, 0.12f});
    const PanelFrames reading = compositor.Render(request);
    CHECK_FALSE(reading.main.Updated());
    CHECK(reading.gCard.Updated());
    CHECK(SamePixels(mainPixels, reading.main));

    const PanelFrames replay = compositor.Render(request);
    CHECK_FALSE(replay.main.Updated());
    CHECK_FALSE(replay.gCard.Updated());
    CHECK(SamePixels(mainPixels, replay.main));
}

TEST_CASE("the combined panel updates for a new g force reading") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.magnitude = 0.1;
    request.gForce.peak = 0.2;

    const PanelFrames first = compositor.Render(request);
    CHECK(first.main.Updated());
    const PixelSnapshot firstPixels(first.main);

    const PanelFrames repeat = compositor.Render(request);
    CHECK_FALSE(repeat.main.Updated());

    request.gForce.bodyG = Vec2{-0.3f, 0.1f};
    request.gForce.magnitude = 0.32;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.3f, 0.1f}};
    const PanelFrames reading = compositor.Render(request);
    CHECK(reading.main.Updated());
    CHECK(ChangedPixels(firstPixels, reading.main, GMeterColumn(reading.main)) > 0);
    CHECK(ChangedPixels(firstPixels, reading.main, SpeedColumn(reading.main)) == 0);

    request.showGMeter = false;
    const PanelFrames hidden = compositor.Render(request);
    CHECK(hidden.main.Updated());

    const PanelFrames hiddenRepeat = compositor.Render(request);
    CHECK_FALSE(hiddenRepeat.main.Updated());
}

TEST_CASE("switching acceleration units updates the g meter") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gMeterSeparate = true;
    request.gForce.available = true;
    request.gForce.magnitude = 0.25;
    request.gForce.peak = 0.30;

    const PanelFrames first = compositor.Render(request);
    REQUIRE(first.main.Updated());
    REQUIRE(first.gCard.Updated());
    const PixelSnapshot mainPixels(first.main);
    const PixelSnapshot cardPixels(first.gCard);

    request.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    const PanelFrames switched = compositor.Render(request);
    CHECK_FALSE(switched.main.Updated());
    CHECK(switched.gCard.Updated());
    CHECK(SamePixels(mainPixels, switched.main));
    CHECK_FALSE(SamePixels(cardPixels, switched.gCard));

    request.gMeterSeparate = false;
    const PanelFrames combined = compositor.Render(request);
    REQUIRE(combined.main.Updated());

    request.accelerationUnit = AccelerationUnit::G;
    const PanelFrames combinedSwitched = compositor.Render(request);
    CHECK(combinedSwitched.main.Updated());
}

TEST_CASE("switching g meter display mode updates the compositor across themes") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.16f, 0.06f};
    request.gForce.magnitude = 0.17;
    request.gForce.peak = 0.20;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.16f, 0.06f}};

    for (const bool light : {false, true}) {
        request.lightTheme = light;
        request.gMeterSeparate = false;
        request.gMeterDisplayMode = GMeterDisplayMode::Classic;
        const PanelFrames classic = compositor.Render(request);
        CHECK(classic.main.Updated());
        CHECK(IsPremultiplied(classic.main));

        request.gMeterDisplayMode = GMeterDisplayMode::Compact;
        const PanelFrames compact = compositor.Render(request);
        CHECK(compact.main.Updated());
        CHECK(IsPremultiplied(compact.main));

        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        const PanelFrames detailed = compositor.Render(request);
        CHECK(detailed.main.Updated());
        CHECK(IsPremultiplied(detailed.main));

        request.gMeterSeparate = true;
        request.gMeterDisplayMode = GMeterDisplayMode::Classic;
        const PanelFrames sepClassic = compositor.Render(request);
        CHECK(sepClassic.gCard.Updated());
        CHECK(IsPremultiplied(sepClassic.gCard));

        request.gMeterDisplayMode = GMeterDisplayMode::Compact;
        const PanelFrames sepCompact = compositor.Render(request);
        CHECK(sepCompact.gCard.Updated());
        CHECK(IsPremultiplied(sepCompact.gCard));

        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        const PanelFrames sepDetailed = compositor.Render(request);
        CHECK(sepDetailed.gCard.Updated());
        CHECK(sepDetailed.gCard.PanelWidth() > sepClassic.gCard.PanelWidth());
        CHECK(sepDetailed.gCard.PanelWidth() > sepCompact.gCard.PanelWidth());
        CHECK(sepDetailed.gCard.WindowWidth() > sepDetailed.gCard.PanelWidth());
        CHECK(IsPremultiplied(sepDetailed.gCard));
    }
}

TEST_CASE("detailed mode resizes compositor frames cleanly across mode transitions") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.16f, 0.06f};
    request.gForce.magnitude = 0.17;
    request.gForce.peak = 0.20;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.16f, 0.06f}};

    const PanelFrames classic = compositor.Render(request);
    CHECK(classic.main.WindowWidth() > classic.main.PanelWidth());
    CHECK(IsPremultiplied(classic.main));

    request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    const PanelFrames detailed = compositor.Render(request);
    CHECK(detailed.main.Updated());
    CHECK(detailed.main.PanelWidth() > classic.main.PanelWidth());
    CHECK(detailed.main.WindowWidth() > detailed.main.PanelWidth());
    CHECK(IsPremultiplied(detailed.main));

    const PixelSnapshot detailedBefore(detailed.main);
    const PanelFrames detailedRepeat = compositor.Render(request);
    CHECK_FALSE(detailedRepeat.main.Updated());
    CHECK(SamePixels(detailedBefore, detailedRepeat.main));

    request.gMeterDisplayMode = GMeterDisplayMode::Compact;
    const PanelFrames compact = compositor.Render(request);
    CHECK(compact.main.Updated());
    CHECK(compact.main.PanelWidth() > classic.main.PanelWidth());
    CHECK(compact.main.PanelWidth() < detailed.main.PanelWidth());
    CHECK(compact.main.WindowWidth() > compact.main.PanelWidth());
    CHECK(IsPremultiplied(compact.main));
}

TEST_CASE("detailed mode renders signed lateral and longitudinal bars around a shared centre") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        request.gForce.available = true;
        const PanelFrames empty = compositor.Render(request);
        const PanelRegion column = GMeterColumn(empty.main);
        const PanelRegion bars = BarSearch(empty.main);
        const PixelSnapshot emptyPixels(empty.main);

        request.gForce.bodyG = Vec2{0.5f, 0.5f};
        const PanelFrames rightward = compositor.Render(request);
        const std::vector<RowBand> bands = FilledBands(emptyPixels, rightward.main, bars);
        REQUIRE(bands.size() == 2);
        const RowBand latitudeBand = bands.front();
        const RowBand longitudinalBand = bands.back();
        CHECK(latitudeBand.bottom <= longitudinalBand.top);

        const ColumnSpan latitudeRight =
            WidestInkSpan(rightward.main, latitudeBand.MidRow(), column, IsLatitudeInk);
        const ColumnSpan longitudinalLeft =
            WidestInkSpan(rightward.main, longitudinalBand.MidRow(), column, IsLongitudinalInk);
        REQUIRE_FALSE(latitudeRight.Empty());
        REQUIRE_FALSE(longitudinalLeft.Empty());
        CHECK(latitudeRight.left > column.left);
        CHECK(latitudeRight.right < column.right - 1);
        CHECK(longitudinalLeft.left > column.left);
        CHECK(longitudinalLeft.right < column.right - 1);

        const PanelRegion belowBars{column.left, longitudinalBand.bottom, column.right,
            InsideRim(rightward.main).bottom};
        const ColumnSpan divided = WidestRowDifference(rightward.main, belowBars);
        CHECK_FALSE(divided.Empty());
        CHECK(divided.left < latitudeRight.left);
        CHECK(divided.Width() * 2 > latitudeRight.Width() + longitudinalLeft.Width());

        request.gForce.bodyG = Vec2{-0.5f, -0.5f};
        const PanelFrames leftward = compositor.Render(request);
        const ColumnSpan latitudeLeft =
            WidestInkSpan(leftward.main, latitudeBand.MidRow(), column, IsLatitudeInk);
        const ColumnSpan longitudinalRight =
            WidestInkSpan(leftward.main, longitudinalBand.MidRow(), column, IsLongitudinalInk);
        REQUIRE_FALSE(latitudeLeft.Empty());
        REQUIRE_FALSE(longitudinalRight.Empty());
        CHECK(latitudeLeft.right <= latitudeRight.left);
        CHECK(longitudinalRight.left >= longitudinalLeft.right);
        CHECK(std::abs(latitudeLeft.Width() - latitudeRight.Width()) <= 1);
        CHECK(std::abs(longitudinalLeft.Width() - longitudinalRight.Width()) <= 1);
        CHECK(std::abs(latitudeRight.left - longitudinalRight.left) <= 1);

        request.gForce.bodyG = Vec2{0.1f, 0.0f};
        const ColumnSpan gentle =
            WidestInkSpan(compositor.Render(request).main, latitudeBand.MidRow(), column, IsLatitudeInk);
        request.gForce.bodyG = Vec2{0.25f, 0.0f};
        const ColumnSpan moderate =
            WidestInkSpan(compositor.Render(request).main, latitudeBand.MidRow(), column, IsLatitudeInk);
        request.gForce.bodyG = Vec2{0.45f, 0.0f};
        const ColumnSpan strong =
            WidestInkSpan(compositor.Render(request).main, latitudeBand.MidRow(), column, IsLatitudeInk);
        REQUIRE_FALSE(gentle.Empty());
        REQUIRE_FALSE(moderate.Empty());
        REQUIRE_FALSE(strong.Empty());
        CHECK(gentle.Width() < moderate.Width());
        CHECK(moderate.Width() < strong.Width());
        CHECK(moderate.left >= latitudeRight.left - 1);
        CHECK(strong.right <= latitudeRight.right);

        request.gForce.bodyG = Vec2{0.8f, 0.0f};
        const ColumnSpan clamped =
            WidestInkSpan(compositor.Render(request).main, latitudeBand.MidRow(), column, IsLatitudeInk);
        CHECK(clamped.left == latitudeRight.left);
        CHECK(clamped.right == latitudeRight.right);

        request.gForce.bodyG = Vec2{0.25f, 0.25f};
        const PanelFrames inG = compositor.Render(request);
        const PixelSnapshot inGPixels(inG.main);
        const ColumnSpan latitudeInG = WidestInkSpan(inG.main, latitudeBand.MidRow(), column, IsLatitudeInk);
        const ColumnSpan longitudinalInG =
            WidestInkSpan(inG.main, longitudinalBand.MidRow(), column, IsLongitudinalInk);

        const PanelRegion aboveBars{column.left, column.top, column.right, latitudeBand.top};
        request.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
        const PanelFrames inMetric = compositor.Render(request);
        CHECK(ChangedPixels(inGPixels, inMetric.main, aboveBars) > 0);
        CHECK(ChangedPixels(inGPixels, inMetric.main, SpeedColumn(inMetric.main)) == 0);
        const ColumnSpan latitudeMetric =
            WidestInkSpan(inMetric.main, latitudeBand.MidRow(), column, IsLatitudeInk);
        const ColumnSpan longitudinalMetric =
            WidestInkSpan(inMetric.main, longitudinalBand.MidRow(), column, IsLongitudinalInk);
        CHECK(latitudeMetric.left == latitudeInG.left);
        CHECK(latitudeMetric.right == latitudeInG.right);
        CHECK(longitudinalMetric.left == longitudinalInG.left);
        CHECK(longitudinalMetric.right == longitudinalInG.right);
    }
}

TEST_CASE("the detailed centre tick is composited once") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        request.gForce.available = true;
        const PanelFrames empty = compositor.Render(request);
        const PanelRegion bars = BarSearch(empty.main);
        const PixelSnapshot emptyPixels(empty.main);

        request.gForce.bodyG = Vec2{0.5f, 0.0f};
        const PanelFrames filled = compositor.Render(request);
        const std::vector<RowBand> bands = FilledBands(emptyPixels, filled.main, bars);
        REQUIRE(bands.size() == 1);
        const RowBand band = bands.front();
        REQUIRE(band.top > InsideRim(filled.main).top);

        request.gForce.bodyG = Vec2{0.0f, 0.0f};
        const PanelFrames unfilled = compositor.Render(request);
        const uint32_t track = MedianRowColour(unfilled.main, band.MidRow(), bars);
        const int tickColumn = ColourDeparture(unfilled.main, band.MidRow(), bars, track);
        const uint32_t tick = PanelPixel(unfilled.main, tickColumn, band.MidRow());
        const uint32_t ink = CenterTickInk(light);
        REQUIRE(ColourDistance(tick, track) > 0);
        CHECK(ColourDistance(tick, track) * 2 < ColourDistance(ink, track));
    }
}

TEST_CASE("a negligible lateral reading renders without a signed zero") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gMeterDisplayMode = GMeterDisplayMode::Compact;
        request.gForce.available = true;
        request.gForce.bodyG = Vec2{0.001f, -0.4f};
        request.gForce.magnitude = 0.4;
        request.gForce.peak = 0.4;
        const PanelFrames positive = compositor.Render(request);
        const PixelSnapshot positivePixels(positive.main);
        const PixelBounds latitude = InkBounds(positive.main, ValueTailSearch(positive.main), IsLatitudeInk);
        REQUIRE_FALSE(latitude.Empty());

        request.gForce.bodyG = Vec2{-0.001f, -0.4f};
        const PanelFrames negative = compositor.Render(request);
        CHECK(PanelRegionsMatch(positivePixels, PixelSnapshot(negative.main), RegionOf(latitude)));
    }
}

TEST_CASE("the g meter dial renders identically in every display mode and theme") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gForce.available = true;
        request.gForce.magnitude = 0.12;
        request.gForce.peak = 0.12;
        request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.2f, 0.1f}};
        request.gMeterDisplayMode = GMeterDisplayMode::Classic;

        request.gForce.bodyG = Vec2{-0.25f, 0.18f};
        const PanelFrames classic = compositor.Render(request);
        const PixelSnapshot classicPixels(classic.main);
        const PanelRegion column = GMeterColumn(classic.main);

        request.gForce.bodyG = Vec2{0.25f, -0.18f};
        const PanelFrames shifted = compositor.Render(request);
        const PixelBounds sweep = ChangedBounds(classicPixels, shifted.main, column);
        REQUIRE_FALSE(sweep.Empty());
        const PanelRegion dial = RegionOf(sweep);

        request.gForce.bodyG = Vec2{-0.25f, 0.18f};
        for (const GMeterDisplayMode mode : {GMeterDisplayMode::Compact, GMeterDisplayMode::Detailed}) {
            CAPTURE(light);
            CAPTURE(static_cast<int>(mode));
            request.gMeterDisplayMode = mode;
            const PanelFrames frame = compositor.Render(request);
            CHECK(frame.main.PanelWidth() >= classic.main.PanelWidth());
            CHECK(ChangedPixels(classicPixels, frame.main, dial) == 0);
        }
    }
}

TEST_CASE("compact mode renders axis-coloured values in separate rows") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gMeterDisplayMode = GMeterDisplayMode::Compact;
        request.gForce.available = true;
        request.gForce.bodyG = Vec2{-0.16f, 0.06f};
        request.gForce.magnitude = 0.17;
        request.gForce.peak = 0.20;
        const PanelFrames frame = compositor.Render(request);
        const PanelRegion column = GMeterColumn(frame.main);
        const PanelRegion tail = ValueTailSearch(frame.main);
        const PixelSnapshot inG(frame.main);

        request.gForce.bodyG = Vec2{0.16f, -0.06f};
        const PanelFrames flipped = compositor.Render(request);
        const ValueRows rows = MeasureValueRows(inG, flipped.main, tail);
        REQUIRE(rows.bands.size() == 2);
        REQUIRE_FALSE(rows.latitude.Empty());
        REQUIRE_FALSE(rows.longitudinal.Empty());
        CHECK(rows.bands.front().bottom <= rows.bands.back().top);
        CHECK(rows.latitude.right < column.right - 1);
        CHECK(rows.longitudinal.right < column.right - 1);
        CHECK(std::abs(rows.latitude.right - rows.longitudinal.right) <= 2);
        CHECK(ChangedPixels(inG, flipped.main, column) > 0);

        request.gForce.bodyG = Vec2{-0.16f, 0.06f};
        request.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
        const PanelFrames inMetric = compositor.Render(request);
        const auto headerInk = [light](uint32_t p) { return HasTextInk(p, light); };
        const PanelRegion metricHeader = RegionOf(InkBounds(inMetric.main, HeaderSearch(inMetric.main), headerInk));
        REQUIRE(metricHeader.right > metricHeader.left);
        CHECK(ChangedPixels(inG, inMetric.main, metricHeader) > 0);
        CHECK(ChangedPixels(inG, inMetric.main, column) > 0);
        CHECK(ChangedPixels(inG, inMetric.main, SpeedColumn(inMetric.main)) == 0);
    }
}

TEST_CASE("compact mode renders every language header without overlap or clipping") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        for (int language = 0; language < kLanguageCount; ++language) {
            MainPanelRequest request;
            request.lightTheme = light;
            request.language = language;
            request.gMeterDisplayMode = GMeterDisplayMode::Compact;
            request.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
            request.gForce.available = true;
            request.gForce.bodyG = Vec2{-1.5f, 1.5f};
            request.gForce.magnitude = 2.12;
            request.gForce.peak = 1.5;
            request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-1.5f, 1.5f}};
            const PanelFrames frame = compositor.Render(request);
            const auto headerInk = [light](uint32_t p) { return HasTextInk(p, light); };
            const PanelRegion header = HeaderSearch(frame.main);
            const PixelBounds titleAndPeak = InkBounds(frame.main, header, headerInk);
            REQUIRE_FALSE(titleAndPeak.Empty());
            CHECK(titleAndPeak.right < frame.main.PanelWidth() - 1);
            CHECK(WidestEmptyGap(frame.main, header, headerInk).Width() >= 2);

            const PanelRegion column = GMeterColumn(frame.main);
            const PanelRegion tail = ValueTailSearch(frame.main);
            const PixelSnapshot inMetric(frame.main);
            request.gForce.bodyG = Vec2{1.5f, -1.5f};
            const PanelFrames flipped = compositor.Render(request);
            const ValueRows rows = MeasureValueRows(inMetric, flipped.main, tail);
            REQUIRE(rows.bands.size() == 2);
            CHECK_FALSE(rows.latitude.Empty());
            CHECK_FALSE(rows.longitudinal.Empty());
            CHECK(rows.latitude.right < column.right - 1);
            CHECK(rows.longitudinal.right < column.right - 1);
        }
    }
}

TEST_CASE("the detached g meter card reproduces the combined panel column for column") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const GMeterDisplayMode mode :
        {GMeterDisplayMode::Classic, GMeterDisplayMode::Compact, GMeterDisplayMode::Detailed}) {
        for (const bool light : {false, true}) {
            MainPanelRequest request;
            request.lightTheme = light;
            request.gMeterDisplayMode = mode;
            request.gForce.available = true;
            request.gForce.bodyG = Vec2{0.2f, -0.1f};
            request.gForce.magnitude = 0.22;
            request.gForce.peak = 0.3;
            request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{0.2f, -0.1f}};
            request.pedals = PedalInput{0.4f, 0.2f};
            const PanelFrames combined = compositor.Render(request);
            const PixelSnapshot combinedPixels(combined.main);

            request.gMeterSeparate = true;
            const PanelFrames separated = compositor.Render(request);
            REQUIRE(separated.gCard.Active());
            REQUIRE(separated.main.PanelWidth() < separated.gCard.PanelWidth());
            const int inset = CornerInset(separated.gCard);
            REQUIRE(inset > 0);
            CHECK(ParityMismatch(combinedPixels, separated.gCard, inset) == 0);
        }
    }
}

TEST_CASE("injected panel textures paint the background, dial bezel, and glow margin") {
    constexpr int CarbonShiftFloor = 60;

    MainPanelRequest request;
    MainPanelCompositor fallback{PanelTextures{}};
    const PanelFrames plain = fallback.Render(request);

    PanelTextures textures;
    textures.carbon = UniformTexture(Rgb{240, 240, 240});
    textures.metal = UniformTexture(Rgb{255, 255, 255});
    textures.diffuser = SplitTexture(plain.main.WindowWidth(), plain.main.WindowHeight(),
        Rgb{255, 255, 255}, Rgb{16, 16, 16});
    MainPanelCompositor textured{textures};
    const PanelFrames dressed = textured.Render(request);

    const PanelRegion interior = InsideRim(plain.main);
    CHECK(MeanPanelBrightness(dressed.main, interior) >
        MeanPanelBrightness(plain.main, interior) + CarbonShiftFloor);

    const PanelRegion band = PlateBrightRegion(plain.main);
    REQUIRE(band.right > band.left);
    PanelTextures brightMetal;
    brightMetal.metal = UniformTexture(Rgb{255, 255, 255});
    MainPanelCompositor withBrightMetal{brightMetal};
    PanelTextures darkMetal;
    darkMetal.metal = UniformTexture(Rgb{0, 0, 0});
    MainPanelCompositor withDarkMetal{darkMetal};
    const int plainBand = MeanPanelBrightness(plain.main, band);
    CHECK(MeanPanelBrightness(withDarkMetal.Render(request).main, band) < plainBand);
    CHECK(MeanPanelBrightness(withBrightMetal.Render(request).main, band) > plainBand);

    request.lightTheme = false;
    request.glow = GlowLevels{0.0, 0.0, 0.35, 0.35};
    const PanelFrames plainLit = fallback.Render(request);
    const PanelFrames dressedLit = textured.Render(request);
    const int half = plainLit.main.WindowWidth() / 2;
    const long long plainLeftGlow = MeasureMargin(plainLit.main, 0, half).alpha;
    const long long plainRightGlow = MeasureMargin(plainLit.main, half, plainLit.main.WindowWidth()).alpha;
    CHECK(plainLeftGlow > 0);
    CHECK(plainLeftGlow == plainRightGlow);
    const long long dressedLeftGlow = MeasureMargin(dressedLit.main, 0, half).alpha;
    const long long dressedRightGlow =
        MeasureMargin(dressedLit.main, half, dressedLit.main.WindowWidth()).alpha;
    CHECK(dressedLeftGlow > dressedRightGlow + dressedRightGlow / 4);
}

TEST_CASE("a texture whose buffer disagrees with its dimensions falls back to the solid colour") {
    Texture inconsistent;
    inconsistent.width = 8;
    inconsistent.height = 8;
    inconsistent.pixels.assign(128, Pack(Rgb{255, 0, 255}));
    PanelTextures textures;
    textures.carbon = inconsistent;
    textures.metal = inconsistent;
    textures.diffuser = inconsistent;

    MainPanelCompositor fallback{PanelTextures{}};
    MainPanelCompositor dressed{textures};
    for (const bool light : {false, true}) {
        CAPTURE(light);
        MainPanelRequest request;
        request.lightTheme = light;
        request.gForce.available = true;
        request.gForce.magnitude = 0.2;
        request.gForce.peak = 0.3;
        const PanelFrames plain = fallback.Render(request);
        const PixelSnapshot plainPixels(plain.main);
        const PanelFrames shown = dressed.Render(request);
        CHECK(SamePixels(plainPixels, shown.main));
    }
}

TEST_CASE("the comfort tiers reach the dial marker and the classic value text") {
    MainPanelCompositor compositor{PanelTextures{}};
    const auto render = [&compositor](bool light, Vec2 bodyG, double magnitude) {
        MainPanelRequest request;
        request.lightTheme = light;
        request.gForce.available = true;
        request.gForce.bodyG = bodyG;
        request.gForce.magnitude = magnitude;
        request.gForce.peak = magnitude;
        return compositor.Render(request);
    };

    struct TierCase {
        double magnitude;
        ComfortTier tier;
    };
    const TierCase cases[] = {{0.10, ComfortTier::Green}, {0.22, ComfortTier::Yellow}, {0.45, ComfortTier::Red}};
    for (const bool light : {false, true}) {
        CAPTURE(light);
        const Vec2 markerAt{0.10f, -0.08f};
        const PanelFrames here = render(light, markerAt, cases[0].magnitude);
        const PixelSnapshot herePixels(here.main);
        const PanelRegion column = GMeterColumn(here.main);
        const PanelFrames elsewhere = render(light, Vec2{-0.10f, 0.08f}, cases[0].magnitude);
        const PixelBounds sweep = ChangedBounds(herePixels, elsewhere.main, column);
        REQUIRE_FALSE(sweep.Empty());
        const PanelRegion marker = RegionOf(sweep);
        const PanelRegion text{marker.right, column.top, column.right, column.bottom};

        const PanelFrames gentle = render(light, markerAt, cases[0].magnitude);
        const PixelSnapshot gentlePixels(gentle.main);
        const PanelFrames harsh = render(light, markerAt, cases[2].magnitude);
        const std::vector<RowBand> valueBands = ChangedRowBands(gentlePixels, harsh.main, text);
        REQUIRE(valueBands.size() == 2);

        for (const TierCase& sample : cases) {
            CAPTURE(sample.magnitude);
            const PanelFrames frame = render(light, markerAt, sample.magnitude);
            CHECK(RepresentativeComfortTier(frame.main, marker) == sample.tier);
            CHECK(RepresentativeComfortTier(frame.main,
                PanelRegion{text.left, valueBands.front().top, text.right, valueBands.front().bottom}) ==
                sample.tier);
            CHECK(RepresentativeComfortTier(frame.main,
                PanelRegion{text.left, valueBands.back().top, text.right, valueBands.back().bottom}) ==
                sample.tier);
        }
    }
}

TEST_CASE("the speed limit sign renders absent, two digit, and three digit limits in both speed units") {
    MainPanelCompositor compositor{PanelTextures{}};
    struct SignReading {
        SignText text;
        int digits = 0;
    };
    auto renderSign = [&compositor](std::optional<float> limit, bool useMph) {
        MainPanelRequest request;
        request.speedLimitMps = limit;
        request.useMph = useMph;
        return compositor.Render(request);
    };
    auto readSign = [&](std::optional<float> limit, bool useMph) {
        const PanelFrames frames = renderSign(limit, useMph);
        SignReading reading;
        reading.text = MeasureSignText(frames.main);
        reading.digits = SignDigitGroups(frames.main, reading.text);
        return reading;
    };

    const PixelSnapshot absentKmh(renderSign(std::nullopt, false).main);
    const PixelSnapshot absentMph(renderSign(std::nullopt, true).main);
    const SignText absentText = MeasureSignText(renderSign(std::nullopt, false).main);
    REQUIRE(absentText.Rendered());
    CHECK(absentText.Centred());
    CHECK(PanelRegionsMatch(absentKmh, absentMph, RegionOf(absentText.ink)));

    for (const std::optional<float> limit : {std::optional<float>{20.0f}, std::optional<float>{34.0f},
             std::optional<float>{50.0f}}) {
        for (const bool useMph : {false, true}) {
            CAPTURE(limit);
            CAPTURE(useMph);
            const SignReading reading = readSign(limit, useMph);
            CHECK(reading.text.FitsInsideFace());
            CHECK(reading.text.Centred());
            CHECK(reading.text.ink.top >= reading.text.disc.top);
            CHECK(reading.text.ink.bottom <= reading.text.disc.bottom);
            CHECK(reading.digits >= 2);
            const PixelSnapshot shown(renderSign(limit, useMph).main);
            CHECK_FALSE(PanelRegionsMatch(useMph ? absentMph : absentKmh, shown, RegionOf(reading.text.ink)));
        }
    }

    const SignReading twoDigitKmh = readSign(20.0f, false);
    const SignReading threeDigitKmh = readSign(34.0f, false);
    const SignReading twoDigitMph = readSign(34.0f, true);
    const SignReading threeDigitMph = readSign(50.0f, true);
    CHECK(twoDigitKmh.digits == 2);
    CHECK(threeDigitKmh.digits == 3);
    CHECK(twoDigitMph.digits == 2);
    CHECK(threeDigitMph.digits == 3);
    CHECK(threeDigitKmh.text.Width() > twoDigitKmh.text.Width());
    CHECK(threeDigitKmh.text.Height() < twoDigitKmh.text.Height());
    CHECK(threeDigitMph.text.Height() < twoDigitMph.text.Height());

    const SignReading thirtyFourKmh = readSign(34.0f, false);
    const SignReading thirtyFourMph = readSign(34.0f, true);
    CHECK(thirtyFourKmh.digits > thirtyFourMph.digits);

    MainPanelCompositor kmhCompositor{PanelTextures{}};
    MainPanelCompositor mphCompositor{PanelTextures{}};
    MainPanelRequest kmhRequest;
    kmhRequest.speedLimitMps = 18.6f;
    MainPanelRequest mphRequest;
    mphRequest.speedLimitMps = 30.0f;
    mphRequest.useMph = true;
    const PanelFrames sixtySevenKmh = kmhCompositor.Render(kmhRequest);
    const PanelFrames sixtySevenMph = mphCompositor.Render(mphRequest);
    REQUIRE(sixtySevenKmh.main.PanelWidth() == sixtySevenMph.main.PanelWidth());
    const PixelSnapshot kmhPixels(sixtySevenKmh.main);
    const PixelSnapshot mphPixels(sixtySevenMph.main);
    const SignText sixtySeven = MeasureSignText(sixtySevenKmh.main);
    CHECK(SignDigitGroups(sixtySevenKmh.main, sixtySeven) == 2);
    CHECK(PanelRegionsMatch(kmhPixels, mphPixels, RegionOf(sixtySeven.ink)));
    CHECK_FALSE(PanelRegionsMatch(kmhPixels, mphPixels, SpeedUnitBand(sixtySevenKmh.main)));
}

namespace {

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

class TemporaryIniFile {
public:
    explicit TemporaryIniFile(const wchar_t* name) : file(name) {}

    const std::wstring& Path() const { return file.Path(); }
    const wchar_t* Text() const { return file.Text(); }

    void Write(const wchar_t* section, const wchar_t* key, const wchar_t* value) const {
        REQUIRE(WritePrivateProfileStringW(section, key, value, Text()) != FALSE);
    }

    SettingsStore Store() const { return SettingsStore(Path()); }

private:
    TemporaryFile file;
};

class TemporaryLogFile {
public:
    explicit TemporaryLogFile(const wchar_t* name) : file(name) {}

    const std::wstring& Path() const { return file.Path(); }

    void Append(const std::string& text) const { Append(std::vector<std::string>{text}); }
    void Replace(const std::string& text) const { Replace(std::vector<std::string>{text}); }
    void Append(const std::vector<std::string>& segments) const { Write(segments, OPEN_ALWAYS, FILE_APPEND_DATA); }
    void Replace(const std::vector<std::string>& segments) const { Write(segments, CREATE_ALWAYS, GENERIC_WRITE); }

private:
    void Write(const std::vector<std::string>& segments, DWORD disposition, DWORD access) const {
        HANDLE handle = CreateFileW(Path().c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
        REQUIRE(handle != INVALID_HANDLE_VALUE);
        for (const std::string& segment : segments) {
            REQUIRE(segment.size() <= static_cast<size_t>(MAXDWORD));
            const DWORD expected = static_cast<DWORD>(segment.size());
            DWORD written = 0;
            const BOOL wrote = WriteFile(handle, segment.data(), expected, &written, nullptr);
            REQUIRE(wrote != FALSE);
            REQUIRE(written == expected);
        }
        const BOOL closed = CloseHandle(handle);
        REQUIRE(closed != FALSE);
    }

    TemporaryFile file;
};

constexpr size_t kSpecLogReadSizeBytes = 1024u * 1024u;

const char* const kFillerLogText = "ambient walker traffic sample";

std::string FillerLog(size_t bytes) {
    const std::string sample(kFillerLogText);
    std::string out;
    out.reserve(bytes);
    while (out.size() < bytes) {
        const size_t remaining = bytes - out.size();
        const size_t content = remaining > 1 ? std::min(remaining - 1, sample.size()) : 0;
        out.append(sample.data(), content);
        out.push_back('\n');
    }
    return out;
}

struct SettingsMenuFixture {
    SettingsMenu menu{nullptr};
    SettingsState settings;
    TelemetrySnapshot snapshot;
    GForceReading reading = DemoGForceReading();

    SettingsMenuFixture() { snapshot.speedLimitMps = 25.0f; }

    MenuView Render() { return menu.Render(settings, snapshot, reading); }

    std::vector<uint32_t> RenderedPixels() {
        const MenuView view = Render();
        if (!view.Valid()) return {};
        return std::vector<uint32_t>(view.Pixels(),
            view.Pixels() + static_cast<size_t>(view.Width()) * view.Height());
    }

    MenuAction ClickField(int field) {
        const RECT box = MenuFieldRect(field);
        return menu.OnLButtonDown(settings, CenterX(box), CenterY(box));
    }

    MenuAction ClickOption(int field, int option) {
        const RECT box = MenuOptionRect(field, option);
        return menu.OnLButtonDown(settings, CenterX(box), CenterY(box));
    }

    MenuAction ClickCheck(int check) {
        const RECT box = MenuCheckRect(check);
        return menu.OnLButtonDown(settings, CenterX(box), CenterY(box));
    }

    MenuAction ClickControl(const RECT& box) { return menu.OnLButtonDown(settings, CenterX(box), CenterY(box)); }

    MenuAction ClickSlider(int x) { return menu.OnLButtonDown(settings, x, CenterY(MenuSliderRect())); }

    MenuAction MoveTo(int x, int y) { return menu.OnMouseMove(settings, x, y); }
};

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

TEST_CASE("settings store loads the documented defaults when the file is missing") {
    const TemporaryIniFile ini(L"HaulETA_test_settings_defaults.ini");
    REQUIRE_FALSE(ini.Path().empty());

    const SettingsState settings = ini.Store().Load();

    CHECK(settings.language == 0);
    CHECK_FALSE(settings.useMph);
    CHECK(settings.accelerationUnit == AccelerationUnit::G);
    CHECK_FALSE(settings.lightTheme);
    CHECK(settings.transparency == kDefaultTransparency);
    CHECK(settings.position.x == 0);
    CHECK(settings.position.y == 0);
    CHECK_FALSE(settings.position.saved);
    CHECK(settings.gMeterPosition.x == 0);
    CHECK(settings.gMeterPosition.y == 0);
    CHECK_FALSE(settings.gMeterPosition.saved);
    CHECK_FALSE(settings.gMeterSeparate);
    CHECK(settings.showGMeter);
    CHECK(settings.gMeterDisplayMode == GMeterDisplayMode::Classic);
}

TEST_CASE("settings store falls back to defaults for unknown values") {
    const TemporaryIniFile ini(L"HaulETA_test_settings_invalid.ini");

    ini.Write(L"appearance", L"theme", L"7");
    ini.Write(L"appearance", L"language", L"xx");
    ini.Write(L"appearance", L"units", L"knots");
    ini.Write(L"appearance", L"acceleration_units", L"ms3");
    ini.Write(L"layout", L"gmeter_display", L"unknown");
    ini.Write(L"layout", L"show_gmeter", L"0");

    const SettingsState settings = ini.Store().Load();

    CHECK_FALSE(settings.showGMeter);
    CHECK_FALSE(settings.lightTheme);
    CHECK(settings.language == 0);
    CHECK_FALSE(settings.useMph);
    CHECK(settings.accelerationUnit == AccelerationUnit::G);
    CHECK(settings.gMeterDisplayMode == GMeterDisplayMode::Classic);
}

TEST_CASE("settings store reads the legacy window and transparency keys") {
    const TemporaryIniFile ini(L"HaulETA_test_settings_legacy.ini");

    ini.Write(L"window", L"x", L"120");
    ini.Write(L"window", L"y", L"240");
    ini.Write(L"window", L"saved", L"1");
    ini.Write(L"transparency", L"eta", L"35");

    const SettingsStore store = ini.Store();
    SettingsState settings = store.Load();

    CHECK(settings.position.x == 120);
    CHECK(settings.position.y == 240);
    CHECK(settings.position.saved);
    CHECK(settings.transparency == 35);

    ini.Write(L"simple", L"x", L"10");
    ini.Write(L"simple", L"y", L"20");
    ini.Write(L"simple", L"saved", L"1");
    ini.Write(L"transparency", L"slider", L"12");

    settings = store.Load();

    CHECK(settings.position.x == 10);
    CHECK(settings.position.y == 20);
    CHECK(settings.position.saved);
    CHECK(settings.transparency == 12);
}

TEST_CASE("settings store clamps transparency to the supported range") {
    const TemporaryIniFile ini(L"HaulETA_test_settings_clamp.ini");
    const SettingsStore store = ini.Store();

    ini.Write(L"transparency", L"slider", L"140");
    CHECK(store.Load().transparency == kMaxTransparency);

    ini.Write(L"transparency", L"slider", L"-5");
    CHECK(store.Load().transparency == 0);

    ini.Write(L"transparency", L"slider", L"37");
    CHECK(store.Load().transparency == 37);

    ini.Write(L"transparency", L"slider", L"opaque");
    CHECK(store.Load().transparency == 0);
}

TEST_CASE("settings state round-trips through the settings store") {
    const TemporaryIniFile ini(L"HaulETA_test_settings_roundtrip.ini");

    SettingsState saved;
    saved.language = 3;
    saved.useMph = true;
    saved.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    saved.lightTheme = true;
    saved.transparency = 37;
    saved.position = WindowPosition{120, 240, true};
    saved.gMeterPosition = WindowPosition{-40, 15, true};
    saved.gMeterSeparate = true;
    saved.showGMeter = false;
    saved.gMeterDisplayMode = GMeterDisplayMode::Detailed;

    const SettingsStore store = ini.Store();
    store.Save(saved);
    const SettingsState loaded = store.Load();

    CHECK(loaded.language == 3);
    CHECK(loaded.useMph);
    CHECK(loaded.accelerationUnit == AccelerationUnit::MetersPerSecondSquared);
    CHECK(loaded.lightTheme);
    CHECK(loaded.transparency == 37);
    CHECK(loaded.position.x == 120);
    CHECK(loaded.position.y == 240);
    CHECK(loaded.position.saved);
    CHECK(loaded.gMeterPosition.x == -40);
    CHECK(loaded.gMeterPosition.y == 15);
    CHECK(loaded.gMeterPosition.saved);
    CHECK(loaded.gMeterSeparate);
    CHECK_FALSE(loaded.showGMeter);
    CHECK(loaded.gMeterDisplayMode == GMeterDisplayMode::Detailed);
}

TEST_CASE("settings preview reflects theme, visibility, separation, display mode, and units") {
    SettingsMenuFixture fixture;
    const RECT preview{kMenuRightX + 2, kMenuTileTop + 2, kMenuRightX + kMenuColumnWidth - 2, kMenuTileBottom - 2};

    auto capturePreview = [&]() {
        return RegionPixels(fixture.RenderedPixels(), kOpacityMenuWidth, preview);
    };

    const std::vector<uint32_t> base = capturePreview();

    fixture.settings.lightTheme = true;
    const std::vector<uint32_t> light = capturePreview();
    CHECK(light != base);

    fixture.settings.lightTheme = false;
    fixture.settings.gMeterDisplayMode = GMeterDisplayMode::Compact;
    const std::vector<uint32_t> compact = capturePreview();
    CHECK(compact != base);

    fixture.settings.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    const std::vector<uint32_t> detailed = capturePreview();
    CHECK(detailed != compact);
    CHECK(detailed != base);

    bool previewHasCyan = false;
    bool previewHasPurple = false;
    for (const uint32_t p : detailed) {
        if (IsCyanPixel(p)) previewHasCyan = true;
        if (IsPurplePixel(p)) previewHasPurple = true;
    }
    CHECK(previewHasCyan);
    CHECK(previewHasPurple);

    fixture.settings.gMeterSeparate = true;
    const std::vector<uint32_t> detailedSeparated = capturePreview();
    CHECK(detailedSeparated != detailed);

    fixture.settings.lightTheme = true;
    const std::vector<uint32_t> detailedLightSeparated = capturePreview();
    CHECK(detailedLightSeparated != detailedSeparated);

    fixture.settings.lightTheme = false;
    fixture.settings.gMeterSeparate = false;
    fixture.settings.gMeterDisplayMode = GMeterDisplayMode::Compact;
    fixture.settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    const std::vector<uint32_t> ms2 = capturePreview();
    CHECK(ms2 != compact);

    fixture.settings.useMph = true;
    const std::vector<uint32_t> mph = capturePreview();
    CHECK(mph != ms2);

    fixture.settings.gMeterSeparate = true;
    const std::vector<uint32_t> separated = capturePreview();
    CHECK(separated != mph);

    fixture.settings.showGMeter = false;
    const std::vector<uint32_t> hidden = capturePreview();
    CHECK(hidden != separated);
}

TEST_CASE("every language renders its own field labels and option text") {
    SettingsMenuFixture fixture;
    std::vector<std::vector<uint32_t>> renders;
    for (int language = 0; language < kLanguageCount; ++language) {
        fixture.settings.language = language;
        const std::vector<uint32_t> pixels = fixture.RenderedPixels();
        REQUIRE_FALSE(pixels.empty());
        for (const std::vector<uint32_t>& earlier : renders) CHECK(pixels != earlier);
        renders.push_back(pixels);
    }
}

TEST_CASE("the acceleration unit field renders a different value for each option") {
    SettingsMenuFixture fixture;
    const RECT field = MenuFieldRect(kFieldAccelerationUnits);
    const RECT valueBox{field.left + 16, field.top, field.right - 40, field.bottom};

    fixture.settings.accelerationUnit = AccelerationUnit::G;
    const std::vector<uint32_t> g = fixture.RenderedPixels();
    fixture.settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    const std::vector<uint32_t> ms2 = fixture.RenderedPixels();

    CHECK(DeltaFrom(RegionPixels(g, kOpacityMenuWidth, valueBox), RegionPixels(ms2, kOpacityMenuWidth, valueBox)) > 0);
}

TEST_CASE("the g meter display field renders three distinct values and disables while the g meter is hidden") {
    SettingsMenuFixture fixture;
    const RECT field = MenuFieldRect(kFieldGMeterDisplay);
    const RECT valueBox{field.left + 16, field.top, field.right - 40, field.bottom};

    std::vector<std::vector<uint32_t>> values;
    for (const GMeterDisplayMode mode : {GMeterDisplayMode::Classic, GMeterDisplayMode::Compact,
             GMeterDisplayMode::Detailed}) {
        fixture.settings.gMeterDisplayMode = mode;
        values.push_back(RegionPixels(fixture.RenderedPixels(), kOpacityMenuWidth, valueBox));
    }
    CHECK(DeltaFrom(values[0], values[1]) > 0);
    CHECK(DeltaFrom(values[1], values[2]) > 0);
    CHECK(DeltaFrom(values[0], values[2]) > 0);

    fixture.settings.gMeterDisplayMode = GMeterDisplayMode::Classic;
    const std::vector<uint32_t> enabled = fixture.RenderedPixels();
    fixture.settings.showGMeter = false;
    const std::vector<uint32_t> disabled = fixture.RenderedPixels();
    const RECT enabledField = MenuFieldRect(kFieldGMeterDisplay);
    CHECK(DeltaFrom(RegionPixels(enabled, kOpacityMenuWidth, enabledField),
        RegionPixels(disabled, kOpacityMenuWidth, enabledField)) > 0);
}

TEST_CASE("clicking a dropdown opens it without committing settings") {
    SettingsMenuFixture fixture;

    const MenuAction action = fixture.ClickField(kFieldTheme);

    CHECK(action.repaint);
    CHECK_FALSE(action.commitSettings);
    CHECK_FALSE(action.closeRequested);
    CHECK_FALSE(action.captureMouse);
    CHECK_FALSE(action.releaseMouse);
    CHECK_FALSE(action.applyLiveTransparency);
    CHECK(action.overlay == OverlayEffect::None);
}

TEST_CASE("an open dropdown renders over its field and another field replaces it") {
    SettingsMenuFixture fixture;

    const std::vector<uint32_t> closed = fixture.RenderedPixels();
    fixture.ClickField(kFieldTheme);
    const std::vector<uint32_t> opened = fixture.RenderedPixels();
    const RECT list = MenuListRect(kFieldTheme);
    CHECK(DeltaFrom(RegionPixels(closed, kOpacityMenuWidth, list),
        RegionPixels(opened, kOpacityMenuWidth, list)) > 0);

    const MenuAction switched = fixture.ClickField(kFieldUnits);
    CHECK(switched.repaint);
    CHECK_FALSE(switched.commitSettings);
    const std::vector<uint32_t> switchedPixels = fixture.RenderedPixels();
    CHECK(DeltaFrom(RegionPixels(opened, kOpacityMenuWidth, MenuListRect(kFieldTheme)),
        RegionPixels(switchedPixels, kOpacityMenuWidth, MenuListRect(kFieldTheme))) > 0);
    CHECK(DeltaFrom(RegionPixels(closed, kOpacityMenuWidth, MenuListRect(kFieldUnits)),
        RegionPixels(switchedPixels, kOpacityMenuWidth, MenuListRect(kFieldUnits))) > 0);
}

TEST_CASE("selecting a dropdown option applies it and commits settings") {
    SettingsMenuFixture fixture;
    fixture.settings.lightTheme = false;

    fixture.ClickField(kFieldTheme);
    const MenuAction action = fixture.ClickOption(kFieldTheme, 1);

    CHECK(fixture.settings.lightTheme);
    CHECK(action.commitSettings);
    CHECK(action.repaint);
    CHECK(action.overlay == OverlayEffect::Repaint);
    CHECK_FALSE(action.applyLiveTransparency);
    CHECK_FALSE(action.closeRequested);

    const std::vector<uint32_t> light = fixture.RenderedPixels();
    fixture.menu.ResetForOpen();
    fixture.settings.lightTheme = false;
    const std::vector<uint32_t> dark = fixture.RenderedPixels();
    const RECT preview{kMenuRightX + 2, kMenuTileTop + 2, kMenuRightX + kMenuColumnWidth - 2, kMenuTileBottom - 2};
    CHECK(DeltaFrom(RegionPixels(dark, kOpacityMenuWidth, preview),
        RegionPixels(light, kOpacityMenuWidth, preview)) > 0);
}

TEST_CASE("selecting a language option repaints through a retitle and commits settings") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldLanguage);
    const MenuAction action = fixture.ClickOption(kFieldLanguage, 2);

    CHECK(fixture.settings.language == 2);
    CHECK(action.overlay == OverlayEffect::RetitleAndRepaint);
    CHECK(action.commitSettings);
}

TEST_CASE("selecting a g meter display option relayouts the overlays") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldGMeterDisplay);
    const MenuAction action = fixture.ClickOption(kFieldGMeterDisplay, 2);

    CHECK(fixture.settings.gMeterDisplayMode == GMeterDisplayMode::Detailed);
    CHECK(action.overlay == OverlayEffect::Relayout);
    CHECK(action.commitSettings);
}

TEST_CASE("selecting a speed unit option repaints the overlays") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldUnits);
    const MenuAction action = fixture.ClickOption(kFieldUnits, 1);

    CHECK(fixture.settings.useMph);
    CHECK(action.overlay == OverlayEffect::Repaint);
    CHECK(action.commitSettings);
}

TEST_CASE("selecting an acceleration unit option repaints the overlays") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldAccelerationUnits);
    const MenuAction action = fixture.ClickOption(kFieldAccelerationUnits, 1);

    CHECK(fixture.settings.accelerationUnit == AccelerationUnit::MetersPerSecondSquared);
    CHECK(action.overlay == OverlayEffect::Repaint);
    CHECK(action.commitSettings);
}

TEST_CASE("the g meter display field is unresponsive while the g meter is hidden") {
    SettingsMenuFixture fixture;
    fixture.settings.showGMeter = false;

    const MenuAction action = fixture.ClickField(kFieldGMeterDisplay);

    CHECK_FALSE(action.commitSettings);
    CHECK_FALSE(action.closeRequested);

    fixture.ClickOption(kFieldGMeterDisplay, 2);
    CHECK(fixture.settings.gMeterDisplayMode == GMeterDisplayMode::Classic);
}

TEST_CASE("clicking outside an open dropdown only closes the dropdown") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldGMeterDisplay);
    const MenuAction action = fixture.ClickCheck(kCheckShowG);

    CHECK(fixture.settings.showGMeter);
    CHECK_FALSE(action.commitSettings);
    CHECK(action.repaint);
}

TEST_CASE("toggling the show check hides the g meter, relayouts and raises the menu") {
    SettingsMenuFixture fixture;

    const MenuAction action = fixture.ClickCheck(kCheckShowG);

    CHECK_FALSE(fixture.settings.showGMeter);
    CHECK(action.commitSettings);
    CHECK(action.overlay == OverlayEffect::RelayoutAndRaise);
    CHECK(action.repaint);
    CHECK_FALSE(action.closeRequested);
}

TEST_CASE("toggling the separation check relayouts and raises the menu") {
    SettingsMenuFixture fixture;

    const MenuAction action = fixture.ClickCheck(kCheckSeparateG);

    CHECK(fixture.settings.gMeterSeparate);
    CHECK(action.commitSettings);
    CHECK(action.overlay == OverlayEffect::RelayoutAndRaise);
}

TEST_CASE("dragging the slider previews transparency live and commits only on release") {
    SettingsMenuFixture fixture;
    fixture.settings.transparency = 40;

    const RECT slider = MenuSliderRect();
    const int pressed = slider.left + 10;
    const MenuAction down = fixture.ClickSlider(pressed);

    CHECK(down.captureMouse);
    CHECK(down.applyLiveTransparency);
    CHECK_FALSE(down.commitSettings);
    CHECK(down.overlay == OverlayEffect::None);
    CHECK(fixture.settings.transparency == 0);

    const MenuAction unchanged = fixture.ClickSlider(pressed);
    CHECK_FALSE(unchanged.applyLiveTransparency);

    const MenuAction move = fixture.MoveTo(slider.right - 10, CenterY(slider));
    CHECK(move.applyLiveTransparency);
    CHECK(move.repaint);
    CHECK_FALSE(move.commitSettings);
    CHECK(fixture.settings.transparency == kMaxTransparency);

    const MenuAction up = fixture.menu.OnLButtonUp(fixture.settings);
    CHECK(up.commitSettings);
    CHECK(up.releaseMouse);
    CHECK(up.repaint);
    CHECK_FALSE(up.applyLiveTransparency);
    CHECK(up.overlay == OverlayEffect::None);
    CHECK(fixture.settings.transparency == kMaxTransparency);
}

TEST_CASE("a slider drag keeps the thumb hot until the pointer is released") {
    SettingsMenuFixture fixture;

    const RECT slider = MenuSliderRect();
    fixture.ClickSlider(slider.left + 10);
    const MenuAction move = fixture.MoveTo(slider.left + 10, slider.top - 200);
    CHECK(move.repaint);
    const std::vector<uint32_t> dragging = fixture.RenderedPixels();

    const MenuAction away = fixture.MoveTo(slider.left + 10, slider.top - 200);
    CHECK_FALSE(away.repaint);

    fixture.menu.OnLButtonUp(fixture.settings);
    const MenuAction released = fixture.MoveTo(slider.left + 10, slider.top - 200);
    CHECK(released.repaint);
    const std::vector<uint32_t> releasedPixels = fixture.RenderedPixels();

    const RECT thumb{slider.left - 2, slider.top - 14, slider.left + 46, slider.bottom + 14};
    CHECK(DeltaFrom(RegionPixels(dragging, kOpacityMenuWidth, thumb),
        RegionPixels(releasedPixels, kOpacityMenuWidth, thumb)) > 0);
}

TEST_CASE("losing the capture during a slider drag commits the settings once") {
    SettingsMenuFixture fixture;

    const RECT slider = MenuSliderRect();
    fixture.ClickSlider(slider.left + 10);
    fixture.MoveTo(slider.right - 10, CenterY(slider));

    const MenuAction lost = fixture.menu.OnCaptureChanged(fixture.settings);
    CHECK(lost.commitSettings);
    CHECK_FALSE(lost.releaseMouse);
    CHECK_FALSE(lost.repaint);

    const MenuAction release = fixture.menu.OnLButtonUp(fixture.settings);
    CHECK_FALSE(release.commitSettings);
    CHECK_FALSE(release.releaseMouse);
}

TEST_CASE("escape closes an open dropdown before it closes the menu") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldUnits);
    const std::vector<uint32_t> open = fixture.RenderedPixels();

    const MenuAction closedDropdown = fixture.menu.OnKeyDown(fixture.settings, VK_ESCAPE);
    CHECK(closedDropdown.repaint);
    CHECK_FALSE(closedDropdown.closeRequested);
    const std::vector<uint32_t> closed = fixture.RenderedPixels();
    const RECT list = MenuListRect(kFieldUnits);
    CHECK(DeltaFrom(RegionPixels(open, kOpacityMenuWidth, list),
        RegionPixels(closed, kOpacityMenuWidth, list)) > 0);

    const MenuAction closedMenu = fixture.menu.OnKeyDown(fixture.settings, VK_ESCAPE);
    CHECK(closedMenu.closeRequested);
    CHECK(closedMenu.repaint);
}

TEST_CASE("a key other than escape leaves the menu untouched") {
    SettingsMenuFixture fixture;

    const MenuAction action = fixture.menu.OnKeyDown(fixture.settings, VK_RETURN);
    CHECK_FALSE(action.repaint);
    CHECK_FALSE(action.closeRequested);
}

TEST_CASE("the close and done controls request that the menu closes") {
    SettingsMenuFixture fixture;

    const MenuAction closeAction = fixture.ClickControl(MenuCloseRect());
    CHECK(closeAction.closeRequested);

    const MenuAction doneAction = fixture.ClickControl(MenuDoneRect());
    CHECK(doneAction.closeRequested);
}

TEST_CASE("deactivation closes an open dropdown") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldAccelerationUnits);
    const std::vector<uint32_t> open = fixture.RenderedPixels();
    const MenuAction action = fixture.menu.OnDeactivate(fixture.settings);
    CHECK(action.repaint);

    const MenuAction idle = fixture.menu.OnDeactivate(fixture.settings);
    CHECK_FALSE(idle.repaint);

    const std::vector<uint32_t> closed = fixture.RenderedPixels();
    const RECT list = MenuListRect(kFieldAccelerationUnits);
    CHECK(DeltaFrom(RegionPixels(open, kOpacityMenuWidth, list),
        RegionPixels(closed, kOpacityMenuWidth, list)) > 0);
}

TEST_CASE("mouse leave clears the hot target") {
    SettingsMenuFixture fixture;

    const RECT done = MenuDoneRect();
    const std::vector<uint32_t> idle = fixture.RenderedPixels();
    const MenuAction hover = fixture.MoveTo(CenterX(done), CenterY(done));
    CHECK(hover.repaint);
    const std::vector<uint32_t> hot = fixture.RenderedPixels();
    CHECK(DeltaFrom(RegionPixels(idle, kOpacityMenuWidth, done), RegionPixels(hot, kOpacityMenuWidth, done)) > 0);

    const MenuAction leave = fixture.menu.OnMouseLeave(fixture.settings);
    CHECK_FALSE(fixture.menu.Tracking());
    CHECK(leave.repaint);
    const std::vector<uint32_t> left = fixture.RenderedPixels();
    CHECK(DeltaFrom(RegionPixels(hot, kOpacityMenuWidth, done), RegionPixels(left, kOpacityMenuWidth, done)) > 0);

    const MenuAction second = fixture.menu.OnMouseLeave(fixture.settings);
    CHECK_FALSE(second.repaint);
}

TEST_CASE("mouse leave keeps the slider dragging until the pointer is released") {
    SettingsMenuFixture fixture;

    const RECT slider = MenuSliderRect();
    fixture.ClickSlider(slider.left + 10);
    const MenuAction away = fixture.MoveTo(kMenuPad, 62);
    CHECK(away.repaint);
    const std::vector<uint32_t> dragging = fixture.RenderedPixels();

    const MenuAction leave = fixture.menu.OnMouseLeave(fixture.settings);
    CHECK_FALSE(leave.repaint);

    fixture.menu.OnLButtonUp(fixture.settings);
    const MenuAction afterRelease = fixture.menu.OnMouseLeave(fixture.settings);
    CHECK(afterRelease.repaint);
    const std::vector<uint32_t> released = fixture.RenderedPixels();

    const RECT thumb{slider.left - 2, slider.top - 14, slider.left + 46, slider.bottom + 14};
    CHECK(DeltaFrom(RegionPixels(dragging, kOpacityMenuWidth, thumb),
        RegionPixels(released, kOpacityMenuWidth, thumb)) > 0);
}

TEST_CASE("the caption region excludes the close control and closes over an open dropdown") {
    SettingsMenuFixture fixture;

    CHECK(fixture.menu.InCaptionRegion(kMenuPad, 20));
    CHECK_FALSE(fixture.menu.InCaptionRegion(CenterX(MenuCloseRect()), CenterY(MenuCloseRect())));
    CHECK_FALSE(fixture.menu.InCaptionRegion(kMenuPad, kMenuHeaderHeight + 4));

    fixture.ClickField(kFieldLanguage);
    CHECK_FALSE(fixture.menu.InCaptionRegion(kMenuPad, 20));
}

TEST_CASE("reopening the menu clears the open dropdown and the hot target") {
    SettingsMenuFixture fixture;

    fixture.ClickField(kFieldTheme);
    fixture.MoveTo(CenterX(MenuDoneRect()), CenterY(MenuDoneRect()));
    const std::vector<uint32_t> before = fixture.RenderedPixels();

    fixture.menu.ResetForOpen();
    const std::vector<uint32_t> after = fixture.RenderedPixels();

    CHECK(DeltaFrom(RegionPixels(before, kOpacityMenuWidth, MenuListRect(kFieldTheme)),
        RegionPixels(after, kOpacityMenuWidth, MenuListRect(kFieldTheme))) > 0);
    CHECK(DeltaFrom(RegionPixels(before, kOpacityMenuWidth, MenuDoneRect()),
        RegionPixels(after, kOpacityMenuWidth, MenuDoneRect())) > 0);
}
TEST_CASE("the combined main panel has no vertical divider between the speed and g meter columns") {
    MainPanelCompositor compositor{PanelTextures{}};
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.2f, 0.15f};
    request.gForce.magnitude = 0.25;
    request.gForce.peak = 0.35;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.2f, 0.15f}};

    for (const bool light : {false, true}) {
        request.lightTheme = light;
        const PanelFrames combined = compositor.Render(request);
        REQUIRE(combined.main.Updated());
        const PanelRegion clearStrip = FindClearInteriorStrip(combined.main, 24, 10);
        const int baselineStep = MaxHorizontalStep(combined.main, clearStrip);
        int widestGap = 0;
        for (int y = RimClearance; y < combined.main.PanelHeight() - RimClearance; ++y) {
            const uint32_t seam = PanelPixel(combined.main, kSpeedColumnWidth, y);
            widestGap = std::max(widestGap,
                std::max(ChannelGap(seam, PanelPixel(combined.main, kSpeedColumnWidth - 1, y)),
                    ChannelGap(seam, PanelPixel(combined.main, kSpeedColumnWidth + 1, y))));
        }
        CHECK(widestGap <= baselineStep);
    }
}

TEST_CASE("game log watcher follows walker enter and exit lines") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_onfoot.log");
    REQUIRE_FALSE(log.Path().empty());
    log.Replace("");
    GameLogWatcher watcher(AtPath(log.Path()));

    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] enter at world 12.5\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append("[TMRealWalk] unrelated walker line\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] exit at world 12.5\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
}

TEST_CASE("game log watcher ignores walker lines that lack the mod prefix") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_prefix.log");
    log.Replace("");
    GameLogWatcher watcher(AtPath(log.Path()));

    watcher.Poll();
    REQUIRE_FALSE(watcher.OnFoot());

    log.Append("[walker] enter at world 2.5\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("[TMRealWalk] unrelated walker line with [walker] enter at world 2.5\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append("[walker] exit at world 2.5\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());
}

TEST_CASE("game log watcher reassembles walker lines split across writes") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_split.log");
    log.Replace("");
    GameLogWatcher watcher(AtPath(log.Path()));

    log.Append("[TMRealWalk] [walker] ent");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("er at world 4.5\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] ex");
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append("it at world 4.5\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
}

TEST_CASE("game log watcher resets on-foot state when the log is truncated") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_truncate.log");
    log.Replace("");
    GameLogWatcher watcher(AtPath(log.Path()));

    log.Append("[TMRealWalk] [walker] enter at world 7.25\n");
    watcher.Poll();
    REQUIRE(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] ent");
    watcher.Poll();
    REQUIRE(watcher.OnFoot());

    log.Replace("tail\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] enter at world 8\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());
}

TEST_CASE("game log watcher discards a partial line when the game restarts the log") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_partial.log");
    log.Replace("");
    GameLogWatcher watcher(AtPath(log.Path()));

    log.Append("[TMRealWalk] [walker] ent");
    watcher.Poll();
    REQUIRE_FALSE(watcher.OnFoot());

    log.Replace("er at world 9\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] enter at world 9\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());
}

TEST_CASE("game log watcher resolves an absent log path again on the next poll") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_lazy.log");
    log.Replace("");
    int resolutions = 0;
    GameLogWatcher watcher([&resolutions, &log] {
        ++resolutions;
        return resolutions < 3 ? std::wstring() : log.Path();
    });

    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
    CHECK(resolutions == 2);

    log.Append("[TMRealWalk] [walker] enter at world 5\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());
    CHECK(resolutions == 3);

    log.Append("[TMRealWalk] [walker] exit at world 5\n");
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
    CHECK(resolutions == 3);
}

TEST_CASE("game log watcher tolerates a log file that is absent or appears later") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_missing.log");
    REQUIRE_FALSE(log.Path().empty());

    GameLogWatcher watcher;
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    watcher = GameLogWatcher(AtPath(log.Path()));
    watcher.Poll();
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());

    log.Append("[TMRealWalk] [walker] enter at world 3\n");
    watcher.Poll();
    CHECK(watcher.OnFoot());
}

TEST_CASE("game log watcher moves its file handle and never copies it") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_move.log");
    log.Replace("[TMRealWalk] [walker] enter at world 1.5\n");
    GameLogWatcher watcher(AtPath(log.Path()));
    watcher.Poll();
    REQUIRE(watcher.OnFoot());

    GameLogWatcher moved(std::move(watcher));
    CHECK(moved.OnFoot());

    log.Append("[TMRealWalk] [walker] exit at world 1.5\n");
    moved.Poll();
    CHECK_FALSE(moved.OnFoot());

    CHECK_FALSE(std::is_copy_constructible_v<GameLogWatcher>);
    CHECK_FALSE(std::is_copy_assignable_v<GameLogWatcher>);
    CHECK(std::is_move_constructible_v<GameLogWatcher>);
    CHECK(std::is_move_assignable_v<GameLogWatcher>);
}

TEST_CASE("game log watcher reassembles a walker line split across the read chunk boundary") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_chunk.log");
    const std::string enterLine = "[TMRealWalk] [walker] enter at world 21.75\n";
    const std::string exitLine = "[TMRealWalk] [walker] exit at world 21.75\n";
    const size_t enterSplit = enterLine.size() / 2;
    const size_t exitSplit = exitLine.size() / 2;

    log.Replace({FillerLog(kSpecLogReadSizeBytes - enterSplit), enterLine.substr(0, enterSplit),
        enterLine.substr(enterSplit)});
    GameLogWatcher watcher(AtPath(log.Path()));
    REQUIRE_FALSE(watcher.OnFoot());

    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append({FillerLog(kSpecLogReadSizeBytes - exitSplit), exitLine.substr(0, exitSplit),
        exitLine.substr(exitSplit)});
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
}

TEST_CASE("game log watcher discards an oversized partial line and keeps later walker lines") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_overflow.log");
    const std::string enterLine = "[TMRealWalk] [walker] enter at world 16.5\n";
    const std::string exitLine = "[TMRealWalk] [walker] exit at world 16.5\n";
    const std::string oversizedExitLine = std::string("[TMRealWalk] [walker] exit at world 16.5")
        + std::string(2 * kSpecLogReadSizeBytes, 'x') + "\n";
    const std::string walkerTraffic = "[TMRealWalk] [walker] crossing world 16.5\n";

    log.Replace(enterLine);
    GameLogWatcher watcher(AtPath(log.Path()));
    watcher.Poll();
    REQUIRE(watcher.OnFoot());

    log.Append({oversizedExitLine, walkerTraffic});
    watcher.Poll();
    CHECK(watcher.OnFoot());

    log.Append(exitLine);
    watcher.Poll();
    CHECK_FALSE(watcher.OnFoot());
}

TEST_CASE("game log watcher polling a moved-from watcher is a no-op") {
    const TemporaryLogFile log(L"HaulETA_test_gamelog_moved_from.log");
    const std::string enterLine = "[TMRealWalk] [walker] enter at world 6.5\n";
    const std::string exitLine = "[TMRealWalk] [walker] exit at world 6.5\n";
    log.Replace(enterLine);
    GameLogWatcher watcher(AtPath(log.Path()));
    watcher.Poll();
    REQUIRE(watcher.OnFoot());

    GameLogWatcher moved(std::move(watcher));
    REQUIRE(moved.OnFoot());

    log.Append(enterLine);
    watcher.Poll();
    const bool onFootBeforeMovedPoll = watcher.OnFoot();
    CHECK_FALSE(onFootBeforeMovedPoll);
    watcher.Poll();
    CHECK(watcher.OnFoot() == onFootBeforeMovedPoll);
    CHECK(moved.OnFoot());

    log.Append(exitLine);
    moved.Poll();
    CHECK_FALSE(moved.OnFoot());
}

namespace {

constexpr TelemetrySnapshot DrivingSnapshot() {
    TelemetrySnapshot snapshot;
    snapshot.driverActive = true;
    return snapshot;
}

constexpr TelemetrySnapshot LowBeamSnapshot() {
    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.lowBeam = true;
    return snapshot;
}

constexpr TelemetrySnapshot HighBeamSnapshot() {
    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.highBeam = true;
    return snapshot;
}

constexpr GameViewport ClientViewport() {
    GameViewport viewport;
    viewport.hasClient = true;
    viewport.left = 100;
    viewport.top = 50;
    viewport.width = 1000;
    viewport.height = 800;
    return viewport;
}

constexpr GameViewport MinimizedViewport() {
    GameViewport viewport = ClientViewport();
    viewport.hasClient = false;
    viewport.minimized = true;
    return viewport;
}

constexpr TelemetrySnapshot AcceleratedSnapshot(std::optional<Vec2> acceleration) {
    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.acceleration = acceleration;
    return snapshot;
}

OverlayController LiveController(const SettingsState& settings = SettingsState{}) {
    OverlayController controller;
    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);
    return controller;
}

OverlayPlacement Placement(const OverlayActions& actions) {
    REQUIRE(actions.placement.has_value());
    return *actions.placement;
}

GlowLevels RenderedGlow(const OverlayActions& actions) {
    REQUIRE(actions.render.has_value());
    return actions.render->glow;
}

GlowLevels SettleGlow(OverlayController& controller, const TelemetrySnapshot& snapshot,
    const SettingsState& settings, long long& nowMs) {
    for (int step = 0; step < 200; ++step) {
        nowMs += 16;
        const OverlayActions actions = controller.StepGlow(snapshot, settings, nowMs);
        if (actions.glowTimer == TimerCommand::Stop) {
            REQUIRE(actions.render.has_value());
            return actions.render->glow;
        }
    }
    FAIL_CHECK("the panel glow did not reach its target within 200 frames");
    return GlowLevels{};
}

}

TEST_CASE("overlay controller shows the overlays only while driving is active and the view is unobstructed") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK_FALSE(Placement(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true)).showMain);
    CHECK(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true)).showMain);
    CHECK_FALSE(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, true, 0, true)).showMain);
    CHECK_FALSE(Placement(controller.Refresh(DrivingSnapshot(), settings, MinimizedViewport(), false, 0, true)).showMain);
    CHECK(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true)).showMain);
}

TEST_CASE("drag mode keeps the overlays shown on foot without relocating them") {
    SettingsState settings;
    settings.position = WindowPosition{-500, 5000, true};
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true)).place);
    const OverlayActions toggled = controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 0);
    REQUIRE(toggled.movable.has_value());
    CHECK(*toggled.movable);
    CHECK(controller.DragMode());

    const OverlayPlacement dragging = Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, true, 0, true));
    CHECK(dragging.showMain);
    CHECK_FALSE(dragging.place);
    CHECK(dragging.mainX == -500);
    CHECK(dragging.mainY == 5000);
}

TEST_CASE("overlay controller shows the g meter card only when it is separated") {
    SettingsState settings;
    settings.gMeterSeparate = true;
    OverlayController controller;

    CHECK(Placement(controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true)).showCard);

    settings.gMeterSeparate = false;
    CHECK_FALSE(Placement(controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true)).showCard);
}

TEST_CASE("the refresh throttle holds the 250 ms cadence and suppresses a throttled refresh") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    const OverlayActions first = controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, false);
    REQUIRE(first.placement.has_value());

    const OverlayActions throttled = controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 1100, false);
    CHECK_FALSE(throttled.placement.has_value());
    CHECK_FALSE(throttled.render.has_value());

    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1249, false).placement.has_value());
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1250, false).placement.has_value());
    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1499, false).placement.has_value());
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1499, true).placement.has_value());
}

TEST_CASE("an active refresh repaints the panel while an inactive refresh does not") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK_FALSE(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true).render.has_value());
    const OverlayActions live = controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, true);
    REQUIRE(live.render.has_value());
    CHECK_FALSE(live.render->gForce.available);
    CHECK_FALSE(live.render->dragMode);
}

TEST_CASE("a repaint menu effect renders the panel without relayout") {
    const SettingsState settings;
    OverlayController controller = LiveController();

    const OverlayActions actions =
        controller.ApplyMenuEffect(OverlayEffect::Repaint, DrivingSnapshot(), settings, ClientViewport(), false, 1000);
    REQUIRE(actions.render.has_value());
    CHECK_FALSE(actions.placement.has_value());
}

TEST_CASE("a menu effect renders only while the overlays are live and keeps the retitle request") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();

    const OverlayActions hiddenRepaint = OverlayController{}.ApplyMenuEffect(OverlayEffect::Repaint,
        TelemetrySnapshot{}, settings, viewport, false, 0);
    CHECK_FALSE(hiddenRepaint.render.has_value());

    const OverlayActions hiddenRetitle = OverlayController{}.ApplyMenuEffect(OverlayEffect::RetitleAndRepaint,
        TelemetrySnapshot{}, settings, viewport, false, 0);
    CHECK(hiddenRetitle.retitle);
    CHECK_FALSE(hiddenRetitle.render.has_value());

    const OverlayActions liveRetitle = LiveController().ApplyMenuEffect(OverlayEffect::RetitleAndRepaint,
        DrivingSnapshot(), settings, viewport, false, 0);
    CHECK(liveRetitle.retitle);
    REQUIRE(liveRetitle.render.has_value());
}

TEST_CASE("a relayout menu effect bypasses the refresh throttle and re-places the overlays") {
    SettingsState settings;
    settings.position = WindowPosition{300, 400, true};
    const GameViewport viewport = ClientViewport();
    OverlayController controller;
    REQUIRE(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, false)).place);

    const OverlayActions actions =
        controller.ApplyMenuEffect(OverlayEffect::Relayout, DrivingSnapshot(), settings, viewport, false, 1100);
    const OverlayPlacement placed = Placement(actions);
    CHECK(placed.place);
    CHECK(placed.showMain);
    CHECK(placed.mainX == 300);
    CHECK(placed.mainY == 400);
    REQUIRE(actions.render.has_value());
    CHECK_FALSE(actions.retitle);
    CHECK_FALSE(actions.raiseMenu);
}

TEST_CASE("a relayout menu effect on inactive overlays emits placement without a render") {
    SettingsState settings;
    settings.position = WindowPosition{300, 400, true};
    settings.showGMeter = true;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    const OverlayActions actions =
        controller.ApplyMenuEffect(OverlayEffect::Relayout, TelemetrySnapshot{}, settings, viewport, false, 1000);
    const OverlayPlacement placed = Placement(actions);
    CHECK_FALSE(placed.showMain);
    CHECK_FALSE(placed.place);
    CHECK_FALSE(actions.render.has_value());
}

TEST_CASE("a relayout and raise menu effect asks the host to raise the settings menu") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;
    REQUIRE(Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, false)).place);

    const OverlayActions actions = controller.ApplyMenuEffect(OverlayEffect::RelayoutAndRaise, DrivingSnapshot(),
        settings, viewport, false, 100);
    CHECK(actions.raiseMenu);
    CHECK_FALSE(actions.retitle);
    CHECK(Placement(actions).place);
    CHECK(actions.render.has_value());
}

TEST_CASE("a none menu effect emits no overlay instruction on a live controller") {
    const SettingsState settings;
    OverlayController controller = LiveController();

    const OverlayActions actions = controller.ApplyMenuEffect(OverlayEffect::None, DrivingSnapshot(), settings,
        ClientViewport(), false, 100);
    CHECK_FALSE(actions.render.has_value());
    CHECK_FALSE(actions.placement.has_value());
    CHECK_FALSE(actions.retitle);
    CHECK_FALSE(actions.raiseMenu);
    CHECK_FALSE(actions.movable.has_value());
    CHECK_FALSE(actions.persistPositions);
    CHECK(actions.glowTimer == TimerCommand::Unchanged);
    CHECK(actions.gMeterTimer == TimerCommand::Unchanged);
}

TEST_CASE("overlay controller defaults the overlays relative to the game viewport") {
    const SettingsState settings;
    OverlayController controller;
    const MainPanelRequest panels = BaseMainPanelRequest(TelemetrySnapshot{}, settings);

    const OverlayPlacement refresh = Placement(controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true));

    CHECK(refresh.place);
    CHECK(refresh.main.width == panels.MainSize().width);
    CHECK(refresh.main.height == panels.MainSize().height);
    CHECK(refresh.main.windowWidth == panels.MainSize().windowWidth);
    CHECK(refresh.main.windowHeight == panels.MainSize().windowHeight);
    CHECK(refresh.mainX == 412);
    CHECK(refresh.mainY == 498);
    CHECK(refresh.card.width == panels.CardSize().width);
    CHECK(refresh.cardX == 412 + kGCardLeft);
    CHECK(refresh.cardY == 498 - refresh.main.height - kCardGap);
}

TEST_CASE("overlay controller clamps a saved position that overflows both client axes") {
    SettingsState settings;
    settings.position = WindowPosition{5000, -900, true};
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    const OverlayPlacement refresh = Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true));

    CHECK(refresh.place);
    CHECK(refresh.mainX == viewport.left + viewport.width - refresh.main.width);
    CHECK(refresh.mainX != settings.position.x);
    CHECK(refresh.mainY == viewport.top);
    CHECK(refresh.mainY != settings.position.y);
    CHECK(refresh.cardX == viewport.left + viewport.width - refresh.card.width);
    CHECK(refresh.cardY == viewport.top);
}

TEST_CASE("overlay controller clamps saved placement inside the game client area") {
    SettingsState settings;
    settings.position = WindowPosition{300, 400, true};
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    const OverlayPlacement placed = Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true));
    CHECK(placed.mainX == 300);
    CHECK(placed.mainY == 400);

    settings.position = WindowPosition{-500, 5000, true};
    const OverlayPlacement clamped = Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, true));
    CHECK(clamped.mainX == viewport.left);
    CHECK(clamped.mainY == 746);
    CHECK(clamped.cardX == clamped.mainX + kGCardLeft);
    CHECK(clamped.cardY == clamped.mainY - clamped.main.height - kCardGap);

    GameViewport withoutClient = viewport;
    withoutClient.hasClient = false;
    const OverlayPlacement unplaced =
        Placement(controller.Refresh(DrivingSnapshot(), settings, withoutClient, false, 2000, true));
    CHECK(unplaced.showMain);
    CHECK_FALSE(unplaced.place);
    CHECK(unplaced.mainX == -500);
    CHECK(unplaced.mainY == 5000);
}

TEST_CASE("overlay controller clamps the separated g meter card inside the game client area") {
    SettingsState settings;
    settings.gMeterSeparate = true;
    settings.gMeterPosition = WindowPosition{5000, -900, true};
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    const OverlayPlacement refresh = Placement(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true));
    CHECK(refresh.showCard);
    CHECK(refresh.cardX == viewport.left + viewport.width - refresh.card.width);
    CHECK(refresh.cardY == viewport.top);
}

TEST_CASE("toggling drag mode emits placement, movability and persistence atomically") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;
    CHECK_FALSE(controller.DragMode());

    const OverlayActions entered = controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 0);
    const OverlayPlacement dragging = Placement(entered);
    CHECK(dragging.showMain);
    CHECK_FALSE(dragging.place);
    REQUIRE(entered.movable.has_value());
    CHECK(*entered.movable);
    CHECK(entered.persistPositions);
    CHECK(entered.gMeterTimer == TimerCommand::Start);
    REQUIRE(entered.render.has_value());
    CHECK(entered.render->dragMode);
    CHECK(controller.DragMode());

    controller.StepGMeter(DrivingSnapshot(), settings, 50);

    const OverlayActions left = controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 100);
    const OverlayPlacement placed = Placement(left);
    CHECK(placed.showMain);
    CHECK(placed.place);
    REQUIRE(left.movable.has_value());
    CHECK_FALSE(*left.movable);
    CHECK_FALSE(left.persistPositions);
    CHECK(left.gMeterTimer == TimerCommand::Unchanged);
    REQUIRE(left.render.has_value());
    CHECK_FALSE(left.render->dragMode);
    CHECK_FALSE(controller.DragMode());

    controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 200);
    controller.Shutdown();
    CHECK_FALSE(controller.DragMode());
    CHECK(controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 300).persistPositions);
}

TEST_CASE("shutdown persists positions only while drag mode is active and resets the overlay state") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;
    controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true);
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000).render.has_value());

    const OverlayActions idle = controller.Shutdown();
    CHECK_FALSE(idle.persistPositions);
    CHECK_FALSE(controller.CurrentGForce().available);
    CHECK_FALSE(Placement(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true)).showMain);
    CHECK_FALSE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1250).render.has_value());

    controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true);
    controller.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 0);
    const OverlayActions persisted = controller.Shutdown();
    CHECK(persisted.persistPositions);
    CHECK_FALSE(controller.DragMode());
    const OverlayActions afterShutdown = controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true);
    const OverlayPlacement placed = Placement(afterShutdown);
    CHECK(placed.place);
    CHECK(placed.showMain);
}

TEST_CASE("the g meter advances only while an overlay is live") {
    const SettingsState settings;
    OverlayController hidden;
    CHECK_FALSE(hidden.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000).render.has_value());
    CHECK_FALSE(hidden.CurrentGForce().available);

    OverlayController visible = LiveController();
    const OverlayActions shown =
        visible.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000);
    REQUIRE(shown.render.has_value());
    CHECK(shown.render->gForce.available);
    CHECK(visible.CurrentGForce().available);

    OverlayController dragging;
    dragging.ToggleDragMode(DrivingSnapshot(), settings, ClientViewport(), false, 0);
    const OverlayActions dragged =
        dragging.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000);
    CHECK(dragged.render.has_value());
    CHECK(dragging.CurrentGForce().available);
}

TEST_CASE("the g meter keeps smoothing while hidden without requesting a render") {
    SettingsState settings;
    settings.showGMeter = false;
    OverlayController controller;
    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);

    const OverlayActions first =
        controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000);
    CHECK_FALSE(first.render.has_value());
    const Vec2 applied = controller.CurrentGForce().bodyG;

    const OverlayActions advanced =
        controller.StepGMeter(AcceleratedSnapshot(Vec2{9.80665f, 0.0f}), settings, 1050);
    CHECK_FALSE(advanced.render.has_value());
    const Vec2 smoothed = controller.CurrentGForce().bodyG;
    CHECK(smoothed.z < applied.z);
    CHECK(smoothed.x > applied.x);
}

TEST_CASE("the g meter timer follows the live overlay state") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true).gMeterTimer ==
        TimerCommand::Unchanged);
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 250, true).gMeterTimer ==
        TimerCommand::Start);
    controller.StepGMeter(DrivingSnapshot(), settings, 300);
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 500, true).gMeterTimer ==
        TimerCommand::Unchanged);
    CHECK(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 750, true).gMeterTimer ==
        TimerCommand::Stop);

    OverlayController dragging;
    CHECK(dragging.ToggleDragMode(TelemetrySnapshot{}, settings, viewport, false, 0).gMeterTimer ==
        TimerCommand::Start);
    dragging.StepGMeter(TelemetrySnapshot{}, settings, 50);
    CHECK(dragging.ToggleDragMode(TelemetrySnapshot{}, settings, viewport, false, 100).gMeterTimer ==
        TimerCommand::Stop);
    CHECK(dragging.ToggleDragMode(TelemetrySnapshot{}, settings, viewport, false, 200).gMeterTimer ==
        TimerCommand::Start);

    OverlayController visible;
    CHECK(visible.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true).gMeterTimer == TimerCommand::Start);
    visible.StepGMeter(DrivingSnapshot(), settings, 50);
    CHECK(visible.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 100).gMeterTimer ==
        TimerCommand::Unchanged);
    CHECK(visible.ToggleDragMode(DrivingSnapshot(), settings, viewport, false, 200).gMeterTimer ==
        TimerCommand::Unchanged);

    CHECK(visible.Shutdown().gMeterTimer == TimerCommand::Stop);
    CHECK(visible.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, true).gMeterTimer == TimerCommand::Start);
    CHECK(visible.Shutdown().gMeterTimer == TimerCommand::Stop);
    CHECK(visible.Refresh(TelemetrySnapshot{}, settings, viewport, false, 2000, true).gMeterTimer ==
        TimerCommand::Unchanged);
}

TEST_CASE("a timer start is repeated until its animation or meter advances") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();

    OverlayController meter;
    REQUIRE(meter.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true).gMeterTimer == TimerCommand::Start);
    CHECK(meter.Refresh(DrivingSnapshot(), settings, viewport, false, 250, true).gMeterTimer == TimerCommand::Start);
    meter.StepGMeter(DrivingSnapshot(), settings, 300);
    CHECK(meter.Refresh(DrivingSnapshot(), settings, viewport, false, 500, true).gMeterTimer == TimerCommand::Unchanged);

    OverlayController glow;
    REQUIRE(glow.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    CHECK(glow.WakeGlow(LowBeamSnapshot(), 16).glowTimer == TimerCommand::Start);
    glow.StepGlow(LowBeamSnapshot(), settings, 32);
    CHECK(glow.WakeGlow(LowBeamSnapshot(), 32).glowTimer == TimerCommand::Unchanged);
}

TEST_CASE("the g meter reading converges on the applied acceleration") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    CHECK_FALSE(controller.CurrentGForce().available);

    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000).render.has_value());
    const GForceReading applied = controller.CurrentGForce();
    REQUIRE(applied.available);
    CHECK(applied.bodyG.z == doctest::Approx(1.0f));
    CHECK(applied.magnitude == doctest::Approx(1.0));

    long long now = 1000;
    double previous = applied.magnitude;
    for (int step = 0; step < 8; ++step) {
        now += 50;
        controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 4.903325f}), settings, now);
        const double magnitude = controller.CurrentGForce().magnitude;
        CHECK(magnitude < previous);
        CHECK(magnitude > 0.5);
        previous = magnitude;
    }
    CHECK(previous < 0.55);
}

TEST_CASE("the g meter holds its peak and then decays it across the wall clock") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    long long now = 1000;
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, now).render.has_value());
    REQUIRE(controller.CurrentGForce().peak == doctest::Approx(1.0));

    now += 600;
    controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 0.0f}), settings, now);
    CHECK(controller.CurrentGForce().peak == doctest::Approx(1.0));
    CHECK(controller.CurrentGForce().magnitude < 1.0);

    now += 4500;
    controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 0.0f}), settings, now);
    const GForceReading afterHold = controller.CurrentGForce();
    CHECK(afterHold.peak < 1.0);
    CHECK(afterHold.peak > afterHold.magnitude);

    now += 500;
    controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 0.0f}), settings, now);
    const GForceReading decaying = controller.CurrentGForce();
    CHECK(decaying.peak < afterHold.peak);
    CHECK(decaying.peak >= decaying.magnitude);
}

TEST_CASE("the g meter trail retains the most recent samples and drops the oldest") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    constexpr int kExtraSamples = 20;
    constexpr float kSampleG = 9.80665f;
    constexpr int captures = kGTrailLength + kExtraSamples;
    for (int sample = 1; sample <= captures; ++sample) {
        CAPTURE(sample);
        REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{sample * kSampleG, 0.0f}), settings, 1000)
            .render.has_value());
    }

    const GForceReading reading = controller.CurrentGForce();
    REQUIRE(reading.trail.size() == static_cast<size_t>(kGTrailLength));
    CHECK(reading.trail.back().x == doctest::Approx(static_cast<float>(captures)));
    constexpr int oldestRetained = captures - kGTrailLength + 1;
    CHECK(reading.trail.front().x == doctest::Approx(static_cast<float>(oldestRetained)));
    for (size_t index = 1; index < reading.trail.size(); ++index) {
        CAPTURE(index);
        CHECK(reading.trail[index].x > reading.trail[index - 1].x);
    }
}

TEST_CASE("the g meter pipeline damps cruise jitter and still follows a hard brake") {
    const SettingsState settings;
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    OverlayController controller = LiveController();

    constexpr scs_timestamp_t kGameFrameMicros = 3000;
    constexpr long long kMeterStepMs = 33;
    constexpr int kCruiseSteps = 120;
    constexpr int kObservedSteps = 40;
    constexpr double kCruiseSpeed = 22.0;
    constexpr double kCruiseDeceleration = 0.2 * kGravity;
    constexpr double kBrakeDeceleration = 0.9 * kGravity;
    constexpr double kJitterHz = 5.0;
    constexpr double kJitterVelocity = 0.015;
    constexpr int kBrakeEarlySteps = 4;
    constexpr int kBrakeSettleSteps = 16;
    constexpr double kFrameSeconds = static_cast<double>(kGameFrameMicros) / 1000000.0;
    constexpr double kMeterStepSeconds = static_cast<double>(kMeterStepMs) / 1000.0;
    constexpr int kGameFramesPerMeterStep = static_cast<int>(kMeterStepSeconds / kFrameSeconds);
    constexpr double kCruiseG = kCruiseDeceleration / kGravity;
    constexpr double kBrakeG = kBrakeDeceleration / kGravity;
    constexpr size_t kMinimumTrailSamples = static_cast<size_t>(1.0 / kMeterStepSeconds);
    const double turnsToRadians = 2.0 * std::acos(-1.0);
    const double jitterAngularRate = turnsToRadians * kJitterHz;
    const double commandedRipple = jitterAngularRate * kJitterVelocity / kGravity;
    const double dampingCeiling = 0.6 * commandedRipple;

    scs_timestamp_t physics = 1000000;
    long long now = 1000;
    double simSeconds = 0.0;
    double speed = kCruiseSpeed;
    auto driveMeterStep = [&](double deceleration) {
        for (int frame = 0; frame < kGameFramesPerMeterStep; ++frame) {
            physics += kGameFrameMicros;
            simSeconds += kFrameSeconds;
            speed -= deceleration * kFrameSeconds;
            const double velocity = speed + kJitterVelocity * std::sin(jitterAngularRate * simSeconds);
            DriveFrame(fake, MotionStep{}.At(physics).Moving(0.0f, 0.0f, static_cast<float>(-velocity)));
        }
        now += kMeterStepMs;
        controller.StepGMeter(telemetry.Read(), settings, now);
    };

    double widest = 0.0;
    double total = 0.0;
    for (int step = 0; step < kCruiseSteps + kObservedSteps; ++step) {
        driveMeterStep(kCruiseDeceleration);
        if (step < kCruiseSteps) continue;
        const double shown = controller.CurrentGForce().magnitude;
        widest = std::max(widest, std::abs(shown - kCruiseG));
        total += shown;
    }
    CAPTURE(widest);
    CAPTURE(dampingCeiling);
    CHECK(widest < dampingCeiling);
    CHECK(total / static_cast<double>(kObservedSteps) == doctest::Approx(kCruiseG).epsilon(0.05));

    for (int step = 0; step < kBrakeSettleSteps; ++step) {
        driveMeterStep(kBrakeDeceleration);
        if (step + 1 == kBrakeEarlySteps) {
            const double early = controller.CurrentGForce().magnitude;
            CAPTURE(early);
            CHECK(early > kCruiseG + 0.5 * (kBrakeG - kCruiseG));
        }
    }
    const double settled = controller.CurrentGForce().magnitude;
    CAPTURE(settled);
    CAPTURE(kBrakeG);
    CHECK(settled > kCruiseG + 0.75 * (kBrakeG - kCruiseG));
    CHECK(settled < kBrakeG + 0.15 * (kBrakeG - kCruiseG));
    CHECK(controller.CurrentGForce().trail.size() >= kMinimumTrailSamples);
}

TEST_CASE("the g meter clears its reading when acceleration is absent") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{9.80665f, 0.0f}), settings, 1000).render.has_value());
    REQUIRE(controller.CurrentGForce().available);
    REQUIRE_FALSE(controller.CurrentGForce().trail.empty());

    controller.StepGMeter(AcceleratedSnapshot(std::nullopt), settings, 1050);

    const GForceReading cleared = controller.CurrentGForce();
    CHECK_FALSE(cleared.available);
    CHECK(cleared.trail.empty());
    CHECK(cleared.magnitude == doctest::Approx(0.0));
    CHECK(cleared.peak == doctest::Approx(0.0));
}

TEST_CASE("the g meter damps a steady oscillation around a cruising reading") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    constexpr double kCentre = 0.4;
    constexpr double kRipple = 0.08;
    constexpr double kRippleHz = 4.0;
    constexpr int kSettleSteps = 60;
    constexpr int kObservedSteps = 30;
    constexpr long long kStepMs = 33;

    long long now = 1000;
    double widest = 0.0;
    double total = 0.0;
    for (int step = 0; step < kSettleSteps + kObservedSteps; ++step) {
        now += kStepMs;
        const double seconds = (static_cast<double>(step) + 1.0) * static_cast<double>(kStepMs) / 1000.0;
        const double raw = kCentre + kRipple * std::sin(2.0 * std::acos(-1.0) * kRippleHz * seconds);
        controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(raw * kGravity)}), settings, now);
        if (step < kSettleSteps) continue;
        const double shown = controller.CurrentGForce().magnitude;
        widest = std::max(widest, std::abs(shown - kCentre));
        total += shown;
    }
    CHECK(widest < kRipple * 0.5);
    CHECK(total / static_cast<double>(kObservedSteps) == doctest::Approx(kCentre).epsilon(0.05));
}

TEST_CASE("the g meter adapts faster to a large step than to a slow drift") {
    const SettingsState settings;
    constexpr long long kStepMs = 33;
    constexpr int kSteps = 6;

    OverlayController abrupt = LiveController();
    OverlayController drifting = LiveController();
    long long now = 1000;
    double drift = 0.0;
    for (int step = 0; step < kSteps; ++step) {
        now += kStepMs;
        abrupt.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(kGravity)}), settings, now);
        drift += 0.02;
        drifting.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(drift * kGravity)}), settings, now);
    }
    const double abruptProgress = abrupt.CurrentGForce().magnitude / 1.0;
    const double driftProgress = drifting.CurrentGForce().magnitude / drift;
    CHECK(abruptProgress > 0.9);
    CHECK(driftProgress < 0.75);
    CHECK(abruptProgress > driftProgress + 0.2);
}

TEST_CASE("a diagonal g load converges on the commanded vector magnitude") {
    const SettingsState settings;
    constexpr long long kStepMs = 33;
    constexpr int kSettleSteps = 20;
    constexpr double kLoad = 0.8;
    const double component = kLoad / std::sqrt(2.0);

    OverlayController diagonal = LiveController();
    long long now = 1000;
    GForceReading across;
    for (int step = 0; step < kSettleSteps; ++step) {
        now += kStepMs;
        diagonal.StepGMeter(
            AcceleratedSnapshot(Vec2{static_cast<float>(component * kGravity), static_cast<float>(component * kGravity)}), settings, now);
        CAPTURE(step);
        across = diagonal.CurrentGForce();
        CHECK(across.bodyG.x == doctest::Approx(across.bodyG.z).epsilon(0.0001));
        CHECK(across.magnitude <= kLoad + 0.01);
    }
    CHECK(across.magnitude == doctest::Approx(kLoad).epsilon(0.02));
    CHECK(across.bodyG.x == doctest::Approx(component).epsilon(0.02));
}

TEST_CASE("the g meter passes readings straight through when no wall clock elapses") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(0.25 * kGravity)}), settings, 1000);

    controller.StepGMeter(AcceleratedSnapshot(Vec2{static_cast<float>(0.9 * kGravity), static_cast<float>(-0.6 * kGravity)}), settings, 1000);

    const GForceReading reading = controller.CurrentGForce();
    CHECK(reading.bodyG.x == doctest::Approx(0.9f));
    CHECK(reading.bodyG.z == doctest::Approx(-0.6f));
}

TEST_CASE("the g meter clamps a long wall clock step to half a second") {
    const SettingsState settings;
    OverlayController capped = LiveController();
    OverlayController stretched = LiveController();
    capped.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(0.1 * kGravity)}), settings, 1000);
    stretched.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(0.1 * kGravity)}), settings, 1000);

    capped.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(0.9 * kGravity)}), settings, 1500);
    stretched.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(0.9 * kGravity)}), settings, 6000);

    const GForceReading halfSecond = capped.CurrentGForce();
    const GForceReading fiveSeconds = stretched.CurrentGForce();
    CHECK(fiveSeconds.bodyG.z == doctest::Approx(halfSecond.bodyG.z).epsilon(0.0001));
    CHECK(halfSecond.bodyG.z < 0.9f);
    CHECK(halfSecond.bodyG.z > 0.1f);
}

TEST_CASE("the g meter initializes directly on the first reading after a gap") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(kGravity)}), settings, 1000)
        .render.has_value());
    controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, static_cast<float>(kGravity)}), settings, 1030);
    controller.StepGMeter(AcceleratedSnapshot(std::nullopt), settings, 1060);

    controller.StepGMeter(
        AcceleratedSnapshot(Vec2{static_cast<float>(0.6 * kGravity), static_cast<float>(-0.35 * kGravity)}),
        settings, 1090);

    const GForceReading restarted = controller.CurrentGForce();
    REQUIRE(restarted.available);
    CHECK(restarted.bodyG.x == doctest::Approx(0.6f).epsilon(0.0001));
    CHECK(restarted.bodyG.z == doctest::Approx(-0.35f).epsilon(0.0001));
    CHECK(restarted.trail.size() == 1);
}

TEST_CASE("the glow timer starts when the target light state differs and stops once settled") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.Refresh(LowBeamSnapshot(), settings, viewport, false, 1000, true).glowTimer == TimerCommand::Start);
    CHECK(controller.StepGlow(LowBeamSnapshot(), settings, 1016).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.Refresh(LowBeamSnapshot(), settings, viewport, false, 1016, true).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.WakeGlow(LowBeamSnapshot(), 1016).glowTimer == TimerCommand::Unchanged);

    long long settled = 1016;
    SettleGlow(controller, LowBeamSnapshot(), settings, settled);
    CHECK(controller.Refresh(LowBeamSnapshot(), settings, viewport, false, settled, true).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.Refresh(HighBeamSnapshot(), settings, viewport, false, settled, true).glowTimer == TimerCommand::Start);
}

TEST_CASE("waking the glow starts the timer only while it is idle and the target differs") {
    const SettingsState settings;
    OverlayController controller = LiveController();

    CHECK(controller.WakeGlow(TelemetrySnapshot{}, 0).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.WakeGlow(HighBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    REQUIRE(RenderedGlow(controller.StepGlow(HighBeamSnapshot(), settings, 16)).blue > 0.0);
    CHECK(controller.WakeGlow(HighBeamSnapshot(), 16).glowTimer == TimerCommand::Unchanged);

    long long settled = 0;
    SettleGlow(controller, HighBeamSnapshot(), settings, settled);
    CHECK(controller.WakeGlow(HighBeamSnapshot(), settled).glowTimer == TimerCommand::Unchanged);
    CHECK(controller.WakeGlow(LowBeamSnapshot(), settled).glowTimer == TimerCommand::Start);
}

TEST_CASE("the panel glow lights only the strongest lamp") {
    const SettingsState settings;
    OverlayController controller = LiveController();

    TelemetrySnapshot parking;
    parking.parkingLights = true;
    REQUIRE(controller.WakeGlow(parking, 0).glowTimer == TimerCommand::Start);
    long long now = 0;
    const GlowLevels parkingLevels = SettleGlow(controller, parking, settings, now);
    CHECK(parkingLevels.Active());
    CHECK(parkingLevels.white > 0.0);
    CHECK(parkingLevels.white < 1.0);
    CHECK(parkingLevels.blue == doctest::Approx(0.0));

    TelemetrySnapshot lowBeam = parking;
    lowBeam.lowBeam = true;
    REQUIRE(controller.WakeGlow(lowBeam, now).glowTimer == TimerCommand::Start);
    const GlowLevels lowBeamLevels = SettleGlow(controller, lowBeam, settings, now);
    CHECK(lowBeamLevels.white > parkingLevels.white);
    CHECK(lowBeamLevels.blue == doctest::Approx(0.0));

    TelemetrySnapshot highBeam = lowBeam;
    highBeam.highBeam = true;
    REQUIRE(controller.WakeGlow(highBeam, now).glowTimer == TimerCommand::Start);
    const GlowLevels highBeamLevels = SettleGlow(controller, highBeam, settings, now);
    CHECK(highBeamLevels.Active());
    CHECK(highBeamLevels.white == doctest::Approx(0.0));
    CHECK(highBeamLevels.blue > 0.0);
}

TEST_CASE("the panel glow follows each blinker edge independently") {
    const SettingsState settings;
    OverlayController controller = LiveController();

    TelemetrySnapshot left;
    left.leftBlinker = true;
    REQUIRE(controller.WakeGlow(left, 0).glowTimer == TimerCommand::Start);
    long long leftSettled = 0;
    const GlowLevels leftLevels = SettleGlow(controller, left, settings, leftSettled);
    CHECK(leftLevels.left == doctest::Approx(1.0));
    CHECK(leftLevels.right == doctest::Approx(0.0));

    TelemetrySnapshot right;
    right.rightBlinker = true;
    long long rightSettled = leftSettled + 16;
    REQUIRE(controller.WakeGlow(right, leftSettled).glowTimer == TimerCommand::Start);
    const GlowLevels switching = RenderedGlow(controller.StepGlow(right, settings, rightSettled));
    CHECK(switching.left > 0.0);
    CHECK(switching.left < 1.0);
    CHECK(switching.right > 0.0);
    CHECK(switching.right < 1.0);

    const GlowLevels rightLevels = SettleGlow(controller, right, settings, rightSettled);
    CHECK(rightSettled > leftSettled);
    CHECK(rightLevels.right == doctest::Approx(1.0));
    CHECK(rightLevels.left == doctest::Approx(0.0));
}

TEST_CASE("the panel glow advances at most one frame per step") {
    const SettingsState settings;
    OverlayController settled = LiveController();
    REQUIRE(settled.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    long long settledAt = 0;
    const GlowLevels targetLevels = SettleGlow(settled, LowBeamSnapshot(), settings, settledAt);
    REQUIRE(targetLevels.white > 0.0);

    OverlayController controller = LiveController();
    REQUIRE(controller.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    const OverlayActions jumped = controller.StepGlow(LowBeamSnapshot(), settings, 5000);
    CHECK(jumped.glowTimer == TimerCommand::Unchanged);
    const double partial = RenderedGlow(jumped).white;
    CHECK(partial > 0.0);
    CHECK(partial < targetLevels.white);

    CHECK(RenderedGlow(controller.StepGlow(LowBeamSnapshot(), settings, 3000)).white == doctest::Approx(partial));
}

TEST_CASE("glow steps render only while the overlays are live and report the stop when settled") {
    const SettingsState settings;
    OverlayController controller;
    REQUIRE(controller.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);

    bool stopped = false;
    for (long long step = 0; step < 200 && !stopped; ++step) {
        const OverlayActions actions = controller.StepGlow(LowBeamSnapshot(), settings, (step + 1) * 16);
        CAPTURE(step);
        CHECK_FALSE(actions.render.has_value());
        stopped = actions.glowTimer == TimerCommand::Stop;
    }
    CHECK(stopped);
}

TEST_CASE("overlay controller shutdown clears drag mode, the g meter and the glow") {
    const SettingsState settings;
    OverlayController controller;
    controller.ToggleDragMode(DrivingSnapshot(), settings, ClientViewport(), false, 0);
    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 1000).render.has_value());
    REQUIRE(controller.WakeGlow(LowBeamSnapshot(), 1000).glowTimer == TimerCommand::Start);
    REQUIRE(controller.StepGlow(LowBeamSnapshot(), settings, 1016).glowTimer == TimerCommand::Unchanged);

    controller.Shutdown();

    CHECK_FALSE(controller.DragMode());
    CHECK_FALSE(controller.CurrentGForce().available);
    CHECK_FALSE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 9.80665f}), settings, 2000).render.has_value());
    const OverlayActions afterReset = controller.StepGlow(LowBeamSnapshot(), settings, 2000);
    CHECK_FALSE(afterReset.render.has_value());
    CHECK(afterReset.glowTimer == TimerCommand::Unchanged);
    CHECK(controller.Refresh(LowBeamSnapshot(), settings, ClientViewport(), false, 0, true).glowTimer == TimerCommand::Start);
}

TEST_CASE("shutdown stops the glow timer only while the glow is advancing") {
    const SettingsState settings;
    OverlayController advancing = LiveController();
    REQUIRE(advancing.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    REQUIRE(advancing.StepGlow(LowBeamSnapshot(), settings, 16).glowTimer == TimerCommand::Unchanged);
    CHECK(advancing.Shutdown().glowTimer == TimerCommand::Stop);

    OverlayController settled = LiveController();
    REQUIRE(settled.WakeGlow(LowBeamSnapshot(), 0).glowTimer == TimerCommand::Start);
    long long now = 0;
    SettleGlow(settled, LowBeamSnapshot(), settings, now);
    CHECK(settled.Shutdown().glowTimer == TimerCommand::Unchanged);
}

TEST_CASE("overlay controller builds the main panel request from its own state") {
    SettingsState settings;
    settings.lightTheme = true;
    settings.gMeterSeparate = true;
    settings.useMph = true;
    settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    settings.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    settings.language = 2;
    OverlayController controller;
    controller.ToggleDragMode(DrivingSnapshot(), settings, ClientViewport(), false, 0);
    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);
    REQUIRE(controller.StepGMeter(AcceleratedSnapshot(Vec2{0.0f, 4.903325f}), settings, 1000).render.has_value());

    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.speedLimitMps = 30.0f;
    snapshot.effectiveThrottle = 0.62f;
    snapshot.effectiveBrake = 0.18f;
    const OverlayActions repaint =
        controller.ApplyMenuEffect(OverlayEffect::Repaint, snapshot, settings, ClientViewport(), false, 1100);
    REQUIRE(repaint.render.has_value());
    const MainPanelRequest& request = *repaint.render;

    CHECK(request.dragMode);
    CHECK(request.speedLimitMps == std::optional<float>{30.0f});
    CHECK(request.gForce.available);
    CHECK(request.gForce.bodyG.z == doctest::Approx(0.5f));
    CHECK(request.pedals.throttle == std::optional<float>{0.62f});
    CHECK(request.pedals.brake == std::optional<float>{0.18f});
}

TEST_CASE("overlay controller propagates pedal inputs independently of g force availability") {
    const SettingsState settings;
    OverlayController controller = LiveController();
    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.effectiveThrottle = 0.4f;
    snapshot.effectiveBrake = std::nullopt;

    const OverlayActions repaint =
        controller.ApplyMenuEffect(OverlayEffect::Repaint, snapshot, settings, ClientViewport(), false, 0);
    REQUIRE(repaint.render.has_value());
    const MainPanelRequest& request = *repaint.render;
    CHECK_FALSE(request.gForce.available);
    CHECK(request.pedals.throttle == std::optional<float>{0.4f});
    CHECK_FALSE(request.pedals.brake.has_value());
}

TEST_CASE("the base main panel request carries the overlay settings and live snapshot values") {
    SettingsState settings;
    settings.lightTheme = true;
    settings.gMeterSeparate = true;
    settings.showGMeter = false;
    settings.useMph = true;
    settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    settings.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    settings.language = kLanguageCount + 3;

    TelemetrySnapshot snapshot;
    snapshot.speedLimitMps = 25.0f;
    snapshot.effectiveThrottle = 0.35f;
    snapshot.effectiveBrake = 0.15f;
    const MainPanelRequest request = BaseMainPanelRequest(snapshot, settings);

    CHECK(request.lightTheme);
    CHECK(request.gMeterSeparate);
    CHECK_FALSE(request.showGMeter);
    CHECK(request.useMph);
    CHECK(request.accelerationUnit == AccelerationUnit::MetersPerSecondSquared);
    CHECK(request.gMeterDisplayMode == GMeterDisplayMode::Detailed);
    CHECK(request.language == kLanguageCount - 1);
    CHECK_FALSE(request.dragMode);
    CHECK_FALSE(request.gForce.available);
    CHECK(request.speedLimitMps == std::optional<float>{25.0f});
    CHECK_FALSE(request.glow.Active());
    CHECK(request.pedals.throttle == std::optional<float>{0.35f});
    CHECK(request.pedals.brake == std::optional<float>{0.15f});
}

TEST_CASE("detailed mode renders dual independent pedal cursors on the LON bar") {
    MainPanelCompositor compositor{PanelTextures{}};
    for (const bool light : {false, true}) {
        MainPanelRequest probe;
        probe.lightTheme = light;
        probe.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        probe.gForce.available = true;
        const PanelFrames unfilled = compositor.Render(probe);
        const PanelRegion column = GMeterColumn(unfilled.main);
        const PixelSnapshot unfilledPixels(unfilled.main);
        probe.gForce.bodyG = Vec2{0.0f, -0.5f};
        const PanelFrames filled = compositor.Render(probe);
        const std::vector<RowBand> bands = FilledBands(unfilledPixels, filled.main, BarSearch(filled.main));
        REQUIRE(bands.size() == 1);
        const RowBand longitudinalBand = bands.front();
        const PanelRegion longitudinalRows{column.left, longitudinalBand.top, column.right,
            longitudinalBand.bottom};

        MainPanelRequest request;
        request.lightTheme = light;
        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        const PanelFrames quiet = compositor.Render(request);
        CHECK(InkBounds(quiet.main, longitudinalRows, IsBrakeInk).Empty());
        CHECK(InkBounds(quiet.main, longitudinalRows, IsThrottleInk).Empty());

        request.pedals = PedalInput{0.005f, 0.004f};
        const PanelFrames deadzone = compositor.Render(request);
        CHECK(InkBounds(deadzone.main, longitudinalRows, IsBrakeInk).Empty());
        CHECK(InkBounds(deadzone.main, longitudinalRows, IsThrottleInk).Empty());

        request.pedals = PedalInput{0.0f, 0.7f};
        const PanelFrames brakeOnly = compositor.Render(request);
        const PixelBounds brakeOnlyBrake = InkBounds(brakeOnly.main, longitudinalRows, IsBrakeInk);
        const PixelBounds brakeOnlyThrottle = InkBounds(brakeOnly.main, longitudinalRows, IsThrottleInk);

        request.pedals = PedalInput{0.8f, 0.0f};
        const PanelFrames throttleOnly = compositor.Render(request);
        const PixelBounds throttleOnlyBrake = InkBounds(throttleOnly.main, longitudinalRows, IsBrakeInk);
        const PixelBounds throttleOnlyThrottle = InkBounds(throttleOnly.main, longitudinalRows, IsThrottleInk);

        request.pedals = PedalInput{0.8f, 0.9f};
        const PanelFrames both = compositor.Render(request);
        const PixelBounds bothBrake = InkBounds(both.main, longitudinalRows, IsBrakeInk);
        const PixelBounds bothThrottle = InkBounds(both.main, longitudinalRows, IsThrottleInk);

        request.pedals = PedalInput{0.2f, 0.0f};
        const PixelBounds gentleThrottle =
            InkBounds(compositor.Render(request).main, longitudinalRows, IsThrottleInk);

        REQUIRE_FALSE(brakeOnlyBrake.Empty());
        CHECK(brakeOnlyThrottle.Empty());
        REQUIRE_FALSE(throttleOnlyThrottle.Empty());
        CHECK(throttleOnlyBrake.Empty());
        REQUIRE_FALSE(bothBrake.Empty());
        REQUIRE_FALSE(bothThrottle.Empty());
        CHECK(bothBrake.left < bothThrottle.left);
        CHECK(bothBrake.right < brakeOnlyBrake.left);
        CHECK(gentleThrottle.right < throttleOnlyThrottle.left);
        CHECK(throttleOnlyThrottle.left == bothThrottle.left);
        CHECK(throttleOnlyThrottle.right == bothThrottle.right);
    }

    MainPanelCompositor cardCompositor{PanelTextures{}};
    MainPanelRequest cardRequest;
    cardRequest.lightTheme = true;
    cardRequest.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    cardRequest.gMeterSeparate = true;
    cardRequest.gForce.available = true;
    const PanelFrames cardUnfilled = cardCompositor.Render(cardRequest);
    const PixelSnapshot cardUnfilledPixels(cardUnfilled.gCard);
    cardRequest.gForce.bodyG = Vec2{0.0f, -0.5f};
    const PanelFrames cardFilled = cardCompositor.Render(cardRequest);
    const std::vector<RowBand> cardBands =
        FilledBands(cardUnfilledPixels, cardFilled.gCard, BarSearch(cardFilled.gCard));
    REQUIRE(cardBands.size() == 1);
    const PanelRegion cardColumn = GMeterColumn(cardFilled.gCard);
    const PanelRegion cardRows{cardColumn.left, cardBands.front().top, cardColumn.right,
        cardBands.front().bottom};

    cardRequest.gForce.available = false;
    cardRequest.gForce.bodyG = Vec2{0.0f, 0.0f};
    const PanelFrames quietCard = cardCompositor.Render(cardRequest);
    REQUIRE(quietCard.gCard.Updated());
    cardRequest.pedals = PedalInput{0.5f, 0.5f};
    const PanelFrames cursoredCard = cardCompositor.Render(cardRequest);
    CHECK_FALSE(cursoredCard.main.Updated());
    CHECK(cursoredCard.gCard.Updated());
    const PixelBounds cardBrake = InkBounds(cursoredCard.gCard, cardRows, IsBrakeInk);
    const PixelBounds cardThrottle = InkBounds(cursoredCard.gCard, cardRows, IsThrottleInk);
    REQUIRE_FALSE(cardBrake.Empty());
    REQUIRE_FALSE(cardThrottle.Empty());
    CHECK(cardBrake.right < cardThrottle.left);

    for (const GMeterDisplayMode mode : {GMeterDisplayMode::Classic, GMeterDisplayMode::Compact}) {
        MainPanelCompositor modeCompositor{PanelTextures{}};
        MainPanelRequest modeRequest;
        modeRequest.gMeterDisplayMode = mode;
        const PanelFrames first = modeCompositor.Render(modeRequest);
        REQUIRE(first.main.Updated());
        modeRequest.pedals = PedalInput{0.8f, 0.4f};
        const PanelFrames second = modeCompositor.Render(modeRequest);
        CHECK_FALSE(second.main.Updated());
    }
}
