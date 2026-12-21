# hypr-overview

A lightweight, native **C++20** Wayland workspace overview for **Hyprland**, ported with full feature parity from [Shanu-Kumawat/quickshell-overview](https://github.com/Shanu-Kumawat/quickshell-overview) and built to integrate natively as a **Noctalia Shell plugin** (both **Noctalia v5** and **Legacy v4**).

Zero Qt, zero GTK, zero Quickshell runtime — directly uses Wayland protocols (`wlr-layer-shell-v1`, `hyprland-toplevel-export-v1`, `hyprland-toplevel-mapping-v1`, `wlr-foreign-toplevel-management-v1`, `hyprland-focus-grab-v1`, `wp-fractional-scale-v1`, `wp-viewporter`, `cursor-shape-v1`), direct Hyprland Unix sockets (`.socket.sock` / `.socket2.sock`), and Cairo + Pango rendering with automatic buffer teardown when closed for minimal idle RAM.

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

## Dependencies

### Arch Linux
```bash
sudo pacman -S cmake ninja pkgconf wayland wayland-protocols cairo pango librsvg libxkbcommon libpng libjpeg-turbo nlohmann-json
```

### Fedora
```bash
sudo dnf install cmake ninja-build pkgconf-pkg-config wayland-devel wayland-protocols-devel cairo-devel pango-devel librsvg2-devel libxkbcommon-devel libpng-devel libjpeg-turbo-devel json-devel
```

### Ubuntu / Debian
```bash
sudo apt install cmake ninja-build pkg-config libwayland-dev wayland-protocols libwayland-bin libcairo2-dev libpango1.0-dev librsvg2-dev libxkbcommon-dev libpng-dev libjpeg-dev nlohmann-json3-dev
```

---

## Build & Install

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

## Hyprland Configuration

### Standalone Usage

**Hyprland 0.54 and older (`~/.config/hypr/hyprland.conf`):**
```ini
exec-once = hypr-overview daemon

bind = SUPER, Tab, exec, hypr-overview cycle
bind = SUPER SHIFT, Tab, exec, hypr-overview cycleBack

# Optional blur rules when overview.effects.enableBlur = true
layerrule = blur on, match:namespace quickshell:overview-blur
layerrule = ignore_alpha 0.2, match:namespace quickshell:overview-blur
```

**Hyprland 0.55+ (`~/.config/hypr/hyprland.lua`):**
```lua
hl.on("hyprland.start", function() hl.exec_cmd("hypr-overview daemon") end)
hl.bind("SUPER + TAB", hl.dsp.exec_cmd("hypr-overview cycle"))
hl.bind("SUPER + SHIFT + TAB", hl.dsp.exec_cmd("hypr-overview cycleBack"))
```

### Noctalia Shell v5 Plugin

1. Install the plugin directory:
   ```bash
   mkdir -p ~/.config/noctalia/plugins
   cp -r plugins/noctalia-v5/hypr-overview ~/.config/noctalia/plugins/hypr-overview
   ```
2. Enable **Hyprland Overview** in Noctalia **Settings → Plugins**.
3. Optionally add the **Overview** bar widget (`community/hypr-overview:overview`) or Control Center shortcut (`community/hypr-overview:toggle`).
4. Bind keys via `hypr-overview` directly or Noctalia IPC:
   ```ini
   bind = SUPER, Tab, exec, noctalia msg plugin community/hypr-overview:daemon all cycle
   bind = SUPER SHIFT, Tab, exec, noctalia msg plugin community/hypr-overview:daemon all cycleBack
   ```

### Noctalia Shell Legacy v4 Plugin

1. Install into Noctalia v4 plugins:
   ```bash
   mkdir -p ~/.config/noctalia/plugins
   cp -r plugins/noctalia-v4/hypr-overview ~/.config/noctalia/plugins/hypr-overview
   ```
2. Enable in Settings → Plugins and trigger via:
   ```bash
   qs -c noctalia-shell ipc call plugin:hypr-overview toggle
   ```

---

## CLI / IPC Commands

```bash
hypr-overview toggle            # Toggle overview
hypr-overview open              # Open overview
hypr-overview close             # Close overview
hypr-overview cycle             # Open or cycle selection forward (Alt-Tab)
hypr-overview cycleBack         # Open or cycle selection backward
hypr-overview reload            # Reload config.json & theme
hypr-overview status            # Print JSON daemon status
hypr-overview set-theme '<json>'  # Push live Material 3 / Noctalia palette
hypr-overview set-config '<json>' # Push runtime config overrides
hypr-overview quit              # Stop daemon
```

---

## License

MIT License — ported from [Shanu-Kumawat/quickshell-overview](https://github.com/Shanu-Kumawat/quickshell-overview).
