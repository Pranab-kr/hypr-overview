#pragma once

#include "core/Color.hpp"
#include "core/Config.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>

namespace ho {

struct M3Colors {
    bool darkmode = true;
    Color m3primary;
    Color m3onPrimary;
    Color m3primaryContainer;
    Color m3onPrimaryContainer;
    Color m3secondary;
    Color m3onSecondary;
    Color m3secondaryContainer;
    Color m3onSecondaryContainer;
    Color m3background;
    Color m3onBackground;
    Color m3surface;
    Color m3surfaceContainerLow;
    Color m3surfaceContainer;
    Color m3surfaceContainerHigh;
    Color m3surfaceContainerHighest;
    Color m3onSurface;
    Color m3surfaceVariant;
    Color m3onSurfaceVariant;
    Color m3inverseSurface;
    Color m3inverseOnSurface;
    Color m3outline;
    Color m3outlineVariant;
    Color m3shadow;

    static M3Colors defaultDark();
};

struct DerivedColors {
    Color colSubtext;
    Color colLayer0;
    Color colOnLayer0;
    Color colLayer0Border;
    Color colLayer1;
    Color colOnLayer1;
    Color colOnLayer1Inactive;
    Color colLayer1Hover;
    Color colLayer1Active;
    Color colLayer2;
    Color colLayer2Border;
    Color colOnLayer2;
    Color colLayer2Hover;
    Color colLayer2Active;
    Color colPrimary;
    Color colOnPrimary;
    Color colSecondary;
    Color colSecondaryContainer;
    Color colOnSecondaryContainer;
    Color colTooltip;
    Color colOnTooltip;
    Color colShadow;
    Color colOutline;

    static DerivedColors fromM3(const M3Colors& m3);
};

class ThemeManager {
public:
    ThemeManager();
    ~ThemeManager();

    ThemeManager(const ThemeManager&) = delete;
    ThemeManager& operator=(const ThemeManager&) = delete;

    void applyConfig(const Config& config);

    // Push a live Material 3 / Noctalia color palette (from Noctalia v5/v4 plugin IPC).
    // Accepts both Material camelCase (m3primary, surfaceContainer) and Noctalia snake_case
    // (primary, surface_container, on_surface, outline_variant, darkmode, etc.).
    bool applyExternalPalette(const nlohmann::json& paletteJson);

    // Parse a Matugen colors file (either JSON or legacy Appearance.colors.qml).
    bool loadMatugenFile(const std::string& path);

    // Poll Caelestia scheme if configured and interval elapsed.
    bool tick(uint64_t nowMs, const Config& config);

    // Watch fd for Matugen colors file hot-reload.
    int watchFd() const { return inotifyFd_; }
    bool processWatchEvents(const Config& config);

    const M3Colors& m3() const { return activeM3_; }
    const DerivedColors& colors() const { return derived_; }

    // Exposed for unit testing Caelestia parsing without spawning a subprocess.
    static bool parseCaelestiaOutput(
        const std::string& output,
        const std::string& accentProfile,
        M3Colors& outColors
    );

    static bool parseMatugenQml(const std::string& qmlText, M3Colors& outColors);
    static bool parsePaletteJson(const nlohmann::json& j, M3Colors& outColors);

private:
    void recomputeActive(const Config& config);
    bool refreshCaelestia(const Config& config);
    std::string resolveMatugenPath(const Config& config) const;
    void setupMatugenWatch(const std::string& path);
    void closeWatch();

    M3Colors defaultM3_;
    M3Colors matugenM3_;
    M3Colors caelestiaM3_;
    M3Colors externalM3_;
    M3Colors activeM3_;
    DerivedColors derived_;

    bool matugenLoaded_ = false;
    bool caelestiaLoaded_ = false;
    bool externalLoaded_ = false;
    std::string lastCaelestiaPayload_;
    uint64_t lastCaelestiaPollMs_ = 0;

    int inotifyFd_ = -1;
    int watchWd_ = -1;
    std::string watchedFilePath_;
    std::string watchedFileName_;
};

} // namespace ho
