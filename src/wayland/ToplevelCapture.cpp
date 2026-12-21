#include "wayland/ToplevelCapture.hpp"

#include "core/Animation.hpp"

#include <algorithm>
#include <cstring>
#include <unordered_set>

namespace ho {

namespace {

bool isSupportedShmFormat(uint32_t fmt) {
    return fmt == WL_SHM_FORMAT_ARGB8888 ||
           fmt == WL_SHM_FORMAT_XRGB8888 ||
           fmt == WL_SHM_FORMAT_ABGR8888 ||
           fmt == WL_SHM_FORMAT_XBGR8888;
}

bool needsRedBlueSwap(uint32_t fmt) {
    return fmt == WL_SHM_FORMAT_ABGR8888 || fmt == WL_SHM_FORMAT_XBGR8888;
}

bool isOpaqueFormat(uint32_t fmt) {
    return fmt == WL_SHM_FORMAT_XRGB8888 || fmt == WL_SHM_FORMAT_XBGR8888;
}

} // namespace

ToplevelCapture::~ToplevelCapture() {
    releaseAll();
    cleanupAllWaylandObjects();
}

void ToplevelCapture::cleanupAllWaylandObjects() {
    for (auto& [handle, entry] : toplevels_) {
        if (entry->mappingHandle) {
            hyprland_toplevel_window_mapping_handle_v1_destroy(entry->mappingHandle);
            entry->mappingHandle = nullptr;
        }
        if (handle) {
            zwlr_foreign_toplevel_handle_v1_destroy(handle);
        }
    }
    toplevels_.clear();
    handleByAddress_.clear();

    if (mappingMgr_) {
        hyprland_toplevel_mapping_manager_v1_destroy(mappingMgr_);
        mappingMgr_ = nullptr;
    }
    if (foreignMgr_) {
        zwlr_foreign_toplevel_manager_v1_destroy(foreignMgr_);
        foreignMgr_ = nullptr;
    }
    if (exportMgr_) {
        hyprland_toplevel_export_manager_v1_destroy(exportMgr_);
        exportMgr_ = nullptr;
    }
}

void ToplevelCapture::setExportManager(hyprland_toplevel_export_manager_v1* mgr, uint32_t version) {
    exportMgr_ = mgr;
    exportVersion_ = version;
}

void ToplevelCapture::setMappingManager(hyprland_toplevel_mapping_manager_v1* mgr) {
    mappingMgr_ = mgr;
    // Request mapping for any foreign toplevels already discovered
    for (auto& [_, entry] : toplevels_) {
        if (!entry->mapped && !entry->mappingHandle) {
            requestMapping(*entry);
        }
    }
}

void ToplevelCapture::setForeignToplevelManager(zwlr_foreign_toplevel_manager_v1* mgr) {
    foreignMgr_ = mgr;
    static const zwlr_foreign_toplevel_manager_v1_listener kListener = {
        .toplevel = handleToplevelNew,
        .finished = handleToplevelFinished,
    };
    zwlr_foreign_toplevel_manager_v1_add_listener(foreignMgr_, &kListener, this);
}

void ToplevelCapture::requestMapping(ForeignToplevelEntry& entry) {
    if (!mappingMgr_ || !entry.handle) return;
    entry.mappingHandle = hyprland_toplevel_mapping_manager_v1_get_window_for_toplevel_wlr(
        mappingMgr_, entry.handle
    );
    if (!entry.mappingHandle) return;

    static const hyprland_toplevel_window_mapping_handle_v1_listener kMapListener = {
        .window_address = [](void* data, hyprland_toplevel_window_mapping_handle_v1* h, uint32_t hi, uint32_t lo) {
            auto* e = static_cast<ForeignToplevelEntry*>(data);
            e->windowAddress = (static_cast<uint64_t>(hi) << 32) | static_cast<uint64_t>(lo);
            e->mapped = true;
            if (e->owner && e->windowAddress != 0) {
                e->owner->handleByAddress_[e->windowAddress] = e->handle;
            }
            hyprland_toplevel_window_mapping_handle_v1_destroy(h);
            e->mappingHandle = nullptr;
        },
        .failed = [](void* data, hyprland_toplevel_window_mapping_handle_v1* h) {
            auto* e = static_cast<ForeignToplevelEntry*>(data);
            hyprland_toplevel_window_mapping_handle_v1_destroy(h);
            e->mappingHandle = nullptr;
        }
    };
    hyprland_toplevel_window_mapping_handle_v1_add_listener(entry.mappingHandle, &kMapListener, &entry);
}

void ToplevelCapture::handleToplevelNew(void* data, zwlr_foreign_toplevel_manager_v1* /*mgr*/, zwlr_foreign_toplevel_handle_v1* handle) {
    auto* self = static_cast<ToplevelCapture*>(data);
    auto entry = std::make_unique<ForeignToplevelEntry>();
    entry->owner = self;
    entry->handle = handle;
    ForeignToplevelEntry* raw = entry.get();
    self->toplevels_[handle] = std::move(entry);

    static const zwlr_foreign_toplevel_handle_v1_listener kHandleListener = {
        .title = [](void*, zwlr_foreign_toplevel_handle_v1*, const char*) {},
        .app_id = [](void*, zwlr_foreign_toplevel_handle_v1*, const char*) {},
        .output_enter = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {},
        .output_leave = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {},
        .state = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_array*) {},
        .done = [](void*, zwlr_foreign_toplevel_handle_v1*) {},
        .closed = [](void* d, zwlr_foreign_toplevel_handle_v1* h) {
            auto* e = static_cast<ForeignToplevelEntry*>(d);
            ToplevelCapture* owner = e->owner;
            if (e->mappingHandle) {
                hyprland_toplevel_window_mapping_handle_v1_destroy(e->mappingHandle);
                e->mappingHandle = nullptr;
            }
            if (owner && e->windowAddress != 0) {
                auto it = owner->handleByAddress_.find(e->windowAddress);
                if (it != owner->handleByAddress_.end() && it->second == h) {
                    owner->handleByAddress_.erase(it);
                }
            }
            zwlr_foreign_toplevel_handle_v1_destroy(h);
            if (owner) {
                owner->toplevels_.erase(h);
            }
        },
        .parent = [](void*, zwlr_foreign_toplevel_handle_v1*, zwlr_foreign_toplevel_handle_v1*) {},
    };
    zwlr_foreign_toplevel_handle_v1_add_listener(handle, &kHandleListener, raw);

    if (self->mappingMgr_) {
        self->requestMapping(*raw);
    }
}

void ToplevelCapture::handleToplevelFinished(void* /*data*/, zwlr_foreign_toplevel_manager_v1* /*mgr*/) {}

void ToplevelCapture::cancelPendingFrame(CaptureSlot& slot) {
    if (slot.pendingFrame) {
        hyprland_toplevel_export_frame_v1_destroy(slot.pendingFrame);
        slot.pendingFrame = nullptr;
    }
    slot.capturing = false;
    slot.hasShmInfo = false;
}

void ToplevelCapture::commitStagingToReady(CaptureSlot& slot) {
    int w = slot.stagingBuf.width();
    int h = slot.stagingBuf.height();
    int srcStride = slot.stagingBuf.stride();
    const uint8_t* srcData = static_cast<const uint8_t*>(slot.stagingBuf.data());
    if (!srcData || w <= 0 || h <= 0) return;

    // Downscale huge captured frames to a lightweight preview size (max 512px) to keep RAM super low
    constexpr int kMaxPreviewDim = 512;
    int dstW = w;
    int dstH = h;
    if (dstW > kMaxPreviewDim || dstH > kMaxPreviewDim) {
        double ratio = std::min(static_cast<double>(kMaxPreviewDim) / dstW, static_cast<double>(kMaxPreviewDim) / dstH);
        dstW = std::max(1, static_cast<int>(std::lround(dstW * ratio)));
        dstH = std::max(1, static_cast<int>(std::lround(dstH * ratio)));
    }

    // Create/reuse destination Cairo surface
    if (!slot.readySurface || slot.readyWidth != dstW || slot.readyHeight != dstH) {
        slot.readySurface.reset(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, dstW, dstH));
        if (cairo_surface_status(slot.readySurface.get()) != CAIRO_STATUS_SUCCESS) {
            slot.readySurface.reset();
            return;
        }
        slot.readyWidth = dstW;
        slot.readyHeight = dstH;
    }

    uint32_t fmt = slot.stagingBuf.format();
    bool swapRB = needsRedBlueSwap(fmt);
    bool opaque = isOpaqueFormat(fmt);

    // If same dimensions & standard format, fast memcpy / swap directly; otherwise nearest/bilinear resample
    uint8_t* dstData = cairo_image_surface_get_data(slot.readySurface.get());
    int dstStride = cairo_image_surface_get_stride(slot.readySurface.get());

    if (dstW == w && dstH == h) {
        for (int y = 0; y < h; ++y) {
            const uint32_t* sRow = reinterpret_cast<const uint32_t*>(srcData + static_cast<size_t>(y) * srcStride);
            uint32_t* dRow = reinterpret_cast<uint32_t*>(dstData + static_cast<size_t>(y) * dstStride);
            if (!swapRB && !opaque) {
                std::memcpy(dRow, sRow, static_cast<size_t>(w) * 4);
            } else {
                for (int x = 0; x < w; ++x) {
                    uint32_t p = sRow[x];
                    uint32_t a = opaque ? 0xFFu : ((p >> 24) & 0xFFu);
                    uint32_t c0 = (p >> 16) & 0xFFu;
                    uint32_t c1 = (p >> 8) & 0xFFu;
                    uint32_t c2 = p & 0xFFu;
                    if (swapRB) std::swap(c0, c2);
                    dRow[x] = (a << 24) | (c0 << 16) | (c1 << 8) | c2;
                }
            }
        }
    } else {
        // Fast box/bilinear-friendly downscale straight from SHM buffer into compact Cairo surface
        for (int y = 0; y < dstH; ++y) {
            int sy = std::clamp((y * h) / dstH, 0, h - 1);
            const uint32_t* sRow = reinterpret_cast<const uint32_t*>(srcData + static_cast<size_t>(sy) * srcStride);
            uint32_t* dRow = reinterpret_cast<uint32_t*>(dstData + static_cast<size_t>(y) * dstStride);
            for (int x = 0; x < dstW; ++x) {
                int sx = std::clamp((x * w) / dstW, 0, w - 1);
                uint32_t p = sRow[sx];
                uint32_t a = opaque ? 0xFFu : ((p >> 24) & 0xFFu);
                uint32_t c0 = (p >> 16) & 0xFFu;
                uint32_t c1 = (p >> 8) & 0xFFu;
                uint32_t c2 = p & 0xFFu;
                if (swapRB) std::swap(c0, c2);
                dRow[x] = (a << 24) | (c0 << 16) | (c1 << 8) | c2;
            }
        }
    }

    cairo_surface_mark_dirty(slot.readySurface.get());
    slot.readyYInvert = (slot.frameFlags & HYPRLAND_TOPLEVEL_EXPORT_FRAME_V1_FLAGS_Y_INVERT) != 0;
    slot.hasCapturedOnce = true;
    slot.lastCaptureDoneMs = monotonicNowMs();

    // Free large full-res SHM buffer immediately so memory stays tiny!
    slot.stagingBuf.destroy();
}

void ToplevelCapture::startCapture(CaptureSlot& slot, bool ignoreDamage) {
    if (!exportMgr_ || !shm_ || slot.capturing || slot.addressNum == 0) return;

    hyprland_toplevel_export_frame_v1* frame = nullptr;
    if (exportVersion_ >= 2) {
        auto it = handleByAddress_.find(slot.addressNum);
        if (it != handleByAddress_.end() && it->second != nullptr) {
            frame = hyprland_toplevel_export_manager_v1_capture_toplevel_with_wlr_toplevel_handle(
                exportMgr_, 0, it->second
            );
        }
    }
    if (!frame) {
        frame = hyprland_toplevel_export_manager_v1_capture_toplevel(
            exportMgr_, 0, static_cast<uint32_t>(slot.addressNum & 0xFFFFFFFFu)
        );
    }
    if (!frame) return;

    slot.pendingFrame = frame;
    slot.capturing = true;
    slot.hasShmInfo = false;
    slot.frameFlags = 0;

    struct FrameCtx {
        CaptureSlot* slot;
        bool ignoreDamage;
    };
    auto* ctx = new FrameCtx{&slot, ignoreDamage};

    static const hyprland_toplevel_export_frame_v1_listener kFrameListener = {
        .buffer = [](void* data, hyprland_toplevel_export_frame_v1*, uint32_t format, uint32_t width, uint32_t height, uint32_t stride) {
            auto* c = static_cast<FrameCtx*>(data);
            if (isSupportedShmFormat(format) && !c->slot->hasShmInfo) {
                c->slot->pendingFormat = format;
                c->slot->pendingWidth = width;
                c->slot->pendingHeight = height;
                c->slot->pendingStride = stride;
                c->slot->hasShmInfo = true;
            }
        },
        .damage = [](void*, hyprland_toplevel_export_frame_v1*, uint32_t, uint32_t, uint32_t, uint32_t) {},
        .flags = [](void* data, hyprland_toplevel_export_frame_v1*, uint32_t flags) {
            auto* c = static_cast<FrameCtx*>(data);
            c->slot->frameFlags = flags;
        },
        .ready = [](void* data, hyprland_toplevel_export_frame_v1* f, uint32_t, uint32_t, uint32_t) {
            auto* c = static_cast<FrameCtx*>(data);
            CaptureSlot* s = c->slot;
            delete c;
            hyprland_toplevel_export_frame_v1_destroy(f);
            if (s->pendingFrame == f) s->pendingFrame = nullptr;
            s->capturing = false;
            s->owner->commitStagingToReady(*s);
            if (s->owner->onFrameReady_) {
                s->owner->onFrameReady_();
            }
        },
        .failed = [](void* data, hyprland_toplevel_export_frame_v1* f) {
            auto* c = static_cast<FrameCtx*>(data);
            CaptureSlot* s = c->slot;
            delete c;
            hyprland_toplevel_export_frame_v1_destroy(f);
            if (s->pendingFrame == f) s->pendingFrame = nullptr;
            s->capturing = false;
            s->stagingBuf.destroy();
            s->lastCaptureDoneMs = monotonicNowMs();
        },
        .linux_dmabuf = [](void*, hyprland_toplevel_export_frame_v1*, uint32_t, uint32_t, uint32_t) {},
        .buffer_done = [](void* data, hyprland_toplevel_export_frame_v1* f) {
            auto* c = static_cast<FrameCtx*>(data);
            CaptureSlot* s = c->slot;
            if (!s->hasShmInfo || s->pendingWidth == 0 || s->pendingHeight == 0) {
                delete c;
                hyprland_toplevel_export_frame_v1_destroy(f);
                if (s->pendingFrame == f) s->pendingFrame = nullptr;
                s->capturing = false;
                return;
            }
            if (!s->stagingBuf.create(s->owner->shm_, static_cast<int>(s->pendingWidth), static_cast<int>(s->pendingHeight), s->pendingFormat, static_cast<int>(s->pendingStride))) {
                delete c;
                hyprland_toplevel_export_frame_v1_destroy(f);
                if (s->pendingFrame == f) s->pendingFrame = nullptr;
                s->capturing = false;
                return;
            }
            hyprland_toplevel_export_frame_v1_copy(f, s->stagingBuf.buffer(), c->ignoreDamage ? 1 : 0);
        }
    };

    hyprland_toplevel_export_frame_v1_add_listener(frame, &kFrameListener, ctx);
}

void ToplevelCapture::syncCaptures(
    bool overviewOpen,
    const Config& cfg,
    const HyprlandSnapshot& snap,
    int focusedMonitorId,
    uint64_t nowMs
) {
    if (!overviewOpen || !cfg.overview.previewsEnabled || !exportMgr_ || !shm_) {
        if (!overviewOpen || !cfg.overview.previewsEnabled) {
            releaseAll();
        }
        return;
    }

    std::unordered_set<uint64_t> activeAddrs;
    for (const auto& w : snap.windows) {
        if (!w.mapped || w.hidden || w.addressNum == 0) continue;
        if (!cfg.overview.includeInactiveMonitorPreviews && w.monitorId != focusedMonitorId) continue;
        activeAddrs.insert(w.addressNum);
    }

    // Prune closed/excluded windows
    for (auto it = slots_.begin(); it != slots_.end(); ) {
        if (!activeAddrs.count(it->first)) {
            cancelPendingFrame(*it->second);
            it = slots_.erase(it);
        } else {
            ++it;
        }
    }

    const bool eventMode = cfg.overview.useEventPreviewMode();
    constexpr uint64_t kLiveIntervalMs = 120; // ~8fps per thumbnail keeps CPU lightweight while feeling live

    for (uint64_t addr : activeAddrs) {
        auto& slotPtr = slots_[addr];
        if (!slotPtr) {
            slotPtr = std::make_unique<CaptureSlot>();
            slotPtr->owner = this;
            slotPtr->addressNum = addr;
        }
        CaptureSlot& slot = *slotPtr;
        if (slot.capturing) continue;

        if (!slot.hasCapturedOnce) {
            startCapture(slot, true);
        } else if (!eventMode && (nowMs - slot.lastCaptureDoneMs) >= kLiveIntervalMs) {
            startCapture(slot, true);
        }
    }
}

void ToplevelCapture::scheduleEventRecapture(uint64_t nowMs, int delayMs) {
    pendingRecaptureAtMs_ = nowMs + static_cast<uint64_t>(std::max(1, delayMs));
}

void ToplevelCapture::tick(
    bool overviewOpen,
    const Config& cfg,
    const HyprlandSnapshot& snap,
    int focusedMonitorId,
    uint64_t nowMs
) {
    if (!overviewOpen || !cfg.overview.previewsEnabled) return;

    if (pendingRecaptureAtMs_ != 0 && nowMs >= pendingRecaptureAtMs_) {
        pendingRecaptureAtMs_ = 0;
        for (auto& [_, slotPtr] : slots_) {
            slotPtr->hasCapturedOnce = false;
        }
    }

    syncCaptures(overviewOpen, cfg, snap, focusedMonitorId, nowMs);
}

void ToplevelCapture::releaseAll() {
    for (auto& [_, slotPtr] : slots_) {
        cancelPendingFrame(*slotPtr);
        slotPtr->stagingBuf.destroy();
        slotPtr->readySurface.reset();
    }
    slots_.clear();
    pendingRecaptureAtMs_ = 0;
}

WindowPreviewFrame ToplevelCapture::getFrame(uint64_t addressNum, const std::string& /*address*/) const {
    auto it = slots_.find(addressNum);
    if (it == slots_.end() || !it->second->readySurface) return {};
    return {
        it->second->readySurface.get(),
        it->second->readyWidth,
        it->second->readyHeight,
        it->second->readyYInvert
    };
}

} // namespace ho
