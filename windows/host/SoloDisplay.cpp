#include "SoloDisplay.h"
#include "Service.h"
#include "VirtualDisplay.h"
#include <atomic>

namespace tv::solo {
namespace {
constexpr auto kKey = L"Software\\PeerSeat";
constexpr auto kMark = L"SoloDisplay";
constexpr UINT32 kApply = SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES;

std::atomic<bool> wanted{false};
// Guarded by displayModeMutex.
Topology original; // before the virtual display was attached
Topology both;     // just before the monitors were switched off

bool marked() {
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(HKEY_LOCAL_MACHINE, kKey, kMark, RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS && value;
}
bool mark() {
    const DWORD value = 1;
    return RegSetKeyValueW(HKEY_LOCAL_MACHINE, kKey, kMark, REG_DWORD, &value, sizeof(value)) == ERROR_SUCCESS;
}

struct Attached { bool virtualOne = false, monitor = false; };
Attached attached() {
    Attached out;
    DISPLAY_DEVICEW device{};
    device.cb = sizeof(device);
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i) {
        if (!(device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
        (vdd::isVirtualOutput(device.DeviceName) ? out.virtualOne : out.monitor) = true;
    }
    return out;
}

// Off or on, but plugged in and answering.
bool monitorConnected() {
    UINT32 paths = 0, modes = 0;
    if (GetDisplayConfigBufferSizes(QDC_ALL_PATHS, &paths, &modes) != ERROR_SUCCESS) return true;
    std::vector<DISPLAYCONFIG_PATH_INFO> all(paths);
    std::vector<DISPLAYCONFIG_MODE_INFO> info(modes);
    if (QueryDisplayConfig(QDC_ALL_PATHS, &paths, all.data(), &modes, info.data(), nullptr) != ERROR_SUCCESS) return true;
    all.resize(paths);
    for (const auto& path : all)
        if (path.targetInfo.targetAvailable && !isVirtualPath(path)) return true;
    return false;
}

template <class Done> bool waitFor(Done done) {
    for (int i = 0; i < 20; ++i) {
        if (done()) return true;
        Sleep(100);
    }
    return false;
}

bool monitorOn() { return attached().monitor; }

LONG set(Topology& t, UINT32 flags) {
    return SetDisplayConfig(UINT32(t.paths.size()), t.paths.data(), UINT32(t.modes.size()), t.modes.data(), flags);
}
} // namespace

bool isVirtualPath(const DISPLAYCONFIG_PATH_INFO& path) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
    name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    name.header.size = sizeof(name);
    name.header.adapterId = path.sourceInfo.adapterId;
    name.header.id = path.sourceInfo.id;
    return DisplayConfigGetDeviceInfo(&name.header) == ERROR_SUCCESS && vdd::isVirtualOutput(name.viewGdiDeviceName);
}

bool queryActive(Topology& out) {
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT32 paths = 0, modes = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths, &modes) != ERROR_SUCCESS) return false;
        out.paths.resize(paths);
        out.modes.resize(modes);
        const LONG rc = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths, out.paths.data(), &modes, out.modes.data(), nullptr);
        if (rc == ERROR_INSUFFICIENT_BUFFER) continue; // changed in between
        out.paths.resize(paths);
        out.modes.resize(modes);
        return rc == ERROR_SUCCESS && paths > 0;
    }
    return false;
}

bool reduce(Topology& t, const std::function<bool(const DISPLAYCONFIG_PATH_INFO&)>& keep) {
    bool kept = false;
    for (auto& path : t.paths) {
        if (kept || !keep(path)) {
            path.flags &= ~DISPLAYCONFIG_PATH_ACTIVE;
            continue;
        }
        kept = true;
        const auto index = path.sourceInfo.modeInfoIdx;
        if (index < t.modes.size() && t.modes[index].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)
            t.modes[index].sourceMode.position = {0, 0}; // the primary display is at the origin
    }
    return kept;
}

bool available() { return remoteUnlockReady(); }
bool requested() { return wanted; }
bool active() { return wanted && !attached().monitor; }

void remember() {
    if (original.paths.empty() && !wanted && !marked()) queryActive(original);
}

bool begin(std::string& error) {
    if (!available()) {
        error = "Turn on Remote Unlock in the Windows PeerSeat app first.";
        return false;
    }
    syncInputDesktop();
    const auto now = attached();
    if (!now.virtualOne) {
        error = "Add a virtual display first.";
        return false;
    }
    if (!now.monitor) { // no monitor is on, so there is nothing to switch off
        if (marked()) wanted = true;
        return true;
    }
    Topology current;
    if (!queryActive(current)) {
        error = "Could not read the display layout.";
        return false;
    }
    Topology only = current;
    // Without the mark a crash could leave the monitors off, so no mark means no change.
    if (!reduce(only, isVirtualPath) || !mark()) {
        error = "Could not switch to the virtual display.";
        return false;
    }
    if (original.paths.empty()) original = current;
    if (both.paths.empty()) both = std::move(current);
    wanted = true;
    if (set(only, kApply) == ERROR_SUCCESS && waitFor([] { const auto a = attached(); return a.virtualOne && !a.monitor; }))
        return true;
    release();
    error = "Could not switch to the virtual display.";
    return false;
}

bool release() {
    if (!wanted && !marked()) return true;
    syncInputDesktop();
    bool on = monitorOn();
    if (!on && !monitorConnected()) return false; // nothing to turn on yet; do not wait for it
    if (!on && !both.paths.empty()) on = set(both, kApply) == ERROR_SUCCESS && waitFor(monitorOn);
    // Switching off was never saved, so Windows still knows the usual layout. Extending is the last resort.
    if (!on) on = SetDisplayConfig(0, nullptr, 0, nullptr, SDC_APPLY | SDC_USE_DATABASE_CURRENT) == ERROR_SUCCESS && waitFor(monitorOn);
    if (!on) on = SetDisplayConfig(0, nullptr, 0, nullptr, SDC_APPLY | SDC_TOPOLOGY_EXTEND) == ERROR_SUCCESS && waitFor(monitorOn);
    if (!on) return false; // for example no display access right now: the caller tries again
    both = {};
    wanted = false;
    RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, kKey, kMark);
    return true;
}

bool end() {
    if (original.paths.empty()) return release();
    syncInputDesktop();
    bool hadMonitor = false;
    for (const auto& path : original.paths) hadMonitor = hadMonitor || !isVirtualPath(path);
    // Saved, because attaching the virtual display was saved too.
    if (hadMonitor && monitorConnected() && set(original, kApply | SDC_SAVE_TO_DATABASE) == ERROR_SUCCESS) waitFor(monitorOn);
    if (!release()) return false;
    original = {};
    return true;
}

} // namespace tv::solo
