#include "core/Animation.hpp"
#include "core/Color.hpp"
#include "core/Config.hpp"
#include "core/IpcServer.hpp"
#include "core/Theme.hpp"
#include "hyprland/HyprlandClient.hpp"
#include "icons/IconResolver.hpp"
#include "layout/OverviewModel.hpp"
#include "render/OverviewRenderer.hpp"

#include <cairo/cairo.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <unistd.h>

using namespace ho;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " #cond  \
                      << "\n";                                                   \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

#undef assert
#define assert(cond) CHECK(cond)

namespace {

void testColorAndUtils() {
    auto c = Color::fromHex("#E5B6F2");
    assert(c.has_value());
    assert(c->toHex() == "#E5B6F2");

    auto black = Color::fromHexOr("#000000", {});
    auto white = Color::fromHexOr("#FFFFFF", {});
    auto mid = color_utils::mix(white, black, 0.5);
    assert(std::fabs(mid.r - 0.5) < 1e-4);

    auto trans = color_utils::transparentize(white, 0.7);
    assert(std::fabs(trans.a - 0.3) < 1e-4);

    assert(color_utils::bestOnColor(white).toHex() == "#121212");
    assert(color_utils::bestOnColor(black).toHex() == "#F5F5F5");
    std::cout << "[PASS] testColorAndUtils\n";
}

void testAnimations() {
    auto spatial = CubicBezier::expressiveDefaultSpatial();
    assert(std::fabs(spatial.evaluate(0.0) - 0.0) < 1e-6);
    assert(std::fabs(spatial.evaluate(1.0) - 1.0) < 1e-6);
    // Expressive spatial overshoots slightly above 1.0 around mid-to-late progress
    bool overshot = false;
    for (int i = 1; i < 100; ++i) {
        if (spatial.evaluate(i / 100.0) > 1.0) overshot = true;
    }
    assert(overshot);

    AnimatedDouble val(10.0);
    val.animateTo(110.0, 200, CubicBezier::expressiveEffects(), 1000);
    assert(val.active());
    val.tick(1100);
    assert(val.value() > 10.0 && val.value() < 110.0);
    val.tick(1250);
    assert(!val.active());
    assert(std::fabs(val.value() - 110.0) < 1e-6);
    std::cout << "[PASS] testAnimations\n";
}

void testConfigAndThemes() {
    nlohmann::json j = {
        {"overview", {
            {"rows", 3},
            {"columns", 4},
            {"scale", 0.20},
            {"previewMode", "event"},
            {"effects", {{"glassMode", true}, {"enableBlur", true}}}
        }},
        {"position", {{"topMargin", 64}}}
    };
    Config cfg = Config::fromJson(j);
    assert(cfg.overview.rows == 3);
    assert(cfg.overview.columns == 4);
    assert(std::fabs(cfg.overview.scale - 0.20) < 1e-6);
    assert(cfg.overview.useEventPreviewMode());
    assert(cfg.overview.effects.glassMode);
    assert(cfg.position.topMargin == 64);

    // Matugen QML parsing
    std::string sampleQml = R"(
        import QtQuick
        QtObject {
            property color m3primary: "#89B4FA"
            property color m3surface: "#1E1E2E"
            property color m3onSurface: "#CDD6F4"
        }
    )";
    M3Colors parsed;
    assert(ThemeManager::parseMatugenQml(sampleQml, parsed));
    assert(parsed.m3primary.toHex() == "#89B4FA");
    assert(parsed.m3surface.toHex() == "#1E1E2E");

    // Caelestia output with ANSI codes
    std::string caelOut = "\x1b[32mMode: dark\x1b[0m\nblue: #89b4fa\nmauve: #cba6f7\nsurface: #1e1e2e\n";
    M3Colors cael;
    assert(ThemeManager::parseCaelestiaOutput(caelOut, "vibrant", cael));
    assert(cael.m3primary.toHex() == "#89B4FA");
    assert(cael.darkmode == true);

    // Noctalia live palette push (snake_case)
    ThemeManager tm;
    assert(tm.applyExternalPalette({
        {"darkmode", true},
        {"primary", "#F5E0DC"},
        {"surface", "#11111B"},
        {"surface_container", "#1E1E2E"},
        {"on_surface", "#CDD6F4"},
        {"outline_variant", "#45475A"}
    }));
    assert(tm.m3().m3primary.toHex() == "#F5E0DC");
    assert(tm.colors().colLayer0.toHex() == "#11111B");
    std::cout << "[PASS] testConfigAndThemes\n";
}

void testIpcRoundTrip() {
    std::string sockPath = "/tmp/hypr-overview-test-" + std::to_string(::getpid()) + ".sock";
    IpcServer srv;
    assert(srv.start(sockPath, [](const std::string& cmd, const std::string& payload) -> std::string {
        if (cmd == "ping") return "pong";
        if (cmd == "echo") return "got:" + payload;
        return "unknown";
    }));

    std::thread clientThread([&]() {
        auto r1 = IpcServer::sendCommand(sockPath, "ping");
        assert(r1 && *r1 == "pong");
        auto r2 = IpcServer::sendCommand(sockPath, "echo", "{\"k\":1}");
        assert(r2 && *r2 == "got:{\"k\":1}");
    });

    for (int i = 0; i < 50; ++i) {
        srv.acceptPending();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    clientThread.join();
    srv.stop();
    std::cout << "[PASS] testIpcRoundTrip\n";
}

HyprlandSnapshot makeMockSnapshot() {
    HyprlandSnapshot snap;
    HyprlandClient::parseMonitorsJson(nlohmann::json::parse(R"([
        {
            "id": 0, "name": "DP-1", "x": 0, "y": 0, "width": 1920, "height": 1080,
            "scale": 1.0, "transform": 0, "reserved": [0, 38, 0, 0],
            "activeWorkspace": {"id": 2, "name": "2"},
            "specialWorkspace": {"id": 0, "name": ""},
            "focused": true
        }
    ])"), snap);

    HyprlandClient::parseWorkspacesJson(nlohmann::json::parse(R"([
        {"id": 1, "name": "1", "monitor": "DP-1", "monitorID": 0, "windows": 2, "tiledLayout": "dwindle"},
        {"id": 2, "name": "2", "monitor": "DP-1", "monitorID": 0, "windows": 2, "tiledLayout": "dwindle"},
        {"id": 3, "name": "3", "monitor": "DP-1", "monitorID": 0, "windows": 1, "tiledLayout": "scrolling"},
        {"id": 6, "name": "6", "monitor": "DP-1", "monitorID": 0, "windows": 1, "tiledLayout": "dwindle"},
        {"id": -98, "name": "special:stash", "monitor": "DP-1", "monitorID": 0, "windows": 1, "tiledLayout": "dwindle"},
        {"id": -2, "name": "notes", "monitor": "DP-1", "monitorID": 0, "windows": 1, "tiledLayout": "dwindle"}
    ])"), snap);

    HyprlandClient::parseClientsJson(nlohmann::json::parse(R"([
        {"address": "0x1001", "at": [16, 54], "size": [920, 1000], "workspace": {"id": 1, "name": "1"}, "floating": false, "pinned": false, "fullscreen": 0, "hidden": false, "mapped": true, "monitor": 0, "class": "kitty", "title": "zsh — ~/projects/hypr-overview", "xwayland": false, "focusHistoryID": 1},
        {"address": "0x1002", "at": [952, 54], "size": [952, 1000], "workspace": {"id": 1, "name": "1"}, "floating": false, "pinned": false, "fullscreen": 0, "hidden": false, "mapped": true, "monitor": 0, "class": "firefox", "title": "Noctalia Docs — Firefox", "xwayland": false, "focusHistoryID": 2},
        {"address": "0x2001", "at": [16, 54], "size": [1200, 1000], "workspace": {"id": 2, "name": "2"}, "floating": false, "pinned": false, "fullscreen": 0, "hidden": false, "mapped": true, "monitor": 0, "class": "code", "title": "OverviewRenderer.cpp — Visual Studio Code", "xwayland": false, "focusHistoryID": 0},
        {"address": "0x2002", "at": [1232, 54], "size": [672, 1000], "workspace": {"id": 2, "name": "2"}, "floating": false, "pinned": false, "fullscreen": 0, "hidden": false, "mapped": true, "monitor": 0, "class": "spotify", "title": "Spotify Premium", "xwayland": true, "focusHistoryID": 3},
        {"address": "0x3001", "at": [16, 54], "size": [1600, 1000], "workspace": {"id": 3, "name": "3"}, "floating": false, "pinned": false, "fullscreen": 0, "hidden": false, "mapped": true, "monitor": 0, "class": "obsidian", "title": "Architecture Notes", "xwayland": false, "focusHistoryID": 4},
        {"address": "0x6001", "at": [200, 160], "size": [1100, 760], "workspace": {"id": 6, "name": "6"}, "floating": true, "pinned": false, "fullscreen": 0, "hidden": false, "mapped": true, "monitor": 0, "class": "discord", "title": "Hyprland Community", "xwayland": false, "focusHistoryID": 5},
        {"address": "0x9001", "at": [320, 140], "size": [1280, 800], "workspace": {"id": -98, "name": "special:stash"}, "floating": true, "pinned": false, "fullscreen": 0, "hidden": false, "mapped": true, "monitor": 0, "class": "kitty", "title": "Scratchpad Terminal", "xwayland": false, "focusHistoryID": 6},
        {"address": "0x9002", "at": [80, 80], "size": [1760, 920], "workspace": {"id": -2, "name": "notes"}, "floating": false, "pinned": false, "fullscreen": 0, "hidden": false, "mapped": true, "monitor": 0, "class": "obsidian", "title": "Daily Log", "xwayland": false, "focusHistoryID": 7}
    ])"), snap);

    return snap;
}

void testOverviewModelAndInteractions() {
    Config cfg;
    cfg.overview.rows = 2;
    cfg.overview.columns = 5;
    cfg.overview.hideEmptyRows = true;
    cfg.overview.cycleEmptyWorkspaces = 1;
    cfg.overview.specialWorkspaces = {"stash", "music"};

    HyprlandSnapshot snap = makeMockSnapshot();
    OverviewModel model;

    // 1. Cycle selection with cycleEmptyWorkspaces = 1 (active=2, lastUsed=6 -> candidates 1..7)
    model.cycleSelection(1, cfg, snap, 100);
    assert(model.isOpen());
    assert(model.isSuperHeld());
    assert(model.selectedWorkspaceId() == 3);

    // 2. Releasing Super commits selection and closes overview
    auto relAct = model.handleKeyRelease(0xffeb /* Super_L */, cfg, snap, 200);
    assert(relAct.closeOverview);
    assert(relAct.focusWorkspaceId.has_value() && *relAct.focusWorkspaceId == 3);
    assert(!model.isOpen());

    // 3. Open without Super held -> Arrow keys switch immediately
    model.setOpen(true, false, 300, cfg);
    auto rightAct = model.handleKeyPress(0xff53 /* Right */, false, cfg, snap, 320);
    assert(rightAct.focusWorkspaceId.has_value() && *rightAct.focusWorkspaceId == 3);

    // 4. Layout calculation verifies grid, named strip, special strip, windows
    auto layout = model.computeLayout(snap.monitors[0], cfg, snap, 600);
    assert(layout.gridTiles.size() == 10);
    assert(layout.namedStrip.visible && layout.namedStrip.tiles.size() == 1);
    assert(layout.specialStrip.visible && layout.specialStrip.tiles.size() == 3); // stash, music, +
    assert(layout.windows.size() >= 6);

    // 5. Next special workspace name avoids collision
    assert(OverviewModel::nextSpecialWorkspaceName({"stash", "music"}) == "stash-2");
    assert(OverviewModel::nextSpecialWorkspaceName({"music"}) == "stash");

    // 6. Drag window from workspace 2 onto workspace 4
    const WindowTileLayout* win2001 = nullptr;
    for (const auto& w : layout.windows) {
        if (w.address == "0x2001") win2001 = &w;
    }
    assert(win2001 != nullptr);
    double startX = win2001->animatedRect.x + win2001->animatedRect.w * 0.5;
    double startY = win2001->animatedRect.y + win2001->animatedRect.h * 0.5;
    model.handlePointerButton(0, 272, true, startX, startY, cfg, snap, 700);
    const auto& ws4 = layout.gridTiles[3];
    model.handlePointerMove(0, ws4.rect.x + ws4.rect.w * 0.5, ws4.rect.y + ws4.rect.h * 0.5, 720, cfg);
    auto dropAct = model.handlePointerButton(0, 272, false, ws4.rect.x + ws4.rect.w * 0.5, ws4.rect.y + ws4.rect.h * 0.5, cfg, snap, 750);
    assert(dropAct.moveWindow.has_value());
    assert(dropAct.moveWindow->address == "0x2001");
    assert(dropAct.moveWindow->targetWorkspaceId == 4);

    // 7. Scrolling layout mode
    cfg.overview.scrolling.enable = true;
    cfg.overview.scrolling.workspaceCount = 8;
    auto scrollLayout = model.computeLayout(snap.monitors[0], cfg, snap, 800);
    assert(scrollLayout.scrollingMode);
    assert(scrollLayout.gridTiles.size() == 8);
    std::cout << "[PASS] testOverviewModelAndInteractions\n";
}

CairoSurfacePtr makeMockWindowSurface(int w, int h, double r, double g, double b) {
    CairoSurfacePtr surf(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h));
    cairo_t* cr = cairo_create(surf.get());
    cairo_set_source_rgb(cr, r, g, b);
    cairo_paint(cr);
    // Fake titlebar + code lines for realistic preview look
    cairo_set_source_rgba(cr, 1, 1, 1, 0.08);
    cairo_rectangle(cr, 0, 0, w, 28);
    cairo_fill(cr);
    for (int y = 44; y < h - 20; y += 18) {
        double lw = ((y * 37) % (w - 80)) + 40;
        cairo_set_source_rgba(cr, 1, 1, 1, 0.14);
        cairo_rectangle(cr, 20, y, lw, 7);
        cairo_fill(cr);
    }
    cairo_destroy(cr);
    return surf;
}

void testOffscreenRender() {
    HyprlandSnapshot snap = makeMockSnapshot();
    IconResolver icons;
    ThemeManager theme;
    OverviewModel model;
    OverviewRenderer renderer;

    // Create mock live window preview surfaces
    std::unordered_map<uint64_t, CairoSurfacePtr> previews;
    previews[0x1001] = makeMockWindowSurface(400, 420, 0.11, 0.12, 0.17);
    previews[0x1002] = makeMockWindowSurface(400, 420, 0.14, 0.16, 0.24);
    previews[0x2001] = makeMockWindowSurface(480, 400, 0.12, 0.13, 0.18);
    previews[0x2002] = makeMockWindowSurface(300, 400, 0.10, 0.22, 0.16);
    previews[0x3001] = makeMockWindowSurface(512, 320, 0.16, 0.13, 0.22);
    previews[0x6001] = makeMockWindowSurface(420, 300, 0.18, 0.19, 0.28);
    previews[0x9001] = makeMockWindowSurface(420, 260, 0.10, 0.11, 0.14);
    previews[0x9002] = makeMockWindowSurface(480, 260, 0.17, 0.15, 0.24);

    auto lookup = [&](uint64_t addrNum, const std::string&) -> WindowPreviewFrame {
        auto it = previews.find(addrNum);
        if (it == previews.end()) return {};
        return {
            it->second.get(),
            cairo_image_surface_get_width(it->second.get()),
            cairo_image_surface_get_height(it->second.get()),
            false
        };
    };

    Config cfg;
    cfg.overview.rows = 2;
    cfg.overview.columns = 5;
    cfg.overview.scale = 0.16;
    cfg.overview.hideEmptyRows = false;
    cfg.overview.specialWorkspaces = {"stash", "music"};
    cfg.overview.effects.enableBackdrop = true;
    cfg.overview.effects.glassMode = true;
    cfg.overview.effects.glassShineOpacity = 0.28;
    cfg.overview.effects.glassBorderOpacity = 0.80;

    // Apply Noctalia-inspired dark palette
    theme.applyExternalPalette({
        {"darkmode", true},
        {"primary", "#F2C97D"},
        {"on_primary", "#2B2110"},
        {"secondary", "#A6B8FF"},
        {"on_secondary", "#162140"},
        {"secondary_container", "#333D66"},
        {"on_secondary_container", "#E0E6FF"},
        {"surface", "#141622"},
        {"surface_container_low", "#1C1F30"},
        {"surface_container", "#24283D"},
        {"surface_container_high", "#2E334D"},
        {"on_surface", "#E8ECF8"},
        {"on_surface_variant", "#B4BCD6"},
        {"outline", "#7A82A1"},
        {"outline_variant", "#3C425E"},
        {"shadow", "#000000"}
    });

    model.setOpen(true, false, 0, cfg);
    model.tickAnimations(500);
    auto layout = model.computeLayout(snap.monitors[0], cfg, snap, 500);

    // Hover a window to exercise tooltip rendering too
    for (const auto& w : layout.windows) {
        if (w.address == "0x2001") {
            model.handlePointerMove(0, w.animatedRect.x + 20, w.animatedRect.y + 20, 500, cfg);
            break;
        }
    }
    model.tickAnimations(900);
    layout = model.computeLayout(snap.monitors[0], cfg, snap, 900);

    CairoSurfacePtr out(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1920, 1080));
    cairo_t* cr = cairo_create(out.get());
    renderer.render(cr, layout, cfg, theme, icons, 1.0, lookup);
    cairo_destroy(cr);

    // Verify rendered surface has substantial non-empty pixels
    const uint32_t* pixels = reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(out.get()));
    size_t nonZero = 0;
    for (size_t i = 0; i < 1920ull * 1080ull; ++i) {
        if (pixels[i] != 0) ++nonZero;
    }
    assert(nonZero > 100000);

    const char* outPath = std::getenv("HYPR_OVERVIEW_TEST_PNG");
    if (outPath && *outPath) {
        // Composite over a rich gradient wallpaper background for visual inspection
        CairoSurfacePtr preview(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1920, 1080));
        cairo_t* pcr = cairo_create(preview.get());
        cairo_pattern_t* bg = cairo_pattern_create_linear(0, 0, 1920, 1080);
        cairo_pattern_add_color_stop_rgb(bg, 0.0, 0.11, 0.14, 0.27);
        cairo_pattern_add_color_stop_rgb(bg, 0.5, 0.20, 0.15, 0.34);
        cairo_pattern_add_color_stop_rgb(bg, 1.0, 0.09, 0.21, 0.28);
        cairo_set_source(pcr, bg);
        cairo_paint(pcr);
        cairo_pattern_destroy(bg);
        cairo_set_source_surface(pcr, out.get(), 0, 0);
        cairo_paint(pcr);
        cairo_destroy(pcr);
        cairo_surface_write_to_png(preview.get(), outPath);
    }

    std::cout << "[PASS] testOffscreenRender\n";
}

} // namespace

int main() {
    testColorAndUtils();
    testAnimations();
    testConfigAndThemes();
    testIpcRoundTrip();
    testOverviewModelAndInteractions();
    testOffscreenRender();
    std::cout << "All hypr-overview tests passed!\n";
    return 0;
}
