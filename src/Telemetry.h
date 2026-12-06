#pragma once

#include <functional>
#include <mutex>
#include <optional>

#define scs_telemetry_init scs_telemetry_init_sdk_declaration
#define scs_telemetry_shutdown scs_telemetry_shutdown_sdk_declaration
#include <scssdk_telemetry.h>
#undef scs_telemetry_init
#undef scs_telemetry_shutdown

struct Vec2 {
    float x = 0.0f;
    float z = 0.0f;
    bool operator==(const Vec2& other) const { return x == other.x && z == other.z; }
};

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

struct TelemetrySnapshot {
    std::optional<float> speedLimitMps;
    std::optional<float> effectiveThrottle;
    std::optional<float> effectiveBrake;
    std::optional<Vec2> acceleration;
    bool driverActive = false;
    bool leftBlinker = false;
    bool rightBlinker = false;
    bool parkingLights = false;
    bool lowBeam = false;
    bool highBeam = false;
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

    std::optional<MotionFrame> previous;
};

struct ScsApi {
    scs_telemetry_register_for_channel_t registerForChannel = nullptr;
    scs_telemetry_register_for_event_t registerForEvent = nullptr;
    scs_log_t log = nullptr;
};

class Telemetry {
public:
    explicit Telemetry(std::function<void()> onLampsChanged = {});
    bool Register(const ScsApi& api);
    TelemetrySnapshot Read() const;
    void Reset();

private:
    static Telemetry* Owner(const scs_context_t context);
    static void SCSAPIFUNC StoreSpeedLimit(const scs_string_t name, const scs_u32_t index,
        const scs_value_t* value, const scs_context_t context);
    template <std::optional<float> TelemetrySnapshot::*Field>
    static void SCSAPIFUNC StoreOptionalFloat(const scs_string_t name, const scs_u32_t index,
        const scs_value_t* value, const scs_context_t context);
    static void SCSAPIFUNC StoreDrivingState(const scs_event_t event, const void* eventInfo,
        const scs_context_t context);
    static void SCSAPIFUNC StoreMotionVelocity(const scs_string_t name, const scs_u32_t index,
        const scs_value_t* value, const scs_context_t context);
    static void SCSAPIFUNC StoreMotionPlacement(const scs_string_t name, const scs_u32_t index,
        const scs_value_t* value, const scs_context_t context);
    static void SCSAPIFUNC StoreFrameStart(const scs_event_t event, const void* eventInfo,
        const scs_context_t context);
    static void SCSAPIFUNC StoreFrameEnd(const scs_event_t event, const void* eventInfo,
        const scs_context_t context);
    template <bool TelemetrySnapshot::*Field>
    static void SCSAPIFUNC StoreLamp(const scs_string_t, const scs_u32_t index,
        const scs_value_t* value, const scs_context_t context);

    void SetLamp(bool TelemetrySnapshot::*field, bool lit);
    void SetDriverActive(bool active);
    void PublishSpeedLimit(std::optional<float> speedLimitMps);
    void PublishOptionalFloat(std::optional<float> TelemetrySnapshot::*field, std::optional<float> value);
    void BeginMotionFrame(scs_timestamp_t physicsMicroseconds, bool timerRestart);
    void SetBodyVelocity(std::optional<Vec3> bodyVelocity);
    void SetOrientation(std::optional<Orientation> orientation);
    void EndMotionFrame();

    mutable std::mutex mutex;
    std::function<void()> onLampsChanged;
    TelemetrySnapshot snapshot;
    VehicleBodyAcceleration vehicleBodyAcceleration;
    MotionFrame pendingFrame;
};
