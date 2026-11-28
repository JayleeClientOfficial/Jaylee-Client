#include "configSystem.h"
#include "buttonsLogic.h"
#include "aeroModule.h"
#include "strategyAutorun.h"
#include <windows.h>
#include <shlobj.h>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

namespace fs = std::filesystem;

namespace {

bool loadingSettings = false;

void LogConfigError(wchar_t const* message)
{
    OutputDebugStringW(L"Jaylee Client config: ");
    OutputDebugStringW(message);
    OutputDebugStringW(L"\n");
}

fs::path GetConfigPath()
{
    wchar_t appDataPath[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(
            nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appDataPath))
        || appDataPath[0] == L'\0') {
        LogConfigError(L"could not resolve the AppData folder");
        return {};
    }

    const fs::path configDirectory = fs::path(appDataPath) / L"Jaylee" / L"cfg";
    std::error_code error;
    fs::create_directories(configDirectory, error);
    if (error) {
        LogConfigError(L"could not create the config directory");
        return {};
    }
    return configDirectory / L"config.cfg";
}

bool ReadInteger(
    std::map<std::string, std::string> const& values,
    std::string const& key,
    int& value)
{
    const auto found = values.find(key);
    if (found == values.end()) {
        return false;
    }

    int parsedValue = 0;
    const char* const begin = found->second.data();
    const char* const end = begin + found->second.size();
    const auto result = std::from_chars(begin, end, parsedValue);
    if (result.ec != std::errc{} || result.ptr != end) {
        LogConfigError(L"ignored an invalid integer setting");
        return false;
    }

    value = parsedValue;
    return true;
}

bool ReadBoolean(
    std::map<std::string, std::string> const& values,
    std::string const& key,
    bool& value)
{
    int parsedValue = 0;
    if (!ReadInteger(values, key, parsedValue)) {
        return false;
    }
    if (parsedValue != 0 && parsedValue != 1) {
        LogConfigError(L"ignored an invalid boolean setting");
        return false;
    }

    value = parsedValue == 1;
    return true;
}

struct LoadingSettingsGuard {
    LoadingSettingsGuard()
    {
        loadingSettings = true;
    }

    ~LoadingSettingsGuard()
    {
        loadingSettings = false;
    }
};

}

void LoadSettingsFromConfig()
{
    const fs::path configPath = GetConfigPath();
    if (configPath.empty()) {
        return;
    }

    std::error_code error;
    const bool configExists = fs::exists(configPath, error);
    if (error) {
        LogConfigError(L"could not check whether the config file exists");
        return;
    }
    if (!configExists) {
        SaveSettingsToConfig();
        return;
    }

    std::ifstream input(configPath);
    if (!input.is_open()) {
        LogConfigError(L"could not open the config file for reading");
        return;
    }

    std::map<std::string, std::string> values;
    std::string line;
    while (std::getline(input, line)) {
        const size_t separator = line.find('=');
        if (separator == std::string::npos) {
            continue;
        }
        values[line.substr(0, separator)] = line.substr(separator + 1);
    }
    if (input.bad()) {
        LogConfigError(L"an error occurred while reading the config file");
        return;
    }

    int strategy = GetSelectedStrategy();
    int zapretStrategy = GetSelectedZapretStrategy();
    int selectedMenu = GetSelectedMenu();
    int theme = GetSavedTheme();
    bool trayRunning = IsTrayRunning();
    bool strategyAutostart = IsStrategyAutostartEnabled();
    bool autorun = IsAutorunEnabled();
    bool transparency = IsTransparencyEnabled();
    bool aero = IsAeroEnabled();

    if (ReadInteger(values, "Strategy", strategy)
        && (strategy < 0 || strategy > 18)) {
        LogConfigError(L"ignored an out-of-range strategy");
        strategy = GetSelectedStrategy();
    }
    if (ReadInteger(values, "ZapretStrategy", zapretStrategy)
        && (zapretStrategy < 0 || zapretStrategy > 3)) {
        LogConfigError(L"ignored an out-of-range zapret strategy");
        zapretStrategy = GetSelectedZapretStrategy();
    }
    if (ReadInteger(values, "SelectedMenu", selectedMenu)
        && selectedMenu != 0 && selectedMenu != 1) {
        LogConfigError(L"ignored an out-of-range menu selection");
        selectedMenu = GetSelectedMenu();
    }
    if (ReadInteger(values, "Theme", theme) && theme != 0 && theme != 1) {
        LogConfigError(L"ignored an out-of-range theme");
        theme = GetSavedTheme();
    }

    ReadBoolean(values, "TrayRunning", trayRunning);
    ReadBoolean(values, "StrategyAutostart", strategyAutostart);
    ReadBoolean(values, "Autorun", autorun);
    ReadBoolean(values, "Transparency", transparency);
    ReadBoolean(values, "Aero", aero);

    {
        LoadingSettingsGuard guard;
        SelectStrategy(strategy);
        SelectZapretStrategy(zapretStrategy);
        SetSelectedMenu(selectedMenu);
        SetSavedTheme(theme);
        SetTransparencyEnabled(transparency);
        SetAeroEnabled(aero);
        SetStrategyAutostartEnabled(strategyAutostart);

        if (IsTrayRunning() != trayRunning) {
            ToggleTray();
            if (IsTrayRunning() != trayRunning) {
                LogConfigError(L"could not restore the background mode");
            }
        }
        if (IsAutorunEnabled() != autorun) {
            ToggleAutorun();
            if (IsAutorunEnabled() != autorun) {
                LogConfigError(L"could not restore the startup shortcut");
            }
        }
    }

    SaveSettingsToConfig();
    if (IsStrategyAutostartEnabled()) {
        StartStrategyAutorunFromConfig();
    }
}

void SaveSettingsToConfig()
{
    if (loadingSettings) {
        return;
    }

    const fs::path configPath = GetConfigPath();
    if (configPath.empty()) {
        return;
    }

    std::ofstream output(configPath, std::ios::trunc);
    if (!output.is_open()) {
        LogConfigError(L"could not open the config file for writing");
        return;
    }

    output << "Strategy=" << GetSelectedStrategy() << '\n';
    output << "ZapretStrategy=" << GetSelectedZapretStrategy() << '\n';
    output << "SelectedMenu=" << GetSelectedMenu() << '\n';
    output << "TrayRunning=" << (IsTrayRunning() ? 1 : 0) << '\n';
    output << "StrategyAutostart=" << (IsStrategyAutostartEnabled() ? 1 : 0) << '\n';
    output << "Autorun=" << (IsAutorunEnabled() ? 1 : 0) << '\n';
    output << "Transparency=" << (IsTransparencyEnabled() ? 1 : 0) << '\n';
    output << "Aero=" << (IsAeroEnabled() ? 1 : 0) << '\n';
    output << "Theme=" << GetSavedTheme() << '\n';
    output.close();
    if (!output) {
        LogConfigError(L"could not write the config file");
    }
}

int g_savedTheme = 0;

int GetSavedTheme()
{
    return g_savedTheme;
}

void SetSavedTheme(int theme)
{
    if (theme == 0 || theme == 1) {
        g_savedTheme = theme;
        SaveSettingsToConfig();
    }
}
