#pragma once

#include <cstdint>
#include <windows.h>
#include <slint.h>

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
