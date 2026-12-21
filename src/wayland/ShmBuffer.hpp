#pragma once

#include <cairo/cairo.h>
#include <wayland-client.h>

#include <cstddef>
#include <cstdint>

namespace ho {

class ShmBuffer {
public:
    ShmBuffer() = default;
    ~ShmBuffer();

    ShmBuffer(const ShmBuffer&) = delete;
    ShmBuffer& operator=(const ShmBuffer&) = delete;

    ShmBuffer(ShmBuffer&& other) noexcept;
    ShmBuffer& operator=(ShmBuffer&& other) noexcept;

    bool create(wl_shm* shm, int width, int height, uint32_t format = WL_SHM_FORMAT_ARGB8888, int customStride = 0);
    void destroy();

    wl_buffer* buffer() const { return buffer_; }
    void* data() const { return data_; }
    cairo_surface_t* cairoSurface() const { return cairoSurface_; }
    int width() const { return width_; }
    int height() const { return height_; }
    int stride() const { return stride_; }
    size_t size() const { return size_; }
    uint32_t format() const { return format_; }
    bool busy() const { return busy_; }
    void setBusy(bool b) { busy_ = b; }

    // Ensure a Cairo image surface wraps this SHM buffer (converting ABGR/XBGR if needed)
    cairo_surface_t* ensureCairoSurface();

private:
    static void handleRelease(void* data, wl_buffer* buf);

    wl_buffer* buffer_ = nullptr;
    void* data_ = nullptr;
    size_t size_ = 0;
    int fd_ = -1;
    int width_ = 0;
    int height_ = 0;
    int stride_ = 0;
    uint32_t format_ = WL_SHM_FORMAT_ARGB8888;
    bool busy_ = false;
    cairo_surface_t* cairoSurface_ = nullptr;
};

} // namespace ho
