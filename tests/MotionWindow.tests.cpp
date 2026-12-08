#include "TestFixtures.h"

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
