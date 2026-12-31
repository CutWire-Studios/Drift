#pragma once

#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <QByteArray>

#include <functional>
#include <memory>

#include "core/base/Expected.h"
#include "core/base/Time.h"

namespace drift {
class Project;
}

// Named scale targets used by the simple downscale chips. Resolution is derived
// from the project's aspect ratio so export never distorts.
struct ExportScalePreset
{
    QString id;
    QString label;
    int targetHeight = 0; // 0 = keep project height
    int videoBitrateKbps = 12000;
};

struct AVPacket;

namespace drift {
class BakeReaderPool;
}

// Upper bound for a hand-typed export frame rate; anything above is clamped.
inline constexpr int kMaxExportFps = 480;

// Full encode settings passed from the export dialog.
struct ExportSettings
{
    int targetHeight = 0; // 0 = keep project height
    // Output frame rate. 0 = follow the project fps. Rational so NTSC rates
    // (24000/1001, 30000/1001, 60000/1001) round-trip exactly.
    int fpsNum = 0;
    int fpsDen = 1;
    QString videoCodecId = QStringLiteral("h264");
    QString rateControl = QStringLiteral("crf"); // "crf" | "bitrate"
    int crf = 18;
    int videoBitrateKbps = 12000;
    QString videoPreset = QStringLiteral("medium");
    QString audioCodecId = QStringLiteral("aac");
    int audioBitrateKbps = 192;
    bool audioOnly = false;
    bool gifExport = false;
    // Write timeline bookmarks inside the exported range as container chapters (when the container supports them).
    bool embedChapters = true;
    QString metadataTitle;
    QString metadataArtist;
    QString metadataAlbum;
    QString metadataComment;
    // Optional export slice on the timeline. Both zero = encode the full project.
    drift::TimeUs startUs = 0;
    drift::TimeUs endUs = 0;
    // Read baked ranges instead of compositing them. Range baking turns it off.
    bool useBakes = true;
    // Where the baked frames come from when useBakes is on; null renders everything live.
    std::shared_ptr<drift::BakeReaderPool> bakes;
    // Receives the encoded video instead of a file: software x264 only, no audio, no muxer. The
    // encoder runs with a global header, so onStart gets the avcC extradata right after it opens.
    // Packets arrive in decode order; onPacket returning false cancels the run.
    struct PacketSink
    {
        std::function<void(const QByteArray &extradata)> onStart;
        std::function<bool(const AVPacket *pkt)> onPacket;
    };
    std::shared_ptr<PacketSink> packetSink;
    // With a packetSink: a fixed closed GOP of exactly this many frames, no B-frames, no scenecuts.
    int bakeGop = 0;
};

// The range export renders: settings' range clamped to the project, or, when unset, the span of
// clips that output picture or sound. On failure both ends are 0 and *errorOut says why.
void resolveExportRange(const drift::Project &project, const ExportSettings &settings, drift::TimeUs *startUsOut,
                        drift::TimeUs *endUsOut, QString *errorOut);

// How long the file export renders is: the resolved range's length, or the project's duration when
// the range can't be resolved. An audio-only export of the whole project can run up to a few
// seconds longer, until its effect tails have died away.
drift::TimeUs renderedDurationUs(const drift::Project &project, const ExportSettings &settings);

// A file-size forecast for the export dialog. `approximate` is set when the number rests on a
// bits-per-pixel heuristic (constant-quality mode) rather than a target bitrate.
struct ExportSizeEstimate
{
    qint64 bytes = 0;
    bool approximate = false;
};

// WYSIWYG exporter: encodes frames straight from FrameCompositor and audio from
// AudioMixer, so the exported file matches the preview exactly (single compositor).
class Exporter
{
public:
    // Called with progress in [0,1]; return false to cancel the export.
    using ProgressFn = std::function<bool(double)>;

    static const QList<ExportScalePreset> &scalePresets();
    static const ExportScalePreset *scalePresetById(const QString &id);
    // Whether an export at `targetHeight` (0: project height) renders above project size, which
    // is where range bakes are not read. False past the driver's texture limit: sws upscales there.
    static bool rendersAboveProjectSize(int projW, int projH, int targetHeight);

    // HandBrake-like catalogs; `available` is libav encoder presence, and for hardware
    // entries also a successful device probe. Hardware backends that cannot exist on
    // this OS are omitted from the list; videoCodecById still returns them.
    static QVariantList videoCodecs();
    static QVariantList audioCodecs();
    static QVariantMap videoCodecById(const QString &id);
    static QVariantMap audioCodecById(const QString &id);

    // Preferred container extension for a video+audio pair (mp4 / webm / mkv).
    static QString preferredContainer(const QString &videoCodecId, const QString &audioCodecId);
    // Standalone audio muxer (m4a / mp3 / opus / ac3 / flac).
    static QString preferredAudioOnlyContainer(const QString &audioCodecId);
    static QStringList saveFilters(const QString &container, bool audioOnly = false);
    static QString defaultSuffix(const QString &container, bool audioOnly = false);

    // Downscale chip options for the current project size (no upscale).
    static QVariantList scaleOptions(int projectWidth, int projectHeight);

    // Frame rate choices for the export dialog; the first entry follows `projectFps`.
    static QVariantList frameRateOptions(int projectFps);

    // Output picture size for a target height (0: project height), as the encoder will see it.
    static QSize scaledSize(int projectWidth, int projectHeight, int targetHeight);

    // Forecast of the file size for `seconds` of output at outW x outH and `fps`. Bitrate mode is
    // bitrate x time; constant-quality mode multiplies a per-codec bits-per-pixel guess by the
    // pixel rate, so it is only as good as "typical" footage. Zero bytes for GIF, whose palette
    // coding has no usable model.
    static ExportSizeEstimate estimateSize(const ExportSettings &settings, int outW, int outH, double fps,
                                           double seconds);

    static bool gifAvailable();

    static ExportSettings defaultSettings();
    static ExportSettings settingsFromMap(const QVariantMap &map);

    // Holds the process in the foreground for as long as it exists: an Android foreground service
    // with a progress notification, plus FLAG_KEEP_SCREEN_ON. Without one, a backgrounded process
    // is frozen and then killed, and a multi-minute render or ML pass is gone with nothing to
    // resume from — so any job of that length wants one, not just the encode. Refcounted, so an
    // outer hold spanning the copy into the user's document is not dropped when Exporter::run's own
    // inner hold ends; the outermost hold's `title` is the one the notification shows. Constructing
    // it on desktop does nothing at all.
    class BackgroundHold
    {
    public:
        // `cancellable` puts a Cancel action on the notification. Only the outermost hold's value
        // counts, and only a job that actually polls cancelRequested() should pass true — the
        // action stops nothing on its own.
        explicit BackgroundHold(const QString &title, bool cancellable = false);
        ~BackgroundHold();
        BackgroundHold(const BackgroundHold &) = delete;
        BackgroundHold &operator=(const BackgroundHold &) = delete;

        // Progress in whole percent, clamped to 0..100. Static because the code that knows the
        // percentage is rarely the code holding the outermost hold; repeats are dropped rather
        // than re-posting the same notification once per frame.
        static void setPercent(int percent);

        // True once the notification's Cancel action has been tapped. Cleared when the outermost
        // hold is taken, so it never carries into the next job. Always false off Android.
        static bool cancelRequested();
    };

    // Whether the export would miss 3D scenes whose code has not been allowed to run on this device;
    // run() then fails with sceneCodeMessage().
    static bool needsSceneCode(const drift::Project &project, const ExportSettings &settings);
    static QString sceneCodeMessage();

    // `outputPath` is a filesystem path, or — on Android — the fully encoded content:// URI of a
    // document the save picker created (AndroidUri::filePath of what FileDialogs returned).
    [[nodiscard]] static Expected<> run(const drift::Project &project, const ExportSettings &settings,
                                        const QString &outputPath, const ProgressFn &onProgress = {});

    // Copies a finished export into the shared Movies (or Music) collection and returns the
    // MediaStore URI it now lives at, so the gallery and the share sheet can see it: a file left
    // in app storage is reachable from neither. Always an empty url on desktop, where an export
    // already lands wherever the user pointed it.
    [[nodiscard]] static Expected<QUrl> publishToGallery(const QUrl &source, const QString &displayName);
};
