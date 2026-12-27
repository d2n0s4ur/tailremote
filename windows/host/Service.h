#pragma once
#include <windows.h>
#include <atomic>
#include <string>

namespace tv {
struct ServiceChildExit {
    bool hasExitCode = false;
    DWORD exitCode = 0;
    std::string at;
};
enum class ServiceStartStatus {
    NotManaged,
    AlreadyRunning,
    Started,
    InProgress,
    Cancelled,
    Failed,
};
struct ServiceStartResult {
    ServiceStartStatus status = ServiceStartStatus::Failed;
    std::string error;
};
void wakeDisplay();
bool syncInputDesktop();
bool triggerRemoteSas();
// Locks this PC. Refused without Remote Unlock, because the viewer could not sign in again.
bool lockForRemote();
// This process belongs to the Remote Unlock service, so it also works on the lock screen.
bool remoteUnlockReady();
bool serviceInstalled();
bool serviceManaged();
ServiceChildExit lastServiceChildExit();
int installService();
int uninstallService();
int startService();
int requestStartService();
ServiceStartResult ensureServiceRunning(bool allowElevation, const std::atomic_bool* cancel = nullptr);
int runService();
}
