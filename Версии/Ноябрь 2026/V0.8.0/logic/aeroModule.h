#pragma once

void SetAeroEnabled(bool enabled);
bool ToggleAero();
bool IsAeroEnabled();

template<typename Window>
void ApplyAeroToSettings(Window const& window)
{
    window.set_aero_enabled(IsAeroEnabled());
}