#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

#include "Settings.h"

namespace {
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
}

const wchar_t* SpeedUnitText(const UiText* text, bool useMph) { return useMph ? text->mph : text->kmh; }
void FormatAccelerationValue(wchar_t* buffer, std::size_t count, double g, AccelerationUnit unit) {
    _snwprintf_s(buffer, count, _TRUNCATE, L"%.2f", AccelerationInUnits(g, unit));
}
void FormatSignedAccelerationValue(wchar_t* buffer, std::size_t count, double g, AccelerationUnit unit) {
    const double value = AccelerationInUnits(g, unit);
    wchar_t digits[16]{};
    _snwprintf_s(digits, _countof(digits), _TRUNCATE, L"%.2f", std::abs(value));
    if (wcscmp(digits, L"0.00") == 0) {
        _snwprintf_s(buffer, count, _TRUNCATE, L"0.00");
        return;
    }
    _snwprintf_s(buffer, count, _TRUNCATE, L"%c%ls", value < 0.0 ? L'-' : L'+', digits);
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
