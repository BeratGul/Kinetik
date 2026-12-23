#include "core/keyframes.h"

#include <algorithm>
#include <cmath>

namespace kinetik {

void KeyframedParam::Sort() {
    std::sort(keys.begin(), keys.end(), [](const Keyframe& a, const Keyframe& b) {
        return a.time < b.time;
    });
}

int KeyframedParam::FindKeyIndex(TickTime t, TickTime tolerance) const {
    for (size_t i = 0; i < keys.size(); ++i) {
        if (std::llabs(keys[i].time - t) <= tolerance) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void KeyframedParam::AddOrSetKey(TickTime t, double value, InterpType interp) {
    animated = true;
    const int idx = FindKeyIndex(t);
    if (idx >= 0) {
        keys[idx].time = t;
        keys[idx].value = value;
        if (interp != InterpType::Linear || keys[idx].interp == InterpType::Linear) {
            keys[idx].interp = interp;
        }
        return;
    }
    Keyframe kf;
    kf.time = t;
    kf.value = value;
    kf.interp = interp;
    kf.visualPreset = (interp == InterpType::Bezier) ? TemporalPreset::Bezier
                      : (interp == InterpType::Hold ? TemporalPreset::Hold : TemporalPreset::Linear);
    keys.push_back(kf);
    Sort();
}

void KeyframedParam::AddOrSetKey(const Keyframe& kf) {
    animated = true;
    const int idx = FindKeyIndex(kf.time);
    if (idx >= 0) {
        keys[idx] = kf;
        return;
    }
    keys.push_back(kf);
    Sort();
}

bool KeyframedParam::RemoveKeyAt(TickTime t, TickTime tolerance) {
    const int idx = FindKeyIndex(t, tolerance);
    if (idx < 0) return false;
    keys.erase(keys.begin() + idx);
    if (keys.empty()) animated = false;
    return true;
}

TickTime KeyframedParam::PrevKeyTime(TickTime t) const {
    TickTime best = -1;
    for (const auto& k : keys) {
        if (k.time < t - 1000) best = k.time;
    }
    return best;
}

TickTime KeyframedParam::NextKeyTime(TickTime t) const {
    for (const auto& k : keys) {
        if (k.time > t + 1000) return k.time;
    }
    return -1;
}

void KeyframedParam::ApplyTemporalPreset(int idx, TemporalPreset preset) {
    if (idx < 0 || idx >= static_cast<int>(keys.size())) return;
    Keyframe& k = keys[idx];
    k.visualPreset = preset;
    switch (preset) {
    case TemporalPreset::Linear:
        k.interp = InterpType::Linear;
        k.inVelocity = 0.0;
        k.outVelocity = 0.0;
        k.inInfluence = 0.33;
        k.outInfluence = 0.33;
        break;
    case TemporalPreset::Hold:
        k.interp = InterpType::Hold;
        break;
    case TemporalPreset::Bezier:
        k.interp = InterpType::Bezier;
        break;
    case TemporalPreset::AutoBezier:
    case TemporalPreset::ContinuousBezier: {
        k.interp = InterpType::Bezier;
        double slope = 0.0;
        if (keys.size() >= 2) {
            if (idx > 0 && idx + 1 < static_cast<int>(keys.size())) {
                const double dtSec = TicksToSeconds(keys[idx + 1].time - keys[idx - 1].time);
                if (dtSec > 1e-6) slope = (keys[idx + 1].value - keys[idx - 1].value) / dtSec;
            } else if (idx == 0) {
                const double dtSec = TicksToSeconds(keys[1].time - keys[0].time);
                if (dtSec > 1e-6) slope = (keys[1].value - keys[0].value) / dtSec;
            } else {
                const double dtSec = TicksToSeconds(keys[idx].time - keys[idx - 1].time);
                if (dtSec > 1e-6) slope = (keys[idx].value - keys[idx - 1].value) / dtSec;
            }
        }
        k.inVelocity = slope;
        k.outVelocity = slope;
        k.inInfluence = 0.33;
        k.outInfluence = 0.33;
        break;
    }
    case TemporalPreset::EaseIn:
        k.interp = InterpType::Bezier;
        k.inVelocity = 0.0;
        k.inInfluence = 0.68;
        break;
    case TemporalPreset::EaseOut:
        k.interp = InterpType::Bezier;
        k.outVelocity = 0.0;
        k.outInfluence = 0.68;
        break;
    }
}

namespace {

double EvalCubicHermite(double u, double p0, double p1, double m0, double m1) noexcept {
    const double u2 = u * u;
    const double u3 = u2 * u;
    const double h00 = 2.0 * u3 - 3.0 * u2 + 1.0;
    const double h10 = u3 - 2.0 * u2 + u;
    const double h01 = -2.0 * u3 + 3.0 * u2;
    const double h11 = u3 - u2;
    return h00 * p0 + h10 * m0 + h01 * p1 + h11 * m1;
}

double EvalCubicHermiteDeriv(double u, double p0, double p1, double m0, double m1) noexcept {
    const double u2 = u * u;
    const double dh00 = 6.0 * u2 - 6.0 * u;
    const double dh10 = 3.0 * u2 - 4.0 * u + 1.0;
    const double dh01 = -6.0 * u2 + 6.0 * u;
    const double dh11 = 3.0 * u2 - 2.0 * u;
    return dh00 * p0 + dh10 * m0 + dh01 * p1 + dh11 * m1;
}

double SegmentParam(const Keyframe& a, const Keyframe& b, TickTime t) noexcept {
    const double dt = static_cast<double>(b.time - a.time);
    if (!(dt > 0.0)) return 0.0;
    return std::clamp(static_cast<double>(t - a.time) / dt, 0.0, 1.0);
}

void SegmentTangents(const Keyframe& a, const Keyframe& b, double* outM0, double* outM1) noexcept {
    const double dtSec = TicksToSeconds(b.time - a.time);
    const double outInf = std::clamp(a.outInfluence, 0.01, 1.0);
    const double inInf = std::clamp(b.inInfluence, 0.01, 1.0);
    // Scale velocity handle by influence / 0.333 so default 0.333 reproduces exact slope.
    *outM0 = a.outVelocity * dtSec * (outInf / 0.3333333333333333);
    *outM1 = b.inVelocity * dtSec * (inInf / 0.3333333333333333);
}

} // namespace

double KeyframedParam::Evaluate(TickTime t) const {
    if (!animated || keys.empty()) return defaultValue;
    if (t <= keys.front().time) return keys.front().value;
    if (t >= keys.back().time) return keys.back().value;

    auto it = std::upper_bound(keys.begin(), keys.end(), t, [](TickTime val, const Keyframe& k) {
        return val < k.time;
    });
    const Keyframe& b = *it;
    const Keyframe& a = *(it - 1);

    if (a.interp == InterpType::Hold) return a.value;
    const double u = SegmentParam(a, b, t);
    if (a.interp == InterpType::Linear && b.interp != InterpType::Bezier) {
        return a.value + (b.value - a.value) * u;
    }
    double m0 = 0.0;
    double m1 = 0.0;
    SegmentTangents(a, b, &m0, &m1);
    return EvalCubicHermite(u, a.value, b.value, m0, m1);
}

double KeyframedParam::EvaluateVelocity(TickTime t) const {
    if (!animated || keys.size() < 2) return 0.0;
    if (t < keys.front().time || t > keys.back().time) return 0.0;

    auto it = std::upper_bound(keys.begin(), keys.end(), t, [](TickTime val, const Keyframe& k) {
        return val < k.time;
    });
    if (it == keys.end()) --it;
    if (it == keys.begin()) ++it;
    const Keyframe& b = *it;
    const Keyframe& a = *(it - 1);

    const double dtSec = TicksToSeconds(b.time - a.time);
    if (!(dtSec > 1e-9)) return 0.0;
    if (a.interp == InterpType::Hold) return 0.0;
    if (a.interp == InterpType::Linear && b.interp != InterpType::Bezier) {
        return (b.value - a.value) / dtSec;
    }
    const double u = SegmentParam(a, b, t);
    double m0 = 0.0;
    double m1 = 0.0;
    SegmentTangents(a, b, &m0, &m1);
    return EvalCubicHermiteDeriv(u, a.value, b.value, m0, m1) / dtSec;
}

TickTime KeyframedParam::IntegrateSpeedPercent(TickTime startTick, TickTime endTick, int samplesPerSegment) const {
    if (endTick == startTick) return 0;
    const double sign = (endTick >= startTick) ? 1.0 : -1.0;
    const TickTime lo = std::min(startTick, endTick);
    const TickTime hi = std::max(startTick, endTick);

    if (!animated || keys.empty()) {
        const double rate = defaultValue * 0.01;
        return static_cast<TickTime>(std::llround(static_cast<double>(endTick - startTick) * rate));
    }

    // Collect breakpoints inside (lo, hi) so sharp holds/linear corners stay exact.
    std::vector<TickTime> pts;
    pts.push_back(lo);
    for (const auto& k : keys) {
        if (k.time > lo && k.time < hi) pts.push_back(k.time);
    }
    pts.push_back(hi);

    const int nSub = std::clamp(samplesPerSegment, 4, 256);
    double accumTicks = 0.0;
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        const TickTime a = pts[i];
        const TickTime b = pts[i + 1];
        const double span = static_cast<double>(b - a);
        const double step = span / static_cast<double>(nSub);
        // Composite trapezoidal integration over each smooth span.
        double sum = 0.5 * (Evaluate(a) * 0.01 + Evaluate(b) * 0.01);
        for (int s = 1; s < nSub; ++s) {
            const TickTime ts = a + static_cast<TickTime>(std::llround(step * static_cast<double>(s)));
            sum += Evaluate(ts) * 0.01;
        }
        accumTicks += sum * step;
    }
    return static_cast<TickTime>(std::llround(accumTicks * sign));
}

std::pair<double, double> KeyframedParam::ValueBounds() const {
    if (!animated || keys.empty()) {
        return { defaultValue - 10.0, defaultValue + 10.0 };
    }
    double mn = keys.front().value;
    double mx = keys.front().value;
    for (size_t i = 0; i + 1 < keys.size(); ++i) {
        const TickTime a = keys[i].time;
        const TickTime b = keys[i + 1].time;
        for (int s = 0; s <= 16; ++s) {
            const TickTime t = a + ((b - a) * s) / 16;
            const double v = Evaluate(t);
            mn = std::min(mn, v);
            mx = std::max(mx, v);
        }
    }
    mn = std::min(mn, keys.back().value);
    mx = std::max(mx, keys.back().value);
    if (std::fabs(mx - mn) < 1e-4) {
        mn -= 10.0;
        mx += 10.0;
    } else {
        const double pad = (mx - mn) * 0.15;
        mn -= pad;
        mx += pad;
    }
    return { mn, mx };
}

std::pair<double, double> KeyframedParam::VelocityBounds() const {
    if (!animated || keys.size() < 2) {
        return { -50.0, 50.0 };
    }
    double mn = 0.0;
    double mx = 0.0;
    for (size_t i = 0; i + 1 < keys.size(); ++i) {
        const TickTime a = keys[i].time;
        const TickTime b = keys[i + 1].time;
        for (int s = 0; s <= 16; ++s) {
            const TickTime t = a + ((b - a) * s) / 16;
            const double v = EvaluateVelocity(t);
            mn = std::min(mn, v);
            mx = std::max(mx, v);
        }
    }
    if (std::fabs(mx - mn) < 1e-4) {
        mn -= 50.0;
        mx += 50.0;
    } else {
        const double pad = (mx - mn) * 0.15;
        mn -= pad;
        mx += pad;
    }
    return { mn, mx };
}

KeyframedParam KeyframedParam::SliceFrom(TickTime offsetTick) const {
    KeyframedParam out(defaultValue);
    out.animated = animated;
    if (!animated || keys.empty()) return out;
    const double vAt = Evaluate(offsetTick);
    const double velAt = EvaluateVelocity(offsetTick);
    Keyframe first;
    first.time = 0;
    first.value = vAt;
    first.outVelocity = velAt;
    first.inVelocity = velAt;
    first.interp = InterpType::Linear;
    bool hasExact = false;
    for (const auto& k : keys) {
        if (std::llabs(k.time - offsetTick) <= 1000) {
            Keyframe c = k;
            c.time = 0;
            out.keys.push_back(c);
            hasExact = true;
        } else if (k.time > offsetTick) {
            Keyframe c = k;
            c.time -= offsetTick;
            out.keys.push_back(c);
        }
    }
    if (!hasExact && !out.keys.empty()) {
        out.keys.insert(out.keys.begin(), first);
    } else if (out.keys.empty()) {
        out.animated = false;
        out.defaultValue = vAt;
    }
    return out;
}

void KeyframedParam::TrimAfter(TickTime maxTick) {
    if (!animated || keys.empty()) return;
    const double vAt = Evaluate(maxTick);
    bool keptAfter = false;
    std::vector<Keyframe> kept;
    for (const auto& k : keys) {
        if (k.time <= maxTick + 1000) {
            kept.push_back(k);
        } else {
            keptAfter = true;
        }
    }
    if (keptAfter) {
        if (kept.empty() || std::llabs(kept.back().time - maxTick) > 1000) {
            Keyframe endKf;
            endKf.time = maxTick;
            endKf.value = vAt;
            kept.push_back(endKf);
        }
        keys = std::move(kept);
    }
}

} // namespace kinetik
