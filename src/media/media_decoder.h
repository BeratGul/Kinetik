#pragma once

#include "core/model.h"
#include "core/time.h"

#include <d3d11.h>
#include <d3d11_4.h>
#include <wrl/client.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace kinetik {

struct DecodedFrame {
    int32_t width = 0;
    int32_t height = 0;
    TickTime pts = 0;
    std::vector<uint8_t> bgra; // CPU fallback buffer (stride = width * 4)

    // Zero-copy D3D11VA hardware-decoded NV12 / P010 GPU texture + plane SRVs.
    Microsoft::WRL::ComPtr<ID3D11Texture2D> gpuTex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> ySrv;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> uvSrv;
    std::shared_ptr<void> poolLease; // returns surface to VideoDecoderPool::GpuSurfacePool on destruction
    bool is10Bit = false;

    bool IsGpuZeroCopy() const noexcept { return ySrv != nullptr && uvSrv != nullptr; }
};

class PagedAudioCache;

struct WaveformPeakSet {
    double bucketsPerSec = 200.0;
    std::vector<WaveformPeak> peaks;
};

struct DecodedAudioBuffer {
    int32_t sampleRate = 48000;
    int32_t channels = 2;
    std::vector<float> left;
    std::vector<float> right;
    std::shared_ptr<PagedAudioCache> paged;
    int64_t totalFrames = 0;

    bool IsPaged() const noexcept { return paged != nullptr; }
    size_t FrameCount() const noexcept {
        return paged ? static_cast<size_t>(std::max<int64_t>(0, totalFrames)) : left.size();
    }
    // Reads [startFrame, startFrame + count) into outL/outR (zero-fills out-of-range or not-yet-cached samples).
    // When blocking=false, never performs disk I/O on the calling thread; triggers async prefetch for missing/next pages.
    // When blocking=true (offline export), decodes missing pages synchronously.
    bool ReadRange(int64_t startFrame, uint32_t count, float* outL, float* outR, bool blocking = false) const;
    // Non-blocking cache-only read (returns true only if the entire requested range is already in RAM/cache).
    bool TryReadCachedRange(int64_t startFrame, uint32_t count, float* outL, float* outR) const;
};

// Probes MP4/MOV/MKV/WebM/AVI/MP3/WAV/FLAC/PNG/JPG/BMP metadata via FFmpeg.
bool ProbeMediaFile(const std::string& path, MediaAsset* outAsset, std::string* outError = nullptr);

// Extracts stereo float32 PCM resampled to targetSampleRate (maxSeconds <= 0 means unlimited).
std::shared_ptr<DecodedAudioBuffer> DecodeAudioToStereoPcm(
    const std::string& path,
    int32_t targetSampleRate = 48000,
    int32_t maxSeconds = 0,
    int32_t audioStreamOrdinal = 0);

// Opens audio for instant playback: short clips (<= ramThresholdSec) load fully into RAM;
// long recordings (multi-minute / multi-hour) use a bounded LRU PagedAudioCache in < 5 ms.
std::shared_ptr<DecodedAudioBuffer> OpenAudioForPlayback(
    const std::string& path,
    int32_t targetSampleRate = 48000,
    int32_t ramThresholdSec = 120,
    bool forcePaged = false,
    int32_t audioStreamOrdinal = 0);

// Streams through the entire audio track with zero duration cap and constant tiny RAM usage,
// invoking onProgress periodically so long waveforms populate progressively on the timeline.
std::shared_ptr<WaveformPeakSet> StreamWaveformPeaksFromFile(
    const std::string& path,
    int32_t targetSampleRate,
    double bucketsPerSec,
    const std::function<bool()>& shouldCancel,
    const std::function<void(std::shared_ptr<const WaveformPeakSet>)>& onProgress = nullptr,
    int32_t audioStreamOrdinal = 0);

// Single-pass demux across ALL audio streams in a container so multi-track long recordings
// read from disk only once while populating every track's waveform progressively.
std::vector<std::shared_ptr<WaveformPeakSet>> StreamAllWaveformPeaksFromFile(
    const std::string& path,
    int32_t targetSampleRate,
    double bucketsPerSec,
    const std::function<bool()>& shouldCancel,
    const std::function<void(int32_t streamOrdinal, std::shared_ptr<const WaveformPeakSet>)>& onProgress = nullptr);

std::vector<WaveformPeak> ComputeWaveformPeaks(
    const DecodedAudioBuffer& pcm,
    double bucketsPerSec = 400.0);

struct StereoColumnPeak {
    float minL = 0.0f;
    float maxL = 0.0f;
    float minR = 0.0f;
    float maxR = 0.0f;
    bool clipped = false;
};

// Zoom-adaptive stereo waveform sampler: sample-accurate PCM when zoomed in,
// bounded multi-bucket envelope aggregation when zoomed out, scaled by linearGain.
StereoColumnPeak SampleStereoWaveformColumn(
    const DecodedAudioBuffer* pcm,
    const std::vector<WaveformPeak>* peaks,
    double bucketsPerSec,
    double t0Sec,
    double t1Sec,
    float linearGain);

// Decodes a representative thumbnail frame (~15% into clip duration, or 0 for stills).
std::shared_ptr<DecodedFrame> DecodeThumbnailFrame(const MediaAsset& asset, int32_t maxDim = 160);

// Thread-safe LRU-cached FFmpeg video decoder pool with shared zero-copy D3D11VA hardware decode,
// LIFO urgent scrub queue, FIFO lookahead prefetch ring, and seamless software BGRA fallback.
class VideoDecoderPool {
public:
    explicit VideoDecoderPool(size_t maxCachedFrames = 96);
    ~VideoDecoderPool();

    VideoDecoderPool(const VideoDecoderPool&) = delete;
    VideoDecoderPool& operator=(const VideoDecoderPool&) = delete;

    // Attaches the compositor's D3D11 device so hardware-decoded frames stay in VRAM with zero CPU copy.
    void AttachD3D11Device(ID3D11Device* device, ID3D11DeviceContext* ctx);

    // Synchronous decode/fetch for exact frame. When forceCpuBgra=false and D3D11 is attached,
    // returns a zero-copy NV12/P010 GPU frame when supported by hardware.
    std::shared_ptr<DecodedFrame> GetFrame(
        const MediaAsset& asset,
        TickTime mediaTick,
        int32_t maxDim = 0,
        bool forceCpuBgra = false);

    // Enables FIFO playback scheduling + stale-past-job pruning (vs LIFO scrub scheduling).
    void SetPlaybackMode(bool playing, int direction = 1);

    // Non-blocking fetch for real-time UI preview: returns cached frame (or nearest cached frame)
    // and queues missing exact frame (FIFO during playback, LIFO during scrub).
    std::shared_ptr<DecodedFrame> TryGetFrameAsync(
        const MediaAsset& asset,
        TickTime mediaTick,
        int32_t maxDim = 0,
        bool* outExactHit = nullptr,
        bool isPlaybackRequest = false);

    // Queues sequential forward/reverse lookahead frames onto the FIFO prefetch ring.
    void PrefetchAhead(const MediaAsset& asset, TickTime mediaTick, int direction, int count, int32_t maxDim = 0);

    // Drops pending urgent/prefetch jobs and playback frontier while preserving decoded LRU frames.
    void FlushQueues();

    uint64_t GpuZeroCopyCount() const noexcept { return gpuZeroCopyFrames_.load(std::memory_order_relaxed); }
    uint64_t CpuFallbackCount() const noexcept { return cpuFallbackFrames_.load(std::memory_order_relaxed); }

    void Clear();

private:
    struct CacheKey {
        EntityId assetId = 0;
        int64_t frameBucket = 0;
        int32_t maxDim = 0;
        bool operator==(const CacheKey& o) const noexcept {
            return assetId == o.assetId && frameBucket == o.frameBucket && maxDim == o.maxDim;
        }
    };
    struct CacheKeyHash {
        size_t operator()(const CacheKey& k) const noexcept {
            size_t h = std::hash<EntityId>{}(k.assetId);
            h ^= std::hash<int64_t>{}(k.frameBucket) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
            h ^= std::hash<int32_t>{}(k.maxDim) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
            return h;
        }
    };

    struct AssetDecoder;
    struct GpuSurfacePool;
    struct DecodeJob {
        MediaAsset asset;
        TickTime mediaTick = 0;
        int32_t maxDim = 0;
        CacheKey key;
        bool isPlayback = false;
    };

    CacheKey MakeKey(const MediaAsset& asset, TickTime mediaTick, int32_t maxDim) const;
    std::shared_ptr<DecodedFrame> LookupCache(const CacheKey& key);
    std::shared_ptr<DecodedFrame> FindNearestCached(EntityId assetId, int64_t frameBucket, int32_t maxDim);
    void InsertCache(const CacheKey& key, std::shared_ptr<DecodedFrame> frame);
    std::shared_ptr<DecodedFrame> DecodeInternal(
        const MediaAsset& asset,
        TickTime mediaTick,
        int32_t maxDim,
        bool forceCpuBgra,
        bool cacheIntermediates = false);
    void WorkerLoop();

    size_t maxCachedFrames_;
    std::mutex cacheMutex_;
    std::list<std::pair<CacheKey, std::shared_ptr<DecodedFrame>>> lru_;
    std::unordered_map<CacheKey, decltype(lru_)::iterator, CacheKeyHash> cacheMap_;

    std::mutex hwMutex_;
    Microsoft::WRL::ComPtr<ID3D11Device> d3dDevice_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> d3dCtx_;
    Microsoft::WRL::ComPtr<ID3D11Multithread> d3dMt_;
    void* sharedHwDeviceCtx_ = nullptr; // owned AVBufferRef*
    std::shared_ptr<GpuSurfacePool> surfacePool_;

    std::mutex decoderMutex_;
    std::unordered_map<EntityId, std::shared_ptr<AssetDecoder>> decoders_;

    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::deque<DecodeJob> urgentQueue_;
    std::deque<DecodeJob> prefetchQueue_;
    std::unordered_map<EntityId, int64_t> playbackFrontier_;
    std::atomic<bool> playbackMode_{ false };
    std::atomic<int> playbackDir_{ 1 };
    std::atomic<bool> stop_{ false };
    std::atomic<uint64_t> gpuZeroCopyFrames_{ 0 };
    std::atomic<uint64_t> cpuFallbackFrames_{ 0 };
    std::thread worker_;
};

} // namespace kinetik
