#pragma once

#include "core/Config.hpp"
#include "hyprland/HyprlandTypes.hpp"
#include "render/OverviewRenderer.hpp"
#include "wayland/ShmBuffer.hpp"

#include "hyprland-toplevel-export-v1-client-protocol.h"
#include "hyprland-toplevel-mapping-v1-client-protocol.h"
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"

#include <cairo/cairo.h>
#include <wayland-client.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace ho {

class ToplevelCapture {
public:
    ToplevelCapture() = default;
    ~ToplevelCapture();

    ToplevelCapture(const ToplevelCapture&) = delete;
    ToplevelCapture& operator=(const ToplevelCapture&) = delete;

    void setShm(wl_shm* shm) { shm_ = shm; }
    void setExportManager(hyprland_toplevel_export_manager_v1* mgr, uint32_t version);
    void setForeignToplevelManager(zwlr_foreign_toplevel_manager_v1* mgr);
    void setMappingManager(hyprland_toplevel_mapping_manager_v1* mgr);
    void setOnFrameReady(std::function<void()> cb) { onFrameReady_ = std::move(cb); }

    // Synchronize active captures with currently visible windows when overview is open.
    void syncCaptures(
        bool overviewOpen,
        const Config& cfg,
        const HyprlandSnapshot& snap,
        int focusedMonitorId,
        uint64_t nowMs
    );

    // Schedule event-mode recapture after previewRecaptureDelayMs.
    void scheduleEventRecapture(uint64_t nowMs, int delayMs);

    // Advance scheduled recaptures or live-mode polling.
    void tick(bool overviewOpen, const Config& cfg, const HyprlandSnapshot& snap, int focusedMonitorId, uint64_t nowMs);

    // Release all capture frames and SHM buffers (called when overview closes to minimize idle RAM).
    void releaseAll();

    // Lookup latest captured frame for a window address.
    WindowPreviewFrame getFrame(uint64_t addressNum, const std::string& address) const;

private:
    struct ForeignToplevelEntry {
        ToplevelCapture* owner = nullptr;
        zwlr_foreign_toplevel_handle_v1* handle = nullptr;
        hyprland_toplevel_window_mapping_handle_v1* mappingHandle = nullptr;
        uint64_t windowAddress = 0;
        bool mapped = false;
    };

    struct CaptureSlot {
        ToplevelCapture* owner = nullptr;
        uint64_t addressNum = 0;
        hyprland_toplevel_export_frame_v1* pendingFrame = nullptr;

        // Pending buffer metadata
        uint32_t pendingFormat = 0;
        uint32_t pendingWidth = 0;
        uint32_t pendingHeight = 0;
        uint32_t pendingStride = 0;
        bool hasShmInfo = false;
        uint32_t frameFlags = 0;

        ShmBuffer stagingBuf;
        CairoSurfacePtr readySurface;
        int readyWidth = 0;
        int readyHeight = 0;
        bool readyYInvert = false;

        bool capturing = false;
        bool hasCapturedOnce = false;
        uint64_t lastCaptureDoneMs = 0;
    };

    void startCapture(CaptureSlot& slot, bool ignoreDamage);
    void cancelPendingFrame(CaptureSlot& slot);
    void commitStagingToReady(CaptureSlot& slot);
    void requestMapping(ForeignToplevelEntry& entry);
    void cleanupAllWaylandObjects();

    static void handleToplevelNew(void* data, zwlr_foreign_toplevel_manager_v1* mgr, zwlr_foreign_toplevel_handle_v1* handle);
    static void handleToplevelFinished(void* data, zwlr_foreign_toplevel_manager_v1* mgr);

    wl_shm* shm_ = nullptr;
    hyprland_toplevel_export_manager_v1* exportMgr_ = nullptr;
    uint32_t exportVersion_ = 1;
    zwlr_foreign_toplevel_manager_v1* foreignMgr_ = nullptr;
    hyprland_toplevel_mapping_manager_v1* mappingMgr_ = nullptr;

    std::unordered_map<zwlr_foreign_toplevel_handle_v1*, std::unique_ptr<ForeignToplevelEntry>> toplevels_;
    std::unordered_map<uint64_t, zwlr_foreign_toplevel_handle_v1*> handleByAddress_;
    std::unordered_map<uint64_t, std::unique_ptr<CaptureSlot>> slots_;

    uint64_t pendingRecaptureAtMs_ = 0;
    std::function<void()> onFrameReady_;
};

} // namespace ho
