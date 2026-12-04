#pragma once

#include "core/base/Expected.h"
#include "core/base/Time.h"
#include "core/project/media/SourceLab.h"

#include <QAtomicInt>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QRectF>
#include <QSharedPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QTimer>
#include <QVariantMap>

#include <limits>

class AppController;

namespace drift {
struct MediaAsset;
}

struct MediaInfo;

// The edit recipe as QML reads it: seconds, with the defaults a missing recipe reads as.
struct SourceLabRecipe
{
    Q_GADGET
    Q_PROPERTY(double trimIn MEMBER trimIn FINAL)
    Q_PROPERTY(double trimOut MEMBER trimOut FINAL)
    Q_PROPERTY(QRectF crop MEMBER crop FINAL)
    Q_PROPERTY(QString aspect MEMBER aspect FINAL)
    Q_PROPERTY(double speed MEMBER speed FINAL)
    Q_PROPERTY(bool keepPitch MEMBER keepPitch FINAL)
    Q_PROPERTY(double gainDb MEMBER gainDb FINAL)
    Q_PROPERTY(double normalizeLufs MEMBER normalizeLufs FINAL)
    Q_PROPERTY(bool denoise MEMBER denoise FINAL)
    Q_PROPERTY(bool stabilize MEMBER stabilize FINAL)
    Q_PROPERTY(QString decompressModel MEMBER decompressModel FINAL)
    Q_PROPERTY(QString upscaleModel MEMBER upscaleModel FINAL)
public:
    double trimIn = 0.0;
    // -1 = to the end.
    double trimOut = -1.0;
    QRectF crop{0, 0, 1, 1};
    QString aspect = QStringLiteral("free");
    double speed = 1.0;
    bool keepPitch = true;
    double gainDb = 0.0;
    double normalizeLufs = std::numeric_limits<double>::quiet_NaN();
    bool denoise = false;
    bool stabilize = false;
    QString decompressModel;
    QString upscaleModel;
    bool operator==(const SourceLabRecipe &) const = default;
};

// What apply() would do, as plan() reports it. Keys that a plan leaves out read as these defaults.
struct SourceLabPlan
{
    Q_GADGET
    Q_PROPERTY(bool encode MEMBER encode FINAL)
    Q_PROPERTY(bool streamCopy MEMBER streamCopy FINAL)
    Q_PROPERTY(double snappedIn MEMBER snappedIn FINAL)
    Q_PROPERTY(QStringList steps MEMBER steps FINAL)
    Q_PROPERTY(double outputDuration MEMBER outputDuration FINAL)
    Q_PROPERTY(double enhanceSeconds MEMBER enhanceSeconds FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
public:
    bool encode = false;
    bool streamCopy = false;
    double snappedIn = 0.0;
    QStringList steps;
    double outputDuration = 0.0;
    // -1 when there is no enhance step or its time is unknown.
    double enhanceSeconds = -1.0;
    QString error;
    bool operator==(const SourceLabPlan &) const = default;
};

// The file settings of an export: the Export options section builds one for plan() and apply().
struct SourceLabExportOptions
{
    Q_GADGET
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(bool streamCopy MEMBER streamCopy FINAL)
    Q_PROPERTY(QString container MEMBER container FINAL)
    Q_PROPERTY(QString videoCodec MEMBER videoCodec FINAL)
    Q_PROPERTY(int crf MEMBER crf FINAL)
    Q_PROPERTY(int maxHeight MEMBER maxHeight FINAL)
    Q_PROPERTY(int audioBitrateKbps MEMBER audioBitrateKbps FINAL)
    Q_PROPERTY(int wavBitDepth MEMBER wavBitDepth FINAL)
public:
    QString path;
    bool streamCopy = false;
    QString container;
    QString videoCodec;
    int crf = -1;
    int maxHeight = 0;
    int audioBitrateKbps = 0;
    int wavBitDepth = 16;
    bool operator==(const SourceLabExportOptions &) const = default;
};

struct SourceLabAutoSplitOptions
{
    Q_GADGET
    Q_PROPERTY(double threshold MEMBER threshold FINAL)
    Q_PROPERTY(double minSceneSeconds MEMBER minSceneSeconds FINAL)
public:
    double threshold = 0.0;
    double minSceneSeconds = 0.0;
    bool operator==(const SourceLabAutoSplitOptions &) const = default;
};

// Per-source ranges, markers and ratings (persisted, undoable) plus the transient edit recipe
// Source Lab builds up. Reached from QML as EditorState.sourceLab.
class SourceLabController : public QObject
{
    friend class AppController;

    Q_OBJECT

    Q_PROPERTY(QString currentAssetId READ currentAssetId NOTIFY currentAssetIdChanged FINAL)
    Q_PROPERTY(QString name READ name NOTIFY assetChanged FINAL)
    Q_PROPERTY(QString kind READ kind NOTIFY assetChanged FINAL)
    Q_PROPERTY(double durationSeconds READ durationSeconds NOTIFY assetChanged FINAL)
    Q_PROPERTY(double fps READ fps NOTIFY assetChanged FINAL)
    Q_PROPERTY(int width READ width NOTIFY assetChanged FINAL)
    Q_PROPERTY(int height READ height NOTIFY assetChanged FINAL)
    Q_PROPERTY(bool hasAudio READ hasAudio NOTIFY assetChanged FINAL)
    Q_PROPERTY(int rating READ rating NOTIFY assetChanged FINAL)
    // Sorted by in.
    Q_PROPERTY(QList<drift::SourceRange> ranges READ ranges NOTIFY rangesChanged FINAL)
    // Sorted by time.
    Q_PROPERTY(QList<drift::SourceMarker> markers READ markers NOTIFY markersChanged FINAL)
    Q_PROPERTY(SourceLabRecipe recipe READ recipe NOTIFY recipeChanged FINAL)
    // Only trim and crop can differ from the defaults, so applying needs no re-encode.
    Q_PROPERTY(bool recipeIsPureTrimCrop READ recipeIsPureTrimCrop NOTIFY recipeChanged FINAL)
    // The recipe differs from what the asset already is (its stored trim and crop, defaults elsewhere).
    Q_PROPERTY(bool recipeDirty READ recipeDirty NOTIFY recipeChanged FINAL)
    // Apply and auto-split run one at a time. progress is 0..1, etaSeconds -1 when unknown (it is
    // only estimated for enhance), lastError empty after a success or a cancel.
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged FINAL)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY progressChanged FINAL)
    Q_PROPERTY(double etaSeconds READ etaSeconds NOTIFY progressChanged FINAL)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged FINAL)
    // A renderPreviewSegment job is running.
    Q_PROPERTY(bool previewBusy READ previewBusy NOTIFY previewBusyChanged FINAL)
    // What the Output panel can offer: restore models installed, a vid.stab build, the denoise model.
    Q_PROPERTY(bool enhanceAvailable READ enhanceAvailable NOTIFY availabilityChanged FINAL)
    Q_PROPERTY(bool stabilizeAvailable READ stabilizeAvailable NOTIFY availabilityChanged FINAL)
    Q_PROPERTY(bool denoiseAvailable READ denoiseAvailable NOTIFY availabilityChanged FINAL)

public:
    explicit SourceLabController(AppController *app, QObject *parent = nullptr);
    ~SourceLabController() override;

    // Never serialized; one per asset id for the session.
    struct SourceRecipe
    {
        QRectF crop{0, 0, 1, 1};
        QString aspect = QStringLiteral("free");
        double speed = 1.0;
        bool keepPitch = true;
        double gainDb = 0.0;
        double normalizeLufs = std::numeric_limits<double>::quiet_NaN();
        bool denoise = false;
        bool stabilize = false;
        QString decompressModel;
        QString upscaleModel;
        drift::TimeUs trimInUs = 0;
        drift::TimeUs trimOutUs = -1;
    };

    QString currentAssetId() const { return m_assetId; }
    QString name() const;
    QString kind() const;
    double durationSeconds() const;
    double fps() const;
    int width() const;
    int height() const;
    bool hasAudio() const;
    int rating() const;
    QList<drift::SourceRange> ranges() const { return m_ranges; }
    QList<drift::SourceMarker> markers() const { return m_markers; }
    SourceLabRecipe recipe() const;
    bool recipeIsPureTrimCrop() const;
    bool recipeDirty() const;
    bool busy() const { return m_busy; }
    double progress() const { return m_progress; }
    QString status() const { return m_status; }
    double etaSeconds() const;
    QString lastError() const { return m_lastError; }
    bool previewBusy() const { return m_previewBusy; }
    bool enhanceAvailable() const;
    bool stabilizeAvailable() const;
    bool denoiseAvailable() const;

    Q_INVOKABLE bool load(const QString &assetId);
    Q_INVOKABLE void clear();

    Q_INVOKABLE QString addRange(double inSeconds, double outSeconds);
    Q_INVOKABLE bool updateRange(const QString &id, double inSeconds, double outSeconds);
    Q_INVOKABLE bool setRangeRating(const QString &id, int rating);
    Q_INVOKABLE bool renameRange(const QString &id, const QString &name);
    Q_INVOKABLE bool setRangeNote(const QString &id, const QString &note);
    Q_INVOKABLE bool removeRange(const QString &id);
    // Swaps the whole list in one undo step. A missing id gets a fresh one, and entries that are
    // empty after clamping are dropped.
    Q_INVOKABLE bool replaceRanges(const QList<drift::SourceRange> &ranges);

    Q_INVOKABLE QString addMarker(double timeSeconds);
    Q_INVOKABLE bool moveMarker(const QString &id, double timeSeconds);
    Q_INVOKABLE bool renameMarker(const QString &id, const QString &name);
    Q_INVOKABLE bool setMarkerNote(const QString &id, const QString &note);
    Q_INVOKABLE bool removeMarker(const QString &id);

    Q_INVOKABLE bool setAssetRating(int rating);

    // The sample boundary nearest `seconds` (within +/- windowSeconds) where the audio crosses
    // zero, for clicks-free cuts; `seconds` itself when there is none or nothing decodes.
    Q_INVOKABLE double nearestZeroCrossing(double seconds, double windowSeconds = 0.02) const;

    // One sub-clip per range, all in a single undo step. Returns the new asset ids.
    Q_INVOKABLE QStringList makeSubclips(const QStringList &rangeIds);

    Q_INVOKABLE bool setRecipeValue(const QString &key, const QVariant &value);
    // section: trim, crop, speed, audio, stabilize, enhance or all.
    Q_INVOKABLE void resetRecipe(const QString &section);

    // Puts the current recipe into effect. mode: "replace" (the asset becomes the result, its
    // timeline clips, ranges and markers rebased onto it, one undo step), "copy" (the result is a
    // new "<name> (edited)" bin item) or "export" (written to exportOptions.path, the project
    // untouched). exportOptions: path, streamCopy (pure trim only), container, videoCodec, crf,
    // maxHeight, audioBitrateKbps, wavBitDepth. A trim and crop alone never re-encode for replace
    // and copy. Returns the sourceLab.process job id, or empty when nothing was started (done
    // already, or refused with lastError set).
    Q_INVOKABLE QString apply(const QString &mode, const SourceLabExportOptions &exportOptions = {});
    Q_INVOKABLE void cancel();
    // What apply(mode, exportOptions) would do: {encode, streamCopy, snappedIn (seconds; where a
    // stream copy really starts), steps (strings), outputDuration (seconds), enhanceSeconds (estimated
    // enhance time, -1 when there is none or it is unknown), error}.
    Q_INVOKABLE SourceLabPlan plan(const QString &mode,
                                   const SourceLabExportOptions &exportOptions = {}) const;
    Q_INVOKABLE QStringList availableVideoCodecs() const;
    // Renders `lengthSeconds` of the recipe's result around `centerSeconds` (source time) into a
    // temp file for the A/B preview, without any upscale, and announces it with
    // previewSegmentReady. A newer call cancels the one before; an unchanged request is answered
    // from the last render. Returns the job id, or empty when answered or refused.
    Q_INVOKABLE QString renderPreviewSegment(double centerSeconds, double lengthSeconds = 5);
    // Replaces the asset's ranges with one "Shot N" per detected scene inside the recipe's trim, as
    // one undo step. options: threshold, minSceneSeconds.
    Q_INVOKABLE void autoSplit(const SourceLabAutoSplitOptions &options = {});
    // Probes the current asset's embedded container chapters and replaces its ranges in one undo
    // step. Returns the number of ranges imported, or 0 on error / when no chapters are present.
    Q_INVOKABLE int importChapters();

    // Re-reads the current asset after the project changed underneath (undo, redo, load).
    void refresh();

signals:
    void currentAssetIdChanged();
    void assetChanged();
    void rangesChanged();
    void markersChanged();
    void recipeChanged();
    void busyChanged();
    void progressChanged();
    void lastErrorChanged();
    void previewBusyChanged();
    void availabilityChanged();
    // An export finished; the file is at `path`.
    void exported(const QString &path);
    // The preview render is at `path`; it starts at `startSeconds` of the source.
    void previewSegmentReady(const QString &path, double startSeconds);

private:
    struct Pipeline;
    [[nodiscard]] Expected<> buildPipeline(const QString &mode,
                                           const SourceLabExportOptions &exportOptions,
                                           Pipeline *out) const;
    static SourceRecipe recipeFor(const drift::MediaAsset &asset);
    void resetRecipeToAsset(const QString &assetId);
    bool applyWithoutEncode(const QString &mode);
    void finishJob(const QJsonObject &job, const Pipeline &pipeline, const QString &mode,
                   const QString &assetId, const MediaInfo &info);
    void startReplace(const QString &assetId, const QString &outputPath, drift::TimeUs trimIn,
                      double speed);
    void finishReplace(bool ok, const QString &message);
    void beginBusy(const QString &status);
    void endBusy();
    void setLastError(const QString &message);
    void pollJob();
    void discardPreview();

    const drift::MediaAsset *current() const;
    // Runs `change` on the current asset between an undo snapshot and its push. `change` returns
    // false, without having modified anything, to cancel.
    template <typename Fn>
    bool edit(const QString &text, Fn &&change);

    AppController *m_app = nullptr;
    QString m_assetId;
    QList<drift::SourceRange> m_ranges;
    QList<drift::SourceMarker> m_markers;
    QHash<QString, SourceRecipe> m_recipes;

    bool m_busy = false;
    double m_progress = 0.0;
    QString m_status;
    double m_etaTotal = -1.0;
    QString m_lastError;
    QString m_jobId;
    QTimer m_poll;
    QSharedPointer<QAtomicInt> m_splitCancel;
    // A replace's swap is asynchronous (the new file is probed); these carry it to replaceFinished.
    QString m_replaceAssetId;
    QString m_replaceOutput;
    bool m_previewBusy = false;
    QString m_previewJobId;
    QString m_previewPath;
    QString m_previewKey;
    drift::TimeUs m_previewStartUs = 0;
    quint64 m_previewSerial = 0;
};
