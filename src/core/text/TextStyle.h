#pragma once

#include "core/animation/Keyframe.h"
#include "core/text/animation/TextAnimator.h"
#include "core/text/TextShading.h"
#include "core/text/TextSolid.h"
#include "core/base/Time.h"

#include <QColor>
#include <QMarginsF>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <optional>

namespace drift {

enum class TextAlign { Left, Center, Right };
enum class TextVAlign { Top, Middle, Bottom };
enum class TextCase { None, Upper, Lower, Title, Sentence };
// Travel of the whole block across the canvas over the clip's length. RollUp is end credits
// (bottom to top); the crawls are a ticker, which lays the text out on one unwrapped line.
enum class TextScroll { None, RollUp, CrawlLeft, CrawlRight };

QString textScrollToString(TextScroll scroll);
TextScroll textScrollFromString(const QString &scroll);

// Which words a style pack accents. The positional rules are time-independent, so the layout
// stays cacheable for the whole cue; Karaoke follows the word being spoken and re-lays-out as
// the playhead crosses each word.
enum class WordAccentRule { None, FirstWord, LastWord, EveryOther, EveryNth, LongestWord,
                            RandomStable, Karaoke };

QString textAlignToString(TextAlign align);
TextAlign textAlignFromString(const QString &align);

QString textVAlignToString(TextVAlign valign);
TextVAlign textVAlignFromString(const QString &valign);

QString textCaseToString(TextCase textCase);
TextCase textCaseFromString(const QString &textCase);
// Same length as the input (one QChar in, one out), so caret and selection offsets into the
// source text stay valid for the transformed text.
QString applyTextCase(const QString &text, TextCase textCase);

QString wordAccentRuleToString(WordAccentRule rule);
WordAccentRule wordAccentRuleFromString(const QString &rule);

// Rounded pill drawn behind a word. Used both for "every word" backgrounds and for the
// accent-only highlight a pack paints under its chosen words.
struct TextHighlight
{
    bool enabled = false;
    QColor color = QColor(230, 40, 40);
    double padding = 6.0; // px at pixelSize
    double radius = 4.0;
    // Active role only: when the spoken word changes the pill glides from the previous word's cell
    // to the new one over tweenMs (0 snaps), shaped by `ease`.
    int tweenMs = 0;
    TextEaseSpec ease;
    bool operator==(const TextHighlight &o) const;
};

// A rule under a word of a role, painted per word at draw time and so never a layout change. With
// `sweep` it grows left to right across the word over the word's own duration.
struct TextWordUnderline
{
    bool enabled = false;
    QColor color = Qt::white;
    double width = 3.0;  // px at pixelSize
    double offset = 4.0; // px below the baseline
    bool sweep = false;
    bool operator==(const TextWordUnderline &o) const;
};

// The per-word override a style pack applies to the words its rule picks out. Everything left
// disabled falls through to the block style, so a pack only states what it changes.
struct WordAccent
{
    WordAccentRule rule = WordAccentRule::None;
    int n = 2;    // EveryNth stride
    int phase = 0; // index of the first accented word

    bool colorEnabled = false;
    QColor color = QColor(255, 214, 64);
    double sizeScale = 1.0; // relative to the block's pixelSize; changes the layout

    bool outlineEnabled = false;
    double outlineWidth = 0.0;
    QColor outlineColor = Qt::black;

    TextHighlight highlight;
};

// Word roles: 0 Base, 1 Active (the word being spoken), 2-4 Emphasis 1-3. A word's role picks the
// entry of TextStyle::roles that restyles it. Active never changes layout: its colour, stroke, pill
// and scale are painted per fragment from the cached layout, the scale as a transform about the word.
constexpr int kRoleBase = 0;
constexpr int kRoleActive = 1;
constexpr int kRoleEmphasis1 = 2;
constexpr int kWordRoleCount = 5;

struct WordRoleStyle
{
    bool colorEnabled = false;
    QColor color = QColor(255, 214, 64);
    double scale = 1.0;       // relative to pixelSize
    int weight = 0;           // 0 = the block's
    int italic = -1;          // -1 = the block's, 0 / 1 force
    QString fontFamily;       // empty = the block's
    bool strokeEnabled = false;
    QColor strokeColor = Qt::black;
    double strokeWidth = 0.0;
    TextHighlight highlight;
    TextWordUnderline underline;
    QString emphasisAnimation; // text animation preset id, fired from the word's start time

    bool changesLayout() const { return !qFuzzyCompare(scale, 1.0) || weight > 0 || italic >= 0 || !fontFamily.isEmpty(); }
    bool operator==(const WordRoleStyle &o) const;
};

// How a subtitle clip pages its words. Cues leaves the cues as transcribed; the rest re-page the
// cues' words at render time. Only subtitle clips read it.
enum class CaptionChunking { Cues, Page, Accumulate, SingleWord, KaraokeLine };
enum class CaptionEmoji { Off, Above, Inline };

QString captionChunkingToString(CaptionChunking chunking);
CaptionChunking captionChunkingFromString(const QString &chunking);
QString captionEmojiToString(CaptionEmoji emoji);
CaptionEmoji captionEmojiFromString(const QString &emoji);

struct CaptionLayout
{
    CaptionChunking chunking = CaptionChunking::Cues;
    int wordsPerLine = 0; // 0 = wrap by maxChars only
    int linesPerPage = 2;
    int maxChars = 42;    // per line
    int pauseBreakMs = 3000;
    double positionY = -1.0; // centre of the text as a fraction of canvas height; <0 keeps the clip's placement
    TextCase caseOverride = TextCase::None;
    bool hidePunctuation = false;
    CaptionEmoji emoji = CaptionEmoji::Off; // stored for the emoji pass
    bool autoEmphasis = false;              // stored for the emphasis pass

    bool isDefault() const { return *this == CaptionLayout{}; }
    bool operator==(const CaptionLayout &) const = default;
};

QJsonObject captionLayoutToJson(const CaptionLayout &layout);
[[nodiscard]] Expected<CaptionLayout> captionLayoutFromJson(const QJsonObject &o);

struct TextStyle
{
    QString packId; // saved style this element references
    QString presetStyleFingerprint; // base look last applied to this element
    QString fontFamily = QStringLiteral("Inter");
    int pixelSize = 64; // at project height
    int fontWeight = 700; // 1..1000; static fonts snap to their nearest face, variable fonts use it as wght
    bool italic = false;

    // The look: an ordered shading stack, layers[0] drawn first. A fresh style is one solid
    // white fill. `lookId` names the Looks-gallery recipe the stack came from (cleared on a hand
    // edit) and `lookParams` its slider values, so the look stays regenerable.
    QList<TextShadingLayer> layers = {solidFillLayer(Qt::white)};
    QString lookId;
    QMap<QString, VectorSlotValue> lookParams;

    // Extruded, bevelled glyphs drawn as a lit model. Off, the block is painted flat; on, the
    // painter's strokes, shadows, glows and per-piece colours do not apply (docs/text.md).
    TextSolid solid3d;

    // Bends a single-line block along an arc: -100..100, the rise at the middle as a fraction of
    // two em (positive arches upward). Multi-line blocks ignore it.
    double pathBend = 0.0;

    TextAlign align = TextAlign::Center;
    TextVAlign valign = TextVAlign::Middle;
    bool wordWrap = true;
    TextScroll scroll = TextScroll::None;
    // Whether the block starts / ends fully off the canvas edge it travels from / to. Off, that end
    // rests where the clip's frame puts the text, so a credit can settle on screen.
    bool scrollEnterOffscreen = true;
    bool scrollExitOffscreen = true;
    double lineHeight = 1.2; // multiple of the font's natural line spacing
    double letterSpacing = 0.0; // px at pixelSize
    TextCase textCase = TextCase::None; // display transform; the clip's text stays as typed

    bool boxEnabled = false; // filled background behind the whole block
    QColor boxColor = QColor(0, 0, 0, 128);
    double boxPadding = 8.0; // uniform fallback for existing styles and keyframes
    double boxPaddingLeft = -1.0;
    double boxPaddingTop = -1.0;
    double boxPaddingRight = -1.0;
    double boxPaddingBottom = -1.0;
    static TextShadingLayer defaultBoxBorder()
    {
        auto layer = strokeLayer(2.0, Qt::white, QStringLiteral("box-border"));
        layer.enabled = false;
        layer.strokeAlign = StrokeAlign::Inside;
        return layer;
    }

    TextShadingLayer boxBorder = defaultBoxBorder();

    bool isDefaultBoxBorder() const
    {
        return !boxBorder.enabled && boxBorder.kind == TextLayerKind::Stroke
            && boxBorder.paint.kind == TextPaintKind::Solid && boxBorder.paint.color == QColor(Qt::white)
            && qFuzzyCompare(boxBorder.opacity, 1.0) && boxBorder.blend == BlendMode::Normal
            && qFuzzyIsNull(boxBorder.offsetX) && qFuzzyIsNull(boxBorder.offsetY)
            && qFuzzyIsNull(boxBorder.blur) && qFuzzyCompare(boxBorder.width, 2.0)
            && qFuzzyIsNull(boxBorder.spread) && boxBorder.strokeAlign == StrokeAlign::Inside
            && boxBorder.dash == StrokeDash::Solid && boxBorder.join == StrokeJoin::Round
            && boxBorder.cap == StrokeCap::Round && qFuzzyCompare(boxBorder.miterLimit, 4.0)
            && qFuzzyIsNull(boxBorder.dashOffset);
    }

    QMarginsF boxPaddingInsets() const
    {
        return {boxPaddingLeft >= 0.0 ? boxPaddingLeft : boxPadding,
                boxPaddingTop >= 0.0 ? boxPaddingTop : boxPadding,
                boxPaddingRight >= 0.0 ? boxPaddingRight : boxPadding,
                boxPaddingBottom >= 0.0 ? boxPaddingBottom : boxPadding};
    }
    double boxRadius = 0.0;
    // The box spans the clip's frame instead of the text's ink; with a knockout fill layer the text
    // becomes a hole in that panel.
    bool boxFrame = false;

    TextHighlight wordHighlight; // pill behind every word

    bool underlineEnabled = false;
    QColor underlineColor = QColor(230, 40, 40);
    double underlineWidth = 6.0;
    double underlineOffset = 4.0; // below the baseline

    // Rule through the middle of each line, in the text's own fill colour.
    bool strikethroughEnabled = false;

    WordAccent accent;
    // The role palette, indexed by role. Empty (or shorter than the role) derives the role from
    // `accent`: the rule's role takes its look, every other role is plain.
    QList<WordRoleStyle> roles;
    CaptionLayout caption;

    // In / Out / Loop motion (presets or inline animators) evaluated per fragment.
    TextAnimationSet animation;

    // Animated scalars keyed by textKeyframeProperties() names ("pixelSize", "layer.shadow.blur",
    // …), key times relative to the clip's start. A non-empty, enabled track wins over the scalar
    // at render time; the scalar keeps the last static value, so clearing a track returns the
    // property to a constant. Mirrors Mask::keyframes.
    QMap<QString, KeyframeTrack<double>> keyframes;

    bool isCrawl() const { return scroll == TextScroll::CrawlLeft || scroll == TextScroll::CrawlRight; }
    // A crawl is one line however wide, whatever the wrap setting says.
    bool wraps() const { return wordWrap && !isCrawl(); }
    bool isAnimated() const; // has enabled keyframe tracks
    bool hasFragmentAnimation() const { return animation.isActive(); }
    // A copy with every keyframed property baked down to its value at clipTimeUs. The renderers
    // only ever see plain numbers; `keyframes` is kept on the copy so callers can still tell an
    // animated style from a static one (cache keys).
    TextStyle resolvedAt(TimeUs clipTimeUs) const;

    // The colour of the text as a user thinks of it: the front-most enabled fill's solid colour
    // (or first gradient stop). Setting it edits that fill.
    QColor primaryColor() const;
    void setPrimaryColor(const QColor &color);
};

// How far the scroll has moved the block from where its frame lays it out, render px. `rest` is
// the block's painted rect at rest, `canvas` the render canvas. Linear over the clip's duration,
// so scrubbing lands on the same pixels as playing. Zero for a style that does not scroll.
QPointF textScrollOffset(const TextStyle &style, const QRectF &rest, const QSizeF &canvas,
                         TimeUs clipTimeUs, TimeUs clipDurationUs);

// The role an accent rule picks: Karaoke follows the speech (Active), the positional rules pick
// Emphasis 1. -1 for None.
int wordAccentRuleRole(WordAccentRule rule);
// The accent's look as a role style.
WordRoleStyle roleStyleFromAccent(const WordAccent &accent);
// The look of `role`: the palette entry when there is one, else derived from the accent.
WordRoleStyle textRoleStyle(const TextStyle &style, int role);
// After the accent changed on a style with an explicit palette: refresh the entry the rule picks.
void syncAccentRole(TextStyle &style);

// Convenience accessors the layout and painters use so nobody spells out layer lookups.
QColor textFillColor(const TextStyle &style, bool accent);
double textStrokeWidth(const TextStyle &style, bool accent);
QColor textStrokeColor(const TextStyle &style, bool accent);
// Sets the front-most fill to a solid colour (importers).
void setSolidFill(TextStyle &style, const QColor &color);

// The scalars a text style can animate, in inspector order: the flat ones then one group per
// layer. Keys are canonical ("layer.<id>.<field>").
QStringList textKeyframeProperties(const TextStyle &style);
// Canonical spelling of a keyframe key: the key itself when valid on this style, the layer path
// for a legacy alias ("outlineWidth" → "layer.stroke.width"), or empty when unknown.
QString textKeyframeCanonicalKey(const QString &key, const TextStyle &style);
// Human label for a key ("Shadow · Blur").
QString textKeyframeLabel(const QString &key, const TextStyle &style);
// The scalar a keyframe property reads/writes on the style; colour channels are 0..1. False for
// an unknown key. Legacy aliases are accepted.
bool textStyleScalar(const TextStyle &style, const QString &key, double *out);
bool setTextStyleScalar(TextStyle &style, const QString &key, double value);

// A clip effect a style pack attaches: the catalog id and the parameters it overrides.
struct TextPresetEffect
{
    QString id;
    QMap<QString, QVariant> params;
};

QJsonArray textPresetEffectsToJson(const QList<TextPresetEffect> &effects);
[[nodiscard]] Expected<QList<TextPresetEffect>> textPresetEffectsFromJson(const QJsonArray &array);

struct TextPreset
{
    QString id;
    QString label;
    TextStyle style;
    // Added to the clip's effect stack when the pack is applied, on top of the style itself.
    QList<TextPresetEffect> effects;
    // Short phrase shown on picker thumbnails — chosen to demo the pack's look
    // (accents, wrap, weight) rather than a meaningless filler line.
    QString sampleText;
    // "text" packs show in the Text tab, "caption" packs in the Captions gallery, "both" in either.
    QString category = QStringLiteral("text");
    int order = 0;
    QStringList tags; // gallery chips: trending, word-pop, karaoke, box, minimal, emoji, cinematic
    bool builtIn = true;
    bool fromAddon = false;
    QStringList earlierStyleFingerprints; // look revisions for projects that predate reference fingerprints
};

bool textPresetIsCaption(const TextPreset &preset);

// The pack catalog behind textPresets(): JSON files (presets/text-styles/ as Qt resources, then
// $DRIFT_TEXT_STYLES, the addon roots, the user dir); later roots override ids.
class TextStyleCatalog
{
public:
    static TextStyleCatalog &instance();

    QList<TextPreset> presets() const;
    std::optional<TextPreset> presetForId(const QString &id) const;
    // Bumped by every reload so caches built from pack data can drop themselves.
    int generation() const;

    void reload();
    // Where installed addons keep style packs; the app wires it to the addon registry because the
    // core library does not know about addons.
    void setAddonRootsProvider(QStringList (*provider)());
    static QString userDir();

private:
    TextStyleCatalog() = default;
    void ensureLoaded() const;
    void loadDir(const QString &dir, bool builtIn, bool fromAddon) const;

    mutable QList<TextPreset> m_presets;
    mutable bool m_loaded = false;
    QStringList (*m_addonRoots)() = nullptr;
    mutable int m_generation = 0;
};

QJsonObject textPresetToJson(const TextPreset &preset);
std::optional<TextPreset> textPresetFromJson(const QJsonObject &o);

// Built-in style packs only. User-saved presets live in TextPresetStore; textPresetForId()
// resolves both, which is what keeps the preview provider and applyTextPreset kind-agnostic.
QList<TextPreset> textPresets();
// By value: a user preset lives in a mutable library that the GUI thread edits while the
// preview provider resolves ids on the image-loading thread.
std::optional<TextPreset> textPresetForId(const QString &id);
std::optional<TextStyle> textStyleForPresetId(const QString &id);

// Shared with the project file format, which is why these live here rather than in Project.cpp:
// the user preset store writes the same style objects and must inherit the same key migrations.
QJsonObject textHighlightToJson(const TextHighlight &h);
[[nodiscard]] Expected<TextHighlight> textHighlightFromJson(const QJsonObject &o, const TextHighlight &fallback);
QJsonObject wordAccentToJson(const WordAccent &a);
[[nodiscard]] Expected<WordAccent> wordAccentFromJson(const QJsonObject &o);
QJsonArray wordRolesToJson(const QList<WordRoleStyle> &roles);
[[nodiscard]] Expected<QList<WordRoleStyle>> wordRolesFromJson(const QJsonArray &array);
QJsonObject textStyleToJson(const TextStyle &s);
// Reads both the v7 layered form and the flat v6 form (migrated into layers and preset slots).
[[nodiscard]] Expected<TextStyle> textStyleFromJson(const QJsonObject &o);

} // namespace drift
