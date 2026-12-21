#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ho {

struct HyprMonitor {
    int id = 0;
    std::string name;
    int x = 0;
    int y = 0;
    int width = 1920;
    int height = 1080;
    double scale = 1.0;
    int transform = 0;
    std::array<int, 4> reserved{0, 0, 0, 0}; // left, top, right, bottom
    int activeWorkspaceId = 1;
    std::string activeWorkspaceName;
    int specialWorkspaceId = 0;
    std::string specialWorkspaceName;
    bool focused = false;

    bool isRotated() const { return (transform % 2) == 1; }
    double logicalWidth() const {
        double s = scale > 0.0 ? scale : 1.0;
        return static_cast<double>(isRotated() ? height : width) / s;
    }
    double logicalHeight() const {
        double s = scale > 0.0 ? scale : 1.0;
        return static_cast<double>(isRotated() ? width : height) / s;
    }
    double workAreaWidth() const {
        return std::max(1.0, logicalWidth() - reserved[0] - reserved[2]);
    }
    double workAreaHeight() const {
        return std::max(1.0, logicalHeight() - reserved[1] - reserved[3]);
    }
};

struct HyprWorkspace {
    int id = 0;
    std::string name;
    std::string monitor;
    int monitorId = -1;
    int windows = 0;
    bool hasFullscreen = false;
    std::string tiledLayout;
};

struct HyprWindow {
    std::string address;      // Normalized "0x..." lowercase hex
    uint64_t addressNum = 0;  // Numeric 64-bit address for Wayland toplevel matching
    int atX = 0;
    int atY = 0;
    int width = 100;
    int height = 100;
    int workspaceId = 1;
    std::string workspaceName;
    bool floating = false;
    bool pinned = false;
    int fullscreen = 0;
    bool hidden = false;
    bool mapped = true;
    int monitorId = -1;
    std::string windowClass;
    std::string initialClass;
    std::string title;
    bool xwayland = false;
    int focusHistoryId = 0;
};

struct HyprlandSnapshot {
    std::vector<HyprMonitor> monitors;
    std::vector<HyprWorkspace> allWorkspaces;
    std::vector<HyprWorkspace> numberedWorkspaces; // 1 <= id <= 100
    std::unordered_map<int, HyprWorkspace> workspaceById;
    std::unordered_map<int, std::string> layoutByWorkspace;
    std::vector<HyprWindow> windows;
    std::unordered_map<std::string, size_t> windowIndexByAddress;
    std::unordered_map<uint64_t, size_t> windowIndexByNum;
    HyprWorkspace activeWorkspace;
    int focusedMonitorId = 0;
    uint64_t clientsRevision = 0;

    const HyprMonitor* findMonitor(int id) const {
        for (const auto& m : monitors) {
            if (m.id == id) return &m;
        }
        return nullptr;
    }

    const HyprMonitor* findMonitorByName(const std::string& name) const {
        for (const auto& m : monitors) {
            if (m.name == name) return &m;
        }
        return nullptr;
    }

    const HyprMonitor* focusedMonitor() const {
        for (const auto& m : monitors) {
            if (m.focused) return &m;
        }
        if (!monitors.empty()) return &monitors.front();
        return nullptr;
    }

    const HyprWindow* findWindow(const std::string& address) const {
        auto it = windowIndexByAddress.find(address);
        if (it == windowIndexByAddress.end()) return nullptr;
        return &windows[it->second];
    }

    const HyprWindow* focusedTiledWindowOfWorkspace(int workspaceId) const {
        const HyprWindow* focused = nullptr;
        const HyprWindow* leftmost = nullptr;
        for (const auto& w : windows) {
            if (w.floating || w.hidden || w.workspaceId != workspaceId) continue;
            if (w.focusHistoryId == 0) {
                focused = &w;
                break;
            }
            if (!leftmost || w.atX < leftmost->atX) {
                leftmost = &w;
            }
        }
        return focused ? focused : leftmost;
    }
};

} // namespace ho
