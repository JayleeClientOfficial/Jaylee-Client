#include "jeeClient.h"
#include "mainWindow.h"
#include "logic/aeroModule.h"
#include "logic/buttonsLogic.h"
#include "logic/configSystem.h"

#include <windows.h>
#include <algorithm>
#include <chrono>

namespace {
slint::ComponentWeakHandle<MainWindow> mainWindowWeak;
constexpr BYTE kWindowOpacity = 230;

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

	if (!SetLayeredWindowAttributes(hwnd, 0, enabled ? kWindowOpacity : 255, LWA_ALPHA)) {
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

template<typename Window>
void ApplyWindowsTheme(Window const& window)
{
	auto palette = window.get_theme();
	DWORD lightTheme = 0;
	DWORD valueSize = sizeof(lightTheme);
	LSTATUS result = RegGetValueW(
		HKEY_CURRENT_USER,
		L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
		L"AppsUseLightTheme",
		RRF_RT_REG_DWORD,
		nullptr,
		&lightTheme,
		&valueSize);
	if (result != ERROR_SUCCESS) {
		valueSize = sizeof(lightTheme);
		result = RegGetValueW(
			HKEY_CURRENT_USER,
			L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
			L"SystemUsesLightTheme",
			RRF_RT_REG_DWORD,
			nullptr,
			&lightTheme,
			&valueSize);
	}

	if (result == ERROR_SUCCESS) {
		const bool isLight = lightTheme != 0;
		palette.background = isLight
			? slint::Color::from_rgb_uint8(243, 243, 243)
			: slint::Color::from_rgb_uint8(27, 27, 27);
		palette.panel = isLight
			? slint::Color::from_rgb_uint8(233, 233, 233)
			: slint::Color::from_rgb_uint8(32, 32, 32);
		palette.surface = isLight
			? slint::Color::from_rgb_uint8(255, 255, 255)
			: slint::Color::from_rgb_uint8(43, 43, 43);
		palette.surface_hover = isLight
			? slint::Color::from_rgb_uint8(229, 229, 229)
			: slint::Color::from_rgb_uint8(56, 56, 56);
		palette.foreground = isLight
			? slint::Color::from_rgb_uint8(26, 26, 26)
			: slint::Color::from_rgb_uint8(245, 245, 245);
		palette.separator = isLight
			? slint::Color::from_rgb_uint8(200, 200, 200)
			: slint::Color::from_rgb_uint8(43, 45, 49);
		palette.border = isLight
			? slint::Color::from_rgb_uint8(160, 160, 160)
			: slint::Color::from_rgb_uint8(104, 104, 104);
		palette.inactive = isLight
			? slint::Color::from_rgb_uint8(222, 222, 222)
			: slint::Color::from_rgb_uint8(36, 36, 36);
	}

	DWORD accentColor = 0;
	valueSize = sizeof(accentColor);
	if (RegGetValueW(
			HKEY_CURRENT_USER,
			L"Software\\Microsoft\\Windows\\DWM",
			L"AccentColor",
			RRF_RT_REG_DWORD,
			nullptr,
			&accentColor,
			&valueSize) == ERROR_SUCCESS) {
		palette.accent = slint::Color::from_rgb_uint8(
			static_cast<uint8_t>(accentColor & 0xff),
			static_cast<uint8_t>((accentColor >> 8) & 0xff),
			static_cast<uint8_t>((accentColor >> 16) & 0xff));
	}

	if (palette != window.get_theme()) {
		window.set_theme(palette);
	}
}
}

JeeClient::JeeClient() = default;
JeeClient::~JeeClient() = default;

bool RefreshMainTransparencyFromLogic(bool enabled)
{
	if (auto window = mainWindowWeak.lock()) {
		if (!SetWindowTransparency((**window).window().win32_hwnd(), enabled)) {
			return false;
		}
		(**window).set_transparency_enabled(enabled);
		return true;
	}
	return false;
}

void ShowMainWindowFromTray()
{
	slint::invoke_from_event_loop([] {
		if (auto window = mainWindowWeak.lock()) {
			(**window).show();
		}
	});
}

void ShowAboutOverlayFromLogic()
{
	if (auto window = mainWindowWeak.lock()) {
		(**window).set_about_selected_menu(0);
		(**window).set_about_transition_from(0);
		(**window).set_about_transition_progress(1.0f);
		(**window).set_about_open(true);
	}
}

void RefreshMainBypassStateFromLogic()
{
	if (auto window = mainWindowWeak.lock()) {
		(**window).set_main_bypass_running(IsBypassRunning());
	}
}

void JeeClient::Start()
{
	LoadSettingsFromConfig();

	auto window = MainWindow::create();
	mainWindowWeak = slint::ComponentWeakHandle<MainWindow>(window);
	ApplyWindowsTheme(*window);
	window->set_aero_enabled(IsAeroEnabled());
	window->set_transparency_enabled(IsTransparencyEnabled());
	window->set_selected_main_strategy(GetSelectedStrategy());
	window->set_selected_zapret_strategy(GetSelectedZapretStrategy());
	window->set_selected_menu(GetSelectedMenu());
	window->set_menu_animation_from(GetSelectedMenu());
	window->set_main_bypass_running(IsBypassRunning());
	slint::ComponentWeakHandle<MainWindow> weakWindow(window);
	slint::Timer menuAnimationTimer;
	slint::Timer aboutMenuAnimationTimer;
	window->on_settings_clicked([] {
		OpenSettingsFromLogic();
	});
	window->on_lists_clicked([] {
		OpenListsWindowFromLogic();
	});
	window->on_about_clicked([] {
		OpenAboutFromLogic();
	});
	window->on_about_menu_selected([weakWindow, &aboutMenuAnimationTimer](int from, int to) {
		if (to < 0 || to > 2 || from == to) {
			return;
		}

		if (auto window = weakWindow.lock()) {
			(**window).set_about_selected_menu(to);
			(**window).set_about_transition_from(from);
			(**window).set_about_transition_progress(0.0f);
			aboutMenuAnimationTimer.stop();
			const auto animationStart = std::chrono::steady_clock::now();
			aboutMenuAnimationTimer.start(
				slint::TimerMode::Repeated,
				std::chrono::milliseconds(16),
				[weakWindow, &aboutMenuAnimationTimer, animationStart] {
					const auto elapsed = std::chrono::duration<float, std::milli>(
						std::chrono::steady_clock::now() - animationStart).count();
					const float progress = (std::min)(elapsed / 240.0f, 1.0f);
					if (auto window = weakWindow.lock()) {
						(**window).set_about_transition_progress(progress);
					}
					if (progress >= 1.0f) {
						aboutMenuAnimationTimer.stop();
					}
				});
		}
	});
	window->on_service_batch_clicked([] {
		OpenServiceBatchFromLogic();
	});
	window->on_cmd_admin_clicked([] {
		OpenAdminCommandFromLogic();
	});
	window->on_search_clicked([] {
		OpenBlockcheckFromLogic();
	});
	window->on_zapret_strategy_selected([weakWindow](int strategy) {
		SelectZapretStrategy(strategy);
		SaveSettingsToConfig();
		if (auto window = weakWindow.lock()) {
			(**window).set_selected_zapret_strategy(GetSelectedZapretStrategy());
			(**window).set_main_bypass_running(IsBypassRunning());
		}
	});
	window->on_zapret_launch_clicked([weakWindow] {
		if (IsBypassRunning()) {
			StopBypass();
		} else {
			StartSelectedZapretBypass();
		}
		if (auto window = weakWindow.lock()) {
			(**window).set_main_bypass_running(IsBypassRunning());
		}
	});
	window->on_main_strategy_selected([weakWindow](int strategy) {
		SelectStrategy(strategy);
		SaveSettingsToConfig();
		if (auto window = weakWindow.lock()) {
			(**window).set_selected_main_strategy(GetSelectedStrategy());
			(**window).set_main_bypass_running(IsBypassRunning());
		}
	});
	window->on_main_launch_clicked([weakWindow] {
		if (IsBypassRunning()) {
			StopBypass();
		} else {
			StartSelectedBypass();
		}
		if (auto window = weakWindow.lock()) {
			(**window).set_main_bypass_running(IsBypassRunning());
		}
	});
	window->on_menu_selected([weakWindow, &menuAnimationTimer](int menu) {
		if (auto window = weakWindow.lock()) {
			const int previousMenu = GetSelectedMenu();
			if (SelectMenuFromLogic(menu, [window](int selection) {
					(**window).set_selected_menu(selection);
				})) {
				if (menu != previousMenu) {
					(**window).set_menu_animation_from(previousMenu);
					(**window).set_menu_animation_progress(0.0f);
					menuAnimationTimer.stop();
					const auto animationStart = std::chrono::steady_clock::now();
					menuAnimationTimer.start(
						slint::TimerMode::Repeated,
						std::chrono::milliseconds(16),
						[weakWindow, &menuAnimationTimer, animationStart] {
							const auto elapsed = std::chrono::duration<float, std::milli>(
								std::chrono::steady_clock::now() - animationStart).count();
							const float progress = (std::min)(elapsed / 260.0f, 1.0f);
							if (auto window = weakWindow.lock()) {
								(**window).set_menu_animation_progress(progress);
							}
							if (progress >= 1.0f) {
								menuAnimationTimer.stop();
							}
						});
				}
				SaveSettingsToConfig();
			}
		}
	});
	window->window().on_close_requested([] {
		if (!IsTrayRunning()) {
			slint::quit_event_loop();
		}
		return slint::CloseRequestResponse::HideWindow;
	});

	slint::Timer themeRefreshTimer;
	themeRefreshTimer.start(slint::TimerMode::Repeated, std::chrono::seconds(2), [weakWindow] {
		if (auto window = weakWindow.lock()) {
			ApplyWindowsTheme(**window);
			RefreshSettingsThemeFromLogic();
		}
	});

	window->show();
	slint::Timer transparencyRestoreTimer;
	if (IsTransparencyEnabled()) {
		transparencyRestoreTimer.start(
			slint::TimerMode::SingleShot,
			std::chrono::milliseconds(50),
			[weakWindow] {
				if (auto window = weakWindow.lock()) {
					if (!SetWindowTransparency((**window).window().win32_hwnd(), true)) {
						(**window).set_transparency_enabled(false);
						SetTransparencyEnabled(false);
						SaveSettingsToConfig();
						MessageBoxW(
							nullptr,
							L"Не удалось восстановить прозрачность окна.",
							L"Jaylee Client",
							MB_OK | MB_ICONWARNING);
					}
				}
			});
	}
	slint::run_event_loop(slint::EventLoopMode::RunUntilQuit);
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
	if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)
		&& GetLastError() != ERROR_ACCESS_DENIED) {
		OutputDebugStringW(L"JeeClient: failed to enable per-monitor DPI awareness.\n");
	}

	JeeClient client;
	client.Start();
	return 0;
}