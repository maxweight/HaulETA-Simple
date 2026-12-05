#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <mutex>
#include <thread>
#include <vector>

#define scs_telemetry_init scs_telemetry_init_sdk_declaration
#define scs_telemetry_shutdown scs_telemetry_shutdown_sdk_declaration
#include <scssdk_telemetry.h>
#undef scs_telemetry_init
#undef scs_telemetry_shutdown
#include <common/scssdk_telemetry_truck_common_channels.h>
#include <common/scssdk_telemetry_common_channels.h>

#pragma comment(lib, "dwmapi.lib")

constexpr double kTurnRadians = 6.28318530717958647692;
constexpr double kMotionTimeoutSeconds = 0.25;

struct Vec2 {
    float x = 0.0f;
    float z = 0.0f;
    bool operator==(const Vec2& other) const { return x == other.x && z == other.z; }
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

namespace {
constexpr double kGravity = 9.80665;
constexpr double kGSmoothingSeconds = 0.12;
constexpr double kGPeakHoldSeconds = 5.0;
constexpr int kGTrailLength = 24;
}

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

void GMeter::Advance(std::optional<Vec2> bodyAcceleration, double wallSeconds) {
    const double wallStep = std::max(wallSeconds, 0.0);
    wallClockSeconds += wallStep;
    if (!bodyAcceleration) {
        Clear();
        return;
    }
    const double step = std::min(wallStep, 0.5);
    available = true;
    const double targetX = bodyAcceleration->x / kGravity;
    const double targetZ = bodyAcceleration->z / kGravity;
    const double blend = step > 0.0 ? 1.0 - std::exp(-step / kGSmoothingSeconds) : 1.0;
    bodyGx += (targetX - bodyGx) * blend;
    bodyGz += (targetZ - bodyGz) * blend;

    const double magnitude = std::hypot(bodyGx, bodyGz);
    if (trail.size() == static_cast<size_t>(kGTrailLength)) trail.erase(trail.begin());
    trail.push_back(Vec2{static_cast<float>(bodyGx), static_cast<float>(bodyGz)});

    if (magnitude >= peak) {
        peak = magnitude;
        peakWallSeconds = wallClockSeconds;
    } else if (wallClockSeconds - peakWallSeconds > kGPeakHoldSeconds) {
        peak = std::max(magnitude, peak - step * 0.1);
    }
}

GForceReading GMeter::Read() const {
    GForceReading reading;
    reading.available = available;
    if (!available) return reading;
    reading.bodyG = Vec2{static_cast<float>(bodyGx), static_cast<float>(bodyGz)};
    reading.magnitude = std::hypot(bodyGx, bodyGz);
    reading.peak = peak;
    reading.trail = trail;
    return reading;
}

void GMeter::Clear() {
    available = false;
    bodyGx = 0.0;
    bodyGz = 0.0;
    peak = 0.0;
    peakWallSeconds = 0.0;
    trail.clear();
}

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

namespace {
constexpr double kParkingGlow = 0.32;
constexpr double kLowBeamGlow = 0.78;
constexpr double kHighBeamGlow = 0.90;
constexpr double kLightRiseSeconds = 0.18;
constexpr double kLightFallSeconds = 0.35;
constexpr double kGlowRiseSeconds = 0.06;
constexpr double kGlowFallSeconds = 0.22;
constexpr double kGlowMaxStepSeconds = 0.10;
}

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

void GlowState::Advance(const TelemetrySnapshot& snapshot, double dt) {
    const double step = std::clamp(dt, 0.0, kGlowMaxStepSeconds);
    const GlowLevels target = Targets(snapshot);
    Step(levels.white, target.white, kLightRiseSeconds, kLightFallSeconds, step);
    Step(levels.blue, target.blue, kLightRiseSeconds, kLightFallSeconds, step);
    Step(levels.left, target.left, kGlowRiseSeconds, kGlowFallSeconds, step);
    Step(levels.right, target.right, kGlowRiseSeconds, kGlowFallSeconds, step);
}

bool GlowState::Settled(const TelemetrySnapshot& snapshot) const {
    const GlowLevels target = Targets(snapshot);
    return levels == target;
}

void GlowState::Reset() {
    levels = GlowLevels{};
}

GlowLevels GlowState::Targets(const TelemetrySnapshot& snapshot) {
    GlowLevels targets;
    if (snapshot.highBeam) targets.blue = kHighBeamGlow;
    else if (snapshot.lowBeam) targets.white = kLowBeamGlow;
    else if (snapshot.parkingLights) targets.white = kParkingGlow;
    targets.left = snapshot.leftBlinker ? 1.0 : 0.0;
    targets.right = snapshot.rightBlinker ? 1.0 : 0.0;
    return targets;
}

void GlowState::Step(double& level, double target, double riseSeconds, double fallSeconds, double dt) {
    if (level < target) level = std::min(target, level + dt / riseSeconds);
    else if (level > target) level = std::max(target, level - dt / fallSeconds);
}

namespace {
constexpr wchar_t kVersionTitle[] = L"HaulETA Simple 0.2.0-beta.1";

constexpr int kSpeedColumnWidth = 72;
constexpr int kGMeterColumnWidth = 116;
constexpr int kCompactGMeterColumnWidth = 128;
constexpr int kDetailedGMeterColumnWidth = 176;
constexpr int kPanelWidth = kSpeedColumnWidth + kGMeterColumnWidth;
constexpr int kCompactPanelWidth = kSpeedColumnWidth + kCompactGMeterColumnWidth;
constexpr int kDetailedPanelWidth = kSpeedColumnWidth + kDetailedGMeterColumnWidth;
constexpr int kPanelHeight = 104;
constexpr double kPanelRadius = 18.0;

constexpr int kSpeedSignX = 12;
constexpr int kSpeedSignY = 16;
constexpr int kSpeedSignSize = 48;

constexpr int kGBezelRadius = 31;
constexpr double kGFaceRadius = 28.0;
constexpr int kGCenterX = kSpeedColumnWidth + 6 + kGBezelRadius;
constexpr int kGCenterY = 61;
constexpr int kGTextLeft = kGCenterX + kGBezelRadius + 3;
constexpr int kCompactTextLeft = kGCenterX + kGBezelRadius + 5;
constexpr int kCompactLeftPad = 4;
constexpr int kCompactRightPad = 12;
constexpr int kDetailedTextLeft = kGCenterX + kGBezelRadius + 6;
constexpr double kGFullScale = 0.5;
constexpr double kGComfortGood = 0.15;
constexpr double kGComfortCaution = 0.30;
constexpr UINT_PTR kGMeterTimerId = 3;
constexpr UINT kGMeterIntervalMs = 50;

constexpr int kGCardLeft = kSpeedColumnWidth + 2;
constexpr int kGCardWidth = kGMeterColumnWidth - 2;
constexpr int kCompactCardWidth = kCompactGMeterColumnWidth - 2;
constexpr int kDetailedCardWidth = kDetailedGMeterColumnWidth - 2;
constexpr int kCardGap = 24;

constexpr int kCarbonTextureId = 101;
constexpr int kDiffuserTextureId = 104;
constexpr int kMetalGMeterTextureId = 105;

constexpr int kGlowMargin = 14;
constexpr UINT kGlowMessage = WM_APP + 1;
constexpr UINT_PTR kGlowTimerId = 2;
}

enum class GMeterDisplayMode { Classic, Compact, Detailed };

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

namespace {
struct Rgb { int r, g, b; };

struct Palette {
    bool light;
    Rgb textLabel;
    Rgb accent;
    Rgb tick;
    double shadowAlpha;
    Rgb rim; double rimAlpha;
};
constexpr Palette kDarkPalette{false, {140, 156, 168}, {64, 196, 255},
    {206, 214, 220}, 0.55, {255, 255, 255}, 0.16};
constexpr Palette kLightPalette{true, {126, 126, 140}, {108, 76, 245},
    {72, 72, 88}, 0.20, {0, 0, 0}, 0.07};
constexpr int kPaperTextureId = 106;

struct UiText {
    const wchar_t* languageName;
    const wchar_t* gForce;
    const wchar_t* peak;
    const wchar_t* kmh;
    const wchar_t* transparencyTitle;
    const wchar_t* background;
    const wchar_t* language;
    const wchar_t* themeDark;
    const wchar_t* themeLight;
    const wchar_t* separateTitle;
    const wchar_t* gMeterSeparate;
    const wchar_t* moveHint;
    const wchar_t* settingsTitle;
    const wchar_t* units;
    const wchar_t* unitKmhOption;
    const wchar_t* unitMphOption;
    const wchar_t* mph;
    const wchar_t* accelerationUnits;
    const wchar_t* unitGOption;
    const wchar_t* unitMps2Option;
    const wchar_t* showTitle;
    const wchar_t* showGMeter;
    const wchar_t* gMeterDisplay;
    const wchar_t* gMeterClassic;
    const wchar_t* gMeterCompact;
    const wchar_t* gMeterDetailed;
    const wchar_t* preview;
    const wchar_t* done;
};

constexpr UiText kTexts[] = {
    {L"English",
        L"G-FORCE", L"MAX", L"km/h", L"Window transparency",
        L"Background", L"Language", L"Dark (carbon)", L"Light",
        L"Separate elements", L"G-meter as a separate element", L"Move: Ctrl+F11, then drag with the mouse", L"Settings",
        L"Speed units", L"Kilometres per hour · km/h", L"Miles per hour · mph", L"mph",
        L"Acceleration units", L"Standard gravity · g", L"Metres per second squared · m/s²",
        L"Show", L"G-meter",
        L"G-meter display", L"Total + Max (Classic)", L"Lat / Lon (Compact)", L"Lat / Lon + Bars (Detailed)",
        L"Preview", L"Done"},
    {L"Magyar",
        L"G-ERŐ", L"MAX", L"km/h", L"Ablak átlátszósága",
        L"Háttér", L"Nyelv", L"Sötét (karbon)", L"Világos",
        L"Külön elemek", L"G-méter külön elemként", L"Áthelyezés: Ctrl+F11, majd húzd az egérrel", L"Beállítások",
        L"Sebesség mértékegysége", L"Kilométer per óra · km/h", L"Mérföld per óra · mph", L"mph",
        L"Gyorsulás mértékegysége", L"Normál nehézségi gyorsulás · g", L"Méter per szekundum négyzet · m/s²",
        L"Megjelenítés", L"G-méter",
        L"G-méter megjelenítése", L"Összes + Max (Klasszikus)", L"Lat / Lon (Kompakt)", L"Lat / Lon + Sávok (Részletes)",
        L"Előnézet", L"Kész"},
    {L"Русский",
        L"ПЕРЕГРУЗКА", L"МАКС", L"км/ч", L"Прозрачность окна",
        L"Фон", L"Язык", L"Тёмный (карбон)", L"Светлый",
        L"Отдельные элементы", L"G-метр отдельным элементом", L"Перемещение: Ctrl+F11, затем перетащите мышью", L"Настройки",
        L"Единицы скорости", L"Километры в час · км/ч", L"Мили в час · миль/ч", L"миль/ч",
        L"Единицы ускорения", L"Ускорение свободного падения · g", L"Метры в секунду в квадрате · m/s²",
        L"Показывать", L"G-метр",
        L"Режим G-метра", L"Общее + Макс (Классика)", L"Lat / Lon (Компакт)", L"Lat / Lon + Шкалы (Подробно)",
        L"Предпросмотр", L"Готово"},
    {L"Türkçe",
        L"G-KUVVETİ", L"MAKS", L"km/s", L"Pencere saydamlığı",
        L"Arka plan", L"Dil", L"Koyu (karbon)", L"Açık",
        L"Ayrı öğeler", L"G-metre ayrı öğe olarak", L"Taşıma: Ctrl+F11, ardından fareyle sürükleyin", L"Ayarlar",
        L"Hız birimleri", L"Kilometre/saat · km/s", L"Mil/saat · mph", L"mph",
        L"İvme birimleri", L"Standart yerçekimi · g", L"Metre bölü saniye kare · m/s²",
        L"Göster", L"G-metre",
        L"G-metre görünümü", L"Toplam + Maks (Klasik)", L"Lat / Lon (Kompakt)", L"Lat / Lon + Çubuklar (Detaylı)",
        L"Önizleme", L"Tamam"},
    {L"Deutsch",
        L"G-KRAFT", L"MAX", L"km/h", L"Fenstertransparenz",
        L"Hintergrund", L"Sprache", L"Dunkel (Carbon)", L"Hell",
        L"Separate Elemente", L"G-Meter als separates Element", L"Verschieben: Strg+F11, dann mit der Maus ziehen", L"Einstellungen",
        L"Geschwindigkeitseinheiten", L"Kilometer pro Stunde · km/h", L"Meilen pro Stunde · mph", L"mph",
        L"Beschleunigungseinheiten", L"Fallbeschleunigung · g", L"Meter pro Sekunde im Quadrat · m/s²",
        L"Anzeigen", L"G-Meter",
        L"G-Meter-Anzeige", L"Gesamt + Max (Klassisch)", L"Lat / Lon (Kompakt)", L"Lat / Lon + Balken (Detail)",
        L"Vorschau", L"Fertig"},
    {L"Polski",
        L"SIŁA G", L"MAKS", L"km/h", L"Przezroczystość okna",
        L"Tło", L"Język", L"Ciemny (karbon)", L"Jasny",
        L"Osobne elementy", L"G-metr jako osobny element", L"Przenoszenie: Ctrl+F11, potem przeciągnij myszą", L"Ustawienia",
        L"Jednostki prędkości", L"Kilometry na godzinę · km/h", L"Mile na godzinę · mph", L"mph",
        L"Jednostki przyspieszenia", L"Przyspieszenie ziemskie · g", L"Metry na sekundę do kwadratu · m/s²",
        L"Pokaż", L"G-metr",
        L"Tryb G-metru", L"Suma + Maks (Klasyczny)", L"Lat / Lon (Kompaktowy)", L"Lat / Lon + Paski (Szczegółowy)",
        L"Podgląd", L"Gotowe"},
};
constexpr int kLanguageCount = static_cast<int>(sizeof(kTexts) / sizeof(kTexts[0]));
constexpr const wchar_t* kLanguageCodes[] = {L"en", L"hu", L"ru", L"tr", L"de", L"pl"};
static_assert(sizeof(kLanguageCodes) / sizeof(kLanguageCodes[0]) == sizeof(kTexts) / sizeof(kTexts[0]), "one code per language");

struct GMeterDisplayModeEntry {
    GMeterDisplayMode mode;
    const wchar_t* iniValue;
    const wchar_t* UiText::* label;
};

constexpr GMeterDisplayModeEntry kGMeterDisplayModes[] = {
    {GMeterDisplayMode::Classic, L"classic", &UiText::gMeterClassic},
    {GMeterDisplayMode::Compact, L"compact", &UiText::gMeterCompact},
    {GMeterDisplayMode::Detailed, L"detailed", &UiText::gMeterDetailed},
};
constexpr int kGMeterDisplayModeCount = static_cast<int>(sizeof(kGMeterDisplayModes) / sizeof(kGMeterDisplayModes[0]));

enum class AccelerationUnit { G, MetersPerSecondSquared };

constexpr double SpeedInUnits(double metresPerSecond, bool useMph) { return metresPerSecond * (useMph ? 2.2369362921 : 3.6); }
const wchar_t* SpeedUnitText(const UiText* text, bool useMph) { return useMph ? text->mph : text->kmh; }
constexpr double AccelerationInUnits(double g, AccelerationUnit unit) {
    return unit == AccelerationUnit::MetersPerSecondSquared ? g * kGravity : g;
}
void FormatAccelerationValue(wchar_t* buffer, size_t count, double g, AccelerationUnit unit) {
    _snwprintf_s(buffer, count, _TRUNCATE, L"%.2f", AccelerationInUnits(g, unit));
}
void FormatSignedAccelerationValue(wchar_t* buffer, size_t count, double g, AccelerationUnit unit) {
    const double value = AccelerationInUnits(g, unit);
    wchar_t digits[16]{};
    _snwprintf_s(digits, _countof(digits), _TRUNCATE, L"%.2f", std::abs(value));
    if (wcscmp(digits, L"0.00") == 0) {
        _snwprintf_s(buffer, count, _TRUNCATE, L"0.00");
        return;
    }
    _snwprintf_s(buffer, count, _TRUNCATE, L"%c%ls", value < 0.0 ? L'-' : L'+', digits);
}
constexpr Rgb kGood{88, 214, 140};
constexpr Rgb kCaution{255, 184, 64};
constexpr Rgb kWarning{255, 84, 84};

constexpr UINT_PTR kTimerId = 1;
constexpr UINT kMoveHotkeyId = 1;
constexpr UINT kOpacityHotkeyId = 2;
constexpr int kMaxTransparency = 80;
constexpr int kDefaultTransparency = 4;
constexpr int kOpacityMenuWidth = 760;
constexpr int kOpacityMenuHeight = 712;
constexpr double kPi = 3.14159265358979323846;

std::atomic<bool> g_running{false};

scs_log_t g_log = nullptr;

void LogWarning(const char* message) {
    if (g_log) g_log(SCS_LOG_TYPE_warning, message);
}

std::thread g_windowThread;
std::atomic<HWND> g_window{nullptr};
HWND g_opacityMenu = nullptr;
HINSTANCE g_module = nullptr;
HWND g_gameWindow = nullptr;
struct WindowPosition { int x; int y; bool saved; };

struct SettingsState {
    int language = 0;
    bool useMph = false;
    AccelerationUnit accelerationUnit = AccelerationUnit::G;
    bool lightTheme = false;
    int transparency = kDefaultTransparency;
    WindowPosition position{0, 0, false};
    WindowPosition gMeterPosition{0, 0, false};
    bool gMeterSeparate = false;
    bool showGMeter = true;
    GMeterDisplayMode gMeterDisplayMode = GMeterDisplayMode::Classic;
};

class SettingsStore {
public:
    explicit SettingsStore(std::wstring file) : path(std::move(file)) {}
    SettingsState Load() const;
    void Save(const SettingsState& settings) const;

private:
    std::wstring path;
};

int ReadIniInt(const wchar_t* file, const wchar_t* section, const wchar_t* key, int fallback) {
    return static_cast<int>(GetPrivateProfileIntW(section, key, fallback, file));
}

std::wstring ReadIniText(const wchar_t* file, const wchar_t* section, const wchar_t* key, const wchar_t* fallback) {
    wchar_t value[16]{};
    GetPrivateProfileStringW(section, key, fallback, value, _countof(value), file);
    return std::wstring(value);
}

bool IniTextEquals(const wchar_t* file, const wchar_t* section, const wchar_t* key,
    const wchar_t* fallback, const wchar_t* expected) {
    return _wcsicmp(ReadIniText(file, section, key, fallback).c_str(), expected) == 0;
}

WindowPosition ReadIniPosition(const wchar_t* file, const wchar_t* section, WindowPosition fallback) {
    return WindowPosition{ReadIniInt(file, section, L"x", fallback.x),
        ReadIniInt(file, section, L"y", fallback.y),
        ReadIniInt(file, section, L"saved", fallback.saved ? 1 : 0) != 0};
}

void WriteIniInt(const wchar_t* file, const wchar_t* section, const wchar_t* key, int value) {
    wchar_t text[32]{};
    _itow_s(value, text, 10);
    WritePrivateProfileStringW(section, key, text, file);
}

void WriteIniText(const wchar_t* file, const wchar_t* section, const wchar_t* key, const wchar_t* value) {
    WritePrivateProfileStringW(section, key, value, file);
}

void WriteIniPosition(const wchar_t* file, const wchar_t* section, WindowPosition position) {
    WriteIniInt(file, section, L"x", position.x);
    WriteIniInt(file, section, L"y", position.y);
    WriteIniInt(file, section, L"saved", position.saved ? 1 : 0);
}

const wchar_t* GMeterDisplayModeValue(GMeterDisplayMode mode) {
    for (const GMeterDisplayModeEntry& entry : kGMeterDisplayModes)
        if (entry.mode == mode) return entry.iniValue;
    return kGMeterDisplayModes[0].iniValue;
}

GMeterDisplayMode GMeterDisplayModeFrom(const std::wstring& value) {
    for (const GMeterDisplayModeEntry& entry : kGMeterDisplayModes)
        if (_wcsicmp(value.c_str(), entry.iniValue) == 0) return entry.mode;
    return kGMeterDisplayModes[0].mode;
}

SettingsState SettingsStore::Load() const {
    SettingsState settings;
    if (path.empty()) return settings;
    const wchar_t* file = path.c_str();
    const WindowPosition legacyWindow{ReadIniInt(file, L"window", L"x", 0),
        ReadIniInt(file, L"window", L"y", 0), ReadIniInt(file, L"window", L"saved", 0) != 0};
    settings.position = ReadIniPosition(file, L"simple", legacyWindow);
    const int legacyTransparency = ReadIniInt(file, L"transparency", L"eta", settings.transparency);
    settings.transparency = std::clamp(ReadIniInt(file, L"transparency", L"slider", legacyTransparency),
        0, kMaxTransparency);
    settings.gMeterPosition = ReadIniPosition(file, L"gmeter", WindowPosition{0, 0, false});
    settings.gMeterSeparate = ReadIniInt(file, L"layout", L"gmeter_separate", 0) != 0;
    settings.showGMeter = ReadIniInt(file, L"layout", L"show_gmeter", 1) != 0;
    settings.gMeterDisplayMode = GMeterDisplayModeFrom(ReadIniText(file, L"layout", L"gmeter_display",
        kGMeterDisplayModes[0].iniValue));
    settings.useMph = IniTextEquals(file, L"appearance", L"units", L"kmh", L"mph");
    settings.accelerationUnit = IniTextEquals(file, L"appearance", L"acceleration_units", L"g", L"ms2")
        ? AccelerationUnit::MetersPerSecondSquared
        : AccelerationUnit::G;
    settings.lightTheme = ReadIniInt(file, L"appearance", L"theme", 0) == 1;
    const std::wstring code = ReadIniText(file, L"appearance", L"language", L"en");
    settings.language = 0;
    for (int i = 0; i < kLanguageCount; ++i)
        if (_wcsicmp(code.c_str(), kLanguageCodes[i]) == 0) settings.language = i;
    return settings;
}

void SettingsStore::Save(const SettingsState& settings) const {
    if (path.empty()) return;
    const wchar_t* file = path.c_str();
    const int language = std::clamp(settings.language, 0, kLanguageCount - 1);
    WriteIniText(file, L"appearance", L"theme", settings.lightTheme ? L"1" : L"0");
    WriteIniText(file, L"appearance", L"language", kLanguageCodes[language]);
    WriteIniText(file, L"appearance", L"units", settings.useMph ? L"mph" : L"kmh");
    WriteIniText(file, L"appearance", L"acceleration_units",
        settings.accelerationUnit == AccelerationUnit::MetersPerSecondSquared ? L"ms2" : L"g");
    WriteIniText(file, L"layout", L"gmeter_separate", settings.gMeterSeparate ? L"1" : L"0");
    WriteIniText(file, L"layout", L"show_gmeter", settings.showGMeter ? L"1" : L"0");
    WriteIniText(file, L"layout", L"gmeter_display", GMeterDisplayModeValue(settings.gMeterDisplayMode));
    WriteIniInt(file, L"transparency", L"slider", settings.transparency);
    WriteIniPosition(file, L"simple", settings.position);
    WriteIniPosition(file, L"gmeter", settings.gMeterPosition);
}

SettingsState g_settings;

const Palette& PaletteFor(const SettingsState& settings) {
    return settings.lightTheme ? kLightPalette : kDarkPalette;
}

int LanguageIndex(const SettingsState& settings) {
    return std::clamp(settings.language, 0, kLanguageCount - 1);
}

const UiText* TextFor(const SettingsState& settings) { return &kTexts[LanguageIndex(settings)]; }

bool GMeterCardShown(const SettingsState& settings) {
    return settings.showGMeter && settings.gMeterSeparate;
}

HWND g_gWindow = nullptr;

struct Fonts {
    HFONT menuTitle = nullptr;
    HFONT menuLabel = nullptr;
    HFONT menuValue = nullptr;
    HFONT menuSmall = nullptr;
    HFONT menuHint = nullptr;

    void Create();
    void Destroy();
};

long long SteadyMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::wstring SettingsPath() {
    wchar_t base[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (!n || n >= MAX_PATH) return L"";
    std::wstring folder = std::wstring(base) + L"\\HaulETA-Simple";
    CreateDirectoryW(folder.c_str(), nullptr);
    return folder + L"\\settings.ini";
}

SettingsStore& HostSettingsStore() {
    static SettingsStore store(SettingsPath());
    return store;
}

void SavePositions(SettingsState& settings) {
    auto capture = [](HWND window, WindowPosition fallback) {
        RECT r{};
        if (!window || !GetWindowRect(window, &r)) return fallback;
        return WindowPosition{r.left + kGlowMargin, r.top + kGlowMargin, true};
    };
    if (HWND main = g_window.load()) settings.position = capture(main, settings.position);
    if (GMeterCardShown(settings) && g_gWindow && IsWindowVisible(g_gWindow))
        settings.gMeterPosition = capture(g_gWindow, settings.gMeterPosition);
    HostSettingsStore().Save(settings);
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

void WakeGlowAnimation() {
    if (HWND window = g_window.load()) PostMessageW(window, kGlowMessage, 0, 0);
}

Telemetry g_telemetry(WakeGlowAnimation);

bool FontInstalled(const wchar_t* face) {
    LOGFONTW query{};
    query.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(query.lfFaceName, face, _TRUNCATE);
    bool found = false;
    HDC screen = GetDC(nullptr);
    if (!screen) return false;
    EnumFontFamiliesExW(screen, &query,
        [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM found) -> int {
            *reinterpret_cast<bool*>(found) = true;
            return 0;
        }, reinterpret_cast<LPARAM>(&found), 0);
    ReleaseDC(nullptr, screen);
    return found;
}

HFONT MakeFont(int height, bool semibold) {
    static const bool hasBahnschrift = FontInstalled(L"Bahnschrift");
    static const bool hasBahnschriftSemiBold = FontInstalled(L"Bahnschrift SemiBold");
    const wchar_t* face = L"Segoe UI";
    int weight = semibold ? FW_SEMIBOLD : FW_NORMAL;
    if (semibold && hasBahnschriftSemiBold) {
        face = L"Bahnschrift SemiBold";
        weight = FW_NORMAL;
    } else if (hasBahnschrift) {
        face = L"Bahnschrift";
    }
    return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, face);
}

COLORREF Ref(Rgb c) { return RGB(c.r, c.g, c.b); }

void Fonts::Create() {
    menuTitle = MakeFont(20, true);
    menuLabel = MakeFont(16, false);
    menuValue = MakeFont(16, true);
    menuSmall = MakeFont(13, true);
    menuHint = MakeFont(14, false);
}

void Fonts::Destroy() {
    HFONT* all[] = {&menuTitle, &menuLabel, &menuValue, &menuSmall, &menuHint};
    for (HFONT* font : all) {
        if (*font) DeleteObject(*font);
        *font = nullptr;
    }
}

Rgb Mix(Rgb a, Rgb b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return {static_cast<int>(std::lround(a.r + (static_cast<double>(b.r) - a.r) * t)),
        static_cast<int>(std::lround(a.g + (static_cast<double>(b.g) - a.g) * t)),
        static_cast<int>(std::lround(a.b + (static_cast<double>(b.b) - a.b) * t))};
}

constexpr Rgb Scale(Rgb c, double factor) {
    return {std::clamp(static_cast<int>(c.r * factor), 0, 255),
        std::clamp(static_cast<int>(c.g * factor), 0, 255),
        std::clamp(static_cast<int>(c.b * factor), 0, 255)};
}

struct Texture {
    int width = 0;
    int height = 0;
    std::vector<uint32_t> pixels;
    bool Valid() const { return width > 0 && height > 0; }
    Rgb At(int x, int y) const {
        const uint32_t p = pixels[static_cast<size_t>(std::clamp(y, 0, height - 1)) * width +
            std::clamp(x, 0, width - 1)];
        return {static_cast<int>((p >> 16) & 255), static_cast<int>((p >> 8) & 255), static_cast<int>(p & 255)};
    }
};

struct PanelFonts {
    HFONT label = nullptr;
    HFONT gForcePeak = nullptr;
    HFONT smallLabel = nullptr;
    HFONT unit = nullptr;
    HFONT limit = nullptr;
    HFONT limitWide = nullptr;
    HFONT gForceValue = nullptr;
    HFONT compactHeader = nullptr;
    HFONT compactHeaderNarrow = nullptr;
    HFONT compactLabel = nullptr;
    HFONT compactValue = nullptr;
    HFONT detailedValue = nullptr;
};

struct PanelPaint {
    Palette palette = kDarkPalette;
    const UiText* text = &kTexts[0];
    bool useMph = false;
    AccelerationUnit accelerationUnit = AccelerationUnit::G;
    GMeterDisplayMode gMeterDisplayMode = GMeterDisplayMode::Classic;
    int compositeWidth = kPanelWidth;
    bool dragMode = false;
    PanelFonts fonts;
    const Texture* carbon = nullptr;
    const Texture* metal = nullptr;
    const Texture* paper = nullptr;
    const Texture* diffuser = nullptr;
    double diffuserMean = 0.0;
};

class Canvas {
public:
    Canvas() = default;
    ~Canvas() { Reset(); }
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    Canvas(Canvas&& other) noexcept { Adopt(other); }
    Canvas& operator=(Canvas&& other) noexcept {
        if (this != &other) {
            Reset();
            Adopt(other);
        }
        return *this;
    }

    bool Create(int width, int height) {
        if (device && pixelWidth == width && pixelHeight == height) return true;
        Reset();
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC context = CreateCompatibleDC(nullptr);
        HBITMAP buffer = context ? CreateDIBSection(context, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (!context || !buffer || !bits) {
            if (buffer) DeleteObject(buffer);
            if (context) DeleteDC(context);
            return false;
        }
        device = context;
        surface = buffer;
        restore = SelectObject(device, surface);
        pixelData = static_cast<uint32_t*>(bits);
        pixelWidth = width;
        pixelHeight = height;
        SetBkMode(device, TRANSPARENT);
        return true;
    }

    void Reset() {
        if (device) {
            if (restore) SelectObject(device, restore);
            if (surface) DeleteObject(surface);
            DeleteDC(device);
        }
        Forget();
    }

    HDC Dc() const { return device; }
    uint32_t* Pixels() const { return pixelData; }

private:
    void Adopt(Canvas& other) noexcept {
        device = other.device;
        surface = other.surface;
        restore = other.restore;
        pixelData = other.pixelData;
        pixelWidth = other.pixelWidth;
        pixelHeight = other.pixelHeight;
        other.Forget();
    }

    void Forget() noexcept {
        device = nullptr;
        surface = nullptr;
        restore = nullptr;
        pixelData = nullptr;
        pixelWidth = 0;
        pixelHeight = 0;
    }

    HDC device = nullptr;
    HBITMAP surface = nullptr;
    HGDIOBJ restore = nullptr;
    uint32_t* pixelData = nullptr;
    int pixelWidth = 0;
    int pixelHeight = 0;
};

constexpr Rgb kGlowHalo{255, 166, 34};
constexpr Rgb kGlowRim{255, 190, 72};
constexpr Rgb kLightWhiteHalo{226, 236, 255};
constexpr Rgb kLightWhiteRim{238, 244, 255};
constexpr Rgb kLightBlueHalo{52, 132, 255};
constexpr Rgb kLightBlueRim{96, 166, 255};

struct GlowColumn { double level; double r, g, b; double rimR, rimG, rimB; };

struct Surface {
    int width = 0, height = 0;
    int windowWidth = 0, windowHeight = 0;
    std::vector<uint32_t> panel;
    std::vector<uint8_t> mask;
    std::vector<float> inner;
    std::vector<float> halo;
    std::vector<float> shadow;
    std::vector<float> leftSide, rightSide;
    std::vector<GlowColumn> columns;
    bool glowActive = false;
    Canvas frame;
};

Texture LoadTexture(HINSTANCE module, int resourceId) {
    Texture texture;
    HBITMAP bitmap = static_cast<HBITMAP>(LoadImageW(module, MAKEINTRESOURCEW(resourceId),
        IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
    if (!bitmap) return texture;
    BITMAP info{};
    if (GetObjectW(bitmap, sizeof(info), &info) && info.bmWidth > 0 && info.bmHeight > 0) {
        BITMAPINFO request{};
        request.bmiHeader.biSize = sizeof(request.bmiHeader);
        request.bmiHeader.biWidth = info.bmWidth;
        request.bmiHeader.biHeight = -info.bmHeight;
        request.bmiHeader.biPlanes = 1;
        request.bmiHeader.biBitCount = 32;
        request.bmiHeader.biCompression = BI_RGB;
        texture.pixels.resize(static_cast<size_t>(info.bmWidth) * info.bmHeight);
        HDC screen = GetDC(nullptr);
        const int lines = screen ? GetDIBits(screen, bitmap, 0, info.bmHeight, texture.pixels.data(),
            &request, DIB_RGB_COLORS) : 0;
        if (screen) ReleaseDC(nullptr, screen);
        if (lines == info.bmHeight) {
            texture.width = info.bmWidth;
            texture.height = info.bmHeight;
        } else {
            texture.pixels.clear();
        }
    }
    DeleteObject(bitmap);
    return texture;
}

uint32_t Pack(Rgb c) {
    return (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | static_cast<uint32_t>(c.b);
}

struct PixelTarget { uint32_t* pixels = nullptr; int width = 0; int height = 0; };

void BlendPixel(PixelTarget target, int x, int y, Rgb c, double alpha) {
    if (alpha <= 0.0 || !target.pixels || x < 0 || y < 0 || x >= target.width || y >= target.height) return;
    uint32_t& p = target.pixels[static_cast<size_t>(y) * target.width + x];
    const Rgb under{static_cast<int>((p >> 16) & 255), static_cast<int>((p >> 8) & 255), static_cast<int>(p & 255)};
    p = Pack(Mix(under, c, std::min(alpha, 1.0)));
}

template <typename Sdf, typename Color>
void FillShape(PixelTarget target, double left, double top, double right, double bottom, Sdf sdf, Color color,
    double opacity = 1.0, double soft = 1.0) {
    const int x0 = std::max(0, static_cast<int>(std::floor(left)));
    const int y0 = std::max(0, static_cast<int>(std::floor(top)));
    const int x1 = std::min(target.width, static_cast<int>(std::ceil(right)));
    const int y1 = std::min(target.height, static_cast<int>(std::ceil(bottom)));
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const double px = x + 0.5;
            const double py = y + 0.5;
            const double coverage = std::clamp(0.5 - sdf(px, py) / soft, 0.0, 1.0);
            if (coverage > 0.0) BlendPixel(target, x, y, color(px, py), coverage * opacity);
        }
    }
}

auto Solid(Rgb c) { return [c](double, double) { return c; }; }

double SdRoundRect(double px, double py, double left, double top, double right, double bottom, double radius) {
    const double hx = (right - left) / 2.0 - radius;
    const double hy = (bottom - top) / 2.0 - radius;
    const double qx = std::abs(px - (left + right) / 2.0) - hx;
    const double qy = std::abs(py - (top + bottom) / 2.0) - hy;
    const double ox = std::max(qx, 0.0);
    const double oy = std::max(qy, 0.0);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0) - radius;
}

double SdCircle(double px, double py, double cx, double cy, double radius) {
    return std::hypot(px - cx, py - cy) - radius;
}

double SdSegment(double px, double py, double ax, double ay, double bx, double by, double radius) {
    const double pax = px - ax, pay = py - ay, bax = bx - ax, bay = by - ay;
    const double length2 = bax * bax + bay * bay;
    const double h = length2 > 0.0 ? std::clamp((pax * bax + pay * bay) / length2, 0.0, 1.0) : 0.0;
    return std::hypot(pax - bax * h, pay - bay * h) - radius;
}

std::vector<uint32_t> BuildPanelBackground(const PanelPaint& paint, int width) {
    std::vector<uint32_t> background(static_cast<size_t>(width) * kPanelHeight, 0);
    for (int y = 0; y < kPanelHeight; ++y) {
        const double t = static_cast<double>(y) / (kPanelHeight - 1.0);
        for (int x = 0; x < width; ++x) {
            if (paint.palette.light) {
                const Rgb paper = paint.paper && paint.paper->Valid() ?
                    paint.paper->At(x % paint.paper->width, y % paint.paper->height) : Rgb{243, 243, 243};
                const double grain = ((static_cast<double>(paper.r) + paper.g + paper.b) / 3.0 - 243.0) * 0.9;
                const double v = 249.0 + grain + 3.0 * (1.0 - t) - 5.0 * t;
                background[static_cast<size_t>(y) * width + x] = Pack(Rgb{std::clamp(static_cast<int>(v - 2), 0, 255),
                    std::clamp(static_cast<int>(v - 1), 0, 255), std::clamp(static_cast<int>(v + 1), 0, 255)});
                continue;
            }
            const Rgb weave = paint.carbon && paint.carbon->Valid() ?
                paint.carbon->At(x % paint.carbon->width, y % paint.carbon->height) : Rgb{52, 56, 60};
            const double dx = std::abs(x - width / 2.0) / (width / 2.0);
            const double light = (0.50 + 0.24 * (1.0 - t)) * (1.0 - 0.16 * dx * dx);
            const Rgb tinted{static_cast<int>(weave.r * light) + 5, static_cast<int>(weave.g * light) + 8,
                static_cast<int>(weave.b * light) + 12};
            background[static_cast<size_t>(y) * width + x] = Pack(Scale(tinted, 1.0));
        }
    }
    return background;
}

bool BuildPanelSurface(Surface& s, int width, int height, const PanelPaint& paint) {
    if (s.width == width && s.height == height && !s.mask.empty()) return false;
    s.width = width;
    s.height = height;
    s.windowWidth = width + 2 * kGlowMargin;
    s.windowHeight = height + 2 * kGlowMargin;
    s.panel.assign(static_cast<size_t>(width) * height, 0);
    s.frame.Create(s.windowWidth, s.windowHeight);

    auto diffuse = [&paint](int wx, int wy) {
        if (!paint.diffuser || !paint.diffuser->Valid() || paint.diffuserMean <= 0.0) return 1.0;
        const Rgb c = paint.diffuser->At(wx % paint.diffuser->width, wy % paint.diffuser->height);
        return 0.55 + 0.45 * std::clamp((static_cast<double>(c.r) + c.g + c.b) / (3.0 * paint.diffuserMean), 0.4, 1.8);
    };
    s.mask.assign(static_cast<size_t>(width) * height, 0);
    s.inner.assign(static_cast<size_t>(width) * height, 0.0f);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const size_t i = static_cast<size_t>(y) * width + x;
            const double d = SdRoundRect(x + 0.5, y + 0.5, 0, 0, width, height, kPanelRadius);
            s.mask[i] = static_cast<uint8_t>(std::lround(std::clamp(0.5 - d, 0.0, 1.0) * 255.0));
            const double inside = std::max(0.0, -d);
            if (inside <= 24.0) {
                const double light = 0.85 * std::exp(-inside / 1.8) + 0.30 * std::exp(-inside / 6.0);
                s.inner[i] = static_cast<float>(light * diffuse(x + kGlowMargin, y + kGlowMargin));
            }
        }
    s.halo.assign(static_cast<size_t>(s.windowWidth) * s.windowHeight, 0.0f);
    for (int wy = 0; wy < s.windowHeight; ++wy)
        for (int wx = 0; wx < s.windowWidth; ++wx) {
            const double d = SdRoundRect(wx + 0.5, wy + 0.5, kGlowMargin, kGlowMargin,
                kGlowMargin + static_cast<double>(width), kGlowMargin + static_cast<double>(height), kPanelRadius);
            if (d <= -1.0) continue;
            const double outside = std::max(d, 0.0);
            const double light = 1.0 * std::exp(-outside / 3.0) + 0.6 * std::exp(-outside / 7.0);
            const double edgeFade = std::clamp(std::min({static_cast<double>(wx), static_cast<double>(wy),
                static_cast<double>(s.windowWidth) - 1.0 - wx, static_cast<double>(s.windowHeight) - 1.0 - wy}) / 4.0, 0.0, 1.0);
            s.halo[static_cast<size_t>(wy) * s.windowWidth + wx] = static_cast<float>(light * edgeFade * diffuse(wx, wy));
        }
    s.shadow.assign(static_cast<size_t>(s.windowWidth) * s.windowHeight, 0.0f);
    for (int wy = 0; wy < s.windowHeight; ++wy)
        for (int wx = 0; wx < s.windowWidth; ++wx) {
            const double d = SdRoundRect(wx + 0.5, wy + 0.5, kGlowMargin, kGlowMargin + 3.0,
                kGlowMargin + static_cast<double>(width), kGlowMargin + static_cast<double>(height) + 3.0, kPanelRadius);
            const double edgeFade = std::clamp(std::min({static_cast<double>(wx), static_cast<double>(wy),
                static_cast<double>(s.windowWidth) - 1.0 - wx, static_cast<double>(s.windowHeight) - 1.0 - wy}) / 3.0, 0.0, 1.0);
            s.shadow[static_cast<size_t>(wy) * s.windowWidth + wx] =
                static_cast<float>(0.26 * std::exp(-std::max(d, 0.0) / 4.5) * edgeFade);
        }
    s.leftSide.assign(s.windowWidth, 0.0f);
    s.rightSide.assign(s.windowWidth, 0.0f);
    for (int wx = 0; wx < s.windowWidth; ++wx) {
        const double t = std::clamp((static_cast<double>(wx) - kGlowMargin - 0.28 * width) / (0.30 * width), 0.0, 1.0);
        const double fromLeft = 1.0 - t * t * (3.0 - 2.0 * t);
        s.leftSide[wx] = static_cast<float>(fromLeft);
        s.rightSide[static_cast<size_t>(s.windowWidth) - 1u - static_cast<size_t>(wx)] = static_cast<float>(fromLeft);
    }
    s.columns.assign(s.windowWidth, GlowColumn{});
    return true;
}

double GlowLevelAt(const Surface& s, int windowX, const GlowLevels& glow) {
    return std::max(glow.left * s.leftSide[windowX], glow.right * s.rightSide[windowX]);
}

void PrepareGlowColumns(Surface& s, const GlowLevels& glow) {
    s.glowActive = glow.Active();
    if (!s.glowActive) return;
    const double headlight = glow.white + glow.blue;
    for (int wx = 0; wx < s.windowWidth; ++wx) {
        const double blink = GlowLevelAt(s, wx, glow);
        const double base = (1.0 - blink);
        const double level = blink + base * headlight;
        GlowColumn& c = s.columns[wx];
        c.level = level;
        if (level <= 0.0) { c = GlowColumn{}; continue; }
        const double wAmber = blink / level, wWhite = base * glow.white / level, wBlue = base * glow.blue / level;
        c.r = wAmber * kGlowHalo.r + wWhite * kLightWhiteHalo.r + wBlue * kLightBlueHalo.r;
        c.g = wAmber * kGlowHalo.g + wWhite * kLightWhiteHalo.g + wBlue * kLightBlueHalo.g;
        c.b = wAmber * kGlowHalo.b + wWhite * kLightWhiteHalo.b + wBlue * kLightBlueHalo.b;
        c.rimR = wAmber * kGlowRim.r + wWhite * kLightWhiteRim.r + wBlue * kLightBlueRim.r;
        c.rimG = wAmber * kGlowRim.g + wWhite * kLightWhiteRim.g + wBlue * kLightBlueRim.g;
        c.rimB = wAmber * kGlowRim.b + wWhite * kLightWhiteRim.b + wBlue * kLightBlueRim.b;
    }
}


void DrawTextIn(HDC dc, HFONT font, COLORREF color, const wchar_t* text, RECT rect, UINT format) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &rect, format | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SelectObject(dc, oldFont);
}

void DrawHeading(HDC dc, HFONT font, Rgb color, const wchar_t* text, RECT rect, UINT format) {
    const int previous = SetTextCharacterExtra(dc, 1);
    DrawTextIn(dc, font, Ref(color), text, rect, format | DT_END_ELLIPSIS);
    SetTextCharacterExtra(dc, previous);
}

constexpr Rgb kLightFaceTop{250, 250, 253};
constexpr Rgb kLightFaceBottom{234, 233, 243};
Rgb VioletFrame(double t) { return Mix(Rgb{136, 108, 255}, Rgb{84, 54, 214}, t); }

void DrawSpeedLimitSign(HDC dc, PixelTarget target, const PanelPaint& paint, int x, int y, int size,
    std::optional<float> speedLimitMps) {
    const double cx = x + size / 2.0;
    const double cy = y + size / 2.0;
    const double r = size / 2.0;
    FillShape(target, cx - r - 5, cy - r - 3, cx + r + 5, cy + r + 7,
        [=](double px, double py) { return SdCircle(px, py, cx, cy + 1.5, r); }, Solid({0, 0, 0}),
        std::min(1.0, paint.palette.shadowAlpha * 1.1), 3.0);
    FillShape(target, cx - r, cy - r, cx + r, cy + r,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, r); },
        [=](double, double py) { return Mix(Rgb{240, 62, 62}, Rgb{196, 28, 36}, (py - (cy - r)) / size); });
    const double inner = r - 5.0;
    FillShape(target, cx - inner, cy - inner, cx + inner, cy + inner,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, inner); },
        [=](double, double py) { return Mix(Rgb{252, 252, 250}, Rgb{226, 230, 232}, (py - (cy - inner)) / (2 * inner)); });

    const bool hasLimit = speedLimitMps.has_value();
    const long limitKmh = hasLimit ?
        std::lround(SpeedInUnits(static_cast<double>(*speedLimitMps), paint.useMph)) : 0;
    wchar_t limitText[16] = L"--";
    if (hasLimit) _snwprintf_s(limitText, _countof(limitText), _TRUNCATE, L"%ld", limitKmh);
    const int icx = static_cast<int>(cx), icy = static_cast<int>(cy);
    DrawTextIn(dc, limitKmh >= 100 ? paint.fonts.limitWide : paint.fonts.limit, RGB(22, 26, 30), limitText,
        RECT{icx - 20, icy - 13, icx + 20, icy + 14}, DT_CENTER);
}

Rgb GComfortColor(double g) {
    return g < kGComfortGood ? kGood : (g < kGComfortCaution ? kCaution : kWarning);
}

constexpr Rgb LatAxisColor(bool light) { return light ? Rgb{26, 115, 232} : Rgb{86, 194, 255}; }
constexpr Rgb LonAxisColor(bool light) { return light ? Rgb{103, 65, 217} : Rgb{177, 151, 252}; }

struct BarBounds {
    double left;
    double top;
    double right;
    double bottom;
};

constexpr BarBounds DetailedBarBounds(double top, int rightEdge) {
    return BarBounds{static_cast<double>(kDetailedTextLeft), top, static_cast<double>(rightEdge), top + 5.0};
}

void DrawBidirectionalCenterTick(PixelTarget target, const BarBounds& bounds, bool light) {
    const double cx = (bounds.left + bounds.right) / 2.0;
    const Rgb color = light ? Rgb{0, 0, 0} : Rgb{255, 255, 255};
    const double alpha = light ? 0.35 : 0.45;
    FillShape(target, cx - 2.0, bounds.top - 1.0, cx + 2.0, bounds.bottom + 1.0,
        [=](double px, double py) {
            return std::max(std::abs(px - cx) - 0.75, std::max(bounds.top - py, py - bounds.bottom));
        }, Solid(color), alpha);
}

void DrawBidirectionalTrack(PixelTarget target, const BarBounds& bounds, bool light) {
    const double radius = (bounds.bottom - bounds.top) / 2.0;
    const Rgb color = light ? Rgb{0, 0, 0} : Rgb{255, 255, 255};
    FillShape(target, bounds.left - 1.0, bounds.top - 1.0, bounds.right + 1.0, bounds.bottom + 1.0,
        [=](double px, double py) { return SdRoundRect(px, py, bounds.left, bounds.top, bounds.right, bounds.bottom, radius); },
        Solid(color), 0.10);
}

void DrawBidirectionalBar(PixelTarget target, const BarBounds& bounds,
    double valueG, bool available, Rgb startColor, Rgb endColor, bool light) {
    if (available && valueG != 0.0) {
        const double ratio = std::clamp(std::abs(valueG) / kGFullScale, 0.0, 1.0);
        const double cx = (bounds.left + bounds.right) / 2.0;
        const double span = ((bounds.right - bounds.left) / 2.0) * ratio;
        if (span >= 0.5) {
            const double fillLeft = valueG > 0.0 ? cx : cx - span;
            const double fillRight = valueG > 0.0 ? cx + span : cx;
            const double radius = (bounds.bottom - bounds.top) / 2.0;
            const bool positive = valueG > 0.0;
            const double pillLeft = positive ? std::min(fillLeft - radius, fillRight - 2.0 * radius) : fillLeft;
            const double pillRight = positive ? fillRight : std::max(fillRight + radius, fillLeft + 2.0 * radius);
            FillShape(target, fillLeft - 1.0, bounds.top - 1.0, fillRight + 1.0, bounds.bottom + 1.0,
                [=](double px, double py) {
                    const double capD = SdRoundRect(px, py, pillLeft, bounds.top, pillRight, bounds.bottom, radius);
                    const double centerClip = positive ? (fillLeft - px) : (px - fillRight);
                    return std::max(capD, centerClip);
                },
                [=](double px, double) {
                    const double width = std::max(1.0, fillRight - fillLeft);
                    const double t = positive ? (px - fillLeft) / width : (fillRight - px) / width;
                    return Mix(startColor, endColor, t);
                });
        }
    }
    DrawBidirectionalCenterTick(target, bounds, light);
}

int MeasureTextWidth(HDC dc, HFONT font, const wchar_t* text) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text, static_cast<int>(wcslen(text)), &size);
    SelectObject(dc, oldFont);
    return size.cx;
}

constexpr double DialRightAxis(double bodyRight) { return -bodyRight; }

constexpr double LongitudinalForwardAxis(double bodyBackward) { return -bodyBackward; }

void GDialPoint(double right, double forward, double& x, double& y) {
    constexpr double scale = (kGFaceRadius - 4.0) / kGFullScale;
    double dx = right * scale, dy = -forward * scale;
    const double length = std::hypot(dx, dy);
    constexpr double limit = kGFaceRadius - 4.0;
    if (length > limit) { dx *= limit / length; dy *= limit / length; }
    x = kGCenterX + dx;
    y = kGCenterY + dy;
}

void DrawGMeterDial(HDC dc, PixelTarget target, const PanelPaint& paint) {
    GdiFlush();
    const Palette& pal = paint.palette;
    constexpr double cx = kGCenterX, cy = kGCenterY, R = kGBezelRadius, F = kGFaceRadius;
    FillShape(target, cx - R - 5, cy - R - 3, cx + R + 5, cy + R + 7,
        [=](double px, double py) { return SdCircle(px, py, cx, cy + 1.5, R); }, Solid({0, 0, 0}), pal.shadowAlpha, 3.0);
    FillShape(target, cx - R, cy - R, cx + R, cy + R,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, R); },
        [=](double px, double py) {
            if (pal.light) return VioletFrame((py - (cy - R)) / (2 * R));
            const bool metal = paint.metal && paint.metal->Valid();
            const Rgb base = metal ?
                paint.metal->At(static_cast<int>(px - (cx - R)), static_cast<int>(py - (cy - R))) : Rgb{150, 156, 162};
            return Scale(base, 1.12 - 0.38 * (py - (cy - R)) / (2 * R));
        });
    const Rgb faceTop = pal.light ? kLightFaceTop : Rgb{34, 39, 45};
    const Rgb faceBottom = pal.light ? kLightFaceBottom : Rgb{12, 14, 17};
    FillShape(target, cx - F, cy - F, cx + F, cy + F,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, F); },
        [=](double, double py) { return Mix(faceTop, faceBottom, (py - (cy - F)) / (2 * F)); });
    FillShape(target, cx - F, cy - F, cx + F, cy + F,
        [=](double px, double py) { const double d = SdCircle(px, py, cx, cy, F); return std::max(d, -(d + 1.0)); },
        Solid({0, 0, 0}), pal.light ? 0.18 : 0.6);
    constexpr double scale = (F - 4.0) / kGFullScale;
    FillShape(target, cx - F, cy - F, cx + F, cy + F,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, kGComfortGood * scale); }, Solid(kGood), 0.10);
    for (const double g : {kGFullScale / 2.0, kGFullScale}) {
        const double r = g * scale;
        FillShape(target, cx - r - 2, cy - r - 2, cx + r + 2, cy + r + 2,
            [=](double px, double py) { return std::abs(SdCircle(px, py, cx, cy, r)) - 0.5; },
            Solid(pal.tick), g == kGFullScale ? 0.35 : 0.22);
    }
    FillShape(target, cx - F, cy - 1, cx + F, cy + 1,
        [=](double px, double py) { return SdSegment(px, py, cx - F + 3, cy, cx + F - 3, cy, 0.5); }, Solid(pal.tick), 0.22);
    FillShape(target, cx - 1, cy - F, cx + 1, cy + F,
        [=](double px, double py) { return SdSegment(px, py, cx, cy - F + 3, cx, cy + F - 3, 0.5); }, Solid(pal.tick), 0.22);

    if (paint.gMeterDisplayMode == GMeterDisplayMode::Compact) {
        const int rightEdge = paint.compositeWidth - kCompactRightPad;
        DrawTextIn(dc, paint.fonts.compactLabel, Ref(pal.textLabel), L"LAT",
            RECT{kCompactTextLeft, 29, rightEdge, 41}, DT_RIGHT);
        DrawTextIn(dc, paint.fonts.compactLabel, Ref(pal.textLabel), L"LON",
            RECT{kCompactTextLeft, 61, rightEdge, 73}, DT_RIGHT);
    } else if (paint.gMeterDisplayMode == GMeterDisplayMode::Detailed) {
        const int rightEdge = paint.compositeWidth - 8;
        DrawBidirectionalTrack(target, DetailedBarBounds(43.0, rightEdge), pal.light);
        DrawBidirectionalTrack(target, DetailedBarBounds(68.0, rightEdge), pal.light);
        const Rgb dividerColor = pal.light ? Rgb{0, 0, 0} : Rgb{255, 255, 255};
        for (int x = kDetailedTextLeft; x < rightEdge; ++x) BlendPixel(target, x, 76, dividerColor, 0.12);
        DrawHeading(dc, paint.fonts.label, pal.textLabel, paint.text->gForce,
            RECT{kGCardLeft + 4, 6, paint.compositeWidth - 4, 24}, DT_CENTER);
        DrawTextIn(dc, paint.fonts.compactLabel, Ref(pal.textLabel), L"LAT",
            RECT{kDetailedTextLeft, 27, kDetailedTextLeft + 40, 41}, DT_LEFT);
        DrawTextIn(dc, paint.fonts.compactLabel, Ref(pal.textLabel), L"LON",
            RECT{kDetailedTextLeft, 52, kDetailedTextLeft + 40, 66}, DT_LEFT);
        DrawHeading(dc, paint.fonts.compactLabel, pal.textLabel, paint.text->peak,
            RECT{kDetailedTextLeft, 80, kDetailedTextLeft + 46, 94}, DT_LEFT);
    } else {
        DrawHeading(dc, paint.fonts.label, pal.textLabel, paint.text->gForce,
            RECT{kSpeedColumnWidth + 2, 6, kPanelWidth - 6, 24}, DT_CENTER);
        DrawHeading(dc, paint.fonts.smallLabel, pal.textLabel, paint.text->peak,
            RECT{kGTextLeft, 62, kPanelWidth - 8, 76}, DT_LEFT);
    }
}

void DrawGMeterDynamic(HDC dc, PixelTarget target, const PanelPaint& paint, const GForceReading& reading) {
    const bool available = reading.available;
    if (available) {
        const int sampleCount = static_cast<int>(reading.trail.size());
        for (int index = 0; index < sampleCount - 1; ++index) {
            const Vec2& sample = reading.trail[static_cast<size_t>(index)];
            double x = 0.0, y = 0.0;
            GDialPoint(DialRightAxis(sample.x), sample.z, x, y);
            const double age = (static_cast<double>(sampleCount) - 1.0 - index) / kGTrailLength;
            FillShape(target, x - 3, y - 3, x + 3, y + 3, [=](double px, double py) { return SdCircle(px, py, x, y, 1.6); },
                Solid(paint.palette.accent), 0.45 * (1.0 - age));
        }
        double x = 0.0, y = 0.0;
        GDialPoint(DialRightAxis(reading.bodyG.x), reading.bodyG.z, x, y);
        const Rgb color = GComfortColor(reading.magnitude);
        FillShape(target, x - 9, y - 9, x + 9, y + 9, [=](double px, double py) { return SdCircle(px, py, x, y, 4.5); },
            Solid(color), 0.35, 4.0);
        FillShape(target, x - 6, y - 6, x + 6, y + 6, [=](double px, double py) { return SdCircle(px, py, x, y, 4.2); },
            [=](double, double py) { return Mix(Scale(color, 1.2), Scale(color, 0.8), (py - (y - 4.2)) / 8.4); });
    }

    if (paint.gMeterDisplayMode == GMeterDisplayMode::Compact) {
        wchar_t peakValue[16] = L"--";
        wchar_t latValue[16] = L"--";
        wchar_t lonValue[16] = L"--";
        if (available) {
            FormatAccelerationValue(peakValue, _countof(peakValue), reading.peak, paint.accelerationUnit);
            FormatSignedAccelerationValue(latValue, _countof(latValue),
                static_cast<double>(reading.bodyG.x), paint.accelerationUnit);
            FormatSignedAccelerationValue(lonValue, _countof(lonValue),
                LongitudinalForwardAxis(static_cast<double>(reading.bodyG.z)), paint.accelerationUnit);
        }
        wchar_t maxText[32]{};
        _snwprintf_s(maxText, _countof(maxText), _TRUNCATE, L"%ls %ls", paint.text->peak, peakValue);
        constexpr int leftEdge = kGCardLeft + kCompactLeftPad;
        const int rightEdge = paint.compositeWidth - kCompactRightPad;
        const int headerSpan = rightEdge - leftEdge;
        constexpr int kHeaderGap = 5;
        HFONT headerFont = paint.fonts.compactHeader;
        if (MeasureTextWidth(dc, headerFont, paint.text->gForce) +
            MeasureTextWidth(dc, headerFont, maxText) + kHeaderGap > headerSpan) {
            headerFont = paint.fonts.compactHeaderNarrow;
        }
        const int maxWidth = MeasureTextWidth(dc, headerFont, maxText);
        const int maxLeft = std::max(leftEdge + 24, rightEdge - maxWidth - 1);
        DrawTextIn(dc, headerFont, Ref(paint.palette.textLabel), paint.text->gForce,
            RECT{leftEdge, 6, maxLeft - 3, 24}, DT_LEFT | DT_END_ELLIPSIS);
        const Rgb peakColor = available ? GComfortColor(reading.peak) : paint.palette.textLabel;
        DrawTextIn(dc, headerFont, Ref(peakColor), maxText,
            RECT{maxLeft, 6, rightEdge, 24}, DT_RIGHT);
        const Rgb latColor = available ? LatAxisColor(paint.palette.light) : paint.palette.textLabel;
        const Rgb lonColor = available ? LonAxisColor(paint.palette.light) : paint.palette.textLabel;
        const int valueSpan = rightEdge - kCompactTextLeft;
        HFONT latFont = MeasureTextWidth(dc, paint.fonts.compactValue, latValue) > valueSpan
            ? paint.fonts.smallLabel : paint.fonts.compactValue;
        HFONT lonFont = MeasureTextWidth(dc, paint.fonts.compactValue, lonValue) > valueSpan
            ? paint.fonts.smallLabel : paint.fonts.compactValue;
        DrawTextIn(dc, latFont, Ref(latColor), latValue,
            RECT{kCompactTextLeft, 40, rightEdge, 59}, DT_RIGHT);
        DrawTextIn(dc, lonFont, Ref(lonColor), lonValue,
            RECT{kCompactTextLeft, 72, rightEdge, 91}, DT_RIGHT);
        GdiFlush();
        return;
    }

    if (paint.gMeterDisplayMode == GMeterDisplayMode::Detailed) {
        const int rightEdge = paint.compositeWidth - 8;
        const double longitudinalG = LongitudinalForwardAxis(static_cast<double>(reading.bodyG.z));
        wchar_t latValue[16] = L"--";
        wchar_t lonValue[16] = L"--";
        wchar_t peakValue[16] = L"--";
        if (available) {
            FormatSignedAccelerationValue(latValue, _countof(latValue),
                static_cast<double>(reading.bodyG.x), paint.accelerationUnit);
            FormatSignedAccelerationValue(lonValue, _countof(lonValue),
                longitudinalG, paint.accelerationUnit);
            FormatAccelerationValue(peakValue, _countof(peakValue), reading.peak, paint.accelerationUnit);
        }
        const Rgb latColor = available ? LatAxisColor(paint.palette.light) : paint.palette.textLabel;
        const Rgb lonColor = available ? LonAxisColor(paint.palette.light) : paint.palette.textLabel;
        const Rgb peakColor = available ? GComfortColor(reading.peak) : paint.palette.textLabel;
        DrawTextIn(dc, paint.fonts.detailedValue, Ref(latColor), latValue,
            RECT{kDetailedTextLeft + 30, 25, rightEdge, 41}, DT_RIGHT);
        DrawTextIn(dc, paint.fonts.detailedValue, Ref(lonColor), lonValue,
            RECT{kDetailedTextLeft + 30, 50, rightEdge, 66}, DT_RIGHT);
        DrawTextIn(dc, paint.fonts.detailedValue, Ref(peakColor), peakValue,
            RECT{kDetailedTextLeft + 44, 78, rightEdge, 94}, DT_RIGHT);
        GdiFlush();
        const bool light = paint.palette.light;
        DrawBidirectionalBar(target, DetailedBarBounds(43.0, rightEdge),
            static_cast<double>(reading.bodyG.x), available,
            light ? Rgb{26, 115, 232} : Rgb{43, 142, 255},
            light ? Rgb{77, 171, 247} : Rgb{86, 194, 255}, light);
        DrawBidirectionalBar(target, DetailedBarBounds(68.0, rightEdge),
            longitudinalG, available,
            light ? Rgb{91, 61, 245} : Rgb{124, 92, 255},
            light ? Rgb{132, 94, 247} : Rgb{177, 151, 252}, light);
        GdiFlush();
        return;
    }

    wchar_t current[16] = L"--";
    wchar_t peak[16] = L"--";
    Rgb currentColor = paint.palette.textLabel;
    if (available) {
        FormatAccelerationValue(current, _countof(current), reading.magnitude, paint.accelerationUnit);
        FormatAccelerationValue(peak, _countof(peak), reading.peak, paint.accelerationUnit);
        currentColor = GComfortColor(reading.magnitude);
    }
    DrawTextIn(dc, paint.fonts.gForceValue, Ref(currentColor), current, RECT{kGTextLeft, 34, kPanelWidth - 6, 58}, DT_LEFT);
    DrawTextIn(dc, paint.fonts.gForcePeak, Ref(available ? GComfortColor(reading.peak) : paint.palette.textLabel), peak,
        RECT{kGTextLeft, 75, kPanelWidth - 6, 93}, DT_LEFT);
    GdiFlush();
}

void PaintPanelBase(HDC dc, uint32_t* canvasPixels, const PanelPaint& paint, const std::vector<uint32_t>& background,
    std::optional<float> speedLimitMps, std::vector<uint32_t>& panelBase) {
    const int width = paint.compositeWidth;
    const PixelTarget target{canvasPixels, width, kPanelHeight};
    std::copy(background.begin(), background.end(), canvasPixels);

    DrawSpeedLimitSign(dc, target, paint, kSpeedSignX, kSpeedSignY, kSpeedSignSize, speedLimitMps);
    DrawGMeterDial(dc, target, paint);

    DrawTextIn(dc, paint.fonts.unit, Ref(paint.palette.textLabel), SpeedUnitText(paint.text, paint.useMph),
        RECT{4, 68, kSpeedColumnWidth - 4, 90}, DT_CENTER);

    GdiFlush();

    panelBase.assign(canvasPixels, canvasPixels + static_cast<size_t>(width) * kPanelHeight);
}

void CopyPanelColumns(Surface& s, const uint32_t* source, int sourceWidth, int x0, int x1, int to) {
    for (int y = 0; y < kPanelHeight; ++y)
        std::copy(source + static_cast<size_t>(y) * sourceWidth + x0,
            source + static_cast<size_t>(y) * sourceWidth + x1,
            s.panel.begin() + static_cast<size_t>(y) * s.width + to);
}

void FinishPanelSurface(Surface& s, const PanelPaint& paint, const GlowLevels& glow) {
    const PixelTarget target{s.panel.data(), s.width, s.height};
    const double rimWidth = paint.dragMode ? 2.0 : 1.0;
    const double w = s.width, h = s.height;
    FillShape(target, 0, 0, w, h,
        [=](double px, double py) {
            const double d = SdRoundRect(px, py, 0, 0, w, h, kPanelRadius);
            return std::max(d, -(d + rimWidth));
        }, Solid(paint.dragMode ? paint.palette.accent : paint.palette.rim),
        paint.dragMode ? 0.95 : paint.palette.rimAlpha);

    PrepareGlowColumns(s, glow);
    if (s.glowActive) {
        for (int y = 0; y < s.height; ++y)
            for (int x = 0; x < s.width; ++x) {
                const GlowColumn& c = s.columns[static_cast<size_t>(x) + kGlowMargin];
                const double light = s.inner[static_cast<size_t>(y) * s.width + x] * c.level;
                if (light > 0.002)
                    BlendPixel(target, x, y, Rgb{static_cast<int>(c.rimR), static_cast<int>(c.rimG), static_cast<int>(c.rimB)},
                        std::min(1.0, light * 0.9));
            }
    }

    for (size_t i = 0; i < s.mask.size(); ++i) {
        const uint32_t a = s.mask[i];
        const uint32_t p = s.panel[i];
        const uint32_t r = ((p >> 16) & 255) * a / 255;
        const uint32_t g = ((p >> 8) & 255) * a / 255;
        const uint32_t b = (p & 255) * a / 255;
        s.panel[i] = (a << 24) | (r << 16) | (g << 8) | b;
    }
}

void ComposePanelFrame(Surface& s, const PanelPaint& paint) {
    if (!s.frame.Pixels()) return;
    for (int wy = 0; wy < s.windowHeight; ++wy) {
        uint32_t* row = s.frame.Pixels() + static_cast<size_t>(wy) * s.windowWidth;
        const int py = wy - kGlowMargin;
        for (int wx = 0; wx < s.windowWidth; ++wx) {
            uint32_t a = 0, r = 0, g = 0, b = 0;
            if (paint.palette.light)
                a = static_cast<uint32_t>(std::lround(s.shadow[static_cast<size_t>(wy) * s.windowWidth + wx] * 255.0));
            if (s.glowActive) {
                const GlowColumn& c = s.columns[wx];
                const double light = s.halo[static_cast<size_t>(wy) * s.windowWidth + wx] * c.level;
                if (light > 0.002) {
                    const double alpha = std::min(1.0, light) * 0.92;
                    const uint32_t ga = static_cast<uint32_t>(std::lround(alpha * 255.0));
                    const uint32_t keep = 255 - ga;
                    a = ga + a * keep / 255;
                    r = static_cast<uint32_t>(std::lround(c.r * alpha)) + r * keep / 255;
                    g = static_cast<uint32_t>(std::lround(c.g * alpha)) + g * keep / 255;
                    b = static_cast<uint32_t>(std::lround(c.b * alpha)) + b * keep / 255;
                }
            }
            const int px = wx - kGlowMargin;
            if (px >= 0 && py >= 0 && px < s.width && py < s.height) {
                const uint32_t p = s.panel[static_cast<size_t>(py) * s.width + px];
                const uint32_t pa = p >> 24;
                const uint32_t keep = 255 - pa;
                a = pa + a * keep / 255;
                r = ((p >> 16) & 255) + r * keep / 255;
                g = ((p >> 8) & 255) + g * keep / 255;
                b = (p & 255) + b * keep / 255;
            }
            row[wx] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
}

void UpdateSurfaceFrame(Surface& s, const uint32_t* source, int sourceWidth, const PanelPaint& paint,
    const GlowLevels& glow, int x0, int x1) {
    CopyPanelColumns(s, source, sourceWidth, x0, x1, 0);
    FinishPanelSurface(s, paint, glow);
    ComposePanelFrame(s, paint);
}

}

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
    GlowLevels glow;
};

MainPanelRequest MainPanelRequestFor(const SettingsState& settings) {
    MainPanelRequest request;
    request.lightTheme = settings.lightTheme;
    request.showGMeter = settings.showGMeter;
    request.gMeterSeparate = settings.gMeterSeparate;
    request.useMph = settings.useMph;
    request.accelerationUnit = settings.accelerationUnit;
    request.gMeterDisplayMode = settings.gMeterDisplayMode;
    request.language = LanguageIndex(settings);
    return request;
}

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

namespace {
constexpr long long kOverlayRefreshMs = 250;

int ClampPanelAxis(int position, int origin, int extent, int size) {
    return std::clamp(position, origin, std::max(origin, origin + extent - size));
}
}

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

bool OverlayController::Throttled(long long nowMs, bool force) const {
    if (force) return false;
    if (!refreshed) return false;
    return nowMs - refreshMs < kOverlayRefreshMs;
}

OverlayRefresh OverlayController::Refresh(const TelemetrySnapshot& snapshot, const SettingsState& settings,
    const GameViewport& viewport, bool onFoot, long long nowMs, bool force) {
    OverlayRefresh refresh;
    refresh.startGlow = !glowRunning && !glow.Settled(snapshot);
    if (Throttled(nowMs, force)) {
        refresh.throttled = true;
        return refresh;
    }
    refreshMs = nowMs;
    refreshed = true;
    refresh.showMain = snapshot.driverActive && (!onFoot || dragMode) && !viewport.minimized;
    refresh.showCard = refresh.showMain && GMeterCardShown(settings);
    refresh.place = refresh.showMain && !dragMode && viewport.hasClient;
    overlayVisible = refresh.showMain;

    const MainPanelLayout layout(settings.showGMeter, settings.gMeterSeparate, settings.gMeterDisplayMode);
    refresh.main = layout.Main();
    refresh.card = layout.Card();
    refresh.mainX = settings.position.saved ? settings.position.x
        : viewport.left + static_cast<int>(viewport.width * 0.3125f);
    refresh.mainY = settings.position.saved ? settings.position.y
        : viewport.top + static_cast<int>(viewport.height * 0.56f);
    if (refresh.place) {
        refresh.mainX = ClampPanelAxis(refresh.mainX, viewport.left, viewport.width, refresh.main.width);
        refresh.mainY = ClampPanelAxis(refresh.mainY, viewport.top, viewport.height, refresh.main.height);
    }
    refresh.cardX = settings.gMeterPosition.saved ? settings.gMeterPosition.x
        : refresh.mainX + layout.CardOffset();
    refresh.cardY = settings.gMeterPosition.saved ? settings.gMeterPosition.y
        : refresh.mainY - refresh.main.height - layout.CardGap();
    if (refresh.place) {
        refresh.cardX = ClampPanelAxis(refresh.cardX, viewport.left, viewport.width, refresh.card.width);
        refresh.cardY = ClampPanelAxis(refresh.cardY, viewport.top, viewport.height, refresh.card.height);
    }
    return refresh;
}

PersistPositions OverlayController::ToggleDragMode() {
    dragMode = !dragMode;
    return ShouldPersistPositions();
}

PersistPositions OverlayController::ShouldPersistPositions() const {
    return dragMode ? PersistPositions::Save : PersistPositions::Keep;
}

GMeterAdvance OverlayController::StepGMeter(std::optional<Vec2> acceleration, bool showGMeter, long long nowMs) {
    if (!overlayVisible && !dragMode) return GMeterAdvance::Skipped;
    const double dt = meterMs ? static_cast<double>(nowMs - meterMs) / 1000.0 : 0.0;
    meterMs = nowMs;
    meter.Advance(acceleration, dt);
    return showGMeter ? GMeterAdvance::AdvancedAndShown : GMeterAdvance::Advanced;
}

bool OverlayController::StartGlow(long long nowMs, std::function<bool()> armTimer) {
    if (glowRunning) return false;
    glowMs = nowMs;
    glowRunning = armTimer();
    return glowRunning;
}

GlowPresentation OverlayController::StepGlow(const TelemetrySnapshot& snapshot, long long nowMs) {
    const double dt = static_cast<double>(nowMs - glowMs) / 1000.0;
    glowMs = nowMs;
    glow.Advance(snapshot, dt);
    if (!glow.Settled(snapshot)) return GlowPresentation::RePresent;
    glowRunning = false;
    return GlowPresentation::Settled;
}

MainPanelRequest OverlayController::BuildRequest(const TelemetrySnapshot& snapshot, const SettingsState& settings) const {
    MainPanelRequest request = MainPanelRequestFor(settings);
    request.dragMode = dragMode;
    request.speedLimitMps = snapshot.speedLimitMps;
    request.gForce = meter.Read();
    request.glow = glow.Levels();
    return request;
}

GForceReading OverlayController::CurrentGForce() const {
    return meter.Read();
}

void OverlayController::Reset() {
    meter = GMeter{};
    glow.Reset();
    dragMode = false;
    overlayVisible = false;
    refreshMs = 0;
    refreshed = false;
    meterMs = 0;
    glowMs = 0;
    glowRunning = false;
}

OverlayController g_overlay;

class SurfaceFrame {
public:
    SurfaceFrame() = default;
    SurfaceFrame(const uint32_t* pixels, PanelSize size, HDC hdc, bool active, bool updated)
        : pixelData(pixels), source(hdc), frameSize(size), shown(active), changed(updated) {}

    const uint32_t* Pixels() const { return pixelData; }
    int PanelWidth() const { return frameSize.width; }
    int PanelHeight() const { return frameSize.height; }
    int WindowWidth() const { return frameSize.windowWidth; }
    int WindowHeight() const { return frameSize.windowHeight; }
    HDC Dc() const { return source; }
    bool Active() const { return shown; }
    bool Updated() const { return changed; }

private:
    const uint32_t* pixelData = nullptr;
    PanelSize frameSize;
    HDC source = nullptr;
    bool shown = false;
    bool changed = false;
};

namespace {
void BlendPremultiplied(PixelTarget target, const SurfaceFrame& source, int x, int y,
    const std::optional<RECT>& clip) {
    const uint32_t* src = source.Pixels();
    if (!src || !target.pixels) return;
    const int srcW = source.WindowWidth();
    const int srcH = source.WindowHeight();
    for (int sy = 0; sy < srcH; ++sy) {
        const int ty = y + sy;
        if (ty < 0 || ty >= target.height || (clip && (ty < clip->top || ty >= clip->bottom))) continue;
        for (int sx = 0; sx < srcW; ++sx) {
            const int tx = x + sx;
            if (tx < 0 || tx >= target.width || (clip && (tx < clip->left || tx >= clip->right))) continue;
            const uint32_t p = src[static_cast<size_t>(sy) * srcW + sx];
            const uint32_t alpha = p >> 24;
            if (alpha == 0) continue;
            uint32_t& destination = target.pixels[static_cast<size_t>(ty) * target.width + tx];
            const uint32_t keep = 255 - alpha;
            const uint32_t r = std::min(255u, ((p >> 16) & 255) + ((destination >> 16) & 255) * keep / 255);
            const uint32_t g = std::min(255u, ((p >> 8) & 255) + ((destination >> 8) & 255) * keep / 255);
            const uint32_t b = std::min(255u, (p & 255) + (destination & 255) * keep / 255);
            destination = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    }
}
}

struct PanelFrames {
    SurfaceFrame main;
    SurfaceFrame gCard;

    int PanelWidth() const {
        return gCard.Active() ? main.PanelWidth() + kCardGap + gCard.PanelWidth() : main.PanelWidth();
    }

    int PanelHeight() const { return main.PanelHeight(); }

    void BlitPreview(PixelTarget target, int panelX, int panelY, const std::optional<RECT>& clip) const {
        BlendPremultiplied(target, main, panelX - kGlowMargin, panelY - kGlowMargin, clip);
        if (!gCard.Active()) return;
        BlendPremultiplied(target, gCard, panelX + main.PanelWidth() + kCardGap - kGlowMargin, panelY - kGlowMargin, clip);
    }
};

class MainPanelCompositor {
public:
    explicit MainPanelCompositor(HINSTANCE module = nullptr);
    ~MainPanelCompositor();
    MainPanelCompositor(const MainPanelCompositor&) = delete;
    MainPanelCompositor& operator=(const MainPanelCompositor&) = delete;
    MainPanelCompositor(MainPanelCompositor&&) = delete;
    MainPanelCompositor& operator=(MainPanelCompositor&&) = delete;

    PanelFrames Render(const MainPanelRequest& request);

private:
    struct PanelBaseKey {
        bool lightTheme;
        bool showGMeter;
        bool gMeterSeparate;
        bool useMph;
        GMeterDisplayMode gMeterDisplayMode;
        int language;
        std::optional<float> speedLimitMps;
        bool operator==(const PanelBaseKey& other) const {
            return lightTheme == other.lightTheme && showGMeter == other.showGMeter &&
                gMeterSeparate == other.gMeterSeparate && useMph == other.useMph &&
                gMeterDisplayMode == other.gMeterDisplayMode &&
                language == other.language && speedLimitMps == other.speedLimitMps;
        }
    };

    PanelPaint MakePaint(const MainPanelRequest& request, int compositeWidth) const;

    Canvas canvas;
    Surface mainSurface;
    Surface cardSurface;
    std::vector<uint32_t> background;
    std::vector<uint32_t> panelBase;
    PanelFonts fonts;
    Texture carbonTexture;
    Texture metalTexture;
    Texture paperTexture;
    Texture diffuserTexture;
    double diffuserMean = 0.0;
    bool backgroundValid = false;
    bool backgroundLight = false;
    int backgroundWidth = 0;
    std::optional<PanelBaseKey> panelBaseKey;
    std::optional<GForceReading> lastReading;
    std::optional<AccelerationUnit> lastAccelerationUnit;
    std::optional<GlowLevels> lastGlow;
    std::optional<bool> lastDragMode;
};

MainPanelCompositor::MainPanelCompositor(HINSTANCE module) {
    if (module) {
        carbonTexture = LoadTexture(module, kCarbonTextureId);
        metalTexture = LoadTexture(module, kMetalGMeterTextureId);
        paperTexture = LoadTexture(module, kPaperTextureId);
        diffuserTexture = LoadTexture(module, kDiffuserTextureId);
        if (diffuserTexture.Valid()) {
            for (const uint32_t p : diffuserTexture.pixels)
                diffuserMean += static_cast<double>((p >> 16) & 255) + static_cast<double>((p >> 8) & 255) + static_cast<double>(p & 255);
            diffuserMean /= 3.0 * diffuserTexture.pixels.size();
        }
    }
    fonts.label = MakeFont(14, true);
    fonts.gForcePeak = MakeFont(16, false);
    fonts.smallLabel = MakeFont(13, true);
    fonts.unit = MakeFont(14, true);
    fonts.limit = MakeFont(23, true);
    fonts.limitWide = MakeFont(18, true);
    fonts.gForceValue = MakeFont(20, true);
    fonts.compactHeader = MakeFont(11, true);
    fonts.compactHeaderNarrow = MakeFont(10, true);
    fonts.compactLabel = MakeFont(11, true);
    fonts.compactValue = MakeFont(16, true);
    fonts.detailedValue = MakeFont(15, true);
}

MainPanelCompositor::~MainPanelCompositor() {
    for (HFONT font : {fonts.label, fonts.gForcePeak, fonts.smallLabel, fonts.unit, fonts.limit,
             fonts.limitWide, fonts.gForceValue, fonts.compactHeader, fonts.compactHeaderNarrow,
             fonts.compactLabel, fonts.compactValue, fonts.detailedValue}) {
        if (font) DeleteObject(font);
    }
}

PanelPaint MainPanelCompositor::MakePaint(const MainPanelRequest& request, int compositeWidth) const {
    PanelPaint paint;
    paint.palette = request.lightTheme ? kLightPalette : kDarkPalette;
    paint.text = &kTexts[std::clamp(request.language, 0, kLanguageCount - 1)];
    paint.useMph = request.useMph;
    paint.accelerationUnit = request.accelerationUnit;
    paint.gMeterDisplayMode = request.gMeterDisplayMode;
    paint.compositeWidth = compositeWidth;
    paint.dragMode = request.dragMode;
    paint.fonts = fonts;
    paint.carbon = &carbonTexture;
    paint.metal = &metalTexture;
    paint.paper = &paperTexture;
    paint.diffuser = &diffuserTexture;
    paint.diffuserMean = diffuserMean;
    return paint;
}

namespace {
SurfaceFrame MakeSurfaceFrame(const Surface& surface, bool active, bool updated) {
    const PanelSize size{surface.width, surface.height, surface.windowWidth, surface.windowHeight};
    return SurfaceFrame(surface.frame.Pixels(), size, surface.frame.Dc(), active, updated);
}
}

PanelFrames MainPanelCompositor::Render(const MainPanelRequest& request) {
    const MainPanelLayout layout(request.showGMeter, request.gMeterSeparate, request.gMeterDisplayMode);
    const PanelSize mainSize = layout.Main();
    const PanelSize cardSize = layout.Card();
    const int compositeWidth = layout.CardOffset() + cardSize.width;
    const PanelPaint paint = MakePaint(request, compositeWidth);
    if (!canvas.Create(compositeWidth, kPanelHeight)) return PanelFrames{};

    const bool surfacesDirty = BuildPanelSurface(mainSurface, mainSize.width, mainSize.height, paint);
    const bool cardSurfacesDirty = BuildPanelSurface(cardSurface, cardSize.width, cardSize.height, paint);

    if (!backgroundValid || backgroundLight != request.lightTheme || backgroundWidth != compositeWidth) {
        background = BuildPanelBackground(paint, compositeWidth);
        backgroundLight = request.lightTheme;
        backgroundWidth = compositeWidth;
        backgroundValid = true;
    }

    const PanelBaseKey key{request.lightTheme, request.showGMeter, request.gMeterSeparate,
        request.useMph, request.gMeterDisplayMode, request.language, request.speedLimitMps};
    const bool baseDirty = !panelBaseKey || !(*panelBaseKey == key);
    if (baseDirty) {
        PaintPanelBase(canvas.Dc(), canvas.Pixels(), paint, background, request.speedLimitMps, panelBase);
        panelBaseKey = key;
    }

    const bool readingChanged = !lastReading || !(*lastReading == request.gForce);
    const bool accelerationUnitChanged = !lastAccelerationUnit || *lastAccelerationUnit != request.accelerationUnit;
    const bool glowChanged = !lastGlow || !(*lastGlow == request.glow);
    const bool dragChanged = !lastDragMode || *lastDragMode != request.dragMode;
    const bool dynamicDirty = request.showGMeter && (readingChanged || accelerationUnitChanged);
    const bool panelDirty = baseDirty || surfacesDirty || cardSurfacesDirty;
    const bool mainUpdated = panelDirty || glowChanged || dragChanged ||
        (dynamicDirty && !request.gMeterSeparate);
    const bool cardUpdated = layout.CardShown() && (panelDirty || glowChanged || dragChanged || dynamicDirty);
    if (mainUpdated || cardUpdated) {
        std::copy(panelBase.begin(), panelBase.end(), canvas.Pixels());
        if (request.showGMeter) {
            const PixelTarget target{canvas.Pixels(), compositeWidth, kPanelHeight};
            DrawGMeterDynamic(canvas.Dc(), target, paint, request.gForce);
        }
    }

    if (mainUpdated)
        UpdateSurfaceFrame(mainSurface, canvas.Pixels(), compositeWidth, paint, request.glow, 0, mainSize.width);
    if (cardUpdated)
        UpdateSurfaceFrame(cardSurface, canvas.Pixels(), compositeWidth, paint, request.glow, layout.CardOffset(), compositeWidth);

    lastReading = request.gForce;
    lastAccelerationUnit = request.accelerationUnit;
    lastGlow = request.glow;
    lastDragMode = request.dragMode;

    PanelFrames frames;
    frames.main = MakeSurfaceFrame(mainSurface, true, mainUpdated);
    frames.gCard = MakeSurfaceFrame(cardSurface, layout.CardShown(), cardUpdated);
    return frames;
}

namespace {
std::unique_ptr<MainPanelCompositor> g_compositor;

struct RetainedFrame {
    HDC source = nullptr;
    int width = 0;
    int height = 0;
    bool active = false;
};

RetainedFrame g_retainedMain;
RetainedFrame g_retainedCard;

BYTE PresentAlpha(const SettingsState& settings) {
    return static_cast<BYTE>((100 - settings.transparency) * 255 / 100);
}

void PresentLayered(HWND window, HDC source, int width, int height, const SettingsState& settings) {
    if (!window || !source) return;
    POINT origin{0, 0};
    SIZE size{width, height};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, PresentAlpha(settings), AC_SRC_ALPHA};
    UpdateLayeredWindow(window, nullptr, nullptr, &size, source, &origin, 0, &blend, ULW_ALPHA);
}

void PresentFrame(HWND window, const SurfaceFrame& frame, const SettingsState& settings) {
    if (!window || !frame.Active() || !frame.Dc()) return;
    PresentLayered(window, frame.Dc(), frame.WindowWidth(), frame.WindowHeight(), settings);
}

RetainedFrame Retain(const SurfaceFrame& frame) {
    return RetainedFrame{frame.Dc(), frame.WindowWidth(), frame.WindowHeight(), frame.Active()};
}

void PresentAll(const SettingsState& settings) {
    if (!g_compositor) return;
    const PanelFrames frames = g_compositor->Render(g_overlay.BuildRequest(g_telemetry.Read(), settings));
    g_retainedMain = Retain(frames.main);
    g_retainedCard = Retain(frames.gCard);
    if (frames.main.Active() && frames.main.Updated()) PresentFrame(g_window.load(), frames.main, settings);
    if (frames.gCard.Active() && frames.gCard.Updated()) PresentFrame(g_gWindow, frames.gCard, settings);
}

void ApplyWindowTransparency(const SettingsState& settings) {
    if (g_retainedMain.active)
        PresentLayered(g_window.load(), g_retainedMain.source, g_retainedMain.width, g_retainedMain.height, settings);
    if (g_retainedCard.active)
        PresentLayered(g_gWindow, g_retainedCard.source, g_retainedCard.width, g_retainedCard.height, settings);
}

void StartGlowAnimation(HWND window) {
    if (!window) return;
    g_overlay.StartGlow(SteadyMillis(), [window] { return SetTimer(window, kGlowTimerId, 16, nullptr) != 0; });
}

void OnGlowTimer(HWND window, const SettingsState& settings) {
    const GlowPresentation presentation = g_overlay.StepGlow(g_telemetry.Read(), SteadyMillis());
    if (g_overlay.OverlaysLive()) PresentAll(settings);
    if (presentation == GlowPresentation::Settled) KillTimer(window, kGlowTimerId);
}

struct GameWindowSearch {
    HWND window = nullptr;
    long long area = 0;
};

bool IsGameExecutable(const wchar_t* executable) {
    return _wcsicmp(executable, L"eurotrucks2.exe") == 0 || _wcsicmp(executable, L"amtrucks.exe") == 0;
}

BOOL CALLBACK FindGameWindowCallback(HWND hwnd, LPARAM parameter) {
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
    DWORD processId = 0;
    GetWindowThreadProcessId(hwnd, &processId);
    if (processId != GetCurrentProcessId()) return TRUE;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process) return TRUE;
    wchar_t imagePath[MAX_PATH]{};
    DWORD pathLength = _countof(imagePath);
    const bool gotPath = QueryFullProcessImageNameW(process, 0, imagePath, &pathLength) != FALSE;
    CloseHandle(process);
    if (!gotPath) return TRUE;
    const wchar_t* executable = std::wcsrchr(imagePath, L'\\');
    executable = executable ? executable + 1 : imagePath;
    if (!IsGameExecutable(executable)) return TRUE;
    RECT bounds{};
    if (!GetWindowRect(hwnd, &bounds)) return TRUE;
    const long long area = (static_cast<long long>(bounds.right) - bounds.left) * (static_cast<long long>(bounds.bottom) - bounds.top);
    auto* search = reinterpret_cast<GameWindowSearch*>(parameter);
    if (area > search->area) {
        search->window = hwnd;
        search->area = area;
    }
    return TRUE;
}

HWND FindGameWindow() {
    GameWindowSearch search{};
    EnumWindows(FindGameWindowCallback, reinterpret_cast<LPARAM>(&search));
    return search.window;
}

void PlaceWindow(HWND window, const PanelSize& size, int x, int y, bool place, bool show) {
    if (!window) return;
    if (place) {
        const int windowX = x - kGlowMargin;
        const int windowY = y - kGlowMargin;
        RECT current{};
        GetWindowRect(window, &current);
        if (current.left != windowX || current.top != windowY ||
            current.right - current.left != size.windowWidth || current.bottom - current.top != size.windowHeight)
            SetWindowPos(window, HWND_TOPMOST, windowX, windowY, size.windowWidth, size.windowHeight, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    if ((IsWindowVisible(window) != FALSE) != show) ShowWindow(window, show ? SW_SHOWNOACTIVATE : SW_HIDE);
}

std::wstring GameLogPath() {
    wchar_t custom[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"HAULETA_GAMELOG", custom, MAX_PATH);
    if (n && n < MAX_PATH) return custom;
    PWSTR docs = nullptr;
    std::wstring path;
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const wchar_t* exeName = std::wcsrchr(exe, L'\\');
    const bool ats = _wcsicmp(exeName ? exeName + 1 : exe, L"amtrucks.exe") == 0;
    const wchar_t* folder = ats ? L"\\American Truck Simulator\\game.log.txt" : L"\\Euro Truck Simulator 2\\game.log.txt";
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs)) && docs) path = std::wstring(docs) + folder;
    CoTaskMemFree(docs);
    return path;
}

namespace {
constexpr size_t kLogReadChunkBytes = 1 << 20;
constexpr size_t kLogPartialLineLimit = 65536;
}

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

GameLogWatcher g_gameLog;

void GameLogWatcher::Close() {
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    file = INVALID_HANDLE_VALUE;
    offset = 0;
    partial.clear();
    buffer.clear();
    onFoot = false;
}

void GameLogWatcher::Take(GameLogWatcher& other) noexcept {
    resolvePath = std::move(other.resolvePath);
    path = std::move(other.path);
    file = other.file;
    offset = other.offset;
    partial = std::move(other.partial);
    buffer = std::move(other.buffer);
    onFoot = other.onFoot;
    other.file = INVALID_HANDLE_VALUE;
    other.offset = 0;
    other.partial.clear();
    other.buffer.clear();
    other.onFoot = false;
    other.path.clear();
    other.resolvePath = nullptr;
}

void GameLogWatcher::ScanLine(const std::string& line) {
    if (line.find("[TMRealWalk]") == std::string::npos) return;
    if (line.find("[walker] enter at world") != std::string::npos) onFoot = true;
    else if (line.find("[walker] exit at world") != std::string::npos) onFoot = false;
}

void GameLogWatcher::Poll() {
    if (file == INVALID_HANDLE_VALUE) {
        if (path.empty() && resolvePath) path = resolvePath();
        if (path.empty()) return;
        file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        offset = 0;
        partial.clear();
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) return;
    if (size.QuadPart < offset) {
        offset = 0;
        partial.clear();
        onFoot = false;
    }
    if (buffer.empty()) buffer.resize(kLogReadChunkBytes);
    while (offset < size.QuadPart) {
        LARGE_INTEGER position{};
        position.QuadPart = offset;
        if (!SetFilePointerEx(file, position, nullptr, FILE_BEGIN)) return;
        DWORD read = 0;
        const DWORD want = static_cast<DWORD>(std::min<LONGLONG>(static_cast<LONGLONG>(buffer.size()), size.QuadPart - offset));
        if (!ReadFile(file, buffer.data(), want, &read, nullptr) || read == 0) return;
        offset += read;
        size_t start = 0;
        for (size_t i = 0; i < read; ++i) {
            if (buffer[i] != '\n') continue;
            partial.append(buffer.data() + start, i - start);
            ScanLine(partial);
            partial.clear();
            start = i + 1;
        }
        partial.append(buffer.data() + start, read - start);
        if (partial.size() > kLogPartialLineLimit) partial.clear();
    }
}

GameViewport CaptureGameViewport() {
    GameViewport viewport;
    if (!g_gameWindow) return viewport;
    viewport.minimized = IsIconic(g_gameWindow) != FALSE;
    if (!IsWindowVisible(g_gameWindow) || viewport.minimized) return viewport;
    RECT client{};
    if (!GetClientRect(g_gameWindow, &client)) return viewport;
    POINT origin{client.left, client.top};
    if (!ClientToScreen(g_gameWindow, &origin)) return viewport;
    viewport.left = static_cast<int>(origin.x);
    viewport.top = static_cast<int>(origin.y);
    viewport.width = static_cast<int>(client.right - client.left);
    viewport.height = static_cast<int>(client.bottom - client.top);
    viewport.hasClient = true;
    return viewport;
}

OverlayRefresh RefreshOverlayState(const SettingsState& settings, bool force = false) {
    HWND window = g_window.load();
    if (g_overlay.Throttled(SteadyMillis(), force)) return OverlayRefresh{};
    g_gameLog.Poll();
    g_gameWindow = FindGameWindow();
    const GameViewport viewport = CaptureGameViewport();
    const OverlayRefresh refresh = g_overlay.Refresh(g_telemetry.Read(), settings, viewport,
        g_gameLog.OnFoot(), SteadyMillis(), force);
    if (refresh.throttled || !window) return refresh;
    PlaceWindow(window, refresh.main, refresh.mainX, refresh.mainY, refresh.place, refresh.showMain);
    PlaceWindow(g_gWindow, refresh.card, refresh.cardX, refresh.cardY, refresh.place, refresh.showCard);
    return refresh;
}

void SetWindowMovable(bool movable, const SettingsState& settings) {
    for (HWND window : {g_window.load(), g_gWindow}) {
        if (!window) continue;
        LONG_PTR ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if (movable) ex &= ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
        else ex |= WS_EX_TRANSPARENT;
        SetWindowLongPtrW(window, GWL_EXSTYLE, ex);
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    PresentAll(settings);
}

void ApplyLayout(const SettingsState& settings) {
    RefreshOverlayState(settings, true);
    PresentAll(settings);
}

constexpr Rgb kMenuGround{20, 20, 20};
constexpr Rgb kMenuField{14, 14, 14};
constexpr Rgb kMenuLine{42, 42, 42};
constexpr Rgb kMenuBorder{58, 58, 58};
constexpr Rgb kMenuHover{34, 34, 34};
constexpr Rgb kMenuYellow{255, 212, 0};
constexpr Rgb kMenuYellowHot{255, 226, 77};
constexpr Rgb kMenuText{242, 242, 242};
constexpr Rgb kMenuMuted{163, 163, 163};
constexpr Rgb kMenuInk{10, 10, 10};
constexpr int kMenuPad = 24;
constexpr int kMenuColumnWidth = 340;
constexpr int kMenuRightX = kOpacityMenuWidth - kMenuPad - kMenuColumnWidth;
constexpr int kMenuHeaderHeight = 72;
constexpr int kMenuFooterTop = 640;
constexpr int kMenuOptionStep = 42;

constexpr int kFieldTheme = 0;
constexpr int kFieldLanguage = 1;
constexpr int kFieldUnits = 2;
constexpr int kFieldAccelerationUnits = 3;
constexpr int kFieldGMeterDisplay = 4;
constexpr int kFieldCount = 5;
constexpr int kCheckShowG = 0;
constexpr int kCheckSeparateG = 1;
constexpr int kCheckCount = 2;
constexpr int kMenuCheckTop = 114;
constexpr int kMenuCheckStep = 44;
constexpr int kMenuSectionGap = 16;
constexpr int kMenuLabelLead = 26;
constexpr int kMenuFieldHeight = 48;
constexpr int kMenuShowLabelY = 88;
constexpr int kMenuShowRows = kCheckSeparateG - kCheckShowG;
constexpr int kMenuGMeterDisplayLabelY = kMenuCheckTop + kMenuShowRows * kMenuCheckStep + kMenuSectionGap;
constexpr int kMenuGMeterDisplayTop = kMenuGMeterDisplayLabelY + kMenuLabelLead;
constexpr int kMenuSeparateLabelY = kMenuGMeterDisplayTop + kMenuFieldHeight + kMenuSectionGap;
constexpr int kMenuSeparateTop = kMenuSeparateLabelY + kMenuLabelLead;
constexpr int kMenuSeparateRows = kCheckCount - kCheckSeparateG;
constexpr int kMenuPreviewLabelY = kMenuSeparateTop + kMenuSeparateRows * kMenuCheckStep + kMenuSectionGap;
constexpr int kMenuTileTop = kMenuPreviewLabelY + 28;
constexpr int kMenuTileBottom = kMenuTileTop + 156;
constexpr int kHitNone = -1, kHitClose = 0, kHitSlider = 1, kHitDone = 2, kHitList = 3;
constexpr int kHitField = 10, kHitCheck = 20, kHitOption = 100;

bool InRect(const RECT& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
constexpr RECT MenuCloseRect() { return {kOpacityMenuWidth - 64, 14, kOpacityMenuWidth - 20, 58}; }
constexpr RECT MenuBadgeRect() { return {kOpacityMenuWidth - 76 - 96, 24, kOpacityMenuWidth - 76, 48}; }
constexpr RECT MenuSliderRect() { return {kMenuPad, 116, kMenuPad + kMenuColumnWidth, 148}; }
RECT MenuFieldRect(int f) {
    if (f == kFieldGMeterDisplay)
        return {kMenuRightX, kMenuGMeterDisplayTop, kMenuRightX + kMenuColumnWidth, kMenuGMeterDisplayTop + kMenuFieldHeight};
    const int top = 190 + 92 * f;
    return {kMenuPad, top, kMenuPad + kMenuColumnWidth, top + kMenuFieldHeight};
}
constexpr RECT MenuCheckRect(int c) {
    const int top = c < kCheckSeparateG ? kMenuCheckTop + kMenuCheckStep * (c - kCheckShowG)
        : kMenuSeparateTop + kMenuCheckStep * (c - kCheckSeparateG);
    return {kMenuRightX, top, kMenuRightX + kMenuColumnWidth, top + kMenuCheckStep};
}
constexpr RECT MenuDoneRect() { return {kOpacityMenuWidth - kMenuPad - 120, kMenuFooterTop + 14, kOpacityMenuWidth - kMenuPad, kMenuFooterTop + 58}; }
enum class OverlayEffect { None, Repaint, Relayout, RelayoutAndRaise, RetitleAndRepaint };

const wchar_t* ThemeOptionText(const UiText& text, int i) { return i ? text.themeLight : text.themeDark; }
const wchar_t* LanguageOptionText(const UiText&, int i) {
    return kTexts[(i >= 0 && i < kLanguageCount) ? i : 0].languageName;
}
const wchar_t* SpeedUnitOptionText(const UiText& text, int i) { return i ? text.unitMphOption : text.unitKmhOption; }
const wchar_t* DisplayModeOptionText(const UiText& text, int i) {
    const int index = (i >= 0 && i < kGMeterDisplayModeCount) ? i : 0;
    return text.*(kGMeterDisplayModes[index].label);
}
const wchar_t* AccelerationUnitOptionText(const UiText& text, int i) {
    return i ? text.unitMps2Option : text.unitGOption;
}

int ThemeSelected(const SettingsState& settings) { return settings.lightTheme ? 1 : 0; }
int LanguageSelected(const SettingsState& settings) { return LanguageIndex(settings); }
int SpeedUnitSelected(const SettingsState& settings) { return settings.useMph ? 1 : 0; }
int DisplayModeSelected(const SettingsState& settings) {
    for (int i = 0; i < kGMeterDisplayModeCount; ++i)
        if (kGMeterDisplayModes[i].mode == settings.gMeterDisplayMode) return i;
    return 0;
}
int AccelerationUnitSelected(const SettingsState& settings) {
    return settings.accelerationUnit == AccelerationUnit::MetersPerSecondSquared ? 1 : 0;
}

bool AlwaysEnabled(const SettingsState&) { return true; }
bool GMeterDisplayEnabled(const SettingsState& settings) { return settings.showGMeter; }

OverlayEffect ApplyTheme(SettingsState& settings, int option) {
    settings.lightTheme = option == 1;
    return OverlayEffect::Repaint;
}
OverlayEffect ApplyLanguage(SettingsState& settings, int option) {
    settings.language = std::clamp(option, 0, kLanguageCount - 1);
    return OverlayEffect::RetitleAndRepaint;
}
OverlayEffect ApplySpeedUnit(SettingsState& settings, int option) {
    settings.useMph = option == 1;
    return OverlayEffect::Repaint;
}
OverlayEffect ApplyDisplayMode(SettingsState& settings, int option) {
    const int index = (option >= 0 && option < kGMeterDisplayModeCount) ? option : 0;
    settings.gMeterDisplayMode = kGMeterDisplayModes[index].mode;
    return OverlayEffect::Relayout;
}
OverlayEffect ApplyAccelerationUnit(SettingsState& settings, int option) {
    settings.accelerationUnit = option == 1 ? AccelerationUnit::MetersPerSecondSquared : AccelerationUnit::G;
    return OverlayEffect::Repaint;
}

struct MenuFieldSpec {
    const wchar_t* UiText::* label;
    int optionCount;
    const wchar_t* (*optionText)(const UiText& text, int i);
    int (*selected)(const SettingsState& settings);
    bool (*enabled)(const SettingsState& settings);
    OverlayEffect (*apply)(SettingsState& settings, int option);
};

constexpr MenuFieldSpec kMenuFields[] = {
    {&UiText::background, 2, ThemeOptionText, ThemeSelected, AlwaysEnabled, ApplyTheme},
    {&UiText::language, kLanguageCount, LanguageOptionText, LanguageSelected, AlwaysEnabled, ApplyLanguage},
    {&UiText::units, 2, SpeedUnitOptionText, SpeedUnitSelected, AlwaysEnabled, ApplySpeedUnit},
    {&UiText::accelerationUnits, 2, AccelerationUnitOptionText, AccelerationUnitSelected, AlwaysEnabled,
        ApplyAccelerationUnit},
    {&UiText::gMeterDisplay, kGMeterDisplayModeCount, DisplayModeOptionText, DisplayModeSelected, GMeterDisplayEnabled,
        ApplyDisplayMode},
};
static_assert(sizeof(kMenuFields) / sizeof(kMenuFields[0]) == static_cast<size_t>(kFieldCount),
    "one menu field descriptor per field");

const MenuFieldSpec& MenuField(int f) { return kMenuFields[f]; }
int MenuOptionCount(int f) { return MenuField(f).optionCount; }
bool MenuFieldEnabled(const SettingsState& settings, int f) { return MenuField(f).enabled(settings); }
RECT MenuListRect(int f) {
    const RECT box = MenuFieldRect(f);
    return {box.left, box.bottom + 6, box.right, box.bottom + 6 + 12 + MenuOptionCount(f) * kMenuOptionStep - 2};
}
RECT MenuOptionRect(int f, int i) {
    const RECT list = MenuListRect(f);
    const int top = list.top + 6 + i * kMenuOptionStep;
    return {list.left + 6, top, list.right - 6, top + kMenuOptionStep - 2};
}
const wchar_t* MenuFieldLabel(const UiText* text, int f) { return text->*(MenuField(f).label); }
const wchar_t* MenuOptionText(const UiText* text, int f, int i) { return MenuField(f).optionText(*text, i); }
int MenuSelected(const SettingsState& settings, int f) { return MenuField(f).selected(settings); }
bool MenuCheckValue(const SettingsState& settings, int c) {
    return c == kCheckShowG ? settings.showGMeter : settings.gMeterSeparate;
}
const wchar_t* MenuCheckText(const SettingsState& settings, int c) {
    const UiText* text = TextFor(settings);
    return c == kCheckShowG ? text->showGMeter : text->gMeterSeparate;
}

struct MenuHitTest {
    const SettingsState& settings;
    int open;

    int operator()(int x, int y) const {
        if (open >= 0 && MenuFieldEnabled(settings, open) && InRect(MenuListRect(open), x, y)) {
            for (int i = 0; i < MenuOptionCount(open); ++i)
                if (InRect(MenuOptionRect(open, i), x, y)) return kHitOption + i;
            return kHitList;
        }
        if (InRect(MenuCloseRect(), x, y)) return kHitClose;
        if (InRect(MenuSliderRect(), x, y)) return kHitSlider;
        for (int f = 0; f < kFieldCount; ++f)
            if (MenuFieldEnabled(settings, f) && InRect(MenuFieldRect(f), x, y)) return kHitField + f;
        for (int c = 0; c < kCheckCount; ++c)
            if (InRect(MenuCheckRect(c), x, y)) return kHitCheck + c;
        if (InRect(MenuDoneRect(), x, y)) return kHitDone;
        return kHitNone;
    }
};

std::wstring MenuUpper(const wchar_t* locale, const wchar_t* text) {
    constexpr DWORD flags = LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING;
    const int n = LCMapStringEx(locale, flags, text, -1, nullptr, 0, nullptr, nullptr, 0);
    if (n <= 0) return text;
    std::wstring out(static_cast<size_t>(n), L'\0');
    LCMapStringEx(locale, flags, text, -1, &out[0], n, nullptr, nullptr, 0);
    while (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

void MenuFill(PixelTarget target, double l, double t, double r, double b, double radius, Rgb c, double alpha = 1.0) {
    FillShape(target, l - 1, t - 1, r + 1, b + 1,
        [=](double px, double py) { return SdRoundRect(px, py, l, t, r, b, radius); }, Solid(c), alpha);
}
void MenuFill(PixelTarget target, const RECT& r, double radius, Rgb c) {
    MenuFill(target, r.left, r.top, r.right, r.bottom, radius, c);
}
void MenuBox(PixelTarget target, const RECT& r, double radius, Rgb border, Rgb fill) {
    MenuFill(target, r, radius, border);
    MenuFill(target, r.left + 1.0, r.top + 1.0, r.right - 1.0, r.bottom - 1.0, radius - 1.0, fill);
}
void MenuStroke(PixelTarget target, double ax, double ay, double bx, double by, double width, Rgb c) {
    FillShape(target, std::min(ax, bx) - width, std::min(ay, by) - width, std::max(ax, bx) + width, std::max(ay, by) + width,
        [=](double px, double py) { return SdSegment(px, py, ax, ay, bx, by, width / 2.0); }, Solid(c));
}
void MenuChevron(PixelTarget target, double cx, double cy, bool up, Rgb c) {
    const double d = up ? -2.5 : 2.5;
    MenuStroke(target, cx - 5, cy - d, cx, cy + d, 2.0, c);
    MenuStroke(target, cx, cy + d, cx + 5, cy - d, 2.0, c);
}
void MenuTick(PixelTarget target, double x, double y, double size, Rgb c) {
    MenuStroke(target, x, y + 0.52 * size, x + 0.38 * size, y + 0.88 * size, 2.2, c);
    MenuStroke(target, x + 0.38 * size, y + 0.88 * size, x + size, y + 0.12 * size, 2.2, c);
}
void MenuLabel(HDC dc, const Fonts& fonts, const wchar_t* locale, const wchar_t* text, RECT r,
    Rgb color = kMenuMuted) {
    const int previous = SetTextCharacterExtra(dc, 1);
    DrawTextIn(dc, fonts.menuSmall, Ref(color), MenuUpper(locale, text).c_str(), r, DT_LEFT | DT_END_ELLIPSIS);
    SetTextCharacterExtra(dc, previous);
}

GForceReading DemoGForceReading() {
    GForceReading demo;
    demo.available = true;
    demo.bodyG = Vec2{-0.16f, 0.06f};
    demo.magnitude = 0.17;
    demo.peak = 0.20;
    demo.trail = {Vec2{0.0f, 0.0f}, Vec2{-0.06f, 0.02f}, Vec2{-0.11f, 0.04f}, Vec2{-0.16f, 0.06f}};
    return demo;
}

struct MenuAction {
    bool repaint = false;
    bool applyLiveTransparency = false;
    bool commitSettings = false;
    bool closeRequested = false;
    bool captureMouse = false;
    bool releaseMouse = false;
    OverlayEffect overlay = OverlayEffect::None;
};

class MenuView {
public:
    MenuView(const uint32_t* pixelData, int viewWidth, int viewHeight, HDC source)
        : data(pixelData), width(viewWidth), height(viewHeight), dc(source) {}

    const uint32_t* Pixels() const { return data; }
    int Width() const { return width; }
    int Height() const { return height; }
    HDC Dc() const { return dc; }
    bool Valid() const { return data != nullptr && dc != nullptr; }

private:
    const uint32_t* data = nullptr;
    int width = 0;
    int height = 0;
    HDC dc = nullptr;
};

class SettingsMenu {
public:
    explicit SettingsMenu(HINSTANCE module = nullptr) : previewCompositor(module) { fonts.Create(); }
    ~SettingsMenu() { fonts.Destroy(); }
    SettingsMenu(const SettingsMenu&) = delete;
    SettingsMenu& operator=(const SettingsMenu&) = delete;
    SettingsMenu(SettingsMenu&&) = delete;
    SettingsMenu& operator=(SettingsMenu&&) = delete;

    void ResetForOpen();
    MenuView Render(const SettingsState& settings, const TelemetrySnapshot& snapshot, const GForceReading& gForce);
    bool InCaptionRegion(int x, int y) const;
    bool Tracking() const { return tracking; }
    void SetTracking(bool value) { tracking = value; }
    MenuAction OnMouseMove(SettingsState& settings, int x, int y);
    MenuAction OnMouseLeave(SettingsState& settings);
    MenuAction OnLButtonDown(SettingsState& settings, int x, int y);
    MenuAction OnLButtonUp(SettingsState& settings);
    MenuAction OnCaptureChanged(SettingsState& settings);
    MenuAction OnKeyDown(SettingsState& settings, int virtualKey);
    MenuAction OnDeactivate(SettingsState& settings);

private:
    static int TransparencyAt(int x);
    static OverlayEffect Choose(SettingsState& settings, int field, int option);

    Canvas canvas;
    MainPanelCompositor previewCompositor;
    Fonts fonts;
    int openField = kHitNone;
    int hotTarget = kHitNone;
    bool sliding = false;
    bool tracking = false;
};

std::unique_ptr<SettingsMenu> g_menu;

void SettingsMenu::ResetForOpen() {
    openField = kHitNone;
    hotTarget = kHitNone;
}

bool SettingsMenu::InCaptionRegion(int x, int y) const {
    return y < kMenuHeaderHeight && openField < 0 && !InRect(MenuCloseRect(), x, y);
}

int SettingsMenu::TransparencyAt(int x) {
    const RECT slider = MenuSliderRect();
    const double trackL = slider.left + 10.0, trackR = slider.right - 10.0;
    return std::clamp(static_cast<int>(std::lround((x - trackL) / (trackR - trackL) * kMaxTransparency)),
        0, kMaxTransparency);
}

OverlayEffect SettingsMenu::Choose(SettingsState& settings, int field, int option) {
    return MenuField(field).apply(settings, option);
}

MenuAction SettingsMenu::OnMouseMove(SettingsState& settings, int x, int y) {
    MenuAction action;
    if (sliding) {
        const int value = TransparencyAt(x);
        if (value != settings.transparency) {
            settings.transparency = value;
            action.applyLiveTransparency = true;
            action.repaint = true;
        }
    }
    const int hot = sliding ? kHitSlider : MenuHitTest{settings, openField}(x, y);
    if (hot != hotTarget) {
        hotTarget = hot;
        action.repaint = true;
    }
    return action;
}

MenuAction SettingsMenu::OnMouseLeave(SettingsState&) {
    MenuAction action;
    tracking = false;
    if (hotTarget != kHitNone && !sliding) {
        hotTarget = kHitNone;
        action.repaint = true;
    }
    return action;
}

MenuAction SettingsMenu::OnLButtonDown(SettingsState& settings, int x, int y) {
    MenuAction action;
    const int hit = MenuHitTest{settings, openField}(x, y);
    if (openField >= 0 && MenuFieldEnabled(settings, openField)) {
        const int open = openField;
        if (hit == kHitList) return action;
        openField = kHitNone;
        if (hit >= kHitOption) {
            action.overlay = Choose(settings, open, hit - kHitOption);
            action.commitSettings = true;
        } else if (hit >= kHitField && hit < kHitField + kFieldCount && hit - kHitField != open) {
            openField = hit - kHitField;
        }
        action.repaint = true;
        return action;
    }
    if (hit == kHitClose || hit == kHitDone) {
        action.closeRequested = true;
    } else if (hit == kHitSlider) {
        sliding = true;
        action.captureMouse = true;
        const int value = TransparencyAt(x);
        if (value != settings.transparency) {
            settings.transparency = value;
            action.applyLiveTransparency = true;
        }
    } else if (hit >= kHitField && hit < kHitField + kFieldCount) {
        openField = hit - kHitField;
    } else if (hit >= kHitCheck && hit < kHitCheck + kCheckCount) {
        const int check = hit - kHitCheck;
        bool& flag = check == kCheckShowG ? settings.showGMeter : settings.gMeterSeparate;
        flag = !flag;
        if (!settings.showGMeter && openField == kFieldGMeterDisplay) openField = kHitNone;
        action.overlay = OverlayEffect::RelayoutAndRaise;
        action.commitSettings = true;
    }
    action.repaint = true;
    return action;
}

MenuAction SettingsMenu::OnLButtonUp(SettingsState&) {
    MenuAction action;
    if (!sliding) return action;
    sliding = false;
    action.releaseMouse = true;
    action.commitSettings = true;
    action.repaint = true;
    return action;
}

MenuAction SettingsMenu::OnCaptureChanged(SettingsState&) {
    MenuAction action;
    if (!sliding) return action;
    sliding = false;
    action.commitSettings = true;
    return action;
}

MenuAction SettingsMenu::OnKeyDown(SettingsState&, int virtualKey) {
    MenuAction action;
    if (virtualKey != VK_ESCAPE) return action;
    if (openField >= 0) openField = kHitNone;
    else action.closeRequested = true;
    action.repaint = true;
    return action;
}

MenuAction SettingsMenu::OnDeactivate(SettingsState&) {
    MenuAction action;
    if (openField < 0) return action;
    openField = kHitNone;
    action.repaint = true;
    return action;
}

MenuView SettingsMenu::Render(const SettingsState& settings, const TelemetrySnapshot& snapshot,
    const GForceReading& gForce) {
    constexpr int W = kOpacityMenuWidth, H = kOpacityMenuHeight;
    const UiText* text = TextFor(settings);
    const wchar_t* locale = kLanguageCodes[LanguageIndex(settings)];
    if (!canvas.Create(W, H)) return MenuView(nullptr, 0, 0, nullptr);
    const PixelTarget target{canvas.Pixels(), W, H};
    HDC dc = canvas.Dc();
    std::fill(canvas.Pixels(), canvas.Pixels() + static_cast<size_t>(W) * H, Pack(kMenuGround));

    MenuFill(target, 0, 0, W, 1, 0, kMenuLine);
    MenuFill(target, 0, H - 1.0, W, H, 0, kMenuLine);
    MenuFill(target, 0, 0, 1, H, 0, kMenuLine);
    MenuFill(target, W - 1.0, 0, W, H, 0, kMenuLine);
    MenuFill(target, kMenuPad, 22, kMenuPad + 8.0, 50, 2, kMenuYellow);
    MenuFill(target, 0, kMenuHeaderHeight - 1.0, W, kMenuHeaderHeight, 0, kMenuLine);
    const RECT badge = MenuBadgeRect();
    MenuBox(target, badge, 6, kMenuYellow, kMenuGround);
    const RECT close = MenuCloseRect();
    if (hotTarget == kHitClose) MenuFill(target, close, 8, kMenuHover);
    {
        const double cx = (static_cast<double>(close.left) + close.right) / 2.0, cy = (static_cast<double>(close.top) + close.bottom) / 2.0;
        MenuStroke(target, cx - 7, cy - 7, cx + 7, cy + 7, 2.0, kMenuText);
        MenuStroke(target, cx + 7, cy - 7, cx - 7, cy + 7, 2.0, kMenuText);
    }

    const RECT slider = MenuSliderRect();
    const double trackL = slider.left + 10.0, trackR = slider.right - 10.0;
    const double trackY = (static_cast<double>(slider.top) + slider.bottom) / 2.0;
    const double thumbX = trackL + (trackR - trackL) * settings.transparency / static_cast<double>(kMaxTransparency);
    MenuFill(target, trackL - 3, trackY - 3, trackR + 3, trackY + 3, 3, kMenuBorder);
    MenuFill(target, trackL - 3, trackY - 3, thumbX + 3, trackY + 3, 3, kMenuYellow);
    const double thumbR = sliding || hotTarget == kHitSlider ? 10.5 : 9.0;
    FillShape(target, thumbX - thumbR - 1, trackY - thumbR - 1, thumbX + thumbR + 1, trackY + thumbR + 1,
        [=](double px, double py) { return SdCircle(px, py, thumbX, trackY, thumbR); }, Solid(kMenuYellow));
    FillShape(target, thumbX - 4, trackY - 4, thumbX + 4, trackY + 4,
        [=](double px, double py) { return SdCircle(px, py, thumbX, trackY, 3.0); }, Solid(kMenuInk));

    for (int f = 0; f < kFieldCount; ++f) {
        const RECT box = MenuFieldRect(f);
        const bool enabled = MenuFieldEnabled(settings, f);
        const bool open = enabled && openField == f;
        const Rgb border = !enabled ? kMenuLine : (open || hotTarget == kHitField + f ? kMenuYellow : kMenuBorder);
        const Rgb chevron = enabled ? kMenuYellow : Mix(kMenuMuted, kMenuGround, 0.5);
        MenuBox(target, box, 10, border, kMenuField);
        MenuChevron(target, box.right - 22.0, (static_cast<double>(box.top) + box.bottom) / 2.0, open, chevron);
    }

    for (int c = 0; c < kCheckCount; ++c) {
        const RECT row = MenuCheckRect(c);
        const int top = (row.top + row.bottom) / 2 - 10;
        const RECT box{row.left, top, row.left + 20, top + 20};
        if (MenuCheckValue(settings, c)) {
            MenuFill(target, box, 4, hotTarget == kHitCheck + c ? kMenuYellowHot : kMenuYellow);
            MenuTick(target, box.left + 4.0, box.top + 4.0, 12.0, kMenuInk);
        } else {
            MenuBox(target, box, 4, hotTarget == kHitCheck + c ? kMenuYellow : kMenuMuted, kMenuField);
        }
    }

    const RECT previewBox{kMenuRightX, kMenuTileTop, kMenuRightX + kMenuColumnWidth, kMenuTileBottom};
    const Rgb previewFill = PaletteFor(settings).light ? Rgb{228, 232, 238} : kMenuField;
    MenuBox(target, previewBox, 10, kMenuLine, previewFill);

    MenuFill(target, 0, kMenuFooterTop, W, kMenuFooterTop + 1.0, 0, kMenuLine);
    const RECT done = MenuDoneRect();
    MenuFill(target, done, 10, hotTarget == kHitDone ? kMenuYellowHot : kMenuYellow);
    GdiFlush();

    MainPanelRequest previewReq = MainPanelRequestFor(settings);
    previewReq.speedLimitMps = snapshot.speedLimitMps;
    previewReq.gForce = gForce;
    const PanelFrames previewFrames = previewCompositor.Render(previewReq);
    const int panelX = previewBox.left + (kMenuColumnWidth - previewFrames.PanelWidth()) / 2;
    const int panelY = previewBox.top + ((kMenuTileBottom - kMenuTileTop) - previewFrames.PanelHeight()) / 2;
    const RECT previewClip{previewBox.left + 2, previewBox.top + 2, previewBox.right - 2, previewBox.bottom - 2};
    previewFrames.BlitPreview(target, panelX, panelY, previewClip);

    DrawTextIn(dc, fonts.menuTitle, Ref(kMenuText), MenuUpper(locale, text->settingsTitle).c_str(),
        RECT{kMenuPad + 22, 14, badge.left - 12, 38}, DT_LEFT | DT_END_ELLIPSIS);
    DrawTextIn(dc, fonts.menuHint, Ref(kMenuMuted), kVersionTitle, RECT{kMenuPad + 22, 38, badge.left - 12, 58}, DT_LEFT | DT_END_ELLIPSIS);
    DrawTextIn(dc, fonts.menuSmall, Ref(kMenuYellow), L"CTRL+F12", badge, DT_CENTER);

    MenuLabel(dc, fonts, locale, text->transparencyTitle, RECT{kMenuPad, 88, kMenuPad + kMenuColumnWidth - 80, 112});
    wchar_t amount[16]{};
    _snwprintf_s(amount, _countof(amount), _TRUNCATE, L"%d %%", settings.transparency);
    DrawTextIn(dc, fonts.menuTitle, Ref(kMenuYellow), amount, RECT{kMenuPad + kMenuColumnWidth - 80, 86, kMenuPad + kMenuColumnWidth, 114}, DT_RIGHT);

    for (int f = 0; f < kFieldCount; ++f) {
        const RECT box = MenuFieldRect(f);
        const bool enabled = MenuFieldEnabled(settings, f);
        const Rgb labelColor = enabled ? kMenuMuted : Mix(kMenuMuted, kMenuGround, 0.5);
        const Rgb valueColor = enabled ? kMenuText : Mix(kMenuMuted, kMenuGround, 0.5);
        MenuLabel(dc, fonts, locale, MenuFieldLabel(text, f), RECT{box.left, box.top - 26, box.right, box.top - 6}, labelColor);
        DrawTextIn(dc, fonts.menuLabel, Ref(valueColor), MenuOptionText(text, f, MenuSelected(settings, f)),
            RECT{box.left + 16, box.top, box.right - 40, box.bottom}, DT_LEFT | DT_END_ELLIPSIS);
    }

    MenuLabel(dc, fonts, locale, text->showTitle, RECT{kMenuRightX, kMenuShowLabelY, kMenuRightX + kMenuColumnWidth, kMenuShowLabelY + 24});
    MenuLabel(dc, fonts, locale, text->separateTitle, RECT{kMenuRightX, kMenuSeparateLabelY, kMenuRightX + kMenuColumnWidth, kMenuSeparateLabelY + 24});
    MenuLabel(dc, fonts, locale, text->preview, RECT{kMenuRightX, kMenuPreviewLabelY, kMenuRightX + kMenuColumnWidth, kMenuPreviewLabelY + 22});
    for (int c = 0; c < kCheckCount; ++c) {
        const RECT row = MenuCheckRect(c);
        DrawTextIn(dc, fonts.menuLabel, Ref(kMenuText), MenuCheckText(settings, c), RECT{row.left + 32, row.top, row.right, row.bottom},
            DT_LEFT | DT_END_ELLIPSIS);
    }

    DrawTextIn(dc, fonts.menuHint, Ref(kMenuMuted), text->moveHint, RECT{kMenuPad, kMenuFooterTop + 14, done.left - 16, kMenuFooterTop + 58},
        DT_LEFT | DT_END_ELLIPSIS);
    {
        const int previous = SetTextCharacterExtra(dc, 1);
        DrawTextIn(dc, fonts.menuValue, Ref(kMenuInk), MenuUpper(locale, text->done).c_str(), done, DT_CENTER);
        SetTextCharacterExtra(dc, previous);
    }

    if (openField >= 0 && MenuFieldEnabled(settings, openField)) {
        GdiFlush();
        const RECT list = MenuListRect(openField);
        FillShape(target, list.left - 14.0, list.top - 8.0, list.right + 14.0, list.bottom + 22.0,
            [=](double px, double py) { return SdRoundRect(px, py, list.left, list.top + 4.0, list.right, list.bottom + 4.0, 10); },
            Solid(kMenuInk), 0.6, 12.0);
        MenuBox(target, list, 10, kMenuYellow, kMenuField);
        const int selected = MenuSelected(settings, openField);
        for (int i = 0; i < MenuOptionCount(openField); ++i) {
            const RECT o = MenuOptionRect(openField, i);
            if (i == selected) {
                MenuFill(target, o, 7, kMenuYellow);
                MenuTick(target, o.right - 26.0, (static_cast<double>(o.top) + o.bottom) / 2.0 - 6.0, 12.0, kMenuInk);
            } else if (hotTarget == kHitOption + i) {
                MenuFill(target, o, 7, kMenuHover);
            }
        }
        GdiFlush();
        for (int i = 0; i < MenuOptionCount(openField); ++i) {
            const RECT o = MenuOptionRect(openField, i);
            DrawTextIn(dc, i == selected ? fonts.menuValue : fonts.menuLabel, Ref(i == selected ? kMenuInk : kMenuText),
                MenuOptionText(text, openField, i), RECT{o.left + 12, o.top, o.right - 36, o.bottom}, DT_LEFT | DT_END_ELLIPSIS);
        }
    }
    GdiFlush();
    return MenuView(canvas.Pixels(), W, H, canvas.Dc());
}

std::wstring WindowTitle(const wchar_t* caption) {
    return std::wstring(kVersionTitle) + L" - " + caption;
}

void ApplyMenuOverlay(OverlayEffect effect, const SettingsState& settings) {
    if (effect == OverlayEffect::RetitleAndRepaint) {
        const UiText* text = TextFor(settings);
        if (g_opacityMenu) SetWindowTextW(g_opacityMenu, WindowTitle(text->settingsTitle).c_str());
        if (g_gWindow) SetWindowTextW(g_gWindow, WindowTitle(text->showGMeter).c_str());
        PresentAll(settings);
    } else if (effect == OverlayEffect::Relayout || effect == OverlayEffect::RelayoutAndRaise) {
        ApplyLayout(settings);
    } else if (effect == OverlayEffect::Repaint) {
        PresentAll(settings);
    }
}

void ApplyMenuAction(HWND hwnd, const MenuAction& action, const SettingsState& settings) {
    if (action.releaseMouse) ReleaseCapture();
    if (action.captureMouse) SetCapture(hwnd);
    if (action.overlay != OverlayEffect::None) ApplyMenuOverlay(action.overlay, settings);
    else if (action.applyLiveTransparency) ApplyWindowTransparency(settings);
    if (action.overlay == OverlayEffect::RelayoutAndRaise)
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (action.commitSettings) HostSettingsStore().Save(settings);
    if (action.closeRequested) ShowWindow(hwnd, SW_HIDE);
    if (action.repaint) InvalidateRect(hwnd, nullptr, FALSE);
}

LRESULT CALLBACK OpacityMenuProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!g_menu) return DefWindowProcW(hwnd, msg, wParam, lParam);
    SettingsMenu& menu = *g_menu;
    switch (msg) {
    case WM_NCHITTEST: {
        const LRESULT hit = DefWindowProcW(hwnd, msg, wParam, lParam);
        if (hit != HTCLIENT) return hit;
        POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(hwnd, &p);
        return menu.InCaptionRegion(p.x, p.y) ? HTCAPTION : HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        if (!menu.Tracking()) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            menu.SetTracking(TrackMouseEvent(&track) != FALSE);
        }
        const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
        ApplyMenuAction(hwnd, menu.OnMouseMove(g_settings, x, y), g_settings);
        return 0;
    }
    case WM_MOUSELEAVE:
        ApplyMenuAction(hwnd, menu.OnMouseLeave(g_settings), g_settings);
        return 0;
    case WM_LBUTTONDOWN:
        ApplyMenuAction(hwnd, menu.OnLButtonDown(g_settings, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)), g_settings);
        return 0;
    case WM_LBUTTONUP:
        ApplyMenuAction(hwnd, menu.OnLButtonUp(g_settings), g_settings);
        return 0;
    case WM_CAPTURECHANGED:
        ApplyMenuAction(hwnd, menu.OnCaptureChanged(g_settings), g_settings);
        return 0;
    case WM_KEYDOWN: {
        const MenuAction action = menu.OnKeyDown(g_settings, static_cast<int>(wParam));
        if (!action.repaint && !action.closeRequested) break;
        ApplyMenuAction(hwnd, action, g_settings);
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) ApplyMenuAction(hwnd, menu.OnDeactivate(g_settings), g_settings);
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        const GForceReading live = g_overlay.CurrentGForce();
        const MenuView view = menu.Render(g_settings, g_telemetry.Read(),
            live.available ? live : DemoGForceReading());
        if (view.Valid()) BitBlt(dc, 0, 0, view.Width(), view.Height(), view.Dc(), 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ToggleOpacityMenu() {
    if (!g_opacityMenu || !g_menu) return;
    if (IsWindowVisible(g_opacityMenu)) {
        ShowWindow(g_opacityMenu, SW_HIDE);
        return;
    }
    RECT target{};
    if (!g_gameWindow || !GetWindowRect(g_gameWindow, &target)) {
        target.left = 0;
        target.top = 0;
        target.right = GetSystemMetrics(SM_CXSCREEN);
        target.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    const int x = std::max(static_cast<int>(target.left), static_cast<int>(target.left + ((target.right - target.left) - kOpacityMenuWidth) / 2));
    const int y = std::max(static_cast<int>(target.top), static_cast<int>(target.top + ((target.bottom - target.top) - kOpacityMenuHeight) / 2));
    g_menu->ResetForOpen();
    SetWindowPos(g_opacityMenu, HWND_TOPMOST, x, y, kOpacityMenuWidth, kOpacityMenuHeight, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    ShowWindow(g_opacityMenu, SW_SHOWNOACTIVATE);
    InvalidateRect(g_opacityMenu, nullptr, FALSE);
}

LRESULT CALLBACK CardProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCHITTEST:
        return g_overlay.DragMode() ? HTCAPTION : HTTRANSPARENT;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        if (!RegisterHotKey(hwnd, kMoveHotkeyId, MOD_CONTROL | MOD_NOREPEAT, VK_F11))
            LogWarning("HaulETA: Ctrl+F11 is already used by another program; panel moving is unavailable.");
        if (!RegisterHotKey(hwnd, kOpacityHotkeyId, MOD_CONTROL | MOD_NOREPEAT, VK_F12))
            LogWarning("HaulETA: Ctrl+F12 is already used by another program; the transparency slider is unavailable.");
        SetTimer(hwnd, kTimerId, 250, nullptr);
        SetTimer(hwnd, kGMeterTimerId, kGMeterIntervalMs, nullptr);
        return 0;
    }
    case WM_HOTKEY:
        if (wParam == kMoveHotkeyId) {
            const PersistPositions persist = g_overlay.ToggleDragMode();
            SetWindowMovable(g_overlay.DragMode(), g_settings);
            if (persist == PersistPositions::Save) SavePositions(g_settings);
        } else if (wParam == kOpacityHotkeyId) {
            ToggleOpacityMenu();
        }
        return 0;
    case WM_NCHITTEST:
        return g_overlay.DragMode() ? HTCAPTION : HTTRANSPARENT;
    case WM_TIMER:
        if (wParam == kGlowTimerId) {
            OnGlowTimer(hwnd, g_settings);
            return 0;
        }
        if (wParam == kGMeterTimerId) {
            if (g_overlay.StepGMeter(g_telemetry.Read().acceleration, g_settings.showGMeter, SteadyMillis()) ==
                GMeterAdvance::Skipped) return 0;
            PresentAll(g_settings);
            return 0;
        }
        if (RefreshOverlayState(g_settings).startGlow) StartGlowAnimation(hwnd);
        PresentAll(g_settings);
        if (g_opacityMenu && IsWindowVisible(g_opacityMenu)) {
            SetWindowPos(g_opacityMenu, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            InvalidateRect(g_opacityMenu, nullptr, FALSE);
        }
        return 0;
    case kGlowMessage:
        StartGlowAnimation(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, kTimerId);
        KillTimer(hwnd, kGlowTimerId);
        KillTimer(hwnd, kGMeterTimerId);
        UnregisterHotKey(hwnd, kMoveHotkeyId);
        UnregisterHotKey(hwnd, kOpacityHotkeyId);
        if (g_overlay.ShouldPersistPositions() == PersistPositions::Save) SavePositions(g_settings);
        g_overlay.Reset();
        g_window = nullptr;
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void WindowMain() {
    g_settings = HostSettingsStore().Load();
    g_gameLog = GameLogWatcher(GameLogPath);
    g_menu = std::make_unique<SettingsMenu>(g_module);
    g_compositor = std::make_unique<MainPanelCompositor>(g_module);
    g_retainedMain = RetainedFrame{};
    g_retainedCard = RetainedFrame{};

    const MainPanelLayout layout(g_settings.showGMeter, g_settings.gMeterSeparate, g_settings.gMeterDisplayMode);
    const PanelSize main = layout.Main();
    const PanelSize card = layout.Card();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = g_module;
    wc.lpfnWndProc = WindowProc;
    wc.lpszClassName = L"HaulETASimpleOverlayWindow01";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc)) {
        g_compositor.reset();
        g_menu.reset();
        return;
    }

    WNDCLASSEXW cardClass{};
    cardClass.cbSize = sizeof(cardClass);
    cardClass.hInstance = g_module;
    cardClass.lpfnWndProc = CardProc;
    cardClass.lpszClassName = L"HaulETASimpleCardWindow01";
    cardClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    const bool cardClassRegistered = RegisterClassExW(&cardClass) != 0;

    WNDCLASSEXW menuClass{};
    menuClass.cbSize = sizeof(menuClass);
    menuClass.hInstance = g_module;
    menuClass.lpfnWndProc = OpacityMenuProc;
    menuClass.lpszClassName = L"HaulETASimpleOpacityMenu01";
    menuClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    const bool menuClassRegistered = RegisterClassExW(&menuClass) != 0;

    g_gameWindow = FindGameWindow();
    const std::wstring menuTitle = WindowTitle(TextFor(g_settings)->settingsTitle);
    if (menuClassRegistered) {
        g_opacityMenu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            menuClass.lpszClassName, menuTitle.c_str(),
            WS_POPUP, CW_USEDEFAULT, CW_USEDEFAULT,
            kOpacityMenuWidth, kOpacityMenuHeight, nullptr, nullptr, g_module, nullptr);
        if (g_opacityMenu) {
            constexpr DWORD roundCorners = 2;
            DwmSetWindowAttribute(g_opacityMenu, 33, &roundCorners, sizeof(roundCorners));
        }
    }

    constexpr DWORD kLayeredStyle = WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    if (cardClassRegistered) {
        g_gWindow = CreateWindowExW(kLayeredStyle, cardClass.lpszClassName,
            WindowTitle(TextFor(g_settings)->showGMeter).c_str(), WS_POPUP,
            g_settings.gMeterPosition.x - layout.GlowMargin(), g_settings.gMeterPosition.y - layout.GlowMargin(),
            card.windowWidth, card.windowHeight, nullptr, nullptr, g_module, nullptr);
    }

    HWND window = CreateWindowExW(kLayeredStyle,
        wc.lpszClassName, kVersionTitle, WS_POPUP, g_settings.position.x - layout.GlowMargin(),
        g_settings.position.y - layout.GlowMargin(), main.windowWidth, main.windowHeight,
        nullptr, nullptr, g_module, nullptr);
    if (window) {
        g_window = window;
        PresentAll(g_settings);
        ShowWindow(window, SW_HIDE);
        RefreshOverlayState(g_settings, true);
        MSG msg{};
        while (g_running.load() && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (HWND remaining = g_window.load()) DestroyWindow(remaining);
    }

    if (g_gWindow) DestroyWindow(g_gWindow);
    g_gWindow = nullptr;
    if (g_opacityMenu) {
        DestroyWindow(g_opacityMenu);
        g_opacityMenu = nullptr;
    }
    g_compositor.reset();
    g_retainedMain = RetainedFrame{};
    g_retainedCard = RetainedFrame{};
    if (menuClassRegistered) UnregisterClassW(menuClass.lpszClassName, g_module);
    if (cardClassRegistered) UnregisterClassW(cardClass.lpszClassName, g_module);
    UnregisterClassW(wc.lpszClassName, g_module);
    g_gameLog = GameLogWatcher{};
    g_menu.reset();
    g_overlay.Reset();
}

void StopWindow() {
    g_running = false;
    if (HWND window = g_window.load()) PostMessageW(window, WM_CLOSE, 0, 0);
    if (g_windowThread.joinable()) g_windowThread.join();
}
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
    if (frame.timerRestart || (previous && frame.physicsMicroseconds <= previous->physicsMicroseconds)) {
        previous.reset();
        return std::nullopt;
    }
    if (!frame.bodyVelocity || !frame.orientation) return std::nullopt;
    std::optional<Vec2> reading;
    if (previous) {
        const double interval = (frame.physicsMicroseconds - previous->physicsMicroseconds) / 1000000.0;
        if (interval > kMotionTimeoutSeconds) {
            previous.reset();
            return std::nullopt;
        }
        const Mat3 rotation = Multiply(Transpose(OrientationMatrix(*frame.orientation)),
            OrientationMatrix(*previous->orientation));
        const Vec3 earlier = Rotate(rotation, *previous->bodyVelocity);
        reading = Vec2{static_cast<float>((static_cast<double>(frame.bodyVelocity->x) - earlier.x) / interval),
            static_cast<float>((static_cast<double>(frame.bodyVelocity->z) - earlier.z) / interval)};
    }
    previous = frame;
    return reading;
}

void VehicleBodyAcceleration::Reset() {
    previous.reset();
}

Telemetry::Telemetry(std::function<void()> lampsChanged) : onLampsChanged(std::move(lampsChanged)) {}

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

void SCSAPIFUNC Telemetry::StoreDrivingState(const scs_event_t event, const void*, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    if (event == SCS_TELEMETRY_EVENT_started) owner->SetDriverActive(true);
    else if (event == SCS_TELEMETRY_EVENT_paused) owner->SetDriverActive(false);
}

void SCSAPIFUNC Telemetry::StoreMotionVelocity(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    owner->SetBodyVelocity(ReadOptional<Vec3>(value, SCS_VALUE_TYPE_fvector,
        [](const scs_value_t& reading) {
            return Vec3{reading.value_fvector.x, reading.value_fvector.y, reading.value_fvector.z};
        }));
}

void SCSAPIFUNC Telemetry::StoreMotionPlacement(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    owner->SetOrientation(ReadOptional<Orientation>(value, SCS_VALUE_TYPE_dplacement,
        [](const scs_value_t& reading) {
            const scs_value_euler_t& euler = reading.value_dplacement.orientation;
            return Orientation{euler.heading, euler.pitch, euler.roll};
        }));
}

void SCSAPIFUNC Telemetry::StoreFrameStart(const scs_event_t, const void* const eventInfo, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    const auto* start = static_cast<const scs_telemetry_frame_start_t*>(eventInfo);
    if (!start) {
        owner->BeginMotionFrame(0, true);
        return;
    }
    owner->BeginMotionFrame(start->paused_simulation_time,
        (start->flags & SCS_TELEMETRY_FRAME_START_FLAG_timer_restart) != 0);
}

void SCSAPIFUNC Telemetry::StoreFrameEnd(const scs_event_t, const void*, const scs_context_t context) {
    Telemetry* owner = Owner(context);
    if (!owner) return;
    owner->EndMotionFrame();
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

void Telemetry::BeginMotionFrame(scs_timestamp_t physicsMicroseconds, bool timerRestart) {
    std::lock_guard<std::mutex> lock(mutex);
    pendingFrame = MotionFrame{};
    pendingFrame.physicsMicroseconds = physicsMicroseconds;
    pendingFrame.timerRestart = timerRestart;
}

void Telemetry::SetBodyVelocity(std::optional<Vec3> bodyVelocity) {
    std::lock_guard<std::mutex> lock(mutex);
    pendingFrame.bodyVelocity = bodyVelocity;
}

void Telemetry::SetOrientation(std::optional<Orientation> orientation) {
    std::lock_guard<std::mutex> lock(mutex);
    pendingFrame.orientation = orientation;
}

void Telemetry::EndMotionFrame() {
    std::lock_guard<std::mutex> lock(mutex);
    const MotionFrame frame = pendingFrame;
    pendingFrame = MotionFrame{};
    snapshot.acceleration = vehicleBodyAcceleration.Step(frame);
}

void Telemetry::Reset() {
    std::lock_guard<std::mutex> lock(mutex);
    snapshot = TelemetrySnapshot{};
    vehicleBodyAcceleration.Reset();
    pendingFrame = MotionFrame{};
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}

extern "C" __declspec(dllexport) SCSAPI_RESULT scs_telemetry_init(
    const scs_u32_t version, const scs_telemetry_init_params_t* const params) {
    if (version != SCS_TELEMETRY_VERSION_1_00 && version != SCS_TELEMETRY_VERSION_1_01)
        return SCS_RESULT_unsupported;
    if (!params) return SCS_RESULT_invalid_parameter;
    const auto* p = static_cast<const scs_telemetry_init_params_v101_t*>(params);
    g_log = p->common.log;

    g_telemetry.Register({p->register_for_channel, p->register_for_event, p->common.log});

    g_running = true;
    if (!g_windowThread.joinable()) g_windowThread = std::thread(WindowMain);
    return SCS_RESULT_ok;
}

extern "C" __declspec(dllexport) SCSAPI_VOID scs_telemetry_shutdown(void) {
    StopWindow();
    g_log = nullptr;
    g_telemetry.Reset();
}
