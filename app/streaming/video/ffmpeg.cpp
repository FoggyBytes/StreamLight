#include <Limelight.h>
#include "ffmpeg.h"
#include "utils.h"
#include "streaming/session.h"
#include "diagnostics/gputrace.h"

#include <h264_stream.h>

#include <algorithm>
#include <thread>
#include <utility>

#include "ffmpeg-renderers/pacer/vrr/receivedeadline.h"

extern "C" {
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/pixdesc.h>
}

#include "ffmpeg-renderers/sdlvid.h"
#include "ffmpeg-renderers/genhwaccel.h"

#ifdef Q_OS_WIN32
#include "ffmpeg-renderers/dxva2.h"
#include "ffmpeg-renderers/d3d11va.h"
#endif

#ifdef Q_OS_DARWIN
#include "ffmpeg-renderers/vt.h"
#endif

#ifdef HAVE_LIBVA
#include "ffmpeg-renderers/vaapi.h"
#endif

#ifdef HAVE_LIBVDPAU
#include "ffmpeg-renderers/vdpau.h"
#endif

#ifdef HAVE_MMAL
#include "ffmpeg-renderers/mmal.h"
#endif

#ifdef HAVE_DRM
#include "ffmpeg-renderers/drm.h"
#endif

#ifdef HAVE_EGL
#include "ffmpeg-renderers/eglvid.h"
#endif

#ifdef HAVE_CUDA
#include "ffmpeg-renderers/cuda.h"
#endif

#ifdef HAVE_LIBPLACEBO_VULKAN
#include "ffmpeg-renderers/plvk.h"
#endif

#ifdef HAVE_PYROWAVE
#include "pyrowave/pyrowavedecoder.h"
#endif

// This is gross but it allows us to use sizeof()
#include "ffmpeg_videosamples.cpp"

#define MAX_DECODER_PASS 2

#define MAX_SPS_EXTRA_SIZE 16

#define FAILED_DECODES_RESET_THRESHOLD 20

bool FFmpegVideoDecoder::isHardwareAccelerated()
{
    // PyroWave decodes on the GPU in Vulkan compute
    return m_PyroWaveActive || m_HwDecodeCfg != nullptr ||
            (getAVCodecCapabilities(m_VideoDecoderCtx->codec) & AV_CODEC_CAP_HARDWARE) != 0;
}

bool FFmpegVideoDecoder::isAlwaysFullScreen()
{
    return m_FrontendRenderer->getRendererAttributes() & RENDERER_ATTRIBUTE_FULLSCREEN_ONLY;
}

bool FFmpegVideoDecoder::isHdrSupported()
{
    return m_FrontendRenderer->getRendererAttributes() & RENDERER_ATTRIBUTE_HDR_SUPPORT;
}

void FFmpegVideoDecoder::setHdrMode(bool enabled)
{
    m_FrontendRenderer->setHdrMode(enabled);
}

bool FFmpegVideoDecoder::notifyWindowChanged(PWINDOW_STATE_CHANGE_INFO info)
{
    if (info == nullptr) {
        return m_FrontendRenderer->notifyWindowChanged(info);
    }

    constexpr uint32_t deferredPacerFlags =
        WINDOW_STATE_CHANGE_SIZE |
        WINDOW_STATE_CHANGE_DISPLAY;
    const WINDOW_STATE_CHANGE_INFO originalInfo = *info;

    // Suspension must reach the worker immediately so it cannot submit
    // another frame after a minimize/background notification. Geometry and
    // display changes are different: the renderer first completes its
    // synchronous refresh (D3D11) or queues the refresh that its next prepare
    // must complete (Vulkan). Only then does the pacing worker mark the next
    // frame as the first row of the new display epoch.
    if (m_Pacer != nullptr &&
            (originalInfo.stateChangeFlags & ~deferredPacerFlags) != 0) {
        WINDOW_STATE_CHANGE_INFO pacingInfo = originalInfo;
        pacingInfo.stateChangeFlags &= ~deferredPacerFlags;
        m_Pacer->notifyWindowChanged(&pacingInfo);
    }

    const bool handled =
        m_FrontendRenderer->notifyWindowChanged(info);
    if (m_Pacer != nullptr && handled &&
            (originalInfo.stateChangeFlags & deferredPacerFlags) != 0) {
        WINDOW_STATE_CHANGE_INFO pacingInfo = originalInfo;
        pacingInfo.stateChangeFlags &= deferredPacerFlags;
        m_Pacer->notifyWindowChanged(&pacingInfo);
    }
    return handled;
}

int FFmpegVideoDecoder::getDecoderCapabilities()
{
    int capabilities;

    if (Utils::getEnvironmentVariableOverride("DECODER_CAPS", &capabilities)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Using decoder capability override: 0x%x",
                    capabilities);
    }
    else if (m_PyroWaveActive) {
        // Every PyroWave frame is intra-coded: there are no references to
        // invalidate and the codec has no slices.
        capabilities = 0;
    }
    else {
        // Start with the backend renderer's capabilities
        capabilities = m_BackendRenderer->getDecoderCapabilities();

        if (!isHardwareAccelerated()) {
            // Slice up to 4 times for parallel CPU decoding, once slice per core
            int slices = qMin(MAX_SLICES, SDL_GetCPUCount());
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "Encoder configured for %d slices per frame",
                        slices);
            capabilities |= CAPABILITY_SLICES_PER_FRAME(slices);

            // Enable HEVC RFI when using the FFmpeg software decoder
            capabilities |= CAPABILITY_REFERENCE_FRAME_INVALIDATION_HEVC;

            // Enable AV1 RFI when using the libdav1d software decoder
            capabilities |= CAPABILITY_REFERENCE_FRAME_INVALIDATION_AV1;
        }
        else if (m_HwDecodeCfg == nullptr) {
            // Note: This is NOT an exhaustive list of all decoders
            // that Moonlight could pick. It will pick any working
            // decoder that matches the codec ID and outputs one of
            // the pixel formats that we have a renderer for.
            static const QMap<QString, int> nonHwaccelCodecInfo = {
                // H.264
                {"h264_mmal", 0},
                {"h264_rkmpp", 0},
                {"h264_nvv4l2", 0},
                {"h264_nvmpi", 0},
                {"h264_v4l2m2m", 0},
                {"h264_omx", 0},

                // HEVC
                {"hevc_rkmpp", 0},
                {"hevc_nvv4l2", CAPABILITY_REFERENCE_FRAME_INVALIDATION_HEVC},
                {"hevc_nvmpi", 0},
                {"hevc_v4l2m2m", 0},
                {"hevc_omx", 0},

                // AV1
            };

            // We have a non-hwaccel hardware decoder. This will always
            // be using SDLRenderer/DrmRenderer/PlVkRenderer so we will
            // pick decoder capabilities based on the decoder name.
            capabilities = nonHwaccelCodecInfo.value(m_VideoDecoderCtx->codec->name, 0);
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "Using capabilities table for decoder: %s -> %d",
                        m_VideoDecoderCtx->codec->name,
                        capabilities);
        }
    }

    // We use our own decoder thread with the "pull" model. This cannot
    // be overridden using the by the user because it is critical to
    // our operation.
    capabilities |= CAPABILITY_PULL_RENDERER;

    return capabilities;
}

int FFmpegVideoDecoder::getDecoderColorspace()
{
    return m_FrontendRenderer->getDecoderColorspace();
}

int FFmpegVideoDecoder::getDecoderColorRange()
{
    return m_FrontendRenderer->getDecoderColorRange();
}

QSize FFmpegVideoDecoder::getDecoderMaxResolution()
{
    if (m_BackendRenderer->getRendererAttributes() & RENDERER_ATTRIBUTE_1080P_MAX) {
        return QSize(1920, 1080);
    }
    else {
        // No known maximum
        return QSize(0, 0);
    }
}

enum AVPixelFormat FFmpegVideoDecoder::ffGetFormat(AVCodecContext* context,
                                                   const enum AVPixelFormat* pixFmts)
{
    FFmpegVideoDecoder* decoder = (FFmpegVideoDecoder*)context->opaque;
    const AVPixelFormat *p;
    AVPixelFormat desiredFmt;

    if (decoder->m_HwDecodeCfg) {
        desiredFmt = decoder->m_HwDecodeCfg->pix_fmt;
    }
    else if (decoder->m_RequiredPixelFormat != AV_PIX_FMT_NONE) {
        desiredFmt = decoder->m_RequiredPixelFormat;
    }
    else {
        desiredFmt = decoder->m_FrontendRenderer->getPreferredPixelFormat(decoder->m_VideoFormat);
    }

    for (p = pixFmts; *p != AV_PIX_FMT_NONE; p++) {
        // Only match our hardware decoding codec or preferred SW pixel
        // format (if not using hardware decoding). It's crucial
        // to override the default get_format() which will try
        // to gracefully fall back to software decode and break us.
        if (*p == desiredFmt && decoder->m_BackendRenderer->prepareDecoderContextInGetFormat(context, *p)) {
            return *p;
        }
    }

    // Failed to match the preferred pixel formats. Try non-preferred pixel format options
    // for non-hwaccel decoders if we didn't have a required pixel format to use.
    if (decoder->m_HwDecodeCfg == nullptr && decoder->m_RequiredPixelFormat == AV_PIX_FMT_NONE) {
        for (p = pixFmts; *p != AV_PIX_FMT_NONE; p++) {
            if (decoder->m_FrontendRenderer->isPixelFormatSupported(decoder->m_VideoFormat, *p) &&
                    decoder->m_BackendRenderer->prepareDecoderContextInGetFormat(context, *p)) {
                return *p;
            }
        }
    }

    return AV_PIX_FMT_NONE;
}

FFmpegVideoDecoder::FFmpegVideoDecoder(bool testOnly)
    : m_Pkt(av_packet_alloc()),
      m_VideoDecoderCtx(nullptr),
      m_RequiredPixelFormat(AV_PIX_FMT_NONE),
      m_DecodeBuffer(1024 * 1024, 0),
      m_HwDecodeCfg(nullptr),
      m_BackendRenderer(nullptr),
      m_FrontendRenderer(nullptr),
      m_ConsecutiveFailedDecodes(0),
      m_Pacer(nullptr),
      m_BwTracker(10, 250),
      m_FramesIn(0),
      m_FramesOut(0),
      m_LastFrameNumber(0),
      m_StreamFps(0),
      m_VideoFormat(0),
      m_NeedsSpsFixup(false),
      m_TestOnly(testOnly),
      m_CurrentTestMode(TestMode::TestFrameOnly),
      m_DecoderThread(nullptr)
{
    SDL_zero(m_ActiveWndVideoStats);
    SDL_zero(m_LastWndVideoStats);
    SDL_zero(m_GlobalVideoStats);
    m_LastPacerTelemetry = {};

    SDL_AtomicSet(&m_DecoderThreadShouldQuit, 0);
}

FFmpegVideoDecoder::~FFmpegVideoDecoder()
{
    reset();

    // Set log level back to default.
    // NB: We don't do this in reset() because we want
    // to preserve the log level across reset() during
    // test initialization.
    av_log_set_level(AV_LOG_INFO);

    av_packet_free(&m_Pkt);
}

IFFmpegRenderer* FFmpegVideoDecoder::getBackendRenderer()
{
    return m_BackendRenderer;
}

void FFmpegVideoDecoder::reset()
{
    // Terminate the decoder thread before doing anything else.
    // It might be touching things we're about to free.
    if (m_DecoderThread != nullptr) {
        SDL_AtomicSet(&m_DecoderThreadShouldQuit, 1);
        LiWakeWaitForVideoFrame();
        SDL_WaitThread(m_DecoderThread, NULL);
        SDL_AtomicSet(&m_DecoderThreadShouldQuit, 0);
        m_DecoderThread = nullptr;
    }

    m_FramesIn = m_FramesOut = 0;
    m_FrameInfoQueue.clear();
    m_FrameSubmitTimeQueue.clear();
    m_FrameDecodeHoldQueue.clear();

    while (!m_PyroWaveOutput.isEmpty()) {
        AVFrame* frame = m_PyroWaveOutput.dequeue();
        av_frame_free(&frame);
    }

    if (m_Pacer != nullptr) {
        // Pacer owns all producer threads. Stop them first so this final
        // cumulative snapshot includes work that finished after the last
        // one-second decoder window.
        m_Pacer->shutdown();
        syncPacerTelemetry();

        delete m_Pacer;
        m_Pacer = nullptr;
        m_LastPacerTelemetry = {};
    }

    // Windows normally roll over from submitDecodeUnit(). Session shutdown
    // may occur at any point within a window, so merge its remaining decoder-
    // owned values before the final global log is produced.
    finalizeActiveVideoStats();

    // Logged only now, after the last window and the pacer's final snapshot are merged —
    // the order of Nonary's original. ⚠️ Until 6.4.2 this ran before both, right after the
    // decoder thread was joined, so the summary left out up to the last second of every
    // counter (and then disagreed with the PyroWave totals below, #26). Nothing else ties
    // it down: stringifyVideoStats() has not read the Pacer or the renderers since 5.2.0.
    if (m_CurrentTestMode != TestMode::TestFrameOnly) {
        logVideoStats(m_GlobalVideoStats, "Global video stats");
    }
    else {
        // Test-only decoders can't have any frames submitted
        SDL_assert(m_GlobalVideoStats.totalFrames == 0);
    }

    // This must be called after deleting Pacer because it
    // may be holding AVFrames to free in its destructor.
    // However, it must be called before deleting the IFFmpegRenderer
    // since the codec context may be referencing objects that we
    // need to delete in the renderer destructor.
    avcodec_free_context(&m_VideoDecoderCtx);

#ifdef HAVE_PYROWAVE
    // After the pacer released its frames and before the renderer that owns
    // the shared surfaces goes away. Destroying the decoder waits for its GPU
    // work; frames still referencing surfaces only touch the shared free list.
    if (m_PyroWave) {
        if (m_PyroWaveRejectedFrames != 0) {
            // Same count and denominator as "(rejected …)" on the overlay line.
            const uint32_t total = m_GlobalVideoStats.totalFrames;
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "PyroWave rejected %u of %u frames this session (%.2f%%)",
                        m_PyroWaveRejectedFrames, total,
                        total ? (float)m_PyroWaveRejectedFrames / total * 100 : 0.0f);
        }
        if (m_GlobalVideoStats.decoderRejectedFrames != m_PyroWaveRejectedFrames) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "PyroWave rejected-frame count disagrees: %u in the statistics, %u rejected",
                        m_GlobalVideoStats.decoderRejectedFrames, m_PyroWaveRejectedFrames);
        }
        if (m_PyroWavePartialFrames != 0) {
            // The same count and the same denominator as the overlay's "Frames decoded with
            // lost packets" line, so the percentage there can be checked against this one.
            const uint32_t total = m_GlobalVideoStats.totalFrames;
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "PyroWave decoded %u of %u frames with lost packets this session (%.2f%%)",
                        m_PyroWavePartialFrames, total,
                        total ? (float)m_PyroWavePartialFrames / total * 100 : 0.0f);
        }
        // Both are counted at the same point; a difference means a window was lost.
        if (m_GlobalVideoStats.decoderPartialFrames != m_PyroWavePartialFrames) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "PyroWave lost-packet count disagrees: %u in the statistics, %u decoded",
                        m_GlobalVideoStats.decoderPartialFrames, m_PyroWavePartialFrames);
        }
        if (m_PyroWaveStaleSkips != 0) {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "PyroWave skipped %u stale frames this session",
                        m_PyroWaveStaleSkips);
        }
        if (m_PyroWaveHeldDecodes != 0) {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "PyroWave held %u decodes clear of a VRR flip this session (average %.2f ms)",
                        m_PyroWaveHeldDecodes,
                        m_PyroWaveHeldUs / 1000.0 / m_PyroWaveHeldDecodes);
        }
        m_PyroWave.reset();
    }
#endif
    m_PyroWaveActive = false;
    m_PyroWaveRejectedFrames = 0;
    m_PyroWavePartialFrames = 0;
    m_PyroWaveHeldDecodes = 0;
    m_PyroWaveHeldUs = 0;
    m_PyroWaveStaleSkips = 0;
    m_PyroWaveSkipRun = 0;
    m_PyroWaveSkipRunWaitUs = 0;
    m_VrrLastIntervalErrorNs = 0;
    m_VrrLastIntervalErrorAtUs = 0;

    if (m_CurrentTestMode != TestMode::TestFrameOnly) {
        Session::get()->getOverlayManager().setOverlayRenderer(nullptr);
    }

    // If we have a separate frontend renderer, free that first
    if (m_FrontendRenderer != m_BackendRenderer) {
        delete m_FrontendRenderer;
    }

    delete m_BackendRenderer;

    m_FrontendRenderer = m_BackendRenderer = nullptr;
}

bool FFmpegVideoDecoder::initializeRendererInternal(IFFmpegRenderer* renderer, PDECODER_PARAMETERS params)
{
    if (renderer->getRendererType() != IFFmpegRenderer::RendererType::Unknown &&
            m_FailedRenderers.find(renderer->getRendererType()) != m_FailedRenderers.end()) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Skipping '%s' due to prior failure",
                    renderer->getRendererName());
        return false;
    }

    if (!renderer->initialize(params)) {
        if (renderer->getInitFailureReason() == IFFmpegRenderer::InitFailureReason::NoSoftwareSupport) {
            m_FailedRenderers.insert(renderer->getRendererType());

            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "'%s' failed to initialize. It will not be tried again.",
                        renderer->getRendererName());
        }

        return false;
    }

    return true;
}

bool FFmpegVideoDecoder::createFrontendRenderer(PDECODER_PARAMETERS params, bool useAlternateFrontend)
{
    bool glIsSlow;
    bool vulkanIsSlow;
#ifdef HAVE_LIBPLACEBO_VULKAN
#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
    // Vulkan is the only Linux frontend that implements IVrrFramePresenter.
    // Treat an active VRR request as an explicit Vulkan preference here so
    // renderer auto-selection cannot silently choose EGL/DRM/direct output and
    // leave Pacer to fall back to fixed V-sync. If Vulkan initialization fails,
    // the existing alternate/direct pass still provides the fixed fallback.
    const bool preferVulkanForVrr = params->enableVrr;
#else
    const bool preferVulkanForVrr = false;
#endif
#endif

    if (!Utils::getEnvironmentVariableOverride("GL_IS_SLOW", &glIsSlow)) {
#ifdef GL_IS_SLOW
        glIsSlow = true;
#else
        glIsSlow = WMUtils::isGpuSlow();
#endif
    }

    if (!Utils::getEnvironmentVariableOverride("VULKAN_IS_SLOW", &vulkanIsSlow)) {
#ifdef VULKAN_IS_SLOW
        vulkanIsSlow = true;
#else
        vulkanIsSlow = WMUtils::isGpuSlow();
#endif
    }

    Q_UNUSED(glIsSlow);
    Q_UNUSED(vulkanIsSlow);

    // For cases where we're already using Vulkan Video decoding, always use the Vulkan renderer too.
    // The alternate frontend logic is primarily for cases where a different renderer like EGL or DRM
    // may provide additional performance or HDR capabilities. Neither of these are true for Vulkan.
    if (useAlternateFrontend && m_BackendRenderer->getRendererType() != IFFmpegRenderer::RendererType::Vulkan) {
        if (params->videoFormat & VIDEO_FORMAT_MASK_10BIT) {
#ifdef HAVE_LIBPLACEBO_VULKAN
            if (!vulkanIsSlow || preferVulkanForVrr) {
                // The Vulkan renderer can also handle HDR with a supported compositor. We prefer
                // rendering HDR with Vulkan if possible since it's more fully featured than DRM.
                m_FrontendRenderer = new PlVkRenderer(false, m_BackendRenderer);
                if (initializeRendererInternal(m_FrontendRenderer, params) && (m_FrontendRenderer->getRendererAttributes() & RENDERER_ATTRIBUTE_HDR_SUPPORT)) {
                    return true;
                }
                delete m_FrontendRenderer;
                m_FrontendRenderer = nullptr;
            }
#endif

#ifdef HAVE_DRM
            // If we're trying to stream HDR, we need to use the DRM renderer in direct
            // rendering mode so it can set the HDR metadata on the display. EGL does
            // not currently support this (and even if it did, Mesa and Wayland don't
            // currently have protocols to actually get that metadata to the display).
            if (m_BackendRenderer->canExportDrmPrime()) {
                m_FrontendRenderer = new DrmRenderer(AV_HWDEVICE_TYPE_NONE, m_BackendRenderer);
                if (initializeRendererInternal(m_FrontendRenderer, params) && (m_FrontendRenderer->getRendererAttributes() & RENDERER_ATTRIBUTE_HDR_SUPPORT)) {
                    return true;
                }
                delete m_FrontendRenderer;
                m_FrontendRenderer = nullptr;
            }
#endif

#ifdef HAVE_LIBPLACEBO_VULKAN
            if (vulkanIsSlow) {
                // Try Vulkan even if it's slow because we have no other renderer
                // that can display HDR properly on Linux.
                m_FrontendRenderer = new PlVkRenderer(false, m_BackendRenderer);
                if (initializeRendererInternal(m_FrontendRenderer, params) && (m_FrontendRenderer->getRendererAttributes() & RENDERER_ATTRIBUTE_HDR_SUPPORT)) {
                    return true;
                }
                delete m_FrontendRenderer;
                m_FrontendRenderer = nullptr;
            }
#endif
        }
        else
        {
#ifdef HAVE_LIBPLACEBO_VULKAN
            if (qgetenv("PREFER_VULKAN") == "1") {
                m_FrontendRenderer = new PlVkRenderer(false, m_BackendRenderer);
                if (initializeRendererInternal(m_FrontendRenderer, params)) {
                    return true;
                }
                delete m_FrontendRenderer;
                m_FrontendRenderer = nullptr;
            }
#endif
        }

#ifdef HAVE_EGL
        // Try EGLRenderer if GL is not slow on this platform
        if (!glIsSlow && m_BackendRenderer->canExportEGL()) {
            m_FrontendRenderer = new EGLRenderer(m_BackendRenderer);
            if (initializeRendererInternal(m_FrontendRenderer, params)) {
                return true;
            }
            delete m_FrontendRenderer;
            m_FrontendRenderer = nullptr;
        }
#endif

        // If we made it here, we failed to create the EGLRenderer
        return false;
    }

    if (m_BackendRenderer->isDirectRenderingSupported()) {
        // The backend renderer can render to the display
        m_FrontendRenderer = m_BackendRenderer;
    }
    else {
        // The backend renderer cannot directly render to the display, so
        // we will create an SDL or DRM renderer to draw the frames.

#ifdef HAVE_DRM
        if (glIsSlow || vulkanIsSlow) {
            // Try DrmRenderer first if we have a slow GPU
            m_FrontendRenderer = new DrmRenderer(AV_HWDEVICE_TYPE_NONE, m_BackendRenderer);
            if (initializeRendererInternal(m_FrontendRenderer, params)) {
                return true;
            }
            delete m_FrontendRenderer;
            m_FrontendRenderer = nullptr;
        }
#endif

#ifdef HAVE_EGL
        // We explicitly skipped EGL in the GL_IS_SLOW case above.
        // If DRM didn't work either, try EGL now.
        if (glIsSlow && m_BackendRenderer->canExportEGL()) {
            m_FrontendRenderer = new EGLRenderer(m_BackendRenderer);
            if (initializeRendererInternal(m_FrontendRenderer, params)) {
                return true;
            }
            delete m_FrontendRenderer;
            m_FrontendRenderer = nullptr;
        }
#endif

        m_FrontendRenderer = new SdlRenderer();
        if (!initializeRendererInternal(m_FrontendRenderer, params)) {
            return false;
        }
    }

    return true;
}

bool FFmpegVideoDecoder::completeInitialization(const AVCodec* decoder, enum AVPixelFormat requiredFormat, PDECODER_PARAMETERS params, TestMode testMode, bool useAlternateFrontend)
{
    // In test-only mode, we should only see test frames
    SDL_assert(!m_TestOnly || testMode != TestMode::NoTesting);

    // Create the frontend renderer based on the capabilities of the backend renderer
    if (!createFrontendRenderer(params, useAlternateFrontend)) {
        return false;
    }

    m_RequiredPixelFormat = requiredFormat;
    m_OriginalVideoWidth = params->width;
    m_OriginalVideoHeight = params->height;
    m_StreamFps = params->frameRate;
    m_VideoFormat = params->videoFormat;
    m_CurrentTestMode = testMode;

    // Remember the user's selected pacing mode so the overlay can distinguish a
    // deliberate Software choice from pacing that was force-enabled by the renderer.

    // Don't bother initializing Pacer if we're not actually going to render
    if (testMode != TestMode::TestFrameOnly) {
        m_Pacer = new Pacer(m_FrontendRenderer);
        int rendererAttributes = m_FrontendRenderer->getRendererAttributes();
        // The user asked for pacing, or the renderer requires it to synchronise with
        // VBlank (fullscreen-exclusive D3D11). Identical to upstream Moonlight — 5.2.0
        // removed the hardware-cadence branch that used to sit in front of this and
        // suppress the software Pacer entirely.
        bool enablePacing = (params->framePacingMode != StreamingPreferences::FP_OFF) ||
                            (params->enableVsync && (rendererAttributes & RENDERER_ATTRIBUTE_FORCE_PACING));
        // ⚠️ The Pacer no longer writes our VIDEO_STATS directly (6.0.0): it publishes a
        // telemetry snapshot that syncPacerTelemetry() folds in. That is why the stats
        // pointer is gone from the constructor.
        if (!m_Pacer->initialize(params->window, params->frameRate, enablePacing,
                                 params->enableVsync,
                                 params->enableVrr,
                                 params->vrrDisplayRefreshHz,
                                 params->smoothVrrFrameTiming,
                                 m_FrontendRenderer->getCalibrationIdentity().isEmpty() ? QString() :
                                 Session::get()->vrrCalibrationContext() + QString("|%1|%2|%3|%4|%5")
                                     .arg(params->width).arg(params->height).arg(params->videoFormat)
                                     .arg(m_FrontendRenderer->getCalibrationIdentity())
                                     .arg(decoder != nullptr ? decoder->name : "pyrowave"),
                                 params->vrrLatencyMode)) {
            return false;
        }
    }

    // PyroWave decodes without FFmpeg; its decoder is already initialized
    if (decoder != nullptr && !initializeAVCodecContext(decoder, requiredFormat, params, testMode)) {
        return false;
    }

    if (testMode != TestMode::TestFrameOnly && !finishRenderInitialization(params)) {
        return false;
    }

    return true;
}

bool FFmpegVideoDecoder::initializeAVCodecContext(const AVCodec* decoder, enum AVPixelFormat requiredFormat,
                                                  PDECODER_PARAMETERS params, TestMode testMode)
{
    m_VideoDecoderCtx = avcodec_alloc_context3(decoder);
    if (!m_VideoDecoderCtx) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Unable to allocate video decoder context");
        return false;
    }

    // Always request low delay decoding
    m_VideoDecoderCtx->flags |= AV_CODEC_FLAG_LOW_DELAY;

    // Allow display of corrupt frames and frames missing references
    m_VideoDecoderCtx->flags |= AV_CODEC_FLAG_OUTPUT_CORRUPT;
    m_VideoDecoderCtx->flags2 |= AV_CODEC_FLAG2_SHOW_ALL;

    // Report decoding errors to allow us to request a key frame
    //
    // With HEVC streams, FFmpeg can drop a frame (hwaccel->start_frame() fails)
    // without telling us. Since we have an infinite GOP length, this causes artifacts
    // on screen that persist for a long time. It's easy to cause this condition
    // by using NVDEC and delaying 100 ms randomly in the render path so the decoder
    // runs out of output buffers.
    m_VideoDecoderCtx->err_recognition = AV_EF_EXPLODE;

    // Enable slice multi-threading for software decoding
    if (!isHardwareAccelerated()) {
        m_VideoDecoderCtx->thread_type = FF_THREAD_SLICE;
        m_VideoDecoderCtx->thread_count = qMin(MAX_SLICES, SDL_GetCPUCount());
    }
    else {
        // No threading for HW decode
        m_VideoDecoderCtx->thread_count = 1;
    }

    // Setup decoding parameters
    m_VideoDecoderCtx->width = params->width;
    m_VideoDecoderCtx->height = params->height;
    m_VideoDecoderCtx->get_format = ffGetFormat;
    m_VideoDecoderCtx->pkt_timebase.num = 1;
    m_VideoDecoderCtx->pkt_timebase.den = 90000;

    // Allocate enough extra frames for Pacer to avoid stalling the decoder.
    // The VRR worker's Smooth profile may hold one more waiting frame than the
    // classic pacer.
    m_VideoDecoderCtx->extra_hw_frames = PACER_MAX_OUTSTANDING_FRAMES +
        static_cast<int>(VrrLargestQueuedFrames - VrrMaximumQueuedFrames);

    // For non-hwaccel decoders, set the pix_fmt to hint to the decoder which
    // format should be used. This is necessary for certain decoders like the
    // out-of-tree nvv4l2dec decoders for L4T platforms. We do not do this
    // for hwaccel decoders because it causes the AV1 Vulkan video decoder in
    // FFmpeg 7.0-8.0 to incorrectly believe ff_get_format() was called.
    // See #1511.
    if (m_HwDecodeCfg == nullptr) {
        m_VideoDecoderCtx->pix_fmt = (requiredFormat != AV_PIX_FMT_NONE) ?
            requiredFormat : m_FrontendRenderer->getPreferredPixelFormat(params->videoFormat);
    }

    AVDictionary* options = nullptr;

    // Allow the backend renderer to attach data to this decoder
    if (!m_BackendRenderer->prepareDecoderContext(m_VideoDecoderCtx, &options)) {
        return false;
    }

    // The V4L2M2M decoders are one of the rare non-hwaccel decoders that allocates
    // hardware frames under the hood. We need to adjust the number of buffers it
    // allocates to ensure it allocates enough for our use case, but not too many.
    // Normal hwaccel decoders will examine the codec/bitstream and the value we
    // set in extra_hw_frames to determine how many buffers are required.
    if (QString::fromUtf8(decoder->name).endsWith("_v4l2m2m", Qt::CaseInsensitive)) {
        // 2 buffers for incoming compressed video data
        av_dict_set_int(&options, "num_output_buffers", 2, 0);

        // 4 ref frames + what pacer holds + a working surface for each output
        //
        // NB: The reason we allocate 4 ref frames and not 16 (H.264 maximum)
        // is because V4L2M2M decoders have reference frame invalidation disabled
        // for compatibility, so we will never actually need 16 reference frames.
        av_dict_set_int(&options, "num_capture_buffers", 4 + PACER_MAX_OUTSTANDING_FRAMES + 2, 0);
    }

    QString optionVarName = QString("%1_AVOPTIONS").arg(decoder->name).toUpper();
    QByteArray optionVarValue = qgetenv(optionVarName.toUtf8());
    if (!optionVarValue.isNull()) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Applying FFmpeg option overrides for %s: %s",
                    decoder->name,
                    optionVarValue.constData());
        av_dict_parse_string(&options, optionVarValue, "=", ":", 0);
    }

    // Nobody must override our ffGetFormat
    SDL_assert(m_VideoDecoderCtx->get_format == ffGetFormat);

    // Stash a pointer to this object in the context
    SDL_assert(m_VideoDecoderCtx->opaque == nullptr);
    m_VideoDecoderCtx->opaque = this;

    int err = avcodec_open2(m_VideoDecoderCtx, decoder, &options);
    av_dict_free(&options);
    if (err < 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Unable to open decoder for format: %x",
                     params->videoFormat);
        return false;
    }

    // FFMpeg doesn't completely initialize the codec until the codec
    // config data comes in. This would be too late for us to change
    // our minds on the selected video codec, so we'll do a trial run
    // now to see if things will actually work when the video stream
    // comes in.
    if (testMode != TestMode::NoTesting) {
        switch (params->videoFormat) {
        case VIDEO_FORMAT_H264:
            m_Pkt->data = (uint8_t*)k_H264TestFrame;
            m_Pkt->size = sizeof(k_H264TestFrame);
            break;
        case VIDEO_FORMAT_H265:
            m_Pkt->data = (uint8_t*)k_HEVCMainTestFrame;
            m_Pkt->size = sizeof(k_HEVCMainTestFrame);
            break;
        case VIDEO_FORMAT_H265_MAIN10:
            m_Pkt->data = (uint8_t*)k_HEVCMain10TestFrame;
            m_Pkt->size = sizeof(k_HEVCMain10TestFrame);
            break;
        case VIDEO_FORMAT_AV1_MAIN8:
            m_Pkt->data = (uint8_t*)k_AV1Main8TestFrame;
            m_Pkt->size = sizeof(k_AV1Main8TestFrame);
            break;
        case VIDEO_FORMAT_AV1_MAIN10:
            m_Pkt->data = (uint8_t*)k_AV1Main10TestFrame;
            m_Pkt->size = sizeof(k_AV1Main10TestFrame);
            break;
        case VIDEO_FORMAT_H264_HIGH8_444:
            m_Pkt->data = (uint8_t*)k_h264High_444TestFrame;
            m_Pkt->size = sizeof(k_h264High_444TestFrame);
            break;
        case VIDEO_FORMAT_H265_REXT8_444:
            m_Pkt->data = (uint8_t*)k_HEVCRExt8_444TestFrame;
            m_Pkt->size = sizeof(k_HEVCRExt8_444TestFrame);
            break;
        case VIDEO_FORMAT_H265_REXT10_444:
            m_Pkt->data = (uint8_t*)k_HEVCRExt10_444TestFrame;
            m_Pkt->size = sizeof(k_HEVCRExt10_444TestFrame);
            break;
        case VIDEO_FORMAT_AV1_HIGH8_444:
            m_Pkt->data = (uint8_t*)k_AV1High8_444TestFrame;
            m_Pkt->size = sizeof(k_AV1High8_444TestFrame);
            break;
        case VIDEO_FORMAT_AV1_HIGH10_444:
            m_Pkt->data = (uint8_t*)k_AV1High10_444TestFrame;
            m_Pkt->size = sizeof(k_AV1High10_444TestFrame);
            break;
        default:
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "No test frame for format: %x",
                         params->videoFormat);
            return false;
        }

        AVFrame* frame = av_frame_alloc();
        if (!frame) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "Failed to allocate frame");
            return false;
        }

        // Some decoders won't output on the first frame, so we'll submit
        // a few test frames if we get an EAGAIN error.
        for (int retries = 0; retries < 5; retries++) {
            // Most FFmpeg decoders process input using a "push" model.
            // We'll see those fail here if the format is not supported.
            err = avcodec_send_packet(m_VideoDecoderCtx, m_Pkt);
            if (err < 0) {
                av_frame_free(&frame);
                char errorstring[512];
                av_strerror(err, errorstring, sizeof(errorstring));
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Test decode failed (avcodec_send_packet): %s", errorstring);
                return false;
            }

            // A few FFmpeg decoders (h264_mmal) process here using a "pull" model.
            // Those decoders will fail here if the format is not supported.
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(62, 28, 100)
            err = avcodec_receive_frame_flags(m_VideoDecoderCtx, frame,
                                              AV_CODEC_RECEIVE_FRAME_FLAG_SYNCHRONOUS);
#else
            err = avcodec_receive_frame(m_VideoDecoderCtx, frame);
#endif
            if (err == AVERROR(EAGAIN)) {
                // Wait a little while to let the hardware work
                SDL_Delay(100);
            }
            else {
                // Done!
                break;
            }
        }

        if (err < 0) {
            char errorstring[512];
            av_strerror(err, errorstring, sizeof(errorstring));
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "Test decode failed (avcodec_receive_frame): %s", errorstring);
            av_frame_free(&frame);
            return false;
        }

        // Allow the renderer to do any validation it wants on this frame
        if (!m_FrontendRenderer->testRenderFrame(frame)) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "Test decode failed (testRenderFrame)");
            av_frame_free(&frame);
            return false;
        }

        av_frame_free(&frame);

        // Flush the codec to prepare for the real stream if we're
        // going to use this decoder instance for streaming later
        if (testMode == TestMode::TestFrame) {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "Test decode successful");
            avcodec_flush_buffers(m_VideoDecoderCtx);
        }
    }

    return true;
}

bool FFmpegVideoDecoder::finishRenderInitialization(PDECODER_PARAMETERS params)
{
    if ((params->videoFormat & VIDEO_FORMAT_MASK_H264) &&
            !(m_BackendRenderer->getDecoderCapabilities() & CAPABILITY_REFERENCE_FRAME_INVALIDATION_AVC)) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Using H.264 SPS fixup");
        m_NeedsSpsFixup = true;
    }
    else {
        m_NeedsSpsFixup = false;
    }

    // Tell overlay manager to use this frontend renderer
    Session::get()->getOverlayManager().setOverlayRenderer(m_FrontendRenderer);

    // Allow the renderer to perform final preparations for rendering
    m_FrontendRenderer->prepareToRender();

    // Only create the decoder thread when instantiating the decoder for real. It will use APIs from
    // moonlight-common-c that can only be legally called with an established connection.
    m_DecoderThread = SDL_CreateThread(FFmpegVideoDecoder::decoderThreadProcThunk, "FFDecoder", (void*)this);
    if (m_DecoderThread == nullptr) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Failed to create decoder thread: %s", SDL_GetError());
        return false;
    }

    if (m_FrontendRenderer->getRendererType() != m_BackendRenderer->getRendererType()) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Renderer '%s' with '%s' backend chosen",
                    m_FrontendRenderer->getRendererName(),
                    m_BackendRenderer->getRendererName());
    }
    else {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Renderer '%s' chosen",
                    m_FrontendRenderer->getRendererName());
    }

    return true;
}

void FFmpegVideoDecoder::addVideoStats(VIDEO_STATS& src, VIDEO_STATS& dst)
{
    dst.receivedFrames += src.receivedFrames;
    dst.decodedFrames += src.decodedFrames;
    dst.renderedFrames += src.renderedFrames;
    dst.totalFrames += src.totalFrames;
    dst.networkDroppedFrames += src.networkDroppedFrames;
    dst.pacerDroppedFrames += src.pacerDroppedFrames;
    dst.decoderSkippedFrames += src.decoderSkippedFrames;
    dst.decoderPartialFrames += src.decoderPartialFrames;
    dst.decoderRejectedFrames += src.decoderRejectedFrames;
    dst.receivedBytes += src.receivedBytes;
    // Keep the latest 30-interval snapshot instead of widening its window when
    // merging the one-second overlay windows or whole-session log statistics.
    // A newer unavailable snapshot must also replace older valid evidence.
    if (src.incomingTimingSequence > dst.incomingTimingSequence) {
        dst.incomingTimingSequence = src.incomingTimingSequence;
        dst.incomingTimingVarianceTicksSquared = src.incomingTimingVarianceTicksSquared;
        dst.incomingTimingValid = src.incomingTimingValid;
    }
    dst.vrrPacingDroppedFrames += src.vrrPacingDroppedFrames;
    dst.vrrEligibleFrames += src.vrrEligibleFrames;
    dst.vrrPrepareLateFrames += src.vrrPrepareLateFrames;
    if (src.vrrReadiness.atUs > dst.vrrReadiness.atUs) {
        dst.vrrReadiness = src.vrrReadiness;
        dst.vrrOnTimeTargetPerMillion = src.vrrOnTimeTargetPerMillion;
        dst.vrrBufferAtLimit = src.vrrBufferAtLimit;
    }
    dst.vrrQueueResidenceUs += src.vrrQueueResidenceUs;
    dst.vrrDecodeWaitUs += src.vrrDecodeWaitUs;
    dst.vrrBufferUs += src.vrrBufferUs;
    dst.vrrPreparationUs += src.vrrPreparationUs;
    dst.vrrPresentCallUs += src.vrrPresentCallUs;
    dst.vrrGpuReadyWaitUs += src.vrrGpuReadyWaitUs;
    dst.vrrGpuReadyWaitFrames += src.vrrGpuReadyWaitFrames;
    dst.vrrPresentedFrames += src.vrrPresentedFrames;
    dst.vrrQueuePacingUs += src.vrrQueuePacingUs;
    dst.vrrLatchedFrames += src.vrrLatchedFrames;
    dst.vrrMotionPairs += src.vrrMotionPairs;
    dst.vrrMotionHitches += src.vrrMotionHitches;
    dst.vrrCadenceIntervals += src.vrrCadenceIntervals;
    dst.vrrCadenceHitches += src.vrrCadenceHitches;
    dst.vrrEstimatedCadenceIntervals += src.vrrEstimatedCadenceIntervals;
    dst.vrrEstimatedCadenceHitches += src.vrrEstimatedCadenceHitches;
    dst.vrrTargetWaitEntryLateFrames += src.vrrTargetWaitEntryLateFrames;
    dst.vrrPresentFailedFrames += src.vrrPresentFailedFrames;
    dst.vrrPresentCancelledFrames += src.vrrPresentCancelledFrames;
    dst.vrrSpacingCorrections += src.vrrSpacingCorrections;
    dst.vrrTelemetryActive = dst.vrrTelemetryActive || src.vrrTelemetryActive;
    // These are decision-time VRR state rather than counters. Preserve the
    // newest complete sample; a Pacer-local sequence can restart when a
    // decoder is reinitialized, so timestamp is the primary ordering key.
    // Zeros are valid state values during startup/rebase.
    const bool sourceHasNewerVrrState = src.vrrStateSequence != 0 &&
        (src.vrrStateSampleTimeUs > dst.vrrStateSampleTimeUs ||
         (src.vrrStateSampleTimeUs == dst.vrrStateSampleTimeUs &&
          src.vrrStateSequence > dst.vrrStateSequence));
    if (sourceHasNewerVrrState) {
        dst.vrrStateSequence = src.vrrStateSequence;
        dst.vrrStateSampleTimeUs = src.vrrStateSampleTimeUs;
        dst.vrrReadinessBudgetUs = src.vrrReadinessBudgetUs;
        dst.vrrTimingBudgetUs = src.vrrTimingBudgetUs;
        dst.vrrRenderLeadUs = src.vrrRenderLeadUs;
        dst.vrrRenderWakeLeadUs = src.vrrRenderWakeLeadUs;
        dst.vrrTargetWakeLeadUs = src.vrrTargetWakeLeadUs;
        dst.vrrGuardUs = src.vrrGuardUs;
        dst.vrrSourcePeriodUs = src.vrrSourcePeriodUs;
        dst.vrrAppliedBufferUs = src.vrrAppliedBufferUs;
        dst.vrrBufferCapUs = src.vrrBufferCapUs;
        dst.vrrGpuReadinessLeadUs = src.vrrGpuReadinessLeadUs;
        dst.vrrPrepareLatenessP50Us = src.vrrPrepareLatenessP50Us;
        dst.vrrPrepareLatenessP95Us = src.vrrPrepareLatenessP95Us;
        dst.vrrPrepareLatenessP99Us = src.vrrPrepareLatenessP99Us;
        dst.vrrSubmitErrorP50Us = src.vrrSubmitErrorP50Us;
        dst.vrrSubmitErrorP95Us = src.vrrSubmitErrorP95Us;
        dst.vrrSubmitErrorP99Us = src.vrrSubmitErrorP99Us;
        dst.vrrSubmitErrorMaxUs = src.vrrSubmitErrorMaxUs;
    }
    dst.totalReassemblyTimeUs += src.totalReassemblyTimeUs;
    dst.totalDecodeTimeUs += src.totalDecodeTimeUs;
    dst.totalDecodeQueueTimeUs += src.totalDecodeQueueTimeUs;
    dst.totalClientProcessingTimeUs += src.totalClientProcessingTimeUs;
    dst.totalQueuePacingTimeUs += src.totalQueuePacingTimeUs;
    dst.totalRenderingTimeUs += src.totalRenderingTimeUs;

    if (dst.minHostProcessingLatency == 0) {
        dst.minHostProcessingLatency = src.minHostProcessingLatency;
    }
    else if (src.minHostProcessingLatency != 0) {
        dst.minHostProcessingLatency = qMin(dst.minHostProcessingLatency, src.minHostProcessingLatency);
    }
    dst.maxHostProcessingLatency = qMax(dst.maxHostProcessingLatency, src.maxHostProcessingLatency);
    dst.totalHostProcessingLatency += src.totalHostProcessingLatency;
    dst.framesWithHostProcessingLatency += src.framesWithHostProcessingLatency;

    if (!LiGetEstimatedRttInfo(&dst.lastRtt, &dst.lastRttVariance)) {
        dst.lastRtt = 0;
        dst.lastRttVariance = 0;
    }
    else {
        // Our logic to determine if RTT is valid depends on us never
        // getting an RTT of 0. ENet currently ensures RTTs are >= 1.
        SDL_assert(dst.lastRtt > 0);
    }

    // Initialize the measurement start point if this is the first video stat window
    if (!dst.measurementStartUs) {
        dst.measurementStartUs = src.measurementStartUs;
    }

    // The following code assumes the global measure was already started first
    SDL_assert(dst.measurementStartUs <= src.measurementStartUs);

    double timeDiffSecs = (double)(LiGetMicroseconds() - dst.measurementStartUs) / 1000000.0;
    dst.totalFps        = (double)dst.totalFrames / timeDiffSecs;
    dst.receivedFps     = (double)dst.receivedFrames / timeDiffSecs;
    dst.decodedFps      = (double)dst.decodedFrames / timeDiffSecs;
    dst.renderedFps     = (double)dst.renderedFrames / timeDiffSecs;
    dst.receivedMbps    = (double)dst.receivedBytes * 8 / 1000000.0 / timeDiffSecs;
}

void FFmpegVideoDecoder::syncPacerTelemetry()
{
    if (m_Pacer == nullptr) {
        return;
    }

    const PacerTelemetrySnapshot snapshot = m_Pacer->telemetrySnapshot();
    if (snapshot.sequence == m_LastPacerTelemetry.sequence) {
        return;
    }

    const auto delta = [](uint64_t current, uint64_t previous) {
        // A Pacer instance publishes cumulative counters for its whole
        // lifetime. Treat an unexpected decrease as a fresh baseline rather
        // than allowing unsigned underflow to manufacture a huge window.
        return current >= previous ? current - previous : current;
    };

    m_ActiveWndVideoStats.renderedFrames += static_cast<uint32_t>(
        delta(snapshot.renderedFrames, m_LastPacerTelemetry.renderedFrames));
    m_ActiveWndVideoStats.pacerDroppedFrames += static_cast<uint32_t>(
        delta(snapshot.pacerDroppedFrames,
              m_LastPacerTelemetry.pacerDroppedFrames));
    m_ActiveWndVideoStats.totalClientProcessingTimeUs +=
        delta(snapshot.totalClientProcessingTimeUs,
              m_LastPacerTelemetry.totalClientProcessingTimeUs);
    m_ActiveWndVideoStats.totalQueuePacingTimeUs +=
        delta(snapshot.totalQueuePacingTimeUs,
              m_LastPacerTelemetry.totalQueuePacingTimeUs);
    m_ActiveWndVideoStats.totalRenderingTimeUs +=
        delta(snapshot.totalRenderingTimeUs,
              m_LastPacerTelemetry.totalRenderingTimeUs);

    m_ActiveWndVideoStats.vrrTelemetryActive =
        m_ActiveWndVideoStats.vrrTelemetryActive || snapshot.vrrActive;
    m_ActiveWndVideoStats.vrrReadiness = snapshot.vrrReadiness;
    m_ActiveWndVideoStats.vrrOnTimeTargetPerMillion = snapshot.vrrOnTimeTargetPerMillion;
    m_ActiveWndVideoStats.vrrBufferAtLimit = snapshot.vrrBufferAtLimit;
    m_ActiveWndVideoStats.vrrPacingDroppedFrames +=
        delta(snapshot.vrrPacingDroppedFrames,
              m_LastPacerTelemetry.vrrPacingDroppedFrames);
    m_ActiveWndVideoStats.vrrEligibleFrames +=
        delta(snapshot.vrrEligibleFrames,
              m_LastPacerTelemetry.vrrEligibleFrames);
    m_ActiveWndVideoStats.vrrPrepareLateFrames +=
        delta(snapshot.vrrPrepareLateFrames,
              m_LastPacerTelemetry.vrrPrepareLateFrames);
    m_ActiveWndVideoStats.vrrQueueResidenceUs +=
        delta(snapshot.vrrQueueResidenceUs, m_LastPacerTelemetry.vrrQueueResidenceUs);
    m_ActiveWndVideoStats.vrrDecodeWaitUs +=
        delta(snapshot.vrrDecodeWaitUs, m_LastPacerTelemetry.vrrDecodeWaitUs);
    m_ActiveWndVideoStats.vrrBufferUs +=
        delta(snapshot.vrrBufferUs, m_LastPacerTelemetry.vrrBufferUs);
    m_ActiveWndVideoStats.vrrPreparationUs +=
        delta(snapshot.vrrPreparationUs, m_LastPacerTelemetry.vrrPreparationUs);
    m_ActiveWndVideoStats.vrrPresentCallUs +=
        delta(snapshot.vrrPresentCallUs, m_LastPacerTelemetry.vrrPresentCallUs);
    m_ActiveWndVideoStats.vrrGpuReadyWaitUs +=
        delta(snapshot.vrrGpuReadyWaitUs, m_LastPacerTelemetry.vrrGpuReadyWaitUs);
    m_ActiveWndVideoStats.vrrGpuReadyWaitFrames +=
        delta(snapshot.vrrGpuReadyWaitFrames, m_LastPacerTelemetry.vrrGpuReadyWaitFrames);
    m_ActiveWndVideoStats.vrrPresentedFrames +=
        delta(snapshot.vrrPresentedFrames, m_LastPacerTelemetry.vrrPresentedFrames);
    m_ActiveWndVideoStats.vrrQueuePacingUs +=
        delta(snapshot.vrrQueuePacingUs, m_LastPacerTelemetry.vrrQueuePacingUs);
    m_ActiveWndVideoStats.vrrLatchedFrames +=
        delta(snapshot.vrrLatchedFrames, m_LastPacerTelemetry.vrrLatchedFrames);
    m_ActiveWndVideoStats.vrrMotionPairs +=
        delta(snapshot.vrrMotionPairs, m_LastPacerTelemetry.vrrMotionPairs);
    m_ActiveWndVideoStats.vrrMotionHitches +=
        delta(snapshot.vrrMotionHitches, m_LastPacerTelemetry.vrrMotionHitches);
    m_ActiveWndVideoStats.vrrCadenceIntervals +=
        delta(snapshot.vrrCadenceIntervals, m_LastPacerTelemetry.vrrCadenceIntervals);
    m_ActiveWndVideoStats.vrrCadenceHitches +=
        delta(snapshot.vrrCadenceHitches, m_LastPacerTelemetry.vrrCadenceHitches);
    m_ActiveWndVideoStats.vrrEstimatedCadenceIntervals +=
        delta(snapshot.vrrEstimatedCadenceIntervals, m_LastPacerTelemetry.vrrEstimatedCadenceIntervals);
    m_ActiveWndVideoStats.vrrEstimatedCadenceHitches +=
        delta(snapshot.vrrEstimatedCadenceHitches, m_LastPacerTelemetry.vrrEstimatedCadenceHitches);
    m_ActiveWndVideoStats.vrrTargetWaitEntryLateFrames +=
        delta(snapshot.vrrTargetWaitEntryLateFrames,
              m_LastPacerTelemetry.vrrTargetWaitEntryLateFrames);
    m_ActiveWndVideoStats.vrrPresentFailedFrames +=
        delta(snapshot.vrrPresentFailedFrames,
              m_LastPacerTelemetry.vrrPresentFailedFrames);
    m_ActiveWndVideoStats.vrrPresentCancelledFrames +=
        delta(snapshot.vrrPresentCancelledFrames,
              m_LastPacerTelemetry.vrrPresentCancelledFrames);
    m_ActiveWndVideoStats.vrrSpacingCorrections +=
        delta(snapshot.vrrSpacingCorrections,
              m_LastPacerTelemetry.vrrSpacingCorrections);

    if (snapshot.vrrStateSequence > m_LastPacerTelemetry.vrrStateSequence) {
        m_ActiveWndVideoStats.vrrStateSequence = snapshot.vrrStateSequence;
        m_ActiveWndVideoStats.vrrStateSampleTimeUs =
            snapshot.vrrStateSampleTimeUs;
        m_ActiveWndVideoStats.vrrReadinessBudgetUs =
            snapshot.vrrReadinessBudgetUs;
        m_ActiveWndVideoStats.vrrTimingBudgetUs = snapshot.vrrTimingBudgetUs;
        m_ActiveWndVideoStats.vrrRenderLeadUs = snapshot.vrrRenderLeadUs;
        m_ActiveWndVideoStats.vrrRenderWakeLeadUs =
            snapshot.vrrRenderWakeLeadUs;
        m_ActiveWndVideoStats.vrrTargetWakeLeadUs =
            snapshot.vrrTargetWakeLeadUs;
        m_ActiveWndVideoStats.vrrGuardUs = snapshot.vrrGuardUs;
        m_ActiveWndVideoStats.vrrSourcePeriodUs = snapshot.vrrSourcePeriodUs;
        m_ActiveWndVideoStats.vrrAppliedBufferUs = snapshot.vrrAppliedBufferUs;
        m_ActiveWndVideoStats.vrrBufferCapUs = snapshot.vrrBufferCapUs;
        m_ActiveWndVideoStats.vrrGpuReadinessLeadUs = snapshot.vrrGpuReadinessLeadUs;
        m_ActiveWndVideoStats.vrrPrepareLatenessP50Us =
            snapshot.vrrPrepareLatenessP50Us;
        m_ActiveWndVideoStats.vrrPrepareLatenessP95Us =
            snapshot.vrrPrepareLatenessP95Us;
        m_ActiveWndVideoStats.vrrPrepareLatenessP99Us =
            snapshot.vrrPrepareLatenessP99Us;
        m_ActiveWndVideoStats.vrrSubmitErrorP50Us =
            snapshot.vrrSubmitErrorP50Us;
        m_ActiveWndVideoStats.vrrSubmitErrorP95Us =
            snapshot.vrrSubmitErrorP95Us;
        m_ActiveWndVideoStats.vrrSubmitErrorP99Us =
            snapshot.vrrSubmitErrorP99Us;
        m_ActiveWndVideoStats.vrrSubmitErrorMaxUs =
            snapshot.vrrSubmitErrorMaxUs;
    }

    m_LastPacerTelemetry = snapshot;
}

void FFmpegVideoDecoder::finalizeActiveVideoStats()
{
    if (m_ActiveWndVideoStats.measurementStartUs == 0) {
        return;
    }

    addVideoStats(m_ActiveWndVideoStats, m_GlobalVideoStats);
    SDL_zero(m_ActiveWndVideoStats);
}

// The codec as the overlay names it, for the card's Video stream line and the bar alike.
static const char* videoCodecName(int videoFormat)
{
    const bool hdr = LiGetCurrentHostDisplayHdrMode();
    switch (videoFormat)
    {
    case VIDEO_FORMAT_H264:              return "H.264";
    case VIDEO_FORMAT_H264_HIGH8_444:    return "H.264 4:4:4";
    case VIDEO_FORMAT_H265:              return "HEVC";
    case VIDEO_FORMAT_H265_REXT8_444:    return "HEVC 4:4:4";
    case VIDEO_FORMAT_H265_MAIN10:       return hdr ? "HEVC 10-bit HDR" : "HEVC 10-bit SDR";
    case VIDEO_FORMAT_H265_REXT10_444:   return hdr ? "HEVC 10-bit HDR 4:4:4" : "HEVC 10-bit SDR 4:4:4";
    case VIDEO_FORMAT_AV1_MAIN8:         return "AV1";
    case VIDEO_FORMAT_AV1_HIGH8_444:     return "AV1 4:4:4";
    case VIDEO_FORMAT_AV1_MAIN10:        return hdr ? "AV1 10-bit HDR" : "AV1 10-bit SDR";
    case VIDEO_FORMAT_AV1_HIGH10_444:    return hdr ? "AV1 10-bit HDR 4:4:4" : "AV1 10-bit SDR 4:4:4";
    case VIDEO_FORMAT_PYROWAVE:          return "PyroWave";
    case VIDEO_FORMAT_PYROWAVE_444:      return "PyroWave 4:4:4";
    case VIDEO_FORMAT_PYROWAVE_HDR10:    return hdr ? "PyroWave 10-bit HDR" : "PyroWave 10-bit SDR";
    case VIDEO_FORMAT_PYROWAVE_HDR10_444: return hdr ? "PyroWave 10-bit HDR 4:4:4" : "PyroWave 10-bit SDR 4:4:4";
    default:
        SDL_assert(false);
        return "UNKNOWN";
    }
}

void FFmpegVideoDecoder::stringifyVideoStats(VIDEO_STATS& stats, char* output, int length)
{
    int offset = 0;
    const char* codecString;
    int ret;
    // Match the worker's deep-trace switch, including Settings-enabled tracing.
    // SDL2-compat may cache an older environment from before the connection.
    const bool advancedStats = qEnvironmentVariable("MOONLIGHT_VRR_DEEP_TRACE")
        .startsWith(QLatin1Char('1'));

    // Start with an empty string
    output[offset] = 0;

    // The log summary, and since 8.3.0 only that: the overlay builds its own card and bar
    // (buildOverlayCard, buildOverlayBar). Every line, whatever the overlay shows, because a
    // diagnostic log that silently empties itself when the user has the overlay off — the
    // default — is worse than useless: the people least likely to run the overlay are the ones
    // we ask for logs. WANT() stays so each block still says which item it is.
    const int items = StreamingPreferences::OI_ALL;
#define WANT(bit) ((items & StreamingPreferences::bit) != 0)

    codecString = videoCodecName(m_VideoFormat);

    // The host block is resolved first because the two section headings only earn
    // their place as a pair: with no host section there is nothing to tell apart.
    HostMetrics hostMetrics{};
    bool showHostSection = false;
    if (WANT(OI_HOST_METRICS)) {
        Session* s = Session::get();
        if (s != nullptr) {
            hostMetrics = s->getHostMetrics();
            showHostSection = (hostMetrics.gpu >= 0 || hostMetrics.gpuEnc >= 0 ||
                               hostMetrics.gpuTemp >= 0 || hostMetrics.vramUsed >= 0 ||
                               hostMetrics.cpu >= 0 || hostMetrics.netTx >= 0);
        }
    }

    if (showHostSection) {
        ret = snprintf(&output[offset], length - offset,
                       "--- Client Metrics (StreamLight) ---\n");
        if (ret < 0 || ret >= length - offset) {
            SDL_assert(false);
            return;
        }
        offset += ret;
    }

    if (stats.receivedFps > 0) {
        // PyroWave (6.4.0) decodes without an FFmpeg context, so its size comes from the
        // stream parameters instead.
        if (m_VideoDecoderCtx != nullptr || m_PyroWaveActive) {
            if (WANT(OI_VIDEO)) {
                ret = snprintf(&output[offset],
                               length - offset,
                               "Video stream: %dx%d %.2f FPS (Codec: %s)\n",
                               m_VideoDecoderCtx != nullptr ? m_VideoDecoderCtx->width : m_OriginalVideoWidth,
                               m_VideoDecoderCtx != nullptr ? m_VideoDecoderCtx->height : m_OriginalVideoHeight,
                               stats.totalFps,
                               codecString);
                if (ret < 0 || ret >= length - offset) {
                    SDL_assert(false);
                    return;
                }
                offset += ret;
            }

            if (WANT(OI_BITRATE)) {
                // The log summary describes the session, and the tracker's figures do not:
                // its average covers the last 2.25 s and its peak the last 10 s before the
                // line is written — the quit, the menu, the black screen. Bytes over the
                // same span as the frame rates (addVideoStats).
                ret = snprintf(&output[offset], length - offset,
                               "Bitrate: %.1f Mbps (session average)\n",
                               stats.receivedMbps);
                if (ret < 0 || ret >= length - offset) {
                    SDL_assert(false);
                    return;
                }
                offset += ret;
            }
        }

        if (WANT(OI_FRAMERATES)) {
            ret = snprintf(&output[offset],
                           length - offset,
                           "Incoming frame rate from network: %.2f FPS\n"
                           "Decoding frame rate: %.2f FPS\n"
                           "Rendering frame rate: %.2f FPS\n",
                           stats.receivedFps,
                           stats.decodedFps,
                           stats.renderedFps);
            if (ret < 0 || ret >= length - offset) {
                SDL_assert(false);
                return;
            }
            offset += ret;
        }
    }

    if (WANT(OI_HOST_LATENCY)) {
        if (stats.framesWithHostProcessingLatency > 0) {
            ret = snprintf(&output[offset],
                           length - offset,
                           "Host processing latency min/max/average: %.1f/%.1f/%.1f ms\n",
                           (float)stats.minHostProcessingLatency / 10,
                           (float)stats.maxHostProcessingLatency / 10,
                           (float)stats.totalHostProcessingLatency / 10 / stats.framesWithHostProcessingLatency);
        } else {
            ret = snprintf(&output[offset],
                           length - offset,
                           "Host processing latency min/max/average: N/A\n");
        }
        if (ret < 0 || ret >= length - offset) {
            SDL_assert(false);
            return;
        }
        offset += ret;
    }

    if (stats.renderedFrames != 0) {
        char rttString[32];

        if (stats.lastRtt != 0) {
            snprintf(rttString, sizeof(rttString), "%u ms (variance: %u ms)", stats.lastRtt, stats.lastRttVariance);
        }
        else {
            snprintf(rttString, sizeof(rttString), "N/A");
        }

        // One snprintf per line now rather than one for the group: they are four
        // independent choices, and a shared format string cannot honour three of
        // them and drop the fourth.
        if (WANT(OI_NET_DROPS)) {
            ret = snprintf(&output[offset], length - offset,
                           "Frames dropped by your network connection: %.2f%%\n",
                           (float)stats.networkDroppedFrames / stats.totalFrames * 100);
            if (ret < 0 || ret >= length - offset) { SDL_assert(false); return; }
            offset += ret;
            // PyroWave shows a frame that lost packets instead of dropping it, blurred where
            // the data is missing (#26): the line above stays at 0% while the picture
            // flickers. Only PyroWave delivers incomplete frames. "Rejected" are the ones
            // that lost too much to decode at all — not shown, and counted nowhere else.
            if (m_PyroWaveActive) {
                ret = snprintf(&output[offset], length - offset,
                               "Frames decoded with lost packets: %.2f%% (rejected %.2f%%)\n",
                               stats.totalFrames ? (float)stats.decoderPartialFrames / stats.totalFrames * 100 : 0.0f,
                               stats.totalFrames ? (float)stats.decoderRejectedFrames / stats.totalFrames * 100 : 0.0f);
                if (ret < 0 || ret >= length - offset) { SDL_assert(false); return; }
                offset += ret;
            }
        }
        if (WANT(OI_JITTER_DROPS)) {
            ret = snprintf(&output[offset], length - offset,
                           "Frames dropped by client pacing: %.2f%%\n",
                           (float)stats.pacerDroppedFrames / stats.decodedFrames * 100);
            if (ret < 0 || ret >= length - offset) { SDL_assert(false); return; }
            offset += ret;
            // PyroWave (6.4.0) skips a frame before decoding it when a newer one is already
            // waiting: every frame decodes on its own, so an old one is only GPU time lost.
            // Those never reach the pacer, hence a line of their own. Other codecs never skip.
            if (m_PyroWaveActive) {
                ret = snprintf(&output[offset], length - offset,
                               "Frames skipped before decoding: %.2f%%\n",
                               stats.totalFrames ? (float)stats.decoderSkippedFrames / stats.totalFrames * 100 : 0.0f);
                if (ret < 0 || ret >= length - offset) { SDL_assert(false); return; }
                offset += ret;
            }
        }
        if (WANT(OI_LATENCY)) {
            ret = snprintf(&output[offset], length - offset,
                           "Average network latency: %s\n", rttString);
            if (ret < 0 || ret >= length - offset) { SDL_assert(false); return; }
            offset += ret;
        }
        if (WANT(OI_DECODE_TIME)) {
            // As in Nonary's vrr18: the share of the decoding time spent queued behind the
            // decoder, already part of the first figure, not added to it.
            ret = snprintf(&output[offset], length - offset,
                           "Average decoding time: %.2f ms (waiting for the decoder %.2f ms)\n",
                           (double)(stats.totalDecodeTimeUs / 1000.0) / stats.decodedFrames,
                           (double)(stats.totalDecodeQueueTimeUs / 1000.0) / stats.decodedFrames);
            if (ret < 0 || ret >= length - offset) { SDL_assert(false); return; }
            offset += ret;
        }
        if (WANT(OI_QUEUE_DELAY)) {
            ret = snprintf(&output[offset], length - offset,
                           "Average frame queue delay: %.2f ms\n",
                           (double)(stats.totalQueuePacingTimeUs / 1000.0) / stats.renderedFrames);
            if (ret < 0 || ret >= length - offset) { SDL_assert(false); return; }
            offset += ret;
        }
        if (WANT(OI_RENDER_TIME)) {
            ret = snprintf(&output[offset], length - offset,
                           "Average rendering time (including monitor V-sync latency): %.2f ms\n",
                           (double)(stats.totalRenderingTimeUs / 1000.0) / stats.renderedFrames);
            if (ret < 0 || ret >= length - offset) { SDL_assert(false); return; }
            offset += ret;
        }
    }

    // ⚠️ A "Frame pacing:" line stood here and was removed in 5.2.0. It reported which
    // mechanism was really running — Off, Software, or "Software (forced by V-Sync)"
    // when the renderer required the Pacer despite the user choosing Off, which was the
    // whole point of 4.4.1. Upstream Moonlight has no such line; with the hardware
    // cadence gone in the same release there was nothing left for it to say that the
    // Frame pacing setting did not already say, so it went with it.

    // What the display pipeline actually did with our presents. The instrument the 5.1.x
    // investigation was decided with, back for the 5.6.0 fractional V-Sync experiment.
    //
    // It reads what it asked for next to what happened, in one line, because the pair is
    // the finding: a flawless 2.00 v/f with the wait sitting at a frame period is issue
    // #9 exactly, and a cadence figure on its own says everything is fine there.
    if (WANT(OI_CADENCE)) {
        PACING_MEASUREMENT measurement;
        if (m_FrontendRenderer != nullptr && m_FrontendRenderer->getPacingMeasurement(&measurement)) {
            // ⚠️ "immediate" and not "1:1": a sync interval of 0 does not ask for one
            // V-blank per frame, it asks for no wait at all and lets DWM decide when the
            // frame is shown. Printing 1:1 there would invent a cadence we never asked for
            // and make the OFF baseline look like a weaker version of the ON case.
            char askedBuf[32];
            if (measurement.syncInterval >= 2) {
                snprintf(askedBuf, sizeof(askedBuf), "%d:%d asked", measurement.syncInterval, measurement.syncInterval);
            }
            else {
                snprintf(askedBuf, sizeof(askedBuf), "immediate");
            }

            if (measurement.vblanksPerFrame < 0) {
                // The adapter's refresh counter disagrees with its panel, so there is no
                // honest V-blank figure to show. The wait and the queue are measured
                // without it and are the two that matter anyway.
                ret = snprintf(&output[offset], length - offset,
                               "Cadence: %s, queue %.1f (%d-%d), wait %.2f ms (max %.2f, %u blocked) [V-blanks not reported]\n",
                               askedBuf, measurement.queueDepthVblanks,
                               measurement.queueMin, measurement.queueMax,
                               measurement.presentWaitMs,
                               measurement.presentWaitMaxMs, measurement.blockedPresents);
            }
            else {
                ret = snprintf(&output[offset], length - offset,
                               "Cadence: %s, %.2f v/f (%d-%d), queue %.1f (%d-%d), wait %.2f ms (max %.2f, %u blocked, %u slips)\n",
                               askedBuf, measurement.vblanksPerFrame, measurement.minVblanks,
                               measurement.maxVblanks, measurement.queueDepthVblanks,
                               measurement.queueMin, measurement.queueMax,
                               measurement.presentWaitMs, measurement.presentWaitMaxMs,
                               measurement.blockedPresents, measurement.cadenceSlips);
            }
        }
        else {
            // ⚠️ The summary asks for every line, but this one needs instrumentation that
            // only runs when the overlay's Presentation cadence is switched on. With nothing
            // measured there is nothing to record, and "measuring..." in a log written after
            // the stream ended would be a lie.
            ret = 0;
        }
        if (ret < 0 || ret >= length - offset) { SDL_assert(false); return; }
        offset += ret;
    }

    // VRR pacing (6.0.0) — Nonary's own readout. The §73.10 merge kept our per-item overlay
    // and left this block out, so the first runtime test could compare the three timing
    // profiles only by their buffer (§73.13). When VRR was asked for and is not running, the
    // line also says why, which until now only the log did (§73.14).
    if (WANT(OI_VRR)) {
        Session* session = Session::get();
        const bool requested = session != nullptr && session->isVrrRequested();
        if (stats.vrrTelemetryActive || stats.vrrEligibleFrames != 0 ||
                stats.vrrPacingDroppedFrames != 0 ||
                stats.vrrPresentFailedFrames != 0 ||
                stats.vrrPresentCancelledFrames != 0) {
            if (stats.vrrReadiness.samples == 0) {
                ret = snprintf(&output[offset], length - offset,
                               "VRR pacing: %s (starting...)\n",
                               stats.vrrTelemetryActive ? "Active" : "Inactive");
            }
            else {
                const auto& readiness = stats.vrrReadiness;
                const uint64_t lateFrames = qMin(readiness.misses, readiness.samples);
                const double readyOnTimePercent =
                    static_cast<double>(readiness.samples - lateFrames) *
                    100.0 / static_cast<double>(readiness.samples);

                if (readiness.intervalPolicy) {
                    // As at tag v6.1.0-vrr17: the smoothness window follows the timing
                    // profile's target (1 / 2 / 5 minutes) and the tolerance is the one the
                    // controller actually used. Keep this in step with the import pin.
                    const auto& interval = readiness.interval;
                    char score[32], average[32];
                    const char* scoreWindow =
                        stats.vrrOnTimeTargetPerMillion == 999900 ? "5m" :
                        stats.vrrOnTimeTargetPerMillion == 995000 ? "2m" :
                        stats.vrrOnTimeTargetPerMillion == 990000 ? "1m" : "30s";
                    if (interval.evaluatedUs)
                        snprintf(score, sizeof(score), "%.2f%%", interval.qualityPercent());
                    else snprintf(score, sizeof(score), "collecting");
                    // Nonary's average needs a full second of consecutive frames, and any dropped
                    // frame or cadence break starts that second over, so with interruptions more
                    // often than once a second the live figure is almost never there (6.4.0, §81.11).
                    // The last one measured is kept and shown with its age instead of "collecting".
                    const uint64_t nowUs = LiGetMicroseconds();
                    const uint64_t lastAtUs = m_VrrLastIntervalErrorAtUs.load();
                    if (interval.averageValid) {
                        m_VrrLastIntervalErrorNs.store(uint64_t(interval.averageErrorUs * 1000.0));
                        m_VrrLastIntervalErrorAtUs.store(nowUs);
                        snprintf(average, sizeof(average), "%.3f ms", interval.averageErrorUs / 1000.0);
                    }
                    else if (lastAtUs != 0 && nowUs >= lastAtUs) {
                        snprintf(average, sizeof(average), "%.3f ms, %.0f s ago",
                                 m_VrrLastIntervalErrorNs.load() / 1000000.0, (nowUs - lastAtUs) / 1000000.0);
                    }
                    else snprintf(average, sizeof(average), "collecting");
                    ret = snprintf(&output[offset], length - offset,
                        "VRR pacing: %s | Smoothness (%s): %s / %.2f%% target%s\n"
                        "Client interval error (1s): %s | Tolerance: %.2f ms | Dropped (30s): %llu\n",
                        stats.vrrTelemetryActive ? "Active" : "Inactive",
                        scoreWindow, score,
                        stats.vrrOnTimeTargetPerMillion / 10000.0,
                        stats.vrrBufferAtLimit ? " (buffer limit)" : "", average,
                        interval.toleranceUs / 1000.0,
                        static_cast<unsigned long long>(readiness.dropped));
                }
                else if (readiness.meanMissPolicy) {
                    ret = snprintf(&output[offset], length - offset,
                        "VRR pacing: %s | Smoothness (30s): %.2f%%%s\n"
                        "Average miss (30s): %.3f ms | Dropped (30s): %llu\n",
                        stats.vrrTelemetryActive ? "Active" : "Inactive",
                        Vrr13::ReadinessWindow::meanMissScore(readiness),
                        stats.vrrBufferAtLimit ? " (buffer limit)" : "",
                        Vrr13::ReadinessWindow::meanMissUs(readiness) / 1000.0,
                        static_cast<unsigned long long>(readiness.dropped));
                }
                else {
                    ret = snprintf(&output[offset], length - offset,
                        "VRR pacing: %s | Client ready on time (30s): %.2f%% / %.2f%% target%s\n"
                        "Late >1 ms: %.2f%% | >2 ms: %.2f%% | Dropped (30s): %llu\n",
                        stats.vrrTelemetryActive ? "Active" : "Inactive",
                        readyOnTimePercent,
                        stats.vrrOnTimeTargetPerMillion / 10000.0,
                        stats.vrrBufferAtLimit ? " (buffer limit)" : "",
                        readiness.over1ms * 100.0 / readiness.samples,
                        readiness.over2ms * 100.0 / readiness.samples,
                        static_cast<unsigned long long>(readiness.dropped));
                }
            }
        }
        else if (requested) {
            // Session refused it before the stream (V-Sync off, frame rate above the
            // refresh, refresh unknown) or turned it off mid-stream; failing that, the
            // Pacer's own reason for falling back. Both are string literals set before the
            // reader can see them, so the pointer is all that crosses threads.
            const char* reason = session->vrrInactiveReason();
            if (reason == nullptr && m_Pacer != nullptr) {
                reason = m_Pacer->vrrFallbackReason();
            }
            if (reason != nullptr) {
                ret = snprintf(&output[offset], length - offset, "VRR pacing: Inactive (%s)\n", reason);
            }
            else {
                ret = snprintf(&output[offset], length - offset, "VRR pacing: Inactive\n");
            }
        }
        else {
            // The summary asks for every line; with VRR never asked for there is nothing to
            // record.
            ret = 0;
        }
        if (ret < 0 || ret >= length - offset) { SDL_assert(false); return; }
        offset += ret;

        if (advancedStats && stats.vrrPresentedFrames) {
            const double divisor = stats.vrrPresentedFrames * 1000.0;
            const uint64_t residence = (std::min)(stats.vrrQueueResidenceUs, stats.vrrQueuePacingUs);
            char gpuReady[80];
            if (stats.vrrGpuReadyWaitFrames) {
                snprintf(gpuReady, sizeof(gpuReady), "%.2f ms (%.0f%% sampled)",
                    stats.vrrGpuReadyWaitUs / (stats.vrrGpuReadyWaitFrames * 1000.0),
                    stats.vrrGpuReadyWaitFrames * 100.0 / stats.vrrPresentedFrames);
            }
            else snprintf(gpuReady, sizeof(gpuReady), "N/A");
            ret = snprintf(&output[offset], length - offset,
                "\nAfter decoding (average time per frame):\n"
                "  GPU decode wait: %.2f ms\n"
                "  Frame queue: %.2f ms (queued %.2f + pacing/other %.2f)\n"
                "  Rendering: %.2f ms (prepare %.2f + submit %.2f)\n"
                "  GPU wait within rendering: %s\n",
                stats.vrrDecodeWaitUs / divisor,
                stats.vrrQueuePacingUs / divisor,
                residence / divisor, (stats.vrrQueuePacingUs - residence) / divisor,
                stats.vrrPreparationUs / divisor + stats.vrrPresentCallUs / divisor,
                stats.vrrPreparationUs / divisor, stats.vrrPresentCallUs / divisor,
                gpuReady);
            if (ret < 0 || ret >= length - offset) { SDL_assert(false); return; }
            offset += ret;
        }
    }

    // Real-time host metrics from StreamTweak (via the STATS TCP command). Resolved
    // at the top of this function, and drawn only when something answered — an
    // empty "Host Metrics" heading would tell the user their host is broken when
    // the truth is that StreamTweak is not running.
    if (showHostSection) {
        // Format each field: numeric value when available, "N/A" otherwise.
        char gpuStr[8], encStr[8], tempStr[8], cpuStr[8], netStr[8];
#define FMT(buf, v) \
    if ((v) >= 0) snprintf(buf, sizeof(buf), "%d", (v)); \
    else          snprintf(buf, sizeof(buf), "N/A")

        FMT(gpuStr,  hostMetrics.gpu);
        FMT(encStr,  hostMetrics.gpuEnc);
        FMT(tempStr, hostMetrics.gpuTemp);
        FMT(cpuStr,  hostMetrics.cpu);
        FMT(netStr,  hostMetrics.netTx);
#undef FMT

        // With PyroWave (6.4.0) the host encodes on the GPU's shaders and NVENC sits idle:
        // its 0% is true but reads like a fault, and the encoding is already inside GPU.
        char encField[24];
        if (m_PyroWaveActive) snprintf(encField, sizeof(encField), "n/a (PyroWave)");
        else                  snprintf(encField, sizeof(encField), "%s%%", encStr);

        char vramStr[24];
        if (hostMetrics.vramUsed >= 0 && hostMetrics.vramTotal >= 0)
            snprintf(vramStr, sizeof(vramStr), "%d / %d MB", hostMetrics.vramUsed, hostMetrics.vramTotal);
        else if (hostMetrics.vramUsed >= 0)
            snprintf(vramStr, sizeof(vramStr), "%d MB", hostMetrics.vramUsed);
        else
            snprintf(vramStr, sizeof(vramStr), "N/A");

        // These are the last sample the host sent, not the session: the heading says so
        // rather than let them pass for averages.
        ret = snprintf(&output[offset], length - offset,
                       "%sGPU: %s%% | Enc: %s | Temp: %sC | VRAM: %s\n"
                       "CPU: %s%% | Net TX: %s Mbps\n",
                       "--- Host Metrics (StreamTweak, last sample) ---\n",
                       gpuStr, encField, tempStr, vramStr, cpuStr, netStr);

        if (ret > 0 && ret < length - offset)
            offset += ret;
    }

#undef WANT
}

/*
 * Where each figure starts to be a problem you feel (8.3.0). The card and the bar draw the
 * same values red from here, and nothing else decides it. Two rules, both already the
 * project's own:
 *  - StreamTweak's session grade (QualityGradeCalculator): red where the grade would drop,
 *    so the overlay never contradicts the verdict that follows the session;
 *  - one frame period of the stream: past it, something no longer keeps up.
 * The figures are the overlay's own — the last two one-second windows.
 *
 *  - frames lost on the network, PyroWave's partial frames, frames dropped by pacing: >= 1%,
 *    the grade's High/Medium line (2 frames in 120 at 60 FPS). The protocol's own "poor
 *    connection" waits for 15% twice — far too late for a readout;
 *  - network latency: > 60 ms, the grade's Low. Lower would be red all the time over
 *    Tailscale, where 30-50 ms is normal;
 *  - host processing latency, decoding time, frame queue delay: average > one frame period —
 *    the host, the decoder or the queue no longer keeps one frame per frame;
 *  - VRR: running below its own target (Nonary's, shown on the same line), or asked for and
 *    not running.
 * Deliberately never red: FPS (a still screen lowers it with nothing wrong — the grade
 * leaves it out for the same reason), bitrate (follows the scene), rendering time (includes
 * the V-Sync wait by design), host GPU/CPU/encoder (98% is a heavy game's normal), cadence.
 *
 * ⚠️ Only the items of the Default preset (OI_DEFAULT, the same for the card and the bar) are
 * judged at all — Marcello, 30/10/2026. An item switched on beyond it is shown in plain colour
 * and never turns the status dot red: with VRR pacing on, the dot was red for good, since
 * VRR rarely reaches its own target. The other thresholds stay, in case an item joins the
 * Default; today pacing drops, host latency, queue delay and VRR are never red.
 */
FFmpegVideoDecoder::OverlayWarnings FFmpegVideoDecoder::overlayWarnings(const VIDEO_STATS& stats)
{
    OverlayWarnings w = overlayThresholds(stats);
    auto judged = [](int bit) { return (StreamingPreferences::OI_DEFAULT & bit) != 0; };
    w.loss = w.loss && judged(StreamingPreferences::OI_NET_DROPS);
    w.partial = w.partial && judged(StreamingPreferences::OI_NET_DROPS);
    w.pacing = w.pacing && judged(StreamingPreferences::OI_JITTER_DROPS);
    w.rtt = w.rtt && judged(StreamingPreferences::OI_LATENCY);
    w.hostLatency = w.hostLatency && judged(StreamingPreferences::OI_HOST_LATENCY);
    w.decode = w.decode && judged(StreamingPreferences::OI_DECODE_TIME);
    w.queue = w.queue && judged(StreamingPreferences::OI_QUEUE_DELAY);
    w.vrr = w.vrr && judged(StreamingPreferences::OI_VRR);
    return w;
}

FFmpegVideoDecoder::OverlayWarnings FFmpegVideoDecoder::overlayThresholds(const VIDEO_STATS& stats)
{
    OverlayWarnings w;
    const double frameMs = 1000.0 / (m_StreamFps > 0 ? m_StreamFps : 60);

    if (stats.renderedFrames != 0) {
        if (stats.totalFrames != 0) {
            w.loss = (double)stats.networkDroppedFrames / stats.totalFrames * 100 >= 1.0;
            w.partial = m_PyroWaveActive && (double)stats.decoderPartialFrames / stats.totalFrames * 100 >= 1.0;
        }
        if (stats.decodedFrames != 0) {
            w.pacing = (double)stats.pacerDroppedFrames / stats.decodedFrames * 100 >= 1.0;
            w.decode = (stats.totalDecodeTimeUs / 1000.0) / stats.decodedFrames > frameMs;
        }
        w.rtt = stats.lastRtt > 60;
        w.queue = (stats.totalQueuePacingTimeUs / 1000.0) / stats.renderedFrames > frameMs;
    }
    if (stats.framesWithHostProcessingLatency > 0) {
        w.hostLatency = (double)stats.totalHostProcessingLatency / 10 / stats.framesWithHostProcessingLatency > frameMs;
    }

    Session* session = Session::get();
    const bool requested = session != nullptr && session->isVrrRequested();
    if (stats.vrrTelemetryActive || stats.vrrEligibleFrames != 0 ||
            stats.vrrPacingDroppedFrames != 0 ||
            stats.vrrPresentFailedFrames != 0 ||
            stats.vrrPresentCancelledFrames != 0) {
        const auto& readiness = stats.vrrReadiness;
        const double target = stats.vrrOnTimeTargetPerMillion / 10000.0;
        if (!stats.vrrTelemetryActive) {
            w.vrr = requested;
        }
        else if (readiness.samples != 0 && readiness.intervalPolicy) {
            w.vrr = readiness.interval.evaluatedUs && readiness.interval.qualityPercent() < target;
        }
        else if (readiness.samples != 0 && !readiness.meanMissPolicy) {
            const uint64_t late = qMin(readiness.misses, readiness.samples);
            w.vrr = (double)(readiness.samples - late) * 100.0 / (double)readiness.samples < target;
        }
    }
    else {
        w.vrr = requested;
    }

    return w;
}

/*
 * VRR in a few words, for the card and the bar: the smoothness the log's VRR line reports, or
 * the state when there is no figure. `detail` adds the target ("of 99.50") and the reason VRR
 * is not running.
 */
QString FFmpegVideoDecoder::vrrSummary(const VIDEO_STATS& stats, bool detail)
{
    auto pct = [](double v) { return QString::number(v, 'f', 2) + QStringLiteral(" %"); };
    Session* session = Session::get();
    if (stats.vrrTelemetryActive || stats.vrrEligibleFrames != 0 ||
            stats.vrrPacingDroppedFrames != 0 ||
            stats.vrrPresentFailedFrames != 0 ||
            stats.vrrPresentCancelledFrames != 0) {
        if (!stats.vrrTelemetryActive) {
            return QStringLiteral("Inactive");
        }
        const auto& readiness = stats.vrrReadiness;
        const QString target = detail ? QStringLiteral(" of ") + QString::number(stats.vrrOnTimeTargetPerMillion / 10000.0, 'f', 2) : QString();
        if (readiness.samples == 0) {
            return QStringLiteral("Starting…");
        }
        if (readiness.intervalPolicy) {
            return readiness.interval.evaluatedUs ? pct(readiness.interval.qualityPercent()) + target
                                                  : QStringLiteral("Collecting…");
        }
        if (readiness.meanMissPolicy) {
            return pct(Vrr13::ReadinessWindow::meanMissScore(readiness));
        }
        const uint64_t late = qMin(readiness.misses, readiness.samples);
        return pct((double)(readiness.samples - late) * 100.0 / (double)readiness.samples) + target;
    }
    if (session != nullptr && session->isVrrRequested()) {
        const char* reason = session->vrrInactiveReason();
        if (reason == nullptr && m_Pacer != nullptr) {
            reason = m_Pacer->vrrFallbackReason();
        }
        return detail && reason != nullptr ? QStringLiteral("Inactive · ") + QString::fromLatin1(reason)
                                           : QStringLiteral("Inactive");
    }
    return QStringLiteral("Off");
}

/*
 * The overlay as a bar (8.3.0, issue #47; since 9.2.0 on its own shortcut, LB+RB+Up): the items the
 * user switched on for the bar (overlayBarItems — the bar keeps its own choice), each as a
 * short entry: a label in small capitals, the value, its unit — FPS 60.0 | BANDWIDTH 41.2 Mbps |
 * NETWORK 11 ms | DECODE 3.2 ms | FRAME LOSS 0.10 %. Same windows (the last two seconds, as the
 * card) and the same figures as the card, cut down to the one that matters per item:
 *  - Frame rate breakdown shows the rendering rate, the one that reaches the screen;
 *  - Host processing latency and Network latency show the average;
 *  - Presentation cadence has no short form and stays in the card;
 *  - Host metrics show GPU and CPU, the rest of the block stays in the card.
 * Its own order, the issue's: the figures you watch first, the diagnostics after.
 * ⚠️ "Frame loss", not the issue's "Packet Loss": the figure counts frames lost on the network,
 * and the protocol exposes no count of packets — a frame can be many packets, and FEC can
 * recover lost packets without losing a frame. Milliseconds keep one decimal: a fast client
 * decodes in well under one, and "0 ms" would say nothing.
 * Red values come from overlayWarnings(), as in the card.
 *
 * The keys name each figure's slot in OverlayManager::buildBarSurface, which keeps the bar's
 * width steady; they only have to be distinct.
 */
void FFmpegVideoDecoder::buildOverlayBar(VIDEO_STATS& stats, Overlay::OverlayBar& bar)
{
    const int items = StreamingPreferences::get()->overlayBarItems;
#define WANT(bit) ((items & StreamingPreferences::bit) != 0)
    const OverlayWarnings warn = overlayWarnings(stats);

    auto add = [&bar](std::initializer_list<Overlay::OverlayBarPart> parts) {
        Overlay::OverlayBarEntry entry;
        for (const Overlay::OverlayBarPart& part : parts) {
            entry.parts.append(part);
        }
        bar.entries.append(entry);
    };
    auto part = [](int key, const char* label, const QString& value, const char* unit, bool warn = false) {
        Overlay::OverlayBarPart p;
        p.key = key;
        p.label = QString::fromLatin1(label);
        p.value = value;
        p.unit = QString::fromLatin1(unit);
        p.warn = warn;
        return p;
    };
    auto num = [](double v, int decimals) { return QString::number(v, 'f', decimals); };
    // 9.0.0 (S52, G7): "n/a" everywhere, as the Encoder row already said it.
    const QString na = QStringLiteral("n/a");
    const bool haveStream = stats.receivedFps > 0 && (m_VideoDecoderCtx != nullptr || m_PyroWaveActive);
    const bool haveFrames = stats.renderedFrames != 0;

    if (haveStream && WANT(OI_VIDEO)) {
        const int height = m_VideoDecoderCtx != nullptr ? m_VideoDecoderCtx->height : m_OriginalVideoHeight;
        add({ part(1, "", QStringLiteral("%1p%2 %3").arg(height).arg(m_StreamFps)
                              .arg(QString::fromLatin1(videoCodecName(m_VideoFormat))), "") });
    }
    if (stats.receivedFps > 0 && WANT(OI_FRAMERATES)) {
        add({ part(3, "FPS", num(stats.renderedFps, 1), "") });
    }
    if (haveStream && WANT(OI_BITRATE)) {
        const QString value = WANT(OI_BITRATE_PEAK)
                ? num(m_BwTracker.GetAverageMbps(), 1) + QStringLiteral(" / ") + num(m_BwTracker.GetPeakMbps(), 1)
                : num(m_BwTracker.GetAverageMbps(), 1);
        add({ part(2, "Bandwidth", value, "Mbps") });
    }
    if (WANT(OI_HOST_LATENCY)) {
        add({ stats.framesWithHostProcessingLatency > 0
              ? part(4, "Host", num((double)stats.totalHostProcessingLatency / 10 / stats.framesWithHostProcessingLatency, 1), "ms", warn.hostLatency)
              : part(4, "Host", na, "") });
    }
    if (haveFrames && WANT(OI_LATENCY)) {
        add({ stats.lastRtt != 0 ? part(8, "Network", QString::number(stats.lastRtt), "ms", warn.rtt)
                                 : part(8, "Network", na, "") });
    }
    if (haveFrames && WANT(OI_DECODE_TIME)) {
        add({ part(9, "Decode", num((double)(stats.totalDecodeTimeUs / 1000.0) / stats.decodedFrames, 1), "ms", warn.decode) });
    }
    if (haveFrames && WANT(OI_QUEUE_DELAY)) {
        add({ part(10, "Queue", num((double)(stats.totalQueuePacingTimeUs / 1000.0) / stats.renderedFrames, 1), "ms", warn.queue) });
    }
    if (haveFrames && WANT(OI_RENDER_TIME)) {
        add({ part(11, "Render", num((double)(stats.totalRenderingTimeUs / 1000.0) / stats.renderedFrames, 1), "ms") });
    }
    if (haveFrames && WANT(OI_NET_DROPS)) {
        const double loss = (double)stats.networkDroppedFrames / stats.totalFrames * 100;
        if (m_PyroWaveActive) {
            // PyroWave shows a frame that lost packets instead of dropping it (#26).
            add({ part(5, "Frame loss", num(loss, 2), "%", warn.loss),
                  part(6, "Partial", num(stats.totalFrames ? (double)stats.decoderPartialFrames / stats.totalFrames * 100 : 0.0, 2), "%",
                       warn.partial) });
        }
        else {
            add({ part(5, "Frame loss", num(loss, 2), "%", warn.loss) });
        }
    }
    if (haveFrames && WANT(OI_JITTER_DROPS)) {
        add({ part(7, "Pacing", num((double)stats.pacerDroppedFrames / stats.decodedFrames * 100, 2), "%", warn.pacing) });
    }
    if (WANT(OI_VRR)) {
        // The percentage takes its unit apart, as every other figure of the bar.
        QString vrr = vrrSummary(stats, false);
        const bool pct = vrr.endsWith(QStringLiteral(" %"));
        if (pct) {
            vrr.chop(2);
        }
        add({ part(12, "VRR", vrr, pct ? "%" : "", warn.vrr) });
    }
    if (WANT(OI_HOST_METRICS)) {
        Session* s = Session::get();
        if (s != nullptr) {
            const HostMetrics hostMetrics = s->getHostMetrics();
            // Drawn only when the host answered, as in the card: an empty reading would say
            // the host is broken when StreamTweak is simply not running.
            if (hostMetrics.gpu >= 0 || hostMetrics.cpu >= 0) {
                add({ part(13, "GPU", hostMetrics.gpu >= 0 ? QString::number(hostMetrics.gpu) : na, hostMetrics.gpu >= 0 ? "%" : ""),
                      part(14, "CPU", hostMetrics.cpu >= 0 ? QString::number(hostMetrics.cpu) : na, hostMetrics.cpu >= 0 ? "%" : "") });
            }
        }
    }

#undef WANT
}

/*
 * The card (8.3.0): the same items as ever (overlayItems), as rows of a label and a value in
 * sections — Stream, Network, This device, Host. A section with nothing switched on is left
 * out. The figures are those of the log summary (stringifyVideoStats), over the same two
 * windows, written short; red values come from overlayWarnings(), as in the bar.
 */
void FFmpegVideoDecoder::buildOverlayCard(VIDEO_STATS& stats, Overlay::OverlayCard& card)
{
    const int items = StreamingPreferences::get()->overlayItems;
#define WANT(bit) ((items & StreamingPreferences::bit) != 0)
    const OverlayWarnings warn = overlayWarnings(stats);

    auto num = [](double v, int decimals, const char* unit) {
        return QString::number(v, 'f', decimals) + QString::fromLatin1(unit);
    };
    // 9.0.0 (S52, G7): "n/a" everywhere, FPS in capitals, states in sentence case.
    const QString na = QStringLiteral("n/a");
    const bool haveStream = stats.receivedFps > 0 && (m_VideoDecoderCtx != nullptr || m_PyroWaveActive);
    const bool haveFrames = stats.renderedFrames != 0;

    Session* session = Session::get();

    Overlay::OverlayCardSection stream { QStringLiteral("Stream"), {} };
    Overlay::OverlayCardSection network { QStringLiteral("Network"), {} };
    Overlay::OverlayCardSection device { QStringLiteral("This device"), {} };
    Overlay::OverlayCardSection host { QStringLiteral("Host"), {} };
    auto row = [](Overlay::OverlayCardSection& s, const QString& label, const QString& value, bool w = false) {
        s.rows.append({ label, value, w });
    };

    // Stream
    if (haveStream && WANT(OI_VIDEO)) {
        const int width = m_VideoDecoderCtx != nullptr ? m_VideoDecoderCtx->width : m_OriginalVideoWidth;
        const int height = m_VideoDecoderCtx != nullptr ? m_VideoDecoderCtx->height : m_OriginalVideoHeight;
        row(stream, QStringLiteral("Video"), QStringLiteral("%1×%2 · %3 FPS").arg(width).arg(height).arg(m_StreamFps));
        row(stream, QStringLiteral("Codec"), QString::fromLatin1(videoCodecName(m_VideoFormat)));
    }
    if (stats.receivedFps > 0 && WANT(OI_FRAMERATES)) {
        row(stream, QStringLiteral("Received"), num(stats.receivedFps, 1, " FPS"));
        row(stream, QStringLiteral("Decoded"), num(stats.decodedFps, 1, " FPS"));
        row(stream, QStringLiteral("Rendered"), num(stats.renderedFps, 1, " FPS"));
    }
    if (haveStream && WANT(OI_BITRATE)) {
        row(stream, QStringLiteral("Bandwidth"), WANT(OI_BITRATE_PEAK)
            ? num(m_BwTracker.GetAverageMbps(), 1, "") + QStringLiteral(" · peak ") + num(m_BwTracker.GetPeakMbps(), 1, " Mbps")
            : num(m_BwTracker.GetAverageMbps(), 1, " Mbps"));
    }

    // Network
    if (haveFrames && WANT(OI_LATENCY)) {
        row(network, QStringLiteral("Latency"), stats.lastRtt != 0
            ? QStringLiteral("%1 ms ±%2").arg(stats.lastRtt).arg(stats.lastRttVariance) : na, warn.rtt);
    }
    if (haveFrames && WANT(OI_NET_DROPS)) {
        row(network, QStringLiteral("Frame loss"), num((double)stats.networkDroppedFrames / stats.totalFrames * 100, 2, " %"), warn.loss);
        // PyroWave shows a frame that lost packets instead of dropping it (#26).
        if (m_PyroWaveActive && stats.totalFrames) {
            row(network, QStringLiteral("Partial frames"), num((double)stats.decoderPartialFrames / stats.totalFrames * 100, 2, " %"), warn.partial);
            row(network, QStringLiteral("Rejected"), num((double)stats.decoderRejectedFrames / stats.totalFrames * 100, 2, " %"));
        }
    }
    if (haveFrames && WANT(OI_JITTER_DROPS)) {
        row(network, QStringLiteral("Pacing drops"), num((double)stats.pacerDroppedFrames / stats.decodedFrames * 100, 2, " %"), warn.pacing);
        if (m_PyroWaveActive && stats.totalFrames) {
            row(network, QStringLiteral("Skipped"), num((double)stats.decoderSkippedFrames / stats.totalFrames * 100, 2, " %"));
        }
    }

    // This device
    if (haveFrames && WANT(OI_DECODE_TIME)) {
        row(device, QStringLiteral("Decode"), num((double)(stats.totalDecodeTimeUs / 1000.0) / stats.decodedFrames, 2, " ms"), warn.decode);
        row(device, QStringLiteral("Decoder wait"), num((double)(stats.totalDecodeQueueTimeUs / 1000.0) / stats.decodedFrames, 2, " ms"));
    }
    if (haveFrames && WANT(OI_QUEUE_DELAY)) {
        row(device, QStringLiteral("Queue"), num((double)(stats.totalQueuePacingTimeUs / 1000.0) / stats.renderedFrames, 2, " ms"), warn.queue);
    }
    if (haveFrames && WANT(OI_RENDER_TIME)) {
        row(device, QStringLiteral("Render"), num((double)(stats.totalRenderingTimeUs / 1000.0) / stats.renderedFrames, 2, " ms"));
    }
    if (WANT(OI_CADENCE)) {
        PACING_MEASUREMENT m;
        if (m_FrontendRenderer != nullptr && m_FrontendRenderer->getPacingMeasurement(&m)) {
            const QString asked = m.syncInterval >= 2 ? QStringLiteral("%1:%1").arg(m.syncInterval) : QStringLiteral("Immediate");
            row(device, QStringLiteral("Cadence"), m.vblanksPerFrame < 0
                ? asked + QStringLiteral(" · q ") + num(m.queueDepthVblanks, 1, "")
                : asked + QStringLiteral(" · ") + num(m.vblanksPerFrame, 2, " v/f"));
            row(device, QStringLiteral("Present wait"), num(m.presentWaitMs, 2, " ms") + QStringLiteral(" · max ") + num(m.presentWaitMaxMs, 2, ""));
        }
        else {
            row(device, QStringLiteral("Cadence"), QStringLiteral("Measuring…"));
        }
    }
    if (WANT(OI_VRR)) {
        row(device, QStringLiteral("VRR"), vrrSummary(stats, true), warn.vrr);
    }

    // Host
    if (WANT(OI_HOST_LATENCY)) {
        row(host, QStringLiteral("Processing"), stats.framesWithHostProcessingLatency > 0
            ? num((double)stats.totalHostProcessingLatency / 10 / stats.framesWithHostProcessingLatency, 1, " ms")
              + QStringLiteral(" · max ") + num((double)stats.maxHostProcessingLatency / 10, 1, "")
            : na, warn.hostLatency);
    }
    if (WANT(OI_HOST_METRICS) && session != nullptr) {
        const HostMetrics hm = session->getHostMetrics();
        // Only when the host answered: an empty block would say the host is broken when
        // StreamTweak is simply not running.
        if (hm.gpu >= 0 || hm.gpuEnc >= 0 || hm.gpuTemp >= 0 || hm.vramUsed >= 0 || hm.cpu >= 0 || hm.netTx >= 0) {
            host.title = QStringLiteral("Host · StreamTweak");
            auto pctOrNa = [&na](int v) { return v >= 0 ? QStringLiteral("%1 %").arg(v) : na; };
            row(host, QStringLiteral("GPU"), pctOrNa(hm.gpu));
            // With PyroWave the host encodes on the GPU's shaders and NVENC sits idle (6.4.0).
            row(host, QStringLiteral("Encoder"), m_PyroWaveActive ? QStringLiteral("n/a · PyroWave") : pctOrNa(hm.gpuEnc));
            if (hm.gpuTemp >= 0) {
                row(host, QStringLiteral("GPU temp"), QStringLiteral("%1 °C").arg(hm.gpuTemp));
            }
            if (hm.vramUsed >= 0) {
                row(host, QStringLiteral("VRAM"), hm.vramTotal >= 0
                    ? QString::number(hm.vramUsed / 1024.0, 'f', 1) + QStringLiteral(" / ") + QString::number(hm.vramTotal / 1024.0, 'f', 1) + QStringLiteral(" GB")
                    : QString::number(hm.vramUsed / 1024.0, 'f', 1) + QStringLiteral(" GB"));
            }
            row(host, QStringLiteral("CPU"), pctOrNa(hm.cpu));
            row(host, QStringLiteral("Net TX"), hm.netTx >= 0 ? QStringLiteral("%1 Mbps").arg(hm.netTx) : na);
        }
    }

    for (const Overlay::OverlayCardSection* s : { &stream, &network, &device, &host }) {
        if (!s->rows.isEmpty()) {
            card.sections.append(*s);
        }
    }

#undef WANT
}

void FFmpegVideoDecoder::logVideoStats(VIDEO_STATS& stats, const char* title)
{
    if (stats.renderedFps > 0 || stats.renderedFrames != 0 ||
            stats.vrrTelemetryActive) {
        // The log's buffer: the summary at full detail, VRR lines included (6.0.0).
        char videoStatsStr[2048];
        stringifyVideoStats(stats, videoStatsStr, sizeof(videoStatsStr));

        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "\n%s\n------------------\n%s",
                    title, videoStatsStr);
    }
}

void FFmpegVideoDecoder::logPacingWindow()
{
    PACING_MEASUREMENT m;
    if (m_FrontendRenderer == nullptr || !m_FrontendRenderer->getPacingMeasurement(&m)) {
        return;
    }

    // Nothing new closed since the last tick.
    if (m.sequence == m_LastPacingSeq) {
        return;
    }
    m_LastPacingSeq = m.sequence;

    uint64_t nowUs = LiGetMicroseconds();

    // The window is measured every second but only written out when it says something.
    // A line per second was right while hunting issue #9 and is wrong for an instrument
    // that ships: it would put a few hundred KB an hour into the log for a metric that
    // is flat almost all of the time.
    //
    // Three reasons to write, and between them they keep everything the 5.1.x
    // investigation actually used:
    //   • a window that blocked or slipped, which is the event itself;
    //   • a change of regime — the wait settling somewhere new is THE symptom of issue
    //     #9, and at one second of resolution the move is still pinned to the second it
    //     happened;
    //   • a heartbeat, so a quiet session still shows what quiet looked like.
    double waitDelta = m.presentWaitMs - m_LastPacingLogWaitMs;
    if (waitDelta < 0) {
        waitDelta = -waitDelta;
    }

    bool anomaly      = (m.blockedPresents != 0) || (m.cadenceSlips != 0);
    bool regimeChange = (m_LastPacingLogUs != 0) && (waitDelta >= 1.0);
    bool heartbeat    = (m_LastPacingLogUs == 0) ||
                        (nowUs - m_LastPacingLogUs >= 30000000);

    if (!anomaly && !regimeChange && !heartbeat) {
        return;
    }

    // The V-blank half of the line is left out rather than printed wrong where the
    // adapter's refresh counter disagrees with the panel.
    char cadence[96] = "";
    if (m.vblanksPerFrame >= 0) {
        snprintf(cadence, sizeof(cadence), "v/f %.2f min %d max %d | ",
                 m.vblanksPerFrame, m.minVblanks, m.maxVblanks);
    }

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "[pacing] %.1fs: interval %d | %u presents | %s"
                "wait %.2f/%.2f/%.2f ms min/avg/max, %u blocked, %u slips | "
                "queue %.1f (%d-%d) | disjoint %u%s",
                m.windowSecs, m.syncInterval, m.presentCalls, cadence,
                m.presentWaitMinMs, m.presentWaitMs, m.presentWaitMaxMs,
                m.blockedPresents, m.cadenceSlips,
                m.queueDepthVblanks, m.queueMin, m.queueMax, m.disjointCount,
                regimeChange ? "  <-- wait changed" : "");

    m_LastPacingLogUs = nowUs;
    m_LastPacingLogWaitMs = m.presentWaitMs;
}

IFFmpegRenderer* FFmpegVideoDecoder::createHwAccelRenderer(const AVCodecHWConfig* hwDecodeCfg, int pass)
{
    if (!(hwDecodeCfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX)) {
        return nullptr;
    }

    // First pass using our top-tier hwaccel implementations
    if (pass == 0) {
        switch (hwDecodeCfg->device_type) {
#ifdef Q_OS_WIN32
        // DXVA2 appears in the hwaccel list before D3D11VA, so we only check for D3D11VA
        // on the first pass to ensure we prefer D3D11VA over DXVA2.
        case AV_HWDEVICE_TYPE_D3D11VA:
            return new D3D11VARenderer(pass);
#endif
#ifdef Q_OS_DARWIN
        case AV_HWDEVICE_TYPE_VIDEOTOOLBOX:
            // Prefer the Metal renderer if hardware is compatible
            return VTMetalRendererFactory::createRenderer(true);
#endif
#ifdef HAVE_LIBVA
        case AV_HWDEVICE_TYPE_VAAPI:
            return new VAAPIRenderer(pass);
#endif
#ifdef HAVE_LIBVDPAU
        case AV_HWDEVICE_TYPE_VDPAU:
            return new VDPAURenderer(pass);
#endif
#ifdef HAVE_DRM
        case AV_HWDEVICE_TYPE_DRM:
            return new DrmRenderer(hwDecodeCfg->device_type);
#endif
#ifdef HAVE_LIBPLACEBO_VULKAN
        case AV_HWDEVICE_TYPE_VULKAN:
            return new PlVkRenderer(true);
#endif
        default:
#ifdef HAVE_DRM
            switch (hwDecodeCfg->pix_fmt) {
            case AV_PIX_FMT_DRM_PRIME:
                // Support out-of-tree non-DRM hwaccels that output DRM_PRIME frames
                // https://patchwork.ffmpeg.org/project/ffmpeg/list/?series=12604
                return new DrmRenderer(hwDecodeCfg->device_type);
            default:
                return nullptr;
            }
#else
            return nullptr;
#endif
        }
    }
    // Second pass for our second-tier hwaccel implementations
    else if (pass == 1) {
        switch (hwDecodeCfg->device_type) {
#ifdef HAVE_CUDA
        case AV_HWDEVICE_TYPE_CUDA:
            // CUDA should only be used to cover the NVIDIA+Wayland case
            return new CUDARenderer();
#endif
#ifdef Q_OS_WIN32
        // This gives us another shot if D3D11VA failed in the first pass.
        // Since DXVA2 is in the hwaccel list first, we'll first try to fall back
        // to that before giving D3D11VA another try as a last resort.
        case AV_HWDEVICE_TYPE_DXVA2:
            return new DXVA2Renderer(pass);
        case AV_HWDEVICE_TYPE_D3D11VA:
            return new D3D11VARenderer(pass);
#endif
#ifdef Q_OS_DARWIN
        case AV_HWDEVICE_TYPE_VIDEOTOOLBOX:
            // Use the older AVSampleBufferDisplayLayer if Metal cannot be used
            return VTRendererFactory::createRenderer();
#endif
#ifdef HAVE_LIBVA
        case AV_HWDEVICE_TYPE_VAAPI:
            return new VAAPIRenderer(pass);
#endif
#ifdef HAVE_LIBVDPAU
        case AV_HWDEVICE_TYPE_VDPAU:
            return new VDPAURenderer(pass);
#endif
        default:
            return nullptr;
        }
    }
    // Third pass for the generic hwaccel backend if we didn't have a specific renderer for
    // any supported hwaccel device type exposed by this decoder.
    else if (pass == 2) {
        switch (hwDecodeCfg->device_type) {
        case AV_HWDEVICE_TYPE_VDPAU:
        case AV_HWDEVICE_TYPE_CUDA:
        case AV_HWDEVICE_TYPE_VAAPI:
        case AV_HWDEVICE_TYPE_DXVA2:
        case AV_HWDEVICE_TYPE_QSV: // Covered by VAAPI and D3D11VA/DXVA2
        case AV_HWDEVICE_TYPE_VIDEOTOOLBOX:
        case AV_HWDEVICE_TYPE_D3D11VA:
        case AV_HWDEVICE_TYPE_DRM:
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(56, 39, 100)
        case AV_HWDEVICE_TYPE_VULKAN:
#endif
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(58, 36, 100)
        case AV_HWDEVICE_TYPE_D3D12VA: // Covered by D3D11VA
#endif
            // If we have a specific renderer for this hwaccel device type, never allow it to fall back
            // to the GenericHwAccelRenderer.
            //
            // If we reach this path for a known device type that we support above, it means either:
            // a) The build was missing core hwaccel libraries and we should break loudly in that case.
            // b) The renderer rejected the device for some reason and we shouldn't second guess it.
            return nullptr;

        default:
            if (hwDecodeCfg->pix_fmt != AV_PIX_FMT_DRM_PRIME) {
                return new GenericHwAccelRenderer(hwDecodeCfg->device_type);
            }
            else {
                // We already handle unknown devices types that
                // output DRM_PRIME frames above in pass 0.
                return nullptr;
            }
        }
    }
    else {
        SDL_assert(false);
        return nullptr;
    }
}

bool FFmpegVideoDecoder::isSeparateTestDecoderRequired(const AVCodec* decoder)
{
    // We can generally reuse the test decoder for real rendering as long as
    // the decoder can handle a change in surface sizes while streaming.
    // We know v4l2m2m can't handle this (see comment below), so let's just
    // opt-out all non-hwaccel decoders just to be safe.
    bool value;
    if (Utils::getEnvironmentVariableOverride("SEPARATE_TEST_DECODER", &value)) {
        return value;
    }
    else if (getAVCodecCapabilities(decoder) & AV_CODEC_CAP_HARDWARE) {
        return true;
    }
    else if (strcmp(decoder->name, "av1") == 0) {
        // The core AV1 hwaccel decoding code (as of FFmpeg 8.0.1) does
        // not correctly reinitialize the codec context when the frame
        // size changes, so always use a separate test decoder for AV1
        // until this is fixed.
        return true;
    }

    return false;
}

bool FFmpegVideoDecoder::tryInitializeRenderer(const AVCodec* decoder,
                                               enum AVPixelFormat requiredFormat,
                                               PDECODER_PARAMETERS params,
                                               const AVCodecHWConfig* hwConfig,
                                               IFFmpegRenderer::InitFailureReason* failureReason, // Out - Optional
                                               std::function<IFFmpegRenderer*()> createRendererFunc)
{
    DECODER_PARAMETERS testFrameDecoderParams = *params;
    bool separateTestDecoder = isSeparateTestDecoderRequired(decoder);

    if (separateTestDecoder) {
        // Setup the test decoder parameters using the dimensions for the test frame. These are
        // used to populate the AVCodecContext fields of the same names.
        //
        // While most decoders don't care what dimensions we specify here, V4L2M2M seems to puke
        // if we pass whatever the native stream resolution is then decode a 720p test frame.
        //
        // For qcom-venus, it seems to lead to failures allocating capture buffers (bug #1042).
        // For wave5 (VisionFive), it leads to an invalid pitch error when calling drmModeAddFB2().
        testFrameDecoderParams.width = 1280;
        testFrameDecoderParams.height = 720;
    }

    m_HwDecodeCfg = hwConfig;

    if (failureReason != nullptr) {
        *failureReason = IFFmpegRenderer::InitFailureReason::Unknown;
    }

    // i == 0 - Indirect via EGL or DRM frontend with zero-copy DMA-BUF passing
    // i == 1 - Direct rendering or indirect via SDL read-back
    bool backendInitFailure = false;
#ifdef HAVE_EGL
    for (int i = 0; i < 2 && !backendInitFailure; i++) {
#else
    for (int i = 1; i < 2 && !backendInitFailure; i++) {
#endif
        SDL_assert(m_BackendRenderer == nullptr);

        if ((m_BackendRenderer = createRendererFunc()) == nullptr) {
            // Out of memory
            break;
        }

        // Initialize the backend renderer for testing
        if (initializeRendererInternal(m_BackendRenderer, &testFrameDecoderParams)) {
            if (completeInitialization(decoder, requiredFormat, &testFrameDecoderParams,
                                       (m_TestOnly || separateTestDecoder) ? TestMode::TestFrameOnly : TestMode::TestFrame,
                                        i == 0 /* EGL/DRM */)) {
                if (m_TestOnly) {
                    // This decoder is only for testing capabilities, so don't bother
                    // creating a usable renderer
                    return true;
                }

                if (separateTestDecoder) {
                    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                                "Not reusing test decoder for %s",
                                decoder->name);

                    // The test worked, so now let's initialize it for real
                    reset();

                    if ((m_BackendRenderer = createRendererFunc()) == nullptr) {
                        // Out of memory
                        break;
                    }

                    if (initializeRendererInternal(m_BackendRenderer, params) &&
                        completeInitialization(decoder, requiredFormat, params, TestMode::NoTesting, i == 0 /* EGL/DRM */)) {
                        return true;
                    }
                    else {
                        SDL_LogCritical(SDL_LOG_CATEGORY_APPLICATION,
                                        "Decoder failed to initialize after successful test");
                    }
                }
                else {
                    // The test decoder can be used for real decoding
                    return true;
                }
            }
        }
        else {
            // If we failed to initialize the backend entirely, there's no sense in trying
            // a different frontend renderer as it won't make a difference.
            backendInitFailure = true;
        }

        auto backendFailureReason = m_BackendRenderer->getInitFailureReason();

        if (failureReason != nullptr) {
            *failureReason = backendFailureReason;
        }

        reset();
    }

    // reset() must be called before we reach this point!
    SDL_assert(m_BackendRenderer == nullptr);
    return false;
}

#define TRY_PREFERRED_PIXEL_FORMAT(RENDERER_TYPE) \
    { \
        RENDERER_TYPE renderer; \
        if (renderer.getPreferredPixelFormat(params->videoFormat) == decoder_pix_fmts[i]) { \
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, \
                        "Trying " #RENDERER_TYPE " for codec %s due to preferred pixel format: 0x%x", \
                        decoder->name, decoder_pix_fmts[i]); \
            if (tryInitializeRenderer(decoder, decoder_pix_fmts[i], params, nullptr, nullptr, \
                                      []() -> IFFmpegRenderer* { return new RENDERER_TYPE(); })) { \
                SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, \
                            "Chose " #RENDERER_TYPE " for codec %s due to preferred pixel format: 0x%x", \
                            decoder->name, decoder_pix_fmts[i]); \
                return true; \
            } \
        } \
    }

#define TRY_SUPPORTED_NON_PREFERRED_PIXEL_FORMAT(RENDERER_TYPE) \
    { \
        RENDERER_TYPE renderer; \
        if (decoder_pix_fmts[i] != renderer.getPreferredPixelFormat(params->videoFormat) && \
            renderer.isPixelFormatSupported(params->videoFormat, decoder_pix_fmts[i])) { \
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, \
                        "Trying " #RENDERER_TYPE " for codec %s due to compatible pixel format: 0x%x", \
                        decoder->name, decoder_pix_fmts[i]); \
            if (tryInitializeRenderer(decoder, decoder_pix_fmts[i], params, nullptr, nullptr, \
                                      []() -> IFFmpegRenderer* { return new RENDERER_TYPE(); })) { \
                SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, \
                            "Chose " #RENDERER_TYPE " for codec %s due to compatible pixel format: 0x%x", \
                            decoder->name, decoder_pix_fmts[i]); \
                return true; \
            } \
        } \
    }

bool FFmpegVideoDecoder::tryInitializeRendererForUnknownDecoder(const AVCodec* decoder,
                                                                PDECODER_PARAMETERS params,
                                                                bool tryHwAccel)
{
    if (!decoder) {
        return false;
    }

    bool glIsSlow;
    bool vulkanIsSlow;

    if (!Utils::getEnvironmentVariableOverride("GL_IS_SLOW", &glIsSlow)) {
#ifdef GL_IS_SLOW
        glIsSlow = true;
#else
        glIsSlow = WMUtils::isGpuSlow();
#endif
    }

    if (!Utils::getEnvironmentVariableOverride("VULKAN_IS_SLOW", &vulkanIsSlow)) {
#ifdef VULKAN_IS_SLOW
        vulkanIsSlow = true;
#else
        vulkanIsSlow = WMUtils::isGpuSlow();
#endif
    }

    Q_UNUSED(glIsSlow);
    Q_UNUSED(vulkanIsSlow);

    const AVPixelFormat* decoder_pix_fmts;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(61, 13, 100)
    if (avcodec_get_supported_config(nullptr, decoder, AV_CODEC_CONFIG_PIX_FORMAT, 0,
                                     (const void**)&decoder_pix_fmts, nullptr) < 0) {
        decoder_pix_fmts = nullptr;
    }
#else
    decoder_pix_fmts = decoder->pix_fmts;
#endif

    // This might be a hwaccel decoder, so try any hw configs first
    if (tryHwAccel) {
        for (int pass = 0; pass <= MAX_DECODER_PASS; pass++) {
            for (int i = 0;; i++) {
                const AVCodecHWConfig *config = avcodec_get_hw_config(decoder, i);
                if (!config) {
                    // No remaining hwaccel options
                    break;
                }

                // Initialize the hardware codec and submit a test frame if the renderer needs it
                IFFmpegRenderer::InitFailureReason failureReason;
                if (tryInitializeRenderer(decoder, AV_PIX_FMT_NONE, params, config, &failureReason,
                                          [config, pass]() -> IFFmpegRenderer* { return createHwAccelRenderer(config, pass); })) {
                    return true;
                }
                else if (failureReason == IFFmpegRenderer::InitFailureReason::NoHardwareSupport) {
                    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                                "Skipping remaining hwaccels due lack of hardware support for specified codec");
                    return false;
                }
            }
        }
    }

    if (decoder_pix_fmts == NULL) {
        // Supported output pixel formats are unknown. We'll just try DRM/SDL and hope it can cope.

#ifdef HAVE_DRM
        if ((glIsSlow || vulkanIsSlow) && tryInitializeRenderer(decoder, AV_PIX_FMT_NONE, params, nullptr, nullptr,
                                  []() -> IFFmpegRenderer* { return new DrmRenderer(); })) {
            return true;
        }
#endif

#ifdef HAVE_LIBPLACEBO_VULKAN
        if (!vulkanIsSlow && tryInitializeRenderer(decoder, AV_PIX_FMT_NONE, params, nullptr, nullptr,
                                  []() -> IFFmpegRenderer* { return new PlVkRenderer(); })) {
            return true;
        }
#endif

#ifdef Q_OS_DARWIN
        if (tryInitializeRenderer(decoder, AV_PIX_FMT_NONE, params, nullptr, nullptr,
                                  []() -> IFFmpegRenderer* { return VTMetalRendererFactory::createRenderer(false); })) {
            return true;
        }
#endif

        if (tryInitializeRenderer(decoder, AV_PIX_FMT_NONE, params, nullptr, nullptr,
                                  []() -> IFFmpegRenderer* { return new SdlRenderer(); })) {
            return true;
        }

        return false;
    }

    // HACK: Avoid using YUV420P on h264_mmal. It can cause a deadlock inside the MMAL libraries.
    // Even if it didn't completely deadlock us, the performance would likely be atrocious.
    if (strcmp(decoder->name, "h264_mmal") == 0) {
#ifdef HAVE_MMAL
        for (int i = 0; decoder_pix_fmts[i] != AV_PIX_FMT_NONE; i++) {
            TRY_PREFERRED_PIXEL_FORMAT(MmalRenderer);
        }

        for (int i = 0; decoder_pix_fmts[i] != AV_PIX_FMT_NONE; i++) {
            TRY_SUPPORTED_NON_PREFERRED_PIXEL_FORMAT(MmalRenderer);
        }
#endif

        // Give up if we can't use MmalRenderer for h264_mmal
        return false;
    }

    // Check if any of our decoders prefer any of the pixel formats first
    for (int i = 0; decoder_pix_fmts[i] != AV_PIX_FMT_NONE; i++) {
#ifdef HAVE_DRM
        TRY_PREFERRED_PIXEL_FORMAT(DrmRenderer);
#endif
#ifdef HAVE_LIBPLACEBO_VULKAN
        if (!vulkanIsSlow) {
            TRY_PREFERRED_PIXEL_FORMAT(PlVkRenderer);
        }
#endif
        if (!glIsSlow) {
            TRY_PREFERRED_PIXEL_FORMAT(SdlRenderer);
        }
    }

    // Nothing prefers any of them. Let's see if anyone will tolerate one.
    for (int i = 0; decoder_pix_fmts[i] != AV_PIX_FMT_NONE; i++) {
#ifdef HAVE_DRM
        TRY_SUPPORTED_NON_PREFERRED_PIXEL_FORMAT(DrmRenderer);
#endif
#ifdef HAVE_LIBPLACEBO_VULKAN
        if (!vulkanIsSlow) {
            TRY_SUPPORTED_NON_PREFERRED_PIXEL_FORMAT(PlVkRenderer);
        }
#endif
        if (!glIsSlow) {
            TRY_SUPPORTED_NON_PREFERRED_PIXEL_FORMAT(SdlRenderer);
        }
    }

#ifdef HAVE_LIBPLACEBO_VULKAN
    if (vulkanIsSlow) {
        // If we got here with VULKAN_IS_SLOW, DrmRenderer didn't work,
        // so we have to resort to PlVkRenderer.
        for (int i = 0; decoder_pix_fmts[i] != AV_PIX_FMT_NONE; i++) {
            TRY_PREFERRED_PIXEL_FORMAT(PlVkRenderer);
        }
        for (int i = 0; decoder_pix_fmts[i] != AV_PIX_FMT_NONE; i++) {
            TRY_SUPPORTED_NON_PREFERRED_PIXEL_FORMAT(PlVkRenderer);
        }
    }
#endif

    if (glIsSlow) {
        // If we got here with GL_IS_SLOW, DrmRenderer didn't work, so we have
        // to resort to SdlRenderer.
        for (int i = 0; decoder_pix_fmts[i] != AV_PIX_FMT_NONE; i++) {
            TRY_PREFERRED_PIXEL_FORMAT(SdlRenderer);
        }
        for (int i = 0; decoder_pix_fmts[i] != AV_PIX_FMT_NONE; i++) {
            TRY_SUPPORTED_NON_PREFERRED_PIXEL_FORMAT(SdlRenderer);
        }
    }

    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                "No renderer can handle output from decoder: %s",
                decoder->name);

    // If we made it here, we couldn't find anything
    return false;
}

int FFmpegVideoDecoder::getAVCodecCapabilities(const AVCodec *codec)
{
    int caps = codec->capabilities;

    // There are a bunch of out-of-tree OMX decoder implementations
    // from various SBC manufacturers that all seem to forget to set
    // AV_CODEC_CAP_HARDWARE (probably because the upstream OMX code
    // also doesn't set it). Avoid a false decoder warning on startup
    // by setting it ourselves.
    if (QString::fromUtf8(codec->name).endsWith("_omx", Qt::CaseInsensitive)) {
        caps |= AV_CODEC_CAP_HARDWARE;
    }

    return caps;
}

bool FFmpegVideoDecoder::isDecoderMatchForParams(const AVCodec *decoder, PDECODER_PARAMETERS params)
{
    SDL_assert(params->videoFormat & (VIDEO_FORMAT_MASK_H264 | VIDEO_FORMAT_MASK_H265 | VIDEO_FORMAT_MASK_AV1));

#if defined(HAVE_MMAL) && !defined(ALLOW_EGL_WITH_MMAL)
    // Only enable V4L2M2M by default on non-MMAL (RPi) builds. The performance
    // of the V4L2M2M wrapper around MMAL is not enough for 1080p 60 FPS, so we
    // would rather show the missing hardware acceleration warning when the user
    // is in Full KMS mode rather than try to use a poorly performing hwaccel.
    // See discussion on https://github.com/jc-kynesim/rpi-ffmpeg/pull/25
    if (strcmp(decoder->name, "h264_v4l2m2m") == 0) {
        return false;
    }
#endif

    return ((params->videoFormat & VIDEO_FORMAT_MASK_H264) && decoder->id == AV_CODEC_ID_H264) ||
           ((params->videoFormat & VIDEO_FORMAT_MASK_H265) && decoder->id == AV_CODEC_ID_HEVC) ||
           ((params->videoFormat & VIDEO_FORMAT_MASK_AV1)  && decoder->id == AV_CODEC_ID_AV1);
}

bool FFmpegVideoDecoder::tryInitializeHwAccelDecoder(PDECODER_PARAMETERS params, int pass, QSet<const AVCodec*>& terminallyFailedHardwareDecoders)
{
    const AVCodec* decoder;
    void* codecIterator;

    SDL_assert(pass <= MAX_DECODER_PASS);

    // Iterate through hwaccel decoders
    codecIterator = NULL;
    while ((decoder = av_codec_iterate(&codecIterator))) {
        // Skip codecs that aren't decoders
        if (!av_codec_is_decoder(decoder)) {
            continue;
        }

        // Skip decoders that don't match our decoding parameters
        if (!isDecoderMatchForParams(decoder, params)) {
            continue;
        }

        // Skip non-hwaccel hardware decoders
        if (getAVCodecCapabilities(decoder) & AV_CODEC_CAP_HARDWARE) {
            continue;
        }

        // Skip hardware decoders that have returned a terminal failure status
        if (terminallyFailedHardwareDecoders.contains(decoder)) {
            continue;
        }

        // Look for the first matching hwaccel hardware decoder
        for (int i = 0;; i++) {
            const AVCodecHWConfig *config = avcodec_get_hw_config(decoder, i);
            if (!config) {
                // No remaining hwaccel options
                break;
            }

            // Initialize the hardware codec and submit a test frame if the renderer needs it
            IFFmpegRenderer::InitFailureReason failureReason;
            if (tryInitializeRenderer(decoder, AV_PIX_FMT_NONE, params, config, &failureReason,
                                      [config, pass]() -> IFFmpegRenderer* { return createHwAccelRenderer(config, pass); })) {
                return true;
            }
            else if (failureReason == IFFmpegRenderer::InitFailureReason::NoHardwareSupport) {
                terminallyFailedHardwareDecoders.insert(decoder);
                SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                            "Skipping remaining hwaccels due lack of hardware support for specified codec");
                break;
            }
        }
    }

    return false;
}

bool FFmpegVideoDecoder::isZeroCopyFormat(AVPixelFormat format)
{
    const AVPixFmtDescriptor* formatDesc = av_pix_fmt_desc_get(format);
    return (formatDesc && !!(formatDesc->flags & AV_PIX_FMT_FLAG_HWACCEL));
}

bool FFmpegVideoDecoder::tryInitializeNonHwAccelDecoder(PDECODER_PARAMETERS params, bool requireZeroCopyFormat, QSet<const AVCodec*>& terminallyFailedHardwareDecoders)
{
    const AVCodec* decoder;
    void* codecIterator;

    // Iterate through non-hwaccel and non-standard hwaccel hardware decoders that have AV_CODEC_CAP_HARDWARE set
    codecIterator = NULL;
    while ((decoder = av_codec_iterate(&codecIterator))) {
        // Skip codecs that aren't decoders
        if (!av_codec_is_decoder(decoder)) {
            continue;
        }

        // Skip decoders that don't match our decoding parameters
        if (!isDecoderMatchForParams(decoder, params)) {
            continue;
        }

        // Skip software/hybrid decoders and normal hwaccel decoders (which were handled in the loop above)
        if (!(getAVCodecCapabilities(decoder) & AV_CODEC_CAP_HARDWARE)) {
            continue;
        }

        // Skip decoders without zero-copy output formats if requested
        if (requireZeroCopyFormat) {
            const AVPixelFormat* decoder_pix_fmts;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(61, 13, 100)
            if (avcodec_get_supported_config(nullptr, decoder, AV_CODEC_CONFIG_PIX_FORMAT, 0,
                                             (const void**)&decoder_pix_fmts, nullptr) < 0) {
                decoder_pix_fmts = nullptr;
            }
#else
            decoder_pix_fmts = decoder->pix_fmts;
#endif
            bool foundZeroCopyFormat = false;
            for (int i = 0; decoder_pix_fmts && decoder_pix_fmts[i] != AV_PIX_FMT_NONE; i++) {
                if (isZeroCopyFormat(decoder_pix_fmts[i])) {
                    foundZeroCopyFormat = true;
                    break;
                }
            }

            if (!foundZeroCopyFormat) {
                continue;
            }
        }

        // Skip hardware decoders that have returned a terminal failure status
        if (terminallyFailedHardwareDecoders.contains(decoder)) {
            continue;
        }

        // Try to initialize this decoder both as hwaccel and non-hwaccel
        if (tryInitializeRendererForUnknownDecoder(decoder, params, true)) {
            return true;
        }
    }

    return false;
}

bool FFmpegVideoDecoder::initializePyroWave(PDECODER_PARAMETERS params)
{
#ifdef HAVE_PYROWAVE
    // PyroWave is a GPU codec with no software fallback
    if (params->vds == StreamingPreferences::VDS_FORCE_SOFTWARE) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "PyroWave requires GPU decoding; ignoring the software decoding preference");
    }

#ifdef Q_OS_WIN32
    m_BackendRenderer = new D3D11VARenderer(0);
#elif defined(Q_OS_LINUX) && defined(HAVE_LIBPLACEBO_VULKAN)
    m_BackendRenderer = new PlVkRenderer();
#else
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 "PyroWave has no video renderer on this platform");
    return false;
#endif
    if (!initializeRendererInternal(m_BackendRenderer, params)) {
        delete m_BackendRenderer;
        m_BackendRenderer = nullptr;
        return false;
    }

    IPyroWaveSurfacePool* pool = m_BackendRenderer->getPyroWaveSurfacePool();
#ifdef Q_OS_WIN32
    if (pool == nullptr) {
        reset();
        return false;
    }
#endif

    PyroWaveDecoder::Config config;
    config.width = params->width;
    config.height = params->height;
    config.chroma444 = (params->videoFormat & VIDEO_FORMAT_MASK_YUV444) != 0;
    config.tenBit = (params->videoFormat & VIDEO_FORMAT_MASK_10BIT) != 0;
#ifndef Q_OS_WIN32
    config.vulkanPool = m_BackendRenderer->getPyroWaveVulkanPool();
#endif

    m_PyroWave = std::make_unique<PyroWaveDecoder>();
    if (!m_PyroWave->initialize(config, pool)) {
        reset();
        return false;
    }
    m_PyroWaveActive = true;

    if (!completeInitialization(nullptr, AV_PIX_FMT_NONE, params,
                                m_TestOnly ? TestMode::TestFrameOnly : TestMode::NoTesting,
                                false)) {
        reset();
        return false;
    }

    if (!m_TestOnly) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "PyroWave decoding %dx%d %s %s",
                    params->width, params->height,
                    config.chroma444 ? "4:4:4" : "4:2:0",
                    config.tenBit ? "10-bit" : "8-bit");
    }
    return true;
#else
    Q_UNUSED(params);
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 "PyroWave decoding is not available in this build");
    return false;
#endif
}

int FFmpegVideoDecoder::sendPyroWaveFrame(int length, uint32_t rtpTimestamp)
{
#ifdef HAVE_PYROWAVE
    AVFrame* frame = av_frame_alloc();
    if (frame == nullptr) {
        return DR_OK;
    }

    auto* trace = m_FrontendRenderer->gpuDiagnosticTrace();
    PyroWaveDecoder::DecodeDiagnostics diagnostics;
    const auto beginUs = trace ? LiGetMicroseconds() : 0;
    const bool decoded = m_PyroWave->decode(reinterpret_cast<const uint8_t*>(m_DecodeBuffer.constData()), length,
                            m_PyroWavePackets, m_PyroWaveCriticalPackets, frame,
                            trace ? &diagnostics : nullptr);
    if (trace) {
        const auto endUs = LiGetMicroseconds();
        trace->record({"pyrowave_phases", rtpTimestamp, 0, beginUs, endUs, uint64_t(decoded),
            int64_t(diagnostics.phaseUs[0]), int64_t(diagnostics.phaseUs[1]),
            int64_t(diagnostics.phaseUs[2]), int64_t(diagnostics.phaseUs[3]),
            int64_t(diagnostics.phaseUs[4])});
        trace->record({"pyrowave_payload", rtpTimestamp, 0, beginUs, endUs, uint64_t(length),
            int64_t(diagnostics.payloadBytes), diagnostics.receivedBlocks,
            diagnostics.announcedBlocks, diagnostics.paddingBytes, diagnostics.partial});
        trace->record({"pyrowave_context_wait", rtpTimestamp, 0, beginUs, endUs, uint64_t(decoded),
            int64_t(diagnostics.contextWaitUs)});
    }
    if (!decoded) {
        av_frame_free(&frame);
        m_PyroWaveRejectedFrames++;
        m_ActiveWndVideoStats.decoderRejectedFrames++;

        // Every frame is independent, so there is nothing to request from the
        // host: the next frame replaces this one. Log at most once a second.
        const uint64_t nowUs = LiGetMicroseconds();
        if (nowUs - m_PyroWaveLastErrorLogUs >= 1000000) {
            m_PyroWaveLastErrorLogUs = nowUs;
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "PyroWave dropped a frame: %s (%u dropped so far)",
                        m_PyroWave->lastError().c_str(),
                        m_PyroWaveRejectedFrames);
        }
        return DR_OK;
    }

    if (m_PyroWave->lastFramePartial()) {
        m_PyroWavePartialFrames++;
        m_ActiveWndVideoStats.decoderPartialFrames++;
    }

    // Colour follows the negotiation; PyroWave carries none in its bitstream
    frame->color_range = Session::get() && Session::get()->streamColorRange() == COLOR_RANGE_FULL ?
        AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
    if ((m_VideoFormat & VIDEO_FORMAT_MASK_10BIT) && LiGetCurrentHostDisplayHdrMode()) {
        frame->color_primaries = AVCOL_PRI_BT2020;
        frame->color_trc = AVCOL_TRC_SMPTE2084;
        frame->colorspace = AVCOL_SPC_BT2020_NCL;
    }

    m_PyroWaveOutput.enqueue(frame);
    return DR_OK;
#else
    Q_UNUSED(length);
    Q_UNUSED(rtpTimestamp);
    return DR_OK;
#endif
}

int FFmpegVideoDecoder::receiveFrame(AVFrame* frame)
{
    if (!m_PyroWaveActive) {
        return avcodec_receive_frame(m_VideoDecoderCtx, frame);
    }

    if (m_PyroWaveOutput.isEmpty()) {
        return AVERROR(EAGAIN);
    }

    AVFrame* ready = m_PyroWaveOutput.dequeue();
    av_frame_move_ref(frame, ready);
    av_frame_free(&ready);
    return 0;
}

bool FFmpegVideoDecoder::initialize(PDECODER_PARAMETERS params)
{
    if (params->videoFormat & VIDEO_FORMAT_MASK_PYROWAVE) {
        return initializePyroWave(params);
    }

    // Increase log level until the first frame is decoded
    av_log_set_level(AV_LOG_DEBUG);

    // First try decoders that the user has manually specified via environment variables.
    // These must output surfaces in one of the formats that one of our renderers supports,
    // which is currently:
    // - AV_PIX_FMT_DRM_PRIME
    // - AV_PIX_FMT_MMAL
    // - AV_PIX_FMT_YUV420P
    // - AV_PIX_FMT_YUVJ420P
    // - AV_PIX_FMT_NV12
    // - AV_PIX_FMT_NV21
    {
        QString h264DecoderHint = qgetenv("H264_DECODER_HINT");
        if (!h264DecoderHint.isEmpty() && (params->videoFormat & VIDEO_FORMAT_MASK_H264)) {
            QByteArray decoderString = h264DecoderHint.toUtf8();
            if (tryInitializeRendererForUnknownDecoder(avcodec_find_decoder_by_name(decoderString.constData()), params, true)) {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Using custom H.264 decoder (H264_DECODER_HINT): %s",
                            decoderString.constData());
                return true;
            }
            else {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             "Custom H.264 decoder (H264_DECODER_HINT) failed to load: %s",
                             decoderString.constData());
            }
        }
    }
    {
        QString hevcDecoderHint = qgetenv("HEVC_DECODER_HINT");
        if (!hevcDecoderHint.isEmpty() && (params->videoFormat & VIDEO_FORMAT_MASK_H265)) {
            QByteArray decoderString = hevcDecoderHint.toUtf8();
            if (tryInitializeRendererForUnknownDecoder(avcodec_find_decoder_by_name(decoderString.constData()), params, true)) {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Using custom HEVC decoder (HEVC_DECODER_HINT): %s",
                            decoderString.constData());
                return true;
            }
            else {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             "Custom HEVC decoder (HEVC_DECODER_HINT) failed to load: %s",
                             decoderString.constData());
            }
        }
    }
    {
        QString av1DecoderHint = qgetenv("AV1_DECODER_HINT");
        if (!av1DecoderHint.isEmpty() && (params->videoFormat & VIDEO_FORMAT_MASK_AV1)) {
            QByteArray decoderString = av1DecoderHint.toUtf8();
            if (tryInitializeRendererForUnknownDecoder(avcodec_find_decoder_by_name(decoderString.constData()), params, true)) {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Using custom AV1 decoder (AV1_DECODER_HINT): %s",
                            decoderString.constData());
                return true;
            }
            else {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             "Custom AV1 decoder (AV1_DECODER_HINT) failed to load: %s",
                             decoderString.constData());
            }
        }
    }

    const AVCodec* decoder;
    void* codecIterator;

    // Look for a hardware decoder first unless software-only
    if (params->vds != StreamingPreferences::VDS_FORCE_SOFTWARE) {
        QSet<const AVCodec*> terminallyFailedHardwareDecoders;

        // Try tier 1 hwaccel decoders first
        if (tryInitializeHwAccelDecoder(params, 0, terminallyFailedHardwareDecoders)) {
            return true;
        }

        // Iterate through non-hwaccel and non-standard hwaccel hardware decoders that have AV_CODEC_CAP_HARDWARE set.
        //
        // We first try to find decoders with a hwaccel format that can be rendered without CPU copyback.
        // Failing that, we will accept a decoder that only supports copyback (or one with unknown pixfmts).
        if (tryInitializeNonHwAccelDecoder(params, true /* zero copy */, terminallyFailedHardwareDecoders)) {
            return true;
        }
        if (tryInitializeNonHwAccelDecoder(params, false /* zero copy */, terminallyFailedHardwareDecoders)) {
            return true;
        }

        // Try the remaining tiers of hwaccel decoders
        for (int pass = 1; pass <= MAX_DECODER_PASS; pass++) {
            if (tryInitializeHwAccelDecoder(params, pass, terminallyFailedHardwareDecoders)) {
                return true;
            }
        }
    }

    // Iterate through all software decoders if allowed
    if (params->vds != StreamingPreferences::VDS_FORCE_HARDWARE) {
        codecIterator = NULL;
        while ((decoder = av_codec_iterate(&codecIterator))) {
            // Skip codecs that aren't decoders
            if (!av_codec_is_decoder(decoder)) {
                continue;
            }

            // Skip decoders that don't match our decoding parameters
            if (!isDecoderMatchForParams(decoder, params)) {
                continue;
            }

            // Skip hardware decoders
            //
            // NB: We can't skip hwaccel decoders here because they can be both
            // hardware and software depending on whether an hwaccel is supplied.
            // Instead, we tell tryInitializeRendererForUnknownDecoder() not to
            // try hwaccel for this decoder.
            if (getAVCodecCapabilities(decoder) & AV_CODEC_CAP_HARDWARE) {
                continue;
            }

            // Try this decoder without hwaccel
            if (tryInitializeRendererForUnknownDecoder(decoder, params, false)) {
                return true;
            }
        }
    }

    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 "Unable to find working decoder for format: %x",
                 params->videoFormat);
    return false;
}

void FFmpegVideoDecoder::writeBuffer(PLENTRY entry, int& offset)
{
    if (m_NeedsSpsFixup && entry->bufferType == BUFFER_TYPE_SPS) {
        h264_stream_t* stream = h264_new();
        int nalStart, nalEnd;
        bool needsFixup;

        // Read the old NALU
        find_nal_unit((uint8_t*)entry->data, entry->length, &nalStart, &nalEnd);
        read_nal_unit(stream,
                      (unsigned char *)&entry->data[nalStart],
                      nalEnd - nalStart);

        SDL_assert(nalStart == 3 || nalStart == 4); // 3 or 4 byte Annex B start sequence
        SDL_assert(nalEnd == entry->length);

        // Fixup the SPS to what OS X needs to use hardware acceleration
        // This is also critical for decoding latency on the Pi 2.
        //
        // As in upstream v6.2.0 (2fc0d84a, fba7c411): an SPS that already says what we need is
        // passed through untouched instead of being rewritten by h264bitstream, and debug
        // builds check that a rewrite would have given back the same bytes (6.4.2, §85.4).
        needsFixup = (stream->sps->num_ref_frames != 1 || stream->sps->vui.max_dec_frame_buffering != 1);
#ifndef QT_DEBUG
        if (needsFixup)
#endif
        {
            stream->sps->num_ref_frames = 1;
            stream->sps->vui.max_dec_frame_buffering = 1;

            // NVENC doesn't seem to add bitstream restrictions anymore (591.59),
            // so we need to add them ourselves if not present to ensure that
            // the max_dec_frame_buffering option actually takes effect.
            // We use the defaults for everything except max_dec_frame_buffering.
            if (!stream->sps->vui.bitstream_restriction_flag) {
                stream->sps->vui.bitstream_restriction_flag = 1;
                stream->sps->vui.motion_vectors_over_pic_boundaries_flag = 1;
                stream->sps->vui.max_bytes_per_pic_denom = 2;
                stream->sps->vui.max_bits_per_mb_denom = 1;
                stream->sps->vui.log2_max_mv_length_horizontal = 16;
                stream->sps->vui.log2_max_mv_length_vertical = 16;
                stream->sps->vui.num_reorder_frames = 0;
            }

            int initialOffset = offset;

            // Copy the modified NALU data. This clobbers byte 0 and starts NALU data at byte 1.
            // Since it prepended one extra byte, subtract one from the returned length.
            offset += write_nal_unit(stream, (uint8_t*)&m_DecodeBuffer.data()[initialOffset + nalStart - 1],
                                     MAX_SPS_EXTRA_SIZE + entry->length - nalStart) - 1;

            // Copy the NALU prefix over from the original SPS
            memcpy(&m_DecodeBuffer.data()[initialOffset], entry->data, nalStart);
            offset += nalStart;

#ifdef QT_DEBUG
            // If we didn't need a fixup, the SPS should have stayed the exact same
            if (!needsFixup) {
                SDL_assert(offset - initialOffset == entry->length);
                SDL_assert(memcmp(&m_DecodeBuffer.data()[initialOffset], entry->data, entry->length) == 0);
            }
            else {
                // The SPS should never get smaller with a fixup
                SDL_assert(offset - initialOffset >= entry->length);
            }
#endif
        }
#ifndef QT_DEBUG
        else {
            // Write the SPS as-is if it required no modification
            memcpy(&m_DecodeBuffer.data()[offset],
                   entry->data,
                   entry->length);
            offset += entry->length;
        }
#endif

        h264_free(stream);
    }
    else {
        // Write the buffer as-is
        memcpy(&m_DecodeBuffer.data()[offset],
               entry->data,
               entry->length);
        offset += entry->length;
    }
}

int FFmpegVideoDecoder::decoderThreadProcThunk(void *context)
{
    ((FFmpegVideoDecoder*)context)->decoderThreadProc();
    return 0;
}

void FFmpegVideoDecoder::decoderThreadProc()
{
    while (!SDL_AtomicGet(&m_DecoderThreadShouldQuit)) {
        if (m_FramesIn == m_FramesOut) {
            VIDEO_FRAME_HANDLE handle;
            PDECODE_UNIT du;

            // Waiting for input. All output frames have been received.
            // Block until we receive a new frame from the host.
            auto* inputTrace = m_FrontendRenderer->gpuDiagnosticTrace();
            const auto inputBeginUs = inputTrace ? LiGetMicroseconds() : 0;
            const bool haveInput = LiWaitForNextVideoFrame(&handle, &du);
            if (inputTrace) inputTrace->record({"decoder_input_wait",
                haveInput ? int64_t(du->rtpTimestamp) : -1, 0,
                inputBeginUs, LiGetMicroseconds(), 0, haveInput,
                haveInput ? du->frameNumber : -1});
            if (!haveInput) {
                // This might be a signal from the main thread to exit
                continue;
            }

            LiCompleteVideoFrame(handle, submitDecodeUnit(du));
        }

        if (m_FramesIn != m_FramesOut) {
            SDL_assert(m_FramesIn > m_FramesOut);

            // We have output frames to receive. Let's poll until we get one,
            // and submit new input data if/when we get it.
            AVFrame* frame = av_frame_alloc();
            if (!frame) {
                // Failed to allocate a frame but we did submit,
                // so we can return DR_OK
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Failed to allocate frame");
                continue;
            }

            int err;
            do {
                auto* gpuTrace = m_FrontendRenderer->gpuDiagnosticTrace();
                const auto receiveCpu = gpuTrace ? GpuTrace::ThreadSample::capture() : GpuTrace::ThreadSample{};
                const auto receiveBeginUs = gpuTrace ? LiGetMicroseconds() : 0;
                err = receiveFrame(frame);
                // Preserve the immutable decoder-output boundary before any
                // diagnostic publication or metadata work.
                const auto receiveEndUs = (gpuTrace || err == 0) ? LiGetMicroseconds() : 0;
                if (gpuTrace) {
                    const auto pts = m_FrameInfoQueue.isEmpty() ? int64_t(-1) :
                        int64_t(m_FrameInfoQueue.head().rtpTimestamp);
                    gpuTrace->recordThreadSpan({"decoder_receive", pts,
                        err == 0 ? receiveEndUs : 0, receiveBeginUs, receiveEndUs, 0, err}, receiveCpu);
                    if (err == 0) {
                        // Reading AVFrame metadata is passive; never query VA
                        // readiness on this thread (v1 serialized the decoder).
                        const auto surface = frame->format == AV_PIX_FMT_VAAPI ?
                            uint64_t(reinterpret_cast<uintptr_t>(frame->data[3])) : 0;
                        gpuTrace->record({"decoder_surface", pts, receiveEndUs,
                            receiveEndUs, receiveEndUs, surface,
                            m_FrameInfoQueue.isEmpty() ? -1 : m_FrameInfoQueue.head().frameNumber,
                            frame->format, frame->width, frame->height, int64_t(m_FramesIn - m_FramesOut)});
                    }
                }
                if (err == 0) {
                    // This is the immutable origin for client-processing
                    // timing. Capture it immediately when FFmpeg exposes the
                    // decoded frame, before any metadata or handoff work.
                    const uint64_t decoderOutputUs = receiveEndUs;
                    SDL_assert(m_FrameInfoQueue.size() == m_FramesIn - m_FramesOut);
                    m_FramesOut++;

                    // Only active VRR needs the rest of the decoder-facing
                    // pacing metadata.
                    const bool vrrActive = m_Pacer->isVrrActive();
                    int frameNumber = -1;
                    uint32_t rtpTimestamp = 0;
                    bool timestampValid = false;
                    uint64_t receiveUs = 0;
                    uint64_t reassembledUs = 0;
                    uint64_t decodeSubmitUs = 0;

                    if (vrrActive) {
                        // Capture timing while the matching DECODE_UNIT is
                        // still available. RTP timestamp 0 is valid, so
                        // validity is represented separately rather than
                        // inferred from the raw value.
                        if (!m_FrameInfoQueue.isEmpty()) {
                            // Snapshot without moving the legacy dequeue point.
                            const DECODE_UNIT& du = m_FrameInfoQueue.head();
                            frameNumber = du.frameNumber;
                            rtpTimestamp = du.rtpTimestamp;
                            timestampValid = true;
                            // First packet from the network and completed
                            // reassembly, stamped by moonlight-common-c on
                            // the same clock as decoderOutputUs.
                            receiveUs = du.receiveTimeUs;
                            reassembledUs = du.enqueueTimeUs;
                        }
                        if (!m_FrameSubmitTimeQueue.isEmpty()) {
                            decodeSubmitUs = m_FrameSubmitTimeQueue.head();
                        }
                    }

                    // Attach HDR metadata to the frame if it's not already present. We will defer to
                    // any metadata contained in the bitstream itself since that is guaranteed to be
                    // correctly synchronized to each frame, unlike our async HDR metadata message.
                    SS_HDR_METADATA hdrMetadata;
                    if (LiGetHdrMetadata(&hdrMetadata)) {
                        if (av_frame_get_side_data(frame, AV_FRAME_DATA_MASTERING_DISPLAY_METADATA) == nullptr) {
                            auto mdm = av_mastering_display_metadata_create_side_data(frame);

                            mdm->display_primaries[0][0] = av_make_q(hdrMetadata.displayPrimaries[0].x, 50000);
                            mdm->display_primaries[0][1] = av_make_q(hdrMetadata.displayPrimaries[0].y, 50000);
                            mdm->display_primaries[1][0] = av_make_q(hdrMetadata.displayPrimaries[1].x, 50000);
                            mdm->display_primaries[1][1] = av_make_q(hdrMetadata.displayPrimaries[1].y, 50000);
                            mdm->display_primaries[2][0] = av_make_q(hdrMetadata.displayPrimaries[2].x, 50000);
                            mdm->display_primaries[2][1] = av_make_q(hdrMetadata.displayPrimaries[2].y, 50000);

                            mdm->white_point[0] = av_make_q(hdrMetadata.whitePoint.x, 50000);
                            mdm->white_point[1] = av_make_q(hdrMetadata.whitePoint.y, 50000);

                            mdm->min_luminance = av_make_q(hdrMetadata.minDisplayLuminance, 10000);
                            mdm->max_luminance = av_make_q(hdrMetadata.maxDisplayLuminance, 1);

                            mdm->has_luminance = hdrMetadata.maxDisplayLuminance != 0 ? 1 : 0;
                            mdm->has_primaries = hdrMetadata.displayPrimaries[0].x != 0 ? 1 : 0;
                        }

                        if ((hdrMetadata.maxContentLightLevel != 0 || hdrMetadata.maxFrameAverageLightLevel != 0) &&
                                av_frame_get_side_data(frame, AV_FRAME_DATA_CONTENT_LIGHT_LEVEL) == nullptr) {
                            auto clm = av_content_light_metadata_create_side_data(frame);

                            clm->MaxCLL = hdrMetadata.maxContentLightLevel;
                            clm->MaxFALL = hdrMetadata.maxFrameAverageLightLevel;
                        }
                    }

                    // Some encoders (like RDNA3's AV1 encoder) include excess padding and expect us
                    // to crop it off. If we find our received frame looks close to our requested
                    // size (where "close" is arbitrarily defined as "within 64 pixels") then just
                    // crop the video to our requested size instead.
                    if (frame->width != m_OriginalVideoWidth || frame->height != m_OriginalVideoHeight) {
                        int cropWidth = frame->width - m_OriginalVideoWidth;
                        int cropHeight = frame->height - m_OriginalVideoHeight;

                        if (cropWidth >= 0 && cropWidth < 64 && cropHeight >= 0 && cropHeight < 64) {
                            if (m_FramesOut == 1) {
                                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                                            "Cropping incoming frames from (%d, %d) to (%d, %d)",
                                            frame->width,
                                            frame->height,
                                            m_OriginalVideoWidth,
                                            m_OriginalVideoHeight);
                            }

                            // We assume that all padding is added to the right and bottom.
                            // This is true for the known affected encoders.
                            frame->crop_right = cropWidth;
                            frame->crop_bottom = cropHeight;
                            av_frame_apply_cropping(frame, 0);
                        }
                    }

                    // Some decoders don't propagate color metadata from the bitstream,
                    // so we will try to guess it here if it was unset.
                    if (frame->color_range == AVCOL_RANGE_UNSPECIFIED) {
                        switch (getDecoderColorRange()) {
                        case COLOR_RANGE_LIMITED:
                            frame->color_range = AVCOL_RANGE_MPEG;
                            break;
                        case COLOR_RANGE_FULL:
                            frame->color_range = AVCOL_RANGE_JPEG;
                            break;
                        }
                    }
                    if (frame->colorspace == AVCOL_SPC_UNSPECIFIED) {
                        switch (getDecoderColorspace()) {
                        case COLORSPACE_REC_601:
                            frame->colorspace = AVCOL_SPC_SMPTE170M;
                            break;
                        case COLORSPACE_REC_709:
                            frame->colorspace = AVCOL_SPC_BT709;
                            break;
                        case COLORSPACE_REC_2020:
                            frame->colorspace = AVCOL_SPC_BT2020_NCL;
                            break;
                        }

                        // HDR forces BT.2020 regardless of decoder preference
                        if (LiGetCurrentHostDisplayHdrMode()) {
                            frame->colorspace = AVCOL_SPC_BT2020_NCL;
                        }
                    }
                    if (frame->color_primaries == AVCOL_PRI_UNSPECIFIED) {
                        switch (frame->colorspace) {
                        case AVCOL_SPC_BT709:
                            frame->color_primaries = AVCOL_PRI_BT709;
                            break;
                        case AVCOL_SPC_SMPTE170M:
                            frame->color_primaries = AVCOL_PRI_SMPTE170M;
                            break;
                        case AVCOL_SPC_BT2020_NCL:
                        case AVCOL_SPC_BT2020_CL:
                            frame->color_primaries = AVCOL_PRI_BT2020;
                            break;
                        default:
                            break;
                        }
                    }
                    if (frame->color_trc == AVCOL_TRC_UNSPECIFIED) {
                        switch (frame->colorspace) {
                        case AVCOL_SPC_BT709:
                            frame->color_trc = AVCOL_TRC_BT709;
                            break;
                        case AVCOL_SPC_SMPTE170M:
                            frame->color_trc = AVCOL_TRC_SMPTE170M;
                            break;
                        case AVCOL_SPC_BT2020_NCL:
                        case AVCOL_SPC_BT2020_CL:
                            frame->color_trc = AVCOL_TRC_BT2020_10;
                            break;
                        default:
                            break;
                        }

                        // HDR forces SMPTE 2084 PQ regardless of decoder preference
                        if (LiGetCurrentHostDisplayHdrMode()) {
                            frame->color_trc = AVCOL_TRC_SMPTE2084;
                        }
                    }

                    // Reset failed decodes count if we reached this far
                    m_ConsecutiveFailedDecodes = 0;

                    // Restore default log level after a successful decode
                    av_log_set_level(AV_LOG_INFO);

                    // Legacy pacing carries the same immutable decoder-output
                    // origin in pkt_dts. VRR keeps it in PacedFrame.
                    frame->pkt_dts = static_cast<int64_t>(decoderOutputUs);

                    // A deliberate hold clear of a VRR flip is pacing, not
                    // decoding or decoder backlog; keep it out of both stats.
                    const uint64_t decodeHoldUs = m_FrameDecodeHoldQueue.isEmpty() ?
                        0 : m_FrameDecodeHoldQueue.head();
                    if (!m_FrameInfoQueue.isEmpty()) {
                        // Data buffers in the DU are not valid here!
                        DECODE_UNIT du = m_FrameInfoQueue.dequeue();

                        const uint64_t decodeTimeUs = LiGetMicroseconds() - du.enqueueTimeUs;
                        m_ActiveWndVideoStats.totalDecodeTimeUs +=
                            decodeTimeUs - (std::min)(decodeTimeUs, decodeHoldUs);
                        if (!m_FrameSubmitTimeQueue.isEmpty() &&
                                m_FrameSubmitTimeQueue.head() > du.enqueueTimeUs) {
                            const uint64_t queueUs = m_FrameSubmitTimeQueue.head() - du.enqueueTimeUs;
                            m_ActiveWndVideoStats.totalDecodeQueueTimeUs +=
                                queueUs - (std::min)(queueUs, decodeHoldUs);
                        }

                        // Store the presentation time (90 kHz timebase) for
                        // existing renderers. VRR uses PacedFrame instead.
                        frame->pts = (int64_t)du.rtpTimestamp;
                    }
                    if (!m_FrameSubmitTimeQueue.isEmpty()) {
                        m_FrameSubmitTimeQueue.dequeue();
                    }
                    if (!m_FrameDecodeHoldQueue.isEmpty()) {
                        m_FrameDecodeHoldQueue.dequeue();
                    }

                    m_ActiveWndVideoStats.decodedFrames++;

                    // Queue the frame for rendering (or render now if pacer is disabled)
                    if (vrrActive) {
                        PacedFrame pacedFrame(frame,
                                              frameNumber,
                                              rtpTimestamp,
                                              timestampValid,
                                              decoderOutputUs);
                        pacedFrame.setDeliveryTimeline(receiveUs,
                                                       reassembledUs,
                                                       decodeSubmitUs);
                        pacedFrame.setDecodeHoldUs(decodeHoldUs);
#ifdef HAVE_PYROWAVE
                        // Shared-surface output (Linux Vulkan, Windows D3D11
                        // interop) returns at submission, not completion.
                        if (m_PyroWaveActive) {
                            pacedFrame.setDecoderOutputComplete(
                                !m_PyroWave->hasAsynchronousOutput());
                        }
#endif
                        const auto handoffBeginUs = gpuTrace ? LiGetMicroseconds() : 0;
                        m_Pacer->submitFrame(std::move(pacedFrame));
                        if (gpuTrace) gpuTrace->record({"decoder_handoff", rtpTimestamp,
                            decoderOutputUs, handoffBeginUs, LiGetMicroseconds(), 0, frameNumber});
                    }
                    else {
                        m_Pacer->submitFrame(frame);
                    }
                }
                else if (err == AVERROR(EAGAIN)) {
                    VIDEO_FRAME_HANDLE handle;
                    PDECODE_UNIT du;

                    // No output data, so let's try to submit more input data,
                    // while we're waiting for this to frame to come back.
                    if (LiPollNextVideoFrame(&handle, &du)) {
                        // FIXME: Handle EAGAIN on avcodec_send_packet() properly?
                        LiCompleteVideoFrame(handle, submitDecodeUnit(du));
                    }
                    else {
                        // No output data or input data. Let's wait a little bit.
                        SDL_Delay(2);
                    }
                }
                else {
                    char errorstring[512];

                    // FIXME: Should we pop an entry off m_FrameInfoQueue here?

                    av_strerror(err, errorstring, sizeof(errorstring));
                    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                                "avcodec_receive_frame() failed: %s (frame %d)",
                                errorstring,
                                !m_FrameInfoQueue.isEmpty() ? m_FrameInfoQueue.head().frameNumber : -1);

                    if (++m_ConsecutiveFailedDecodes == FAILED_DECODES_RESET_THRESHOLD) {
                        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                                     "Resetting decoder due to consistent failure");

                        SDL_Event event;
                        event.type = SDL_RENDER_DEVICE_RESET;
                        SDL_PushEvent(&event);

                        // Don't consume any additional data
                        SDL_AtomicSet(&m_DecoderThreadShouldQuit, 1);
                    }

                    // Just in case the error resulted in the loss of the frame,
                    // request an IDR frame to reset our decoder state.
                    LiRequestIdrFrame();
                }
            } while (err == AVERROR(EAGAIN) && !SDL_AtomicGet(&m_DecoderThreadShouldQuit));

            if (err != 0) {
                // Free the frame if we failed to submit it
                av_frame_free(&frame);
            }
        }
    }
}

int FFmpegVideoDecoder::submitDecodeUnit(PDECODE_UNIT du)
{
    auto* gpuTrace = m_FrontendRenderer->gpuDiagnosticTrace();
    const auto submitEntryUs = gpuTrace ? LiGetMicroseconds() : 0;
    PLENTRY entry = du->bufferList;
    int err;

    SDL_assert(m_CurrentTestMode != TestMode::TestFrameOnly);

    // This decoder is a pull renderer, so Session::drSubmitDecodeUnit is never called for it —
    // this is the only place that sees a frame arrive on the normal Windows path, and the
    // launch curtain waits for exactly that before uncovering the stream.
    Session::notifyFirstFrame();

    // If this is the first frame, reject anything that's not an IDR frame
    if (m_FramesIn == 0 && du->frameType != FRAME_TYPE_IDR) {
        return DR_NEED_IDR;
    }

    if (!m_LastFrameNumber) {
        m_ActiveWndVideoStats.measurementStartUs = LiGetMicroseconds();
        m_LastFrameNumber = du->frameNumber;
    }
    else {
        // Any frame number greater than m_LastFrameNumber + 1 represents a dropped frame
        m_ActiveWndVideoStats.networkDroppedFrames += du->frameNumber - (m_LastFrameNumber + 1);
        m_ActiveWndVideoStats.totalFrames += du->frameNumber - (m_LastFrameNumber + 1);
        m_LastFrameNumber = du->frameNumber;
    }

    m_BwTracker.AddBytes(du->fullLength);
    m_ActiveWndVideoStats.receivedBytes += du->fullLength;

    // Flip stats windows roughly every second
    if (LiGetMicroseconds() > m_ActiveWndVideoStats.measurementStartUs + 1000000) {
        // Pacer producers publish cumulative snapshots. Merge the delta before
        // this decoder-owned window is read, accumulated, and reset.
        syncPacerTelemetry();

        // Update overlay stats if it's enabled
        if (Session::get()->getOverlayManager().isOverlayEnabled(Overlay::OverlayDebug)) {
            VIDEO_STATS lastTwoWndStats = {};
            addVideoStats(m_LastWndVideoStats, lastTwoWndStats);
            addVideoStats(m_ActiveWndVideoStats, lastTwoWndStats);

            if (StreamingPreferences::get()->overlayLayout == StreamingPreferences::OVL_BAR) {
                Overlay::OverlayBar bar;
                buildOverlayBar(lastTwoWndStats, bar);
                Session::get()->getOverlayManager().updateOverlayBar(Overlay::OverlayDebug, bar);
            }
            else {
                Overlay::OverlayCard card;
                buildOverlayCard(lastTwoWndStats, card);
                Session::get()->getOverlayManager().updateOverlayCard(Overlay::OverlayDebug, card);
            }
        }

        // The presentation cadence line, written from here rather than from where it is
        // measured. ⚠️ This is the whole reason the 5.2.0 removal note gave for deleting
        // the old probe: it logged from inside renderFrame(), which is the span the Pacer
        // reports as "rendering time", so it inflated the number it existed to explain
        // and cost most exactly when the fault was present. This runs on the decoder
        // thread, which nothing measures.
        logPacingWindow();

        // The overlay's "Frames decoded with lost packets" reading, logged as it is shown: the
        // same two windows (previous + this one, as lastTwoWndStats above), whenever it is not
        // zero, overlay on or off — so each figure on screen can be found here (#26).
        // m_LastWndVideoStats is written only on this thread; the lock is for the Qt readers.
        {
            const uint32_t partial = m_LastWndVideoStats.decoderPartialFrames +
                                     m_ActiveWndVideoStats.decoderPartialFrames;
            const uint32_t rejected = m_LastWndVideoStats.decoderRejectedFrames +
                                      m_ActiveWndVideoStats.decoderRejectedFrames;
            const uint32_t total = m_LastWndVideoStats.totalFrames + m_ActiveWndVideoStats.totalFrames;
            if (partial != 0 || rejected != 0) {
                SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                            "PyroWave: frames decoded with lost packets %.2f%% (rejected %.2f%%) - %u and %u of %u, last two windows",
                            total ? (float)partial / total * 100 : 0.0f,
                            total ? (float)rejected / total * 100 : 0.0f,
                            partial, rejected, total);
            }
        }

        // Accumulate these values into the global stats
        addVideoStats(m_ActiveWndVideoStats, m_GlobalVideoStats);

        // The window's frame rate over its own length, stamped as it closes. The telemetry
        // sampler reads this window up to a second later, and dividing there by "now - start"
        // counted that wait as window time: a ~90 fps session reached StreamTweak as 62.
        const uint64_t windowEndUs = LiGetMicroseconds();
        const double windowSecs = (double)(windowEndUs - m_ActiveWndVideoStats.measurementStartUs) / 1000000.0;
        m_ActiveWndVideoStats.totalFps = windowSecs > 0 ? (double)m_ActiveWndVideoStats.totalFrames / windowSecs : 0.0;

        // Move this window into the last window slot and clear it for next window
        // Acquire spinlock so SessionTelemetrySampler can safely read from the Qt thread
        SDL_AtomicLock(&m_LastWndLock);
        SDL_memcpy(&m_LastWndVideoStats, &m_ActiveWndVideoStats, sizeof(m_ActiveWndVideoStats));
        SDL_AtomicUnlock(&m_LastWndLock);
        SDL_zero(m_ActiveWndVideoStats);
        m_ActiveWndVideoStats.measurementStartUs = windowEndUs;
    }

    // Observe before decoding or pacing can shed a frame. The measurement owns
    // its 30-interval window independently of the overlay's refresh interval.
    const auto incoming = m_IncomingFrameTiming.observe(
        static_cast<uint32_t>(du->frameNumber), du->rtpTimestamp);
    m_ActiveWndVideoStats.incomingTimingSequence = incoming.sequence;
    m_ActiveWndVideoStats.incomingTimingVarianceTicksSquared = incoming.varianceTicksSquared;
    m_ActiveWndVideoStats.incomingTimingValid = incoming.valid;

    if (du->frameHostProcessingLatency != 0) {
        if (m_ActiveWndVideoStats.minHostProcessingLatency != 0) {
            m_ActiveWndVideoStats.minHostProcessingLatency = qMin(m_ActiveWndVideoStats.minHostProcessingLatency, du->frameHostProcessingLatency);
        }
        else {
            m_ActiveWndVideoStats.minHostProcessingLatency = du->frameHostProcessingLatency;
        }
        m_ActiveWndVideoStats.framesWithHostProcessingLatency += 1;
    }
    m_ActiveWndVideoStats.maxHostProcessingLatency = qMax(m_ActiveWndVideoStats.maxHostProcessingLatency, du->frameHostProcessingLatency);
    m_ActiveWndVideoStats.totalHostProcessingLatency += du->frameHostProcessingLatency;

    m_ActiveWndVideoStats.receivedFrames++;
    m_ActiveWndVideoStats.totalFrames++;

    // Every PyroWave frame decodes on its own, so a frame that has waited
    // more than two source frame periods while a newer one is queued is
    // dropped unopened. Decoding it would cost the GPU time the queue needs to
    // drain, and it would only be shown late or discarded by the pacer. Use
    // the source's actual cadence: below the negotiated rate, one brief decode
    // stall must not discard frames the pacer can still present.
    if (m_PyroWaveActive) {
        if (du->frameNumber == m_PyroWaveLastFrameNumber + 1) {
            const uint64_t intervalUs =
                uint64_t(uint32_t(du->rtpTimestamp - m_PyroWaveLastRtp)) * 100 / 9;
            if (intervalUs > 0 && intervalUs < 100000) {
                m_PyroWaveSourcePeriodUs = m_PyroWaveSourcePeriodUs == 0 ? intervalUs :
                    m_PyroWaveSourcePeriodUs - m_PyroWaveSourcePeriodUs / 16 + intervalUs / 16;
            }
        }
        m_PyroWaveLastFrameNumber = du->frameNumber;
        m_PyroWaveLastRtp = du->rtpTimestamp;
    }
    if (m_PyroWaveActive && m_FramesIn != 0 && m_StreamFps > 0) {
        const uint64_t waitUs = LiGetMicroseconds() - du->enqueueTimeUs;
        const uint64_t periodUs = std::max<uint64_t>(1000000ULL / m_StreamFps,
                                                     m_PyroWaveSourcePeriodUs);
        if (waitUs > 2 * periodUs && LiGetPendingVideoFrames() > 0) {
            m_PyroWaveStaleSkips++;
            m_ActiveWndVideoStats.decoderSkippedFrames++;
            if (m_PyroWaveSkipRun++ == 0) m_PyroWaveSkipRunWaitUs = waitUs;
            return DR_OK;
        }
        if (m_PyroWaveSkipRun != 0) {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "PyroWave skipped %u stale frames (the oldest waited %.1f ms)",
                        m_PyroWaveSkipRun, m_PyroWaveSkipRunWaitUs / 1000.0);
            m_PyroWaveSkipRun = 0;
        }
    }

    int requiredBufferSize = du->fullLength;
    if (du->frameType == FRAME_TYPE_IDR) {
        // Add some extra space in case we need to do an SPS fixup
        requiredBufferSize += MAX_SPS_EXTRA_SIZE;
    }

    // Ensure the decoder buffer is large enough
    m_DecodeBuffer.reserve(requiredBufferSize + AV_INPUT_BUFFER_PADDING_SIZE);

    int offset = 0;
    m_PyroWavePackets.clear();
    m_PyroWaveCriticalPackets = du->pyrowaveCriticalPackets;
    while (entry != nullptr) {
        const int entryOffset = offset;
        writeBuffer(entry, offset);
        if (m_PyroWaveActive) {
            // Each buffer is one RTP packet's payload
            m_PyroWavePackets.push_back({size_t(entryOffset), size_t(offset - entryOffset),
                                         entry->bufferType == BUFFER_TYPE_LOST,
                                         entry->bufferType == BUFFER_TYPE_RECORD_START});
        }
        entry = entry->next;
    }

    m_Pkt->data = reinterpret_cast<uint8_t*>(m_DecodeBuffer.data());
    m_Pkt->size = offset;

    if (du->frameType == FRAME_TYPE_IDR) {
        m_Pkt->flags = AV_PKT_FLAG_KEY;
    }
    else {
        m_Pkt->flags = 0;
    }

    m_ActiveWndVideoStats.totalReassemblyTimeUs += (du->enqueueTimeUs - du->receiveTimeUs);

    if (gpuTrace) {
        gpuTrace->record({"packet_delivery", du->rtpTimestamp, 0, du->receiveTimeUs,
            du->enqueueTimeUs, 0, du->frameNumber, du->fullLength, m_Pkt->size,
            du->frameType, int64_t(m_FramesIn - m_FramesOut)});
        gpuTrace->record({"packet_build", du->rtpTimestamp, 0, submitEntryUs,
            LiGetMicroseconds(), 0, du->frameNumber});
        const auto now = LiGetMicroseconds();
        gpuTrace->record({"packet_send_enter", du->rtpTimestamp, 0, now, now, 0, du->frameNumber});
    }
    const uint64_t decodeHoldUs = m_PyroWaveActive ?
        holdPyroWaveDecodeForPresent(du->rtpTimestamp) : 0;
    const auto sendCpu = gpuTrace ? GpuTrace::ThreadSample::capture() : GpuTrace::ThreadSample{};
    const uint64_t decodeSubmitUs = LiGetMicroseconds();

    if (m_PyroWaveActive) {
        const auto queuedBefore = m_PyroWaveOutput.size();
        sendPyroWaveFrame(offset, du->rtpTimestamp);
        if (gpuTrace) gpuTrace->recordThreadSpan({"packet_send", du->rtpTimestamp, 0,
            decodeSubmitUs, LiGetMicroseconds(), 0, 0}, sendCpu);
        if (m_PyroWaveOutput.size() != queuedBefore) {
            m_FrameInfoQueue.enqueue(*du);
            m_FrameSubmitTimeQueue.enqueue(decodeSubmitUs);
            m_FrameDecodeHoldQueue.enqueue(decodeHoldUs);
            m_FramesIn++;
        }
        return DR_OK;
    }

    err = avcodec_send_packet(m_VideoDecoderCtx, m_Pkt);
    const auto sendEndUs = gpuTrace ? LiGetMicroseconds() : 0;
    if (gpuTrace) gpuTrace->recordThreadSpan({"packet_send", du->rtpTimestamp, 0,
        decodeSubmitUs, sendEndUs, 0, err}, sendCpu);
    if (err < 0) {
        char errorstring[512];
        av_strerror(err, errorstring, sizeof(errorstring));
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "avcodec_send_packet() failed: %s (frame %d)",
                    errorstring,
                    du->frameNumber);

        // If we've failed a bunch of decodes in a row, the decoder/renderer is
        // clearly unhealthy, so let's generate a synthetic reset event to trigger
        // the event loop to destroy and recreate the decoder.
        if (++m_ConsecutiveFailedDecodes == FAILED_DECODES_RESET_THRESHOLD) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "Resetting decoder due to consistent failure");

            SDL_Event event;
            event.type = SDL_RENDER_DEVICE_RESET;
            SDL_PushEvent(&event);

            // Don't consume any additional data
            SDL_AtomicSet(&m_DecoderThreadShouldQuit, 1);
        }

        return DR_NEED_IDR;
    }

    m_FrameInfoQueue.enqueue(*du);
    m_FrameSubmitTimeQueue.enqueue(decodeSubmitUs);
    m_FrameDecodeHoldQueue.enqueue(0);

    m_FramesIn++;
    return DR_OK;
}

uint64_t FFmpegVideoDecoder::holdPyroWaveDecodeForPresent(uint32_t rtpTimestamp)
{
    // A decode already running on the GPU can delay the flip of the frame the
    // pacer is about to present (see VrrReceiveDeadline::g_PresentWindow).
    // Wait for that Present call to return, but only when this frame still
    // makes its own slot afterwards.
    const uint64_t startUs = LiGetMicroseconds();
    const auto hold = VrrReceiveDeadline::decodeHold(rtpTimestamp, startUs);
    if (hold.window == 0) {
        return 0;
    }
    uint64_t nowUs = startUs;
    while (!VrrReceiveDeadline::decodeHoldReleased(hold, nowUs) &&
           !SDL_AtomicGet(&m_DecoderThreadShouldQuit)) {
        std::this_thread::yield();
        nowUs = LiGetMicroseconds();
    }
    m_PyroWaveHeldDecodes++;
    m_PyroWaveHeldUs += nowUs - startUs;
    return nowUs - startUs;
}

void FFmpegVideoDecoder::renderFrameOnMainThread()
{
    m_Pacer->renderOnMainThread();
}

TelemetryWindowStats FFmpegVideoDecoder::getLastWindowStats() const
{
    TelemetryWindowStats out = {};

    SDL_AtomicLock(&m_LastWndLock);
    VIDEO_STATS snap = m_LastWndVideoStats;
    SDL_AtomicUnlock(&m_LastWndLock);

    // Stamped when the window closed — never divide by the time since its start from here.
    out.fpsAvg     = snap.totalFrames > 0 ? snap.totalFps : 0.0;
    out.drops      = (int)(snap.networkDroppedFrames + snap.pacerDroppedFrames);
    out.decodeAvgMs = snap.decodedFrames > 0
        ? (float)(snap.totalDecodeTimeUs / 1000.0) / snap.decodedFrames
        : 0.0f;
    out.bitrateMbps = (float)m_BwTracker.GetAverageMbps();

    // Host frame-processing latency (capture+encode). The host embeds this in each
    // video frame header (deci-ms); we report it in ms. 0 when the host sent no
    // timestamps for the window (e.g. an older host that doesn't populate it).
    if (snap.framesWithHostProcessingLatency > 0) {
        out.hostLatencyAvgMs = (float)snap.totalHostProcessingLatency / 10.0f
                               / snap.framesWithHostProcessingLatency;
        out.hostLatencyMaxMs = (float)snap.maxHostProcessingLatency / 10.0f;
    }

    // lastRtt in the stored window snapshot is always 0 (LiGetEstimatedRttInfo is
    // only called on the dst of addVideoStats, never written into m_ActiveWndVideoStats
    // itself). Read it directly from Limelight at sample time instead.
    uint32_t rtt = 0, rttVariance = 0;
    if (LiGetEstimatedRttInfo(&rtt, &rttVariance)) {
        out.rttAvgMs  = (int)rtt;
        out.jitterMs  = (int)rttVariance;
    }

    return out;
}

PlaytimeSessionStats FFmpegVideoDecoder::getSessionStats() const
{
    PlaytimeSessionStats out;

    const VIDEO_STATS& s = m_GlobalVideoStats;

    // renderedFps, not totalFps: what reached the screen is what you watched. addVideoStats()
    // recomputes it against the global measurement start every time a window is folded in,
    // so by here it is already the average over the whole session.
    if (s.renderedFrames > 0)
        out.fpsAvg = (float)s.renderedFps;

    // Two drop rates against two different denominators, exactly as the overlay prints them:
    // network drops are frames that never arrived, out of everything the host sent; pacer
    // drops are frames that arrived and were thrown away to hold the cadence, out of what was
    // decoded. Dividing both by the same total would misstate one of them.
    if (s.totalFrames > 0)
        out.dropsPct = (float)s.networkDroppedFrames / s.totalFrames * 100.0f;
    if (s.decodedFrames > 0)
        out.jitterDropsPct = (float)s.pacerDroppedFrames / s.decodedFrames * 100.0f;

    if (s.decodedFrames > 0)
        out.decodeMs = (float)(s.totalDecodeTimeUs / 1000.0) / s.decodedFrames;

    if (s.framesWithHostProcessingLatency > 0) {
        out.hostLatencyMs = (float)s.totalHostProcessingLatency / 10.0f
                            / s.framesWithHostProcessingLatency;
    }

    // ⚠️ Left at -1 when the host never sent one. Zero would read as "no latency at all",
    // which is a claim, where -1 is the absence of a measurement and prints as a dash.
    if (s.lastRtt > 0)
        out.rttMs = (float)s.lastRtt;

    out.bitrateMbps = (float)m_BwTracker.GetAverageMbps();

    return out;
}

