#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PREFIX="${PREFIX:-$HOME/.local}"
XDG_CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"

echo "==> Building hypr-overview (Release)..."
cmake -S "$ROOT_DIR" -B "$ROOT_DIR/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX"
cmake --build "$ROOT_DIR/build" --parallel

echo "==> Running unit tests..."
ctest --test-dir "$ROOT_DIR/build" --output-on-failure

echo "==> Installing hypr-overview binary to $PREFIX/bin/hypr-overview..."
cmake --install "$ROOT_DIR/build"

# Install default config if missing
CFG_DIR="$XDG_CONFIG_HOME/hypr-overview"
if [ ! -f "$CFG_DIR/config.json" ]; then
    mkdir -p "$CFG_DIR"
    cp "$ROOT_DIR/config.example.json" "$CFG_DIR/config.json"
    echo "==> Created default config at $CFG_DIR/config.json"
fi

# Install Noctalia plugin (auto-detect v5 vs v4, or install v5 by default)
NOCTALIA_PLUGINS_DIR="$XDG_CONFIG_HOME/noctalia/plugins/hypr-overview"
if [ "${NOCTALIA_VERSION:-}" = "4" ] || [ -f "$XDG_CONFIG_HOME/noctalia/settings.json" ]; then
    echo "==> Installing Noctalia Legacy v4 plugin to $NOCTALIA_PLUGINS_DIR..."
    mkdir -p "$NOCTALIA_PLUGINS_DIR"
    cp -r "$ROOT_DIR/plugins/noctalia-v4/hypr-overview/"* "$NOCTALIA_PLUGINS_DIR/"
else
    echo "==> Installing Noctalia v5 plugin to $NOCTALIA_PLUGINS_DIR..."
    mkdir -p "$NOCTALIA_PLUGINS_DIR"
    cp -r "$ROOT_DIR/plugins/noctalia-v5/hypr-overview/"* "$NOCTALIA_PLUGINS_DIR/"
fi

echo "==> Done! Make sure $PREFIX/bin is on your PATH."
echo "    Standalone start: hypr-overview daemon &"
echo "    Hyprland bind:    bind = SUPER, Tab, exec, hypr-overview cycle"
echo "    Noctalia v5 IPC:  noctalia msg plugin community/hypr-overview:daemon all toggle"
