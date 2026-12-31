#include "engine/encode/export/Exporter.h"
#include "core/storage/StorageManager.h"
#include "engine/EngineTuning.h"

#include "engine/audio/AudioMixer.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/compositor/FrameCompositor.h"
#include "engine/compositor/PreviewStream.h"
#include "engine/encode/bake/BakeReader.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"
#include "engine/compositor/GpuCompositor.h"
#include "engine/gpu/device/GpuPreference.h"
#include "engine/decode/hw/HwAccel.h"
#include "core/interchange/TimelineExporter.h"
#include "core/project/Project.h"
#include "core/base/Time.h"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QSet>
#include <QtGlobal>

#ifdef Q_OS_ANDROID
#include "engine/platform/AndroidUri.h"

#include <QDir>
#include <QFileInfo>
#include <QJniEnvironment>
#include <QJniObject>
#include <QMimeDatabase>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QtCore/qcoreapplication_platform.h>

#include <atomic>
#endif

#include <climits>
#include <cmath>
#include <cstring>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavcodec/defs.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/dict.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/log.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libavutil/rational.h>
#include <libswscale/swscale.h>

#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
}

namespace {

// Matches what FrameCompositor and AudioMixer render: hidden tracks draw nothing, and an audio
// track the mixer drops (muted, or silenced by another track's solo) adds no sound.
bool outputsToExport(const drift::Track &track, bool anySolo)
{
    if (track.hidden)
        return false;
    return !(track.type == drift::TrackType::Audio && !drift::trackAudible(track, anySolo));
}

} // namespace

void resolveExportRange(const drift::Project &project, const ExportSettings &settings,
                        drift::TimeUs *startUsOut, drift::TimeUs *endUsOut, QString *errorOut)
{
    const drift::TimeUs projectDuration = project.durationUs();
    drift::TimeUs startUs = settings.startUs;
    drift::TimeUs endUs = settings.endUs;

    if (startUs == 0 && endUs == 0) {
        startUs = 0;
        endUs = projectDuration;

        bool anyVisible = false;
        bool anyHidden = false;
        drift::TimeUs visibleStart = 0;
        drift::TimeUs visibleEnd = 0;
        drift::TimeUs hiddenStart = 0;
        const bool anySolo = drift::anyTrackSoloed(project.tracks());
        for (const drift::Track &track : project.tracks()) {
            const bool trackVisible = outputsToExport(track, anySolo);
            for (const drift::Clip &clip : track.clips) {
                if (trackVisible && clip.enabled) {
                    visibleStart = anyVisible ? qMin(visibleStart, clip.timelineStart) : clip.timelineStart;
                    visibleEnd = qMax(visibleEnd, clip.timelineEnd());
                    anyVisible = true;
                } else {
                    hiddenStart = anyHidden ? qMin(hiddenStart, clip.timelineStart) : clip.timelineStart;
                    anyHidden = true;
                }
            }
        }
        if (anyVisible) {
            endUs = visibleEnd;
            startUs = (anyHidden && hiddenStart < visibleStart) ? visibleStart : 0;
        }
    } else {
        if (startUs < 0 || endUs <= startUs) {
            if (errorOut)
                *errorOut = QStringLiteral("Invalid export range");
            *startUsOut = 0;
            *endUsOut = 0;
            return;
        }
        endUs = qMin(endUs, projectDuration);
        if (endUs <= startUs) {
            if (errorOut)
                *errorOut = QStringLiteral("Export range is empty");
            *startUsOut = 0;
            *endUsOut = 0;
            return;
        }
    }

    if (endUs <= startUs) {
        if (errorOut)
            *errorOut = QStringLiteral("Timeline is empty");
        *startUsOut = 0;
        *endUsOut = 0;
        return;
    }

    *startUsOut = startUs;
    *endUsOut = endUs;
}

drift::TimeUs renderedDurationUs(const drift::Project &project, const ExportSettings &settings)
{
    drift::TimeUs startUs = 0;
    drift::TimeUs endUs = 0;
    QString error;
    resolveExportRange(project, settings, &startUs, &endUs, &error);
    return error.isEmpty() && endUs > startUs ? endUs - startUs : project.durationUs();
}

namespace {

#ifdef Q_OS_ANDROID

constexpr const char *kExportServiceClass = "org/cutwire/drift/ExportService";

std::atomic<int> g_backgroundHolds{0};
std::atomic<int> g_notifiedPercent{-1};

// Set by the notification's Cancel action, read by whatever job the outermost hold is protecting.
// Cleared when that hold is taken, so a cancel can never carry into the next job.
std::atomic<bool> g_serviceCancelRequested{false};

// The Cancel action's PendingIntent lands in ExportService.onStartCommand, which has no way back
// into the render except this. Nothing else in the tree registers a native, so the registration
// is done once, lazily, beside the first hold.
void JNICALL exportServiceCancel(JNIEnv *, jclass)
{
    g_serviceCancelRequested.store(true, std::memory_order_relaxed);
}

// False when the Java side predates the Cancel action, which is also the case where calling the
// native would throw. The service still runs; the action simply never appears, because
// startExportService only offers it when this returned true.
bool registerExportServiceNatives()
{
    static const bool registered = []() {
        const JNINativeMethod methods[] = {
            {"nativeCancelRequested", "()V", reinterpret_cast<void *>(exportServiceCancel)},
        };
        return QJniEnvironment().registerNativeMethods(kExportServiceClass, methods, 1);
    }();
    return registered;
}

void startExportService(const QString &title, bool cancellable)
{
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return;

    QJniEnvironment env;
    jclass clazz = env.findClass(kExportServiceClass);
    if (!clazz)
        return;

    // A Cancel button whose native never registered would crash on the first tap.
    cancellable = cancellable && registerExportServiceNatives();

    // Each overload arrives with a Java side; until it does, the job borrows the previous one's
    // signature — a wrong notification title or a missing Cancel button, but the process is still
    // held in the foreground. Probing is what makes the fallback work at all: QJniObject clears the
    // NoSuchMethodError itself and turns the missing method into a silent no-op, so calling and
    // checking afterwards would report success and start nothing.
    if (jmethodID cancellableForm = env.findStaticMethod(
            clazz, "start", "(Landroid/content/Context;Ljava/lang/String;Z)V")) {
        QJniObject::callStaticMethod<void>(clazz, cancellableForm, context.object(),
                                           QJniObject::fromString(title).object<jstring>(),
                                           static_cast<jboolean>(cancellable));
    } else if (jmethodID titled = env.findStaticMethod(
                   clazz, "start", "(Landroid/content/Context;Ljava/lang/String;)V")) {
        QJniObject::callStaticMethod<void>(clazz, titled, context.object(),
                                           QJniObject::fromString(title).object<jstring>());
    } else {
        QJniObject::callStaticMethod<void>(clazz, "start", "(Landroid/content/Context;)V",
                                           context.object());
    }
    env.checkAndClearExceptions();
}

void stopExportService()
{
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return;
    QJniObject::callStaticMethod<void>(kExportServiceClass, "stop", "(Landroid/content/Context;)V",
                                       context.object());
    // A job that cannot raise its notification still has to run: the JNI failure is the service
    // being unavailable, not the render being wrong.
    QJniEnvironment().checkAndClearExceptions();
}

#endif

enum class RateMode { Crf, Bitrate, Lossless };

enum class HwBackend { None, Nvenc, Qsv, Amf, Vaapi, VideoToolbox, MediaCodec };

struct VideoCodecDef {
    const char *id;
    const char *label;
    // Preferred encoder names, tried in order (nullptr-terminated).
    const char *const *encoderNames;
    AVPixelFormat pixFmt;
    RateMode rateMode;
    bool supportsPreset;
    const char *const *presets; // nullptr-terminated; nullptr if none
    const char *defaultPreset;
    int defaultCrf;
    // "mp4" | "webm" | "mkv" preferred when paired with a friendly audio codec.
    const char *preferredContainer;
    HwBackend hw = HwBackend::None;
    bool hasAlpha = false;
};

struct AudioCodecDef {
    const char *id;
    const char *label;
    const char *const *encoderNames;
    bool lossless;
    // "mp4" | "webm" | "mkv" | "any"
    const char *containerFamily;
};

const char *const kLibx264[] = {"libx264", "h264", nullptr};
const char *const kLibx265[] = {"libx265", "hevc", nullptr};
const char *const kLibSvtAv1[] = {"libsvtav1", nullptr};
const char *const kFfv1[] = {"ffv1", nullptr};
const char *const kMpeg4[] = {"mpeg4", nullptr};
const char *const kMpeg2[] = {"mpeg2video", nullptr};
const char *const kLibvpx[] = {"libvpx", nullptr};
const char *const kLibvpxVp9[] = {"libvpx-vp9", nullptr};
const char *const kDnxhd[] = {"dnxhd", nullptr};
const char *const kProres[] = {"prores_ks", "prores", nullptr};
const char *const kLibtheora[] = {"libtheora", nullptr};

const char *const kH264Nvenc[] = {"h264_nvenc", nullptr};
const char *const kHevcNvenc[] = {"hevc_nvenc", nullptr};
const char *const kAv1Nvenc[] = {"av1_nvenc", nullptr};
const char *const kH264Qsv[] = {"h264_qsv", nullptr};
const char *const kHevcQsv[] = {"hevc_qsv", nullptr};
const char *const kAv1Qsv[] = {"av1_qsv", nullptr};
const char *const kH264Amf[] = {"h264_amf", nullptr};
const char *const kHevcAmf[] = {"hevc_amf", nullptr};
const char *const kAv1Amf[] = {"av1_amf", nullptr};
const char *const kH264Vaapi[] = {"h264_vaapi", nullptr};
const char *const kHevcVaapi[] = {"hevc_vaapi", nullptr};
const char *const kAv1Vaapi[] = {"av1_vaapi", nullptr};
const char *const kH264Vt[] = {"h264_videotoolbox", nullptr};
const char *const kHevcVt[] = {"hevc_videotoolbox", nullptr};
const char *const kH264MediaCodec[] = {"h264_mediacodec", nullptr};
const char *const kHevcMediaCodec[] = {"hevc_mediacodec", nullptr};

const char *const kX264Presets[] = {"ultrafast", "superfast", "veryfast", "faster", "fast",
                                    "medium",    "slow",      "slower",   "veryslow", nullptr};
const char *const kSvtPresets[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", nullptr};
const char *const kVp9CpuUsed[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", nullptr};
const char *const kNvencPresets[] = {"p1", "p2", "p3", "p4", "p5", "p6", "p7", nullptr};
const char *const kQsvPresets[] = {"veryfast", "faster", "fast", "medium", "slow", "slower", "veryslow", nullptr};
const char *const kAmfQuality[] = {"speed", "balanced", "quality", nullptr};

const VideoCodecDef kVideoCodecs[] = {
    {"av1_svt", "AV1 (SVT)", kLibSvtAv1, AV_PIX_FMT_YUV420P, RateMode::Crf, true, kSvtPresets, "6", 35, "mp4"},
    {"av1_nvenc", "AV1 (NVIDIA)", kAv1Nvenc, AV_PIX_FMT_NV12, RateMode::Crf, true, kNvencPresets, "p4", 30, "mp4",
     HwBackend::Nvenc},
    {"av1_qsv", "AV1 (Intel)", kAv1Qsv, AV_PIX_FMT_NV12, RateMode::Crf, true, kQsvPresets, "medium", 30, "mp4",
     HwBackend::Qsv},
    {"av1_amf", "AV1 (AMD)", kAv1Amf, AV_PIX_FMT_NV12, RateMode::Crf, true, kAmfQuality, "balanced", 30, "mp4",
     HwBackend::Amf},
    {"av1_vaapi", "AV1 (VAAPI)", kAv1Vaapi, AV_PIX_FMT_NV12, RateMode::Crf, false, nullptr, nullptr, 30, "mp4",
     HwBackend::Vaapi},
    {"av1_svt_10", "AV1 10-bit (SVT)", kLibSvtAv1, AV_PIX_FMT_YUV420P10LE, RateMode::Crf, true, kSvtPresets, "6", 35,
     "mkv"},
    {"ffv1", "FFV1", kFfv1, AV_PIX_FMT_YUV444P, RateMode::Lossless, false, nullptr, nullptr, 0, "mkv"},
    {"h264", "H.264 (x264)", kLibx264, AV_PIX_FMT_YUV420P, RateMode::Crf, true, kX264Presets, "medium", 18, "mp4"},
    {"h264_nvenc", "H.264 (NVIDIA)", kH264Nvenc, AV_PIX_FMT_NV12, RateMode::Crf, true, kNvencPresets, "p4", 23, "mp4",
     HwBackend::Nvenc},
    {"h264_qsv", "H.264 (Intel)", kH264Qsv, AV_PIX_FMT_NV12, RateMode::Crf, true, kQsvPresets, "medium", 23, "mp4",
     HwBackend::Qsv},
    {"h264_amf", "H.264 (AMD)", kH264Amf, AV_PIX_FMT_NV12, RateMode::Crf, true, kAmfQuality, "balanced", 23, "mp4",
     HwBackend::Amf},
    {"h264_vaapi", "H.264 (VAAPI)", kH264Vaapi, AV_PIX_FMT_NV12, RateMode::Crf, false, nullptr, nullptr, 23, "mp4",
     HwBackend::Vaapi},
    {"h264_videotoolbox", "H.264 (VideoToolbox)", kH264Vt, AV_PIX_FMT_NV12, RateMode::Crf, false, nullptr, nullptr, 23,
     "mp4", HwBackend::VideoToolbox},
    // Bitrate and not Crf: MediaCodec targets a bitrate, and its constant-quality mode is API 30+
    // and refused outright by a large share of shipping devices. "Hardware" and not a vendor name
    // because the encoder is whatever block the SoC ships and MediaCodec never says which.
    {"h264_mediacodec", "H.264 (Hardware)", kH264MediaCodec, AV_PIX_FMT_NV12, RateMode::Bitrate, false, nullptr,
     nullptr, 0, "mp4", HwBackend::MediaCodec},
    {"h264_10", "H.264 10-bit (x264)", kLibx264, AV_PIX_FMT_YUV420P10LE, RateMode::Crf, true, kX264Presets, "medium",
     18, "mkv"},
    {"h265", "H.265 (x265)", kLibx265, AV_PIX_FMT_YUV420P, RateMode::Crf, true, kX264Presets, "medium", 28, "mp4"},
    {"h265_nvenc", "H.265 (NVIDIA)", kHevcNvenc, AV_PIX_FMT_NV12, RateMode::Crf, true, kNvencPresets, "p4", 28, "mp4",
     HwBackend::Nvenc},
    {"h265_qsv", "H.265 (Intel)", kHevcQsv, AV_PIX_FMT_NV12, RateMode::Crf, true, kQsvPresets, "medium", 28, "mp4",
     HwBackend::Qsv},
    {"h265_amf", "H.265 (AMD)", kHevcAmf, AV_PIX_FMT_NV12, RateMode::Crf, true, kAmfQuality, "balanced", 28, "mp4",
     HwBackend::Amf},
    {"h265_vaapi", "H.265 (VAAPI)", kHevcVaapi, AV_PIX_FMT_NV12, RateMode::Crf, false, nullptr, nullptr, 28, "mp4",
     HwBackend::Vaapi},
    {"h265_videotoolbox", "H.265 (VideoToolbox)", kHevcVt, AV_PIX_FMT_NV12, RateMode::Crf, false, nullptr, nullptr, 28,
     "mp4", HwBackend::VideoToolbox},
    {"h265_mediacodec", "H.265 (Hardware)", kHevcMediaCodec, AV_PIX_FMT_NV12, RateMode::Bitrate, false, nullptr,
     nullptr, 0, "mp4", HwBackend::MediaCodec},
    {"h265_10", "H.265 10-bit (x265)", kLibx265, AV_PIX_FMT_YUV420P10LE, RateMode::Crf, true, kX264Presets, "medium",
     28, "mkv"},
    {"h265_12", "H.265 12-bit (x265)", kLibx265, AV_PIX_FMT_YUV420P12LE, RateMode::Crf, true, kX264Presets, "medium",
     28, "mkv"},
    {"mpeg4", "MPEG-4", kMpeg4, AV_PIX_FMT_YUV420P, RateMode::Bitrate, false, nullptr, nullptr, 0, "mp4"},
    {"mpeg2", "MPEG-2", kMpeg2, AV_PIX_FMT_YUV420P, RateMode::Bitrate, false, nullptr, nullptr, 0, "mkv"},
    {"vp8", "VP8", kLibvpx, AV_PIX_FMT_YUV420P, RateMode::Crf, true, kVp9CpuUsed, "4", 10, "webm"},
    {"vp9", "VP9", kLibvpxVp9, AV_PIX_FMT_YUV420P, RateMode::Crf, true, kVp9CpuUsed, "4", 32, "webm"},
    {"vp9_alpha", "VP9 (alpha)", kLibvpxVp9, AV_PIX_FMT_YUVA420P, RateMode::Crf, true, kVp9CpuUsed, "4", 32,
     "webm", HwBackend::None, true},
    {"vp9_10", "VP9 10-bit", kLibvpxVp9, AV_PIX_FMT_YUV420P10LE, RateMode::Crf, true, kVp9CpuUsed, "4", 32, "webm"},
    {"dnxhr", "DNxHR", kDnxhd, AV_PIX_FMT_YUV422P, RateMode::Bitrate, false, nullptr, nullptr, 0, "mkv"},
    {"dnxhr_10", "DNxHR 10-bit", kDnxhd, AV_PIX_FMT_YUV422P10LE, RateMode::Bitrate, false, nullptr, nullptr, 0,
     "mkv"},
    {"prores", "ProRes", kProres, AV_PIX_FMT_YUV422P10LE, RateMode::Lossless, false, nullptr, nullptr, 0, "mkv"},
    {"prores_4444", "ProRes 4444", kProres, AV_PIX_FMT_YUVA444P10LE, RateMode::Lossless, false, nullptr, nullptr,
     0, "mov", HwBackend::None, true},
    {"theora", "Theora", kLibtheora, AV_PIX_FMT_YUV420P, RateMode::Bitrate, false, nullptr, nullptr, 0, "mkv"},
};

const char *const kAacEnc[] = {"aac", nullptr};
const char *const kOpusEnc[] = {"libopus", "opus", nullptr};
const char *const kMp3Enc[] = {"libmp3lame", "mp3", nullptr};
const char *const kAc3Enc[] = {"ac3", nullptr};
const char *const kFlacEnc[] = {"flac", nullptr};

const AudioCodecDef kAudioCodecs[] = {
    {"aac", "AAC", kAacEnc, false, "mp4"},
    {"opus", "Opus", kOpusEnc, false, "webm"},
    {"mp3", "MP3", kMp3Enc, false, "mp4"},
    {"ac3", "AC3", kAc3Enc, false, "mp4"},
    {"flac", "FLAC", kFlacEnc, true, "mkv"},
};

const AVCodec *findEncoder(const char *const *names)
{
    for (int i = 0; names && names[i]; ++i) {
        if (const AVCodec *c = avcodec_find_encoder_by_name(names[i]))
            return c;
    }
    return nullptr;
}

AVHWDeviceType hwDeviceType(HwBackend hw)
{
    switch (hw) {
    case HwBackend::Nvenc:
        return AV_HWDEVICE_TYPE_CUDA;
    case HwBackend::Qsv:
        return AV_HWDEVICE_TYPE_QSV;
    case HwBackend::Amf:
        return AV_HWDEVICE_TYPE_D3D11VA;
    case HwBackend::Vaapi:
        return AV_HWDEVICE_TYPE_VAAPI;
    case HwBackend::VideoToolbox:
        return AV_HWDEVICE_TYPE_VIDEOTOOLBOX;
    // FFmpeg's MediaCodec device type wraps a decode Surface; mediacodecenc neither needs nor
    // accepts one, and asking for it would fail the device probe below for no reason.
    case HwBackend::MediaCodec:
    case HwBackend::None:
        break;
    }
    return AV_HWDEVICE_TYPE_NONE;
}

// Which device to hand av_hwdevice_ctx_create for an *encoder*. Empty means FFmpeg's default.
//
// AMF is the case that needs this. It maps to a D3D11VA device, and D3D11VA opens on any
// vendor's adapter quite happily — but the AMF runtime inspects the adapter behind the device
// and refuses to initialise on anyone else's, so avcodec_open2 fails with nothing more useful
// than "cannot open". On a hybrid laptop the default is DXGI adapter 0, which with the discrete
// GPU preferred is the NVIDIA card, and "H.264 (AMD)" then fails on a machine that has a
// perfectly good AMD encoder. Name the AMD adapter instead.
//
// NVENC needs nothing: CUDA enumerates NVIDIA GPUs through the NVIDIA driver rather than DXGI,
// so adapter order does not reach it. QSV's device string is a child-device spec, not a DXGI
// index, so it is left alone too.
QByteArray encoderDeviceString(HwBackend hw)
{
#if defined(Q_OS_WIN)
    if (hw == HwBackend::Amf) {
        constexpr quint16 kPciVendorAmd = 0x1002;
        const int index = drift::gpu::adapterIndexForVendorId(kPciVendorAmd);
        if (index >= 0)
            return QByteArray::number(index);
    }
#else
    Q_UNUSED(hw);
#endif
    return {};
}

bool hwBackendOnThisOs(HwBackend hw)
{
    if (hw == HwBackend::None)
        return true;
#if defined(Q_OS_MACOS)
    return hw == HwBackend::VideoToolbox;
#elif defined(Q_OS_WIN)
    return hw == HwBackend::Nvenc || hw == HwBackend::Qsv || hw == HwBackend::Amf;
#elif defined(Q_OS_ANDROID)
    // Android is a Linux build, so without this arm it would advertise the desktop GPU backends —
    // none of which the Android FFmpeg is even configured with.
    return hw == HwBackend::MediaCodec;
#else
    return hw == HwBackend::Nvenc || hw == HwBackend::Qsv || hw == HwBackend::Vaapi;
#endif
}

const char *hwVendorName(HwBackend hw)
{
    switch (hw) {
    case HwBackend::Nvenc:
        return "NVIDIA";
    case HwBackend::Qsv:
        return "Intel";
    case HwBackend::Amf:
        return "AMD";
    case HwBackend::Vaapi:
        return "VAAPI";
    case HwBackend::VideoToolbox:
        return "VideoToolbox";
    case HwBackend::MediaCodec:
        return "MediaCodec";
    case HwBackend::None:
        break;
    }
    return "";
}

const char *hwCodecFamilyName(const char *id)
{
    if (std::strncmp(id, "h265", 4) == 0)
        return "H.265";
    if (std::strncmp(id, "av1", 3) == 0)
        return "AV1";
    return "H.264";
}

QString hwEncoderLabel(const VideoCodecDef &def)
{
    return QStringLiteral("%1 %2").arg(QLatin1String(hwVendorName(def.hw)),
                                       QLatin1String(hwCodecFamilyName(def.id)));
}

bool isHardwarePixelFormat(AVPixelFormat fmt)
{
    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(fmt);
    return desc && (desc->flags & AV_PIX_FMT_FLAG_HWACCEL);
}

AVPixelFormat pickEncodePixFmt(const AVCodec *codec, HwBackend hw, AVPixelFormat softwarePixFmt)
{
    if (hw == HwBackend::None || !codec)
        return softwarePixFmt;

    const void *configs = nullptr;
    if (avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_PIX_FORMAT, 0, &configs, nullptr) >= 0
        && configs) {
        const auto *fmts = static_cast<const AVPixelFormat *>(configs);
        for (const AVPixelFormat *p = fmts; *p != AV_PIX_FMT_NONE; ++p) {
            if (*p == softwarePixFmt)
                return softwarePixFmt;
        }
    }

    const AVHWDeviceType type = hwDeviceType(hw);
    for (int i = 0;; ++i) {
        const AVCodecHWConfig *config = avcodec_get_hw_config(codec, i);
        if (!config)
            break;
        if ((config->methods
             & (AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX | AV_CODEC_HW_CONFIG_METHOD_HW_FRAMES_CTX))
            && config->device_type == type && config->pix_fmt != AV_PIX_FMT_NONE)
            return config->pix_fmt;
    }
    return softwarePixFmt;
}

[[nodiscard]] Expected<> setupHwFrames(AVCodecContext *vctx, AVBufferRef *deviceCtx, AVPixelFormat hwPixFmt,
                                       int w, int h)
{
    AVBufferRef *framesRef = av_hwframe_ctx_alloc(deviceCtx);
    if (!framesRef)
        return std::unexpected(QStringLiteral("Could not allocate hardware frames"));
    auto *frames = reinterpret_cast<AVHWFramesContext *>(framesRef->data);
    frames->format = hwPixFmt;
    frames->sw_format = AV_PIX_FMT_NV12;
    frames->width = w;
    frames->height = h;
    if (hwPixFmt == AV_PIX_FMT_VAAPI || hwPixFmt == AV_PIX_FMT_QSV)
        frames->initial_pool_size = 20;
    if (av_hwframe_ctx_init(framesRef) < 0) {
        av_buffer_unref(&framesRef);
        return std::unexpected(QStringLiteral("Could not initialize hardware frames"));
    }
    vctx->hw_frames_ctx = framesRef;
    return {};
}

const VideoCodecDef *findVideoDef(const QString &id)
{
    for (const VideoCodecDef &def : kVideoCodecs) {
        if (id == QLatin1String(def.id))
            return &def;
    }
    return nullptr;
}

const AudioCodecDef *findAudioDef(const QString &id)
{
    for (const AudioCodecDef &def : kAudioCodecs) {
        if (id == QLatin1String(def.id))
            return &def;
    }
    return nullptr;
}

QStringList presetsToList(const char *const *presets)
{
    QStringList out;
    for (int i = 0; presets && presets[i]; ++i)
        out.append(QString::fromUtf8(presets[i]));
    return out;
}

// A CUDA device opening says nothing about NVENC: the driver can be older than the NVENC API FFmpeg
// was compiled against, and not every GPU encodes every codec. Only opening the encoder tells.
bool nvencEncoderOpens(const AVCodec *encoder)
{
    static const QSet<QByteArray> usable = [] {
        QSet<QByteArray> names;
        AVBufferRef *rawDevice = nullptr;
        if (av_hwdevice_ctx_create(&rawDevice, AV_HWDEVICE_TYPE_CUDA, nullptr, nullptr, 0) < 0)
            return names;
        const drift::AvBufferRefPtr device(rawDevice);
        for (const char *const *candidates : {kH264Nvenc, kHevcNvenc, kAv1Nvenc}) {
            const AVCodec *codec = findEncoder(candidates);
            if (!codec)
                continue;
            const drift::AvCodecContextPtr ctx(avcodec_alloc_context3(codec));
            if (!ctx)
                continue;
            ctx->width = 640;
            ctx->height = 360;
            ctx->pix_fmt = AV_PIX_FMT_NV12;
            ctx->time_base = AVRational{1, 30};
            ctx->hw_device_ctx = av_buffer_ref(device.get());
            const int rc = avcodec_open2(ctx.get(), codec, nullptr);
            // Out of memory is what the driver reports when other programs hold all the encode
            // sessions, which does not make the encoder unusable for good.
            if (rc >= 0 || rc == AVERROR(ENOMEM))
                names.insert(QByteArray(codec->name));
        }
        return names;
    }();
    return usable.contains(QByteArray(encoder->name));
}

// A VideoToolbox device opens on a Mac with no hardware encoder at all (a virtual machine), and not
// every Mac encodes HEVC. Only opening the encoder tells.
bool videoToolboxEncoderOpens(const AVCodec *encoder)
{
    static const QSet<QByteArray> usable = [] {
        QSet<QByteArray> names;
        for (const char *const *candidates : {kH264Vt, kHevcVt}) {
            const AVCodec *codec = findEncoder(candidates);
            if (!codec)
                continue;
            const drift::AvCodecContextPtr ctx(avcodec_alloc_context3(codec));
            if (!ctx)
                continue;
            ctx->width = 640;
            ctx->height = 360;
            ctx->pix_fmt = AV_PIX_FMT_NV12;
            ctx->time_base = AVRational{1, 30};
            if (avcodec_open2(ctx.get(), codec, nullptr) >= 0)
                names.insert(QByteArray(codec->name));
        }
        return names;
    }();
    return usable.contains(QByteArray(encoder->name));
}

QVariantMap videoDefToMap(const VideoCodecDef &def)
{
    const AVCodec *enc = findEncoder(def.encoderNames);
    bool available = enc != nullptr;
    if (def.hw != HwBackend::None) {
        available = available && hwBackendOnThisOs(def.hw);
        // MediaCodec has no AVHWDevice to probe — the encoder existing in the build is the whole
        // answer, and deviceAvailable(NONE) is false, which would hide the row outright.
        const AVHWDeviceType type = hwDeviceType(def.hw);
        if (type != AV_HWDEVICE_TYPE_NONE) {
            // Probe the same device the export will open, not the decode default. An AMD row on
            // a machine with no AMD adapter now says so here instead of at avcodec_open2, an
            // hour into someone's render.
            const QByteArray device = encoderDeviceString(def.hw);
#if defined(Q_OS_WIN)
            // An empty string here means no adapter of that vendor is installed at all, and
            // D3D11VA would happily open on someone else's and let AMF fail later.
            if (def.hw == HwBackend::Amf && device.isEmpty())
                available = false;
#endif
            available = available && drift::hwaccel::deviceAvailable(type, device);
            if (def.hw == HwBackend::Nvenc)
                available = available && nvencEncoderOpens(enc);
            if (def.hw == HwBackend::VideoToolbox)
                available = available && videoToolboxEncoderOpens(enc);
        }
    }

    QVariantMap m;
    m.insert(QStringLiteral("id"), QString::fromUtf8(def.id));
    m.insert(QStringLiteral("label"), QString::fromUtf8(def.label));
    m.insert(QStringLiteral("available"), available);
    m.insert(QStringLiteral("hardware"), def.hw != HwBackend::None);
    m.insert(QStringLiteral("encoderName"), enc ? QString::fromUtf8(enc->name) : QString());
    m.insert(QStringLiteral("supportsCrf"), def.rateMode == RateMode::Crf);
    m.insert(QStringLiteral("supportsBitrate"), def.rateMode != RateMode::Lossless);
    m.insert(QStringLiteral("lossless"), def.rateMode == RateMode::Lossless);
    m.insert(QStringLiteral("supportsPreset"), def.supportsPreset);
    m.insert(QStringLiteral("presets"), presetsToList(def.presets));
    m.insert(QStringLiteral("defaultPreset"),
             def.defaultPreset ? QString::fromUtf8(def.defaultPreset) : QString());
    m.insert(QStringLiteral("defaultCrf"), def.defaultCrf);
    m.insert(QStringLiteral("container"), QString::fromUtf8(def.preferredContainer));
    m.insert(QStringLiteral("hasAlpha"), def.hasAlpha);
    return m;
}

QVariantMap audioDefToMap(const AudioCodecDef &def)
{
    const AVCodec *enc = findEncoder(def.encoderNames);
    QVariantMap m;
    m.insert(QStringLiteral("id"), QString::fromUtf8(def.id));
    m.insert(QStringLiteral("label"), QString::fromUtf8(def.label));
    m.insert(QStringLiteral("available"), enc != nullptr);
    m.insert(QStringLiteral("lossless"), def.lossless);
    m.insert(QStringLiteral("container"), QString::fromUtf8(def.containerFamily));
    return m;
}

void evenDims(int &w, int &h)
{
    w &= ~1;
    h &= ~1;
    w = qMax(2, w);
    h = qMax(2, h);
}

void scaleSize(int projW, int projH, int targetH, int &outW, int &outH)
{
    outH = targetH > 0 ? targetH : projH;
    outW = static_cast<int>(std::llround(static_cast<double>(projW) * outH / projH));
    evenDims(outW, outH);
}

void fillLimitedBlackNv12(uint8_t *y, int yStride, uint8_t *uv, int uvStride, int w, int h)
{
    for (int row = 0; row < h; ++row)
        memset(y + row * yStride, 16, size_t(w));
    for (int row = 0; row < h / 2; ++row)
        memset(uv + row * uvStride, 128, size_t(w));
}

void fillLimitedBlackFrame(AVFrame *frame)
{
    if (!frame || !frame->data[0])
        return;
    if (frame->format == AV_PIX_FMT_NV12 && frame->data[1]) {
        fillLimitedBlackNv12(frame->data[0], frame->linesize[0], frame->data[1], frame->linesize[1],
                             frame->width, frame->height);
        return;
    }
    if (frame->format == AV_PIX_FMT_YUV420P && frame->data[1] && frame->data[2]) {
        for (int row = 0; row < frame->height; ++row)
            memset(frame->data[0] + row * frame->linesize[0], 16, size_t(frame->width));
        for (int row = 0; row < frame->height / 2; ++row) {
            memset(frame->data[1] + row * frame->linesize[1], 128, size_t(frame->width / 2));
            memset(frame->data[2] + row * frame->linesize[2], 128, size_t(frame->width / 2));
        }
    }
}

// Clear every plane, including alpha, so a missing composite does not become opaque black
// in a yuva export.
void fillTransparentFrame(AVFrame *frame)
{
    if (!frame || !frame->data[0])
        return;
    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(frame->format));
    if (!desc)
        return;
    const int planes = av_pix_fmt_count_planes(static_cast<AVPixelFormat>(frame->format));
    for (int p = 0; p < planes; ++p) {
        if (!frame->data[p] || frame->linesize[p] <= 0)
            continue;
        const int shift = (p == 1 || p == 2) ? desc->log2_chroma_h : 0;
        const int rows = (frame->height + ((1 << shift) - 1)) >> shift;
        const int bytes = qAbs(frame->linesize[p]);
        for (int row = 0; row < rows; ++row)
            memset(frame->data[p] + row * frame->linesize[p], 0, size_t(bytes));
    }
}

void nv12ToYuv420p(const uint8_t *y, int yStride, const uint8_t *uv, int uvStride, AVFrame *dst)
{
    const int w = dst->width;
    const int h = dst->height;
    for (int row = 0; row < h; ++row)
        memcpy(dst->data[0] + row * dst->linesize[0], y + row * yStride, size_t(w));
    for (int row = 0; row < h / 2; ++row) {
        const uint8_t *src = uv + row * uvStride;
        uint8_t *u = dst->data[1] + row * dst->linesize[1];
        uint8_t *v = dst->data[2] + row * dst->linesize[2];
        for (int x = 0; x < w / 2; ++x) {
            u[x] = src[2 * x];
            v[x] = src[2 * x + 1];
        }
    }
}

// FFmpeg's own reason ("No space left on device", "Permission denied", …) — a bare "could not
// write" sends people hunting for the wrong cause.
QString avErrorText(int rc)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(rc, buf, sizeof(buf));
    return QString::fromLocal8Bit(buf);
}

// Sends a frame (or nullptr to flush) to the encoder and interleaves the packets.
[[nodiscard]] Expected<> encodeWriteFrame(AVFormatContext *fmt, AVCodecContext *codec, AVStream *stream,
                                          AVFrame *frame, AVPacket *pkt,
                                          const ExportSettings::PacketSink *sink = nullptr)
{
    int rc = avcodec_send_frame(codec, frame);
    if (rc < 0)
        return std::unexpected(QStringLiteral("Encoder rejected a frame"));

    while (rc >= 0) {
        rc = avcodec_receive_packet(codec, pkt);
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF)
            break;
        if (rc < 0)
            return std::unexpected(QStringLiteral("Failed to read an encoded packet"));
        // Most video encoders leave duration at 0. The muxer then takes the stream as ending at the
        // last packet's pts, so the video track came out one frame shorter than the audio and the
        // container even with every frame present. The video time_base is 1/fps, so a frame is one
        // tick; av_packet_rescale_ts below carries it into stream time.
        if (pkt->duration == 0 && codec->codec_type == AVMEDIA_TYPE_VIDEO)
            pkt->duration = 1;
        if (sink) {
            const bool keep = sink->onPacket && sink->onPacket(pkt);
            av_packet_unref(pkt);
            if (!keep)
                return std::unexpected(QStringLiteral("Export cancelled"));
            continue;
        }
        av_packet_rescale_ts(pkt, codec->time_base, stream->time_base);
        pkt->stream_index = stream->index;
        rc = av_interleaved_write_frame(fmt, pkt);
        av_packet_unref(pkt);
        if (rc < 0)
            return std::unexpected(QStringLiteral("Could not write to the output file: %1").arg(avErrorText(rc)));
    }
    return {};
}

AVSampleFormat pickSampleFmt(const AVCodec *codec)
{
    const void *configs = nullptr;
    if (!codec
        || avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_SAMPLE_FORMAT, 0, &configs,
                                        nullptr)
            < 0
        || !configs)
        return AV_SAMPLE_FMT_FLTP;

    const auto *fmts = static_cast<const AVSampleFormat *>(configs);
    // Prefer planar float, then planar s16, then first listed.
    for (const AVSampleFormat *p = fmts; *p != AV_SAMPLE_FMT_NONE; ++p) {
        if (*p == AV_SAMPLE_FMT_FLTP)
            return *p;
    }
    for (const AVSampleFormat *p = fmts; *p != AV_SAMPLE_FMT_NONE; ++p) {
        if (*p == AV_SAMPLE_FMT_S16P)
            return *p;
    }
    return fmts[0];
}

void fillAudioFrame(AVFrame *frame, AVSampleFormat fmt, const float *interleaved, int samples)
{
    if (fmt == AV_SAMPLE_FMT_FLTP) {
        auto *left = reinterpret_cast<float *>(frame->data[0]);
        auto *right = reinterpret_cast<float *>(frame->data[1]);
        for (int i = 0; i < samples; ++i) {
            left[i] = interleaved[i * 2];
            right[i] = interleaved[i * 2 + 1];
        }
        return;
    }
    if (fmt == AV_SAMPLE_FMT_FLT) {
        auto *dst = reinterpret_cast<float *>(frame->data[0]);
        std::memcpy(dst, interleaved, static_cast<size_t>(samples) * 2 * sizeof(float));
        return;
    }
    if (fmt == AV_SAMPLE_FMT_S16P) {
        auto *left = reinterpret_cast<int16_t *>(frame->data[0]);
        auto *right = reinterpret_cast<int16_t *>(frame->data[1]);
        for (int i = 0; i < samples; ++i) {
            left[i] = static_cast<int16_t>(qBound(-1.0f, interleaved[i * 2], 1.0f) * 32767.0f);
            right[i] = static_cast<int16_t>(qBound(-1.0f, interleaved[i * 2 + 1], 1.0f) * 32767.0f);
        }
        return;
    }
    if (fmt == AV_SAMPLE_FMT_S16) {
        auto *dst = reinterpret_cast<int16_t *>(frame->data[0]);
        for (int i = 0; i < samples * 2; ++i)
            dst[i] = static_cast<int16_t>(qBound(-1.0f, interleaved[i], 1.0f) * 32767.0f);
        return;
    }
    // Fallback: treat as planar float.
    auto *left = reinterpret_cast<float *>(frame->data[0]);
    auto *right = reinterpret_cast<float *>(frame->data[1]);
    for (int i = 0; i < samples; ++i) {
        left[i] = interleaved[i * 2];
        right[i] = interleaved[i * 2 + 1];
    }
}

void applyHwRateControl(AVCodecContext *vctx, const VideoCodecDef &def, const ExportSettings &settings)
{
    const bool useCrf = settings.rateControl == QLatin1String("crf") && def.rateMode == RateMode::Crf;
    const int crf = settings.crf;
    AVCodecContext *const ctx = vctx;
    void *const priv = ctx->priv_data;

    if (useCrf) {
        ctx->bit_rate = 0;
        switch (def.hw) {
        case HwBackend::Nvenc:
            av_opt_set(priv, "rc", "vbr", 0);
            av_opt_set_int(priv, "cq", crf, 0);
            break;
        case HwBackend::Qsv:
            ctx->global_quality = crf;
            break;
        case HwBackend::Amf:
            av_opt_set(priv, "rc", "cqp", 0);
            av_opt_set_int(priv, "qp_i", crf, 0);
            av_opt_set_int(priv, "qp_p", crf, 0);
            av_opt_set_int(priv, "qp_b", crf, 0);
            break;
        case HwBackend::Vaapi:
            av_opt_set(priv, "rc_mode", "CQP", 0);
            av_opt_set_int(priv, "qp", crf, 0);
            ctx->global_quality = crf;
            break;
        case HwBackend::VideoToolbox:
            ctx->flags |= AV_CODEC_FLAG_QSCALE;
#ifndef FF_QP2LAMBDA
            ctx->global_quality = crf * 118;
#else
            ctx->global_quality = crf * FF_QP2LAMBDA;
#endif
            break;
        // Unreachable: both MediaCodec rows are RateMode::Bitrate, so useCrf is never true.
        case HwBackend::MediaCodec:
        case HwBackend::None:
            break;
        }
        return;
    }

    ctx->bit_rate = static_cast<int64_t>(qMax(100, settings.videoBitrateKbps)) * 1000;
    switch (def.hw) {
    case HwBackend::Nvenc:
        av_opt_set(priv, "rc", "vbr", 0);
        break;
    case HwBackend::Amf:
        av_opt_set(priv, "rc", "vbr_peak", 0);
        break;
    case HwBackend::Vaapi:
        av_opt_set(priv, "rc_mode", "VBR", 0);
        break;
    case HwBackend::MediaCodec:
        // Left unset, mediacodecenc passes no bitrate-mode at all and the answer is whatever the
        // SoC's encoder defaults to. Naming it makes the same timeline encode the same way on
        // every device. (pts_as_dts needs no setting: it turns itself on for max_b_frames <= 0,
        // which is how the encoder is configured.)
        av_opt_set(priv, "bitrate_mode", "vbr", 0);
        break;
    case HwBackend::Qsv:
    case HwBackend::VideoToolbox:
    case HwBackend::None:
        break;
    }
}

void applyVideoRateControl(AVCodecContext *vctx, const VideoCodecDef &def, const ExportSettings &settings)
{
    if (def.rateMode == RateMode::Lossless)
        return;
    if (def.hw != HwBackend::None) {
        applyHwRateControl(vctx, def, settings);
        return;
    }

    const QString id = QString::fromUtf8(def.id);
    const bool useCrf = settings.rateControl == QLatin1String("crf") && def.rateMode == RateMode::Crf;
    const bool useBitrate =
        settings.rateControl == QLatin1String("bitrate") && def.rateMode != RateMode::Lossless;

    if (useCrf) {
        // x264 High profile cannot encode lossless (CRF 0). The export dialog
        // used to allow RF 0 and saved it, causing avcodec_open2 to fail on
        // subsequent launches. RF 1 is the highest compatible quality here.
        const int crf = id == QLatin1String("h264") ? qBound(1, settings.crf, 51)
                                                    : settings.crf;
        if (id.startsWith(QLatin1String("av1"))) {
            vctx->bit_rate = 0;
            av_opt_set_int(vctx->priv_data, "crf", crf, 0);
        } else if (id.startsWith(QLatin1String("vp8")) || id.startsWith(QLatin1String("vp9"))) {
            vctx->bit_rate = 0;
            av_opt_set_int(vctx->priv_data, "crf", crf, 0);
            av_opt_set_int(vctx->priv_data, "b", 0, 0);
        } else {
            vctx->bit_rate = 0;
            av_opt_set(vctx->priv_data, "crf", QByteArray::number(crf).constData(), 0);
        }
        return;
    }

    if (useBitrate || def.rateMode == RateMode::Bitrate) {
        vctx->bit_rate = static_cast<int64_t>(qMax(100, settings.videoBitrateKbps)) * 1000;
    }
}

void applyVideoPreset(AVCodecContext *vctx, const VideoCodecDef &def, const ExportSettings &settings)
{
    if (def.hw == HwBackend::VideoToolbox && vctx->priv_data)
        av_opt_set_int(vctx->priv_data, "allow_sw", 0, 0);

    const QString id = QString::fromUtf8(def.id);
    if (id == QLatin1String("prores_4444") && vctx->priv_data) {
        av_opt_set(vctx->priv_data, "profile", "4444", 0);
        vctx->profile = AV_PROFILE_PRORES_4444;
    }

    if (!def.supportsPreset || !vctx->priv_data)
        return;
    QByteArray preset = settings.videoPreset.toUtf8();
    if (preset.isEmpty() && def.defaultPreset)
        preset = def.defaultPreset;
    // The export dialog remembers the previous codec's preset. If a project
    // switches encoders (or loads older preferences), a preset such as NVENC's
    // "p4" must never be handed to x264, which refuses to initialize with it.
    if (def.presets) {
        bool supported = false;
        for (const char *const *p = def.presets; *p; ++p) {
            if (preset == *p) {
                supported = true;
                break;
            }
        }
        if (!supported && def.defaultPreset)
            preset = def.defaultPreset;
    }

    if (def.hw == HwBackend::Amf) {
        av_opt_set(vctx->priv_data, "quality", preset.constData(), 0);
        return;
    }
    if (def.hw == HwBackend::Nvenc || def.hw == HwBackend::Qsv) {
        av_opt_set(vctx->priv_data, "preset", preset.constData(), 0);
        return;
    }
    if (def.hw != HwBackend::None)
        return;

    if (id.startsWith(QLatin1String("vp8")) || id.startsWith(QLatin1String("vp9"))) {
        bool numeric = false;
        preset.toInt(&numeric);
        if (!numeric)
            preset = def.defaultPreset ? QByteArray(def.defaultPreset) : QByteArrayLiteral("4");
        av_opt_set(vctx->priv_data, "cpu-used", preset.constData(), 0);
        av_opt_set(vctx->priv_data, "deadline", "good", 0);
        // VP9 with an alpha plane cannot use automatic alternate-reference frames.
        if (def.hasAlpha)
            av_opt_set_int(vctx->priv_data, "auto-alt-ref", 0, 0);
        return;
    }
    if (id.startsWith(QLatin1String("av1"))) {
        av_opt_set(vctx->priv_data, "preset", preset.constData(), 0);
        return;
    }
    av_opt_set(vctx->priv_data, "preset", preset.constData(), 0);
}

// libav muxer name for an audio-only container id (may differ from the file extension).
QByteArray audioOnlyMuxerName(const QString &container)
{
    if (container == QLatin1String("m4a"))
        return QByteArrayLiteral("ipod");
    return container.toUtf8();
}

// Drift's SDR pipeline is BT.709 limited-range end-to-end (GPU NV12 decode + export).
void applySdrBt709Tags(AVCodecContext *vctx)
{
    if (!vctx)
        return;
    vctx->color_range = AVCOL_RANGE_MPEG;
    vctx->colorspace = AVCOL_SPC_BT709;
    vctx->color_primaries = AVCOL_PRI_BT709;
    vctx->color_trc = AVCOL_TRC_BT709;
}

void applySdrBt709Tags(AVFrame *frame)
{
    if (!frame)
        return;
    frame->color_range = AVCOL_RANGE_MPEG;
    frame->colorspace = AVCOL_SPC_BT709;
    frame->color_primaries = AVCOL_PRI_BT709;
    frame->color_trc = AVCOL_TRC_BT709;
}

// RGB (full) → YUV (limited) with BT.709 coefficients. Without this, swscale
// defaults to BT.601 and players that assume BT.709 for HD shift the hues.
bool configureExportSws(SwsContext *sws)
{
    if (!sws)
        return false;
    const int *coeff = sws_getCoefficients(SWS_CS_ITU709);
    // brightness=0, contrast=1<<16, saturation=1<<16 are identity.
    return sws_setColorspaceDetails(sws, coeff, 1 /* src full-range RGB */, coeff,
                                    0 /* dst limited-range YUV */, 0, 1 << 16, 1 << 16)
           >= 0;
}

void applyExportMetadata(AVFormatContext *fmt, const ExportSettings &settings)
{
    if (!fmt || !settings.audioOnly)
        return;
    auto setIf = [fmt](const char *key, const QString &value) {
        if (value.isEmpty())
            return;
        const QByteArray utf8 = value.toUtf8();
        av_dict_set(&fmt->metadata, key, utf8.constData(), 0);
    };
    setIf("title", settings.metadataTitle);
    setIf("artist", settings.metadataArtist);
    setIf("album", settings.metadataAlbum);
    setIf("comment", settings.metadataComment);
}

void attachChapters(AVFormatContext *fmt, const drift::Project &project,
                    drift::TimeUs rangeStartUs, drift::TimeUs rangeEndUs)
{
    const QList<drift::interchange::ChapterSpan> spans =
        drift::interchange::chapterSpans(project, rangeStartUs, rangeEndUs);
    if (!fmt || spans.isEmpty())
        return;

    fmt->chapters =
        static_cast<AVChapter **>(av_calloc(static_cast<size_t>(spans.size()), sizeof(AVChapter *)));
    if (!fmt->chapters)
        return;

    for (int i = 0; i < spans.size(); ++i) {
        auto *ch = static_cast<AVChapter *>(av_mallocz(sizeof(AVChapter)));
        if (!ch)
            break;
        ch->id = i + 1;
        // Millisecond precision works cleanly across MP4 chpl/text, MOV, MKV, M4A, WebM, Ogg/Opus, FLAC.
        ch->time_base = AVRational{1, 1000};
        ch->start = (spans[i].startUs - rangeStartUs) / 1000;
        ch->end = qMax(ch->start, (spans[i].endUs - rangeStartUs) / 1000);
        const QByteArray titleUtf8 = spans[i].title.toUtf8();
        av_dict_set(&ch->metadata, "title", titleUtf8.constData(), 0);
        fmt->chapters[fmt->nb_chapters++] = ch;
    }
}

[[nodiscard]] Expected<> runAudioOnlyExport(const drift::Project &project, const ExportSettings &settings,
                                            const QString &outputPath, const Exporter::ProgressFn &onProgress)
{
    const AudioCodecDef *adef = findAudioDef(settings.audioCodecId);
    if (!adef)
        return std::unexpected(QStringLiteral("Unknown audio codec selection"));

    const AVCodec *acodec = findEncoder(adef->encoderNames);
    if (!acodec)
        return std::unexpected(QStringLiteral("Selected audio encoder is not available"));

    const int sampleRate = project.sampleRate() > 0 ? project.sampleRate() : 48000;
    drift::TimeUs rangeStartUs = 0;
    drift::TimeUs rangeEndUs = 0;
    QString error;
    resolveExportRange(project, settings, &rangeStartUs, &rangeEndUs, &error);
    if (rangeEndUs <= rangeStartUs)
        return std::unexpected(error);
    // A whole project goes on until its reverbs, echoes and room have died away. An explicit range does
    // not: the farm renders the sound of a video that way, and it has to end with the picture.
    const bool wholeProject = settings.startUs == 0 && settings.endUs == 0;
    const drift::TimeUs durationUs =
        (wholeProject ? AudioMixer::tailEndUs(project, rangeEndUs, sampleRate) : rangeEndUs) - rangeStartUs;

    const int64_t totalAudioSamples =
        qMax<int64_t>(0, std::llround(static_cast<double>(durationUs) * sampleRate / 1e6));

    drift::AvFormatOutputPtr fmt;
    drift::AvCodecContextPtr actx;
    AVStream *astream = nullptr;
    drift::AvFramePtr aframe;
    drift::AvPacketPtr pkt;
    bool ok = false;
    bool cancelled = false;
    bool headerWritten = false;

    const QByteArray outUtf8 = outputPath.toUtf8();
    AVFormatContext *rawFmt = nullptr;
    avformat_alloc_output_context2(&rawFmt, nullptr, nullptr, outUtf8.constData());
    if (!rawFmt) {
        const QString container = Exporter::preferredAudioOnlyContainer(settings.audioCodecId);
        const QByteArray muxer = audioOnlyMuxerName(container);
        avformat_alloc_output_context2(&rawFmt, nullptr, muxer.constData(), outUtf8.constData());
    }
    fmt.reset(rawFmt);
    if (!fmt) {
        error = QStringLiteral("Could not determine output format");
        goto cleanup;
    }

    {
        astream = avformat_new_stream(fmt.get(), nullptr);
        if (!astream) {
            error = QStringLiteral("Could not create output stream");
            goto cleanup;
        }

        actx.reset(avcodec_alloc_context3(acodec));
        if (!actx) {
            error = QStringLiteral("Could not allocate audio encoder");
            goto cleanup;
        }

        const AVSampleFormat audioFmt = pickSampleFmt(acodec);
        actx->sample_fmt = audioFmt;
        actx->sample_rate = sampleRate;
        av_channel_layout_default(&actx->ch_layout, 2);
        if (!adef->lossless)
            actx->bit_rate = static_cast<int64_t>(qMax(32, settings.audioBitrateKbps)) * 1000;
        actx->time_base = AVRational{1, sampleRate};
        if (fmt->oformat->flags & AVFMT_GLOBALHEADER)
            actx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

        if (avcodec_open2(actx.get(), acodec, nullptr) < 0) {
            error = QStringLiteral("Could not open the audio encoder");
            goto cleanup;
        }

        avcodec_parameters_from_context(astream->codecpar, actx.get());
        astream->time_base = actx->time_base;

        const int frameSize = actx->frame_size > 0 ? actx->frame_size : 1024;

        if (!(fmt->oformat->flags & AVFMT_NOFILE)) {
            if (const int rc = avio_open(&fmt->pb, outUtf8.constData(), AVIO_FLAG_WRITE); rc < 0) {
                error = QStringLiteral("Could not open the output file: %1").arg(avErrorText(rc));
                goto cleanup;
            }
        }

        applyExportMetadata(fmt.get(), settings);
        if (settings.embedChapters)
            attachChapters(fmt.get(), project, rangeStartUs, rangeEndUs);

        if (avformat_write_header(fmt.get(), nullptr) < 0) {
            error = QStringLiteral("Could not write the file header");
            goto cleanup;
        }
        headerWritten = true;

        pkt.reset(av_packet_alloc());
        aframe.reset(av_frame_alloc());
        if (!pkt || !aframe) {
            error = QStringLiteral("Out of memory");
            goto cleanup;
        }

        aframe->format = audioFmt;
        aframe->sample_rate = sampleRate;
        av_channel_layout_copy(&aframe->ch_layout, &actx->ch_layout);
        aframe->nb_samples = frameSize;
        if (av_frame_get_buffer(aframe.get(), 0) < 0) {
            error = QStringLiteral("Could not allocate the audio frame");
            goto cleanup;
        }

        AudioMixer mixer;
        mixer.setProject(&project);
        mixer.primeSpatialRoom(rangeStartUs, sampleRate);

        std::vector<float> audioBuffer;
        int64_t audioSamplesGenerated = 0;
        int64_t audioPts = 0;

        auto flushAudioFrames = [&](bool drainAll) -> bool {
            while (static_cast<int64_t>(audioBuffer.size()) >= static_cast<int64_t>(frameSize) * 2) {
                if (av_frame_make_writable(aframe.get()) < 0) {
                    error = QStringLiteral("Audio frame not writable");
                    return false;
                }
                aframe->nb_samples = frameSize;
                fillAudioFrame(aframe.get(), audioFmt, audioBuffer.data(), frameSize);
                aframe->pts = audioPts;
                audioPts += frameSize;
                if (auto r = encodeWriteFrame(fmt.get(), actx.get(), astream, aframe.get(), pkt.get()); !r) {
                    error = r.error();
                    return false;
                }
                audioBuffer.erase(audioBuffer.begin(), audioBuffer.begin() + frameSize * 2);
            }
            if (drainAll && !audioBuffer.empty()) {
                const int remaining = static_cast<int>(audioBuffer.size() / 2);
                if (av_frame_make_writable(aframe.get()) < 0) {
                    error = QStringLiteral("Audio frame not writable");
                    return false;
                }
                aframe->nb_samples = remaining;
                fillAudioFrame(aframe.get(), audioFmt, audioBuffer.data(), remaining);
                aframe->pts = audioPts;
                audioPts += remaining;
                if (auto r = encodeWriteFrame(fmt.get(), actx.get(), astream, aframe.get(), pkt.get()); !r) {
                    error = r.error();
                    return false;
                }
                audioBuffer.clear();
            }
            return true;
        };

        while (audioSamplesGenerated < totalAudioSamples) {
            if (onProgress && totalAudioSamples > 0
                && !onProgress(static_cast<double>(audioSamplesGenerated) / static_cast<double>(totalAudioSamples))) {
                cancelled = true;
                break;
            }

            const int64_t chunkSamples = qMin<int64_t>(frameSize * 8, totalAudioSamples - audioSamplesGenerated);
            const size_t base = audioBuffer.size();
            audioBuffer.resize(base + static_cast<size_t>(chunkSamples) * 2);
            const drift::TimeUs audioStartUs = rangeStartUs
                + static_cast<drift::TimeUs>((audioSamplesGenerated * drift::kUsPerSecond) / sampleRate);
            mixer.mix(audioStartUs, static_cast<int>(chunkSamples), sampleRate, audioBuffer.data() + base);
            audioSamplesGenerated += chunkSamples;
            if (!flushAudioFrames(false))
                goto cleanup;
        }

        if (!cancelled) {
            if (!flushAudioFrames(true))
                goto cleanup;
            if (auto r = encodeWriteFrame(fmt.get(), actx.get(), astream, nullptr, pkt.get()); !r) {
                error = r.error();
                goto cleanup;
            }
            if (av_write_trailer(fmt.get()) < 0) {
                error = QStringLiteral("Could not finalize the file");
                goto cleanup;
            }
            ok = true;
        }
    }

cleanup:
    aframe.reset();
    pkt.reset();
    actx.reset();
    if (fmt && headerWritten && !ok && fmt->pb)
        av_write_trailer(fmt.get());
    fmt.reset();

    if (!ok && QFile::exists(outputPath))
        QFile::remove(outputPath);

    if (!ok)
        return std::unexpected(cancelled ? QStringLiteral("Export cancelled")
                                         : (error.isEmpty() ? QStringLiteral("Export failed") : error));
    return {};
}

constexpr drift::TimeUs kMaxGifDurationUs = 60 * drift::kUsPerSecond;

drift::AvFramePtr rgbaImageToFrame(const QImage &image, int64_t pts)
{
    if (image.isNull())
        return nullptr;

    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    drift::AvFramePtr frame(av_frame_alloc());
    if (!frame)
        return nullptr;

    frame->format = AV_PIX_FMT_RGBA;
    frame->width = rgba.width();
    frame->height = rgba.height();
    if (av_frame_get_buffer(frame.get(), 32) < 0)
        return nullptr;

    for (int y = 0; y < rgba.height(); ++y) {
        std::memcpy(frame->data[0] + y * frame->linesize[0], rgba.constScanLine(y),
                    static_cast<size_t>(rgba.bytesPerLine()));
    }

    frame->pts = pts;
    return frame;
}

[[nodiscard]] Expected<> setupGifPaletteGraph(drift::AvFilterGraphPtr &graphOut, AVFilterContext **srcOut,
                                              AVFilterContext **sinkOut, int inW, int inH, int outW, int outH,
                                              AVRational timeBase)
{
    drift::AvFilterGraphPtr graph(avfilter_graph_alloc());
    if (!graph)
        return std::unexpected(QStringLiteral("Out of memory"));

    const AVFilter *buffersrc = avfilter_get_by_name("buffer");
    const AVFilter *buffersink = avfilter_get_by_name("buffersink");
    if (!buffersrc || !buffersink)
        return std::unexpected(QStringLiteral("GIF palette filters are unavailable"));

    AVFilterContext *srcCtx = nullptr;
    AVFilterContext *sinkCtx = nullptr;
    const QByteArray args =
        QString::asprintf("video_size=%dx%d:pix_fmt=rgba:time_base=%d/%d:pixel_aspect=1/1", inW, inH,
                          timeBase.num, timeBase.den)
            .toUtf8();
    if (avfilter_graph_create_filter(&srcCtx, buffersrc, "in", args.constData(), nullptr, graph.get()) < 0
        || avfilter_graph_create_filter(&sinkCtx, buffersink, "out", nullptr, nullptr, graph.get()) < 0) {
        return std::unexpected(QStringLiteral("Could not create GIF palette filters"));
    }

    AVFilterInOut *outputs = avfilter_inout_alloc();
    AVFilterInOut *inputs = avfilter_inout_alloc();
    outputs->name = av_strdup("in");
    outputs->filter_ctx = srcCtx;
    outputs->pad_idx = 0;
    outputs->next = nullptr;

    inputs->name = av_strdup("out");
    inputs->filter_ctx = sinkCtx;
    inputs->pad_idx = 0;
    inputs->next = nullptr;

    const QString graphDesc =
        QStringLiteral("[in] scale=%1:%2:flags=lanczos,split=2[s0][s1];"
                       "[s0]palettegen=stats_mode=full:reserve_transparent=1[p];"
                       "[s1][p]paletteuse=dither=bayer:bayer_scale=3[out]")
            .arg(outW)
            .arg(outH);
    const QByteArray graphUtf8 = graphDesc.toUtf8();
    if (avfilter_graph_parse_ptr(graph.get(), graphUtf8.constData(), &inputs, &outputs, nullptr) < 0
        || avfilter_graph_config(graph.get(), nullptr) < 0) {
        avfilter_inout_free(&inputs);
        avfilter_inout_free(&outputs);
        return std::unexpected(QStringLiteral("Could not configure GIF palette filters"));
    }

    avfilter_inout_free(&inputs);
    avfilter_inout_free(&outputs);
    graphOut = std::move(graph);
    *srcOut = srcCtx;
    *sinkOut = sinkCtx;
    return {};
}

[[nodiscard]] Expected<> runGifExport(const drift::Project &project, const ExportSettings &settings,
                                      const QString &outputPath, const Exporter::ProgressFn &onProgress)
{
    const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_GIF);
    if (!codec)
        return std::unexpected(QStringLiteral("GIF encoder is not available"));

    const int projW = project.width();
    const int projH = project.height();
    if (projW <= 0 || projH <= 0)
        return std::unexpected(QStringLiteral("Invalid project resolution"));

    int outW = 0;
    int outH = 0;
    scaleSize(projW, projH, settings.targetHeight, outW, outH);

    AVRational frameRate{qMax(1, project.fps()), 1};
    if (settings.fpsNum > 0 && settings.fpsDen > 0)
        frameRate = AVRational{settings.fpsNum, settings.fpsDen};
    av_reduce(&frameRate.num, &frameRate.den, frameRate.num, frameRate.den, INT_MAX);
    const AVRational frameTb{frameRate.den, frameRate.num};
    const double fpsValue = av_q2d(frameRate);

    drift::TimeUs rangeStartUs = 0;
    drift::TimeUs rangeEndUs = 0;
    QString error;
    resolveExportRange(project, settings, &rangeStartUs, &rangeEndUs, &error);
    const drift::TimeUs durationUs = rangeEndUs - rangeStartUs;
    if (durationUs <= 0)
        return std::unexpected(error);
    if (durationUs > kMaxGifDurationUs)
        return std::unexpected(QStringLiteral("GIF export is limited to 60 seconds"));

    const int64_t totalFrames =
        qMax<int64_t>(1, std::llround(static_cast<double>(durationUs) * fpsValue / 1e6));

    drift::AvFilterGraphPtr filterGraph;
    AVFilterContext *filterSrc = nullptr;
    AVFilterContext *filterSink = nullptr;
    if (auto r = setupGifPaletteGraph(filterGraph, &filterSrc, &filterSink, projW, projH, outW, outH, frameTb);
        !r)
        return std::unexpected(r.error());

    drift::AvFormatOutputPtr fmt;
    drift::AvCodecContextPtr vctx;
    AVStream *vstream = nullptr;
    drift::AvPacketPtr pkt;
    bool ok = false;
    bool cancelled = false;
    bool headerWritten = false;

    const QByteArray outUtf8 = outputPath.toUtf8();
    AVFormatContext *rawFmt = nullptr;
    avformat_alloc_output_context2(&rawFmt, nullptr, "gif", outUtf8.constData());
    fmt.reset(rawFmt);
    if (!fmt) {
        error = QStringLiteral("Could not create GIF output");
        goto cleanup;
    }

    {
        vstream = avformat_new_stream(fmt.get(), nullptr);
        if (!vstream) {
            error = QStringLiteral("Could not create output stream");
            goto cleanup;
        }

        vctx.reset(avcodec_alloc_context3(codec));
        if (!vctx) {
            error = QStringLiteral("Could not allocate GIF encoder");
            goto cleanup;
        }

        vctx->width = outW;
        vctx->height = outH;
        vctx->pix_fmt = AV_PIX_FMT_PAL8;
        vctx->time_base = frameTb;
        vctx->framerate = frameRate;

        if (avcodec_open2(vctx.get(), codec, nullptr) < 0) {
            error = QStringLiteral("Could not open GIF encoder");
            goto cleanup;
        }

        avcodec_parameters_from_context(vstream->codecpar, vctx.get());
        vstream->time_base = vctx->time_base;

        if (!(fmt->oformat->flags & AVFMT_NOFILE)) {
            if (const int rc = avio_open(&fmt->pb, outUtf8.constData(), AVIO_FLAG_WRITE); rc < 0) {
                error = QStringLiteral("Could not open the output file: %1").arg(avErrorText(rc));
                goto cleanup;
            }
        }

        if (avformat_write_header(fmt.get(), nullptr) < 0) {
            error = QStringLiteral("Could not write the file header");
            goto cleanup;
        }
        headerWritten = true;

        pkt.reset(av_packet_alloc());
        if (!pkt) {
            error = QStringLiteral("Out of memory");
            goto cleanup;
        }

        // Preview and export share ClipReaderPool's readers, so this is what keeps an
        // Android encode off the MediaCodec surface path — where the driver, not Drift,
        // decides the YUV->RGB matrix. Scoped to the whole encode; a no-op elsewhere.
        drift::MediaCodecSurfaceDecodeBlock noSurfaceDecode;

        FrameCompositor compositor;
        compositor.setProject(&project);

        for (int64_t i = 0; i < totalFrames; ++i) {
            if (onProgress && !onProgress(static_cast<double>(i) / static_cast<double>(totalFrames + 1))) {
                cancelled = true;
                break;
            }

            const drift::TimeUs t = rangeStartUs + static_cast<drift::TimeUs>(
                std::llround(static_cast<double>(i) * 1e6 * frameRate.den / frameRate.num));
            QImage img = compositor.compositeAt(t);
            if (img.isNull()) {
                img = QImage(projW, projH, QImage::Format_RGBA8888);
                img.fill(Qt::black);
            } else if (img.format() != QImage::Format_RGBA8888) {
                img = img.convertToFormat(QImage::Format_RGBA8888);
            }
            if (img.width() != projW || img.height() != projH)
                img = img.scaled(projW, projH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

            const drift::AvFramePtr srcFrame = rgbaImageToFrame(img, i);
            if (!srcFrame) {
                error = QStringLiteral("Could not prepare a GIF frame");
                goto cleanup;
            }

            if (av_buffersrc_add_frame_flags(filterSrc, srcFrame.get(), AV_BUFFERSRC_FLAG_KEEP_REF) < 0) {
                error = QStringLiteral("GIF palette filter rejected a frame");
                goto cleanup;
            }
        }

        if (!cancelled) {
            if (av_buffersrc_add_frame_flags(filterSrc, nullptr, 0) < 0) {
                error = QStringLiteral("Could not finalize GIF palette");
                goto cleanup;
            }

            int64_t outPts = 0;
            while (true) {
                const drift::AvFramePtr palFrame(av_frame_alloc());
                if (!palFrame) {
                    error = QStringLiteral("Out of memory");
                    goto cleanup;
                }

                const int rc = av_buffersink_get_frame(filterSink, palFrame.get());
                if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF)
                    break;
                if (rc < 0) {
                    error = QStringLiteral("Failed to read a GIF frame");
                    goto cleanup;
                }

                palFrame->pts = outPts++;
                if (auto r = encodeWriteFrame(fmt.get(), vctx.get(), vstream, palFrame.get(), pkt.get()); !r) {
                    error = r.error();
                    goto cleanup;
                }

                if (onProgress)
                    onProgress(static_cast<double>(outPts) / static_cast<double>(totalFrames + 1));
            }

            if (auto r = encodeWriteFrame(fmt.get(), vctx.get(), vstream, nullptr, pkt.get()); !r) {
                error = r.error();
                goto cleanup;
            }
            if (av_write_trailer(fmt.get()) < 0) {
                error = QStringLiteral("Could not finalize the GIF");
                goto cleanup;
            }
            ok = true;
        }
    }

cleanup:
    pkt.reset();
    vctx.reset();
    filterGraph.reset();
    if (fmt && headerWritten && !ok && fmt->pb)
        av_write_trailer(fmt.get());
    fmt.reset();

    if (!ok && QFile::exists(outputPath))
        QFile::remove(outputPath);

    if (!ok)
        return std::unexpected(cancelled ? QStringLiteral("Export cancelled")
                                         : (error.isEmpty() ? QStringLiteral("GIF export failed") : error));
    return {};
}

#ifdef Q_OS_ANDROID
// avio has no content:// protocol, and a document created by ACTION_CREATE_DOCUMENT has no path to
// open instead — so the encode runs into app storage and the result is streamed into the document
// afterwards. The staging name carries the suffix from the document's display name because that is
// the only place the container the user asked for is still legible: the URI itself has none, and
// avformat picks the muxer by extension.
[[nodiscard]] Expected<> runToDocument(const drift::Project &project, const ExportSettings &settings,
                                       const QUrl &target, const Exporter::ProgressFn &onProgress)
{
    QString suffix = QFileInfo(AndroidUri::displayName(target)).suffix();
    if (suffix.isEmpty()) {
        suffix = settings.gifExport
                     ? QStringLiteral("gif")
                     : settings.audioOnly
                           ? Exporter::defaultSuffix(
                                 Exporter::preferredAudioOnlyContainer(settings.audioCodecId), true)
                           : Exporter::defaultSuffix(
                                 Exporter::preferredContainer(settings.videoCodecId,
                                                              settings.audioCodecId),
                                 false);
    }

    QTemporaryFile staging(QDir(drift::storage::dir(drift::storage::Location::CacheRoot))
                               .filePath(QStringLiteral("export-XXXXXX.") + suffix));
    if (!staging.open())
        return std::unexpected(QStringLiteral("Could not stage the export"));
    const QString stagingPath = staging.fileName();
    staging.close();

    if (auto r = Exporter::run(project, settings, stagingPath, onProgress); !r)
        return std::unexpected(r.error());

    QFile encoded(stagingPath);
    std::unique_ptr<QFile> sink = AndroidUri::openForWrite(target);
    if (!sink || !encoded.open(QIODevice::ReadOnly))
        return std::unexpected(QStringLiteral("Could not write to the chosen location"));

    std::vector<char> buffer(1 << 16);
    while (!encoded.atEnd()) {
        const qint64 read = encoded.read(buffer.data(), static_cast<qint64>(buffer.size()));
        if (read <= 0 || sink->write(buffer.data(), read) != read)
            return std::unexpected(QStringLiteral("Could not write to the chosen location"));
    }
    if (!sink->flush())
        return std::unexpected(QStringLiteral("Could not write to the chosen location"));
    return {};
}
#endif

} // namespace

Exporter::BackgroundHold::BackgroundHold(const QString &title, bool cancellable)
{
#ifdef Q_OS_ANDROID
    if (g_backgroundHolds.fetch_add(1, std::memory_order_acq_rel) == 0) {
        g_notifiedPercent.store(-1, std::memory_order_relaxed);
        g_serviceCancelRequested.store(false, std::memory_order_relaxed);
        startExportService(title, cancellable);
    }
    drift::android::acquireKeepScreenOn();
#else
    Q_UNUSED(title);
    Q_UNUSED(cancellable);
#endif
}

bool Exporter::BackgroundHold::cancelRequested()
{
#ifdef Q_OS_ANDROID
    return g_serviceCancelRequested.load(std::memory_order_relaxed);
#else
    return false;
#endif
}

Exporter::BackgroundHold::~BackgroundHold()
{
#ifdef Q_OS_ANDROID
    drift::android::releaseKeepScreenOn();
    if (g_backgroundHolds.fetch_sub(1, std::memory_order_acq_rel) == 1)
        stopExportService();
#endif
}

void Exporter::BackgroundHold::setPercent(int percent)
{
#ifdef Q_OS_ANDROID
    percent = qBound(0, percent, 100);
    if (g_notifiedPercent.exchange(percent, std::memory_order_relaxed) == percent)
        return;

    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return;
    QJniObject::callStaticMethod<void>(kExportServiceClass, "setPercent",
                                       "(Landroid/content/Context;I)V", context.object(), percent);
    QJniEnvironment().checkAndClearExceptions();
#else
    Q_UNUSED(percent);
#endif
}

const QList<ExportScalePreset> &Exporter::scalePresets()
{
    static const QList<ExportScalePreset> kPresets = {
        {QStringLiteral("source"), QStringLiteral("Same as project"), 0, 16000},
        {QStringLiteral("1080p"), QStringLiteral("1080p"), 1080, 12000},
        {QStringLiteral("720p"), QStringLiteral("720p"), 720, 8000},
        {QStringLiteral("480p"), QStringLiteral("480p"), 480, 4000},
    };
    return kPresets;
}

bool Exporter::rendersAboveProjectSize(int projW, int projH, int targetHeight)
{
    int outW = 0;
    int outH = 0;
    scaleSize(projW, projH, targetHeight, outW, outH);
    return outH > projH && GpuCompositor::maxCanvasDimension() >= qMax(outW, outH);
}

const ExportScalePreset *Exporter::scalePresetById(const QString &id)
{
    for (const ExportScalePreset &preset : scalePresets()) {
        if (preset.id == id)
            return &preset;
    }
    return nullptr;
}

QVariantList Exporter::videoCodecs()
{
    QVariantList out;
    for (const VideoCodecDef &def : kVideoCodecs) {
        if (!hwBackendOnThisOs(def.hw))
            continue;
        out.append(videoDefToMap(def));
    }
    return out;
}

QVariantList Exporter::audioCodecs()
{
    QVariantList out;
    for (const AudioCodecDef &def : kAudioCodecs)
        out.append(audioDefToMap(def));
    return out;
}

QVariantMap Exporter::videoCodecById(const QString &id)
{
    if (const VideoCodecDef *def = findVideoDef(id))
        return videoDefToMap(*def);
    return {};
}

QVariantMap Exporter::audioCodecById(const QString &id)
{
    if (const AudioCodecDef *def = findAudioDef(id))
        return audioDefToMap(*def);
    return {};
}

QString Exporter::preferredContainer(const QString &videoCodecId, const QString &audioCodecId)
{
    const VideoCodecDef *vdef = findVideoDef(videoCodecId);
    const AudioCodecDef *adef = findAudioDef(audioCodecId);
    const QString vCont = vdef ? QString::fromUtf8(vdef->preferredContainer) : QStringLiteral("mkv");
    const QString aFam = adef ? QString::fromUtf8(adef->containerFamily) : QStringLiteral("mkv");

    if (vCont == QLatin1String("mov"))
        return QStringLiteral("mov");

    // Lossless / awkward video always prefers mkv.
    if (vCont == QLatin1String("mkv"))
        return QStringLiteral("mkv");

    // WebM video with Opus (or another webm-family audio) → webm; else mkv.
    if (vCont == QLatin1String("webm")) {
        if (aFam == QLatin1String("webm") || audioCodecId == QLatin1String("opus")
            || audioCodecId == QLatin1String("vorbis"))
            return QStringLiteral("webm");
        return QStringLiteral("mkv");
    }

    // MP4-friendly video: need MP4-friendly audio.
    if (vCont == QLatin1String("mp4")) {
        if (aFam == QLatin1String("mp4"))
            return QStringLiteral("mp4");
        if (aFam == QLatin1String("webm"))
            return QStringLiteral("mkv"); // e.g. H.264 + Opus
        return QStringLiteral("mkv");
    }

    return QStringLiteral("mkv");
}

QString Exporter::preferredAudioOnlyContainer(const QString &audioCodecId)
{
    if (audioCodecId == QLatin1String("aac"))
        return QStringLiteral("m4a");
    if (audioCodecId == QLatin1String("mp3"))
        return QStringLiteral("mp3");
    if (audioCodecId == QLatin1String("opus"))
        return QStringLiteral("opus");
    if (audioCodecId == QLatin1String("ac3"))
        return QStringLiteral("ac3");
    if (audioCodecId == QLatin1String("flac"))
        return QStringLiteral("flac");
    return QStringLiteral("m4a");
}

QStringList Exporter::saveFilters(const QString &container, bool audioOnly)
{
    if (audioOnly) {
        if (container == QLatin1String("m4a"))
            return {QStringLiteral("AAC audio (*.m4a)")};
        if (container == QLatin1String("mp3"))
            return {QStringLiteral("MP3 audio (*.mp3)")};
        if (container == QLatin1String("opus"))
            return {QStringLiteral("Opus audio (*.opus)")};
        if (container == QLatin1String("ac3"))
            return {QStringLiteral("AC3 audio (*.ac3)")};
        if (container == QLatin1String("flac"))
            return {QStringLiteral("FLAC audio (*.flac)")};
        return {QStringLiteral("Audio files (*.*)")};
    }
    if (container == QLatin1String("webm"))
        return {QStringLiteral("WebM video (*.webm)")};
    if (container == QLatin1String("mov"))
        return {QStringLiteral("QuickTime video (*.mov)")};
    if (container == QLatin1String("gif"))
        return {QStringLiteral("GIF image (*.gif)")};
    if (container == QLatin1String("mkv"))
        return {QStringLiteral("Matroska video (*.mkv)"), QStringLiteral("MP4 video (*.mp4)")};
    return {QStringLiteral("MP4 video (*.mp4)"), QStringLiteral("Matroska video (*.mkv)")};
}

QString Exporter::defaultSuffix(const QString &container, bool audioOnly)
{
    if (audioOnly) {
        if (container == QLatin1String("m4a"))
            return QStringLiteral("m4a");
        if (container == QLatin1String("mp3"))
            return QStringLiteral("mp3");
        if (container == QLatin1String("opus"))
            return QStringLiteral("opus");
        if (container == QLatin1String("ac3"))
            return QStringLiteral("ac3");
        if (container == QLatin1String("flac"))
            return QStringLiteral("flac");
        return QStringLiteral("m4a");
    }
    if (container == QLatin1String("webm"))
        return QStringLiteral("webm");
    if (container == QLatin1String("mov"))
        return QStringLiteral("mov");
    if (container == QLatin1String("gif"))
        return QStringLiteral("gif");
    if (container == QLatin1String("mkv"))
        return QStringLiteral("mkv");
    return QStringLiteral("mp4");
}

QVariantList Exporter::scaleOptions(int projectWidth, int projectHeight)
{
    QVariantList out;
    if (projectWidth <= 0 || projectHeight <= 0)
        return out;

    for (const ExportScalePreset &preset : scalePresets()) {
        // Skip downscale targets that would upscale.
        if (preset.targetHeight > 0 && projectHeight <= preset.targetHeight)
            continue;

        int outW = 0;
        int outH = 0;
        scaleSize(projectWidth, projectHeight, preset.targetHeight, outW, outH);

        const QString label = QStringLiteral("%1 · %2×%3").arg(preset.label).arg(outW).arg(outH);

        out.append(QVariantMap{
            {QStringLiteral("id"), preset.id},
            {QStringLiteral("label"), label},
            {QStringLiteral("targetHeight"), preset.targetHeight},
            {QStringLiteral("width"), outW},
            {QStringLiteral("height"), outH},
            {QStringLiteral("videoBitrateKbps"), preset.videoBitrateKbps},
        });
    }

    // Always include source if somehow filtered out (shouldn't happen).
    if (out.isEmpty()) {
        int outW = 0;
        int outH = 0;
        scaleSize(projectWidth, projectHeight, 0, outW, outH);
        out.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("source")},
            {QStringLiteral("label"), QStringLiteral("Same as project · %1×%2").arg(outW).arg(outH)},
            {QStringLiteral("targetHeight"), 0},
            {QStringLiteral("width"), outW},
            {QStringLiteral("height"), outH},
            {QStringLiteral("videoBitrateKbps"), 16000},
        });
    }
    return out;
}

QVariantList Exporter::frameRateOptions(int projectFps)
{
    struct FrameRatePreset
    {
        const char *id;
        int num;
        int den;
        const char *label;
    };

    // NTSC rates carry a 1001 denominator; an integer fps could not express them,
    // which is why ExportSettings keeps the rate rational.
    static const FrameRatePreset presets[] = {
        {"23.976", 24000, 1001, "23.976 fps (NTSC film)"},
        {"24", 24, 1, "24 fps"},
        {"25", 25, 1, "25 fps (PAL)"},
        {"29.97", 30000, 1001, "29.97 fps (NTSC)"},
        {"30", 30, 1, "30 fps"},
        {"48", 48, 1, "48 fps"},
        {"50", 50, 1, "50 fps"},
        {"59.94", 60000, 1001, "59.94 fps (NTSC)"},
        {"60", 60, 1, "60 fps"},
        {"120", 120, 1, "120 fps"},
        {"240", 240, 1, "240 fps"},
    };

    QVariantList out;
    // 0/1 means "whatever the project is set to", so the export follows later
    // project-setup changes instead of pinning the rate at dialog time.
    out.append(QVariantMap{
        {QStringLiteral("id"), QStringLiteral("project")},
        {QStringLiteral("label"), QStringLiteral("Same as project (%1 fps)").arg(qMax(1, projectFps))},
        {QStringLiteral("fpsNum"), 0},
        {QStringLiteral("fpsDen"), 1},
    });
    for (const FrameRatePreset &preset : presets) {
        out.append(QVariantMap{
            {QStringLiteral("id"), QString::fromLatin1(preset.id)},
            {QStringLiteral("label"), QString::fromLatin1(preset.label)},
            {QStringLiteral("fpsNum"), preset.num},
            {QStringLiteral("fpsDen"), preset.den},
        });
    }
    return out;
}

QSize Exporter::scaledSize(int projectWidth, int projectHeight, int targetHeight)
{
    if (projectWidth <= 0 || projectHeight <= 0)
        return {};
    int w = 0;
    int h = 0;
    scaleSize(projectWidth, projectHeight, targetHeight, w, h);
    return {w, h};
}

ExportSizeEstimate Exporter::estimateSize(const ExportSettings &settings, int outW, int outH, double fps,
                                          double seconds)
{
    ExportSizeEstimate out;
    if (settings.gifExport || seconds <= 0.0)
        return out;

    constexpr double kContainerOverhead = 1.015;
    double bits = 0.0;

    const AudioCodecDef *adef = findAudioDef(settings.audioCodecId);
    const double audioKbps = adef && adef->lossless ? 900.0 : qMax(8, settings.audioBitrateKbps);
    bits += audioKbps * 1000.0 * seconds;

    if (!settings.audioOnly && outW > 0 && outH > 0 && fps > 0.0) {
        const VideoCodecDef *vdef = findVideoDef(settings.videoCodecId);
        const QString id = settings.videoCodecId;
        if (vdef && vdef->rateMode == RateMode::Lossless) {
            bits += 4.0 * outW * outH * fps * seconds;
            out.approximate = true;
        } else if (settings.rateControl == QLatin1String("bitrate") || (vdef && vdef->rateMode == RateMode::Bitrate)) {
            bits += qMax(100, settings.videoBitrateKbps) * 1000.0 * seconds;
        } else {
            // Bits per pixel per frame for typical footage at each family's reference quality,
            // doubling every `step` quality points. Hardware encoders spend about a quarter more.
            double ref = 23.0;
            double base = 0.065;
            double step = 6.0;
            if (id.startsWith(QLatin1String("h265"))) {
                ref = 28.0;
                base = 0.045;
            } else if (id.startsWith(QLatin1String("vp"))) {
                ref = 31.0;
                base = 0.05;
                step = 8.0;
            } else if (id.startsWith(QLatin1String("av1"))) {
                ref = 35.0;
                base = 0.04;
                step = 8.0;
            }
            double bpp = base * std::pow(2.0, (ref - settings.crf) / step);
            if (vdef && vdef->hw != HwBackend::None)
                bpp *= 1.25;
            if (id.endsWith(QLatin1String("_10")) || id.endsWith(QLatin1String("_12")))
                bpp *= 1.2;
            bpp = qBound(0.005, bpp, 3.0);
            bits += bpp * outW * outH * fps * seconds;
            out.approximate = true;
        }
    }

    out.bytes = static_cast<qint64>(std::llround(bits / 8.0 * kContainerOverhead));
    return out;
}

bool Exporter::gifAvailable()
{
    return avcodec_find_encoder(AV_CODEC_ID_GIF) != nullptr;
}

ExportSettings Exporter::defaultSettings()
{
    ExportSettings s;
    // Software H.264 first by default. "Prefer hardware encoder" puts a supported GPU H.264
    // encoder ahead of it, falling back to the software list on machines without one.
    QStringList prefer;
    if (drift::tuning::preferHardwareExport.load(std::memory_order_relaxed))
        prefer = {QStringLiteral("h264_nvenc"), QStringLiteral("h264_qsv"), QStringLiteral("h264_amf"),
                  QStringLiteral("h264_videotoolbox"), QStringLiteral("h264_vaapi"),
                  QStringLiteral("h264_mediacodec")};
    prefer += {QStringLiteral("h264"), QStringLiteral("h265"), QStringLiteral("vp9"),
               QStringLiteral("av1_svt")};
    for (const QString &id : prefer) {
        const QVariantMap m = videoCodecById(id);
        if (m.value(QStringLiteral("available")).toBool()) {
            s.videoCodecId = id;
            s.crf = m.value(QStringLiteral("defaultCrf"), 18).toInt();
            s.videoPreset = m.value(QStringLiteral("defaultPreset")).toString();
            if (s.videoPreset.isEmpty())
                s.videoPreset = QStringLiteral("medium");
            break;
        }
    }
    if (audioCodecById(QStringLiteral("aac")).value(QStringLiteral("available")).toBool())
        s.audioCodecId = QStringLiteral("aac");
    else {
        for (const QVariant &v : audioCodecs()) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("available")).toBool()) {
                s.audioCodecId = m.value(QStringLiteral("id")).toString();
                break;
            }
        }
    }
    s.rateControl = QStringLiteral("crf");
    return s;
}

ExportSettings Exporter::settingsFromMap(const QVariantMap &map)
{
    ExportSettings s = defaultSettings();
    if (map.contains(QStringLiteral("targetHeight")))
        s.targetHeight = map.value(QStringLiteral("targetHeight")).toInt();
    if (map.contains(QStringLiteral("fpsNum")))
        s.fpsNum = map.value(QStringLiteral("fpsNum")).toInt();
    if (map.contains(QStringLiteral("fpsDen")))
        s.fpsDen = map.value(QStringLiteral("fpsDen")).toInt();
    // Anything nonsensical falls back to the project rate rather than producing a
    // broken time_base the muxer would reject.
    if (s.fpsNum <= 0 || s.fpsDen <= 0) {
        s.fpsNum = 0;
        s.fpsDen = 1;
    } else if (static_cast<int64_t>(s.fpsNum) > static_cast<int64_t>(kMaxExportFps) * s.fpsDen) {
        s.fpsNum = kMaxExportFps;
        s.fpsDen = 1;
    }
    if (map.contains(QStringLiteral("videoCodecId")))
        s.videoCodecId = map.value(QStringLiteral("videoCodecId")).toString();
    if (map.contains(QStringLiteral("rateControl")))
        s.rateControl = map.value(QStringLiteral("rateControl")).toString();
    if (map.contains(QStringLiteral("crf")))
        s.crf = map.value(QStringLiteral("crf")).toInt();
    if (map.contains(QStringLiteral("videoBitrateKbps")))
        s.videoBitrateKbps = map.value(QStringLiteral("videoBitrateKbps")).toInt();
    if (map.contains(QStringLiteral("videoPreset")))
        s.videoPreset = map.value(QStringLiteral("videoPreset")).toString();
    if (map.contains(QStringLiteral("audioCodecId")))
        s.audioCodecId = map.value(QStringLiteral("audioCodecId")).toString();
    if (map.contains(QStringLiteral("audioBitrateKbps")))
        s.audioBitrateKbps = map.value(QStringLiteral("audioBitrateKbps")).toInt();
    if (map.contains(QStringLiteral("audioOnly")))
        s.audioOnly = map.value(QStringLiteral("audioOnly")).toBool();
    if (map.contains(QStringLiteral("gifExport")))
        s.gifExport = map.value(QStringLiteral("gifExport")).toBool();
    if (map.contains(QStringLiteral("embedChapters")))
        s.embedChapters = map.value(QStringLiteral("embedChapters")).toBool();
    if (map.contains(QStringLiteral("metadataTitle")))
        s.metadataTitle = map.value(QStringLiteral("metadataTitle")).toString();
    if (map.contains(QStringLiteral("metadataArtist")))
        s.metadataArtist = map.value(QStringLiteral("metadataArtist")).toString();
    if (map.contains(QStringLiteral("metadataAlbum")))
        s.metadataAlbum = map.value(QStringLiteral("metadataAlbum")).toString();
    if (map.contains(QStringLiteral("metadataComment")))
        s.metadataComment = map.value(QStringLiteral("metadataComment")).toString();
    if (map.contains(QStringLiteral("startUs")))
        s.startUs = static_cast<drift::TimeUs>(map.value(QStringLiteral("startUs")).toDouble());
    if (map.contains(QStringLiteral("endUs")))
        s.endUs = static_cast<drift::TimeUs>(map.value(QStringLiteral("endUs")).toDouble());
    return s;
}

bool Exporter::needsSceneCode(const drift::Project &project, const ExportSettings &settings)
{
    if (settings.audioOnly && !settings.gifExport)
        return false;
    drift::TimeUs startUs = 0;
    drift::TimeUs endUs = 0;
    resolveExportRange(project, settings, &startUs, &endUs, nullptr);
    return ProceduralPackageStore::drawsWithheldCode(project, startUs, endUs);
}

QString Exporter::sceneCodeMessage()
{
    return QCoreApplication::translate("Exporter", "Not exported: this project has 3D scene code that hasn’t been "
                                                   "allowed to run, so those scenes would be missing. Choose "
                                                   "“Run scene code”, then export again.");
}

Expected<> Exporter::run(const drift::Project &source, const ExportSettings &settings, const QString &outputPath,
                         const ProgressFn &onProgress)
{
#ifdef Q_OS_ANDROID
    if (const QUrl target(outputPath); AndroidUri::isContentUri(target))
        return runToDocument(source, settings, target, onProgress);
#endif

    // The user can go on editing a 3D scene meanwhile; the file shows it as it was at the start.
    const ProceduralCatalogPin scenes(source.id());
    drift::Project project = source;
    project.setId(scenes.projectId());
    if (needsSceneCode(project, settings))
        return std::unexpected(sceneCodeMessage());

    if (settings.gifExport)
        return runGifExport(project, settings, outputPath, onProgress);
    if (settings.audioOnly)
        return runAudioOnlyExport(project, settings, outputPath, onProgress);

    const int projW = project.width();
    const int projH = project.height();
    if (projW <= 0 || projH <= 0)
        return std::unexpected(QStringLiteral("Invalid project resolution"));

    const VideoCodecDef *vdef = findVideoDef(settings.videoCodecId);
    const AudioCodecDef *adef = findAudioDef(settings.audioCodecId);
    if (!vdef || !adef)
        return std::unexpected(QStringLiteral("Unknown codec selection"));

    const ExportSettings::PacketSink *sink = settings.packetSink.get();
    // Bakes must be software x264: the reader relies on fixed closed GOPs, and the "h264" fallback
    // name in the codec table can resolve to a hardware encoder.
    const AVCodec *vcodec = sink ? avcodec_find_encoder_by_name("libx264") : findEncoder(vdef->encoderNames);
    const AVCodec *acodec = sink ? nullptr : findEncoder(adef->encoderNames);
    if (vdef->hw != HwBackend::None && !hwBackendOnThisOs(vdef->hw))
        return std::unexpected(QStringLiteral("The %1 encoder is not available on this platform.")
                                   .arg(hwEncoderLabel(*vdef)));
    if (!vcodec || (!sink && !acodec)) {
        if (vdef->hw != HwBackend::None && !vcodec)
            return std::unexpected(QStringLiteral("The %1 encoder is not available in this FFmpeg build.")
                                       .arg(hwEncoderLabel(*vdef)));
        return std::unexpected(QStringLiteral("Selected encoder is not available"));
    }

    int outW = 0;
    int outH = 0;
    scaleSize(projW, projH, settings.targetHeight, outW, outH);

    // Past the driver's texture limit the canvas stays at project size and sws upscales.
    const bool renderAtOutput = Exporter::rendersAboveProjectSize(projW, projH, settings.targetHeight);
    const int canvasW = renderAtOutput ? outW : projW;
    const int canvasH = renderAtOutput ? outH : projH;

    // The export rate is independent of the project rate: sampling the timeline
    // faster pulls extra frames out of the source wherever it has them, which is
    // what makes slowed clips look smooth.
    AVRational frameRate{qMax(1, project.fps()), 1};
    if (settings.fpsNum > 0 && settings.fpsDen > 0)
        frameRate = AVRational{settings.fpsNum, settings.fpsDen};
    av_reduce(&frameRate.num, &frameRate.den, frameRate.num, frameRate.den, INT_MAX);
    const AVRational frameTb{frameRate.den, frameRate.num};
    const double fpsValue = av_q2d(frameRate);

    const int sampleRate = project.sampleRate() > 0 ? project.sampleRate() : 48000;
    drift::TimeUs rangeStartUs = 0;
    drift::TimeUs rangeEndUs = 0;
    QString error;
    resolveExportRange(project, settings, &rangeStartUs, &rangeEndUs, &error);
    const drift::TimeUs durationUs = rangeEndUs - rangeStartUs;
    if (durationUs <= 0)
        return std::unexpected(error);

    const int64_t totalFrames =
        qMax<int64_t>(1, std::llround(static_cast<double>(durationUs) * fpsValue / 1e6));
    const int64_t totalAudioSamples =
        qMax<int64_t>(0, std::llround(static_cast<double>(durationUs) * sampleRate / 1e6));

    drift::AvFormatOutputPtr fmt;
    drift::AvCodecContextPtr vctx;
    drift::AvCodecContextPtr actx;
    AVStream *vstream = nullptr;
    AVStream *astream = nullptr;
    drift::AvFramePtr vframe;
    drift::AvFramePtr hwframe;
    drift::AvFramePtr aframe;
    drift::AvPacketPtr pkt;
    drift::AvBufferRefPtr hwDeviceCtx;
    drift::SwsContextPtr sws;
    bool ok = false;
    bool cancelled = false;
    bool headerWritten = false;

    // Encoded straight into the chosen path: a file handed over by the documents portal cannot be
    // renamed or replaced, so writing a sibling ".part" and moving it into place would strand the
    // result next to the file the user picked.
    const QByteArray outUtf8 = outputPath.toUtf8();

    AVFormatContext *rawFmt = nullptr;
    if (!sink) {
        avformat_alloc_output_context2(&rawFmt, nullptr, nullptr, outUtf8.constData());
        fmt.reset(rawFmt);
    }
    if (!fmt && !sink) {
        // Portal pickers hand back whatever name the user typed, extension or not; when there is
        // nothing to guess from, fall back to the container this codec pair asks for.
        const QString container = preferredContainer(settings.videoCodecId, settings.audioCodecId);
        const QByteArray muxer = container == QLatin1String("mkv")
                                     ? QByteArrayLiteral("matroska")
                                     : container.toUtf8();
        avformat_alloc_output_context2(&rawFmt, nullptr, muxer.constData(), outUtf8.constData());
        fmt.reset(rawFmt);
    }
    if (!fmt && !sink) {
        error = QStringLiteral("Could not determine output format");
        goto cleanup;
    }

    {
        if (!sink) {
            vstream = avformat_new_stream(fmt.get(), nullptr);
            astream = avformat_new_stream(fmt.get(), nullptr);
            if (!vstream || !astream) {
                error = QStringLiteral("Could not create output streams");
                goto cleanup;
            }
        }

        vctx.reset(avcodec_alloc_context3(vcodec));
        actx.reset(sink ? nullptr : avcodec_alloc_context3(acodec));
        if (!vctx || (!sink && !actx)) {
            error = QStringLiteral("Could not allocate encoders");
            goto cleanup;
        }

        vctx->width = outW;
        vctx->height = outH;
        vctx->pix_fmt = pickEncodePixFmt(vcodec, vdef->hw, vdef->pixFmt);
        vctx->time_base = frameTb;
        vctx->framerate = frameRate;
        vctx->gop_size = sink && settings.bakeGop > 0
            ? settings.bakeGop
            : qMax(1, static_cast<int>(std::llround(fpsValue * 2.0)));
        const bool vtH264 =
            vdef->hw == HwBackend::VideoToolbox && std::strncmp(vdef->id, "h264", 4) == 0;
        // MediaCodec: most Android encoders emit no B-frames whatever this says, and mediacodecenc
        // reads a zero here as licence to treat pts as dts — which is the only way the muxer gets a
        // usable timestamp, since MediaCodec reports none of its own.
        vctx->max_b_frames =
            (vdef->hw == HwBackend::Vaapi || vdef->hw == HwBackend::MediaCodec || vtH264
             || vdef->hasAlpha || sink)
                ? 0
                : 2;
        if (vdef->hw != HwBackend::None) {
            if (std::strncmp(vdef->id, "h264", 4) == 0)
                vctx->profile = AV_PROFILE_H264_HIGH;
            else if (std::strncmp(vdef->id, "h265", 4) == 0)
                vctx->profile = AV_PROFILE_HEVC_MAIN;
        }
        applySdrBt709Tags(vctx.get());
        if (sink || (fmt->oformat->flags & AVFMT_GLOBALHEADER))
            vctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

        // MediaCodec is a hardware backend with no hardware *device*: mediacodecenc takes plain
        // NV12 in system memory and manages its own codec instance, so there is nothing to create
        // and nothing to upload to.
        if (vdef->hw != HwBackend::None && hwDeviceType(vdef->hw) != AV_HWDEVICE_TYPE_NONE) {
            const AVHWDeviceType type = hwDeviceType(vdef->hw);
            // deviceAvailable() first, not just for the answer: it is the only VAAPI probe
            // that survives a host with no libva, where FFmpeg's stub asserts instead.
            // A codec id restored from settings can name an encoder this machine cannot run.
            const QByteArray hwDevice = encoderDeviceString(vdef->hw);
            AVBufferRef *rawDevice = nullptr;
            const bool deviceOk = drift::hwaccel::deviceAvailable(type, hwDevice)
                && av_hwdevice_ctx_create(&rawDevice, type,
                                          hwDevice.isEmpty() ? nullptr : hwDevice.constData(),
                                          nullptr, 0)
                    >= 0;
            hwDeviceCtx.reset(rawDevice);
            if (!deviceOk) {
                error = QStringLiteral("Could not create the %1 encoder device.")
                            .arg(QLatin1String(hwVendorName(vdef->hw)));
                goto cleanup;
            }
            vctx->hw_device_ctx = av_buffer_ref(hwDeviceCtx.get());
            if (isHardwarePixelFormat(vctx->pix_fmt)) {
                if (auto r = setupHwFrames(vctx.get(), hwDeviceCtx.get(), vctx->pix_fmt, outW, outH); !r) {
                    error = r.error();
                    goto cleanup;
                }
            }
        }

        applyVideoRateControl(vctx.get(), *vdef, settings);
        applyVideoPreset(vctx.get(), *vdef, settings);

        // The regular MP4 H.264 preset must be playable by common Windows/media
        // decoders. Explicitly constrain x264 to 8-bit 4:2:0 High profile: relying
        // on the encoder's default has produced High 4:4:4 Predictive stream
        // headers even for yuv420p output, which some players display as black.
        if (std::strcmp(vdef->id, "h264") == 0 && vctx->pix_fmt == AV_PIX_FMT_YUV420P) {
            vctx->profile = AV_PROFILE_H264_HIGH;
            av_opt_set(vctx->priv_data, "profile", "high", 0);
        }
        if (sink && settings.bakeGop > 0) {
            const QByteArray params =
                QStringLiteral("keyint=%1:min-keyint=%1:scenecut=0:bframes=0:open-gop=0")
                    .arg(settings.bakeGop)
                    .toUtf8();
            av_opt_set(vctx->priv_data, "x264-params", params.constData(), 0);
        }

        const AVSampleFormat audioFmt = sink ? AV_SAMPLE_FMT_NONE : pickSampleFmt(acodec);
        if (actx.get()) {
            actx->sample_fmt = audioFmt;
            actx->sample_rate = sampleRate;
            av_channel_layout_default(&actx->ch_layout, 2);
            if (!adef->lossless)
                actx->bit_rate = static_cast<int64_t>(qMax(32, settings.audioBitrateKbps)) * 1000;
            actx->time_base = AVRational{1, sampleRate};
            if (fmt->oformat->flags & AVFMT_GLOBALHEADER)
                actx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        }

        if (const int rc = avcodec_open2(vctx.get(), vcodec, nullptr); rc < 0) {
            const QString details = QStringLiteral("%1: %2 (%3x%4, %5, %6 fps)")
                                        .arg(QString::fromUtf8(vcodec->name), avErrorText(rc))
                                        .arg(outW)
                                        .arg(outH)
                                        .arg(QString::fromUtf8(av_get_pix_fmt_name(vctx->pix_fmt)
                                                                   ? av_get_pix_fmt_name(vctx->pix_fmt)
                                                                   : "unknown"))
                                        .arg(fpsValue, 0, 'g', 6);
            if (vdef->hw == HwBackend::MediaCodec) {
                // No driver to blame on a phone: the device advertises a maximum size and a fixed
                // pool of codec instances, and a refusal is nearly always one of those two.
                error = QStringLiteral("Could not open the %1 encoder. This device may not support "
                                       "this resolution, or another app is using the encoder.")
                            .arg(hwEncoderLabel(*vdef));
            } else if (vdef->hw == HwBackend::Nvenc && !nvencEncoderOpens(vcodec)) {
                error = QStringLiteral("Could not open the %1 encoder. The NVIDIA driver is too old, "
                                       "or this GPU cannot encode this format.")
                            .arg(hwEncoderLabel(*vdef));
            } else if (vdef->hw != HwBackend::None) {
                error = QStringLiteral(
                            "Could not open the %1 encoder. Check that the GPU driver supports this "
                            "resolution.")
                            .arg(hwEncoderLabel(*vdef));
            } else {
                error = QStringLiteral("Could not open the video encoder");
            }
            error += QStringLiteral(" [%1]").arg(details);
            goto cleanup;
        }
        if (actx.get()) {
            if (const int rc = avcodec_open2(actx.get(), acodec, nullptr); rc < 0) {
                error = QStringLiteral("Could not open the audio encoder [%1: %2]")
                            .arg(QString::fromUtf8(acodec->name), avErrorText(rc));
                goto cleanup;
            }

            avcodec_parameters_from_context(vstream->codecpar, vctx.get());
            avcodec_parameters_from_context(astream->codecpar, actx.get());
            vstream->time_base = vctx->time_base;
            astream->time_base = actx->time_base;
        } else if (sink->onStart) {
            sink->onStart(QByteArray(reinterpret_cast<const char *>(vctx->extradata),
                                     vctx->extradata_size));
        }

        const int frameSize = actx && actx->frame_size > 0 ? actx->frame_size : 1024;
        const AVPixelFormat outPixFmt = vctx->pix_fmt;
        const AVPixelFormat swPixFmt =
            isHardwarePixelFormat(outPixFmt) ? AV_PIX_FMT_NV12 : outPixFmt;
        const bool hwUpload = isHardwarePixelFormat(outPixFmt);

        if (fmt && !(fmt->oformat->flags & AVFMT_NOFILE)) {
            if (const int rc = avio_open(&fmt->pb, outUtf8.constData(), AVIO_FLAG_WRITE); rc < 0) {
                error = QStringLiteral("Could not open the output file: %1").arg(avErrorText(rc));
                goto cleanup;
            }
        }

        if (fmt.get()) {
            if (settings.embedChapters)
                attachChapters(fmt.get(), project, rangeStartUs, rangeEndUs);
            if (avformat_write_header(fmt.get(), nullptr) < 0) {
                error = QStringLiteral("Could not write the file header");
                goto cleanup;
            }
            headerWritten = true;
        }

        const bool forceCpuSws = qEnvironmentVariableIsSet("DRIFT_EXPORT_SWSCALE")
                                 && qgetenv("DRIFT_EXPORT_SWSCALE") != "0";
        const bool useGpuNv12 = !forceCpuSws && GpuCompositor::isAvailable()
            && (swPixFmt == AV_PIX_FMT_NV12 || swPixFmt == AV_PIX_FMT_YUV420P) && (outW % 2 == 0)
            && (outH % 2 == 0);

        if (!useGpuNv12) {
            // Lanczos when down/upscaling; bicubic is enough for a pure format convert.
            const int swsFlags = (canvasW != outW || canvasH != outH) ? SWS_LANCZOS : SWS_BICUBIC;
            sws.reset(sws_getContext(canvasW, canvasH, AV_PIX_FMT_RGBA, outW, outH, swPixFmt, swsFlags,
                                     nullptr, nullptr, nullptr));
            if (!sws) {
                error = QStringLiteral("Could not create the scaler");
                goto cleanup;
            }
            if (!configureExportSws(sws.get())) {
                error = QStringLiteral("Could not configure export colour conversion");
                goto cleanup;
            }
        }

        pkt.reset(av_packet_alloc());
        vframe.reset(av_frame_alloc());
        aframe.reset(sink ? nullptr : av_frame_alloc());
        if (hwUpload)
            hwframe.reset(av_frame_alloc());
        if (!pkt || !vframe || (!sink && !aframe) || (hwUpload && !hwframe)) {
            error = QStringLiteral("Out of memory");
            goto cleanup;
        }

        vframe->format = swPixFmt;
        vframe->width = outW;
        vframe->height = outH;
        if (av_frame_get_buffer(vframe.get(), 32) < 0) {
            error = QStringLiteral("Could not allocate the video frame");
            goto cleanup;
        }

        if (aframe.get()) {
            aframe->format = audioFmt;
            aframe->sample_rate = sampleRate;
            av_channel_layout_copy(&aframe->ch_layout, &actx->ch_layout);
            aframe->nb_samples = frameSize;
            if (av_frame_get_buffer(aframe.get(), 0) < 0) {
                error = QStringLiteral("Could not allocate the audio frame");
                goto cleanup;
            }
        }

        // Preview and export share ClipReaderPool's readers, so this is what keeps an
        // Android encode off the MediaCodec surface path — where the driver, not Drift,
        // decides the YUV->RGB matrix. Scoped to the whole encode; a no-op elsewhere.
        drift::MediaCodecSurfaceDecodeBlock noSurfaceDecode;

        FrameCompositor compositor;
        compositor.setProject(&project);
        constexpr int kBakeOwner = 1;
        struct BakeRelease
        {
            std::shared_ptr<drift::BakeReaderPool> pool;
            ~BakeRelease()
            {
                if (pool)
                    for (int s = 0; s < kPreviewStreamCount; ++s)
                        pool->release(kBakeOwner * kPreviewStreamCount + s);
            }
        } bakeRelease;
        if (settings.useBakes && settings.bakes) {
            compositor.setBakeSource(settings.bakes, kBakeOwner);
            bakeRelease.pool = settings.bakes;
        }
        AudioMixer mixer;
        if (!sink) {
            mixer.setProject(&project);
            mixer.primeSpatialRoom(rangeStartUs, sampleRate);
        }

        std::vector<float> audioBuffer;
        int64_t audioSamplesGenerated = 0;
        int64_t audioPts = 0;

        auto flushAudioFrames = [&](bool drainAll) -> bool {
            while (static_cast<int64_t>(audioBuffer.size()) >= static_cast<int64_t>(frameSize) * 2) {
                if (av_frame_make_writable(aframe.get()) < 0) {
                    error = QStringLiteral("Audio frame not writable");
                    return false;
                }
                aframe->nb_samples = frameSize;
                fillAudioFrame(aframe.get(), audioFmt, audioBuffer.data(), frameSize);
                aframe->pts = audioPts;
                audioPts += frameSize;
                if (auto r = encodeWriteFrame(fmt.get(), actx.get(), astream, aframe.get(), pkt.get()); !r) {
                    error = r.error();
                    return false;
                }
                audioBuffer.erase(audioBuffer.begin(), audioBuffer.begin() + frameSize * 2);
            }
            if (drainAll && !audioBuffer.empty()) {
                const int remaining = static_cast<int>(audioBuffer.size() / 2);
                if (av_frame_make_writable(aframe.get()) < 0) {
                    error = QStringLiteral("Audio frame not writable");
                    return false;
                }
                aframe->nb_samples = remaining;
                fillAudioFrame(aframe.get(), audioFmt, audioBuffer.data(), remaining);
                aframe->pts = audioPts;
                audioPts += remaining;
                if (auto r = encodeWriteFrame(fmt.get(), actx.get(), astream, aframe.get(), pkt.get()); !r) {
                    error = r.error();
                    return false;
                }
                audioBuffer.clear();
            }
            return true;
        };

        // `ready` is a hardware frame the caller already filled — the CUDA export path, which
        // writes the encoder's surface straight from the compositor's GL textures. Everyone
        // else hands over nothing and pays for the system-memory round trip below.
        auto sendVideoAndAudio = [&](int64_t pts, AVFrame *ready = nullptr) -> bool {
            AVFrame *encodeFrame = ready;
            if (!encodeFrame) {
                applySdrBt709Tags(vframe.get());
                vframe->pts = pts;
                encodeFrame = vframe.get();
                if (hwUpload) {
                    av_frame_unref(hwframe.get());
                    if (av_hwframe_get_buffer(vctx->hw_frames_ctx, hwframe.get(), 0) < 0) {
                        error = QStringLiteral("Could not allocate a hardware frame");
                        return false;
                    }
                    if (av_hwframe_transfer_data(hwframe.get(), vframe.get(), 0) < 0) {
                        error = QStringLiteral("Could not upload a frame to the encoder");
                        return false;
                    }
                    applySdrBt709Tags(hwframe.get());
                    hwframe->pts = pts;
                    encodeFrame = hwframe.get();
                }
            }
            if (auto r = encodeWriteFrame(fmt.get(), vctx.get(), vstream, encodeFrame, pkt.get(), sink); !r) {
                error = r.error();
                return false;
            }
            if (sink)
                return true;

            const int64_t targetSamples =
                qMin(totalAudioSamples,
                     ((pts + 1) * static_cast<int64_t>(sampleRate) * frameRate.den) / frameRate.num);
            const int need = static_cast<int>(targetSamples - audioSamplesGenerated);
            if (need > 0) {
                const size_t base = audioBuffer.size();
                audioBuffer.resize(base + static_cast<size_t>(need) * 2);
                const drift::TimeUs audioStartUs = rangeStartUs
                    + static_cast<drift::TimeUs>(
                        (static_cast<int64_t>(audioSamplesGenerated) * drift::kUsPerSecond)
                        / sampleRate);
                mixer.mix(audioStartUs, need, sampleRate, audioBuffer.data() + base);
                audioSamplesGenerated = targetSamples;
            }
            return flushAudioFrames(false);
        };

        FrameCompositor::RenderOptions composeOptions;
        if (outH < projH) {
            composeOptions.previewScale = double(outH) / double(projH);
        } else if (renderAtOutput) {
            composeOptions.previewScale = double(outH) / double(projH);
            composeOptions.maxScale = composeOptions.previewScale;
        }
        composeOptions.readAheadUs = static_cast<drift::TimeUs>(
            std::llround(2.0 * 1e6 * frameRate.den / frameRate.num));
        composeOptions.useBakes = settings.useBakes;
        composeOptions.exporting = true;
        composeOptions.frameDurationUs = static_cast<drift::TimeUs>(
            std::llround(1e6 * frameRate.den / frameRate.num));

        std::vector<uint8_t> nv12Y;
        std::vector<uint8_t> nv12Uv;
        if (useGpuNv12 && swPixFmt == AV_PIX_FMT_YUV420P) {
            nv12Y.resize(size_t(outW) * size_t(outH));
            nv12Uv.resize(size_t(outW) * size_t(outH / 2));
        }

        struct InflightNv12
        {
            int slot = 0;
            int64_t pts = 0;
            drift::TimeUs timeUs = 0;
            bool packed = false;
        };
        InflightNv12 inflight[GpuCompositor::kExportNv12Slots];
        int inflightCount = 0;

        // NVENC's frame can be filled from the compositor's own GL textures, which skips a
        // full-frame readback into system memory and the matching upload back to the card —
        // two copies of every frame, on a path where nothing ever looks at the CPU pixels.
        // Only NVENC: it is the one encoder whose surfaces are CUDA memory the GL interop can
        // reach. Latches off on the first refusal and the export finishes the ordinary way.
        // The GL vendor matters as much as the encoder: CUDA can only register textures that
        // live on its own GPU, so on a hybrid machine compositing on the integrated one the
        // registration cannot succeed and every frame would pay for a composite it throws away.
        bool cudaExport = useGpuNv12 && hwUpload && vdef->hw == HwBackend::Nvenc
            && swPixFmt == AV_PIX_FMT_NV12 && outPixFmt == AV_PIX_FMT_CUDA
            && GpuCompositor::status().vendor.contains(QStringLiteral("NVIDIA"), Qt::CaseInsensitive);

        auto consumeNv12Head = [&]() -> bool {
            const InflightNv12 job = inflight[0];
            for (int i = 0; i < inflightCount - 1; ++i)
                inflight[i] = inflight[i + 1];
            --inflightCount;

            bool packed = job.packed;
            if (cudaExport && packed) {
                av_frame_unref(hwframe.get());
                if (av_hwframe_get_buffer(vctx->hw_frames_ctx, hwframe.get(), 0) < 0) {
                    error = QStringLiteral("Could not allocate a hardware frame");
                    return false;
                }
                if (GpuCompositor::finishExportNv12ToCuda(job.slot, hwframe.get())) {
                    applySdrBt709Tags(hwframe.get());
                    hwframe->pts = job.pts;
                    return sendVideoAndAudio(job.pts, hwframe.get());
                }
                // The planes were never packed for readback, so this frame has to be composed
                // again the ordinary way rather than salvaged out of the PBO. Every frame after
                // it is packed for readback from the start.
                av_frame_unref(hwframe.get());
                cudaExport = false;
                GpuScene retry;
                if (!compositor.buildSceneAt(job.timeUs, composeOptions, &retry)) {
                    retry = GpuScene{};
                    retry.canvasSize = QSize(outW, outH);
                    retry.backgroundColor = Qt::black;
                }
                packed = GpuCompositor::beginExportNv12(retry, outW, outH, job.slot);
            }

            if (av_frame_make_writable(vframe.get()) < 0) {
                error = QStringLiteral("Video frame not writable");
                return false;
            }

            bool mapped = false;
            if (packed) {
                if (swPixFmt == AV_PIX_FMT_NV12) {
                    mapped = GpuCompositor::finishExportNv12(job.slot, vframe->data[0],
                                                             vframe->linesize[0], vframe->data[1],
                                                             vframe->linesize[1], outW, outH);
                } else {
                    mapped = GpuCompositor::finishExportNv12(job.slot, nv12Y.data(), outW,
                                                             nv12Uv.data(), outW, outW, outH);
                    if (mapped)
                        nv12ToYuv420p(nv12Y.data(), outW, nv12Uv.data(), outW, vframe.get());
                }
            }
            if (!mapped) {
                if (vdef->hasAlpha)
                    fillTransparentFrame(vframe.get());
                else
                    fillLimitedBlackFrame(vframe.get());
            }

            return sendVideoAndAudio(job.pts);
        };

        for (int64_t i = 0; i < totalFrames; ++i) {
            if (onProgress && !onProgress(static_cast<double>(i) / static_cast<double>(totalFrames))) {
                cancelled = true;
                break;
            }

            const drift::TimeUs t = rangeStartUs + static_cast<drift::TimeUs>(
                std::llround(static_cast<double>(i) * 1e6 * frameRate.den / frameRate.num));

            if (useGpuNv12) {
                if (inflightCount == GpuCompositor::kExportNv12Slots) {
                    if (!consumeNv12Head())
                        goto cleanup;
                }

                GpuScene scene;
                if (!compositor.buildSceneAt(t, composeOptions, &scene)) {
                    scene = GpuScene{};
                    scene.canvasSize = QSize(outW, outH);
                    scene.backgroundColor = Qt::black;
                }

                const int slot = int(i % GpuCompositor::kExportNv12Slots);
                const bool packed =
                    GpuCompositor::beginExportNv12(scene, outW, outH, slot, cudaExport);
                inflight[inflightCount++] = InflightNv12{slot, i, t, packed};
                continue;
            }

            QImage img = renderAtOutput || !settings.useBakes ? compositor.compositeAt(t, composeOptions)
                                                                  : compositor.compositeAt(t);
            if (img.isNull()) {
                img = QImage(canvasW, canvasH, QImage::Format_RGBA8888);
                img.fill(vdef->hasAlpha ? Qt::transparent : Qt::black);
            } else if (img.format() != QImage::Format_RGBA8888) {
                img = img.convertToFormat(QImage::Format_RGBA8888);
            }
            if (img.width() != canvasW || img.height() != canvasH)
                img = img.scaled(canvasW, canvasH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

            if (av_frame_make_writable(vframe.get()) < 0) {
                error = QStringLiteral("Video frame not writable");
                goto cleanup;
            }
            {
                const uint8_t *srcData[4] = {img.constBits(), nullptr, nullptr, nullptr};
                const int srcStride[4] = {static_cast<int>(img.bytesPerLine()), 0, 0, 0};
                sws_scale(sws.get(), srcData, srcStride, 0, canvasH, vframe->data, vframe->linesize);
            }
            if (!sendVideoAndAudio(i))
                goto cleanup;
        }

        if (useGpuNv12 && !cancelled) {
            while (inflightCount > 0) {
                if (!consumeNv12Head())
                    goto cleanup;
            }
        } else if (useGpuNv12) {
            while (inflightCount > 0) {
                const InflightNv12 job = inflight[0];
                for (int i = 0; i < inflightCount - 1; ++i)
                    inflight[i] = inflight[i + 1];
                --inflightCount;
                if (!job.packed)
                    continue;
                std::vector<uint8_t> dumpY(size_t(outW) * size_t(outH));
                std::vector<uint8_t> dumpUv(size_t(outW) * size_t(outH / 2));
                GpuCompositor::finishExportNv12(job.slot, dumpY.data(), outW, dumpUv.data(), outW,
                                                outW, outH);
            }
        }

        if (!cancelled) {
            if (sink) {
                if (auto r = encodeWriteFrame(nullptr, vctx.get(), nullptr, nullptr, pkt.get(), sink); !r) {
                    error = r.error();
                    goto cleanup;
                }
                ok = true;
                goto cleanup;
            }
            if (!flushAudioFrames(true))
                goto cleanup;
            if (auto r = encodeWriteFrame(fmt.get(), vctx.get(), vstream, nullptr, pkt.get()); !r) {
                error = r.error();
                goto cleanup;
            }
            if (auto r = encodeWriteFrame(fmt.get(), actx.get(), astream, nullptr, pkt.get()); !r) {
                error = r.error();
                goto cleanup;
            }
            if (av_write_trailer(fmt.get()) < 0) {
                error = QStringLiteral("Could not finalize the file");
                goto cleanup;
            }
            ok = true;
        } else if (sink) {
            // Frames the encoder already holds are still valid bake content.
            if (auto r = encodeWriteFrame(nullptr, vctx.get(), nullptr, nullptr, pkt.get(), sink); !r)
                error = r.error();
        }
    }

cleanup:
    sws.reset();
    hwframe.reset();
    vframe.reset();
    aframe.reset();
    pkt.reset();
    vctx.reset();
    actx.reset();
    hwDeviceCtx.reset();
    if (fmt && headerWritten && !ok && fmt->pb)
        av_write_trailer(fmt.get());
    fmt.reset();

    // A failed or cancelled run leaves a partial file at the destination. Best effort: the portal
    // may refuse the unlink, in which case the half-written file stays and the caller reports the
    // failure anyway.
    if (!ok && QFile::exists(outputPath))
        QFile::remove(outputPath);

    if (!ok)
        return std::unexpected(cancelled ? QStringLiteral("Export cancelled")
                                         : (error.isEmpty() ? QStringLiteral("Export failed") : error));
    return {};
}

Expected<QUrl> Exporter::publishToGallery(const QUrl &source, const QString &displayName)
{
#ifdef Q_OS_ANDROID
    // The scoped insert below (RELATIVE_PATH + IS_PENDING) is API 29. Publishing on 28 would mean
    // WRITE_EXTERNAL_STORAGE and a raw path into the shared volume — a permission this app
    // deliberately never asks for, for one release of Android.
    if (QNativeInterface::QAndroidApplication::sdkVersion() < 29)
        return std::unexpected(QStringLiteral("Saving to the gallery needs Android 10 or newer"));

    std::unique_ptr<QFile> encoded = AndroidUri::openForRead(source);
    if (!encoded)
        return std::unexpected(QStringLiteral("Could not read the exported file"));

    const QString mimeType =
        QMimeDatabase().mimeTypeForFile(displayName, QMimeDatabase::MatchExtension).name();
    const bool audio = mimeType.startsWith(QLatin1String("audio/"));
    // Marketplace downloads reach this too, and those can be stills. An image inserted into the
    // Video collection is a row the gallery will not show.
    const bool image = mimeType.startsWith(QLatin1String("image/"));

    QJniObject context = QNativeInterface::QAndroidApplication::context();
    QJniObject resolver =
        context.callObjectMethod("getContentResolver", "()Landroid/content/ContentResolver;");
    QJniObject collection = QJniObject::getStaticObjectField(
        audio ? "android/provider/MediaStore$Audio$Media"
              : image ? "android/provider/MediaStore$Images$Media"
                      : "android/provider/MediaStore$Video$Media",
        "EXTERNAL_CONTENT_URI", "Landroid/net/Uri;");
    if (!resolver.isValid() || !collection.isValid())
        return std::unexpected(QStringLiteral("Could not reach the media library"));

    const auto putString = [](QJniObject &values, const char *key, const QString &value) {
        values.callMethod<void>("put", "(Ljava/lang/String;Ljava/lang/String;)V",
                                QJniObject::fromString(QString::fromLatin1(key)).object<jstring>(),
                                QJniObject::fromString(value).object<jstring>());
    };
    const auto putInt = [](QJniObject &values, const char *key, jint value) {
        values.callMethod<void>(
            "put", "(Ljava/lang/String;Ljava/lang/Integer;)V",
            QJniObject::fromString(QString::fromLatin1(key)).object<jstring>(),
            QJniObject::callStaticObjectMethod("java/lang/Integer", "valueOf",
                                               "(I)Ljava/lang/Integer;", value)
                .object());
    };

    QJniObject values("android/content/ContentValues");
    putString(values, "_display_name", displayName);
    putString(values, "mime_type", mimeType);
    putString(values, "relative_path", audio ? QStringLiteral("Music/Drift")
                                       : image ? QStringLiteral("Pictures/Drift")
                                               : QStringLiteral("Movies/Drift"));
    // Pending until the bytes are there, so the gallery never shows a half-written video.
    putInt(values, "is_pending", 1);

    QJniObject item = resolver.callObjectMethod(
        "insert", "(Landroid/net/Uri;Landroid/content/ContentValues;)Landroid/net/Uri;",
        collection.object(), values.object());
    QJniEnvironment env;
    env.checkAndClearExceptions();
    if (!item.isValid())
        return std::unexpected(QStringLiteral("Could not add the export to the media library"));

    // Written through the resolver's own stream rather than QFile: Qt's content file engine gates
    // on Context.checkUriPermission, which reports nothing for a MediaStore row this app owns
    // outright and has been granted no explicit URI permission for.
    bool ok = false;
    QJniObject stream = resolver.callObjectMethod(
        "openOutputStream", "(Landroid/net/Uri;)Ljava/io/OutputStream;", item.object());
    if (!env.checkAndClearExceptions() && stream.isValid()) {
        constexpr jsize kChunk = 1 << 16;
        jbyteArray chunk = env->NewByteArray(kChunk);
        std::vector<char> buffer(kChunk);
        ok = true;
        for (;;) {
            const qint64 read = encoded->read(buffer.data(), kChunk);
            if (read == 0)
                break;
            if (read < 0) {
                ok = false;
                break;
            }
            env->SetByteArrayRegion(chunk, 0, static_cast<jsize>(read),
                                    reinterpret_cast<const jbyte *>(buffer.data()));
            stream.callMethod<void>("write", "([BII)V", chunk, jint(0), static_cast<jint>(read));
            if (env.checkAndClearExceptions()) {
                ok = false;
                break;
            }
        }
        env->DeleteLocalRef(chunk);
        stream.callMethod<void>("close", "()V");
        if (env.checkAndClearExceptions())
            ok = false;
    }

    if (ok) {
        QJniObject done("android/content/ContentValues");
        putInt(done, "is_pending", 0);
        resolver.callMethod<jint>("update",
                                  "(Landroid/net/Uri;Landroid/content/ContentValues;"
                                  "Ljava/lang/String;[Ljava/lang/String;)I",
                                  item.object(), done.object(), static_cast<jstring>(nullptr),
                                  static_cast<jobjectArray>(nullptr));
        env.checkAndClearExceptions();
        return QUrl(item.toString());
    }

    resolver.callMethod<jint>("delete", "(Landroid/net/Uri;Ljava/lang/String;[Ljava/lang/String;)I",
                              item.object(), static_cast<jstring>(nullptr),
                              static_cast<jobjectArray>(nullptr));
    env.checkAndClearExceptions();
    return std::unexpected(QStringLiteral("Could not write the export to the media library"));
#else
    Q_UNUSED(source);
    Q_UNUSED(displayName);
    return QUrl();
#endif
}
