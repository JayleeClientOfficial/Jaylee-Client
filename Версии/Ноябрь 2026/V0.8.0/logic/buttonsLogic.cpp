#ifdef JEECLIENT_SLINT_UI
#include "buttonsLogic.h"
#include "settingsWindow.h"
#include "aeroModule.h"
#include "windowsTheme.h"
#include "hiddenWinwsStarter.h"
#include "configSystem.h"

#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <cwctype>
#include <fstream>
#include <string>

void ShowListsWindowFromLogic();
void RefreshListsWindowThemeFromLogic();
void ShowAboutOverlayFromLogic();

namespace {
slint::ComponentWeakHandle<SettingsWindow> settingsWindowWeak;
bool transparencyEnabled = false;
int selectedMainStrategy = 0;
int selectedZapretStrategy = 0;
int selectedMenu = 0;
bool mainBypassRunning = false;
HANDLE mainWinwsProcess = nullptr;

bool IsWinwsExecutable(wchar_t const* executableName)
{
    return CompareStringOrdinal(executableName, -1, L"winws.exe", -1, TRUE) == CSTR_EQUAL
        || CompareStringOrdinal(executableName, -1, L"winws2.exe", -1, TRUE) == CSTR_EQUAL;
}

std::wstring FindProjectFile(std::wstring const& relativeDirectory, std::wstring const& fileName)
{
    auto findInDirectory = [&relativeDirectory, &fileName](std::wstring const& directory) {
        std::wstring candidate = directory;
        if (!candidate.empty() && candidate.back() != L'\\' && candidate.back() != L'/') {
            candidate += L'\\';
        }
        candidate += relativeDirectory + L"\\" + fileName;
        const DWORD attributes = GetFileAttributesW(candidate.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES
                && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0
            ? candidate
            : std::wstring{};
    };

    auto searchAncestors = [&findInDirectory](std::wstring directory) {
        for (int level = 0; level < 8 && !directory.empty(); ++level) {
            if (auto path = findInDirectory(directory); !path.empty()) {
                return path;
            }

            const size_t separator = directory.find_last_of(L"\\/");
            if (separator == std::wstring::npos) {
                break;
            }
            if (separator == 2 && directory.size() >= 3 && directory[1] == L':') {
                directory.resize(3);
                break;
            }
            directory.resize(separator);
        }
        return std::wstring{};
    };

    wchar_t buffer[MAX_PATH] = {};
    const DWORD modulePathLength = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (modulePathLength > 0 && modulePathLength < MAX_PATH) {
        std::wstring modulePath(buffer, modulePathLength);
        const size_t separator = modulePath.find_last_of(L"\\/");
        if (separator != std::wstring::npos) {
            if (auto path = searchAncestors(modulePath.substr(0, separator)); !path.empty()) {
                return path;
            }
        }
    }

    const DWORD currentDirectoryLength = GetCurrentDirectoryW(MAX_PATH, buffer);
    if (currentDirectoryLength > 0 && currentDirectoryLength < MAX_PATH) {
        return searchAncestors(std::wstring(buffer, currentDirectoryLength));
    }
    return {};
}

bool HasRunningWinwsProcess()
{
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return false;
    }

    PROCESSENTRY32W process{};
    process.dwSize = sizeof(process);
    bool found = false;
    if (Process32FirstW(snapshot, &process)) {
        do {
            if (IsWinwsExecutable(process.szExeFile)) {
                found = true;
                break;
            }
        } while (Process32NextW(snapshot, &process));
    }
    CloseHandle(snapshot);
    return found;
}

bool StopWinwsProcesses()
{
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        MessageBoxW(nullptr, L"Не удалось проверить запущенные процессы zapret.", L"Ошибка остановки", MB_OK | MB_ICONERROR);
        return false;
    }

    PROCESSENTRY32W process{};
    process.dwSize = sizeof(process);
    bool stopped = true;
    if (Process32FirstW(snapshot, &process)) {
        do {
            if (!IsWinwsExecutable(process.szExeFile)) {
                continue;
            }
            HANDLE processHandle = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, process.th32ProcessID);
            if (!processHandle) {
                stopped = false;
                continue;
            }
            if (!TerminateProcess(processHandle, 0)) {
                const DWORD error = GetLastError();
                if (error != ERROR_ACCESS_DENIED || WaitForSingleObject(processHandle, 0) != WAIT_OBJECT_0) {
                    stopped = false;
                }
            } else if (WaitForSingleObject(processHandle, 2000) != WAIT_OBJECT_0) {
                stopped = false;
            }
            CloseHandle(processHandle);
        } while (Process32NextW(snapshot, &process));
    }
    CloseHandle(snapshot);

    if (!stopped) {
        const std::wstring parameters = L"/d /c taskkill.exe /IM winws.exe /IM winws2.exe /F";
        SHELLEXECUTEINFOW stopInfo{};
        stopInfo.cbSize = sizeof(stopInfo);
        stopInfo.fMask = SEE_MASK_NOCLOSEPROCESS;
        stopInfo.lpVerb = L"runas";
        stopInfo.lpFile = L"cmd.exe";
        stopInfo.lpParameters = parameters.c_str();
        stopInfo.nShow = SW_HIDE;
        if (!ShellExecuteExW(&stopInfo)) {
            if (GetLastError() != ERROR_CANCELLED) {
                MessageBoxW(nullptr, L"Не удалось остановить winws.exe. Попробуйте запустить приложение от имени администратора.", L"Ошибка остановки", MB_OK | MB_ICONERROR);
            }
            return false;
        }
        if (stopInfo.hProcess) {
            const DWORD waitResult = WaitForSingleObject(stopInfo.hProcess, 5000);
            DWORD exitCode = 1;
            const bool commandSucceeded = waitResult == WAIT_OBJECT_0
                && GetExitCodeProcess(stopInfo.hProcess, &exitCode)
                && exitCode == 0;
            CloseHandle(stopInfo.hProcess);
            if (!commandSucceeded) {
                MessageBoxW(nullptr, L"Команда остановки winws.exe завершилась с ошибкой.", L"Ошибка остановки", MB_OK | MB_ICONERROR);
                return false;
            }
        }
    }
    return !HasRunningWinwsProcess();
}

bool SetWindowTransparency(HWND hwnd, bool enabled)
{
    if (!hwnd) {
        return false;
    }

    SetLastError(ERROR_SUCCESS);
    LONG_PTR extendedStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (extendedStyle == 0 && GetLastError() != ERROR_SUCCESS) {
        return false;
    }

    if (!enabled && (extendedStyle & WS_EX_LAYERED) == 0) {
        return true;
    }

    if (enabled && (extendedStyle & WS_EX_LAYERED) == 0) {
        SetLastError(ERROR_SUCCESS);
        if (SetWindowLongPtrW(hwnd, GWL_EXSTYLE, extendedStyle | WS_EX_LAYERED) == 0
            && GetLastError() != ERROR_SUCCESS) {
            return false;
        }
    }

    if (!SetLayeredWindowAttributes(hwnd, 0, enabled ? 230 : 255, LWA_ALPHA)) {
        return false;
    }

    return SetWindowPos(
        hwnd,
        nullptr,
        0,
        0,
        0,
        0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED) != FALSE;
}

template<typename Component>
bool ApplyWindowTransparency(Component const& component, bool enabled)
{
    return SetWindowTransparency(component.window().win32_hwnd(), enabled);
}

}

void OpenServiceBatchFromLogic()
{
    const std::wstring batchPath = FindProjectFile(L"zapret", L"service.bat");
    if (batchPath.empty()) {
        MessageBoxW(
            nullptr,
            L"Не удалось найти файл zapret\\service.bat рядом с приложением или в папке проекта.",
            L"Файл не найден",
            MB_OK | MB_ICONERROR);
        return;
    }

    const size_t separator = batchPath.find_last_of(L"\\/");
    const std::wstring workingDirectory = separator == std::wstring::npos
        ? std::wstring{}
        : batchPath.substr(0, separator);
    const HINSTANCE result = ShellExecuteW(
        nullptr,
        L"open",
        batchPath.c_str(),
        nullptr,
        workingDirectory.empty() ? nullptr : workingDirectory.c_str(),
        SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        MessageBoxW(
            nullptr,
            L"Не удалось запустить zapret\\service.bat.",
            L"Ошибка запуска",
            MB_OK | MB_ICONERROR);
    }
}

void OpenAdminCommandFromLogic()
{
    const std::wstring commandPath = FindProjectFile(
        L"zapretWinBundle\\zapret-winws",
        L"_CMD_ADMIN.cmd");
    if (commandPath.empty()) {
        MessageBoxW(
            nullptr,
            L"Не удалось найти zapretWinBundle\\zapret-winws\\_CMD_ADMIN.cmd рядом с приложением или в папке проекта.",
            L"Файл не найден",
            MB_OK | MB_ICONERROR);
        return;
    }

    const size_t separator = commandPath.find_last_of(L"\\/");
    const std::wstring workingDirectory = separator == std::wstring::npos
        ? std::wstring{}
        : commandPath.substr(0, separator);
    SHELLEXECUTEINFOW launchInfo{};
    launchInfo.cbSize = sizeof(launchInfo);
    launchInfo.fMask = SEE_MASK_NOCLOSEPROCESS;
    launchInfo.lpVerb = L"runas";
    launchInfo.lpFile = commandPath.c_str();
    launchInfo.lpDirectory = workingDirectory.empty() ? nullptr : workingDirectory.c_str();
    launchInfo.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&launchInfo)) {
        if (GetLastError() != ERROR_CANCELLED) {
            MessageBoxW(
                nullptr,
                L"Не удалось открыть _CMD_ADMIN.cmd от имени администратора.",
                L"Ошибка запуска",
                MB_OK | MB_ICONERROR);
        }
        return;
    }
    if (launchInfo.hProcess) {
        CloseHandle(launchInfo.hProcess);
    }
}

void OpenBlockcheckFromLogic()
{
    const std::wstring blockcheckPath = FindProjectFile(
        L"zapretWinBundle\\blockcheck",
        L"blockcheck.cmd");
    if (blockcheckPath.empty()) {
        MessageBoxW(
            nullptr,
            L"Не удалось найти zapretWinBundle\\blockcheck\\blockcheck.cmd рядом с приложением или в папке проекта.",
            L"Файл не найден",
            MB_OK | MB_ICONERROR);
        return;
    }

    const size_t separator = blockcheckPath.find_last_of(L"\\/");
    const std::wstring workingDirectory = separator == std::wstring::npos
        ? std::wstring{}
        : blockcheckPath.substr(0, separator);
    const HINSTANCE result = ShellExecuteW(
        nullptr,
        L"open",
        blockcheckPath.c_str(),
        nullptr,
        workingDirectory.empty() ? nullptr : workingDirectory.c_str(),
        SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        MessageBoxW(
            nullptr,
            L"Не удалось запустить blockcheck.cmd.",
            L"Ошибка запуска",
            MB_OK | MB_ICONERROR);
    }
}

void OpenDomainListFromLogic(std::wstring const& fileName)
{
    const std::wstring listPath = FindProjectFile(L"zapret\\lists", fileName);
    if (listPath.empty()) {
        MessageBoxW(
            nullptr,
            (L"Не удалось найти файл списка zapret\\lists\\" + fileName + L".").c_str(),
            L"Файл не найден",
            MB_OK | MB_ICONERROR);
        return;
    }

    const std::wstring parameters = L"\"" + listPath + L"\"";
    const HINSTANCE result = ShellExecuteW(
        nullptr,
        L"open",
        L"notepad.exe",
        parameters.c_str(),
        nullptr,
        SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        MessageBoxW(
            nullptr,
            L"Не удалось открыть список в Блокноте.",
            L"Ошибка открытия файла",
            MB_OK | MB_ICONERROR);
    }
}

std::wstring GetMainStrategyBatchPath(int strategy)
{
    std::wstring batchPath;
    if (strategy >= 1 && strategy <= 3) {
        static const wchar_t* const presetFiles[] = {
            L"preset1_example.cmd",
            L"preset2_example.cmd",
            L"preset2_wireguard.cmd"
        };
        batchPath = FindProjectFile(L"zapret", presetFiles[strategy - 1]);
    }

    std::wstring batchName;
    if (strategy >= 1 && strategy <= 13) {
        batchName = strategy == 1
            ? L"general (ALT).bat"
            : L"general (ALT" + std::to_wstring(strategy) + L").bat";
    } else {
        switch (strategy) {
        case 14:
            batchName = L"general (FAKE TLS AUTO ALT2).bat";
            break;
        case 15:
            batchName = L"general (FAKE TLS AUTO ALT3).bat";
            break;
        case 16:
            batchName = L"general (FAKE TLS AUTO ALT).bat";
            break;
        case 17:
            batchName = L"general (EXP).bat";
            break;
        case 18:
            batchName = L"general.bat";
            break;
        default:
            return {};
        }
    }

    if (batchPath.empty()) {
        batchPath = FindProjectFile(L"zapret", batchName);
    }
    if (batchPath.empty()) {
        return {};
    }
    return batchPath;
}

void ReplaceCaseInsensitive(std::wstring& value, std::wstring const& search, std::wstring const& replacement)
{
    if (search.empty()) {
        return;
    }

    size_t position = 0;
    while (position + search.size() <= value.size()) {
        bool matches = true;
        for (size_t index = 0; index < search.size(); ++index) {
            if (std::towupper(value[position + index]) != std::towupper(search[index])) {
                matches = false;
                break;
            }
        }
        if (matches) {
            value.replace(position, search.size(), replacement);
            position += replacement.size();
        } else {
            ++position;
        }
    }
}

bool ExtractWinwsCommand(std::wstring const& batchPath, std::wstring& exePath, std::wstring& arguments)
{
    std::wifstream batch(batchPath);
    if (!batch) {
        return false;
    }

    std::wstring command;
    std::wstring line;
    while (std::getline(batch, line)) {
        if (!line.empty() && line.back() == L'\r') {
            line.pop_back();
        }

        const size_t lastNonWhitespace = line.find_last_not_of(L" \t");
        if (lastNonWhitespace != std::wstring::npos && line[lastNonWhitespace] == L'^') {
            line.resize(lastNonWhitespace);
            command += line;
        } else {
            command += line;
            command.push_back(L' ');
        }
    }

    size_t executablePosition = command.find(L"winws.exe");
    const size_t winws2Position = command.find(L"winws2.exe");
    std::wstring executableName = L"winws.exe";
    if (executablePosition == std::wstring::npos
        || (winws2Position != std::wstring::npos && winws2Position < executablePosition)) {
        executablePosition = winws2Position;
        executableName = L"winws2.exe";
    }
    if (executablePosition == std::wstring::npos) {
        return false;
    }

    const size_t openingQuote = command.rfind(L'"', executablePosition);
    const size_t closingQuote = openingQuote == std::wstring::npos
        ? std::wstring::npos
        : command.find(L'"', openingQuote + 1);
    if (openingQuote == std::wstring::npos || closingQuote == std::wstring::npos) {
        return false;
    }

    exePath = command.substr(openingQuote + 1, closingQuote - openingQuote - 1);
    arguments = command.substr(closingQuote + 1);

    const size_t separator = batchPath.find_last_of(L"\\/");
    const std::wstring batchDirectory = separator == std::wstring::npos
        ? std::wstring{}
        : batchPath.substr(0, separator + 1);
    const std::wstring binDirectory = batchDirectory + L"bin\\";
    const std::wstring listsDirectory = batchDirectory + L"lists\\";
    ReplaceCaseInsensitive(exePath, L"%BIN%", binDirectory);
    ReplaceCaseInsensitive(exePath, L"%~dp0", batchDirectory);
    ReplaceCaseInsensitive(exePath, L"%LISTS%", listsDirectory);
    ReplaceCaseInsensitive(arguments, L"%BIN%", binDirectory);
    ReplaceCaseInsensitive(arguments, L"%~dp0", batchDirectory);
    ReplaceCaseInsensitive(arguments, L"%LISTS%", listsDirectory);

    std::wstring gameFilterTcp = L"12";
    std::wstring gameFilterUdp = L"12";
    std::wifstream gameFilter(batchDirectory + L"utils\\game_filter.enabled");
    std::wstring gameMode;
    if (gameFilter >> gameMode) {
        if (!gameMode.empty() && gameMode.front() == 0xfeff) {
            gameMode.erase(gameMode.begin());
        }
        for (wchar_t& character : gameMode) {
            character = static_cast<wchar_t>(std::towlower(character));
        }
        if (gameMode == L"all" || gameMode == L"tcp") {
            gameFilterTcp = L"1024-65535";
        }
        if (gameMode == L"all" || gameMode == L"udp") {
            gameFilterUdp = L"1024-65535";
        }
    }
    ReplaceCaseInsensitive(arguments, L"%GameFilterTCP%", gameFilterTcp);
    ReplaceCaseInsensitive(arguments, L"%GameFilterUDP%", gameFilterUdp);

    const size_t firstArgument = arguments.find_first_not_of(L" \t\r\n");
    if (firstArgument == std::wstring::npos) {
        arguments.clear();
    } else {
        arguments.erase(0, firstArgument);
        const size_t lastArgument = arguments.find_last_not_of(L" \t\r\n");
        arguments.resize(lastArgument + 1);
    }
    if (exePath.empty() || GetFileAttributesW(exePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        exePath = batchDirectory + L"bin\\" + executableName;
    }
    return GetFileAttributesW(exePath.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool StartMainBypass()
{
    const std::wstring batchPath = GetMainStrategyBatchPath(selectedMainStrategy);
    if (batchPath.empty()) {
        MessageBoxW(nullptr, L"Не удалось найти выбранный батник стратегии в папке zapret.", L"Файл не найден", MB_OK | MB_ICONERROR);
        return false;
    }

    std::wstring exePath;
    std::wstring arguments;
    if (!ExtractWinwsCommand(batchPath, exePath, arguments)) {
        MessageBoxW(nullptr, L"Не удалось прочитать команду winws.exe из выбранного батника.", L"Ошибка запуска", MB_OK | MB_ICONERROR);
        return false;
    }

    HiddenWinwsStarter::StartResult hiddenStart = HiddenWinwsStarter::Start(exePath, arguments);
    if (hiddenStart.success) {
        mainWinwsProcess = hiddenStart.processHandle;
        mainBypassRunning = true;
        return true;
    }

    SHELLEXECUTEINFOW launchInfo{};
    launchInfo.cbSize = sizeof(launchInfo);
    launchInfo.fMask = SEE_MASK_NOCLOSEPROCESS;
    launchInfo.lpVerb = L"runas";
    launchInfo.lpFile = exePath.c_str();
    launchInfo.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
    const size_t executableSeparator = exePath.find_last_of(L"\\/");
    const std::wstring workingDirectory = executableSeparator == std::wstring::npos
        ? std::wstring{}
        : exePath.substr(0, executableSeparator);
    launchInfo.lpDirectory = workingDirectory.empty() ? nullptr : workingDirectory.c_str();
    launchInfo.nShow = SW_HIDE;
    if (!ShellExecuteExW(&launchInfo)) {
        const DWORD error = GetLastError();
        if (error != ERROR_CANCELLED) {
            std::wstring message = L"Не удалось скрыто запустить winws.exe: " + hiddenStart.errorMessage;
            MessageBoxW(nullptr, message.c_str(), L"Ошибка запуска", MB_OK | MB_ICONERROR);
        }
        return false;
    }
    if (!launchInfo.hProcess) {
        MessageBoxW(nullptr, L"Система не вернула дескриптор процесса winws.exe.", L"Ошибка запуска", MB_OK | MB_ICONERROR);
        return false;
    }
    mainWinwsProcess = launchInfo.hProcess;
    mainBypassRunning = true;
    return true;
}

bool StartZapretBypass()
{
    static const wchar_t* const presetFiles[] = {
        L"preset1_example.cmd",
        L"preset2_example.cmd",
        L"preset2_wireguard.cmd"
    };
    const std::wstring presetPath = FindProjectFile(
        L"zapretWinBundle\\zapret-winws",
        presetFiles[selectedZapretStrategy - 1]);
    if (presetPath.empty()) {
        MessageBoxW(
            nullptr,
            L"Не удалось найти выбранный preset в папке zapretWinBundle\\zapret-winws.",
            L"Файл не найден",
            MB_OK | MB_ICONERROR);
        return false;
    }

    std::wstring exePath;
    std::wstring arguments;
    if (!ExtractWinwsCommand(presetPath, exePath, arguments)) {
        MessageBoxW(
            nullptr,
            L"Не удалось прочитать команду winws.exe или winws2.exe из выбранного preset.",
            L"Ошибка запуска",
            MB_OK | MB_ICONERROR);
        return false;
    }

    HiddenWinwsStarter::StartResult hiddenStart = HiddenWinwsStarter::Start(exePath, arguments);
    if (hiddenStart.success) {
        mainWinwsProcess = hiddenStart.processHandle;
        mainBypassRunning = true;
        return true;
    }

    SHELLEXECUTEINFOW launchInfo{};
    launchInfo.cbSize = sizeof(launchInfo);
    launchInfo.fMask = SEE_MASK_NOCLOSEPROCESS;
    launchInfo.lpVerb = L"runas";
    launchInfo.lpFile = exePath.c_str();
    launchInfo.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
    const size_t executableSeparator = exePath.find_last_of(L"\\/");
    const std::wstring workingDirectory = executableSeparator == std::wstring::npos
        ? std::wstring{}
        : exePath.substr(0, executableSeparator);
    launchInfo.lpDirectory = workingDirectory.empty() ? nullptr : workingDirectory.c_str();
    launchInfo.nShow = SW_HIDE;
    if (!ShellExecuteExW(&launchInfo)) {
        const DWORD error = GetLastError();
        if (error != ERROR_CANCELLED) {
            std::wstring message = L"Не удалось скрыто запустить выбранный preset: " + hiddenStart.errorMessage;
            MessageBoxW(nullptr, message.c_str(), L"Ошибка запуска", MB_OK | MB_ICONERROR);
        }
        return false;
    }
    if (!launchInfo.hProcess) {
        MessageBoxW(nullptr, L"Система не вернула дескриптор процесса winws.exe.", L"Ошибка запуска", MB_OK | MB_ICONERROR);
        return false;
    }
    mainWinwsProcess = launchInfo.hProcess;
    mainBypassRunning = true;
    return true;
}

void SelectStrategy(int strategy)
{
    if (strategy < 0 || strategy > 18) {
        return;
    }
    const bool wasRunning = IsBypassRunning();
    selectedMainStrategy = strategy;
    if (wasRunning) {
        StopBypass();
        if (strategy != 0) {
            StartSelectedBypass();
        }
    }
}

int GetSelectedStrategy()
{
    return selectedMainStrategy;
}

bool StartSelectedBypass()
{
    if (selectedMainStrategy == 0) {
        MessageBoxW(nullptr, L"Сначала выберите стратегию.", L"Стратегия не выбрана", MB_OK | MB_ICONWARNING);
        return false;
    }
    return StartMainBypass();
}

void SelectZapretStrategy(int strategy)
{
    if (strategy < 0 || strategy > 3) {
        return;
    }
    const bool wasRunning = IsBypassRunning();
    selectedZapretStrategy = strategy;
    if (wasRunning) {
        StopBypass();
        if (strategy != 0) {
            StartSelectedZapretBypass();
        }
    }
}

int GetSelectedZapretStrategy()
{
    return selectedZapretStrategy;
}

bool StartSelectedZapretBypass()
{
    if (selectedZapretStrategy == 0) {
        MessageBoxW(nullptr, L"Сначала выберите стратегию.", L"Стратегия не выбрана", MB_OK | MB_ICONWARNING);
        return false;
    }
    return StartZapretBypass();
}

void StopBypass()
{
    mainBypassRunning = false;
    if (mainWinwsProcess) {
        DWORD exitCode = 0;
        if (GetExitCodeProcess(mainWinwsProcess, &exitCode) && exitCode == STILL_ACTIVE) {
            TerminateProcess(mainWinwsProcess, 0);
            WaitForSingleObject(mainWinwsProcess, 2000);
        }
        CloseHandle(mainWinwsProcess);
        mainWinwsProcess = nullptr;
    }
    if (!StopWinwsProcesses()) {
        mainBypassRunning = HasRunningWinwsProcess();
    }
}

bool IsBypassRunning()
{
    if (mainWinwsProcess) {
        DWORD exitCode = 0;
        if (GetExitCodeProcess(mainWinwsProcess, &exitCode) && exitCode == STILL_ACTIVE) {
            return true;
        }
        CloseHandle(mainWinwsProcess);
        mainWinwsProcess = nullptr;
    }
    mainBypassRunning = HasRunningWinwsProcess();
    return mainBypassRunning;
}

void OpenSettingsFromLogic()
{
    static auto settingsWindow = SettingsWindow::create();
    settingsWindowWeak = slint::ComponentWeakHandle<SettingsWindow>(settingsWindow);
    ApplyAeroToSettings(*settingsWindow);
    ApplyWindowsTheme(*settingsWindow);
    settingsWindow->set_autorun_enabled(IsAutorunEnabled());
    settingsWindow->on_autorun_toggle_requested([] {
        const bool requestedState = !IsAutorunEnabled();
        const bool actualState = ToggleAutorun();
        if (auto window = settingsWindowWeak.lock()) {
            (**window).set_autorun_enabled(actualState);
        }
        if (actualState != requestedState) {
            MessageBoxW(
                nullptr,
                L"Не удалось изменить автозагрузку программы.",
                L"Jaylee Client",
                MB_OK | MB_ICONWARNING);
        }
    });
    settingsWindow->set_strategy_autorun_enabled(IsStrategyAutostartEnabled());
    settingsWindow->on_strategy_autorun_toggle_requested([] {
        const bool actualState = ToggleStrategyAutostart();
        RefreshMainBypassStateFromLogic();
        if (auto window = settingsWindowWeak.lock()) {
            (**window).set_strategy_autorun_enabled(actualState);
        }
    });
    settingsWindow->set_background_mode_enabled(IsTrayRunning());
    settingsWindow->on_background_mode_toggle_requested([] {
        const bool requestedState = !IsTrayRunning();
        ToggleTray();
        const bool actualState = IsTrayRunning();
        if (auto window = settingsWindowWeak.lock()) {
            (**window).set_background_mode_enabled(actualState);
        }
        if (actualState != requestedState) {
            MessageBoxW(
                nullptr,
                L"Не удалось изменить режим фоновой работы.",
                L"Jaylee Client",
                MB_OK | MB_ICONWARNING);
        }
    });
    settingsWindow->set_transparency_enabled(transparencyEnabled);
    settingsWindow->on_transparency_toggled([](bool enabled) {
        auto settingsWindow = settingsWindowWeak.lock();
        if (!settingsWindow || !ApplyWindowTransparency(**settingsWindow, enabled)
            || !RefreshMainTransparencyFromLogic(enabled)) {
            if (settingsWindow) {
                (**settingsWindow).set_transparency_enabled(transparencyEnabled);
                ApplyWindowTransparency(**settingsWindow, transparencyEnabled);
            }
            RefreshMainTransparencyFromLogic(transparencyEnabled);
            MessageBoxW(
                nullptr,
                L"Не удалось изменить прозрачность окна.",
                L"Jaylee Client",
                MB_OK | MB_ICONWARNING);
            return;
        }
        transparencyEnabled = enabled;
        SaveSettingsToConfig();
    });
    settingsWindow->show();
    if (transparencyEnabled && !ApplyWindowTransparency(*settingsWindow, true)) {
        settingsWindow->set_transparency_enabled(false);
        MessageBoxW(nullptr, L"Не удалось включить прозрачность окна настроек.", L"Jaylee Client",
            MB_OK | MB_ICONWARNING);
    }
}

void OpenAboutFromLogic()
{
    ShowAboutOverlayFromLogic();
}

void OpenListsWindowFromLogic()
{
    ShowListsWindowFromLogic();
}

bool IsTransparencyEnabled()
{
    return transparencyEnabled;
}

void SetTransparencyEnabled(bool enabled)
{
    transparencyEnabled = enabled;
}

void RefreshSettingsThemeFromLogic()
{
    if (auto settingsWindow = settingsWindowWeak.lock()) {
        ApplyWindowsTheme(**settingsWindow);
    }
    RefreshListsWindowThemeFromLogic();
}

bool SelectMenuFromLogic(int menu, std::function<void(int)> const& applySelection)
{
    if ((menu != 0 && menu != 1) || !applySelection) {
        return false;
    }

    selectedMenu = menu;
    applySelection(menu);
    return true;
}

int GetSelectedMenu()
{
    return selectedMenu;
}

void SetSelectedMenu(int menu)
{
    if (menu == 0 || menu == 1) {
        selectedMenu = menu;
    }
}

#else
#include "pch.h"
#include "buttonsLogic.h"

#include "../visual/settings.h"
#include "../visual/aboutWindow.h"
#include "../visual/domainWindow.h"

#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#include <string>
#include <vector>
#include <functional>
#include <TlHelp32.h>
#include "autorun.h"
#include "workInTray.h"
#include "configSystem.h"
#include <process.h>
#include <shellapi.h>
#include <thread>
#include "hiddenWinwsStarter.h"
#include <fstream>

static std::wstring FindFileInZapret(const std::wstring &fileName) {
    std::vector<std::wstring> bases;
    wchar_t buffer[MAX_PATH] = {};
    std::wstring moduleDir = L".";
    if (GetModuleFileNameW(nullptr, buffer, MAX_PATH) > 0) {
        std::wstring path(buffer);
        size_t pos = path.find_last_of(L"\\/");
        if (pos != std::wstring::npos) moduleDir = path.substr(0, pos);
    }
    if (moduleDir.size() >= 2 && moduleDir[1] == L':') {
        std::wstring drive = moduleDir.substr(0, 2);
        bases.push_back(drive + L"\\Jaylee client\\client\\zapret\\");
        bases.push_back(drive + L"\\Jaylee client\\Jaylee client\\client\\zapret\\");
    }
    bases.push_back(moduleDir + L"\\zapretWinBundle\\zapret-winws\\");
    bases.push_back(moduleDir + L"\\..\\zapretWinBundle\\zapret-winws\\");
    bases.push_back(moduleDir + L"\\..\\..\\zapretWinBundle\\zapret-winws\\");
    bases.push_back(moduleDir + L"\\..\\..\\..\\zapretWinBundle\\zapret-winws\\");
    bases.push_back(moduleDir + L"\\..\\..\\..\\..\\zapretWinBundle\\zapret-winws\\");
    bases.push_back(moduleDir + L"\\..\\..\\..\\..\\..\\zapretWinBundle\\zapret-winws\\");
    bases.push_back(moduleDir + L"\\client\\zapret\\");
    bases.push_back(moduleDir + L"\\..\\client\\zapret\\");
    bases.push_back(moduleDir + L"\\..\\..\\client\\zapret\\");
    bases.push_back(moduleDir + L"\\..\\..\\..\\client\\zapret\\");
    bases.push_back(moduleDir + L"\\zapret\\");
    wchar_t cwdBuf[MAX_PATH] = {};
    if (GetCurrentDirectoryW(MAX_PATH, cwdBuf) > 0) {
        bases.push_back(std::wstring(cwdBuf) + L"\\client\\zapret\\");
        bases.push_back(std::wstring(cwdBuf) + L"\\zapret\\");
        bases.push_back(std::wstring(cwdBuf) + L"\\zapretWinBundle\\zapret-winws\\");
    }
    bases.push_back(moduleDir + L"\\..\\..\\..\\..\\client\\zapret\\");

    for (auto &b : bases) {
        std::wstring p = b + fileName;
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p;
    }
    return L"";
}

namespace {
    std::wstring GetCurrentModuleDir() {
        wchar_t buffer[MAX_PATH] = {};
        DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        if (len == 0 || len >= MAX_PATH) return L".";
        std::wstring path(buffer);
        size_t pos = path.find_last_of(L"\\/");
        if (pos == std::wstring::npos) return L".";
        return path.substr(0, pos);
    }

    std::wstring FindAltBatch(int altIndex) {
        if (altIndex <= 0) return L"";
    if (altIndex >= 1 && altIndex <= 3) {
        static const wchar_t* const presetFiles[] = {
            L"preset1_example.cmd",
            L"preset2_example.cmd",
            L"preset2_wireguard.cmd"
        };
        auto preset = FindFileInZapret(presetFiles[altIndex - 1]);
        if (!preset.empty()) return preset;
    }
    if (altIndex == 13) {
        auto p = FindFileInZapret(L"general (ALT13).bat");
        if (!p.empty()) return p;
    } else if (altIndex == 16) {
        auto p = FindFileInZapret(L"general (FAKE TLS AUTO ALT).bat");
        if (!p.empty()) return p;
    } else if (altIndex == 14) {
        auto p = FindFileInZapret(L"general (FAKE TLS AUTO ALT2).bat");
        if (!p.empty()) return p;
    } else if (altIndex == 15) {
        auto p = FindFileInZapret(L"general (FAKE TLS AUTO ALT3).bat");
        if (!p.empty()) return p;
    } else if (altIndex == 17) {
        auto p = FindFileInZapret(L"general (EXP).bat");
        if (!p.empty()) return p;
    } else if (altIndex == 18) {
        auto p = FindFileInZapret(L"general.bat");
        if (!p.empty()) return p;
    }
    std::vector<std::wstring> bases;
    std::wstring moduleDir = GetCurrentModuleDir();
    if (moduleDir.size() >= 2 && moduleDir[1] == L':') {
        std::wstring drive = moduleDir.substr(0, 2);
        bases.push_back(drive + L"\\Jaylee client\\client\\zapret\\");
        bases.push_back(drive + L"\\Jaylee client\\Jaylee client\\client\\zapret\\");
    }
    bases.push_back(moduleDir + L"\\client\\zapret\\");
    bases.push_back(GetCurrentModuleDir() + L"\\..\\client\\zapret\\");
    bases.push_back(GetCurrentModuleDir() + L"\\..\\..\\client\\zapret\\");
    bases.push_back(GetCurrentModuleDir() + L"\\..\\..\\..\\client\\zapret\\");
    bases.push_back(GetCurrentModuleDir() + L"\\zapret\\");
    wchar_t cwdBuf[MAX_PATH] = {};
    if (GetCurrentDirectoryW(MAX_PATH, cwdBuf) > 0) {
        bases.push_back(std::wstring(cwdBuf) + L"\\client\\zapret\\");
        bases.push_back(std::wstring(cwdBuf) + L"\\zapret\\");
    }
    bases.push_back(GetCurrentModuleDir() + L"\\..\\..\\..\\..\\client\\zapret\\");

    for (auto &dir : bases) {
        std::function<std::wstring(const std::wstring&, int)> searchDir;
        searchDir = [&](const std::wstring &searchDirPath, int depth) -> std::wstring {
            WIN32_FIND_DATAW fd;
            std::wstring fileSearch = searchDirPath + L"\\*.bat";
            HANDLE h = FindFirstFileW(fileSearch.c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    std::wstring name = fd.cFileName;
                    std::wstring up = name;
                    for (auto &ch : up) ch = towupper(ch);
                    size_t p = up.find(L"ALT");
                    if (p != std::wstring::npos) {
                        size_t q = p + 3;
                        while (q < up.size() && !iswdigit(up[q])) q++;
                        if (q < up.size() && iswdigit(up[q])) {
                            int val = 0;
                            size_t r = q;
                            while (r < up.size() && iswdigit(up[r])) {
                                val = val * 10 + (up[r] - L'0');
                                r++;
                            }
                            if (val == altIndex) {
                                FindClose(h);
                                return searchDirPath + name;
                            }
                        } else {
                            if (altIndex == 1) {
                                if (q >= up.size() || !iswalnum(up[q])) {
                                    FindClose(h);
                                    return searchDirPath + name;
                                }


                            }
                        }
                    }
                    std::wstring upName = up;
                    if (upName.find(L"GENERAL") != std::wstring::npos) {
                        for (size_t i = 0; i < upName.size(); ++i) {
                            if (iswdigit(upName[i])) {
                                int val = upName[i] - L'0';
                                size_t j = i + 1;
                                while (j < upName.size() && iswdigit(upName[j])) { val = val * 10 + (upName[j] - L'0'); j++; }
                                if (val == altIndex) {
                                    FindClose(h);
                                    return searchDirPath + name;
                                }
                                break;
                            }
                        }
                    }
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }

            if (depth > 0) {
                std::wstring dirSearch = searchDirPath + L"\\*";
                HANDLE dh = FindFirstFileW(dirSearch.c_str(), &fd);
                if (dh != INVALID_HANDLE_VALUE) {
                    do {
                        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && wcscmp(fd.cFileName, L".") != 0 && wcscmp(fd.cFileName, L"..") != 0) {
                            std::wstring sub = searchDirPath + L"\\" + fd.cFileName;
                            std::wstring r = searchDir(sub, depth - 1);
                            if (!r.empty()) {
                                FindClose(dh);
                                return r;
                            }
                        }
                    } while (FindNextFileW(dh, &fd));
                    FindClose(dh);
                }
            }
            return L"";
        };

        wchar_t bufExact[MAX_PATH];
        swprintf_s(bufExact, _countof(bufExact), L"%lsgeneral (ALT%d).bat", dir.c_str(), altIndex);
        if (GetFileAttributesW(bufExact) != INVALID_FILE_ATTRIBUTES) return std::wstring(bufExact);
        swprintf_s(bufExact, _countof(bufExact), L"%lsgeneral (ALT %d).bat", dir.c_str(), altIndex);
        if (GetFileAttributesW(bufExact) != INVALID_FILE_ATTRIBUTES) return std::wstring(bufExact);
        if (altIndex == 1) {
            swprintf_s(bufExact, _countof(bufExact), L"%lsgeneral (ALT).bat", dir.c_str());
            if (GetFileAttributesW(bufExact) != INVALID_FILE_ATTRIBUTES) return std::wstring(bufExact);
        }

        std::wstring rec = searchDir(dir, 2);
        if (!rec.empty()) return rec;
        WIN32_FIND_DATAW fd;
        std::wstring search = dir + L"*.bat";
        HANDLE h = FindFirstFileW(search.c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) {
            continue;
        }
        do {
            std::wstring name = fd.cFileName;
            size_t p = name.find(L"ALT");
            if (p != std::wstring::npos) {
                size_t q = p + 3;
                while (q < name.size() && !iswdigit(name[q])) q++;
                if (q < name.size() && iswdigit(name[q])) {
                    int val = 0;
                    size_t r = q;
                    while (r < name.size() && iswdigit(name[r])) {
                        val = val * 10 + (name[r] - L'0');
                        r++;
                    }
                    if (val == altIndex) {
                        FindClose(h);
                        return dir + name;
                    }
                } else {
                    if (altIndex == 1) {
                        if (q < name.size()) {
                            if (!iswalnum(name[q])) {
                                FindClose(h);
                                return dir + name;
                            }
                        } else {
                            FindClose(h);
                            return dir + name;
                        }
                    }
                }
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    return L"";
    }

    void KillWinwsProcesses() {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return;
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                std::wstring exe = pe.szExeFile;
                for (auto &c : exe) c = towlower(c);
                if (exe == L"winws.exe") {
                    HANDLE ph = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                    if (ph) {
                        TerminateProcess(ph, 0);
                        CloseHandle(ph);
                    }
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
}

static int g_selectedAlt = 0;
static PROCESS_INFORMATION g_batchPi = {};
static bool g_running = false;
static bool g_uiBypassRunning = false;

static DWORD g_lastCreateProcessError = 0;

void OpenSettingsFromLogic()
{
    ShowSettingsWindow();
}

void OpenAboutFromLogic()
{
    ShowAboutWindow();
}

void OpenServiceBatchFromLogic()
{
    std::wstring found = FindFileInZapret(L"service.bat");
    if (found.empty()) {
        MessageBoxW(NULL, L"Файл service.bat не найден в папке client\\zapret. Проверьте расположение проекта.", L"Файл не найден", MB_OK | MB_ICONERROR);
        return;
    }

    HINSTANCE h = ShellExecuteW(NULL, L"open", found.c_str(), NULL, NULL, SW_SHOWNORMAL);
    if ((INT_PTR)h <= 32) {
        std::wstring cmd = L"/c \"" + found + L"\"";
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.hwnd = NULL;
        sei.lpVerb = L"open";
        sei.lpFile = L"cmd.exe";
        sei.lpParameters = cmd.c_str();
        sei.nShow = SW_SHOW;
        ShellExecuteExW(&sei);
    }
}

void OpenListFileFromLogic()
{
    ShowDomainWindow();
}

void OpenDomainListFromLogic(std::wstring const& fileName)
{
    std::wstring found = FindFileInZapret(L"lists\\" + fileName);
    if (found.empty()) {
        std::wstring message = L"Файл списка не найден: " + fileName;
        MessageBoxW(nullptr, message.c_str(), L"Файл не найден", MB_OK | MB_ICONERROR);
        return;
    }

    std::wstring parameters = L"\"" + found + L"\"";
    HINSTANCE result = ShellExecuteW(nullptr, L"open", L"notepad.exe", parameters.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        MessageBoxW(nullptr, L"Не удалось открыть список в Блокноте.", L"Ошибка открытия файла", MB_OK | MB_ICONERROR);
    }
}

void SelectStrategy(int altIndex)
{
    bool wasRunning = IsBypassRunning();
    g_selectedAlt = altIndex;
    SaveSettingsToConfig();

    if (wasRunning) {
        if (altIndex != 0) {
            StartSelectedBypass();
        } else {
            StopBypass();
        }
    }
}

int GetSelectedStrategy()
{
    return g_selectedAlt;
}

bool StartSelectedBypass()
{
    if (g_selectedAlt == 0) return false;

    if (IsBypassRunning()) {
        StopBypass();
        Sleep(200);
    }

    std::wstring strategyFile = FindAltBatch(g_selectedAlt);
    if (strategyFile.empty()) return false;

    bool started = false;
    std::wstring exePath;
    std::wstring args;
    std::wstring batDir;

    {
        std::wstring joined;
        std::wifstream ifs(strategyFile);
        if (ifs.good()) {
            std::wstring line;
            while (std::getline(ifs, line)) {
                if (!line.empty() && line.back() == L'\r') line.pop_back();
                size_t i = line.find_last_not_of(L" \t");
                if (i != std::wstring::npos && line[i] == L'^') {
                    line.resize(i);
                    joined += line;
                } else {
                    joined += line + L' ';
                }
            }
        }
        if (!joined.empty()) {
            size_t winwsPos = joined.find(L"winws.exe");
            size_t winws2Pos = joined.find(L"winws2.exe");
            size_t pos = winwsPos;
            std::wstring processName = L"winws.exe";
            if (winwsPos == std::wstring::npos ||
                (winws2Pos != std::wstring::npos && winws2Pos < winwsPos)) {
                pos = winws2Pos;
                processName = L"winws2.exe";
            }
            if (pos != std::wstring::npos) {
                size_t left = joined.rfind(L'"', pos);
                size_t right = (left != std::wstring::npos) ? joined.find(L'"', left + 1) : std::wstring::npos;
                std::wstring exeToken;
                if (left != std::wstring::npos && right != std::wstring::npos && right > left) {
                    exeToken = joined.substr(left + 1, right - left - 1);
                }

                size_t p = strategyFile.find_last_of(L"\\/");
                batDir = (p == std::wstring::npos) ? L"." : strategyFile.substr(0, p + 1);

                std::wstring listsPath = batDir + L"lists\\";
                auto ensureFile = [](const std::wstring& path, const std::string& defaultContent) {
                    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
                        std::ofstream ofs(path);
                        if (ofs.is_open()) ofs << defaultContent;
                    }
                };
                ensureFile(listsPath + L"ipset-exclude-user.txt", "203.0.113.113/32\n");
                ensureFile(listsPath + L"list-general-user.txt", "# Never leave this file empty\ndomain.example.abc\n");
                ensureFile(listsPath + L"list-exclude-user.txt", "domain.example.abc\n");

                std::wstring gameFilterTCP = L"12";
                std::wstring gameFilterUDP = L"12";
                std::wstring gameFlagFile = batDir + L"utils\\game_filter.enabled";
                if (GetFileAttributesW(gameFlagFile.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    std::wifstream gff(gameFlagFile);
                    if (gff.good()) {
                        std::wstring mode;
                        gff >> mode;
                        for (auto& c : mode) c = towlower(c);
                        if (mode == L"all") {
                            gameFilterTCP = L"1024-65535";
                            gameFilterUDP = L"1024-65535";
                        } else if (mode == L"tcp") {
                            gameFilterTCP = L"1024-65535";
                        } else if (mode == L"udp") {
                            gameFilterUDP = L"1024-65535";
                        }
                    }
                }

                auto replaceAll = [&](std::wstring &s, const std::wstring &from, const std::wstring &to) {
                    if (from.empty()) return;
                    size_t pos = 0;
                    while (pos <= s.length() && pos + from.length() <= s.length()) {
                        bool match = true;
                        for (size_t i = 0; i < from.length(); ++i) {
                            if (towupper(s[pos + i]) != towupper(from[i])) {
                                match = false;
                                break;
                            }
                        }
                        if (match) {
                            s.replace(pos, from.length(), to);
                            pos += to.length();
                        } else {
                            pos++;
                        }
                    }
                };
                std::wstring binPath = batDir + L"bin\\";

                if (!exeToken.empty()) {
                    replaceAll(exeToken, L"%BIN%", binPath);
                    replaceAll(exeToken, L"%~dp0", batDir);
                    replaceAll(exeToken, L"%LISTS%", listsPath);
                    exePath = exeToken;
                } else {
                    exePath = batDir + L"bin\\" + processName;
                }

                if (right != std::wstring::npos) {
                    args = joined.substr(right + 1);
                } else if (!exeToken.empty()) {
                    size_t endPos = pos + processName.size();
                    if (endPos < joined.size()) args = joined.substr(endPos);
                }

                if (!args.empty()) {
                    replaceAll(args, L"%BIN%", binPath);
                    replaceAll(args, L"%~dp0", batDir);
                    replaceAll(args, L"%LISTS%", listsPath);
                    replaceAll(args, L"%GameFilterTCP%", gameFilterTCP);
                    replaceAll(args, L"%GameFilterUDP%", gameFilterUDP);
                }

                auto trim = [&](std::wstring &s) {
                    size_t a = s.find_first_not_of(L" \t\r\n");
                    size_t b = s.find_last_not_of(L" \t\r\n");
                    if (a == std::wstring::npos) { s.clear(); return; }
                    s = s.substr(a, b - a + 1);
                };
                trim(exePath);
                trim(args);

                if (!exePath.empty() && exePath.size() >= 2 && exePath[1] != L':') {
                    exePath = batDir + exePath;
                }

                if (!exePath.empty() && GetFileAttributesW(exePath.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    std::wstring finalArgs = L"\"" + exePath + L"\" " + args;
                    auto res = HiddenWinwsStarter::Start(exePath, finalArgs);
                    if (res.success) {
                        g_batchPi.hProcess = res.processHandle;
                        g_batchPi.hThread = nullptr;
                        g_running = true;
                        g_uiBypassRunning = true;
                        started = true;
                    }
                }
            }
        }
    }

    if (started) return true;

    if (!exePath.empty() && GetFileAttributesW(exePath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.hwnd = nullptr;
        sei.lpVerb = L"runas";
        sei.lpFile = exePath.c_str();
        sei.lpParameters = args.c_str();
        sei.nShow = SW_HIDE;

        std::wstring workDir;
        size_t slashPos = exePath.find_last_of(L"\\/");
        if (slashPos != std::wstring::npos) {
            workDir = exePath.substr(0, slashPos);
            sei.lpDirectory = workDir.c_str();
        }

        if (ShellExecuteExW(&sei) && sei.hProcess) {
            g_batchPi.hProcess = sei.hProcess;
            g_batchPi.hThread = nullptr;
            g_running = true;
            g_uiBypassRunning = true;
            return true;
        }
    }

    std::wstring params = L"/C "" + strategyFile + L""";
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.hwnd = nullptr;
    sei.lpVerb = L"open";
    sei.lpFile = L"cmd.exe";
    sei.lpParameters = params.c_str();
    sei.nShow = SW_HIDE;

    if (!ShellExecuteExW(&sei) || !sei.hProcess) {
        g_lastCreateProcessError = GetLastError();
        if (sei.hProcess) CloseHandle(sei.hProcess);
        g_uiBypassRunning = false;
        return false;
    }

    g_batchPi.hProcess = sei.hProcess;
    g_batchPi.hThread = nullptr;
    g_running = true;
    g_uiBypassRunning = true;
    return true;
}

void StopBypass()
{
    if (g_batchPi.hProcess) {
        DWORD code = 0;
        if (GetExitCodeProcess(g_batchPi.hProcess, &code) && code == STILL_ACTIVE) {
            TerminateProcess(g_batchPi.hProcess, 0);
        }
        CloseHandle(g_batchPi.hProcess);
        g_batchPi = {};
    }
    KillWinwsProcesses();
    g_lastCreateProcessError = 0;
    g_running = false;
    g_uiBypassRunning = false;
}

bool IsBypassRunning()
{
    if (g_running) return true;
    if (g_batchPi.hProcess) {
        DWORD code = 0;
        if (GetExitCodeProcess(g_batchPi.hProcess, &code) && code == STILL_ACTIVE) return true;
    }
    return false;
}

bool CheckBypassStatus(std::wstring &outMessage)
{
    if (IsBypassRunning()) {
        outMessage = L"OK: bypass is running.";
        return true;
    }
    if (g_selectedAlt == 0) {
        outMessage = L"Ошибка: стратегия не выбрана.";
        return false;
    }
    std::wstring strategyFile = FindAltBatch(g_selectedAlt);
    if (strategyFile.empty()) {
        outMessage = L"Ошибка: файл стратегии .bat/.cmd не найден. Проверьте папки client\\zapret и zapretWinBundle\\zapret-winws относительно каталога приложения.";
        return false;
    }
    if (g_lastCreateProcessError != 0) {
        wchar_t buf[512];
        swprintf_s(buf, _countof(buf), L"Ошибка CreateProcess/ShellExecuteEx: код=%lu.", g_lastCreateProcessError);
        outMessage = buf;
        return false;
    }
    outMessage = L"Ошибка: файл стратегии найден, но процесс не запущен.";
    return false;
}

void ReportBypassStatusIfNotRunning()
{
    std::wstring msg;
    if (!CheckBypassStatus(msg)) {
        wchar_t tmpPath[MAX_PATH] = {};
        if (GetTempPathW(MAX_PATH, tmpPath) > 0) {
            std::wstring filePath = std::wstring(tmpPath) + L"Jaylee_bypass_status.txt";
            HANDLE h = CreateFileW(filePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                DWORD written = 0;
                const unsigned char bomUtf8[] = { 0xEF, 0xBB, 0xBF };
                WriteFile(h, bomUtf8, sizeof(bomUtf8), &written, nullptr);
                int required = WideCharToMultiByte(CP_UTF8, 0, msg.c_str(), static_cast<int>(msg.size()), nullptr, 0, nullptr, nullptr);
                if (required > 0) {
                    std::string utf8;
                    utf8.resize(required);
                    WideCharToMultiByte(CP_UTF8, 0, msg.c_str(), static_cast<int>(msg.size()), utf8.data(), required, nullptr, nullptr);
                    DWORD wrote2 = 0;
                    if (!utf8.empty()) WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &wrote2, nullptr);
                }
                CloseHandle(h);
                std::wstring ansiPath = std::wstring(tmpPath) + L"Jaylee_bypass_status_ansi.txt";
                HANDLE h2 = CreateFileW(ansiPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (h2 != INVALID_HANDLE_VALUE) {
                    int reqA = WideCharToMultiByte(CP_ACP, 0, msg.c_str(), static_cast<int>(msg.size()), nullptr, 0, nullptr, nullptr);
                    if (reqA > 0) {
                        std::string ansi;
                        ansi.resize(reqA);
                        WideCharToMultiByte(CP_ACP, 0, msg.c_str(), static_cast<int>(msg.size()), ansi.data(), reqA, nullptr, nullptr);
                        DWORD wroteA = 0;
                        if (!ansi.empty()) WriteFile(h2, ansi.data(), static_cast<DWORD>(ansi.size()), &wroteA, nullptr);
                    }
                    CloseHandle(h2);
                    ShellExecuteW(NULL, L"open", L"notepad.exe", ansiPath.c_str(), nullptr, SW_SHOW);
                    return;
                }
            }
        }
        MessageBoxW(NULL, L"Диагностика не удалась. Проверьте права и попробуйте запустить программу от имени администратора.", L"Ошибка обхода блокировок", MB_OK | MB_ICONERROR);
    }
}

bool GetUIBypassRunningState()
{
    return g_uiBypassRunning;
}

static void ApplyNativeWindowFrameTheme(int theme)
{
    const wchar_t* titles[] = {
        L"Jaylee Client",
        L"Настройки"
    };

    for (const wchar_t* title : titles) {
        HWND hwnd = FindWindowW(nullptr, title);
        if (!hwnd) {
            continue;
        }

        BOOL darkMode = theme == 1 ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));
    }
}

void ApplyTheme(int theme)
{
    SetSavedTheme(theme);
    ApplyNativeWindowFrameTheme(theme);
}

bool CheckBypassStatusEnhanced(std::wstring& outMessage, DWORD* pidOut)
{
    if (g_batchPi.hProcess) {
        DWORD code = 0;
        if (GetExitCodeProcess(g_batchPi.hProcess, &code) && code == STILL_ACTIVE) {
            if (pidOut) *pidOut = GetProcessId(g_batchPi.hProcess);
            wchar_t msg[256];
            swprintf_s(msg, _countof(msg), L"OK: батник запущен (PID: %lu).", GetProcessId(g_batchPi.hProcess));
            outMessage = msg;
            return true;
        }
    }
    outMessage = L"Процесс батника не найден.";
    return false;
}
#endif