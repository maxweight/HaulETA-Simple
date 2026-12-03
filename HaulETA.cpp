#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <cwchar>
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
#include <common/scssdk_telemetry_common_configs.h>

#pragma comment(lib, "dwmapi.lib")

struct Vec2 {
    float x = 0.0f;
    float z = 0.0f;
};

struct TelemetrySnapshot {
    std::optional<float> speedLimitMps;
    std::optional<Vec2> acceleration;
};

struct ScsApi {
    scs_telemetry_register_for_channel_t registerForChannel = nullptr;
    scs_telemetry_register_for_event_t registerForEvent = nullptr;
    scs_log_t log = nullptr;
};

class Telemetry {
public:
    bool Register(const ScsApi& api);
    TelemetrySnapshot Read() const;
    bool DriverActive() const;
    void Reset();
};

namespace {
constexpr wchar_t kVersionTitle[] = L"HaulETA Simple 0.1.10";

constexpr int kPanelWidth = 788;
constexpr int kPanelHeight = 104;
constexpr double kPanelRadius = 18.0;
constexpr int kDividerTop = 12;
constexpr int kDividerBottom = kPanelHeight - 12;
constexpr double kProgressY = 67.5;
constexpr int kDividerSpeed = 72;
constexpr int kDividerRoute = 368;
constexpr int kDividerFuel = 454;
constexpr int kDividerFatigue = 536;

constexpr int kSpeedSignX = 12;
constexpr int kSpeedSignY = 16;
constexpr int kSpeedSignSize = 48;

constexpr int kRouteLeft = 82;
constexpr int kRouteRight = 364;
constexpr int kArrivalLeft = 206;

constexpr int kFuelFrameX = 375;
constexpr int kFuelFrameY = 30;
constexpr int kFuelFrameWidth = 76;
constexpr int kFuelFrameHeight = 64;
constexpr double kFuelGaugeCenterY = 48.0;
constexpr double kFuelGaugeRadius = 26.0;

constexpr int kFatigueFigureWidth = 22;
constexpr int kFatigueFigureHeight = 42;
constexpr int kFatigueX = (kDividerFuel + kDividerFatigue) / 2 - kFatigueFigureWidth / 2;
constexpr int kFatigueY = 31;
constexpr int kRestTextTop = 75;
constexpr int kRestTextBottom = 97;
constexpr int kRestWarningMinutes = 60;

constexpr int kClockX = 544;
constexpr int kClockY = 36;
constexpr int kClockWidth = 120;
constexpr int kClockHeight = 42;

constexpr int kDividerClock = 672;
constexpr int kGBezelRadius = 31;
constexpr double kGFaceRadius = 28.0;
constexpr int kGCenterX = kDividerClock + 6 + kGBezelRadius;
constexpr int kGCenterY = 61;
constexpr int kGTextLeft = kGCenterX + kGBezelRadius + 3;
constexpr double kGFullScale = 0.5;
constexpr double kGComfortGood = 0.15;
constexpr double kGComfortCaution = 0.30;
constexpr double kGSmoothingSeconds = 0.12;
constexpr double kGPeakHoldSeconds = 5.0;
constexpr int kGTrailLength = 24;
constexpr UINT_PTR kGMeterTimerId = 3;
constexpr UINT kGMeterIntervalMs = 50;
constexpr double kGravity = 9.80665;

constexpr int kGCardLeft = kDividerClock + 2;
constexpr int kGCardWidth = kPanelWidth - kGCardLeft;
constexpr int kRouteCardWidth = 400;
constexpr int kRouteCardDivider = 314;
constexpr int kCardGap = 24;

constexpr int kCarbonTextureId = 101;
constexpr int kMetalGaugeTextureId = 102;
constexpr int kMetalClockTextureId = 103;
constexpr int kDiffuserTextureId = 104;
constexpr int kMetalGMeterTextureId = 105;

constexpr int kGlowMargin = 14;
constexpr double kGlowRiseSeconds = 0.06;
constexpr double kGlowFallSeconds = 0.22;
constexpr UINT kGlowMessage = WM_APP + 1;
constexpr UINT_PTR kGlowTimerId = 2;

constexpr double kParkingGlow = 0.32;
constexpr double kLowBeamGlow = 0.78;
constexpr double kHighBeamGlow = 0.90;
constexpr double kLightRiseSeconds = 0.18;
constexpr double kLightFallSeconds = 0.35;

struct Rgb { int r, g, b; };

struct Palette {
    bool light;
    Rgb textLabel;
    Rgb textSoft;
    Rgb textValue;
    Rgb accent;
    Rgb accentDeep;
    Rgb tick;
    double shadowAlpha;
    double dividerDark, dividerLight;
    Rgb track; double trackAlpha;
    Rgb rim; double rimAlpha;
    Rgb figureOutline, figureHollow;
};
constexpr Palette kDarkPalette{false, {140, 156, 168}, {178, 190, 199}, {240, 244, 247}, {64, 196, 255}, {36, 122, 214},
    {206, 214, 220}, 0.55, 0.35, 0.10, {255, 255, 255}, 0.11, {255, 255, 255}, 0.16, {124, 138, 149}, {20, 24, 28}};
constexpr Palette kLightPalette{true, {126, 126, 140}, {92, 92, 106}, {22, 22, 28}, {108, 76, 245}, {78, 48, 206},
    {72, 72, 88}, 0.20, 0.10, 0.75, {0, 0, 0}, 0.08, {0, 0, 0}, 0.07, {118, 118, 134}, {232, 232, 240}};
Palette g_pal = kDarkPalette;
constexpr int kPaperTextureId = 106;

struct UiText {
    const wchar_t* languageName;
    const wchar_t* departure;
    const wchar_t* estimatedArrival;
    const wchar_t* timeLeftPrefix;
    const wchar_t* fuel;
    const wchar_t* fatigue;
    const wchar_t* restNow;
    const wchar_t* localTime;
    const wchar_t* gForce;
    const wchar_t* peak;
    const wchar_t* kmh;
    const wchar_t* waitingForRoute;
    const wchar_t* hotkeysBothBusy;
    const wchar_t* hotkeyMoveBusy;
    const wchar_t* hotkeySettingsBusy;
    const wchar_t* from;
    const wchar_t* to;
    const wchar_t* noJob;
    const wchar_t* arrivalPrefix;
    const wchar_t* timeLeft;
    const wchar_t* hoursMinutes;
    const wchar_t* transparencyTitle;
    const wchar_t* allPanels;
    const wchar_t* background;
    const wchar_t* language;
    const wchar_t* themeDark;
    const wchar_t* themeLight;
    const wchar_t* separateTitle;
    const wchar_t* gMeterSeparate;
    const wchar_t* routeSeparate;
    const wchar_t* moveHint;
    const wchar_t* settingsTitle;
    const wchar_t* units;
    const wchar_t* unitKmhOption;
    const wchar_t* unitMphOption;
    const wchar_t* mph;
    const wchar_t* showTitle;
    const wchar_t* showGMeter;
    const wchar_t* showFromTo;
    const wchar_t* showEta;
    const wchar_t* preview;
    const wchar_t* done;
};

constexpr UiText kTexts[] = {
    {L"English",
        L"DEPARTURE", L"EST. ARRIVAL", L"Time left: ", L"FUEL", L"FATIGUE", L"REST!", L"LOCAL TIME",
        L"G-FORCE", L"MAX", L"km/h", L"Waiting for a GPS route",
        L"Ctrl+F11 and Ctrl+F12 in use (other program)", L"Ctrl+F11 in use (other program)", L"Ctrl+F12 in use (other program)",
        L"FROM", L"TO", L"No active job", L"arrival ", L"TIME LEFT", L"HRS:MIN",
        L"Window transparency", L"All panels", L"Background", L"Language", L"Dark (carbon)", L"Light",
        L"Separate elements", L"G-meter as a separate element", L"Route separate: from → to, time left",
        L"Move: Ctrl+F11, then drag with the mouse", L"Settings",
        L"Units", L"Kilometres per hour · km/h", L"Miles per hour · mph", L"mph",
        L"Show", L"G-meter", L"From → to (route card)", L"Time left and ETA", L"Preview", L"Done"},
    {L"Magyar",
        L"INDULÁS", L"BECSÜLT ÉRKEZÉS", L"Hátralévő idő: ", L"ÜZEMANYAG", L"FÁRADTSÁG", L"PIHENJ!", L"HELYI IDŐ",
        L"G-ERŐ", L"MAX", L"km/h", L"Várakozás GPS-útvonalra",
        L"Ctrl+F11 és Ctrl+F12 foglalt (másik program)", L"Ctrl+F11 foglalt (másik program)", L"Ctrl+F12 foglalt (másik program)",
        L"HONNAN", L"HOVÁ", L"Nincs aktív fuvar", L"érkezés ", L"HÁTRALÉVŐ", L"ÓRA:PERC",
        L"Ablak átlátszósága", L"Minden panel", L"Háttér", L"Nyelv", L"Sötét (karbon)", L"Világos",
        L"Külön elemek", L"G-méter külön elemként", L"Útvonal külön: honnan → hová, hátralévő idő",
        L"Áthelyezés: Ctrl+F11, majd húzd az egérrel", L"Beállítások",
        L"Mértékegység", L"Kilométer per óra · km/h", L"Mérföld per óra · mph", L"mph",
        L"Megjelenítés", L"G-méter", L"Honnan → hová (útvonal-kártya)", L"Hátralévő idő és ETA", L"Előnézet", L"Kész"},
    {L"Русский",
        L"ВЫЕЗД", L"ОЖИД. ПРИБЫТИЕ", L"Осталось: ", L"ТОПЛИВО", L"УСТАЛОСТЬ", L"ОТДЫХ!", L"МЕСТНОЕ ВРЕМЯ",
        L"ПЕРЕГРУЗКА", L"МАКС", L"км/ч", L"Ожидание GPS-маршрута",
        L"Ctrl+F11 и Ctrl+F12 заняты (другая программа)", L"Ctrl+F11 занят (другая программа)", L"Ctrl+F12 занят (другая программа)",
        L"ОТКУДА", L"КУДА", L"Нет активного заказа", L"прибытие ", L"ОСТАЛОСЬ", L"Ч:МИН",
        L"Прозрачность окна", L"Все панели", L"Фон", L"Язык", L"Тёмный (карбон)", L"Светлый",
        L"Отдельные элементы", L"G-метр отдельным элементом", L"Маршрут отдельно: откуда → куда, остаток времени",
        L"Перемещение: Ctrl+F11, затем перетащите мышью", L"Настройки",
        L"Единицы", L"Километры в час · км/ч", L"Мили в час · миль/ч", L"миль/ч",
        L"Показывать", L"G-метр", L"Откуда → куда (карточка маршрута)", L"Остаток времени и ETA", L"Предпросмотр", L"Готово"},
    {L"Türkçe",
        L"KALKIŞ", L"TAHMİNİ VARIŞ", L"Kalan süre: ", L"YAKIT", L"YORGUNLUK", L"MOLA VER!", L"YEREL SAAT",
        L"G-KUVVETİ", L"MAKS", L"km/s", L"GPS rotası bekleniyor",
        L"Ctrl+F11 ve Ctrl+F12 kullanımda (başka program)", L"Ctrl+F11 kullanımda (başka program)", L"Ctrl+F12 kullanımda (başka program)",
        L"NEREDEN", L"NEREYE", L"Aktif iş yok", L"varış ", L"KALAN", L"SA:DK",
        L"Pencere saydamlığı", L"Tüm paneller", L"Arka plan", L"Dil", L"Koyu (karbon)", L"Açık",
        L"Ayrı öğeler", L"G-metre ayrı öğe olarak", L"Rota ayrı: nereden → nereye, kalan süre",
        L"Taşıma: Ctrl+F11, ardından fareyle sürükleyin", L"Ayarlar",
        L"Birimler", L"Kilometre/saat · km/s", L"Mil/saat · mph", L"mph",
        L"Göster", L"G-metre", L"Nereden → nereye (rota kartı)", L"Kalan süre ve ETA", L"Önizleme", L"Tamam"},
    {L"Deutsch",
        L"ABFAHRT", L"ANKUNFT (CA.)", L"Restzeit: ", L"KRAFTSTOFF", L"MÜDIGKEIT", L"PAUSE!", L"ORTSZEIT",
        L"G-KRAFT", L"MAX", L"km/h", L"Warte auf GPS-Route",
        L"Strg+F11 und Strg+F12 belegt (anderes Programm)", L"Strg+F11 belegt (anderes Programm)", L"Strg+F12 belegt (anderes Programm)",
        L"VON", L"NACH", L"Kein aktiver Auftrag", L"Ankunft ", L"RESTZEIT", L"STD:MIN",
        L"Fenstertransparenz", L"Alle Panels", L"Hintergrund", L"Sprache", L"Dunkel (Carbon)", L"Hell",
        L"Separate Elemente", L"G-Meter als separates Element", L"Route separat: von → nach, Restzeit",
        L"Verschieben: Strg+F11, dann mit der Maus ziehen", L"Einstellungen",
        L"Einheiten", L"Kilometer pro Stunde · km/h", L"Meilen pro Stunde · mph", L"mph",
        L"Anzeigen", L"G-Meter", L"Von → nach (Routenkarte)", L"Restzeit und ETA", L"Vorschau", L"Fertig"},
    {L"Polski",
        L"WYJAZD", L"SZAC. PRZYJAZD", L"Pozostały czas: ", L"PALIWO", L"ZMĘCZENIE", L"ODPOCZNIJ!", L"CZAS LOKALNY",
        L"SIŁA G", L"MAKS", L"km/h", L"Oczekiwanie na trasę GPS",
        L"Ctrl+F11 i Ctrl+F12 zajęte (inny program)", L"Ctrl+F11 zajęty (inny program)", L"Ctrl+F12 zajęty (inny program)",
        L"SKĄD", L"DOKĄD", L"Brak aktywnego zlecenia", L"przyjazd ", L"POZOSTAŁO", L"GODZ:MIN",
        L"Przezroczystość okna", L"Wszystkie panele", L"Tło", L"Język", L"Ciemny (karbon)", L"Jasny",
        L"Osobne elementy", L"G-metr jako osobny element", L"Trasa osobno: skąd → dokąd, pozostały czas",
        L"Przenoszenie: Ctrl+F11, potem przeciągnij myszą", L"Ustawienia",
        L"Jednostki", L"Kilometry na godzinę · km/h", L"Mile na godzinę · mph", L"mph",
        L"Pokaż", L"G-metr", L"Skąd → dokąd (karta trasy)", L"Pozostały czas i ETA", L"Podgląd", L"Gotowe"},
};
constexpr int kLanguageCount = static_cast<int>(sizeof(kTexts) / sizeof(kTexts[0]));
constexpr const wchar_t* kLanguageCodes[] = {L"en", L"hu", L"ru", L"tr", L"de", L"pl"};
static_assert(sizeof(kLanguageCodes) / sizeof(kLanguageCodes[0]) == sizeof(kTexts) / sizeof(kTexts[0]), "one code per language");
int g_language = 0;
const UiText* g_txt = &kTexts[0];

bool g_useMph = false;
double SpeedInUnits(double metresPerSecond) { return metresPerSecond * (g_useMph ? 2.2369362921 : 3.6); }
double DistanceInUnits(double metres) { return metres / (g_useMph ? 1609.344 : 1000.0); }
const wchar_t* SpeedUnitText() { return g_useMph ? g_txt->mph : g_txt->kmh; }
const wchar_t* DistanceUnitText() { return g_useMph ? L"mi" : L"km"; }
constexpr Rgb kGood{88, 214, 140};
constexpr Rgb kCaution{255, 184, 64};
constexpr Rgb kWarning{255, 84, 84};
constexpr Rgb kNeedle{255, 112, 64};

constexpr UINT_PTR kTimerId = 1;
constexpr UINT kMoveHotkeyId = 1;
constexpr UINT kOpacityHotkeyId = 2;
constexpr int kMaxTransparency = 80;
constexpr int kDefaultTransparency = 4;
constexpr int kOpacityMenuWidth = 760;
constexpr int kOpacityMenuHeight = 620;
constexpr int kRestStateFullMinutes = 600;
constexpr double kPi = 3.14159265358979323846;

constexpr int kHotkeyMoveFailed = 1;
constexpr int kHotkeyOpacityFailed = 2;

std::atomic<std::optional<float>> g_distanceMeters;
std::atomic<float> g_speedMps{0.0f};
std::atomic<std::optional<float>> g_fuelLiters;
std::atomic<float> g_fuelCapacityLiters{0.0f};
std::atomic<std::optional<float>> g_navigationTimeSeconds;
std::atomic<std::optional<float>> g_localScale;
std::atomic<std::optional<scs_u32_t>> g_gameTimeMinutes;
std::atomic<std::optional<scs_s32_t>> g_restStopMinutes;
std::atomic<scs_s32_t> g_restStopMaxMinutes{0};
std::atomic<bool> g_leftBlinkerLit{false};
std::atomic<bool> g_rightBlinkerLit{false};
std::atomic<bool> g_parkingLights{false};
std::atomic<bool> g_lowBeam{false};
std::atomic<bool> g_highBeam{false};

struct JobInfo {
    bool active = false;
    std::wstring sourceCity, sourceCompany, destinationCity, destinationCompany;
};
std::mutex g_jobMutex;
JobInfo g_job;

JobInfo ReadJob() {
    std::lock_guard<std::mutex> lock(g_jobMutex);
    return g_job;
}
std::atomic<bool> g_running{false};
std::atomic<bool> g_onFoot{false};
std::atomic<double> g_initialDistance{0.0};
std::atomic<long long> g_routeStartedMs{0};
std::atomic<long long> g_routeStartedEpoch{0};
std::atomic<std::optional<double>> g_routeMeters;
std::atomic<bool> g_tripStarted{false};
std::atomic<bool> g_tripCompleted{false};
std::atomic<long long> g_tripCompletedEpoch{0};
std::atomic<double> g_tripElapsedAtCompletion{0.0};

std::atomic<int> g_hotkeyFailures{0};
std::atomic<bool> g_hotkeyWarningPending{false};
scs_log_t g_log = nullptr;

std::thread g_windowThread;
std::atomic<HWND> g_window{nullptr};
HWND g_opacityMenu = nullptr;
HINSTANCE g_module = nullptr;
HWND g_gameWindow = nullptr;
bool g_dragMode = false;
bool g_overlayVisible = false;
long long g_lastWindowRefreshMs = 0;
int g_transparency = kDefaultTransparency;
int g_fatigueFullMinutesOverride = 0;
struct WindowPosition { int x; int y; bool saved; };
WindowPosition g_position{0, 0, false};
WindowPosition g_gPosition{0, 0, false};
WindowPosition g_routePosition{0, 0, false};
bool g_gmeterSeparate = false;
bool g_routeSeparate = false;
bool g_showGMeter = true;
bool g_showFromTo = true;
bool g_showEta = true;
HWND g_gWindow = nullptr;
HWND g_routeWindow = nullptr;

bool GMeterInPanel() { return g_showGMeter && !g_gmeterSeparate; }
bool GMeterCardShown() { return g_showGMeter && g_gmeterSeparate; }
bool EtaInPanel() { return g_showEta && !g_routeSeparate; }
bool RouteCardShown() { return g_routeSeparate && (g_showFromTo || g_showEta); }

struct Fonts {
    HFONT label = nullptr;
    HFONT value = nullptr;
    HFONT footer = nullptr;
    HFONT smallLabel = nullptr;
    HFONT unit = nullptr;
    HFONT gauge = nullptr;
    HFONT gaugeHalf = nullptr;
    HFONT limit = nullptr;
    HFONT limitWide = nullptr;
    HFONT restTime = nullptr;
    HFONT clock = nullptr;
    HFONT routeCity = nullptr;
    HFONT routeCompany = nullptr;
    HFONT routeTime = nullptr;
    HFONT menuTitle = nullptr;
    HFONT menuLabel = nullptr;
    HFONT menuValue = nullptr;
    HFONT menuSmall = nullptr;
    HFONT menuHint = nullptr;
    HFONT menuBig = nullptr;
} g_fonts;

long long SteadyMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::wstring SettingsPath() {
    wchar_t base[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (!n || n >= MAX_PATH) return L"";
    std::wstring folder = std::wstring(base) + L"\\HaulETA-Simple";
    CreateDirectoryW(folder.c_str(), nullptr);
    return folder + L"\\settings.ini";
}

void LoadSettings() {
    const auto path = SettingsPath();
    if (path.empty()) return;
    const wchar_t* file = path.c_str();
    const int legacyX = GetPrivateProfileIntW(L"window", L"x", 0, file);
    const int legacyY = GetPrivateProfileIntW(L"window", L"y", 0, file);
    const int legacySaved = GetPrivateProfileIntW(L"window", L"saved", 0, file);
    g_position.x = GetPrivateProfileIntW(L"simple", L"x", legacyX, file);
    g_position.y = GetPrivateProfileIntW(L"simple", L"y", legacyY, file);
    g_position.saved = GetPrivateProfileIntW(L"simple", L"saved", legacySaved, file) != 0;
    g_transparency = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"transparency", L"eta",
        kDefaultTransparency, file)), 0, kMaxTransparency);
    g_fatigueFullMinutesOverride = std::max(0, static_cast<int>(
        GetPrivateProfileIntW(L"fatigue", L"full_minutes", 0, file)));
    auto readPosition = [file](const wchar_t* section) {
        return WindowPosition{static_cast<int>(GetPrivateProfileIntW(section, L"x", 0, file)),
            static_cast<int>(GetPrivateProfileIntW(section, L"y", 0, file)),
            GetPrivateProfileIntW(section, L"saved", 0, file) != 0};
    };
    g_gPosition = readPosition(L"gmeter");
    g_routePosition = readPosition(L"routecard");
    g_gmeterSeparate = GetPrivateProfileIntW(L"layout", L"gmeter_separate", 0, file) != 0;
    g_routeSeparate = GetPrivateProfileIntW(L"layout", L"route_separate", 0, file) != 0;
    g_showGMeter = GetPrivateProfileIntW(L"layout", L"show_gmeter", 1, file) != 0;
    g_showFromTo = GetPrivateProfileIntW(L"layout", L"show_fromto", 1, file) != 0;
    g_showEta = GetPrivateProfileIntW(L"layout", L"show_eta", 1, file) != 0;
    wchar_t units[16]{};
    GetPrivateProfileStringW(L"appearance", L"units", L"kmh", units, _countof(units), file);
    g_useMph = _wcsicmp(units, L"mph") == 0;
    g_pal = GetPrivateProfileIntW(L"appearance", L"theme", 0, file) == 1 ? kLightPalette : kDarkPalette;
    wchar_t code[16]{};
    GetPrivateProfileStringW(L"appearance", L"language", L"en", code, _countof(code), file);
    g_language = 0;
    for (int i = 0; i < kLanguageCount; ++i)
        if (_wcsicmp(code, kLanguageCodes[i]) == 0) g_language = i;
    g_txt = &kTexts[g_language];
}

void SavePosition(HWND window, const wchar_t* section, WindowPosition& position) {
    if (!window) return;
    RECT r{};
    if (!GetWindowRect(window, &r)) return;
    const auto path = SettingsPath();
    if (path.empty()) return;
    wchar_t value[32]{};
    const int x = r.left + kGlowMargin;
    const int y = r.top + kGlowMargin;
    _itow_s(x, value, 10); WritePrivateProfileStringW(section, L"x", value, path.c_str());
    _itow_s(y, value, 10); WritePrivateProfileStringW(section, L"y", value, path.c_str());
    WritePrivateProfileStringW(section, L"saved", L"1", path.c_str());
    position = {x, y, true};
}

void SaveAllPositions() {
    if (HWND main = g_window.load()) SavePosition(main, L"simple", g_position);
    if (GMeterCardShown() && g_gWindow && IsWindowVisible(g_gWindow)) SavePosition(g_gWindow, L"gmeter", g_gPosition);
    if (RouteCardShown() && g_routeWindow && IsWindowVisible(g_routeWindow)) SavePosition(g_routeWindow, L"routecard", g_routePosition);
}

void SaveLayout() {
    const auto path = SettingsPath();
    if (path.empty()) return;
    WritePrivateProfileStringW(L"layout", L"gmeter_separate", g_gmeterSeparate ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"layout", L"route_separate", g_routeSeparate ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"layout", L"show_gmeter", g_showGMeter ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"layout", L"show_fromto", g_showFromTo ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"layout", L"show_eta", g_showEta ? L"1" : L"0", path.c_str());
}

void SaveUnits() {
    const auto path = SettingsPath();
    if (path.empty()) return;
    WritePrivateProfileStringW(L"appearance", L"units", g_useMph ? L"mph" : L"kmh", path.c_str());
}

void SaveTheme() {
    const auto path = SettingsPath();
    if (path.empty()) return;
    WritePrivateProfileStringW(L"appearance", L"theme", g_pal.light ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"appearance", L"language", kLanguageCodes[g_language], path.c_str());
}

void SaveTransparency() {
    const auto path = SettingsPath();
    if (path.empty()) return;
    wchar_t value[16]{};
    _itow_s(g_transparency, value, 10);
    WritePrivateProfileStringW(L"transparency", L"eta", value, path.c_str());
}

void PresentAll(bool rebuild = true, bool gMeterOnly = false);

void ApplyWindowTransparency() {
    PresentAll();
}

void FlushPendingWarnings() {
    if (!g_log || !g_hotkeyWarningPending.exchange(false)) return;
    const int failures = g_hotkeyFailures.load();
    if (failures & kHotkeyMoveFailed)
        g_log(SCS_LOG_TYPE_warning, "HaulETA: Ctrl+F11 is already used by another program; panel moving is unavailable.");
    if (failures & kHotkeyOpacityFailed)
        g_log(SCS_LOG_TYPE_warning, "HaulETA: Ctrl+F12 is already used by another program; the transparency slider is unavailable.");
}

void StartTripIfMoving(float speed) {
    if (speed <= 1.0f || !g_routeMeters.load() || g_tripStarted.load()) return;
    const auto epoch = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    g_initialDistance = g_distanceMeters.load().value_or(0.0f);
    g_routeStartedMs = SteadyMillis();
    g_routeStartedEpoch = static_cast<long long>(epoch);
    g_tripStarted = true;
}

void StoreSpeed(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t) {
    FlushPendingWarnings();
    if (!value || value->type != SCS_VALUE_TYPE_float) return;
    const float speed = value->value_float.value;
    g_speedMps = speed;
    StartTripIfMoving(std::abs(speed));
}

struct ChannelRegistration {
    const char* name;
    scs_value_type_t type;
    scs_u32_t flags;
    scs_telemetry_channel_callback_t callback;
    const char* failureMessage;
};

struct TelemetryState {
    std::mutex mutex;
    TelemetrySnapshot snapshot;
    std::atomic<bool> driverActive{false};
};
TelemetryState g_telemetryState;
Telemetry g_telemetry;

void SCSAPIFUNC StoreSpeedLimit(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t) {
    const std::optional<float> reading = value && value->type == SCS_VALUE_TYPE_float ?
        std::optional<float>{value->value_float.value} : std::nullopt;
    std::lock_guard<std::mutex> lock(g_telemetryState.mutex);
    g_telemetryState.snapshot.speedLimitMps = reading;
}

void SCSAPIFUNC StoreAcceleration(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t) {
    const std::optional<Vec2> reading = value && value->type == SCS_VALUE_TYPE_fvector ?
        std::optional<Vec2>{Vec2{value->value_fvector.x, value->value_fvector.z}} : std::nullopt;
    std::lock_guard<std::mutex> lock(g_telemetryState.mutex);
    g_telemetryState.snapshot.acceleration = reading;
}

void SCSAPIFUNC StoreDrivingState(const scs_event_t event, const void*, const scs_context_t) {
    if (event == SCS_TELEMETRY_EVENT_started) g_telemetryState.driverActive = true;
    else if (event == SCS_TELEMETRY_EVENT_paused) g_telemetryState.driverActive = false;
}

const ChannelRegistration kTelemetryChannels[] = {
    {SCS_TELEMETRY_TRUCK_CHANNEL_navigation_speed_limit, SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value,
        StoreSpeedLimit, "HaulETA: navigation speed limit channel is unavailable."},
    {SCS_TELEMETRY_TRUCK_CHANNEL_local_linear_acceleration, SCS_VALUE_TYPE_fvector, SCS_TELEMETRY_CHANNEL_FLAG_no_value,
        StoreAcceleration, "HaulETA: acceleration channel is unavailable; the G-meter will show no values."},
};

void StoreNavigationTime(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t) {
    if (!value || value->type != SCS_VALUE_TYPE_float) {
        g_navigationTimeSeconds = std::nullopt;
        return;
    }
    g_navigationTimeSeconds = std::optional<float>{value->value_float.value};
}

void StoreLocalScale(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t) {
    if (!value || value->type != SCS_VALUE_TYPE_float) {
        g_localScale = std::nullopt;
        return;
    }
    g_localScale = std::optional<float>{value->value_float.value};
}

void StoreFuel(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t) {
    if (!value || value->type != SCS_VALUE_TYPE_float) {
        g_fuelLiters = std::nullopt;
        return;
    }
    g_fuelLiters = std::optional<float>{std::max(0.0f, value->value_float.value)};
}

void StoreRestStop(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t) {
    if (!value || value->type != SCS_VALUE_TYPE_s32) {
        g_restStopMinutes = std::nullopt;
        return;
    }
    const scs_s32_t minutes = value->value_s32.value;
    g_restStopMinutes = std::optional<scs_s32_t>{minutes};
    if (minutes > g_restStopMaxMinutes.load()) g_restStopMaxMinutes = minutes;
}

void StoreGameTime(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t) {
    if (!value || value->type != SCS_VALUE_TYPE_u32) {
        g_gameTimeMinutes = std::nullopt;
        return;
    }
    g_gameTimeMinutes = std::optional<scs_u32_t>{value->value_u32.value};
}

void StoreLamp(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t context) {
    auto* state = static_cast<std::atomic<bool>*>(context);
    if (!state) return;
    const bool on = value && value->type == SCS_VALUE_TYPE_bool && value->value_bool.value != 0;
    if (state->exchange(on) == on) return;
    if (HWND window = g_window.load()) PostMessageW(window, kGlowMessage, 0, 0);
}

void StoreBlinker(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t context) {
    const bool lit = value && value->type == SCS_VALUE_TYPE_bool && value->value_bool.value != 0;
    auto& state = context ? g_rightBlinkerLit : g_leftBlinkerLit;
    if (state.exchange(lit) == lit) return;
    if (HWND window = g_window.load()) PostMessageW(window, kGlowMessage, 0, 0);
}

void StoreDistance(const scs_string_t, const scs_u32_t, const scs_value_t* value, const scs_context_t) {
    if (!value || value->type != SCS_VALUE_TYPE_float) {
        g_distanceMeters = std::nullopt;
        g_routeMeters = std::nullopt;
        return;
    }
    const double distance = std::max(0.0, static_cast<double>(value->value_float.value));
    const std::optional<double> route = g_routeMeters.load();
    const double previous = route.value_or(0.0);
    const bool newRoute = !route || g_tripCompleted.load() ||
        distance > previous + std::max(3000.0, previous * 0.10);
    if (distance <= 5.0) {
        if (route && g_tripStarted.load()) {
            const long long started = g_routeStartedMs.load();
            g_tripElapsedAtCompletion = std::max<long long>(0, SteadyMillis() - started) / 1000.0;
            g_tripCompletedEpoch = static_cast<long long>(
                std::chrono::system_clock::to_time_t(std::chrono::system_clock::now()));
            g_tripCompleted = true;
        }
        g_routeMeters = std::nullopt;
        g_distanceMeters = std::optional<float>{static_cast<float>(distance)};
        return;
    }
    if (newRoute) {
        g_initialDistance = distance;
        g_routeStartedMs = 0;
        g_routeStartedEpoch = 0;
        g_tripStarted = false;
        g_tripCompleted = false;
        g_tripCompletedEpoch = 0;
        g_tripElapsedAtCompletion = 0.0;
    }
    g_routeMeters = std::optional<double>{distance};
    g_distanceMeters = std::optional<float>{static_cast<float>(distance)};
    StartTripIfMoving(std::abs(g_speedMps.load()));
}

void SCSAPIFUNC OnTelemetryEvent(const scs_event_t event, const void* eventInfo, const scs_context_t) {
    FlushPendingWarnings();
    if (event == SCS_TELEMETRY_EVENT_configuration && eventInfo) {
        const auto* configuration = static_cast<const scs_telemetry_configuration_t*>(eventInfo);
        if (configuration->id && std::strcmp(configuration->id, SCS_TELEMETRY_CONFIG_job) == 0) {
            auto widen = [](const char* text) {
                std::wstring result;
                if (!text || !*text) return result;
                const int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
                if (length <= 1) return result;
                result.resize(static_cast<size_t>(length) - 1);
                MultiByteToWideChar(CP_UTF8, 0, text, -1, result.data(), length);
                return result;
            };
            JobInfo job;
            for (const scs_named_value_t* attribute = configuration->attributes; attribute && attribute->name; ++attribute) {
                job.active = true;
                if (attribute->value.type != SCS_VALUE_TYPE_string) continue;
                const char* text = attribute->value.value_string.value;
                if (std::strcmp(attribute->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_city) == 0) job.sourceCity = widen(text);
                else if (std::strcmp(attribute->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_company) == 0) job.sourceCompany = widen(text);
                else if (std::strcmp(attribute->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_city) == 0) job.destinationCity = widen(text);
                else if (std::strcmp(attribute->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_company) == 0) job.destinationCompany = widen(text);
            }
            std::lock_guard<std::mutex> lock(g_jobMutex);
            g_job = std::move(job);
            return;
        }
        if (!configuration->id || std::strcmp(configuration->id, SCS_TELEMETRY_CONFIG_truck) != 0) return;
        float capacity = 0.0f;
        for (const scs_named_value_t* attribute = configuration->attributes;
            attribute && attribute->name; ++attribute) {
            if (std::strcmp(attribute->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_fuel_capacity) == 0 &&
                attribute->value.type == SCS_VALUE_TYPE_float) {
                capacity = std::max(0.0f, attribute->value.value_float.value);
                break;
            }
        }
        g_fuelCapacityLiters = capacity;
    }
}

double EstimateRemainingRealSeconds() {
    const std::optional<float> distance = g_distanceMeters.load();
    if (!distance || !g_routeMeters.load() || *distance <= 5.0f) return -1.0;

    const std::optional<float> navigationTime = g_navigationTimeSeconds.load();
    const std::optional<float> localScale = g_localScale.load();
    if (navigationTime && localScale && *navigationTime > 0.0f && *localScale > 0.0f) {
        return std::clamp(static_cast<double>(*navigationTime) / static_cast<double>(*localScale),
            0.0, 7.0 * 24.0 * 60.0 * 60.0);
    }

    if (g_tripStarted.load()) {
        const long long elapsedMs = std::max<long long>(0, SteadyMillis() - g_routeStartedMs.load());
        const double travelled = std::max(0.0, g_initialDistance.load() - *distance);
        if (elapsedMs >= 10000 && travelled >= 120.0) {
            const double observedMetresPerSecond = travelled / (static_cast<double>(elapsedMs) / 1000.0);
            return *distance / std::clamp(observedMetresPerSecond, 0.5, 80.0);
        }
    }

    const double speed = std::abs(static_cast<double>(g_speedMps.load()));
    if (localScale && *localScale > 0.0f && speed > 1.0)
        return *distance / (speed * *localScale);
    return -1.0;
}

double RestedFraction() {
    const int observedMax = g_restStopMaxMinutes.load();
    const int fullMinutes = g_fatigueFullMinutesOverride > 0 ?
        g_fatigueFullMinutesOverride : std::max(kRestStateFullMinutes, observedMax);
    return std::clamp(static_cast<double>(g_restStopMinutes.load().value_or(0)) / fullMinutes, 0.0, 1.0);
}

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

void CreateFonts() {
    g_fonts.label = MakeFont(14, true);
    g_fonts.value = MakeFont(36, true);
    g_fonts.footer = MakeFont(16, false);
    g_fonts.smallLabel = MakeFont(13, true);
    g_fonts.unit = MakeFont(14, true);
    g_fonts.gauge = MakeFont(13, true);
    g_fonts.gaugeHalf = MakeFont(11, true);
    g_fonts.limit = MakeFont(23, true);
    g_fonts.limitWide = MakeFont(18, true);
    g_fonts.restTime = MakeFont(20, true);
    g_fonts.clock = MakeFont(34, true);
    g_fonts.routeCity = MakeFont(21, true);
    g_fonts.routeCompany = MakeFont(14, false);
    g_fonts.routeTime = MakeFont(31, true);
    g_fonts.menuTitle = MakeFont(20, true);
    g_fonts.menuLabel = MakeFont(16, false);
    g_fonts.menuValue = MakeFont(16, true);
    g_fonts.menuSmall = MakeFont(13, true);
    g_fonts.menuHint = MakeFont(14, false);
    g_fonts.menuBig = MakeFont(30, true);
}

void DestroyFonts() {
    HFONT* all[] = {&g_fonts.label, &g_fonts.value, &g_fonts.footer, &g_fonts.smallLabel,
        &g_fonts.unit, &g_fonts.gauge, &g_fonts.gaugeHalf, &g_fonts.limit, &g_fonts.limitWide, &g_fonts.restTime,
        &g_fonts.clock, &g_fonts.routeCity, &g_fonts.routeCompany, &g_fonts.routeTime, &g_fonts.menuTitle, &g_fonts.menuLabel, &g_fonts.menuValue,
        &g_fonts.menuSmall, &g_fonts.menuHint, &g_fonts.menuBig};
    for (HFONT* font : all) {
        if (*font) DeleteObject(*font);
        *font = nullptr;
    }
}

COLORREF Ref(Rgb c) { return RGB(c.r, c.g, c.b); }

Rgb Mix(Rgb a, Rgb b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return {static_cast<int>(std::lround(a.r + (b.r - a.r) * t)),
        static_cast<int>(std::lround(a.g + (b.g - a.g) * t)),
        static_cast<int>(std::lround(a.b + (b.b - a.b) * t))};
}

Rgb Scale(Rgb c, double factor) {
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

struct Canvas {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ oldBitmap = nullptr;
    uint32_t* pixels = nullptr;
};
Canvas g_canvas;
Canvas g_routeCanvas;

double g_lightWhite = 0.0;
double g_lightBlue = 0.0;
double g_glowLeft = 0.0;
double g_glowRight = 0.0;
long long g_glowLastMs = 0;
bool g_glowTimerRunning = false;
std::vector<uint32_t> g_panelBase;
std::vector<uint32_t> g_routeBase;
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
Surface g_mainSurface;
Surface g_gSurface;
Surface g_routeSurface;

Texture g_carbon;
Texture g_metalGauge;
Texture g_metalClock;
Texture g_metalGMeter;
Texture g_paper;

struct GSample { double right, forward; };
struct GMeterState {
    double right = 0.0;
    double forward = 0.0;
    double peak = 0.0;
    long long peakMs = 0;
    long long lastMs = 0;
    GSample trail[kGTrailLength]{};
    int trailCount = 0;
    int trailHead = 0;
} g_gmeter;
std::vector<uint32_t> g_background;
std::vector<uint32_t> g_routeBackground;
Texture g_diffuser;
double g_diffuserMean = 0.0;

Texture LoadTexture(int resourceId) {
    Texture texture;
    HBITMAP bitmap = static_cast<HBITMAP>(LoadImageW(g_module, MAKEINTRESOURCEW(resourceId),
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
PixelTarget g_target;
struct TargetScope {
    PixelTarget saved;
    TargetScope(uint32_t* pixels, int width, int height) : saved(g_target) { g_target = {pixels, width, height}; }
    ~TargetScope() { g_target = saved; }
};

void BlendPixel(int x, int y, Rgb c, double alpha) {
    if (alpha <= 0.0 || !g_target.pixels || x < 0 || y < 0 || x >= g_target.width || y >= g_target.height) return;
    uint32_t& p = g_target.pixels[static_cast<size_t>(y) * g_target.width + x];
    const Rgb under{static_cast<int>((p >> 16) & 255), static_cast<int>((p >> 8) & 255), static_cast<int>(p & 255)};
    p = Pack(Mix(under, c, std::min(alpha, 1.0)));
}

template <typename Sdf, typename Color>
void FillShape(double left, double top, double right, double bottom, Sdf sdf, Color color,
    double opacity = 1.0, double soft = 1.0) {
    const int x0 = std::max(0, static_cast<int>(std::floor(left)));
    const int y0 = std::max(0, static_cast<int>(std::floor(top)));
    const int x1 = std::min(g_target.width, static_cast<int>(std::ceil(right)));
    const int y1 = std::min(g_target.height, static_cast<int>(std::ceil(bottom)));
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const double px = x + 0.5;
            const double py = y + 0.5;
            const double coverage = std::clamp(0.5 - sdf(px, py) / soft, 0.0, 1.0);
            if (coverage > 0.0) BlendPixel(x, y, color(px, py), coverage * opacity);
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

double SdArc(double px, double py, double cx, double cy, double radius, double halfWidth, double a0, double a1) {
    double angle = std::atan2(py - cy, px - cx);
    while (angle < a0) angle += 2.0 * kPi;
    while (angle >= a0 + 2.0 * kPi) angle -= 2.0 * kPi;
    if (angle <= a1) return std::abs(std::hypot(px - cx, py - cy) - radius) - halfWidth;
    const double end0 = std::hypot(px - (cx + std::cos(a0) * radius), py - (cy + std::sin(a0) * radius));
    const double end1 = std::hypot(px - (cx + std::cos(a1) * radius), py - (cy + std::sin(a1) * radius));
    return std::min(end0, end1) - halfWidth;
}

template <size_t N>
double SdConvex(double px, double py, const double (&points)[N][2]) {
    double centroidX = 0.0, centroidY = 0.0;
    for (const auto& p : points) { centroidX += p[0] / N; centroidY += p[1] / N; }
    double distance = -1e9;
    for (size_t i = 0; i < N; ++i) {
        const double* a = points[i];
        const double* b = points[(i + 1) % N];
        double nx = b[1] - a[1], ny = a[0] - b[0];
        const double length = std::hypot(nx, ny);
        if (length <= 0.0) continue;
        nx /= length; ny /= length;
        if ((centroidX - a[0]) * nx + (centroidY - a[1]) * ny > 0.0) { nx = -nx; ny = -ny; }
        distance = std::max(distance, (px - a[0]) * nx + (py - a[1]) * ny);
    }
    return distance;
}

std::vector<uint32_t> BuildBackground(int width) {
    std::vector<uint32_t> background(static_cast<size_t>(width) * kPanelHeight, 0);
    for (int y = 0; y < kPanelHeight; ++y) {
        const double t = static_cast<double>(y) / (kPanelHeight - 1);
        for (int x = 0; x < width; ++x) {
            if (g_pal.light) {
                const Rgb paper = g_paper.Valid() ? g_paper.At(x % g_paper.width, y % g_paper.height) : Rgb{243, 243, 243};
                const double grain = ((paper.r + paper.g + paper.b) / 3.0 - 243.0) * 0.9;
                const double v = 249.0 + grain + 3.0 * (1.0 - t) - 5.0 * t;
                background[static_cast<size_t>(y) * width + x] = Pack(Rgb{std::clamp(static_cast<int>(v - 2), 0, 255),
                    std::clamp(static_cast<int>(v - 1), 0, 255), std::clamp(static_cast<int>(v + 1), 0, 255)});
                continue;
            }
            const Rgb weave = g_carbon.Valid() ? g_carbon.At(x % g_carbon.width, y % g_carbon.height) : Rgb{52, 56, 60};
            const double dx = std::abs(x - width / 2.0) / (width / 2.0);
            const double light = (0.50 + 0.24 * (1.0 - t)) * (1.0 - 0.16 * dx * dx);
            const Rgb tinted{static_cast<int>(weave.r * light) + 5, static_cast<int>(weave.g * light) + 8,
                static_cast<int>(weave.b * light) + 12};
            background[static_cast<size_t>(y) * width + x] = Pack(Scale(tinted, 1.0));
        }
    }
    return background;
}

bool CreateCanvas(Canvas& canvas, int width, int height) {
    if (canvas.dc) return true;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (!dc || !bitmap || !bits) {
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        return false;
    }
    canvas.dc = dc;
    canvas.bitmap = bitmap;
    canvas.oldBitmap = SelectObject(dc, bitmap);
    canvas.pixels = static_cast<uint32_t*>(bits);
    SetBkMode(dc, TRANSPARENT);
    return true;
}

void DestroyCanvas(Canvas& canvas) {
    if (!canvas.dc) return;
    SelectObject(canvas.dc, canvas.oldBitmap);
    DeleteObject(canvas.bitmap);
    DeleteDC(canvas.dc);
    canvas = Canvas{};
}

void BuildSurface(Surface& s, int width, int height) {
    if (s.width == width && s.height == height && !s.mask.empty()) return;
    s.width = width;
    s.height = height;
    s.windowWidth = width + 2 * kGlowMargin;
    s.windowHeight = height + 2 * kGlowMargin;
    s.panel.assign(static_cast<size_t>(width) * height, 0);
    DestroyCanvas(s.frame);
    CreateCanvas(s.frame, s.windowWidth, s.windowHeight);

    auto diffuse = [](int wx, int wy) {
        if (!g_diffuser.Valid() || g_diffuserMean <= 0.0) return 1.0;
        const Rgb c = g_diffuser.At(wx % g_diffuser.width, wy % g_diffuser.height);
        return 0.55 + 0.45 * std::clamp((c.r + c.g + c.b) / (3.0 * g_diffuserMean), 0.4, 1.8);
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
                kGlowMargin + width, kGlowMargin + height, kPanelRadius);
            if (d <= -1.0) continue;
            const double outside = std::max(d, 0.0);
            const double light = 1.0 * std::exp(-outside / 3.0) + 0.6 * std::exp(-outside / 7.0);
            const double edgeFade = std::clamp(std::min({wx, wy, s.windowWidth - 1 - wx, s.windowHeight - 1 - wy}) / 4.0, 0.0, 1.0);
            s.halo[static_cast<size_t>(wy) * s.windowWidth + wx] = static_cast<float>(light * edgeFade * diffuse(wx, wy));
        }
    s.shadow.assign(static_cast<size_t>(s.windowWidth) * s.windowHeight, 0.0f);
    for (int wy = 0; wy < s.windowHeight; ++wy)
        for (int wx = 0; wx < s.windowWidth; ++wx) {
            const double d = SdRoundRect(wx + 0.5, wy + 0.5, kGlowMargin, kGlowMargin + 3.0,
                kGlowMargin + width, kGlowMargin + height + 3.0, kPanelRadius);
            const double edgeFade = std::clamp(std::min({wx, wy, s.windowWidth - 1 - wx, s.windowHeight - 1 - wy}) / 3.0, 0.0, 1.0);
            s.shadow[static_cast<size_t>(wy) * s.windowWidth + wx] =
                static_cast<float>(0.26 * std::exp(-std::max(d, 0.0) / 4.5) * edgeFade);
        }
    s.leftSide.assign(s.windowWidth, 0.0f);
    s.rightSide.assign(s.windowWidth, 0.0f);
    for (int wx = 0; wx < s.windowWidth; ++wx) {
        const double t = std::clamp(((wx - kGlowMargin) - 0.28 * width) / (0.30 * width), 0.0, 1.0);
        const double fromLeft = 1.0 - t * t * (3.0 - 2.0 * t);
        s.leftSide[wx] = static_cast<float>(fromLeft);
        s.rightSide[s.windowWidth - 1 - wx] = static_cast<float>(fromLeft);
    }
    s.columns.assign(s.windowWidth, GlowColumn{});
}

int MainPanelWidth() {
    const int right = GMeterInPanel() ? kPanelWidth : kDividerClock;
    return EtaInPanel() ? right : kDividerSpeed + (right - kDividerRoute);
}

constexpr int kEtaCardLeft = kDividerSpeed + 2;
int RouteCardWidth() {
    if (g_showFromTo && g_showEta) return kRouteCardWidth;
    if (g_showFromTo) return kRouteCardDivider;
    return kDividerRoute - kEtaCardLeft;
}

void LoadPanelAssets() {
    g_carbon = LoadTexture(kCarbonTextureId);
    g_metalGauge = LoadTexture(kMetalGaugeTextureId);
    g_metalClock = LoadTexture(kMetalClockTextureId);
    g_metalGMeter = LoadTexture(kMetalGMeterTextureId);
    g_paper = LoadTexture(kPaperTextureId);
    g_diffuser = LoadTexture(kDiffuserTextureId);
    g_diffuserMean = 0.0;
    if (g_diffuser.Valid()) {
        for (uint32_t p : g_diffuser.pixels) g_diffuserMean += ((p >> 16) & 255) + ((p >> 8) & 255) + (p & 255);
        g_diffuserMean /= 3.0 * g_diffuser.pixels.size();
    }
    g_background = BuildBackground(kPanelWidth);
    g_routeBackground = BuildBackground(kRouteCardWidth);
    BuildSurface(g_mainSurface, MainPanelWidth(), kPanelHeight);
    BuildSurface(g_gSurface, kGCardWidth, kPanelHeight);
    BuildSurface(g_routeSurface, RouteCardWidth(), kPanelHeight);
}

bool EnsureCanvas() {
    return CreateCanvas(g_canvas, kPanelWidth, kPanelHeight) && CreateCanvas(g_routeCanvas, kRouteCardWidth, kPanelHeight);
}

void DestroyCanvas() {
    DestroyCanvas(g_canvas);
    DestroyCanvas(g_routeCanvas);
    for (Surface* s : {&g_mainSurface, &g_gSurface, &g_routeSurface}) {
        DestroyCanvas(s->frame);
        *s = Surface{};
    }
}

double GlowLevelAt(const Surface& s, int windowX) {
    return std::max(g_glowLeft * s.leftSide[windowX], g_glowRight * s.rightSide[windowX]);
}

void LightTargets(double& white, double& blue) {
    white = 0.0;
    blue = 0.0;
    if (g_highBeam.load()) blue = kHighBeamGlow;
    else if (g_lowBeam.load()) white = kLowBeamGlow;
    else if (g_parkingLights.load()) white = kParkingGlow;
}

bool GlowSettled() {
    double white = 0.0, blue = 0.0;
    LightTargets(white, blue);
    return g_glowLeft == (g_leftBlinkerLit.load() ? 1.0 : 0.0) &&
        g_glowRight == (g_rightBlinkerLit.load() ? 1.0 : 0.0) &&
        g_lightWhite == white && g_lightBlue == blue;
}

bool UpdateGlow() {
    const long long now = SteadyMillis();
    const double dt = std::clamp((now - g_glowLastMs) / 1000.0, 0.0, 0.1);
    g_glowLastMs = now;
    auto step = [dt](double& level, double target, double rise, double fall) {
        if (level < target) level = std::min(target, level + dt / rise);
        else if (level > target) level = std::max(target, level - dt / fall);
        return level == target;
    };
    double white = 0.0, blue = 0.0;
    LightTargets(white, blue);
    const bool whiteSettled = step(g_lightWhite, white, kLightRiseSeconds, kLightFallSeconds);
    const bool blueSettled = step(g_lightBlue, blue, kLightRiseSeconds, kLightFallSeconds);
    const bool leftSettled = step(g_glowLeft, g_leftBlinkerLit.load() ? 1.0 : 0.0, kGlowRiseSeconds, kGlowFallSeconds);
    const bool rightSettled = step(g_glowRight, g_rightBlinkerLit.load() ? 1.0 : 0.0, kGlowRiseSeconds, kGlowFallSeconds);
    return whiteSettled && blueSettled && leftSettled && rightSettled;
}

void PrepareGlowColumns(Surface& s) {
    s.glowActive = g_lightWhite > 0.0 || g_lightBlue > 0.0 || g_glowLeft > 0.0 || g_glowRight > 0.0;
    if (!s.glowActive) return;
    const double headlight = g_lightWhite + g_lightBlue;
    for (int wx = 0; wx < s.windowWidth; ++wx) {
        const double blink = GlowLevelAt(s, wx);
        const double base = (1.0 - blink);
        const double level = blink + base * headlight;
        GlowColumn& c = s.columns[wx];
        c.level = level;
        if (level <= 0.0) { c = GlowColumn{}; continue; }
        const double wAmber = blink / level, wWhite = base * g_lightWhite / level, wBlue = base * g_lightBlue / level;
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

void DrawHeading(HDC dc, HFONT font, const wchar_t* text, RECT rect, UINT format) {
    const int previous = SetTextCharacterExtra(dc, 1);
    DrawTextIn(dc, font, Ref(g_pal.textLabel), text, rect, format | DT_END_ELLIPSIS);
    SetTextCharacterExtra(dc, previous);
}

POINT PointOnCircle(int cx, int cy, double radius, double angle) {
    return POINT{static_cast<LONG>(std::lround(cx + std::cos(angle) * radius)),
        static_cast<LONG>(std::lround(cy + std::sin(angle) * radius))};
}

std::wstring ClockTimeText(std::time_t time) {
    std::tm local{};
    localtime_s(&local, &time);
    wchar_t text[16]{};
    std::wcsftime(text, _countof(text), L"%H:%M", &local);
    return text;
}

std::wstring DurationText(double seconds) {
    const long long minutes = std::max<long long>(0, static_cast<long long>(seconds / 60.0));
    wchar_t text[24]{};
    _snwprintf_s(text, _countof(text), _TRUNCATE, L"%02lld:%02lld", minutes / 60, minutes % 60);
    return text;
}

void DrawSoftShadow(double left, double top, double right, double bottom, double radius) {
    FillShape(left - 4, top - 2, right + 4, bottom + 6,
        [=](double px, double py) { return SdRoundRect(px, py, left, top + 1.5, right, bottom + 1.5, radius); },
        Solid({0, 0, 0}), g_pal.shadowAlpha, 3.0);
}

constexpr Rgb kLightFaceTop{250, 250, 253};
constexpr Rgb kLightFaceBottom{234, 233, 243};
Rgb VioletFrame(double t) { return Mix(Rgb{136, 108, 255}, Rgb{84, 54, 214}, t); }

void DrawBezel(const Texture& metal, int x, int y, int width, int height, double radius, double inset,
    Rgb faceTop, Rgb faceBottom) {
    DrawSoftShadow(x, y, x + width, y + height, radius);
    if (g_pal.light) { faceTop = kLightFaceTop; faceBottom = kLightFaceBottom; }
    FillShape(x, y, x + width, y + height,
        [=](double px, double py) { return SdRoundRect(px, py, x, y, x + width, y + height, radius); },
        [&, x, y, height](double px, double py) {
            if (g_pal.light) return VioletFrame((py - y) / height);
            const double shade = 1.12 - 0.38 * (py - y) / height;
            const Rgb base = metal.Valid() ? metal.At(static_cast<int>(px) - x, static_cast<int>(py) - y) : Rgb{150, 156, 162};
            return Scale(base, shade);
        });
    const double l = x + inset, t = y + inset, r = x + width - inset, b = y + height - inset;
    FillShape(l, t, r, b,
        [=](double px, double py) { return SdRoundRect(px, py, l, t, r, b, radius - inset); },
        [=](double, double py) { return Mix(faceTop, faceBottom, (py - t) / (b - t)); });
    FillShape(l, t, r, b,
        [=](double px, double py) {
            const double d = SdRoundRect(px, py, l, t, r, b, radius - inset);
            return std::max(d, -(d + 1.0));
        }, Solid({0, 0, 0}), g_pal.light ? 0.18 : 0.6);
}

void DrawSpeedLimitSign(HDC dc, int x, int y, int size, const TelemetrySnapshot& snapshot) {
    const double cx = x + size / 2.0;
    const double cy = y + size / 2.0;
    const double r = size / 2.0;
    FillShape(cx - r - 5, cy - r - 3, cx + r + 5, cy + r + 7,
        [=](double px, double py) { return SdCircle(px, py, cx, cy + 1.5, r); }, Solid({0, 0, 0}), std::min(1.0, g_pal.shadowAlpha * 1.1), 3.0);
    FillShape(cx - r, cy - r, cx + r, cy + r,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, r); },
        [=](double, double py) { return Mix(Rgb{240, 62, 62}, Rgb{196, 28, 36}, (py - (cy - r)) / size); });
    const double inner = r - 5.0;
    FillShape(cx - inner, cy - inner, cx + inner, cy + inner,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, inner); },
        [=](double, double py) { return Mix(Rgb{252, 252, 250}, Rgb{226, 230, 232}, (py - (cy - inner)) / (2 * inner)); });

    const long limitKmh = snapshot.speedLimitMps ?
        std::lround(SpeedInUnits(static_cast<double>(*snapshot.speedLimitMps))) : 0;
    wchar_t limitText[16] = L"--";
    if (limitKmh > 0) _snwprintf_s(limitText, _countof(limitText), _TRUNCATE, L"%ld", limitKmh);
    const int icx = static_cast<int>(cx), icy = static_cast<int>(cy);
    DrawTextIn(dc, limitKmh >= 100 ? g_fonts.limitWide : g_fonts.limit, RGB(22, 26, 30), limitText,
        RECT{icx - 20, icy - 13, icx + 20, icy + 14}, DT_CENTER);
}

void DrawFuelGaugeDial(HDC dc, int x, int y, double level, bool available) {
    DrawBezel(g_metalGauge, x, y, kFuelFrameWidth, kFuelFrameHeight, 12.0, 3.0, Rgb{36, 41, 46}, Rgb{13, 15, 18});

    const double cx = x + kFuelFrameWidth / 2.0;
    const double cy = y + kFuelGaugeCenterY;
    const double radius = kFuelGaugeRadius;
    const double box[4] = {cx - radius - 4, cy - radius - 4, cx + radius + 4, cy + 4};

    FillShape(box[0], box[1], box[2], box[3],
        [=](double px, double py) { return SdArc(px, py, cx, cy, radius, 2.2, kPi, 2.0 * kPi); },
        Solid(g_pal.track), g_pal.trackAlpha * 1.1);
    FillShape(box[0], box[1], box[2], box[3],
        [=](double px, double py) { return SdArc(px, py, cx, cy, radius, 2.2, kPi, kPi * 1.125); },
        Solid(kWarning), 0.45);

    if (available && level > 0.0) {
        const Rgb color = level < 0.125 ? kWarning : (level < 0.25 ? kCaution : g_pal.accent);
        const double end = kPi + kPi * std::clamp(level, 0.0, 1.0);
        FillShape(box[0] - 3, box[1] - 3, box[2] + 3, box[3] + 3,
            [=](double px, double py) { return SdArc(px, py, cx, cy, radius, 2.2, kPi, end); },
            Solid(color), 0.30, 3.0);
        FillShape(box[0], box[1], box[2], box[3],
            [=](double px, double py) { return SdArc(px, py, cx, cy, radius, 2.2, kPi, end); },
            Solid(color));
    }

    for (int i = 0; i <= 4; ++i) {
        const bool major = (i % 2) == 0;
        const double angle = kPi + kPi * i / 4.0;
        const double inner = radius - (major ? 11.0 : 8.0);
        const double outer = radius - 4.5;
        const double ax = cx + std::cos(angle) * inner, ay = cy + std::sin(angle) * inner;
        const double bx = cx + std::cos(angle) * outer, by = cy + std::sin(angle) * outer;
        FillShape(std::min(ax, bx) - 2, std::min(ay, by) - 2, std::max(ax, bx) + 2, std::max(ay, by) + 2,
            [=](double px, double py) { return SdSegment(px, py, ax, ay, bx, by, major ? 0.9 : 0.6); },
            Solid(g_pal.tick), 0.9);
    }

    const int icx = static_cast<int>(std::lround(cx)), icy = static_cast<int>(std::lround(cy));
    const int ir = static_cast<int>(radius);
    DrawTextIn(dc, g_fonts.gauge, Ref(kWarning), L"E", RECT{icx - ir - 8, icy + 1, icx - ir + 8, icy + 13}, DT_CENTER);
    DrawTextIn(dc, g_fonts.gauge, Ref(g_pal.textValue), L"F", RECT{icx + ir - 8, icy + 1, icx + ir + 8, icy + 13}, DT_CENTER);
    DrawTextIn(dc, g_fonts.gaugeHalf, Ref(g_pal.textLabel), L"1/2",
        RECT{icx - 12, icy - ir - 15, icx + 12, icy - ir - 3}, DT_CENTER);
}

void DrawFuelGaugeNeedle(int x, int y, double level, bool available) {
    if (!available) return;
    const double cx = x + kFuelFrameWidth / 2.0;
    const double cy = y + kFuelGaugeCenterY;
    const double angle = kPi + kPi * std::clamp(level, 0.0, 1.0);
    const double tipX = cx + std::cos(angle) * (kFuelGaugeRadius - 3.0);
    const double tipY = cy + std::sin(angle) * (kFuelGaugeRadius - 3.0);
    const double tailX = cx - std::cos(angle) * 5.0;
    const double tailY = cy - std::sin(angle) * 5.0;
    const double l = std::min(tipX, tailX) - 6, t = std::min(tipY, tailY) - 6;
    const double r = std::max(tipX, tailX) + 6, b = std::max(tipY, tailY) + 6;
    FillShape(l, t, r, b, [=](double px, double py) { return SdSegment(px, py, tailX, tailY, tipX, tipY, 2.6); },
        Solid(kNeedle), 0.30, 3.0);
    FillShape(l, t, r, b, [=](double px, double py) { return SdSegment(px, py, tailX, tailY, tipX, tipY, 1.3); },
        Solid(kNeedle));
    FillShape(cx - 6, cy - 6, cx + 6, cy + 6, [=](double px, double py) { return SdCircle(px, py, cx, cy, 4.8); },
        [=](double, double py) { return Mix(Rgb{214, 220, 226}, Rgb{98, 106, 114}, (py - cy + 4.8) / 9.6); });
    FillShape(cx - 3, cy - 3, cx + 3, cy + 3, [=](double px, double py) { return SdCircle(px, py, cx, cy, 1.8); },
        Solid({28, 32, 36}));
}

void DrawFatigueFigure(int x, int y, double rested, bool available) {
    rested = std::clamp(rested, 0.0, 1.0);
    const double ox = x, oy = y;
    const double body[4][2] = {{ox + 5.5, oy + 10}, {ox + 16.5, oy + 10}, {ox + 15.5, oy + 23}, {ox + 6.5, oy + 23}};
    const double limbs[4][4] = {
        {6, 11, 2, 23}, {16, 11, 20, 23},
        {8.5, 23, 5.5, 39.5}, {13.5, 23, 16.5, 39.5},
    };
    auto figure = [=](double px, double py) {
        double d = SdCircle(px, py, ox + 11.0, oy + 4.5, 4.5);
        d = std::min(d, SdConvex(px, py, body));
        for (const auto& limb : limbs)
            d = std::min(d, SdSegment(px, py, ox + limb[0], oy + limb[1], ox + limb[2], oy + limb[3], 1.7));
        return d;
    };
    const double l = ox - 4, t = oy - 3, r = ox + kFatigueFigureWidth + 4, b = oy + kFatigueFigureHeight + 3;

    FillShape(l, t, r, b, [=](double px, double py) { return figure(px, py) - 1.4; }, Solid(g_pal.figureOutline));
    FillShape(l, t, r, b, figure, Solid(g_pal.figureHollow));
    if (!available || rested <= 0.0) return;

    const int minutes = g_restStopMinutes.load().value_or(0);
    const Rgb color = minutes > 2 * kRestWarningMinutes ? kGood : (minutes > kRestWarningMinutes ? kCaution : kWarning);
    constexpr double kFillTop = -1.0;
    const double kFillBottom = kFatigueFigureHeight + 1.0;
    const double level = oy + kFillBottom - (kFillBottom - kFillTop) * rested;
    FillShape(l, t, r, b,
        [=](double px, double py) { return std::max(figure(px, py), level - py); },
        [=](double, double py) { return Mix(Scale(color, 1.15), Scale(color, 0.8), (py - oy) / kFatigueFigureHeight); });
}

void DrawFittedText(HDC dc, std::initializer_list<HFONT> fonts, COLORREF color, const wchar_t* text, const RECT& rect) {
    HFONT chosen = *(fonts.end() - 1);
    for (HFONT font : fonts) {
        HGDIOBJ old = SelectObject(dc, font);
        SIZE size{};
        GetTextExtentPoint32W(dc, text, static_cast<int>(wcslen(text)), &size);
        SelectObject(dc, old);
        if (size.cx <= rect.right - rect.left) { chosen = font; break; }
    }
    DrawTextIn(dc, chosen, color, text, rect, DT_CENTER | DT_END_ELLIPSIS);
}

void DrawRestCountdown(HDC dc, const RECT& rect) {
    const std::optional<scs_s32_t> restStop = g_restStopMinutes.load();
    if (!restStop) {
        DrawTextIn(dc, g_fonts.restTime, Ref(g_pal.textLabel), L"--:--", rect, DT_CENTER);
        return;
    }
    const int minutes = *restStop;
    if (minutes <= 0) {
        DrawFittedText(dc, {g_fonts.restTime, g_fonts.footer, g_fonts.smallLabel}, Ref(kWarning), g_txt->restNow, rect);
        return;
    }
    wchar_t text[16]{};
    _snwprintf_s(text, _countof(text), _TRUNCATE, L"%d:%02d", minutes / 60, minutes % 60);
    const Rgb color = minutes <= kRestWarningMinutes ? kWarning : g_pal.textValue;
    DrawTextIn(dc, g_fonts.restTime, Ref(color), text, rect, DT_CENTER);
}

void DrawClock(HDC dc, int x, int y) {
    if (g_pal.light) {
        const double pill = kClockHeight / 2.0;
        DrawSoftShadow(x, y, x + kClockWidth, y + kClockHeight, pill);
        FillShape(x, y, x + kClockWidth, y + kClockHeight,
            [=](double px, double py) { return SdRoundRect(px, py, x, y, x + kClockWidth, y + kClockHeight, pill); },
            [=](double, double py) { return Mix(Rgb{34, 34, 40}, Rgb{12, 12, 16}, (py - y) / kClockHeight); });
    } else {
        DrawBezel(g_metalClock, x, y, kClockWidth, kClockHeight, 10.0, 2.5, Rgb{20, 24, 29}, Rgb{8, 10, 12});
        const double l = x + 2.5, t = y + 2.5, r = x + kClockWidth - 2.5, b = y + kClockHeight - 2.5;
        FillShape(l, t, r, b,
            [=](double px, double py) { return std::max(SdRoundRect(px, py, l, t, r, b, 7.5), py - (t + 15.0)); },
            Solid({255, 255, 255}), 0.05);
    }

    const std::optional<scs_u32_t> gameTime = g_gameTimeMinutes.load();
    const scs_u32_t gameMinuteOfDay = gameTime.value_or(0) % 1440;
    const bool evening = gameTime.has_value() && (gameMinuteOfDay >= 17 * 60 + 30 || gameMinuteOfDay < 6 * 60);
    const Rgb digits = evening ? Rgb{108, 236, 148} : Rgb{120, 206, 255};
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t text[8]{};
    _snwprintf_s(text, _countof(text), _TRUNCATE, L"%02u:%02u", now.wHour, now.wMinute);
    DrawTextIn(dc, g_fonts.clock, Ref(digits), text, RECT{x, y + 1, x + kClockWidth, y + kClockHeight}, DT_CENTER);
}

Rgb GComfortColor(double g) {
    return g < kGComfortGood ? kGood : (g < kGComfortCaution ? kCaution : kWarning);
}

void UpdateGMeter(const TelemetrySnapshot& snapshot) {
    const long long now = SteadyMillis();
    const double dt = g_gmeter.lastMs ? std::clamp((now - g_gmeter.lastMs) / 1000.0, 0.0, 0.5) : 0.0;
    g_gmeter.lastMs = now;
    if (!snapshot.acceleration) {
        g_gmeter = GMeterState{};
        g_gmeter.lastMs = now;
        return;
    }
    const double right = -snapshot.acceleration->x / kGravity;
    const double forward = snapshot.acceleration->z / kGravity;
    const double k = dt > 0.0 ? 1.0 - std::exp(-dt / kGSmoothingSeconds) : 1.0;
    g_gmeter.right += (right - g_gmeter.right) * k;
    g_gmeter.forward += (forward - g_gmeter.forward) * k;

    g_gmeter.trailHead = (g_gmeter.trailHead + 1) % kGTrailLength;
    g_gmeter.trail[g_gmeter.trailHead] = {g_gmeter.right, g_gmeter.forward};
    g_gmeter.trailCount = std::min(g_gmeter.trailCount + 1, kGTrailLength);

    const double magnitude = std::hypot(g_gmeter.right, g_gmeter.forward);
    if (magnitude >= g_gmeter.peak) {
        g_gmeter.peak = magnitude;
        g_gmeter.peakMs = now;
    } else if (now - g_gmeter.peakMs > static_cast<long long>(kGPeakHoldSeconds * 1000)) {
        g_gmeter.peak = std::max(magnitude, g_gmeter.peak - dt * 0.1);
    }
}

void GDialPoint(double right, double forward, double& x, double& y) {
    const double scale = (kGFaceRadius - 4.0) / kGFullScale;
    double dx = right * scale, dy = -forward * scale;
    const double length = std::hypot(dx, dy);
    const double limit = kGFaceRadius - 4.0;
    if (length > limit) { dx *= limit / length; dy *= limit / length; }
    x = kGCenterX + dx;
    y = kGCenterY + dy;
}

void DrawGMeterDial(HDC dc) {
    GdiFlush();
    const double cx = kGCenterX, cy = kGCenterY, R = kGBezelRadius, F = kGFaceRadius;
    FillShape(cx - R - 5, cy - R - 3, cx + R + 5, cy + R + 7,
        [=](double px, double py) { return SdCircle(px, py, cx, cy + 1.5, R); }, Solid({0, 0, 0}), g_pal.shadowAlpha, 3.0);
    FillShape(cx - R, cy - R, cx + R, cy + R,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, R); },
        [=](double px, double py) {
            if (g_pal.light) return VioletFrame((py - (cy - R)) / (2 * R));
            const Rgb base = g_metalGMeter.Valid() ?
                g_metalGMeter.At(static_cast<int>(px - (cx - R)), static_cast<int>(py - (cy - R))) : Rgb{150, 156, 162};
            return Scale(base, 1.12 - 0.38 * (py - (cy - R)) / (2 * R));
        });
    const Rgb faceTop = g_pal.light ? kLightFaceTop : Rgb{34, 39, 45};
    const Rgb faceBottom = g_pal.light ? kLightFaceBottom : Rgb{12, 14, 17};
    FillShape(cx - F, cy - F, cx + F, cy + F,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, F); },
        [=](double, double py) { return Mix(faceTop, faceBottom, (py - (cy - F)) / (2 * F)); });
    FillShape(cx - F, cy - F, cx + F, cy + F,
        [=](double px, double py) { const double d = SdCircle(px, py, cx, cy, F); return std::max(d, -(d + 1.0)); },
        Solid({0, 0, 0}), g_pal.light ? 0.18 : 0.6);
    const double scale = (F - 4.0) / kGFullScale;
    FillShape(cx - F, cy - F, cx + F, cy + F,
        [=](double px, double py) { return SdCircle(px, py, cx, cy, kGComfortGood * scale); }, Solid(kGood), 0.10);
    for (double g : {kGFullScale / 2.0, kGFullScale}) {
        const double r = g * scale;
        FillShape(cx - r - 2, cy - r - 2, cx + r + 2, cy + r + 2,
            [=](double px, double py) { return std::abs(SdCircle(px, py, cx, cy, r)) - 0.5; },
            Solid(g_pal.tick), g == kGFullScale ? 0.35 : 0.22);
    }
    FillShape(cx - F, cy - 1, cx + F, cy + 1,
        [=](double px, double py) { return SdSegment(px, py, cx - F + 3, cy, cx + F - 3, cy, 0.5); }, Solid(g_pal.tick), 0.22);
    FillShape(cx - 1, cy - F, cx + 1, cy + F,
        [=](double px, double py) { return SdSegment(px, py, cx, cy - F + 3, cx, cy + F - 3, 0.5); }, Solid(g_pal.tick), 0.22);

    DrawHeading(dc, g_fonts.label, g_txt->gForce, RECT{kDividerClock + 2, 6, kPanelWidth - 6, 24}, DT_CENTER);
    DrawHeading(dc, g_fonts.smallLabel, g_txt->peak, RECT{kGTextLeft, 62, kPanelWidth - 8, 76}, DT_LEFT);
}

void DrawGMeterDynamic(HDC dc, const TelemetrySnapshot& snapshot) {
    const bool available = snapshot.acceleration.has_value();
    if (available) {
        for (int i = g_gmeter.trailCount - 1; i >= 1; --i) {
            const GSample& s = g_gmeter.trail[(g_gmeter.trailHead - i + kGTrailLength) % kGTrailLength];
            double x = 0.0, y = 0.0;
            GDialPoint(s.right, s.forward, x, y);
            const double age = static_cast<double>(i) / kGTrailLength;
            FillShape(x - 3, y - 3, x + 3, y + 3, [=](double px, double py) { return SdCircle(px, py, x, y, 1.6); },
                Solid(g_pal.accent), 0.45 * (1.0 - age));
        }
        double x = 0.0, y = 0.0;
        GDialPoint(g_gmeter.right, g_gmeter.forward, x, y);
        const Rgb color = GComfortColor(std::hypot(g_gmeter.right, g_gmeter.forward));
        FillShape(x - 9, y - 9, x + 9, y + 9, [=](double px, double py) { return SdCircle(px, py, x, y, 4.5); },
            Solid(color), 0.35, 4.0);
        FillShape(x - 6, y - 6, x + 6, y + 6, [=](double px, double py) { return SdCircle(px, py, x, y, 4.2); },
            [=](double, double py) { return Mix(Scale(color, 1.2), Scale(color, 0.8), (py - (y - 4.2)) / 8.4); });
    }

    wchar_t current[16] = L"--";
    wchar_t peak[16] = L"--";
    Rgb currentColor = g_pal.textLabel;
    if (available) {
        const double magnitude = std::hypot(g_gmeter.right, g_gmeter.forward);
        _snwprintf_s(current, _countof(current), _TRUNCATE, L"%.2f", magnitude);
        _snwprintf_s(peak, _countof(peak), _TRUNCATE, L"%.2f", g_gmeter.peak);
        currentColor = GComfortColor(magnitude);
    }
    DrawTextIn(dc, g_fonts.restTime, Ref(currentColor), current, RECT{kGTextLeft, 34, kPanelWidth - 6, 58}, DT_LEFT);
    DrawTextIn(dc, g_fonts.footer, Ref(available ? GComfortColor(g_gmeter.peak) : g_pal.textLabel), peak,
        RECT{kGTextLeft, 75, kPanelWidth - 6, 93}, DT_LEFT);
    GdiFlush();
}

void DrawDividerAt(int x) {
    for (int y = kDividerTop; y < kDividerBottom; ++y) {
        const double fade = std::sin(kPi * (y - kDividerTop + 0.5) / (kDividerBottom - kDividerTop));
        BlendPixel(x, y, {0, 0, 0}, g_pal.dividerDark * fade);
        BlendPixel(x + 1, y, {255, 255, 255}, g_pal.dividerLight * fade);
    }
}

void DrawDividers() {
    for (int x : {kDividerSpeed, kDividerRoute, kDividerFuel, kDividerFatigue, kDividerClock}) DrawDividerAt(x);
}

void DrawProgressBar(double left, double right, double cy, double fraction) {
    FillShape(left - 3, cy - 4, right + 3, cy + 4,
        [=](double px, double py) { return SdSegment(px, py, left, cy, right, cy, 2.0); },
        Solid(g_pal.track), g_pal.trackAlpha);
    if (fraction <= 0.0) return;
    const double end = left + (right - left) * std::clamp(fraction, 0.0, 1.0);
    FillShape(left - 3, cy - 4, end + 3, cy + 4,
        [=](double px, double py) { return SdSegment(px, py, left, cy, end, cy, 2.0); },
        [=](double px, double) { return Mix(g_pal.accentDeep, g_pal.accent, (px - left) / (right - left)); });
}

std::wstring IdleFooterText() {
    const int failures = g_hotkeyFailures.load();
    if ((failures & kHotkeyMoveFailed) && (failures & kHotkeyOpacityFailed))
        return g_txt->hotkeysBothBusy;
    if (failures & kHotkeyMoveFailed) return g_txt->hotkeyMoveBusy;
    if (failures & kHotkeyOpacityFailed) return g_txt->hotkeySettingsBusy;
    return g_txt->waitingForRoute;
}

struct RouteValues {
    std::wstring departure = L"--:--";
    std::wstring arrival = L"--:--";
    std::wstring remaining = L"--:--";
    std::wstring distance = L"-- km";
    double progress = 0.0;
    bool active = false;
    bool completed = false;
};

RouteValues ComputeRouteValues() {
    RouteValues v;
    v.active = g_distanceMeters.load().has_value() && g_routeMeters.load().has_value();
    v.completed = g_tripCompleted.load();
    if (g_tripStarted.load() || v.completed)
        v.departure = ClockTimeText(static_cast<std::time_t>(g_routeStartedEpoch.load()));
    wchar_t distanceText[32]{};
    _snwprintf_s(distanceText, _countof(distanceText), _TRUNCATE, L"-- %s", DistanceUnitText());
    if (v.completed) {
        v.arrival = ClockTimeText(static_cast<std::time_t>(g_tripCompletedEpoch.load()));
        v.remaining = L"00:00";
        _snwprintf_s(distanceText, _countof(distanceText), _TRUNCATE, L"0.0 %s", DistanceUnitText());
        v.progress = 1.0;
    } else if (v.active) {
        const double eta = EstimateRemainingRealSeconds();
        if (eta >= 0.0) {
            v.arrival = ClockTimeText(std::chrono::system_clock::to_time_t(
                std::chrono::system_clock::now() + std::chrono::seconds(static_cast<long long>(std::ceil(eta)))));
            v.remaining = DurationText(eta);
        }
        const double distance = g_distanceMeters.load().value_or(0.0f);
        _snwprintf_s(distanceText, _countof(distanceText), _TRUNCATE, L"%.1f %s", DistanceInUnits(distance), DistanceUnitText());
        const double initial = g_initialDistance.load();
        if (initial > 0.0) v.progress = std::clamp(1.0 - distance / initial, 0.0, 1.0);
    }
    v.distance = distanceText;
    return v;
}

void RenderPanel(const TelemetrySnapshot& snapshot) {
    TargetScope scope(g_canvas.pixels, kPanelWidth, kPanelHeight);
    HDC dc = g_canvas.dc;
    std::copy(g_background.begin(), g_background.end(), g_canvas.pixels);
    const RouteValues route = ComputeRouteValues();

    const float fuelCapacity = g_fuelCapacityLiters.load();
    const std::optional<float> fuel = g_fuelLiters.load();
    const bool fuelAvailable = fuel.has_value() && fuelCapacity > 0.0f;
    const double fuelLevel = fuelAvailable ?
        std::clamp(static_cast<double>(*fuel / fuelCapacity), 0.0, 1.0) : 0.0;

    DrawDividers();
    DrawProgressBar(kRouteLeft + 1.5, kRouteRight - 1.5, kProgressY, route.progress);
    DrawSpeedLimitSign(dc, kSpeedSignX, kSpeedSignY, kSpeedSignSize, snapshot);
    DrawFuelGaugeDial(dc, kFuelFrameX, kFuelFrameY, fuelLevel, fuelAvailable);
    const std::optional<scs_s32_t> restStop = g_restStopMinutes.load();
    DrawFatigueFigure(kFatigueX, kFatigueY, restStop ? RestedFraction() : 0.0, restStop.has_value());
    DrawClock(dc, kClockX, kClockY);
    DrawGMeterDial(dc);

    DrawTextIn(dc, g_fonts.unit, Ref(g_pal.textLabel), SpeedUnitText(), RECT{4, 68, kDividerSpeed - 4, 90}, DT_CENTER);

    DrawHeading(dc, g_fonts.label, g_txt->departure, RECT{kRouteLeft, 6, kArrivalLeft - 6, 24}, DT_LEFT);
    DrawHeading(dc, g_fonts.label, g_txt->estimatedArrival, RECT{kArrivalLeft, 6, kRouteRight, 24}, DT_LEFT);
    DrawTextIn(dc, g_fonts.value, Ref(g_pal.textValue), route.departure.c_str(), RECT{kRouteLeft, 22, kArrivalLeft - 6, 62}, DT_LEFT);
    DrawTextIn(dc, g_fonts.value, Ref(g_pal.accent), route.arrival.c_str(), RECT{kArrivalLeft, 22, kRouteRight, 62}, DT_LEFT);
    std::wstring footer = route.active || route.completed ?
        std::wstring(g_txt->timeLeftPrefix) + route.remaining + L"  ·  " + route.distance : IdleFooterText();
    DrawTextIn(dc, g_fonts.footer, Ref(g_pal.textSoft), footer.c_str(), RECT{kRouteLeft, 72, kRouteRight, 96}, DT_LEFT | DT_END_ELLIPSIS);

    DrawHeading(dc, g_fonts.smallLabel, g_txt->fuel, RECT{kDividerRoute + 2, 6, kDividerFuel, 24}, DT_CENTER | DT_END_ELLIPSIS);
    DrawHeading(dc, g_fonts.smallLabel, g_txt->fatigue, RECT{kDividerFuel + 2, 6, kDividerFatigue, 24}, DT_CENTER | DT_END_ELLIPSIS);
    DrawRestCountdown(dc, RECT{kDividerFuel + 2, kRestTextTop, kDividerFatigue - 2, kRestTextBottom});
    DrawHeading(dc, g_fonts.label, g_txt->localTime, RECT{kDividerFatigue + 2, 6, kDividerClock - 6, 24}, DT_CENTER);
    GdiFlush();

    DrawFuelGaugeNeedle(kFuelFrameX, kFuelFrameY, fuelLevel, fuelAvailable);

    g_panelBase.assign(g_canvas.pixels, g_canvas.pixels + static_cast<size_t>(kPanelWidth) * kPanelHeight);
}

void RenderRouteCard() {
    TargetScope scope(g_routeCanvas.pixels, kRouteCardWidth, kPanelHeight);
    HDC dc = g_routeCanvas.dc;
    std::copy(g_routeBackground.begin(), g_routeBackground.end(), g_routeCanvas.pixels);
    const RouteValues route = ComputeRouteValues();
    const JobInfo job = ReadJob();
    constexpr int left = 16, middle = 160, right = kRouteCardDivider - 12;
    const bool eta = g_showEta;
    const int dy = eta ? 0 : 14;

    if (eta) {
        DrawDividerAt(kRouteCardDivider);
        DrawProgressBar(left + 1.5, right - 1.5, kProgressY, route.progress);
    }

    DrawHeading(dc, g_fonts.label, g_txt->from, RECT{left, 6 + dy, middle - 8, 24 + dy}, DT_LEFT);
    DrawHeading(dc, g_fonts.label, g_txt->to, RECT{middle, 6 + dy, right, 24 + dy}, DT_LEFT);
    if (job.active) {
        const std::wstring from = job.sourceCity.empty() ? L"—" : job.sourceCity;
        const std::wstring to = job.destinationCity.empty() ? L"—" : job.destinationCity;
        DrawTextIn(dc, g_fonts.routeCity, Ref(g_pal.textValue), from.c_str(), RECT{left, 22 + dy, middle - 18, 48 + dy}, DT_LEFT | DT_END_ELLIPSIS);
        DrawTextIn(dc, g_fonts.routeCity, Ref(g_pal.textLabel), L"›", RECT{middle - 18, 22 + dy, middle - 2, 48 + dy}, DT_CENTER);
        DrawTextIn(dc, g_fonts.routeCity, Ref(g_pal.accent), to.c_str(), RECT{middle, 22 + dy, right, 48 + dy}, DT_LEFT | DT_END_ELLIPSIS);
        DrawTextIn(dc, g_fonts.routeCompany, Ref(g_pal.textSoft), job.sourceCompany.c_str(), RECT{left, 47 + dy, middle - 18, 63 + dy}, DT_LEFT | DT_END_ELLIPSIS);
        DrawTextIn(dc, g_fonts.routeCompany, Ref(g_pal.textSoft), job.destinationCompany.c_str(), RECT{middle, 47 + dy, right, 63 + dy}, DT_LEFT | DT_END_ELLIPSIS);
    } else {
        DrawTextIn(dc, g_fonts.routeCity, Ref(g_pal.textLabel), L"—", RECT{left, 22 + dy, middle - 18, 48 + dy}, DT_LEFT);
        DrawTextIn(dc, g_fonts.routeCity, Ref(g_pal.textLabel), L"—", RECT{middle, 22 + dy, right, 48 + dy}, DT_LEFT);
        DrawTextIn(dc, g_fonts.routeCompany, Ref(g_pal.textSoft), g_txt->noJob, RECT{left, 47 + dy, right, 63 + dy}, DT_LEFT | DT_END_ELLIPSIS);
    }
    if (eta) {
        std::wstring footer = route.active || route.completed ?
            route.distance + L"  ·  " + g_txt->arrivalPrefix + route.arrival : IdleFooterText();
        DrawTextIn(dc, g_fonts.footer, Ref(g_pal.textSoft), footer.c_str(), RECT{left, 72, right, 96}, DT_LEFT | DT_END_ELLIPSIS);

        DrawHeading(dc, g_fonts.smallLabel, g_txt->timeLeft, RECT{kRouteCardDivider + 4, 6, kRouteCardWidth - 6, 24}, DT_CENTER);
        DrawTextIn(dc, g_fonts.routeTime, Ref(route.active || route.completed ? g_pal.textValue : g_pal.textLabel), route.remaining.c_str(),
            RECT{kRouteCardDivider + 2, 26, kRouteCardWidth - 4, 64}, DT_CENTER);
        DrawHeading(dc, g_fonts.smallLabel, g_txt->hoursMinutes, RECT{kRouteCardDivider + 4, 66, kRouteCardWidth - 6, 82}, DT_CENTER);
    }
    GdiFlush();
    g_routeBase.assign(g_routeCanvas.pixels, g_routeCanvas.pixels + static_cast<size_t>(kRouteCardWidth) * kPanelHeight);
}

void CopyColumns(Surface& s, int x0, int x1, int to) {
    for (int y = 0; y < kPanelHeight; ++y)
        std::copy(g_canvas.pixels + static_cast<size_t>(y) * kPanelWidth + x0,
            g_canvas.pixels + static_cast<size_t>(y) * kPanelWidth + x1,
            s.panel.begin() + static_cast<size_t>(y) * s.width + to);
}

void AssembleMainPanel() {
    const int right = GMeterInPanel() ? kPanelWidth : kDividerClock;
    if (!EtaInPanel()) {
        CopyColumns(g_mainSurface, 0, kDividerSpeed, 0);
        CopyColumns(g_mainSurface, kDividerRoute, right, kDividerSpeed);
    } else {
        CopyColumns(g_mainSurface, 0, right, 0);
    }
}

void FinishSurface(Surface& s) {
    TargetScope scope(s.panel.data(), s.width, s.height);
    const double rimWidth = g_dragMode ? 2.0 : 1.0;
    const double w = s.width, h = s.height;
    FillShape(0, 0, w, h,
        [=](double px, double py) {
            const double d = SdRoundRect(px, py, 0, 0, w, h, kPanelRadius);
            return std::max(d, -(d + rimWidth));
        }, Solid(g_dragMode ? g_pal.accent : g_pal.rim), g_dragMode ? 0.95 : g_pal.rimAlpha);

    PrepareGlowColumns(s);
    if (s.glowActive) {
        for (int y = 0; y < s.height; ++y)
            for (int x = 0; x < s.width; ++x) {
                const GlowColumn& c = s.columns[x + kGlowMargin];
                const double light = s.inner[static_cast<size_t>(y) * s.width + x] * c.level;
                if (light > 0.002)
                    BlendPixel(x, y, Rgb{static_cast<int>(c.rimR), static_cast<int>(c.rimG), static_cast<int>(c.rimB)},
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

void ComposeSurface(Surface& s) {
    if (!s.frame.pixels) return;
    for (int wy = 0; wy < s.windowHeight; ++wy) {
        uint32_t* row = s.frame.pixels + static_cast<size_t>(wy) * s.windowWidth;
        const int py = wy - kGlowMargin;
        for (int wx = 0; wx < s.windowWidth; ++wx) {
            uint32_t a = 0, r = 0, g = 0, b = 0;
            if (g_pal.light) a = static_cast<uint32_t>(std::lround(s.shadow[static_cast<size_t>(wy) * s.windowWidth + wx] * 255.0));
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

void ShowSurface(Surface& s, HWND window) {
    if (!window || !s.frame.dc) return;
    FinishSurface(s);
    ComposeSurface(s);
    POINT source{0, 0};
    SIZE size{s.windowWidth, s.windowHeight};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>((100 - g_transparency) * 255 / 100), AC_SRC_ALPHA};
    UpdateLayeredWindow(window, nullptr, nullptr, &size, s.frame.dc, &source, 0, &blend, ULW_ALPHA);
}

void PresentAll(bool rebuild, bool gMeterOnly) {
    if (!EnsureCanvas() || g_mainSurface.mask.empty()) return;
    const TelemetrySnapshot snapshot = g_telemetry.Read();
    if (rebuild || g_panelBase.empty()) RenderPanel(snapshot);
    else std::copy(g_panelBase.begin(), g_panelBase.end(), g_canvas.pixels);
    {
        TargetScope scope(g_canvas.pixels, kPanelWidth, kPanelHeight);
        DrawGMeterDynamic(g_canvas.dc, snapshot);
    }
    if (!gMeterOnly) {
        AssembleMainPanel();
        ShowSurface(g_mainSurface, g_window.load());
    }
    if (GMeterCardShown()) {
        CopyColumns(g_gSurface, kGCardLeft, kPanelWidth, 0);
        ShowSurface(g_gSurface, g_gWindow);
    }
    if (RouteCardShown() && !gMeterOnly && g_routeSurface.width == RouteCardWidth()) {
        if (!g_showFromTo) {
            CopyColumns(g_routeSurface, kEtaCardLeft, kDividerRoute, 0);
        } else {
            if (rebuild || g_routeBase.empty()) RenderRouteCard();
            const int w = g_routeSurface.width;
            for (int y = 0; y < kPanelHeight; ++y)
                std::copy(g_routeBase.begin() + static_cast<size_t>(y) * kRouteCardWidth,
                    g_routeBase.begin() + static_cast<size_t>(y) * kRouteCardWidth + w,
                    g_routeSurface.panel.begin() + static_cast<size_t>(y) * w);
        }
        ShowSurface(g_routeSurface, g_routeWindow);
    }
}

void StartGlowAnimation(HWND window) {
    if (g_glowTimerRunning || !window) return;
    g_glowLastMs = SteadyMillis();
    g_glowTimerRunning = SetTimer(window, kGlowTimerId, 16, nullptr) != 0;
}

void OnGlowTimer(HWND window) {
    const bool settled = UpdateGlow();
    if (g_overlayVisible || g_dragMode) PresentAll(false);
    if (settled) {
        KillTimer(window, kGlowTimerId);
        g_glowTimerRunning = false;
    }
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
    const long long area = static_cast<long long>(bounds.right - bounds.left) * (bounds.bottom - bounds.top);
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

void PlaceWindow(HWND window, const Surface& s, int x, int y, bool place, bool show,
    int clientLeft, int clientTop, int clientWidth, int clientHeight) {
    if (!window) return;
    if (place) {
        x = std::clamp(x, clientLeft, std::max(clientLeft, clientLeft + clientWidth - s.width));
        y = std::clamp(y, clientTop, std::max(clientTop, clientTop + clientHeight - s.height));
        const int windowX = x - kGlowMargin;
        const int windowY = y - kGlowMargin;
        RECT current{};
        GetWindowRect(window, &current);
        if (current.left != windowX || current.top != windowY ||
            current.right - current.left != s.windowWidth || current.bottom - current.top != s.windowHeight)
            SetWindowPos(window, HWND_TOPMOST, windowX, windowY, s.windowWidth, s.windowHeight, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    if ((IsWindowVisible(window) != FALSE) != show) ShowWindow(window, show ? SW_SHOWNOACTIVATE : SW_HIDE);
}

struct GameLogWatch {
    std::wstring path;
    HANDLE file = INVALID_HANDLE_VALUE;
    LONGLONG offset = 0;
    std::string partial;
} g_logWatch;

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

void ScanLogLine(const std::string& line) {
    if (line.find("[TMRealWalk]") == std::string::npos) return;
    if (line.find("[walker] enter at world") != std::string::npos) g_onFoot = true;
    else if (line.find("[walker] exit at world") != std::string::npos) g_onFoot = false;
}

void PollGameLog() {
    GameLogWatch& w = g_logWatch;
    if (w.file == INVALID_HANDLE_VALUE) {
        if (w.path.empty()) w.path = GameLogPath();
        if (w.path.empty()) return;
        w.file = CreateFileW(w.path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (w.file == INVALID_HANDLE_VALUE) return;
        w.offset = 0;
        w.partial.clear();
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(w.file, &size)) return;
    if (size.QuadPart < w.offset) {
        w.offset = 0;
        w.partial.clear();
        g_onFoot = false;
    }
    static std::vector<char> buffer(1 << 20);
    while (w.offset < size.QuadPart) {
        LARGE_INTEGER pos{};
        pos.QuadPart = w.offset;
        if (!SetFilePointerEx(w.file, pos, nullptr, FILE_BEGIN)) return;
        DWORD read = 0;
        const DWORD want = static_cast<DWORD>(std::min<LONGLONG>(static_cast<LONGLONG>(buffer.size()), size.QuadPart - w.offset));
        if (!ReadFile(w.file, buffer.data(), want, &read, nullptr) || read == 0) return;
        w.offset += read;
        size_t start = 0;
        for (size_t i = 0; i < read; ++i) {
            if (buffer[i] != '\n') continue;
            w.partial.append(buffer.data() + start, i - start);
            ScanLogLine(w.partial);
            w.partial.clear();
            start = i + 1;
        }
        w.partial.append(buffer.data() + start, read - start);
        if (w.partial.size() > 65536) w.partial.clear();
    }
}

void CloseGameLog() {
    if (g_logWatch.file != INVALID_HANDLE_VALUE) CloseHandle(g_logWatch.file);
    g_logWatch = GameLogWatch{};
}

void RefreshOverlayState(bool force = false) {
    const long long now = SteadyMillis();
    if (!force && now - g_lastWindowRefreshMs < 250) return;
    g_lastWindowRefreshMs = now;
    PollGameLog();
    g_gameWindow = FindGameWindow();
    HWND window = g_window.load();
    if (!window) return;

    RECT gameClient{};
    POINT clientOrigin{};
    const bool hasClient = g_gameWindow && IsWindowVisible(g_gameWindow) && !IsIconic(g_gameWindow) &&
        GetClientRect(g_gameWindow, &gameClient);
    if (hasClient) {
        clientOrigin = {gameClient.left, gameClient.top};
        ClientToScreen(g_gameWindow, &clientOrigin);
    }
    const int left = static_cast<int>(clientOrigin.x);
    const int top = static_cast<int>(clientOrigin.y);
    const int clientWidth = static_cast<int>(gameClient.right - gameClient.left);
    const int clientHeight = static_cast<int>(gameClient.bottom - gameClient.top);

    const bool show = g_telemetry.DriverActive() && (!g_onFoot.load() || g_dragMode) && !(g_gameWindow && IsIconic(g_gameWindow));
    const bool place = show && !g_dragMode && hasClient;
    int mainX = g_position.saved ? g_position.x : left + static_cast<int>(clientWidth * 0.3125f);
    int mainY = g_position.saved ? g_position.y : top + static_cast<int>(clientHeight * 0.56f);
    if (place) {
        mainX = std::clamp(mainX, left, std::max(left, left + clientWidth - g_mainSurface.width));
        mainY = std::clamp(mainY, top, std::max(top, top + clientHeight - g_mainSurface.height));
    }
    PlaceWindow(window, g_mainSurface, mainX, mainY, place, show, left, top, clientWidth, clientHeight);
    g_overlayVisible = show;

    const int cardY = mainY - kPanelHeight - kCardGap;
    const int routeX = g_routePosition.saved ? g_routePosition.x : mainX;
    const int routeY = g_routePosition.saved ? g_routePosition.y : cardY;
    const int gDefaultX = RouteCardShown() && !g_routePosition.saved ? routeX + g_routeSurface.width + kCardGap
        : mainX + g_mainSurface.width - kGCardWidth;
    PlaceWindow(g_routeWindow, g_routeSurface, routeX, routeY, place, show && RouteCardShown(), left, top, clientWidth, clientHeight);
    PlaceWindow(g_gWindow, g_gSurface,
        g_gPosition.saved ? g_gPosition.x : gDefaultX,
        g_gPosition.saved ? g_gPosition.y : cardY, place, show && GMeterCardShown(), left, top, clientWidth, clientHeight);
}

void SetWindowMovable(bool movable) {
    for (HWND window : {g_window.load(), g_gWindow, g_routeWindow}) {
        if (!window) continue;
        LONG_PTR ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if (movable) ex &= ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
        else ex |= WS_EX_TRANSPARENT;
        SetWindowLongPtrW(window, GWL_EXSTYLE, ex);
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    PresentAll();
    if (!movable) SaveAllPositions();
}

void ApplyLayout() {
    BuildSurface(g_mainSurface, MainPanelWidth(), kPanelHeight);
    BuildSurface(g_routeSurface, RouteCardWidth(), kPanelHeight);
    g_routeBase.clear();
    RefreshOverlayState(true);
    PresentAll();
}

void ApplyTheme(bool light) {
    g_pal = light ? kLightPalette : kDarkPalette;
    g_background = BuildBackground(kPanelWidth);
    g_routeBackground = BuildBackground(kRouteCardWidth);
    g_panelBase.clear();
    g_routeBase.clear();
    PresentAll();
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
constexpr int kMenuFooterTop = 548;
constexpr int kMenuOptionStep = 42;

enum MenuFieldId { kFieldTheme, kFieldLanguage, kFieldUnits, kFieldCount };
enum MenuCheckId { kCheckShowG, kCheckShowFromTo, kCheckShowEta, kCheckSeparateG, kCheckSeparateRoute, kCheckCount };
constexpr int kHitNone = -1, kHitClose = 0, kHitSlider = 1, kHitDone = 2, kHitList = 3;
constexpr int kHitField = 10, kHitCheck = 20, kHitOption = 100;

Canvas g_menuCanvas;
int g_menuOpen = -1;
int g_menuHot = kHitNone;
bool g_menuSliding = false;
bool g_menuTracking = false;

bool InRect(const RECT& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
RECT MenuCloseRect() { return {kOpacityMenuWidth - 64, 14, kOpacityMenuWidth - 20, 58}; }
RECT MenuBadgeRect() { return {kOpacityMenuWidth - 76 - 96, 24, kOpacityMenuWidth - 76, 48}; }
RECT MenuSliderRect() { return {kMenuPad, 116, kMenuPad + kMenuColumnWidth, 148}; }
RECT MenuFieldRect(int f) { const int top = 190 + 92 * f; return {kMenuPad, top, kMenuPad + kMenuColumnWidth, top + 48}; }
RECT MenuCheckRect(int c) {
    const int top = c < kCheckSeparateG ? 114 + 44 * c : 288 + 44 * (c - kCheckSeparateG);
    return {kMenuRightX, top, kMenuRightX + kMenuColumnWidth, top + 44};
}
RECT MenuDoneRect() { return {kOpacityMenuWidth - kMenuPad - 120, kMenuFooterTop + 14, kOpacityMenuWidth - kMenuPad, kMenuFooterTop + 58}; }
int MenuOptionCount(int f) { return f == kFieldLanguage ? kLanguageCount : 2; }
RECT MenuListRect(int f) {
    const RECT box = MenuFieldRect(f);
    return {box.left, box.bottom + 6, box.right, box.bottom + 6 + 12 + MenuOptionCount(f) * kMenuOptionStep - 2};
}
RECT MenuOptionRect(int f, int i) {
    const RECT list = MenuListRect(f);
    const int top = list.top + 6 + i * kMenuOptionStep;
    return {list.left + 6, top, list.right - 6, top + kMenuOptionStep - 2};
}
const wchar_t* MenuFieldLabel(int f) {
    return f == kFieldTheme ? g_txt->background : f == kFieldLanguage ? g_txt->language : g_txt->units;
}
const wchar_t* MenuOptionText(int f, int i) {
    if (f == kFieldTheme) return i ? g_txt->themeLight : g_txt->themeDark;
    if (f == kFieldLanguage) return kTexts[i].languageName;
    return i ? g_txt->unitMphOption : g_txt->unitKmhOption;
}
int MenuSelected(int f) {
    return f == kFieldTheme ? (g_pal.light ? 1 : 0) : f == kFieldLanguage ? g_language : (g_useMph ? 1 : 0);
}
bool* MenuCheckFlag(int c) {
    switch (c) {
    case kCheckShowG: return &g_showGMeter;
    case kCheckShowFromTo: return &g_showFromTo;
    case kCheckShowEta: return &g_showEta;
    case kCheckSeparateG: return &g_gmeterSeparate;
    default: return &g_routeSeparate;
    }
}
const wchar_t* MenuCheckText(int c) {
    switch (c) {
    case kCheckShowG: return g_txt->showGMeter;
    case kCheckShowFromTo: return g_txt->showFromTo;
    case kCheckShowEta: return g_txt->showEta;
    case kCheckSeparateG: return g_txt->gMeterSeparate;
    default: return g_txt->routeSeparate;
    }
}

int MenuHitTest(int x, int y) {
    if (g_menuOpen >= 0 && InRect(MenuListRect(g_menuOpen), x, y)) {
        for (int i = 0; i < MenuOptionCount(g_menuOpen); ++i)
            if (InRect(MenuOptionRect(g_menuOpen, i), x, y)) return kHitOption + i;
        return kHitList;
    }
    if (InRect(MenuCloseRect(), x, y)) return kHitClose;
    if (InRect(MenuSliderRect(), x, y)) return kHitSlider;
    for (int f = 0; f < kFieldCount; ++f)
        if (InRect(MenuFieldRect(f), x, y)) return kHitField + f;
    for (int c = 0; c < kCheckCount; ++c)
        if (InRect(MenuCheckRect(c), x, y)) return kHitCheck + c;
    if (InRect(MenuDoneRect(), x, y)) return kHitDone;
    return kHitNone;
}

std::wstring MenuUpper(const wchar_t* text) {
    const wchar_t* locale = kLanguageCodes[g_language];
    constexpr DWORD flags = LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING;
    const int n = LCMapStringEx(locale, flags, text, -1, nullptr, 0, nullptr, nullptr, 0);
    if (n <= 0) return text;
    std::wstring out(static_cast<size_t>(n), L'\0');
    LCMapStringEx(locale, flags, text, -1, &out[0], n, nullptr, nullptr, 0);
    while (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

void MenuFill(double l, double t, double r, double b, double radius, Rgb c, double alpha = 1.0) {
    FillShape(l - 1, t - 1, r + 1, b + 1,
        [=](double px, double py) { return SdRoundRect(px, py, l, t, r, b, radius); }, Solid(c), alpha);
}
void MenuFill(const RECT& r, double radius, Rgb c) { MenuFill(r.left, r.top, r.right, r.bottom, radius, c); }
void MenuBox(const RECT& r, double radius, Rgb border, Rgb fill) {
    MenuFill(r, radius, border);
    MenuFill(r.left + 1.0, r.top + 1.0, r.right - 1.0, r.bottom - 1.0, radius - 1.0, fill);
}
void MenuStroke(double ax, double ay, double bx, double by, double width, Rgb c) {
    FillShape(std::min(ax, bx) - width, std::min(ay, by) - width, std::max(ax, bx) + width, std::max(ay, by) + width,
        [=](double px, double py) { return SdSegment(px, py, ax, ay, bx, by, width / 2.0); }, Solid(c));
}
void MenuChevron(double cx, double cy, bool up, Rgb c) {
    const double d = up ? -2.5 : 2.5;
    MenuStroke(cx - 5, cy - d, cx, cy + d, 2.0, c);
    MenuStroke(cx, cy + d, cx + 5, cy - d, 2.0, c);
}
void MenuTick(double x, double y, double size, Rgb c) {
    MenuStroke(x, y + 0.52 * size, x + 0.38 * size, y + 0.88 * size, 2.2, c);
    MenuStroke(x + 0.38 * size, y + 0.88 * size, x + size, y + 0.12 * size, 2.2, c);
}
void MenuLabel(HDC dc, const wchar_t* text, RECT r) {
    const int previous = SetTextCharacterExtra(dc, 1);
    DrawTextIn(dc, g_fonts.menuSmall, Ref(kMenuMuted), MenuUpper(text).c_str(), r, DT_LEFT | DT_END_ELLIPSIS);
    SetTextCharacterExtra(dc, previous);
}

void RenderMenu(const TelemetrySnapshot& snapshot) {
    constexpr int W = kOpacityMenuWidth, H = kOpacityMenuHeight;
    if (!CreateCanvas(g_menuCanvas, W, H)) return;
    TargetScope scope(g_menuCanvas.pixels, W, H);
    HDC dc = g_menuCanvas.dc;
    std::fill(g_menuCanvas.pixels, g_menuCanvas.pixels + static_cast<size_t>(W) * H, Pack(kMenuGround));

    MenuFill(0, 0, W, 1, 0, kMenuLine);
    MenuFill(0, H - 1, W, H, 0, kMenuLine);
    MenuFill(0, 0, 1, H, 0, kMenuLine);
    MenuFill(W - 1, 0, W, H, 0, kMenuLine);
    MenuFill(kMenuPad, 22, kMenuPad + 8, 50, 2, kMenuYellow);
    MenuFill(0, kMenuHeaderHeight - 1, W, kMenuHeaderHeight, 0, kMenuLine);
    const RECT badge = MenuBadgeRect();
    MenuBox(badge, 6, kMenuYellow, kMenuGround);
    const RECT close = MenuCloseRect();
    if (g_menuHot == kHitClose) MenuFill(close, 8, kMenuHover);
    {
        const double cx = (close.left + close.right) / 2.0, cy = (close.top + close.bottom) / 2.0;
        MenuStroke(cx - 7, cy - 7, cx + 7, cy + 7, 2.0, kMenuText);
        MenuStroke(cx + 7, cy - 7, cx - 7, cy + 7, 2.0, kMenuText);
    }

    const RECT slider = MenuSliderRect();
    const double trackL = slider.left + 10.0, trackR = slider.right - 10.0;
    const double trackY = (slider.top + slider.bottom) / 2.0;
    const double thumbX = trackL + (trackR - trackL) * g_transparency / static_cast<double>(kMaxTransparency);
    MenuFill(trackL - 3, trackY - 3, trackR + 3, trackY + 3, 3, kMenuBorder);
    MenuFill(trackL - 3, trackY - 3, thumbX + 3, trackY + 3, 3, kMenuYellow);
    const double thumbR = g_menuSliding || g_menuHot == kHitSlider ? 10.5 : 9.0;
    FillShape(thumbX - thumbR - 1, trackY - thumbR - 1, thumbX + thumbR + 1, trackY + thumbR + 1,
        [=](double px, double py) { return SdCircle(px, py, thumbX, trackY, thumbR); }, Solid(kMenuYellow));
    FillShape(thumbX - 4, trackY - 4, thumbX + 4, trackY + 4,
        [=](double px, double py) { return SdCircle(px, py, thumbX, trackY, 3.0); }, Solid(kMenuInk));

    for (int f = 0; f < kFieldCount; ++f) {
        const RECT box = MenuFieldRect(f);
        const bool open = g_menuOpen == f;
        MenuBox(box, 10, open || g_menuHot == kHitField + f ? kMenuYellow : kMenuBorder, kMenuField);
        MenuChevron(box.right - 22, (box.top + box.bottom) / 2.0, open, kMenuYellow);
    }

    for (int c = 0; c < kCheckCount; ++c) {
        const RECT row = MenuCheckRect(c);
        const int top = (row.top + row.bottom) / 2 - 10;
        const RECT box{row.left, top, row.left + 20, top + 20};
        if (*MenuCheckFlag(c)) {
            MenuFill(box, 4, g_menuHot == kHitCheck + c ? kMenuYellowHot : kMenuYellow);
            MenuTick(box.left + 4.0, box.top + 4.0, 12.0, kMenuInk);
        } else {
            MenuBox(box, 4, g_menuHot == kHitCheck + c ? kMenuYellow : kMenuMuted, kMenuField);
        }
    }

    constexpr int tileTop = 420, tileBottom = 516, tileGap = 8;
    constexpr int tileW = (kMenuColumnWidth - 2 * tileGap) / 3;
    for (int k = 0; k < 3; ++k) {
        const int l = kMenuRightX + k * (tileW + tileGap);
        MenuBox(RECT{l, tileTop, l + tileW, tileBottom}, 10, kMenuLine, kMenuField);
    }
    const double ringX = kMenuRightX + tileW / 2.0, ringY = tileTop + 38.0;
    FillShape(ringX - 26, ringY - 26, ringX + 26, ringY + 26,
        [=](double px, double py) { return std::abs(SdCircle(px, py, ringX, ringY, 21.0)) - 2.5; }, Solid(kMenuYellow));

    MenuFill(0, kMenuFooterTop, W, kMenuFooterTop + 1, 0, kMenuLine);
    const RECT done = MenuDoneRect();
    MenuFill(done, 10, g_menuHot == kHitDone ? kMenuYellowHot : kMenuYellow);
    GdiFlush();

    DrawTextIn(dc, g_fonts.menuTitle, Ref(kMenuText), MenuUpper(g_txt->settingsTitle).c_str(),
        RECT{kMenuPad + 22, 14, badge.left - 12, 38}, DT_LEFT | DT_END_ELLIPSIS);
    DrawTextIn(dc, g_fonts.menuHint, Ref(kMenuMuted), kVersionTitle, RECT{kMenuPad + 22, 38, badge.left - 12, 58}, DT_LEFT | DT_END_ELLIPSIS);
    DrawTextIn(dc, g_fonts.menuSmall, Ref(kMenuYellow), L"CTRL+F12", badge, DT_CENTER);

    MenuLabel(dc, g_txt->transparencyTitle, RECT{kMenuPad, 88, kMenuPad + kMenuColumnWidth - 80, 112});
    wchar_t amount[16]{};
    _snwprintf_s(amount, _countof(amount), _TRUNCATE, L"%d %%", g_transparency);
    DrawTextIn(dc, g_fonts.menuTitle, Ref(kMenuYellow), amount, RECT{kMenuPad + kMenuColumnWidth - 80, 86, kMenuPad + kMenuColumnWidth, 114}, DT_RIGHT);

    for (int f = 0; f < kFieldCount; ++f) {
        const RECT box = MenuFieldRect(f);
        MenuLabel(dc, MenuFieldLabel(f), RECT{box.left, box.top - 26, box.right, box.top - 6});
        DrawTextIn(dc, g_fonts.menuLabel, Ref(kMenuText), MenuOptionText(f, MenuSelected(f)),
            RECT{box.left + 16, box.top, box.right - 40, box.bottom}, DT_LEFT | DT_END_ELLIPSIS);
    }

    MenuLabel(dc, g_txt->showTitle, RECT{kMenuRightX, 88, kMenuRightX + kMenuColumnWidth, 112});
    MenuLabel(dc, g_txt->separateTitle, RECT{kMenuRightX, 262, kMenuRightX + kMenuColumnWidth, 286});
    MenuLabel(dc, g_txt->preview, RECT{kMenuRightX, 392, kMenuRightX + kMenuColumnWidth, 414});
    for (int c = 0; c < kCheckCount; ++c) {
        const RECT row = MenuCheckRect(c);
        DrawTextIn(dc, g_fonts.menuLabel, Ref(kMenuText), MenuCheckText(c), RECT{row.left + 32, row.top, row.right, row.bottom},
            DT_LEFT | DT_END_ELLIPSIS);
    }

    wchar_t limitText[16] = L"--", speedText[16] = L"--", distanceText[16] = L"--";
    const long limit = snapshot.speedLimitMps ? std::lround(SpeedInUnits(static_cast<double>(*snapshot.speedLimitMps))) : 0;
    if (limit > 0) _snwprintf_s(limitText, _countof(limitText), _TRUNCATE, L"%ld", limit);
    if (g_running.load())
        _snwprintf_s(speedText, _countof(speedText), _TRUNCATE, L"%ld", std::lround(SpeedInUnits(std::abs(g_speedMps.load()))));
    const std::optional<float> distance = g_distanceMeters.load();
    if (distance.has_value() && g_routeMeters.load().has_value())
        _snwprintf_s(distanceText, _countof(distanceText), _TRUNCATE, L"%.0f", DistanceInUnits(*distance));
    const int ix = static_cast<int>(ringX), iy = static_cast<int>(ringY);
    DrawTextIn(dc, limit >= 100 ? g_fonts.limitWide : g_fonts.limit, Ref(kMenuText), limitText, RECT{ix - 20, iy - 13, ix + 20, iy + 14}, DT_CENTER);
    const wchar_t* values[3] = {nullptr, speedText, distanceText};
    const wchar_t* unitTexts[3] = {SpeedUnitText(), SpeedUnitText(), DistanceUnitText()};
    for (int k = 0; k < 3; ++k) {
        const int l = kMenuRightX + k * (tileW + tileGap);
        if (values[k])
            DrawTextIn(dc, g_fonts.menuBig, Ref(k == 1 ? kMenuYellow : kMenuText), values[k], RECT{l, tileTop + 14, l + tileW, tileTop + 62}, DT_CENTER);
        DrawTextIn(dc, g_fonts.menuHint, Ref(kMenuMuted), unitTexts[k], RECT{l, tileTop + 66, l + tileW, tileTop + 88}, DT_CENTER);
    }

    DrawTextIn(dc, g_fonts.menuHint, Ref(kMenuMuted), g_txt->moveHint, RECT{kMenuPad, kMenuFooterTop + 14, done.left - 16, kMenuFooterTop + 58},
        DT_LEFT | DT_END_ELLIPSIS);
    {
        const int previous = SetTextCharacterExtra(dc, 1);
        DrawTextIn(dc, g_fonts.menuValue, Ref(kMenuInk), MenuUpper(g_txt->done).c_str(), done, DT_CENTER);
        SetTextCharacterExtra(dc, previous);
    }

    if (g_menuOpen >= 0) {
        GdiFlush();
        const RECT list = MenuListRect(g_menuOpen);
        FillShape(list.left - 14, list.top - 8, list.right + 14, list.bottom + 22,
            [=](double px, double py) { return SdRoundRect(px, py, list.left, list.top + 4, list.right, list.bottom + 4, 10); },
            Solid(kMenuInk), 0.6, 12.0);
        MenuBox(list, 10, kMenuYellow, kMenuField);
        const int selected = MenuSelected(g_menuOpen);
        for (int i = 0; i < MenuOptionCount(g_menuOpen); ++i) {
            const RECT o = MenuOptionRect(g_menuOpen, i);
            if (i == selected) {
                MenuFill(o, 7, kMenuYellow);
                MenuTick(o.right - 26.0, (o.top + o.bottom) / 2.0 - 6.0, 12.0, kMenuInk);
            } else if (g_menuHot == kHitOption + i) {
                MenuFill(o, 7, kMenuHover);
            }
        }
        GdiFlush();
        for (int i = 0; i < MenuOptionCount(g_menuOpen); ++i) {
            const RECT o = MenuOptionRect(g_menuOpen, i);
            DrawTextIn(dc, i == selected ? g_fonts.menuValue : g_fonts.menuLabel, Ref(i == selected ? kMenuInk : kMenuText),
                MenuOptionText(g_menuOpen, i), RECT{o.left + 12, o.top, o.right - 36, o.bottom}, DT_LEFT | DT_END_ELLIPSIS);
        }
    }
    GdiFlush();
}

void ApplyLanguage(int language) {
    g_language = std::clamp(language, 0, kLanguageCount - 1);
    g_txt = &kTexts[g_language];
    if (g_opacityMenu) {
        SetWindowTextW(g_opacityMenu, (std::wstring(kVersionTitle) + L" - " + g_txt->settingsTitle).c_str());
        InvalidateRect(g_opacityMenu, nullptr, FALSE);
    }
    g_panelBase.clear();
    g_routeBase.clear();
    PresentAll();
}

void MenuChoose(int field, int option) {
    if (field == kFieldTheme) {
        ApplyTheme(option == 1);
        SaveTheme();
    } else if (field == kFieldLanguage) {
        ApplyLanguage(option);
        SaveTheme();
    } else {
        g_useMph = option == 1;
        SaveUnits();
        g_panelBase.clear();
        g_routeBase.clear();
        PresentAll();
    }
}

void MenuSetTransparencyAt(HWND hwnd, int x) {
    const RECT slider = MenuSliderRect();
    const double trackL = slider.left + 10.0, trackR = slider.right - 10.0;
    const int value = std::clamp(static_cast<int>(std::lround((x - trackL) / (trackR - trackL) * kMaxTransparency)), 0, kMaxTransparency);
    if (value == g_transparency) return;
    g_transparency = value;
    ApplyWindowTransparency();
    InvalidateRect(hwnd, nullptr, FALSE);
}

void MenuEndSlide() {
    if (!g_menuSliding) return;
    g_menuSliding = false;
    SaveTransparency();
}

LRESULT CALLBACK OpacityMenuProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCHITTEST: {
        const LRESULT hit = DefWindowProcW(hwnd, msg, wParam, lParam);
        if (hit != HTCLIENT) return hit;
        POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(hwnd, &p);
        if (p.y < kMenuHeaderHeight && g_menuOpen < 0 && !InRect(MenuCloseRect(), p.x, p.y)) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
        if (g_menuSliding) MenuSetTransparencyAt(hwnd, x);
        if (!g_menuTracking) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            g_menuTracking = TrackMouseEvent(&track) != FALSE;
        }
        const int hot = g_menuSliding ? kHitSlider : MenuHitTest(x, y);
        if (hot != g_menuHot) {
            g_menuHot = hot;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        g_menuTracking = false;
        if (g_menuHot != kHitNone && !g_menuSliding) {
            g_menuHot = kHitNone;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN: {
        const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
        const int hit = MenuHitTest(x, y);
        if (g_menuOpen >= 0) {
            const int open = g_menuOpen;
            if (hit == kHitList) return 0;
            g_menuOpen = -1;
            if (hit >= kHitOption) MenuChoose(open, hit - kHitOption);
            else if (hit >= kHitField && hit < kHitField + kFieldCount && hit - kHitField != open) g_menuOpen = hit - kHitField;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (hit == kHitClose || hit == kHitDone) {
            ShowWindow(hwnd, SW_HIDE);
        } else if (hit == kHitSlider) {
            g_menuSliding = true;
            SetCapture(hwnd);
            MenuSetTransparencyAt(hwnd, x);
        } else if (hit >= kHitField && hit < kHitField + kFieldCount) {
            g_menuOpen = hit - kHitField;
        } else if (hit >= kHitCheck && hit < kHitCheck + kCheckCount) {
            bool* flag = MenuCheckFlag(hit - kHitCheck);
            *flag = !*flag;
            SaveLayout();
            ApplyLayout();
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONUP:
        if (g_menuSliding) {
            ReleaseCapture();
            MenuEndSlide();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_CAPTURECHANGED:
        MenuEndSlide();
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            if (g_menuOpen >= 0) g_menuOpen = -1;
            else ShowWindow(hwnd, SW_HIDE);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && g_menuOpen >= 0) {
            g_menuOpen = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        RenderMenu(g_telemetry.Read());
        if (g_menuCanvas.dc) BitBlt(dc, 0, 0, kOpacityMenuWidth, kOpacityMenuHeight, g_menuCanvas.dc, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    case WM_DESTROY:
        DestroyCanvas(g_menuCanvas);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ToggleOpacityMenu() {
    if (!g_opacityMenu) return;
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
    g_menuOpen = -1;
    g_menuHot = kHitNone;
    SetWindowPos(g_opacityMenu, HWND_TOPMOST, x, y, kOpacityMenuWidth, kOpacityMenuHeight, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    ShowWindow(g_opacityMenu, SW_SHOWNOACTIVATE);
    InvalidateRect(g_opacityMenu, nullptr, FALSE);
}

LRESULT CALLBACK CardProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCHITTEST:
        return g_dragMode ? HTCAPTION : HTTRANSPARENT;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        int failures = 0;
        if (!RegisterHotKey(hwnd, kMoveHotkeyId, MOD_CONTROL | MOD_NOREPEAT, VK_F11)) failures |= kHotkeyMoveFailed;
        if (!RegisterHotKey(hwnd, kOpacityHotkeyId, MOD_CONTROL | MOD_NOREPEAT, VK_F12)) failures |= kHotkeyOpacityFailed;
        g_hotkeyFailures = failures;
        if (failures) g_hotkeyWarningPending = true;
        SetTimer(hwnd, kTimerId, 250, nullptr);
        SetTimer(hwnd, kGMeterTimerId, kGMeterIntervalMs, nullptr);
        return 0;
    }
    case WM_HOTKEY:
        if (wParam == kMoveHotkeyId) {
            g_dragMode = !g_dragMode;
            SetWindowMovable(g_dragMode);
        } else if (wParam == kOpacityHotkeyId) {
            ToggleOpacityMenu();
        }
        return 0;
    case WM_NCHITTEST:
        return g_dragMode ? HTCAPTION : HTTRANSPARENT;
    case WM_TIMER:
        if (wParam == kGlowTimerId) {
            OnGlowTimer(hwnd);
            return 0;
        }
        if (wParam == kGMeterTimerId) {
            if (!g_overlayVisible && !g_dragMode) return 0;
            UpdateGMeter(g_telemetry.Read());
            if (!g_showGMeter) return 0;
            if (!g_glowTimerRunning) PresentAll(false, g_gmeterSeparate);
            return 0;
        }
        RefreshOverlayState();
        if (!g_glowTimerRunning && !GlowSettled()) StartGlowAnimation(hwnd);
        PresentAll();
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
        g_glowTimerRunning = false;
        UnregisterHotKey(hwnd, kMoveHotkeyId);
        UnregisterHotKey(hwnd, kOpacityHotkeyId);
        if (g_dragMode) SaveAllPositions();
        g_window = nullptr;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void WindowMain() {
    LoadSettings();
    CreateFonts();
    LoadPanelAssets();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = g_module;
    wc.lpfnWndProc = WindowProc;
    wc.lpszClassName = L"HaulETASimpleOverlayWindow01";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc)) {
        DestroyFonts();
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
    const std::wstring panelTitle = std::wstring(kVersionTitle) + L" - Kombinált panel";
    const std::wstring menuTitle = std::wstring(kVersionTitle) + L" - " + g_txt->settingsTitle;
    if (menuClassRegistered) {
        g_opacityMenu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            menuClass.lpszClassName, menuTitle.c_str(),
            WS_POPUP, CW_USEDEFAULT, CW_USEDEFAULT,
            kOpacityMenuWidth, kOpacityMenuHeight, nullptr, nullptr, g_module, nullptr);
        if (g_opacityMenu) {
            const DWORD roundCorners = 2;
            DwmSetWindowAttribute(g_opacityMenu, 33, &roundCorners, sizeof(roundCorners));
        }
    }

    constexpr DWORD kLayeredStyle = WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    if (cardClassRegistered) {
        const std::wstring gTitle = std::wstring(kVersionTitle) + L" - G-méter";
        const std::wstring routeTitle = std::wstring(kVersionTitle) + L" - Útvonal";
        g_gWindow = CreateWindowExW(kLayeredStyle, cardClass.lpszClassName, gTitle.c_str(), WS_POPUP,
            g_gPosition.x - kGlowMargin, g_gPosition.y - kGlowMargin, g_gSurface.windowWidth, g_gSurface.windowHeight,
            nullptr, nullptr, g_module, nullptr);
        g_routeWindow = CreateWindowExW(kLayeredStyle, cardClass.lpszClassName, routeTitle.c_str(), WS_POPUP,
            g_routePosition.x - kGlowMargin, g_routePosition.y - kGlowMargin, g_routeSurface.windowWidth, g_routeSurface.windowHeight,
            nullptr, nullptr, g_module, nullptr);
    }

    HWND window = CreateWindowExW(kLayeredStyle,
        wc.lpszClassName, panelTitle.c_str(), WS_POPUP, g_position.x - kGlowMargin, g_position.y - kGlowMargin,
        g_mainSurface.windowWidth, g_mainSurface.windowHeight,
        nullptr, nullptr, g_module, nullptr);
    if (window) {
        g_window = window;
        ApplyWindowTransparency();
        ShowWindow(window, SW_HIDE);
        RefreshOverlayState(true);
        MSG msg{};
        while (g_running.load() && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (HWND remaining = g_window.load()) DestroyWindow(remaining);
    }

    for (HWND* card : {&g_gWindow, &g_routeWindow}) {
        if (*card) DestroyWindow(*card);
        *card = nullptr;
    }
    if (g_opacityMenu) {
        DestroyWindow(g_opacityMenu);
        g_opacityMenu = nullptr;
    }
    if (menuClassRegistered) UnregisterClassW(menuClass.lpszClassName, g_module);
    if (cardClassRegistered) UnregisterClassW(cardClass.lpszClassName, g_module);
    UnregisterClassW(wc.lpszClassName, g_module);
    DestroyCanvas();
    CloseGameLog();
    DestroyFonts();
    g_panelBase.clear();
    g_routeBase.clear();
    g_overlayVisible = false;
    g_dragMode = false;
    g_glowLeft = 0.0;
    g_glowRight = 0.0;
    g_lightWhite = 0.0;
    g_lightBlue = 0.0;
    g_gmeter = GMeterState{};
}

void StopWindow() {
    g_running = false;
    if (HWND window = g_window.load()) PostMessageW(window, WM_CLOSE, 0, 0);
    if (g_windowThread.joinable()) g_windowThread.join();
}
}

bool Telemetry::Register(const ScsApi& api) {
    if (!api.registerForChannel || !api.registerForEvent) return false;
    bool registered = true;
    for (const ChannelRegistration& channel : kTelemetryChannels) {
        if (api.registerForChannel(channel.name, SCS_U32_NIL, channel.type, channel.flags,
                channel.callback, nullptr) != SCS_RESULT_ok) {
            registered = false;
            if (api.log) api.log(SCS_LOG_TYPE_warning, channel.failureMessage);
        }
    }
    const bool startedRegistered = api.registerForEvent(SCS_TELEMETRY_EVENT_started, StoreDrivingState, nullptr) == SCS_RESULT_ok;
    const bool pausedRegistered = api.registerForEvent(SCS_TELEMETRY_EVENT_paused, StoreDrivingState, nullptr) == SCS_RESULT_ok;
    if (!startedRegistered || !pausedRegistered) {
        registered = false;
        if (api.log)
            api.log(SCS_LOG_TYPE_warning, "HaulETA: driving-state events are unavailable; the overlay will remain hidden until gameplay starts.");
    }
    return registered;
}

TelemetrySnapshot Telemetry::Read() const {
    std::lock_guard<std::mutex> lock(g_telemetryState.mutex);
    return g_telemetryState.snapshot;
}

bool Telemetry::DriverActive() const {
    return g_telemetryState.driverActive.load();
}

void Telemetry::Reset() {
    {
        std::lock_guard<std::mutex> lock(g_telemetryState.mutex);
        g_telemetryState.snapshot = TelemetrySnapshot{};
    }
    g_telemetryState.driverActive = false;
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
    auto warn = [](const char* message) { if (g_log) g_log(SCS_LOG_TYPE_warning, message); };

    g_telemetry.Register({p->register_for_channel, p->register_for_event, p->common.log});

    const auto configurationResult = p->register_for_event(SCS_TELEMETRY_EVENT_configuration, OnTelemetryEvent, nullptr);
    if (configurationResult != SCS_RESULT_ok)
        warn("HaulETA: truck configuration is unavailable; the fuel gauge may not show a level.");

    const ChannelRegistration channels[] = {
        {SCS_TELEMETRY_TRUCK_CHANNEL_navigation_distance, SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value,
            StoreDistance, "HaulETA: GPS route distance channel is unavailable."},
        {SCS_TELEMETRY_TRUCK_CHANNEL_speed, SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_none,
            StoreSpeed, "HaulETA: truck speed channel is unavailable; trip timing starts when route movement is observed."},
        {SCS_TELEMETRY_TRUCK_CHANNEL_navigation_time, SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value,
            StoreNavigationTime, "HaulETA: navigation time channel is unavailable."},
        {SCS_TELEMETRY_CHANNEL_local_scale, SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value,
            StoreLocalScale, "HaulETA: local time scale channel is unavailable."},
        {SCS_TELEMETRY_TRUCK_CHANNEL_fuel, SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value,
            StoreFuel, "HaulETA: fuel amount channel is unavailable."},
        {SCS_TELEMETRY_CHANNEL_next_rest_stop, SCS_VALUE_TYPE_s32, SCS_TELEMETRY_CHANNEL_FLAG_no_value,
            StoreRestStop, "HaulETA: rest-state channel is unavailable; the fatigue figure will show only its outline."},
        {SCS_TELEMETRY_CHANNEL_game_time, SCS_VALUE_TYPE_u32, SCS_TELEMETRY_CHANNEL_FLAG_no_value,
            StoreGameTime, "HaulETA: in-game clock color channel is unavailable; the clock will stay blue."},
    };
    for (const auto& channel : channels) {
        if (p->register_for_channel(channel.name, SCS_U32_NIL, channel.type, channel.flags,
                channel.callback, nullptr) != SCS_RESULT_ok)
            warn(channel.failureMessage);
    }
    static int rightSide = 1;
    if (p->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_light_lblinker, SCS_U32_NIL, SCS_VALUE_TYPE_bool,
            SCS_TELEMETRY_CHANNEL_FLAG_none, StoreBlinker, nullptr) != SCS_RESULT_ok ||
        p->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_light_rblinker, SCS_U32_NIL, SCS_VALUE_TYPE_bool,
            SCS_TELEMETRY_CHANNEL_FLAG_none, StoreBlinker, &rightSide) != SCS_RESULT_ok)
        warn("HaulETA: blinker lamp channels are unavailable; the panel edge will not light up with the indicators.");
    if (p->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_light_parking, SCS_U32_NIL, SCS_VALUE_TYPE_bool,
            SCS_TELEMETRY_CHANNEL_FLAG_none, StoreLamp, &g_parkingLights) != SCS_RESULT_ok ||
        p->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_light_low_beam, SCS_U32_NIL, SCS_VALUE_TYPE_bool,
            SCS_TELEMETRY_CHANNEL_FLAG_none, StoreLamp, &g_lowBeam) != SCS_RESULT_ok ||
        p->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_light_high_beam, SCS_U32_NIL, SCS_VALUE_TYPE_bool,
            SCS_TELEMETRY_CHANNEL_FLAG_none, StoreLamp, &g_highBeam) != SCS_RESULT_ok)
        warn("HaulETA: head lamp channels are unavailable; the frame will not light up with the headlights.");

    g_running = true;
    if (!g_windowThread.joinable()) g_windowThread = std::thread(WindowMain);
    return SCS_RESULT_ok;
}

extern "C" __declspec(dllexport) SCSAPI_VOID scs_telemetry_shutdown(void) {
    StopWindow();
    g_log = nullptr;
    g_distanceMeters = std::nullopt;
    g_routeMeters = std::nullopt;
    g_navigationTimeSeconds = std::nullopt;
    g_localScale = std::nullopt;
    g_fuelLiters = std::nullopt;
    g_restStopMinutes = std::nullopt;
    g_restStopMaxMinutes = 0;
    g_fuelCapacityLiters = 0.0f;
    g_gameTimeMinutes = std::nullopt;
    g_onFoot = false;
    g_tripStarted = false;
    g_tripCompleted = false;
    g_hotkeyFailures = 0;
    g_hotkeyWarningPending = false;
    g_leftBlinkerLit = false;
    g_rightBlinkerLit = false;
    g_parkingLights = false;
    g_lowBeam = false;
    g_highBeam = false;
    g_telemetry.Reset();
    std::lock_guard<std::mutex> lock(g_jobMutex);
    g_job = JobInfo{};
}
