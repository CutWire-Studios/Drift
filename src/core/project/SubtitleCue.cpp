#include "core/project/SubtitleCue.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <QStringList>

#include <algorithm>
#include <cmath>
#include <optional>

namespace drift {

QString subtitleClipName(const QList<SubtitleCue> &cues)
{
    if (cues.isEmpty())
        return QCoreApplication::translate("SubtitleCue", "Subtitles");
    return QCoreApplication::translate("SubtitleCue", "Subtitles (%1)").arg(cues.size());
}

bool isGeneratedSubtitleClipName(const QString &name)
{
    if (name.isEmpty())
        return true;
    // Exactly what subtitleClipName() emits for a count: a positive decimal, no sign, padding or
    // leading zero -- so "Subtitles (-1)" or "Subtitles (002)", which it never makes, stay chosen.
    const auto countedForm = [&name](const QString &pattern) {
        const qsizetype at = pattern.indexOf(QStringLiteral("%1"));
        if (at < 0)
            return false;
        const QString prefix = pattern.left(at);
        const QString suffix = pattern.mid(at + 2);
        if (!name.startsWith(prefix) || !name.endsWith(suffix) || name.size() <= prefix.size() + suffix.size())
            return false;
        const QStringView digits = QStringView(name).mid(prefix.size(), name.size() - prefix.size() - suffix.size());
        if (digits.front() == QLatin1Char('0'))
            return false;
        return std::all_of(digits.begin(), digits.end(),
                           [](QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); });
    };
    // In the current UI language and in the untranslated English source form. That covers names
    // generated in English and read under any language, and names generated and read in the same
    // language. A name generated in another language than the current one (Korean, then read in
    // English or Spanish) is not recognised: its count goes stale, and in a merge it is treated as
    // chosen. Recognising every translation would need the generated flag stored with the clip.
    const char *bare = "Subtitles";
    const char *counted = "Subtitles (%1)";
    return name == QString::fromLatin1(bare) || name == QCoreApplication::translate("SubtitleCue", bare)
           || countedForm(QString::fromLatin1(counted))
           || countedForm(QCoreApplication::translate("SubtitleCue", counted));
}

void refreshSubtitleClipName(QString &name, const QList<SubtitleCue> &cues)
{
    if (isGeneratedSubtitleClipName(name))
        name = subtitleClipName(cues);
}

namespace {

struct TimedWord
{
    TimeUs startUs = 0;
    TimeUs endUs = 0;
    QString word; // may include a leading space (Whisper-style)
    std::optional<CueWord> source; // set when the timing is measured, so packing can carry it over
};

// Split "Hello world. How are you?" into ["Hello", " world.", " How", " are", " you?"] so
// joining reproduces the original spacing/punctuation.
QStringList tokenizeWords(const QString &text)
{
    static const QRegularExpression re(QStringLiteral(R"((\s*\S+))"));
    QStringList tokens;
    auto it = re.globalMatch(text);
    while (it.hasNext())
        tokens.append(it.next().captured(1));
    return tokens;
}

QList<TimedWord> wordsFromCue(const SubtitleCue &cue)
{
    const QString text = cue.text;
    const QStringList tokens = tokenizeWords(text);
    QList<TimedWord> words;
    if (tokens.isEmpty())
        return words;

    int totalWeight = 0;
    QList<int> weights;
    weights.reserve(tokens.size());
    for (const QString &tok : tokens) {
        const int w = std::max(1, static_cast<int>(tok.trimmed().size()));
        weights.append(w);
        totalWeight += w;
    }

    const TimeUs span = std::max<TimeUs>(1, cue.endUs - cue.startUs);
    TimeUs cursor = cue.startUs;
    for (int i = 0; i < tokens.size(); ++i) {
        TimedWord tw;
        tw.word = tokens.at(i);
        tw.startUs = cursor;
        if (i + 1 == tokens.size()) {
            tw.endUs = cue.endUs;
        } else {
            const TimeUs dur =
                static_cast<TimeUs>((static_cast<double>(weights.at(i)) / totalWeight) * static_cast<double>(span));
            tw.endUs = std::min(cue.endUs, cursor + std::max<TimeUs>(1, dur));
        }
        if (tw.endUs <= tw.startUs)
            tw.endUs = tw.startUs + 1;
        cursor = tw.endUs;
        words.append(tw);
    }
    if (!words.isEmpty())
        words.last().endUs = cue.endUs;
    return words;
}

QList<TimedWord> flattenWords(const QList<SubtitleCue> &cues)
{
    QList<TimedWord> all;
    for (const SubtitleCue &cue : cues) {
        const QString trimmed = cue.text.trimmed();
        if (trimmed.isEmpty() || cue.endUs <= cue.startUs)
            continue;
        if (cue.words.isEmpty()) {
            all += wordsFromCue(cue);
            continue;
        }
        for (const CueWord &w : cue.words) {
            TimedWord tw;
            tw.startUs = cue.startUs + w.startUs;
            tw.endUs = cue.startUs + std::max(w.endUs, w.startUs);
            tw.word = (all.isEmpty() ? QString() : QStringLiteral(" ")) + w.text;
            tw.source = w;
            all.append(tw);
        }
    }
    return all;
}

QStringList trimmedTokens(const QString &text)
{
    QStringList tokens = tokenizeWords(text);
    for (QString &t : tokens)
        t = t.trimmed();
    return tokens;
}

} // namespace

int activeWordIndexAt(const SubtitleCue &cue, TimeUs localUs)
{
    if (cue.words.isEmpty())
        return activeWordIndexAt(cue.text, cue.startUs, cue.endUs, localUs);
    if (cue.endUs <= cue.startUs || localUs < cue.startUs)
        return -1;
    int active = 0;
    for (int i = 0; i < cue.words.size(); ++i) {
        if (cue.startUs + cue.words.at(i).startUs <= localUs)
            active = i;
    }
    return active;
}

QList<std::pair<TimeUs, TimeUs>> cueWordTimes(const SubtitleCue &cue)
{
    QList<std::pair<TimeUs, TimeUs>> times;
    if (cue.words.isEmpty()) {
        for (const TimedWord &w : wordsFromCue(cue))
            times.append({w.startUs, w.endUs});
        return times;
    }
    for (const CueWord &w : cue.words)
        times.append({cue.startUs + w.startUs, cue.startUs + std::max(w.endUs, w.startUs)});
    return times;
}

QList<std::pair<TimeUs, TimeUs>> cueWordTimes(const QString &text, TimeUs startUs, TimeUs endUs)
{
    SubtitleCue cue;
    cue.startUs = startUs;
    cue.endUs = endUs;
    cue.text = text;
    return cueWordTimes(cue);
}

QVariantList cueWordsToVariants(const QList<CueWord> &words)
{
    QVariantList out;
    out.reserve(words.size());
    for (const CueWord &w : words) {
        QVariantMap map{
            {QStringLiteral("start"), usToSeconds(w.startUs)},
            {QStringLiteral("end"), usToSeconds(w.endUs)},
            {QStringLiteral("text"), w.text},
        };
        if (w.role >= 0)
            map.insert(QStringLiteral("role"), w.role);
        if (!w.emoji.isEmpty())
            map.insert(QStringLiteral("emoji"), w.emoji);
        if (w.hidden)
            map.insert(QStringLiteral("hidden"), true);
        if (w.locked)
            map.insert(QStringLiteral("locked"), true);
        if (w.confidence >= 0.f)
            map.insert(QStringLiteral("confidence"), w.confidence);
        if (w.style && !w.style->isDefault()) {
            QVariantMap style{{QStringLiteral("color"), w.style->color},
                              {QStringLiteral("scale"), w.style->scale}};
            if (w.style->bold)
                style.insert(QStringLiteral("bold"), true);
            if (w.style->italic)
                style.insert(QStringLiteral("italic"), true);
            map.insert(QStringLiteral("style"), style);
        }
        out.append(map);
    }
    return out;
}

QList<CueWord> cueWordsFromVariants(const QVariantList &list)
{
    QList<CueWord> words;
    words.reserve(list.size());
    for (const QVariant &value : list) {
        const QVariantMap map = value.toMap();
        CueWord w;
        w.startUs = secondsToUs(map.value(QStringLiteral("start")).toDouble());
        w.endUs = secondsToUs(map.value(QStringLiteral("end")).toDouble());
        w.text = map.value(QStringLiteral("text")).toString();
        w.role = map.value(QStringLiteral("role"), -1).toInt();
        w.emoji = map.value(QStringLiteral("emoji")).toString();
        w.hidden = map.value(QStringLiteral("hidden")).toBool();
        w.locked = map.value(QStringLiteral("locked")).toBool();
        w.confidence = map.value(QStringLiteral("confidence"), -1.0).toFloat();
        if (map.contains(QStringLiteral("style"))) {
            const QVariantMap style = map.value(QStringLiteral("style")).toMap();
            WordStyleOverride ov;
            ov.color = style.value(QStringLiteral("color")).toString();
            ov.scale = style.value(QStringLiteral("scale"), 1.0).toDouble();
            ov.bold = style.value(QStringLiteral("bold")).toBool();
            ov.italic = style.value(QStringLiteral("italic")).toBool();
            w.style = ov;
        }
        words.append(w);
    }
    return words;
}

void lockEditedCueWords(const QList<CueWord> &before, QList<CueWord> &after)
{
    bool same = before.size() == after.size();
    for (int i = 0; same && i < after.size(); ++i)
        same = before.at(i).text == after.at(i).text;
    for (int i = 0; i < after.size(); ++i) {
        CueWord &w = after[i];
        const bool changed = same ? w.role != before.at(i).role || w.emoji != before.at(i).emoji
                                  : w.role >= 0 || !w.emoji.isEmpty();
        if (changed)
            w.locked = true;
    }
}

QString cueWordsText(const QList<CueWord> &words)
{
    QStringList parts;
    for (const CueWord &w : words)
        parts.append(w.text);
    return parts.join(QLatin1Char(' '));
}

void clampCueWords(SubtitleCue &cue)
{
    const TimeUs duration = std::max<TimeUs>(0, cue.endUs - cue.startUs);
    for (CueWord &w : cue.words) {
        w.startUs = std::clamp<TimeUs>(w.startUs, 0, duration);
        w.endUs = std::clamp<TimeUs>(w.endUs, w.startUs, duration);
    }
}

void retimeCueWords(SubtitleCue &cue, TimeUs oldStartUs, TimeUs oldEndUs)
{
    if (cue.words.isEmpty())
        return;
    const TimeUs startDelta = cue.startUs - oldStartUs;
    const TimeUs endDelta = cue.endUs - oldEndUs;
    if (startDelta == endDelta)
        return;
    if (startDelta != 0 && endDelta != 0) {
        const double factor = static_cast<double>(cue.endUs - cue.startUs)
                              / static_cast<double>(std::max<TimeUs>(1, oldEndUs - oldStartUs));
        for (CueWord &w : cue.words) {
            w.startUs = std::llround(static_cast<double>(w.startUs) * factor);
            w.endUs = std::llround(static_cast<double>(w.endUs) * factor);
        }
    } else if (startDelta != 0) {
        for (CueWord &w : cue.words) {
            w.startUs -= startDelta;
            w.endUs -= startDelta;
        }
    }
    clampCueWords(cue);
}

void syncCueWords(SubtitleCue &cue)
{
    if (cue.words.isEmpty())
        return;
    const QStringList tokens = trimmedTokens(cue.text);
    const qsizetype n = tokens.size();
    const qsizetype m = cue.words.size();
    bool same = n == m;
    for (int i = 0; same && i < n; ++i)
        same = cue.words.at(i).text == tokens.at(i);
    if (same)
        return;

    // Longest common subsequence of old words and new tokens: matched words keep their time.
    QList<QList<int>> lcs(m + 1, QList<int>(n + 1, 0));
    for (qsizetype i = m - 1; i >= 0; --i) {
        for (qsizetype j = n - 1; j >= 0; --j) {
            lcs[i][j] = cue.words.at(i).text == tokens.at(j) ? lcs[i + 1][j + 1] + 1
                                                             : std::max(lcs[i + 1][j], lcs[i][j + 1]);
        }
    }
    const TimeUs duration = std::max<TimeUs>(0, cue.endUs - cue.startUs);
    QList<CueWord> out;
    out.reserve(n);
    int i = 0;
    int j = 0;
    TimeUs gapStart = 0;
    const auto fillGap = [&](qsizetype from, qsizetype to, TimeUs gapEnd) {
        gapEnd = std::max(gapEnd, gapStart);
        int total = 0;
        for (qsizetype k = from; k < to; ++k)
            total += std::max<qsizetype>(1, tokens.at(k).size());
        TimeUs cursor = gapStart;
        int done = 0;
        for (qsizetype k = from; k < to; ++k) {
            done += std::max<qsizetype>(1, tokens.at(k).size());
            CueWord w;
            w.text = tokens.at(k);
            w.startUs = cursor;
            w.endUs = gapStart + (gapEnd - gapStart) * done / total;
            cursor = w.endUs;
            out.append(w);
        }
    };
    int pending = 0;
    while (j < n) {
        if (i < m && cue.words.at(i).text == tokens.at(j) && lcs[i][j] == lcs[i + 1][j + 1] + 1) {
            if (pending > 0)
                fillGap(j - pending, j, cue.words.at(i).startUs);
            pending = 0;
            out.append(cue.words.at(i));
            gapStart = cue.words.at(i).endUs;
            ++i;
            ++j;
        } else if (i < m && lcs[i + 1][j] >= lcs[i][j + 1]) {
            ++i;
        } else {
            ++pending;
            ++j;
        }
    }
    if (pending > 0)
        fillGap(n - pending, n, duration);
    cue.words = out;
}

namespace {

struct TokenRange { int start; int length; };

QList<TokenRange> tokenRanges(const QString &text)
{
    static const QRegularExpression re(QStringLiteral(R"(\S+)"));
    QList<TokenRange> out;
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out.append({int(m.capturedStart()), int(m.capturedLength())});
    }
    return out;
}

// Gives the cue measured words when it has none, and checks they line up with the text.
bool prepareWords(SubtitleCue &cue, int wordIndex)
{
    if (cue.words.isEmpty())
        cue.words = cueWordsOrEstimated(cue);
    return wordIndex >= 0 && wordIndex < cue.words.size() && tokenRanges(cue.text).size() == cue.words.size();
}

} // namespace

bool setCueWordFields(SubtitleCue &cue, int wordIndex, const QVariantMap &patch)
{
    SubtitleCue work = cue;
    if (!prepareWords(work, wordIndex))
        return false;
    CueWord &w = work.words[wordIndex];
    const auto has = [&](const char *key) { return patch.contains(QLatin1String(key)); };
    if (has("text")) {
        const QString text = patch.value(QStringLiteral("text")).toString().trimmed();
        if (text.isEmpty() || text.contains(QRegularExpression(QStringLiteral(R"(\s)"))))
            return false;
        const TokenRange r = tokenRanges(work.text).at(wordIndex);
        work.text.replace(r.start, r.length, text);
        w.text = text;
    }
    if (has("start") || has("end")) {
        const TimeUs duration = std::max<TimeUs>(0, work.endUs - work.startUs);
        const TimeUs lo = wordIndex > 0 ? work.words.at(wordIndex - 1).endUs : 0;
        const TimeUs hi = wordIndex + 1 < work.words.size() ? work.words.at(wordIndex + 1).startUs : duration;
        const TimeUs end = has("end") ? std::clamp(secondsToUs(patch.value(QStringLiteral("end")).toDouble()), lo, std::max(lo, hi))
                                      : w.endUs;
        TimeUs start = has("start") ? std::clamp(secondsToUs(patch.value(QStringLiteral("start")).toDouble()), lo, std::max(lo, hi))
                                    : w.startUs;
        w.startUs = std::min(start, end);
        w.endUs = end;
    }
    if (has("role"))
        w.role = std::clamp(patch.value(QStringLiteral("role")).toInt(), -1, 4);
    if (has("emoji"))
        w.emoji = patch.value(QStringLiteral("emoji")).toString();
    if (has("hidden"))
        w.hidden = patch.value(QStringLiteral("hidden")).toBool();
    if (has("style")) {
        const QVariantMap style = patch.value(QStringLiteral("style")).toMap();
        WordStyleOverride ov;
        ov.color = style.value(QStringLiteral("color")).toString();
        ov.scale = style.value(QStringLiteral("scale"), 1.0).toDouble();
        ov.bold = style.value(QStringLiteral("bold")).toBool();
        ov.italic = style.value(QStringLiteral("italic")).toBool();
        if (ov.isDefault())
            w.style.reset();
        else
            w.style = ov;
    }
    w.locked = has("locked") ? patch.value(QStringLiteral("locked")).toBool() : true;
    cue = work;
    return true;
}

bool toggleCueLineBreakBefore(SubtitleCue &cue, int wordIndex)
{
    SubtitleCue work = cue;
    if (!prepareWords(work, wordIndex) || wordIndex == 0)
        return false;
    const QList<TokenRange> ranges = tokenRanges(work.text);
    const TokenRange prev = ranges.at(wordIndex - 1);
    const int gapStart = prev.start + prev.length;
    const int gapLength = ranges.at(wordIndex).start - gapStart;
    const bool broken = work.text.mid(gapStart, gapLength).contains(QLatin1Char('\n'));
    work.text.replace(gapStart, gapLength, broken ? QStringLiteral(" ") : QStringLiteral("\n"));
    cue = work;
    return true;
}

bool splitCueAtWord(SubtitleCue &cue, int wordIndex, SubtitleCue &tail)
{
    SubtitleCue work = cue;
    if (!prepareWords(work, wordIndex) || wordIndex == 0)
        return false;
    const QList<TokenRange> ranges = tokenRanges(work.text);
    const TimeUs duration = work.endUs - work.startUs;
    const TimeUs cut = std::clamp<TimeUs>(work.words.at(wordIndex).startUs, 1, std::max<TimeUs>(1, duration - 1));
    tail = work;
    tail.startUs = work.startUs + cut;
    tail.text = work.text.mid(ranges.at(wordIndex).start);
    tail.words = work.words.mid(wordIndex);
    for (CueWord &w : tail.words) {
        w.startUs = std::max<TimeUs>(0, w.startUs - cut);
        w.endUs = std::max<TimeUs>(w.startUs, w.endUs - cut);
    }
    work.endUs = tail.startUs;
    work.text = work.text.left(ranges.at(wordIndex - 1).start + ranges.at(wordIndex - 1).length);
    work.words = work.words.mid(0, wordIndex);
    clampCueWords(work);
    clampCueWords(tail);
    cue = work;
    return true;
}

bool mergeCueWithNext(SubtitleCue &cue, const SubtitleCue &next)
{
    SubtitleCue work = cue;
    if (!work.text.trimmed().isEmpty() && !next.text.trimmed().isEmpty() && (!work.words.isEmpty() || !next.words.isEmpty())) {
        work.words = cueWordsOrEstimated(work);
        const TimeUs offset = next.startUs - work.startUs;
        for (CueWord w : cueWordsOrEstimated(next)) {
            w.startUs += offset;
            w.endUs += offset;
            work.words.append(w);
        }
    } else if (next.text.trimmed().isEmpty() == false && work.text.trimmed().isEmpty()) {
        work.words = next.words;
        const TimeUs offset = next.startUs - work.startUs;
        for (CueWord &w : work.words) {
            w.startUs += offset;
            w.endUs += offset;
        }
    }
    const QString a = work.text.trimmed();
    const QString b = next.text.trimmed();
    work.text = a.isEmpty() ? b : (b.isEmpty() ? a : a + QLatin1Char(' ') + b);
    work.endUs = std::max(work.endUs, next.endUs);
    clampCueWords(work);
    cue = work;
    return true;
}

bool removeCueWord(SubtitleCue &cue, int wordIndex)
{
    SubtitleCue work = cue;
    if (!prepareWords(work, wordIndex))
        return false;
    const QList<TokenRange> ranges = tokenRanges(work.text);
    const TokenRange r = ranges.at(wordIndex);
    int from = r.start;
    int to = r.start + r.length;
    if (wordIndex > 0)
        from = ranges.at(wordIndex - 1).start + ranges.at(wordIndex - 1).length;
    else if (wordIndex + 1 < ranges.size())
        to = ranges.at(wordIndex + 1).start;
    work.text.remove(from, to - from);
    work.words.removeAt(wordIndex);
    cue = work;
    return true;
}

int activeWordIndexAt(const QString &text, TimeUs startUs, TimeUs endUs, TimeUs localUs)
{
    if (endUs <= startUs || localUs < startUs)
        return -1;

    SubtitleCue cue;
    cue.startUs = startUs;
    cue.endUs = endUs;
    cue.text = text;
    const QList<TimedWord> words = wordsFromCue(cue);
    for (int i = 0; i < words.size(); ++i) {
        if (localUs < words.at(i).endUs)
            return i;
    }
    // Past the last word's end (rounding, or the window overrunning the text): keep it lit.
    return words.isEmpty() ? -1 : static_cast<int>(words.size() - 1);
}

const SubtitleCue *activeSubtitleCueAt(const QList<SubtitleCue> &cues, TimeUs localUs)
{
    for (const SubtitleCue &cue : cues) {
        if (localUs >= cue.startUs && localUs < cue.endUs)
            return &cue;
    }
    return nullptr;
}

int subtitleCueIndexAt(const QList<SubtitleCue> &cues, TimeUs localUs)
{
    for (int i = 0; i < cues.size(); ++i) {
        const SubtitleCue &cue = cues.at(i);
        if (localUs >= cue.startUs && localUs < cue.endUs)
            return i;
    }
    return -1;
}

void sortSubtitleCues(QList<SubtitleCue> &cues)
{
    std::sort(cues.begin(), cues.end(), [](const SubtitleCue &a, const SubtitleCue &b) {
        if (a.startUs != b.startUs)
            return a.startUs < b.startUs;
        return a.endUs < b.endUs;
    });
}

QList<CueWord> cueWordsOrEstimated(const SubtitleCue &cue)
{
    if (!cue.words.isEmpty())
        return cue.words;
    QList<CueWord> words;
    for (const TimedWord &tw : wordsFromCue(cue)) {
        CueWord w;
        w.startUs = tw.startUs - cue.startUs;
        w.endUs = tw.endUs - cue.startUs;
        w.text = tw.word.trimmed();
        words.append(w);
    }
    return words;
}

QList<SubtitleCue> packSubtitleCues(const QList<SubtitleCue> &cues, int maxLineWidth,
                                    int maxLineCount, int maxWordsPerCue, TimeUs longPauseUs)
{
    if (cues.isEmpty())
        return {};

    // Mirror openai-whisper SubtitlesWriter: packing only applies when both limits are set.
    if (maxLineWidth <= 0 || maxLineCount <= 0)
        return cues;

    const QList<TimedWord> words = flattenWords(cues);
    if (words.isEmpty())
        return {};

    QList<SubtitleCue> packed;
    QList<TimedWord> subtitle;
    qsizetype lineLen = 0;
    int lineCount = 1;
    int wordCount = 0;
    TimeUs lastStart = words.first().startUs;

    auto flush = [&]() {
        if (subtitle.isEmpty())
            return;
        SubtitleCue cue;
        cue.startUs = subtitle.first().startUs;
        cue.endUs = subtitle.last().endUs;
        QString text;
        for (const TimedWord &w : subtitle)
            text += w.word;
        cue.text = text.trimmed().replace(QLatin1Char('\n'), QLatin1Char(' '));
        const bool measured = std::all_of(subtitle.begin(), subtitle.end(),
                                          [](const TimedWord &w) { return w.source.has_value(); });
        if (measured) {
            for (const TimedWord &w : subtitle) {
                CueWord word = *w.source;
                word.startUs = w.startUs - cue.startUs;
                word.endUs = w.endUs - cue.startUs;
                cue.words.append(word);
            }
        }
        if (!cue.text.isEmpty() && cue.endUs > cue.startUs)
            packed.append(cue);
        subtitle.clear();
        lineLen = 0;
        lineCount = 1;
        wordCount = 0;
    };

    for (TimedWord timing : words) {
        const bool longPause = timing.startUs - lastStart > longPauseUs;
        const bool hasRoom = lineLen + timing.word.size() <= maxLineWidth;
        const bool wordCapHit = maxWordsPerCue > 0 && wordCount >= maxWordsPerCue;

        if (lineLen > 0 && hasRoom && !longPause && !wordCapHit) {
            lineLen += timing.word.size();
            subtitle.append(timing);
            ++wordCount;
        } else {
            timing.word = timing.word.trimmed();
            if (!subtitle.isEmpty() && (longPause || wordCapHit || lineCount >= maxLineCount)) {
                flush();
            } else if (lineLen > 0) {
                ++lineCount;
                timing.word = QLatin1Char('\n') + timing.word;
            }
            lineLen = timing.word.trimmed().size();
            subtitle.append(timing);
            ++wordCount;
        }
        lastStart = timing.startUs;
    }
    flush();

    sortSubtitleCues(packed);
    return packed;
}

} // namespace drift
