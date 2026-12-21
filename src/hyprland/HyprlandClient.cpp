#include "hyprland/HyprlandClient.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace ho {

namespace fs = std::filesystem;

HyprlandClient::~HyprlandClient() {
    disconnect();
}

std::string HyprlandClient::normalizeAddress(const std::string& raw) {
    std::string s = raw;
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (s.rfind("0x", 0) == 0) {
        return s;
    }
    if (s.empty()) return "";
    return "0x" + s;
}

uint64_t HyprlandClient::parseAddressNum(const std::string& normalized) {
    if (normalized.empty()) return 0;
    try {
        return std::stoull(normalized, nullptr, 16);
    } catch (...) {
        return 0;
    }
}

std::string HyprlandClient::resolveSocketDir() const {
    const char* his = std::getenv("HYPRLAND_INSTANCE_SIGNATURE");
    if (!his || !*his) return "";
    const char* xdg = std::getenv("XDG_RUNTIME_DIR");
    if (xdg && *xdg) {
        std::string p = std::string(xdg) + "/hypr/" + his;
        if (fs::exists(p)) return p;
    }
    std::string legacy = std::string("/tmp/hypr/") + his;
    if (fs::exists(legacy)) return legacy;
    return (xdg && *xdg) ? (std::string(xdg) + "/hypr/" + his) : legacy;
}

bool HyprlandClient::connect() {
    disconnect();
    std::string dir = resolveSocketDir();
    if (dir.empty()) {
        std::cerr << "hypr-overview: HYPRLAND_INSTANCE_SIGNATURE not set\n";
        return false;
    }
    socket1Path_ = dir + "/.socket.sock";
    socket2Path_ = dir + "/.socket2.sock";

    if (socket2Path_.size() >= sizeof(sockaddr_un::sun_path)) {
        return false;
    }

    eventFd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (eventFd_ < 0) return false;

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, socket2Path_.c_str(), sizeof(addr.sun_path) - 1);

    if (::connect(eventFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 && errno != EINPROGRESS) {
        ::close(eventFd_);
        eventFd_ = -1;
        return false;
    }

    refreshAll();
    return true;
}

void HyprlandClient::disconnect() {
    if (eventFd_ >= 0) {
        ::close(eventFd_);
        eventFd_ = -1;
    }
    eventBuffer_.clear();
}

std::optional<std::string> HyprlandClient::sendSocket1Request(const std::string& request) {
    if (socket1Path_.empty() || socket1Path_.size() >= sizeof(sockaddr_un::sun_path)) {
        return std::nullopt;
    }

    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return std::nullopt;

    timeval tv{};
    tv.tv_sec = 1;
    tv.tv_usec = 0;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, socket1Path_.c_str(), sizeof(addr.sun_path) - 1);

    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        return std::nullopt;
    }

    size_t sent = 0;
    while (sent < request.size()) {
        ssize_t n = ::write(fd, request.data() + sent, request.size() - sent);
        if (n <= 0) {
            ::close(fd);
            return std::nullopt;
        }
        sent += static_cast<size_t>(n);
    }

    std::string response;
    char buf[8192];
    while (true) {
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n <= 0) break;
        response.append(buf, static_cast<size_t>(n));
    }
    ::close(fd);
    return response;
}

void HyprlandClient::parseMonitorsJson(const nlohmann::json& j, HyprlandSnapshot& snap) {
    if (!j.is_array()) return;
    snap.monitors.clear();
    int prevFocused = snap.focusedMonitorId;
    bool foundFocused = false;

    for (const auto& item : j) {
        if (!item.is_object()) continue;
        HyprMonitor m;
        m.id = item.value("id", 0);
        m.name = item.value("name", "");
        m.x = item.value("x", 0);
        m.y = item.value("y", 0);
        m.width = item.value("width", 1920);
        m.height = item.value("height", 1080);
        m.scale = item.value("scale", 1.0);
        m.transform = item.value("transform", 0);
        m.focused = item.value("focused", false);

        if (item.contains("reserved") && item["reserved"].is_array() && item["reserved"].size() >= 4) {
            for (size_t i = 0; i < 4; ++i) {
                m.reserved[i] = item["reserved"][i].get<int>();
            }
        }
        if (item.contains("activeWorkspace") && item["activeWorkspace"].is_object()) {
            m.activeWorkspaceId = item["activeWorkspace"].value("id", 1);
            m.activeWorkspaceName = item["activeWorkspace"].value("name", "");
        }
        if (item.contains("specialWorkspace") && item["specialWorkspace"].is_object()) {
            m.specialWorkspaceId = item["specialWorkspace"].value("id", 0);
            m.specialWorkspaceName = item["specialWorkspace"].value("name", "");
        }
        if (m.focused) {
            snap.focusedMonitorId = m.id;
            foundFocused = true;
        }
        snap.monitors.push_back(std::move(m));
    }
    if (!foundFocused && !snap.monitors.empty()) {
        snap.focusedMonitorId = prevFocused;
    }
}

void HyprlandClient::parseWorkspacesJson(const nlohmann::json& j, HyprlandSnapshot& snap) {
    if (!j.is_array()) return;
    snap.allWorkspaces.clear();
    snap.numberedWorkspaces.clear();
    snap.workspaceById.clear();
    snap.layoutByWorkspace.clear();

    for (const auto& item : j) {
        if (!item.is_object()) continue;
        HyprWorkspace ws;
        ws.id = item.value("id", 0);
        ws.name = item.value("name", "");
        ws.monitor = item.value("monitor", "");
        ws.monitorId = item.value("monitorID", -1);
        ws.windows = item.value("windows", 0);
        ws.hasFullscreen = item.value("hasfullscreen", false);
        ws.tiledLayout = item.value("tiledLayout", "");

        snap.layoutByWorkspace[ws.id] = ws.tiledLayout;
        snap.allWorkspaces.push_back(ws);
        if (ws.id >= 1 && ws.id <= 100) {
            snap.numberedWorkspaces.push_back(ws);
            snap.workspaceById[ws.id] = ws;
        }
    }
}

void HyprlandClient::parseActiveWorkspaceJson(const nlohmann::json& j, HyprlandSnapshot& snap) {
    if (!j.is_object()) return;
    snap.activeWorkspace.id = j.value("id", 1);
    snap.activeWorkspace.name = j.value("name", "");
    snap.activeWorkspace.monitor = j.value("monitor", "");
    snap.activeWorkspace.monitorId = j.value("monitorID", -1);
    snap.activeWorkspace.windows = j.value("windows", 0);
    snap.activeWorkspace.hasFullscreen = j.value("hasfullscreen", false);
    snap.activeWorkspace.tiledLayout = j.value("tiledLayout", "");
}

void HyprlandClient::parseClientsJson(const nlohmann::json& j, HyprlandSnapshot& snap) {
    if (!j.is_array()) return;
    snap.windows.clear();
    snap.windowIndexByAddress.clear();
    snap.windowIndexByNum.clear();

    for (const auto& item : j) {
        if (!item.is_object()) continue;
        HyprWindow w;
        w.address = normalizeAddress(item.value("address", ""));
        w.addressNum = parseAddressNum(w.address);
        if (item.contains("at") && item["at"].is_array() && item["at"].size() >= 2) {
            w.atX = item["at"][0].get<int>();
            w.atY = item["at"][1].get<int>();
        }
        if (item.contains("size") && item["size"].is_array() && item["size"].size() >= 2) {
            w.width = item["size"][0].get<int>();
            w.height = item["size"][1].get<int>();
        }
        if (item.contains("workspace") && item["workspace"].is_object()) {
            w.workspaceId = item["workspace"].value("id", 1);
            w.workspaceName = item["workspace"].value("name", "");
        }
        w.floating = item.value("floating", false);
        w.pinned = item.value("pinned", false);
        if (item.contains("fullscreen")) {
            if (item["fullscreen"].is_number_integer()) {
                w.fullscreen = item["fullscreen"].get<int>();
            } else if (item["fullscreen"].is_boolean()) {
                w.fullscreen = item["fullscreen"].get<bool>() ? 1 : 0;
            }
        }
        w.hidden = item.value("hidden", false);
        w.mapped = item.value("mapped", true);
        w.monitorId = item.value("monitor", -1);
        w.windowClass = item.value("class", "");
        w.initialClass = item.value("initialClass", "");
        w.title = item.value("title", "");
        w.xwayland = item.value("xwayland", false);
        w.focusHistoryId = item.value("focusHistoryID", 0);

        size_t idx = snap.windows.size();
        snap.windowIndexByAddress[w.address] = idx;
        if (w.addressNum != 0) {
            snap.windowIndexByNum[w.addressNum] = idx;
        }
        snap.windows.push_back(std::move(w));
    }
    snap.clientsRevision += 1;
}

void HyprlandClient::refreshMonitors() {
    int prevFocused = snapshot_.focusedMonitorId;
    if (auto resp = sendSocket1Request("j/monitors")) {
        try {
            parseMonitorsJson(nlohmann::json::parse(*resp), snapshot_);
            if (snapshot_.focusedMonitorId != prevFocused && callbacks_.onFocusedMonitorChanged) {
                callbacks_.onFocusedMonitorChanged(snapshot_.focusedMonitorId);
            }
        } catch (...) {}
    }
}

void HyprlandClient::refreshWorkspaces() {
    if (auto resp = sendSocket1Request("j/workspaces")) {
        try {
            parseWorkspacesJson(nlohmann::json::parse(*resp), snapshot_);
        } catch (...) {}
    }
    if (auto resp = sendSocket1Request("j/activeworkspace")) {
        try {
            parseActiveWorkspaceJson(nlohmann::json::parse(*resp), snapshot_);
        } catch (...) {}
    }
}

void HyprlandClient::refreshWindows() {
    if (auto resp = sendSocket1Request("j/clients")) {
        try {
            parseClientsJson(nlohmann::json::parse(*resp), snapshot_);
        } catch (...) {}
    }
}

void HyprlandClient::refreshAll() {
    refreshMonitors();
    refreshWorkspaces();
    refreshWindows();
    if (callbacks_.onStateUpdated) {
        callbacks_.onStateUpdated();
    }
}

void HyprlandClient::schedulePending(bool windows, bool monitors, bool workspaces, uint64_t nowMs) {
    pendingWindows_ = pendingWindows_ || windows;
    pendingMonitors_ = pendingMonitors_ || monitors;
    pendingWorkspaces_ = pendingWorkspaces_ || workspaces;
    pendingFlushAtMs_ = nowMs + static_cast<uint64_t>(debounceMs_);
}

void HyprlandClient::handleEventLine(const std::string& line, uint64_t nowMs) {
    size_t sep = line.find(">>");
    if (sep == std::string::npos) return;
    std::string eventName = line.substr(0, sep);

    if (eventName == "openlayer" || eventName == "closelayer" || eventName == "screencast") {
        return;
    }

    if (eventName == "openwindow" || eventName == "closewindow" ||
        eventName == "movewindow" || eventName == "movewindowv2" ||
        eventName == "windowtitle" || eventName == "windowtitlev2" ||
        eventName == "changefloatingmode" || eventName == "fullscreen" ||
        eventName == "pin") {
        schedulePending(true, false, true, nowMs);
        if ((eventName == "openwindow" || eventName == "closewindow" ||
             eventName == "movewindow" || eventName == "movewindowv2") &&
            callbacks_.onWindowEvent) {
            callbacks_.onWindowEvent(eventName);
        }
        return;
    }

    if (eventName == "workspace" || eventName == "workspacev2" ||
        eventName == "activespecial" || eventName == "activespecialv2" ||
        eventName == "focusedmon" || eventName == "focusedmonv2" ||
        eventName == "activewindow" || eventName == "activewindowv2") {
        // activewindow refreshes client list too (focusHistoryID for scrolling layout anchors)
        schedulePending(true, true, true, nowMs);
        return;
    }

    if (eventName.rfind("monitor", 0) == 0 || eventName == "configreloaded" ||
        eventName == "createworkspace" || eventName == "createworkspacev2" ||
        eventName == "destroyworkspace" || eventName == "destroyworkspacev2" ||
        eventName == "renameworkspace" || eventName == "moveworkspace" ||
        eventName == "moveworkspacev2") {
        schedulePending(true, true, true, nowMs);
        return;
    }
}

void HyprlandClient::processEvents(uint64_t nowMs) {
    if (eventFd_ < 0) return;

    char buf[4096];
    while (true) {
        ssize_t n = ::read(eventFd_, buf, sizeof(buf));
        if (n > 0) {
            eventBuffer_.append(buf, static_cast<size_t>(n));
        } else if (n == 0) {
            // Reconnect on compositor restart
            disconnect();
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            disconnect();
            return;
        }
    }

    size_t pos = 0;
    while (true) {
        size_t nl = eventBuffer_.find('\n', pos);
        if (nl == std::string::npos) break;
        std::string line = eventBuffer_.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        handleEventLine(line, nowMs);
        pos = nl + 1;
    }
    if (pos > 0) {
        eventBuffer_.erase(0, pos);
    }

    if (debounceMs_ == 0) {
        tick(nowMs);
    }
}

void HyprlandClient::tick(uint64_t nowMs) {
    if ((pendingWindows_ || pendingMonitors_ || pendingWorkspaces_) && nowMs >= pendingFlushAtMs_) {
        bool doMon = pendingMonitors_;
        bool doWs = pendingWorkspaces_;
        bool doWin = pendingWindows_;
        pendingMonitors_ = false;
        pendingWorkspaces_ = false;
        pendingWindows_ = false;

        if (doMon) refreshMonitors();
        if (doWs) refreshWorkspaces();
        if (doWin) refreshWindows();

        if (callbacks_.onStateUpdated) {
            callbacks_.onStateUpdated();
        }
    }

    // Floating restore polling (handles compositors where moving a floating window temporarily re-tiles it)
    if (floatingRestore_ && nowMs >= floatingRestore_->nextAttemptMs) {
        auto& fr = *floatingRestore_;
        if (fr.attempts > 12) {
            floatingRestore_.reset();
            return;
        }
        bool fresh = snapshot_.clientsRevision > fr.startRevision;
        const HyprWindow* win = snapshot_.findWindow(fr.address);
        if (fresh) {
            if (!win) {
                floatingRestore_.reset();
                return;
            }
            if (win->floating) {
                moveWindowExact(fr.address, fr.targetX, fr.targetY);
                floatingRestore_.reset();
                return;
            }
        }
        setWindowFloating(fr.address);
        fr.attempts += 1;
        fr.nextAttemptMs = nowMs + 150;
    }
}

bool HyprlandClient::dispatch(const std::string& command) {
    auto resp = sendSocket1Request("dispatch " + command);
    return resp.has_value();
}

bool HyprlandClient::focusWorkspace(int workspaceId) {
    return dispatch("workspace " + std::to_string(workspaceId));
}

bool HyprlandClient::focusWorkspaceSelector(const std::string& selector) {
    return dispatch("workspace " + selector);
}

bool HyprlandClient::toggleSpecialWorkspace(const std::string& name) {
    return dispatch("togglespecialworkspace " + name);
}

bool HyprlandClient::focusWindow(const std::string& address) {
    return dispatch("focuswindow address:" + address);
}

bool HyprlandClient::closeWindow(const std::string& address) {
    return dispatch("closewindow address:" + address);
}

bool HyprlandClient::moveWindowSilent(const std::string& targetWorkspaceSelector, const std::string& address) {
    return dispatch("movetoworkspacesilent " + targetWorkspaceSelector + ",address:" + address);
}

bool HyprlandClient::setWindowFloating(const std::string& address) {
    return dispatch("setfloating address:" + address);
}

bool HyprlandClient::moveWindowExact(const std::string& address, int x, int y) {
    return dispatch("movewindowpixel exact " + std::to_string(x) + " " + std::to_string(y) + ",address:" + address);
}

void HyprlandClient::scheduleFloatingRestore(
    const HyprWindow& win,
    int targetWorkspaceId,
    const std::string& targetStripWorkspace,
    uint64_t nowMs
) {
    if (!win.floating) return;
    const HyprMonitor* srcMon = snapshot_.findMonitor(win.monitorId);
    int relX = win.atX - (srcMon ? (srcMon->x + srcMon->reserved[0]) : 0);
    int relY = win.atY - (srcMon ? (srcMon->y + srcMon->reserved[1]) : 0);

    const HyprMonitor* targetMon = srcMon;
    if (targetStripWorkspace.rfind("name:", 0) == 0) {
        std::string targetName = targetStripWorkspace.substr(5);
        for (const auto& ws : snapshot_.allWorkspaces) {
            if (ws.name == targetName) {
                if (const auto* m = snapshot_.findMonitorByName(ws.monitor)) {
                    targetMon = m;
                }
                break;
            }
        }
    } else if (targetStripWorkspace.empty() && targetWorkspaceId >= 1) {
        for (const auto& m : snapshot_.monitors) {
            if (m.activeWorkspaceId == targetWorkspaceId) {
                targetMon = &m;
                break;
            }
        }
    }

    FloatingRestoreState st;
    st.address = win.address;
    st.targetX = (targetMon ? (targetMon->x + targetMon->reserved[0]) : 0) + relX;
    st.targetY = (targetMon ? (targetMon->y + targetMon->reserved[1]) : 0) + relY;
    st.startRevision = snapshot_.clientsRevision;
    st.nextAttemptMs = nowMs + 150;
    st.attempts = 0;
    floatingRestore_ = st;
}

} // namespace ho
