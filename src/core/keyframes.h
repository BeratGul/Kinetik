#pragma once

#include "core/time.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace kinetik {

enum class InterpType : uint8_t {
    Linear = 0,
    Bezier = 1,
    Hold = 2,
};

enum class TemporalPreset : uint8_t {
    Linear = 0,
    Bezier,
    AutoBezier,
    ContinuousBezier,
    Hold,
    EaseIn,
    EaseOut,
};

struct Keyframe {
    TickTime time = 0;
    double value = 0.0;
    InterpType interp = InterpType::Linear;
    // Bezier handles expressed in (seconds, value/second) slope-influence form.
    // influence in [0.01, 1.0] fraction of adjacent segment duration.
    double inInfluence = 0.33;
    double inVelocity = 0.0;
    double outInfluence = 0.33;
    double outVelocity = 0.0;
    TemporalPreset visualPreset = TemporalPreset::Linear;
};

struct KeyframedParam {
    double defaultValue = 0.0;
    bool animated = false;
    std::vector<Keyframe> keys; // always sorted ascending by time

    explicit KeyframedParam(double def = 0.0) : defaultValue(def) {}

    void AddOrSetKey(TickTime t, double value, InterpType interp = InterpType::Linear);
    void AddOrSetKey(const Keyframe& kf);
    bool RemoveKeyAt(TickTime t, TickTime tolerance = 1000);
    int FindKeyIndex(TickTime t, TickTime tolerance = 1000) const;
    TickTime PrevKeyTime(TickTime t) const;
    TickTime NextKeyTime(TickTime t) const;
    void ApplyTemporalPreset(int idx, TemporalPreset preset);
    void Sort();

    double Evaluate(TickTime t) const;
    double EvaluateVelocity(TickTime t) const;

    // Integrates a speed-% parameter (100.0 = 1.0x) over [startTick, endTick]
    // returning elapsed source ticks (used for Audio & Video Time Remapping).
    TickTime IntegrateSpeedPercent(TickTime startTick, TickTime endTick, int samplesPerSegment = 64) const;

    // Computes [minVal, maxVal] and [minVel, maxVel] across the curve for graph auto-fit.
    std::pair<double, double> ValueBounds() const;
    std::pair<double, double> VelocityBounds() const;

    // Splits keyframes into left [..splitTime] and right [0..(end-splitTime)] for razor cuts.
    KeyframedParam SliceFrom(TickTime offsetTick) const;
    void TrimAfter(TickTime maxTick);
};

// Prevents the Y-axis range from auto-rescaling mid-drag (eliminates runaway velocity blowup).
struct GraphDragRangeFreeze {
    bool dragging = false;
    double minY = 0.0;
    double maxY = 1.0;

    void BeginDrag(double currentMinY, double currentMaxY) noexcept {
        dragging = true;
        minY = currentMinY;
        maxY = (currentMaxY > currentMinY + 1e-9) ? currentMaxY : (currentMinY + 1.0);
    }
    void EndDrag() noexcept { dragging = false; }

    std::pair<double, double> ResolveRange(double autoMinY, double autoMaxY) const noexcept {
        if (dragging) return { minY, maxY };
        const double hi = (autoMaxY > autoMinY + 1e-9) ? autoMaxY : (autoMinY + 1.0);
        return { autoMinY, hi };
    }
};

// Locks Bezier/Velocity handles horizontally when Shift is held.
inline std::pair<double, double> ShiftPinHandleDelta(double dtSec, double dv, bool shiftHeld) noexcept {
    return shiftHeld ? std::pair<double, double>{ dtSec, 0.0 } : std::pair<double, double>{ dtSec, dv };
}

} // namespace kinetik
