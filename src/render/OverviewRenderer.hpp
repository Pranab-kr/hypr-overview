#pragma once

#include "core/Config.hpp"
#include "core/Theme.hpp"
#include "icons/IconResolver.hpp"
#include "layout/OverviewModel.hpp"

#include <cairo/cairo.h>

#include <functional>
#include <string>

namespace ho {

struct WindowPreviewFrame {
    cairo_surface_t* surface = nullptr; // Non-owning; owned by ToplevelCapture
    int width = 0;
    int height = 0;
    bool yInvert = false;
};

using PreviewLookupFn = std::function<WindowPreviewFrame(uint64_t addressNum, const std::string& address)>;

class OverviewRenderer {
public:
    OverviewRenderer() = default;
    ~OverviewRenderer() = default;

    // Render full monitor overview onto a Cairo context in logical coordinates.
    // (Caller applies cairo_scale(cr, bufferScale, bufferScale) for HiDPI / fractional scale.)
    void render(
        cairo_t* cr,
        const MonitorOverviewLayout& layout,
        const Config& cfg,
        const ThemeManager& theme,
        IconResolver& icons,
        double openProgress,
        const PreviewLookupFn& previewLookup
    );

private:
    void drawRoundedRectPath(cairo_t* cr, double x, double y, double w, double h, double r) const;
    void drawGlassOverlay(cairo_t* cr, const Rect& r, double radius, double shineOpacity, double borderOpacity, double shineScale, double innerBorderScale) const;
    void drawWallpaper(cairo_t* cr, const Rect& r, double radius, cairo_surface_t* img) const;
    void drawDropShadow(cairo_t* cr, const Rect& target, double radius, double elevationMargin, const Color& shadowColor);
    void drawTextCentered(cairo_t* cr, const Rect& r, const std::string& text, const std::string& fontFamily, double pixelSize, bool demiBold, const Color& color, bool ellipsize = false) const;
    void drawTextLeft(cairo_t* cr, double x, double y, double maxWidth, const std::string& text, const std::string& fontFamily, double pixelSize, bool demiBold, const Color& color) const;
    void drawWindow(
        cairo_t* cr,
        const WindowTileLayout& wt,
        const MonitorOverviewLayout& layout,
        const Config& cfg,
        const ThemeManager& theme,
        IconResolver& icons,
        const PreviewLookupFn& previewLookup
    ) const;
    void drawStrip(
        cairo_t* cr,
        const WorkspaceStripLayout& strip,
        const MonitorOverviewLayout& layout,
        const Config& cfg,
        const ThemeManager& theme,
        IconResolver& icons
    ) const;
    void drawTooltip(
        cairo_t* cr,
        const MonitorOverviewLayout& layout,
        const Config& cfg,
        const ThemeManager& theme
    ) const;

    // Cached blurred panel shadow surface
    CairoSurfacePtr shadowCache_;
    int shadowCacheW_ = 0;
    int shadowCacheH_ = 0;
    double shadowCacheRadius_ = 0.0;
    double shadowCacheBlur_ = 0.0;
    Color shadowCacheColor_{};
};

} // namespace ho
