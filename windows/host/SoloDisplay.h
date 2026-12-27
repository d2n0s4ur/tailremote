#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <vector>

// Uses the virtual display as the only display while someone is connected, so that every window moves
// there. Switching the monitors off is temporary: it is never saved to the display database, a restart
// undoes it, and a registry mark lets the next start of the host undo it after a crash.
//
// Callers hold displayModeMutex.
namespace tv::solo {

struct Topology {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
};
// Switches off every path `keep` does not name, and moves the kept one to the origin.
// False if there is nothing to keep.
bool reduce(Topology& topology, const std::function<bool(const DISPLAYCONFIG_PATH_INFO&)>& keep);
bool queryActive(Topology& out);
bool isVirtualPath(const DISPLAYCONFIG_PATH_INFO& path);

// Needs Remote Unlock: only then can the host bring the monitors back from the lock screen.
bool available();
// Keeps the present layout for end(). Call before the virtual display is attached for this purpose.
void remember();
// Switches the monitors off. The virtual display must be attached.
bool begin(std::string& error);
// Turns the monitors on again, next to the virtual display.
bool release();
// Also puts back the remembered layout. False if that has to be tried again later. Safe at any time.
bool end();
// Requested and in effect.
bool active();
bool requested();

} // namespace tv::solo
