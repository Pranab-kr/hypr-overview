#pragma once

#include <cairo/cairo.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace ho {

struct CairoSurfaceDeleter {
    void operator()(cairo_surface_t* s) const {
        if (s) cairo_surface_destroy(s);
    }
};

using CairoSurfacePtr = std::unique_ptr<cairo_surface_t, CairoSurfaceDeleter>;

class IconResolver {
public:
    IconResolver();
    ~IconResolver() = default;

    // Scan XDG desktop entries and detect current icon theme.
    void indexDesktopEntries();

    // Heuristic lookup of a window class -> icon name or absolute path.
    std::string resolveIconName(const std::string& windowClass) const;

    // Resolve an icon name (or absolute path) to a file path on disk.
    std::string resolveIconFile(const std::string& iconName, int preferredSize = 64) const;

    // Load (and cache) an app icon for windowClass at pixelSize. Returns nullptr if not found.
    cairo_surface_t* getAppIcon(const std::string& windowClass, int pixelSize);

    // Load (and cache) an arbitrary image file (PNG, JPEG, SVG) for wallpapers.
    cairo_surface_t* getImage(const std::string& filePath, int targetWidth = 0, int targetHeight = 0);

    // Clear cached surfaces (e.g. on config reload).
    void clearImageCache();

    // Direct loader helper (PNG, JPEG, SVG)
    static CairoSurfacePtr loadImageFile(const std::string& filePath, int targetWidth = 0, int targetHeight = 0);

private:
    struct DesktopEntry {
        std::string id;       // e.g. "firefox" (stem of firefox.desktop)
        std::string wmClass;  // StartupWMClass
        std::string name;     // Name=
        std::string icon;     // Icon=
    };

    void detectIconTheme();
    void scanApplicationsDir(const std::string& dirPath);
    static std::string toLower(const std::string& s);
    static std::string normalizeToken(const std::string& s);

    std::vector<DesktopEntry> entries_;
    std::unordered_map<std::string, std::string> byExactId_;
    std::unordered_map<std::string, std::string> byWmClass_;
    std::unordered_map<std::string, std::string> byName_;

    std::vector<std::string> iconThemes_;
    std::vector<std::string> iconSearchDirs_;

    std::unordered_map<std::string, std::string> resolvedPathCache_;
    std::unordered_map<std::string, CairoSurfacePtr> iconSurfaceCache_;
    std::unordered_map<std::string, CairoSurfacePtr> imageSurfaceCache_;
};

} // namespace ho
