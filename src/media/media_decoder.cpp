#include "media/media_decoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d11va.h>
#include <libavutil/imgutils.h>
#include <d3d11_4.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace kinetik {

namespace {

std::string AvErrString(int errnum) {
    char buf[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(errnum, buf, sizeof(buf));
    return std::string(buf);
}

bool IsStillExtension(const std::string& path) {
    std::string ext = std::filesystem::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga" || ext == ".webp";
}

AVRational RationalFromStream(const AVStream* st) {
    if (st->avg_frame_rate.num > 0 && st->avg_frame_rate.den > 0) return st->avg_frame_rate;
    if (st->r_frame_rate.num > 0 && st->r_frame_rate.den > 0) return st->r_frame_rate;
    return AVRational{ 30, 1 };
}

AVPixelFormat SelectD3D11Format(AVCodecContext*, const AVPixelFormat* pixFmts) {
    for (const AVPixelFormat* p = pixFmts; p && *p != AV_PIX_FMT_NONE; ++p) {
        if (*p == AV_PIX_FMT_D3D11) return AV_PIX_FMT_D3D11;
    }
    return (pixFmts && *pixFmts != AV_PIX_FMT_NONE) ? pixFmts[0] : AV_PIX_FMT_NONE;
}

void D3d11VaLock(void* ctx) {
    if (ctx) static_cast<ID3D11Multithread*>(ctx)->Enter();
}

void D3d11VaUnlock(void* ctx) {
    if (ctx) static_cast<ID3D11Multithread*>(ctx)->Leave();
}

int FindNthAudioStreamIndex(AVFormatContext* fmt, int32_t audioOrdinal, const AVCodec** outDec = nullptr) {
    if (outDec) *outDec = nullptr;
    if (!fmt) return -1;
    const int32_t target = std::max<int32_t>(0, audioOrdinal);
    int32_t seen = 0;
    for (unsigned int i = 0; i < fmt->nb_streams; ++i) {
        const AVStream* st = fmt->streams[i];
        if (!st || !st->codecpar || st->codecpar->codec_type != AVMEDIA_TYPE_AUDIO) continue;
        if (seen == target) {
            if (outDec) *outDec = avcodec_find_decoder(st->codecpar->codec_id);
            return static_cast<int>(i);
        }
        ++seen;
    }
    return -1;
}

} // namespace

bool ProbeMediaFile(const std::string& path, MediaAsset* outAsset, std::string* outError) {
    if (!outAsset) return false;
    AVFormatContext* fmt = nullptr;
    int rc = avformat_open_input(&fmt, path.c_str(), nullptr, nullptr);
    if (rc < 0) {
        if (outError) *outError = "Open failed: " + AvErrString(rc);
        return false;
    }
    rc = avformat_find_stream_info(fmt, nullptr);
    if (rc < 0) {
        avformat_close_input(&fmt);
        if (outError) *outError = "Stream info failed: " + AvErrString(rc);
        return false;
    }

    MediaAsset a;
    a.path = path;
    a.name = std::filesystem::path(path).filename().string();
    a.isStill = IsStillExtension(path);

    int vIdx = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    int aIdx = -1;
    int32_t audioCount = 0;
    for (unsigned int i = 0; i < fmt->nb_streams; ++i) {
        if (fmt->streams[i] && fmt->streams[i]->codecpar && fmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            if (aIdx < 0) aIdx = static_cast<int>(i);
            ++audioCount;
        }
    }
    if (vIdx >= 0) {
        const AVStream* vs = fmt->streams[vIdx];
        a.hasVideo = true;
        a.width = vs->codecpar->width;
        a.height = vs->codecpar->height;
        AVRational r = RationalFromStream(vs);
        a.fps = { r.num, r.den };
        a.labelColor = a.isStill ? 0xFFA855F7u : 0xFF3B82F6u;
        if (!a.isStill && vs->duration > 0) {
            const double sec = static_cast<double>(vs->duration) * av_q2d(vs->time_base);
            a.duration = SecondsToTicks(sec);
        }
    }
    if (aIdx >= 0) {
        const AVStream* as = fmt->streams[aIdx];
        a.hasAudio = true;
        a.audioStreamCount = audioCount;
        a.sampleRate = as->codecpar->sample_rate;
        a.channels = as->codecpar->ch_layout.nb_channels;
        if (!a.hasVideo) {
            a.labelColor = 0xFF10B981u;
        }
        if (a.duration <= 0 && as->duration > 0) {
            const double sec = static_cast<double>(as->duration) * av_q2d(as->time_base);
            a.duration = SecondsToTicks(sec);
        }
    }
    if (a.duration <= 0 && fmt->duration != AV_NOPTS_VALUE && fmt->duration > 0) {
        a.duration = SecondsToTicks(static_cast<double>(fmt->duration) / static_cast<double>(AV_TIME_BASE));
    }
    if (a.isStill) {
        a.duration = 5 * kTicksPerSecond;
        a.hasAudio = false;
        a.audioStreamCount = 0;
    }

    avformat_close_input(&fmt);
    if (!a.hasVideo && !a.hasAudio) {
        if (outError) *outError = "No video or audio streams found.";
        return false;
    }
    *outAsset = std::move(a);
    return true;
}

std::shared_ptr<DecodedAudioBuffer> DecodeAudioToStereoPcm(
    const std::string& path,
    int32_t targetSampleRate,
    int32_t maxSeconds,
    int32_t audioStreamOrdinal)
{
    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0) return nullptr;
    if (avformat_find_stream_info(fmt, nullptr) < 0) {
        avformat_close_input(&fmt);
        return nullptr;
    }
    const AVCodec* dec = nullptr;
    const int aIdx = FindNthAudioStreamIndex(fmt, audioStreamOrdinal, &dec);
    if (aIdx < 0 || !dec) {
        avformat_close_input(&fmt);
        return nullptr;
    }

    AVStream* st = fmt->streams[aIdx];
    AVCodecContext* ctx = avcodec_alloc_context3(dec);
    if (!ctx || avcodec_parameters_to_context(ctx, st->codecpar) < 0 || avcodec_open2(ctx, dec, nullptr) < 0) {
        if (ctx) avcodec_free_context(&ctx);
        avformat_close_input(&fmt);
        return nullptr;
    }

    AVChannelLayout outLayout{};
    av_channel_layout_default(&outLayout, 2);
    SwrContext* swr = nullptr;
    if (swr_alloc_set_opts2(&swr, &outLayout, AV_SAMPLE_FMT_FLTP, targetSampleRate,
                            &ctx->ch_layout, ctx->sample_fmt, ctx->sample_rate, 0, nullptr) < 0 ||
        swr_init(swr) < 0) {
        if (swr) swr_free(&swr);
        av_channel_layout_uninit(&outLayout);
        avcodec_free_context(&ctx);
        avformat_close_input(&fmt);
        return nullptr;
    }

    auto out = std::make_shared<DecodedAudioBuffer>();
    out->sampleRate = targetSampleRate;
    out->channels = 2;
    const size_t maxFrames = (maxSeconds > 0)
                                 ? (static_cast<size_t>(maxSeconds) * static_cast<size_t>(targetSampleRate))
                                 : SIZE_MAX;

    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    std::vector<float> tmpL, tmpR;

    auto appendResampled = [&](const AVFrame* inFrame) {
        const int inSamples = inFrame ? inFrame->nb_samples : 0;
        const int maxOut = swr_get_out_samples(swr, inSamples);
        if (maxOut <= 0) return;
        tmpL.resize(maxOut);
        tmpR.resize(maxOut);
        uint8_t* dst[2] = {
            reinterpret_cast<uint8_t*>(tmpL.data()),
            reinterpret_cast<uint8_t*>(tmpR.data())
        };
        const uint8_t** src = inFrame ? const_cast<const uint8_t**>(inFrame->extended_data) : nullptr;
        const int got = swr_convert(swr, dst, maxOut, src, inSamples);
        if (got > 0) {
            const size_t room = (out->left.size() < maxFrames) ? (maxFrames - out->left.size()) : 0;
            const size_t take = std::min<size_t>(static_cast<size_t>(got), room);
            out->left.insert(out->left.end(), tmpL.begin(), tmpL.begin() + take);
            out->right.insert(out->right.end(), tmpR.begin(), tmpR.begin() + take);
        }
    };

    while (av_read_frame(fmt, pkt) >= 0 && out->left.size() < maxFrames) {
        if (pkt->stream_index == aIdx) {
            if (avcodec_send_packet(ctx, pkt) == 0) {
                while (avcodec_receive_frame(ctx, frame) == 0) {
                    appendResampled(frame);
                    av_frame_unref(frame);
                    if (out->left.size() >= maxFrames) break;
                }
            }
        }
        av_packet_unref(pkt);
    }
    avcodec_send_packet(ctx, nullptr);
    while (avcodec_receive_frame(ctx, frame) == 0 && out->left.size() < maxFrames) {
        appendResampled(frame);
        av_frame_unref(frame);
    }
    appendResampled(nullptr); // flush resampler

    out->totalFrames = static_cast<int64_t>(out->left.size());
    av_frame_free(&frame);
    av_packet_free(&pkt);
    swr_free(&swr);
    av_channel_layout_uninit(&outLayout);
    avcodec_free_context(&ctx);
    avformat_close_input(&fmt);
    return out;
}

class PagedAudioCache {
public:
    static constexpr size_t kMaxCachedPages = 32; // 32 * 4s * 48kHz * 2ch * 4B ~= 48 MB cap per stream

    PagedAudioCache(std::string path, int32_t sampleRate, int64_t estimatedFrames, int32_t audioStreamOrdinal = 0)
        : path_(std::move(path)),
          sampleRate_(std::max(8000, sampleRate)),
          pageFrames_(static_cast<int64_t>(std::max(8000, sampleRate)) * 4),
          totalFrames_(std::max<int64_t>(0, estimatedFrames)),
          audioStreamOrdinal_(std::max<int32_t>(0, audioStreamOrdinal))
    {
        worker_ = std::thread(&PagedAudioCache::WorkerLoop, this);
    }

    ~PagedAudioCache() {
        stop_.store(true, std::memory_order_release);
        queueCv_.notify_all();
        if (worker_.joinable()) worker_.join();
        std::lock_guard<std::mutex> dlk(decMutex_);
        CloseDecoder();
    }

    int64_t TotalFrames() const noexcept { return totalFrames_.load(std::memory_order_relaxed); }

    bool TryReadCachedRange(int64_t startFrame, uint32_t count, float* outL, float* outR) {
        if (!outL || !outR || count == 0 || startFrame < 0) return false;
        const int64_t endFrame = startFrame + static_cast<int64_t>(count);
        const int64_t firstPage = startFrame / pageFrames_;
        const int64_t lastPage = (endFrame - 1) / pageFrames_;
        std::lock_guard<std::mutex> lk(cacheMutex_);
        for (int64_t p = firstPage; p <= lastPage; ++p) {
            if (cacheMap_.find(p) == cacheMap_.end()) return false;
        }
        int64_t cur = startFrame;
        while (cur < endFrame) {
            const int64_t pIdx = cur / pageFrames_;
            auto it = cacheMap_.find(pIdx);
            const auto& page = *it->second->second;
            lru_.splice(lru_.begin(), lru_, it->second);
            const int64_t pStart = pIdx * pageFrames_;
            const int64_t off = cur - pStart;
            const int64_t avail = std::max<int64_t>(0, static_cast<int64_t>(page.left.size()) - off);
            const int64_t take = std::min<int64_t>(endFrame - cur, pageFrames_ - off);
            const int64_t copyN = std::min(take, avail);
            const size_t dstOff = static_cast<size_t>(cur - startFrame);
            if (copyN > 0) {
                std::memcpy(outL + dstOff, page.left.data() + off, static_cast<size_t>(copyN) * sizeof(float));
                std::memcpy(outR + dstOff, page.right.data() + off, static_cast<size_t>(copyN) * sizeof(float));
            }
            if (copyN < take) {
                std::memset(outL + dstOff + static_cast<size_t>(copyN), 0, static_cast<size_t>(take - copyN) * sizeof(float));
                std::memset(outR + dstOff + static_cast<size_t>(copyN), 0, static_cast<size_t>(take - copyN) * sizeof(float));
            }
            cur += take;
        }
        return true;
    }

    bool ReadRange(int64_t startFrame, uint32_t count, float* outL, float* outR, bool blocking) {
        if (!outL || !outR || count == 0) return true;
        std::memset(outL, 0, count * sizeof(float));
        std::memset(outR, 0, count * sizeof(float));
        const int64_t tot = totalFrames_.load(std::memory_order_relaxed);
        const int64_t reqStart = startFrame;
        const int64_t reqEnd = startFrame + static_cast<int64_t>(count);
        if (reqEnd <= 0 || (tot > 0 && reqStart >= tot)) return false;

        const int64_t validStart = std::max<int64_t>(0, reqStart);
        const int64_t validEnd = (tot > 0) ? std::min(reqEnd, tot) : reqEnd;
        if (validEnd <= validStart) return false;

        const int64_t firstPage = validStart / pageFrames_;
        const int64_t lastPage = (validEnd - 1) / pageFrames_;
        bool anyMiss = false;
        std::vector<int64_t> missing;

        for (int64_t p = firstPage; p <= lastPage; ++p) {
            std::shared_ptr<AudioPage> page = LookupPage(p);
            if (!page && blocking) {
                page = DecodePageSync(p);
            }
            if (!page) {
                anyMiss = true;
                missing.push_back(p);
                continue;
            }
            const int64_t pStart = p * pageFrames_;
            const int64_t segStart = std::max(validStart, pStart);
            const int64_t segEnd = std::min(validEnd, pStart + pageFrames_);
            const int64_t off = segStart - pStart;
            const int64_t dstOff = segStart - reqStart;
            const int64_t take = segEnd - segStart;
            const int64_t avail = std::max<int64_t>(0, static_cast<int64_t>(page->left.size()) - off);
            const int64_t copyN = std::min(take, avail);
            if (copyN > 0) {
                std::memcpy(outL + dstOff, page->left.data() + off, static_cast<size_t>(copyN) * sizeof(float));
                std::memcpy(outR + dstOff, page->right.data() + off, static_cast<size_t>(copyN) * sizeof(float));
            }
        }

        if (!blocking) {
            std::vector<int64_t> prefetch;
            const int64_t maxPage = (tot > 0) ? ((tot - 1) / pageFrames_) : (lastPage + 2);
            for (int64_t step = 1; step <= 2; ++step) {
                const int64_t np = lastPage + step;
                if (np <= maxPage && !HasPage(np)) prefetch.push_back(np);
            }
            if (!missing.empty() || !prefetch.empty()) {
                EnqueuePages(missing, prefetch);
            }
        }
        return !anyMiss;
    }

private:
    struct AudioPage {
        std::vector<float> left;
        std::vector<float> right;
    };

    bool HasPage(int64_t pageIdx) {
        std::lock_guard<std::mutex> lk(cacheMutex_);
        return cacheMap_.find(pageIdx) != cacheMap_.end();
    }

    std::shared_ptr<AudioPage> LookupPage(int64_t pageIdx) {
        std::lock_guard<std::mutex> lk(cacheMutex_);
        auto it = cacheMap_.find(pageIdx);
        if (it == cacheMap_.end()) return nullptr;
        lru_.splice(lru_.begin(), lru_, it->second);
        return it->second->second;
    }

    void InsertPage(int64_t pageIdx, std::shared_ptr<AudioPage> page) {
        if (!page) return;
        std::lock_guard<std::mutex> lk(cacheMutex_);
        auto it = cacheMap_.find(pageIdx);
        if (it != cacheMap_.end()) {
            it->second->second = std::move(page);
            lru_.splice(lru_.begin(), lru_, it->second);
            return;
        }
        lru_.emplace_front(pageIdx, std::move(page));
        cacheMap_[pageIdx] = lru_.begin();
        while (lru_.size() > kMaxCachedPages) {
            cacheMap_.erase(lru_.back().first);
            lru_.pop_back();
        }
    }

    void EnqueuePages(const std::vector<int64_t>& urgent, const std::vector<int64_t>& prefetch) {
        bool notify = false;
        {
            std::lock_guard<std::mutex> lk(queueMutex_);
            for (int64_t p : urgent) {
                bool dup = false;
                for (int64_t q : urgentQueue_) if (q == p) { dup = true; break; }
                if (!dup) {
                    if (urgentQueue_.size() >= 8) urgentQueue_.pop_front();
                    urgentQueue_.push_back(p);
                    notify = true;
                }
            }
            for (int64_t p : prefetch) {
                bool dup = false;
                for (int64_t q : urgentQueue_) if (q == p) { dup = true; break; }
                if (!dup) for (int64_t q : prefetchQueue_) if (q == p) { dup = true; break; }
                if (!dup) {
                    if (prefetchQueue_.size() >= 8) prefetchQueue_.pop_front();
                    prefetchQueue_.push_back(p);
                    notify = true;
                }
            }
        }
        if (notify) queueCv_.notify_one();
    }

    bool EnsureDecoderOpen() {
        if (fmt_ && ctx_ && swr_) return true;
        CloseDecoder();
        if (avformat_open_input(&fmt_, path_.c_str(), nullptr, nullptr) < 0) {
            fmt_ = nullptr;
            return false;
        }
        if (avformat_find_stream_info(fmt_, nullptr) < 0) {
            CloseDecoder();
            return false;
        }
        const AVCodec* dec = nullptr;
        streamIdx_ = FindNthAudioStreamIndex(fmt_, audioStreamOrdinal_, &dec);
        if (streamIdx_ < 0 || !dec) {
            CloseDecoder();
            return false;
        }
        AVStream* st = fmt_->streams[streamIdx_];
        timeBase_ = st->time_base;
        ctx_ = avcodec_alloc_context3(dec);
        if (!ctx_ || avcodec_parameters_to_context(ctx_, st->codecpar) < 0 || avcodec_open2(ctx_, dec, nullptr) < 0) {
            CloseDecoder();
            return false;
        }
        AVChannelLayout outLayout{};
        av_channel_layout_default(&outLayout, 2);
        const int rc = swr_alloc_set_opts2(&swr_, &outLayout, AV_SAMPLE_FMT_FLTP, sampleRate_,
                                           &ctx_->ch_layout, ctx_->sample_fmt, ctx_->sample_rate, 0, nullptr);
        av_channel_layout_uninit(&outLayout);
        if (rc < 0 || !swr_ || swr_init(swr_) < 0) {
            CloseDecoder();
            return false;
        }
        pkt_ = av_packet_alloc();
        frame_ = av_frame_alloc();
        nextSeqPage_ = 0;
        streamPosSample_ = 0;
        pendingL_.clear();
        pendingR_.clear();
        eof_ = false;
        return pkt_ && frame_;
    }

    void CloseDecoder() {
        if (frame_) av_frame_free(&frame_);
        if (pkt_) av_packet_free(&pkt_);
        if (swr_) swr_free(&swr_);
        if (ctx_) avcodec_free_context(&ctx_);
        if (fmt_) avformat_close_input(&fmt_);
        streamIdx_ = -1;
        nextSeqPage_ = -1;
        streamPosSample_ = 0;
        pendingL_.clear();
        pendingR_.clear();
        eof_ = false;
    }

    void ResetResampler() {
        if (!swr_ || !ctx_) return;
        swr_free(&swr_);
        AVChannelLayout outLayout{};
        av_channel_layout_default(&outLayout, 2);
        if (swr_alloc_set_opts2(&swr_, &outLayout, AV_SAMPLE_FMT_FLTP, sampleRate_,
                                &ctx_->ch_layout, ctx_->sample_fmt, ctx_->sample_rate, 0, nullptr) == 0) {
            swr_init(swr_);
        }
        av_channel_layout_uninit(&outLayout);
    }

    std::shared_ptr<AudioPage> DecodePageSync(int64_t pageIdx) {
        if (pageIdx < 0) return nullptr;
        if (auto existing = LookupPage(pageIdx)) return existing;

        std::lock_guard<std::mutex> dlk(decMutex_);
        if (auto existing = LookupPage(pageIdx)) return existing;
        if (!EnsureDecoderOpen()) return nullptr;

        const int64_t targetStart = pageIdx * pageFrames_;
        const int64_t targetEnd = targetStart + pageFrames_;
        bool needPtsSync = false;

        if (pageIdx != nextSeqPage_ || eof_) {
            const double pageStartSec = static_cast<double>(targetStart) / static_cast<double>(sampleRate_);
            const double seekSec = std::max(0.0, pageStartSec - 0.15);
            const int64_t seekTs = (timeBase_.den > 0 && timeBase_.num > 0)
                                       ? static_cast<int64_t>(std::llround(seekSec / av_q2d(timeBase_)))
                                       : static_cast<int64_t>(std::llround(seekSec * static_cast<double>(AV_TIME_BASE)));
            av_seek_frame(fmt_, (timeBase_.den > 0) ? streamIdx_ : -1, seekTs, AVSEEK_FLAG_BACKWARD);
            avcodec_flush_buffers(ctx_);
            ResetResampler();
            pendingL_.clear();
            pendingR_.clear();
            eof_ = false;
            streamPosSample_ = static_cast<int64_t>(std::llround(seekSec * static_cast<double>(sampleRate_)));
            needPtsSync = true;
        }

        auto page = std::make_shared<AudioPage>();
        page->left.assign(static_cast<size_t>(pageFrames_), 0.0f);
        page->right.assign(static_cast<size_t>(pageFrames_), 0.0f);
        int64_t filled = 0;

        auto consumeSamples = [&](const float* sL, const float* sR, int got, bool saveOverflow) {
            if (got <= 0) return;
            const int64_t bufStart = streamPosSample_;
            const int64_t bufEnd = bufStart + got;
            streamPosSample_ = bufEnd;
            if (bufEnd <= targetStart) return;

            const int64_t ovStart = std::max(bufStart, targetStart);
            const int64_t ovEnd = std::min(bufEnd, targetEnd);
            if (ovEnd > ovStart) {
                const int64_t srcOff = ovStart - bufStart;
                const int64_t dstOff = ovStart - targetStart;
                const int64_t n = ovEnd - ovStart;
                std::memcpy(page->left.data() + dstOff, sL + srcOff, static_cast<size_t>(n) * sizeof(float));
                std::memcpy(page->right.data() + dstOff, sR + srcOff, static_cast<size_t>(n) * sizeof(float));
                filled = std::max(filled, dstOff + n);
            }
            if (saveOverflow && bufEnd > targetEnd) {
                const int64_t srcOff = std::max<int64_t>(0, targetEnd - bufStart);
                const int64_t n = bufEnd - (bufStart + srcOff);
                if (n > 0) {
                    pendingL_.insert(pendingL_.end(), sL + srcOff, sL + srcOff + n);
                    pendingR_.insert(pendingR_.end(), sR + srcOff, sR + srcOff + n);
                }
            }
        };

        // Drain leftover sequential samples from previous page first
        if (!pendingL_.empty()) {
            const int64_t prevCount = static_cast<int64_t>(pendingL_.size());
            std::vector<float> oldL = std::move(pendingL_);
            std::vector<float> oldR = std::move(pendingR_);
            pendingL_.clear();
            pendingR_.clear();
            // Roll streamPosSample_ back by prevCount so consumeSamples maps them cleanly
            streamPosSample_ -= prevCount;
            consumeSamples(oldL.data(), oldR.data(), static_cast<int>(prevCount), true);
        }

        std::vector<float> tmpL, tmpR;
        auto pushFrame = [&](const AVFrame* inFrame) {
            if (inFrame && needPtsSync) {
                const int64_t pts = (inFrame->pts != AV_NOPTS_VALUE) ? inFrame->pts : inFrame->best_effort_timestamp;
                if (pts != AV_NOPTS_VALUE && timeBase_.den > 0) {
                    const double sec = static_cast<double>(pts) * av_q2d(timeBase_);
                    streamPosSample_ = std::max<int64_t>(0, static_cast<int64_t>(std::llround(sec * static_cast<double>(sampleRate_))));
                }
                needPtsSync = false;
            }
            const int inSamples = inFrame ? inFrame->nb_samples : 0;
            const int maxOut = swr_get_out_samples(swr_, inSamples);
            if (maxOut <= 0) return;
            if (static_cast<int>(tmpL.size()) < maxOut) {
                tmpL.resize(maxOut);
                tmpR.resize(maxOut);
            }
            uint8_t* dst[2] = {
                reinterpret_cast<uint8_t*>(tmpL.data()),
                reinterpret_cast<uint8_t*>(tmpR.data())
            };
            const uint8_t** src = inFrame ? const_cast<const uint8_t**>(inFrame->extended_data) : nullptr;
            const int got = swr_convert(swr_, dst, maxOut, src, inSamples);
            if (got > 0) consumeSamples(tmpL.data(), tmpR.data(), got, true);
        };

        while (!eof_ && filled < pageFrames_ && !stop_.load(std::memory_order_acquire)) {
            const int rrc = av_read_frame(fmt_, pkt_);
            if (rrc < 0) {
                eof_ = true;
                avcodec_send_packet(ctx_, nullptr);
                while (avcodec_receive_frame(ctx_, frame_) == 0) {
                    pushFrame(frame_);
                    av_frame_unref(frame_);
                }
                pushFrame(nullptr);
                break;
            }
            if (pkt_->stream_index == streamIdx_) {
                if (avcodec_send_packet(ctx_, pkt_) == 0) {
                    while (avcodec_receive_frame(ctx_, frame_) == 0) {
                        pushFrame(frame_);
                        av_frame_unref(frame_);
                    }
                }
            }
            av_packet_unref(pkt_);
            if (streamPosSample_ > targetEnd + pageFrames_) break;
        }

        if (targetStart + filled > totalFrames_.load(std::memory_order_relaxed)) {
            totalFrames_.store(targetStart + filled, std::memory_order_relaxed);
        }
        nextSeqPage_ = pageIdx + 1;
        if (!stop_.load(std::memory_order_acquire)) {
            InsertPage(pageIdx, page);
        }
        return page;
    }

    void WorkerLoop() {
        while (!stop_.load(std::memory_order_acquire)) {
            int64_t jobPage = -1;
            {
                std::unique_lock<std::mutex> lk(queueMutex_);
                queueCv_.wait(lk, [this]() {
                    return stop_.load(std::memory_order_acquire) || !urgentQueue_.empty() || !prefetchQueue_.empty();
                });
                if (stop_.load(std::memory_order_acquire)) break;
                if (!urgentQueue_.empty()) {
                    jobPage = urgentQueue_.back(); // LIFO prefers latest scrub/playback position
                    urgentQueue_.pop_back();
                } else {
                    jobPage = prefetchQueue_.front(); // FIFO keeps sequential lookahead smooth
                    prefetchQueue_.pop_front();
                }
            }
            if (jobPage >= 0 && !HasPage(jobPage)) {
                (void)DecodePageSync(jobPage);
            }
        }
    }

    std::string path_;
    int32_t sampleRate_;
    int64_t pageFrames_;
    std::atomic<int64_t> totalFrames_;
    int32_t audioStreamOrdinal_ = 0;

    std::mutex cacheMutex_;
    std::list<std::pair<int64_t, std::shared_ptr<AudioPage>>> lru_;
    std::unordered_map<int64_t, decltype(lru_)::iterator> cacheMap_;

    std::mutex decMutex_;
    AVFormatContext* fmt_ = nullptr;
    AVCodecContext* ctx_ = nullptr;
    SwrContext* swr_ = nullptr;
    AVPacket* pkt_ = nullptr;
    AVFrame* frame_ = nullptr;
    int streamIdx_ = -1;
    AVRational timeBase_{ 1, 1000 };
    int64_t nextSeqPage_ = -1;
    int64_t streamPosSample_ = 0;
    std::vector<float> pendingL_;
    std::vector<float> pendingR_;
    bool eof_ = false;

    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::deque<int64_t> urgentQueue_;
    std::deque<int64_t> prefetchQueue_;
    std::atomic<bool> stop_{ false };
    std::thread worker_;
};

bool DecodedAudioBuffer::ReadRange(int64_t startFrame, uint32_t count, float* outL, float* outR, bool blocking) const {
    if (!outL || !outR || count == 0) return true;
    if (paged) {
        return paged->ReadRange(startFrame, count, outL, outR, blocking);
    }
    std::memset(outL, 0, count * sizeof(float));
    std::memset(outR, 0, count * sizeof(float));
    const int64_t n = static_cast<int64_t>(left.size());
    if (n <= 0) return false;
    const int64_t reqEnd = startFrame + static_cast<int64_t>(count);
    const int64_t s0 = std::max<int64_t>(0, startFrame);
    const int64_t s1 = std::min<int64_t>(n, reqEnd);
    if (s1 <= s0) return false;
    const size_t dstOff = static_cast<size_t>(s0 - startFrame);
    const size_t copyN = static_cast<size_t>(s1 - s0);
    std::memcpy(outL + dstOff, left.data() + s0, copyN * sizeof(float));
    std::memcpy(outR + dstOff, right.data() + s0, copyN * sizeof(float));
    return (s0 == startFrame && s1 == reqEnd);
}

bool DecodedAudioBuffer::TryReadCachedRange(int64_t startFrame, uint32_t count, float* outL, float* outR) const {
    if (!outL || !outR || count == 0) return false;
    if (paged) {
        return paged->TryReadCachedRange(startFrame, count, outL, outR);
    }
    const int64_t n = static_cast<int64_t>(left.size());
    if (startFrame < 0 || startFrame + static_cast<int64_t>(count) > n) return false;
    std::memcpy(outL, left.data() + startFrame, static_cast<size_t>(count) * sizeof(float));
    std::memcpy(outR, right.data() + startFrame, static_cast<size_t>(count) * sizeof(float));
    return true;
}

std::shared_ptr<DecodedAudioBuffer> OpenAudioForPlayback(
    const std::string& path,
    int32_t targetSampleRate,
    int32_t ramThresholdSec,
    bool forcePaged,
    int32_t audioStreamOrdinal)
{
    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0) return nullptr;
    if (avformat_find_stream_info(fmt, nullptr) < 0) {
        avformat_close_input(&fmt);
        return nullptr;
    }
    const int aIdx = FindNthAudioStreamIndex(fmt, audioStreamOrdinal);
    if (aIdx < 0) {
        avformat_close_input(&fmt);
        return nullptr;
    }
    double durSec = 0.0;
    const AVStream* st = fmt->streams[aIdx];
    if (st->duration > 0) {
        durSec = static_cast<double>(st->duration) * av_q2d(st->time_base);
    } else if (fmt->duration != AV_NOPTS_VALUE && fmt->duration > 0) {
        durSec = static_cast<double>(fmt->duration) / static_cast<double>(AV_TIME_BASE);
    }
    avformat_close_input(&fmt);

    if (!forcePaged && durSec > 0.0 && durSec <= static_cast<double>(ramThresholdSec)) {
        return DecodeAudioToStereoPcm(path, targetSampleRate, ramThresholdSec + 10, audioStreamOrdinal);
    }

    auto out = std::make_shared<DecodedAudioBuffer>();
    out->sampleRate = std::max(8000, targetSampleRate);
    out->channels = 2;
    const int64_t estFrames = (durSec > 0.0)
                                  ? static_cast<int64_t>(std::ceil(durSec * static_cast<double>(out->sampleRate)))
                                  : static_cast<int64_t>(out->sampleRate) * 60;
    out->totalFrames = estFrames;
    out->paged = std::make_shared<PagedAudioCache>(path, out->sampleRate, estFrames, audioStreamOrdinal);
    return out;
}

std::shared_ptr<WaveformPeakSet> StreamWaveformPeaksFromFile(
    const std::string& path,
    int32_t targetSampleRate,
    double bucketsPerSec,
    const std::function<bool()>& shouldCancel,
    const std::function<void(std::shared_ptr<const WaveformPeakSet>)>& onProgress,
    int32_t audioStreamOrdinal)
{
    if (targetSampleRate <= 0 || !(bucketsPerSec > 0.0)) return nullptr;
    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0) return nullptr;
    if (avformat_find_stream_info(fmt, nullptr) < 0) {
        avformat_close_input(&fmt);
        return nullptr;
    }
    const AVCodec* dec = nullptr;
    const int aIdx = FindNthAudioStreamIndex(fmt, audioStreamOrdinal, &dec);
    if (aIdx < 0 || !dec) {
        avformat_close_input(&fmt);
        return nullptr;
    }
    AVStream* st = fmt->streams[aIdx];
    AVCodecContext* ctx = avcodec_alloc_context3(dec);
    if (!ctx || avcodec_parameters_to_context(ctx, st->codecpar) < 0 || avcodec_open2(ctx, dec, nullptr) < 0) {
        if (ctx) avcodec_free_context(&ctx);
        avformat_close_input(&fmt);
        return nullptr;
    }
    AVChannelLayout outLayout{};
    av_channel_layout_default(&outLayout, 2);
    SwrContext* swr = nullptr;
    if (swr_alloc_set_opts2(&swr, &outLayout, AV_SAMPLE_FMT_FLTP, targetSampleRate,
                            &ctx->ch_layout, ctx->sample_fmt, ctx->sample_rate, 0, nullptr) < 0 ||
        swr_init(swr) < 0) {
        if (swr) swr_free(&swr);
        av_channel_layout_uninit(&outLayout);
        avcodec_free_context(&ctx);
        avformat_close_input(&fmt);
        return nullptr;
    }

    auto result = std::make_shared<WaveformPeakSet>();
    result->bucketsPerSec = bucketsPerSec;
    const size_t samplesPerBucket = std::max<size_t>(
        1, static_cast<size_t>(std::llround(static_cast<double>(targetSampleRate) / bucketsPerSec)));

    float curMinL = 0.0f, curMaxL = 0.0f, curMinR = 0.0f, curMaxR = 0.0f;
    size_t curCount = 0;
    auto pushBucket = [&]() {
        result->peaks.push_back({ curMinL, curMaxL, curMinR, curMaxR, std::min(curMinL, curMinR), std::max(curMaxL, curMaxR) });
        curMinL = curMaxL = curMinR = curMaxR = 0.0f;
        curCount = 0;
    };

    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    std::vector<float> tmpL, tmpR;
    auto lastPublish = std::chrono::steady_clock::now();

    auto accumulateResampled = [&](const AVFrame* inFrame) {
        const int inSamples = inFrame ? inFrame->nb_samples : 0;
        const int maxOut = swr_get_out_samples(swr, inSamples);
        if (maxOut <= 0) return;
        if (static_cast<int>(tmpL.size()) < maxOut) {
            tmpL.resize(maxOut);
            tmpR.resize(maxOut);
        }
        uint8_t* dst[2] = {
            reinterpret_cast<uint8_t*>(tmpL.data()),
            reinterpret_cast<uint8_t*>(tmpR.data())
        };
        const uint8_t** src = inFrame ? const_cast<const uint8_t**>(inFrame->extended_data) : nullptr;
        const int got = swr_convert(swr, dst, maxOut, src, inSamples);
        for (int i = 0; i < got; ++i) {
            const float l = tmpL[i];
            const float r = tmpR[i];
            if (l < curMinL) curMinL = l;
            if (l > curMaxL) curMaxL = l;
            if (r < curMinR) curMinR = r;
            if (r > curMaxR) curMaxR = r;
            if (++curCount >= samplesPerBucket) pushBucket();
        }
    };

    bool cancelled = false;
    uint32_t pktCounter = 0;
    while (av_read_frame(fmt, pkt) >= 0) {
        if ((++pktCounter & 63u) == 0u) {
            if (shouldCancel && shouldCancel()) {
                cancelled = true;
                av_packet_unref(pkt);
                break;
            }
            if (onProgress) {
                const auto now = std::chrono::steady_clock::now();
                if (now - lastPublish >= std::chrono::milliseconds(250)) {
                    lastPublish = now;
                    onProgress(std::make_shared<WaveformPeakSet>(*result));
                }
            }
        }
        if (pkt->stream_index == aIdx) {
            if (avcodec_send_packet(ctx, pkt) == 0) {
                while (avcodec_receive_frame(ctx, frame) == 0) {
                    accumulateResampled(frame);
                    av_frame_unref(frame);
                }
            }
        }
        av_packet_unref(pkt);
    }
    if (!cancelled) {
        avcodec_send_packet(ctx, nullptr);
        while (avcodec_receive_frame(ctx, frame) == 0) {
            accumulateResampled(frame);
            av_frame_unref(frame);
        }
        accumulateResampled(nullptr);
        if (curCount > 0) pushBucket();
        if (onProgress) {
            onProgress(std::make_shared<WaveformPeakSet>(*result));
        }
    }

    av_frame_free(&frame);
    av_packet_free(&pkt);
    swr_free(&swr);
    av_channel_layout_uninit(&outLayout);
    avcodec_free_context(&ctx);
    avformat_close_input(&fmt);
    return cancelled ? nullptr : result;
}

std::vector<std::shared_ptr<WaveformPeakSet>> StreamAllWaveformPeaksFromFile(
    const std::string& path,
    int32_t targetSampleRate,
    double bucketsPerSec,
    const std::function<bool()>& shouldCancel,
    const std::function<void(int32_t streamOrdinal, std::shared_ptr<const WaveformPeakSet>)>& onProgress)
{
    if (targetSampleRate <= 0 || !(bucketsPerSec > 0.0)) return {};
    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0) return {};
    if (avformat_find_stream_info(fmt, nullptr) < 0) {
        avformat_close_input(&fmt);
        return {};
    }

    const size_t samplesPerBucket = std::max<size_t>(
        1, static_cast<size_t>(std::llround(static_cast<double>(targetSampleRate) / bucketsPerSec)));

    struct StreamBuilder {
        int avStreamIdx = -1;
        int32_t ordinal = 0;
        AVCodecContext* ctx = nullptr;
        SwrContext* swr = nullptr;
        std::shared_ptr<WaveformPeakSet> result;
        float curMinL = 0.0f, curMaxL = 0.0f, curMinR = 0.0f, curMaxR = 0.0f;
        size_t curCount = 0;
        std::vector<float> tmpL, tmpR;

        void PushBucket() {
            result->peaks.push_back({ curMinL, curMaxL, curMinR, curMaxR, std::min(curMinL, curMinR), std::max(curMaxL, curMaxR) });
            curMinL = curMaxL = curMinR = curMaxR = 0.0f;
            curCount = 0;
        }
        void Accumulate(const AVFrame* inFrame, size_t spb) {
            if (!swr) return;
            const int inSamples = inFrame ? inFrame->nb_samples : 0;
            const int maxOut = swr_get_out_samples(swr, inSamples);
            if (maxOut <= 0) return;
            if (static_cast<int>(tmpL.size()) < maxOut) {
                tmpL.resize(maxOut);
                tmpR.resize(maxOut);
            }
            uint8_t* dst[2] = {
                reinterpret_cast<uint8_t*>(tmpL.data()),
                reinterpret_cast<uint8_t*>(tmpR.data())
            };
            const uint8_t** src = inFrame ? const_cast<const uint8_t**>(inFrame->extended_data) : nullptr;
            const int got = swr_convert(swr, dst, maxOut, src, inSamples);
            for (int i = 0; i < got; ++i) {
                const float l = tmpL[i];
                const float r = tmpR[i];
                if (l < curMinL) curMinL = l;
                if (l > curMaxL) curMaxL = l;
                if (r < curMinR) curMinR = r;
                if (r > curMaxR) curMaxR = r;
                if (++curCount >= spb) PushBucket();
            }
        }
        void Cleanup() {
            if (swr) swr_free(&swr);
            if (ctx) avcodec_free_context(&ctx);
        }
    };

    AVChannelLayout outLayout{};
    av_channel_layout_default(&outLayout, 2);

    std::vector<StreamBuilder> builders;
    std::unordered_map<int, size_t> streamToBuilder;
    int32_t ordinal = 0;
    for (unsigned int i = 0; i < fmt->nb_streams; ++i) {
        AVStream* st = fmt->streams[i];
        if (!st || !st->codecpar || st->codecpar->codec_type != AVMEDIA_TYPE_AUDIO) continue;
        const int32_t curOrd = ordinal++;
        const AVCodec* dec = avcodec_find_decoder(st->codecpar->codec_id);
        if (!dec) continue;
        AVCodecContext* ctx = avcodec_alloc_context3(dec);
        if (!ctx || avcodec_parameters_to_context(ctx, st->codecpar) < 0 || avcodec_open2(ctx, dec, nullptr) < 0) {
            if (ctx) avcodec_free_context(&ctx);
            continue;
        }
        SwrContext* swr = nullptr;
        if (swr_alloc_set_opts2(&swr, &outLayout, AV_SAMPLE_FMT_FLTP, targetSampleRate,
                                &ctx->ch_layout, ctx->sample_fmt, ctx->sample_rate, 0, nullptr) < 0 ||
            swr_init(swr) < 0) {
            if (swr) swr_free(&swr);
            avcodec_free_context(&ctx);
            continue;
        }
        StreamBuilder b;
        b.avStreamIdx = static_cast<int>(i);
        b.ordinal = curOrd;
        b.ctx = ctx;
        b.swr = swr;
        b.result = std::make_shared<WaveformPeakSet>();
        b.result->bucketsPerSec = bucketsPerSec;
        streamToBuilder[b.avStreamIdx] = builders.size();
        builders.push_back(std::move(b));
    }

    av_channel_layout_uninit(&outLayout);
    if (builders.empty()) {
        avformat_close_input(&fmt);
        return {};
    }

    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    auto lastPublish = std::chrono::steady_clock::now();
    bool cancelled = false;
    uint32_t pktCounter = 0;

    while (av_read_frame(fmt, pkt) >= 0) {
        if ((++pktCounter & 63u) == 0u) {
            if (shouldCancel && shouldCancel()) {
                cancelled = true;
                av_packet_unref(pkt);
                break;
            }
            if (onProgress) {
                const auto now = std::chrono::steady_clock::now();
                if (now - lastPublish >= std::chrono::milliseconds(250)) {
                    lastPublish = now;
                    for (const auto& b : builders) {
                        onProgress(b.ordinal, std::make_shared<WaveformPeakSet>(*b.result));
                    }
                }
            }
        }
        auto it = streamToBuilder.find(pkt->stream_index);
        if (it != streamToBuilder.end()) {
            StreamBuilder& b = builders[it->second];
            if (avcodec_send_packet(b.ctx, pkt) == 0) {
                while (avcodec_receive_frame(b.ctx, frame) == 0) {
                    b.Accumulate(frame, samplesPerBucket);
                    av_frame_unref(frame);
                }
            }
        }
        av_packet_unref(pkt);
    }

    std::vector<std::shared_ptr<WaveformPeakSet>> out(static_cast<size_t>(std::max<int32_t>(0, ordinal)));
    if (!cancelled) {
        for (auto& b : builders) {
            avcodec_send_packet(b.ctx, nullptr);
            while (avcodec_receive_frame(b.ctx, frame) == 0) {
                b.Accumulate(frame, samplesPerBucket);
                av_frame_unref(frame);
            }
            b.Accumulate(nullptr, samplesPerBucket);
            if (b.curCount > 0) b.PushBucket();
            if (onProgress) {
                onProgress(b.ordinal, std::make_shared<WaveformPeakSet>(*b.result));
            }
            if (b.ordinal >= 0 && static_cast<size_t>(b.ordinal) < out.size()) {
                out[static_cast<size_t>(b.ordinal)] = std::move(b.result);
            }
        }
    }

    av_frame_free(&frame);
    av_packet_free(&pkt);
    for (auto& b : builders) b.Cleanup();
    avformat_close_input(&fmt);
    return cancelled ? std::vector<std::shared_ptr<WaveformPeakSet>>{} : out;
}

std::vector<WaveformPeak> ComputeWaveformPeaks(const DecodedAudioBuffer& pcm, double bucketsPerSec) {
    const size_t total = pcm.FrameCount();
    if (total == 0 || pcm.sampleRate <= 0 || !(bucketsPerSec > 0.0)) return {};
    const size_t samplesPerBucket = std::max<size_t>(
        1, static_cast<size_t>(std::llround(static_cast<double>(pcm.sampleRate) / bucketsPerSec)));
    const size_t numBuckets = (total + samplesPerBucket - 1) / samplesPerBucket;
    std::vector<WaveformPeak> peaks(numBuckets);
    for (size_t b = 0; b < numBuckets; ++b) {
        const size_t start = b * samplesPerBucket;
        const size_t end = std::min(total, start + samplesPerBucket);
        float mnL = 0.0f, mxL = 0.0f, mnR = 0.0f, mxR = 0.0f;
        for (size_t i = start; i < end; ++i) {
            const float l = pcm.left[i];
            const float r = pcm.right[i];
            if (l < mnL) mnL = l;
            if (l > mxL) mxL = l;
            if (r < mnR) mnR = r;
            if (r > mxR) mxR = r;
        }
        peaks[b] = { mnL, mxL, mnR, mxR, std::min(mnL, mnR), std::max(mxL, mxR) };
    }
    return peaks;
}

StereoColumnPeak SampleStereoWaveformColumn(
    const DecodedAudioBuffer* pcm,
    const std::vector<WaveformPeak>* peaks,
    double bucketsPerSec,
    double t0Sec,
    double t1Sec,
    float linearGain)
{
    StereoColumnPeak out;
    if (linearGain <= 1e-5f) return out;
    const double loSec = std::min(t0Sec, t1Sec);
    const double hiSec = std::max(t0Sec, t1Sec);

    bool sampled = false;
    if (pcm && pcm->sampleRate > 0 && pcm->FrameCount() > 0) {
        const size_t nFrames = pcm->FrameCount();
        const int64_t raw0 = static_cast<int64_t>(std::floor(loSec * static_cast<double>(pcm->sampleRate)));
        const int64_t raw1 = static_cast<int64_t>(std::ceil(hiSec * static_cast<double>(pcm->sampleRate)));
        if (raw1 >= 0 && raw0 < static_cast<int64_t>(nFrames)) {
            const size_t s0 = static_cast<size_t>(std::clamp<int64_t>(raw0, 0, static_cast<int64_t>(nFrames - 1)));
            const size_t s1 = static_cast<size_t>(std::clamp<int64_t>(raw1, static_cast<int64_t>(s0), static_cast<int64_t>(nFrames - 1)));
            const size_t count = s1 - s0 + 1;
            if (count <= 513) {
                float tmpL[513];
                float tmpR[513];
                if (pcm->TryReadCachedRange(static_cast<int64_t>(s0), static_cast<uint32_t>(count), tmpL, tmpR)) {
                    float mnL = tmpL[0], mxL = tmpL[0];
                    float mnR = tmpR[0], mxR = tmpR[0];
                    for (size_t i = 1; i < count; ++i) {
                        const float l = tmpL[i];
                        const float r = tmpR[i];
                        if (l < mnL) mnL = l;
                        if (l > mxL) mxL = l;
                        if (r < mnR) mnR = r;
                        if (r > mxR) mxR = r;
                    }
                    out.minL = mnL; out.maxL = mxL;
                    out.minR = mnR; out.maxR = mxR;
                    sampled = true;
                }
            }
        }
    }

    if (!sampled && peaks && !peaks->empty() && bucketsPerSec > 0.0) {
        const size_t nB = peaks->size();
        const int64_t raw0 = static_cast<int64_t>(std::floor(loSec * bucketsPerSec));
        const int64_t raw1 = static_cast<int64_t>(std::ceil(hiSec * bucketsPerSec));
        if (raw1 >= 0 && raw0 < static_cast<int64_t>(nB)) {
            const size_t b0 = static_cast<size_t>(std::clamp<int64_t>(raw0, 0, static_cast<int64_t>(nB - 1)));
            const size_t b1 = static_cast<size_t>(std::clamp<int64_t>(raw1, static_cast<int64_t>(b0), static_cast<int64_t>(nB - 1)));
            const size_t span = b1 - b0 + 1;
            const size_t step = std::max<size_t>(1, span / 256);
            float mnL = (*peaks)[b0].minL, mxL = (*peaks)[b0].maxL;
            float mnR = (*peaks)[b0].minR, mxR = (*peaks)[b0].maxR;
            for (size_t b = b0 + step; b <= b1; b += step) {
                const auto& pk = (*peaks)[b];
                if (pk.minL < mnL) mnL = pk.minL;
                if (pk.maxL > mxL) mxL = pk.maxL;
                if (pk.minR < mnR) mnR = pk.minR;
                if (pk.maxR > mxR) mxR = pk.maxR;
            }
            if (b1 > b0) {
                const auto& pk = (*peaks)[b1];
                if (pk.minL < mnL) mnL = pk.minL;
                if (pk.maxL > mxL) mxL = pk.maxL;
                if (pk.minR < mnR) mnR = pk.minR;
                if (pk.maxR > mxR) mxR = pk.maxR;
            }
            out.minL = mnL; out.maxL = mxL;
            out.minR = mnR; out.maxR = mxR;
            sampled = true;
        }
    }

    if (!sampled) return out;
    out.minL *= linearGain; out.maxL *= linearGain;
    out.minR *= linearGain; out.maxR *= linearGain;
    out.clipped = (out.maxL > 0.995f || out.minL < -0.995f || out.maxR > 0.995f || out.minR < -0.995f);
    out.minL = std::clamp(out.minL, -1.0f, 1.0f);
    out.maxL = std::clamp(out.maxL, -1.0f, 1.0f);
    out.minR = std::clamp(out.minR, -1.0f, 1.0f);
    out.maxR = std::clamp(out.maxR, -1.0f, 1.0f);
    return out;
}

struct VideoDecoderPool::GpuSurfacePool : std::enable_shared_from_this<VideoDecoderPool::GpuSurfacePool> {
    struct Surface {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> ySrv;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> uvSrv;
        UINT width = 0;
        UINT height = 0;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    };

    static constexpr size_t kMaxIdleSurfaces = 64;
    std::mutex mutex;
    std::vector<Surface> idle;
    bool cleared = false;

    std::shared_ptr<Surface> Acquire(ID3D11Device* dev, UINT w, UINT h, DXGI_FORMAT fmt) {
        if (!dev) return nullptr;
        Surface s;
        bool reused = false;
        {
            std::lock_guard<std::mutex> lk(mutex);
            for (auto it = idle.begin(); it != idle.end(); ++it) {
                if (it->width == w && it->height == h && it->format == fmt) {
                    s = std::move(*it);
                    idle.erase(it);
                    reused = true;
                    break;
                }
            }
        }
        if (!reused) {
            D3D11_TEXTURE2D_DESC dd{};
            dd.Width = w;
            dd.Height = h;
            dd.MipLevels = 1;
            dd.ArraySize = 1;
            dd.Format = fmt;
            dd.SampleDesc.Count = 1;
            dd.Usage = D3D11_USAGE_DEFAULT;
            dd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(dev->CreateTexture2D(&dd, nullptr, &s.tex))) return nullptr;

            const bool is10 = (fmt == DXGI_FORMAT_P010);
            D3D11_SHADER_RESOURCE_VIEW_DESC yDesc{};
            yDesc.Format = is10 ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM;
            yDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            yDesc.Texture2D.MipLevels = 1;

            D3D11_SHADER_RESOURCE_VIEW_DESC uvDesc{};
            uvDesc.Format = is10 ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM;
            uvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            uvDesc.Texture2D.MipLevels = 1;

            if (FAILED(dev->CreateShaderResourceView(s.tex.Get(), &yDesc, &s.ySrv)) ||
                FAILED(dev->CreateShaderResourceView(s.tex.Get(), &uvDesc, &s.uvSrv))) {
                return nullptr;
            }
            s.width = w;
            s.height = h;
            s.format = fmt;
        }
        std::weak_ptr<GpuSurfacePool> wp = weak_from_this();
        return std::shared_ptr<Surface>(new Surface(std::move(s)), [wp](Surface* ptr) {
            if (!ptr) return;
            if (auto sp = wp.lock()) {
                std::lock_guard<std::mutex> lk(sp->mutex);
                if (!sp->cleared && sp->idle.size() < kMaxIdleSurfaces) {
                    sp->idle.push_back(std::move(*ptr));
                }
            }
            delete ptr;
        });
    }

    void Clear() {
        std::lock_guard<std::mutex> lk(mutex);
        cleared = true;
        idle.clear();
    }

    void Reset() {
        std::lock_guard<std::mutex> lk(mutex);
        cleared = false;
        idle.clear();
    }
};

struct VideoDecoderPool::AssetDecoder {
    AVFormatContext* fmt = nullptr;
    AVCodecContext* ctx = nullptr;
    AVBufferRef* hwDeviceCtx = nullptr;
    SwsContext* sws = nullptr;
    AVPacket* pkt = nullptr;
    AVFrame* frame = nullptr;
    AVFrame* swFrame = nullptr;
    int streamIdx = -1;
    AVRational timeBase{ 1, 1000 };
    int64_t lastPtsTicks = -1;
    bool isStill = false;
    std::shared_ptr<DecodedFrame> stillFrame;
    int32_t swsSrcW = 0, swsSrcH = 0, swsSrcFmt = -1, swsDstW = 0, swsDstH = 0;
    std::mutex mutex;

    ~AssetDecoder() {
        if (sws) sws_freeContext(sws);
        if (swFrame) av_frame_free(&swFrame);
        if (frame) av_frame_free(&frame);
        if (pkt) av_packet_free(&pkt);
        if (ctx) avcodec_free_context(&ctx);
        if (hwDeviceCtx) av_buffer_unref(&hwDeviceCtx);
        if (fmt) avformat_close_input(&fmt);
    }

    bool Open(const MediaAsset& asset, AVBufferRef* sharedHw) {
        isStill = asset.isStill;
        if (avformat_open_input(&fmt, asset.path.c_str(), nullptr, nullptr) < 0) return false;
        if (avformat_find_stream_info(fmt, nullptr) < 0) return false;
        const AVCodec* dec = nullptr;
        streamIdx = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &dec, 0);
        if (streamIdx < 0 || !dec) return false;
        timeBase = fmt->streams[streamIdx]->time_base;

        ctx = avcodec_alloc_context3(dec);
        if (!ctx) return false;
        if (avcodec_parameters_to_context(ctx, fmt->streams[streamIdx]->codecpar) < 0) return false;
        ctx->thread_count = 0; // auto multi-thread

        // Use shared compositor D3D11 device for zero-copy D3D11VA decode; fall back cleanly to software.
        bool usingHw = false;
        if (!isStill && dec->type == AVMEDIA_TYPE_VIDEO) {
            if (sharedHw) {
                ctx->hw_device_ctx = av_buffer_ref(sharedHw);
                ctx->get_format = SelectD3D11Format;
                usingHw = true;
            } else {
                AVBufferRef* dev = nullptr;
                if (av_hwdevice_ctx_create(&dev, AV_HWDEVICE_TYPE_D3D11VA, nullptr, nullptr, 0) >= 0) {
                    hwDeviceCtx = dev;
                    ctx->hw_device_ctx = av_buffer_ref(hwDeviceCtx);
                    ctx->get_format = SelectD3D11Format;
                    usingHw = true;
                }
            }
        }
        if (avcodec_open2(ctx, dec, nullptr) < 0) {
            if (usingHw) {
                if (hwDeviceCtx) av_buffer_unref(&hwDeviceCtx);
                avcodec_free_context(&ctx);
                ctx = avcodec_alloc_context3(dec);
                if (!ctx || avcodec_parameters_to_context(ctx, fmt->streams[streamIdx]->codecpar) < 0) return false;
                ctx->thread_count = 0;
                if (avcodec_open2(ctx, dec, nullptr) < 0) return false;
            } else {
                return false;
            }
        }
        pkt = av_packet_alloc();
        frame = av_frame_alloc();
        swFrame = av_frame_alloc();
        return pkt && frame && swFrame;
    }

    std::shared_ptr<DecodedFrame> ConvertFrame(
        AVFrame* f,
        int32_t maxDim,
        TickTime ptsTicks,
        bool forceCpuBgra,
        ID3D11Device* d3dDev,
        ID3D11DeviceContext* d3dCtx,
        VideoDecoderPool::GpuSurfacePool* surfPool,
        std::atomic<uint64_t>& gpuCnt,
        std::atomic<uint64_t>& cpuCnt)
    {
        // Zero-copy D3D11VA GPU path: copy decoder slice to pooled NV12/P010 texture in VRAM.
        if (!forceCpuBgra && f->format == AV_PIX_FMT_D3D11 && d3dDev && d3dCtx && f->data[0]) {
            auto* srcTex = reinterpret_cast<ID3D11Texture2D*>(f->data[0]);
            const UINT sliceIdx = static_cast<UINT>(reinterpret_cast<intptr_t>(f->data[1]));
            D3D11_TEXTURE2D_DESC sd{};
            srcTex->GetDesc(&sd);
            if (sd.Format == DXGI_FORMAT_NV12 || sd.Format == DXGI_FORMAT_P010) {
                const UINT w = std::min<UINT>(sd.Width, static_cast<UINT>(std::max(2, f->width))) & ~1u;
                const UINT h = std::min<UINT>(sd.Height, static_cast<UINT>(std::max(2, f->height))) & ~1u;
                const bool is10 = (sd.Format == DXGI_FORMAT_P010);

                if (surfPool) {
                    if (auto surf = surfPool->Acquire(d3dDev, w, h, sd.Format)) {
                        D3D11_BOX box{ 0, 0, 0, w, h, 1 };
                        d3dCtx->CopySubresourceRegion(surf->tex.Get(), 0, 0, 0, 0, srcTex, sliceIdx, &box);
                        auto out = std::make_shared<DecodedFrame>();
                        out->width = static_cast<int32_t>(w);
                        out->height = static_cast<int32_t>(h);
                        out->pts = ptsTicks;
                        out->gpuTex = surf->tex;
                        out->ySrv = surf->ySrv;
                        out->uvSrv = surf->uvSrv;
                        out->poolLease = std::move(surf);
                        out->is10Bit = is10;
                        gpuCnt.fetch_add(1, std::memory_order_relaxed);
                        return out;
                    }
                }
            }
        }

        // Software fallback / CPU BGRA path (export, thumbnails, non-NV12 codecs).
        AVFrame* src = f;
        if (f->format == AV_PIX_FMT_D3D11 || f->hw_frames_ctx != nullptr) {
            av_frame_unref(swFrame);
            if (av_hwframe_transfer_data(swFrame, f, 0) < 0) return nullptr;
            src = swFrame;
        }
        if (src->width <= 0 || src->height <= 0) return nullptr;
        int32_t dstW = src->width;
        int32_t dstH = src->height;
        if (maxDim > 0 && std::max(dstW, dstH) > maxDim) {
            const double scale = static_cast<double>(maxDim) / static_cast<double>(std::max(dstW, dstH));
            dstW = std::max(2, static_cast<int32_t>(std::llround(dstW * scale)) & ~1);
            dstH = std::max(2, static_cast<int32_t>(std::llround(dstH * scale)) & ~1);
        }
        if (!sws || swsSrcW != src->width || swsSrcH != src->height ||
            swsSrcFmt != src->format || swsDstW != dstW || swsDstH != dstH) {
            if (sws) sws_freeContext(sws);
            sws = sws_getContext(src->width, src->height, static_cast<AVPixelFormat>(src->format),
                                 dstW, dstH, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
            swsSrcW = src->width;
            swsSrcH = src->height;
            swsSrcFmt = src->format;
            swsDstW = dstW;
            swsDstH = dstH;
        }
        if (!sws) return nullptr;
        auto out = std::make_shared<DecodedFrame>();
        out->width = dstW;
        out->height = dstH;
        out->pts = ptsTicks;
        out->bgra.resize(static_cast<size_t>(dstW) * static_cast<size_t>(dstH) * 4u);
        uint8_t* dstData[4] = { out->bgra.data(), nullptr, nullptr, nullptr };
        int dstLine[4] = { dstW * 4, 0, 0, 0 };
        sws_scale(sws, src->data, src->linesize, 0, src->height, dstData, dstLine);
        cpuCnt.fetch_add(1, std::memory_order_relaxed);
        return out;
    }

    std::shared_ptr<DecodedFrame> DecodeAt(
        TickTime mediaTick,
        Rational fps,
        int32_t maxDim,
        bool forceCpuBgra,
        ID3D11Device* d3dDev,
        ID3D11DeviceContext* d3dCtx,
        VideoDecoderPool::GpuSurfacePool* surfPool,
        std::atomic<uint64_t>& gpuCnt,
        std::atomic<uint64_t>& cpuCnt,
        const std::function<void(int64_t bucket, std::shared_ptr<DecodedFrame>)>& onExtraFrame = nullptr)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!fmt || !ctx || streamIdx < 0) return nullptr;

        if (isStill && stillFrame) {
            const bool compat = forceCpuBgra ? !stillFrame->bgra.empty() : true;
            if (compat && (maxDim <= 0 || std::max(stillFrame->width, stillFrame->height) <= maxDim)) {
                return stillFrame;
            }
        }

        const TickTime frameDur = FrameDurationTicks(fps);
        const bool needSeek = !isStill && (lastPtsTicks < 0 || mediaTick < lastPtsTicks - frameDur / 2 ||
                                           mediaTick > lastPtsTicks + frameDur * 24);
        if (needSeek) {
            const int64_t targetTs = static_cast<int64_t>(
                std::llround(TicksToSeconds(std::max<TickTime>(0, mediaTick)) / av_q2d(timeBase)));
            av_seek_frame(fmt, streamIdx, targetTs, AVSEEK_FLAG_BACKWARD);
            avcodec_flush_buffers(ctx);
            lastPtsTicks = -1;
        }

        std::shared_ptr<DecodedFrame> best;
        bool reached = false;
        int safetyPackets = 0;

        while (!reached && safetyPackets < 2400) {
            const int rrc = av_read_frame(fmt, pkt);
            if (rrc < 0) {
                avcodec_send_packet(ctx, nullptr);
                while (avcodec_receive_frame(ctx, frame) == 0) {
                    const int64_t rawPts = (frame->best_effort_timestamp != AV_NOPTS_VALUE)
                                               ? frame->best_effort_timestamp
                                               : 0;
                    const TickTime fTicks = SecondsToTicks(static_cast<double>(rawPts) * av_q2d(timeBase));
                    lastPtsTicks = fTicks;
                    best = ConvertFrame(frame, maxDim, fTicks, forceCpuBgra, d3dDev, d3dCtx, surfPool, gpuCnt, cpuCnt);
                    av_frame_unref(frame);
                }
                break;
            }
            if (pkt->stream_index != streamIdx) {
                av_packet_unref(pkt);
                continue;
            }
            ++safetyPackets;
            const int src = avcodec_send_packet(ctx, pkt);
            av_packet_unref(pkt);
            if (src < 0 && src != AVERROR(EAGAIN)) continue;

            while (avcodec_receive_frame(ctx, frame) == 0) {
                const int64_t rawPts = (frame->best_effort_timestamp != AV_NOPTS_VALUE)
                                           ? frame->best_effort_timestamp
                                           : 0;
                const TickTime fTicks = SecondsToTicks(static_cast<double>(rawPts) * av_q2d(timeBase));
                lastPtsTicks = fTicks;
                if (isStill || fTicks + frameDur / 2 >= mediaTick) {
                    best = ConvertFrame(frame, maxDim, fTicks, forceCpuBgra, d3dDev, d3dCtx, surfPool, gpuCnt, cpuCnt);
                    if (isStill) stillFrame = best;
                    av_frame_unref(frame);
                    reached = true;
                    break;
                }
                // During playback, cache near-target intermediate frames instead of discarding them.
                if (onExtraFrame && fTicks < mediaTick && (mediaTick - fTicks) <= frameDur * 8) {
                    if (auto extra = ConvertFrame(frame, maxDim, fTicks, forceCpuBgra, d3dDev, d3dCtx, surfPool, gpuCnt, cpuCnt)) {
                        const int64_t bucket = TicksToFrame(std::max<TickTime>(0, fTicks), fps);
                        onExtraFrame(bucket, std::move(extra));
                    }
                }
                av_frame_unref(frame);
            }
        }
        return best;
    }
};

VideoDecoderPool::VideoDecoderPool(size_t maxCachedFrames)
    : maxCachedFrames_(std::max<size_t>(16, maxCachedFrames))
    , surfacePool_(std::make_shared<GpuSurfacePool>())
    , worker_(&VideoDecoderPool::WorkerLoop, this)
{
}

VideoDecoderPool::~VideoDecoderPool() {
    stop_.store(true, std::memory_order_release);
    queueCv_.notify_all();
    if (worker_.joinable()) worker_.join();
    Clear();
    if (surfacePool_) surfacePool_->Clear();
    std::lock_guard<std::mutex> lock(hwMutex_);
    if (sharedHwDeviceCtx_) {
        AVBufferRef* ref = static_cast<AVBufferRef*>(sharedHwDeviceCtx_);
        av_buffer_unref(&ref);
        sharedHwDeviceCtx_ = nullptr;
    }
    d3dMt_.Reset();
    d3dCtx_.Reset();
    d3dDevice_.Reset();
}

void VideoDecoderPool::AttachD3D11Device(ID3D11Device* device, ID3D11DeviceContext* ctx) {
    Clear();
    if (surfacePool_) surfacePool_->Clear();
    std::lock_guard<std::mutex> lock(hwMutex_);
    if (sharedHwDeviceCtx_) {
        AVBufferRef* ref = static_cast<AVBufferRef*>(sharedHwDeviceCtx_);
        av_buffer_unref(&ref);
        sharedHwDeviceCtx_ = nullptr;
    }
    d3dMt_.Reset();
    d3dCtx_.Reset();
    d3dDevice_.Reset();
    d3dDevice_ = device;
    d3dCtx_ = ctx;
    if (surfacePool_) surfacePool_->Reset();
    if (!device || !ctx) return;

    if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&d3dMt_))) && d3dMt_) {
        d3dMt_->SetMultithreadProtected(TRUE);
    }

    AVBufferRef* devRef = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
    if (!devRef) return;
    auto* hwDev = reinterpret_cast<AVHWDeviceContext*>(devRef->data);
    auto* d3dHw = static_cast<AVD3D11VADeviceContext*>(hwDev->hwctx);
    d3dHw->device = device;
    d3dHw->device->AddRef();
    d3dHw->device_context = ctx;
    d3dHw->device_context->AddRef();
    if (d3dMt_) {
        d3dHw->lock_ctx = d3dMt_.Get();
        d3dHw->lock = &D3d11VaLock;
        d3dHw->unlock = &D3d11VaUnlock;
    }
    if (av_hwdevice_ctx_init(devRef) == 0) {
        sharedHwDeviceCtx_ = devRef;
    } else {
        av_buffer_unref(&devRef);
    }
}

VideoDecoderPool::CacheKey VideoDecoderPool::MakeKey(const MediaAsset& asset, TickTime mediaTick, int32_t maxDim) const {
    const int64_t bucket = asset.isStill ? 0 : TicksToFrame(std::max<TickTime>(0, mediaTick), asset.fps);
    return { asset.id, bucket, maxDim };
}

std::shared_ptr<DecodedFrame> VideoDecoderPool::LookupCache(const CacheKey& key) {
    std::lock_guard<std::mutex> lock(cacheMutex_);
    auto it = cacheMap_.find(key);
    if (it == cacheMap_.end()) return nullptr;
    lru_.splice(lru_.begin(), lru_, it->second);
    return it->second->second;
}

std::shared_ptr<DecodedFrame> VideoDecoderPool::FindNearestCached(EntityId assetId, int64_t frameBucket, int32_t maxDim) {
    std::lock_guard<std::mutex> lock(cacheMutex_);
    std::shared_ptr<DecodedFrame> best;
    int64_t bestDist = INT64_MAX;
    for (const auto& kv : lru_) {
        if (kv.first.assetId == assetId && kv.first.maxDim == maxDim) {
            const int64_t d = std::llabs(kv.first.frameBucket - frameBucket);
            if (d < bestDist) {
                bestDist = d;
                best = kv.second;
            }
        }
    }
    return best;
}

void VideoDecoderPool::InsertCache(const CacheKey& key, std::shared_ptr<DecodedFrame> frame) {
    if (!frame) return;
    std::lock_guard<std::mutex> lock(cacheMutex_);
    auto it = cacheMap_.find(key);
    if (it != cacheMap_.end()) {
        it->second->second = std::move(frame);
        lru_.splice(lru_.begin(), lru_, it->second);
        return;
    }
    lru_.emplace_front(key, std::move(frame));
    cacheMap_[key] = lru_.begin();
    while (lru_.size() > maxCachedFrames_) {
        const auto& last = lru_.back();
        cacheMap_.erase(last.first);
        lru_.pop_back();
    }
}

std::shared_ptr<DecodedFrame> VideoDecoderPool::DecodeInternal(
    const MediaAsset& asset,
    TickTime mediaTick,
    int32_t maxDim,
    bool forceCpuBgra,
    bool cacheIntermediates)
{
    AVBufferRef* sharedHw = nullptr;
    Microsoft::WRL::ComPtr<ID3D11Device> dev;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> ctx;
    Microsoft::WRL::ComPtr<ID3D11Multithread> mt;
    std::shared_ptr<GpuSurfacePool> surfPool;
    {
        std::lock_guard<std::mutex> lock(hwMutex_);
        if (sharedHwDeviceCtx_) {
            sharedHw = av_buffer_ref(static_cast<AVBufferRef*>(sharedHwDeviceCtx_));
        }
        dev = d3dDevice_;
        ctx = d3dCtx_;
        mt = d3dMt_;
        surfPool = surfacePool_;
    }
    struct HwRefGuard {
        AVBufferRef** ref;
        ~HwRefGuard() {
            if (ref && *ref) av_buffer_unref(ref);
        }
    } hwGuard{ &sharedHw };

    std::shared_ptr<AssetDecoder> dec;
    {
        std::lock_guard<std::mutex> lock(decoderMutex_);
        auto it = decoders_.find(asset.id);
        if (it == decoders_.end()) {
            auto created = std::make_shared<AssetDecoder>();
            if (!created->Open(asset, sharedHw)) return nullptr;
            dec = created;
            decoders_.emplace(asset.id, std::move(created));
        } else {
            dec = it->second;
        }
    }
    std::function<void(int64_t, std::shared_ptr<DecodedFrame>)> onExtra;
    if (cacheIntermediates && !asset.isStill && !forceCpuBgra) {
        onExtra = [this, aid = asset.id, maxDim](int64_t bucket, std::shared_ptr<DecodedFrame> ef) {
            InsertCache({ aid, bucket, maxDim }, std::move(ef));
        };
    }
    return dec->DecodeAt(mediaTick, asset.fps, maxDim, forceCpuBgra, dev.Get(), ctx.Get(),
                         surfPool.get(), gpuZeroCopyFrames_, cpuFallbackFrames_, onExtra);
}

void VideoDecoderPool::SetPlaybackMode(bool playing, int direction) {
    const int dir = (direction < 0) ? -1 : 1;
    const bool prev = playbackMode_.exchange(playing, std::memory_order_acq_rel);
    playbackDir_.store(dir, std::memory_order_release);
    if (playing && !prev) {
        std::lock_guard<std::mutex> lock(queueMutex_);
        playbackFrontier_.clear();
    }
}

std::shared_ptr<DecodedFrame> VideoDecoderPool::GetFrame(
    const MediaAsset& asset,
    TickTime mediaTick,
    int32_t maxDim,
    bool forceCpuBgra)
{
    if (!asset.hasVideo) return nullptr;
    const CacheKey key = MakeKey(asset, mediaTick, maxDim);
    if (auto cached = LookupCache(key)) {
        if (!forceCpuBgra || !cached->bgra.empty()) return cached;
    }
    auto frame = DecodeInternal(asset, mediaTick, maxDim, forceCpuBgra, /*cacheIntermediates=*/false);
    if (frame && !forceCpuBgra) InsertCache(key, frame);
    else if (frame && !LookupCache(key)) InsertCache(key, frame);
    return frame;
}

std::shared_ptr<DecodedFrame> VideoDecoderPool::TryGetFrameAsync(
    const MediaAsset& asset,
    TickTime mediaTick,
    int32_t maxDim,
    bool* outExactHit,
    bool isPlaybackRequest)
{
    if (!asset.hasVideo) {
        if (outExactHit) *outExactHit = false;
        return nullptr;
    }
    const CacheKey key = MakeKey(asset, mediaTick, maxDim);
    const bool isPlay = isPlaybackRequest && playbackMode_.load(std::memory_order_acquire);
    const int pDir = playbackDir_.load(std::memory_order_acquire);

    if (auto cached = LookupCache(key)) {
        if (isPlay) {
            std::lock_guard<std::mutex> lock(queueMutex_);
            playbackFrontier_[asset.id] = key.frameBucket;
        }
        if (outExactHit) *outExactHit = true;
        return cached;
    }
    if (outExactHit) *outExactHit = false;

    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (isPlay) {
            playbackFrontier_[asset.id] = key.frameBucket;
            // Prune playback jobs outside active window [frontier, frontier + 40] so seeks never ping-pong.
            auto pruneStale = [&](std::deque<DecodeJob>& q) {
                for (auto it = q.begin(); it != q.end();) {
                    if (it->isPlayback && it->asset.id == asset.id) {
                        const int64_t delta = (pDir > 0) ? (it->key.frameBucket - key.frameBucket)
                                                         : (key.frameBucket - it->key.frameBucket);
                        if (delta < 0 || delta > 40) {
                            it = q.erase(it);
                            continue;
                        }
                    }
                    ++it;
                }
            };
            pruneStale(urgentQueue_);
            pruneStale(prefetchQueue_);
        }
        bool alreadyQueued = false;
        for (const auto& j : urgentQueue_) {
            if (j.key == key) {
                alreadyQueued = true;
                break;
            }
        }
        if (!alreadyQueued) {
            const size_t maxUrg = isPlay ? 4u : 6u;
            if (urgentQueue_.size() >= maxUrg) urgentQueue_.pop_front();
            urgentQueue_.push_back({ asset, mediaTick, maxDim, key, isPlay });
        }
    }
    queueCv_.notify_one();
    return FindNearestCached(asset.id, key.frameBucket, maxDim);
}

void VideoDecoderPool::PrefetchAhead(const MediaAsset& asset, TickTime mediaTick, int direction, int count, int32_t maxDim) {
    if (!asset.hasVideo || asset.isStill || count <= 0 || direction == 0) return;
    const int dir = (direction > 0) ? 1 : -1;
    const TickTime frameDur = FrameDurationTicks(asset.fps);
    struct Candidate {
        TickTime t;
        CacheKey key;
    };
    std::vector<Candidate> candidates;
    candidates.reserve(static_cast<size_t>(count));
    for (int step = 1; step <= count; ++step) {
        const TickTime t = mediaTick + frameDur * (dir * step);
        if (t < 0 || (asset.duration > 0 && t >= asset.duration)) break;
        const CacheKey key = MakeKey(asset, t, maxDim);
        if (LookupCache(key)) continue;
        candidates.push_back({ t, key });
    }
    if (candidates.empty()) return;

    bool added = false;
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        for (const auto& cand : candidates) {
            bool dup = false;
            for (const auto& j : urgentQueue_) if (j.key == cand.key) { dup = true; break; }
            if (!dup) for (const auto& j : prefetchQueue_) if (j.key == cand.key) { dup = true; break; }
            if (dup) continue;
            if (prefetchQueue_.size() >= 36) prefetchQueue_.pop_front();
            prefetchQueue_.push_back({ asset, cand.t, maxDim, cand.key, /*isPlayback=*/true });
            added = true;
        }
    }
    if (added) queueCv_.notify_one();
}

void VideoDecoderPool::FlushQueues() {
    std::lock_guard<std::mutex> lock(queueMutex_);
    urgentQueue_.clear();
    prefetchQueue_.clear();
    playbackFrontier_.clear();
}

void VideoDecoderPool::WorkerLoop() {
    while (!stop_.load(std::memory_order_acquire)) {
        DecodeJob job;
        bool isPlayJob = false;
        {
            std::unique_lock<std::mutex> lock(queueMutex_);
            queueCv_.wait(lock, [&] {
                return stop_.load(std::memory_order_acquire) || !urgentQueue_.empty() || !prefetchQueue_.empty();
            });
            if (stop_.load(std::memory_order_acquire)) break;
            const bool isPlay = playbackMode_.load(std::memory_order_acquire);
            const int pDir = playbackDir_.load(std::memory_order_acquire);
            if (!urgentQueue_.empty()) {
                if (isPlay && pDir > 0) {
                    job = std::move(urgentQueue_.front()); // FIFO in forward playback avoids backward GOP seeks
                    urgentQueue_.pop_front();
                } else {
                    job = std::move(urgentQueue_.back());  // LIFO during interactive scrub prefers latest cursor
                    urgentQueue_.pop_back();
                }
            } else {
                job = std::move(prefetchQueue_.front());
                prefetchQueue_.pop_front();
            }
            isPlayJob = isPlay && job.isPlayback;
            if (isPlayJob) {
                auto fit = playbackFrontier_.find(job.asset.id);
                if (fit != playbackFrontier_.end()) {
                    const int64_t delta = (pDir > 0) ? (job.key.frameBucket - fit->second)
                                                     : (fit->second - job.key.frameBucket);
                    if (delta < 0 || delta > 40) continue;
                }
            }
        }
        if (LookupCache(job.key)) continue;
        if (auto frame = DecodeInternal(job.asset, job.mediaTick, job.maxDim, /*forceCpuBgra=*/false, isPlayJob)) {
            InsertCache(job.key, std::move(frame));
        }
    }
}

void VideoDecoderPool::Clear() {
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        urgentQueue_.clear();
        prefetchQueue_.clear();
        playbackFrontier_.clear();
    }
    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        lru_.clear();
        cacheMap_.clear();
    }
    {
        std::lock_guard<std::mutex> lock(decoderMutex_);
        decoders_.clear();
    }
}

std::shared_ptr<DecodedFrame> DecodeThumbnailFrame(const MediaAsset& asset, int32_t maxDim) {
    if (!asset.hasVideo) return nullptr;
    VideoDecoderPool tempPool(2);
    const TickTime sampleTick = asset.isStill ? 0 : std::max<TickTime>(0, (asset.duration * 15) / 100);
    return tempPool.GetFrame(asset, sampleTick, std::max(32, maxDim));
}

} // namespace kinetik
