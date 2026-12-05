#pragma once

#include <cstddef>
#include <string>
#include <utility>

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

enum class GMeterDisplayMode { Classic, Compact, Detailed };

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

constexpr double kGravity = 9.80665;

constexpr double SpeedInUnits(double metresPerSecond, bool useMph) { return metresPerSecond * (useMph ? 2.2369362921 : 3.6); }
const wchar_t* SpeedUnitText(const UiText* text, bool useMph);
constexpr double AccelerationInUnits(double g, AccelerationUnit unit) {
    return unit == AccelerationUnit::MetersPerSecondSquared ? g * kGravity : g;
}
void FormatAccelerationValue(wchar_t* buffer, std::size_t count, double g, AccelerationUnit unit);
void FormatSignedAccelerationValue(wchar_t* buffer, std::size_t count, double g, AccelerationUnit unit);

constexpr int kMaxTransparency = 80;
constexpr int kDefaultTransparency = 4;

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

const Palette& PaletteFor(const SettingsState& settings);
int LanguageIndex(const SettingsState& settings);
const UiText* TextFor(const SettingsState& settings);
bool GMeterCardShown(const SettingsState& settings);
