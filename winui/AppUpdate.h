#pragma once

#include <functional>
#include <string>

namespace AppUpdate
{
    struct View
    {
        std::wstring version;
        std::wstring status;
        std::wstring result;
        std::wstring action;
        bool installed{};
        bool automatic{};
        bool canCheck{};
        bool canUpdate{};
    };

    // The controller is shared by the window and settings page, and called only on the UI thread.
    void Start();
    bool InstallationInProgress();
    bool Tick(bool inTray, std::function<bool(std::wstring const&)> const& notify);
    void CheckNow();
    void UpdateNow();
    void SetAutomatic(bool enabled);
    View GetView();
}
