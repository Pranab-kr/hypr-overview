#include "layout/OverviewModel.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <set>

// XKB keysym constants (avoids pulling xkbcommon headers into core library)
namespace {
constexpr uint32_t kKeyEscape   = 0xff1b;
constexpr uint32_t kKeyReturn   = 0xff0d;
constexpr uint32_t kKeyKPEnter  = 0xff8d;
constexpr uint32_t kKeyTab      = 0xff09;
constexpr uint32_t kKeyBacktab  = 0xfe20;
constexpr uint32_t kKeyLeft     = 0xff51;
constexpr uint32_t kKeyUp       = 0xff52;
constexpr uint32_t kKeyRight    = 0xff53;
constexpr uint32_t kKeyDown     = 0xff54;
constexpr uint32_t kKeySuperL   = 0xffeb;
constexpr uint32_t kKeySuperR   = 0xffec;
constexpr uint32_t kKeyMetaL    = 0xffe7;
constexpr uint32_t kKeyMetaR    = 0xffe8;

constexpr uint32_t kBtnLeft     = 272;
constexpr uint32_t kBtnMiddle   = 274;
constexpr double   kDragThresh  = 6.0;

std::string trimStr(const std::string& s) {
    auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string toLowerStr(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

bool isSuperKey(uint32_t keysym) {
    return keysym == kKeySuperL || keysym == kKeySuperR || keysym == kKeyMetaL || keysym == kKeyMetaR;
}

} // namespace

namespace ho {

bool OverviewModel::isSpecialWorkspaceName(const std::string& wsName) {
    return wsName.rfind("special:", 0) == 0;
}

bool OverviewModel::isNamedWorkspace(int wsId, const std::string& wsName) {
    return !wsName.empty() && !isSpecialWorkspaceName(wsName) && !(wsId >= 1);
}

std::string OverviewModel::stripWorkspaceSelector(const HyprWindow& win) {
    if (isSpecialWorkspaceName(win.workspaceName)) {
        return win.workspaceName;
    }
    if (isNamedWorkspace(win.workspaceId, win.workspaceName)) {
        return "name:" + win.workspaceName;
    }
    return "";
}

std::string OverviewModel::nextSpecialWorkspaceName(const std::vector<std::string>& visibleSpecials) {
    std::set<std::string> taken;
    for (const auto& name : visibleSpecials) {
        taken.insert(toLowerStr(trimStr(name)));
    }
    if (!taken.count("stash")) return "stash";
    int idx = 2;
    while (taken.count("stash-" + std::to_string(idx))) {
        ++idx;
    }
    return "stash-" + std::to_string(idx);
}

int OverviewModel::workspaceOffsetFor(int monitorId, const Config& cfg) const {
    if (!cfg.overview.useWorkspaceMap) return 0;
    if (monitorId >= 0 && static_cast<size_t>(monitorId) < cfg.overview.workspaceMap.size()) {
        return cfg.overview.workspaceMap[static_cast<size_t>(monitorId)];
    }
    return 0;
}

int OverviewModel::getWorkspaceRow(int workspaceId, int offset, const Config& cfg) const {
    int cols = std::max(1, cfg.overview.columns);
    int rows = std::max(1, cfg.overview.rows);
    int adjusted = workspaceId - offset;
    int normalRow = ((adjusted - 1) / cols) % rows;
    if (normalRow < 0) normalRow += rows;
    return cfg.overview.orderBottomUp ? (rows - normalRow - 1) : normalRow;
}

int OverviewModel::getWorkspaceCol(int workspaceId, int offset, const Config& cfg) const {
    int cols = std::max(1, cfg.overview.columns);
    int adjusted = workspaceId - offset;
    int normalCol = (adjusted - 1) % cols;
    if (normalCol < 0) normalCol += cols;
    return cfg.overview.orderRightLeft ? (cols - normalCol - 1) : normalCol;
}

int OverviewModel::getWorkspaceInCell(int row, int col, int group, int offset, const Config& cfg) const {
    int rows = std::max(1, cfg.overview.rows);
    int cols = std::max(1, cfg.overview.columns);
    int mappedRow = cfg.overview.orderBottomUp ? (rows - row - 1) : row;
    int mappedCol = cfg.overview.orderRightLeft ? (cols - col - 1) : col;
    return group * (rows * cols) + mappedRow * cols + mappedCol + 1 + offset;
}

std::optional<int> OverviewModel::trimmedCycleTarget(
    int minWorkspaceId,
    int maxWorkspaceId,
    int baseId,
    int direction,
    const Config& cfg,
    const HyprlandSnapshot& snap
) {
    int emptiesLeft = cfg.overview.cycleEmptyWorkspaces;
    if (emptiesLeft < 0) return std::nullopt;

    const HyprMonitor* fm = snap.focusedMonitor();
    int activeId = fm ? fm->activeWorkspaceId : -1;

    int lastUsed = minWorkspaceId - 1;
    for (int id = minWorkspaceId; id <= maxWorkspaceId; ++id) {
        int winCount = 0;
        if (auto it = snap.workspaceById.find(id); it != snap.workspaceById.end()) {
            winCount = it->second.windows;
        }
        if (id == activeId || winCount > 0) {
            lastUsed = id;
        }
    }

    std::vector<int> candidates;
    for (int id = minWorkspaceId; id <= maxWorkspaceId; ++id) {
        if (id <= lastUsed || id == baseId) {
            candidates.push_back(id);
        } else if (emptiesLeft > 0) {
            --emptiesLeft;
            candidates.push_back(id);
        }
    }
    if (candidates.empty()) return minWorkspaceId;

    auto it = std::find(candidates.begin(), candidates.end(), baseId);
    int idx = (it == candidates.end()) ? 0 : static_cast<int>(it - candidates.begin());
    int n = static_cast<int>(candidates.size());
    return candidates[((idx + direction) % n + n) % n];
}

void OverviewModel::setOpen(bool open, bool superHeld, uint64_t nowMs, const Config& cfg) {
    if (open) {
        superHeld_ = superHeld;
        if (!superHeld_) {
            selectedWorkspaceId_ = -1;
        }
        if (!open_) {
            open_ = true;
            openAnim_.animateTo(1.0, cfg.appearance.animation.duration.elementMoveFast, CubicBezier::expressiveEffects(), nowMs);
            for (auto& [_, ms] : monitorStates_) {
                ms.dragging = false;
                ms.buttonDown = false;
                ms.hoveredWindowAddr.clear();
                ms.tooltipAnim.snap(0.0);
                ms.indicatorInit = false;
                ms.scrollingViewInit = false;
            }
        }
    } else {
        if (open_) {
            open_ = false;
            selectedWorkspaceId_ = -1;
            openAnim_.animateTo(0.0, std::max(80, cfg.appearance.animation.duration.elementMoveFast / 2), CubicBezier::expressiveEffects(), nowMs);
            for (auto& [_, ms] : monitorStates_) {
                ms.dragging = false;
                ms.buttonDown = false;
                ms.dragTargetWorkspace = -1;
                ms.dragTargetStrip.clear();
            }
        }
    }
}

void OverviewModel::toggle(uint64_t nowMs, const Config& cfg) {
    setOpen(!open_, false, nowMs, cfg);
}

void OverviewModel::cycleSelection(int direction, const Config& cfg, const HyprlandSnapshot& snap, uint64_t nowMs) {
    if (!open_) {
        setOpen(true, true, nowMs, cfg);
    } else {
        superHeld_ = true;
    }

    bool scrollingMode = cfg.overview.scrolling.enable;
    int rows = scrollingMode ? std::max(1, cfg.overview.scrolling.workspaceCount) : std::max(1, cfg.overview.rows);
    int cols = scrollingMode ? 1 : std::max(1, cfg.overview.columns);
    int perGroup = rows * cols;

    const HyprMonitor* fm = snap.focusedMonitor();
    int focusedMonId = fm ? fm->id : 0;
    int offset = workspaceOffsetFor(focusedMonId, cfg);
    int rawBase = selectedWorkspaceId_ >= 0
        ? selectedWorkspaceId_
        : (fm ? fm->activeWorkspaceId : 1);
    int baseId = rawBase >= 1 ? rawBase : (offset + 1);
    int group = static_cast<int>(std::floor(static_cast<double>(baseId - offset - 1) / perGroup));
    int minWs = group * perGroup + 1 + offset;
    int maxWs = minWs + perGroup - 1;

    if (auto trimmed = trimmedCycleTarget(minWs, maxWs, baseId, direction, cfg, snap)) {
        selectedWorkspaceId_ = *trimmed;
    } else {
        int next = baseId + direction;
        if (next > maxWs) next = minWs;
        else if (next < minWs) next = maxWs;
        selectedWorkspaceId_ = next;
    }

    if (scrollingMode && fm) {
        auto& ms = monitorStates_[fm->id];
        int row = std::clamp(selectedWorkspaceId_ - 1 - offset, 0, rows - 1);
        ms.scrollingViewRow = row;
    }
}

OverviewActions OverviewModel::handleKeyRelease(
    uint32_t keysym,
    const Config& cfg,
    const HyprlandSnapshot& /*snap*/,
    uint64_t nowMs
) {
    OverviewActions act;
    if (!open_) return act;
    if (isSuperKey(keysym)) {
        superHeld_ = false;
        if (selectedWorkspaceId_ >= 0) {
            act.focusWorkspaceId = selectedWorkspaceId_;
            act.closeOverview = true;
            setOpen(false, false, nowMs, cfg);
        }
    }
    return act;
}

OverviewActions OverviewModel::handleKeyPress(
    uint32_t keysym,
    bool shiftHeld,
    const Config& cfg,
    const HyprlandSnapshot& snap,
    uint64_t nowMs
) {
    OverviewActions act;
    if (!open_) return act;

    if (isSuperKey(keysym)) {
        superHeld_ = true;
        return act;
    }
    if (keysym == kKeyEscape) {
        selectedWorkspaceId_ = -1;
        setOpen(false, false, nowMs, cfg);
        act.closeOverview = true;
        return act;
    }
    if (keysym == kKeyReturn || keysym == kKeyKPEnter) {
        if (selectedWorkspaceId_ >= 0) {
            act.focusWorkspaceId = selectedWorkspaceId_;
        }
        setOpen(false, false, nowMs, cfg);
        act.closeOverview = true;
        return act;
    }

    bool scrollingMode = cfg.overview.scrolling.enable;
    int rows = scrollingMode ? std::max(1, cfg.overview.scrolling.workspaceCount) : std::max(1, cfg.overview.rows);
    int cols = scrollingMode ? 1 : std::max(1, cfg.overview.columns);
    int perGroup = rows * cols;

    const HyprMonitor* fm = snap.focusedMonitor();
    int focusedMonId = fm ? fm->id : 0;
    int offset = workspaceOffsetFor(focusedMonId, cfg);
    int rawActive = selectedWorkspaceId_ >= 0
        ? selectedWorkspaceId_
        : (fm ? fm->activeWorkspaceId : 1);
    int currentId = rawActive >= 1 ? rawActive : (offset + 1);
    int group = static_cast<int>(std::floor(static_cast<double>(currentId - offset - 1) / perGroup));
    int minWs = group * perGroup + 1 + offset;
    int maxWs = minWs + perGroup - 1;

    bool revCols = cfg.overview.orderRightLeft;
    bool revRows = cfg.overview.orderBottomUp;
    int clampedIdx = std::clamp(currentId - minWs, 0, perGroup - 1);
    int curNormalRow = clampedIdx / cols;
    int curNormalCol = clampedIdx % cols;

    auto toVisRow = [&](int r) { return revRows ? (rows - r - 1) : r; };
    auto toVisCol = [&](int c) { return revCols ? (cols - c - 1) : c; };
    auto toNormRow = [&](int r) { return revRows ? (rows - r - 1) : r; };
    auto toNormCol = [&](int c) { return revCols ? (cols - c - 1) : c; };

    int targetVisRow = toVisRow(curNormalRow);
    int targetVisCol = toVisCol(curNormalCol);
    std::optional<int> targetId;
    bool arrowMoved = false;

    bool isTab = (keysym == kKeyTab);
    bool isBacktab = (keysym == kKeyBacktab) || (isTab && shiftHeld);

    if (isBacktab) {
        targetId = trimmedCycleTarget(minWs, maxWs, currentId, -1, cfg, snap)
            .value_or(minWs + (clampedIdx - 1 + perGroup) % perGroup);
    } else if (isTab) {
        targetId = trimmedCycleTarget(minWs, maxWs, currentId, 1, cfg, snap)
            .value_or(minWs + (clampedIdx + 1) % perGroup);
    } else if (keysym == kKeyLeft || keysym == 'h' || keysym == 'H') {
        targetVisCol = (targetVisCol - 1 + cols) % cols;
        arrowMoved = true;
    } else if (keysym == kKeyRight || keysym == 'l' || keysym == 'L') {
        targetVisCol = (targetVisCol + 1) % cols;
        arrowMoved = true;
    } else if (keysym == kKeyUp || keysym == 'k' || keysym == 'K') {
        targetVisRow = (targetVisRow - 1 + rows) % rows;
        arrowMoved = true;
    } else if (keysym == kKeyDown || keysym == 'j' || keysym == 'J') {
        targetVisRow = (targetVisRow + 1) % rows;
        arrowMoved = true;
    } else if (keysym >= '1' && keysym <= '9') {
        int pos = static_cast<int>(keysym - '0');
        if (pos <= perGroup) targetId = minWs + pos - 1;
    } else if (keysym == '0') {
        if (perGroup >= 10) targetId = minWs + 9;
    }

    if (!targetId && arrowMoved) {
        int nr = toNormRow(targetVisRow);
        int nc = toNormCol(targetVisCol);
        targetId = minWs + nr * cols + nc;
    }

    if (targetId) {
        int clampedTarget = std::clamp(*targetId, minWs, maxWs);
        selectedWorkspaceId_ = clampedTarget;
        if (scrollingMode && fm) {
            monitorStates_[fm->id].scrollingViewRow = std::clamp(clampedTarget - 1 - offset, 0, rows - 1);
        }
        if (!superHeld_) {
            act.focusWorkspaceId = clampedTarget;
        }
    }

    return act;
}

OverviewActions OverviewModel::handlePointerMove(int monitorId, double x, double y, uint64_t nowMs, const Config& cfg) {
    OverviewActions act;
    auto& ms = monitorStates_[monitorId];
    ms.pointerX = x;
    ms.pointerY = y;
    ms.pointerInside = true;

    const auto& layout = ms.lastLayout;

    // Start dragging once pointer moves past threshold on a pressed window
    if (ms.buttonDown && ms.downButton == kBtnLeft && !ms.pressedWindowAddr.empty() && !layout.scrollingMode) {
        double dx = x - ms.pressX;
        double dy = y - ms.pressY;
        if (!ms.dragging && std::hypot(dx, dy) >= kDragThresh) {
            ms.dragging = true;
            ms.hoveredWindowAddr.clear();
            ms.tooltipAnim.animateTo(0.0, cfg.appearance.animation.duration.elementMoveFast, CubicBezier::expressiveEffects(), nowMs);
        }
    }

    if (ms.dragging) {
        ms.dragTargetWorkspace = -1;
        ms.dragTargetStrip.clear();

        // Hit-test grid tiles
        for (const auto& tile : layout.gridTiles) {
            if (tile.visible && tile.rect.contains(x, y)) {
                ms.dragTargetWorkspace = tile.workspaceId;
                break;
            }
        }
        // Hit-test named strip
        if (ms.dragTargetWorkspace == -1 && layout.namedStrip.visible) {
            for (const auto& tile : layout.namedStrip.tiles) {
                if (tile.rect.contains(x, y)) {
                    ms.dragTargetStrip = tile.selector;
                    break;
                }
            }
        }
        // Hit-test special strip
        if (ms.dragTargetWorkspace == -1 && ms.dragTargetStrip.empty() && layout.specialStrip.visible) {
            for (const auto& tile : layout.specialStrip.tiles) {
                if (tile.rect.contains(x, y)) {
                    ms.dragTargetStrip = tile.selector;
                    break;
                }
            }
        }
        return act;
    }

    // Hover detection (top-most window first)
    std::string newHover;
    for (auto it = layout.windows.rbegin(); it != layout.windows.rend(); ++it) {
        if (it->animatedRect.contains(x, y)) {
            newHover = it->address;
            break;
        }
    }

    if (newHover != ms.hoveredWindowAddr) {
        ms.hoveredWindowAddr = newHover;
        if (!newHover.empty()) {
            ms.tooltipAnim.animateTo(1.0, cfg.appearance.animation.duration.elementMoveFast, CubicBezier::expressiveEffects(), nowMs);
        } else {
            ms.tooltipAnim.animateTo(0.0, cfg.appearance.animation.duration.elementMoveFast, CubicBezier::expressiveEffects(), nowMs);
        }
    }

    return act;
}

OverviewActions OverviewModel::handlePointerButton(
    int monitorId,
    uint32_t button,
    bool pressed,
    double x,
    double y,
    const Config& cfg,
    const HyprlandSnapshot& snap,
    uint64_t nowMs
) {
    OverviewActions act;
    if (!open_) return act;

    auto& ms = monitorStates_[monitorId];
    ms.pointerX = x;
    ms.pointerY = y;
    const auto& layout = ms.lastLayout;

    if (pressed) {
        ms.buttonDown = true;
        ms.downButton = button;
        ms.pressX = x;
        ms.pressY = y;
        ms.pressedWindowAddr.clear();
        ms.pressedFromStrip = false;
        ms.pressedStripSelector.clear();
        ms.pressedWorkspaceId = -1;
        ms.pressedTileStripSelector.clear();
        ms.pressedCreateSpecial = false;

        // 1. Check windows (top-most first)
        for (auto it = layout.windows.rbegin(); it != layout.windows.rend(); ++it) {
            if (it->animatedRect.contains(x, y)) {
                ms.pressedWindowAddr = it->address;
                ms.pressedFromStrip = it->fromStrip;
                ms.pressedStripSelector = it->stripSelector;
                ms.dragOffsetX = x - it->animatedRect.x;
                ms.dragOffsetY = y - it->animatedRect.y;
                ms.dragFromWorkspace = it->window ? it->window->workspaceId : -1;
                return act;
            }
        }

        // 2. Check grid workspace tiles
        for (const auto& tile : layout.gridTiles) {
            if (tile.visible && tile.rect.contains(x, y)) {
                ms.pressedWorkspaceId = tile.workspaceId;
                return act;
            }
        }

        // 3. Check named strip tiles
        if (layout.namedStrip.visible) {
            for (const auto& tile : layout.namedStrip.tiles) {
                if (tile.rect.contains(x, y)) {
                    ms.pressedTileStripSelector = tile.selector;
                    return act;
                }
            }
        }

        // 4. Check special strip tiles
        if (layout.specialStrip.visible) {
            for (const auto& tile : layout.specialStrip.tiles) {
                if (tile.rect.contains(x, y)) {
                    if (tile.isCreateTile) {
                        ms.pressedCreateSpecial = true;
                    } else {
                        ms.pressedTileStripSelector = tile.selector;
                    }
                    return act;
                }
            }
        }

        // 5. Outside panel click -> close if closeOnFocusLoss
        bool insideInteractive = layout.scrollingMode
            ? layout.scrollingViewportRect.contains(x, y)
            : layout.panelRect.contains(x, y);
        if (!insideInteractive && cfg.overview.closeOnFocusLoss) {
            setOpen(false, false, nowMs, cfg);
            act.closeOverview = true;
        }
        return act;
    }

    // Button release
    bool wasDragging = ms.dragging;
    int targetWs = ms.dragTargetWorkspace;
    std::string targetStrip = ms.dragTargetStrip;
    std::string winAddr = ms.pressedWindowAddr;

    ms.buttonDown = false;
    ms.dragging = false;
    ms.dragFromWorkspace = -1;
    ms.dragTargetWorkspace = -1;
    ms.dragTargetStrip.clear();

    // Handle drag drop
    if (wasDragging && !winAddr.empty()) {
        const HyprWindow* win = snap.findWindow(winAddr);
        if (win) {
            // Collect visible special names for nextSpecialWorkspaceName()
            std::vector<std::string> visibleSpecials;
            for (const auto& t : layout.specialStrip.tiles) {
                if (!t.isCreateTile && t.selector.rfind("special:", 0) == 0) {
                    visibleSpecials.push_back(t.selector.substr(8));
                }
            }

            if (targetStrip == kCreateSpecialTarget) {
                std::string created = nextSpecialWorkspaceName(visibleSpecials);
                act.moveWindow = OverviewActions::MoveWindow{
                    win->address, "special:" + created, -1, "special:" + created, *win
                };
            } else if (!targetStrip.empty() && targetStrip != stripWorkspaceSelector(*win)) {
                act.moveWindow = OverviewActions::MoveWindow{
                    win->address, targetStrip, -1, targetStrip, *win
                };
            } else if (targetWs != -1 && (targetWs != win->workspaceId || !stripWorkspaceSelector(*win).empty())) {
                act.moveWindow = OverviewActions::MoveWindow{
                    win->address, std::to_string(targetWs), targetWs, "", *win
                };
            }
        }
        ms.pressedWindowAddr.clear();
        return act;
    }

    // Handle clicks
    if (!winAddr.empty()) {
        if (button == kBtnLeft) {
            setOpen(false, false, nowMs, cfg);
            act.closeOverview = true;
            act.focusWindowAddress = winAddr;
        } else if (button == kBtnMiddle) {
            act.closeWindowAddress = winAddr;
        }
    } else if (button == kBtnLeft && ms.pressedWorkspaceId >= 1) {
        setOpen(false, false, nowMs, cfg);
        act.closeOverview = true;
        act.focusWorkspaceId = ms.pressedWorkspaceId;
    } else if (button == kBtnLeft && ms.pressedCreateSpecial) {
        std::vector<std::string> visibleSpecials;
        for (const auto& t : layout.specialStrip.tiles) {
            if (!t.isCreateTile && t.selector.rfind("special:", 0) == 0) {
                visibleSpecials.push_back(t.selector.substr(8));
            }
        }
        std::string created = nextSpecialWorkspaceName(visibleSpecials);
        setOpen(false, false, nowMs, cfg);
        act.closeOverview = true;
        act.toggleSpecialWorkspace = created;
    } else if (button == kBtnLeft && !ms.pressedTileStripSelector.empty()) {
        setOpen(false, false, nowMs, cfg);
        act.closeOverview = true;
        if (ms.pressedTileStripSelector.rfind("special:", 0) == 0) {
            act.toggleSpecialWorkspace = ms.pressedTileStripSelector.substr(8);
        } else {
            act.focusWorkspaceSelector = ms.pressedTileStripSelector;
        }
    }

    ms.pressedWindowAddr.clear();
    ms.pressedWorkspaceId = -1;
    ms.pressedTileStripSelector.clear();
    ms.pressedCreateSpecial = false;
    return act;
}

OverviewActions OverviewModel::handlePointerScroll(
    int monitorId,
    double deltaY,
    const Config& cfg,
    const HyprlandSnapshot& snap,
    uint64_t /*nowMs*/
) {
    OverviewActions act;
    if (!open_ || std::fabs(deltaY) < 1e-6) return act;

    int delta = (deltaY > 0.0) ? 1 : -1; // Wayland positive vertical axis = scroll down

    if (cfg.overview.scrolling.enable) {
        auto& ms = monitorStates_[monitorId];
        int count = std::max(1, cfg.overview.scrolling.workspaceCount);
        ms.scrollingViewRow = std::clamp(ms.scrollingViewRow + delta, 0, count - 1);
        return act;
    }

    const HyprMonitor* mon = snap.findMonitor(monitorId);
    int offset = workspaceOffsetFor(monitorId, cfg);
    int perGroup = std::max(1, cfg.overview.rows) * std::max(1, cfg.overview.columns);
    int curId = mon ? std::clamp(mon->activeWorkspaceId, 1, 100) : 1;
    int minWs = offset + 1;
    int maxWs = minWs + perGroup - 1;
    for (const auto& ws : snap.numberedWorkspaces) {
        if (ws.id >= minWs) maxWs = std::max(maxWs, ws.id);
    }
    maxWs = std::max(maxWs, curId);

    int target = curId + delta;
    if (target < minWs) target = maxWs;
    else if (target > maxWs) target = minWs;
    act.focusWorkspaceId = target;
    return act;
}

void OverviewModel::handlePointerLeave(int monitorId, uint64_t nowMs, const Config& cfg) {
    auto& ms = monitorStates_[monitorId];
    ms.pointerInside = false;
    ms.hoveredWindowAddr.clear();
    ms.tooltipAnim.animateTo(0.0, cfg.appearance.animation.duration.elementMoveFast, CubicBezier::expressiveEffects(), nowMs);
}

bool OverviewModel::tickAnimations(uint64_t nowMs) {
    bool running = openAnim_.tick(nowMs);
    for (auto& [_, ms] : monitorStates_) {
        running = ms.indicatorX.tick(nowMs) || running;
        running = ms.indicatorY.tick(nowMs) || running;
        running = ms.scrollingViewY.tick(nowMs) || running;
        running = ms.tooltipAnim.tick(nowMs) || running;
        for (auto& rh : ms.rowHeights) {
            running = rh.tick(nowMs) || running;
        }
        for (auto& [__, wa] : ms.windowAnims) {
            running = wa.x.tick(nowMs) || running;
            running = wa.y.tick(nowMs) || running;
            running = wa.w.tick(nowMs) || running;
            running = wa.h.tick(nowMs) || running;
        }
    }
    return running;
}

bool OverviewModel::hasActiveAnimations() const {
    if (openAnim_.active()) return true;
    for (const auto& [_, ms] : monitorStates_) {
        if (ms.indicatorX.active() || ms.indicatorY.active() ||
            ms.scrollingViewY.active() || ms.tooltipAnim.active()) {
            return true;
        }
        for (const auto& rh : ms.rowHeights) {
            if (rh.active()) return true;
        }
        for (const auto& [__, wa] : ms.windowAnims) {
            if (wa.x.active() || wa.y.active() || wa.w.active() || wa.h.active()) return true;
        }
    }
    return false;
}

MonitorOverviewLayout OverviewModel::computeLayout(
    const HyprMonitor& monitor,
    const Config& cfg,
    const HyprlandSnapshot& snap,
    uint64_t nowMs
) {
    MonitorOverviewLayout out;
    auto& ms = monitorStates_[monitor.id];

    out.monitorId = monitor.id;
    out.screenWidth = monitor.logicalWidth();
    out.screenHeight = monitor.logicalHeight();
    out.monitorScale = monitor.scale > 0.0 ? monitor.scale : 1.0;
    out.monitorIsFocused = monitor.focused || (snap.focusedMonitorId == monitor.id);
    out.scrollingMode = cfg.overview.scrolling.enable;

    const double scale = cfg.overview.scale;
    const double spacing = cfg.overview.workspaceSpacing;
    const double padding = cfg.overview.backgroundPadding;
    const int fastDur = cfg.appearance.animation.duration.elementMoveFast;
    const int enterDur = cfg.appearance.animation.duration.elementMoveEnter;

    out.workspaceWidth = std::round(monitor.workAreaWidth() * scale);
    out.workspaceHeight = std::round(monitor.workAreaHeight() * scale);
    out.workspaceOffset = workspaceOffsetFor(monitor.id, cfg);
    out.activeWorkspaceHasNumber = monitor.activeWorkspaceId >= 1;
    out.effectiveActiveWorkspaceId = std::clamp(monitor.activeWorkspaceId, 1, 100);

    // Helper: compute window position/size inside a workspace tile (handles both classic and per-workspace scrolling tape)
    auto computeWindowRect = [&](
        const HyprWindow& win,
        const HyprMonitor* srcMon,
        double tileX,
        double tileY,
        double tileW,
        double tileH,
        double baseX,
        double baseY,
        double geomScaleX,
        double geomScaleY,
        bool allowScrollingPlacement,
        bool& outScrollingPlacement
    ) -> Rect {
        double widthRatio = 1.0;
        double heightRatio = 1.0;
        if (srcMon) {
            double wW = monitor.isRotated() ? monitor.height : monitor.width;
            double sW = srcMon->isRotated() ? srcMon->height : srcMon->width;
            double wH = monitor.isRotated() ? monitor.width : monitor.height;
            double sH = srcMon->isRotated() ? srcMon->width : srcMon->height;
            double srcScale = srcMon->scale > 0.0 ? srcMon->scale : 1.0;
            double widScale = monitor.scale > 0.0 ? monitor.scale : 1.0;
            if (sW > 0 && widScale > 0) widthRatio = (wW * srcScale) / (sW * widScale);
            if (sH > 0 && widScale > 0) heightRatio = (wH * srcScale) / (sH * widScale);
        }

        auto layoutIt = snap.layoutByWorkspace.find(win.workspaceId);
        bool isScrollingWs = allowScrollingPlacement && (layoutIt != snap.layoutByWorkspace.end() && layoutIt->second == "scrolling");
        outScrollingPlacement = isScrollingWs;

        if (isScrollingWs) {
            // Compute scrolling tape bounds for this workspace
            double workW = srcMon ? srcMon->workAreaWidth() : monitor.workAreaWidth();
            double workH = srcMon ? srcMon->workAreaHeight() : monitor.workAreaHeight();
            double minX = 0.0, maxX = workW, minY = 0.0, maxY = workH;
            bool hasTiled = false;
            for (const auto& w : snap.windows) {
                if (w.floating || w.hidden || w.workspaceId != win.workspaceId) continue;
                hasTiled = true;
                double x0 = w.atX - baseX;
                double y0 = w.atY - baseY;
                minX = std::min(minX, x0);
                maxX = std::max(maxX, x0 + w.width);
                minY = std::min(minY, y0);
                maxY = std::max(maxY, y0 + w.height);
            }

            double rawW = std::max(1.0, maxX - minX) * scale * widthRatio;
            double rawH = std::max(1.0, maxY - minY) * scale * heightRatio;
            double tapeFit = hasTiled ? std::min({1.0, tileW / rawW, tileH / rawH}) : 1.0;

            double tw = win.width * scale * widthRatio * tapeFit;
            double th = win.height * scale * heightRatio * tapeFit;
            double wx = tileX;
            double wy = tileY;
            if (win.floating) {
                wx = tileX + (std::max(0.0, win.atX - baseX) - minX) * scale * widthRatio * tapeFit;
                wy = tileY + (std::max(0.0, win.atY - baseY) - minY) * scale * heightRatio * tapeFit;
            } else if (!hasTiled) {
                wx = tileX + (tileW - std::min(tw, tileW)) * 0.5;
                wy = tileY;
            } else {
                wx = tileX + (win.atX - baseX - minX) * scale * widthRatio * tapeFit;
                wy = tileY + (win.atY - baseY - minY) * scale * heightRatio * tapeFit;
            }
            return {wx, wy, tw, th};
        }

        double gx = geomScaleX * widthRatio;
        double gy = geomScaleY * heightRatio;
        double wx = tileX + std::max(0.0, (win.atX - baseX) * scale * gx);
        double wy = tileY + std::max(0.0, (win.atY - baseY) * scale * gy);
        double tw = std::min(win.width * scale * gx, tileW);
        double th = std::min(win.height * scale * gy, tileH);
        return {wx, wy, tw, th};
    };

    // Helper: check fullscreen sibling hiding (skipped for scrolling layout)
    auto isHiddenByFullscreen = [&](const HyprWindow& win, bool scrollingPlacement) -> bool {
        if (scrollingPlacement || win.fullscreen > 0) return false;
        for (const auto& other : snap.windows) {
            if (other.workspaceId == win.workspaceId && other.fullscreen > 0) {
                return true;
            }
        }
        return false;
    };

    // Helper: animate window rect & handle active drag override
    auto applyWindowAnim = [&](WindowTileLayout& wt, bool animateSize) {
        auto& anim = ms.windowAnims[wt.address];
        bool isDragged = ms.dragging && ms.pressedWindowAddr == wt.address;
        wt.dragging = isDragged;
        wt.hovered = (!ms.dragging && ms.hoveredWindowAddr == wt.address);
        wt.pressed = (ms.buttonDown && ms.pressedWindowAddr == wt.address);

        if (isDragged) {
            double dx = ms.pointerX - ms.dragOffsetX;
            double dy = ms.pointerY - ms.dragOffsetY;
            anim.x.snap(dx);
            anim.y.snap(dy);
            anim.w.snap(wt.targetRect.w);
            anim.h.snap(wt.targetRect.h);
            anim.initialized = true;
            wt.animatedRect = {dx, dy, wt.targetRect.w, wt.targetRect.h};
            wt.zOrder = 999999;
            return;
        }

        if (!anim.initialized) {
            anim.x.snap(wt.targetRect.x);
            anim.y.snap(wt.targetRect.y);
            anim.w.snap(wt.targetRect.w);
            anim.h.snap(wt.targetRect.h);
            anim.initialized = true;
        } else {
            anim.x.animateTo(wt.targetRect.x, enterDur, CubicBezier::emphasizedDecel(), nowMs);
            anim.y.animateTo(wt.targetRect.y, enterDur, CubicBezier::emphasizedDecel(), nowMs);
            if (animateSize) {
                anim.w.animateTo(wt.targetRect.w, enterDur, CubicBezier::emphasizedDecel(), nowMs);
                anim.h.animateTo(wt.targetRect.h, enterDur, CubicBezier::emphasizedDecel(), nowMs);
            } else {
                anim.w.snap(wt.targetRect.w);
                anim.h.snap(wt.targetRect.h);
            }
        }
        wt.animatedRect = {anim.x.value(), anim.y.value(), anim.w.value(), anim.h.value()};
    };

    // =========================================================================
    // MODE A: VERTICAL SCROLLING STRIP OVERVIEW (ScrollingOverviewWidget.qml)
    // =========================================================================
    if (out.scrollingMode) {
        int wsCount = std::max(1, cfg.overview.scrolling.workspaceCount);
        int effActive = std::clamp(monitor.activeWorkspaceId, 1 + out.workspaceOffset, 100 + out.workspaceOffset);
        out.effectiveActiveWorkspaceId = effActive;

        if (ms.lastActiveWsId != effActive) {
            ms.lastActiveWsId = effActive;
            ms.scrollingViewRow = std::clamp(effActive - 1 - out.workspaceOffset, 0, wsCount - 1);
        }

        double maxAvailH = std::max(out.workspaceHeight, out.screenHeight - cfg.position.topMargin * 2.0);
        double totalH = (out.workspaceHeight + spacing) * wsCount;
        double viewH = std::min(totalH, maxAvailH);
        double stripX = (out.screenWidth - out.workspaceWidth) * 0.5;
        double topY = cfg.position.topMargin;

        out.scrollingViewportRect = {0.0, topY, out.screenWidth, viewH};
        out.scrollingTotalHeight = totalH;
        out.panelRect = {stripX - padding, topY - padding, out.workspaceWidth + padding * 2.0, viewH + padding * 2.0};
        out.contentRect = out.scrollingViewportRect;

        double rowY = ms.scrollingViewRow * (out.workspaceHeight + spacing);
        double centeredY = rowY - (viewH - out.workspaceHeight) * 0.5;
        double targetViewY = std::clamp(centeredY, 0.0, std::max(0.0, totalH - viewH));
        if (!ms.scrollingViewInit) {
            ms.scrollingViewY.snap(targetViewY);
            ms.scrollingViewInit = true;
        } else {
            ms.scrollingViewY.animateTo(targetViewY, fastDur, CubicBezier::expressiveEffects(), nowMs);
        }
        out.scrollingViewY = ms.scrollingViewY.value();

        for (int i = 0; i < wsCount; ++i) {
            int wsId = i + 1 + out.workspaceOffset;
            WorkspaceTileLayout tile;
            tile.workspaceId = wsId;
            tile.rowIndex = i;
            tile.colIndex = 0;
            tile.visibleRowIndex = i;
            tile.visible = true;
            tile.isActive = (wsId == effActive);
            tile.isSelected = (selectedWorkspaceId_ == wsId);
            tile.rect = {
                stripX,
                topY + i * (out.workspaceHeight + spacing) - out.scrollingViewY,
                out.workspaceWidth,
                out.workspaceHeight
            };
            out.gridTiles.push_back(tile);
        }

        int indWsId = selectedWorkspaceId_ >= 0 ? selectedWorkspaceId_ : effActive;
        int indRow = std::clamp(indWsId - 1 - out.workspaceOffset, 0, wsCount - 1);
        double indTargetY = topY + indRow * (out.workspaceHeight + spacing) - out.scrollingViewY;
        if (!ms.indicatorInit) {
            ms.indicatorX.snap(stripX);
            ms.indicatorY.snap(indTargetY);
            ms.indicatorInit = true;
        } else {
            ms.indicatorX.snap(stripX);
            ms.indicatorY.animateTo(indTargetY, fastDur, CubicBezier::expressiveEffects(), nowMs);
        }
        out.indicatorVisible = true;
        out.indicatorRect = {ms.indicatorX.value(), ms.indicatorY.value(), out.workspaceWidth, out.workspaceHeight};

        // Windows in scrolling strip range
        int minWs = 1 + out.workspaceOffset;
        int maxWs = wsCount + out.workspaceOffset;
        std::vector<const HyprWindow*> wins;
        for (const auto& w : snap.windows) {
            if (!w.mapped || w.hidden) continue;
            if (w.workspaceId >= minWs && w.workspaceId <= maxWs) {
                wins.push_back(&w);
            }
        }
        std::sort(wins.begin(), wins.end(), [](const HyprWindow* a, const HyprWindow* b) {
            if (a->pinned != b->pinned) return !a->pinned;
            if (a->floating != b->floating) return !a->floating;
            return a->focusHistoryId > b->focusHistoryId;
        });

        int z = 1;
        for (const HyprWindow* w : wins) {
            const HyprMonitor* srcMon = snap.findMonitor(w->monitorId);
            double baseX = srcMon ? (srcMon->x + srcMon->reserved[0]) : 0.0;
            double baseY = srcMon ? (srcMon->y + srcMon->reserved[1]) : 0.0;
            int row = std::clamp(w->workspaceId - 1 - out.workspaceOffset, 0, wsCount - 1);
            double tileY = topY + row * (out.workspaceHeight + spacing) - out.scrollingViewY;

            bool sp = false;
            Rect r = computeWindowRect(*w, srcMon, stripX, tileY, out.workspaceWidth, out.workspaceHeight, baseX, baseY, 1.0, 1.0, true, sp);
            if (isHiddenByFullscreen(*w, sp)) continue;

            WindowTileLayout wt;
            wt.address = w->address;
            wt.addressNum = w->addressNum;
            wt.window = w;
            wt.sourceMonitor = srcMon;
            wt.targetRect = r;
            wt.clipRect = out.scrollingViewportRect;
            wt.opacity = (w->monitorId == monitor.id) ? 1.0 : cfg.windowPreview.inactiveMonitorOpacity;
            wt.zOrder = z++;
            wt.scrollingPlacement = sp;
            wt.compactMode = (cfg.appearance.font.pixelSize.smaller * 4 > r.h) || (cfg.appearance.font.pixelSize.smaller * 4 > r.w);
            applyWindowAnim(wt, true);
            out.windows.push_back(std::move(wt));
        }

        // Tooltip
        out.tooltipOpacity = ms.tooltipAnim.value();
        out.tooltipVisible = out.tooltipOpacity > 0.01;
        for (const auto& wt : out.windows) {
            if (wt.hovered && wt.window) {
                ms.lastTooltipText = (wt.window->title.empty() ? "Unknown" : wt.window->title) + "\n[" +
                    (wt.window->windowClass.empty() ? "unknown" : wt.window->windowClass) + "]" +
                    (wt.window->xwayland ? " [XWayland]" : "");
                ms.lastTooltipX = wt.animatedRect.x + wt.animatedRect.w * 0.5;
                ms.lastTooltipY = wt.animatedRect.y;
                break;
            }
        }
        out.tooltipText = ms.lastTooltipText;
        out.tooltipAnchorX = ms.lastTooltipX;
        out.tooltipAnchorY = ms.lastTooltipY;

        ms.lastLayout = out;
        return out;
    }

    // =========================================================================
    // MODE B: CLASSIC WORKSPACE GRID + NAMED & SPECIAL STRIPS (OverviewWidget.qml)
    // =========================================================================
    const int rows = std::max(1, cfg.overview.rows);
    const int cols = std::max(1, cfg.overview.columns);
    const int workspacesShown = rows * cols;
    out.workspaceGroup = static_cast<int>(std::floor(
        static_cast<double>(out.effectiveActiveWorkspaceId - out.workspaceOffset - 1) / workspacesShown
    ));

    const int firstWs = out.workspaceGroup * workspacesShown + 1 + out.workspaceOffset;
    const int lastWs = (out.workspaceGroup + 1) * workspacesShown + out.workspaceOffset;

    // Determine visible rows when hideEmptyRows is enabled
    std::set<int> rowsWithContent;
    if (cfg.overview.hideEmptyRows) {
        if (out.effectiveActiveWorkspaceId >= firstWs && out.effectiveActiveWorkspaceId <= lastWs) {
            rowsWithContent.insert(getWorkspaceRow(out.effectiveActiveWorkspaceId, out.workspaceOffset, cfg));
        }
        if (selectedWorkspaceId_ >= firstWs && selectedWorkspaceId_ <= lastWs) {
            rowsWithContent.insert(getWorkspaceRow(selectedWorkspaceId_, out.workspaceOffset, cfg));
        }
        for (const auto& w : snap.windows) {
            if (!w.mapped || w.hidden || isSpecialWorkspaceName(w.workspaceName)) continue;
            if (w.workspaceId >= firstWs && w.workspaceId <= lastWs) {
                rowsWithContent.insert(getWorkspaceRow(w.workspaceId, out.workspaceOffset, cfg));
            }
        }
        if (rowsWithContent.empty()) rowsWithContent.insert(0);
    }

    if (static_cast<int>(ms.rowHeights.size()) != rows) {
        ms.rowHeights.resize(static_cast<size_t>(rows));
        for (int r = 0; r < rows; ++r) {
            bool vis = !cfg.overview.hideEmptyRows || rowsWithContent.count(r) > 0;
            ms.rowHeights[static_cast<size_t>(r)].snap(vis ? out.workspaceHeight : 0.0);
        }
    }

    double gridWidth = cols * out.workspaceWidth + std::max(0, cols - 1) * spacing;
    std::vector<double> rowTopOffsets(static_cast<size_t>(rows), 0.0);
    double gridHeight = 0.0;
    int visibleRowCount = 0;
    for (int r = 0; r < rows; ++r) {
        bool vis = !cfg.overview.hideEmptyRows || rowsWithContent.count(r) > 0;
        ms.rowHeights[static_cast<size_t>(r)].animateTo(vis ? out.workspaceHeight : 0.0, fastDur, CubicBezier::expressiveEffects(), nowMs);
        double h = ms.rowHeights[static_cast<size_t>(r)].value();
        rowTopOffsets[static_cast<size_t>(r)] = gridHeight;
        if (h > 0.5) {
            gridHeight += h;
            if (visibleRowCount > 0) {
                rowTopOffsets[static_cast<size_t>(r)] += spacing;
                gridHeight += spacing;
            }
            ++visibleRowCount;
        }
    }

    // Collect named workspaces
    std::vector<std::string> visibleNamed;
    if (cfg.overview.showNamedWorkspaces) {
        for (const auto& ws : snap.allWorkspaces) {
            if (!isNamedWorkspace(ws.id, ws.name)) continue;
            std::string sel = "name:" + ws.name;
            if (std::find(visibleNamed.begin(), visibleNamed.end(), sel) == visibleNamed.end()) {
                visibleNamed.push_back(sel);
            }
        }
    }

    // Collect special workspaces (configured + active on monitor + window-derived on monitor)
    std::vector<std::string> visibleSpecials;
    if (cfg.overview.showSpecialWorkspaces) {
        auto pushUnique = [&](const std::string& raw) {
            std::string cleaned = trimStr(raw);
            if (cleaned.empty()) return;
            if (std::find(visibleSpecials.begin(), visibleSpecials.end(), cleaned) == visibleSpecials.end()) {
                visibleSpecials.push_back(cleaned);
            }
        };
        for (const auto& s : cfg.overview.specialWorkspaces) pushUnique(s);
        for (const auto& ws : snap.allWorkspaces) {
            if (isSpecialWorkspaceName(ws.name) && ws.monitor == monitor.name) {
                pushUnique(ws.name.substr(8));
            }
        }
        for (const auto& w : snap.windows) {
            if (w.monitorId == monitor.id && isSpecialWorkspaceName(w.workspaceName)) {
                pushUnique(w.workspaceName.substr(8));
            }
        }
    }

    // Helper: compute bounding box of windows in a special workspace
    auto specialBounds = [&](const std::string& selector, double& outX, double& outY, double& outW, double& outH) -> bool {
        double minX = std::numeric_limits<double>::max();
        double minY = std::numeric_limits<double>::max();
        double maxX = std::numeric_limits<double>::lowest();
        double maxY = std::numeric_limits<double>::lowest();
        bool found = false;
        for (const auto& w : snap.windows) {
            if (!w.mapped || w.hidden) continue;
            if (w.monitorId != monitor.id) continue;
            if (stripWorkspaceSelector(w) != selector) continue;
            found = true;
            minX = std::min(minX, static_cast<double>(w.atX));
            minY = std::min(minY, static_cast<double>(w.atY));
            maxX = std::max(maxX, static_cast<double>(w.atX + w.width));
            maxY = std::max(maxY, static_cast<double>(w.atY + w.height));
        }
        if (!found || maxX <= minX || maxY <= minY) return false;
        outX = minX;
        outY = minY;
        outW = std::max(1.0, maxX - minX);
        outH = std::max(1.0, maxY - minY);
        return true;
    };

    // Helper: build WorkspaceStripLayout
    auto buildStrip = [&](
        const std::string& title,
        const std::vector<std::string>& selectors,
        int maxCols,
        bool showCreateTile,
        bool showLabels,
        bool fitToWindows,
        bool onlyCurrentMonitor,
        const std::string& wallpaperPath,
        const std::string& activeSelector,
        double startX,
        double startY
    ) -> WorkspaceStripLayout {
        WorkspaceStripLayout strip;
        strip.visible = true;
        strip.title = title;
        strip.showLabels = showLabels;
        strip.showCreateTile = showCreateTile;
        strip.fitToWindows = fitToWindows;
        strip.onlyCurrentMonitor = onlyCurrentMonitor;
        strip.emptyWallpaperPath = wallpaperPath;

        double stripGap = spacing * 1.8;
        strip.padding = std::max(8.0, 12.0 * scale);
        strip.titleHeight = std::max(14.0, cfg.appearance.font.pixelSize.small * scale);
        double titleGap = std::max(6.0, 8.0 * scale);
        double tileH = out.workspaceHeight;
        int totalTiles = static_cast<int>(selectors.size()) + (showCreateTile ? 1 : 0);
        int effCols = std::max(1, std::min(std::max(1, maxCols), std::max(1, totalTiles)));
        int stripRows = std::max(1, (totalTiles + effCols - 1) / effCols);
        double innerW = std::max(0.0, gridWidth - strip.padding * 2.0);

        double aspectCap = std::max(1.0, out.workspaceWidth / std::max(1.0, out.workspaceHeight));
        if (fitToWindows) {
            for (const auto& sel : selectors) {
                double bx, by, bw, bh;
                if (specialBounds(sel, bx, by, bw, bh) && bh > 0) {
                    aspectCap = std::max(aspectCap, bw / bh);
                }
            }
        }
        double gapsW = std::max(0, effCols - 1) * spacing;
        double rawTileW = (innerW - gapsW) / effCols;
        double tileW = std::max(80.0 * scale, std::min(rawTileW, tileH * aspectCap));
        double usedW = effCols * tileW + gapsW;
        double offsetX = strip.padding + std::max(0.0, (innerW - usedW) * 0.5);
        double stripGridH = stripRows * tileH + std::max(0, stripRows - 1) * spacing;
        double stripH = strip.padding * 2.0 + strip.titleHeight + titleGap + stripGridH;

        double containerY = startY + spacing + stripGap;
        strip.containerRect = {startX, containerY, gridWidth, stripH};
        strip.headerRect = {startX, containerY, gridWidth, std::max(18.0 * scale, strip.padding + strip.titleHeight * 0.8)};

        double gridY0 = containerY + strip.padding + strip.titleHeight + titleGap;
        for (int idx = 0; idx < totalTiles; ++idx) {
            int r = idx / effCols;
            int c = idx % effCols;
            StripTileLayout st;
            st.rect = {
                startX + offsetX + c * (tileW + spacing),
                gridY0 + r * (tileH + spacing),
                tileW,
                tileH
            };

            if (idx < static_cast<int>(selectors.size())) {
                st.selector = selectors[static_cast<size_t>(idx)];
                auto colon = st.selector.find(':');
                st.label = (colon != std::string::npos) ? st.selector.substr(colon + 1) : st.selector;
                st.isActive = !activeSelector.empty() && st.selector == activeSelector;
                st.hoveredWhileDragging = (ms.dragging && ms.dragTargetStrip == st.selector);

                double bx = 0, by = 0, bw = 0, bh = 0;
                bool hasBounds = fitToWindows && specialBounds(st.selector, bx, by, bw, bh);
                st.hasRenderableGeometry = !fitToWindows || hasBounds;
                double geomW = hasBounds ? bw : std::max(1.0, out.workspaceWidth / scale);
                double geomH = hasBounds ? bh : std::max(1.0, out.workspaceHeight / scale);
                st.fitScale = st.hasRenderableGeometry ? std::min(tileW / geomW, tileH / geomH) : scale;
                double cw = st.hasRenderableGeometry ? (geomW * st.fitScale) : tileW;
                double ch = st.hasRenderableGeometry ? (geomH * st.fitScale) : tileH;
                st.contentRect = {
                    st.rect.x + std::max(0.0, (tileW - cw) * 0.5),
                    st.rect.y + std::max(0.0, (tileH - ch) * 0.5),
                    cw,
                    ch
                };
                st.baseX = hasBounds ? bx : (monitor.x + monitor.reserved[0]);
                st.baseY = hasBounds ? by : (monitor.y + monitor.reserved[1]);
            } else {
                st.selector = kCreateSpecialTarget;
                st.label = "+";
                st.isCreateTile = true;
                st.hoveredWhileDragging = (ms.dragging && ms.dragTargetStrip == kCreateSpecialTarget);
            }
            strip.tiles.push_back(std::move(st));
        }

        return strip;
    };

    // First pass: measure total content height to center horizontally at topMargin
    double contentX = std::round((out.screenWidth - gridWidth) * 0.5);
    double contentY = cfg.position.topMargin + cfg.appearance.sizes.elevationMargin + padding;
    double cursorY = contentY + gridHeight;

    if (!visibleNamed.empty()) {
        std::string activeNamed = out.activeWorkspaceHasNumber ? "" : ("name:" + monitor.activeWorkspaceName);
        out.namedStrip = buildStrip(
            "Named Workspaces",
            visibleNamed,
            cols,
            false,
            true,
            false,
            false,
            cfg.overview.emptyWorkspaceWallpaper,
            activeNamed,
            contentX,
            cursorY
        );
        cursorY = out.namedStrip.containerRect.y + out.namedStrip.containerRect.h;
    }

    if (cfg.overview.showSpecialWorkspaces) {
        std::vector<std::string> specialSelectors;
        specialSelectors.reserve(visibleSpecials.size());
        for (const auto& s : visibleSpecials) specialSelectors.push_back("special:" + s);
        out.specialStrip = buildStrip(
            "Special Workspaces",
            specialSelectors,
            cfg.overview.specialWorkspaceColumns,
            true,
            false,
            true,
            true,
            cfg.overview.specialEmptyWorkspaceWallpaper,
            monitor.specialWorkspaceName,
            contentX,
            cursorY
        );
        cursorY = out.specialStrip.containerRect.y + out.specialStrip.containerRect.h;
    }

    double totalContentH = cursorY - contentY;
    out.contentRect = {contentX, contentY, gridWidth, totalContentH};
    out.panelRect = {
        contentX - padding,
        contentY - padding,
        gridWidth + padding * 2.0,
        totalContentH + padding * 2.0
    };

    // Build grid workspace tiles
    int visRowCounter = 0;
    for (int r = 0; r < rows; ++r) {
        double h = ms.rowHeights[static_cast<size_t>(r)].value();
        bool rowVis = h > 0.5;
        double yPos = contentY + rowTopOffsets[static_cast<size_t>(r)];
        for (int c = 0; c < cols; ++c) {
            int wsId = getWorkspaceInCell(r, c, out.workspaceGroup, out.workspaceOffset, cfg);
            WorkspaceTileLayout tile;
            tile.workspaceId = wsId;
            tile.rowIndex = r;
            tile.colIndex = c;
            tile.visibleRowIndex = visRowCounter;
            tile.visible = rowVis;
            tile.isActive = (out.activeWorkspaceHasNumber && wsId == out.effectiveActiveWorkspaceId);
            tile.isSelected = (wsId == selectedWorkspaceId_);
            tile.hoveredWhileDragging = (ms.dragging && ms.dragTargetWorkspace == wsId && ms.dragFromWorkspace != wsId);
            tile.rect = {
                contentX + c * (out.workspaceWidth + spacing),
                yPos,
                out.workspaceWidth,
                h
            };
            out.gridTiles.push_back(tile);
        }
        if (rowVis) ++visRowCounter;
    }

    // Active / selected workspace indicator
    out.indicatorVisible = out.activeWorkspaceHasNumber || selectedWorkspaceId_ >= 0;
    if (out.indicatorVisible) {
        int indWs = selectedWorkspaceId_ >= 0 ? selectedWorkspaceId_ : out.effectiveActiveWorkspaceId;
        int indRow = getWorkspaceRow(indWs, out.workspaceOffset, cfg);
        int indCol = getWorkspaceCol(indWs, out.workspaceOffset, cfg);
        double targetX = contentX + indCol * (out.workspaceWidth + spacing);
        double targetY = contentY + rowTopOffsets[static_cast<size_t>(std::clamp(indRow, 0, rows - 1))];
        if (!ms.indicatorInit) {
            ms.indicatorX.snap(targetX);
            ms.indicatorY.snap(targetY);
            ms.indicatorInit = true;
        } else {
            ms.indicatorX.animateTo(targetX, fastDur, CubicBezier::expressiveEffects(), nowMs);
            ms.indicatorY.animateTo(targetY, fastDur, CubicBezier::expressiveEffects(), nowMs);
        }
        out.indicatorRect = {ms.indicatorX.value(), ms.indicatorY.value(), out.workspaceWidth, out.workspaceHeight};
    }

    // Populate grid windows (sorted pinned > floating > lower focusHistoryID)
    std::vector<const HyprWindow*> gridWins;
    for (const auto& w : snap.windows) {
        if (!w.mapped || w.hidden) continue;
        if (isSpecialWorkspaceName(w.workspaceName)) continue;
        if (w.workspaceId >= firstWs && w.workspaceId <= lastWs) {
            gridWins.push_back(&w);
        }
    }
    std::sort(gridWins.begin(), gridWins.end(), [](const HyprWindow* a, const HyprWindow* b) {
        if (a->pinned != b->pinned) return !a->pinned;
        if (a->floating != b->floating) return !a->floating;
        return a->focusHistoryId > b->focusHistoryId;
    });

    int zCounter = 1;
    for (const HyprWindow* w : gridWins) {
        int r = getWorkspaceRow(w->workspaceId, out.workspaceOffset, cfg);
        int c = getWorkspaceCol(w->workspaceId, out.workspaceOffset, cfg);
        double rowH = ms.rowHeights[static_cast<size_t>(std::clamp(r, 0, rows - 1))].value();
        if (rowH <= 0.5) continue;

        double tileX = contentX + c * (out.workspaceWidth + spacing);
        double tileY = contentY + rowTopOffsets[static_cast<size_t>(std::clamp(r, 0, rows - 1))];
        const HyprMonitor* srcMon = snap.findMonitor(w->monitorId);
        double baseX = srcMon ? (srcMon->x + srcMon->reserved[0]) : 0.0;
        double baseY = srcMon ? (srcMon->y + srcMon->reserved[1]) : 0.0;

        bool sp = false;
        Rect rect = computeWindowRect(*w, srcMon, tileX, tileY, out.workspaceWidth, out.workspaceHeight, baseX, baseY, 1.0, 1.0, true, sp);
        if (isHiddenByFullscreen(*w, sp)) continue;

        WindowTileLayout wt;
        wt.address = w->address;
        wt.addressNum = w->addressNum;
        wt.window = w;
        wt.sourceMonitor = srcMon;
        wt.targetRect = rect;
        wt.clipRect = {tileX, tileY, out.workspaceWidth, rowH};
        wt.opacity = (w->monitorId == monitor.id) ? 1.0 : cfg.windowPreview.inactiveMonitorOpacity;
        wt.zOrder = zCounter++;
        wt.scrollingPlacement = sp;
        wt.compactMode = (cfg.appearance.font.pixelSize.smaller * 4 > rect.h) || (cfg.appearance.font.pixelSize.smaller * 4 > rect.w);
        applyWindowAnim(wt, true);
        out.windows.push_back(std::move(wt));
    }

    // Populate strip windows (Named & Special strips)
    auto addStripWindows = [&](const WorkspaceStripLayout& strip) {
        if (!strip.visible) return;
        for (const auto& tile : strip.tiles) {
            if (tile.isCreateTile || !tile.hasRenderableGeometry) continue;
            std::vector<const HyprWindow*> swins;
            for (const auto& w : snap.windows) {
                if (!w.mapped || w.hidden) continue;
                if (strip.onlyCurrentMonitor && w.monitorId != monitor.id) continue;
                if (stripWorkspaceSelector(w) == tile.selector) {
                    swins.push_back(&w);
                }
            }
            std::sort(swins.begin(), swins.end(), [](const HyprWindow* a, const HyprWindow* b) {
                int za = (a->pinned ? 200000 : 0) + (a->floating ? 100000 : 0) + (10000 - a->focusHistoryId);
                int zb = (b->pinned ? 200000 : 0) + (b->floating ? 100000 : 0) + (10000 - b->focusHistoryId);
                return za < zb;
            });

            for (const HyprWindow* w : swins) {
                const HyprMonitor* srcMon = snap.findMonitor(w->monitorId);
                double gx = tile.fitScale / scale;
                double gy = tile.fitScale / scale;
                double baseX = strip.fitToWindows ? tile.baseX : (srcMon ? (srcMon->x + srcMon->reserved[0]) : 0.0);
                double baseY = strip.fitToWindows ? tile.baseY : (srcMon ? (srcMon->y + srcMon->reserved[1]) : 0.0);
                bool sp = false;
                Rect rect = computeWindowRect(*w, srcMon, tile.contentRect.x, tile.contentRect.y, tile.contentRect.w, tile.contentRect.h, baseX, baseY, gx, gy, false, sp);

                WindowTileLayout wt;
                wt.address = w->address;
                wt.addressNum = w->addressNum;
                wt.window = w;
                wt.sourceMonitor = srcMon;
                wt.targetRect = rect;
                wt.clipRect = tile.contentRect;
                wt.opacity = (w->monitorId == monitor.id) ? 1.0 : cfg.windowPreview.inactiveMonitorOpacity;
                wt.zOrder = 10000 + zCounter++;
                wt.fromStrip = true;
                wt.stripSelector = tile.selector;
                wt.compactMode = (cfg.appearance.font.pixelSize.smaller * 4 > rect.h) || (cfg.appearance.font.pixelSize.smaller * 4 > rect.w);
                applyWindowAnim(wt, false);
                out.windows.push_back(std::move(wt));
            }
        }
    };

    addStripWindows(out.namedStrip);
    addStripWindows(out.specialStrip);

    // Keep windows sorted by zOrder so dragged window renders on top of everything
    std::stable_sort(out.windows.begin(), out.windows.end(), [](const WindowTileLayout& a, const WindowTileLayout& b) {
        return a.zOrder < b.zOrder;
    });

    // Tooltip state
    out.tooltipOpacity = ms.tooltipAnim.value();
    out.tooltipScale = out.tooltipOpacity;
    out.tooltipVisible = !ms.dragging && out.tooltipOpacity > 0.01;
    for (const auto& wt : out.windows) {
        if (wt.hovered && wt.window) {
            ms.lastTooltipText = (wt.window->title.empty() ? "Unknown" : wt.window->title) + "\n[" +
                (wt.window->windowClass.empty() ? "unknown" : wt.window->windowClass) + "]" +
                (wt.window->xwayland ? " [XWayland]" : "");
            ms.lastTooltipX = wt.animatedRect.x + wt.animatedRect.w * 0.5;
            ms.lastTooltipY = wt.animatedRect.y;
            break;
        }
    }
    out.tooltipText = ms.lastTooltipText;
    out.tooltipAnchorX = ms.lastTooltipX;
    out.tooltipAnchorY = ms.lastTooltipY;

    ms.lastLayout = out;
    return out;
}

} // namespace ho
