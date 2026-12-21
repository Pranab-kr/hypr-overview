#pragma once

#include "core/Config.hpp"
#include "core/IpcServer.hpp"
#include "core/Theme.hpp"
#include "hyprland/HyprlandClient.hpp"
#include "icons/IconResolver.hpp"
#include "layout/OverviewModel.hpp"
#include "render/OverviewRenderer.hpp"
#include "wayland/ShmBuffer.hpp"
#include "wayland/ToplevelCapture.hpp"

#include "cursor-shape-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "hyprland-focus-grab-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#define namespace wl_namespace
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace

#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ho {

class WaylandApp {
public:
    WaylandApp() = default;
    ~WaylandApp();

    WaylandApp(const WaylandApp&) = delete;
    WaylandApp& operator=(const WaylandApp&) = delete;

    bool init(const std::string& configPath, const std::string& socketPath);
    int run();
    void requestQuit() { running_ = false; }

private:
    struct OutputSurface {
        WaylandApp* app = nullptr;
        uint32_t wlName = 0;
        wl_output* output = nullptr;
        std::string connectorName;
        int integerScale = 1;
        double fractionalScale = 1.0;

        wl_surface* surface = nullptr;
        zwlr_layer_surface_v1* layerSurface = nullptr;
        wp_viewport* viewport = nullptr;
        wp_fractional_scale_v1* fracScaleObj = nullptr;
        wl_callback* frameCallback = nullptr;

        int logicalWidth = 0;
        int logicalHeight = 0;
        bool configured = false;
        bool dirty = false;
        bool mapped = false;

        std::array<ShmBuffer, 2> buffers;
        OverviewRenderer renderer;

        double effectiveScale() const {
            return fractionalScale > 0.1 ? fractionalScale : static_cast<double>(std::max(1, integerScale));
        }
    };

    // Wayland globals & callbacks
    void setupWayland();
    void teardownWayland();
    void createSurfacesForOpen();
    void destroyAllSurfaces();
    void createLayerSurface(OutputSurface& os);
    void destroyLayerSurface(OutputSurface& os);
    void renderOutput(OutputSurface& os, uint64_t nowMs);
    void scheduleRedrawAll();
    void requestFrame(OutputSurface& os);

    // Focus grab management
    void scheduleFocusGrab(uint64_t nowMs);
    void activateFocusGrab();
    void clearFocusGrab();
    OutputSurface* findFocusedOutputSurface();
    OutputSurface* findOutputSurfaceByWlSurface(wl_surface* s);
    int monitorIdForOutput(const OutputSurface& os) const;

    // Actions & IPC
    void executeActions(const OverviewActions& act, uint64_t nowMs);
    std::string handleIpcCommand(const std::string& cmd, const std::string& payload);
    void updateCursorShape(bool dragging, bool hoveringInteractive);

    // Wayland listener trampolines
    static void onRegistryGlobal(void* data, wl_registry* reg, uint32_t name, const char* iface, uint32_t version);
    static void onRegistryRemove(void* data, wl_registry* reg, uint32_t name);
    static void onSeatCapabilities(void* data, wl_seat* seat, uint32_t caps);
    static void onSeatName(void* data, wl_seat* seat, const char* name);

    // Core subsystems
    ConfigManager configMgr_;
    ThemeManager themeMgr_;
    HyprlandClient hypr_;
    IconResolver icons_;
    OverviewModel model_;
    IpcServer ipc_;
    ToplevelCapture capture_;

    // Wayland client handles
    wl_display* display_ = nullptr;
    wl_registry* registry_ = nullptr;
    wl_compositor* compositor_ = nullptr;
    wl_shm* shm_ = nullptr;
    wl_seat* seat_ = nullptr;
    wl_keyboard* keyboard_ = nullptr;
    wl_pointer* pointer_ = nullptr;
    zwlr_layer_shell_v1* layerShell_ = nullptr;
    wp_viewporter* viewporter_ = nullptr;
    wp_fractional_scale_manager_v1* fractionalScaleMgr_ = nullptr;
    wp_cursor_shape_manager_v1* cursorShapeMgr_ = nullptr;
    wp_cursor_shape_device_v1* cursorShapeDev_ = nullptr;
    hyprland_focus_grab_manager_v1* focusGrabMgr_ = nullptr;
    hyprland_focus_grab_v1* activeFocusGrab_ = nullptr;

    // XKB state
    xkb_context* xkbCtx_ = nullptr;
    xkb_keymap* xkbKeymap_ = nullptr;
    xkb_state* xkbState_ = nullptr;

    // Pointer tracking
    wl_surface* pointerFocusSurface_ = nullptr;
    uint32_t pointerEnterSerial_ = 0;
    double pointerX_ = 0.0;
    double pointerY_ = 0.0;
    uint32_t lastCursorShape_ = 0;

    std::vector<std::unique_ptr<OutputSurface>> outputs_;

    bool running_ = false;
    bool surfacesActive_ = false;
    uint64_t pendingFocusGrabAtMs_ = 0;
    bool focusGrabOwned_ = false;
};

} // namespace ho
