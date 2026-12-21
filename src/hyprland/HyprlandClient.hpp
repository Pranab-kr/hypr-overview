#pragma once

#include "hyprland/HyprlandTypes.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace ho {

struct FloatingRestoreState {
    std::string address;
    int targetX = 0;
    int targetY = 0;
    uint64_t startRevision = 0;
    uint64_t nextAttemptMs = 0;
    int attempts = 0;
};

class HyprlandClient {
public:
    struct Callbacks {
        std::function<void()> onStateUpdated;
        std::function<void(const std::string& eventName)> onWindowEvent;
        std::function<void(int monitorId)> onFocusedMonitorChanged;
    };

    HyprlandClient() = default;
    ~HyprlandClient();

    HyprlandClient(const HyprlandClient&) = delete;
    HyprlandClient& operator=(const HyprlandClient&) = delete;

    bool connect();
    void disconnect();

    int eventFd() const { return eventFd_; }
    bool isConnected() const { return eventFd_ >= 0; }

    void setCallbacks(Callbacks cb) { callbacks_ = std::move(cb); }
    void setDebounceMs(int ms) { debounceMs_ = std::max(0, ms); }

    // Query fresh state immediately from Hyprland .socket.sock
    void refreshAll();
    void refreshWindows();
    void refreshWorkspaces();
    void refreshMonitors();

    // Process incoming events from .socket2.sock (non-blocking)
    void processEvents(uint64_t nowMs);

    // Flush debounced refreshes & floating window restore polling
    void tick(uint64_t nowMs);

    // Direct Hyprland dispatchers over .socket.sock (no hyprctl subprocess!)
    bool dispatch(const std::string& command);
    bool focusWorkspace(int workspaceId);
    bool focusWorkspaceSelector(const std::string& selector);
    bool toggleSpecialWorkspace(const std::string& name);
    bool focusWindow(const std::string& address);
    bool closeWindow(const std::string& address);
    bool moveWindowSilent(const std::string& targetWorkspaceSelector, const std::string& address);
    bool setWindowFloating(const std::string& address);
    bool moveWindowExact(const std::string& address, int x, int y);

    // Floating window geometry restore helper (mirrors OverviewWidget.qml captureFloatingForMove)
    void scheduleFloatingRestore(
        const HyprWindow& win,
        int targetWorkspaceId,
        const std::string& targetStripWorkspace,
        uint64_t nowMs
    );

    const HyprlandSnapshot& snapshot() const { return snapshot_; }

    // Parsing helpers exposed for unit testing
    static std::string normalizeAddress(const std::string& raw);
    static uint64_t parseAddressNum(const std::string& normalized);
    static void parseMonitorsJson(const nlohmann::json& j, HyprlandSnapshot& snap);
    static void parseWorkspacesJson(const nlohmann::json& j, HyprlandSnapshot& snap);
    static void parseActiveWorkspaceJson(const nlohmann::json& j, HyprlandSnapshot& snap);
    static void parseClientsJson(const nlohmann::json& j, HyprlandSnapshot& snap);

private:
    std::optional<std::string> sendSocket1Request(const std::string& request);
    std::string resolveSocketDir() const;
    void handleEventLine(const std::string& line, uint64_t nowMs);
    void schedulePending(bool windows, bool monitors, bool workspaces, uint64_t nowMs);

    std::string socket1Path_;
    std::string socket2Path_;
    int eventFd_ = -1;
    std::string eventBuffer_;

    HyprlandSnapshot snapshot_;
    Callbacks callbacks_;

    int debounceMs_ = 40;
    bool pendingWindows_ = false;
    bool pendingMonitors_ = false;
    bool pendingWorkspaces_ = false;
    uint64_t pendingFlushAtMs_ = 0;

    std::optional<FloatingRestoreState> floatingRestore_;
};

} // namespace ho
