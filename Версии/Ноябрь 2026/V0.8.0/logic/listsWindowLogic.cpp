#ifdef JEECLIENT_SLINT_UI
#include "listsWindow.h"
#include "aeroModule.h"
#include "windowsTheme.h"
#include "buttonsLogic.h"

namespace {
slint::ComponentWeakHandle<ListsWindow> listsWindowWeak;
}

void ShowListsWindowFromLogic()
{
    static auto listsWindow = ListsWindow::create();
    listsWindowWeak = slint::ComponentWeakHandle<ListsWindow>(listsWindow);
    ApplyAeroToSettings(*listsWindow);
    ApplyWindowsTheme(*listsWindow);
    listsWindow->on_global_domains_clicked([] {
        OpenDomainListFromLogic(L"list-general.txt");
    });
    listsWindow->on_google_domains_clicked([] {
        OpenDomainListFromLogic(L"list-google.txt");
    });
    listsWindow->on_excluded_domains_clicked([] {
        OpenDomainListFromLogic(L"list-exclude.txt");
    });
    listsWindow->show();
}

void RefreshListsWindowThemeFromLogic()
{
    if (auto listsWindow = listsWindowWeak.lock()) {
        ApplyWindowsTheme(**listsWindow);
    }
}
#endif
