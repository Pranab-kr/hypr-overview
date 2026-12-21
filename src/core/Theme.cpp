#include "core/Theme.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <sys/inotify.h>
#include <unistd.h>
#include <unordered_map>

namespace ho {

namespace fs = std::filesystem;

M3Colors M3Colors::defaultDark() {
    M3Colors c;
    c.darkmode = true;
    c.m3primary                 = Color::fromHexOr("#E5B6F2", {});
    c.m3onPrimary               = Color::fromHexOr("#452152", {});
    c.m3primaryContainer        = Color::fromHexOr("#5D386A", {});
    c.m3onPrimaryContainer      = Color::fromHexOr("#F9D8FF", {});
    c.m3secondary               = Color::fromHexOr("#D5C0D7", {});
    c.m3onSecondary             = Color::fromHexOr("#392C3D", {});
    c.m3secondaryContainer      = Color::fromHexOr("#534457", {});
    c.m3onSecondaryContainer    = Color::fromHexOr("#F2DCF3", {});
    c.m3background              = Color::fromHexOr("#161217", {});
    c.m3onBackground            = Color::fromHexOr("#EAE0E7", {});
    c.m3surface                 = Color::fromHexOr("#161217", {});
    c.m3surfaceContainerLow     = Color::fromHexOr("#1F1A1F", {});
    c.m3surfaceContainer        = Color::fromHexOr("#231E23", {});
    c.m3surfaceContainerHigh    = Color::fromHexOr("#2D282E", {});
    c.m3surfaceContainerHighest = Color::fromHexOr("#383339", {});
    c.m3onSurface               = Color::fromHexOr("#EAE0E7", {});
    c.m3surfaceVariant          = Color::fromHexOr("#4C444D", {});
    c.m3onSurfaceVariant        = Color::fromHexOr("#CFC3CD", {});
    c.m3inverseSurface          = Color::fromHexOr("#EAE0E7", {});
    c.m3inverseOnSurface        = Color::fromHexOr("#342F34", {});
    c.m3outline                 = Color::fromHexOr("#988E97", {});
    c.m3outlineVariant          = Color::fromHexOr("#4C444D", {});
    c.m3shadow                  = Color::fromHexOr("#000000", {});
    return c;
}

DerivedColors DerivedColors::fromM3(const M3Colors& m3) {
    using namespace color_utils;
    DerivedColors d;
    d.colSubtext              = m3.m3outline;
    d.colLayer0               = m3.m3background;
    d.colOnLayer0             = m3.m3onBackground;
    d.colLayer0Border         = mix(m3.m3outlineVariant, d.colLayer0, 0.4);
    d.colLayer1               = m3.m3surfaceContainerLow;
    d.colOnLayer1             = m3.m3onSurfaceVariant;
    d.colOnLayer1Inactive     = mix(d.colOnLayer1, d.colLayer1, 0.45);
    d.colLayer1Hover          = mix(d.colLayer1, d.colOnLayer1, 0.92);
    d.colLayer1Active         = mix(d.colLayer1, d.colOnLayer1, 0.85);
    d.colLayer2               = m3.m3surfaceContainer;
    d.colLayer2Border         = mix(m3.m3outlineVariant, d.colLayer2, 0.4);
    d.colOnLayer2             = m3.m3onSurface;
    d.colLayer2Hover          = mix(d.colLayer2, d.colOnLayer2, 0.90);
    d.colLayer2Active         = mix(d.colLayer2, d.colOnLayer2, 0.80);
    d.colPrimary              = m3.m3primary;
    d.colOnPrimary            = m3.m3onPrimary;
    d.colSecondary            = m3.m3secondary;
    d.colSecondaryContainer   = m3.m3secondaryContainer;
    d.colOnSecondaryContainer = m3.m3onSecondaryContainer;
    d.colTooltip              = m3.m3inverseSurface;
    d.colOnTooltip            = m3.m3inverseOnSurface;
    d.colShadow               = transparentize(m3.m3shadow, 0.7);
    d.colOutline              = m3.m3outline;
    return d;
}

ThemeManager::ThemeManager()
    : defaultM3_(M3Colors::defaultDark()),
      matugenM3_(defaultM3_),
      caelestiaM3_(defaultM3_),
      externalM3_(defaultM3_),
      activeM3_(defaultM3_),
      derived_(DerivedColors::fromM3(activeM3_)) {}

ThemeManager::~ThemeManager() {
    closeWatch();
}

namespace {

std::optional<Color> pickJsonColor(const nlohmann::json& j, std::initializer_list<const char*> keys) {
    for (const char* k : keys) {
        auto it = j.find(k);
        if (it != j.end() && it->is_string()) {
            if (auto c = Color::fromHex(it->get<std::string>())) {
                return c;
            }
        }
    }
    return std::nullopt;
}

std::optional<Color> pickMapColor(
    const std::unordered_map<std::string, Color>& map,
    std::initializer_list<const char*> keys
) {
    for (const char* k : keys) {
        auto it = map.find(k);
        if (it != map.end()) return it->second;
    }
    return std::nullopt;
}

} // namespace

bool ThemeManager::parsePaletteJson(const nlohmann::json& j, M3Colors& out) {
    if (!j.is_object()) return false;
    out = M3Colors::defaultDark();
    bool any = false;

    if (j.contains("darkmode") && j["darkmode"].is_boolean()) {
        out.darkmode = j["darkmode"].get<bool>();
        any = true;
    } else if (j.contains("darkMode") && j["darkMode"].is_boolean()) {
        out.darkmode = j["darkMode"].get<bool>();
        any = true;
    }

    auto apply = [&](Color& dst, std::initializer_list<const char*> keys) {
        if (auto c = pickJsonColor(j, keys)) {
            dst = *c;
            any = true;
        }
    };

    apply(out.m3primary,                 {"m3primary", "primary", "mPrimary"});
    apply(out.m3onPrimary,               {"m3onPrimary", "on_primary", "onPrimary", "mOnPrimary"});
    apply(out.m3primaryContainer,        {"m3primaryContainer", "primary_container", "primaryContainer"});
    apply(out.m3onPrimaryContainer,      {"m3onPrimaryContainer", "on_primary_container", "onPrimaryContainer"});
    apply(out.m3secondary,               {"m3secondary", "secondary", "mSecondary"});
    apply(out.m3onSecondary,             {"m3onSecondary", "on_secondary", "onSecondary", "mOnSecondary"});
    apply(out.m3secondaryContainer,      {"m3secondaryContainer", "secondary_container", "secondaryContainer"});
    apply(out.m3onSecondaryContainer,    {"m3onSecondaryContainer", "on_secondary_container", "onSecondaryContainer"});
    apply(out.m3surface,                 {"m3surface", "surface", "mSurface"});
    apply(out.m3background,              {"m3background", "background", "surface", "mSurface"});
    apply(out.m3onSurface,               {"m3onSurface", "on_surface", "onSurface", "mOnSurface"});
    apply(out.m3onBackground,            {"m3onBackground", "on_background", "onBackground", "on_surface", "mOnSurface"});
    apply(out.m3surfaceContainerLow,     {"m3surfaceContainerLow", "surface_container_low", "surfaceContainerLow"});
    apply(out.m3surfaceContainer,        {"m3surfaceContainer", "surface_container", "surfaceContainer", "surface_variant", "mSurfaceVariant"});
    apply(out.m3surfaceContainerHigh,    {"m3surfaceContainerHigh", "surface_container_high", "surfaceContainerHigh"});
    apply(out.m3surfaceContainerHighest, {"m3surfaceContainerHighest", "surface_container_highest", "surfaceContainerHighest"});
    apply(out.m3surfaceVariant,          {"m3surfaceVariant", "surface_variant", "surfaceVariant", "mSurfaceVariant"});
    apply(out.m3onSurfaceVariant,        {"m3onSurfaceVariant", "on_surface_variant", "onSurfaceVariant", "mOnSurfaceVariant"});
    apply(out.m3inverseSurface,          {"m3inverseSurface", "inverse_surface", "inverseSurface"});
    apply(out.m3inverseOnSurface,        {"m3inverseOnSurface", "inverse_on_surface", "inverseOnSurface"});
    apply(out.m3outline,                 {"m3outline", "outline", "mOutline"});
    apply(out.m3outlineVariant,          {"m3outlineVariant", "outline_variant", "outlineVariant", "mOutline"});
    apply(out.m3shadow,                  {"m3shadow", "shadow", "mShadow"});

    // Derive missing container/inverse tones gracefully (especially for Noctalia palettes that omit some M3 tokens)
    if (!pickJsonColor(j, {"m3surfaceContainerLow", "surface_container_low", "surfaceContainerLow"})) {
        out.m3surfaceContainerLow = color_utils::mix(out.m3surfaceContainer, out.m3surface, 0.55);
    }
    if (!pickJsonColor(j, {"m3surfaceContainerHigh", "surface_container_high", "surfaceContainerHigh"})) {
        out.m3surfaceContainerHigh = color_utils::mix(out.m3onSurface, out.m3surfaceContainer, 0.08);
    }
    if (!pickJsonColor(j, {"m3inverseSurface", "inverse_surface", "inverseSurface"})) {
        out.m3inverseSurface = out.m3onSurface;
    }
    if (!pickJsonColor(j, {"m3inverseOnSurface", "inverse_on_surface", "inverseOnSurface"})) {
        out.m3inverseOnSurface = out.m3surface;
    }
    if (!pickJsonColor(j, {"m3onPrimary", "on_primary", "onPrimary", "mOnPrimary"})) {
        out.m3onPrimary = color_utils::bestOnColor(out.m3primary);
    }
    if (!pickJsonColor(j, {"m3onSecondary", "on_secondary", "onSecondary", "mOnSecondary"})) {
        out.m3onSecondary = color_utils::bestOnColor(out.m3secondary);
    }
    if (!pickJsonColor(j, {"m3secondaryContainer", "secondary_container", "secondaryContainer"})) {
        out.m3secondaryContainer = color_utils::mix(out.m3secondary, out.m3surfaceContainer, 0.35);
    }
    if (!pickJsonColor(j, {"m3onSecondaryContainer", "on_secondary_container", "onSecondaryContainer"})) {
        out.m3onSecondaryContainer = color_utils::bestOnColor(out.m3secondaryContainer);
    }

    return any;
}

bool ThemeManager::parseMatugenQml(const std::string& qmlText, M3Colors& out) {
    static const std::regex propRe(R"(property\s+color\s+(m3[A-Za-z0-9_]+)\s*:\s*["'](#[0-9a-fA-F]{6,8})["'])");
    nlohmann::json j = nlohmann::json::object();
    auto begin = std::sregex_iterator(qmlText.begin(), qmlText.end(), propRe);
    auto end = std::sregex_iterator();
    for (auto it = begin; it != end; ++it) {
        j[(*it)[1].str()] = (*it)[2].str();
    }
    if (j.empty()) return false;
    return parsePaletteJson(j, out);
}

bool ThemeManager::parseCaelestiaOutput(
    const std::string& output,
    const std::string& accentProfile,
    M3Colors& out
) {
    if (output.empty()) return false;
    static const std::regex ansiRe(R"(\x1b\[[0-9;]*m)");
    static const std::regex colorLineRe(R"(^([A-Za-z0-9_]+):\s*.*?([0-9a-fA-F]{6})$)");

    std::unordered_map<std::string, Color> palette;
    std::string mode;

    std::istringstream iss(output);
    std::string rawLine;
    while (std::getline(iss, rawLine)) {
        std::string line = std::regex_replace(rawLine, ansiRe, "");
        auto first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) continue;
        auto last = line.find_last_not_of(" \t\r\n");
        line = line.substr(first, last - first + 1);

        if (line.rfind("Mode:", 0) == 0) {
            mode = line.substr(5);
            auto mf = mode.find_first_not_of(" \t");
            if (mf != std::string::npos) {
                mode = mode.substr(mf);
                std::transform(mode.begin(), mode.end(), mode.begin(), [](unsigned char ch) {
                    return static_cast<char>(std::tolower(ch));
                });
            }
            continue;
        }

        std::smatch m;
        if (std::regex_match(line, m, colorLineRe)) {
            if (auto c = Color::fromHex("#" + m[2].str())) {
                palette[m[1].str()] = *c;
            }
        }
    }

    if (palette.empty()) return false;

    const M3Colors def = M3Colors::defaultDark();
    out = def;

    if (accentProfile == "vibrant") {
        Color primary = pickMapColor(palette, {"blue", "klink", "term12", "primary"}).value_or(def.m3primary);
        Color secondary = pickMapColor(palette, {"mauve", "lavender", "term13", "secondary"}).value_or(def.m3secondary);
        auto tertiary = pickMapColor(palette, {"pink", "rosewater", "term11", "tertiary"});
        Color primaryContainer = pickMapColor(palette, {"sapphire", "klinkSelection", "primaryContainer"}).value_or(def.m3primaryContainer);
        Color secondaryContainer = pickMapColor(palette, {"surface2", "secondaryContainer"}).value_or(def.m3secondaryContainer);

        out.m3primary = primary;
        out.m3onPrimary = color_utils::bestOnColor(primary);
        out.m3primaryContainer = primaryContainer;
        out.m3onPrimaryContainer = color_utils::bestOnColor(primaryContainer);
        out.m3secondary = secondary;
        out.m3onSecondary = color_utils::bestOnColor(secondary);
        out.m3secondaryContainer = tertiary
            ? color_utils::mix(secondaryContainer, *tertiary, 0.7)
            : secondaryContainer;
        out.m3onSecondaryContainer = color_utils::bestOnColor(out.m3secondaryContainer);
        out.m3surfaceVariant = pickMapColor(palette, {"surface1", "surfaceVariant"}).value_or(def.m3surfaceVariant);
        out.m3outline = pickMapColor(palette, {"overlay2", "outline"}).value_or(def.m3outline);
        out.m3outlineVariant = pickMapColor(palette, {"overlay0", "outlineVariant"}).value_or(def.m3outlineVariant);
    } else {
        auto setIf = [&](Color& dst, const char* key) {
            if (auto it = palette.find(key); it != palette.end()) dst = it->second;
        };
        setIf(out.m3primary, "primary");
        setIf(out.m3onPrimary, "onPrimary");
        setIf(out.m3primaryContainer, "primaryContainer");
        setIf(out.m3onPrimaryContainer, "onPrimaryContainer");
        setIf(out.m3secondary, "secondary");
        setIf(out.m3onSecondary, "onSecondary");
        setIf(out.m3secondaryContainer, "secondaryContainer");
        setIf(out.m3onSecondaryContainer, "onSecondaryContainer");
        setIf(out.m3surfaceVariant, "surfaceVariant");
        setIf(out.m3outline, "outline");
        setIf(out.m3outlineVariant, "outlineVariant");
    }

    auto setBase = [&](Color& dst, const char* key) {
        if (auto it = palette.find(key); it != palette.end()) dst = it->second;
    };
    setBase(out.m3background, "background");
    setBase(out.m3onBackground, "onBackground");
    setBase(out.m3surface, "surface");
    setBase(out.m3surfaceContainerLow, "surfaceContainerLow");
    setBase(out.m3surfaceContainer, "surfaceContainer");
    setBase(out.m3surfaceContainerHigh, "surfaceContainerHigh");
    setBase(out.m3surfaceContainerHighest, "surfaceContainerHighest");
    setBase(out.m3onSurface, "onSurface");
    setBase(out.m3onSurfaceVariant, "onSurfaceVariant");
    setBase(out.m3inverseSurface, "inverseSurface");
    setBase(out.m3inverseOnSurface, "inverseOnSurface");
    setBase(out.m3shadow, "shadow");

    if (mode == "light") out.darkmode = false;
    else if (mode == "dark") out.darkmode = true;
    return true;
}

std::string ThemeManager::resolveMatugenPath(const Config& config) const {
    if (!config.appearance.matugen.colorsPath.empty()) {
        return ConfigManager::expandPath(config.appearance.matugen.colorsPath);
    }
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    std::string base = (xdg && *xdg)
        ? std::string(xdg)
        : ((home && *home) ? (std::string(home) + "/.config") : std::string("."));

    std::array<std::string, 3> candidates = {
        base + "/hypr-overview/colors.json",
        base + "/quickshell/overview/common/Appearance.colors.qml",
        base + "/hypr-overview/Appearance.colors.qml"
    };
    for (const auto& p : candidates) {
        if (fs::exists(p)) return p;
    }
    return candidates[0];
}

bool ThemeManager::loadMatugenFile(const std::string& path) {
    if (path.empty() || !fs::exists(path)) {
        matugenLoaded_ = false;
        return false;
    }
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        matugenLoaded_ = false;
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string text = ss.str();

    M3Colors parsed;
    bool ok = false;
    try {
        auto j = nlohmann::json::parse(text);
        ok = parsePaletteJson(j, parsed);
    } catch (...) {
        ok = parseMatugenQml(text, parsed);
    }

    if (ok) {
        matugenM3_ = parsed;
        matugenLoaded_ = true;
    }
    return ok;
}

bool ThemeManager::refreshCaelestia(const Config& config) {
    FILE* pipe = ::popen("caelestia scheme get 2>/dev/null", "r");
    if (!pipe) return false;

    std::string out;
    char buf[1024];
    while (size_t n = std::fread(buf, 1, sizeof(buf), pipe)) {
        out.append(buf, n);
    }
    ::pclose(pipe);

    std::string key = config.appearance.caelestia.accentProfile + "\n" + out;
    if (key == lastCaelestiaPayload_) {
        return false;
    }
    lastCaelestiaPayload_ = key;

    M3Colors parsed;
    if (parseCaelestiaOutput(out, config.appearance.caelestia.accentProfile, parsed)) {
        caelestiaM3_ = parsed;
        caelestiaLoaded_ = true;
        recomputeActive(config);
        return true;
    }
    caelestiaLoaded_ = false;
    return false;
}

void ThemeManager::applyConfig(const Config& config) {
    if (config.appearance.colorSource == "matugen") {
        std::string path = resolveMatugenPath(config);
        loadMatugenFile(path);
        setupMatugenWatch(path);
    } else {
        closeWatch();
    }

    if (config.appearance.colorSource == "caelestia") {
        lastCaelestiaPayload_.clear();
        refreshCaelestia(config);
    }

    recomputeActive(config);
}

bool ThemeManager::applyExternalPalette(const nlohmann::json& paletteJson) {
    M3Colors parsed;
    if (!parsePaletteJson(paletteJson, parsed)) {
        return false;
    }
    externalM3_ = parsed;
    externalLoaded_ = true;
    activeM3_ = externalM3_;
    derived_ = DerivedColors::fromM3(activeM3_);
    return true;
}

bool ThemeManager::tick(uint64_t nowMs, const Config& config) {
    if (config.appearance.colorSource != "caelestia" || !config.appearance.caelestia.autoRefresh) {
        return false;
    }
    uint64_t interval = static_cast<uint64_t>(std::max(500, config.appearance.caelestia.refreshInterval));
    if (lastCaelestiaPollMs_ != 0 && (nowMs - lastCaelestiaPollMs_) < interval) {
        return false;
    }
    lastCaelestiaPollMs_ = nowMs;
    return refreshCaelestia(config);
}

void ThemeManager::recomputeActive(const Config& config) {
    const std::string& src = config.appearance.colorSource;
    if (src == "noctalia" && externalLoaded_) {
        activeM3_ = externalM3_;
    } else if (src == "matugen" && matugenLoaded_) {
        activeM3_ = matugenM3_;
    } else if (src == "caelestia" && caelestiaLoaded_) {
        activeM3_ = caelestiaM3_;
    } else if (externalLoaded_ && src == "default") {
        // When driven by Noctalia plugin, keep live Noctalia palette active unless user pinned another source
        activeM3_ = externalM3_;
    } else {
        activeM3_ = defaultM3_;
    }
    derived_ = DerivedColors::fromM3(activeM3_);
}

void ThemeManager::setupMatugenWatch(const std::string& path) {
    if (path == watchedFilePath_ && inotifyFd_ >= 0) return;
    closeWatch();
    watchedFilePath_ = path;
    if (path.empty()) return;

    fs::path p(path);
    fs::path dir = p.parent_path();
    watchedFileName_ = p.filename().string();
    if (dir.empty() || !fs::exists(dir)) return;

    inotifyFd_ = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (inotifyFd_ < 0) return;

    watchWd_ = inotify_add_watch(
        inotifyFd_,
        dir.c_str(),
        IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_MODIFY
    );
    if (watchWd_ < 0) {
        closeWatch();
    }
}

void ThemeManager::closeWatch() {
    if (inotifyFd_ >= 0) {
        if (watchWd_ >= 0) {
            inotify_rm_watch(inotifyFd_, watchWd_);
            watchWd_ = -1;
        }
        ::close(inotifyFd_);
        inotifyFd_ = -1;
    }
}

bool ThemeManager::processWatchEvents(const Config& config) {
    if (inotifyFd_ < 0) return false;
    alignas(struct inotify_event) char buf[4096];
    bool changed = false;
    while (true) {
        ssize_t len = ::read(inotifyFd_, buf, sizeof(buf));
        if (len <= 0) break;
        ssize_t offset = 0;
        while (offset < len) {
            const auto* ev = reinterpret_cast<const struct inotify_event*>(buf + offset);
            if (ev->len > 0 && watchedFileName_ == ev->name) {
                changed = true;
            }
            offset += static_cast<ssize_t>(sizeof(struct inotify_event) + ev->len);
        }
    }
    if (changed) {
        loadMatugenFile(watchedFilePath_);
        recomputeActive(config);
    }
    return changed;
}

} // namespace ho
