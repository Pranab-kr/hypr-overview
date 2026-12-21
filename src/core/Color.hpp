#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace ho {

struct Color {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    double a = 1.0;

    static Color fromRgba(double r, double g, double b, double a = 1.0);
    static Color fromHsva(double h, double s, double v, double a = 1.0);
    static Color fromHsla(double h, double s, double l, double a = 1.0);
    static std::optional<Color> fromHex(std::string_view hex);
    static Color fromHexOr(std::string_view hex, const Color& fallback);

    std::string toHex(bool includeAlpha = false) const;

    void toHsv(double& h, double& s, double& v) const;
    void toHsl(double& h, double& s, double& l) const;

    bool operator==(const Color& other) const;
    bool operator!=(const Color& other) const { return !(*this == other); }
};

namespace color_utils {

// Exact equivalents of common/functions/ColorUtils.qml
Color mix(const Color& color1, const Color& color2, double percentage = 0.5);
Color transparentize(const Color& color, double percentage = 1.0);
Color applyAlpha(const Color& color, double alpha);
Color colorWithHueOf(const Color& color1, const Color& color2);
Color colorWithSaturationOf(const Color& color1, const Color& color2);
Color colorWithLightness(const Color& color, double lightness);
Color colorWithLightnessOf(const Color& color1, const Color& color2);
Color adaptToAccent(const Color& color1, const Color& color2);

// Material 3 contrast helpers from Appearance.qml
double relativeLuminance(const Color& color);
Color bestOnColor(const Color& background);

} // namespace color_utils

} // namespace ho
