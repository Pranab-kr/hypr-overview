#include "render/OverviewRenderer.hpp"

#include <pango/pangocairo.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ho {

namespace {

inline void setSourceColor(cairo_t* cr, const Color& c) {
    cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a);
}

// Fast 3-pass separable box blur on an ARGB32 Cairo surface (approximates Gaussian blur)
void blurSurfaceARGB32(cairo_surface_t* surf, int radius) {
    if (!surf || radius <= 0) return;
    cairo_surface_flush(surf);
    int w = cairo_image_surface_get_width(surf);
    int h = cairo_image_surface_get_height(surf);
    int stride = cairo_image_surface_get_stride(surf);
    unsigned char* data = cairo_image_surface_get_data(surf);
    if (!data || w <= 0 || h <= 0) return;

    std::vector<uint8_t> tmp(static_cast<size_t>(h) * stride);
    int win = radius * 2 + 1;

    for (int pass = 0; pass < 3; ++pass) {
        // Horizontal
        for (int y = 0; y < h; ++y) {
            const uint8_t* src = data + static_cast<size_t>(y) * stride;
            uint8_t* dst = tmp.data() + static_cast<size_t>(y) * stride;
            int sum[4] = {0, 0, 0, 0};
            for (int i = -radius; i <= radius; ++i) {
                int x = std::clamp(i, 0, w - 1);
                for (int c = 0; c < 4; ++c) sum[c] += src[x * 4 + c];
            }
            for (int x = 0; x < w; ++x) {
                for (int c = 0; c < 4; ++c) dst[x * 4 + c] = static_cast<uint8_t>(sum[c] / win);
                int xOut = std::clamp(x - radius, 0, w - 1);
                int xIn = std::clamp(x + radius + 1, 0, w - 1);
                for (int c = 0; c < 4; ++c) {
                    sum[c] += src[xIn * 4 + c] - src[xOut * 4 + c];
                }
            }
        }
        // Vertical
        for (int x = 0; x < w; ++x) {
            int sum[4] = {0, 0, 0, 0};
            for (int i = -radius; i <= radius; ++i) {
                int y = std::clamp(i, 0, h - 1);
                const uint8_t* p = tmp.data() + static_cast<size_t>(y) * stride + x * 4;
                for (int c = 0; c < 4; ++c) sum[c] += p[c];
            }
            for (int y = 0; y < h; ++y) {
                uint8_t* dst = data + static_cast<size_t>(y) * stride + x * 4;
                for (int c = 0; c < 4; ++c) dst[c] = static_cast<uint8_t>(sum[c] / win);
                int yOut = std::clamp(y - radius, 0, h - 1);
                int yIn = std::clamp(y + radius + 1, 0, h - 1);
                const uint8_t* pOut = tmp.data() + static_cast<size_t>(yOut) * stride + x * 4;
                const uint8_t* pIn = tmp.data() + static_cast<size_t>(yIn) * stride + x * 4;
                for (int c = 0; c < 4; ++c) {
                    sum[c] += pIn[c] - pOut[c];
                }
            }
        }
    }
    cairo_surface_mark_dirty(surf);
}

} // namespace

void OverviewRenderer::drawRoundedRectPath(cairo_t* cr, double x, double y, double w, double h, double r) const {
    if (w <= 0.0 || h <= 0.0) return;
    r = std::clamp(r, 0.0, std::min(w, h) * 0.5);
    constexpr double kPi = 3.14159265358979323846;
    cairo_new_sub_path(cr);
    if (r < 0.5) {
        cairo_rectangle(cr, x, y, w, h);
        return;
    }
    cairo_arc(cr, x + w - r, y + r, r, -kPi * 0.5, 0.0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0.0, kPi * 0.5);
    cairo_arc(cr, x + r, y + h - r, r, kPi * 0.5, kPi);
    cairo_arc(cr, x + r, y + r, r, kPi, kPi * 1.5);
    cairo_close_path(cr);
}

void OverviewRenderer::drawGlassOverlay(
    cairo_t* cr,
    const Rect& r,
    double radius,
    double shineOpacity,
    double borderOpacity,
    double shineScale,
    double innerBorderScale
) const {
    cairo_save(cr);
    drawRoundedRectPath(cr, r.x, r.y, r.w, r.h, radius);
    cairo_pattern_t* grad = cairo_pattern_create_linear(r.x, r.y, r.x, r.y + r.h);
    cairo_pattern_add_color_stop_rgba(grad, 0.0, 1.0, 1.0, 1.0, shineOpacity * shineScale);
    cairo_pattern_add_color_stop_rgba(grad, 0.45, 1.0, 1.0, 1.0, 0.0);
    cairo_pattern_add_color_stop_rgba(grad, 1.0, 0.0, 0.0, 0.0, shineOpacity * (shineScale * 0.62));
    cairo_set_source(cr, grad);
    cairo_fill(cr);
    cairo_pattern_destroy(grad);

    // 1px inner specular border
    if (r.w > 3.0 && r.h > 3.0) {
        drawRoundedRectPath(cr, r.x + 1.5, r.y + 1.5, r.w - 3.0, r.h - 3.0, std::max(0.0, radius - 1.0));
        cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, borderOpacity * innerBorderScale);
        cairo_set_line_width(cr, 1.0);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
}

void OverviewRenderer::drawWallpaper(cairo_t* cr, const Rect& r, double radius, cairo_surface_t* img) const {
    if (!img) return;
    int iw = cairo_image_surface_get_width(img);
    int ih = cairo_image_surface_get_height(img);
    if (iw <= 0 || ih <= 0) return;

    cairo_save(cr);
    drawRoundedRectPath(cr, r.x, r.y, r.w, r.h, radius);
    cairo_clip(cr);

    // PreserveAspectCrop
    double scale = std::max(r.w / iw, r.h / ih);
    double dw = iw * scale;
    double dh = ih * scale;
    double ox = r.x + (r.w - dw) * 0.5;
    double oy = r.y + (r.h - dh) * 0.5;

    cairo_translate(cr, ox, oy);
    cairo_scale(cr, scale, scale);
    cairo_set_source_surface(cr, img, 0.0, 0.0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
    cairo_paint(cr);
    cairo_restore(cr);
}

void OverviewRenderer::drawDropShadow(cairo_t* cr, const Rect& target, double radius, double elevationMargin, const Color& shadowColor) {
    if (elevationMargin <= 0.5 || shadowColor.a <= 0.001) return;
    double blur = std::max(2.0, 0.9 * elevationMargin);
    int pad = static_cast<int>(std::ceil(blur * 2.0 + 4.0));
    int cw = static_cast<int>(std::ceil(target.w)) + pad * 2;
    int ch = static_cast<int>(std::ceil(target.h)) + pad * 2;
    if (cw <= 0 || ch <= 0 || cw > 8192 || ch > 8192) return;

    bool cacheHit = shadowCache_ &&
        shadowCacheW_ == cw &&
        shadowCacheH_ == ch &&
        std::fabs(shadowCacheRadius_ - radius) < 0.25 &&
        std::fabs(shadowCacheBlur_ - blur) < 0.25 &&
        shadowCacheColor_ == shadowColor;

    if (!cacheHit) {
        shadowCache_.reset(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, cw, ch));
        if (cairo_surface_status(shadowCache_.get()) != CAIRO_STATUS_SUCCESS) {
            shadowCache_.reset();
            return;
        }
        cairo_t* scr = cairo_create(shadowCache_.get());
        cairo_set_operator(scr, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_rgba(scr, 0, 0, 0, 0);
        cairo_paint(scr);
        cairo_set_operator(scr, CAIRO_OPERATOR_OVER);

        drawRoundedRectPath(scr, pad - 1.0, pad - 1.0, target.w + 2.0, target.h + 2.0, radius);
        setSourceColor(scr, shadowColor);
        cairo_fill(scr);
        cairo_destroy(scr);

        blurSurfaceARGB32(shadowCache_.get(), std::clamp(static_cast<int>(std::lround(blur * 0.6)), 1, 24));

        shadowCacheW_ = cw;
        shadowCacheH_ = ch;
        shadowCacheRadius_ = radius;
        shadowCacheBlur_ = blur;
        shadowCacheColor_ = shadowColor;
    }

    cairo_save(cr);
    cairo_set_source_surface(cr, shadowCache_.get(), target.x - pad, target.y - pad + 1.0);
    cairo_paint(cr);
    cairo_restore(cr);
}

void OverviewRenderer::drawTextCentered(
    cairo_t* cr,
    const Rect& r,
    const std::string& text,
    const std::string& fontFamily,
    double pixelSize,
    bool demiBold,
    const Color& color,
    bool ellipsize
) const {
    if (text.empty() || r.w <= 1.0 || r.h <= 1.0) return;

    cairo_save(cr);
    PangoLayout* pl = pango_cairo_create_layout(cr);
    PangoFontDescription* desc = pango_font_description_new();
    pango_font_description_set_family(desc, fontFamily.empty() ? "sans-serif" : fontFamily.c_str());
    pango_font_description_set_absolute_size(desc, std::max(6.0, pixelSize) * PANGO_SCALE);
    pango_font_description_set_weight(desc, demiBold ? PANGO_WEIGHT_SEMIBOLD : PANGO_WEIGHT_NORMAL);
    pango_layout_set_font_description(pl, desc);
    pango_layout_set_text(pl, text.c_str(), static_cast<int>(text.size()));
    pango_layout_set_alignment(pl, PANGO_ALIGN_CENTER);

    if (ellipsize) {
        pango_layout_set_width(pl, static_cast<int>(r.w * PANGO_SCALE));
        pango_layout_set_ellipsize(pl, PANGO_ELLIPSIZE_END);
    }

    int tw = 0, th = 0;
    pango_layout_get_pixel_size(pl, &tw, &th);

    double tx = ellipsize ? r.x : (r.x + (r.w - tw) * 0.5);
    double ty = r.y + (r.h - th) * 0.5;
    cairo_move_to(cr, tx, ty);
    setSourceColor(cr, color);
    pango_cairo_show_layout(cr, pl);

    pango_font_description_free(desc);
    g_object_unref(pl);
    cairo_restore(cr);
}

void OverviewRenderer::drawTextLeft(
    cairo_t* cr,
    double x,
    double y,
    double maxWidth,
    const std::string& text,
    const std::string& fontFamily,
    double pixelSize,
    bool demiBold,
    const Color& color
) const {
    if (text.empty()) return;

    cairo_save(cr);
    PangoLayout* pl = pango_cairo_create_layout(cr);
    PangoFontDescription* desc = pango_font_description_new();
    pango_font_description_set_family(desc, fontFamily.empty() ? "sans-serif" : fontFamily.c_str());
    pango_font_description_set_absolute_size(desc, std::max(6.0, pixelSize) * PANGO_SCALE);
    pango_font_description_set_weight(desc, demiBold ? PANGO_WEIGHT_SEMIBOLD : PANGO_WEIGHT_NORMAL);
    pango_layout_set_font_description(pl, desc);
    pango_layout_set_text(pl, text.c_str(), static_cast<int>(text.size()));
    if (maxWidth > 0.0) {
        pango_layout_set_width(pl, static_cast<int>(maxWidth * PANGO_SCALE));
        pango_layout_set_ellipsize(pl, PANGO_ELLIPSIZE_END);
    }

    cairo_move_to(cr, x, y);
    setSourceColor(cr, color);
    pango_cairo_show_layout(cr, pl);

    pango_font_description_free(desc);
    g_object_unref(pl);
    cairo_restore(cr);
}

void OverviewRenderer::drawStrip(
    cairo_t* cr,
    const WorkspaceStripLayout& strip,
    const MonitorOverviewLayout& layout,
    const Config& cfg,
    const ThemeManager& theme,
    IconResolver& icons
) const {
    if (!strip.visible) return;
    using namespace color_utils;

    const auto& cols = theme.colors();
    const auto& fx = cfg.overview.effects;
    const double scale = cfg.overview.scale;
    const double effPanelOp = fx.glassMode ? std::min(fx.panelOpacity, 0.72) : fx.panelOpacity;
    const double effWsOp = fx.glassMode ? std::min(fx.workspaceOpacity, 0.62) : fx.workspaceOpacity;

    double containerRadius = cfg.appearance.rounding.normal * scale;
    Color stripBg = applyAlpha(
        fx.glassMode ? mix(cols.colLayer0, cols.colLayer1, 0.70) : cols.colLayer1,
        fx.glassMode ? std::min(0.74, effPanelOp) : effWsOp
    );
    Color stripBorder = applyAlpha(cols.colLayer2Border, fx.glassMode ? fx.glassBorderOpacity : 0.65);

    // Strip container
    cairo_save(cr);
    drawRoundedRectPath(cr, strip.containerRect.x, strip.containerRect.y, strip.containerRect.w, strip.containerRect.h, containerRadius);
    setSourceColor(cr, stripBg);
    cairo_fill_preserve(cr);
    setSourceColor(cr, stripBorder);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);

    // Header accent tint clipped inside strip container
    cairo_save(cr);
    drawRoundedRectPath(cr, strip.containerRect.x, strip.containerRect.y, strip.containerRect.w, strip.containerRect.h, containerRadius);
    cairo_clip(cr);
    drawRoundedRectPath(cr, strip.headerRect.x, strip.headerRect.y, strip.headerRect.w, strip.headerRect.h, containerRadius);
    setSourceColor(cr, applyAlpha(cols.colSecondary, fx.glassMode ? 0.12 : 0.08));
    cairo_fill(cr);
    cairo_restore(cr);

    // Title
    drawTextLeft(
        cr,
        strip.containerRect.x + strip.padding,
        strip.containerRect.y + strip.padding,
        strip.containerRect.w - strip.padding * 2.0,
        strip.title,
        cfg.appearance.font.family.title,
        strip.titleHeight,
        true,
        applyAlpha(cols.colOnLayer1, 0.84)
    );

    // Strip tiles
    double tileRadius = cfg.appearance.rounding.screenRounding * scale;
    cairo_surface_t* wpImg = !strip.emptyWallpaperPath.empty() ? icons.getImage(strip.emptyWallpaperPath) : nullptr;
    bool hasWp = (wpImg != nullptr);

    for (const auto& tile : strip.tiles) {
        if (tile.isCreateTile) {
            Color base = fx.glassMode
                ? mix(cols.colSecondaryContainer, cols.colLayer1, 0.58)
                : mix(cols.colLayer2, cols.colLayer1, 0.55);
            double op = tile.hoveredWhileDragging ? 0.90 : effWsOp;

            if (hasWp) {
                drawWallpaper(cr, tile.rect, tileRadius, wpImg);
                drawRoundedRectPath(cr, tile.rect.x, tile.rect.y, tile.rect.w, tile.rect.h, tileRadius);
                Color tintBase = fx.glassMode
                    ? mix(cols.colSecondaryContainer, cols.colLayer0, 0.40)
                    : mix(cols.colLayer2, cols.colLayer1, 0.55);
                double tintOp = tile.hoveredWhileDragging
                    ? std::min(0.28, fx.emptyWorkspaceWallpaperOverlayOpacity + 0.08)
                    : fx.emptyWorkspaceWallpaperOverlayOpacity;
                setSourceColor(cr, applyAlpha(tintBase, tintOp));
                cairo_fill(cr);
            } else {
                drawRoundedRectPath(cr, tile.rect.x, tile.rect.y, tile.rect.w, tile.rect.h, tileRadius);
                setSourceColor(cr, applyAlpha(base, op));
                cairo_fill(cr);
            }

            // Border
            drawRoundedRectPath(cr, tile.rect.x + 0.5, tile.rect.y + 0.5, tile.rect.w - 1.0, tile.rect.h - 1.0, tileRadius);
            Color borderCol = tile.hoveredWhileDragging
                ? applyAlpha(cols.colSecondary, 0.96)
                : applyAlpha(cols.colSecondary, 0.46);
            setSourceColor(cr, borderCol);
            cairo_set_line_width(cr, tile.hoveredWhileDragging ? 2.0 : 1.0);
            cairo_stroke(cr);

            // Inner subtle white rim
            if (tile.rect.w > 3.0 && tile.rect.h > 3.0) {
                drawRoundedRectPath(cr, tile.rect.x + 1.5, tile.rect.y + 1.5, tile.rect.w - 3.0, tile.rect.h - 3.0, std::max(0.0, tileRadius - 1.0));
                cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, fx.glassMode ? 0.12 : 0.08);
                cairo_set_line_width(cr, 1.0);
                cairo_stroke(cr);
            }

            if (!hasWp) {
                std::string txt = tile.hoveredWhileDragging ? "Release" : "+";
                double pxSize = tile.hoveredWhileDragging
                    ? std::max(14.0, cfg.appearance.font.pixelSize.larger * scale * 4.5)
                    : std::max(24.0, cfg.appearance.font.pixelSize.huge * 1.25 * scale * 6.0);
                drawTextCentered(
                    cr,
                    tile.rect,
                    txt,
                    cfg.appearance.font.family.expressive,
                    pxSize,
                    true,
                    applyAlpha(cols.colOnLayer1, 0.92)
                );
            }
            continue;
        }

        Color baseColor = mix(cols.colLayer1, cols.colLayer0, 0.52);
        if (hasWp) {
            drawWallpaper(cr, tile.rect, tileRadius, wpImg);
            drawRoundedRectPath(cr, tile.rect.x, tile.rect.y, tile.rect.w, tile.rect.h, tileRadius);
            Color tintBase = fx.glassMode ? mix(baseColor, cols.colLayer0, 0.40) : baseColor;
            setSourceColor(cr, applyAlpha(tintBase, fx.emptyWorkspaceWallpaperOverlayOpacity));
            cairo_fill(cr);
        } else {
            drawRoundedRectPath(cr, tile.rect.x, tile.rect.y, tile.rect.w, tile.rect.h, tileRadius);
            Color fillCol = fx.glassMode ? mix(baseColor, cols.colLayer0, 0.44) : baseColor;
            if (tile.hoveredWhileDragging) {
                fillCol = mix(fillCol, cols.colLayer1Hover, 0.35);
            }
            setSourceColor(cr, applyAlpha(fillCol, effWsOp));
            cairo_fill(cr);
        }

        // Border
        drawRoundedRectPath(cr, tile.rect.x + 0.5, tile.rect.y + 0.5, tile.rect.w - 1.0, tile.rect.h - 1.0, tileRadius);
        Color bCol = tile.hoveredWhileDragging
            ? applyAlpha(cols.colLayer2Hover, fx.glassMode ? fx.glassBorderOpacity : 1.0)
            : applyAlpha(cols.colLayer2Border, fx.glassMode ? fx.glassBorderOpacity : 0.75);
        setSourceColor(cr, bCol);
        cairo_set_line_width(cr, tile.hoveredWhileDragging ? 2.0 : 1.0);
        cairo_stroke(cr);

        if (strip.showLabels && !hasWp) {
            Rect labelBox{
                tile.rect.x + strip.padding,
                tile.rect.y,
                std::max(1.0, tile.rect.w - strip.padding * 2.0),
                tile.rect.h
            };
            double fontSize = cfg.overview.workspaceNumberBaseSize * layout.monitorScale * scale;
            drawTextCentered(
                cr,
                labelBox,
                tile.label,
                cfg.appearance.font.family.expressive,
                fontSize,
                true,
                transparentize(cols.colOnLayer1, 0.8),
                true
            );
        }
    }

    cairo_restore(cr);
}

void OverviewRenderer::drawWindow(
    cairo_t* cr,
    const WindowTileLayout& wt,
    const MonitorOverviewLayout& layout,
    const Config& cfg,
    const ThemeManager& theme,
    IconResolver& icons,
    const PreviewLookupFn& previewLookup
) const {
    if (!wt.window || wt.animatedRect.w <= 1.0 || wt.animatedRect.h <= 1.0) return;
    using namespace color_utils;

    const auto& cols = theme.colors();
    const auto& m3 = theme.m3();
    const auto& fx = cfg.overview.effects;
    const double scale = cfg.overview.scale;
    const double radius = cfg.appearance.rounding.windowRounding * scale;
    const double effWinOverlayOp = fx.glassMode ? std::min(fx.windowOverlayOpacity, 0.10) : fx.windowOverlayOpacity;
    const Rect& r = wt.animatedRect;

    cairo_save(cr);

    // Clip non-dragged windows to their workspace/viewport bounds
    if (!wt.dragging && wt.clipRect.w > 0.0 && wt.clipRect.h > 0.0) {
        cairo_rectangle(cr, wt.clipRect.x, wt.clipRect.y, wt.clipRect.w, wt.clipRect.h);
        cairo_clip(cr);
    }

    // Apply group opacity for inactive-monitor windows (or drag lift)
    bool needsGroup = wt.opacity < 0.999;
    if (needsGroup) {
        cairo_push_group(cr);
    }

    // Elevated subtle shadow under dragged window
    if (wt.dragging) {
        cairo_save(cr);
        drawRoundedRectPath(cr, r.x + 2.0, r.y + 4.0, r.w, r.h, radius);
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.35);
        cairo_fill(cr);
        cairo_restore(cr);
    }

    // Opaque base background for windows on the active monitor
    if (wt.window->monitorId == layout.monitorId) {
        drawRoundedRectPath(cr, r.x, r.y, r.w, r.h, radius);
        Color baseBg = fx.glassMode ? mix(cols.colLayer2, cols.colLayer0, 0.38) : cols.colLayer2;
        setSourceColor(cr, baseBg);
        cairo_fill(cr);
    }

    // Live window screencopy preview (clipped to rounded rect)
    bool drewPreview = false;
    if (cfg.overview.previewsEnabled && previewLookup) {
        WindowPreviewFrame frame = previewLookup(wt.addressNum, wt.address);
        if (frame.surface && frame.width > 0 && frame.height > 0) {
            drewPreview = true;
            cairo_save(cr);
            drawRoundedRectPath(cr, r.x, r.y, r.w, r.h, radius);
            cairo_clip(cr);

            double srcAspect = static_cast<double>(frame.width) / static_cast<double>(frame.height);
            double pw = cfg.windowPreview.cropToFill
                ? std::max(r.w, r.h * srcAspect)
                : std::min(r.w, r.h * srcAspect);
            double ph = cfg.windowPreview.cropToFill
                ? std::max(r.h, r.w / srcAspect)
                : std::min(r.h, r.w / srcAspect);
            double px = r.x + (r.w - pw) * 0.5;
            double py = r.y + (r.h - ph) * 0.5;

            cairo_translate(cr, px, py);
            if (frame.yInvert) {
                cairo_translate(cr, 0.0, ph);
                cairo_scale(cr, pw / frame.width, -(ph / frame.height));
            } else {
                cairo_scale(cr, pw / frame.width, ph / frame.height);
            }
            cairo_set_source_surface(cr, frame.surface, 0.0, 0.0);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
            cairo_paint(cr);
            cairo_restore(cr);
        }
    }

    // Overlay tint (pressed / hovered / default) + border
    Color overlayCol = wt.pressed
        ? applyAlpha(cols.colLayer2Active, std::min(1.0, effWinOverlayOp + 0.30))
        : (wt.hovered
            ? applyAlpha(cols.colLayer2Hover, std::min(1.0, effWinOverlayOp + 0.20))
            : applyAlpha(
                fx.glassMode ? mix(cols.colLayer2, cols.colLayer0, 0.38) : cols.colLayer2,
                drewPreview ? effWinOverlayOp : std::max(effWinOverlayOp, 0.72)
            ));

    drawRoundedRectPath(cr, r.x, r.y, r.w, r.h, radius);
    setSourceColor(cr, overlayCol);
    cairo_fill(cr);

    if (fx.glassMode) {
        drawGlassOverlay(cr, r, radius, fx.glassShineOpacity, fx.glassShineOpacity, 0.24, 0.32);
    }

    // Window card border
    drawRoundedRectPath(cr, r.x + 0.5, r.y + 0.5, r.w - 1.0, r.h - 1.0, radius);
    Color borderCol = wt.dragging
        ? applyAlpha(cols.colPrimary, 0.90)
        : (fx.glassMode ? applyAlpha(m3.m3outline, 0.62) : transparentize(m3.m3outline, 0.7));
    setSourceColor(cr, borderCol);
    cairo_set_line_width(cr, wt.dragging ? 1.5 : 1.0);
    cairo_stroke(cr);

    // Centered App Icon (and subtle XWayland badge if applicable)
    if (cfg.windowPreview.showIcons) {
        double renderedSize = std::min(r.w, r.h);
        double ratio = wt.compactMode ? cfg.windowPreview.iconToWindowRatioCompact : cfg.windowPreview.iconToWindowRatio;
        double srcScale = (wt.sourceMonitor && wt.sourceMonitor->scale > 0.0) ? wt.sourceMonitor->scale : 1.0;
        double iconSize = std::clamp(renderedSize * ratio / srcScale, 12.0, std::min(r.w, r.h) * 0.75);

        std::string cls = !wt.window->windowClass.empty() ? wt.window->windowClass : wt.window->initialClass;
        cairo_surface_t* iconSurf = icons.getAppIcon(cls, static_cast<int>(std::ceil(iconSize * layout.monitorScale)));

        double ix = r.x + (r.w - iconSize) * 0.5;
        double iy = r.y + (r.h - iconSize) * 0.5;

        if (iconSurf) {
            int iw = cairo_image_surface_get_width(iconSurf);
            int ih = cairo_image_surface_get_height(iconSurf);
            if (iw > 0 && ih > 0) {
                cairo_save(cr);
                cairo_translate(cr, ix, iy);
                cairo_scale(cr, iconSize / iw, iconSize / ih);
                cairo_set_source_surface(cr, iconSurf, 0.0, 0.0);
                cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
                cairo_paint(cr);
                cairo_restore(cr);
            }
        } else if (!cls.empty()) {
            // Crisp monogram fallback when no desktop icon is installed
            double badgeR = iconSize * 0.5;
            double cx = r.x + r.w * 0.5;
            double cy = r.y + r.h * 0.5;
            cairo_save(cr);
            cairo_arc(cr, cx, cy, badgeR, 0, 2.0 * 3.14159265358979323846);
            setSourceColor(cr, applyAlpha(cols.colSecondaryContainer, 0.88));
            cairo_fill(cr);
            std::string letter(1, static_cast<char>(std::toupper(static_cast<unsigned char>(cls[0]))));
            drawTextCentered(cr, {ix, iy, iconSize, iconSize}, letter, cfg.appearance.font.family.expressive, iconSize * 0.52, true, cols.colOnSecondaryContainer);
            cairo_restore(cr);
        }

        // XWayland indicator badge at bottom-right of icon
        if (wt.window->xwayland) {
            double xwSize = std::max(8.0, iconSize * cfg.windowPreview.xwaylandIndicatorToIconRatio);
            double bx = ix + iconSize - xwSize * 0.7;
            double by = iy + iconSize - xwSize * 0.7;
            cairo_save(cr);
            drawRoundedRectPath(cr, bx, by, xwSize, xwSize, xwSize * 0.3);
            setSourceColor(cr, applyAlpha(cols.colPrimary, 0.92));
            cairo_fill(cr);
            drawTextCentered(cr, {bx, by, xwSize, xwSize}, "X", cfg.appearance.font.family.main, xwSize * 0.7, true, cols.colOnPrimary);
            cairo_restore(cr);
        }
    }

    if (needsGroup) {
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, wt.opacity);
    }

    cairo_restore(cr);
}

void OverviewRenderer::drawTooltip(
    cairo_t* cr,
    const MonitorOverviewLayout& layout,
    const Config& cfg,
    const ThemeManager& theme
) const {
    if (!layout.tooltipVisible || layout.tooltipText.empty() || layout.tooltipOpacity <= 0.01) return;

    const auto& cols = theme.colors();
    const double padH = 10.0;
    const double padV = 5.0;

    cairo_save(cr);
    PangoLayout* pl = pango_cairo_create_layout(cr);
    PangoFontDescription* desc = pango_font_description_new();
    pango_font_description_set_family(desc, cfg.appearance.font.family.main.c_str());
    pango_font_description_set_absolute_size(desc, cfg.appearance.font.pixelSize.smaller * PANGO_SCALE);
    pango_layout_set_font_description(pl, desc);
    pango_layout_set_text(pl, layout.tooltipText.c_str(), static_cast<int>(layout.tooltipText.size()));
    pango_layout_set_alignment(pl, PANGO_ALIGN_CENTER);
    pango_layout_set_wrap(pl, PANGO_WRAP_WORD_CHAR);

    int maxWrapPx = static_cast<int>(std::min(380.0, layout.screenWidth * 0.4));
    int natW = 0, natH = 0;
    pango_layout_get_pixel_size(pl, &natW, &natH);
    int layoutW = std::min(natW, maxWrapPx);
    pango_layout_set_width(pl, std::max(1, layoutW) * PANGO_SCALE);

    PangoRectangle inkRect{}, logicalRect{};
    pango_layout_get_pixel_extents(pl, &inkRect, &logicalRect);
    int tw = std::max(logicalRect.width, inkRect.width);
    int th = std::max(logicalRect.height, inkRect.height);

    double fullW = tw + padH * 2.0;
    double fullH = th + padV * 2.0;
    double animW = fullW * std::clamp(0.65 + 0.35 * layout.tooltipScale, 0.0, 1.0);
    double animH = fullH * std::clamp(0.65 + 0.35 * layout.tooltipScale, 0.0, 1.0);

    double bx = std::clamp(layout.tooltipAnchorX - animW * 0.5, 8.0, std::max(8.0, layout.screenWidth - animW - 8.0));
    double by = layout.tooltipAnchorY - animH - 8.0;
    if (by < 8.0) by = layout.tooltipAnchorY + 8.0;

    double radius = cfg.appearance.rounding.verysmall;
    drawRoundedRectPath(cr, bx, by, animW, animH, radius);
    setSourceColor(cr, color_utils::applyAlpha(cols.colTooltip, layout.tooltipOpacity));
    cairo_fill(cr);

    // Clip text inside expanding tooltip pill
    cairo_save(cr);
    drawRoundedRectPath(cr, bx, by, animW, animH, radius);
    cairo_clip(cr);
    double textX = bx + (animW - tw) * 0.5 - logicalRect.x;
    double textY = by + (animH - th) * 0.5 - logicalRect.y;
    cairo_move_to(cr, textX, textY);
    setSourceColor(cr, color_utils::applyAlpha(cols.colOnTooltip, layout.tooltipOpacity));
    pango_cairo_show_layout(cr, pl);
    cairo_restore(cr);

    pango_font_description_free(desc);
    g_object_unref(pl);
    cairo_restore(cr);
}

void OverviewRenderer::render(
    cairo_t* cr,
    const MonitorOverviewLayout& layout,
    const Config& cfg,
    const ThemeManager& theme,
    IconResolver& icons,
    double openProgress,
    const PreviewLookupFn& previewLookup
) {
    using namespace color_utils;

    // Clear full surface to transparent
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    double alpha = std::clamp(openProgress, 0.0, 1.0);
    if (alpha <= 0.005) {
        cairo_restore(cr);
        return;
    }

    const auto& cols = theme.colors();
    const auto& m3 = theme.m3();
    const auto& fx = cfg.overview.effects;
    const double scale = cfg.overview.scale;

    // 1. Optional dim backdrop
    if (fx.enableBackdrop && fx.backdropOpacity > 0.001) {
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, fx.backdropOpacity * alpha);
        cairo_rectangle(cr, 0.0, 0.0, layout.screenWidth, layout.screenHeight);
        cairo_fill(cr);
    }

    // Subtle open/close fade + slide/scale animation
    bool useGroupAlpha = alpha < 0.999;
    if (useGroupAlpha) {
        cairo_push_group(cr);
        double slideY = (1.0 - alpha) * -14.0;
        cairo_translate(cr, 0.0, slideY);
    }

    const double effPanelOp = fx.glassMode ? std::min(fx.panelOpacity, 0.72) : fx.panelOpacity;
    const double effWsOp = fx.glassMode ? std::min(fx.workspaceOpacity, 0.62) : fx.workspaceOpacity;
    const double tileRadius = cfg.appearance.rounding.screenRounding * scale;

    if (layout.scrollingMode) {
        // Vertical scrolling strip mode (clipped to scrollingViewportRect)
        cairo_save(cr);
        cairo_rectangle(
            cr,
            layout.scrollingViewportRect.x,
            layout.scrollingViewportRect.y,
            layout.scrollingViewportRect.w,
            layout.scrollingViewportRect.h
        );
        cairo_clip(cr);

        for (const auto& tile : layout.gridTiles) {
            drawRoundedRectPath(cr, tile.rect.x, tile.rect.y, tile.rect.w, tile.rect.h, tileRadius);
            setSourceColor(cr, applyAlpha(cols.colLayer1, layout.monitorIsFocused ? 0.9 : 0.45));
            cairo_fill(cr);

            if (tile.isSelected || tile.isActive) {
                drawRoundedRectPath(cr, tile.rect.x + 1.0, tile.rect.y + 1.0, tile.rect.w - 2.0, tile.rect.h - 2.0, tileRadius);
                setSourceColor(cr, cols.colSecondary);
                cairo_set_line_width(cr, 2.0);
                cairo_stroke(cr);
            }

            double fontSize = std::round(cfg.overview.workspaceNumberBaseSize * layout.monitorScale * scale);
            drawTextCentered(
                cr,
                tile.rect,
                std::to_string(tile.workspaceId),
                cfg.appearance.font.family.expressive,
                fontSize,
                true,
                transparentize(cols.colOnLayer1, 0.8)
            );
        }

        // Windows
        for (const auto& wt : layout.windows) {
            drawWindow(cr, wt, layout, cfg, theme, icons, previewLookup);
        }

        // Animated indicator
        if (layout.indicatorVisible) {
            drawRoundedRectPath(
                cr,
                layout.indicatorRect.x + 1.0,
                layout.indicatorRect.y + 1.0,
                layout.indicatorRect.w - 2.0,
                layout.indicatorRect.h - 2.0,
                tileRadius
            );
            setSourceColor(cr, cols.colSecondary);
            cairo_set_line_width(cr, 2.0);
            cairo_stroke(cr);
        }

        cairo_restore(cr);
    } else {
        // Classic Grid + Strips Mode
        double panelRadius = cfg.appearance.rounding.screenRounding * scale +
            (cfg.appearance.rounding.screenRounding != 0 ? cfg.overview.backgroundPadding : 0.0);

        // Panel drop shadow
        drawDropShadow(cr, layout.panelRect, panelRadius, cfg.appearance.sizes.elevationMargin, cols.colShadow);

        // Panel background
        Color panelBg = applyAlpha(
            fx.glassMode
                ? mix(cols.colLayer0, cols.colLayer1, 0.78 - fx.glassTintStrength * 0.35)
                : cols.colLayer0,
            effPanelOp
        );
        Color panelBorder = applyAlpha(
            fx.glassMode
                ? mix(cols.colLayer0Border, m3.m3outline, 0.52)
                : cols.colLayer0Border,
            fx.glassMode ? fx.glassBorderOpacity : effPanelOp
        );

        drawRoundedRectPath(cr, layout.panelRect.x, layout.panelRect.y, layout.panelRect.w, layout.panelRect.h, panelRadius);
        setSourceColor(cr, panelBg);
        cairo_fill_preserve(cr);
        setSourceColor(cr, panelBorder);
        cairo_set_line_width(cr, 1.0);
        cairo_stroke(cr);

        if (fx.glassMode) {
            drawGlassOverlay(cr, layout.panelRect, panelRadius, fx.glassShineOpacity, fx.glassBorderOpacity, 0.35, 0.20);
        }

        // Workspace grid tiles
        cairo_surface_t* wpImg = !cfg.overview.emptyWorkspaceWallpaper.empty()
            ? icons.getImage(cfg.overview.emptyWorkspaceWallpaper)
            : nullptr;
        bool hasWp = (wpImg != nullptr);

        for (const auto& tile : layout.gridTiles) {
            if (!tile.visible || tile.rect.h <= 0.5) continue;

            Color wsBase = tile.hoveredWhileDragging
                ? mix(cols.colLayer1, cols.colLayer1Hover, 0.1)
                : cols.colLayer1;

            if (hasWp) {
                drawWallpaper(cr, tile.rect, tileRadius, wpImg);
                drawRoundedRectPath(cr, tile.rect.x, tile.rect.y, tile.rect.w, tile.rect.h, tileRadius);
                Color tintBase = fx.glassMode ? mix(wsBase, cols.colLayer0, 0.40) : wsBase;
                double tintOp = tile.hoveredWhileDragging
                    ? std::min(0.28, fx.emptyWorkspaceWallpaperOverlayOpacity + 0.08)
                    : fx.emptyWorkspaceWallpaperOverlayOpacity;
                setSourceColor(cr, applyAlpha(tintBase, tintOp));
                cairo_fill(cr);
            } else {
                drawRoundedRectPath(cr, tile.rect.x, tile.rect.y, tile.rect.w, tile.rect.h, tileRadius);
                Color fillCol = fx.glassMode ? mix(wsBase, cols.colLayer0, 0.46) : wsBase;
                setSourceColor(cr, applyAlpha(fillCol, effWsOp));
                cairo_fill(cr);
            }

            if (fx.glassMode) {
                drawGlassOverlay(cr, tile.rect, tileRadius, fx.glassShineOpacity, fx.glassBorderOpacity, 0.22, 0.16);
            }

            if (tile.hoveredWhileDragging) {
                drawRoundedRectPath(cr, tile.rect.x + 1.0, tile.rect.y + 1.0, tile.rect.w - 2.0, tile.rect.h - 2.0, tileRadius);
                setSourceColor(cr, applyAlpha(cols.colLayer2Hover, fx.glassMode ? fx.glassBorderOpacity : 1.0));
                cairo_set_line_width(cr, 2.0);
                cairo_stroke(cr);
            }

            if (!hasWp) {
                double fontSize = cfg.overview.workspaceNumberBaseSize * layout.monitorScale * scale;
                drawTextCentered(
                    cr,
                    tile.rect,
                    std::to_string(tile.workspaceId),
                    cfg.appearance.font.family.expressive,
                    fontSize,
                    true,
                    transparentize(cols.colOnLayer1, 0.8)
                );
            }
        }

        // Named & Special workspace strips
        drawStrip(cr, layout.namedStrip, layout, cfg, theme, icons);
        drawStrip(cr, layout.specialStrip, layout, cfg, theme, icons);

        // Non-dragged windows first
        for (const auto& wt : layout.windows) {
            if (!wt.dragging) {
                drawWindow(cr, wt, layout, cfg, theme, icons, previewLookup);
            }
        }

        // Active / selected workspace outlines (above wallpaper, tint, and windows)
        if (layout.indicatorVisible) {
            drawRoundedRectPath(
                cr,
                layout.indicatorRect.x + 1.0,
                layout.indicatorRect.y + 1.0,
                layout.indicatorRect.w - 2.0,
                layout.indicatorRect.h - 2.0,
                tileRadius
            );
            setSourceColor(cr, cols.colSecondary);
            cairo_set_line_width(cr, 2.0);
            cairo_stroke(cr);
        }

        auto drawStripActiveBorders = [&](const WorkspaceStripLayout& strip) {
            if (!strip.visible) return;
            for (const auto& tile : strip.tiles) {
                if (tile.isActive) {
                    drawRoundedRectPath(cr, tile.rect.x + 1.0, tile.rect.y + 1.0, tile.rect.w - 2.0, tile.rect.h - 2.0, tileRadius);
                    setSourceColor(cr, cols.colSecondary);
                    cairo_set_line_width(cr, 2.0);
                    cairo_stroke(cr);
                }
            }
        };
        drawStripActiveBorders(layout.namedStrip);
        drawStripActiveBorders(layout.specialStrip);

        // Dragged window on very top layer
        for (const auto& wt : layout.windows) {
            if (wt.dragging) {
                drawWindow(cr, wt, layout, cfg, theme, icons, previewLookup);
            }
        }
    }

    // Hover tooltip on top of everything
    drawTooltip(cr, layout, cfg, theme);

    if (useGroupAlpha) {
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, alpha);
    }

    cairo_restore(cr);
}

} // namespace ho
