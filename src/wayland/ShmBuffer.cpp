#include "wayland/ShmBuffer.hpp"

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstring>

namespace ho {

namespace {

const wl_buffer_listener kBufferListener = {
    [](void* data, wl_buffer* /*buf*/) {
        auto* self = static_cast<ShmBuffer*>(data);
        self->setBusy(false);
    }
};

} // namespace

ShmBuffer::~ShmBuffer() {
    destroy();
}

ShmBuffer::ShmBuffer(ShmBuffer&& other) noexcept
    : buffer_(other.buffer_),
      data_(other.data_),
      size_(other.size_),
      fd_(other.fd_),
      width_(other.width_),
      height_(other.height_),
      stride_(other.stride_),
      format_(other.format_),
      busy_(other.busy_),
      cairoSurface_(other.cairoSurface_) {
    other.buffer_ = nullptr;
    other.data_ = nullptr;
    other.size_ = 0;
    other.fd_ = -1;
    other.width_ = 0;
    other.height_ = 0;
    other.stride_ = 0;
    other.busy_ = false;
    other.cairoSurface_ = nullptr;
    if (buffer_) {
        wl_buffer_set_user_data(buffer_, this);
    }
}

ShmBuffer& ShmBuffer::operator=(ShmBuffer&& other) noexcept {
    if (this != &other) {
        destroy();
        buffer_ = other.buffer_;
        data_ = other.data_;
        size_ = other.size_;
        fd_ = other.fd_;
        width_ = other.width_;
        height_ = other.height_;
        stride_ = other.stride_;
        format_ = other.format_;
        busy_ = other.busy_;
        cairoSurface_ = other.cairoSurface_;
        other.buffer_ = nullptr;
        other.data_ = nullptr;
        other.size_ = 0;
        other.fd_ = -1;
        other.width_ = 0;
        other.height_ = 0;
        other.stride_ = 0;
        other.busy_ = false;
        other.cairoSurface_ = nullptr;
        if (buffer_) {
            wl_buffer_set_user_data(buffer_, this);
        }
    }
    return *this;
}

bool ShmBuffer::create(wl_shm* shm, int width, int height, uint32_t format, int customStride) {
    destroy();
    if (!shm || width <= 0 || height <= 0) return false;

    stride_ = customStride > 0 ? customStride : (width * 4);
    size_ = static_cast<size_t>(stride_) * static_cast<size_t>(height);

    fd_ = ::memfd_create("hypr-overview-shm", MFD_CLOEXEC);
    if (fd_ < 0) return false;

    if (::ftruncate(fd_, static_cast<off_t>(size_)) < 0) {
        ::close(fd_);
        fd_ = -1;
        return false;
    }

    data_ = ::mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
    if (data_ == MAP_FAILED) {
        data_ = nullptr;
        ::close(fd_);
        fd_ = -1;
        return false;
    }

    wl_shm_pool* pool = wl_shm_create_pool(shm, fd_, static_cast<int32_t>(size_));
    if (!pool) {
        destroy();
        return false;
    }

    buffer_ = wl_shm_pool_create_buffer(pool, 0, width, height, stride_, format);
    wl_shm_pool_destroy(pool);
    if (!buffer_) {
        destroy();
        return false;
    }

    width_ = width;
    height_ = height;
    format_ = format;
    busy_ = false;

    wl_buffer_add_listener(buffer_, &kBufferListener, this);
    return true;
}

cairo_surface_t* ShmBuffer::ensureCairoSurface() {
    if (cairoSurface_) return cairoSurface_;
    if (!data_ || width_ <= 0 || height_ <= 0) return nullptr;

    cairo_format_t fmt = (format_ == WL_SHM_FORMAT_XRGB8888 || format_ == WL_SHM_FORMAT_XBGR8888)
        ? CAIRO_FORMAT_RGB24
        : CAIRO_FORMAT_ARGB32;

    cairoSurface_ = cairo_image_surface_create_for_data(
        static_cast<unsigned char*>(data_),
        fmt,
        width_,
        height_,
        stride_
    );
    return cairoSurface_;
}

void ShmBuffer::destroy() {
    if (cairoSurface_) {
        cairo_surface_destroy(cairoSurface_);
        cairoSurface_ = nullptr;
    }
    if (buffer_) {
        wl_buffer_destroy(buffer_);
        buffer_ = nullptr;
    }
    if (data_) {
        ::munmap(data_, size_);
        data_ = nullptr;
    }
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    size_ = 0;
    width_ = 0;
    height_ = 0;
    stride_ = 0;
    busy_ = false;
}

} // namespace ho
