#pragma once

#include "core/base/Time.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <optional>
#include <utility>

namespace drift {

// Per-word look overrides, laid over the word's role.
struct WordStyleOverride
{
    QString color; // empty = inherit
    double scale = 1.0;
    bool bold = false;
    bool italic = false;

    bool isDefault() const { return color.isEmpty() && scale == 1.0 && !bold && !italic; }
    bool operator==(const WordStyleOverride &) const = default;
};

struct CueWord
{
    TimeUs startUs = 0; // relative to the owning cue's startUs
    TimeUs endUs = 0;
    QString text; // one whitespace-free token, without the separating space
    int role = -1; // -1 inherits the style's own rule
    QString emoji;
    bool hidden = false;
    std::optional<WordStyleOverride> style;
    // Set when a person or an agent chose this word's role or emoji; auto emphasis leaves it alone.
    bool locked = false;
    // The recogniser's confidence 0..1, or -1 when unknown.
    float confidence = -1.f;

    bool operator==(const CueWord &) const = default;
};

struct SubtitleCue
{
    TimeUs startUs = 0; // relative to the parent clip's timeline start
    TimeUs endUs = 0;
    QString text;
    // subtitleSourceKey() of the media this cue was transcribed from; empty for hand-written cues.
    // Lets the cue follow its words when that clip is retimed (retimeLinkedSubtitles).
    QString source;
    // Per-word timing, one entry per whitespace-separated token of `text`. Empty for cues with no
    // word timing (hand-written, SRT, or saved before format 36).
    QList<CueWord> words;
    // Caption style pack this cue switches to ("" = the clip's own style) and a partial TextStyle
    // JSON laid over it.
    QString styleId;
    QJsonObject styleOverride;

    bool sameStyleAs(const SubtitleCue &o) const { return styleId == o.styleId && styleOverride == o.styleOverride; }
};

// The QML/MCP form of cue words: maps with start/end in seconds relative to the cue, text, and
// role/emoji/hidden/style only when set.
QVariantList cueWordsToVariants(const QList<CueWord> &words);
QList<CueWord> cueWordsFromVariants(const QVariantList &list);
// Marks locked every word of `after` whose role or emoji differs from the same-index word of
// `before` (all of them count as new when the two lists are not the same words).
void lockEditedCueWords(const QList<CueWord> &before, QList<CueWord> &after);
// The words joined with single spaces, i.e. the cue text they spell.
QString cueWordsText(const QList<CueWord> &words);
// Make cue.words match cue.text after the text was edited: words whose token is unchanged keep their
// time and metadata, new tokens get time interpolated across the gap between their neighbours.
// A cue without words is left alone.
void syncCueWords(SubtitleCue &cue);
// Clamp a cue's words into [0, endUs - startUs]; run after a cue's edges moved.
void clampCueWords(SubtitleCue &cue);
// Adapt cue.words after the cue went from [oldStartUs, oldEndUs) to its current edges: moving both
// edges together keeps the words, a trim of one edge keeps them on their absolute time, and both
// edges moving by different amounts scales them.
void retimeCueWords(SubtitleCue &cue, TimeUs oldStartUs, TimeUs oldEndUs);

const SubtitleCue *activeSubtitleCueAt(const QList<SubtitleCue> &cues, TimeUs localUs);

// Word-level edit operations. Each first gives a cue without measured words estimated ones, and
// returns false (leaving the cue as it was) when the word index or the values are unusable.
// patch keys: start/end (seconds relative to the cue; clamped between the neighbouring words),
// text (one token), role (-1..4), emoji, hidden, style (map color/scale/bold/italic; empty clears),
// locked. The word is locked unless the patch says otherwise.
bool setCueWordFields(SubtitleCue &cue, int wordIndex, const QVariantMap &patch);
// Toggle a line break in the cue text before the word.
bool toggleCueLineBreakBefore(SubtitleCue &cue, int wordIndex);
// Cut the cue before word `wordIndex` (>= 1); the tail starts at that word's time.
bool splitCueAtWord(SubtitleCue &cue, int wordIndex, SubtitleCue &tail);
// Append `next` to `cue`; the merged cue ends where `next` ends.
bool mergeCueWithNext(SubtitleCue &cue, const SubtitleCue &next);
bool removeCueWord(SubtitleCue &cue, int wordIndex);

// Index of the word being spoken at localUs inside a [startUs, endUs) window, or -1 when the
// window is empty or has not started. Drives the Karaoke accent rule. The timings are the same
// proportional ones packSubtitleCues uses — true word timestamps aren't available from our ONNX
// Whisper export — so this is exact at cue boundaries and interpolated in between.
int activeWordIndexAt(const QString &text, TimeUs startUs, TimeUs endUs, TimeUs localUs);
// Same, using the cue's measured word times when it has them (localUs in the cue's own time base).
int activeWordIndexAt(const SubtitleCue &cue, TimeUs localUs);
// Per-word [start, end) in the same time base as the cue's own startUs (the parent clip's), one entry
// per whitespace token: the measured times when the cue has them, else the proportional ones
// activeWordIndexAt falls back on.
QList<std::pair<TimeUs, TimeUs>> cueWordTimes(const SubtitleCue &cue);
QList<std::pair<TimeUs, TimeUs>> cueWordTimes(const QString &text, TimeUs startUs, TimeUs endUs);
int subtitleCueIndexAt(const QList<SubtitleCue> &cues, TimeUs localUs);
void sortSubtitleCues(QList<SubtitleCue> &cues);

// Timeline label for a subtitle clip, e.g. "Subtitles (12)".
QString subtitleClipName(const QList<SubtitleCue> &cues);
// Whether `name` is one subtitleClipName() made (or empty), as opposed to one the user or an
// agent chose. Only a generated name follows the cue count as cues change.
bool isGeneratedSubtitleClipName(const QString &name);
// Recount a subtitle clip's name from its cues, unless it carries a chosen name.
void refreshSubtitleClipName(QString &name, const QList<SubtitleCue> &cues);

// Re-pack Whisper (or other) segment cues into shorter display lines, matching openai-whisper's
// VTT writer with word_timestamps + max_line_width / max_line_count. Words inside a segment get
// proportional timing (true attention-based word timestamps aren't available from our ONNX
// export); packing then walks those words and starts a new cue when the line would exceed
// maxLineWidth or when maxLineCount lines are already filled. A pause longer than 3s also
// forces a cue break.
// maxWordsPerCue caps how many words a single cue may hold; 0 or less leaves it uncapped. It
// composes with maxLineWidth — whichever limit is reached first ends the cue — so a small cap
// yields short cues whose boundaries are interpolated rather than measured, drifting slightly
// from the speech in between Whisper's own segment boundaries.
QList<SubtitleCue> packSubtitleCues(const QList<SubtitleCue> &cues, int maxLineWidth = 42,
                                    int maxLineCount = 1, int maxWordsPerCue = 0,
                                    TimeUs longPauseUs = 3 * kUsPerSecond);
// The cue's measured words, or when it has none, words timed in proportion to their length.
QList<CueWord> cueWordsOrEstimated(const SubtitleCue &cue);

} // namespace drift
