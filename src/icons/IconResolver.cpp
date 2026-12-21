#include "icons/IconResolver.hpp"

#include "core/Config.hpp"

#include <librsvg/rsvg.h>
#include <png.h>
#include <jpeglib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace ho {

namespace fs = std::filesystem;

namespace {

std::vector<std::string> splitColon(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t pos = s.find(':', start);
        std::string part = (pos == std::string::npos) ? s.substr(start) : s.substr(start, pos - start);
        if (!part.empty()) out.push_back(part);
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return out;
}

CairoSurfacePtr loadPng(const std::string& path) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return nullptr;

    unsigned char header[8];
    if (std::fread(header, 1, 8, fp) != 8 || png_sig_cmp(header, 0, 8) != 0) {
        std::fclose(fp);
        return nullptr;
    }

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png) {
        std::fclose(fp);
        return nullptr;
    }
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_read_struct(&png, nullptr, nullptr);
        std::fclose(fp);
        return nullptr;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr);
        std::fclose(fp);
        return nullptr;
    }

    png_init_io(png, fp);
    png_set_sig_bytes(png, 8);
    png_read_info(png, info);

    png_uint_32 w = png_get_image_width(png, info);
    png_uint_32 h = png_get_image_height(png, info);
    png_byte colorType = png_get_color_type(png, info);
    png_byte bitDepth = png_get_bit_depth(png, info);

    if (w == 0 || h == 0 || w > 16384 || h > 16384) {
        png_destroy_read_struct(&png, &info, nullptr);
        std::fclose(fp);
        return nullptr;
    }

    if (bitDepth == 16) png_set_strip_16(png);
    if (colorType == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (colorType == PNG_COLOR_TYPE_GRAY && bitDepth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (colorType == PNG_COLOR_TYPE_RGB || colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
    }
    if (colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    png_read_update_info(png, info);

    CairoSurfacePtr surface(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, static_cast<int>(w), static_cast<int>(h)));
    if (cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS) {
        png_destroy_read_struct(&png, &info, nullptr);
        std::fclose(fp);
        return nullptr;
    }

    std::vector<unsigned char> rgba(static_cast<size_t>(w) * h * 4);
    std::vector<png_bytep> rowPtrs(h);
    for (png_uint_32 y = 0; y < h; ++y) {
        rowPtrs[y] = rgba.data() + static_cast<size_t>(y) * w * 4;
    }
    png_read_image(png, rowPtrs.data());
    png_destroy_read_struct(&png, &info, nullptr);
    std::fclose(fp);

    // Convert RGBA -> premultiplied ARGB32 (host endian BGRA on little endian)
    unsigned char* dst = cairo_image_surface_get_data(surface.get());
    int dstStride = cairo_image_surface_get_stride(surface.get());
    for (png_uint_32 y = 0; y < h; ++y) {
        const unsigned char* srcRow = rgba.data() + static_cast<size_t>(y) * w * 4;
        uint32_t* dstRow = reinterpret_cast<uint32_t*>(dst + static_cast<size_t>(y) * dstStride);
        for (png_uint_32 x = 0; x < w; ++x) {
            uint32_t r = srcRow[x * 4 + 0];
            uint32_t g = srcRow[x * 4 + 1];
            uint32_t b = srcRow[x * 4 + 2];
            uint32_t a = srcRow[x * 4 + 3];
            uint32_t pr = (r * a + 127) / 255;
            uint32_t pg = (g * a + 127) / 255;
            uint32_t pb = (b * a + 127) / 255;
            dstRow[x] = (a << 24) | (pr << 16) | (pg << 8) | pb;
        }
    }
    cairo_surface_mark_dirty(surface.get());
    return surface;
}

struct JpegErrMgr {
    jpeg_error_mgr pub;
    jmp_buf setjmpBuf;
};

void jpegErrorExit(j_common_ptr cinfo) {
    auto* myerr = reinterpret_cast<JpegErrMgr*>(cinfo->err);
    longjmp(myerr->setjmpBuf, 1);
}

CairoSurfacePtr loadJpeg(const std::string& path) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return nullptr;

    jpeg_decompress_struct cinfo{};
    JpegErrMgr jerr{};
    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = jpegErrorExit;

    if (setjmp(jerr.setjmpBuf)) {
        jpeg_destroy_decompress(&cinfo);
        std::fclose(fp);
        return nullptr;
    }

    jpeg_create_decompress(&cinfo);
    jpeg_stdio_src(&cinfo, fp);
    jpeg_read_header(&cinfo, TRUE);
    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);

    unsigned w = cinfo.output_width;
    unsigned h = cinfo.output_height;
    if (w == 0 || h == 0 || w > 16384 || h > 16384) {
        jpeg_finish_decompress(&cinfo);
        jpeg_destroy_decompress(&cinfo);
        std::fclose(fp);
        return nullptr;
    }

    CairoSurfacePtr surface(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, static_cast<int>(w), static_cast<int>(h)));
    if (cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS) {
        jpeg_finish_decompress(&cinfo);
        jpeg_destroy_decompress(&cinfo);
        std::fclose(fp);
        return nullptr;
    }

    std::vector<unsigned char> rowBuf(static_cast<size_t>(w) * 3);
    unsigned char* dst = cairo_image_surface_get_data(surface.get());
    int dstStride = cairo_image_surface_get_stride(surface.get());

    while (cinfo.output_scanline < h) {
        unsigned y = cinfo.output_scanline;
        unsigned char* ptr = rowBuf.data();
        jpeg_read_scanlines(&cinfo, &ptr, 1);
        uint32_t* dstRow = reinterpret_cast<uint32_t*>(dst + static_cast<size_t>(y) * dstStride);
        for (unsigned x = 0; x < w; ++x) {
            uint32_t r = rowBuf[x * 3 + 0];
            uint32_t g = rowBuf[x * 3 + 1];
            uint32_t b = rowBuf[x * 3 + 2];
            dstRow[x] = (0xFFu << 24) | (r << 16) | (g << 8) | b;
        }
    }

    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    std::fclose(fp);
    cairo_surface_mark_dirty(surface.get());
    return surface;
}

CairoSurfacePtr loadSvg(const std::string& path, int targetWidth, int targetHeight) {
    GError* err = nullptr;
    RsvgHandle* handle = rsvg_handle_new_from_file(path.c_str(), &err);
    if (!handle) {
        if (err) g_error_free(err);
        return nullptr;
    }

    gdouble intrinsicW = 64.0;
    gdouble intrinsicH = 64.0;
    if (!rsvg_handle_get_intrinsic_size_in_pixels(handle, &intrinsicW, &intrinsicH) ||
        intrinsicW <= 0.0 || intrinsicH <= 0.0) {
        intrinsicW = 64.0;
        intrinsicH = 64.0;
    }

    int w = targetWidth > 0 ? targetWidth : static_cast<int>(std::lround(intrinsicW));
    int h = targetHeight > 0 ? targetHeight : static_cast<int>(std::lround(intrinsicH));
    w = std::clamp(w, 8, 4096);
    h = std::clamp(h, 8, 4096);

    CairoSurfacePtr surface(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h));
    if (cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS) {
        g_object_unref(handle);
        return nullptr;
    }

    cairo_t* cr = cairo_create(surface.get());
    RsvgRectangle viewport{0.0, 0.0, static_cast<double>(w), static_cast<double>(h)};
    rsvg_handle_render_document(handle, cr, &viewport, &err);
    if (err) g_error_free(err);
    cairo_destroy(cr);
    g_object_unref(handle);
    return surface;
}

} // namespace

IconResolver::IconResolver() {
    detectIconTheme();
    indexDesktopEntries();
}

std::string IconResolver::toLower(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string IconResolver::normalizeToken(const std::string& s) {
    std::string low = toLower(s);
    // Strip NixOS .foo-wrapped suffix/prefix
    if (!low.empty() && low.front() == '.') low.erase(0, 1);
    const std::string wrapped = "-wrapped";
    if (low.size() > wrapped.size() && low.compare(low.size() - wrapped.size(), wrapped.size(), wrapped) == 0) {
        low.erase(low.size() - wrapped.size());
    }
    return low;
}

void IconResolver::detectIconTheme() {
    iconThemes_.clear();
    iconSearchDirs_.clear();

    const char* home = std::getenv("HOME");
    std::string homeStr = (home && *home) ? std::string(home) : "";

    // Check GTK3/GTK4 settings.ini for user's configured icon theme
    if (!homeStr.empty()) {
        const char* xdgCfg = std::getenv("XDG_CONFIG_HOME");
        std::string cfgBase = (xdgCfg && *xdgCfg) ? std::string(xdgCfg) : (homeStr + "/.config");
        std::array<std::string, 2> gtkFiles = {
            cfgBase + "/gtk-4.0/settings.ini",
            cfgBase + "/gtk-3.0/settings.ini"
        };
        for (const auto& f : gtkFiles) {
            std::ifstream ifs(f);
            if (!ifs.is_open()) continue;
            std::string line;
            while (std::getline(ifs, line)) {
                auto pos = line.find("gtk-icon-theme-name");
                if (pos == std::string::npos) continue;
                auto eq = line.find('=', pos);
                if (eq == std::string::npos) continue;
                std::string val = line.substr(eq + 1);
                auto a = val.find_first_not_of(" \t\r\n");
                auto b = val.find_last_not_of(" \t\r\n");
                if (a != std::string::npos) {
                    val = val.substr(a, b - a + 1);
                    if (!val.empty() && std::find(iconThemes_.begin(), iconThemes_.end(), val) == iconThemes_.end()) {
                        iconThemes_.push_back(val);
                    }
                }
            }
        }
    }

    for (const char* fallback : {"Papirus-Dark", "Papirus", "Adwaita", "breeze-dark", "breeze", "hicolor"}) {
        if (std::find(iconThemes_.begin(), iconThemes_.end(), fallback) == iconThemes_.end()) {
            iconThemes_.push_back(fallback);
        }
    }

    if (!homeStr.empty()) {
        iconSearchDirs_.push_back(homeStr + "/.local/share/icons");
        iconSearchDirs_.push_back(homeStr + "/.icons");
        iconSearchDirs_.push_back(homeStr + "/.local/share/flatpak/exports/share/icons");
    }
    const char* xdgData = std::getenv("XDG_DATA_DIRS");
    std::vector<std::string> dataDirs = (xdgData && *xdgData)
        ? splitColon(xdgData)
        : std::vector<std::string>{"/usr/local/share", "/usr/share"};
    for (const auto& d : dataDirs) {
        iconSearchDirs_.push_back(d + "/icons");
    }
    iconSearchDirs_.push_back("/var/lib/flatpak/exports/share/icons");
    iconSearchDirs_.push_back("/usr/share/pixmaps");
}

void IconResolver::scanApplicationsDir(const std::string& dirPath) {
    std::error_code ec;
    if (!fs::exists(dirPath, ec) || !fs::is_directory(dirPath, ec)) return;

    for (const auto& entry : fs::recursive_directory_iterator(dirPath, fs::directory_options::skip_permission_denied, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        if (entry.path().extension() != ".desktop") continue;

        std::ifstream ifs(entry.path());
        if (!ifs.is_open()) continue;

        DesktopEntry de;
        de.id = entry.path().stem().string();
        bool inMainGroup = false;
        std::string line;
        while (std::getline(ifs, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            if (line[0] == '[') {
                inMainGroup = (line == "[Desktop Entry]");
                continue;
            }
            if (!inMainGroup) continue;
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string key = line.substr(0, eq);
            std::string val = line.substr(eq + 1);
            if (key == "Icon") de.icon = val;
            else if (key == "StartupWMClass") de.wmClass = val;
            else if (key == "Name" && de.name.empty()) de.name = val;
        }

        if (de.icon.empty()) continue;

        std::string idLow = toLower(de.id);
        byExactId_.try_emplace(idLow, de.icon);
        // Also index last dot-segment for reverse-DNS IDs (e.g. org.mozilla.firefox -> firefox)
        auto lastDot = idLow.rfind('.');
        if (lastDot != std::string::npos && lastDot + 1 < idLow.size()) {
            byExactId_.try_emplace(idLow.substr(lastDot + 1), de.icon);
        }
        if (!de.wmClass.empty()) {
            byWmClass_.try_emplace(toLower(de.wmClass), de.icon);
        }
        if (!de.name.empty()) {
            byName_.try_emplace(toLower(de.name), de.icon);
        }
        entries_.push_back(std::move(de));
    }
}

void IconResolver::indexDesktopEntries() {
    entries_.clear();
    byExactId_.clear();
    byWmClass_.clear();
    byName_.clear();
    resolvedPathCache_.clear();

    const char* home = std::getenv("HOME");
    if (home && *home) {
        std::string homeStr(home);
        scanApplicationsDir(homeStr + "/.local/share/applications");
        scanApplicationsDir(homeStr + "/.local/share/flatpak/exports/share/applications");
    }

    const char* xdgData = std::getenv("XDG_DATA_DIRS");
    std::vector<std::string> dataDirs = (xdgData && *xdgData)
        ? splitColon(xdgData)
        : std::vector<std::string>{"/usr/local/share", "/usr/share"};
    for (const auto& d : dataDirs) {
        scanApplicationsDir(d + "/applications");
    }
    scanApplicationsDir("/var/lib/flatpak/exports/share/applications");
}

std::string IconResolver::resolveIconName(const std::string& windowClass) const {
    if (windowClass.empty()) return "";
    std::string raw = normalizeToken(windowClass);

    if (auto it = byWmClass_.find(raw); it != byWmClass_.end()) return it->second;
    if (auto it = byExactId_.find(raw); it != byExactId_.end()) return it->second;
    if (auto it = byName_.find(raw); it != byName_.end()) return it->second;

    // Strip reverse-DNS prefix from class if present
    auto lastDot = raw.rfind('.');
    if (lastDot != std::string::npos && lastDot + 1 < raw.size()) {
        std::string tail = raw.substr(lastDot + 1);
        if (auto it = byWmClass_.find(tail); it != byWmClass_.end()) return it->second;
        if (auto it = byExactId_.find(tail); it != byExactId_.end()) return it->second;
    }

    // Substring heuristic fallback
    for (const auto& de : entries_) {
        std::string idLow = toLower(de.id);
        if (idLow.find(raw) != std::string::npos || raw.find(idLow) != std::string::npos) {
            return de.icon;
        }
    }

    // Fall back to trying the class name itself as an icon theme name
    return raw;
}

std::string IconResolver::resolveIconFile(const std::string& iconName, int preferredSize) const {
    if (iconName.empty()) return "";
    std::error_code ec;
    if (iconName[0] == '/' && fs::exists(iconName, ec)) {
        return iconName;
    }

    std::vector<std::string> sizeDirs = {
        "scalable", "128x128", "96x96", "64x64", "48x48", "256x256", "32x32", "512x512"
    };
    if (preferredSize <= 48) {
        sizeDirs = {"64x64", "48x48", "scalable", "96x96", "128x128", "32x32", "256x256"};
    }
    const std::array<std::string, 3> subdirs = {"apps", "places", "mimetypes"};
    const std::array<std::string, 2> exts = {".svg", ".png"};

    for (const auto& baseDir : iconSearchDirs_) {
        if (!fs::exists(baseDir, ec)) continue;
        // Direct pixmaps check
        for (const auto& ext : exts) {
            fs::path direct = fs::path(baseDir) / (iconName + ext);
            if (fs::exists(direct, ec)) return direct.string();
        }
        for (const auto& theme : iconThemes_) {
            fs::path themeDir = fs::path(baseDir) / theme;
            if (!fs::exists(themeDir, ec)) continue;
            for (const auto& sz : sizeDirs) {
                for (const auto& cat : subdirs) {
                    // Check both <theme>/<size>/<cat>/<icon>.ext and <theme>/<cat>/<size>/<icon>.ext
                    for (const auto& ext : exts) {
                        fs::path p1 = themeDir / sz / cat / (iconName + ext);
                        if (fs::exists(p1, ec)) return p1.string();
                        fs::path p2 = themeDir / cat / sz / (iconName + ext);
                        if (fs::exists(p2, ec)) return p2.string();
                    }
                }
            }
        }
    }
    return "";
}

CairoSurfacePtr IconResolver::loadImageFile(const std::string& filePath, int targetWidth, int targetHeight) {
    if (filePath.empty()) return nullptr;
    std::string expanded = ConfigManager::expandPath(filePath);
    if (expanded.rfind("file://", 0) == 0) {
        expanded = expanded.substr(7);
    }
    std::error_code ec;
    if (!fs::exists(expanded, ec)) return nullptr;

    std::string ext = toLower(fs::path(expanded).extension().string());
    if (ext == ".svg" || ext == ".svgz") {
        return loadSvg(expanded, targetWidth, targetHeight);
    }
    if (ext == ".png") {
        return loadPng(expanded);
    }
    if (ext == ".jpg" || ext == ".jpeg") {
        return loadJpeg(expanded);
    }
    // Try PNG then JPEG as content-based fallback
    if (auto s = loadPng(expanded)) return s;
    return loadJpeg(expanded);
}

cairo_surface_t* IconResolver::getAppIcon(const std::string& windowClass, int pixelSize) {
    if (windowClass.empty()) return nullptr;
    int bucketSize = std::clamp(((pixelSize + 15) / 16) * 16, 24, 256);
    std::string cacheKey = toLower(windowClass) + "@" + std::to_string(bucketSize);
    if (auto it = iconSurfaceCache_.find(cacheKey); it != iconSurfaceCache_.end()) {
        return it->second.get();
    }

    std::string iconPath;
    std::string clsKey = toLower(windowClass);
    if (auto it = resolvedPathCache_.find(clsKey); it != resolvedPathCache_.end()) {
        iconPath = it->second;
    } else {
        std::string name = resolveIconName(windowClass);
        iconPath = resolveIconFile(name, bucketSize);
        resolvedPathCache_[clsKey] = iconPath;
    }

    CairoSurfacePtr surf = iconPath.empty() ? nullptr : loadImageFile(iconPath, bucketSize, bucketSize);
    cairo_surface_t* raw = surf.get();
    iconSurfaceCache_[cacheKey] = std::move(surf);
    return raw;
}

cairo_surface_t* IconResolver::getImage(const std::string& filePath, int targetWidth, int targetHeight) {
    if (filePath.empty()) return nullptr;
    std::string key = filePath + "#" + std::to_string(targetWidth) + "x" + std::to_string(targetHeight);
    if (auto it = imageSurfaceCache_.find(key); it != imageSurfaceCache_.end()) {
        return it->second.get();
    }
    CairoSurfacePtr surf = loadImageFile(filePath, targetWidth, targetHeight);
    cairo_surface_t* raw = surf.get();
    imageSurfaceCache_[key] = std::move(surf);
    return raw;
}

void IconResolver::clearImageCache() {
    imageSurfaceCache_.clear();
}

} // namespace ho
