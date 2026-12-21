#include "core/Config.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sys/inotify.h>
#include <unistd.h>

namespace ho {

namespace fs = std::filesystem;

namespace {

const nlohmann::json* lookupPath(const nlohmann::json& root, const std::string& dottedPath) {
    const nlohmann::json* cur = &root;
    size_t start = 0;
    while (start <= dottedPath.size()) {
        size_t dot = dottedPath.find('.', start);
        std::string part = (dot == std::string::npos)
            ? dottedPath.substr(start)
            : dottedPath.substr(start, dot - start);
        if (!cur || !cur->is_object()) return nullptr;
        auto it = cur->find(part);
        if (it == cur->end() || it->is_null()) return nullptr;
        cur = &(*it);
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    return cur;
}

int readInt(const nlohmann::json& j, const std::string& path, int fallback) {
    const auto* v = lookupPath(j, path);
    if (!v) return fallback;
    if (v->is_number_integer()) return v->get<int>();
    if (v->is_number_float()) {
        double d = v->get<double>();
        if (std::floor(d) == d) return static_cast<int>(d);
    }
    return fallback;
}

double readReal(const nlohmann::json& j, const std::string& path, double fallback) {
    const auto* v = lookupPath(j, path);
    if (!v || !v->is_number()) return fallback;
    double d = v->get<double>();
    return std::isfinite(d) ? d : fallback;
}

bool readBool(const nlohmann::json& j, const std::string& path, bool fallback) {
    const auto* v = lookupPath(j, path);
    if (!v || !v->is_boolean()) return fallback;
    return v->get<bool>();
}

std::string readString(const nlohmann::json& j, const std::string& path, const std::string& fallback, bool allowEmpty = false) {
    const auto* v = lookupPath(j, path);
    if (!v || !v->is_string()) return fallback;
    std::string s = v->get<std::string>();
    auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return allowEmpty ? std::string{} : fallback;
    }
    auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::vector<int> readIntArray(const nlohmann::json& j, const std::string& path) {
    std::vector<int> out;
    const auto* v = lookupPath(j, path);
    if (!v || !v->is_array()) return out;
    for (const auto& item : *v) {
        if (item.is_number()) {
            out.push_back(item.get<int>());
        }
    }
    return out;
}

std::vector<std::string> readStringArray(const nlohmann::json& j, const std::string& path) {
    std::vector<std::string> out;
    const auto* v = lookupPath(j, path);
    if (!v || !v->is_array()) return out;
    for (const auto& item : *v) {
        if (item.is_string()) {
            out.push_back(item.get<std::string>());
        }
    }
    return out;
}

} // namespace

bool Config::Overview::useEventPreviewMode() const {
    std::string lower = previewMode;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return previewsEnabled && (lower == "event" || lower == "snapshot");
}

Config Config::fromJson(const nlohmann::json& j) {
    Config c;
    if (!j.is_object()) return c;

    // Appearance
    const std::string fallbackSource = readBool(j, "appearance.useMatugenColors", false) ? "matugen" : "default";
    c.appearance.colorSource = readString(j, "appearance.colorSource", fallbackSource);
    c.appearance.caelestia.autoRefresh = readBool(j, "appearance.caelestia.autoRefresh", c.appearance.caelestia.autoRefresh);
    c.appearance.caelestia.refreshInterval = std::max(500, readInt(j, "appearance.caelestia.refreshInterval", c.appearance.caelestia.refreshInterval));
    c.appearance.caelestia.accentProfile = readString(j, "appearance.caelestia.accentProfile", c.appearance.caelestia.accentProfile);
    c.appearance.matugen.colorsPath = readString(j, "appearance.matugen.colorsPath", "", true);

    c.appearance.rounding.unsharpen = readInt(j, "appearance.rounding.unsharpen", c.appearance.rounding.unsharpen);
    c.appearance.rounding.verysmall = readInt(j, "appearance.rounding.verysmall", c.appearance.rounding.verysmall);
    c.appearance.rounding.small = readInt(j, "appearance.rounding.small", c.appearance.rounding.small);
    c.appearance.rounding.normal = readInt(j, "appearance.rounding.normal", c.appearance.rounding.normal);
    c.appearance.rounding.large = readInt(j, "appearance.rounding.large", c.appearance.rounding.large);
    c.appearance.rounding.full = readInt(j, "appearance.rounding.full", c.appearance.rounding.full);
    c.appearance.rounding.screenRounding = readInt(j, "appearance.rounding.screenRounding", c.appearance.rounding.large);
    c.appearance.rounding.windowRounding = readInt(j, "appearance.rounding.windowRounding", c.appearance.rounding.windowRounding);

    c.appearance.font.family.main = readString(j, "appearance.font.family.main", c.appearance.font.family.main);
    c.appearance.font.family.title = readString(j, "appearance.font.family.title", c.appearance.font.family.title);
    c.appearance.font.family.expressive = readString(j, "appearance.font.family.expressive", c.appearance.font.family.expressive);
    c.appearance.font.pixelSize.smaller = std::max(6, readInt(j, "appearance.font.pixelSize.smaller", c.appearance.font.pixelSize.smaller));
    c.appearance.font.pixelSize.small = std::max(6, readInt(j, "appearance.font.pixelSize.small", c.appearance.font.pixelSize.small));
    c.appearance.font.pixelSize.normal = std::max(6, readInt(j, "appearance.font.pixelSize.normal", c.appearance.font.pixelSize.normal));
    c.appearance.font.pixelSize.larger = std::max(6, readInt(j, "appearance.font.pixelSize.larger", c.appearance.font.pixelSize.larger));
    c.appearance.font.pixelSize.huge = std::max(6, readInt(j, "appearance.font.pixelSize.huge", c.appearance.font.pixelSize.huge));

    c.appearance.animation.duration.elementMove = std::max(0, readInt(j, "appearance.animation.duration.elementMove", c.appearance.animation.duration.elementMove));
    c.appearance.animation.duration.elementMoveEnter = std::max(0, readInt(j, "appearance.animation.duration.elementMoveEnter", c.appearance.animation.duration.elementMoveEnter));
    c.appearance.animation.duration.elementMoveFast = std::max(0, readInt(j, "appearance.animation.duration.elementMoveFast", c.appearance.animation.duration.elementMoveFast));

    c.appearance.sizes.elevationMargin = std::max(0.0, readReal(j, "appearance.sizes.elevationMargin", c.appearance.sizes.elevationMargin));

    // Overview
    c.overview.rows = std::max(1, readInt(j, "overview.rows", c.overview.rows));
    c.overview.columns = std::max(1, readInt(j, "overview.columns", c.overview.columns));
    c.overview.scale = std::clamp(readReal(j, "overview.scale", c.overview.scale), 0.04, 0.80);
    c.overview.enable = readBool(j, "overview.enable", c.overview.enable);
    c.overview.hideEmptyRows = readBool(j, "overview.hideEmptyRows", c.overview.hideEmptyRows);
    c.overview.closeOnFocusLoss = readBool(j, "overview.closeOnFocusLoss", c.overview.closeOnFocusLoss);
    c.overview.cycleEmptyWorkspaces = readInt(j, "overview.cycleEmptyWorkspaces", c.overview.cycleEmptyWorkspaces);
    c.overview.useWorkspaceMap = readBool(j, "overview.useWorkspaceMap", c.overview.useWorkspaceMap);
    c.overview.workspaceMap = readIntArray(j, "overview.workspaceMap");
    c.overview.orderRightLeft = readBool(j, "overview.orderRightLeft", c.overview.orderRightLeft);
    c.overview.orderBottomUp = readBool(j, "overview.orderBottomUp", c.overview.orderBottomUp);
    c.overview.previewsEnabled = readBool(j, "overview.previewsEnabled", c.overview.previewsEnabled);
    c.overview.previewMode = readString(j, "overview.previewMode", c.overview.previewMode);
    c.overview.includeInactiveMonitorPreviews = readBool(j, "overview.includeInactiveMonitorPreviews", c.overview.includeInactiveMonitorPreviews);
    c.overview.previewRecaptureDelayMs = std::max(1, readInt(j, "overview.previewRecaptureDelayMs", c.overview.previewRecaptureDelayMs));
    c.overview.showSpecialWorkspaces = readBool(j, "overview.showSpecialWorkspaces", c.overview.showSpecialWorkspaces);
    c.overview.showNamedWorkspaces = readBool(j, "overview.showNamedWorkspaces", c.overview.showNamedWorkspaces);
    c.overview.specialWorkspaces = readStringArray(j, "overview.specialWorkspaces");
    c.overview.specialWorkspaceColumns = std::max(1, readInt(j, "overview.specialWorkspaceColumns", c.overview.columns));

    c.overview.scrolling.enable = readBool(j, "overview.scrolling.enable", c.overview.scrolling.enable);
    c.overview.scrolling.workspaceCount = std::max(1, readInt(j, "overview.scrolling.workspaceCount", c.overview.scrolling.workspaceCount));

    c.overview.emptyWorkspaceWallpaper = readString(j, "overview.emptyWorkspaceWallpaper", "", true);
    c.overview.specialEmptyWorkspaceWallpaper = readString(j, "overview.specialEmptyWorkspaceWallpaper", "", true);
    c.overview.workspaceSpacing = std::max(0.0, readReal(j, "overview.workspaceSpacing", c.overview.workspaceSpacing));
    c.overview.backgroundPadding = std::max(0.0, readReal(j, "overview.backgroundPadding", c.overview.backgroundPadding));
    c.overview.workspaceNumberBaseSize = std::max(20.0, readReal(j, "overview.workspaceNumberBaseSize", c.overview.workspaceNumberBaseSize));

    c.overview.effects.enableBackdrop = readBool(j, "overview.effects.enableBackdrop", c.overview.effects.enableBackdrop);
    c.overview.effects.backdropOpacity = std::clamp(readReal(j, "overview.effects.backdropOpacity", c.overview.effects.backdropOpacity), 0.0, 1.0);
    c.overview.effects.panelOpacity = std::clamp(readReal(j, "overview.effects.panelOpacity", c.overview.effects.panelOpacity), 0.0, 1.0);
    c.overview.effects.workspaceOpacity = std::clamp(readReal(j, "overview.effects.workspaceOpacity", c.overview.effects.workspaceOpacity), 0.0, 1.0);
    c.overview.effects.emptyWorkspaceWallpaperOverlayOpacity = std::clamp(readReal(j, "overview.effects.emptyWorkspaceWallpaperOverlayOpacity", c.overview.effects.emptyWorkspaceWallpaperOverlayOpacity), 0.0, 1.0);
    c.overview.effects.windowOverlayOpacity = std::clamp(readReal(j, "overview.effects.windowOverlayOpacity", c.overview.effects.windowOverlayOpacity), 0.0, 1.0);
    c.overview.effects.enableBlur = readBool(j, "overview.effects.enableBlur", c.overview.effects.enableBlur);
    c.overview.effects.layerNamespace = readString(j, "overview.effects.layerNamespace", c.overview.effects.layerNamespace);
    c.overview.effects.blurLayerNamespace = readString(j, "overview.effects.blurLayerNamespace", c.overview.effects.blurLayerNamespace);
    c.overview.effects.glassMode = readBool(j, "overview.effects.glassMode", c.overview.effects.glassMode);
    c.overview.effects.glassTintStrength = std::clamp(readReal(j, "overview.effects.glassTintStrength", c.overview.effects.glassTintStrength), 0.0, 1.0);
    c.overview.effects.glassBorderOpacity = std::clamp(readReal(j, "overview.effects.glassBorderOpacity", c.overview.effects.glassBorderOpacity), 0.0, 1.0);
    c.overview.effects.glassShineOpacity = std::clamp(readReal(j, "overview.effects.glassShineOpacity", c.overview.effects.glassShineOpacity), 0.0, 1.0);

    // Position
    c.position.topMargin = std::max(0, readInt(j, "position.topMargin", c.position.topMargin));

    // WindowPreview
    c.windowPreview.showIcons = readBool(j, "windowPreview.showIcons", c.windowPreview.showIcons);
    c.windowPreview.iconToWindowRatio = std::clamp(readReal(j, "windowPreview.iconToWindowRatio", c.windowPreview.iconToWindowRatio), 0.05, 1.0);
    c.windowPreview.iconToWindowRatioCompact = std::clamp(readReal(j, "windowPreview.iconToWindowRatioCompact", c.windowPreview.iconToWindowRatioCompact), 0.05, 1.0);
    c.windowPreview.xwaylandIndicatorToIconRatio = std::clamp(readReal(j, "windowPreview.xwaylandIndicatorToIconRatio", c.windowPreview.xwaylandIndicatorToIconRatio), 0.05, 1.0);
    c.windowPreview.inactiveMonitorOpacity = std::clamp(readReal(j, "windowPreview.inactiveMonitorOpacity", c.windowPreview.inactiveMonitorOpacity), 0.0, 1.0);
    c.windowPreview.cropToFill = readBool(j, "windowPreview.cropToFill", c.windowPreview.cropToFill);

    // Hacks
    c.hacks.arbitraryRaceConditionDelay = std::max(0, readInt(j, "hacks.arbitraryRaceConditionDelay", c.hacks.arbitraryRaceConditionDelay));
    c.hacks.hyprlandEventDebounceMs = std::max(0, readInt(j, "hacks.hyprlandEventDebounceMs", c.hacks.hyprlandEventDebounceMs));

    return c;
}

nlohmann::json Config::toJson() const {
    return {
        {"appearance", {
            {"colorSource", appearance.colorSource},
            {"caelestia", {
                {"autoRefresh", appearance.caelestia.autoRefresh},
                {"refreshInterval", appearance.caelestia.refreshInterval},
                {"accentProfile", appearance.caelestia.accentProfile},
            }},
            {"matugen", {{"colorsPath", appearance.matugen.colorsPath}}},
            {"rounding", {
                {"unsharpen", appearance.rounding.unsharpen},
                {"verysmall", appearance.rounding.verysmall},
                {"small", appearance.rounding.small},
                {"normal", appearance.rounding.normal},
                {"large", appearance.rounding.large},
                {"full", appearance.rounding.full},
                {"screenRounding", appearance.rounding.screenRounding},
                {"windowRounding", appearance.rounding.windowRounding},
            }},
            {"font", {
                {"family", {
                    {"main", appearance.font.family.main},
                    {"title", appearance.font.family.title},
                    {"expressive", appearance.font.family.expressive},
                }},
                {"pixelSize", {
                    {"smaller", appearance.font.pixelSize.smaller},
                    {"small", appearance.font.pixelSize.small},
                    {"normal", appearance.font.pixelSize.normal},
                    {"larger", appearance.font.pixelSize.larger},
                    {"huge", appearance.font.pixelSize.huge},
                }},
            }},
            {"animation", {
                {"duration", {
                    {"elementMove", appearance.animation.duration.elementMove},
                    {"elementMoveEnter", appearance.animation.duration.elementMoveEnter},
                    {"elementMoveFast", appearance.animation.duration.elementMoveFast},
                }},
            }},
            {"sizes", {{"elevationMargin", appearance.sizes.elevationMargin}}},
        }},
        {"overview", {
            {"rows", overview.rows},
            {"columns", overview.columns},
            {"scale", overview.scale},
            {"enable", overview.enable},
            {"hideEmptyRows", overview.hideEmptyRows},
            {"closeOnFocusLoss", overview.closeOnFocusLoss},
            {"cycleEmptyWorkspaces", overview.cycleEmptyWorkspaces},
            {"useWorkspaceMap", overview.useWorkspaceMap},
            {"workspaceMap", overview.workspaceMap},
            {"orderRightLeft", overview.orderRightLeft},
            {"orderBottomUp", overview.orderBottomUp},
            {"previewsEnabled", overview.previewsEnabled},
            {"previewMode", overview.previewMode},
            {"includeInactiveMonitorPreviews", overview.includeInactiveMonitorPreviews},
            {"previewRecaptureDelayMs", overview.previewRecaptureDelayMs},
            {"showSpecialWorkspaces", overview.showSpecialWorkspaces},
            {"showNamedWorkspaces", overview.showNamedWorkspaces},
            {"specialWorkspaces", overview.specialWorkspaces},
            {"specialWorkspaceColumns", overview.specialWorkspaceColumns},
            {"scrolling", {
                {"enable", overview.scrolling.enable},
                {"workspaceCount", overview.scrolling.workspaceCount},
            }},
            {"emptyWorkspaceWallpaper", overview.emptyWorkspaceWallpaper},
            {"specialEmptyWorkspaceWallpaper", overview.specialEmptyWorkspaceWallpaper},
            {"workspaceSpacing", overview.workspaceSpacing},
            {"backgroundPadding", overview.backgroundPadding},
            {"workspaceNumberBaseSize", overview.workspaceNumberBaseSize},
            {"effects", {
                {"enableBackdrop", overview.effects.enableBackdrop},
                {"backdropOpacity", overview.effects.backdropOpacity},
                {"panelOpacity", overview.effects.panelOpacity},
                {"workspaceOpacity", overview.effects.workspaceOpacity},
                {"emptyWorkspaceWallpaperOverlayOpacity", overview.effects.emptyWorkspaceWallpaperOverlayOpacity},
                {"windowOverlayOpacity", overview.effects.windowOverlayOpacity},
                {"enableBlur", overview.effects.enableBlur},
                {"layerNamespace", overview.effects.layerNamespace},
                {"blurLayerNamespace", overview.effects.blurLayerNamespace},
                {"glassMode", overview.effects.glassMode},
                {"glassTintStrength", overview.effects.glassTintStrength},
                {"glassBorderOpacity", overview.effects.glassBorderOpacity},
                {"glassShineOpacity", overview.effects.glassShineOpacity},
            }},
        }},
        {"position", {{"topMargin", position.topMargin}}},
        {"windowPreview", {
            {"showIcons", windowPreview.showIcons},
            {"iconToWindowRatio", windowPreview.iconToWindowRatio},
            {"iconToWindowRatioCompact", windowPreview.iconToWindowRatioCompact},
            {"xwaylandIndicatorToIconRatio", windowPreview.xwaylandIndicatorToIconRatio},
            {"inactiveMonitorOpacity", windowPreview.inactiveMonitorOpacity},
            {"cropToFill", windowPreview.cropToFill},
        }},
        {"hacks", {
            {"arbitraryRaceConditionDelay", hacks.arbitraryRaceConditionDelay},
            {"hyprlandEventDebounceMs", hacks.hyprlandEventDebounceMs},
        }},
    };
}

ConfigManager::ConfigManager() : configPath_(resolveDefaultConfigPath()) {}

ConfigManager::~ConfigManager() {
    closeWatch();
}

std::string ConfigManager::expandPath(const std::string& path) {
    if (path.empty()) return path;
    if (path[0] == '~' && (path.size() == 1 || path[1] == '/')) {
        const char* home = std::getenv("HOME");
        if (home && *home) {
            return std::string(home) + path.substr(1);
        }
    }
    return path;
}

std::string ConfigManager::resolveDefaultConfigPath() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    std::string base = (xdg && *xdg)
        ? std::string(xdg)
        : ((home && *home) ? (std::string(home) + "/.config") : std::string("."));

    std::string nativePath = base + "/hypr-overview/config.json";
    if (fs::exists(nativePath)) {
        return nativePath;
    }
    std::string legacyQsPath = base + "/quickshell/overview/config.json";
    if (fs::exists(legacyQsPath)) {
        return legacyQsPath;
    }
    return nativePath;
}

void ConfigManager::setConfigPath(const std::string& path) {
    configPath_ = expandPath(path);
    closeWatch();
    setupWatch();
}

bool ConfigManager::load() {
    setupWatch();
    return reload();
}

bool ConfigManager::reload() {
    if (!configPath_.empty() && fs::exists(configPath_)) {
        std::ifstream ifs(configPath_);
        if (ifs.is_open()) {
            try {
                nlohmann::json parsed;
                ifs >> parsed;
                if (parsed.is_object()) {
                    fileJson_ = std::move(parsed);
                } else {
                    std::cerr << "hypr-overview: config.json must contain a JSON object; ignoring\n";
                }
            } catch (const std::exception& e) {
                std::cerr << "hypr-overview: failed to parse " << configPath_ << ": " << e.what() << "\n";
                return false;
            }
        }
    } else {
        fileJson_ = nlohmann::json::object();
    }

    rebuildEffectiveConfig();
    if (onReload_) {
        onReload_(config_);
    }
    return true;
}

void ConfigManager::setRuntimeOverrides(const nlohmann::json& overrides) {
    if (!overrides.is_object()) return;
    mergeJson(runtimeOverrides_, overrides);
    rebuildEffectiveConfig();
    if (onReload_) {
        onReload_(config_);
    }
}

void ConfigManager::clearRuntimeOverrides() {
    runtimeOverrides_ = nlohmann::json::object();
    rebuildEffectiveConfig();
    if (onReload_) {
        onReload_(config_);
    }
}

void ConfigManager::mergeJson(nlohmann::json& base, const nlohmann::json& overlay) {
    if (!overlay.is_object()) {
        base = overlay;
        return;
    }
    if (!base.is_object()) {
        base = nlohmann::json::object();
    }
    for (auto it = overlay.begin(); it != overlay.end(); ++it) {
        if (it.value().is_object() && base.contains(it.key()) && base[it.key()].is_object()) {
            mergeJson(base[it.key()], it.value());
        } else {
            base[it.key()] = it.value();
        }
    }
}

void ConfigManager::rebuildEffectiveConfig() {
    nlohmann::json merged = fileJson_;
    mergeJson(merged, runtimeOverrides_);
    config_ = Config::fromJson(merged);
}

void ConfigManager::setupWatch() {
    closeWatch();
    if (configPath_.empty()) return;

    fs::path p(configPath_);
    fs::path dir = p.parent_path();
    watchedFileName_ = p.filename().string();
    if (dir.empty() || !fs::exists(dir)) return;

    inotifyFd_ = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (inotifyFd_ < 0) return;

    watchWd_ = inotify_add_watch(
        inotifyFd_,
        dir.c_str(),
        IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_MODIFY | IN_DELETE
    );
    if (watchWd_ < 0) {
        closeWatch();
    }
}

void ConfigManager::closeWatch() {
    if (inotifyFd_ >= 0) {
        if (watchWd_ >= 0) {
            inotify_rm_watch(inotifyFd_, watchWd_);
            watchWd_ = -1;
        }
        ::close(inotifyFd_);
        inotifyFd_ = -1;
    }
}

bool ConfigManager::processWatchEvents() {
    if (inotifyFd_ < 0) return false;

    alignas(struct inotify_event) char buf[4096];
    bool shouldReload = false;
    while (true) {
        ssize_t len = ::read(inotifyFd_, buf, sizeof(buf));
        if (len <= 0) break;
        ssize_t offset = 0;
        while (offset < len) {
            const auto* ev = reinterpret_cast<const struct inotify_event*>(buf + offset);
            if (ev->len > 0 && watchedFileName_ == ev->name) {
                shouldReload = true;
            }
            offset += static_cast<ssize_t>(sizeof(struct inotify_event) + ev->len);
        }
    }

    if (shouldReload) {
        reload();
    }
    return shouldReload;
}

} // namespace ho
