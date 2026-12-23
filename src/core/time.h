#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace kinetik {

using TickTime = int64_t;

// Exact integer divisor for 24, 25, 30, 48, 50, 60, 120, 29.97, 59.94 fps and 48 kHz audio.
inline constexpr TickTime kTicksPerSecond = 254016000000LL;

struct Rational {
    int32_t num = 30;
    int32_t den = 1;

    constexpr double ToDouble() const noexcept {
        return (den != 0) ? (static_cast<double>(num) / static_cast<double>(den)) : 30.0;
    }
    constexpr bool IsValid() const noexcept { return num > 0 && den > 0; }
};

inline constexpr double TicksToSeconds(TickTime ticks) noexcept {
    return static_cast<double>(ticks) / static_cast<double>(kTicksPerSecond);
}

inline TickTime SecondsToTicks(double seconds) noexcept {
    if (!std::isfinite(seconds)) return 0;
    return static_cast<TickTime>(std::llround(seconds * static_cast<double>(kTicksPerSecond)));
}

inline constexpr TickTime FrameDurationTicks(Rational fps) noexcept {
    if (fps.num <= 0 || fps.den <= 0) return kTicksPerSecond / 30;
    return (kTicksPerSecond * static_cast<TickTime>(fps.den)) / static_cast<TickTime>(fps.num);
}

inline constexpr TickTime FrameToTicks(int64_t frame, Rational fps) noexcept {
    if (fps.num <= 0 || fps.den <= 0) return 0;
    return (frame * kTicksPerSecond * static_cast<TickTime>(fps.den)) / static_cast<TickTime>(fps.num);
}

inline int64_t TicksToFrame(TickTime ticks, Rational fps) noexcept {
    const TickTime dur = FrameDurationTicks(fps);
    if (dur <= 0) return 0;
    if (ticks >= 0) return (ticks + dur / 2) / dur;
    return (ticks - dur / 2) / dur;
}

inline TickTime SnapToFrame(TickTime ticks, Rational fps) noexcept {
    return FrameToTicks(TicksToFrame(ticks, fps), fps);
}

inline std::string FormatTimecode(TickTime ticks, Rational fps) {
    if (ticks < 0) ticks = 0;
    const double fpsD = fps.IsValid() ? fps.ToDouble() : 30.0;
    const int64_t nominalFps = std::max<int64_t>(1, static_cast<int64_t>(std::llround(fpsD)));
    int64_t totalFrames = std::max<int64_t>(0, static_cast<int64_t>(std::floor(TicksToSeconds(ticks) * fpsD + 1e-6)));
    // NTSC 29.97 / 59.94 use drop-frame numbering (HH;MM;SS;FF): skip 2 (or 4) labels every minute except each tenth.
    const bool dropFrame = fps.den == 1001 && (nominalFps == 30 || nominalFps == 60);
    if (dropFrame) {
        const int64_t drop = nominalFps / 15;
        const int64_t perMin = nominalFps * 60 - drop;
        const int64_t per10Min = perMin * 10 + drop;
        const int64_t tens = totalFrames / per10Min;
        const int64_t rem = totalFrames % per10Min;
        totalFrames += drop * 9 * tens;
        if (rem >= drop) totalFrames += drop * ((rem - drop) / perMin);
    }
    const int64_t ff = totalFrames % nominalFps;
    const int64_t totalSecs = totalFrames / nominalFps;
    const int64_t ss = totalSecs % 60;
    const int64_t mm = (totalSecs / 60) % 60;
    const int64_t hh = totalSecs / 3600;
    char buf[32];
    std::snprintf(buf, sizeof(buf), dropFrame ? "%02lld;%02lld;%02lld;%02lld" : "%02lld:%02lld:%02lld:%02lld",
                  static_cast<long long>(hh),
                  static_cast<long long>(mm),
                  static_cast<long long>(ss),
                  static_cast<long long>(ff));
    return std::string(buf);
}

} // namespace kinetik
