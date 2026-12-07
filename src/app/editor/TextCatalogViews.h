#pragma once

#include <QtCore/qobjectdefs.h>

#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include "app/qmldata/KeyValueEntry.h"
#include "core/project/SubtitleCue.h"

// Catalog rows the text and title producers hand to QML and MCP. MCP writes them with
// drift::mcp::gadgetToVariant; the conditional keys the old maps left out (unit, group, the
// scalar range, enum values) are dropped by the MCP handlers, not here.

namespace drift {

struct TextParamSpecView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString unit MEMBER unit FINAL)
    Q_PROPERTY(QString group MEMBER group FINAL)
    Q_PROPERTY(QVariant defaultValue MEMBER defaultValue FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(double step MEMBER step FINAL)
    Q_PROPERTY(QStringList values MEMBER values FINAL)
public:
    QString id;
    QString label;
    QString type;
    QString unit;
    QString group;
    QVariant defaultValue;
    double min = 0.0;
    double max = 1.0;
    double step = 0.0;
    QStringList values;
    bool operator==(const TextParamSpecView &) const = default;
};

struct TextLookView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QList<drift::TextParamSpecView> params MEMBER params FINAL)
public:
    QString id;
    QString label;
    QList<TextParamSpecView> params;
    bool operator==(const TextLookView &) const = default;
};

struct TextEffectView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QList<drift::TextParamSpecView> params MEMBER params FINAL)
public:
    QString id;
    QString label;
    QList<TextParamSpecView> params;
    bool operator==(const TextEffectView &) const = default;
};

struct TextGradientStopView
{
    Q_GADGET
    Q_PROPERTY(double pos MEMBER pos FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
public:
    double pos = 0.0;
    QString color;
    bool operator==(const TextGradientStopView &) const = default;
};

struct TextGradientPresetView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(double angle MEMBER angle FINAL)
    Q_PROPERTY(QList<drift::TextGradientStopView> stops MEMBER stops FINAL)
public:
    QString id;
    QString label;
    QString kind;
    double angle = 0.0;
    QList<TextGradientStopView> stops;
    bool operator==(const TextGradientPresetView &) const = default;
};

struct TitleTemplateFieldView
{
    Q_GADGET
    Q_PROPERTY(QString key MEMBER key FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString text MEMBER text FINAL)
public:
    QString key;
    QString label;
    QString text;
    bool operator==(const TitleTemplateFieldView &) const = default;
};

struct TitleTemplateView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(QList<drift::TitleTemplateFieldView> fields MEMBER fields FINAL)
    Q_PROPERTY(bool user MEMBER user FINAL)
    Q_PROPERTY(QString hash MEMBER hash FINAL)
public:
    QString id;
    QString label;
    QString category;
    double duration = 0.0;
    QList<TitleTemplateFieldView> fields;
    // A template the user saved, as opposed to a built-in one; `hash` is its content hash.
    bool user = false;
    QString hash;
    bool operator==(const TitleTemplateView &) const = default;
};

struct ClipAnimationKindView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QStringList directions MEMBER directions FINAL)
    Q_PROPERTY(bool package MEMBER package FINAL)
public:
    QString id;
    QString label;
    QString category;
    QStringList directions;
    bool package = false;
    bool operator==(const ClipAnimationKindView &) const = default;
};

struct FontCategoryView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const FontCategoryView &) const = default;
};

// The wght axis of a variable-weight family; `variable` is false for a static one.
struct FontVariableWeight
{
    Q_GADGET
    Q_PROPERTY(bool variable MEMBER variable FINAL)
    Q_PROPERTY(int min MEMBER min FINAL)
    Q_PROPERTY(int max MEMBER max FINAL)
    Q_PROPERTY(int defaultWeight MEMBER defaultWeight FINAL)
public:
    bool variable = false;
    int min = 0;
    int max = 0;
    int defaultWeight = 0;
    bool operator==(const FontVariableWeight &) const = default;
};

struct FontFamilyView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString family MEMBER family FINAL)
    Q_PROPERTY(QString qtFamily MEMBER qtFamily FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString categoryLabel MEMBER categoryLabel FINAL)
    Q_PROPERTY(QList<int> weights MEMBER weights FINAL)
    Q_PROPERTY(bool hasItalic MEMBER hasItalic FINAL)
    Q_PROPERTY(drift::FontVariableWeight variableWeight MEMBER variableWeight FINAL)
public:
    QString id;
    QString family;
    QString qtFamily;
    QString category;
    QString categoryLabel;
    QList<int> weights;
    bool hasItalic = false;
    FontVariableWeight variableWeight;
    bool operator==(const FontFamilyView &) const = default;
};

// The look a person or an agent gave one caption word; `hasStyle` is false for a word with none.
struct CueWordStyleView
{
    Q_GADGET
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(double scale MEMBER scale FINAL)
    Q_PROPERTY(bool bold MEMBER bold FINAL)
    Q_PROPERTY(bool italic MEMBER italic FINAL)
public:
    QString color;
    double scale = 1.0;
    bool bold = false;
    bool italic = false;
    bool operator==(const CueWordStyleView &) const = default;
};

// One word of a cue, times in seconds relative to the cue. role -1 inherits the style's own rule,
// confidence -1 is unknown; MCP writes role, emoji, hidden, locked, confidence and style only when
// they are set.
struct CueWordView
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(QString text MEMBER text FINAL)
    Q_PROPERTY(int role MEMBER role FINAL)
    Q_PROPERTY(QString emoji MEMBER emoji FINAL)
    Q_PROPERTY(bool hidden MEMBER hidden FINAL)
    Q_PROPERTY(bool locked MEMBER locked FINAL)
    Q_PROPERTY(double confidence MEMBER confidence FINAL)
    Q_PROPERTY(bool hasStyle MEMBER hasStyle FINAL)
    Q_PROPERTY(drift::CueWordStyleView style MEMBER style FINAL)
public:
    double start = 0.0;
    double end = 0.0;
    QString text;
    int role = -1;
    QString emoji;
    bool hidden = false;
    bool locked = false;
    double confidence = -1.0;
    bool hasStyle = false;
    CueWordStyleView style;
    bool operator==(const CueWordView &) const = default;
};

inline QList<CueWordView> cueWordViews(const QList<CueWord> &words)
{
    QList<CueWordView> out;
    out.reserve(words.size());
    for (const CueWord &w : words) {
        CueWordView view;
        view.start = usToSeconds(w.startUs);
        view.end = usToSeconds(w.endUs);
        view.text = w.text;
        view.role = w.role >= 0 ? w.role : -1;
        view.emoji = w.emoji;
        view.hidden = w.hidden;
        view.locked = w.locked;
        view.confidence = w.confidence >= 0.f ? double(w.confidence) : -1.0;
        if (w.style && !w.style->isDefault()) {
            view.hasStyle = true;
            view.style = {w.style->color, w.style->scale, w.style->bold, w.style->italic};
        }
        out.append(view);
    }
    return out;
}

inline QList<CueWord> cueWordsFromViews(const QList<CueWordView> &views)
{
    QList<CueWord> words;
    words.reserve(views.size());
    for (const CueWordView &view : views) {
        CueWord w;
        w.startUs = secondsToUs(view.start);
        w.endUs = secondsToUs(view.end);
        w.text = view.text;
        w.role = view.role;
        w.emoji = view.emoji;
        w.hidden = view.hidden;
        w.locked = view.locked;
        w.confidence = float(view.confidence);
        if (view.hasStyle)
            w.style = WordStyleOverride{view.style.color, view.style.scale, view.style.bold, view.style.italic};
        words.append(w);
    }
    return words;
}

inline QList<KeyValueEntry> styleOverrideEntries(const QJsonObject &override)
{
    QList<KeyValueEntry> out;
    out.reserve(override.size());
    for (auto it = override.constBegin(); it != override.constEnd(); ++it)
        out.append({it.key(), it.value().toVariant()});
    return out;
}

inline QJsonObject styleOverrideFromEntries(const QList<KeyValueEntry> &entries)
{
    QJsonObject out;
    for (const KeyValueEntry &entry : entries)
        out.insert(entry.key, QJsonValue::fromVariant(entry.value));
    return out;
}

// Start and end are seconds relative to the clip, the units the subtitle editor and MCP use.
struct SubtitleCueView
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(QString text MEMBER text FINAL)
    Q_PROPERTY(QString source MEMBER source FINAL)
    Q_PROPERTY(QList<drift::CueWordView> words MEMBER words FINAL)
    Q_PROPERTY(QString styleId MEMBER styleId FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> styleOverride MEMBER styleOverride FINAL)
public:
    double start = 0.0;
    double end = 0.0;
    QString text;
    QString source;
    // Per-word timing; empty for a cue with no word timing.
    QList<CueWordView> words;
    // The caption style pack the cue switches to ("" = the clip's own) and the partial TextStyle
    // JSON laid over it, one entry per top-level key.
    QString styleId;
    QList<KeyValueEntry> styleOverride;
    bool operator==(const SubtitleCueView &) const = default;
};

struct InlineWordView
{
    Q_GADGET
    Q_PROPERTY(int start MEMBER start FINAL)
    Q_PROPERTY(int end MEMBER end FINAL)
public:
    int start = 0;
    int end = 0;
    bool operator==(const InlineWordView &) const = default;
};

// A text animation preset of the gallery. `flags` are the preset's switches by name (MCP writes
// them as an object); the four *Locked fields repeat the ones the slot controls read, false when
// unset, and MCP leaves them out. MCP writes `slotNames` as "slots", a name moc and Qt's keyword
// macros keep from being a property.
struct TextAnimationPresetView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString sampleText MEMBER sampleText FINAL)
    Q_PROPERTY(QStringList slotNames MEMBER slotNames FINAL)
    Q_PROPERTY(int order MEMBER order FINAL)
    Q_PROPERTY(bool builtIn MEMBER builtIn FINAL)
    Q_PROPERTY(QList<drift::TextParamSpecView> params MEMBER params FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> flags MEMBER flags FINAL)
    Q_PROPERTY(QStringList report MEMBER report FINAL)
    Q_PROPERTY(bool durationLocked MEMBER durationLocked FINAL)
    Q_PROPERTY(bool unitLocked MEMBER unitLocked FINAL)
    Q_PROPERTY(bool orderLocked MEMBER orderLocked FINAL)
    Q_PROPERTY(bool easeLocked MEMBER easeLocked FINAL)
    Q_PROPERTY(bool staggerLocked MEMBER staggerLocked FINAL)
    Q_PROPERTY(bool shader MEMBER shader FINAL)
    Q_PROPERTY(bool glyphAware MEMBER glyphAware FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
public:
    QString id;
    QString label;
    QString category;
    QString sampleText;
    QStringList slotNames;
    int order = 100;
    bool builtIn = true;
    QList<TextParamSpecView> params;
    QList<KeyValueEntry> flags;
    QStringList report;
    bool durationLocked = false;
    bool unitLocked = false;
    bool orderLocked = false;
    bool easeLocked = false;
    bool staggerLocked = false;
    // A GLSL animation package rather than a built-in or imported preset; `glyphAware` when it
    // reads the glyph index.
    bool shader = false;
    bool glyphAware = false;
    QString description;
    bool operator==(const TextAnimationPresetView &) const = default;
};

struct TextAnimationCategoryView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const TextAnimationCategoryView &) const = default;
};

// importTextAnimationPreset's outcome: the new preset's id and what the import could not carry
// over, or `error` when `ok` is false.
struct TextAnimationImportView
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QStringList unsupported MEMBER unsupported FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
public:
    bool ok = false;
    QString id;
    QStringList unsupported;
    QString error;
    bool operator==(const TextAnimationImportView &) const = default;
};

struct TextScriptPresetView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString script MEMBER script FINAL)
public:
    QString id;
    QString label;
    QString script;
    bool operator==(const TextScriptPresetView &) const = default;
};

// A text clip's script, the text it gives at the playhead (or the clip start when the playhead is
// outside the clip) and its error. `valid` is false for a clip that is not a text clip.
struct TextScriptStatusView
{
    Q_GADGET
    Q_PROPERTY(bool valid MEMBER valid FINAL)
    Q_PROPERTY(QString script MEMBER script FINAL)
    Q_PROPERTY(QString text MEMBER text FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
public:
    bool valid = false;
    QString script;
    QString text;
    QString error;
    bool operator==(const TextScriptStatusView &) const = default;
};

// A caption language: an empty `code` is auto-detect.
struct WhisperLanguageView
{
    Q_GADGET
    Q_PROPERTY(QString code MEMBER code FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString code;
    QString label;
    bool operator==(const WhisperLanguageView &) const = default;
};

} // namespace drift
