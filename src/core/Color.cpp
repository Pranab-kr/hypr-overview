#include "core/Color.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ho {

namespace {

double clamp01(double v) {
    return std::clamp(v, 0.0, 1.0);
}

int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

std::optional<int> hexByte(std::string_view sv, size_t offset) {
    if (offset + 1 >= sv.size()) return std::nullopt;
    int hi = hexNibble(sv[offset]);
    int lo = hexNibble(sv[offset + 1]);
    if (hi < 0 || lo < 0) return std::nullopt;
    return (hi << 4) | lo;
}

} // namespace

Color Color::fromRgba(double r, double g, double b, double a) {
    return {clamp01(r), clamp01(g), clamp01(b), clamp01(a)};
}

Color Color::fromHsva(double h, double s, double v, double a) {
    h = std::fmod(h, 1.0);
    if (h < 0.0) h += 1.0;
    s = clamp01(s);
    v = clamp01(v);

    double c = v * s;
    double x = c * (1.0 - std::fabs(std::fmod(h * 6.0, 2.0) - 1.0));
    double m = v - c;

    double r = 0, g = 0, b = 0;
    int sector = static_cast<int>(std::floor(h * 6.0)) % 6;
    switch (sector) {
        case 0: r = c; g = x; b = 0; break;
        case 1: r = x; g = c; b = 0; break;
        case 2: r = 0; g = c; b = x; break;
        case 3: r = 0; g = x; b = c; break;
        case 4: r = x; g = 0; b = c; break;
        default: r = c; g = 0; b = x; break;
    }
    return fromRgba(r + m, g + m, b + m, a);
}

Color Color::fromHsla(double h, double s, double l, double a) {
    h = std::fmod(h, 1.0);
    if (h < 0.0) h += 1.0;
    s = clamp01(s);
    l = clamp01(l);

    double c = (1.0 - std::fabs(2.0 * l - 1.0)) * s;
    double x = c * (1.0 - std::fabs(std::fmod(h * 6.0, 2.0) - 1.0));
    double m = l - c * 0.5;

    double r = 0, g = 0, b = 0;
    int sector = static_cast<int>(std::floor(h * 6.0)) % 6;
    switch (sector) {
        case 0: r = c; g = x; b = 0; break;
        case 1: r = x; g = c; b = 0; break;
        case 2: r = 0; g = c; b = x; break;
        case 3: r = 0; g = x; b = c; break;
        case 4: r = x; g = 0; b = c; break;
        default: r = c; g = 0; b = x; break;
    }
    return fromRgba(r + m, g + m, b + m, a);
}

std::optional<Color> Color::fromHex(std::string_view hex) {
    while (!hex.empty() && (hex.front() == ' ' || hex.front() == '\t')) hex.remove_prefix(1);
    while (!hex.empty() && (hex.back() == ' ' || hex.back() == '\t')) hex.remove_suffix(1);
    if (hex == "transparent") {
        return Color{0.0, 0.0, 0.0, 0.0};
    }
    if (!hex.empty() && hex.front() == '#') {
        hex.remove_prefix(1);
    }
    if (hex.size() == 6) {
        auto r = hexByte(hex, 0);
        auto g = hexByte(hex, 2);
        auto b = hexByte(hex, 4);
        if (!r || !g || !b) return std::nullopt;
        return fromRgba(*r / 255.0, *g / 255.0, *b / 255.0, 1.0);
    }
    if (hex.size() == 8) {
        // CSS/Web #RRGGBBAA format
        auto r = hexByte(hex, 0);
        auto g = hexByte(hex, 2);
        auto b = hexByte(hex, 4);
        auto a = hexByte(hex, 6);
        if (!r || !g || !b || !a) return std::nullopt;
        return fromRgba(*r / 255.0, *g / 255.0, *b / 255.0, *a / 255.0);
    }
    if (hex.size() == 3) {
        int r = hexNibble(hex[0]);
        int g = hexNibble(hex[1]);
        int b = hexNibble(hex[2]);
        if (r < 0 || g < 0 || b < 0) return std::nullopt;
        return fromRgba((r * 17) / 255.0, (g * 17) / 255.0, (b * 17) / 255.0, 1.0);
    }
    return std::nullopt;
}

Color Color::fromHexOr(std::string_view hex, const Color& fallback) {
    return fromHex(hex).value_or(fallback);
}

std::string Color::toHex(bool includeAlpha) const {
    auto toByte = [](double v) -> unsigned {
        return static_cast<unsigned>(std::lround(clamp01(v) * 255.0));
    };
    char buf[16];
    if (includeAlpha) {
        std::snprintf(buf, sizeof(buf), "#%02X%02X%02X%02X", toByte(r), toByte(g), toByte(b), toByte(a));
    } else {
        std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", toByte(r), toByte(g), toByte(b));
    }
    return buf;
}

void Color::toHsv(double& h, double& s, double& v) const {
    double maxC = std::max({r, g, b});
    double minC = std::min({r, g, b});
    double delta = maxC - minC;
    v = maxC;
    s = (maxC > 1e-9) ? (delta / maxC) : 0.0;
    if (delta < 1e-9) {
        h = 0.0;
    } else if (maxC == r) {
        h = std::fmod((g - b) / delta, 6.0) / 6.0;
    } else if (maxC == g) {
        h = (((b - r) / delta) + 2.0) / 6.0;
    } else {
        h = (((r - g) / delta) + 4.0) / 6.0;
    }
    if (h < 0.0) h += 1.0;
}

void Color::toHsl(double& h, double& s, double& l) const {
    double maxC = std::max({r, g, b});
    double minC = std::min({r, g, b});
    double delta = maxC - minC;
    l = 0.5 * (maxC + minC);
    if (delta < 1e-9) {
        h = 0.0;
        s = 0.0;
    } else {
        s = delta / (1.0 - std::fabs(2.0 * l - 1.0));
        if (maxC == r) {
            h = std::fmod((g - b) / delta, 6.0) / 6.0;
        } else if (maxC == g) {
            h = (((b - r) / delta) + 2.0) / 6.0;
        } else {
            h = (((r - g) / delta) + 4.0) / 6.0;
        }
        if (h < 0.0) h += 1.0;
    }
}

bool Color::operator==(const Color& other) const {
    constexpr double eps = 1e-6;
    return std::fabs(r - other.r) < eps &&
           std::fabs(g - other.g) < eps &&
           std::fabs(b - other.b) < eps &&
           std::fabs(a - other.a) < eps;
}

namespace color_utils {

Color mix(const Color& c1, const Color& c2, double percentage) {
    double p = clamp01(percentage);
    double inv = 1.0 - p;
    return Color::fromRgba(
        p * c1.r + inv * c2.r,
        p * c1.g + inv * c2.g,
        p * c1.b + inv * c2.b,
        p * c1.a + inv * c2.a
    );
}

Color transparentize(const Color& c, double percentage) {
    return Color::fromRgba(c.r, c.g, c.b, c.a * (1.0 - percentage));
}

Color applyAlpha(const Color& c, double alpha) {
    return Color::fromRgba(c.r, c.g, c.b, clamp01(alpha));
}

Color colorWithHueOf(const Color& c1, const Color& c2) {
    double h1, s1, v1, h2, s2, v2;
    c1.toHsv(h1, s1, v1);
    c2.toHsv(h2, s2, v2);
    return Color::fromHsva(h2, s1, v1, c1.a);
}

Color colorWithSaturationOf(const Color& c1, const Color& c2) {
    double h1, s1, v1, h2, s2, v2;
    c1.toHsv(h1, s1, v1);
    c2.toHsv(h2, s2, v2);
    return Color::fromHsva(h1, s2, v1, c1.a);
}

Color colorWithLightness(const Color& c, double lightness) {
    double h, s, l;
    c.toHsl(h, s, l);
    return Color::fromHsla(h, s, lightness, c.a);
}

Color colorWithLightnessOf(const Color& c1, const Color& c2) {
    double h2, s2, l2;
    c2.toHsl(h2, s2, l2);
    return colorWithLightness(c1, l2);
}

Color adaptToAccent(const Color& c1, const Color& c2) {
    double h1, s1, l1, h2, s2, l2;
    c1.toHsl(h1, s1, l1);
    c2.toHsl(h2, s2, l2);
    return Color::fromHsla(h2, s2, l1, c1.a);
}

double relativeLuminance(const Color& c) {
    auto channel = [](double v) {
        return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b);
}

Color bestOnColor(const Color& background) {
    return relativeLuminance(background) > 0.5
        ? Color::fromHexOr("#121212", Color{})
        : Color::fromHexOr("#F5F5F5", Color{1, 1, 1, 1});
}

} // namespace color_utils

} // namespace ho
