
#include "strategyAutorun.h"
#include "buttonsLogic.h"

namespace {
bool s_autorunActive = false;
}

void StartStrategyAutorunFromConfig()
{
	if (!IsStrategyAutostartEnabled() || s_autorunActive || IsBypassRunning()) {
		return;
	}

	bool started = false;
	switch (GetSelectedMenu()) {
	case 0:
		if (GetSelectedStrategy() != 0) {
			started = StartSelectedBypass();
		}
		break;
	case 1:
		if (GetSelectedZapretStrategy() != 0) {
			started = StartSelectedZapretBypass();
		}
		break;
	default:
		return;
	}
	s_autorunActive = started;
}
