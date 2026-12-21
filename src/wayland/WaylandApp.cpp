#include "wayland/WaylandApp.hpp"

#include "core/Animation.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <iostream>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>

namespace ho {

WaylandApp::~WaylandApp() {
    teardownWayland();
}

bool WaylandApp::init(const std::string& configPath, const std::string& socketPath) {
    if (!configPath.empty()) {
        configMgr_.setConfigPath(configPath);
    }
    configMgr_.load();
    configMgr_.setOnReload([this](const Config& cfg) {
        hypr_.setDebounceMs(cfg.hacks.hyprlandEventDebounceMs);
        themeMgr_.applyConfig(cfg);
        icons_.clearImageCache();
        scheduleRedrawAll();
    });

    themeMgr_.applyConfig(configMgr_.config());

    hypr_.setDebounceMs(configMgr_.config().hacks.hyprlandEventDebounceMs);
    hypr_.setCallbacks({
        .onStateUpdated = [this]() {
            if (model_.isVisuallyVisible()) {
                const auto* fm = hypr_.snapshot().focusedMonitor();
                capture_.syncCaptures(model_.isOpen(), configMgr_.config(), hypr_.snapshot(), fm ? fm->id : 0, monotonicNowMs());
                scheduleRedrawAll();
            }
        },
        .onWindowEvent = [this](const std::string&) {
            if (model_.isOpen() && configMgr_.config().overview.useEventPreviewMode()) {
                capture_.scheduleEventRecapture(monotonicNowMs(), configMgr_.config().overview.previewRecaptureDelayMs);
            }
        },
        .onFocusedMonitorChanged = [this](int) {
            if (model_.isOpen()) {
                activateFocusGrab();
                scheduleRedrawAll();
            }
        }
    });

    if (!hypr_.connect()) {
        std::cerr << "hypr-overview: warning - could not connect to Hyprland IPC immediately; will retry\n";
    }

    std::string sock = socketPath.empty() ? IpcServer::defaultSocketPath() : socketPath;
    if (!ipc_.start(sock, [this](const std::string& cmd, const std::string& payload) {
        return handleIpcCommand(cmd, payload);
    })) {
        std::cerr << "hypr-overview: failed to start IPC server at " << sock << "\n";
        return false;
    }

    setupWayland();
    if (!display_ || !compositor_ || !shm_ || !layerShell_) {
        std::cerr << "hypr-overview: missing required Wayland globals (wl_compositor, wl_shm, zwlr_layer_shell_v1)\n";
        return false;
    }

    capture_.setShm(shm_);
    capture_.setOnFrameReady([this]() {
        if (model_.isVisuallyVisible()) {
            scheduleRedrawAll();
        }
    });

    return true;
}

void WaylandApp::setupWayland() {
    display_ = wl_display_connect(nullptr);
    if (!display_) {
        std::cerr << "hypr-overview: failed to connect to Wayland display\n";
        return;
    }

    xkbCtx_ = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    registry_ = wl_display_get_registry(display_);

    static const wl_registry_listener kRegListener = {
        .global = onRegistryGlobal,
        .global_remove = onRegistryRemove,
    };
    wl_registry_add_listener(registry_, &kRegListener, this);

    wl_display_roundtrip(display_);
    wl_display_roundtrip(display_);
}

void WaylandApp::teardownWayland() {
    clearFocusGrab();
    destroyAllSurfaces();
    capture_.releaseAll();

    for (auto& os : outputs_) {
        if (os->output) wl_output_destroy(os->output);
    }
    outputs_.clear();

    if (cursorShapeDev_) { wp_cursor_shape_device_v1_destroy(cursorShapeDev_); cursorShapeDev_ = nullptr; }
    if (cursorShapeMgr_) { wp_cursor_shape_manager_v1_destroy(cursorShapeMgr_); cursorShapeMgr_ = nullptr; }
    if (pointer_) { wl_pointer_destroy(pointer_); pointer_ = nullptr; }
    if (keyboard_) { wl_keyboard_destroy(keyboard_); keyboard_ = nullptr; }
    if (seat_) { wl_seat_destroy(seat_); seat_ = nullptr; }
    if (focusGrabMgr_) { hyprland_focus_grab_manager_v1_destroy(focusGrabMgr_); focusGrabMgr_ = nullptr; }
    if (fractionalScaleMgr_) { wp_fractional_scale_manager_v1_destroy(fractionalScaleMgr_); fractionalScaleMgr_ = nullptr; }
    if (viewporter_) { wp_viewporter_destroy(viewporter_); viewporter_ = nullptr; }
    if (layerShell_) { zwlr_layer_shell_v1_destroy(layerShell_); layerShell_ = nullptr; }
    if (shm_) { wl_shm_destroy(shm_); shm_ = nullptr; }
    if (compositor_) { wl_compositor_destroy(compositor_); compositor_ = nullptr; }
    if (registry_) { wl_registry_destroy(registry_); registry_ = nullptr; }

    if (xkbState_) { xkb_state_unref(xkbState_); xkbState_ = nullptr; }
    if (xkbKeymap_) { xkb_keymap_unref(xkbKeymap_); xkbKeymap_ = nullptr; }
    if (xkbCtx_) { xkb_context_unref(xkbCtx_); xkbCtx_ = nullptr; }

    if (display_) {
        wl_display_disconnect(display_);
        display_ = nullptr;
    }
}

void WaylandApp::onRegistryGlobal(void* data, wl_registry* reg, uint32_t name, const char* iface, uint32_t version) {
    auto* self = static_cast<WaylandApp*>(data);
    if (std::strcmp(iface, wl_compositor_interface.name) == 0) {
        self->compositor_ = static_cast<wl_compositor*>(wl_registry_bind(reg, name, &wl_compositor_interface, std::min(version, 5u)));
    } else if (std::strcmp(iface, wl_shm_interface.name) == 0) {
        self->shm_ = static_cast<wl_shm*>(wl_registry_bind(reg, name, &wl_shm_interface, 1));
    } else if (std::strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0) {
        self->layerShell_ = static_cast<zwlr_layer_shell_v1*>(wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, std::min(version, 4u)));
    } else if (std::strcmp(iface, wp_viewporter_interface.name) == 0) {
        self->viewporter_ = static_cast<wp_viewporter*>(wl_registry_bind(reg, name, &wp_viewporter_interface, 1));
    } else if (std::strcmp(iface, wp_fractional_scale_manager_v1_interface.name) == 0) {
        self->fractionalScaleMgr_ = static_cast<wp_fractional_scale_manager_v1*>(wl_registry_bind(reg, name, &wp_fractional_scale_manager_v1_interface, 1));
    } else if (std::strcmp(iface, wp_cursor_shape_manager_v1_interface.name) == 0) {
        self->cursorShapeMgr_ = static_cast<wp_cursor_shape_manager_v1*>(wl_registry_bind(reg, name, &wp_cursor_shape_manager_v1_interface, 1));
    } else if (std::strcmp(iface, hyprland_focus_grab_manager_v1_interface.name) == 0) {
        self->focusGrabMgr_ = static_cast<hyprland_focus_grab_manager_v1*>(wl_registry_bind(reg, name, &hyprland_focus_grab_manager_v1_interface, 1));
    } else if (std::strcmp(iface, hyprland_toplevel_export_manager_v1_interface.name) == 0) {
        uint32_t v = std::min(version, 2u);
        auto* mgr = static_cast<hyprland_toplevel_export_manager_v1*>(wl_registry_bind(reg, name, &hyprland_toplevel_export_manager_v1_interface, v));
        self->capture_.setExportManager(mgr, v);
    } else if (std::strcmp(iface, zwlr_foreign_toplevel_manager_v1_interface.name) == 0) {
        auto* mgr = static_cast<zwlr_foreign_toplevel_manager_v1*>(wl_registry_bind(reg, name, &zwlr_foreign_toplevel_manager_v1_interface, std::min(version, 3u)));
        self->capture_.setForeignToplevelManager(mgr);
    } else if (std::strcmp(iface, hyprland_toplevel_mapping_manager_v1_interface.name) == 0) {
        auto* mgr = static_cast<hyprland_toplevel_mapping_manager_v1*>(wl_registry_bind(reg, name, &hyprland_toplevel_mapping_manager_v1_interface, 1));
        self->capture_.setMappingManager(mgr);
    } else if (std::strcmp(iface, wl_seat_interface.name) == 0 && !self->seat_) {
        self->seat_ = static_cast<wl_seat*>(wl_registry_bind(reg, name, &wl_seat_interface, std::min(version, 7u)));
        static const wl_seat_listener kSeatListener = {
            .capabilities = onSeatCapabilities,
            .name = onSeatName,
        };
        wl_seat_add_listener(self->seat_, &kSeatListener, self);
    } else if (std::strcmp(iface, wl_output_interface.name) == 0) {
        auto os = std::make_unique<OutputSurface>();
        os->app = self;
        os->wlName = name;
        os->output = static_cast<wl_output*>(wl_registry_bind(reg, name, &wl_output_interface, std::min(version, 4u)));
        OutputSurface* raw = os.get();

        static const wl_output_listener kOutListener = {
            .geometry = [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
            .mode = [](void*, wl_output*, uint32_t, int32_t, int32_t, int32_t) {},
            .done = [](void*, wl_output*) {},
            .scale = [](void* d, wl_output*, int32_t factor) {
                auto* o = static_cast<OutputSurface*>(d);
                o->integerScale = std::max(1, factor);
                if (o->mapped) o->dirty = true;
            },
            .name = [](void* d, wl_output*, const char* cname) {
                auto* o = static_cast<OutputSurface*>(d);
                o->connectorName = cname ? cname : "";
            },
            .description = [](void*, wl_output*, const char*) {},
        };
        wl_output_add_listener(os->output, &kOutListener, raw);

        self->outputs_.push_back(std::move(os));
        if (self->surfacesActive_) {
            self->createLayerSurface(*self->outputs_.back());
        }
    }
}

void WaylandApp::onRegistryRemove(void* data, wl_registry* /*reg*/, uint32_t name) {
    auto* self = static_cast<WaylandApp*>(data);
    for (auto it = self->outputs_.begin(); it != self->outputs_.end(); ++it) {
        if ((*it)->wlName == name) {
            self->destroyLayerSurface(**it);
            if ((*it)->output) wl_output_destroy((*it)->output);
            self->outputs_.erase(it);
            break;
        }
    }
}

void WaylandApp::onSeatName(void* /*data*/, wl_seat* /*seat*/, const char* /*name*/) {}

void WaylandApp::onSeatCapabilities(void* data, wl_seat* seat, uint32_t caps) {
    auto* self = static_cast<WaylandApp*>(data);

    // Keyboard
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !self->keyboard_) {
        self->keyboard_ = wl_seat_get_keyboard(seat);
        static const wl_keyboard_listener kKbListener = {
            .keymap = [](void* d, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
                auto* app = static_cast<WaylandApp*>(d);
                if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
                    ::close(fd);
                    return;
                }
                void* mapStr = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
                ::close(fd);
                if (mapStr == MAP_FAILED) return;

                if (app->xkbState_) { xkb_state_unref(app->xkbState_); app->xkbState_ = nullptr; }
                if (app->xkbKeymap_) { xkb_keymap_unref(app->xkbKeymap_); app->xkbKeymap_ = nullptr; }

                app->xkbKeymap_ = xkb_keymap_new_from_string(
                    app->xkbCtx_, static_cast<const char*>(mapStr),
                    XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS
                );
                ::munmap(mapStr, size);
                if (app->xkbKeymap_) {
                    app->xkbState_ = xkb_state_new(app->xkbKeymap_);
                }
            },
            .enter = [](void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) {},
            .leave = [](void*, wl_keyboard*, uint32_t, wl_surface*) {},
            .key = [](void* d, wl_keyboard*, uint32_t, uint32_t, uint32_t key, uint32_t state) {
                auto* app = static_cast<WaylandApp*>(d);
                if (!app->xkbState_ || !app->model_.isOpen()) return;
                uint32_t xkbKey = key + 8;
                xkb_keysym_t sym = xkb_state_key_get_one_sym(app->xkbState_, xkbKey);
                bool shiftHeld = xkb_state_mod_name_is_active(app->xkbState_, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
                uint64_t now = monotonicNowMs();
                OverviewActions act;
                if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
                    act = app->model_.handleKeyPress(sym, shiftHeld, app->configMgr_.config(), app->hypr_.snapshot(), now);
                } else if (state == WL_KEYBOARD_KEY_STATE_RELEASED) {
                    act = app->model_.handleKeyRelease(sym, app->configMgr_.config(), app->hypr_.snapshot(), now);
                }
                app->executeActions(act, now);
                app->scheduleRedrawAll();
            },
            .modifiers = [](void* d, wl_keyboard*, uint32_t, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t grp) {
                auto* app = static_cast<WaylandApp*>(d);
                if (app->xkbState_) {
                    xkb_state_update_mask(app->xkbState_, dep, lat, lock, 0, 0, grp);
                }
            },
            .repeat_info = [](void*, wl_keyboard*, int32_t, int32_t) {},
        };
        wl_keyboard_add_listener(self->keyboard_, &kKbListener, self);
    }

    // Pointer
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !self->pointer_) {
        self->pointer_ = wl_seat_get_pointer(seat);
        if (self->cursorShapeMgr_ && !self->cursorShapeDev_) {
            self->cursorShapeDev_ = wp_cursor_shape_manager_v1_get_pointer(self->cursorShapeMgr_, self->pointer_);
        }
        static const wl_pointer_listener kPtrListener = [] {
            wl_pointer_listener l{};
            l.enter = [](void* d, wl_pointer*, uint32_t serial, wl_surface* surf, wl_fixed_t sx, wl_fixed_t sy) {
                auto* app = static_cast<WaylandApp*>(d);
                app->pointerFocusSurface_ = surf;
                app->pointerEnterSerial_ = serial;
                app->pointerX_ = wl_fixed_to_double(sx);
                app->pointerY_ = wl_fixed_to_double(sy);
                if (auto* os = app->findOutputSurfaceByWlSurface(surf)) {
                    int monId = app->monitorIdForOutput(*os);
                    app->model_.handlePointerMove(monId, app->pointerX_, app->pointerY_, monotonicNowMs(), app->configMgr_.config());
                    app->scheduleRedrawAll();
                }
            };
            l.leave = [](void* d, wl_pointer*, uint32_t, wl_surface* surf) {
                auto* app = static_cast<WaylandApp*>(d);
                if (auto* os = app->findOutputSurfaceByWlSurface(surf)) {
                    int monId = app->monitorIdForOutput(*os);
                    app->model_.handlePointerLeave(monId, monotonicNowMs(), app->configMgr_.config());
                    app->scheduleRedrawAll();
                }
                if (app->pointerFocusSurface_ == surf) {
                    app->pointerFocusSurface_ = nullptr;
                }
            };
            l.motion = [](void* d, wl_pointer*, uint32_t, wl_fixed_t sx, wl_fixed_t sy) {
                auto* app = static_cast<WaylandApp*>(d);
                app->pointerX_ = wl_fixed_to_double(sx);
                app->pointerY_ = wl_fixed_to_double(sy);
                if (auto* os = app->findOutputSurfaceByWlSurface(app->pointerFocusSurface_)) {
                    int monId = app->monitorIdForOutput(*os);
                    app->model_.handlePointerMove(monId, app->pointerX_, app->pointerY_, monotonicNowMs(), app->configMgr_.config());
                    app->scheduleRedrawAll();
                }
            };
            l.button = [](void* d, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) {
                auto* app = static_cast<WaylandApp*>(d);
                auto* os = app->findOutputSurfaceByWlSurface(app->pointerFocusSurface_);
                if (!os) return;
                int monId = app->monitorIdForOutput(*os);
                uint64_t now = monotonicNowMs();
                bool pressed = (state == WL_POINTER_BUTTON_STATE_PRESSED);
                OverviewActions act = app->model_.handlePointerButton(
                    monId, button, pressed, app->pointerX_, app->pointerY_,
                    app->configMgr_.config(), app->hypr_.snapshot(), now
                );
                app->executeActions(act, now);
                app->scheduleRedrawAll();
            };
            l.axis = [](void* d, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t val) {
                auto* app = static_cast<WaylandApp*>(d);
                if (axis != WL_POINTER_AXIS_VERTICAL_SCROLL) return;
                auto* os = app->findOutputSurfaceByWlSurface(app->pointerFocusSurface_);
                if (!os) return;
                int monId = app->monitorIdForOutput(*os);
                uint64_t now = monotonicNowMs();
                OverviewActions act = app->model_.handlePointerScroll(
                    monId, wl_fixed_to_double(val), app->configMgr_.config(), app->hypr_.snapshot(), now
                );
                app->executeActions(act, now);
                app->scheduleRedrawAll();
            };
            l.frame = [](void*, wl_pointer*) {};
            l.axis_source = [](void*, wl_pointer*, uint32_t) {};
            l.axis_stop = [](void*, wl_pointer*, uint32_t, uint32_t) {};
            l.axis_discrete = [](void*, wl_pointer*, uint32_t, int32_t) {};
            l.axis_value120 = [](void*, wl_pointer*, uint32_t, int32_t) {};
            l.axis_relative_direction = [](void*, wl_pointer*, uint32_t, uint32_t) {};
            return l;
        }();
        wl_pointer_add_listener(self->pointer_, &kPtrListener, self);
    }
}

void WaylandApp::updateCursorShape(bool dragging, bool hoveringInteractive) {
    if (!cursorShapeDev_ || pointerEnterSerial_ == 0) return;
    uint32_t shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    if (dragging) shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRABBING;
    else if (hoveringInteractive) shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER;
    if (shape != lastCursorShape_) {
        wp_cursor_shape_device_v1_set_shape(cursorShapeDev_, pointerEnterSerial_, shape);
        lastCursorShape_ = shape;
    }
}

void WaylandApp::createLayerSurface(OutputSurface& os) {
    if (os.surface || !compositor_ || !layerShell_) return;

    os.surface = wl_compositor_create_surface(compositor_);
    if (!os.surface) return;

    const auto& fx = configMgr_.config().overview.effects;
    const std::string& ns = fx.enableBlur ? fx.blurLayerNamespace : fx.layerNamespace;

    os.layerSurface = zwlr_layer_shell_v1_get_layer_surface(
        layerShell_, os.surface, os.output,
        ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
        ns.c_str()
    );
    if (!os.layerSurface) {
        wl_surface_destroy(os.surface);
        os.surface = nullptr;
        return;
    }

    zwlr_layer_surface_v1_set_anchor(
        os.layerSurface,
        ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT
    );
    zwlr_layer_surface_v1_set_exclusive_zone(os.layerSurface, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(
        os.layerSurface,
        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE
    );

    if (viewporter_) {
        os.viewport = wp_viewporter_get_viewport(viewporter_, os.surface);
    }
    if (fractionalScaleMgr_) {
        os.fracScaleObj = wp_fractional_scale_manager_v1_get_fractional_scale(fractionalScaleMgr_, os.surface);
        static const wp_fractional_scale_v1_listener kFracListener = {
            .preferred_scale = [](void* d, wp_fractional_scale_v1*, uint32_t scale120) {
                auto* o = static_cast<OutputSurface*>(d);
                o->fractionalScale = static_cast<double>(scale120) / 120.0;
                o->dirty = true;
            }
        };
        wp_fractional_scale_v1_add_listener(os.fracScaleObj, &kFracListener, &os);
    }

    static const zwlr_layer_surface_v1_listener kLayerListener = {
        .configure = [](void* d, zwlr_layer_surface_v1* ls, uint32_t serial, uint32_t w, uint32_t h) {
            auto* o = static_cast<OutputSurface*>(d);
            zwlr_layer_surface_v1_ack_configure(ls, serial);
            o->logicalWidth = static_cast<int>(w);
            o->logicalHeight = static_cast<int>(h);
            o->configured = true;
            o->mapped = true;
            o->dirty = true;
            o->app->renderOutput(*o, monotonicNowMs());
        },
        .closed = [](void* d, zwlr_layer_surface_v1*) {
            auto* o = static_cast<OutputSurface*>(d);
            o->app->destroyLayerSurface(*o);
        }
    };
    zwlr_layer_surface_v1_add_listener(os.layerSurface, &kLayerListener, &os);
    wl_surface_commit(os.surface);
}

void WaylandApp::destroyLayerSurface(OutputSurface& os) {
    if (pointerFocusSurface_ == os.surface) {
        pointerFocusSurface_ = nullptr;
    }
    if (os.frameCallback) {
        wl_callback_destroy(os.frameCallback);
        os.frameCallback = nullptr;
    }
    if (os.fracScaleObj) {
        wp_fractional_scale_v1_destroy(os.fracScaleObj);
        os.fracScaleObj = nullptr;
    }
    if (os.viewport) {
        wp_viewport_destroy(os.viewport);
        os.viewport = nullptr;
    }
    if (os.layerSurface) {
        zwlr_layer_surface_v1_destroy(os.layerSurface);
        os.layerSurface = nullptr;
    }
    if (os.surface) {
        wl_surface_destroy(os.surface);
        os.surface = nullptr;
    }
    for (auto& b : os.buffers) b.destroy();
    os.configured = false;
    os.mapped = false;
    os.dirty = false;
}

void WaylandApp::createSurfacesForOpen() {
    if (surfacesActive_) return;
    surfacesActive_ = true;
    hypr_.refreshAll();
    for (auto& os : outputs_) {
        createLayerSurface(*os);
    }
    wl_display_flush(display_);
}

void WaylandApp::destroyAllSurfaces() {
    clearFocusGrab();
    if (!surfacesActive_) return;
    surfacesActive_ = false;
    for (auto& os : outputs_) {
        destroyLayerSurface(*os);
    }
    capture_.releaseAll();
    if (display_) wl_display_flush(display_);
}

void WaylandApp::scheduleFocusGrab(uint64_t nowMs) {
    pendingFocusGrabAtMs_ = nowMs + static_cast<uint64_t>(configMgr_.config().hacks.arbitraryRaceConditionDelay);
}

void WaylandApp::activateFocusGrab() {
    clearFocusGrab();
    if (!focusGrabMgr_ || !model_.isOpen()) return;
    OutputSurface* focused = findFocusedOutputSurface();
    if (!focused || !focused->surface) return;

    activeFocusGrab_ = hyprland_focus_grab_manager_v1_create_grab(focusGrabMgr_);
    if (!activeFocusGrab_) return;

    static const hyprland_focus_grab_v1_listener kGrabListener = {
        .cleared = [](void* d, hyprland_focus_grab_v1* g) {
            auto* app = static_cast<WaylandApp*>(d);
            if (app->activeFocusGrab_ == g) {
                hyprland_focus_grab_v1_destroy(g);
                app->activeFocusGrab_ = nullptr;
            }
            if (app->focusGrabOwned_ && app->configMgr_.config().overview.closeOnFocusLoss && app->model_.isOpen()) {
                app->focusGrabOwned_ = false;
                app->model_.setOpen(false, false, monotonicNowMs(), app->configMgr_.config());
                app->scheduleRedrawAll();
            }
        }
    };
    hyprland_focus_grab_v1_add_listener(activeFocusGrab_, &kGrabListener, this);
    hyprland_focus_grab_v1_add_surface(activeFocusGrab_, focused->surface);
    hyprland_focus_grab_v1_commit(activeFocusGrab_);
    focusGrabOwned_ = true;
}

void WaylandApp::clearFocusGrab() {
    pendingFocusGrabAtMs_ = 0;
    focusGrabOwned_ = false;
    if (activeFocusGrab_) {
        hyprland_focus_grab_v1_destroy(activeFocusGrab_);
        activeFocusGrab_ = nullptr;
    }
}

WaylandApp::OutputSurface* WaylandApp::findFocusedOutputSurface() {
    const HyprMonitor* fm = hypr_.snapshot().focusedMonitor();
    if (fm) {
        for (auto& os : outputs_) {
            if (os->connectorName == fm->name) return os.get();
        }
    }
    return outputs_.empty() ? nullptr : outputs_.front().get();
}

WaylandApp::OutputSurface* WaylandApp::findOutputSurfaceByWlSurface(wl_surface* s) {
    if (!s) return nullptr;
    for (auto& os : outputs_) {
        if (os->surface == s) return os.get();
    }
    return nullptr;
}

int WaylandApp::monitorIdForOutput(const OutputSurface& os) const {
    if (const auto* m = hypr_.snapshot().findMonitorByName(os.connectorName)) {
        return m->id;
    }
    return 0;
}

void WaylandApp::requestFrame(OutputSurface& os) {
    if (!os.surface || os.frameCallback) return;
    os.frameCallback = wl_surface_frame(os.surface);
    static const wl_callback_listener kFrameListener = {
        .done = [](void* d, wl_callback* cb, uint32_t) {
            auto* o = static_cast<OutputSurface*>(d);
            wl_callback_destroy(cb);
            o->frameCallback = nullptr;
            if (o->dirty || o->app->model_.hasActiveAnimations()) {
                o->app->renderOutput(*o, monotonicNowMs());
            }
        }
    };
    wl_callback_add_listener(os.frameCallback, &kFrameListener, &os);
}

void WaylandApp::scheduleRedrawAll() {
    for (auto& os : outputs_) {
        if (!os->configured || !os->surface) continue;
        os->dirty = true;
        if (!os->frameCallback) {
            renderOutput(*os, monotonicNowMs());
        }
    }
}

void WaylandApp::renderOutput(OutputSurface& os, uint64_t nowMs) {
    if (!os.configured || !os.surface || os.logicalWidth <= 0 || os.logicalHeight <= 0) return;
    if (!configMgr_.config().overview.enable) return;

    model_.tickAnimations(nowMs);

    if (!model_.isVisuallyVisible()) {
        destroyAllSurfaces();
        return;
    }

    double scale = os.effectiveScale();
    int bufW = std::max(1, static_cast<int>(std::lround(os.logicalWidth * scale)));
    int bufH = std::max(1, static_cast<int>(std::lround(os.logicalHeight * scale)));

    ShmBuffer* targetBuf = nullptr;
    for (auto& b : os.buffers) {
        if (!b.busy()) {
            targetBuf = &b;
            break;
        }
    }
    if (!targetBuf) {
        requestFrame(os);
        return;
    }

    if (targetBuf->width() != bufW || targetBuf->height() != bufH) {
        if (!targetBuf->create(shm_, bufW, bufH, WL_SHM_FORMAT_ARGB8888)) {
            return;
        }
    }

    cairo_surface_t* surf = targetBuf->ensureCairoSurface();
    if (!surf) return;

    // Resolve HyprMonitor matching this wl_output
    HyprMonitor fallbackMon;
    fallbackMon.id = 0;
    fallbackMon.name = os.connectorName;
    fallbackMon.width = bufW;
    fallbackMon.height = bufH;
    fallbackMon.scale = scale;
    fallbackMon.focused = true;

    const HyprMonitor* mon = hypr_.snapshot().findMonitorByName(os.connectorName);
    if (!mon && !hypr_.snapshot().monitors.empty()) {
        mon = &hypr_.snapshot().monitors.front();
    }
    const HyprMonitor& effectiveMon = mon ? *mon : fallbackMon;

    MonitorOverviewLayout layout = model_.computeLayout(effectiveMon, configMgr_.config(), hypr_.snapshot(), nowMs);

    // Update cursor shape when pointer is on this surface
    if (pointerFocusSurface_ == os.surface) {
        bool anyDragging = false;
        bool anyHover = false;
        for (const auto& w : layout.windows) {
            if (w.dragging) anyDragging = true;
            if (w.hovered) anyHover = true;
        }
        updateCursorShape(anyDragging, anyHover);
    }

    cairo_t* cr = cairo_create(surf);
    cairo_scale(cr, static_cast<double>(bufW) / os.logicalWidth, static_cast<double>(bufH) / os.logicalHeight);
    os.renderer.render(
        cr,
        layout,
        configMgr_.config(),
        themeMgr_,
        icons_,
        model_.openProgress(),
        [this](uint64_t addrNum, const std::string& addr) {
            return capture_.getFrame(addrNum, addr);
        }
    );
    cairo_destroy(cr);

    targetBuf->setBusy(true);
    wl_surface_attach(os.surface, targetBuf->buffer(), 0, 0);
    if (os.viewport) {
        wp_viewport_set_destination(os.viewport, os.logicalWidth, os.logicalHeight);
    } else {
        wl_surface_set_buffer_scale(os.surface, std::max(1, os.integerScale));
    }
    wl_surface_damage_buffer(os.surface, 0, 0, bufW, bufH);
    os.dirty = false;

    if (model_.hasActiveAnimations()) {
        requestFrame(os);
    }
    wl_surface_commit(os.surface);
    wl_display_flush(display_);
}

void WaylandApp::executeActions(const OverviewActions& act, uint64_t nowMs) {
    if (act.closeOverview) {
        clearFocusGrab();
    }
    if (act.focusWorkspaceId) {
        hypr_.focusWorkspace(*act.focusWorkspaceId);
    }
    if (act.focusWorkspaceSelector) {
        hypr_.focusWorkspaceSelector(*act.focusWorkspaceSelector);
    }
    if (act.toggleSpecialWorkspace) {
        hypr_.toggleSpecialWorkspace(*act.toggleSpecialWorkspace);
    }
    if (act.focusWindowAddress) {
        hypr_.focusWindow(*act.focusWindowAddress);
    }
    if (act.closeWindowAddress) {
        hypr_.closeWindow(*act.closeWindowAddress);
    }
    if (act.moveWindow) {
        hypr_.scheduleFloatingRestore(
            act.moveWindow->windowSnapshot,
            act.moveWindow->targetWorkspaceId,
            act.moveWindow->targetStripSelector,
            nowMs
        );
        hypr_.moveWindowSilent(act.moveWindow->targetSelector, act.moveWindow->address);
    }
}

std::string WaylandApp::handleIpcCommand(const std::string& cmd, const std::string& payload) {
    uint64_t now = monotonicNowMs();
    const auto& cfg = configMgr_.config();

    if (cmd == "ping") {
        return "pong";
    }
    if (cmd == "status") {
        const HyprMonitor* fm = hypr_.snapshot().focusedMonitor();
        nlohmann::json st = {
            {"open", model_.isOpen()},
            {"selectedWorkspaceId", model_.selectedWorkspaceId()},
            {"activeWorkspaceId", fm ? fm->activeWorkspaceId : 1},
            {"activeWorkspaceName", fm ? fm->activeWorkspaceName : ""},
            {"windowCount", hypr_.snapshot().windows.size()},
            {"monitorCount", hypr_.snapshot().monitors.size()},
            {"scrollingMode", cfg.overview.scrolling.enable},
            {"glassMode", cfg.overview.effects.glassMode},
            {"colorSource", cfg.appearance.colorSource}
        };
        return st.dump();
    }
    if (cmd == "toggle") {
        bool wasOpen = model_.isOpen();
        model_.toggle(now, cfg);
        if (!wasOpen && model_.isOpen()) {
            createSurfacesForOpen();
            scheduleFocusGrab(now);
            const auto* fm = hypr_.snapshot().focusedMonitor();
            capture_.syncCaptures(true, cfg, hypr_.snapshot(), fm ? fm->id : 0, now);
        } else if (wasOpen && !model_.isOpen()) {
            clearFocusGrab();
        }
        scheduleRedrawAll();
        return model_.isOpen() ? "open" : "closed";
    }
    if (cmd == "open") {
        bool wasOpen = model_.isOpen();
        model_.setOpen(true, false, now, cfg);
        if (!wasOpen) {
            createSurfacesForOpen();
            scheduleFocusGrab(now);
        }
        const auto* fm = hypr_.snapshot().focusedMonitor();
        capture_.syncCaptures(true, cfg, hypr_.snapshot(), fm ? fm->id : 0, now);
        scheduleRedrawAll();
        return "open";
    }
    if (cmd == "close") {
        model_.setOpen(false, false, now, cfg);
        clearFocusGrab();
        scheduleRedrawAll();
        return "closed";
    }
    if (cmd == "cycle" || cmd == "cycleBack") {
        bool wasOpen = model_.isOpen();
        if (!wasOpen) {
            hypr_.refreshAll();
        }
        model_.cycleSelection(cmd == "cycle" ? 1 : -1, cfg, hypr_.snapshot(), now);
        if (!wasOpen) {
            createSurfacesForOpen();
            scheduleFocusGrab(now);
        }
        const auto* fm = hypr_.snapshot().focusedMonitor();
        capture_.syncCaptures(true, cfg, hypr_.snapshot(), fm ? fm->id : 0, now);
        scheduleRedrawAll();
        return "selected:" + std::to_string(model_.selectedWorkspaceId());
    }
    if (cmd == "reload") {
        configMgr_.reload();
        themeMgr_.applyConfig(configMgr_.config());
        scheduleRedrawAll();
        return "reloaded";
    }
    if (cmd == "set-theme") {
        try {
            auto j = nlohmann::json::parse(payload);
            if (themeMgr_.applyExternalPalette(j)) {
                scheduleRedrawAll();
                return "ok";
            }
            return "err: invalid palette json";
        } catch (const std::exception& e) {
            return std::string("err: ") + e.what();
        }
    }
    if (cmd == "set-config") {
        try {
            auto j = nlohmann::json::parse(payload);
            configMgr_.setRuntimeOverrides(j);
            return "ok";
        } catch (const std::exception& e) {
            return std::string("err: ") + e.what();
        }
    }
    if (cmd == "quit") {
        running_ = false;
        return "bye";
    }
    return "err: unknown command '" + cmd + "'";
}

int WaylandApp::run() {
    running_ = true;
    int wlFd = wl_display_get_fd(display_);

    while (running_) {
        while (wl_display_prepare_read(display_) != 0) {
            wl_display_dispatch_pending(display_);
        }
        wl_display_flush(display_);

        std::vector<pollfd> fds;
        fds.push_back({wlFd, POLLIN, 0});
        int hyprIdx = -1;
        if (hypr_.eventFd() >= 0) {
            hyprIdx = static_cast<int>(fds.size());
            fds.push_back({hypr_.eventFd(), POLLIN, 0});
        }
        int ipcIdx = -1;
        if (ipc_.fd() >= 0) {
            ipcIdx = static_cast<int>(fds.size());
            fds.push_back({ipc_.fd(), POLLIN, 0});
        }
        int cfgIdx = -1;
        if (configMgr_.watchFd() >= 0) {
            cfgIdx = static_cast<int>(fds.size());
            fds.push_back({configMgr_.watchFd(), POLLIN, 0});
        }
        int themeIdx = -1;
        if (themeMgr_.watchFd() >= 0) {
            themeIdx = static_cast<int>(fds.size());
            fds.push_back({themeMgr_.watchFd(), POLLIN, 0});
        }

        // Dynamic poll timeout: 16ms during active animations/live previews, 250ms while open, 1000ms idle
        int timeoutMs = 1000;
        if (model_.hasActiveAnimations()) {
            timeoutMs = 16;
        } else if (model_.isVisuallyVisible()) {
            timeoutMs = 50;
        } else if (pendingFocusGrabAtMs_ != 0) {
            timeoutMs = 25;
        }

        int ret = ::poll(fds.data(), fds.size(), timeoutMs);
        if (ret < 0) {
            wl_display_cancel_read(display_);
            if (errno == EINTR) continue;
            break;
        }

        if (ret > 0 && (fds[0].revents & POLLIN)) {
            if (wl_display_read_events(display_) < 0) {
                break;
            }
            wl_display_dispatch_pending(display_);
        } else {
            wl_display_cancel_read(display_);
            if (ret > 0 && (fds[0].revents & (POLLERR | POLLHUP))) {
                break;
            }
        }

        uint64_t now = monotonicNowMs();

        if (hyprIdx >= 0 && (fds[static_cast<size_t>(hyprIdx)].revents & POLLIN)) {
            hypr_.processEvents(now);
        }
        if (ipcIdx >= 0 && (fds[static_cast<size_t>(ipcIdx)].revents & POLLIN)) {
            ipc_.acceptPending();
        }
        if (cfgIdx >= 0 && (fds[static_cast<size_t>(cfgIdx)].revents & POLLIN)) {
            configMgr_.processWatchEvents();
        }
        if (themeIdx >= 0 && (fds[static_cast<size_t>(themeIdx)].revents & POLLIN)) {
            if (themeMgr_.processWatchEvents(configMgr_.config())) {
                scheduleRedrawAll();
            }
        }

        // Periodic ticks
        hypr_.tick(now);
        if (themeMgr_.tick(now, configMgr_.config())) {
            scheduleRedrawAll();
        }

        if (pendingFocusGrabAtMs_ != 0 && now >= pendingFocusGrabAtMs_) {
            pendingFocusGrabAtMs_ = 0;
            if (model_.isOpen()) {
                activateFocusGrab();
            }
        }

        if (model_.isVisuallyVisible()) {
            const auto* fm = hypr_.snapshot().focusedMonitor();
            capture_.tick(model_.isOpen(), configMgr_.config(), hypr_.snapshot(), fm ? fm->id : 0, now);
            if (model_.tickAnimations(now)) {
                scheduleRedrawAll();
            }
        } else if (surfacesActive_) {
            destroyAllSurfaces();
        }
    }

    return 0;
}

} // namespace ho
