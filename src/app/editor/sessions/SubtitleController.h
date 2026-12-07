#pragma once

#include "app/editor/TextCatalogViews.h"
#include "core/interchange/subtitles/SubtitleParse.h"
#include "core/project/SubtitleCue.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

#include <functional>

namespace drift {
struct Clip;

// Where a pointer sits on a cue in the subtitle lane. part is "trimStart", "trimEnd" or "move";
// it is empty and index is -1 when no cue is under the pointer.
struct SubtitleCueHit
{
    Q_GADGET
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(QString part MEMBER part FINAL)
public:
    int index = -1;
    QString part;
    bool operator==(const SubtitleCueHit &) const = default;
};

// The caption word under a canvas point; -1 and -1 when there is none.
struct SubtitleWordHit
{
    Q_GADGET
    Q_PROPERTY(int cue MEMBER cue FINAL)
    Q_PROPERTY(int word MEMBER word FINAL)
public:
    int cue = -1;
    int word = -1;
    bool operator==(const SubtitleWordHit &) const = default;
};
} // namespace drift

class AppController;
class SubtitleCueFilterModel;
class SubtitleCueModel;

// Subtitle text, file and timing tools for the Subtitles workspace panels, reached from QML as
// EditorState.subtitles. Owns the cue selection the panels share. Every apply call is one undo
// step, and every preview returns how many cues the matching apply would change.
class SubtitleController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QList<int> selectedCues READ selectedCues NOTIFY selectedCuesChanged FINAL)
    Q_PROPERTY(int anchorCue READ anchorCue NOTIFY selectedCuesChanged FINAL)
    Q_PROPERTY(int activeCue READ activeCue NOTIFY activeCueChanged FINAL)
    Q_PROPERTY(QObject *cueModel READ cueModel CONSTANT FINAL)
    Q_PROPERTY(QObject *filteredCueModel READ filteredCueModel CONSTANT FINAL)
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    explicit SubtitleController(AppController *app, QObject *parent = nullptr);

    QList<int> selectedCues() const { return m_selected; }
    int anchorCue() const { return m_anchor; }
    int activeCue() const { return m_activeCue; }
    QObject *cueModel() const;
    QObject *filteredCueModel() const;
    int count() const { return m_count; }

    Q_INVOKABLE void selectCue(int index, int mode);
    Q_INVOKABLE void selectAll(int track, int clip);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void setSelectedCues(const QList<int> &indices);

    Q_INVOKABLE QList<drift::SubtitleCueView> cues(int track, int clip) const;
    Q_INVOKABLE double projectFps() const;

    Q_INVOKABLE drift::SubtitleCueHit cueHitAt(double localSec, double pxPerSecond, double slopPx) const;
    Q_INVOKABLE double snapCueTime(double value, double threshold, double playhead,
                                   double clipDuration, const QVariantList &excluded) const;

    Q_INVOKABLE QString cuesText(int track, int clip, const QString &format, bool timelineTimes) const;
    Q_INVOKABLE drift::SubtitleParseResult parseText(const QString &text, const QString &format) const;
    Q_INVOKABLE bool applyText(int track, int clip, const QString &text, const QString &format,
                               bool timelineTimes);
    Q_INVOKABLE QString detectFormat(const QString &text) const;

    Q_INVOKABLE drift::CueWordView wordAt(int track, int clip, int cue, int word) const;
    Q_INVOKABLE drift::SubtitleWordHit wordAtCanvasPoint(int track, int clip, double x, double y) const;
    Q_INVOKABLE QStringList emojiChoices() const;
    Q_INVOKABLE int playheadWord(int track, int clip, int cue) const;
    Q_INVOKABLE bool setWord(int track, int clip, int cue, int word, const QVariantMap &patch);
    Q_INVOKABLE bool toggleLineBreak(int track, int clip, int cue, int word);
    Q_INVOKABLE bool splitCueAtWord(int track, int clip, int cue, int word);
    Q_INVOKABLE bool mergeCueWithNext(int track, int clip, int cue);
    Q_INVOKABLE bool removeWord(int track, int clip, int cue, int word);
    Q_INVOKABLE int addCueAfter(int track, int clip, int cue);

    Q_INVOKABLE bool importFile(int track, int clip, const QUrl &url);
    Q_INVOKABLE bool exportFile(int track, int clip, const QUrl &url, bool timelineTimes);

    Q_INVOKABLE int previewShift(int track, int clip, int scope, double seconds, int edges);
    Q_INVOKABLE int applyShift(int track, int clip, int scope, double seconds, int edges);
    Q_INVOKABLE int previewResync(int track, int clip, int scope, double aFrom, double aTo,
                                  double bFrom, double bTo);
    Q_INVOKABLE int applyResync(int track, int clip, int scope, double aFrom, double aTo,
                                double bFrom, double bTo);
    Q_INVOKABLE int previewScale(int track, int clip, int scope, double factor);
    Q_INVOKABLE int applyScale(int track, int clip, int scope, double factor);
    Q_INVOKABLE int previewBridgeGaps(int track, int clip, int scope, double maxGap, double minGap,
                                      double prevRatio);
    Q_INVOKABLE int applyBridgeGaps(int track, int clip, int scope, double maxGap, double minGap,
                                    double prevRatio);
    Q_INVOKABLE int previewMinGap(int track, int clip, int scope, double minGap);
    Q_INVOKABLE int applyMinGap(int track, int clip, int scope, double minGap);
    Q_INVOKABLE int previewLeadInOut(int track, int clip, int scope, double leadIn, double leadOut);
    Q_INVOKABLE int applyLeadInOut(int track, int clip, int scope, double leadIn, double leadOut);
    Q_INVOKABLE int previewDurations(int track, int clip, int scope, double minDur, double maxDur);
    Q_INVOKABLE int applyDurations(int track, int clip, int scope, double minDur, double maxDur);
    Q_INVOKABLE int previewFixOverlaps(int track, int clip, int scope);
    Q_INVOKABLE int applyFixOverlaps(int track, int clip, int scope);

signals:
    void selectedCuesChanged();
    void cuesChanged();
    void activeCueChanged();
    void countChanged();

private:
    using ToolFn = std::function<int(QList<drift::SubtitleCue> &, const QList<int> &)>;

    const drift::Clip *subtitleClip(int track, int clip) const;
    int runTool(int track, int clip, int scope, const QString &undoText, bool commit,
                const ToolFn &fn);
    bool editCue(int track, int clip, int cue, const QString &undoText,
                 const std::function<bool(QList<drift::SubtitleCue> &)> &fn);
    void setSelection(QList<int> indices, int anchor);
    void syncCurrentCue();
    const drift::Clip *selectedSubtitleClip() const;
    void refreshModel();
    void refreshActiveCue();

    AppController *m_app = nullptr;
    QList<int> m_selected;
    int m_anchor = -1;
    int m_track = -1;
    int m_clip = -1;
    bool m_syncing = false;
    SubtitleCueModel *m_model = nullptr;
    SubtitleCueFilterModel *m_filtered = nullptr;
    int m_activeCue = -1;
    int m_count = 0;
};
