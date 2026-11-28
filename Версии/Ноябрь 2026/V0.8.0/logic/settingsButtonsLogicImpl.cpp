#ifdef JEECLIENT_SLINT_UI
#include "buttonsLogic.h"
#include "autorun.h"
#include "workInTray.h"
#include "configSystem.h"

#include <windows.h>
#include <process.h>

namespace {
HANDLE s_trayThreadHandle = nullptr;
unsigned int s_trayThreadId = 0;
bool s_trayRunning = false;
bool s_trayStartupSucceeded = false;
bool s_strategyAutostartEnabled = false;

unsigned __stdcall TrayThreadProc(void* readyEventHandle)
{
	HINSTANCE hInst = GetModuleHandleW(nullptr);
	return static_cast<unsigned>(workintray::RunTrayBackgroundProcess(
		hInst, L"Jaylee", L"Jaylee", static_cast<HANDLE>(readyEventHandle),
		&s_trayStartupSucceeded));
}
}

bool IsAutorunEnabled()
{
	return autorun::IsStartupShortcutPresent();
}

bool ToggleAutorun()
{
	const bool currentlyEnabled = IsAutorunEnabled();
	if (currentlyEnabled) {
		autorun::RemoveStartupShortcut();
	} else {
		autorun::CreateStartupShortcut();
	}
	const bool enabled = IsAutorunEnabled();
	if (enabled != currentlyEnabled) {
		SaveSettingsToConfig();
	}
	return enabled;
}

bool IsTrayRunning()
{
	if (s_trayThreadHandle
		&& WaitForSingleObject(s_trayThreadHandle, 0) == WAIT_OBJECT_0) {
		CloseHandle(s_trayThreadHandle);
		s_trayThreadHandle = nullptr;
		s_trayThreadId = 0;
		s_trayRunning = false;
	}
	return s_trayRunning;
}

bool ToggleTray()
{
	if (!IsTrayRunning()) {
		HANDLE readyEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		if (!readyEvent) {
			return false;
		}

		s_trayStartupSucceeded = false;
		uintptr_t threadHandle = _beginthreadex(
			nullptr, 0, TrayThreadProc, readyEvent, 0, &s_trayThreadId);
		if (threadHandle == 0) {
			CloseHandle(readyEvent);
			s_trayThreadId = 0;
			return false;
		}

		s_trayThreadHandle = reinterpret_cast<HANDLE>(threadHandle);
		WaitForSingleObject(readyEvent, INFINITE);
		CloseHandle(readyEvent);
		s_trayRunning = s_trayStartupSucceeded;
		if (!s_trayRunning) {
			WaitForSingleObject(s_trayThreadHandle, INFINITE);
			CloseHandle(s_trayThreadHandle);
			s_trayThreadHandle = nullptr;
			s_trayThreadId = 0;
			return false;
		}
		SaveSettingsToConfig();
		return IsTrayRunning();
	}

	if (s_trayThreadId != 0
		&& !workintray::RequestStop(static_cast<DWORD>(s_trayThreadId))
		&& IsTrayRunning()) {
		return true;
	}

	if (s_trayThreadHandle) {
		WaitForSingleObject(s_trayThreadHandle, INFINITE);
		CloseHandle(s_trayThreadHandle);
		s_trayThreadHandle = nullptr;
		s_trayThreadId = 0;
		s_trayRunning = false;
	}
	const bool running = IsTrayRunning();
	if (!running) {
		SaveSettingsToConfig();
	}
	return running;
}

bool IsStrategyAutostartEnabled()
{
	return s_strategyAutostartEnabled;
}

void SetStrategyAutostartEnabled(bool enabled)
{
	s_strategyAutostartEnabled = enabled;
}

bool ToggleStrategyAutostart()
{
	s_strategyAutostartEnabled = !s_strategyAutostartEnabled;
	SaveSettingsToConfig();
	return s_strategyAutostartEnabled;
}

#else
#include "buttonsLogic.h"

#include <windows.h>
#include <process.h>

#include "autorun.h"
#include "workInTray.h"
#include "configSystem.h"

namespace {
	static HANDLE s_trayThreadHandle = nullptr;
	static unsigned int s_trayThreadId = 0;
	static bool s_trayRunning = false;
	static bool s_strategyAutostartState = false;

	static unsigned __stdcall TrayThreadProc(void*) {
		HINSTANCE hInst = GetModuleHandleW(nullptr);
		int res = workintray::RunTrayBackgroundProcess(hInst, L"Jaylee", L"Jaylee");
		(void)res;
		return 0;
	}
}

bool IsAutorunEnabled() {
	return IsStartupShortcutPresent_C();
}

bool ToggleAutorun() {
	bool present = IsStartupShortcutPresent_C();
	bool res;
	if (present) {
		res = RemoveStartupShortcut_C() ? false : true;
	} else {
		res = CreateStartupShortcut_C() ? true : false;
	}
	SaveSettingsToConfig();
	return res;
}

bool IsTrayRunning() {
	return s_trayRunning;
}

bool ToggleTray() {
	bool res = false;
	if (!s_trayRunning) {
		uintptr_t th = _beginthreadex(nullptr, 0, TrayThreadProc, nullptr, 0, &s_trayThreadId);
		if (th != 0) {
			s_trayThreadHandle = reinterpret_cast<HANDLE>(th);
			s_trayRunning = true;
			res = true;
		}
	} else {
		if (s_trayThreadId != 0) {
			PostThreadMessageW(static_cast<DWORD>(s_trayThreadId), WM_QUIT, 0, 0);
		}
		if (s_trayThreadHandle) {
			WaitForSingleObject(s_trayThreadHandle, 2000);
			CloseHandle(s_trayThreadHandle);
			s_trayThreadHandle = nullptr;
		}
		s_trayThreadId = 0;
		s_trayRunning = false;
	}
	SaveSettingsToConfig();
	return res;
}

bool IsStrategyAutostartEnabled() {
	return s_strategyAutostartState;
}

bool ToggleStrategyAutostart() {
	s_strategyAutostartState = !s_strategyAutostartState;
	SaveSettingsToConfig();
	return s_strategyAutostartState;
}
#endif
