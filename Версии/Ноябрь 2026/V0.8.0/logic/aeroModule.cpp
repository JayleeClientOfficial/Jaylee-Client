#include "aeroModule.h"

namespace {
bool aeroEnabled = false;
}

void SetAeroEnabled(bool enabled)
{
    aeroEnabled = enabled;
}

bool ToggleAero()
{
    aeroEnabled = !aeroEnabled;
    return aeroEnabled;
}

bool IsAeroEnabled()
{
    return aeroEnabled;
}