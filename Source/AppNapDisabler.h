#pragma once

// Disables macOS App Nap while an instance is alive. When the plugin window is
// closed the host can treat the plugin process as idle and throttle its
// background threads, which made exports run much slower. Holding a "user
// initiated" activity token stops the OS from napping the process while the
// export runs.
class AppNapDisabler
{
public:
    AppNapDisabler();
    ~AppNapDisabler();

    AppNapDisabler(const AppNapDisabler&) = delete;
    AppNapDisabler& operator=(const AppNapDisabler&) = delete;

private:
    void* token = nullptr;
};
