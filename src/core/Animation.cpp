#include "core/Animation.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace ho {

namespace {

inline double sampleCurve(double a, double b, double c, double t) {
    return ((a * t + b) * t + c) * t;
}

inline double sampleDerivative(double a, double b, double c, double t) {
    return (3.0 * a * t + 2.0 * b) * t + c;
}

} // namespace

double CubicBezier::evaluate(double x) const {
    if (x <= 0.0) return 0.0;
    if (x >= 1.0) return 1.0;

    // Polynomial coefficients for B_x(t) = ((ax*t + bx)*t + cx)*t
    double cx = 3.0 * x1;
    double bx = 3.0 * (x2 - x1) - cx;
    double ax = 1.0 - cx - bx;

    double cy = 3.0 * y1;
    double by = 3.0 * (y2 - y1) - cy;
    double ay = 1.0 - cy - by;

    // Solve B_x(t) = x using Newton-Raphson with bisection fallback
    double t = x;
    constexpr double eps = 1e-6;
    for (int i = 0; i < 8; ++i) {
        double err = sampleCurve(ax, bx, cx, t) - x;
        if (std::fabs(err) < eps) {
            return sampleCurve(ay, by, cy, t);
        }
        double d = sampleDerivative(ax, bx, cx, t);
        if (std::fabs(d) < 1e-6) break;
        double next = t - err / d;
        if (next < 0.0 || next > 1.0) break;
        t = next;
    }

    // Bisection fallback guarantees convergence for any monotonic x curve
    double lo = 0.0;
    double hi = 1.0;
    t = x;
    for (int i = 0; i < 20; ++i) {
        double val = sampleCurve(ax, bx, cx, t);
        if (std::fabs(val - x) < eps) break;
        if (val < x) {
            lo = t;
        } else {
            hi = t;
        }
        t = 0.5 * (lo + hi);
    }

    return sampleCurve(ay, by, cy, t);
}

AnimatedDouble::AnimatedDouble(double initial)
    : start_(initial), current_(initial), target_(initial), initialized_(true) {}

void AnimatedDouble::snap(double value) {
    start_ = value;
    current_ = value;
    target_ = value;
    active_ = false;
    initialized_ = true;
}

void AnimatedDouble::animateTo(double target, int durationMs, CubicBezier curve, uint64_t nowMs) {
    if (!initialized_) {
        snap(target);
        return;
    }
    if (std::fabs(target - target_) < 1e-4 && (active_ || std::fabs(target - current_) < 1e-4)) {
        return;
    }
    if (durationMs <= 0 || std::fabs(target - current_) < 1e-4) {
        snap(target);
        return;
    }
    start_ = current_;
    target_ = target;
    startTimeMs_ = nowMs;
    durationMs_ = durationMs;
    curve_ = curve;
    active_ = true;
}

bool AnimatedDouble::tick(uint64_t nowMs) {
    if (!active_) return false;
    if (nowMs <= startTimeMs_) {
        current_ = start_;
        return true;
    }
    uint64_t elapsed = nowMs - startTimeMs_;
    if (elapsed >= static_cast<uint64_t>(durationMs_)) {
        current_ = target_;
        active_ = false;
        return true;
    }
    double progress = static_cast<double>(elapsed) / static_cast<double>(durationMs_);
    double eased = curve_.evaluate(progress);
    current_ = start_ + (target_ - start_) * eased;
    return true;
}

uint64_t monotonicNowMs() {
    using namespace std::chrono;
    return static_cast<uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count()
    );
}

} // namespace ho
