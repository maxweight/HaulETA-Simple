#include "TestFixtures.h"

namespace {

class TemporaryIniFile {
public:
    explicit TemporaryIniFile(const wchar_t* name) : file(name) {}

    const std::wstring& Path() const { return file.Path(); }
    const wchar_t* Text() const { return file.Text(); }

    void Write(const wchar_t* section, const wchar_t* key, const wchar_t* value) const {
        REQUIRE(WritePrivateProfileStringW(section, key, value, Text()) != FALSE);
    }

    SettingsStore Store() const { return SettingsStore(Path()); }

private:
    TemporaryFile file;
};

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
    ini.Write(L"layout", L"show_gmeter", L"0");

    const SettingsState settings = ini.Store().Load();

    CHECK_FALSE(settings.showGMeter);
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
