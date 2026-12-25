#include "engine/render2d/text/TextLayout.h"

#include "engine/packages/assets/EmojiCatalog.h"
#include "engine/packages/assets/FontCatalog.h"
#ifdef DRIFT_WITH_SKIA
#include "engine/render2d/text/fonts/SkiaFontCollection.h"
#include "engine/render2d/text/fonts/SkiaFonts.h"
#include "engine/render2d/text/SkiaTextGeometry.h"

#include "include/core/SkFontMetrics.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkTypeface.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "modules/skparagraph/include/ParagraphBuilder.h"
#include "modules/skparagraph/include/ParagraphStyle.h"
#include "modules/skparagraph/include/TextStyle.h"
#include "modules/skunicode/include/SkUnicode_icu.h"
#endif

#include <QCache>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QTextBoundaryFinder>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace drift::text {

static quint64 highlightHash(const drift::TextHighlight &h)
{
    return qHashMulti(0, h.enabled, h.color.rgba(), h.padding, h.radius, h.tweenMs, static_cast<int>(h.ease.kind),
                      h.ease.c1.x(), h.ease.c1.y(), h.ease.c2.x(), h.ease.c2.y());
}

// Everything about a style that changes pixels.
quint64 styleHash(const drift::TextStyle &s)
{
    // Deliberately excludes the animation and the time: motion is applied per fragment at draw
    // time, so the laid-out pieces serve every frame.
    const drift::WordAccent &a = s.accent;
    quint64 roles = 0;
    for (int r = 0; r < drift::kWordRoleCount; ++r) {
        const drift::WordRoleStyle rs = drift::textRoleStyle(s, r);
        roles = qHashMulti(roles, rs.colorEnabled, rs.color.rgba(), rs.scale, rs.weight, rs.italic, rs.fontFamily,
                           rs.strokeEnabled, rs.strokeColor.rgba(), rs.strokeWidth, highlightHash(rs.highlight),
                           rs.underline.enabled, rs.underline.color.rgba(), rs.underline.width, rs.underline.offset,
                           rs.underline.sweep);
    }
    const drift::TextSolid &solid = s.solid3d;
    const quint64 solidHash =
        qHashMulti(0, solid.enabled, solid.depth, solid.bevelSize, solid.bevelSegments, static_cast<int>(solid.bevelProfile),
                   solid.sideColor.isValid(), solid.sideColor.rgba(), solid.bevelColor.isValid(), solid.bevelColor.rgba(), solid.metallic, solid.roughness, solid.lightYaw,
                   solid.lightPitch, solid.lightIntensity, solid.ambient);
    return qHashMulti(0, s.fontFamily, s.pixelSize, s.fontWeight, s.italic, drift::textLayersHash(s.layers), roles, solidHash,
                      s.pathBend, static_cast<int>(s.align), static_cast<int>(s.valign), s.wraps(),
                      s.lineHeight, s.letterSpacing, static_cast<int>(s.textCase), s.boxEnabled,
                      s.boxColor.rgba(), s.boxPadding, s.boxPaddingLeft, s.boxPaddingTop, s.boxPaddingRight,
                      s.boxPaddingBottom, drift::textLayersHash({s.boxBorder}),
                      s.boxRadius, s.boxFrame, highlightHash(s.wordHighlight), s.underlineEnabled,
                      s.underlineColor.rgba(), s.underlineWidth, s.underlineOffset, s.strikethroughEnabled,
                      qHashMulti(0, static_cast<int>(a.rule), a.n, a.phase));
}

// Only what moves glyphs: the look (colours, strokes) is painted, not laid out.
quint64 layoutKey(const QString &text, const drift::TextStyle &s, double wrapWidth, double blockHeight,
                  double renderScale, WordSplit split, const QList<WordMark> &marks)
{
    const drift::WordAccent &a = s.accent;
    quint64 roles = 0;
    for (int r = 0; r < drift::kWordRoleCount; ++r) {
        const drift::WordRoleStyle rs = drift::textRoleStyle(s, r);
        roles = qHashMulti(roles, rs.scale, rs.weight, rs.italic, rs.fontFamily);
    }
    quint64 markHash = 0;
    for (const WordMark &m : marks)
        markHash = qHashMulti(markHash, m.role, m.color.rgba(), m.scale, m.bold, m.italic);
    return qHashMulti(0, text, roles, markHash, s.fontFamily, s.pixelSize, s.fontWeight, s.italic, static_cast<int>(s.align),
                      static_cast<int>(s.valign), s.wraps(), s.lineHeight, s.letterSpacing,
                      static_cast<int>(s.textCase),
                      static_cast<int>(a.rule), a.n, a.phase, spokenWordGrowth(s), qRound(wrapWidth * 4.0),
                      qRound(blockHeight * 4.0), qRound(renderScale * 1000.0), static_cast<int>(split),
                      fontRegistryGeneration());
}

// The grapheme cluster boundaries inside [from, to), ends included. Qt's are extended clusters,
// so a ZWJ sequence, a flag or a skin-tone modifier stays in one piece.
QList<int> graphemeBoundaries(const QString &source, int from, int to)
{
    QList<int> stops{from};
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, source);
    finder.setPosition(from);
    while (finder.toNextBoundary() > 0 && finder.position() < to)
        stops.append(static_cast<int>(finder.position()));
    stops.append(to);
    return stops;
}

QList<WordRange> wordRanges(const QString &source)
{
    QList<WordRange> ranges;
    int i = 0;
    while (i < source.size()) {
        while (i < source.size() && source.at(i).isSpace())
            ++i;
        if (i >= source.size())
            break;
        int end = i;
        while (end < source.size() && !source.at(end).isSpace())
            ++end;
        ranges.append({i, end - i});
        i = end;
    }
    return ranges;
}

// Whether a pack's positional rule picks out this word. They are pure functions of the index, so the
// layout stays valid for the whole cue. Karaoke follows the playhead and is applied at paint time.
static bool accentedWord(const drift::WordAccent &accent, int index, int count, int longestIndex)
{
    switch (accent.rule) {
    case drift::WordAccentRule::None:
        return false;
    case drift::WordAccentRule::FirstWord:
        return index == 0;
    case drift::WordAccentRule::LastWord:
        return index == count - 1;
    case drift::WordAccentRule::EveryOther:
        return index >= accent.phase && (index - accent.phase) % 2 == 0;
    case drift::WordAccentRule::EveryNth:
        return index >= accent.phase && (index - accent.phase) % qMax(1, accent.n) == 0;
    case drift::WordAccentRule::LongestWord:
        return index == longestIndex;
    case drift::WordAccentRule::RandomStable: {
        // Stable per-index draw so the same words stay accented across frames. ~1 word in 3.
        const quint32 h = static_cast<quint32>(qHash(static_cast<quint32>(index) * 2654435761u) ^ 0x9e3779b9u);
        return (h & 0xffffu) < 0x5555u;
    }
    case drift::WordAccentRule::Karaoke:
        return false;
    }
    return false;
}

QList<WordMark> wordMarksFromCue(const QList<drift::CueWord> &words)
{
    QList<WordMark> marks;
    bool any = false;
    for (const drift::CueWord &w : words) {
        WordMark m;
        m.role = w.role;
        if (w.style) {
            m.color = QColor(w.style->color);
            m.scale = w.style->scale > 0.0 ? w.style->scale : 1.0;
            m.bold = w.style->bold;
            m.italic = w.style->italic;
        }
        any = any || m.role >= 0 || m.color.isValid() || !qFuzzyCompare(m.scale, 1.0) || m.bold || m.italic;
        marks.append(m);
    }
    return any ? marks : QList<WordMark>{};
}

QList<WordMark> wordMarksFromRoles(const QMap<int, int> &roles)
{
    QList<WordMark> marks;
    for (auto it = roles.constBegin(); it != roles.constEnd(); ++it) {
        if (it.key() < 0 || it.key() > 4096)
            continue;
        while (marks.size() <= it.key())
            marks.append(WordMark{});
        marks[it.key()].role = qBound(0, it.value(), drift::kWordRoleCount - 1);
    }
    return marks;
}

#ifdef DRIFT_WITH_SKIA

namespace {

namespace skt = ::skia::textlayout;

// The text as UTF-8 for Skia, with both index maps. SkParagraph reports everything in UTF-8
// offsets; the rest of the app addresses the source QString in UTF-16.
struct Utf8Text
{
    std::string text;
    QList<int> u8At;  // UTF-16 index -> byte offset of its code point (a low surrogate shares its pair's)
    QList<int> u16At; // byte offset -> UTF-16 index of its code point; one past the end maps to size
};

void appendUtf8(std::string &out, char32_t cp)
{
    if (cp < 0x80) {
        out += char(cp);
    } else if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    } else {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

Utf8Text toUtf8(const QString &source)
{
    Utf8Text out;
    const qsizetype n = source.size();
    out.u8At.resize(n + 1);
    for (qsizetype i = 0; i < n;) {
        const QChar c = source.at(i);
        char32_t cp = c.unicode();
        int units = 1;
        if (c.isHighSurrogate() && i + 1 < n && source.at(i + 1).isLowSurrogate()) {
            cp = QChar::surrogateToUcs4(c, source.at(i + 1));
            units = 2;
        } else if (c.isSurrogate()) {
            cp = 0xFFFD;
        }
        const int offset = int(out.text.size());
        for (int k = 0; k < units; ++k)
            out.u8At[i + k] = offset;
        appendUtf8(out.text, cp);
        while (out.u16At.size() < static_cast<qsizetype>(out.text.size()))
            out.u16At.append(static_cast<int>(i));
        i += units;
    }
    out.u8At[n] = int(out.text.size());
    out.u16At.append(static_cast<int>(n));
    return out;
}

// Colour emoji ship as a CBDT/CBLC bitmap face, which carries no glyph outlines, so they have to
// be drawn as glyphs and the layout has to pick them out first.
//
// The codepoint ranges come first so ordinary text never probes the font, and VS-16 is in them
// because it forces emoji presentation on characters that are otherwise textual. The face's own
// cmap then has the final say: a dingbat the emoji font does not carry stays with the styled
// font rather than falling back to whatever the system offers.
bool isEmojiCluster(const QString &cluster, SkTypeface &emojiFace)
{
    const QList<uint> points = cluster.toUcs4();

    bool candidate = false;
    for (const uint point : points) {
        if (point == 0xFE0F || (point >= 0x1F000 && point <= 0x1FAFF)
            || (point >= 0x2600 && point <= 0x27BF) || (point >= 0x2B00 && point <= 0x2BFF)) {
            candidate = true;
            break;
        }
    }
    if (!candidate)
        return false;

    for (const uint point : points) {
        // Joiners, selectors and tag characters glue a sequence together and are in no cmap;
        // only the visible characters say anything about coverage.
        if (point == 0x200D || point == 0xFE0E || point == 0xFE0F
            || (point >= 0xE0020 && point <= 0xE007F))
            continue;
        if (emojiFace.unicharToGlyph(SkUnichar(point)) == 0)
            return false;
    }
    return true;
}

struct RunData
{
    int line = 0;
    SkFont font;
    float originX = 0;
    float advanceX = 0;
    std::vector<SkGlyphID> glyphs;
    std::vector<SkPoint> positions;
    std::vector<uint32_t> starts; // count + 1
};

skt::TextStyle makeTextStyle(const QString &family, int weight, bool italic, double px, double letterSpacing)
{
    skt::TextStyle style;
    style.setFontFamilies({SkString(family.toUtf8().constData())});
    style.setFontSize(float(px));
    style.setFontStyle(SkFontStyle(weight, SkFontStyle::kNormal_Width,
                                   italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant));
    style.setLetterSpacing(float(letterSpacing));
    return style;
}

bool rightToLeft(const QString &source)
{
    for (const uint cp : source.toUcs4()) {
        const QChar::Direction d = QChar::direction(cp);
        if (d == QChar::DirL)
            return false;
        if (d == QChar::DirR || d == QChar::DirAL)
            return true;
    }
    return false;
}

// Colour glyphs have to be drawn as glyph images. Their outlines and bounds say nothing reliable:
// a bitmap strike (CBDT, Samsung's sbix) can report empty bounds and a COLR base glyph can carry a
// placeholder outline, so the font's tables decide.
bool isColourTypeface(const SkTypeface *typeface)
{
    if (!typeface)
        return false;
    static QMutex mutex;
    static QHash<SkTypefaceID, bool> known;
    QMutexLocker lock(&mutex);
    const auto it = known.constFind(typeface->uniqueID());
    if (it != known.constEnd())
        return it.value();
    bool colour = false;
    for (const SkFourByteTag tag : {SkSetFourByteTag('C', 'B', 'D', 'T'), SkSetFourByteTag('s', 'b', 'i', 'x'),
                                    SkSetFourByteTag('C', 'O', 'L', 'R'), SkSetFourByteTag('S', 'V', 'G', ' ')}) {
        if (typeface->getTableSize(tag) > 0) {
            colour = true;
            break;
        }
    }
    known.insert(typeface->uniqueID(), colour);
    return colour;
}

QRectF toQRect(const SkRect &r)
{
    return QRectF(r.left(), r.top(), r.width(), r.height());
}

} // namespace

TextLayoutResult layoutStyledText(const QString &text, const drift::TextStyle &style, double renderScale,
                                  double wrapWidth, double blockHeight, WordSplit split,
                                  const QList<WordMark> &marks)
{
    const QString source = drift::applyTextCase(text, style.textCase);

    // No early-out for text without words: the inline editor still needs the paragraph to place a
    // caret in empty or whitespace-only text. Such a set has no pieces, so nothing paints.
    const QList<WordRange> ranges = wordRanges(source);

    int longestIndex = 0;
    for (int i = 1; i < ranges.size(); ++i) {
        if (ranges.at(i).length > ranges.at(longestIndex).length)
            longestIndex = i;
    }

    // Each word's role, and the size / face variant it is shaped in. Active never reflows: its look
    // is painted over the layout, so it is laid out as Base, with room left around it (gapExtra).
    const int ruleRole = drift::wordAccentRuleRole(style.accent.rule);
    QList<int> wordRole;
    wordRole.reserve(ranges.size());
    for (int i = 0; i < ranges.size(); ++i) {
        int role = 0;
        if (i < marks.size() && marks.at(i).role >= 0)
            role = qMin(marks.at(i).role, drift::kWordRoleCount - 1);
        else if (ruleRole > 0 && accentedWord(style.accent, i, static_cast<int>(ranges.size()), longestIndex))
            role = ruleRole;
        wordRole.append(role);
    }

    // Catalog lookups take the catalog's lock, so they happen before the layout lock is held:
    // the catalog registers fonts under it in the opposite order.
    // The emoji font registers lazily, and any registration rebuilds the provider and drops the
    // weight instances, so it has to exist before resolveFont makes this layout's.
    const QString emojiFamily = emojiFontFamily();
    const ResolvedFont resolved = resolveFont(style);

    const double letterSpacing = qFuzzyIsNull(style.letterSpacing) ? 0.0 : style.letterSpacing * renderScale;
    const double basePx = qMax(0.5, style.pixelSize * renderScale);
    struct Variant { double px; ResolvedFont font; double scale; };
    QList<Variant> variants{{basePx, resolved, 1.0}};
    QList<int> variantOfWord(ranges.size(), 0);
    for (int i = 0; i < ranges.size(); ++i) {
        const int role = wordRole.at(i);
        const double markScale = i < marks.size() && marks.at(i).scale > 0.0 ? marks.at(i).scale : 1.0;
        drift::WordRoleStyle rs = role == drift::kRoleActive ? drift::WordRoleStyle{} : drift::textRoleStyle(style, role);
        const bool markBold = i < marks.size() && marks.at(i).bold;
        const bool markItalic = i < marks.size() && marks.at(i).italic;
        if (markBold)
            rs.weight = 700;
        if (markItalic)
            rs.italic = 1;
        if (!rs.changesLayout() && qFuzzyCompare(markScale, 1.0))
            continue;
        const double factor = (rs.scale > 0.0 ? rs.scale : 1.0) * markScale;
        const double px = qMax(0.5, style.pixelSize * factor * renderScale);
        ResolvedFont font = resolved;
        if (rs.weight > 0 || rs.italic >= 0 || !rs.fontFamily.isEmpty()) {
            drift::TextStyle faced = style;
            if (!rs.fontFamily.isEmpty())
                faced.fontFamily = rs.fontFamily;
            if (rs.weight > 0)
                faced.fontWeight = rs.weight;
            if (rs.italic >= 0)
                faced.italic = rs.italic == 1;
            font = resolveFont(faced);
        }
        int found = -1;
        for (int v = 0; v < variants.size(); ++v) {
            if (variants.at(v).px == px && variants.at(v).font.family == font.family
                && variants.at(v).font.weight == font.weight && variants.at(v).font.italic == font.italic)
                found = v;
        }
        if (found < 0) {
            variants.append({px, font, factor});
            found = static_cast<int>(variants.size() - 1);
        }
        variantOfWord[i] = found;
    }
    bool mixedSizes = false;
    for (int i = 0; i < ranges.size(); ++i)
        mixedSizes = mixedSizes || variants.at(variantOfWord.at(i)).px != basePx;

    std::lock_guard<std::recursive_mutex> lock(drift::skia::textLayoutMutex());

    sk_sp<skt::FontCollection> collection = drift::skia::textFontCollection();
    const sk_sp<SkTypeface> emojiFace = emojiFamily.isEmpty() ? nullptr : drift::skia::registeredTypeface(emojiFamily);

    const Utf8Text utf8 = toUtf8(source);

    // Grapheme ordinal of every text position, spaces included, for the animator's character
    // domain.
    const QList<int> graphemes = graphemeBoundaries(source, 0, static_cast<int>(source.size()));
    QList<int> graphemeAt(source.size() + 1, 0);
    {
        int ordinal = 0;
        for (int g = 0; g + 1 < graphemes.size(); ++g, ++ordinal)
            for (int pos = graphemes.at(g); pos < graphemes.at(g + 1); ++pos)
                graphemeAt[pos] = ordinal;
        graphemeAt[source.size()] = ordinal;
    }

    // Emoji clusters take the colour face first, whatever the styled font would do with them.
    QList<bool> emojiAt(source.size() + 1, false);
    if (emojiFace) {
        for (int g = 0; g + 1 < graphemes.size(); ++g) {
            const int cs = graphemes.at(g);
            const int ce = graphemes.at(g + 1);
            if (isEmojiCluster(source.mid(cs, ce - cs), *emojiFace)) {
                for (int p = cs; p < ce; ++p)
                    emojiAt[p] = true;
            }
        }
    }
    QList<int> variantAt(source.size() + 1, 0);
    for (int wi = 0; wi < ranges.size(); ++wi) {
        for (int p = ranges.at(wi).start; p < ranges.at(wi).start + ranges.at(wi).length; ++p)
            variantAt[p] = variantOfWord.at(wi);
    }

    const auto styleFor = [&](int variant, bool emoji, double extraSpacing) {
        const Variant &v = variants.at(variant);
        return emoji ? makeTextStyle(emojiFamily, 400, false, v.px, letterSpacing + extraSpacing)
                     : makeTextStyle(v.font.family, v.font.weight, v.font.italic, v.px, letterSpacing + extraSpacing);
    };

    skt::ParagraphStyle paragraphStyle;
    paragraphStyle.setTextStyle(styleFor(0, false, 0.0));
    // Alignment is applied by hand below, so it stays correct with NoWrap, where the natural text
    // can be wider than the box.
    paragraphStyle.setTextAlign(skt::TextAlign::kLeft);
    paragraphStyle.setTextDirection(rightToLeft(source) ? skt::TextDirection::kRtl : skt::TextDirection::kLtr);
    paragraphStyle.setApplyRoundingHack(false);

    static const sk_sp<SkUnicode> unicode = SkUnicodes::ICU::Make();
    QList<double> gapExtra(source.size(), 0.0); // added after the character, on spaces only
    const auto buildParagraph = [&] {
        std::unique_ptr<skt::ParagraphBuilder> builder =
            skt::ParagraphBuilder::make(paragraphStyle, collection, unicode);
        for (int start = 0; start < source.size();) {
            const int variant = variantAt.at(start);
            const bool emoji = emojiAt.at(start);
            const double extra = gapExtra.at(start);
            int end = start + 1;
            while (end < source.size() && variantAt.at(end) == variant && emojiAt.at(end) == emoji
                   && gapExtra.at(end) == extra)
                ++end;
            builder->pushStyle(styleFor(variant, emoji, extra));
            builder->addText(utf8.text.data() + utf8.u8At.at(start), size_t(utf8.u8At.at(end) - utf8.u8At.at(start)));
            builder->pop();
            start = end;
        }
        return std::shared_ptr<skt::Paragraph>(builder->Build());
    };
    std::shared_ptr<skt::Paragraph> paragraph = buildParagraph();

    // The word being spoken is enlarged about its centre at paint time. Widen the gaps it would grow
    // over, so at least half a space stays clear whichever neighbour is active.
    if (const double growth = spokenWordGrowth(style); growth > 1.0 && ranges.size() > 1) {
        paragraph->layout(1.0e6f);
        const auto widthOf = [&](int from, int to) {
            double width = 0.0;
            for (const skt::TextBox &box : paragraph->getRectsForRange(
                     unsigned(from), unsigned(to), skt::RectHeightStyle::kTight, skt::RectWidthStyle::kTight))
                width += box.rect.width();
            return width;
        };
        for (int i = 0; i + 1 < ranges.size(); ++i) {
            const int gapStart = ranges.at(i).start + ranges.at(i).length;
            const int next = ranges.at(i + 1).start;
            if (source.at(gapStart) == QLatin1Char('\n') || source.at(gapStart) == QChar::LineSeparator)
                continue;
            const double widest = qMax(widthOf(ranges.at(i).start, gapStart), widthOf(next, next + ranges.at(i + 1).length));
            gapExtra[gapStart] = qMax(0.0, widest * (growth - 1.0) * 0.5 - widthOf(gapStart, next) * 0.5);
        }
        // Cursive scripts (Arabic) take no letter spacing; this lets their spaces have it.
        paragraphStyle.setLetterSpacingByCSSSpec(true);
        paragraph = buildParagraph();
    }
    paragraph->layout(style.wraps() ? float(qMax(1.0, wrapWidth)) : 1.0e6f);

    std::vector<skt::LineMetrics> lines;
    paragraph->getLineMetrics(lines);
    // An empty paragraph may report no line at all; the caret still sits on one.
    if (lines.empty())
        lines.emplace_back(size_t(0), size_t(0), size_t(0), size_t(0), true);
    const int lineCount = int(lines.size());

    std::vector<RunData> runs;
    paragraph->visit([&](int line, const skt::Paragraph::VisitorInfo *info) {
        if (!info || info->count <= 0)
            return;
        RunData run;
        run.line = line;
        run.font = info->font;
        run.font.setHinting(SkFontHinting::kNone);
        run.font.setSubpixel(true);
        run.font.setLinearMetrics(true);
        run.originX = info->origin.fX;
        run.advanceX = info->advanceX;
        run.glyphs.assign(info->glyphs, info->glyphs + info->count);
        run.positions.assign(info->positions, info->positions + info->count);
        run.starts.assign(info->utf8Starts, info->utf8Starts + info->count + 1);
        runs.push_back(std::move(run));
    });

    // A caret (and a character-split piece) may only stop where a grapheme boundary is also a
    // shaping-cluster boundary: UAX #29 alone splits Sinhala conjuncts and pre-base vowels that
    // HarfBuzz draws as one glyph group.
    QList<bool> insideCluster(source.size() + 1, false);
    for (int p = 0; p < source.size();) {
        int next = p + (source.at(p).isHighSurrogate() && p + 1 < source.size() ? 2 : 1);
        skt::Paragraph::GlyphClusterInfo cluster;
        if (paragraph->getGlyphClusterAt(size_t(utf8.u8At.at(p)), &cluster)
            && cluster.fClusterTextRange.end < size_t(utf8.u16At.size())) {
            const int clusterEnd = utf8.u16At.at(int(cluster.fClusterTextRange.end));
            if (clusterEnd > next) {
                for (int q = next; q < clusterEnd; ++q)
                    insideCluster[q] = true;
                next = clusterEnd;
            }
        }
        p = next;
    }
    const auto validStop = [&](int pos) { return !insideCluster.at(pos); };

    auto layoutData = std::make_shared<ParagraphLayout>();
    layoutData->paragraph = paragraph;
    layoutData->text = source;
    layoutData->emPx = basePx;
    for (const int stop : graphemes) {
        if (validStop(stop))
            layoutData->caretStops.append(stop);
    }

    // Primary metrics decide the line step and baseline, as the font's own line spacing did; a
    // scaled accent makes the line's own box (from the paragraph) the authority instead.
    sk_sp<SkTypeface> primary;
    {
        const std::vector<sk_sp<SkTypeface>> found = collection->findTypefaces(
            {SkString(resolved.family.toUtf8().constData())},
            SkFontStyle(resolved.weight, SkFontStyle::kNormal_Width,
                        resolved.italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant));
        if (!found.empty())
            primary = found.front();
    }
    if (!primary)
        primary = drift::skia::systemFontMgr()->legacyMakeTypeface(nullptr, SkFontStyle());
    struct Metrics { double ascent = 0, descent = 0, leading = 0; };
    const auto metricsFor = [&](double px) {
        SkFont font(primary, float(px));
        font.setHinting(SkFontHinting::kNone);
        font.setSubpixel(true);
        font.setLinearMetrics(true);
        SkFontMetrics m;
        font.getMetrics(&m);
        return Metrics{-double(m.fAscent), double(m.fDescent), double(m.fLeading)};
    };
    QList<Metrics> variantMetrics;
    for (const Variant &v : variants)
        variantMetrics.append(metricsFor(v.px));
    const Metrics baseMetrics = variantMetrics.first();

    QList<double> steps;
    steps.reserve(lineCount);
    double totalH = 0.0;
    for (int i = 0; i < lineCount; ++i) {
        const double natural = mixedSizes ? lines[static_cast<std::size_t>(i)].fAscent + lines[static_cast<std::size_t>(i)].fDescent
                                          : baseMetrics.ascent + baseMetrics.descent + baseMetrics.leading;
        const double step = natural * qMax(0.1, style.lineHeight);
        steps.append(step);
        totalH += step;
    }

    double blockTop = 0.0;
    if (style.valign == drift::TextVAlign::Middle)
        blockTop = (blockHeight - totalH) * 0.5;
    else if (style.valign == drift::TextVAlign::Bottom)
        blockTop = blockHeight - totalH;
    layoutData->blockTop = blockTop;
    layoutData->naturalHeight = totalH;

    QList<StyledWord> words;
    double y = 0.0;
    for (int i = 0; i < lineCount; ++i) {
        const skt::LineMetrics &lm = lines[static_cast<std::size_t>(i)];
        layoutData->naturalWidth = qMax(layoutData->naturalWidth, lm.fWidth);
        const double lineTop = y;
        y += steps.at(i);

        double lineX = 0.0;
        if (style.align == drift::TextAlign::Center)
            lineX = (wrapWidth - lm.fWidth) * 0.5;
        else if (style.align == drift::TextAlign::Right)
            lineX = wrapWidth - lm.fWidth;

        const double baseline = blockTop + lineTop + (mixedSizes ? lm.fAscent : baseMetrics.ascent);
        layoutData->lineX.append(lineX);
        layoutData->lineBaseline.append(baseline);
        layoutData->lineAscent.append(mixedSizes ? lm.fAscent : baseMetrics.ascent);
        layoutData->lineDescent.append(mixedSizes ? lm.fDescent : baseMetrics.descent);
        layoutData->lineStart.append(qMin(int(lm.fStartIndex), int(source.size())));
        layoutData->lineEnd.append(qMin(int(lm.fEndIndex), int(source.size())));
        layoutData->lineVisibleEnd.append(lm.fHardBreak ? qMin(int(lm.fEndIndex), int(source.size()))
                                                         : qMin(int(lm.fEndExcludingWhitespaces), int(source.size())));
        layoutData->lineHardBreak.append(lm.fHardBreak);

        // LineMetrics indexes are UTF-16, unlike the visitor's and the cluster queries'.
        const int start = int(lm.fStartIndex);
        const int end = qMin(int(lm.fEndIncludingNewline), int(source.size()));
        if (end <= start)
            continue;

        for (int wi = 0; wi < ranges.size(); ++wi) {
            // A word wider than the box is broken across lines; each fragment is clamped to the
            // line and keeps the whole word's index and accent.
            const int ws = qMax(ranges.at(wi).start, start);
            const int we = qMin(ranges.at(wi).start + ranges.at(wi).length, end);
            if (we <= ws)
                continue;

            const Metrics &wordMetrics = variantMetrics.at(variantOfWord.at(wi));

            auto appendRun = [&](int from, int to) {
                QString slice = source.mid(from, to - from);
                if (slice.trimmed().isEmpty())
                    return;

                // The glyphs come from the line's own shaping, not a re-shaped slice: a piece
                // cut from a word keeps its joined forms and marks, and RTL runs keep their
                // visual order. A glyph belongs to the piece holding the start of its cluster,
                // so a ligature spanning several pieces stays with the first.
                const uint32_t from8 = uint32_t(utf8.u8At.at(from));
                const uint32_t to8 = uint32_t(utf8.u8At.at(to));
                SkPathBuilder builder;
                bool anyGlyph = false;
                bool anyOutline = false;
                bool anyBounds = false;
                auto geometry = std::make_shared<PieceGeometry>();
                float gx0 = std::numeric_limits<float>::max();
                float gx1 = std::numeric_limits<float>::lowest();
                for (const RunData &run : runs) {
                    if (run.line != i)
                        continue;
                    for (size_t g = 0; g < run.glyphs.size(); ++g) {
                        if (run.starts[g] < from8 || run.starts[g] >= to8)
                            continue;
                        anyGlyph = true;
                        const float gx = float(lineX) + run.originX + run.positions[g].fX;
                        const float gy = float(baseline) + run.positions[g].fY;
                        gx0 = std::min(gx0, gx);
                        gx1 = std::max(gx1, gx + (g + 1 < run.glyphs.size() ? run.positions[g + 1].fX - run.positions[g].fX
                                                                           : run.advanceX - run.positions[g].fX));
                        // Winding, not odd-even: at heavy weights adjacent glyph contours overlap,
                        // and odd-even punches those overlaps out as holes.
                        const std::optional<SkPath> outline = isColourTypeface(run.font.getTypeface())
                            ? std::nullopt : run.font.getPath(run.glyphs[g]);
                        if (isColourTypeface(run.font.getTypeface())) {
                            anyBounds = true;
                        } else if (outline && !outline->isEmpty()) {
                            anyOutline = true;
                            builder.addPath(*outline, gx, gy);
                        } else if (!run.font.getBounds(run.glyphs[g], nullptr).isEmpty()) {
                            anyBounds = true;
                        }
                        if (geometry->glyphs.empty())
                            geometry->font = run.font;
                        if (run.font.getTypeface() == geometry->font.getTypeface()) {
                            geometry->glyphs.push_back(run.glyphs[g]);
                            geometry->positions.push_back({gx, gy});
                        }
                    }
                }
                if (!anyGlyph)
                    return;

                double x0 = gx0;
                double x1 = gx1;
                const std::vector<skt::TextBox> boxes =
                    paragraph->getRectsForRange(unsigned(from), unsigned(to), skt::RectHeightStyle::kTight,
                                                skt::RectWidthStyle::kTight);
                if (!boxes.empty()) {
                    x0 = std::numeric_limits<double>::max();
                    x1 = std::numeric_limits<double>::lowest();
                    for (const skt::TextBox &box : boxes) {
                        x0 = std::min(x0, lineX + box.rect.left());
                        x1 = std::max(x1, lineX + box.rect.right());
                    }
                }

                StyledWord word;
                word.cellRect = QRectF(x0, baseline - wordMetrics.ascent, x1 - x0,
                                       wordMetrics.ascent + wordMetrics.descent);
                if (!anyOutline && anyBounds) {
                    geometry->colour = true;
                    word.colour = true;
                    word.inkRect = word.cellRect;
                } else {
                    geometry->glyphs.clear();
                    geometry->positions.clear();
                    geometry->path = builder.detach();
                    const QRectF ink = toQRect(geometry->path.getBounds());
                    if (ink.isEmpty())
                        return;
                    word.inkRect = ink;
                }
                word.geometry = std::move(geometry);
                word.baselineY = baseline;
                word.index = wi;
                word.line = i;
                word.role = wordRole.at(wi);
                word.accent = word.role > 0;
                word.scale = variants.at(variantOfWord.at(wi)).scale;
                if (wi < marks.size())
                    word.markColor = marks.at(wi).color;
                word.charIndex = graphemeAt.at(from);
                word.nonSpaceIndex = static_cast<int>(words.size());
                word.textStart = from;
                word.textLength = to - from;
                words.append(word);
            };

            // Break the piece into runs of ordinary text and single emoji clusters, so each
            // emoji is its own piece and drawable bitmap; with no emoji in the piece this is the
            // one whole-piece run.
            auto emitPiece = [&](int from, int to) {
                const QList<int> stops = graphemeBoundaries(source, from, to);
                int runStart = -1;
                for (int s = 0; s + 1 < stops.size(); ++s) {
                    const int cs = stops.at(s);
                    const int ce = stops.at(s + 1);
                    if (emojiAt.at(cs)) {
                        if (runStart >= 0)
                            appendRun(runStart, cs);
                        runStart = -1;
                        appendRun(cs, ce);
                    } else if (runStart < 0) {
                        runStart = cs;
                    }
                }
                if (runStart >= 0)
                    appendRun(runStart, to);
            };

            if (split == WordSplit::Characters) {
                // Cluster by cluster, not QChar by QChar: a flag, a ZWJ sequence or a Sinhala
                // conjunct is one character to the reader and must animate as one.
                const QList<int> stops = graphemeBoundaries(source, ws, we);
                int from = ws;
                for (int s = 1; s < stops.size(); ++s) {
                    if (s + 1 < stops.size() && !validStop(stops.at(s)))
                        continue;
                    emitPiece(from, stops.at(s));
                    from = stops.at(s);
                }
            } else {
                emitPiece(ws, we);
            }
        }
    }
    return {words, layoutData};
}

int unresolvedGlyphs(const ParagraphLayout &layout)
{
    std::lock_guard<std::recursive_mutex> lock(drift::skia::textLayoutMutex());
    return drift::skia::paragraphOf(layout) ? drift::skia::paragraphOf(layout)->unresolvedGlyphs() : 0;
}

QString firstFontFamily(const ParagraphLayout &layout)
{
    std::lock_guard<std::recursive_mutex> lock(drift::skia::textLayoutMutex());
    skt::Paragraph *paragraph = drift::skia::paragraphOf(layout);
    if (!paragraph)
        return {};
    SkString family;
    paragraph->getFontAt(0).getTypeface()->getFamilyName(&family);
    return QString::fromUtf8(family.c_str());
}

// ---------------------------------------------------------------------------------------------
// Inline-editor geometry

namespace {

skt::Paragraph *paragraphIn(const FragmentSet &set)
{
    return set.paragraph ? drift::skia::paragraphOf(*set.paragraph) : nullptr;
}

int lineOf(const ParagraphLayout &layout, int pos)
{
    int line = 0;
    for (int i = 0; i < layout.lineStart.size() && layout.lineStart.at(i) <= pos; ++i)
        line = i;
    return line;
}

// The caret stop at or below / above / nearest `pos`.
int stopBelow(const QList<int> &stops, int pos)
{
    const auto it = std::upper_bound(stops.cbegin(), stops.cend(), pos);
    return it == stops.cbegin() ? (stops.isEmpty() ? pos : stops.first()) : *(it - 1);
}

int stopAbove(const QList<int> &stops, int pos)
{
    const auto it = std::lower_bound(stops.cbegin(), stops.cend(), pos);
    return it == stops.cend() ? (stops.isEmpty() ? pos : stops.last()) : *it;
}

int stopNearest(const QList<int> &stops, int pos)
{
    const int below = stopBelow(stops, pos);
    const int above = stopAbove(stops, pos);
    return pos - below <= above - pos ? below : above;
}

// The paragraph-space band of a line is [baseline - ascent, baseline + descent]; a box belongs to
// the line its vertical middle falls in.
int lineOfBox(const std::vector<skt::LineMetrics> &lines, const skt::TextBox &box)
{
    const double mid = (box.rect.top() + box.rect.bottom()) * 0.5;
    int best = 0;
    double bestDistance = std::numeric_limits<double>::max();
    for (int i = 0; i < int(lines.size()); ++i) {
        const double distance = std::abs(mid - (lines[static_cast<std::size_t>(i)].fBaseline
                                                - lines[static_cast<std::size_t>(i)].fAscent * 0.5
                                                + lines[static_cast<std::size_t>(i)].fDescent * 0.5));
        if (distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    return best;
}

double caretX(skt::Paragraph &paragraph, const ParagraphLayout &layout, const std::vector<skt::LineMetrics> &lines,
              int line, int pos)
{
    const skt::LineMetrics &lm = lines[size_t(line)];
    const double lineX = layout.lineX.at(line);
    const auto boxOnLine = [&](int from, int to, skt::TextBox *out) {
        for (const skt::TextBox &box :
             paragraph.getRectsForRange(unsigned(from), unsigned(to), skt::RectHeightStyle::kMax,
                                        skt::RectWidthStyle::kTight)) {
            if (lineOfBox(lines, box) == line) {
                *out = box;
                return true;
            }
        }
        return false;
    };
    const QList<int> &stops = layout.caretStops;
    const int next = stopAbove(stops, pos + 1);
    const auto before = std::lower_bound(stops.cbegin(), stops.cend(), pos);
    skt::TextBox box(SkRect::MakeEmpty(), skt::TextDirection::kLtr);
    // The grapheme after the caret, when it is on this line: its leading edge is the caret.
    if (next > pos && next <= layout.lineEnd.at(line) && boxOnLine(pos, next, &box))
        return lineX + (box.direction == skt::TextDirection::kLtr ? box.rect.left() : box.rect.right());
    if (before != stops.cbegin() && *(before - 1) >= layout.lineStart.at(line) && boxOnLine(*(before - 1), pos, &box))
        return lineX + (box.direction == skt::TextDirection::kLtr ? box.rect.right() : box.rect.left());
    return lineX + (rightToLeft(layout.text) ? lm.fWidth : 0.0);
}

} // namespace

const QList<int> &caretStops(const FragmentSet &set)
{
    static const QList<int> kNone;
    return set.paragraph ? set.paragraph->caretStops : kNone;
}

QRectF caretRect(const FragmentSet &set, int pos)
{
    std::lock_guard<std::recursive_mutex> lock(drift::skia::textLayoutMutex());
    skt::Paragraph *paragraph = paragraphIn(set);
    if (!paragraph || set.paragraph->lineStart.isEmpty())
        return {};
    const ParagraphLayout &layout = *set.paragraph;
    std::vector<skt::LineMetrics> lines;
    paragraph->getLineMetrics(lines);
    if (lines.empty())
        lines.emplace_back(size_t(0), size_t(0), size_t(0), size_t(0), true);
    pos = qBound(0, pos, int(layout.text.size()));
    const int line = qMin(lineOf(layout, pos), int(lines.size()) - 1);
    const double top = layout.lineBaseline.at(line) - layout.lineAscent.at(line);
    return QRectF(caretX(*paragraph, layout, lines, line, pos), top, 0.0,
                  layout.lineAscent.at(line) + layout.lineDescent.at(line));
}

QList<QRectF> selectionRects(const FragmentSet &set, int from, int to)
{
    std::lock_guard<std::recursive_mutex> lock(drift::skia::textLayoutMutex());
    skt::Paragraph *paragraph = paragraphIn(set);
    if (!paragraph || set.paragraph->lineStart.isEmpty())
        return {};
    const ParagraphLayout &layout = *set.paragraph;
    from = qBound(0, from, int(layout.text.size()));
    to = qBound(0, to, int(layout.text.size()));
    if (from > to)
        std::swap(from, to);
    if (from == to)
        return {};
    std::vector<skt::LineMetrics> lines;
    paragraph->getLineMetrics(lines);
    if (lines.empty())
        return {};

    QMap<int, QList<QPair<double, double>>> spans; // line -> [left, right]
    for (const skt::TextBox &box : paragraph->getRectsForRange(unsigned(from), unsigned(to),
                                                               skt::RectHeightStyle::kMax,
                                                               skt::RectWidthStyle::kTight)) {
        if (box.rect.width() < 0.01f)
            continue;
        const int line = qMin(lineOfBox(lines, box), int(layout.lineX.size()) - 1);
        const double x = layout.lineX.at(line);
        spans[line].append({x + box.rect.left(), x + box.rect.right()});
    }
    QList<QRectF> out;
    for (auto it = spans.begin(); it != spans.end(); ++it) {
        QList<QPair<double, double>> &list = it.value();
        std::sort(list.begin(), list.end());
        const double top = layout.lineBaseline.at(it.key()) - layout.lineAscent.at(it.key());
        const double height = layout.lineAscent.at(it.key()) + layout.lineDescent.at(it.key());
        double left = list.first().first;
        double right = list.first().second;
        for (int i = 1; i < list.size(); ++i) {
            if (list.at(i).first > right + 0.5) {
                out.append(QRectF(left, top, right - left, height));
                left = list.at(i).first;
            }
            right = qMax(right, list.at(i).second);
        }
        out.append(QRectF(left, top, right - left, height));
    }
    return out;
}

int hitTest(const FragmentSet &set, const QPointF &local)
{
    std::lock_guard<std::recursive_mutex> lock(drift::skia::textLayoutMutex());
    skt::Paragraph *paragraph = paragraphIn(set);
    if (!paragraph || set.paragraph->lineStart.isEmpty())
        return 0;
    const ParagraphLayout &layout = *set.paragraph;
    if (layout.text.isEmpty())
        return 0;
    std::vector<skt::LineMetrics> lines;
    paragraph->getLineMetrics(lines);
    if (lines.empty())
        return 0;

    int line = 0;
    double bestDistance = std::numeric_limits<double>::max();
    for (int i = 0; i < layout.lineBaseline.size() && i < int(lines.size()); ++i) {
        const double mid = layout.lineBaseline.at(i) + (layout.lineDescent.at(i) - layout.lineAscent.at(i)) * 0.5;
        const double distance = std::abs(local.y() - mid);
        if (distance < bestDistance) {
            bestDistance = distance;
            line = i;
        }
    }
    const skt::LineMetrics &lm = lines[size_t(line)];
    const double y = lm.fBaseline - layout.lineAscent.at(line) * 0.5 + layout.lineDescent.at(line) * 0.5;
    int pos = int(paragraph->getGlyphPositionAtCoordinate(float(local.x() - layout.lineX.at(line)), float(y)).position);
    pos = qBound(layout.lineStart.at(line), pos, int(layout.text.size()));
    // Past the end of a soft-wrapped line Skia answers with the next line's first offset, which
    // would put the caret on that line; stay before the spaces the wrap left.
    if (line + 1 < layout.lineStart.size() && pos >= layout.lineStart.at(line + 1))
        pos = qMax(layout.lineStart.at(line), layout.lineVisibleEnd.at(line));
    return stopNearest(layout.caretStops, pos);
}

std::pair<int, int> wordAt(const FragmentSet &set, int pos)
{
    std::lock_guard<std::recursive_mutex> lock(drift::skia::textLayoutMutex());
    skt::Paragraph *paragraph = paragraphIn(set);
    if (!paragraph || !set.paragraph || set.paragraph->text.isEmpty())
        return {0, 0};
    const ParagraphLayout &layout = *set.paragraph;
    pos = qBound(0, pos, int(layout.text.size()) - 1);
    const auto range = paragraph->getWordBoundary(unsigned(pos));
    int start = qBound(0, int(range.start), int(layout.text.size()));
    int end = qBound(start, int(range.end), int(layout.text.size()));
    return {stopBelow(layout.caretStops, start), stopAbove(layout.caretStops, end)};
}

int lineMoveCaret(const FragmentSet &set, int pos, int deltaLines, double preferredX)
{
    std::lock_guard<std::recursive_mutex> lock(drift::skia::textLayoutMutex());
    if (!set.paragraph || set.paragraph->lineStart.isEmpty())
        return pos;
    const ParagraphLayout &layout = *set.paragraph;
    pos = qBound(0, pos, int(layout.text.size()));
    const int target = lineOf(layout, pos) + deltaLines;
    if (target < 0)
        return 0;
    if (target >= layout.lineStart.size())
        return int(layout.text.size());
    if (std::isnan(preferredX))
        preferredX = caretRect(set, pos).x();
    const double mid = layout.lineBaseline.at(target) + (layout.lineDescent.at(target) - layout.lineAscent.at(target)) * 0.5;
    return hitTest(set, QPointF(preferredX, mid));
}

int lineEdge(const FragmentSet &set, int pos, bool end)
{
    if (!set.paragraph || set.paragraph->lineStart.isEmpty())
        return pos;
    const ParagraphLayout &layout = *set.paragraph;
    const int line = lineOf(layout, qBound(0, pos, int(layout.text.size())));
    if (!end)
        return stopBelow(layout.caretStops, layout.lineStart.at(line));
    const bool last = line + 1 >= layout.lineStart.size();
    const int target = last || layout.lineHardBreak.at(line)
                           ? layout.lineEnd.at(line)
                           : qMax(layout.lineStart.at(line), layout.lineVisibleEnd.at(line));
    return stopBelow(layout.caretStops, target);
}

#else

int unresolvedGlyphs(const ParagraphLayout &)
{
    return 0;
}

QString firstFontFamily(const ParagraphLayout &)
{
    return {};
}

TextLayoutResult layoutStyledText(const QString &, const drift::TextStyle &, double, double, double,
                                  WordSplit, const QList<WordMark> &)
{
    return {};
}

const QList<int> &caretStops(const FragmentSet &)
{
    static const QList<int> kNone;
    return kNone;
}

QRectF caretRect(const FragmentSet &, int)
{
    return {};
}

QList<QRectF> selectionRects(const FragmentSet &, int, int)
{
    return {};
}

int hitTest(const FragmentSet &, const QPointF &)
{
    return 0;
}

std::pair<int, int> wordAt(const FragmentSet &, int)
{
    return {0, 0};
}

int lineMoveCaret(const FragmentSet &, int pos, int, double)
{
    return pos;
}

int lineEdge(const FragmentSet &, int pos, bool)
{
    return pos;
}

#endif // DRIFT_WITH_SKIA


QSizeF naturalTextSize(const QString &text, const TextStyle &style, double wrapWidth, double renderScale,
                      const QList<WordMark> &marks)
{
    const auto set = fragmentsFor(text, style, qMax(1.0, wrapWidth), 0.0, renderScale, WordSplit::Whole, marks);
    if (set && set->paragraph)
        return {set->paragraph->naturalWidth, qMax(1.0, set->paragraph->naturalHeight)};
    return {qMax(1.0, wrapWidth), qMax(1.0, style.pixelSize * style.lineHeight * renderScale)};
}

QMarginsF textBoxPadding(const TextStyle &style, bool insideBounds, double renderScale)
{
    return insideBounds && style.boxEnabled ? style.boxPaddingInsets() * renderScale : QMarginsF{};
}

QRectF textContentRect(const QRectF &boundsRect, const TextStyle &style, bool insideBounds, double renderScale)
{
    const QMarginsF p = textBoxPadding(style, insideBounds, renderScale);
    return {boundsRect.x() + p.left(), boundsRect.y() + p.top(),
            qMax(1.0, boundsRect.width() - p.left() - p.right()),
            qMax(1.0, boundsRect.height() - p.top() - p.bottom())};
}

QSizeF naturalTextBoxSize(const QString &text, const TextStyle &style, double boundsWidth,
                         bool insideBounds, double renderScale, const QList<WordMark> &marks)
{
    const QMarginsF p = textBoxPadding(style, insideBounds, renderScale);
    const QSizeF size = naturalTextSize(text, style, boundsWidth - p.left() - p.right(), renderScale, marks);
    return {size.width() + p.left() + p.right(), size.height() + p.top() + p.bottom()};
}

QSizeF unwrappedTextBoxSize(const QString &text, const TextStyle &style, bool insideBounds, double renderScale,
                            const QList<WordMark> &marks)
{
    TextStyle unwrapped = style;
    unwrapped.wordWrap = false;
    const QSizeF size = naturalTextBoxSize(text, unwrapped, 1.0, insideBounds, renderScale, marks);
    return {std::ceil(size.width()) + 1.0, size.height()};
}

double textBendRise(const drift::TextStyle &style)
{
    return std::abs(qBound(-100.0, style.pathBend, 100.0)) / 100.0 * 2.0 * style.pixelSize;
}

double highlightBleed(const drift::TextHighlight &highlight)
{
    return highlight.enabled ? highlight.padding + highlight.radius : 0.0;
}

double bleedFor(const drift::TextStyle &style)
{
    // Roles do not compound either: the widest stroke, pill and scale of any of them sets the margin.
    double roleStroke = 0.0;
    double roleHighlight = 0.0;
    double roleScale = 1.0;
    double roleUnderline = 0.0;
    for (int r = 1; r < drift::kWordRoleCount; ++r) {
        const drift::WordRoleStyle rs = drift::textRoleStyle(style, r);
        if (rs.underline.enabled)
            roleUnderline = qMax(roleUnderline, qMax(0.0, rs.underline.offset) + rs.underline.width);
        if (rs.strokeEnabled)
            roleStroke = qMax(roleStroke, rs.strokeWidth);
        roleHighlight = qMax(roleHighlight, highlightBleed(rs.highlight));
        roleScale = qMax(roleScale, rs.scale);
    }

    // Layers do not compound: the widest one sets the margin, plus the stroke every one of them
    // may be drawn over.
    const double stroke = qMax(drift::textStrokeWidth(style, false), roleStroke);
    // Shadow and glow silhouettes take the first stroke's corners.
    const drift::TextShadingLayer *firstStroke =
        drift::firstTextLayerOfKind(style.layers, drift::TextLayerKind::Stroke, true);
    const double silhouette =
        stroke * (firstStroke && firstStroke->join == drift::StrokeJoin::Miter ? firstStroke->miterLimit : 1.0);
    double widest = 0.0;
    for (const drift::TextShadingLayer &layer : style.layers) {
        if (!layer.enabled)
            continue;
        double reach = qMax(std::abs(layer.offsetX), std::abs(layer.offsetY)) + layer.blur * 2.0 + qMax(0.0, layer.spread)
                       + layer.sketchDeviation;
        if (layer.kind == drift::TextLayerKind::Stroke)
            reach += (layer.strokeAlign == drift::StrokeAlign::Inside    ? 0.0
                      : layer.strokeAlign == drift::StrokeAlign::Center ? layer.width * 0.5
                                                                         : layer.width)
                     * (layer.join == drift::StrokeJoin::Miter ? layer.miterLimit : 1.0);
        else if (layer.kind == drift::TextLayerKind::Extrude)
            reach += layer.width;
        else
            reach += silhouette;
        widest = qMax(widest, reach);
    }
    double bleed = qMax(widest, stroke);
    if (style.boxEnabled) {
        const QMarginsF padding = style.boxPaddingInsets();
        bleed += std::max({padding.left(), padding.top(), padding.right(), padding.bottom()}) + style.boxRadius;
        if (style.boxBorder.enabled && style.boxBorder.strokeAlign != StrokeAlign::Inside)
            bleed += style.boxBorder.width * qMax(1.0, style.boxBorder.miterLimit)
                      + qMax(qAbs(style.boxBorder.offsetX), qAbs(style.boxBorder.offsetY));
    }
    bleed += qMax(highlightBleed(style.wordHighlight), roleHighlight);
    if (style.underlineEnabled)
        bleed += style.underlineOffset + style.underlineWidth;
    bleed += roleUnderline;
    // A scaled word overshoots the block's line box on both sides.
    if (roleScale > 1.0)
        bleed += style.pixelSize * (roleScale - 1.0);
    // A bent baseline lifts (or drops) the middle of the line by the arc's rise.
    bleed += textBendRise(style);
    return bleed;
}

std::optional<drift::TextHighlight> highlightFor(const drift::TextStyle &style, int role)
{
    if (role > 0) {
        const drift::WordRoleStyle rs = drift::textRoleStyle(style, role);
        if (rs.highlight.enabled)
            return rs.highlight;
    }
    if (style.wordHighlight.enabled)
        return style.wordHighlight;
    return std::nullopt;
}

// Fill every word's outline shape into a scratch image and blur it once. One pass serves the whole


// Everything the block actually paints over: outlined glyphs plus any highlight pills. The box
// background sizes to this.
QRectF paintedBounds(const QList<StyledWord> &words, const drift::TextStyle &style, double renderScale)
{
    QRectF bounds;
    for (const StyledWord &word : words) {
        // A colour glyph has no path, so its cell is what the box background and the per-span ink test
        // have to size to — otherwise an emoji-only span is treated as empty and dropped.
        const drift::WordRoleStyle rs = drift::textRoleStyle(style, word.role);
        const double grow = (word.role > 0 && rs.strokeEnabled ? rs.strokeWidth : drift::textStrokeWidth(style, false)) * renderScale;
        QRectF piece = word.colour ? word.cellRect : word.inkRect.adjusted(-grow, -grow, grow, grow);
        if (const std::optional<drift::TextHighlight> highlight = highlightFor(style, word.role)) {
            const double pad = highlight->padding * renderScale;
            piece = piece.united(word.cellRect.adjusted(-pad, -pad, pad, pad));
        }
        bounds = bounds.isNull() ? piece : bounds.united(piece);
    }
    return bounds;
}

// ---------------------------------------------------------------------------------------------
// Fragment sets

namespace {

QMutex g_layoutMutex;
QCache<quint64, std::shared_ptr<const FragmentSet>> g_layoutCache(64);
LayoutCacheStats g_layoutStats;

} // namespace

std::shared_ptr<const FragmentSet> fragmentsFor(const QString &text, const drift::TextStyle &style, double wrapWidth,
                                                double blockHeight, double renderScale, WordSplit split,
                                                const QList<WordMark> &marks)
{
    const quint64 key = layoutKey(text, style, wrapWidth, blockHeight, renderScale, split, marks);
    {
        QMutexLocker lock(&g_layoutMutex);
        if (const auto *hit = g_layoutCache.object(key)) {
            ++g_layoutStats.hits;
            return *hit;
        }
        ++g_layoutStats.misses;
    }
    auto set = std::make_shared<FragmentSet>();
    set->key = key;
    set->split = split;
    TextLayoutResult laid = layoutStyledText(text, style, renderScale, wrapWidth, blockHeight, split, marks);
    set->frags = std::move(laid.words);
    set->paragraph = std::move(laid.paragraph);
    set->infos.reserve(set->frags.size());
    int lines = 0;
    int words = 0;
    for (const StyledWord &w : set->frags) {
        drift::textanim::FragmentInfo info;
        info.charIndex = w.charIndex;
        info.nonSpaceIndex = w.nonSpaceIndex;
        info.wordIndex = w.index;
        info.lineIndex = w.line;
        info.advance = w.cellRect.width();
        info.ascent = w.baselineY - w.cellRect.top();
        info.textStart = w.textStart;
        info.textLength = w.textLength;
        set->infos.append(info);
        lines = qMax(lines, w.line + 1);
        words = qMax(words, w.index + 1);
    }
    QString source = text;
    source.replace(QLatin1Char('\n'), QChar::LineSeparator);
    set->domains.chars =
        qMax(1, static_cast<int>(graphemeBoundaries(source, 0, static_cast<int>(source.size())).size() - 1));
    set->domains.nonSpaceChars = static_cast<int>(set->frags.size());
    set->domains.words = words;
    set->domains.lines = lines;
    set->ink = paintedBounds(set->frags, style, renderScale);
    QMutexLocker lock(&g_layoutMutex);
    g_layoutCache.insert(key, new std::shared_ptr<const FragmentSet>(set));
    return set;
}

void clearLayoutCache()
{
    QMutexLocker lock(&g_layoutMutex);
    g_layoutCache.clear();
}

LayoutCacheStats layoutCacheStats()
{
    QMutexLocker lock(&g_layoutMutex);
    return g_layoutStats;
}

void resetLayoutCacheStats()
{
    QMutexLocker lock(&g_layoutMutex);
    g_layoutStats = {};
}

WordSplit splitFor(const drift::textanim::ResolvedSlots &resolved, const drift::TextStyle &style)
{
    if (textBendRise(style) > 0.0)
        return WordSplit::Characters;
    const auto perCharacter = [](const QList<drift::TextAnimator> &animators) {
        for (const drift::TextAnimator &a : animators) {
            if (!a.enabled)
                continue;
            for (const drift::TextRangeSelector &s : a.selectors) {
                if (s.domain == drift::TextSelectorDomain::Chars
                    || s.domain == drift::TextSelectorDomain::CharsExcludingSpaces)
                    return true;
            }
        }
        return false;
    };
    if (perCharacter(resolved.in) || perCharacter(resolved.out) || perCharacter(resolved.loop))
        return WordSplit::Characters;
    for (const RoleEmphasis &e : roleEmphasisFor(style))
        if (perCharacter(e.resolved.in) || perCharacter(e.resolved.loop))
            return WordSplit::Characters;
    return WordSplit::Whole;
}

drift::textanim::EvalContext evalContextFor(const drift::TextStyle &style, const QRectF &layoutRect,
                                            double renderScale, drift::TimeUs windowStartUs,
                                            drift::TimeUs windowDurationUs, drift::TimeUs timelineUs,
                                            int activeWordIndex, const drift::textanim::WordTiming &timing)
{
    drift::textanim::EvalContext ctx;
    ctx.windowStartUs = windowStartUs;
    ctx.windowDurationUs = windowDurationUs;
    ctx.timelineUs = timelineUs;
    ctx.emPx = style.pixelSize * renderScale;
    ctx.boxWidthPx = layoutRect.width();
    ctx.boxHeightPx = layoutRect.height();
    ctx.renderScale = renderScale;
    ctx.alignFactor = style.align == drift::TextAlign::Left ? 0.0 : (style.align == drift::TextAlign::Right ? 1.0 : 0.5);
    ctx.activeWordIndex = activeWordIndex;
    ctx.words = timing;
    drift::textanim::resolveActiveWord(ctx);
    ctx.baseFillColor = drift::textFillColor(style, false);
    ctx.baseStrokeColor = drift::textStrokeColor(style, false);
    return ctx;
}

bool styleFollowsWordTiming(const drift::TextStyle &style, const drift::textanim::ResolvedSlots &resolved)
{
    if (style.accent.rule == drift::WordAccentRule::Karaoke)
        return true;
    for (const drift::WordRoleStyle &rs : style.roles)
        if (!rs.emphasisAnimation.isEmpty())
            return true;
    for (const QList<drift::TextAnimator> *list : {&resolved.in, &resolved.out, &resolved.loop})
        for (const drift::TextAnimator &a : *list)
            for (const drift::TextRangeSelector &sel : a.selectors)
                if (sel.driver == drift::TextSelectorDriver::Karaoke)
                    return true;
    return false;
}

double spokenWordGrowth(const drift::TextStyle &style)
{
    const auto growthOf = [](const QList<drift::TextAnimator> &animators, bool karaokeOnly) {
        double growth = 1.0;
        for (const drift::TextAnimator &a : animators) {
            const bool karaoke = std::any_of(a.selectors.begin(), a.selectors.end(), [](const drift::TextRangeSelector &s) {
                return s.driver == drift::TextSelectorDriver::Karaoke;
            });
            if (a.enabled && (karaoke || !karaokeOnly))
                growth *= qMax(1.0, a.props.scaleX.maxAbs() / 100.0);
        }
        return growth;
    };
    double growth = growthOf(drift::resolveTextAnimation(style.animation).resolved.loop, true);
    if (style.accent.rule == drift::WordAccentRule::Karaoke) {
        growth *= qMax(1.0, drift::textRoleStyle(style, drift::kRoleActive).scale);
        for (const RoleEmphasis &e : roleEmphasisFor(style))
            if (e.role == drift::kRoleActive)
                growth *= growthOf(e.resolved.loop, false);
    }
    return growth;
}

QList<RoleEmphasis> roleEmphasisFor(const drift::TextStyle &style)
{
    QList<RoleEmphasis> out;
    for (int r = 1; r < qMin<int>(static_cast<int>(style.roles.size()), drift::kWordRoleCount); ++r) {
        const QString id = style.roles.at(r).emphasisAnimation;
        if (id.isEmpty())
            continue;
        const std::optional<drift::TextAnimationPreset> preset =
            drift::TextAnimationPresetCatalog::instance().presetForId(id);
        if (!preset)
            continue;
        RoleEmphasis e;
        e.role = r;
        drift::TextAnimationSlot slot;
        slot.presetId = id;
        if (preset->supportsSlot(drift::TextAnimSlotKind::In) || !preset->supportsSlot(drift::TextAnimSlotKind::Loop))
            e.set.in = slot;
        else
            e.set.loop = slot;
        const drift::ResolvedTextAnimation full = drift::resolveTextAnimation(e.set);
        e.set = full.set;
        e.resolved = full.resolved;
        out.append(e);
    }
    return out;
}

drift::textanim::Frame evaluateTextFrame(const drift::TextStyle &style, const drift::TextAnimationSet &set,
                                         const drift::textanim::ResolvedSlots &resolved, const FragmentSet &fragments,
                                         const drift::textanim::EvalContext &ctx, int paintActiveWord,
                                         drift::textanim::Bounds *envelope)
{
    drift::textanim::Frame frame =
        drift::textanim::evaluateTextAnimation(set, resolved, fragments.infos, fragments.domains, ctx);
    drift::textanim::Bounds bounds = drift::textanim::animationBounds(resolved, ctx);
    const QList<RoleEmphasis> emphases = roleEmphasisFor(style);
    if (!emphases.isEmpty()) {
        for (const RoleEmphasis &e : emphases) {
            const drift::textanim::Bounds b = drift::textanim::animationBounds(e.resolved, ctx);
            bounds.maxDx = qMax(bounds.maxDx, b.maxDx);
            bounds.maxDy = qMax(bounds.maxDy, b.maxDy);
            bounds.maxBlurPx = qMax(bounds.maxBlurPx, b.maxBlurPx);
            bounds.maxScale = qMax(bounds.maxScale, b.maxScale);
            bounds.maxRotationDeg = qMax(bounds.maxRotationDeg, b.maxRotationDeg);
            bounds.maxTrackingPx = qMax(bounds.maxTrackingPx, b.maxTrackingPx);
        }
        QList<int> done;
        for (int i = 0; i < fragments.frags.size(); ++i) {
            const int word = fragments.frags.at(i).index;
            if (done.contains(word) || word < 0 || word >= ctx.words.startUs.size() || word >= ctx.words.endUs.size())
                continue;
            done.append(word);
            int role = fragments.frags.at(i).role;
            if (role == drift::kRoleBase && word == paintActiveWord)
                role = drift::kRoleActive;
            for (const RoleEmphasis &e : emphases) {
                if (e.role == role)
                    drift::textanim::applyWordAnimation(frame, e.set, e.resolved, fragments.infos, word,
                                                        ctx.words.startUs.at(word), ctx.words.endUs.at(word), ctx);
            }
        }
    }
    if (envelope)
        *envelope = bounds;
    return frame;
}

double pillTweenProgress(const drift::TextHighlight &highlight, drift::TimeUs sinceSwitchUs)
{
    if (highlight.tweenMs <= 0 || sinceSwitchUs < 0)
        return 1.0;
    const double x = double(sinceSwitchUs) / (double(highlight.tweenMs) * 1000.0);
    return x >= 1.0 ? 1.0 : highlight.ease.value(x);
}

QRectF lerpPillRect(const QRectF &from, const QRectF &to, double progress)
{
    if (from.isNull())
        return to;
    const auto mix = [progress](double a, double b) { return a + (b - a) * progress; };
    return QRectF(mix(from.x(), to.x()), mix(from.y(), to.y()), mix(from.width(), to.width()),
                  mix(from.height(), to.height()));
}

double emojiPopScale(drift::TimeUs sinceStartUs)
{
    if (sinceStartUs < 0)
        return 0.0;
    if (sinceStartUs >= kEmojiPopUs)
        return 1.0;
    drift::TextEaseSpec back;
    back.kind = drift::TextEaseKind::Back;
    return back.value(double(sinceStartUs) / double(kEmojiPopUs));
}

double wordSweepProgress(drift::TimeUs timelineUs, drift::TimeUs startUs, drift::TimeUs endUs)
{
    if (timelineUs <= startUs)
        return 0.0;
    if (endUs <= startUs || timelineUs >= endUs)
        return 1.0;
    return double(timelineUs - startUs) / double(endUs - startUs);
}

} // namespace drift::text
