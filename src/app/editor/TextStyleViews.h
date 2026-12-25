#pragma once

#include "app/editor/TextCatalogViews.h"
#include "app/editor/sessions/KeyframePointView.h"
#include "app/qmldata/KeyValueEntry.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtCore/qobjectdefs.h>

// A text style (and the shading layers a shape style shares) as QML and MCP see it. Field names and
// C++ types are the keys and value types the old map builders wrote; colours are #AARRGGBB strings.
// Every field is always present here. The keys the maps left out (a stroke's options on other layer
// kinds, the paint parts of other paint kinds, the scroll keys of a style that does not scroll, an
// empty slot's settings, empty keyframes) are dropped when the view is serialized
// (appdetail::textStyleViewToVariant / shadingLayerViewToVariant), not here.

namespace drift {

// One param of a shader-effect paint, keyed by its id; `value` is typed by `type`.
struct TextEffectParamEntry
{
    Q_GADGET
    Q_CLASSINFO("DriftJsonKey", "key")
    Q_PROPERTY(QString key MEMBER key FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QVariant value MEMBER value FINAL)
public:
    QString key;
    QString type;
    QVariant value;
    bool operator==(const TextEffectParamEntry &) const = default;
};

struct TextGradientView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QList<drift::TextGradientStopView> stops MEMBER stops FINAL)
    Q_PROPERTY(double angle MEMBER angle FINAL)
    Q_PROPERTY(double offset MEMBER offset FINAL)
    Q_PROPERTY(double offsetSpeed MEMBER offsetSpeed FINAL)
    Q_PROPERTY(double scale MEMBER scale FINAL)
    Q_PROPERTY(QList<double> center MEMBER center FINAL)
    Q_PROPERTY(bool repeat MEMBER repeat FINAL)
    Q_PROPERTY(bool oklab MEMBER oklab FINAL)
    Q_PROPERTY(QString space MEMBER space FINAL)
public:
    QString kind;
    QList<TextGradientStopView> stops;
    double angle = 90.0;
    double offset = 0.0;
    double offsetSpeed = 0.0;
    double scale = 1.0;
    QList<double> center; // [x, y]
    bool repeat = false;
    bool oklab = false;
    QString space;
    bool operator==(const TextGradientView &) const = default;
};

struct TextTextureView
{
    Q_GADGET
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(double scale MEMBER scale FINAL)
    Q_PROPERTY(double angle MEMBER angle FINAL)
    Q_PROPERTY(QList<double> offset MEMBER offset FINAL)
    Q_PROPERTY(bool tile MEMBER tile FINAL)
    Q_PROPERTY(QString source MEMBER source FINAL)
    Q_PROPERTY(QString asset MEMBER asset FINAL)
    Q_PROPERTY(double videoOffset MEMBER videoOffset FINAL)
    Q_PROPERTY(double videoSpeed MEMBER videoSpeed FINAL)
    Q_PROPERTY(bool videoLoop MEMBER videoLoop FINAL)
public:
    QString path;
    double scale = 1.0;
    double angle = 0.0;
    QList<double> offset; // [x, y]
    bool tile = true;
    // "image" or "video". The video fields only apply to a video fill, `asset` to one from the bin.
    QString source = QStringLiteral("image");
    QString asset;
    double videoOffset = 0.0;
    double videoSpeed = 1.0;
    bool videoLoop = true;
    bool operator==(const TextTextureView &) const = default;
};

struct TextShaderEffectView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QList<drift::TextEffectParamEntry> params MEMBER params FINAL)
public:
    QString id;
    QList<TextEffectParamEntry> params;
    bool operator==(const TextShaderEffectView &) const = default;
};

// `kind` says which of gradient, texture and effect is in use; the other two keep their defaults.
struct TextPaintView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(drift::TextGradientView gradient MEMBER gradient FINAL)
    Q_PROPERTY(drift::TextTextureView texture MEMBER texture FINAL)
    Q_PROPERTY(drift::TextShaderEffectView effect MEMBER effect FINAL)
public:
    QString kind;
    QString color;
    TextGradientView gradient;
    TextTextureView texture;
    TextShaderEffectView effect;
    bool operator==(const TextPaintView &) const = default;
};

// One layer of a text or shape style's shading stack. The stroke fields mean something on strokes
// only, the extrude fields on extrudes only.
struct ShadingLayerView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(drift::TextPaintView paint MEMBER paint FINAL)
    Q_PROPERTY(double opacity MEMBER opacity FINAL)
    Q_PROPERTY(QString blend MEMBER blend FINAL)
    Q_PROPERTY(double offsetX MEMBER offsetX FINAL)
    Q_PROPERTY(double offsetY MEMBER offsetY FINAL)
    Q_PROPERTY(double blur MEMBER blur FINAL)
    Q_PROPERTY(double width MEMBER width FINAL)
    Q_PROPERTY(double spread MEMBER spread FINAL)
    Q_PROPERTY(QString scope MEMBER scope FINAL)
    Q_PROPERTY(QString strokeAlign MEMBER strokeAlign FINAL)
    Q_PROPERTY(QString dash MEMBER dash FINAL)
    Q_PROPERTY(QString join MEMBER join FINAL)
    Q_PROPERTY(QString cap MEMBER cap FINAL)
    Q_PROPERTY(double miterLimit MEMBER miterLimit FINAL)
    Q_PROPERTY(double dashOffset MEMBER dashOffset FINAL)
    Q_PROPERTY(double sketchLength MEMBER sketchLength FINAL)
    Q_PROPERTY(double sketchDeviation MEMBER sketchDeviation FINAL)
    Q_PROPERTY(int sketchSeed MEMBER sketchSeed FINAL)
    Q_PROPERTY(int sketchBoilFrames MEMBER sketchBoilFrames FINAL)
    Q_PROPERTY(bool knockout MEMBER knockout FINAL)
    Q_PROPERTY(double trimStart MEMBER trimStart FINAL)
    Q_PROPERTY(double trimEnd MEMBER trimEnd FINAL)
    Q_PROPERTY(int extrudeSteps MEMBER extrudeSteps FINAL)
    Q_PROPERTY(double extrudeAngle MEMBER extrudeAngle FINAL)
    Q_PROPERTY(double extrudeDarken MEMBER extrudeDarken FINAL)
    Q_PROPERTY(QString extrudeMode MEMBER extrudeMode FINAL)
    Q_PROPERTY(double extrudeFade MEMBER extrudeFade FINAL)
    Q_PROPERTY(QString extrudeColorEnd MEMBER extrudeColorEnd FINAL)
public:
    QString id;
    QString kind;
    bool enabled = true;
    TextPaintView paint;
    double opacity = 1.0;
    QString blend;
    double offsetX = 0.0;
    double offsetY = 0.0;
    double blur = 0.0;
    double width = 2.0;
    double spread = 0.0;
    QString scope;
    QString strokeAlign;
    QString dash;
    QString join;
    QString cap;
    double miterLimit = 4.0;
    double dashOffset = 0.0;
    double sketchLength = 0.0;
    double sketchDeviation = 0.0;
    int sketchSeed = 0;
    int sketchBoilFrames = 0;
    bool knockout = false;
    double trimStart = 0.0;
    double trimEnd = 1.0;
    int extrudeSteps = 8;
    double extrudeAngle = 45.0;
    double extrudeDarken = 0.5;
    // "long" is one swept shadow; the tail colour is empty when it follows the layer colour.
    QString extrudeMode = QStringLiteral("extrude");
    double extrudeFade = 0.0;
    QString extrudeColorEnd;
    bool operator==(const ShadingLayerView &) const = default;
};

struct TextHighlightView
{
    Q_GADGET
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(double padding MEMBER padding FINAL)
    Q_PROPERTY(double radius MEMBER radius FINAL)
    Q_PROPERTY(int tweenMs MEMBER tweenMs FINAL)
    Q_PROPERTY(QVariant ease MEMBER ease FINAL)
public:
    bool enabled = false;
    QString color;
    double padding = 6.0;
    double radius = 4.0;
    // The active word's glide between words; `ease` is a TextEaseSpec as JSON. Both are left out of
    // MCP and clip maps while tweenMs is 0.
    int tweenMs = 0;
    QVariant ease;
    bool operator==(const TextHighlightView &) const = default;
};

struct WordAccentView
{
    Q_GADGET
    Q_PROPERTY(QString rule MEMBER rule FINAL)
    Q_PROPERTY(int n MEMBER n FINAL)
    Q_PROPERTY(int phase MEMBER phase FINAL)
    Q_PROPERTY(bool colorEnabled MEMBER colorEnabled FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(double sizeScale MEMBER sizeScale FINAL)
    Q_PROPERTY(bool outlineEnabled MEMBER outlineEnabled FINAL)
    Q_PROPERTY(double outlineWidth MEMBER outlineWidth FINAL)
    Q_PROPERTY(QString outlineColor MEMBER outlineColor FINAL)
    Q_PROPERTY(drift::TextHighlightView highlight MEMBER highlight FINAL)
public:
    QString rule;
    int n = 2;
    int phase = 0;
    bool colorEnabled = false;
    QString color;
    double sizeScale = 1.0;
    bool outlineEnabled = false;
    double outlineWidth = 0.0;
    QString outlineColor;
    TextHighlightView highlight;
    bool operator==(const WordAccentView &) const = default;
};

// One In / Out / Loop slot. An empty slot (no preset and `custom` false) only means its preset,
// enabled and custom fields. `params` holds the preset's params over their defaults; the shortcut
// fields repeat the common ones and are invalid when the preset has no such param. `animators` are
// the inline animators of a custom slot, as the project file writes them.
struct TextAnimationSlotView
{
    Q_GADGET
    Q_PROPERTY(QString preset MEMBER preset FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(bool custom MEMBER custom FINAL)
    Q_PROPERTY(double delay MEMBER delay FINAL)
    Q_PROPERTY(QVariant period MEMBER period FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> params MEMBER params FINAL)
    Q_PROPERTY(QVariant duration MEMBER duration FINAL)
    Q_PROPERTY(QVariant stagger MEMBER stagger FINAL)
    Q_PROPERTY(QVariant unit MEMBER unit FINAL)
    Q_PROPERTY(QVariant order MEMBER order FINAL)
    Q_PROPERTY(QVariant ease MEMBER ease FINAL)
    Q_PROPERTY(QVariant amount MEMBER amount FINAL)
public:
    QString preset;
    bool enabled = true;
    bool custom = false;
    double delay = 0.0;
    QVariant period;
    QList<KeyValueEntry> params;
    QVariant duration;
    QVariant stagger;
    QVariant unit;
    QVariant order;
    QVariant ease;
    QVariant amount;
    // Not a property: QML never reads them; MCP adds them back (textAnimationSlotViewToVariant).
    QList<QJsonObject> animators;
    bool operator==(const TextAnimationSlotView &) const = default;
};

// Times in seconds; holdAfter -1 is the whole window. An empty colour follows the fill.
struct TextCaretView
{
    Q_GADGET
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(double lead MEMBER lead FINAL)
    Q_PROPERTY(double blinkOn MEMBER blinkOn FINAL)
    Q_PROPERTY(double blinkOff MEMBER blinkOff FINAL)
    Q_PROPERTY(double holdAfter MEMBER holdAfter FINAL)
    Q_PROPERTY(double widthEm MEMBER widthEm FINAL)
    Q_PROPERTY(double heightEm MEMBER heightEm FINAL)
    Q_PROPERTY(QString shape MEMBER shape FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
public:
    bool enabled = false;
    double lead = 0.0;
    double blinkOn = 0.0;
    double blinkOff = 0.0;
    double holdAfter = 0.0;
    double widthEm = 0.0;
    double heightEm = 0.0;
    QString shape;
    QString color;
    bool operator==(const TextCaretView &) const = default;
};

struct TextAnimationSetView
{
    Q_GADGET
    Q_PROPERTY(drift::TextAnimationSlotView in MEMBER in FINAL)
    Q_PROPERTY(drift::TextAnimationSlotView out MEMBER out FINAL)
    Q_PROPERTY(drift::TextAnimationSlotView loop MEMBER loop FINAL)
    Q_PROPERTY(drift::TextCaretView caret MEMBER caret FINAL)
    Q_PROPERTY(QString anchorGrouping MEMBER anchorGrouping FINAL)
    Q_PROPERTY(QList<double> anchorAlignment MEMBER anchorAlignment FINAL)
    Q_PROPERTY(bool custom MEMBER custom FINAL)
public:
    TextAnimationSlotView in;
    TextAnimationSlotView out;
    TextAnimationSlotView loop;
    TextCaretView caret;
    QString anchorGrouping;
    QList<double> anchorAlignment; // [x, y], -1..1
    bool custom = false;
    bool operator==(const TextAnimationSetView &) const = default;
};

// The underline of a word role; MCP writes it only when enabled.
struct WordUnderlineView
{
    Q_GADGET
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(double width MEMBER width FINAL)
    Q_PROPERTY(double offset MEMBER offset FINAL)
    Q_PROPERTY(bool sweep MEMBER sweep FINAL)
public:
    bool enabled = false;
    QString color;
    double width = 3.0;
    double offset = 4.0;
    bool sweep = false;
    bool operator==(const WordUnderlineView &) const = default;
};

// One entry of a style's role palette. weight 0, italic -1 and an empty fontFamily or
// emphasisAnimation inherit; MCP and the patch format leave those keys out and write italic as a bool.
struct WordRoleView
{
    Q_GADGET
    Q_PROPERTY(bool colorEnabled MEMBER colorEnabled FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(double scale MEMBER scale FINAL)
    Q_PROPERTY(int weight MEMBER weight FINAL)
    Q_PROPERTY(int italic MEMBER italic FINAL)
    Q_PROPERTY(QString fontFamily MEMBER fontFamily FINAL)
    Q_PROPERTY(bool strokeEnabled MEMBER strokeEnabled FINAL)
    Q_PROPERTY(QString strokeColor MEMBER strokeColor FINAL)
    Q_PROPERTY(double strokeWidth MEMBER strokeWidth FINAL)
    Q_PROPERTY(drift::TextHighlightView highlight MEMBER highlight FINAL)
    Q_PROPERTY(drift::WordUnderlineView underline MEMBER underline FINAL)
    Q_PROPERTY(QString emphasisAnimation MEMBER emphasisAnimation FINAL)
public:
    bool colorEnabled = false;
    QString color;
    double scale = 1.0;
    int weight = 0;
    int italic = -1;
    QString fontFamily;
    bool strokeEnabled = false;
    QString strokeColor;
    double strokeWidth = 0.0;
    TextHighlightView highlight;
    WordUnderlineView underline;
    QString emphasisAnimation;
    bool operator==(const WordRoleView &) const = default;
};

// How a subtitle clip pages its words. The defaults are the layout of a style with none.
struct CaptionLayoutView
{
    Q_GADGET
    Q_PROPERTY(QString chunking MEMBER chunking FINAL)
    Q_PROPERTY(int wordsPerLine MEMBER wordsPerLine FINAL)
    Q_PROPERTY(int linesPerPage MEMBER linesPerPage FINAL)
    Q_PROPERTY(int maxChars MEMBER maxChars FINAL)
    Q_PROPERTY(int pauseBreakMs MEMBER pauseBreakMs FINAL)
    Q_PROPERTY(double positionY MEMBER positionY FINAL)
    Q_PROPERTY(QString caseOverride MEMBER caseOverride FINAL)
    Q_PROPERTY(bool hidePunctuation MEMBER hidePunctuation FINAL)
    Q_PROPERTY(QString emoji MEMBER emoji FINAL)
    Q_PROPERTY(bool autoEmphasis MEMBER autoEmphasis FINAL)
public:
    QString chunking = QStringLiteral("cues");
    int wordsPerLine = 0;
    int linesPerPage = 2;
    int maxChars = 42;
    int pauseBreakMs = 3000;
    double positionY = -1.0;
    QString caseOverride = QStringLiteral("none");
    bool hidePunctuation = false;
    QString emoji = QStringLiteral("off");
    bool autoEmphasis = false;
    bool operator==(const CaptionLayoutView &) const = default;
};

// The extruded 3D text solid. An empty sideColor or bevelColor derives from the text colour, and
// MCP leaves the two keys out then.
struct TextSolidView
{
    Q_GADGET
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(double depth MEMBER depth FINAL)
    Q_PROPERTY(double bevelSize MEMBER bevelSize FINAL)
    Q_PROPERTY(int bevelSegments MEMBER bevelSegments FINAL)
    Q_PROPERTY(QString bevelProfile MEMBER bevelProfile FINAL)
    Q_PROPERTY(QString sideColor MEMBER sideColor FINAL)
    Q_PROPERTY(QString bevelColor MEMBER bevelColor FINAL)
    Q_PROPERTY(double metallic MEMBER metallic FINAL)
    Q_PROPERTY(double roughness MEMBER roughness FINAL)
    Q_PROPERTY(double lightYaw MEMBER lightYaw FINAL)
    Q_PROPERTY(double lightPitch MEMBER lightPitch FINAL)
    Q_PROPERTY(double lightIntensity MEMBER lightIntensity FINAL)
    Q_PROPERTY(double ambient MEMBER ambient FINAL)
public:
    bool enabled = false;
    double depth = 0.25;
    double bevelSize = 0.03;
    int bevelSegments = 2;
    QString bevelProfile = QStringLiteral("round");
    QString sideColor;
    QString bevelColor;
    double metallic = 0.0;
    double roughness = 0.45;
    double lightYaw = 30.0;
    double lightPitch = 20.0;
    double lightIntensity = 1.0;
    double ambient = 0.35;
    bool operator==(const TextSolidView &) const = default;
};

// The flat v6 spelling of the In / Out slot (animIn / animOut), read-only.
struct LegacyTextAnimationView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QVariant duration MEMBER duration FINAL)
    Q_PROPERTY(QVariant ease MEMBER ease FINAL)
    Q_PROPERTY(QVariant unit MEMBER unit FINAL)
    Q_PROPERTY(QVariant stagger MEMBER stagger FINAL)
    Q_PROPERTY(QVariant order MEMBER order FINAL)
public:
    QString kind;
    QVariant duration;
    QVariant ease;
    QVariant unit;
    QVariant stagger;
    QVariant order;
    bool operator==(const LegacyTextAnimationView &) const = default;
};

// Keyframe times are timeline seconds for a clip's style and seconds from 0 for a preset's.
// `lookParams` are the look's slider values by param id. From `color` on, the fields are read-only
// mirrors of the flat v6 look, derived from the layers.
struct TextStyleView
{
    Q_GADGET
    Q_PROPERTY(QString packId MEMBER packId FINAL)
    Q_PROPERTY(QString fontFamily MEMBER fontFamily FINAL)
    Q_PROPERTY(int pixelSize MEMBER pixelSize FINAL)
    Q_PROPERTY(int fontWeight MEMBER fontWeight FINAL)
    Q_PROPERTY(bool italic MEMBER italic FINAL)
    Q_PROPERTY(QList<drift::ShadingLayerView> layers MEMBER layers FINAL)
    Q_PROPERTY(QString lookId MEMBER lookId FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> lookParams MEMBER lookParams FINAL)
    Q_PROPERTY(double pathBend MEMBER pathBend FINAL)
    Q_PROPERTY(QString align MEMBER align FINAL)
    Q_PROPERTY(QString valign MEMBER valign FINAL)
    Q_PROPERTY(bool wordWrap MEMBER wordWrap FINAL)
    Q_PROPERTY(QString scroll MEMBER scroll FINAL)
    Q_PROPERTY(bool scrollEnterOffscreen MEMBER scrollEnterOffscreen FINAL)
    Q_PROPERTY(bool scrollExitOffscreen MEMBER scrollExitOffscreen FINAL)
    Q_PROPERTY(double lineHeight MEMBER lineHeight FINAL)
    Q_PROPERTY(double letterSpacing MEMBER letterSpacing FINAL)
    Q_PROPERTY(QString textCase MEMBER textCase FINAL)
    Q_PROPERTY(bool boxEnabled MEMBER boxEnabled FINAL)
    Q_PROPERTY(QString boxColor MEMBER boxColor FINAL)
    Q_PROPERTY(double boxPadding MEMBER boxPadding FINAL)
    Q_PROPERTY(double boxPaddingLeft MEMBER boxPaddingLeft FINAL)
    Q_PROPERTY(double boxPaddingTop MEMBER boxPaddingTop FINAL)
    Q_PROPERTY(double boxPaddingRight MEMBER boxPaddingRight FINAL)
    Q_PROPERTY(double boxPaddingBottom MEMBER boxPaddingBottom FINAL)
    Q_PROPERTY(drift::ShadingLayerView boxBorder MEMBER boxBorder FINAL)
    Q_PROPERTY(double boxRadius MEMBER boxRadius FINAL)
    Q_PROPERTY(drift::TextHighlightView wordHighlight MEMBER wordHighlight FINAL)
    Q_PROPERTY(bool underlineEnabled MEMBER underlineEnabled FINAL)
    Q_PROPERTY(QString underlineColor MEMBER underlineColor FINAL)
    Q_PROPERTY(double underlineWidth MEMBER underlineWidth FINAL)
    Q_PROPERTY(double underlineOffset MEMBER underlineOffset FINAL)
    Q_PROPERTY(bool strikethroughEnabled MEMBER strikethroughEnabled FINAL)
    Q_PROPERTY(drift::WordAccentView accent MEMBER accent FINAL)
    Q_PROPERTY(drift::TextAnimationSetView animation MEMBER animation FINAL)
    Q_PROPERTY(QList<drift::KeyframeTrackEntry> keyframes MEMBER keyframes FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(QString fillKind MEMBER fillKind FINAL)
    Q_PROPERTY(QString colorSecondary MEMBER colorSecondary FINAL)
    Q_PROPERTY(double gradientAngle MEMBER gradientAngle FINAL)
    Q_PROPERTY(bool outlineEnabled MEMBER outlineEnabled FINAL)
    Q_PROPERTY(double outlineWidth MEMBER outlineWidth FINAL)
    Q_PROPERTY(QString outlineColor MEMBER outlineColor FINAL)
    Q_PROPERTY(bool shadowEnabled MEMBER shadowEnabled FINAL)
    Q_PROPERTY(double shadowOffsetX MEMBER shadowOffsetX FINAL)
    Q_PROPERTY(double shadowOffsetY MEMBER shadowOffsetY FINAL)
    Q_PROPERTY(double shadowBlur MEMBER shadowBlur FINAL)
    Q_PROPERTY(double shadowOpacity MEMBER shadowOpacity FINAL)
    Q_PROPERTY(QString shadowColor MEMBER shadowColor FINAL)
    Q_PROPERTY(bool glowEnabled MEMBER glowEnabled FINAL)
    Q_PROPERTY(QString glowColor MEMBER glowColor FINAL)
    Q_PROPERTY(double glowRadius MEMBER glowRadius FINAL)
    Q_PROPERTY(double glowOpacity MEMBER glowOpacity FINAL)
    Q_PROPERTY(drift::LegacyTextAnimationView animIn MEMBER animIn FINAL)
    Q_PROPERTY(drift::LegacyTextAnimationView animOut MEMBER animOut FINAL)
    Q_PROPERTY(QList<drift::WordRoleView> roles MEMBER roles FINAL)
    Q_PROPERTY(drift::CaptionLayoutView caption MEMBER caption FINAL)
    Q_PROPERTY(drift::TextSolidView solid3d MEMBER solid3d FINAL)
    Q_PROPERTY(bool boxFrame MEMBER boxFrame FINAL)
public:
    QString packId;
    QString fontFamily;
    int pixelSize = 64;
    int fontWeight = 700;
    bool italic = false;
    QList<ShadingLayerView> layers;
    QString lookId;
    QList<KeyValueEntry> lookParams;
    double pathBend = 0.0;
    QString align;
    QString valign;
    bool wordWrap = true;
    QString scroll;
    bool scrollEnterOffscreen = true;
    bool scrollExitOffscreen = true;
    double lineHeight = 1.2;
    double letterSpacing = 0.0;
    QString textCase;
    bool boxEnabled = false;
    QString boxColor;
    double boxPadding = 8.0;
    double boxPaddingLeft = 8.0;
    double boxPaddingTop = 8.0;
    double boxPaddingRight = 8.0;
    double boxPaddingBottom = 8.0;
    ShadingLayerView boxBorder;
    double boxRadius = 0.0;
    TextHighlightView wordHighlight;
    bool underlineEnabled = false;
    QString underlineColor;
    double underlineWidth = 6.0;
    double underlineOffset = 4.0;
    bool strikethroughEnabled = false;
    WordAccentView accent;
    TextAnimationSetView animation;
    QList<KeyframeTrackEntry> keyframes;
    QString color;
    QString fillKind;
    QString colorSecondary;
    double gradientAngle = 90.0;
    bool outlineEnabled = false;
    double outlineWidth = 2.0;
    QString outlineColor;
    bool shadowEnabled = false;
    double shadowOffsetX = 0.0;
    double shadowOffsetY = 4.0;
    double shadowBlur = 8.0;
    double shadowOpacity = 0.6;
    QString shadowColor;
    bool glowEnabled = false;
    QString glowColor;
    double glowRadius = 18.0;
    double glowOpacity = 0.8;
    LegacyTextAnimationView animIn;
    LegacyTextAnimationView animOut;
    // MCP leaves each out while the style has no per-role overrides, the default caption layout or
    // no extrusion.
    QList<WordRoleView> roles;
    CaptionLayoutView caption;
    TextSolidView solid3d;
    bool boxFrame = false;
    bool operator==(const TextStyleView &) const = default;
};

// A style pack: a built-in one (with the phrase its thumbnail shows) or one the user saved
// (`sampleText` empty). The style's keyframe times are seconds from 0.
struct TextPresetView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString sampleText MEMBER sampleText FINAL)
    Q_PROPERTY(drift::TextStyleView style MEMBER style FINAL)
    Q_PROPERTY(QStringList effects MEMBER effects FINAL)
public:
    QString id;
    QString label;
    QString sampleText;
    TextStyleView style;
    // Ids of the effects the pack applies with its style.
    QStringList effects;
    bool operator==(const TextPresetView &) const = default;
};

// The underline of a word role.
struct TextRoleUnderlineView
{
    Q_GADGET
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(double width MEMBER width FINAL)
    Q_PROPERTY(double offset MEMBER offset FINAL)
    Q_PROPERTY(bool sweep MEMBER sweep FINAL)
public:
    bool enabled = false;
    QString color = QStringLiteral("#ffffffff");
    double width = 3.0;
    double offset = 4.0;
    bool sweep = false;
    bool operator==(const TextRoleUnderlineView &) const = default;
};

// One word role's style as the Word roles section edits it (textRoleStyles lists them all). The
// defaults are what the section shows when there is no clip.
struct TextRoleStyleView
{
    Q_GADGET
    Q_PROPERTY(bool colorEnabled MEMBER colorEnabled FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(double scale MEMBER scale FINAL)
    Q_PROPERTY(int weight MEMBER weight FINAL)
    Q_PROPERTY(int italic MEMBER italic FINAL)
    Q_PROPERTY(QString fontFamily MEMBER fontFamily FINAL)
    Q_PROPERTY(bool strokeEnabled MEMBER strokeEnabled FINAL)
    Q_PROPERTY(QString strokeColor MEMBER strokeColor FINAL)
    Q_PROPERTY(double strokeWidth MEMBER strokeWidth FINAL)
    Q_PROPERTY(drift::TextHighlightView highlight MEMBER highlight FINAL)
    Q_PROPERTY(drift::TextRoleUnderlineView underline MEMBER underline FINAL)
    Q_PROPERTY(QString emphasisAnimation MEMBER emphasisAnimation FINAL)
public:
    bool colorEnabled = false;
    QString color = QStringLiteral("#ffffffff");
    double scale = 1.0;
    int weight = 0;
    int italic = -1;
    QString fontFamily;
    bool strokeEnabled = false;
    QString strokeColor = QStringLiteral("#ff000000");
    double strokeWidth = 0.0;
    TextHighlightView highlight{false, QStringLiteral("#ffe62828"), 6.0, 4.0, 0, {}};
    TextRoleUnderlineView underline;
    QString emphasisAnimation;
    bool operator==(const TextRoleStyleView &) const = default;
};

} // namespace drift
