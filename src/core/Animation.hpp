#pragma once

#include <cstdint>

namespace ho {

struct CubicBezier {
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 1.0;
    double y2 = 1.0;

    // Evaluates y(t) for normalized progress x in [0, 1].
    // Supports overshoot curves (y1 > 1.0 or y2 < 0.0) like M3 expressiveDefaultSpatial.
    double evaluate(double x) const;

    // Exact Material 3 curves from quickshell-overview Appearance.qml
    static constexpr CubicBezier expressiveDefaultSpatial() { return {0.38, 1.21, 0.22, 1.00}; }
    static constexpr CubicBezier expressiveEffects()        { return {0.34, 0.80, 0.34, 1.00}; }
    static constexpr CubicBezier emphasizedDecel()          { return {0.05, 0.70, 0.10, 1.00}; }
};

class AnimatedDouble {
public:
    AnimatedDouble() = default;
    explicit AnimatedDouble(double initial);

    void snap(double value);
    void animateTo(double target, int durationMs, CubicBezier curve, uint64_t nowMs);
    bool tick(uint64_t nowMs);

    double value() const { return current_; }
    double target() const { return target_; }
    bool active() const { return active_; }

private:
    double start_ = 0.0;
    double current_ = 0.0;
    double target_ = 0.0;
    uint64_t startTimeMs_ = 0;
    int durationMs_ = 0;
    CubicBezier curve_{};
    bool active_ = false;
    bool initialized_ = false;
};

uint64_t monotonicNowMs();

} // namespace ho
