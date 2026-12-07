#include "Telemetry.h"

#include <cmath>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include <common/scssdk_telemetry_truck_common_channels.h>
#include <common/scssdk_telemetry_common_channels.h>

namespace {

constexpr double kTurnRadians = 6.28318530717958647692;
constexpr double kMotionTimeoutSeconds = 0.25;
constexpr scs_timestamp_t kWindowMicroseconds = 40000;

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Orientation {
    float heading = 0.0f;
    float pitch = 0.0f;
    float roll = 0.0f;
};

struct MotionFrame {
    scs_timestamp_t physicsMicroseconds = 0;
    bool timerRestart = false;
    std::optional<Vec3> bodyVelocity;
    std::optional<Orientation> orientation;
};

class VehicleBodyAcceleration {
public:
    std::optional<Vec2> Step(const MotionFrame& frame);
    void Reset();

private:
    struct Mat3 {
        double m[3][3];
    };

    static double WrapTurns(double turns);
    static Mat3 Multiply(const Mat3& left, const Mat3& right);
    static Mat3 Transpose(const Mat3& value);
    static Mat3 OrientationMatrix(const Orientation& orientation);
    static Vec3 Rotate(const Mat3& matrix, const Vec3& vector);

    std::size_t AnchorIndex() const;

    std::vector<MotionFrame> history;
};

std::size_t VehicleBodyAcceleration::AnchorIndex() const {
    const scs_timestamp_t newest = history.back().physicsMicroseconds;
    if (newest - history.front().physicsMicroseconds < kWindowMicroseconds) return 0;
    const scs_timestamp_t threshold = newest - kWindowMicroseconds;
    std::size_t anchor = 0;
    for (std::size_t index = 0; index < history.size(); ++index)
        if (history[index].physicsMicroseconds <= threshold) anchor = index;
    return anchor;
}

double VehicleBodyAcceleration::WrapTurns(double turns) { return turns - std::floor(turns); }

VehicleBodyAcceleration::Mat3 VehicleBodyAcceleration::Multiply(const Mat3& left, const Mat3& right) {
    Mat3 result{};
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column) {
            double sum = 0.0;
            for (int k = 0; k < 3; ++k) sum += left.m[row][k] * right.m[k][column];
            result.m[row][column] = sum;
        }
    return result;
}

VehicleBodyAcceleration::Mat3 VehicleBodyAcceleration::Transpose(const Mat3& value) {
    Mat3 result{};
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column) result.m[row][column] = value.m[column][row];
    return result;
}

VehicleBodyAcceleration::Mat3 VehicleBodyAcceleration::OrientationMatrix(const Orientation& orientation) {
    const double heading = kTurnRadians * WrapTurns(static_cast<double>(orientation.heading));
    const double pitch = kTurnRadians * static_cast<double>(orientation.pitch);
    const double roll = kTurnRadians * static_cast<double>(orientation.roll);
    const double ch = std::cos(heading), sh = std::sin(heading);
    const double cp = std::cos(pitch), sp = std::sin(pitch);
    const double cr = std::cos(roll), sr = std::sin(roll);
    const Mat3 yaw{ {{ch, 0.0, sh}, {0.0, 1.0, 0.0}, {-sh, 0.0, ch}} };
    const Mat3 pitchRotation{ {{1.0, 0.0, 0.0}, {0.0, cp, -sp}, {0.0, sp, cp}} };
    const Mat3 rollRotation{ {{cr, -sr, 0.0}, {sr, cr, 0.0}, {0.0, 0.0, 1.0}} };
    return Multiply(Multiply(yaw, pitchRotation), rollRotation);
}

Vec3 VehicleBodyAcceleration::Rotate(const Mat3& matrix, const Vec3& vector) {
    const double components[3] = {vector.x, vector.y, vector.z};
    double result[3] = {0.0, 0.0, 0.0};
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column) result[row] += matrix.m[row][column] * components[column];
    return Vec3{static_cast<float>(result[0]), static_cast<float>(result[1]), static_cast<float>(result[2])};
}

std::optional<Vec2> VehicleBodyAcceleration::Step(const MotionFrame& frame) {
    if (frame.timerRestart) {
        Reset();
        return std::nullopt;
    }
    if (!history.empty()) {
        const scs_timestamp_t elapsed = frame.physicsMicroseconds - history.back().physicsMicroseconds;
        if (elapsed <= 0 || static_cast<double>(elapsed) / 1000000.0 > kMotionTimeoutSeconds) {
            Reset();
            return std::nullopt;
        }
    }
    if (!frame.bodyVelocity || !frame.orientation) return std::nullopt;
    history.push_back(frame);
    const std::size_t anchor = AnchorIndex();
    if (anchor + 1 == history.size()) return std::nullopt;
    const MotionFrame& earliest = history[anchor];
    const double interval = (frame.physicsMicroseconds - earliest.physicsMicroseconds) / 1000000.0;
    const Mat3 rotation = Multiply(Transpose(OrientationMatrix(*frame.orientation)),
        OrientationMatrix(*earliest.orientation));
    const Vec3 earlier = Rotate(rotation, *earliest.bodyVelocity);
    const Vec2 reading{static_cast<float>((static_cast<double>(frame.bodyVelocity->x) - earlier.x) / interval),
        static_cast<float>((static_cast<double>(frame.bodyVelocity->z) - earlier.z) / interval)};
    history.erase(history.begin(), history.begin() + static_cast<std::ptrdiff_t>(anchor));
    return reading;
}

void VehicleBodyAcceleration::Reset() {
    history.clear();
}

struct ChannelRegistration {
    const char* name;
    scs_u32_t index;
    scs_value_type_t type;
    scs_u32_t flags;
    scs_telemetry_channel_callback_t callback;
    const char* failureMessage;
};

struct LampGroup {
    const char* failureMessage;
    bool failed = false;
};

struct LampRegistration {
    const char* name;
    scs_telemetry_channel_callback_t callback;
    LampGroup* group;
};

template <typename T, typename Convert>
std::optional<T> ReadOptional(const scs_value_t* value, scs_value_type_t type, Convert convert) {
    if (!value || value->type != type) return std::nullopt;
    return std::optional<T>{convert(*value)};
}

}

struct Telemetry::MotionState {
    void Begin(scs_timestamp_t physicsMicroseconds, bool timerRestart);
    void SetBodyVelocity(const scs_value_t* value);
    void SetOrientation(const scs_value_t* value);
    std::optional<Vec2> End();
    void Reset();

private:
    VehicleBodyAcceleration vehicleBodyAcceleration;
    MotionFrame pendingFrame;
};

void Telemetry::MotionState::Begin(scs_timestamp_t physicsMicroseconds, bool timerRestart) {
    pendingFrame = MotionFrame{};
    pendingFrame.physicsMicroseconds = physicsMicroseconds;
    pendingFrame.timerRestart = timerRestart;
}

void Telemetry::MotionState::SetBodyVelocity(const scs_value_t* value) {
    pendingFrame.bodyVelocity = ReadOptional<Vec3>(value, SCS_VALUE_TYPE_fvector,
        [](const scs_value_t& reading) {
            return Vec3{reading.value_fvector.x, reading.value_fvector.y, reading.value_fvector.z};
        });
}

void Telemetry::MotionState::SetOrientation(const scs_value_t* value) {
    pendingFrame.orientation = ReadOptional<Orientation>(value, SCS_VALUE_TYPE_dplacement,
        [](const scs_value_t& reading) {
            const scs_value_euler_t& euler = reading.value_dplacement.orientation;
            return Orientation{euler.heading, euler.pitch, euler.roll};
        });
}

std::optional<Vec2> Telemetry::MotionState::End() {
    const MotionFrame frame = pendingFrame;
    pendingFrame = MotionFrame{};
    return vehicleBodyAcceleration.Step(frame);
}

void Telemetry::MotionState::Reset() {
    vehicleBodyAcceleration.Reset();
    pendingFrame = MotionFrame{};
}

Telemetry::Telemetry(std::function<void()> lampsChanged)
    : onLampsChanged(std::move(lampsChanged)), motionState(std::make_unique<MotionState>()) {}

Telemetry::~Telemetry() = default;

bool Telemetry::Register(const ScsApi& api) {
    if (!api.registerForChannel || !api.registerForEvent) return false;
    const ChannelRegistration channels[] = {
        {SCS_TELEMETRY_TRUCK_CHANNEL_navigation_speed_limit, SCS_U32_NIL, SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value,
            StoreSpeedLimit, "HaulETA: navigation speed limit channel is unavailable."},
        {SCS_TELEMETRY_TRUCK_CHANNEL_local_linear_velocity, SCS_U32_NIL, SCS_VALUE_TYPE_fvector,
            SCS_TELEMETRY_CHANNEL_FLAG_each_frame | SCS_TELEMETRY_CHANNEL_FLAG_no_value,
            StoreMotionVelocity, "HaulETA: body velocity channel is unavailable; the G-meter will show no values."},
        {SCS_TELEMETRY_TRUCK_CHANNEL_world_placement, SCS_U32_NIL, SCS_VALUE_TYPE_dplacement,
            SCS_TELEMETRY_CHANNEL_FLAG_each_frame | SCS_TELEMETRY_CHANNEL_FLAG_no_value,
            StoreMotionPlacement, "HaulETA: placement channel is unavailable; the G-meter will show no values."},
        {SCS_TELEMETRY_TRUCK_CHANNEL_effective_throttle, SCS_U32_NIL, SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value,
            StoreOptionalFloat<&TelemetrySnapshot::effectiveThrottle>, "HaulETA: effective throttle channel is unavailable."},
        {SCS_TELEMETRY_TRUCK_CHANNEL_effective_brake, SCS_U32_NIL, SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value,
            StoreOptionalFloat<&TelemetrySnapshot::effectiveBrake>, "HaulETA: effective brake channel is unavailable."},
    };
    bool coreChannelsRegistered = true;
    LampGroup blinkerGroup{
        "HaulETA: blinker lamp channels are unavailable; the panel edge will not light up with the indicators."};
    LampGroup headLampGroup{
        "HaulETA: head lamp channels are unavailable; the frame will not light up with the headlights."};
    const LampRegistration lamps[] = {
        {SCS_TELEMETRY_TRUCK_CHANNEL_light_lblinker, &Telemetry::StoreLamp<&TelemetrySnapshot::leftBlinker>, &blinkerGroup},
        {SCS_TELEMETRY_TRUCK_CHANNEL_light_rblinker, &Telemetry::StoreLamp<&TelemetrySnapshot::rightBlinker>, &blinkerGroup},
        {SCS_TELEMETRY_TRUCK_CHANNEL_light_parking, &Telemetry::StoreLamp<&TelemetrySnapshot::parkingLights>, &headLampGroup},
        {SCS_TELEMETRY_TRUCK_CHANNEL_light_low_beam, &Telemetry::StoreLamp<&TelemetrySnapshot::lowBeam>, &headLampGroup},
        {SCS_TELEMETRY_TRUCK_CHANNEL_light_high_beam, &Telemetry::StoreLamp<&TelemetrySnapshot::highBeam>, &headLampGroup},
    };
    for (const ChannelRegistration& channel : channels) {
        if (api.registerForChannel(channel.name, channel.index, channel.type, channel.flags,
                channel.callback, this) != SCS_RESULT_ok) {
            coreChannelsRegistered = false;
            if (api.log) api.log(SCS_LOG_TYPE_warning, channel.failureMessage);
        }
    }
    for (const LampRegistration& lamp : lamps) {
        if (api.registerForChannel(lamp.name, SCS_U32_NIL, SCS_VALUE_TYPE_bool,
                SCS_TELEMETRY_CHANNEL_FLAG_none, lamp.callback, this) != SCS_RESULT_ok)
            lamp.group->failed = true;
    }
    for (const LampGroup* group : {&blinkerGroup, &headLampGroup})
        if (group->failed && api.log) api.log(SCS_LOG_TYPE_warning, group->failureMessage);
    if (api.registerForEvent(SCS_TELEMETRY_EVENT_started, StoreDrivingState, this) != SCS_RESULT_ok ||
        api.registerForEvent(SCS_TELEMETRY_EVENT_paused, StoreDrivingState, this) != SCS_RESULT_ok) {
        if (api.log)
            api.log(SCS_LOG_TYPE_warning, "HaulETA: driving-state events are unavailable; the overlay will remain hidden until gameplay starts.");
    }
    if (api.registerForEvent(SCS_TELEMETRY_EVENT_frame_start, StoreFrameStart, this) != SCS_RESULT_ok ||
        api.registerForEvent(SCS_TELEMETRY_EVENT_frame_end, StoreFrameEnd, this) != SCS_RESULT_ok) {
        if (api.log)
            api.log(SCS_LOG_TYPE_warning, "HaulETA: frame events are unavailable; the G-meter will show no values.");
    }
    return coreChannelsRegistered;
}

Telemetry* Telemetry::Owner(const scs_context_t context) {
    return static_cast<Telemetry*>(context);
}

void SCSAPIFUNC Telemetry::StoreSpeedLimit(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    owner->PublishSpeedLimit(ReadOptional<float>(value, SCS_VALUE_TYPE_float,
        [](const scs_value_t& reading) { return reading.value_float.value; }));
}

template <std::optional<float> TelemetrySnapshot::*Field>
void SCSAPIFUNC Telemetry::StoreOptionalFloat(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    owner->PublishOptionalFloat(Field, ReadOptional<float>(value, SCS_VALUE_TYPE_float,
        [](const scs_value_t& reading) { return reading.value_float.value; }));
}

void SCSAPIFUNC Telemetry::StoreDrivingState(const scs_event_t event, const void*, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    if (event == SCS_TELEMETRY_EVENT_started) owner->SetDriverActive(true);
    else if (event == SCS_TELEMETRY_EVENT_paused) owner->SetDriverActive(false);
}

void SCSAPIFUNC Telemetry::StoreMotionVelocity(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    std::lock_guard<std::mutex> lock(owner->mutex);
    owner->motionState->SetBodyVelocity(value);
}

void SCSAPIFUNC Telemetry::StoreMotionPlacement(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    std::lock_guard<std::mutex> lock(owner->mutex);
    owner->motionState->SetOrientation(value);
}

void SCSAPIFUNC Telemetry::StoreFrameStart(const scs_event_t, const void* const eventInfo, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    const auto* start = static_cast<const scs_telemetry_frame_start_t*>(eventInfo);
    std::lock_guard<std::mutex> lock(owner->mutex);
    if (!start) {
        owner->motionState->Begin(0, true);
        return;
    }
    owner->motionState->Begin(start->paused_simulation_time,
        (start->flags & SCS_TELEMETRY_FRAME_START_FLAG_timer_restart) != 0);
}

void SCSAPIFUNC Telemetry::StoreFrameEnd(const scs_event_t, const void*, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    std::lock_guard<std::mutex> lock(owner->mutex);
    owner->snapshot.acceleration = owner->motionState->End();
}

template <bool TelemetrySnapshot::*Field>
void SCSAPIFUNC Telemetry::StoreLamp(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    owner->SetLamp(Field, value && value->type == SCS_VALUE_TYPE_bool && value->value_bool.value != 0);
}

TelemetrySnapshot Telemetry::Read() const {
    std::lock_guard<std::mutex> lock(mutex);
    return snapshot;
}

void Telemetry::SetLamp(bool TelemetrySnapshot::*field, bool lit) {
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        bool& target = snapshot.*field;
        changed = target != lit;
        target = lit;
    }
    if (changed && onLampsChanged) onLampsChanged();
}

void Telemetry::SetDriverActive(bool active) {
    std::lock_guard<std::mutex> lock(mutex);
    snapshot.driverActive = active;
}

void Telemetry::PublishSpeedLimit(std::optional<float> speedLimitMps) {
    std::lock_guard<std::mutex> lock(mutex);
    snapshot.speedLimitMps = speedLimitMps;
}

void Telemetry::PublishOptionalFloat(std::optional<float> TelemetrySnapshot::*field, std::optional<float> value) {
    std::lock_guard<std::mutex> lock(mutex);
    snapshot.*field = value;
}

void Telemetry::Reset() {
    std::lock_guard<std::mutex> lock(mutex);
    snapshot = TelemetrySnapshot{};
    motionState->Reset();
}
