#pragma once

#include "core/base/Time.h"
#include "engine/ml/vision/segmentation/Sam2Segmenter.h"

#include <QAtomicInt>
#include <QImage>
#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <optional>

class AppController;
class EditorStateTest;

namespace drift {

// One prompt point, normalized to the clip frame. include: true keeps what it is on, false carves it out.
struct SegmentPoint
{
    Q_GADGET
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(bool include MEMBER include FINAL)
public:
    double x = 0.0;
    double y = 0.0;
    bool include = true;
    bool operator==(const SegmentPoint &) const = default;
};

} // namespace drift

// Cutout pipeline and the interactive prompting session, reached from QML as EditorState.segmentation.
// The session encodes one reference frame off the GUI thread; point edits after that only re-run
// the cheap decoder. segmentClip() is the non-interactive path (MCP and the masks tab).
class SegmentationController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool running READ running NOTIFY runningChanged FINAL)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool sessionActive READ sessionActive NOTIFY sessionChanged FINAL)
    Q_PROPERTY(bool forTemplate READ forTemplate NOTIFY sessionChanged FINAL)
    Q_PROPERTY(bool encoding READ encoding NOTIFY sessionChanged FINAL)
    // The session clip is an image: one frame, so the cutout applies to the whole clip.
    Q_PROPERTY(bool sessionStill READ sessionStill NOTIFY sessionChanged FINAL)
    Q_PROPERTY(int revision READ revision NOTIFY sessionChanged FINAL)
    Q_PROPERTY(QList<drift::SegmentPoint> points READ points NOTIFY sessionChanged FINAL)
    Q_PROPERTY(QString backend READ backend NOTIFY sessionChanged FINAL)
    Q_PROPERTY(bool backendUsesPoints READ backendUsesPoints NOTIFY sessionChanged FINAL)
    Q_PROPERTY(QSize frameSize READ frameSize NOTIFY sessionChanged FINAL)
    // image://segment URL of the live single-frame mask at the session frame, empty when there is
    // none. The revision in it changes on every update so QML reloads.
    Q_PROPERTY(QString previewMaskUrl READ previewMaskUrl NOTIFY previewMaskChanged FINAL)
    // Prompt points, normalized to the clip frame.
    Q_PROPERTY(QList<drift::SegmentPoint> sessionPoints READ sessionPoints NOTIFY sessionPointsChanged FINAL)
    // Timeline seconds of the frame the prompt belongs to.
    Q_PROPERTY(double sessionFrameSeconds READ sessionFrameSeconds NOTIFY sessionFrameChanged FINAL)
    // A frame encode or single-frame mask inference is running.
    Q_PROPERTY(bool previewBusy READ previewBusy NOTIFY previewBusyChanged FINAL)

public:
    explicit SegmentationController(AppController *app, QObject *parent = nullptr);

    bool running() const { return m_segmenting; }
    double progress() const { return m_segmentProgress; }
    QString status() const { return m_segmentStatus; }
    bool sessionActive() const { return m_segSessionActive; }
    bool forTemplate() const { return m_segForTemplate; }
    bool encoding() const { return m_segEncoding; }
    bool sessionStill() const { return m_segStill; }
    int revision() const { return m_segRevision; }
    QList<drift::SegmentPoint> points() const { return m_segPoints; }
    QString backend() const { return m_segBackend; }
    bool backendUsesPoints() const { return m_segBackend == QLatin1String("sam2"); }
    QSize frameSize() const { return m_segFrame.size(); }
    QString previewMaskUrl() const;
    QList<drift::SegmentPoint> sessionPoints() const { return m_segPoints; }
    double sessionFrameSeconds() const { return m_segSeconds; }
    bool previewBusy() const { return m_segEncoding || m_segSeedRunning; }

    // Which cutout models are installed: "sam2" (click to pick anything) and/or "rvm" (people,
    // automatic). Empty when neither is.
    Q_INVOKABLE QStringList backends();
    // Installed RVM model variants, best first: "mobilenetv3", "resnet50".
    Q_INVOKABLE QStringList rvmQualities();
    Q_INVOKABLE void setBackend(const QString &backend, const QString &quality = {});
    // points: x/y normalized to the source frame.
    // outputMode: "clips" (foreground + background on two new tracks) or "mask" (in place).
    Q_INVOKABLE void segmentClip(int trackIndex, int clipIndex, const QList<drift::SegmentPoint> &points,
                                 const QString &outputMode, const QString &backend = {},
                                 const QString &quality = {});
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool available();
    Q_INVOKABLE QString modelVariant();

    // Interactive prompting session. beginSession encodes the reference frame off the GUI thread.
    Q_INVOKABLE void beginSession(int trackIndex, int clipIndex, double seconds,
                                  bool forTemplate = false);
    // Starts a session on the frame under the playhead.
    Q_INVOKABLE void beginSessionAtPlayhead(int trackIndex, int clipIndex);
    Q_INVOKABLE void endSession();
    // Called from AppController's effect-template flow. Not invokable.
    void openSegmentationForTemplate(int trackIndex, int clipIndex);
    // seconds is timeline time. Asking for the frame the session is already on is a no-op, so a
    // workspace can feed the playhead in unconditionally without losing the points; a request made
    // while a frame encodes is applied when it finishes.
    Q_INVOKABLE void setFrame(double seconds);
    Q_INVOKABLE void setFrameSeconds(double seconds) { setFrame(seconds); }
    // Shows the frame at `seconds` while the frame slider is dragged, without the model pass that
    // setFrame runs on release. Requests made while one decodes collapse into the newest.
    Q_INVOKABLE void scrubFrame(double seconds);
    Q_INVOKABLE void addPoint(double x, double y, bool include);
    Q_INVOKABLE void removePoint(int index);
    // Index of the prompt point within tolPx of (nx, ny) (normalized), nearest first, or -1. frameW and
    // frameH are the clip frame's size in pixels.
    Q_INVOKABLE int pointIndexAt(double nx, double ny, double tolPx, double frameW, double frameH) const;
    Q_INVOKABLE void clearPoints();
    Q_INVOKABLE void runSession(const QString &outputMode);
    // Propagates the session's prompt from its frame. direction: "forward" (to the clip's end),
    // "backward" (to its start) or "both". targetAdjustmentId empty creates a new pinned mask;
    // naming an existing SAM2 media mask on this clip splices the new frames into its matte.
    // The RVM backend ignores both and cuts out the whole clip.
    Q_INVOKABLE void propagate(int trackIndex, int clipIndex, const QString &direction,
                               const QString &targetAdjustmentId = {});

signals:
    void runningChanged();
    void progressChanged();
    void statusChanged();
    void finished(bool ok, const QString &message);
    void sessionChanged();
    void previewMaskChanged();
    void sessionPointsChanged();
    void sessionFrameChanged();
    void previewBusyChanged();
    void openWindowRequested(int trackIndex, int clipIndex, double startSeconds,
                             double durationSeconds);

private:
    // Re-finds the session clip by id: tracks inserted since beginSession move its indices.
    bool resolveSessionClip();

    // Segmentation completion is normally reached only through a finished worker, which needs a
    // real backend installed. The test drives it directly instead.
    friend class EditorStateTest;

    void refreshPreview();
    void setPreviewMask(const QImage &mask);
    void setSeedRunning(bool running);
    // promptSourceUs < 0 prompts the clip's first frame.
    void startCutout(int trackIndex, int clipIndex, const QList<drift::SegmentPoint> &points,
                     drift::TimeUs promptSourceUs, const QString &direction,
                     const QString &outputMode, const QString &backend, const QString &quality,
                     const QString &targetAdjustmentId);
    // Splices a re-propagated matte into an existing media mask as one undo step.
    void finalizeRefine(const QString &clipId, const QString &adjustmentId,
                        const QString &oldMattePath, const QString &newMattePath,
                        drift::TimeUs newOffsetUs);
    void runSeed(int generation);
    // Completes a segmentation job: pins the matte to the clip as a Mask adjustment on its own
    // lane. Both output modes land here; "clips" is accepted and treated as a mask.
    void finalizeSegmentation(const QString &clipId, const QString &mattePath,
                              const QString &matteFgrPath, drift::TimeUs matteSrcOffsetUs,
                              const QString &outputMode);

    AppController *m_app = nullptr;
    bool m_segmenting = false;
    double m_segmentProgress = 0.0;
    QString m_segmentStatus;
    QAtomicInt m_segmentCancel = 0;
    bool m_segSessionActive = false;
    bool m_segForTemplate = false;
    bool m_segEncoding = false;
    bool m_segStill = false;
    QString m_segClipId;
    int m_segTrack = -1;
    int m_segClip = -1;
    double m_segSeconds = 0.0;
    drift::TimeUs m_segSourceUs = -1; // source time of the encoded frame; -1 = nothing encoded
    std::optional<double> m_segFramePending;
    bool m_segHasMask = false;
    int m_segPreviewCounter = 0;
    int m_segRevision = 0;
    bool m_segScrubBusy = false;
    std::optional<double> m_segScrubPending;
    int m_segGeneration = 0;
    int m_segSeedGeneration = 0;
    bool m_segSeedRunning = false;
    QImage m_segFrame;
    drift::Sam2Embedding m_segEmbedding;
    QString m_segBackend = QStringLiteral("sam2");
    QString m_segQuality;
    QList<drift::SegmentPoint> m_segPoints;
};
