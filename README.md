# hypr-overview

A lightweight, native **C++20** Wayland workspace overview for **Hyprland**, ported with full feature parity from [Shanu-Kumawat/quickshell-overview](https://github.com/Shanu-Kumawat/quickshell-overview) and built to integrate natively as a **Noctalia Shell plugin** (both **Noctalia v5** and **Legacy v4**).

Zero Qt, zero GTK, zero Quickshell runtime — directly uses Wayland protocols (`wlr-layer-shell-v1`, `hyprland-toplevel-export-v1`, `hyprland-toplevel-mapping-v1`, `wlr-foreign-toplevel-management-unstable-v1`, `hyprland-focus-grab-v1`, `wp-fractional-scale-v1`, `wp-viewporter`, `cursor-shape-v1`), direct Hyprland Unix sockets (`.socket.sock` / `.socket2.sock`), and Cairo + Pango rendering with automatic buffer teardown when closed for minimal idle RAM.

---

## Features (100% Parity + Noctalia Integration)

- **Workspace Grid Overview**: Multi-monitor support with per-monitor scaling, rotated/vertical monitor transforms (`transform % 2 == 1`), reserved bar areas, `useWorkspaceMap`, `orderRightLeft`, `orderBottomUp`, and animated `hideEmptyRows`.
- **Live Window Previews**: Native `hyprland-toplevel-export-v1` capture (`live` and low-RAM `event` snapshot modes, `includeInactiveMonitorPreviews`, `cropToFill`, automatic buffer release on close).
- **Drag & Drop**: Drag windows between normal grid workspaces, Named Workspaces strip, Special Workspaces strip, and the `+` auto-create special workspace tile (`stash`, `stash-2`, ...) with floating geometry restore.
- **Scrolling Layout Mode**: Full vertical strip overview (`overview.scrolling.enable`) and per-workspace scrolling tape placement (`layoutByWorkspace[id] == "scrolling"`).
- **Special & Named Workspaces**: Dedicated strips below the grid with preconfigured special workspaces, `+` tile, and active outlines.
- **Alt-Tab & Keyboard Navigation**: `Super+Tab` / `Super+Shift+Tab` cycling (`cycle` / `cycleBack`) with `cycleEmptyWorkspaces`, Super-release commit, Arrow/`hjkl` navigation, `1-9`/`0` shortcuts, `Escape`/`Enter`, and mouse wheel workspace scrolling.
- **Animations & Effects**: Exact Material 3 cubic-bezier curves (`expressiveDefaultSpatial`, `emphasizedDecel`, `expressiveEffects`), cached soft rectangular shadows, dim backdrop, Hyprland layer blur namespace switching, workspace wallpapers, and full **Glassmorphism mode** (`glassMode`, specular shine gradients, inner specular rim).
- **Dynamic Theming**:
  - **Noctalia live palette sync** (automatically mirrors Noctalia's active theme & dark/light mode in real time)
  - **Matugen** (supports both `matugen-template.json` and legacy `Appearance.colors.qml` with `inotify` hot-reload)
  - **Caelestia** (`caelestia scheme get` with `vibrant` / `material` profiles and auto-refresh)
  - **Default Material Design 3** palette
- **App Icons & Tooltips**: XDG `.desktop` heuristic lookup, XDG icon theme resolver (SVG/PNG/JPEG), XWayland badge indicator, and animated hover tooltips.
- **Live Config Reload**: Watches `~/.config/hypr-overview/config.json` (and automatically falls back to `~/.config/quickshell/overview/config.json` for seamless migration).
- **Noctalia Shell Plugin (v5 & v4)**: Ships complete plugins with daemon supervision, Settings GUI integration, live theme sync, bar widget, control-center shortcut tile, and Noctalia IPC forwarding.

---

## Installation

### Arch Linux (Prebuilt Beta Release)

Download the latest beta release from [GitHub Releases](https://github.com/Pranab-kr/hypr-overview/releases):

#### Option 1: Install Arch Package (`.pkg.tar.zst`) — Recommended
```bash
# Install runtime dependencies + package directly via pacman
sudo pacman -U hypr-overview-0.1.0beta1-1-x86_64.pkg.tar.zst
```

This installs:
- Binary: `/usr/bin/hypr-overview`
- Example config & Matugen template: `/usr/share/hypr-overview/`
- Noctalia v5 plugin: `/usr/share/hypr-overview/noctalia-v5/hypr-overview/`
- Noctalia v4 plugin: `/usr/share/hypr-overview/noctalia-v4/hypr-overview/`

Copy the starter config if you want custom settings:
```bash
mkdir -p ~/.config/hypr-overview
cp /usr/share/hypr-overview/config.example.json ~/.config/hypr-overview/config.json
```

#### Option 2: Standalone Arch Binary Tarball
```bash
sudo pacman -S --needed wayland cairo pango librsvg libxkbcommon libpng libjpeg-turbo
tar --zstd -xf hypr-overview-v0.1.0-beta.1-arch-x86_64.tar.zst
install -Dm755 hypr-overview-v0.1.0-beta.1-arch-x86_64/hypr-overview ~/.local/bin/hypr-overview
```

#### Option 3: Build with `PKGBUILD`
```bash
cd packaging/arch
makepkg -si
```

---

## Build from Source

### Dependencies

**Arch Linux:**
```bash
sudo pacman -S cmake ninja pkgconf wayland wayland-protocols cairo pango librsvg libxkbcommon libpng libjpeg-turbo nlohmann-json
```

**Fedora:**
```bash
sudo dnf install cmake ninja-build pkgconf-pkg-config wayland-devel wayland-protocols-devel cairo-devel pango-devel librsvg2-devel libxkbcommon-devel libpng-devel libjpeg-turbo-devel json-devel
```

**Ubuntu / Debian:**
```bash
sudo apt install cmake ninja-build pkg-config libwayland-dev wayland-protocols libwayland-bin libcairo2-dev libpango1.0-dev librsvg2-dev libxkbcommon-dev libpng-dev libjpeg-dev nlohmann-json3-dev
```

### Compile & Install

```bash
./scripts/install.sh
```

Or manually with CMake:
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
sudo cmake --install build --prefix /usr/local
```

---

## Hyprland 0.55+ / 0.57+ Lua Configuration (`~/.config/hypr/hyprland.lua`)

> **Note:** Hyprland 0.55 introduced Lua configuration (`~/.config/hypr/hyprland.lua`), and Hyprland 0.57+ removed support for legacy `hyprland.conf`.

### Complete Drop-In Lua Module (`~/.config/hypr/hypr-overview.lua`)

Create `~/.config/hypr/hypr-overview.lua` and load it from `~/.config/hypr/hyprland.lua` with `require("hypr-overview")` (or paste the snippets directly into `hyprland.lua`):

```lua
-- ~/.config/hypr/hypr-overview.lua
-- Full Hyprland 0.55+ / 0.57+ Lua configuration for hypr-overview

local mainMod = "SUPER"

-- ── 1. Autostart Daemon ──────────────────────────────────────────────────────
-- Skip this block if you use the Noctalia Shell plugin (Noctalia supervises
-- the hypr-overview daemon automatically).
hl.on("hyprland.start", function()
    hl.exec_cmd("hypr-overview daemon")
end)

-- ── 2. Keybindings ───────────────────────────────────────────────────────────
-- Alt-Tab style cycling: hold SUPER and tap TAB / SHIFT+TAB; releasing SUPER
-- jumps to the highlighted workspace (ESC cancels, ENTER commits immediately).
hl.bind(mainMod .. " + TAB",         hl.dsp.exec_cmd("hypr-overview cycle"))
hl.bind(mainMod .. " + SHIFT + TAB", hl.dsp.exec_cmd("hypr-overview cycleBack"))

-- Direct toggle / close / live config reload
hl.bind(mainMod .. " + O",           hl.dsp.exec_cmd("hypr-overview toggle"))
hl.bind(mainMod .. " + SHIFT + R",   hl.dsp.exec_cmd("hypr-overview reload"))

-- If using the Noctalia v5 plugin and you prefer routing through Noctalia IPC:
-- hl.bind(mainMod .. " + TAB",         hl.dsp.exec_cmd("noctalia msg plugin community/hypr-overview:daemon all cycle"))
-- hl.bind(mainMod .. " + SHIFT + TAB", hl.dsp.exec_cmd("noctalia msg plugin community/hypr-overview:daemon all cycleBack"))
-- hl.bind(mainMod .. " + O",           hl.dsp.exec_cmd("noctalia msg plugin community/hypr-overview:daemon all toggle"))

-- ── 3. Layer Rules (Blur, Glass Mode & Animations) ───────────────────────────
-- hypr-overview animates its own fade/slide/bezier transitions internally,
-- so disabling Hyprland's layer animation prevents double-animation artifacts.
hl.layer_rule({
    name = "hypr-overview-default",
    match = { namespace = "^quickshell:overview$" },
    no_anim = true,
})

-- Enable frosted compositor blur when overview.effects.enableBlur = true
-- (recommended together with overview.effects.glassMode = true).
hl.layer_rule({
    name = "hypr-overview-blur",
    match = { namespace = "^quickshell:overview-blur$" },
    blur = true,
    ignore_alpha = 0.2,
    no_anim = true,
})

-- Optional: ensure global Hyprland blur is enabled for glassMode / enableBlur
hl.config({
    decoration = {
        blur = {
            enabled = true,
            size = 6,
            passes = 2,
            vibrancy = 0.1696,
        },
    },
})

-- ── 4. Screencopy Permissions (only needed if enforce_permissions = true) ────
-- Required on Hyprland 0.55+ when ecosystem.enforce_permissions = true so
-- hypr-overview can capture live window previews via hyprland-toplevel-export-v1.
-- Note: permission rules require a Hyprland restart to take effect.
--
-- hl.permission("/usr/(bin|local/bin)/hypr-overview", "screencopy", "allow")
-- hl.permission(os.getenv("HOME") .. "/.local/bin/hypr-overview", "screencopy", "allow")

-- ── 5. Optional: Scrolling Layout & Mixed Per-Workspace Layouts ──────────────
-- hypr-overview detects each workspace's layout automatically (both in classic
-- grid mode and in vertical strip mode when overview.scrolling.enable = true).
--
-- Global scrolling layout:
-- hl.config({
--     general = { layout = "scrolling" },
--     scrolling = { fullscreen_on_one_column = true },
-- })
--
-- Or enable scrolling layout on specific workspaces only:
-- hl.workspace_rule({ workspace = "3", layout = "scrolling" })
-- hl.workspace_rule({ workspace = "4", layout = "scrolling" })
```

Then include it from `~/.config/hypr/hyprland.lua`:
```lua
require("hypr-overview")
```

Reload and verify there are zero Lua config errors:
```bash
hyprctl reload && hyprctl configerrors
```

### Legacy Hyprland 0.54 and Older (`~/.config/hypr/hyprland.conf`)

<details>
<summary>Show legacy <code>hyprland.conf</code> configuration</summary>

```ini
exec-once = hypr-overview daemon

bind = SUPER, Tab, exec, hypr-overview cycle
bind = SUPER SHIFT, Tab, exec, hypr-overview cycleBack
bind = SUPER, O, exec, hypr-overview toggle

# Layer rules when overview.effects.enableBlur = true
layerrule = noanim, quickshell:overview
layerrule = noanim, quickshell:overview-blur
layerrule = blur, quickshell:overview-blur
layerrule = ignorealpha 0.2, quickshell:overview-blur
```

</details>

---

## Noctalia Shell Plugin Setup

### Noctalia Shell v5 (C++ + Luau)

1. Install the plugin into Noctalia's plugin directory:
   ```bash
   mkdir -p ~/.config/noctalia/plugins
   # If installed from the Arch package:
   cp -r /usr/share/hypr-overview/noctalia-v5/hypr-overview ~/.config/noctalia/plugins/hypr-overview
   # Or from a source checkout:
   cp -r plugins/noctalia-v5/hypr-overview ~/.config/noctalia/plugins/hypr-overview
   ```
2. Open **Noctalia Settings → Plugins** and enable **Hyprland Overview** (`community/hypr-overview`).
   - Noctalia automatically starts/supervises `hypr-overview`, mirrors your active Noctalia palette & dark/light mode in real time, and syncs plugin settings live.
3. Optional UI entries:
   - **Bar Widget**: add `community/hypr-overview:overview` (left-click toggles overview, right-click opens plugin settings, scroll wheel switches workspaces).
   - **Control Center Shortcut**: add `community/hypr-overview:toggle`.
4. Bind keys in `~/.config/hypr/hyprland.lua` using either `hypr-overview` directly or Noctalia IPC:
   ```lua
   hl.bind("SUPER + TAB",         hl.dsp.exec_cmd("noctalia msg plugin community/hypr-overview:daemon all cycle"))
   hl.bind("SUPER + SHIFT + TAB", hl.dsp.exec_cmd("noctalia msg plugin community/hypr-overview:daemon all cycleBack"))
   ```

### Noctalia Shell Legacy v4 (Quickshell + QML)

1. Install into Noctalia v4 plugins:
   ```bash
   mkdir -p ~/.config/noctalia/plugins
   cp -r /usr/share/hypr-overview/noctalia-v4/hypr-overview ~/.config/noctalia/plugins/hypr-overview
   ```
2. Enable in Settings → Plugins and trigger via:
   ```bash
   qs -c noctalia-shell ipc call plugin:hypr-overview toggle
   ```

---

## Configuration & Theming

Edit `~/.config/hypr-overview/config.json` (changes apply live via `inotify`; see [`config.example.json`](config.example.json) for all options). If `~/.config/hypr-overview/config.json` does not exist, `hypr-overview` automatically falls back to `~/.config/quickshell/overview/config.json`.

### Stronger Glassmorphism Preset
```json
{
  "overview": {
    "effects": {
      "enableBackdrop": true,
      "enableBlur": true,
      "panelOpacity": 0.55,
      "workspaceOpacity": 0.48,
      "emptyWorkspaceWallpaperOverlayOpacity": 0.10,
      "windowOverlayOpacity": 0.08,
      "glassMode": true,
      "glassTintStrength": 0.55,
      "glassBorderOpacity": 0.85,
      "glassShineOpacity": 0.32
    }
  }
}
```

### Matugen Integration
Copy `matugen-template.json` into `~/.config/matugen/templates/hypr-overview.json`, add to `~/.config/matugen/config.toml`:
```toml
[templates.hypr_overview]
input_path = "./templates/hypr-overview.json"
output_path = "~/.config/hypr-overview/colors.json"
```
and set `"appearance": { "colorSource": "matugen" }` in `config.json`.

---

## CLI / IPC Commands

```bash
hypr-overview toggle              # Toggle overview
hypr-overview open                # Open overview
hypr-overview close               # Close overview
hypr-overview cycle               # Open or cycle selection forward (Alt-Tab)
hypr-overview cycleBack           # Open or cycle selection backward
hypr-overview reload              # Reload config.json & theme
hypr-overview status              # Print JSON daemon status
hypr-overview set-theme '<json>'  # Push live Material 3 / Noctalia palette
hypr-overview set-config '<json>' # Push runtime config overrides
hypr-overview ping                # Check if daemon is alive
hypr-overview quit                # Stop daemon
```

---

## License

MIT License — ported from [Shanu-Kumawat/quickshell-overview](https://github.com/Shanu-Kumawat/quickshell-overview).
