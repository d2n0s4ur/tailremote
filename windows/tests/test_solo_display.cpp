// Pure checks of the layout that is sent to Windows. Never changes a display.
#include "SoloDisplay.h"
#include <cstdio>

using namespace tv::solo;

static int failures = 0;
static void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

static Topology desk(int count) {
    Topology t;
    for (int i = 0; i < count; ++i) {
        DISPLAYCONFIG_MODE_INFO mode{};
        mode.infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
        mode.sourceMode.width = 1920;
        mode.sourceMode.height = 1080;
        mode.sourceMode.position = {i * 1920, 40 * i};
        t.modes.push_back(mode);
        DISPLAYCONFIG_PATH_INFO path{};
        path.sourceInfo.id = UINT32(i);
        path.sourceInfo.modeInfoIdx = UINT32(i);
        path.flags = DISPLAYCONFIG_PATH_ACTIVE;
        t.paths.push_back(path);
    }
    return t;
}
static bool on(const DISPLAYCONFIG_PATH_INFO& path) { return path.flags & DISPLAYCONFIG_PATH_ACTIVE; }

int main() {
    auto t = desk(3);
    check(reduce(t, [](const auto& p) { return p.sourceInfo.id == 2; }), "keeps the chosen display");
    check(!on(t.paths[0]) && !on(t.paths[1]) && on(t.paths[2]), "switches the others off");
    check(t.modes[2].sourceMode.position.x == 0 && t.modes[2].sourceMode.position.y == 0, "the kept one becomes primary");
    check(t.modes[2].sourceMode.width == 1920, "keeps its size");

    t = desk(2);
    check(!reduce(t, [](const auto&) { return false; }), "refuses to switch everything off");

    t = desk(2);
    check(reduce(t, [](const auto&) { return true; }) && on(t.paths[0]) && !on(t.paths[1]), "keeps only one");

    t = desk(1);
    t.paths[0].sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    check(reduce(t, [](const auto&) { return true; }), "a path without a mode is safe");

    std::printf(failures ? "%d failed\n" : "PASS\n", failures);
    return failures != 0;
}
