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
#include <cstdint>
#include <optional>
#include <string>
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
    if (!entry || !entry->callback) return;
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

struct LampObserver {
    int calls = 0;
    bool readInsideCallback = false;
    TelemetrySnapshot observedInsideCallback;
    Telemetry* telemetry = nullptr;

    void operator()() {
        ++calls;
        if (!telemetry) return;
        observedInsideCallback = telemetry->Read();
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
    if (!entry || !entry->callback) return;
    entry->callback(entry->event, eventInfo, entry->context);
}

void DriveFrame(const FakeScsApi& fake, const MotionStep& step) {
    scs_telemetry_frame_start_t start{};
    start.flags = step.timerRestart ? SCS_TELEMETRY_FRAME_START_FLAG_timer_restart : 0;
    start.paused_simulation_time = step.physicsMicroseconds;
    PublishEvent(fake, SCS_TELEMETRY_EVENT_frame_start, &start);
    const ChannelCall* velocity = fake.FindChannel("truck.local.velocity.linear");
    const ChannelCall* placement = fake.FindChannel("truck.world.placement");
    if (velocity) {
        const scs_value_t value = step.mistypedVelocity ? U32Value(70)
            : FVectorValue(step.velocityX, step.velocityY, step.velocityZ);
        Publish(*velocity, step.hasVelocity ? &value : nullptr);
    }
    if (placement) {
        const scs_value_t value = DPlacementValue(step.heading, step.pitch, step.roll);
        Publish(*placement, step.hasOrientation ? &value : nullptr);
    }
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
    MainPanelCompositor compositor;
    MainPanelRequest request;

    const PanelFrames combined = compositor.Render(request);
    CHECK(combined.main.Active());
    CHECK_FALSE(combined.gCard.Active());
    CHECK(combined.main.PanelWidth() == 188);
    CHECK(combined.main.PanelHeight() == 104);
    CHECK(combined.main.WindowWidth() == 216);
    CHECK(combined.main.WindowHeight() == 132);
    CHECK(combined.main.Pixels() != nullptr);
    CHECK(combined.main.Dc() != nullptr);
    CHECK_FALSE(combined.gCard.Updated());

    request.gMeterSeparate = true;
    const PanelFrames separated = compositor.Render(request);
    CHECK(separated.main.Active());
    CHECK(separated.main.PanelWidth() == 72);
    CHECK(separated.gCard.Active());
    CHECK(separated.gCard.PanelWidth() == 114);
    CHECK(separated.gCard.PanelHeight() == 104);
    CHECK(separated.gCard.WindowWidth() == 142);
    CHECK(separated.gCard.WindowHeight() == 132);
    CHECK(separated.gCard.Pixels() != nullptr);
    CHECK(separated.gCard.Dc() != nullptr);

    request.gMeterSeparate = false;
    request.showGMeter = false;
    const PanelFrames hidden = compositor.Render(request);
    CHECK(hidden.main.Active());
    CHECK(hidden.main.PanelWidth() == 72);
    CHECK_FALSE(hidden.gCard.Active());
    CHECK_FALSE(hidden.gCard.Updated());

    request.showGMeter = true;
    request.gMeterDisplayMode = GMeterDisplayMode::Compact;
    const PanelFrames compact = compositor.Render(request);
    CHECK(compact.main.PanelWidth() > hidden.main.PanelWidth());

    request.gMeterSeparate = true;
    request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    const PanelFrames detailed = compositor.Render(request);
    CHECK(detailed.gCard.Active());
    CHECK(detailed.main.PanelWidth() == separated.main.PanelWidth());
    CHECK(detailed.gCard.PanelWidth() > separated.gCard.PanelWidth());
}

namespace {

bool IsPremultiplied(const SurfaceFrame& frame) {
    if (!frame.Pixels()) return false;
    for (int y = 0; y < frame.WindowHeight(); ++y) {
        for (int x = 0; x < frame.WindowWidth(); ++x) {
            const uint32_t p = frame.Pixels()[static_cast<size_t>(y) * frame.WindowWidth() + x];
            const uint32_t a = p >> 24;
            if (((p >> 16) & 255) > a || ((p >> 8) & 255) > a || (p & 255) > a) return false;
        }
    }
    return true;
}

constexpr size_t PixelIndex(int x, int y, int width) {
    return static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x);
}

uint32_t WindowPixel(const SurfaceFrame& frame, int x, int y) {
    return frame.Pixels()[PixelIndex(x, y, frame.WindowWidth())];
}

struct MarginCounts {
    int visible = 0;
    int tinted = 0;
};

MarginCounts CountMarginPixels(const SurfaceFrame& frame, int margin) {
    MarginCounts counts;
    for (int y = 0; y < frame.WindowHeight(); ++y) {
        for (int x = 0; x < frame.WindowWidth(); ++x) {
            const bool outside = x < margin || y < margin ||
                x >= margin + frame.PanelWidth() || y >= margin + frame.PanelHeight();
            if (!outside) continue;
            const uint32_t p = WindowPixel(frame, x, y);
            const int alpha = static_cast<int>(p >> 24);
            if (alpha > 0) ++counts.visible;
            if (alpha > 0 && static_cast<int>((p >> 16) & 255) > static_cast<int>(p & 255) + 20) ++counts.tinted;
        }
    }
    return counts;
}

int RegionVisiblePixels(const SurfaceFrame& frame, int left, int top, int right, int bottom, int& widest) {
    int visible = 0;
    for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
            const int alpha = static_cast<int>(WindowPixel(frame, x, y) >> 24);
            if (alpha > 0) ++visible;
            widest = std::max(widest, alpha);
        }
    }
    return visible;
}

std::vector<uint32_t> CaptureSurfacePixels(const SurfaceFrame& frame) {
    return std::vector<uint32_t>(frame.Pixels(),
        frame.Pixels() + static_cast<size_t>(frame.WindowWidth()) * frame.WindowHeight());
}

bool RegionsEqual(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b,
    int width, int left, int top, int right, int bottom) {
    for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
            const size_t idx = PixelIndex(14 + x, 14 + y, width);
            if (a[idx] != b[idx]) return false;
        }
    }
    return true;
}

constexpr bool IsCyanPixel(uint32_t p) {
    const int r = static_cast<int>((p >> 16) & 255);
    const int g = static_cast<int>((p >> 8) & 255);
    const int b = static_cast<int>(p & 255);
    return b > r + 25 && g > r + 15;
}

constexpr bool IsPurplePixel(uint32_t p) {
    const int g = static_cast<int>((p >> 8) & 255);
    const int b = static_cast<int>(p & 255);
    return b > g + 25;
}

bool RegionHasPixel(const std::vector<uint32_t>& pixels, int width,
    int left, int top, int right, int bottom, bool (*predicate)(uint32_t)) {
    for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
            if (predicate(pixels[PixelIndex(14 + x, 14 + y, width)])) return true;
        }
    }
    return false;
}

uint32_t PanelPixel(const SurfaceFrame& frame, int x, int y) {
    return WindowPixel(frame, kGlowMargin + x, kGlowMargin + y);
}

constexpr int PixelBrightness(uint32_t p) {
    return static_cast<int>((p >> 16) & 255) + static_cast<int>((p >> 8) & 255) + static_cast<int>(p & 255);
}

bool FramesMatch(const SurfaceFrame& a, const SurfaceFrame& b) {
    if (a.WindowWidth() != b.WindowWidth() || a.WindowHeight() != b.WindowHeight()) return false;
    const size_t count = static_cast<size_t>(a.WindowWidth()) * static_cast<size_t>(a.WindowHeight());
    return std::equal(a.Pixels(), a.Pixels() + count, b.Pixels());
}

bool PanelRegionsMatch(const SurfaceFrame& a, const SurfaceFrame& b, int left, int top, int right, int bottom) {
    for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
            if (PanelPixel(a, x, y) != PanelPixel(b, x, y)) return false;
        }
    }
    return true;
}

int MeanPanelBrightness(const SurfaceFrame& frame, int left, int top, int right, int bottom) {
    long long total = 0;
    for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x) total += PixelBrightness(PanelPixel(frame, x, y));
    const long long pixels = (static_cast<long long>(right) - left) * (static_cast<long long>(bottom) - top);
    return static_cast<int>(total / pixels);
}

int PeakPanelBrightness(const SurfaceFrame& frame, int left, int top, int right, int bottom) {
    int peak = 0;
    for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x) peak = std::max(peak, PixelBrightness(PanelPixel(frame, x, y)));
    return peak;
}

long long MarginAlphaSum(const SurfaceFrame& frame, int fromX, int toX) {
    long long total = 0;
    for (int y = 0; y < frame.WindowHeight(); ++y) {
        for (int x = fromX; x < toX; ++x) {
            const bool outside = x < kGlowMargin || y < kGlowMargin ||
                x >= kGlowMargin + frame.PanelWidth() || y >= kGlowMargin + frame.PanelHeight();
            if (outside) total += static_cast<int>(WindowPixel(frame, x, y) >> 24);
        }
    }
    return total;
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
    return static_cast<int>((p >> 16) & 255) < 120 && static_cast<int>((p >> 8) & 255) < 120 &&
        static_cast<int>(p & 255) < 120;
}

constexpr bool IsComfortGreenPixel(uint32_t p) {
    const int r = static_cast<int>((p >> 16) & 255);
    const int g = static_cast<int>((p >> 8) & 255);
    const int b = static_cast<int>(p & 255);
    return g > r + 40 && g > b + 25;
}

constexpr bool IsComfortYellowPixel(uint32_t p) {
    const int r = static_cast<int>((p >> 16) & 255);
    const int g = static_cast<int>((p >> 8) & 255);
    const int b = static_cast<int>(p & 255);
    return r > 180 && g > 130 && r - b > 120 && g - b > 80;
}

constexpr bool IsComfortRedPixel(uint32_t p) {
    const int r = static_cast<int>((p >> 16) & 255);
    const int g = static_cast<int>((p >> 8) & 255);
    const int b = static_cast<int>(p & 255);
    return r > 150 && r - g > 100 && r - b > 100;
}

constexpr int kSignTextLeft = 20;
constexpr int kSignTextTop = 28;
constexpr int kSignTextRight = 52;
constexpr int kSignTextBottom = 53;
constexpr int kSignMidBandTop = 37;
constexpr int kSignMidBandBottom = 44;

struct SignInk {
    int count = 0;
    int top = -1;
    int bottom = -1;
    int upper = 0;
    int middle = 0;
    int lower = 0;

    int Height() const { return top < 0 ? 0 : bottom - top + 1; }
};

SignInk MeasureSignInk(const SurfaceFrame& frame) {
    SignInk ink;
    for (int y = kSignTextTop; y < kSignTextBottom; ++y) {
        for (int x = kSignTextLeft; x < kSignTextRight; ++x) {
            if (!IsSignInk(PanelPixel(frame, x, y))) continue;
            ++ink.count;
            if (ink.top < 0) ink.top = y;
            ink.bottom = y;
            if (y < kSignMidBandTop) {
                ++ink.upper;
            } else if (y >= kSignMidBandBottom) {
                ++ink.lower;
            } else {
                ++ink.middle;
            }
        }
    }
    return ink;
}

}

TEST_CASE("every composited pixel stays premultiplied") {
    MainPanelCompositor compositor;
    MainPanelRequest request;

    const PanelFrames combined = compositor.Render(request);
    CHECK(IsPremultiplied(combined.main));
    CHECK((WindowPixel(combined.main, 14 + 94, 14 + 52) >> 24) == 255u);

    request.lightTheme = true;
    const PanelFrames light = compositor.Render(request);
    CHECK(IsPremultiplied(light.main));
    CHECK((WindowPixel(light.main, 14 + 94, 14 + 52) >> 24) == 255u);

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
    CHECK((WindowPixel(separated.main, 14 + 36, 14 + 52) >> 24) == 255u);
    CHECK((WindowPixel(separated.gCard, 14 + 57, 14 + 52) >> 24) == 255u);

    request.showGMeter = false;
    const PanelFrames hidden = compositor.Render(request);
    CHECK(IsPremultiplied(hidden.main));
    CHECK((WindowPixel(hidden.main, 14 + 36, 14 + 52) >> 24) == 255u);
}

TEST_CASE("repeated composition does not compound premultiplication") {
    MainPanelCompositor compositor;
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{0.3f, -0.2f};
    request.gForce.magnitude = 0.36;
    request.gForce.peak = 0.5;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{0.3f, -0.2f}};
    request.glow = GlowLevels{0.4, 0.0, 0.0, 0.6};

    const PanelFrames first = compositor.Render(request);
    std::vector<uint32_t> before(first.main.Pixels(),
        first.main.Pixels() + static_cast<size_t>(first.main.WindowWidth()) * first.main.WindowHeight());
    const PanelFrames second = compositor.Render(request);
    CHECK(std::equal(before.begin(), before.end(), second.main.Pixels()));
    CHECK(IsPremultiplied(second.main));

    request.gMeterSeparate = true;
    const PanelFrames third = compositor.Render(request);
    std::vector<uint32_t> cardBefore(third.gCard.Pixels(),
        third.gCard.Pixels() + static_cast<size_t>(third.gCard.WindowWidth()) * third.gCard.WindowHeight());
    const PanelFrames fourth = compositor.Render(request);
    CHECK(std::equal(cardBefore.begin(), cardBefore.end(), fourth.gCard.Pixels()));
    CHECK(IsPremultiplied(fourth.gCard));
}

TEST_CASE("the panel glow tints the outer margin only while it is lit") {
    MainPanelCompositor compositor;
    MainPanelRequest request;
    const PanelFrames dark = compositor.Render(request);
    CHECK(CountMarginPixels(dark.main, 14).visible == 0);

    request.glow = GlowLevels{0.0, 0.0, 1.0, 0.0};
    const PanelFrames lit = compositor.Render(request);
    const MarginCounts margins = CountMarginPixels(lit.main, 14);
    CHECK(margins.visible > 0);
    CHECK(margins.tinted > 0);

    request.glow = GlowLevels{};
    const PanelFrames unlit = compositor.Render(request);
    CHECK(CountMarginPixels(unlit.main, 14).visible == 0);
}

TEST_CASE("drag mode marks the panel rim with the accent colour") {
    MainPanelCompositor compositor;
    MainPanelRequest request;
    const PanelFrames still = compositor.Render(request);
    const uint32_t stillTop = WindowPixel(still.main, 14 + 94, 14);
    const uint32_t stillRight = WindowPixel(still.main, 14 + 187, 14 + 52);
    request.dragMode = true;
    const PanelFrames dragging = compositor.Render(request);

    const uint32_t dragTop = WindowPixel(dragging.main, 14 + 94, 14);
    const uint32_t dragRight = WindowPixel(dragging.main, 14 + 187, 14 + 52);
    const int stillTopBlue = static_cast<int>(stillTop & 255);
    const int stillTopRed = static_cast<int>((stillTop >> 16) & 255);
    const int dragTopBlue = static_cast<int>(dragTop & 255);
    const int dragTopRed = static_cast<int>((dragTop >> 16) & 255);
    CHECK(dragTopBlue - dragTopRed > stillTopBlue - stillTopRed + 60);

    const int stillRightBlue = static_cast<int>(stillRight & 255);
    const int stillRightRed = static_cast<int>((stillRight >> 16) & 255);
    const int dragRightBlue = static_cast<int>(dragRight & 255);
    const int dragRightRed = static_cast<int>((dragRight >> 16) & 255);
    CHECK(dragRightBlue - dragRightRed > stillRightBlue - stillRightRed + 40);
}

TEST_CASE("a light theme panel casts a shadow below the panel") {
    MainPanelCompositor compositor;
    MainPanelRequest request;
    request.lightTheme = true;
    const PanelFrames light = compositor.Render(request);
    int widest = 0;
    const int shaded = RegionVisiblePixels(light.main, 0, 14 + 104, light.main.WindowWidth(), 14 + 104 + 14, widest);
    CHECK(shaded > 0);
    CHECK(widest < 255);

    request.lightTheme = false;
    const PanelFrames dark = compositor.Render(request);
    int darkWidest = 0;
    const int unshaded = RegionVisiblePixels(dark.main, 0, 14 + 104, dark.main.WindowWidth(), 14 + 104 + 14, darkWidest);
    CHECK(unshaded == 0);
}

TEST_CASE("the separated card updates only for a new g force reading") {
    MainPanelCompositor compositor;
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
    CHECK(glow.main.Active());
    CHECK(glow.gCard.Active());

    request.glow = GlowLevels{};
    const PanelFrames unlit = compositor.Render(request);
    CHECK(unlit.main.Updated());
    CHECK(unlit.gCard.Updated());
    CHECK(unlit.main.Active());
    CHECK(unlit.gCard.Active());

    request.glow = GlowLevels{0.0, 0.0, 0.4, 0.0};
    const PanelFrames relit = compositor.Render(request);
    CHECK(relit.main.Updated());
    CHECK(relit.gCard.Updated());
    CHECK(relit.main.Active());
    CHECK(relit.gCard.Active());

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
    MainPanelCompositor compositor;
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
    const std::vector<uint32_t> mainPixels(first.main.Pixels(),
        first.main.Pixels() + static_cast<size_t>(first.main.WindowWidth()) * first.main.WindowHeight());

    request.gForce.magnitude = 0.41;
    request.gForce.trail.push_back(Vec2{-0.35f, 0.12f});
    const PanelFrames reading = compositor.Render(request);
    CHECK_FALSE(reading.main.Updated());
    CHECK(reading.gCard.Updated());
    CHECK(std::equal(mainPixels.begin(), mainPixels.end(), reading.main.Pixels()));

    const PanelFrames replay = compositor.Render(request);
    CHECK_FALSE(replay.main.Updated());
    CHECK_FALSE(replay.gCard.Updated());
    CHECK(std::equal(mainPixels.begin(), mainPixels.end(), replay.main.Pixels()));
}

TEST_CASE("the combined panel updates for a new g force reading") {
    MainPanelCompositor compositor;
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.magnitude = 0.1;
    request.gForce.peak = 0.2;

    const PanelFrames first = compositor.Render(request);
    CHECK(first.main.Updated());
    CHECK_FALSE(first.gCard.Updated());

    const PanelFrames repeat = compositor.Render(request);
    CHECK_FALSE(repeat.main.Updated());

    request.gForce.bodyG = Vec2{-0.3f, 0.1f};
    request.gForce.magnitude = 0.32;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.3f, 0.1f}};
    const PanelFrames reading = compositor.Render(request);
    CHECK(reading.main.Updated());
    CHECK_FALSE(reading.gCard.Updated());

    request.showGMeter = false;
    const PanelFrames hidden = compositor.Render(request);
    CHECK(hidden.main.Updated());
    CHECK_FALSE(hidden.gCard.Updated());

    const PanelFrames hiddenRepeat = compositor.Render(request);
    CHECK_FALSE(hiddenRepeat.main.Updated());
}

TEST_CASE("switching acceleration units updates the g meter") {
    MainPanelCompositor compositor;
    MainPanelRequest request;
    request.gMeterSeparate = true;
    request.gForce.available = true;
    request.gForce.magnitude = 0.25;
    request.gForce.peak = 0.30;

    const PanelFrames first = compositor.Render(request);
    REQUIRE(first.main.Updated());
    REQUIRE(first.gCard.Updated());
    const std::vector<uint32_t> mainPixels(first.main.Pixels(),
        first.main.Pixels() + static_cast<size_t>(first.main.WindowWidth()) * first.main.WindowHeight());
    const std::vector<uint32_t> cardPixels(first.gCard.Pixels(),
        first.gCard.Pixels() + static_cast<size_t>(first.gCard.WindowWidth()) * first.gCard.WindowHeight());

    request.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    const PanelFrames switched = compositor.Render(request);
    CHECK_FALSE(switched.main.Updated());
    CHECK(switched.gCard.Updated());
    CHECK(std::equal(mainPixels.begin(), mainPixels.end(), switched.main.Pixels()));
    CHECK_FALSE(std::equal(cardPixels.begin(), cardPixels.end(), switched.gCard.Pixels()));

    request.gMeterSeparate = false;
    const PanelFrames combined = compositor.Render(request);
    REQUIRE(combined.main.Updated());

    request.accelerationUnit = AccelerationUnit::G;
    const PanelFrames combinedSwitched = compositor.Render(request);
    CHECK(combinedSwitched.main.Updated());
}

TEST_CASE("switching g meter display mode updates the compositor across themes") {
    MainPanelCompositor compositor;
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
        CHECK(sepClassic.gCard.Active());
        CHECK(sepClassic.gCard.Updated());
        CHECK(IsPremultiplied(sepClassic.gCard));

        request.gMeterDisplayMode = GMeterDisplayMode::Compact;
        const PanelFrames sepCompact = compositor.Render(request);
        CHECK(sepCompact.gCard.Active());
        CHECK(sepCompact.gCard.Updated());
        CHECK(IsPremultiplied(sepCompact.gCard));

        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        const PanelFrames sepDetailed = compositor.Render(request);
        CHECK(sepDetailed.gCard.Active());
        CHECK(sepDetailed.gCard.Updated());
        CHECK(sepDetailed.gCard.PanelWidth() == 174);
        CHECK(sepDetailed.gCard.WindowWidth() == 202);
        CHECK(IsPremultiplied(sepDetailed.gCard));
    }
}

TEST_CASE("detailed mode resizes compositor frames cleanly across mode transitions") {
    MainPanelCompositor compositor;
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.16f, 0.06f};
    request.gForce.magnitude = 0.17;
    request.gForce.peak = 0.20;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.16f, 0.06f}};

    const PanelFrames classic = compositor.Render(request);
    CHECK(classic.main.PanelWidth() == 188);
    CHECK(classic.main.WindowWidth() == 216);
    CHECK(IsPremultiplied(classic.main));

    request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    const PanelFrames detailed = compositor.Render(request);
    CHECK(detailed.main.Updated());
    CHECK(detailed.main.PanelWidth() == 248);
    CHECK(detailed.main.WindowWidth() == 276);
    CHECK(IsPremultiplied(detailed.main));

    const std::vector<uint32_t> detailedBefore = CaptureSurfacePixels(detailed.main);
    const PanelFrames detailedRepeat = compositor.Render(request);
    CHECK_FALSE(detailedRepeat.main.Updated());
    CHECK(std::equal(detailedBefore.begin(), detailedBefore.end(), detailedRepeat.main.Pixels()));

    request.gMeterDisplayMode = GMeterDisplayMode::Compact;
    const PanelFrames compact = compositor.Render(request);
    CHECK(compact.main.Updated());
    CHECK(compact.main.PanelWidth() == 200);
    CHECK(IsPremultiplied(compact.main));
}

TEST_CASE("detailed mode renders signed lat lon, bidirectional bars, divider, max, and matches detached g meter card") {
    MainPanelCompositor compositor;
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.25f, 0.15f};
    request.gForce.magnitude = 0.29;
    request.gForce.peak = 0.35;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.25f, 0.15f}};

    for (const bool light : {false, true}) {
        request.lightTheme = light;
        request.gMeterSeparate = false;
        request.accelerationUnit = AccelerationUnit::G;
        request.gMeterDisplayMode = GMeterDisplayMode::Classic;
        const PanelFrames classicFrame = compositor.Render(request);
        const int classicW = classicFrame.main.WindowWidth();
        const std::vector<uint32_t> classic = CaptureSurfacePixels(classicFrame.main);

        request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
        const PanelFrames detailedFrame = compositor.Render(request);
        REQUIRE(detailedFrame.main.PanelWidth() == 248);
        const int w = detailedFrame.main.WindowWidth();
        const std::vector<uint32_t> detailed = CaptureSurfacePixels(detailedFrame.main);

        for (int y = 32; y <= 90; ++y) {
            for (int x = 80; x <= 138; ++x) {
                const int dx = x - 109;
                const int dy = y - 61;
                if (dx * dx + dy * dy <= 28 * 28) {
                    CHECK(detailed[PixelIndex(14 + x, 14 + y, w)] ==
                        classic[PixelIndex(14 + x, 14 + y, classicW)]);
                }
            }
        }

        CHECK(RegionHasPixel(detailed, w, 146, 43, 191, 48, IsCyanPixel));
        CHECK_FALSE(RegionHasPixel(detailed, w, 196, 43, 240, 48, IsCyanPixel));
        CHECK(RegionHasPixel(detailed, w, 146, 68, 191, 73, IsPurplePixel));
        CHECK_FALSE(RegionHasPixel(detailed, w, 196, 68, 240, 73, IsPurplePixel));

        int dividerDiffs = 0;
        for (int x = 146; x < 240; ++x) {
            if (detailed[PixelIndex(14 + x, 14 + 76, w)] !=
                detailed[PixelIndex(14 + x, 14 + 74, w)]) {
                ++dividerDiffs;
            }
        }
        CHECK(dividerDiffs > 60);

        MainPanelRequest flipped = request;
        flipped.gForce.bodyG = Vec2{0.25f, -0.15f};
        flipped.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{0.25f, -0.15f}};
        const std::vector<uint32_t> detailedFlipped = CaptureSurfacePixels(compositor.Render(flipped).main);
        CHECK_FALSE(RegionHasPixel(detailedFlipped, w, 146, 43, 191, 48, IsCyanPixel));
        CHECK(RegionHasPixel(detailedFlipped, w, 196, 43, 240, 48, IsCyanPixel));
        CHECK_FALSE(RegionHasPixel(detailedFlipped, w, 146, 68, 191, 73, IsPurplePixel));
        CHECK(RegionHasPixel(detailedFlipped, w, 196, 68, 240, 73, IsPurplePixel));
        CHECK_FALSE(RegionsEqual(detailed, detailedFlipped, w, 146, 26, 240, 42));
        CHECK_FALSE(RegionsEqual(detailed, detailedFlipped, w, 146, 50, 240, 66));

        MainPanelRequest full = request;
        full.gForce.bodyG = Vec2{0.50f, -0.50f};
        full.gForce.magnitude = 0.71;
        full.gForce.peak = 0.71;
        const std::vector<uint32_t> detailedFull = CaptureSurfacePixels(compositor.Render(full).main);
        CHECK(RegionHasPixel(detailedFull, w, 232, 43, 239, 48, IsCyanPixel));
        CHECK(RegionHasPixel(detailedFull, w, 232, 68, 239, 73, IsPurplePixel));

        CHECK(IsCyanPixel(detailed[static_cast<size_t>(14 + 45) * w + (14 + 170)]));
        CHECK_FALSE(IsCyanPixel(detailed[static_cast<size_t>(14 + 43) * w + (14 + 169)]));
        CHECK_FALSE(IsCyanPixel(detailed[static_cast<size_t>(14 + 47) * w + (14 + 169)]));

        MainPanelRequest clamped = full;
        clamped.gForce.bodyG = Vec2{0.80f, -0.80f};
        const std::vector<uint32_t> detailedClamped = CaptureSurfacePixels(compositor.Render(clamped).main);
        CHECK(RegionsEqual(detailedFull, detailedClamped, w, 146, 43, 240, 48));
        CHECK(RegionsEqual(detailedFull, detailedClamped, w, 146, 68, 240, 73));

        MainPanelRequest symmetricAccel = request;
        symmetricAccel.gForce.bodyG = Vec2{-0.25f, -0.25f};
        const std::vector<uint32_t> detailedSymmetric = CaptureSurfacePixels(compositor.Render(symmetricAccel).main);
        CHECK(RegionsEqual(detailed, detailedSymmetric, w, 146, 26, 240, 42));
        CHECK_FALSE(RegionsEqual(detailedSymmetric, detailed, w, 146, 50, 240, 66));
        CHECK(RegionHasPixel(detailedSymmetric, w, 196, 68, 240, 73, IsPurplePixel));
        CHECK_FALSE(RegionHasPixel(detailedSymmetric, w, 146, 68, 191, 73, IsPurplePixel));

        MainPanelRequest ms2Request = request;
        ms2Request.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
        const std::vector<uint32_t> detailedMs2 = CaptureSurfacePixels(compositor.Render(ms2Request).main);
        CHECK_FALSE(RegionsEqual(detailed, detailedMs2, w, 176, 26, 240, 42));
        CHECK_FALSE(RegionsEqual(detailed, detailedMs2, w, 176, 50, 240, 66));
        CHECK_FALSE(RegionsEqual(detailed, detailedMs2, w, 176, 78, 240, 95));
        CHECK(RegionsEqual(detailed, detailedMs2, w, 146, 43, 240, 48));
        CHECK(RegionsEqual(detailed, detailedMs2, w, 146, 68, 240, 73));

        request.gMeterSeparate = true;
        const PanelFrames separated = compositor.Render(request);
        REQUIRE(separated.gCard.Active());
        REQUIRE(separated.gCard.PanelWidth() == 174);
        for (int y = 6; y < 94; ++y) {
            for (int x = 4; x < 170; ++x) {
                if ((y < 18 || y >= 86) && (x < 18 || x >= 156)) continue;
                CHECK(WindowPixel(separated.gCard, 14 + x, 14 + y) ==
                    detailed[PixelIndex(14 + 74 + x, 14 + y, w)]);
            }
        }
    }

    MainPanelRequest glowReq = request;
    glowReq.gMeterSeparate = false;
    glowReq.lightTheme = false;
    glowReq.glow = GlowLevels{0.0, 0.0, 1.0, 0.0};
    const PanelFrames lit = compositor.Render(glowReq);
    const MarginCounts margins = CountMarginPixels(lit.main, 14);
    CHECK(margins.visible > 0);
    CHECK(margins.tinted > 0);

    MainPanelRequest shadowReq = request;
    shadowReq.gMeterSeparate = false;
    shadowReq.lightTheme = true;
    const PanelFrames lightShadow = compositor.Render(shadowReq);
    int shadowWidest = 0;
    const int shaded = RegionVisiblePixels(lightShadow.main, 0, 14 + 104,
        lightShadow.main.WindowWidth(), 14 + 104 + 14, shadowWidest);
    CHECK(shaded > 0);
    CHECK(shadowWidest < 255);
}

TEST_CASE("detailed mode blends bidirectional center tick only once") {
    MainPanelCompositor compositor;
    auto rgbAt = [](const SurfaceFrame& frame, int x, int y) {
        const uint32_t p = WindowPixel(frame, 14 + x, 14 + y);
        return Rgb{static_cast<int>((p >> 16) & 255), static_cast<int>((p >> 8) & 255), static_cast<int>(p & 255)};
    };

    for (const bool light : {false, true}) {
        for (const bool available : {false, true}) {
            MainPanelRequest request;
            request.lightTheme = light;
            request.gMeterDisplayMode = GMeterDisplayMode::Detailed;
            request.gForce.available = available;
            request.gForce.bodyG = Vec2{0.0f, 0.0f};
            const PanelFrames frames = compositor.Render(request);
            REQUIRE(frames.main.PanelWidth() == 248);

            const Rgb tickColor = light ? Rgb{0, 0, 0} : Rgb{255, 255, 255};
            const double blend = 0.75 * (light ? 0.35 : 0.45);
            for (const int y : {45, 70}) {
                const Rgb track = rgbAt(frames.main, 188, y);
                const Rgb actual = rgbAt(frames.main, 192, y);
                const Rgb singleBlend = Mix(track, tickColor, blend);
                const Rgb doubleBlend = Mix(singleBlend, tickColor, blend);
                CHECK(std::abs(actual.r - singleBlend.r) <= 2);
                CHECK(std::abs(actual.g - singleBlend.g) <= 2);
                CHECK(std::abs(actual.b - singleBlend.b) <= 2);
                CHECK(std::abs(actual.r - doubleBlend.r) >= 20);
            }
        }
    }
}

TEST_CASE("compact mode renders flush header, unsigned lat lon values, and matches detached g meter card") {
    MainPanelCompositor compositor;
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.16f, 0.06f};
    request.gForce.magnitude = 0.17;
    request.gForce.peak = 0.20;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.16f, 0.06f}};

    for (const bool light : {false, true}) {
        request.lightTheme = light;
        request.gMeterSeparate = false;
        request.accelerationUnit = AccelerationUnit::G;
        request.gMeterDisplayMode = GMeterDisplayMode::Classic;
        const PanelFrames classicFrame = compositor.Render(request);
        const int classicW = classicFrame.main.WindowWidth();
        const std::vector<uint32_t> classic = CaptureSurfacePixels(classicFrame.main);

        request.gMeterDisplayMode = GMeterDisplayMode::Compact;
        const PanelFrames compactFrame = compositor.Render(request);
        REQUIRE(compactFrame.main.PanelWidth() == 200);
        const int w = compactFrame.main.WindowWidth();
        const std::vector<uint32_t> compact = CaptureSurfacePixels(compactFrame.main);

        for (int y = 32; y <= 90; ++y) {
            for (int x = 80; x <= 138; ++x) {
                const int dx = x - 109;
                const int dy = y - 61;
                if (dx * dx + dy * dy <= 28 * 28) {
                    const size_t classicIdx = PixelIndex(14 + x, 14 + y, classicW);
                    const size_t compactIdx = PixelIndex(14 + x, 14 + y, w);
                    CHECK(compact[compactIdx] == classic[classicIdx]);
                }
            }
        }

        CHECK(RegionHasPixel(compact, w, 145, 40, 188, 60, IsCyanPixel));
        CHECK(RegionHasPixel(compact, w, 145, 70, 188, 92, IsPurplePixel));
        CHECK_FALSE(RegionHasPixel(compact, w, 189, 40, 200, 60, IsCyanPixel));
        CHECK_FALSE(RegionHasPixel(compact, w, 189, 70, 200, 92, IsPurplePixel));

        MainPanelRequest flipped = request;
        flipped.gForce.bodyG = Vec2{0.16f, -0.06f};
        flipped.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{0.16f, -0.06f}};
        const std::vector<uint32_t> compactFlipped = CaptureSurfacePixels(compositor.Render(flipped).main);
        CHECK_FALSE(RegionsEqual(compact, compactFlipped, w, 145, 40, 188, 60));
        CHECK_FALSE(RegionsEqual(compact, compactFlipped, w, 145, 70, 188, 92));

        MainPanelRequest ms2Request = request;
        ms2Request.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
        const std::vector<uint32_t> compactMs2 = CaptureSurfacePixels(compositor.Render(ms2Request).main);
        CHECK_FALSE(RegionsEqual(compact, compactMs2, w, 130, 6, 188, 24));
        CHECK_FALSE(RegionsEqual(compact, compactMs2, w, 145, 40, 188, 92));

        request.gMeterSeparate = true;
        const PanelFrames separated = compositor.Render(request);
        REQUIRE(separated.gCard.Active());
        CHECK(separated.gCard.PanelWidth() == 126);
        for (int y = 6; y < 94; ++y) {
            for (int x = 4; x < 122; ++x) {
                if ((y < 18 || y >= 86) && (x < 18 || x >= 108)) continue;
                CHECK(WindowPixel(separated.gCard, 14 + x, 14 + y) ==
                    compact[PixelIndex(14 + 74 + x, 14 + y, w)]);
            }
        }
    }
}

TEST_CASE("compact mode renders 14.71 m/s2 and all language headers without clipping or overlap") {
    MainPanelCompositor compositor;
    MainPanelRequest req;
    req.gMeterDisplayMode = GMeterDisplayMode::Compact;
    req.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    req.gForce.available = true;
    req.gForce.bodyG = Vec2{-1.5f, 1.5f};
    req.gForce.magnitude = 2.12;
    req.gForce.peak = 1.5;
    req.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-1.5f, 1.5f}};

    for (const bool light : {false, true}) {
        req.lightTheme = light;
        for (int lang = 0; lang < kLanguageCount; ++lang) {
            req.language = lang;
            const PanelFrames frame = compositor.Render(req);
            const int w = frame.main.WindowWidth();
            const std::vector<uint32_t> pixels = CaptureSurfacePixels(frame.main);

            auto colHasInk = [&](int x) {
                for (int y = 8; y < 22; ++y) {
                    const uint32_t p = pixels[PixelIndex(14 + x, 14 + y, w)];
                    const int r = static_cast<int>((p >> 16) & 255);
                    const int g = static_cast<int>((p >> 8) & 255);
                    const int b = static_cast<int>(p & 255);
                    if (light ? (std::min({r, g, b}) < 225) : (std::max({r, g, b}) > 75)) return true;
                }
                return false;
            };

            int bestGapLen = 0;
            int bestGapStart = 0;
            int curGapLen = 0;
            int curGapStart = 78;
            for (int x = 78; x < 188; ++x) {
                if (!colHasInk(x)) {
                    if (curGapLen == 0) curGapStart = x;
                    ++curGapLen;
                    if (curGapLen > bestGapLen) {
                        bestGapLen = curGapLen;
                        bestGapStart = curGapStart;
                    }
                } else {
                    curGapLen = 0;
                }
            }
            bool hasLeftInk = false;
            for (int x = 78; x < bestGapStart; ++x)
                if (colHasInk(x)) hasLeftInk = true;
            bool hasRightInk = false;
            for (int x = bestGapStart + bestGapLen; x < 188; ++x)
                if (colHasInk(x)) hasRightInk = true;
            CHECK(bestGapLen >= 4);
            CHECK(hasLeftInk);
            CHECK(hasRightInk);
            CHECK(bestGapStart >= 100);
            CHECK(bestGapStart + bestGapLen <= 156);

            if (lang == 2) {
                CHECK(RegionHasPixel(pixels, w, 145, 40, 188, 59, IsCyanPixel));
                CHECK_FALSE(RegionHasPixel(pixels, w, 140, 40, 145, 59, IsCyanPixel));
                CHECK(RegionHasPixel(pixels, w, 145, 72, 188, 91, IsPurplePixel));
                CHECK_FALSE(RegionHasPixel(pixels, w, 140, 72, 145, 91, IsPurplePixel));
            }
        }
    }
}

TEST_CASE("injected panel textures paint the background, dial bezel, and glow margin") {
    MainPanelRequest request;
    MainPanelCompositor fallback;
    const PanelFrames plain = fallback.Render(request);
    REQUIRE(plain.main.Active());

    PanelTextures empty;
    MainPanelCompositor injectedEmpty(empty);
    CHECK(FramesMatch(injectedEmpty.Render(request).main, plain.main));

    PanelTextures textures;
    textures.carbon = UniformTexture(Rgb{240, 240, 240});
    textures.paper = UniformTexture(Rgb{30, 30, 30});
    textures.metal = UniformTexture(Rgb{255, 255, 255});
    textures.diffuser = SplitTexture(plain.main.WindowWidth(), plain.main.WindowHeight(),
        Rgb{255, 255, 255}, Rgb{16, 16, 16});
    MainPanelCompositor textured(textures);
    const PanelFrames dressed = textured.Render(request);

    const int backgroundLeft = plain.main.PanelWidth() / 4;
    const int backgroundRight = plain.main.PanelWidth() * 3 / 4;
    constexpr int backgroundTop = kPanelHeight - 8;
    constexpr int backgroundBottom = kPanelHeight - 2;
    CHECK(MeanPanelBrightness(dressed.main, backgroundLeft, backgroundTop, backgroundRight, backgroundBottom) >
        MeanPanelBrightness(plain.main, backgroundLeft, backgroundTop, backgroundRight, backgroundBottom) + 60);

    const int dialLeft = plain.main.PanelWidth() * 4 / 10;
    const int dialRight = plain.main.PanelWidth() * 3 / 4;
    constexpr int dialTop = kPanelHeight * 3 / 10;
    constexpr int dialBottom = kPanelHeight * 9 / 10;
    CHECK(PeakPanelBrightness(dressed.main, dialLeft, dialTop, dialRight, dialBottom) >
        PeakPanelBrightness(plain.main, dialLeft, dialTop, dialRight, dialBottom) + 50);

    request.lightTheme = true;
    const PanelFrames plainLight = fallback.Render(request);
    const PanelFrames dressedLight = textured.Render(request);
    CHECK(MeanPanelBrightness(plainLight.main, backgroundLeft, backgroundTop, backgroundRight, backgroundBottom) >
        MeanPanelBrightness(dressedLight.main, backgroundLeft, backgroundTop, backgroundRight, backgroundBottom) + 100);

    request.lightTheme = false;
    request.glow = GlowLevels{0.0, 0.0, 0.35, 0.35};
    const PanelFrames plainLit = fallback.Render(request);
    const PanelFrames dressedLit = textured.Render(request);
    const int half = plainLit.main.WindowWidth() / 2;
    const long long plainLeftGlow = MarginAlphaSum(plainLit.main, 0, half);
    const long long plainRightGlow = MarginAlphaSum(plainLit.main, half, plainLit.main.WindowWidth());
    CHECK(plainLeftGlow > 0);
    CHECK(plainLeftGlow == plainRightGlow);
    const long long dressedLeftGlow = MarginAlphaSum(dressedLit.main, 0, half);
    const long long dressedRightGlow = MarginAlphaSum(dressedLit.main, half, dressedLit.main.WindowWidth());
    CHECK(dressedLeftGlow > dressedRightGlow + dressedRightGlow / 4);
}

TEST_CASE("the dial marker reports the green, yellow, and red comfort tiers") {
    MainPanelCompositor compositor;
    constexpr int dialLeft = kPanelWidth * 4 / 10;
    constexpr int dialRight = kPanelWidth * 3 / 4;
    constexpr int dialTop = kPanelHeight * 3 / 10;
    constexpr int dialBottom = kPanelHeight * 9 / 10;
    auto countTier = [&](double magnitude, bool (*predicate)(uint32_t)) {
        MainPanelRequest request;
        request.gForce.available = true;
        request.gForce.bodyG = Vec2{0.2f, -0.15f};
        request.gForce.magnitude = magnitude;
        request.gForce.peak = magnitude;
        const PanelFrames frames = compositor.Render(request);
        int matches = 0;
        for (int y = dialTop; y < dialBottom; ++y)
            for (int x = dialLeft; x < dialRight; ++x)
                if (predicate(PanelPixel(frames.main, x, y))) ++matches;
        return matches;
    };

    constexpr double kGentleG = 0.10;
    constexpr double kModerateG = 0.22;
    constexpr double kHarshG = 0.45;

    CHECK(countTier(kGentleG, IsComfortGreenPixel) > 10);
    CHECK(countTier(kGentleG, IsComfortYellowPixel) == 0);
    CHECK(countTier(kGentleG, IsComfortRedPixel) == 0);

    CHECK(countTier(kModerateG, IsComfortYellowPixel) > 10);
    CHECK(countTier(kModerateG, IsComfortGreenPixel) == 0);
    CHECK(countTier(kModerateG, IsComfortRedPixel) == 0);

    CHECK(countTier(kHarshG, IsComfortRedPixel) > 10);
    CHECK(countTier(kHarshG, IsComfortGreenPixel) == 0);
    CHECK(countTier(kHarshG, IsComfortYellowPixel) == 0);
}

TEST_CASE("the speed limit sign renders absent, two digit, and three digit limits in both speed units") {
    MainPanelCompositor compositor;
    auto signInk = [&compositor](std::optional<float> limit, bool useMph) {
        MainPanelRequest request;
        request.speedLimitMps = limit;
        request.useMph = useMph;
        return MeasureSignInk(compositor.Render(request).main);
    };
    auto checkPlaceholder = [](const SignInk& ink) {
        CHECK(ink.count > 0);
        CHECK(ink.middle > 0);
        CHECK(ink.upper == 0);
        CHECK(ink.lower == 0);
    };
    auto checkDigits = [](const SignInk& ink) {
        CHECK(ink.upper > 0);
        CHECK(ink.middle > 0);
        CHECK(ink.lower > 0);
    };

    const SignInk absentKmh = signInk(std::nullopt, false);
    const SignInk absentMph = signInk(std::nullopt, true);
    checkPlaceholder(absentKmh);
    checkPlaceholder(absentMph);

    const SignInk twoKmh = signInk(20.0f, false);
    const SignInk twoMph = signInk(20.0f, true);
    checkDigits(twoKmh);
    checkDigits(twoMph);

    const SignInk threeKmh = signInk(34.0f, false);
    const SignInk threeMph = signInk(50.0f, true);
    checkDigits(threeKmh);
    checkDigits(threeMph);

    CHECK(twoKmh.Height() > absentKmh.Height());
    CHECK(twoMph.Height() > absentMph.Height());
    CHECK(threeKmh.Height() < twoKmh.Height());
    CHECK(threeMph.Height() < twoMph.Height());

    MainPanelCompositor kmhCompositor;
    MainPanelCompositor mphCompositor;
    MainPanelRequest kmhRequest;
    kmhRequest.speedLimitMps = 18.6f;
    MainPanelRequest mphRequest;
    mphRequest.speedLimitMps = 30.0f;
    mphRequest.useMph = true;
    const PanelFrames sixtySevenKmh = kmhCompositor.Render(kmhRequest);
    const PanelFrames sixtySevenMph = mphCompositor.Render(mphRequest);
    REQUIRE(sixtySevenKmh.main.PanelWidth() == sixtySevenMph.main.PanelWidth());
    CHECK(PanelRegionsMatch(sixtySevenKmh.main, sixtySevenMph.main,
        kSignTextLeft, kSignTextTop, kSignTextRight, kSignTextBottom));
    CHECK_FALSE(PanelRegionsMatch(sixtySevenKmh.main, sixtySevenMph.main, 4, 68, kSpeedColumnWidth - 4, 90));
}

namespace {

int CenterX(const RECT& r) { return (r.left + r.right) / 2; }
int CenterY(const RECT& r) { return (r.top + r.bottom) / 2; }

std::wstring TemporaryFilePath(const wchar_t* name) {
    wchar_t tempDir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tempDir) == 0) return std::wstring();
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
        WritePrivateProfileStringW(section, key, value, Text());
    }

    SettingsStore Store() const { return SettingsStore(Path()); }

private:
    TemporaryFile file;
};

class TemporaryLogFile {
public:
    explicit TemporaryLogFile(const wchar_t* name) : file(name) {}

    const std::wstring& Path() const { return file.Path(); }

    void Append(const char* text) const { Write(text, OPEN_ALWAYS, FILE_APPEND_DATA); }
    void Replace(const char* text) const { Write(text, CREATE_ALWAYS, GENERIC_WRITE); }

private:
    void Write(const char* text, DWORD disposition, DWORD access) const {
        HANDLE handle = CreateFileW(Path().c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) return;
        const std::string content(text);
        DWORD written = 0;
        WriteFile(handle, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
        CloseHandle(handle);
    }

    TemporaryFile file;
};

struct SettingsMenuFixture {
    SettingsMenu menu;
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

    const SettingsState settings = ini.Store().Load();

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
TEST_CASE("combined main panel has no vertical divider while preserving the g meter card") {
    MainPanelCompositor compositor;
    MainPanelRequest request;
    request.gForce.available = true;
    request.gForce.bodyG = Vec2{-0.2f, 0.15f};
    request.gForce.magnitude = 0.25;
    request.gForce.peak = 0.35;
    request.gForce.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.2f, 0.15f}};

    for (const bool light : {false, true}) {
        request.lightTheme = light;
        request.gMeterSeparate = false;
        const PanelFrames combined = compositor.Render(request);
        REQUIRE(combined.main.Active());
        const int combinedWindowWidth = combined.main.WindowWidth();
        const std::vector<uint32_t> combinedPixels(combined.main.Pixels(),
            combined.main.Pixels() + static_cast<size_t>(combinedWindowWidth) * combined.main.WindowHeight());
        auto combinedPixel = [&](int x, int y) {
            return combinedPixels[static_cast<size_t>(y) * combinedWindowWidth + x];
        };

        for (int y = 12; y < 92; ++y) {
            const uint32_t left = combinedPixel(14 + 71, 14 + y);
            const uint32_t divider = combinedPixel(14 + 72, 14 + y);
            if (light) {
                CHECK(divider == left);
            } else {
                for (const int shift : {16, 8, 0}) {
                    const int leftCh = static_cast<int>((left >> shift) & 255);
                    const int divCh = static_cast<int>((divider >> shift) & 255);
                    CHECK(divCh >= leftCh);
                    CHECK(divCh <= leftCh + 1);
                }
            }
        }
        for (int y = 12; y < 26; ++y) {
            const uint32_t left = combinedPixel(14 + 71, 14 + y);
            const uint32_t highlight = combinedPixel(14 + 73, 14 + y);
            if (light) {
                CHECK(highlight == left);
            } else {
                for (const int shift : {16, 8, 0}) {
                    const int leftCh = static_cast<int>((left >> shift) & 255);
                    const int hiCh = static_cast<int>((highlight >> shift) & 255);
                    CHECK(hiCh >= leftCh);
                    CHECK(hiCh <= leftCh + 1);
                }
            }
        }

        request.gMeterSeparate = true;
        const PanelFrames separated = compositor.Render(request);
        REQUIRE(separated.gCard.Active());
        for (int y = 20; y < 84; ++y) {
            for (int x = 4; x < 108; ++x) {
                CHECK(WindowPixel(separated.gCard, 14 + x, 14 + y) ==
                    combinedPixel(14 + 74 + x, 14 + y));
            }
        }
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

namespace {

bool Armed() { return true; }
bool Disarmed() { return false; }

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

OverlayController LiveController(const SettingsState& settings = SettingsState{}) {
    OverlayController controller;
    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);
    return controller;
}

void SettleGlow(OverlayController& controller, const TelemetrySnapshot& snapshot, long long& nowMs) {
    for (int step = 0; step < 200; ++step) {
        nowMs += 16;
        if (controller.StepGlow(snapshot, nowMs) == GlowPresentation::Settled) return;
    }
    FAIL_CHECK("the panel glow did not reach its target within 200 frames");
}

}

TEST_CASE("overlay controller shows the overlays only while driving is active and the view is unobstructed") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK_FALSE(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true).showMain);
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true).showMain);
    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, viewport, true, 0, true).showMain);
    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, MinimizedViewport(), false, 0, true).showMain);
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true).showMain);
}

TEST_CASE("drag mode keeps the overlays shown on foot without relocating them") {
    SettingsState settings;
    settings.position = WindowPosition{-500, 5000, true};
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true).place);
    CHECK(controller.ToggleDragMode() == PersistPositions::Save);
    CHECK(controller.DragMode());

    const OverlayRefresh dragging = controller.Refresh(DrivingSnapshot(), settings, viewport, true, 0, true);
    CHECK(dragging.showMain);
    CHECK_FALSE(dragging.place);
    CHECK(dragging.mainX == -500);
    CHECK(dragging.mainY == 5000);
}

TEST_CASE("overlay controller shows the g meter card only when it is separated") {
    SettingsState settings;
    settings.gMeterSeparate = true;
    OverlayController controller;

    CHECK(controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true).showCard);

    settings.gMeterSeparate = false;
    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true).showCard);
}

TEST_CASE("overlay controller throttles the window refresh to the 250 ms cadence unless forced") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, false).throttled);
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1249, false).throttled);
    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1250, false).throttled);
    CHECK(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1499, false).throttled);
    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1499, true).throttled);
}

TEST_CASE("overlay controller answers whether a refresh is throttled without recording one") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK_FALSE(controller.Throttled(1249));
    CHECK_FALSE(controller.Throttled(5000));
    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, false).throttled);
    CHECK(controller.Throttled(1249));
    CHECK_FALSE(controller.Throttled(1250));
    CHECK_FALSE(controller.Throttled(1249, true));
    CHECK(controller.Throttled(1200));
    CHECK_FALSE(controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1500, false).throttled);
}

TEST_CASE("overlay controller defaults the overlays relative to the game viewport") {
    const SettingsState settings;
    OverlayController controller;
    const MainPanelRequest panels = controller.BuildRequest(DrivingSnapshot(), settings);

    const OverlayRefresh refresh = controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);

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

    const OverlayRefresh refresh = controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true);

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
    const MainPanelRequest panels = controller.BuildRequest(DrivingSnapshot(), settings);

    const OverlayRefresh placed = controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true);
    CHECK(placed.mainX == 300);
    CHECK(placed.mainY == 400);

    settings.position = WindowPosition{-500, 5000, true};
    const OverlayRefresh clamped = controller.Refresh(DrivingSnapshot(), settings, viewport, false, 1000, true);
    CHECK(clamped.mainX == viewport.left);
    CHECK(clamped.mainY == 746);
    CHECK(clamped.cardX == clamped.mainX + kGCardLeft);
    CHECK(clamped.cardY == clamped.mainY - clamped.main.height - kCardGap);

    GameViewport withoutClient = viewport;
    withoutClient.hasClient = false;
    const OverlayRefresh unplaced =
        controller.Refresh(DrivingSnapshot(), settings, withoutClient, false, 2000, true);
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

    const OverlayRefresh refresh = controller.Refresh(DrivingSnapshot(), settings, viewport, false, 0, true);
    CHECK(refresh.showCard);
    CHECK(refresh.cardX == viewport.left + viewport.width - refresh.card.width);
    CHECK(refresh.cardY == viewport.top);
}

TEST_CASE("drag mode asks the host to persist positions while it is on") {
    const SettingsState settings;
    OverlayController controller;
    CHECK_FALSE(controller.DragMode());
    CHECK(controller.ShouldPersistPositions() == PersistPositions::Keep);

    CHECK(controller.ToggleDragMode() == PersistPositions::Save);
    CHECK(controller.DragMode());
    CHECK(controller.ShouldPersistPositions() == PersistPositions::Save);

    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);
    CHECK(controller.ShouldPersistPositions() == PersistPositions::Save);

    CHECK(controller.ToggleDragMode() == PersistPositions::Keep);
    CHECK_FALSE(controller.DragMode());
    CHECK(controller.ShouldPersistPositions() == PersistPositions::Keep);

    controller.ToggleDragMode();
    controller.Reset();
    CHECK(controller.ShouldPersistPositions() == PersistPositions::Keep);
}

TEST_CASE("overlay controller treats visible and dragged overlays as one live overlay state") {
    const SettingsState settings;
    OverlayController controller;
    CHECK_FALSE(controller.OverlaysLive());

    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);
    CHECK(controller.OverlaysLive());

    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), true, 0, true);
    CHECK_FALSE(controller.OverlaysLive());

    controller.ToggleDragMode();
    CHECK(controller.OverlaysLive());

    controller.Refresh(DrivingSnapshot(), settings, MinimizedViewport(), false, 0, true);
    CHECK(controller.OverlaysLive());

    controller.Reset();
    CHECK_FALSE(controller.OverlaysLive());
}

TEST_CASE("the g meter advances only while an overlay is live") {
    OverlayController hidden;
    CHECK(hidden.StepGMeter(Vec2{0.0f, 9.80665f}, true, 1000) == GMeterAdvance::Skipped);
    CHECK_FALSE(hidden.CurrentGForce().available);

    OverlayController visible = LiveController();
    CHECK(visible.StepGMeter(Vec2{0.0f, 9.80665f}, true, 1000) == GMeterAdvance::AdvancedAndShown);
    CHECK(visible.CurrentGForce().available);
    CHECK(visible.StepGMeter(Vec2{0.0f, 9.80665f}, false, 1050) == GMeterAdvance::Advanced);

    OverlayController dragging;
    dragging.ToggleDragMode();
    CHECK(dragging.StepGMeter(Vec2{0.0f, 9.80665f}, true, 1000) == GMeterAdvance::AdvancedAndShown);
    CHECK(dragging.CurrentGForce().available);
}

TEST_CASE("the g meter reading converges on the applied acceleration") {
    OverlayController controller = LiveController();
    CHECK_FALSE(controller.CurrentGForce().available);

    REQUIRE(controller.StepGMeter(Vec2{0.0f, 9.80665f}, true, 1000) == GMeterAdvance::AdvancedAndShown);
    const GForceReading applied = controller.CurrentGForce();
    REQUIRE(applied.available);
    CHECK(applied.bodyG.z == doctest::Approx(1.0f));
    CHECK(applied.magnitude == doctest::Approx(1.0));

    long long now = 1000;
    double previous = applied.magnitude;
    for (int step = 0; step < 8; ++step) {
        now += 50;
        controller.StepGMeter(Vec2{0.0f, 4.903325f}, true, now);
        const double magnitude = controller.CurrentGForce().magnitude;
        CHECK(magnitude < previous);
        CHECK(magnitude > 0.5);
        previous = magnitude;
    }
    CHECK(previous < 0.55);
}

TEST_CASE("the g meter holds its peak and then decays it across the wall clock") {
    OverlayController controller = LiveController();
    long long now = 1000;
    REQUIRE(controller.StepGMeter(Vec2{0.0f, 9.80665f}, true, now) == GMeterAdvance::AdvancedAndShown);
    REQUIRE(controller.CurrentGForce().peak == doctest::Approx(1.0));

    now += 600;
    controller.StepGMeter(Vec2{0.0f, 0.0f}, true, now);
    CHECK(controller.CurrentGForce().peak == doctest::Approx(1.0));
    CHECK(controller.CurrentGForce().magnitude < 1.0);

    now += 4500;
    controller.StepGMeter(Vec2{0.0f, 0.0f}, true, now);
    const GForceReading afterHold = controller.CurrentGForce();
    CHECK(afterHold.peak < 1.0);
    CHECK(afterHold.peak > afterHold.magnitude);

    now += 500;
    controller.StepGMeter(Vec2{0.0f, 0.0f}, true, now);
    const GForceReading decaying = controller.CurrentGForce();
    CHECK(decaying.peak < afterHold.peak);
    CHECK(decaying.peak >= decaying.magnitude);
}

TEST_CASE("the g meter trail keeps its newest samples and drops the oldest") {
    OverlayController controller = LiveController();
    for (int sample = 1; sample <= 40; ++sample) {
        CAPTURE(sample);
        REQUIRE(controller.StepGMeter(Vec2{sample * 9.80665f, 0.0f}, true, 1000) == GMeterAdvance::AdvancedAndShown);
    }

    const GForceReading reading = controller.CurrentGForce();
    REQUIRE(reading.trail.size() >= 2);
    CHECK(reading.trail.size() < 40);
    CHECK(reading.trail.back().x == doctest::Approx(40.0f));
    CHECK(reading.trail.front().x > 1.0f);
    for (size_t index = 1; index < reading.trail.size(); ++index) {
        CAPTURE(index);
        CHECK(reading.trail[index].x > reading.trail[index - 1].x);
    }
}

TEST_CASE("the g meter clears its reading when acceleration is absent") {
    OverlayController controller = LiveController();
    REQUIRE(controller.StepGMeter(Vec2{9.80665f, 0.0f}, true, 1000) == GMeterAdvance::AdvancedAndShown);
    REQUIRE(controller.CurrentGForce().available);
    REQUIRE_FALSE(controller.CurrentGForce().trail.empty());

    controller.StepGMeter(std::nullopt, true, 1050);

    const GForceReading cleared = controller.CurrentGForce();
    CHECK_FALSE(cleared.available);
    CHECK(cleared.trail.empty());
    CHECK(cleared.magnitude == doctest::Approx(0.0));
    CHECK(cleared.peak == doctest::Approx(0.0));
    CHECK_FALSE(controller.BuildRequest(DrivingSnapshot(), SettingsState{}).gForce.available);
}

TEST_CASE("the overlay controller arms the glow timer and re-arms it for a new light state") {
    const SettingsState settings;
    const GameViewport viewport = ClientViewport();
    OverlayController controller;

    CHECK_FALSE(controller.Refresh(TelemetrySnapshot{}, settings, viewport, false, 0, true).startGlow);
    CHECK(controller.Refresh(LowBeamSnapshot(), settings, viewport, false, 1000, true).startGlow);
    CHECK_FALSE(controller.StartGlow(1000, Disarmed));
    CHECK(controller.Refresh(LowBeamSnapshot(), settings, viewport, false, 1016, true).startGlow);
    REQUIRE(controller.StartGlow(1016, Armed));
    CHECK_FALSE(controller.Refresh(LowBeamSnapshot(), settings, viewport, false, 1032, true).startGlow);
    CHECK_FALSE(controller.StartGlow(1048, Armed));

    long long settled = 1016;
    SettleGlow(controller, LowBeamSnapshot(), settled);
    CHECK(controller.StepGlow(LowBeamSnapshot(), settled) == GlowPresentation::Settled);
    CHECK_FALSE(controller.Refresh(LowBeamSnapshot(), settings, viewport, false, settled, true).startGlow);
    CHECK(controller.Refresh(HighBeamSnapshot(), settings, viewport, false, settled, true).startGlow);
    CHECK(controller.StartGlow(settled, Armed));
}

TEST_CASE("the panel glow lights only the strongest lamp") {
    const SettingsState settings;
    OverlayController controller;

    TelemetrySnapshot parking;
    parking.parkingLights = true;
    REQUIRE(controller.StartGlow(0, Armed));
    long long now = 0;
    SettleGlow(controller, parking, now);
    const GlowLevels parkingLevels = controller.BuildRequest(parking, settings).glow;
    CHECK(parkingLevels.Active());
    CHECK(parkingLevels.white > 0.0);
    CHECK(parkingLevels.white < 1.0);
    CHECK(parkingLevels.blue == doctest::Approx(0.0));

    TelemetrySnapshot lowBeam = parking;
    lowBeam.lowBeam = true;
    REQUIRE(controller.StartGlow(now, Armed));
    SettleGlow(controller, lowBeam, now);
    const GlowLevels lowBeamLevels = controller.BuildRequest(lowBeam, settings).glow;
    CHECK(lowBeamLevels.white > parkingLevels.white);
    CHECK(lowBeamLevels.blue == doctest::Approx(0.0));

    TelemetrySnapshot highBeam = lowBeam;
    highBeam.highBeam = true;
    REQUIRE(controller.StartGlow(now, Armed));
    SettleGlow(controller, highBeam, now);
    const GlowLevels highBeamLevels = controller.BuildRequest(highBeam, settings).glow;
    CHECK(highBeamLevels.Active());
    CHECK(highBeamLevels.white == doctest::Approx(0.0));
    CHECK(highBeamLevels.blue > 0.0);
}

TEST_CASE("the panel glow follows each blinker edge independently") {
    const SettingsState settings;
    OverlayController controller;

    TelemetrySnapshot left;
    left.leftBlinker = true;
    REQUIRE(controller.StartGlow(0, Armed));
    long long leftSettled = 0;
    SettleGlow(controller, left, leftSettled);
    const GlowLevels leftLevels = controller.BuildRequest(left, settings).glow;
    CHECK(leftLevels.left == doctest::Approx(1.0));
    CHECK(leftLevels.right == doctest::Approx(0.0));

    TelemetrySnapshot right;
    right.rightBlinker = true;
    REQUIRE(controller.StartGlow(leftSettled, Armed));
    long long rightSettled = leftSettled + 16;
    controller.StepGlow(right, rightSettled);
    const GlowLevels switching = controller.BuildRequest(right, settings).glow;
    CHECK(switching.left > 0.0);
    CHECK(switching.left < 1.0);
    CHECK(switching.right > 0.0);
    CHECK(switching.right < 1.0);

    SettleGlow(controller, right, rightSettled);
    CHECK(rightSettled > leftSettled);
    const GlowLevels rightLevels = controller.BuildRequest(right, settings).glow;
    CHECK(rightLevels.right == doctest::Approx(1.0));
    CHECK(rightLevels.left == doctest::Approx(0.0));
}

TEST_CASE("the panel glow advances at most one frame per step") {
    TelemetrySnapshot lowBeam = DrivingSnapshot();
    lowBeam.lowBeam = true;
    const SettingsState settings;

    OverlayController settled;
    REQUIRE(settled.StartGlow(0, Armed));
    long long settledAt = 0;
    SettleGlow(settled, lowBeam, settledAt);
    const double target = settled.BuildRequest(lowBeam, settings).glow.white;
    REQUIRE(target > 0.0);

    OverlayController controller;
    REQUIRE(controller.StartGlow(0, Armed));
    CHECK(controller.StepGlow(lowBeam, 5000) == GlowPresentation::RePresent);
    const double partial = controller.BuildRequest(lowBeam, settings).glow.white;
    CHECK(partial > 0.0);
    CHECK(partial < target);

    controller.StepGlow(lowBeam, 3000);
    CHECK(controller.BuildRequest(lowBeam, settings).glow.white == doctest::Approx(partial));
}

TEST_CASE("overlay controller reset clears drag mode, the g meter and the glow") {
    const SettingsState settings;
    OverlayController controller;
    controller.ToggleDragMode();
    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);
    REQUIRE(controller.StepGMeter(Vec2{0.0f, 9.80665f}, true, 1000) == GMeterAdvance::AdvancedAndShown);
    REQUIRE(controller.StartGlow(1000, Armed));
    REQUIRE(controller.StepGlow(LowBeamSnapshot(), 1016) == GlowPresentation::RePresent);

    controller.Reset();

    CHECK_FALSE(controller.DragMode());
    CHECK_FALSE(controller.CurrentGForce().available);
    CHECK_FALSE(controller.BuildRequest(DrivingSnapshot(), settings).gForce.available);
    CHECK(controller.StepGMeter(Vec2{0.0f, 9.80665f}, true, 2000) == GMeterAdvance::Skipped);
    CHECK(controller.Refresh(LowBeamSnapshot(), settings, ClientViewport(), false, 0, true).startGlow);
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
    controller.ToggleDragMode();
    controller.Refresh(DrivingSnapshot(), settings, ClientViewport(), false, 0, true);
    REQUIRE(controller.StepGMeter(Vec2{0.0f, 4.903325f}, true, 1000) == GMeterAdvance::AdvancedAndShown);

    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.speedLimitMps = 30.0f;
    snapshot.effectiveThrottle = 0.62f;
    snapshot.effectiveBrake = 0.18f;
    const MainPanelRequest request = controller.BuildRequest(snapshot, settings);

    CHECK(request.dragMode);
    CHECK(request.speedLimitMps == std::optional<float>{30.0f});
    CHECK(request.gForce.available);
    CHECK(request.gForce.bodyG.z == doctest::Approx(0.5f));
    CHECK(request.pedals.throttle == std::optional<float>{0.62f});
    CHECK(request.pedals.brake == std::optional<float>{0.18f});
}

TEST_CASE("overlay controller propagates pedal inputs independently of g force availability") {
    const SettingsState settings;
    OverlayController controller;
    TelemetrySnapshot snapshot = DrivingSnapshot();
    snapshot.effectiveThrottle = 0.4f;
    snapshot.effectiveBrake = std::nullopt;

    const MainPanelRequest request = controller.BuildRequest(snapshot, settings);
    CHECK_FALSE(request.gForce.available);
    CHECK(request.pedals.throttle == std::optional<float>{0.4f});
    CHECK_FALSE(request.pedals.brake.has_value());
}

TEST_CASE("the main panel request carries the overlay settings") {
    SettingsState settings;
    settings.lightTheme = true;
    settings.gMeterSeparate = true;
    settings.showGMeter = false;
    settings.useMph = true;
    settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    settings.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    settings.language = kLanguageCount + 3;

    const MainPanelRequest request = OverlayController{}.BuildRequest(TelemetrySnapshot{}, settings);

    CHECK(request.lightTheme);
    CHECK(request.gMeterSeparate);
    CHECK_FALSE(request.showGMeter);
    CHECK(request.useMph);
    CHECK(request.accelerationUnit == AccelerationUnit::MetersPerSecondSquared);
    CHECK(request.gMeterDisplayMode == GMeterDisplayMode::Detailed);
    CHECK(request.language == kLanguageCount - 1);
    CHECK_FALSE(request.dragMode);
    CHECK_FALSE(request.gForce.available);
    CHECK_FALSE(request.speedLimitMps.has_value());
}

TEST_CASE("detailed mode renders dual independent pedal cursors on the LON bar") {
    MainPanelCompositor compositor;
    MainPanelRequest request;
    request.gMeterDisplayMode = GMeterDisplayMode::Detailed;

    const PanelFrames baseline = compositor.Render(request);
    REQUIRE(baseline.main.Updated());

    SUBCASE("brake and throttle cursors appear simultaneously on the main panel") {
        const uint32_t baseBrk = WindowPixel(baseline.main, 14 + 169, 14 + 74);
        const uint32_t baseThr = WindowPixel(baseline.main, 14 + 216, 14 + 74);

        request.pedals = PedalInput{0.5f, 0.5f};
        const PanelFrames overlap = compositor.Render(request);
        CHECK(overlap.main.Updated());

        const uint32_t ovlBrk = WindowPixel(overlap.main, 14 + 169, 14 + 74);
        const int brkRedDelta = static_cast<int>((ovlBrk >> 16) & 255) - static_cast<int>((baseBrk >> 16) & 255);
        CHECK(brkRedDelta > 120);

        const uint32_t ovlThr = WindowPixel(overlap.main, 14 + 216, 14 + 74);
        const int thrGreenDelta = static_cast<int>((ovlThr >> 8) & 255) - static_cast<int>((baseThr >> 8) & 255);
        CHECK(thrGreenDelta > 100);
    }

    SUBCASE("light theme separated g meter card renders cursors without updating main panel") {
        request.lightTheme = true;
        request.gMeterSeparate = true;
        const PanelFrames lightBase = compositor.Render(request);
        REQUIRE(lightBase.gCard.Updated());
        const uint32_t baseBrk = WindowPixel(lightBase.gCard, 14 + 95, 14 + 74);
        const uint32_t baseThr = WindowPixel(lightBase.gCard, 14 + 142, 14 + 74);

        request.pedals = PedalInput{0.5f, 0.5f};
        const PanelFrames lightOverlap = compositor.Render(request);
        CHECK_FALSE(lightOverlap.main.Updated());
        CHECK(lightOverlap.gCard.Updated());

        const uint32_t ovlBrk = WindowPixel(lightOverlap.gCard, 14 + 95, 14 + 74);
        const int brkRed = static_cast<int>((ovlBrk >> 16) & 255);
        const int brkGreen = static_cast<int>((ovlBrk >> 8) & 255);
        CHECK(brkRed - brkGreen > 100);
        CHECK(ovlBrk != baseBrk);

        const uint32_t ovlThr = WindowPixel(lightOverlap.gCard, 14 + 142, 14 + 74);
        const int thrGreen = static_cast<int>((ovlThr >> 8) & 255);
        const int thrRed = static_cast<int>((ovlThr >> 16) & 255);
        CHECK(thrGreen - thrRed > 80);
        CHECK(ovlThr != baseThr);
    }

    SUBCASE("deadzone and absent inputs keep cursors hidden") {
        const std::vector<uint32_t> basePixels(baseline.main.Pixels(),
            baseline.main.Pixels() + static_cast<size_t>(baseline.main.WindowWidth()) * baseline.main.WindowHeight());
        request.pedals = PedalInput{0.005f, 0.004f};
        const PanelFrames deadzone = compositor.Render(request);
        CHECK(std::equal(basePixels.begin(), basePixels.end(), deadzone.main.Pixels()));
    }

    SUBCASE("classic and compact modes ignore pedal input changes") {
        for (const GMeterDisplayMode mode : {GMeterDisplayMode::Classic, GMeterDisplayMode::Compact}) {
            MainPanelCompositor modeCompositor;
            MainPanelRequest modeRequest;
            modeRequest.gMeterDisplayMode = mode;
            const PanelFrames first = modeCompositor.Render(modeRequest);
            REQUIRE(first.main.Updated());

            modeRequest.pedals = PedalInput{0.8f, 0.4f};
            const PanelFrames second = modeCompositor.Render(modeRequest);
            CHECK_FALSE(second.main.Updated());
        }
    }
}
