#include "core/text/CaptionPages.h"

#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>

#include <algorithm>

namespace drift {

namespace {

QString stripPunctuation(const QString &word)
{
    QString out;
    for (const QChar c : word) {
        if (!c.isPunct() || c == QLatin1Char('\'') || c == QLatin1Char('-') || c == QChar(0x2019))
            out.append(c);
    }
    return out;
}

QString joinWords(const QList<CueWord> &words, qsizetype upTo, int wordsPerLine)
{
    QString text;
    for (qsizetype i = 0; i < upTo; ++i) {
        if (i > 0)
            text += (wordsPerLine > 0 && i % wordsPerLine == 0) ? QLatin1Char('\n') : QLatin1Char(' ');
        text += words.at(i).text;
    }
    return text;
}

SubtitleCue withWords(SubtitleCue cue, bool hidePunctuation)
{
    cue.words = cueWordsOrEstimated(cue);
    if (hidePunctuation) {
        QList<CueWord> kept;
        for (CueWord w : cue.words) {
            w.text = stripPunctuation(w.text);
            if (!w.text.isEmpty())
                kept.append(w);
        }
        cue.words = kept;
        cue.text = cueWordsText(cue.words);
    }
    return cue;
}

// The page's first word carrying an emoji gets it drawn as a word of its own, so the style's word
// animation pops it: above the text on its own line, or right after the word.
void addPageEmoji(CaptionPage &page, CaptionEmoji mode)
{
    if (mode == CaptionEmoji::Off)
        return;
    SubtitleCue &cue = page.cue;
    int at = 0;
    while (at < cue.words.size() && cue.words.at(at).emoji.isEmpty())
        ++at;
    if (at == cue.words.size())
        return;
    CueWord glyph;
    glyph.text = cue.words.at(at).emoji;
    glyph.role = 0;
    if (mode == CaptionEmoji::Above) {
        glyph.endUs = std::max<TimeUs>(1, cue.words.first().startUs);
        cue.words.prepend(glyph);
        cue.text = glyph.text + QLatin1Char('\n') + cue.text;
        return;
    }
    glyph.startUs = cue.words.at(at).endUs;
    glyph.endUs = glyph.startUs + 1;
    cue.words.insert(at + 1, glyph);
    int token = 0;
    for (QRegularExpressionMatchIterator it = QRegularExpression(QStringLiteral("\\S+")).globalMatch(cue.text); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        if (token++ == at) {
            cue.text.insert(match.capturedEnd(), QLatin1Char(' ') + glyph.text);
            return;
        }
    }
}

} // namespace

QList<CaptionPage> captionPagesFor(const QList<SubtitleCue> &cues, const CaptionLayout &layout)
{
    QList<CaptionPage> pages;
    if (layout.chunking == CaptionChunking::Cues) {
        for (const SubtitleCue &cue : cues) {
            SubtitleCue shown = layout.hidePunctuation ? withWords(cue, true) : cue;
            if (!shown.text.trimmed().isEmpty())
                pages.append({shown, cue.startUs, cue.endUs});
        }
        for (CaptionPage &page : pages)
            addPageEmoji(page, layout.emoji);
        return pages;
    }

    QList<SubtitleCue> source;
    for (const SubtitleCue &cue : cues) {
        if (cue.endUs > cue.startUs && !cue.text.trimmed().isEmpty())
            source.append(withWords(cue, layout.hidePunctuation));
    }
    const int lines = layout.chunking == CaptionChunking::KaraokeLine ? 1 : layout.linesPerPage;
    int perPage = layout.wordsPerLine > 0 ? layout.wordsPerLine * lines : 0;
    if (layout.chunking == CaptionChunking::SingleWord)
        perPage = 1;
    const TimeUs hold = static_cast<TimeUs>(layout.pauseBreakMs) * 1000;
    QList<SubtitleCue> packed = packSubtitleCues(source, layout.maxChars, lines, perPage, hold);
    // A page stays up until the next one when the pause between them is short, so the captions do
    // not blink off between words.
    for (int i = 0; i + 1 < packed.size(); ++i) {
        const TimeUs next = packed.at(i + 1).startUs;
        if (next > packed.at(i).endUs && next - packed.at(i).endUs < hold)
            packed[i].endUs = next;
    }

    const bool singles = layout.chunking == CaptionChunking::SingleWord;
    for (SubtitleCue page : packed) {
        page.text = joinWords(page.words, page.words.size(), singles ? 0 : layout.wordsPerLine);
        if (layout.chunking != CaptionChunking::Accumulate) {
            pages.append({page, page.startUs, page.endUs});
            continue;
        }
        for (int k = 0; k < page.words.size(); ++k) {
            SubtitleCue step = page;
            step.startUs = page.startUs + page.words.at(k).startUs;
            step.endUs = k + 1 < page.words.size() ? page.startUs + page.words.at(k + 1).startUs : page.endUs;
            step.words = page.words.mid(0, k + 1);
            for (CueWord &w : step.words) {
                w.startUs = page.startUs + w.startUs - step.startUs;
                w.endUs = page.startUs + w.endUs - step.startUs;
            }
            step.text = joinWords(step.words, step.words.size(), layout.wordsPerLine);
            if (step.endUs > step.startUs)
                pages.append({step, page.startUs, page.endUs});
        }
    }

    for (CaptionPage &page : pages)
        addPageEmoji(page, layout.emoji);
    return pages;
}

TextStyle captionCueStyle(const TextStyle &clipStyle, const SubtitleCue &cue)
{
    TextStyle style = clipStyle;
    if (!cue.styleId.isEmpty()) {
        if (const std::optional<TextPreset> preset = textPresetForId(cue.styleId)) {
            style = preset->style;
            style.packId = cue.styleId;
            style.scroll = clipStyle.scroll;
            style.keyframes.clear();
        }
    }
    if (!cue.styleOverride.isEmpty()) {
        QJsonObject merged = textStyleToJson(style);
        for (auto it = cue.styleOverride.constBegin(); it != cue.styleOverride.constEnd(); ++it)
            merged.insert(it.key(), it.value());
        if (Expected<TextStyle> parsed = textStyleFromJson(merged))
            style = std::move(*parsed);
    }
    if (style.caption.caseOverride != TextCase::None)
        style.textCase = style.caption.caseOverride;
    return style;
}

bool captionIsPlain(const TextStyle &clipStyle, const QList<SubtitleCue> &cues)
{
    if (!clipStyle.caption.isDefault())
        return false;
    return std::none_of(cues.begin(), cues.end(), [](const SubtitleCue &c) {
        return !c.styleId.isEmpty() || !c.styleOverride.isEmpty();
    });
}

namespace {

quint64 hashCues(const TextStyle &clipStyle, const QList<SubtitleCue> &cues)
{
    QByteArray bytes = QJsonDocument(captionLayoutToJson(clipStyle.caption)).toJson(QJsonDocument::Compact);
    bytes += clipStyle.packId.toUtf8();
    bytes += QByteArray::number(TextStyleCatalog::instance().generation());
    quint64 h = qHash(bytes);
    const auto mix = [&h](quint64 v) { h = h * 1099511628211ULL ^ v; };
    for (const SubtitleCue &cue : cues) {
        mix(static_cast<quint64>(cue.startUs));
        mix(static_cast<quint64>(cue.endUs));
        mix(qHash(cue.text));
        mix(qHash(cue.styleId));
        if (!cue.styleOverride.isEmpty())
            mix(qHash(QJsonDocument(cue.styleOverride).toJson(QJsonDocument::Compact)));
        for (const CueWord &w : cue.words) {
            mix(static_cast<quint64>(w.startUs));
            mix(static_cast<quint64>(w.endUs));
            mix(qHash(w.text));
            mix(static_cast<quint64>(w.role + 1));
            mix(qHash(w.emoji));
            mix(w.hidden);
            if (w.style) {
                mix(qHash(w.style->color));
                mix(qHash(w.style->scale));
                mix(w.style->bold);
                mix(w.style->italic);
            }
        }
    }
    return h;
}

QList<CaptionPage> buildClipPages(const TextStyle &clipStyle, const QList<SubtitleCue> &cues)
{
    QList<CaptionPage> all;
    int i = 0;
    while (i < cues.size()) {
        int j = i + 1;
        while (j < cues.size() && cues.at(j).sameStyleAs(cues.at(i)))
            ++j;
        const QList<SubtitleCue> group = cues.mid(i, j - i);
        const TextStyle style = captionCueStyle(clipStyle, group.first());
        QList<CaptionPage> pages = captionPagesFor(group, style.caption);
        for (CaptionPage &page : pages) {
            page.cue.styleId = group.first().styleId;
            page.cue.styleOverride = group.first().styleOverride;
        }
        all += pages;
        i = j;
    }
    return all;
}

QMutex g_pageCacheMutex;
QList<std::pair<quint64, std::shared_ptr<const QList<CaptionPage>>>> g_pageCache;

} // namespace

std::shared_ptr<const QList<CaptionPage>> captionPagesForClip(const TextStyle &clipStyle,
                                                              const QList<SubtitleCue> &cues)
{
    const quint64 key = hashCues(clipStyle, cues);
    {
        QMutexLocker lock(&g_pageCacheMutex);
        for (const auto &entry : g_pageCache) {
            if (entry.first == key)
                return entry.second;
        }
    }
    auto pages = std::make_shared<const QList<CaptionPage>>(buildClipPages(clipStyle, cues));
    QMutexLocker lock(&g_pageCacheMutex);
    g_pageCache.prepend({key, pages});
    while (g_pageCache.size() > 6)
        g_pageCache.removeLast();
    return pages;
}

const CaptionPage *captionPageAt(const QList<CaptionPage> &pages, TimeUs localUs)
{
    for (const CaptionPage &page : pages) {
        if (localUs >= page.cue.startUs && localUs < page.cue.endUs)
            return &page;
    }
    return nullptr;
}

} // namespace drift
