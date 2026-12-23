#include "media/exporter.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d11va.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <d3d11_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace kinetik {

namespace {

void ExpD3d11Lock(void* ctx) {
    if (ctx) static_cast<ID3D11Multithread*>(ctx)->Enter();
}

void ExpD3d11Unlock(void* ctx) {
    if (ctx) static_cast<ID3D11Multithread*>(ctx)->Leave();
}

bool CreateD3D11HwFrames(
    ID3D11Device* dev,
    ID3D11DeviceContext* ctx,
    int32_t w,
    int32_t h,
    AVBufferRef** outDevRef,
    AVBufferRef** outFramesRef,
    Microsoft::WRL::ComPtr<ID3D11Multithread>& outMt)
{
    if (!dev || !ctx || w <= 0 || h <= 0 || !outDevRef || !outFramesRef) return false;
    *outDevRef = nullptr;
    *outFramesRef = nullptr;

    AVBufferRef* devRef = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
    if (!devRef) return false;
    auto* hwDev = reinterpret_cast<AVHWDeviceContext*>(devRef->data);
    auto* d3dHw = static_cast<AVD3D11VADeviceContext*>(hwDev->hwctx);

    dev->AddRef();
    ctx->AddRef();
    d3dHw->device = dev;
    d3dHw->device_context = ctx;

    if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&outMt))) && outMt) {
        outMt->SetMultithreadProtected(TRUE);
        d3dHw->lock = ExpD3d11Lock;
        d3dHw->unlock = ExpD3d11Unlock;
        d3dHw->lock_ctx = outMt.Get();
    }

    if (av_hwdevice_ctx_init(devRef) < 0) {
        av_buffer_unref(&devRef);
        outMt.Reset();
        return false;
    }

    AVBufferRef* framesRef = av_hwframe_ctx_alloc(devRef);
    if (!framesRef) {
        av_buffer_unref(&devRef);
        outMt.Reset();
        return false;
    }
    auto* fc = reinterpret_cast<AVHWFramesContext*>(framesRef->data);
    fc->format = AV_PIX_FMT_D3D11;
    fc->sw_format = AV_PIX_FMT_BGRA;
    fc->width = w;
    fc->height = h;
    fc->initial_pool_size = 16;

    auto* d3dFc = static_cast<AVD3D11VAFramesContext*>(fc->hwctx);
    d3dFc->BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    if (av_hwframe_ctx_init(framesRef) < 0) {
        av_buffer_unref(&framesRef);
        av_buffer_unref(&devRef);
        outMt.Reset();
        return false;
    }

    *outDevRef = devRef;
    *outFramesRef = framesRef;
    return true;
}

void ConfigureCommonVideoParams(AVCodecContext* ctx, const ExportSettings& s) {
    ctx->width = s.width;
    ctx->height = s.height;
    ctx->time_base = AVRational{ s.fps.den, s.fps.num };
    ctx->framerate = AVRational{ s.fps.num, s.fps.den };
    ctx->bit_rate = s.videoBitrate;
    ctx->rc_max_rate = s.videoBitrate * 3 / 2;
    ctx->rc_buffer_size = static_cast<int>(std::min<int64_t>(s.videoBitrate * 2, static_cast<int64_t>(INT_MAX)));
    ctx->gop_size = std::max(1, (s.fps.num / std::max(1, s.fps.den)) * 2);
    ctx->max_b_frames = 2;
    ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
}

bool TryOpenNvencWithFormat(
    const AVCodec* codec,
    const ExportSettings& s,
    AVPixelFormat pixFmt,
    AVBufferRef* hwFramesRef,
    AVCodecContext** outCtx)
{
    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    if (!ctx) return false;
    ConfigureCommonVideoParams(ctx, s);
    ctx->pix_fmt = pixFmt;

    const char* preset = (s.presetSpeed == 2) ? "p1" : (s.presetSpeed == 0 ? "p6" : "p4");
    const char* tune = (s.presetSpeed == 2) ? "ll" : "hq";
    av_opt_set(ctx->priv_data, "preset", preset, 0);
    av_opt_set(ctx->priv_data, "tune", tune, 0);
    av_opt_set(ctx->priv_data, "rc", "vbr", 0);
    av_opt_set(ctx->priv_data, "multipass", (s.presetSpeed == 0) ? "qres" : "disabled", 0);
    av_opt_set(ctx->priv_data, "b_ref_mode", "disabled", 0);
    if (s.presetSpeed <= 1) {
        av_opt_set(ctx->priv_data, "spatial-aq", "1", 0);
    }

    if (pixFmt == AV_PIX_FMT_D3D11 && hwFramesRef) {
        ctx->hw_frames_ctx = av_buffer_ref(hwFramesRef);
    }

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        avcodec_free_context(&ctx);
        return false;
    }
    *outCtx = ctx;
    return true;
}

bool TryOpenSoftwareCodec(const AVCodec* codec, const ExportSettings& s, AVCodecContext** outCtx) {
    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    if (!ctx) return false;
    ConfigureCommonVideoParams(ctx, s);
    ctx->pix_fmt = AV_PIX_FMT_YUV420P;
    ctx->thread_count = 0; // auto all logical cores

    const char* preset = (s.presetSpeed == 2) ? "ultrafast" : (s.presetSpeed == 0 ? "medium" : "veryfast");
    av_opt_set(ctx->priv_data, "preset", preset, 0);
    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        avcodec_free_context(&ctx);
        return false;
    }
    *outCtx = ctx;
    return true;
}

bool TryOpenExportVideoCodec(
    const ExportSettings& s,
    AVBufferRef* hwFramesRef,
    AVCodecContext** outCtx,
    std::string& outName,
    bool& outZeroCopy)
{
    outZeroCopy = false;
    const bool isHevc = (s.videoCodec == ExportVideoCodec::HEVC);
    const char* nvName = isHevc ? "hevc_nvenc" : "h264_nvenc";
    const char* swName = isHevc ? "libx265" : "libx264";

    if (s.preferNvenc) {
        if (const AVCodec* nv = avcodec_find_encoder_by_name(nvName)) {
            if (hwFramesRef && TryOpenNvencWithFormat(nv, s, AV_PIX_FMT_D3D11, hwFramesRef, outCtx)) {
                outName = nvName;
                outZeroCopy = true;
                return true;
            }
            if (TryOpenNvencWithFormat(nv, s, AV_PIX_FMT_BGRA, nullptr, outCtx)) {
                outName = nvName;
                return true;
            }
            if (TryOpenNvencWithFormat(nv, s, AV_PIX_FMT_YUV420P, nullptr, outCtx)) {
                outName = nvName;
                return true;
            }
        }
    }

    if (const AVCodec* sw = avcodec_find_encoder_by_name(swName)) {
        if (TryOpenSoftwareCodec(sw, s, outCtx)) {
            outName = swName;
            return true;
        }
    }
    if (const AVCodec* fb = avcodec_find_encoder(isHevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264)) {
        if (TryOpenSoftwareCodec(fb, s, outCtx)) {
            outName = fb->name ? fb->name : (isHevc ? "hevc" : "h264");
            return true;
        }
    }
    return false;
}

} // namespace

bool RunMp4ExportGpuSync(
    const ExportSettings& settings,
    TickTime durationTicks,
    const AudioMixSnapshot& audioSnap,
    ID3D11Device* d3dDevice,
    ID3D11DeviceContext* d3dCtx,
    const RenderFrameD3D11Callback& renderGpuFrame,
    const RenderFrameBgraCallback& renderCpuFallback,
    ExportProgress* progress)
{
    auto fail = [&](const std::string& msg) {
        if (progress) {
            progress->SetError(msg);
            progress->succeeded.store(false);
            progress->running.store(false);
            progress->done.store(true);
        }
        return false;
    };

    if (settings.outputPath.empty() || settings.width <= 0 || settings.height <= 0 || durationTicks <= 0) {
        return fail("Invalid export settings.");
    }
    if (progress) {
        progress->running.store(true);
        progress->done.store(false);
        progress->succeeded.store(false);
        progress->progress.store(0.0f);
        progress->currentFps.store(0.0f);
        progress->etaSeconds.store(-1.0);
        progress->encodedFrames.store(0);
        progress->totalFrames.store(0);
        progress->usedZeroCopyGpu.store(false);
        progress->SetError("");
    }

    AVFormatContext* fmt = nullptr;
    if (avformat_alloc_output_context2(&fmt, nullptr, "mp4", settings.outputPath.c_str()) < 0 || !fmt) {
        return fail("Failed to allocate MP4 output context.");
    }

    AVBufferRef* hwDevRef = nullptr;
    AVBufferRef* hwFramesRef = nullptr;
    Microsoft::WRL::ComPtr<ID3D11Multithread> d3dMt;
    const bool wantZeroCopy = settings.preferNvenc && d3dDevice && d3dCtx && renderGpuFrame;
    if (wantZeroCopy) {
        CreateD3D11HwFrames(d3dDevice, d3dCtx, settings.width, settings.height, &hwDevRef, &hwFramesRef, d3dMt);
    }

    std::string encName;
    bool zeroCopy = false;
    AVCodecContext* vCtx = nullptr;
    if (!TryOpenExportVideoCodec(settings, hwFramesRef, &vCtx, encName, zeroCopy) || !vCtx) {
        if (hwFramesRef) av_buffer_unref(&hwFramesRef);
        if (hwDevRef) av_buffer_unref(&hwDevRef);
        avformat_free_context(fmt);
        return fail("Failed to open video encoder (NVENC and software fallback both failed).");
    }
    if (!zeroCopy) {
        if (hwFramesRef) av_buffer_unref(&hwFramesRef);
        if (hwDevRef) av_buffer_unref(&hwDevRef);
        d3dMt.Reset();
    }
    if (progress) {
        progress->SetUsedEncoder(encName);
        progress->usedZeroCopyGpu.store(zeroCopy);
    }

    const AVCodec* aCodec = avcodec_find_encoder(AV_CODEC_ID_AAC);
    AVCodecContext* aCtx = nullptr;
    if (aCodec) {
        aCtx = avcodec_alloc_context3(aCodec);
        if (aCtx) {
            aCtx->sample_rate = 48000;
            av_channel_layout_default(&aCtx->ch_layout, 2);
            aCtx->sample_fmt = AV_SAMPLE_FMT_FLTP;
            aCtx->bit_rate = settings.audioBitrate;
            aCtx->time_base = AVRational{ 1, 48000 };
            aCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
            if (avcodec_open2(aCtx, aCodec, nullptr) < 0) {
                avcodec_free_context(&aCtx);
            }
        }
    }

    AVStream* vStream = avformat_new_stream(fmt, nullptr);
    AVStream* aStream = aCtx ? avformat_new_stream(fmt, nullptr) : nullptr;
    if (!vStream || avcodec_parameters_from_context(vStream->codecpar, vCtx) < 0) {
        if (aCtx) avcodec_free_context(&aCtx);
        avcodec_free_context(&vCtx);
        if (hwFramesRef) av_buffer_unref(&hwFramesRef);
        if (hwDevRef) av_buffer_unref(&hwDevRef);
        avformat_free_context(fmt);
        return fail("Failed to configure video stream.");
    }
    if (settings.videoCodec == ExportVideoCodec::HEVC) {
        vStream->codecpar->codec_tag = MKTAG('h', 'v', 'c', '1');
    }
    vStream->time_base = vCtx->time_base;
    if (aStream && avcodec_parameters_from_context(aStream->codecpar, aCtx) >= 0) {
        aStream->time_base = aCtx->time_base;
    }

    if (!(fmt->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&fmt->pb, settings.outputPath.c_str(), AVIO_FLAG_WRITE) < 0) {
            if (aCtx) avcodec_free_context(&aCtx);
            avcodec_free_context(&vCtx);
            if (hwFramesRef) av_buffer_unref(&hwFramesRef);
            if (hwDevRef) av_buffer_unref(&hwDevRef);
            avformat_free_context(fmt);
            return fail("Failed to open output file: " + settings.outputPath);
        }
    }
    if (avformat_write_header(fmt, nullptr) < 0) {
        if (fmt->pb) avio_closep(&fmt->pb);
        if (aCtx) avcodec_free_context(&aCtx);
        avcodec_free_context(&vCtx);
        if (hwFramesRef) av_buffer_unref(&hwFramesRef);
        if (hwDevRef) av_buffer_unref(&hwDevRef);
        avformat_free_context(fmt);
        return fail("Failed to write MP4 header.");
    }

    SwsContext* sws = nullptr;
    AVFrame* vFrame = av_frame_alloc();
    if (zeroCopy) {
        vFrame->format = AV_PIX_FMT_D3D11;
    } else if (vCtx->pix_fmt == AV_PIX_FMT_BGRA) {
        vFrame->format = AV_PIX_FMT_BGRA;
        vFrame->width = settings.width;
        vFrame->height = settings.height;
        av_frame_get_buffer(vFrame, 32);
    } else {
        sws = sws_getContext(settings.width, settings.height, AV_PIX_FMT_BGRA,
                             settings.width, settings.height, AV_PIX_FMT_YUV420P,
                             SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
        vFrame->format = AV_PIX_FMT_YUV420P;
        vFrame->width = settings.width;
        vFrame->height = settings.height;
        av_frame_get_buffer(vFrame, 32);
    }

    AVPacket* pkt = av_packet_alloc();
    auto flushEncoder = [&](AVCodecContext* ctx, AVStream* st) {
        while (avcodec_receive_packet(ctx, pkt) == 0) {
            av_packet_rescale_ts(pkt, ctx->time_base, st->time_base);
            pkt->stream_index = st->index;
            av_interleaved_write_frame(fmt, pkt);
            av_packet_unref(pkt);
        }
    };

    const TickTime startTick = (settings.useInOutRange && settings.rangeEnd > settings.rangeStart)
                                   ? std::max<TickTime>(0, settings.rangeStart)
                                   : 0;
    const TickTime exportDur = (settings.useInOutRange && settings.rangeEnd > settings.rangeStart)
                                   ? (settings.rangeEnd - startTick)
                                   : durationTicks;
    const int64_t totalFrames = std::max<int64_t>(1, TicksToFrame(exportDur, settings.fps));
    const double fpsDouble = std::max(1.0, settings.fps.ToDouble());
    const int64_t totalAudioSamples = std::max<int64_t>(
        1, static_cast<int64_t>(std::llround(TicksToSeconds(exportDur) * 48000.0)));
    const uint32_t aFrameSz = (aCtx && aCtx->frame_size > 0) ? static_cast<uint32_t>(aCtx->frame_size) : 1024u;

    std::vector<float> bufL(aFrameSz), bufR(aFrameSz);
    std::unordered_map<EntityId, ClipMixDspState> dspStates;
    AVFrame* aFrame = nullptr;
    if (aCtx && aStream) {
        aFrame = av_frame_alloc();
        aFrame->format = aCtx->sample_fmt;
        aFrame->nb_samples = static_cast<int>(aFrameSz);
        av_channel_layout_copy(&aFrame->ch_layout, &aCtx->ch_layout);
        av_frame_get_buffer(aFrame, 0);
    }

    int64_t audioSamplePos = 0;
    auto encodeOneAudioChunk = [&]() {
        const TickTime curTick = startTick + SecondsToTicks(static_cast<double>(audioSamplePos) / 48000.0);
        RenderMixedAudioBlock(audioSnap, curTick, 1.0, aFrameSz, 1.0f, false, dspStates,
                              bufL.data(), bufR.data(), 48000, /*blockingIo=*/true);
        av_frame_make_writable(aFrame);
        if (aCtx->sample_fmt == AV_SAMPLE_FMT_FLTP) {
            std::memcpy(aFrame->data[0], bufL.data(), aFrameSz * sizeof(float));
            std::memcpy(aFrame->data[1], bufR.data(), aFrameSz * sizeof(float));
        }
        aFrame->pts = audioSamplePos;
        if (avcodec_send_frame(aCtx, aFrame) == 0) {
            flushEncoder(aCtx, aStream);
        }
        audioSamplePos += aFrameSz;
    };

    if (progress) progress->totalFrames.store(totalFrames);
    const auto tStart = std::chrono::steady_clock::now();
    std::vector<uint8_t> bgra;
    bool cancelled = false;

    for (int64_t f = 0; f < totalFrames; ++f) {
        if (progress && progress->cancelRequested.load()) {
            cancelled = true;
            break;
        }
        const TickTime t = startTick + FrameToTicks(f, settings.fps);
        bool sentVideo = false;

        if (zeroCopy) {
            ID3D11Texture2D* srcTex = renderGpuFrame(t, settings.width, settings.height);
            av_frame_unref(vFrame);
            if (av_hwframe_get_buffer(hwFramesRef, vFrame, 0) == 0) {
                ID3D11Texture2D* dstTex = reinterpret_cast<ID3D11Texture2D*>(vFrame->data[0]);
                const UINT dstSlice = static_cast<UINT>(reinterpret_cast<uintptr_t>(vFrame->data[1]));
                if (dstTex) {
                    if (srcTex) {
                        d3dCtx->CopySubresourceRegion(dstTex, dstSlice, 0, 0, 0, srcTex, 0, nullptr);
                    } else {
                        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> clearRtv;
                        D3D11_RENDER_TARGET_VIEW_DESC rd{};
                        rd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                        rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
                        rd.Texture2DArray.FirstArraySlice = dstSlice;
                        rd.Texture2DArray.ArraySize = 1;
                        if (SUCCEEDED(d3dDevice->CreateRenderTargetView(dstTex, &rd, &clearRtv))) {
                            const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
                            d3dCtx->ClearRenderTargetView(clearRtv.Get(), black);
                        }
                    }
                    vFrame->pts = f;
                    sentVideo = (avcodec_send_frame(vCtx, vFrame) == 0);
                }
            }
        } else {
            bgra.resize(static_cast<size_t>(settings.width) * static_cast<size_t>(settings.height) * 4u);
            if (renderCpuFallback && !renderCpuFallback(t, settings.width, settings.height, bgra)) {
                std::memset(bgra.data(), 0, bgra.size());
            }
            av_frame_make_writable(vFrame);
            if (vCtx->pix_fmt == AV_PIX_FMT_BGRA) {
                const size_t rowBytes = static_cast<size_t>(settings.width) * 4u;
                for (int32_t y = 0; y < settings.height; ++y) {
                    std::memcpy(vFrame->data[0] + y * vFrame->linesize[0],
                                bgra.data() + y * rowBytes, rowBytes);
                }
            } else {
                const uint8_t* srcData[4] = { bgra.data(), nullptr, nullptr, nullptr };
                int srcLine[4] = { settings.width * 4, 0, 0, 0 };
                sws_scale(sws, srcData, srcLine, 0, settings.height, vFrame->data, vFrame->linesize);
            }
            vFrame->pts = f;
            sentVideo = (avcodec_send_frame(vCtx, vFrame) == 0);
        }

        if (sentVideo) {
            flushEncoder(vCtx, vStream);
        }

        // Lockstep A/V interleaving keeps muxer RAM constant even on multi-hour exports.
        if (aCtx && aStream && aFrame) {
            const double curVideoSec = static_cast<double>(f + 1) / fpsDouble;
            while (static_cast<double>(audioSamplePos) / 48000.0 <= curVideoSec &&
                   audioSamplePos < totalAudioSamples) {
                encodeOneAudioChunk();
            }
        }

        if (progress) {
            const int64_t doneF = f + 1;
            const double elapsed = std::max(1e-4, std::chrono::duration<double>(std::chrono::steady_clock::now() - tStart).count());
            const double curFps = static_cast<double>(doneF) / elapsed;
            const double eta = (curFps > 0.01) ? (static_cast<double>(totalFrames - doneF) / curFps) : -1.0;
            progress->encodedFrames.store(doneF);
            progress->currentFps.store(static_cast<float>(curFps));
            progress->etaSeconds.store(eta);
            progress->progress.store(static_cast<float>(doneF) / static_cast<float>(totalFrames));
        }
    }

    avcodec_send_frame(vCtx, nullptr);
    flushEncoder(vCtx, vStream);

    if (!cancelled && aCtx && aStream && aFrame) {
        while (audioSamplePos < totalAudioSamples) {
            if (progress && progress->cancelRequested.load()) {
                cancelled = true;
                break;
            }
            encodeOneAudioChunk();
        }
        avcodec_send_frame(aCtx, nullptr);
        flushEncoder(aCtx, aStream);
    }

    if (aFrame) av_frame_free(&aFrame);
    av_write_trailer(fmt);
    av_packet_free(&pkt);
    av_frame_free(&vFrame);
    if (sws) sws_freeContext(sws);
    if (fmt->pb) avio_closep(&fmt->pb);
    if (aCtx) avcodec_free_context(&aCtx);
    avcodec_free_context(&vCtx);
    if (hwFramesRef) av_buffer_unref(&hwFramesRef);
    if (hwDevRef) av_buffer_unref(&hwDevRef);
    d3dMt.Reset();
    avformat_free_context(fmt);

    if (cancelled) {
        return fail("Export cancelled.");
    }
    if (progress) {
        progress->progress.store(1.0f);
        progress->etaSeconds.store(0.0);
        progress->succeeded.store(true);
        progress->running.store(false);
        progress->done.store(true);
    }
    return true;
}

bool RunMp4ExportSync(
    const ExportSettings& settings,
    TickTime durationTicks,
    const AudioMixSnapshot& audioSnap,
    const RenderFrameBgraCallback& renderFrame,
    ExportProgress* progress)
{
    return RunMp4ExportGpuSync(settings, durationTicks, audioSnap, nullptr, nullptr, nullptr, renderFrame, progress);
}

} // namespace kinetik
