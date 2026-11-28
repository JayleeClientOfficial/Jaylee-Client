#ifdef JEECLIENT_SLINT_UI
#pragma once

#include <functional>
#include <string>

void OpenSettingsFromLogic();
void OpenListsWindowFromLogic();
void OpenAboutFromLogic();
void OpenServiceBatchFromLogic();
void OpenAdminCommandFromLogic();
void OpenBlockcheckFromLogic();
void OpenDomainListFromLogic(std::wstring const& fileName);
void SelectStrategy(int strategy);
int GetSelectedStrategy();
bool StartSelectedBypass();
void SelectZapretStrategy(int strategy);
int GetSelectedZapretStrategy();
bool StartSelectedZapretBypass();
void StopBypass();
bool IsBypassRunning();
void RefreshSettingsThemeFromLogic();
bool SelectMenuFromLogic(int menu, std::function<void(int)> const& applySelection);
int GetSelectedMenu();
void SetSelectedMenu(int menu);
bool IsTransparencyEnabled();
void SetTransparencyEnabled(bool enabled);
bool RefreshMainTransparencyFromLogic(bool enabled);
void RefreshMainBypassStateFromLogic();
bool IsAutorunEnabled();
bool ToggleAutorun();
bool IsTrayRunning();
bool ToggleTray();
bool IsStrategyAutostartEnabled();
void SetStrategyAutostartEnabled(bool enabled);
bool ToggleStrategyAutostart();

#else
#pragma once
#include <windows.h>
#include <string>

void OpenSettingsFromLogic();
void OpenListFileFromLogic();
void OpenDomainListFromLogic(std::wstring const& fileName);
void OpenServiceBatchFromLogic();
void OpenAboutFromLogic();
void LoadSettingsFromConfig();
bool IsAutorunEnabled();
bool ToggleAutorun();
bool IsTrayRunning();
bool ToggleTray();
bool IsAeroEnabled();
bool ToggleAero();
bool IsStrategyAutostartEnabled();
bool ToggleStrategyAutostart();
bool GetUIBypassRunningState();
bool CheckBypassStatus(std::wstring &outMessage);
void ReportBypassStatusIfNotRunning();
bool CheckBypassStatusEnhanced(std::wstring& outMessage, DWORD* pidOut = nullptr);
void ApplyTheme(int theme);
#endif
