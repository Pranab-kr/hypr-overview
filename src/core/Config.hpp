#pragma once

#include <nlohmann/json.hpp>

#include <functional>
#include <string>
#include <vector>

namespace ho {

struct Config {
    struct Appearance {
        std::string colorSource = "default"; // default | matugen | caelestia | noctalia
        struct Caelestia {
            bool autoRefresh = true;
            int refreshInterval = 2000;
            std::string accentProfile = "vibrant"; // vibrant | material
        } caelestia;

        struct Matugen {
            std::string colorsPath; // Optional explicit path to JSON or Appearance.colors.qml
        } matugen;

        struct Rounding {
            int unsharpen = 2;
            int verysmall = 8;
            int small = 12;
            int normal = 17;
            int large = 23;
            int full = 9999;
            int screenRounding = 23;
            int windowRounding = 18;
        } rounding;

        struct Font {
            struct Family {
                std::string main = "sans-serif";
                std::string title = "sans-serif";
                std::string expressive = "sans-serif";
            } family;

            struct PixelSize {
                int smaller = 12;
                int small = 15;
                int normal = 16;
                int larger = 19;
                int huge = 22;
            } pixelSize;
        } font;

        struct Animation {
            struct Duration {
                int elementMove = 500;
                int elementMoveEnter = 400;
                int elementMoveFast = 200;
            } duration;
        } animation;

        struct Sizes {
            double elevationMargin = 10.0;
        } sizes;
    } appearance;

    struct Overview {
        int rows = 2;
        int columns = 5;
        double scale = 0.16;
        bool enable = true;
        bool hideEmptyRows = true;
        bool closeOnFocusLoss = true;
        int cycleEmptyWorkspaces = -1;
        bool useWorkspaceMap = false;
        std::vector<int> workspaceMap;
        bool orderRightLeft = false;
        bool orderBottomUp = false;
        bool previewsEnabled = true;
        std::string previewMode = "live"; // live | event | snapshot
        bool includeInactiveMonitorPreviews = true;
        int previewRecaptureDelayMs = 60;
        bool showSpecialWorkspaces = true;
        bool showNamedWorkspaces = true;
        std::vector<std::string> specialWorkspaces;
        int specialWorkspaceColumns = 5;

        struct Scrolling {
            bool enable = false;
            int workspaceCount = 10;
        } scrolling;

        std::string emptyWorkspaceWallpaper;
        std::string specialEmptyWorkspaceWallpaper;
        double workspaceSpacing = 5.0;
        double backgroundPadding = 10.0;
        double workspaceNumberBaseSize = 250.0;

        struct Effects {
            bool enableBackdrop = false;
            double backdropOpacity = 0.28;
            double panelOpacity = 0.92;
            double workspaceOpacity = 0.86;
            double emptyWorkspaceWallpaperOverlayOpacity = 0.18;
            double windowOverlayOpacity = 0.22;
            bool enableBlur = false;
            std::string layerNamespace = "quickshell:overview";
            std::string blurLayerNamespace = "quickshell:overview-blur";
            bool glassMode = false;
            double glassTintStrength = 0.35;
            double glassBorderOpacity = 0.72;
            double glassShineOpacity = 0.14;
        } effects;

        bool useEventPreviewMode() const;
    } overview;

    struct Position {
        int topMargin = 100;
    } position;

    struct WindowPreview {
        bool showIcons = true;
        double iconToWindowRatio = 0.25;
        double iconToWindowRatioCompact = 0.45;
        double xwaylandIndicatorToIconRatio = 0.35;
        double inactiveMonitorOpacity = 0.4;
        bool cropToFill = false;
    } windowPreview;

    struct Hacks {
        int arbitraryRaceConditionDelay = 150;
        int hyprlandEventDebounceMs = 40;
    } hacks;

    static Config fromJson(const nlohmann::json& j);
    nlohmann::json toJson() const;
};

class ConfigManager {
public:
    ConfigManager();
    ~ConfigManager();

    ConfigManager(const ConfigManager&) = delete;
    ConfigManager& operator=(const ConfigManager&) = delete;

    // Resolve default XDG config path (checks ~/.config/hypr-overview/config.json,
    // falls back to ~/.config/quickshell/overview/config.json for drop-in migration).
    static std::string resolveDefaultConfigPath();
    static std::string expandPath(const std::string& path);

    void setConfigPath(const std::string& path);
    const std::string& configPath() const { return configPath_; }

    bool load();
    bool reload();

    // Runtime overrides (e.g. pushed live from Noctalia Shell plugin settings).
    void setRuntimeOverrides(const nlohmann::json& overrides);
    void clearRuntimeOverrides();

    const Config& config() const { return config_; }

    // Linux inotify watcher fd for poll() integration.
    int watchFd() const { return inotifyFd_; }
    bool processWatchEvents();

    void setOnReload(std::function<void(const Config&)> cb) { onReload_ = std::move(cb); }

private:
    void setupWatch();
    void closeWatch();
    void rebuildEffectiveConfig();
    static void mergeJson(nlohmann::json& base, const nlohmann::json& overlay);

    std::string configPath_;
    nlohmann::json fileJson_ = nlohmann::json::object();
    nlohmann::json runtimeOverrides_ = nlohmann::json::object();
    Config config_{};

    int inotifyFd_ = -1;
    int watchWd_ = -1;
    std::string watchedFileName_;
    std::function<void(const Config&)> onReload_;
};

} // namespace ho
