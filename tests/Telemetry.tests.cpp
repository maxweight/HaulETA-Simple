#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "TestFixtures.h"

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
