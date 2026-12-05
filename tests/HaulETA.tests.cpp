#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "../HaulETA.cpp"
#include "doctest/doctest.h"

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

struct FakeScsApi {
    std::vector<ChannelCall> channels;
    std::vector<EventCall> events;
    std::vector<std::string> logLines;
    std::vector<std::string> rejectNames;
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
    return g_fakeApi->rejectEvents ? SCS_RESULT_not_found : SCS_RESULT_ok;
}

SCSAPI_VOID SCSAPIFUNC FakeLog(const scs_log_type_t, const scs_string_t message) {
    if (g_fakeApi) g_fakeApi->logLines.push_back(message);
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

void PublishAs(const ChannelCall& channel, const char* name, const scs_value_t* value) {
    channel.callback(name, channel.index, value, channel.context);
}

void Publish(const ChannelCall& channel, const scs_value_t* value) {
    PublishAs(channel, channel.name.c_str(), value);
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
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    bool hasOrientation = true;
    Orientation orientation{0.0f, 0.0f, 0.0f};

    MotionStep At(scs_timestamp_t microseconds) const {
        MotionStep copy = *this;
        copy.physicsMicroseconds = microseconds;
        return copy;
    }
    MotionStep Moving(float x, float y, float z) const {
        MotionStep copy = *this;
        copy.velocity = Vec3{x, y, z};
        return copy;
    }
    MotionStep Turned(float heading) const {
        MotionStep copy = *this;
        copy.orientation.heading = heading;
        return copy;
    }
    MotionStep Rolled(float pitch, float roll) const {
        MotionStep copy = *this;
        copy.orientation.pitch = pitch;
        copy.orientation.roll = roll;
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

scs_value_t FVectorValue(const Vec3& vector) {
    scs_value_t result{};
    result.type = SCS_VALUE_TYPE_fvector;
    result.value_fvector.x = vector.x;
    result.value_fvector.y = vector.y;
    result.value_fvector.z = vector.z;
    return result;
}

scs_value_t DPlacementValue(const Orientation& orientation) {
    scs_value_t result{};
    result.type = SCS_VALUE_TYPE_dplacement;
    result.value_dplacement.position.x = 0.0;
    result.value_dplacement.position.y = 0.0;
    result.value_dplacement.position.z = 0.0;
    result.value_dplacement.orientation.heading = orientation.heading;
    result.value_dplacement.orientation.pitch = orientation.pitch;
    result.value_dplacement.orientation.roll = orientation.roll;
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
        const scs_value_t value = step.mistypedVelocity ? U32Value(70) : FVectorValue(step.velocity);
        Publish(*velocity, step.hasVelocity ? &value : nullptr);
    }
    if (placement) {
        const scs_value_t value = DPlacementValue(step.orientation);
        Publish(*placement, step.hasOrientation ? &value : nullptr);
    }
    PublishEvent(fake, SCS_TELEMETRY_EVENT_frame_end);
}

}

TEST_CASE("speed in display units") {
    CHECK(SpeedInUnits(10.0, false) == doctest::Approx(36.0));
    CHECK(SpeedInUnits(10.0, true) == doctest::Approx(22.369362921));
}

TEST_CASE("acceleration in display units") {
    CHECK(AccelerationInUnits(1.0, AccelerationUnit::G) == doctest::Approx(1.0));
    CHECK(AccelerationInUnits(0.5, AccelerationUnit::MetersPerSecondSquared) == doctest::Approx(4.903325));

    wchar_t buffer[16]{};
    FormatAccelerationValue(buffer, _countof(buffer), 0.154, AccelerationUnit::G);
    CHECK(std::wstring(buffer) == L"0.15");
    FormatAccelerationValue(buffer, _countof(buffer), 0.154, AccelerationUnit::MetersPerSecondSquared);
    CHECK(std::wstring(buffer) == L"1.51");
}

TEST_CASE("signed acceleration formatting preserves sign and avoids negative zero") {
    wchar_t buffer[16]{};
    FormatSignedAccelerationValue(buffer, _countof(buffer), 0.16, AccelerationUnit::G);
    CHECK(std::wstring(buffer) == L"+0.16");
    FormatSignedAccelerationValue(buffer, _countof(buffer), -0.06, AccelerationUnit::G);
    CHECK(std::wstring(buffer) == L"-0.06");
    FormatSignedAccelerationValue(buffer, _countof(buffer), 0.0, AccelerationUnit::G);
    CHECK(std::wstring(buffer) == L"0.00");
    FormatSignedAccelerationValue(buffer, _countof(buffer), -0.001, AccelerationUnit::G);
    CHECK(std::wstring(buffer) == L"0.00");
    FormatSignedAccelerationValue(buffer, _countof(buffer), -0.16, AccelerationUnit::MetersPerSecondSquared);
    CHECK(std::wstring(buffer) == L"-1.57");
    FormatSignedAccelerationValue(buffer, _countof(buffer), 0.16, AccelerationUnit::MetersPerSecondSquared);
    CHECK(std::wstring(buffer) == L"+1.57");
}

TEST_CASE("registration") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    REQUIRE(fake.channels.size() == 8);

    CHECK(fake.channels[0].name == "truck.navigation.speed.limit");
    CHECK(fake.channels[0].index == SCS_U32_NIL);
    CHECK(fake.channels[0].type == SCS_VALUE_TYPE_float);
    CHECK(fake.channels[0].flags == SCS_TELEMETRY_CHANNEL_FLAG_no_value);

    CHECK(fake.channels[1].name == "truck.local.velocity.linear");
    CHECK(fake.channels[1].index == SCS_U32_NIL);
    CHECK(fake.channels[1].type == SCS_VALUE_TYPE_fvector);
    CHECK(fake.channels[1].flags == (SCS_TELEMETRY_CHANNEL_FLAG_each_frame | SCS_TELEMETRY_CHANNEL_FLAG_no_value));

    CHECK(fake.channels[2].name == "truck.world.placement");
    CHECK(fake.channels[2].index == SCS_U32_NIL);
    CHECK(fake.channels[2].type == SCS_VALUE_TYPE_dplacement);
    CHECK(fake.channels[2].flags == (SCS_TELEMETRY_CHANNEL_FLAG_each_frame | SCS_TELEMETRY_CHANNEL_FLAG_no_value));

    CHECK(fake.FindEvent(SCS_TELEMETRY_EVENT_started) != nullptr);
    CHECK(fake.FindEvent(SCS_TELEMETRY_EVENT_paused) != nullptr);
    CHECK(fake.FindEvent(SCS_TELEMETRY_EVENT_frame_start) != nullptr);
    CHECK(fake.FindEvent(SCS_TELEMETRY_EVENT_frame_end) != nullptr);
}

TEST_CASE("registration binds the owning instance as the callback context") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    REQUIRE(fake.channels.size() == 8);
    for (const ChannelCall& channel : fake.channels) CHECK(channel.context == &telemetry);
    REQUIRE(fake.events.size() == 4);
    for (const EventCall& entry : fake.events) CHECK(entry.context == &telemetry);
}

TEST_CASE("driving activity is part of the snapshot") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    CHECK_FALSE(telemetry.Read().driverActive);

    PublishEvent(fake, SCS_TELEMETRY_EVENT_started);
    CHECK(telemetry.Read().driverActive);

    PublishEvent(fake, SCS_TELEMETRY_EVENT_paused);
    CHECK_FALSE(telemetry.Read().driverActive);
}

TEST_CASE("reset clears driving activity from the snapshot") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    PublishEvent(fake, SCS_TELEMETRY_EVENT_started);
    REQUIRE(telemetry.Read().driverActive);

    telemetry.Reset();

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

TEST_CASE("driver active") {
    FakeScsApi fake;
    Telemetry telemetry;
    const ChannelCall* channel = ArrangeChannel(fake, telemetry, "truck.navigation.speed.limit");
    REQUIRE(channel != nullptr);
    CHECK_FALSE(telemetry.Read().driverActive);

    PublishEvent(fake, SCS_TELEMETRY_EVENT_started);
    CHECK(telemetry.Read().driverActive);

    PublishEvent(fake, SCS_TELEMETRY_EVENT_paused);
    CHECK_FALSE(telemetry.Read().driverActive);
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

TEST_CASE("a lamp identifies itself independently of the channel name it is called with") {
    FakeScsApi fake;
    Telemetry telemetry;
    const ChannelCall* channel = ArrangeChannel(fake, telemetry, "truck.light.beam.high");
    REQUIRE(channel != nullptr);
    const scs_value_t on = BoolValue(true);

    PublishAs(*channel, SCS_TELEMETRY_TRUCK_CHANNEL_light_low_beam, &on);

    CHECK(telemetry.Read().highBeam);
    CHECK_FALSE(telemetry.Read().lowBeam);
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

TEST_CASE("resetting the lamps does not wake the glow animation") {
    FakeScsApi fake;
    LampObserver observer;
    Telemetry telemetry([&observer] { observer(); });
    const ChannelCall* channel = ArrangeChannel(fake, telemetry, "truck.light.parking");
    REQUIRE(channel != nullptr);
    const scs_value_t on = BoolValue(true);
    Publish(*channel, &on);
    REQUIRE(observer.calls == 1);
    REQUIRE(telemetry.Read().parkingLights);

    telemetry.Reset();

    CHECK(observer.calls == 1);
    CHECK_FALSE(telemetry.Read().parkingLights);
}

TEST_CASE("reset clears every lamp without waking the glow animation") {
    FakeScsApi fake;
    LampObserver observer;
    Telemetry telemetry([&observer] { observer(); });
    REQUIRE(RegisterTelemetry(fake, telemetry));
    const scs_value_t on = BoolValue(true);
    for (const LampChannel& lamp : kLampChannels) {
        const ChannelCall* channel = fake.FindChannel(lamp.name);
        REQUIRE(channel != nullptr);
        Publish(*channel, &on);
    }
    const int wakeups = observer.calls;
    REQUIRE(wakeups == 5);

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

TEST_CASE("a failed blinker channel logs one grouped warning") {
    for (const char* rejected : {"truck.light.lblinker", "truck.light.rblinker"}) {
        CAPTURE(rejected);
        FakeScsApi fake;
        fake.rejectNames = {rejected};
        Telemetry telemetry;

        CHECK(RegisterTelemetry(fake, telemetry));
        REQUIRE(fake.logLines.size() == 1);
        CHECK(fake.logLines[0] == "HaulETA: blinker lamp channels are unavailable; the panel edge will not light up with the indicators.");
    }
}

TEST_CASE("a failed head lamp channel logs one grouped warning") {
    for (const char* rejected : {"truck.light.parking", "truck.light.beam.low", "truck.light.beam.high"}) {
        CAPTURE(rejected);
        FakeScsApi fake;
        fake.rejectNames = {rejected};
        Telemetry telemetry;

        CHECK(RegisterTelemetry(fake, telemetry));
        REQUIRE(fake.logLines.size() == 1);
        CHECK(fake.logLines[0] == "HaulETA: head lamp channels are unavailable; the frame will not light up with the headlights.");
    }
}

TEST_CASE("every failed head lamp channel still logs one grouped warning") {
    FakeScsApi fake;
    fake.rejectNames = {"truck.light.parking", "truck.light.beam.low", "truck.light.beam.high"};
    Telemetry telemetry;

    CHECK(RegisterTelemetry(fake, telemetry));
    REQUIRE(fake.logLines.size() == 1);
    CHECK(fake.logLines[0] == "HaulETA: head lamp channels are unavailable; the frame will not light up with the headlights.");
}

TEST_CASE("registration failure") {
    FakeScsApi fake;
    Telemetry telemetry;
    fake.rejectChannels = true;
    CHECK_FALSE(RegisterTelemetry(fake, telemetry));
    CHECK(fake.logLines.size() == 5);
    for (const std::string& line : fake.logLines) CHECK(line.find("unavailable") != std::string::npos);
    CHECK(fake.logLines[3] == "HaulETA: blinker lamp channels are unavailable; the panel edge will not light up with the indicators.");
    CHECK(fake.logLines[4] == "HaulETA: head lamp channels are unavailable; the frame will not light up with the headlights.");
}

TEST_CASE("g meter jumps on a zero interval") {
    GMeter meter;
    REQUIRE_FALSE(meter.Read().available);

    meter.Advance(Vec2{4.903325f, -9.80665f}, 0.0);

    const GForceReading reading = meter.Read();
    REQUIRE(reading.available);
    CHECK(reading.bodyG.x == doctest::Approx(0.5f));
    CHECK(reading.bodyG.z == doctest::Approx(-1.0f));
    CHECK(reading.magnitude == doctest::Approx(std::hypot(0.5, 1.0)));
}

TEST_CASE("g meter approaches along the smoothing time constant") {
    GMeter meter;
    constexpr double tau = 0.12;
    constexpr double target = 9.80665;

    meter.Advance(Vec2{0.0f, static_cast<float>(target)}, tau);
    CHECK(meter.Read().bodyG.z == doctest::Approx(0.63212056));
    CHECK(meter.Read().bodyG.z < 1.0);

    meter.Advance(Vec2{0.0f, static_cast<float>(target)}, tau);
    CHECK(meter.Read().bodyG.z == doctest::Approx(0.86466472));

    meter.Advance(Vec2{0.0f, static_cast<float>(target)}, tau);
    CHECK(meter.Read().bodyG.z == doctest::Approx(0.95021293));

    GMeter half;
    half.Advance(Vec2{0.0f, static_cast<float>(target)}, tau / 2.0);
    CHECK(half.Read().bodyG.z == doctest::Approx(0.39346934));
    CHECK(half.Read().bodyG.z < 0.63212056);
}

TEST_CASE("g meter holds the peak for its window and then decays") {
    GMeter meter;
    constexpr double target = 9.80665;
    meter.Advance(Vec2{0.0f, static_cast<float>(target)}, 0.0);
    REQUIRE(meter.Read().peak == doctest::Approx(1.0));

    meter.Advance(Vec2{0.0f, 0.0f}, 0.0);
    CHECK(meter.Read().peak == doctest::Approx(1.0));

    for (int step = 0; step < 10; ++step) meter.Advance(Vec2{0.0f, 0.0f}, 0.5);
    CHECK(meter.Read().peak == doctest::Approx(1.0));

    meter.Advance(Vec2{0.0f, 0.0f}, 0.5);
    CHECK(meter.Read().peak == doctest::Approx(0.95));
    CHECK(meter.Read().peak >= meter.Read().magnitude);

    meter.Advance(Vec2{0.0f, 0.0f}, 0.5);
    CHECK(meter.Read().peak == doctest::Approx(0.90));
}

TEST_CASE("g meter measures the peak window on the wall clock across one long interval") {
    GMeter meter;
    constexpr double target = 9.80665;
    meter.Advance(Vec2{0.0f, static_cast<float>(target)}, 0.0);
    REQUIRE(meter.Read().peak == doctest::Approx(1.0));

    meter.Advance(Vec2{0.0f, 0.0f}, 0.6);
    CHECK(meter.Read().peak == doctest::Approx(1.0));

    meter.Advance(Vec2{0.0f, 0.0f}, 4.5);
    CHECK(meter.Read().peak == doctest::Approx(0.95));
    CHECK(meter.Read().peak >= meter.Read().magnitude);
}

TEST_CASE("g meter trail reads oldest to newest and drops the oldest at capacity") {
    GMeter meter;
    for (int step = 1; step <= 24; ++step) meter.Advance(Vec2{step * 9.80665f, 0.0f}, 0.0);

    GForceReading reading = meter.Read();
    REQUIRE(reading.trail.size() == 24);
    CHECK(reading.trail.front().x == doctest::Approx(1.0f));
    CHECK(reading.trail[1].x == doctest::Approx(2.0f));
    CHECK(reading.trail.back().x == doctest::Approx(24.0f));

    meter.Advance(Vec2{25.0f * 9.80665f, 0.0f}, 0.0);

    reading = meter.Read();
    REQUIRE(reading.trail.size() == 24);
    CHECK(reading.trail.front().x == doctest::Approx(2.0f));
    CHECK(reading.trail.back().x == doctest::Approx(25.0f));
}

TEST_CASE("g meter clears the reading and the trail on absent input") {
    GMeter meter;
    meter.Advance(Vec2{9.80665f, 0.0f}, 0.0);
    meter.Advance(Vec2{9.80665f, 0.0f}, 0.05);
    REQUIRE(meter.Read().available);
    REQUIRE(meter.Read().trail.size() == 2);

    meter.Advance(std::nullopt, 0.05);

    const GForceReading reading = meter.Read();
    CHECK_FALSE(reading.available);
    CHECK(reading.trail.empty());
    CHECK(reading.magnitude == doctest::Approx(0.0));
    CHECK(reading.peak == doctest::Approx(0.0));
    CHECK(reading.bodyG.x == doctest::Approx(0.0f));
    CHECK(reading.bodyG.z == doctest::Approx(0.0f));
}

TEST_CASE("first motion frame has no acceleration") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000));
    CHECK_FALSE(telemetry.Read().acceleration.has_value());
}

TEST_CASE("second complete motion frame has acceleration") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000));
    DriveFrame(fake, MotionStep{}.At(2000));
    CHECK(telemetry.Read().acceleration.has_value());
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

struct BendTruthRow {
    float earlierHeading;
    float currentHeading;
    float expectedRight;
    float expectedBack;
};

constexpr BendTruthRow kBendTruth[] = {
    {0.00f, 0.25f, -200.0f, -200.0f},
    {0.50f, 0.25f, 200.0f, -200.0f},
};

}

TEST_CASE("a steady bend produces both truth-table accelerations") {
    for (const BendTruthRow& row : kBendTruth) {
        CAPTURE(row.earlierHeading);
        CAPTURE(row.currentHeading);
        FakeScsApi fake;
        Telemetry telemetry;
        REQUIRE(RegisterTelemetry(fake, telemetry));
        DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.0f, 0.0f, -20.0f).Turned(row.earlierHeading));
        DriveFrame(fake, MotionStep{}.At(1100000).Moving(0.0f, 0.0f, -20.0f).Turned(row.currentHeading));
        const TelemetrySnapshot snapshot = telemetry.Read();
        REQUIRE(snapshot.acceleration.has_value());
        CHECK(snapshot.acceleration->x == doctest::Approx(row.expectedRight));
        CHECK(snapshot.acceleration->z == doctest::Approx(row.expectedBack));
    }
}

TEST_CASE("a quarter turn rotates the earlier velocity by ninety degrees") {
    struct Row {
        float earlierHeading;
        float currentHeading;
    };
    constexpr Row rows[] = {{0.0f, 0.25f}, {0.25f, 0.5f}, {0.75f, 0.0f}};
    for (const Row& row : rows) {
        CAPTURE(row.earlierHeading);
        CAPTURE(row.currentHeading);
        FakeScsApi fake;
        Telemetry telemetry;
        REQUIRE(RegisterTelemetry(fake, telemetry));
        DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.0f, 0.0f, -20.0f).Turned(row.earlierHeading));
        DriveFrame(fake, MotionStep{}.At(1100000).Moving(0.0f, 0.0f, 0.0f).Turned(row.currentHeading));
        const TelemetrySnapshot snapshot = telemetry.Read();
        REQUIRE(snapshot.acceleration.has_value());
        CHECK(std::hypot(snapshot.acceleration->x, snapshot.acceleration->z) == doctest::Approx(200.0f));
    }
}

TEST_CASE("a quarter turn produces the expected acceleration components") {
    FakeScsApi fake;
    Telemetry telemetry;
    REQUIRE(RegisterTelemetry(fake, telemetry));
    DriveFrame(fake, MotionStep{}.At(1000000).Moving(0.0f, 0.0f, -20.0f).Turned(0.0f));
    DriveFrame(fake, MotionStep{}.At(1100000).Moving(0.0f, 0.0f, 0.0f).Turned(0.25f));
    const TelemetrySnapshot snapshot = telemetry.Read();
    REQUIRE(snapshot.acceleration.has_value());
    CHECK(snapshot.acceleration->x == doctest::Approx(-200.0f));
    CHECK(snapshot.acceleration->z == doctest::Approx(0.0f));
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

namespace {

void StepGlow(GlowState& state, const TelemetrySnapshot& snapshot, int steps) {
    for (int step = 0; step < steps; ++step) state.Advance(snapshot, 0.1);
}

}

TEST_CASE("glow state lights only the strongest headlamp") {
    TelemetrySnapshot snapshot;
    snapshot.parkingLights = true;
    GlowState state;
    StepGlow(state, snapshot, 4);
    CHECK(state.Levels().white == doctest::Approx(0.32));
    CHECK(state.Levels().blue == doctest::Approx(0.0));

    snapshot.lowBeam = true;
    StepGlow(state, snapshot, 4);
    CHECK(state.Levels().white == doctest::Approx(0.78));
    CHECK(state.Levels().blue == doctest::Approx(0.0));

    snapshot.highBeam = true;
    StepGlow(state, snapshot, 4);
    CHECK(state.Levels().white == doctest::Approx(0.0));
    CHECK(state.Levels().blue == doctest::Approx(0.9));
}

TEST_CASE("glow state drives each blinker toward its own target") {
    TelemetrySnapshot snapshot;
    snapshot.leftBlinker = true;
    GlowState state;
    StepGlow(state, snapshot, 3);
    CHECK(state.Levels().left == doctest::Approx(1.0));
    CHECK(state.Levels().right == doctest::Approx(0.0));
    CHECK(state.Settled(snapshot));

    snapshot.leftBlinker = false;
    snapshot.rightBlinker = true;
    state.Advance(snapshot, 0.1);
    CHECK(state.Levels().left > 0.0);
    CHECK(state.Levels().left < 1.0);
    CHECK(state.Levels().right == doctest::Approx(1.0));
    CHECK_FALSE(state.Settled(snapshot));

    StepGlow(state, snapshot, 3);
    CHECK(state.Levels().left == doctest::Approx(0.0));
    CHECK(state.Settled(snapshot));
}

TEST_CASE("glow state rises and falls in monotonic steps") {
    TelemetrySnapshot lit;
    lit.leftBlinker = true;
    GlowState state;

    state.Advance(lit, 0.02);
    CHECK(state.Levels().left == doctest::Approx(0.33333333));

    double previous = state.Levels().left;
    for (int step = 0; step < 2; ++step) {
        state.Advance(lit, 0.02);
        CHECK(state.Levels().left > previous);
        CHECK(state.Levels().left <= 1.0);
        previous = state.Levels().left;
    }
    CHECK(previous == doctest::Approx(1.0));

    const TelemetrySnapshot dark;
    state.Advance(dark, 0.02);
    CHECK(state.Levels().left == doctest::Approx(0.90909091));

    previous = state.Levels().left;
    for (int step = 0; step < 4; ++step) {
        state.Advance(dark, 0.02);
        CHECK(state.Levels().left < previous);
        CHECK(state.Levels().left >= 0.0);
        previous = state.Levels().left;
    }
    CHECK(previous > 0.0);

    StepGlow(state, dark, 3);
    CHECK(state.Levels().left == doctest::Approx(0.0));
}

TEST_CASE("glow state clamps a frame to a tenth of a second") {
    TelemetrySnapshot lowBeam;
    lowBeam.lowBeam = true;
    GlowState state;

    state.Advance(lowBeam, 5.0);
    CHECK(state.Levels().white == doctest::Approx(0.55555556));
    CHECK_FALSE(state.Settled(lowBeam));

    state.Advance(lowBeam, 5.0);
    CHECK(state.Levels().white == doctest::Approx(0.78));

    state.Advance(TelemetrySnapshot{}, -2.0);
    CHECK(state.Levels().white == doctest::Approx(0.78));
    CHECK_FALSE(state.Settled(TelemetrySnapshot{}));
}

TEST_CASE("glow state reports settled only when every channel is on target") {
    GlowState state;
    const TelemetrySnapshot dark;
    CHECK(state.Settled(dark));

    TelemetrySnapshot lit;
    lit.leftBlinker = true;
    lit.rightBlinker = true;
    lit.highBeam = true;
    state.Advance(lit, 0.1);
    CHECK_FALSE(state.Settled(lit));

    StepGlow(state, lit, 5);
    CHECK(state.Settled(lit));
    CHECK_FALSE(state.Settled(dark));

    TelemetrySnapshot parking;
    parking.parkingLights = true;
    StepGlow(state, parking, 6);
    CHECK(state.Settled(parking));
    CHECK_FALSE(state.Settled(lit));
}

TEST_CASE("glow state resets every channel") {
    TelemetrySnapshot lit;
    lit.leftBlinker = true;
    lit.rightBlinker = true;
    lit.highBeam = true;
    GlowState state;
    StepGlow(state, lit, 6);
    REQUIRE(state.Settled(lit));
    REQUIRE(state.Levels().Active());

    state.Reset();

    const GlowLevels levels = state.Levels();
    CHECK(levels.white == doctest::Approx(0.0));
    CHECK(levels.blue == doctest::Approx(0.0));
    CHECK(levels.left == doctest::Approx(0.0));
    CHECK(levels.right == doctest::Approx(0.0));
    CHECK_FALSE(levels.Active());
    CHECK_FALSE(state.Settled(lit));
    CHECK(state.Settled(TelemetrySnapshot{}));
}

TEST_CASE("a shape draws only into the target it is given") {
    std::vector<uint32_t> first(6 * 5, 0);
    std::vector<uint32_t> second(6 * 5, 0);
    const PixelTarget firstTarget{first.data(), 6, 5};
    const PixelTarget secondTarget{second.data(), 6, 5};

    BlendPixel(firstTarget, 1, 1, Rgb{255, 0, 0}, 1.0);
    CHECK(first[1 * 6 + 1] == Pack(Rgb{255, 0, 0}));
    CHECK(std::count(second.begin(), second.end(), 0u) == static_cast<long>(second.size()));

    FillShape(firstTarget, 3.0, 3.0, 5.0, 5.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 0, 255}));
    CHECK(first[3 * 6 + 3] == Pack(Rgb{0, 0, 255}));
    CHECK(std::count(second.begin(), second.end(), 0u) == static_cast<long>(second.size()));

    FillShape(secondTarget, 0.0, 0.0, 2.0, 2.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 255, 0}));
    CHECK(second[0] == Pack(Rgb{0, 255, 0}));
    CHECK(first[0] == 0u);
}

TEST_CASE("a shape clips against the size of its target") {
    std::vector<uint32_t> wide(3 * 41, 0xA5A5A5A5u);
    const PixelTarget wideTarget{wide.data(), 3, 2};
    FillShape(wideTarget, 0.0, 0.0, 40.0, 1.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 0, 255}));
    CHECK(wide[0] == Pack(Rgb{0, 0, 255}));
    CHECK(wide[2] == Pack(Rgb{0, 0, 255}));
    CHECK(wide[3] == 0xA5A5A5A5u);
    CHECK(wide[6] == 0xA5A5A5A5u);

    std::vector<uint32_t> tall(3 * 41, 0xA5A5A5A5u);
    const PixelTarget tallTarget{tall.data(), 3, 2};
    FillShape(tallTarget, 0.0, 0.0, 1.0, 40.0,
        [](double, double) { return -1.0; }, Solid(Rgb{0, 0, 255}));
    CHECK(tall[0] == Pack(Rgb{0, 0, 255}));
    CHECK(tall[3] == Pack(Rgb{0, 0, 255}));
    CHECK(tall[1] == 0xA5A5A5A5u);
    CHECK(tall[6] == 0xA5A5A5A5u);
}

TEST_CASE("the layout sizes the main panel and the g meter card") {
    const MainPanelLayout combined(true, false);
    CHECK(combined.MainWidth() == 188);
    CHECK(combined.MainHeight() == 104);
    CHECK(combined.MainWindowWidth() == 216);
    CHECK(combined.MainWindowHeight() == 132);
    CHECK(combined.CardWidth() == 114);
    CHECK(combined.CardWindowWidth() == 142);
    CHECK(combined.CardGap() == 24);
    CHECK(combined.CardOffset() == 74);
    CHECK(combined.GlowMargin() == 14);
    CHECK_FALSE(combined.CardShown());

    const MainPanelLayout separated(true, true);
    CHECK(separated.MainWidth() == 72);
    CHECK(separated.MainWindowWidth() == 100);
    CHECK(separated.CardWidth() == 114);
    CHECK(separated.CardShown());

    const MainPanelLayout hidden(false, false);
    CHECK(hidden.MainWidth() == 72);
    CHECK_FALSE(hidden.CardShown());

    const MainPanelLayout hiddenSeparated(false, true);
    CHECK(hiddenSeparated.MainWidth() == 72);
    CHECK_FALSE(hiddenSeparated.CardShown());

    const MainPanelLayout compactCombined(true, false, GMeterDisplayMode::Compact);
    CHECK(compactCombined.MainWidth() == 200);
    CHECK(compactCombined.MainWindowWidth() == 228);
    CHECK(compactCombined.CardWidth() == 126);
    CHECK(compactCombined.CardWindowWidth() == 154);
    CHECK(compactCombined.CardOffset() == 74);
    CHECK_FALSE(compactCombined.CardShown());

    const MainPanelLayout compactSeparated(true, true, GMeterDisplayMode::Compact);
    CHECK(compactSeparated.MainWidth() == 72);
    CHECK(compactSeparated.CardWidth() == 126);
    CHECK(compactSeparated.CardShown());

    const MainPanelLayout detailedCombined(true, false, GMeterDisplayMode::Detailed);
    CHECK(detailedCombined.MainWidth() == 248);
    CHECK(detailedCombined.MainWindowWidth() == 276);
    CHECK(detailedCombined.CardWidth() == 174);
    CHECK(detailedCombined.CardWindowWidth() == 202);
    CHECK(detailedCombined.CardOffset() == 74);
    CHECK_FALSE(detailedCombined.CardShown());

    const MainPanelLayout detailedSeparated(true, true, GMeterDisplayMode::Detailed);
    CHECK(detailedSeparated.MainWidth() == 72);
    CHECK(detailedSeparated.CardWidth() == 174);
    CHECK(detailedSeparated.CardWindowWidth() == 202);
    CHECK(detailedSeparated.CardShown());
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

TEST_CASE("settings preview reflects theme, visibility, separation, display mode, and units") {
    SettingsMenu menu;
    TelemetrySnapshot snapshot;
    snapshot.speedLimitMps = 25.0f;
    const GForceReading reading = DemoGForceReading();

    SettingsState settings;

    auto capturePreview = [&]() {
        const MenuView view = menu.Render(settings, snapshot, reading);
        REQUIRE(view.Valid());
        std::vector<uint32_t> out;
        out.reserve(static_cast<size_t>(kMenuColumnWidth) * (kMenuTileBottom - kMenuTileTop));
        for (int y = kMenuTileTop + 2; y < kMenuTileBottom - 2; ++y) {
            for (int x = kMenuRightX + 2; x < kMenuRightX + kMenuColumnWidth - 2; ++x) {
                out.push_back(view.Pixels()[static_cast<size_t>(y) * view.Width() + x]);
            }
        }
        return out;
    };

    const std::vector<uint32_t> base = capturePreview();

    settings.lightTheme = true;
    const std::vector<uint32_t> light = capturePreview();
    CHECK(light != base);

    settings.lightTheme = false;
    settings.gMeterDisplayMode = GMeterDisplayMode::Compact;
    const std::vector<uint32_t> compact = capturePreview();
    CHECK(compact != base);

    settings.gMeterDisplayMode = GMeterDisplayMode::Detailed;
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

    settings.gMeterSeparate = true;
    const std::vector<uint32_t> detailedSeparated = capturePreview();
    CHECK(detailedSeparated != detailed);

    settings.lightTheme = true;
    const std::vector<uint32_t> detailedLightSeparated = capturePreview();
    CHECK(detailedLightSeparated != detailedSeparated);

    settings.lightTheme = false;
    settings.gMeterSeparate = false;
    settings.gMeterDisplayMode = GMeterDisplayMode::Compact;
    settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    const std::vector<uint32_t> ms2 = capturePreview();
    CHECK(ms2 != compact);

    settings.useMph = true;
    const std::vector<uint32_t> mph = capturePreview();
    CHECK(mph != ms2);

    settings.gMeterSeparate = true;
    const std::vector<uint32_t> separated = capturePreview();
    CHECK(separated != mph);

    settings.showGMeter = false;
    const std::vector<uint32_t> hidden = capturePreview();
    CHECK(hidden != separated);
}

namespace {

std::wstring TemporaryIniPath(const wchar_t* name) {
    wchar_t tempDir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tempDir) == 0) return std::wstring();
    return std::wstring(tempDir) + name;
}

}

TEST_CASE("settings store loads the documented defaults when the file is missing") {
    const std::wstring iniPath = TemporaryIniPath(L"HaulETA_test_settings_defaults.ini");
    REQUIRE_FALSE(iniPath.empty());
    DeleteFileW(iniPath.c_str());

    const SettingsStore store(iniPath);
    const SettingsState settings = store.Load();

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
    const std::wstring iniPath = TemporaryIniPath(L"HaulETA_test_settings_invalid.ini");
    REQUIRE_FALSE(iniPath.empty());
    DeleteFileW(iniPath.c_str());

    WritePrivateProfileStringW(L"appearance", L"theme", L"7", iniPath.c_str());
    WritePrivateProfileStringW(L"appearance", L"language", L"xx", iniPath.c_str());
    WritePrivateProfileStringW(L"appearance", L"units", L"knots", iniPath.c_str());
    WritePrivateProfileStringW(L"appearance", L"acceleration_units", L"ms3", iniPath.c_str());
    WritePrivateProfileStringW(L"layout", L"gmeter_display", L"unknown", iniPath.c_str());

    const SettingsStore store(iniPath);
    const SettingsState settings = store.Load();

    CHECK_FALSE(settings.lightTheme);
    CHECK(settings.language == 0);
    CHECK_FALSE(settings.useMph);
    CHECK(settings.accelerationUnit == AccelerationUnit::G);
    CHECK(settings.gMeterDisplayMode == GMeterDisplayMode::Classic);

    DeleteFileW(iniPath.c_str());
}

TEST_CASE("settings store reads the legacy window and transparency keys") {
    const std::wstring iniPath = TemporaryIniPath(L"HaulETA_test_settings_legacy.ini");
    REQUIRE_FALSE(iniPath.empty());
    DeleteFileW(iniPath.c_str());

    WritePrivateProfileStringW(L"window", L"x", L"120", iniPath.c_str());
    WritePrivateProfileStringW(L"window", L"y", L"240", iniPath.c_str());
    WritePrivateProfileStringW(L"window", L"saved", L"1", iniPath.c_str());
    WritePrivateProfileStringW(L"transparency", L"eta", L"35", iniPath.c_str());

    SettingsStore store(iniPath);
    SettingsState settings = store.Load();

    CHECK(settings.position.x == 120);
    CHECK(settings.position.y == 240);
    CHECK(settings.position.saved);
    CHECK(settings.transparency == 35);

    WritePrivateProfileStringW(L"simple", L"x", L"10", iniPath.c_str());
    WritePrivateProfileStringW(L"simple", L"y", L"20", iniPath.c_str());
    WritePrivateProfileStringW(L"simple", L"saved", L"1", iniPath.c_str());
    WritePrivateProfileStringW(L"transparency", L"slider", L"12", iniPath.c_str());

    settings = store.Load();

    CHECK(settings.position.x == 10);
    CHECK(settings.position.y == 20);
    CHECK(settings.position.saved);
    CHECK(settings.transparency == 12);

    DeleteFileW(iniPath.c_str());
}

TEST_CASE("settings store clamps transparency to the supported range") {
    const std::wstring iniPath = TemporaryIniPath(L"HaulETA_test_settings_clamp.ini");
    REQUIRE_FALSE(iniPath.empty());
    DeleteFileW(iniPath.c_str());

    SettingsStore store(iniPath);

    WritePrivateProfileStringW(L"transparency", L"slider", L"140", iniPath.c_str());
    CHECK(store.Load().transparency == kMaxTransparency);

    WritePrivateProfileStringW(L"transparency", L"slider", L"-5", iniPath.c_str());
    CHECK(store.Load().transparency == 0);

    WritePrivateProfileStringW(L"transparency", L"slider", L"37", iniPath.c_str());
    CHECK(store.Load().transparency == 37);

    WritePrivateProfileStringW(L"transparency", L"slider", L"opaque", iniPath.c_str());
    CHECK(store.Load().transparency == 0);

    DeleteFileW(iniPath.c_str());
}

TEST_CASE("settings state round-trips through the settings store") {
    const std::wstring iniPath = TemporaryIniPath(L"HaulETA_test_settings_roundtrip.ini");
    REQUIRE_FALSE(iniPath.empty());
    DeleteFileW(iniPath.c_str());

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

    const SettingsStore store(iniPath);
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

    DeleteFileW(iniPath.c_str());
}

TEST_CASE("acceleration unit menu field exposes two options in every language") {
    CHECK(kFieldCount == 5);
    CHECK(MenuOptionCount(kFieldAccelerationUnits) == 2);

    SettingsState settings;

    for (int i = 0; i < kLanguageCount; ++i) {
        settings.language = i;
        CHECK(MenuFieldLabel(TextFor(settings), kFieldUnits) != nullptr);
        CHECK(std::wstring(MenuFieldLabel(TextFor(settings), kFieldUnits)).size() > 0);
        CHECK(MenuFieldLabel(TextFor(settings), kFieldAccelerationUnits) != nullptr);
        CHECK(std::wstring(MenuFieldLabel(TextFor(settings), kFieldAccelerationUnits)).size() > 0);
        CHECK(MenuOptionText(TextFor(settings), kFieldAccelerationUnits, 0) != nullptr);
        CHECK(std::wstring(MenuOptionText(TextFor(settings), kFieldAccelerationUnits, 0)).size() > 0);
        CHECK(MenuOptionText(TextFor(settings), kFieldAccelerationUnits, 1) != nullptr);
        CHECK(std::wstring(MenuOptionText(TextFor(settings), kFieldAccelerationUnits, 1)).size() > 0);
    }

    settings.language = 0;
    settings.accelerationUnit = AccelerationUnit::G;
    CHECK(MenuSelected(settings, kFieldAccelerationUnits) == 0);
    settings.accelerationUnit = AccelerationUnit::MetersPerSecondSquared;
    CHECK(MenuSelected(settings, kFieldAccelerationUnits) == 1);
}

TEST_CASE("g meter display menu field exposes three options in every language and disables when hidden") {
    CHECK(MenuOptionCount(kFieldGMeterDisplay) == 3);

    SettingsState settings;

    for (int i = 0; i < kLanguageCount; ++i) {
        settings.language = i;
        CHECK(MenuFieldLabel(TextFor(settings), kFieldGMeterDisplay) != nullptr);
        CHECK(std::wstring(MenuFieldLabel(TextFor(settings), kFieldGMeterDisplay)).size() > 0);
        const std::wstring opt0 = MenuOptionText(TextFor(settings), kFieldGMeterDisplay, 0);
        const std::wstring opt1 = MenuOptionText(TextFor(settings), kFieldGMeterDisplay, 1);
        const std::wstring opt2 = MenuOptionText(TextFor(settings), kFieldGMeterDisplay, 2);
        CHECK(opt0.size() > 0);
        CHECK(opt1.size() > 0);
        CHECK(opt2.size() > 0);
        CHECK(opt0 != opt1);
        CHECK(opt1 != opt2);
        CHECK(opt0 != opt2);
    }

    settings.language = 0;
    settings.gMeterDisplayMode = GMeterDisplayMode::Classic;
    CHECK(MenuSelected(settings, kFieldGMeterDisplay) == 0);
    settings.gMeterDisplayMode = GMeterDisplayMode::Compact;
    CHECK(MenuSelected(settings, kFieldGMeterDisplay) == 1);
    settings.gMeterDisplayMode = GMeterDisplayMode::Detailed;
    CHECK(MenuSelected(settings, kFieldGMeterDisplay) == 2);

    const RECT showRect = MenuCheckRect(kCheckShowG);
    const RECT fieldRect = MenuFieldRect(kFieldGMeterDisplay);
    const RECT separateRect = MenuCheckRect(kCheckSeparateG);
    CHECK(fieldRect.left == kMenuRightX);
    CHECK(fieldRect.top > showRect.bottom);
    CHECK(fieldRect.bottom < separateRect.top);
}

namespace {

int CenterX(const RECT& r) { return (r.left + r.right) / 2; }
int CenterY(const RECT& r) { return (r.top + r.bottom) / 2; }

}

TEST_CASE("clicking a dropdown opens it without committing settings") {
    SettingsMenu menu;
    SettingsState settings;

    const RECT field = MenuFieldRect(kFieldTheme);
    const MenuAction action = menu.OnLButtonDown(settings, CenterX(field), CenterY(field));

    CHECK(menu.OpenField() == kFieldTheme);
    CHECK(action.repaint);
    CHECK_FALSE(action.commitSettings);
    CHECK_FALSE(action.closeRequested);
    CHECK_FALSE(action.captureMouse);
    CHECK_FALSE(action.releaseMouse);
    CHECK_FALSE(action.applyLiveTransparency);
}

TEST_CASE("selecting a dropdown option applies it and commits settings") {
    SettingsMenu menu;
    SettingsState settings;
    settings.lightTheme = false;

    const RECT field = MenuFieldRect(kFieldTheme);
    menu.OnLButtonDown(settings, CenterX(field), CenterY(field));

    const RECT option = MenuOptionRect(kFieldTheme, 1);
    const MenuAction action = menu.OnLButtonDown(settings, CenterX(option), CenterY(option));

    CHECK(settings.lightTheme);
    CHECK(menu.OpenField() == kHitNone);
    CHECK(action.commitSettings);
    CHECK(action.repaint);
    CHECK_FALSE(action.applyLiveTransparency);
    CHECK_FALSE(action.closeRequested);
}

TEST_CASE("selecting a language option requests the live refresh that carries localized titles") {
    SettingsMenu menu;
    SettingsState settings;

    const RECT field = MenuFieldRect(kFieldLanguage);
    menu.OnLButtonDown(settings, CenterX(field), CenterY(field));

    const RECT option = MenuOptionRect(kFieldLanguage, 2);
    const MenuAction action = menu.OnLButtonDown(settings, CenterX(option), CenterY(option));

    CHECK(settings.language == 2);
    CHECK(action.overlay == OverlayEffect::RetitleAndRepaint);
    CHECK(action.commitSettings);
}

TEST_CASE("the g meter display field is unresponsive while the g meter is hidden") {
    SettingsMenu menu;
    SettingsState settings;
    settings.showGMeter = false;

    const RECT field = MenuFieldRect(kFieldGMeterDisplay);
    const MenuAction action = menu.OnLButtonDown(settings, CenterX(field), CenterY(field));

    CHECK(menu.OpenField() == kHitNone);
    CHECK_FALSE(action.commitSettings);
    CHECK_FALSE(action.closeRequested);

    const RECT option = MenuOptionRect(kFieldGMeterDisplay, 2);
    menu.OnLButtonDown(settings, CenterX(option), CenterY(option));
    CHECK(settings.gMeterDisplayMode == GMeterDisplayMode::Classic);
}

TEST_CASE("clicking outside an open dropdown only closes the dropdown") {
    SettingsMenu menu;
    SettingsState settings;

    const RECT field = MenuFieldRect(kFieldGMeterDisplay);
    menu.OnLButtonDown(settings, CenterX(field), CenterY(field));
    REQUIRE(menu.OpenField() == kFieldGMeterDisplay);

    const RECT show = MenuCheckRect(kCheckShowG);
    const MenuAction action = menu.OnLButtonDown(settings, CenterX(show), CenterY(show));

    CHECK(settings.showGMeter);
    CHECK(menu.OpenField() == kHitNone);
    CHECK_FALSE(action.commitSettings);
    CHECK(action.repaint);
}

TEST_CASE("toggling the show check hides the g meter and commits the layout") {
    SettingsMenu menu;
    SettingsState settings;
    settings.showGMeter = true;

    const RECT show = MenuCheckRect(kCheckShowG);
    const MenuAction action = menu.OnLButtonDown(settings, CenterX(show), CenterY(show));

    CHECK_FALSE(settings.showGMeter);
    CHECK(action.commitSettings);
    CHECK(action.overlay == OverlayEffect::RelayoutAndRaise);
    CHECK(action.repaint);
    CHECK_FALSE(action.closeRequested);
}

TEST_CASE("dragging the slider previews transparency live and commits only on release") {
    SettingsMenu menu;
    SettingsState settings;
    settings.transparency = 40;

    const RECT slider = MenuSliderRect();
    const int pressed = slider.left + 10;
    const MenuAction down = menu.OnLButtonDown(settings, pressed, CenterY(slider));

    CHECK(down.captureMouse);
    CHECK(down.applyLiveTransparency);
    CHECK_FALSE(down.commitSettings);
    CHECK(settings.transparency == 0);

    const MenuAction unchanged = menu.OnLButtonDown(settings, pressed, CenterY(slider));
    CHECK_FALSE(unchanged.applyLiveTransparency);

    const MenuAction move = menu.OnMouseMove(settings, slider.right - 10, CenterY(slider));
    CHECK(move.applyLiveTransparency);
    CHECK(move.repaint);
    CHECK_FALSE(move.commitSettings);
    CHECK(settings.transparency == kMaxTransparency);

    const MenuAction up = menu.OnLButtonUp(settings);
    CHECK(up.commitSettings);
    CHECK(up.releaseMouse);
    CHECK(up.repaint);
    CHECK_FALSE(up.applyLiveTransparency);
    CHECK(settings.transparency == kMaxTransparency);
}

TEST_CASE("a slider drag keeps the thumb hot until the pointer is released") {
    SettingsMenu menu;
    SettingsState settings;

    const RECT slider = MenuSliderRect();
    menu.OnLButtonDown(settings, CenterX(slider), CenterY(slider));
    const MenuAction move = menu.OnMouseMove(settings, slider.left + 10, slider.top - 200);

    CHECK(move.repaint);
    CHECK(menu.HotTarget() == kHitSlider);
}

TEST_CASE("losing the capture during a slider drag commits the settings once") {
    SettingsMenu menu;
    SettingsState settings;

    const RECT slider = MenuSliderRect();
    menu.OnLButtonDown(settings, slider.left + 10, CenterY(slider));
    menu.OnMouseMove(settings, slider.right - 10, CenterY(slider));

    const MenuAction lost = menu.OnCaptureChanged(settings);
    CHECK(lost.commitSettings);
    CHECK_FALSE(lost.releaseMouse);
    CHECK_FALSE(lost.repaint);

    const MenuAction release = menu.OnLButtonUp(settings);
    CHECK_FALSE(release.commitSettings);
    CHECK_FALSE(release.releaseMouse);
}

TEST_CASE("escape closes an open dropdown before it closes the menu") {
    SettingsMenu menu;
    SettingsState settings;

    const RECT field = MenuFieldRect(kFieldUnits);
    menu.OnLButtonDown(settings, CenterX(field), CenterY(field));
    REQUIRE(menu.OpenField() == kFieldUnits);

    const MenuAction closedDropdown = menu.OnKeyDown(settings, VK_ESCAPE);
    CHECK(menu.OpenField() == kHitNone);
    CHECK(closedDropdown.repaint);
    CHECK_FALSE(closedDropdown.closeRequested);

    const MenuAction closedMenu = menu.OnKeyDown(settings, VK_ESCAPE);
    CHECK(closedMenu.closeRequested);
    CHECK(closedMenu.repaint);
}

TEST_CASE("a key other than escape leaves the menu untouched") {
    SettingsMenu menu;
    SettingsState settings;

    const MenuAction action = menu.OnKeyDown(settings, VK_RETURN);
    CHECK_FALSE(action.repaint);
    CHECK_FALSE(action.closeRequested);
}

TEST_CASE("the close and done controls request that the menu closes") {
    SettingsMenu menu;
    SettingsState settings;

    const RECT close = MenuCloseRect();
    const MenuAction closeAction = menu.OnLButtonDown(settings, CenterX(close), CenterY(close));
    CHECK(closeAction.closeRequested);

    const RECT done = MenuDoneRect();
    const MenuAction doneAction = menu.OnLButtonDown(settings, CenterX(done), CenterY(done));
    CHECK(doneAction.closeRequested);
}

TEST_CASE("deactivation closes an open dropdown") {
    SettingsMenu menu;
    SettingsState settings;

    const RECT field = MenuFieldRect(kFieldAccelerationUnits);
    menu.OnLButtonDown(settings, CenterX(field), CenterY(field));
    REQUIRE(menu.OpenField() == kFieldAccelerationUnits);

    const MenuAction action = menu.OnDeactivate(settings);
    CHECK(menu.OpenField() == kHitNone);
    CHECK(action.repaint);

    const MenuAction idle = menu.OnDeactivate(settings);
    CHECK_FALSE(idle.repaint);
}

TEST_CASE("mouse leave clears the hot target") {
    SettingsMenu menu;
    SettingsState settings;

    const RECT done = MenuDoneRect();
    const MenuAction hover = menu.OnMouseMove(settings, CenterX(done), CenterY(done));
    CHECK(menu.HotTarget() == kHitDone);
    CHECK(hover.repaint);

    const MenuAction leave = menu.OnMouseLeave(settings);
    CHECK(menu.HotTarget() == kHitNone);
    CHECK_FALSE(menu.Tracking());
    CHECK(leave.repaint);

    const MenuAction second = menu.OnMouseLeave(settings);
    CHECK_FALSE(second.repaint);
}

TEST_CASE("mouse leave keeps the slider hot during a drag") {
    SettingsMenu menu;
    SettingsState settings;

    const RECT slider = MenuSliderRect();
    menu.OnLButtonDown(settings, CenterX(slider), CenterY(slider));
    menu.OnMouseMove(settings, CenterX(slider), CenterY(slider));

    const MenuAction leave = menu.OnMouseLeave(settings);
    CHECK_FALSE(leave.repaint);
    CHECK(menu.HotTarget() == kHitSlider);
}

TEST_CASE("the caption region excludes the close control and closes over an open dropdown") {
    SettingsMenu menu;
    SettingsState settings;

    CHECK(menu.InCaptionRegion(kMenuPad, 20));
    CHECK_FALSE(menu.InCaptionRegion(CenterX(MenuCloseRect()), CenterY(MenuCloseRect())));
    CHECK_FALSE(menu.InCaptionRegion(kMenuPad, kMenuHeaderHeight + 4));

    const RECT field = MenuFieldRect(kFieldLanguage);
    menu.OnLButtonDown(settings, CenterX(field), CenterY(field));
    CHECK_FALSE(menu.InCaptionRegion(kMenuPad, 20));
}

TEST_CASE("reopening the menu clears the open dropdown and the hot target") {
    SettingsMenu menu;
    SettingsState settings;

    const RECT field = MenuFieldRect(kFieldTheme);
    menu.OnLButtonDown(settings, CenterX(field), CenterY(field));
    const RECT done = MenuDoneRect();
    menu.OnMouseMove(settings, CenterX(done), CenterY(done));
    REQUIRE(menu.OpenField() == kFieldTheme);
    REQUIRE(menu.HotTarget() == kHitDone);

    menu.ResetForOpen();

    CHECK(menu.OpenField() == kHitNone);
    CHECK(menu.HotTarget() == kHitNone);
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
