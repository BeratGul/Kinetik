#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace kinetik::dsp {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr uint32_t kMaxChannels = 8u;
inline constexpr double kHoldRateEpsilon = 1e-3;
inline constexpr double kHoldFadeSeconds = 0.003;
inline constexpr int32_t kVarispeedMaxHalfTaps = 32;

struct TimeCurveKnot {
    int64_t outSample = 0;
    double srcSample = 0.0;
    double rate = 1.0;
};

// Monotone cubic Hermite (Fritsch-Carlson / PCHIP-clamped) trajectory builder.
inline void BuildSubBlockTrajectory(
    const TimeCurveKnot* knots,
    size_t knotCount,
    double* outSrcSamples,
    double* outRates,
    uint32_t outFrames) noexcept
{
    if (!outSrcSamples || !outRates || outFrames == 0) return;
    if (!knots || knotCount == 0) {
        for (uint32_t i = 0; i < outFrames; ++i) {
            outSrcSamples[i] = static_cast<double>(i);
            outRates[i] = 1.0;
        }
        return;
    }
    if (knotCount == 1) {
        const double s0 = knots[0].srcSample;
        const double r0 = std::isfinite(knots[0].rate) ? knots[0].rate : 0.0;
        const int64_t x0 = knots[0].outSample;
        for (uint32_t i = 0; i < outFrames; ++i) {
            outSrcSamples[i] = s0 + r0 * static_cast<double>(static_cast<int64_t>(i) - x0);
            outRates[i] = r0;
        }
        return;
    }

    size_t seg = 0;
    for (uint32_t i = 0; i < outFrames; ++i) {
        const double x = static_cast<double>(i);
        while (seg + 2 < knotCount && static_cast<double>(knots[seg + 1].outSample) < x) {
            ++seg;
        }
        const TimeCurveKnot& a = knots[seg];
        const TimeCurveKnot& b = knots[seg + 1];
        const double dx = static_cast<double>(b.outSample - a.outSample);
        if (!(dx > 1e-9)) {
            outSrcSamples[i] = a.srcSample;
            outRates[i] = std::isfinite(a.rate) ? a.rate : 0.0;
            continue;
        }
        const double secant = (b.srcSample - a.srcSample) / dx;
        double m0 = std::isfinite(a.rate) ? a.rate : secant;
        double m1 = std::isfinite(b.rate) ? b.rate : secant;
        if (std::fabs(secant) < 1e-12) {
            m0 = 0.0;
            m1 = 0.0;
        } else {
            if (m0 * secant <= 0.0) m0 = 0.0;
            if (m1 * secant <= 0.0) m1 = 0.0;
            const double alpha = m0 / secant;
            const double beta = m1 / secant;
            const double normSq = alpha * alpha + beta * beta;
            if (normSq > 9.0) {
                const double tau = 3.0 / std::sqrt(normSq);
                m0 = tau * alpha * secant;
                m1 = tau * beta * secant;
            }
        }
        const double t = std::clamp((x - static_cast<double>(a.outSample)) / dx, 0.0, 1.0);
        const double t2 = t * t;
        const double t3 = t2 * t;
        const double h00 = 2.0 * t3 - 3.0 * t2 + 1.0;
        const double h10 = t3 - 2.0 * t2 + t;
        const double h01 = -2.0 * t3 + 3.0 * t2;
        const double h11 = t3 - t2;
        const double dh00 = (6.0 * t2 - 6.0 * t) / dx;
        const double dh10 = 3.0 * t2 - 4.0 * t + 1.0;
        const double dh01 = (-6.0 * t2 + 6.0 * t) / dx;
        const double dh11 = 3.0 * t2 - 2.0 * t;
        outSrcSamples[i] = h00 * a.srcSample + h10 * dx * m0 + h01 * b.srcSample + h11 * dx * m1;
        outRates[i] = dh00 * a.srcSample + dh10 * m0 + dh01 * b.srcSample + dh11 * m1;
    }
}

inline double Sinc(double x) noexcept {
    if (std::fabs(x) < 1e-8) return 1.0;
    const double px = kPi * x;
    return std::sin(px) / px;
}

inline float ReadSourceSampleSafe(
    const float* src,
    int64_t srcOriginSample,
    uint32_t srcFrames,
    int64_t absSample) noexcept
{
    const int64_t rel = absSample - srcOriginSample;
    if (rel < 0 || rel >= static_cast<int64_t>(srcFrames)) return 0.0f;
    const float v = src[static_cast<size_t>(rel)];
    return std::isfinite(v) ? v : 0.0f;
}

inline float SampleLinearSafe(
    const float* src,
    int64_t srcOriginSample,
    uint32_t srcFrames,
    double absPos) noexcept
{
    const int64_t i0 = static_cast<int64_t>(std::floor(absPos));
    const float frac = static_cast<float>(absPos - static_cast<double>(i0));
    const float s0 = ReadSourceSampleSafe(src, srcOriginSample, srcFrames, i0);
    const float s1 = ReadSourceSampleSafe(src, srcOriginSample, srcFrames, i0 + 1);
    return s0 + (s1 - s0) * frac;
}

struct VarispeedState {
    float holdFadeGain = 1.0f;
    bool initialized = false;
    void Reset() noexcept {
        holdFadeGain = 1.0f;
        initialized = false;
    }
};

inline void ResampleVarispeedBlock(
    const float* const* srcChannels,
    uint32_t numChannels,
    int64_t srcOriginSample,
    uint32_t srcFrames,
    const double* outSrcSamples,
    const double* outRates,
    uint32_t outFrames,
    double sampleRate,
    VarispeedState* state,
    float* const* dstChannels) noexcept
{
    if (!dstChannels || numChannels == 0 || outFrames == 0) return;
    const uint32_t chCount = std::min<uint32_t>(numChannels, kMaxChannels);
    if (!srcChannels || !outSrcSamples || !outRates || srcFrames == 0) {
        for (uint32_t c = 0; c < numChannels; ++c) {
            if (dstChannels[c]) std::memset(dstChannels[c], 0, outFrames * sizeof(float));
        }
        return;
    }

    const double sr = (std::isfinite(sampleRate) && sampleRate > 1000.0) ? sampleRate : 48000.0;
    const float fadeStep = static_cast<float>(1.0 / std::max(16.0, kHoldFadeSeconds * sr));
    float gain = (state && state->initialized) ? state->holdFadeGain : 1.0f;
    const double srcEnd = static_cast<double>(srcOriginSample + static_cast<int64_t>(srcFrames));

    for (uint32_t i = 0; i < outFrames; ++i) {
        const double pos = outSrcSamples[i];
        const double rawRate = std::isfinite(outRates[i]) ? outRates[i] : 0.0;
        const double absRate = std::fabs(rawRate);
        const bool inBounds = std::isfinite(pos) &&
                              pos >= static_cast<double>(srcOriginSample) - 1.0 &&
                              pos < srcEnd;
        const bool isHold = (absRate < kHoldRateEpsilon) || !inBounds;
        const float targetGain = isHold ? 0.0f : 1.0f;
        if (!state || !state->initialized) {
            gain = targetGain;
            if (state) state->initialized = true;
        } else if (gain < targetGain) {
            gain = std::min(targetGain, gain + fadeStep);
        } else if (gain > targetGain) {
            gain = std::max(targetGain, gain - fadeStep);
        }
        if (gain <= 1e-6f || !std::isfinite(pos)) {
            for (uint32_t c = 0; c < chCount; ++c) {
                if (dstChannels[c]) dstChannels[c][i] = 0.0f;
            }
            continue;
        }
        const int64_t center = static_cast<int64_t>(std::floor(pos));
        const double frac = pos - static_cast<double>(center);
        if (std::fabs(absRate - 1.0) < 1e-5 && std::fabs(frac) < 1e-5) {
            for (uint32_t c = 0; c < chCount; ++c) {
                if (!dstChannels[c] || !srcChannels[c]) continue;
                dstChannels[c][i] = gain * ReadSourceSampleSafe(srcChannels[c], srcOriginSample, srcFrames, center);
            }
            continue;
        }
        const double cutoff = (absRate > 1.0) ? std::min(1.0, 0.9 / absRate) : 1.0;
        const int32_t halfTaps = std::clamp(
            static_cast<int32_t>(std::ceil(4.0 / std::max(cutoff, 0.125))),
            4,
            kVarispeedMaxHalfTaps);
        const double radius = static_cast<double>(halfTaps);
        double weights[2 * kVarispeedMaxHalfTaps + 2];
        double weightSum = 0.0;
        const int32_t tapCount = halfTaps * 2 + 1;
        for (int32_t k = 0; k < tapCount; ++k) {
            const double d = static_cast<double>(k - halfTaps) - frac;
            double w = 0.0;
            if (std::fabs(d) < radius) {
                const double win = 0.5 * (1.0 + std::cos(kPi * d / radius));
                w = cutoff * Sinc(cutoff * d) * win;
            }
            weights[k] = w;
            weightSum += w;
        }
        const double invNorm = (std::fabs(weightSum) > 1e-9) ? (1.0 / weightSum) : 1.0;
        for (uint32_t c = 0; c < chCount; ++c) {
            if (!dstChannels[c] || !srcChannels[c]) continue;
            double acc = 0.0;
            for (int32_t k = 0; k < tapCount; ++k) {
                const int64_t sIdx = center + static_cast<int64_t>(k - halfTaps);
                acc += weights[k] * static_cast<double>(
                    ReadSourceSampleSafe(srcChannels[c], srcOriginSample, srcFrames, sIdx));
            }
            dstChannels[c][i] = static_cast<float>(acc * invNorm * static_cast<double>(gain));
        }
    }
    for (uint32_t c = chCount; c < numChannels; ++c) {
        if (dstChannels[c]) std::memset(dstChannels[c], 0, outFrames * sizeof(float));
    }
    if (state) state->holdFadeGain = gain;
}

struct WsolaState {
    static constexpr uint32_t kMaxGrainSize = 4096u;
    uint32_t grainSize = 1536u;
    uint32_t hopSize = 768u;
    uint32_t searchRadius = 384u;
    double configuredSampleRate = 0.0;
    std::vector<float> olaRing[kMaxChannels];
    std::vector<float> prevContTail[kMaxChannels];
    std::vector<float> window;
    uint32_t ringReadPos = 0;
    uint32_t ringAvailable = 0;
    uint32_t ringCapacity = 0;
    bool hasPrevGrain = false;
    bool prevReverse = false;
    float holdFadeGain = 1.0f;
    bool initialized = false;

    void Configure(double sampleRate) {
        const double sr = (std::isfinite(sampleRate) && sampleRate > 1000.0) ? sampleRate : 48000.0;
        if (std::fabs(sr - configuredSampleRate) < 1.0 && !window.empty()) return;
        configuredSampleRate = sr;
        uint32_t gs = static_cast<uint32_t>(std::llround(sr * 0.032));
        gs = std::clamp<uint32_t>(gs, 256u, kMaxGrainSize);
        if (gs & 1u) ++gs;
        grainSize = gs;
        hopSize = gs / 2u;
        searchRadius = std::clamp<uint32_t>(gs / 4u, 64u, 1024u);
        ringCapacity = grainSize * 2u;
        window.resize(grainSize);
        for (uint32_t n = 0; n < grainSize; ++n) {
            window[n] = static_cast<float>(
                0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(n) / static_cast<double>(grainSize))));
        }
        for (uint32_t c = 0; c < kMaxChannels; ++c) {
            olaRing[c].assign(ringCapacity, 0.0f);
            prevContTail[c].assign(hopSize, 0.0f);
        }
        Reset();
    }

    void Reset() noexcept {
        for (uint32_t c = 0; c < kMaxChannels; ++c) {
            if (!olaRing[c].empty()) std::fill(olaRing[c].begin(), olaRing[c].end(), 0.0f);
            if (!prevContTail[c].empty()) std::fill(prevContTail[c].begin(), prevContTail[c].end(), 0.0f);
        }
        ringReadPos = 0;
        ringAvailable = 0;
        hasPrevGrain = false;
        prevReverse = false;
        holdFadeGain = 1.0f;
        initialized = false;
    }
};

inline void ProcessWsolaBlock(
    const float* const* srcChannels,
    uint32_t numChannels,
    int64_t srcOriginSample,
    uint32_t srcFrames,
    const double* outSrcSamples,
    const double* outRates,
    uint32_t outFrames,
    double sampleRate,
    WsolaState* state,
    float* const* dstChannels)
{
    if (!dstChannels || numChannels == 0 || outFrames == 0) return;
    const uint32_t chCount = std::min<uint32_t>(numChannels, kMaxChannels);
    if (!srcChannels || !outSrcSamples || !outRates || srcFrames == 0 || !state) {
        for (uint32_t c = 0; c < numChannels; ++c) {
            if (dstChannels[c]) std::memset(dstChannels[c], 0, outFrames * sizeof(float));
        }
        return;
    }
    state->Configure(sampleRate);
    const uint32_t G = state->grainSize;
    const uint32_t H = state->hopSize;
    const uint32_t R = state->searchRadius;
    const uint32_t cap = state->ringCapacity;
    const float fadeStep = static_cast<float>(1.0 / std::max(16.0, kHoldFadeSeconds * state->configuredSampleRate));
    const double srcEnd = static_cast<double>(srcOriginSample + static_cast<int64_t>(srcFrames));

    auto synthesizeGrain = [&](uint32_t outCursor) {
        const uint32_t anchorIdx = std::min(outCursor, outFrames - 1u);
        const double nominalStart = outSrcSamples[anchorIdx];
        const double rate = std::isfinite(outRates[anchorIdx]) ? outRates[anchorIdx] : 0.0;
        const bool isRev = (rate < -kHoldRateEpsilon);
        const bool isHold = (std::fabs(rate) < kHoldRateEpsilon) ||
                            !std::isfinite(nominalStart) ||
                            nominalStart < static_cast<double>(srcOriginSample) - static_cast<double>(G) ||
                            nominalStart > srcEnd + static_cast<double>(G);
        if (isHold) {
            state->hasPrevGrain = false;
            state->ringAvailable = std::min(cap, state->ringAvailable + H);
            return;
        }
        const double dir = isRev ? -1.0 : 1.0;
        int64_t bestOffset = 0;
        if (state->hasPrevGrain && state->prevReverse == isRev) {
            double bestScore = -1e30;
            const int32_t maxOff = static_cast<int32_t>(R);
            const uint32_t corrStep = (H >= 512u) ? 2u : 1u;
            double refEnergy = 0.0;
            for (uint32_t c = 0; c < chCount; ++c) {
                const float* ref = state->prevContTail[c].data();
                for (uint32_t n = 0; n < H; n += corrStep) {
                    refEnergy += static_cast<double>(ref[n]) * static_cast<double>(ref[n]);
                }
            }
            if (refEnergy > 1e-8) {
                for (int32_t off = -maxOff; off <= maxOff; off += 2) {
                    const double candStart = nominalStart + static_cast<double>(off);
                    double dot = 0.0;
                    double candEnergy = 0.0;
                    for (uint32_t c = 0; c < chCount; ++c) {
                        const float* src = srcChannels[c];
                        if (!src) continue;
                        const float* ref = state->prevContTail[c].data();
                        for (uint32_t n = 0; n < H; n += corrStep) {
                            const int64_t sIdx = static_cast<int64_t>(std::llround(candStart + dir * static_cast<double>(n)));
                            const double sv = static_cast<double>(ReadSourceSampleSafe(src, srcOriginSample, srcFrames, sIdx));
                            dot += static_cast<double>(ref[n]) * sv;
                            candEnergy += sv * sv;
                        }
                    }
                    const double score = dot / (std::sqrt(refEnergy * candEnergy) + 1e-9);
                    if (score > bestScore) {
                        bestScore = score;
                        bestOffset = off;
                    }
                }
            }
        }
        const double chosenStart = nominalStart + static_cast<double>(bestOffset);
        const uint32_t writeStart = (state->ringReadPos + state->ringAvailable) % cap;
        for (uint32_t c = 0; c < chCount; ++c) {
            const float* src = srcChannels[c];
            float* ring = state->olaRing[c].data();
            float* cont = state->prevContTail[c].data();
            if (!src) {
                std::fill(state->prevContTail[c].begin(), state->prevContTail[c].end(), 0.0f);
                continue;
            }
            for (uint32_t n = 0; n < G; ++n) {
                const float sample = SampleLinearSafe(src, srcOriginSample, srcFrames, chosenStart + dir * static_cast<double>(n));
                const float w = state->window[n];
                const uint32_t idx = (writeStart + n) % cap;
                if (n < H && state->hasPrevGrain) ring[idx] += sample * w;
                else ring[idx] = sample * w;
            }
            for (uint32_t n = 0; n < H; ++n) {
                cont[n] = SampleLinearSafe(src, srcOriginSample, srcFrames, chosenStart + dir * static_cast<double>(H + n));
            }
        }
        state->hasPrevGrain = true;
        state->prevReverse = isRev;
        state->ringAvailable = std::min(cap, state->ringAvailable + H);
    };

    float gain = state->initialized ? state->holdFadeGain : 1.0f;
    for (uint32_t i = 0; i < outFrames; ++i) {
        while (state->ringAvailable < H) {
            synthesizeGrain(i);
            if (state->ringAvailable == 0) break;
        }
        const double pos = outSrcSamples[i];
        const double rawRate = std::isfinite(outRates[i]) ? outRates[i] : 0.0;
        const bool inBounds = std::isfinite(pos) &&
                              pos >= static_cast<double>(srcOriginSample) - 1.0 &&
                              pos < srcEnd;
        const bool isHold = (std::fabs(rawRate) < kHoldRateEpsilon) || !inBounds;
        const float targetGain = isHold ? 0.0f : 1.0f;
        if (!state->initialized) {
            gain = targetGain;
            state->initialized = true;
        } else if (gain < targetGain) {
            gain = std::min(targetGain, gain + fadeStep);
        } else if (gain > targetGain) {
            gain = std::max(targetGain, gain - fadeStep);
        }
        const uint32_t rIdx = state->ringReadPos;
        for (uint32_t c = 0; c < chCount; ++c) {
            if (dstChannels[c]) {
                const float v = state->olaRing[c][rIdx];
                dstChannels[c][i] = (std::isfinite(v) ? v : 0.0f) * gain;
            }
            state->olaRing[c][rIdx] = 0.0f;
        }
        state->ringReadPos = (rIdx + 1u) % cap;
        if (state->ringAvailable > 0u) --state->ringAvailable;
    }
    for (uint32_t c = chCount; c < numChannels; ++c) {
        if (dstChannels[c]) std::memset(dstChannels[c], 0, outFrames * sizeof(float));
    }
    state->holdFadeGain = gain;
}

} // namespace kinetik::dsp
