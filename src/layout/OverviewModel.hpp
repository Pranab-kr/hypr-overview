#pragma once

#include "core/Animation.hpp"
#include "core/Config.hpp"
#include "hyprland/HyprlandTypes.hpp"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace ho {

struct Rect {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;

    bool contains(double px, double py) const {
        return px >= x && py >= y && px <= (x + w) && py <= (y + h);
    }
};

struct WorkspaceTileLayout {
    int workspaceId = 1;
    int rowIndex = 0;
    int colIndex = 0;
    int visibleRowIndex = 0;
    Rect rect;
    bool visible = true;
    bool hoveredWhileDragging = false;
    bool isActive = false;
    bool isSelected = false;
};

struct StripTileLayout {
    std::string selector;   // e.g. "name:notes", "special:stash", or "__create_special_workspace__"
    std::string label;
    bool isCreateTile = false;
    bool isActive = false;
    bool hoveredWhileDragging = false;
    Rect rect;
    Rect contentRect;
    double fitScale = 1.0;
    double baseX = 0.0;
    double baseY = 0.0;
    bool hasRenderableGeometry = false;
};

struct WorkspaceStripLayout {
    bool visible = false;
    std::string title;
    bool showLabels = false;
    bool showCreateTile = false;
    bool fitToWindows = true;
    bool onlyCurrentMonitor = true;
    std::string emptyWallpaperPath;
    Rect containerRect;
    Rect headerRect;
    double padding = 8.0;
    double titleHeight = 14.0;
    std::vector<StripTileLayout> tiles;
};

struct WindowTileLayout {
    std::string address;
    uint64_t addressNum = 0;
    const HyprWindow* window = nullptr;
    const HyprMonitor* sourceMonitor = nullptr;
    Rect targetRect;
    Rect animatedRect;
    Rect clipRect;
    double opacity = 1.0;
    int zOrder = 0;
    bool fromStrip = false;
    std::string stripSelector;
    bool scrollingPlacement = false;
    bool compactMode = false;
    bool hovered = false;
    bool pressed = false;
    bool dragging = false;
};

struct MonitorOverviewLayout {
    int monitorId = 0;
    double screenWidth = 1920.0;
    double screenHeight = 1080.0;
    double monitorScale = 1.0;
    bool monitorIsFocused = false;
    bool scrollingMode = false;

    double workspaceWidth = 0.0;
    double workspaceHeight = 0.0;
    int workspaceGroup = 0;
    int workspaceOffset = 0;
    int effectiveActiveWorkspaceId = 1;
    bool activeWorkspaceHasNumber = true;

    Rect panelRect;         // Outer background rectangle (excluding elevation shadow margin)
    Rect contentRect;       // Inner grid + strips area
    Rect indicatorRect;     // Animated active/selected workspace border rect
    bool indicatorVisible = false;

    // Scrolling strip viewport
    Rect scrollingViewportRect;
    double scrollingTotalHeight = 0.0;
    double scrollingViewY = 0.0;

    std::vector<WorkspaceTileLayout> gridTiles;
    WorkspaceStripLayout namedStrip;
    WorkspaceStripLayout specialStrip;
    std::vector<WindowTileLayout> windows; // Sorted back-to-front by zOrder

    // Tooltip state (computed for hovered window when not dragging)
    bool tooltipVisible = false;
    double tooltipOpacity = 0.0;
    double tooltipScale = 0.0;
    std::string tooltipText;
    double tooltipAnchorX = 0.0;
    double tooltipAnchorY = 0.0;
};

struct OverviewActions {
    bool closeOverview = false;
    std::optional<int> focusWorkspaceId;
    std::optional<std::string> focusWorkspaceSelector;
    std::optional<std::string> toggleSpecialWorkspace;
    std::optional<std::string> focusWindowAddress;
    std::optional<std::string> closeWindowAddress;
    struct MoveWindow {
        std::string address;
        std::string targetSelector;
        int targetWorkspaceId = -1;
        std::string targetStripSelector;
        HyprWindow windowSnapshot;
    };
    std::optional<MoveWindow> moveWindow;
};

class OverviewModel {
public:
    static constexpr const char* kCreateSpecialTarget = "__create_special_workspace__";

    OverviewModel() = default;

    // Global open/selection state (mirrors GlobalStates.qml)
    bool isOpen() const { return open_; }
    bool isSuperHeld() const { return superHeld_; }
    int selectedWorkspaceId() const { return selectedWorkspaceId_; }
    double openProgress() const { return openAnim_.value(); }
    bool isVisuallyVisible() const { return open_ || openAnim_.active() || openAnim_.value() > 0.01; }

    void setOpen(bool open, bool superHeld, uint64_t nowMs, const Config& cfg);
    void toggle(uint64_t nowMs, const Config& cfg);
    void cycleSelection(int direction, const Config& cfg, const HyprlandSnapshot& snap, uint64_t nowMs);

    // Keyboard input handling (XKB keysym)
    OverviewActions handleKeyPress(
        uint32_t keysym,
        bool shiftHeld,
        const Config& cfg,
        const HyprlandSnapshot& snap,
        uint64_t nowMs
    );
    OverviewActions handleKeyRelease(
        uint32_t keysym,
        const Config& cfg,
        const HyprlandSnapshot& snap,
        uint64_t nowMs
    );

    // Pointer input handling for a specific monitor layout
    OverviewActions handlePointerMove(int monitorId, double x, double y, uint64_t nowMs, const Config& cfg);
    OverviewActions handlePointerButton(
        int monitorId,
        uint32_t button, // BTN_LEFT = 272, BTN_RIGHT = 273, BTN_MIDDLE = 274
        bool pressed,
        double x,
        double y,
        const Config& cfg,
        const HyprlandSnapshot& snap,
        uint64_t nowMs
    );
    OverviewActions handlePointerScroll(
        int monitorId,
        double deltaY,
        const Config& cfg,
        const HyprlandSnapshot& snap,
        uint64_t nowMs
    );
    void handlePointerLeave(int monitorId, uint64_t nowMs, const Config& cfg);

    // Compute layout & advance animations for a given monitor
    MonitorOverviewLayout computeLayout(
        const HyprMonitor& monitor,
        const Config& cfg,
        const HyprlandSnapshot& snap,
        uint64_t nowMs
    );

    // Advance all active animations; returns true if any animation is still running
    bool tickAnimations(uint64_t nowMs);
    bool hasActiveAnimations() const;

    // Helpers exposed for unit testing
    static bool isSpecialWorkspaceName(const std::string& wsName);
    static bool isNamedWorkspace(int wsId, const std::string& wsName);
    static std::string stripWorkspaceSelector(const HyprWindow& win);
    static std::optional<int> trimmedCycleTarget(
        int minWorkspaceId,
        int maxWorkspaceId,
        int baseId,
        int direction,
        const Config& cfg,
        const HyprlandSnapshot& snap
    );
    static std::string nextSpecialWorkspaceName(const std::vector<std::string>& visibleSpecials);

private:
    struct WindowAnimState {
        AnimatedDouble x;
        AnimatedDouble y;
        AnimatedDouble w;
        AnimatedDouble h;
        bool initialized = false;
    };

    struct MonitorState {
        AnimatedDouble indicatorX;
        AnimatedDouble indicatorY;
        bool indicatorInit = false;
        std::vector<AnimatedDouble> rowHeights;
        AnimatedDouble scrollingViewY;
        bool scrollingViewInit = false;
        int scrollingViewRow = 0;
        int lastActiveWsId = -1;
        std::unordered_map<std::string, WindowAnimState> windowAnims;

        // Pointer / drag state per monitor
        double pointerX = -1.0;
        double pointerY = -1.0;
        bool pointerInside = false;
        std::string hoveredWindowAddr;
        AnimatedDouble tooltipAnim{0.0};
        std::string lastTooltipText;
        double lastTooltipX = 0.0;
        double lastTooltipY = 0.0;

        bool buttonDown = false;
        uint32_t downButton = 0;
        double pressX = 0.0;
        double pressY = 0.0;
        std::string pressedWindowAddr;
        bool pressedFromStrip = false;
        std::string pressedStripSelector;
        int pressedWorkspaceId = -1;
        std::string pressedTileStripSelector;
        bool pressedCreateSpecial = false;

        bool dragging = false;
        double dragOffsetX = 0.0;
        double dragOffsetY = 0.0;
        int dragFromWorkspace = -1;
        int dragTargetWorkspace = -1;
        std::string dragTargetStrip;

        MonitorOverviewLayout lastLayout;
    };

    int workspaceOffsetFor(int monitorId, const Config& cfg) const;
    int getWorkspaceRow(int workspaceId, int offset, const Config& cfg) const;
    int getWorkspaceCol(int workspaceId, int offset, const Config& cfg) const;
    int getWorkspaceInCell(int row, int col, int group, int offset, const Config& cfg) const;

    bool open_ = false;
    bool superHeld_ = true;
    int selectedWorkspaceId_ = -1;
    AnimatedDouble openAnim_{0.0};

    std::unordered_map<int, MonitorState> monitorStates_;
};

} // namespace ho
