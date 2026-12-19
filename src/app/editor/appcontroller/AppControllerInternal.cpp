#include "app/editor/appcontroller/AppControllerInternal.h"
#include "app/editor/AppControllerDetail.h"
#include "app/bin/AssetLibrary.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "engine/packages/animations/AnimationCatalog.h"
#include "engine/render2d/pdf/PdfiumRuntime.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/decode/probe/MediaProbe.h"
#include "engine/render3d/models/ModelAsset.h"
#include "engine/render3d/models/ModelClipRenderer.h"
#include "engine/render3d/splats/SplatAsset.h"
#include "engine/packages/transitions/TransitionCatalog.h"
#include "app/mcp/ViewJson.h"
#include "app/mcp/McpDetail.h"
#include "engine/render2d/shapes/SvgShapeImport.h"

#include <QCoreApplication>
#include <QStandardPaths>
#include <QDir>

namespace drift::appcontroller_detail {

bool isUserPackageDir(const QString &packageDir, const QString &subdir)
{
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (packageDir.isEmpty() || appData.isEmpty())
        return false;
    const QString root = QDir::cleanPath(QDir(appData).filePath(subdir)) + QLatin1Char('/');
    return QDir::cleanPath(packageDir).startsWith(root);
}

bool clipsOverlapCompletely(const drift::Clip &a, const drift::Clip &b)
{
    const drift::TimeUs overlap = qMin(a.timelineEnd(), b.timelineEnd()) - qMax(a.timelineStart, b.timelineStart);
    return overlap > 0 && overlap >= qMin(a.timelineDuration, b.timelineDuration);
}

bool editCreatesCompleteOverlap(const drift::Project &before, const drift::Project &after)
{
    QSet<QPair<QString, QString>> existing;
    for (const drift::Track &track : before.tracks()) {
        for (int i = 0; i < track.clips.size(); ++i)
            for (int j = i + 1; j < track.clips.size(); ++j)
                if (clipsOverlapCompletely(track.clips.at(i), track.clips.at(j))) {
                    existing.insert(qMakePair(track.clips.at(i).id, track.clips.at(j).id));
                    existing.insert(qMakePair(track.clips.at(j).id, track.clips.at(i).id));
                }
    }
    for (const drift::Track &track : after.tracks()) {
        for (int i = 0; i < track.clips.size(); ++i)
            for (int j = i + 1; j < track.clips.size(); ++j)
                if (clipsOverlapCompletely(track.clips.at(i), track.clips.at(j))
                    && !existing.contains(qMakePair(track.clips.at(i).id, track.clips.at(j).id)))
                    return true;
    }
    return false;
}

int findTransitionPartnerIndex(const drift::Track &track, int fromIndex)
{
    if (fromIndex < 0 || fromIndex >= track.clips.size())
        return -1;

    const drift::Clip &fromClip = track.clips.at(fromIndex);
    int best = -1;
    drift::TimeUs bestStart = std::numeric_limits<drift::TimeUs>::min();
    for (int i = 0; i < track.clips.size(); ++i) {
        if (i == fromIndex)
            continue;
        const drift::Clip &candidate = track.clips.at(i);
        if (!drift::clipsEligibleForTransition(fromClip, candidate))
            continue;
        // Eligible clips are everything starting between this clip's own start and just past its
        // end, so with overlap on that can include one that covers it almost entirely. The partner
        // meant by "the next clip" is the one starting nearest the cut, not the earliest of them.
        if (candidate.timelineStart > bestStart) {
            bestStart = candidate.timelineStart;
            best = i;
        }
    }
    return best;
}

bool trackAllowsTransitions(drift::TrackType type)
{
    return type == drift::TrackType::Video || type == drift::TrackType::Shape
           || type == drift::TrackType::Text || type == drift::TrackType::Audio;
}

void syncOverlapTransitionsOnTrack(drift::Track &track)
{
    constexpr drift::TimeUs kDefaultAdjacentDurationUs = drift::secondsToUs(0.5);

    {
        if (!trackAllowsTransitions(track.type))
            return;

        // Overlap is stacking, not an implicit fade. Only keep and retune transitions the
        // user (or MCP) actually added.
        for (int i = track.transitions.size() - 1; i >= 0; --i) {
            drift::Transition &transition = track.transitions[i];
            const drift::Clip *fromClip = drift::clipById(track, transition.fromClipId);
            const drift::Clip *toClip = drift::clipById(track, transition.toClipId);
            if (!fromClip || !toClip || !drift::clipsEligibleForTransition(*fromClip, *toClip)) {
                track.transitions.removeAt(i);
                continue;
            }

            if (drift::clipsPhysicallyOverlap(*fromClip, *toClip)) {
                const drift::TimeUs overlapUs = drift::physicalOverlapDurationUs(*fromClip, *toClip);
                if (overlapUs > 0)
                    transition.durationUs = overlapUs;
                continue;
            }

            // Adjacent: a leftover overlap duration can be longer than either clip, which
            // would paint a virtual window from before t=0. Explicit 0.75s fades stay put.
            const drift::TimeUs shorter =
                qMin(fromClip->timelineDuration, toClip->timelineDuration);
            if (transition.durationUs > shorter)
                transition.durationUs = qMin(kDefaultAdjacentDurationUs, shorter);
        }
    }
}

QVariant slotValueToVariant(const drift::VectorSlotValue &v)
{
    switch (v.type) {
    case drift::VectorSlotValue::Type::Color:
        return v.color.name(QColor::HexArgb);
    case drift::VectorSlotValue::Type::Scalar:
        return v.scalar;
    case drift::VectorSlotValue::Type::Vec2:
        return QVariantList{v.vec2.x(), v.vec2.y()};
    case drift::VectorSlotValue::Type::Text:
        return v.text;
    case drift::VectorSlotValue::Type::Image:
        return v.image;
    }
    return {};
}

drift::VectorSlotValue slotValueFromVariant(const QVariant &v, drift::VectorSlotValue::Type hint)
{
    if (v.userType() == QMetaType::QVariantMap) {
        const QVariantMap m = v.toMap();
        if (m.contains(QStringLiteral("type"))) {
            if (auto slot = drift::VectorSlotValue::fromJson(QJsonObject::fromVariantMap(m)))
                return *slot;
            return {};
        }
    }
    switch (hint) {
    case drift::VectorSlotValue::Type::Color:
        return drift::VectorSlotValue::fromColor(QColor(v.toString()));
    case drift::VectorSlotValue::Type::Scalar:
        if (v.userType() == QMetaType::Bool)
            return drift::VectorSlotValue::fromScalar(v.toBool() ? 1.0 : 0.0);
        return drift::VectorSlotValue::fromScalar(v.toDouble());
    case drift::VectorSlotValue::Type::Vec2: {
        const QVariantList l = v.toList();
        return drift::VectorSlotValue::fromVec2(QPointF(l.value(0).toDouble(), l.value(1).toDouble()));
    }
    case drift::VectorSlotValue::Type::Text:
        return drift::VectorSlotValue::fromText(v.toString());
    case drift::VectorSlotValue::Type::Image:
        return drift::VectorSlotValue::fromImage(v.toString());
    }
    return drift::VectorSlotValue::fromScalar(v.toDouble());
}

drift::VectorSlotValue::Type slotTypeForSpec(const drift::TextAnimParamSpec &spec)
{
    switch (spec.type) {
    case drift::TextAnimParamSpec::Type::Color:
        return drift::VectorSlotValue::Type::Color;
    case drift::TextAnimParamSpec::Type::Vec2:
        return drift::VectorSlotValue::Type::Vec2;
    case drift::TextAnimParamSpec::Type::Text:
    case drift::TextAnimParamSpec::Type::Enum:
        return drift::VectorSlotValue::Type::Text;
    case drift::TextAnimParamSpec::Type::Scalar:
    case drift::TextAnimParamSpec::Type::Bool:
        return drift::VectorSlotValue::Type::Scalar;
    }
    return drift::VectorSlotValue::Type::Scalar;
}

drift::VectorSlotValue::Type guessSlotType(const QVariant &v)
{
    if (v.userType() == QMetaType::QString) {
        const QString s = v.toString();
        return s.startsWith(QLatin1Char('#')) ? drift::VectorSlotValue::Type::Color : drift::VectorSlotValue::Type::Text;
    }
    if (v.userType() == QMetaType::QVariantList)
        return drift::VectorSlotValue::Type::Vec2;
    return drift::VectorSlotValue::Type::Scalar;
}

QList<drift::KeyValueEntry> paramsToEntries(const QMap<QString, drift::VectorSlotValue> &params)
{
    QList<drift::KeyValueEntry> out;
    out.reserve(params.size());
    for (auto it = params.constBegin(); it != params.constEnd(); ++it)
        out.append({it.key(), slotValueToVariant(*it)});
    return out;
}

QVariantMap entriesToMap(const QList<drift::KeyValueEntry> &entries)
{
    QVariantMap out;
    for (const drift::KeyValueEntry &entry : entries)
        out.insert(entry.key, entry.value);
    return out;
}

void mergeParamsFromMap(QMap<QString, drift::VectorSlotValue> *params, const QVariantMap &m,
                        const QList<drift::TextAnimParamSpec> &specs)
{
    for (auto it = m.constBegin(); it != m.constEnd(); ++it) {
        drift::VectorSlotValue::Type hint = guessSlotType(*it);
        for (const drift::TextAnimParamSpec &spec : specs) {
            if (spec.id == it.key()) {
                hint = slotTypeForSpec(spec);
                break;
            }
        }
        params->insert(it.key(), slotValueFromVariant(*it, hint));
    }
}

QList<drift::TextAnimParamSpec> shaderAnimationParamSpecs(const AnimationPresetEntry &def, const QString &slot)
{
    QList<drift::TextAnimParamSpec> out;
    const auto scalar = [&out](const char *id, const QString &label, double min, double max, double value) {
        drift::TextAnimParamSpec s;
        s.id = QLatin1String(id);
        s.label = label;
        s.unit = QStringLiteral("s");
        s.min = min;
        s.max = max;
        s.step = 0.01;
        s.defaultValue = drift::VectorSlotValue::fromScalar(value);
        out.append(s);
    };
    const double defaultSec = def.defaultDurationMs / 1000.0;
    if (slot != QLatin1String("loop"))
        scalar("duration", QCoreApplication::translate("AppController", "Duration"), 0.0, 5.0, defaultSec);
    if (slot.isEmpty() || slot == QLatin1String("loop"))
        scalar("period", QCoreApplication::translate("AppController", "Period"), 0.1, 10.0, defaultSec);
    if (slot != QLatin1String("loop")) {
        drift::TextAnimParamSpec ease;
        ease.id = QStringLiteral("ease");
        ease.label = QCoreApplication::translate("AppController", "Ease");
        ease.type = drift::TextAnimParamSpec::Type::Enum;
        ease.enumValues = {QStringLiteral("linear"), QStringLiteral("easeIn"), QStringLiteral("easeOut"),
                           QStringLiteral("easeInOut"), QStringLiteral("back"), QStringLiteral("bounce"),
                           QStringLiteral("smooth")};
        ease.defaultValue = drift::VectorSlotValue::fromText(QStringLiteral("smooth"));
        out.append(ease);
    }
    for (const drift::EffectParamSpec &p : def.meta.parameters) {
        drift::TextAnimParamSpec s;
        s.id = p.key;
        s.label = p.label.isEmpty() ? p.key : p.label;
        s.group = p.group;
        s.min = p.min;
        s.max = p.max;
        s.step = p.step;
        switch (p.type) {
        case drift::EffectParamType::Float:
            s.defaultValue = drift::VectorSlotValue::fromScalar(p.defaultValue);
            break;
        case drift::EffectParamType::Int:
        case drift::EffectParamType::Seed:
            s.step = qMax(1.0, p.step);
            s.defaultValue = drift::VectorSlotValue::fromScalar(p.defaultValue);
            break;
        case drift::EffectParamType::Bool:
            s.type = drift::TextAnimParamSpec::Type::Bool;
            s.defaultValue = drift::VectorSlotValue::fromScalar(p.defaultValue > 0.5 ? 1.0 : 0.0);
            break;
        case drift::EffectParamType::Enum:
            if (p.options.isEmpty())
                continue;
            s.type = drift::TextAnimParamSpec::Type::Enum;
            s.enumValues = p.options;
            s.defaultValue = drift::VectorSlotValue::fromText(p.options.value(qBound(0, int(p.defaultValue), p.options.size() - 1)));
            break;
        case drift::EffectParamType::Color:
            s.type = drift::TextAnimParamSpec::Type::Color;
            s.defaultValue = drift::VectorSlotValue::fromColor(QColor(p.defaultColorHex));
            break;
        case drift::EffectParamType::Vec2:
            s.type = drift::TextAnimParamSpec::Type::Vec2;
            s.defaultValue = drift::VectorSlotValue::fromVec2(QPointF(p.defaultX, p.defaultY));
            break;
        default:
            continue;
        }
        out.append(s);
    }
    return out;
}

QList<drift::TextAnimParamSpec> specsForSlot(const drift::TextAnimationSlot &slot)
{
    if (drift::isShaderTextAnimationId(slot.presetId)) {
        if (const AnimationPresetEntry *def = animationDefForId(drift::shaderTextAnimationPackageId(slot.presetId)))
            return shaderAnimationParamSpecs(*def, QString());
        return {};
    }
    if (!slot.presetId.isEmpty()) {
        if (const std::optional<drift::TextAnimationPreset> preset =
                drift::TextAnimationPresetCatalog::instance().presetForId(slot.presetId))
            return preset->params;
    }
    return drift::textAnimationCommonParams();
}

extern const char *const kSlotShortcuts[] = {"duration", "stagger", "unit", "order", "ease", "period", "amount"};

drift::TextAnimationSlotView textAnimationSlotToView(const drift::TextAnimationSlot &slot)
{
    drift::TextAnimationSlotView view;
    view.preset = slot.presetId;
    view.enabled = slot.enabled;
    view.custom = slot.presetId.isEmpty() && !slot.animators.isEmpty();
    if (slot.presetId.isEmpty() && slot.animators.isEmpty())
        return view;
    view.delay = drift::usToSeconds(slot.delayUs);
    view.period = drift::usToSeconds(slot.periodUs);
    QMap<QString, drift::VectorSlotValue> params;
    for (const drift::TextAnimParamSpec &spec : specsForSlot(slot))
        params.insert(spec.id, spec.defaultValue);
    for (auto it = slot.params.constBegin(); it != slot.params.constEnd(); ++it)
        params.insert(it.key(), *it);
    view.params = paramsToEntries(params);
    const auto shortcut = [&params](const char *key) {
        const auto it = params.constFind(QLatin1String(key));
        return it != params.constEnd() ? slotValueToVariant(*it) : QVariant();
    };
    view.duration = shortcut("duration");
    view.stagger = shortcut("stagger");
    view.unit = shortcut("unit");
    view.order = shortcut("order");
    view.ease = shortcut("ease");
    view.amount = shortcut("amount");
    // A "period" param stands in for the slot's own period, as the map's key did.
    if (const QVariant period = shortcut("period"); period.isValid())
        view.period = period;
    if (view.custom) {
        for (const drift::TextAnimator &a : slot.animators)
            view.animators.append(drift::textAnimatorToJson(a));
    }
    return view;
}

QVariantMap textAnimationSlotViewToVariant(const drift::TextAnimationSlotView &view)
{
    QVariantMap m = drift::json::toVariant(view).toMap();
    // An empty slot is just that; its defaults would only bloat every clip row.
    if (view.preset.isEmpty() && !view.custom) {
        return {{QStringLiteral("preset"), view.preset},
                {QStringLiteral("enabled"), view.enabled},
                {QStringLiteral("custom"), view.custom}};
    }
    m.insert(QStringLiteral("params"), entriesToMap(view.params));
    for (const char *key : {"duration", "stagger", "unit", "order", "ease", "amount"}) {
        if (m.value(QLatin1String(key)).typeId() == QMetaType::Nullptr)
            m.remove(QLatin1String(key));
    }
    if (view.custom) {
        QVariantList animators;
        for (const QJsonObject &a : view.animators)
            animators.append(a.toVariantMap());
        m.insert(QStringLiteral("animators"), animators);
    }
    return m;
}

drift::TextAnimationSetView textAnimationSetToView(const drift::TextAnimationSet &set)
{
    const drift::TextCaret &c = set.caret;
    drift::TextAnimationSetView view;
    view.in = textAnimationSlotToView(set.in);
    view.out = textAnimationSlotToView(set.out);
    view.loop = textAnimationSlotToView(set.loop);
    view.caret.enabled = c.enabled;
    view.caret.lead = drift::usToSeconds(c.leadUs);
    view.caret.blinkOn = drift::usToSeconds(c.blinkOnUs);
    view.caret.blinkOff = drift::usToSeconds(c.blinkOffUs);
    view.caret.holdAfter = c.holdAfterUs < 0 ? -1.0 : drift::usToSeconds(c.holdAfterUs);
    view.caret.widthEm = c.widthEm;
    view.caret.heightEm = c.heightEm;
    view.caret.shape = drift::textCaretShapeToString(c.shape);
    view.caret.color = c.color.isValid() ? c.color.name(QColor::HexArgb) : QString();
    view.anchorGrouping = drift::textAnchorGroupingToString(set.anchorGrouping);
    view.anchorAlignment = {set.anchorAlignment.x(), set.anchorAlignment.y()};
    view.custom = view.in.custom || view.out.custom || view.loop.custom;
    return view;
}

QVariantMap textAnimationSetViewToVariant(const drift::TextAnimationSetView &view)
{
    QVariantMap m = drift::json::toVariant(view).toMap();
    m.insert(QStringLiteral("in"), textAnimationSlotViewToVariant(view.in));
    m.insert(QStringLiteral("out"), textAnimationSlotViewToVariant(view.out));
    m.insert(QStringLiteral("loop"), textAnimationSlotViewToVariant(view.loop));
    return m;
}

namespace {

bool presetLocksControl(const QString &presetId, const QString &control, bool loop)
{
    if (drift::isShaderTextAnimationId(presetId))
        return control == QLatin1String("unit") || control == QLatin1String("order") || control == QLatin1String("stagger")
               || (loop && control == QLatin1String("ease"));
    const auto preset = drift::TextAnimationPresetCatalog::instance().presetForId(presetId);
    return preset && preset->flag(control + QStringLiteral("Locked"));
}

} // namespace

void applyTextAnimationSlotPatch(drift::TextAnimationSlot *slot, const QVariantMap &m, bool loop)
{
    if (m.contains(QStringLiteral("preset"))) {
        const QString id = m.value(QStringLiteral("preset")).toString();
        if (id.isEmpty() || id == QLatin1String("none")) {
            *slot = drift::TextAnimationSlot{};
        } else if (id != slot->presetId) {
            QMap<QString, drift::VectorSlotValue> kept;
            if (m.value(QStringLiteral("keepControls")).toBool()) {
                for (const char *key : kSlotShortcuts) {
                    const auto it = slot->params.constFind(QLatin1String(key));
                    if (it != slot->params.constEnd() && !presetLocksControl(id, it.key(), loop))
                        kept.insert(QLatin1String(key), *it);
                }
            }
            slot->presetId = id;
            slot->params = kept;
            slot->animators.clear();
            slot->durationUs = 0;
            slot->delayUs = 0;
            slot->periodUs = 0;
            slot->enabled = true;
        }
    }
    if (m.contains(QStringLiteral("animators"))) {
        slot->animators.clear();
        for (const QVariant &v : m.value(QStringLiteral("animators")).toList())
            if (auto animator = drift::textAnimatorFromJson(QJsonObject::fromVariantMap(v.toMap())))
                slot->animators.append(std::move(*animator));
        slot->presetId.clear();
        slot->params.clear();
        slot->enabled = true;
    }
    const QList<drift::TextAnimParamSpec> specs = specsForSlot(*slot);
    mergeParamsFromMap(&slot->params, m.value(QStringLiteral("params")).toMap(), specs);
    QVariantMap shortcuts;
    for (const char *key : kSlotShortcuts) {
        if (m.contains(QLatin1String(key)))
            shortcuts.insert(QLatin1String(key), m.value(QLatin1String(key)));
    }
    mergeParamsFromMap(&slot->params, shortcuts, specs);
    if (m.contains(QStringLiteral("delay")))
        slot->delayUs = drift::secondsToUs(qMax(0.0, m.value(QStringLiteral("delay")).toDouble()));
    if (m.contains(QStringLiteral("durationOverride")))
        slot->durationUs = drift::secondsToUs(qMax(0.0, m.value(QStringLiteral("durationOverride")).toDouble()));
    if (m.contains(QStringLiteral("period")))
        slot->periodUs = drift::secondsToUs(qMax(0.0, m.value(QStringLiteral("period")).toDouble()));
    if (m.contains(QStringLiteral("enabled")))
        slot->enabled = m.value(QStringLiteral("enabled")).toBool();
}

void applyTextCaretPatch(drift::TextCaret *c, const QVariantMap &m)
{
    if (m.contains(QStringLiteral("enabled")))
        c->enabled = m.value(QStringLiteral("enabled")).toBool();
    if (m.contains(QStringLiteral("lead")))
        c->leadUs = drift::secondsToUs(qMax(0.0, m.value(QStringLiteral("lead")).toDouble()));
    if (m.contains(QStringLiteral("blinkOn")))
        c->blinkOnUs = drift::secondsToUs(qMax(0.0, m.value(QStringLiteral("blinkOn")).toDouble()));
    if (m.contains(QStringLiteral("blinkOff")))
        c->blinkOffUs = drift::secondsToUs(qMax(0.0, m.value(QStringLiteral("blinkOff")).toDouble()));
    if (m.contains(QStringLiteral("holdAfter"))) {
        const double v = m.value(QStringLiteral("holdAfter")).toDouble();
        c->holdAfterUs = v < 0.0 ? -1 : drift::secondsToUs(v);
    }
    if (m.contains(QStringLiteral("widthEm")))
        c->widthEm = qBound(0.01, m.value(QStringLiteral("widthEm")).toDouble(), 2.0);
    if (m.contains(QStringLiteral("heightEm")))
        c->heightEm = qBound(0.1, m.value(QStringLiteral("heightEm")).toDouble(), 2.0);
    if (m.contains(QStringLiteral("shape")))
        c->shape = drift::textCaretShapeFromString(m.value(QStringLiteral("shape")).toString());
    if (m.contains(QStringLiteral("color"))) {
        const QString color = m.value(QStringLiteral("color")).toString();
        c->color = color.isEmpty() ? QColor() : QColor(color);
    }
}

void applyTextAnimationSetPatch(drift::TextAnimationSet *set, const QVariantMap &m)
{
    if (m.contains(QStringLiteral("in")))
        applyTextAnimationSlotPatch(&set->in, m.value(QStringLiteral("in")).toMap());
    if (m.contains(QStringLiteral("out")))
        applyTextAnimationSlotPatch(&set->out, m.value(QStringLiteral("out")).toMap());
    if (m.contains(QStringLiteral("loop")))
        applyTextAnimationSlotPatch(&set->loop, m.value(QStringLiteral("loop")).toMap(), true);
    if (m.contains(QStringLiteral("caret")))
        applyTextCaretPatch(&set->caret, m.value(QStringLiteral("caret")).toMap());
    if (m.contains(QStringLiteral("anchorGrouping")))
        set->anchorGrouping = drift::textAnchorGroupingFromString(m.value(QStringLiteral("anchorGrouping")).toString());
    if (m.contains(QStringLiteral("anchorAlignment"))) {
        const QVariantList l = m.value(QStringLiteral("anchorAlignment")).toList();
        set->anchorAlignment = QPointF(qBound(-1.0, l.value(0).toDouble(), 1.0), qBound(-1.0, l.value(1).toDouble(), 1.0));
    }
}

const QMap<QString, QString> &legacyKindForPreset()
{
    static const QMap<QString, QString> kinds{
        {QStringLiteral("fade"), QStringLiteral("fade")},       {QStringLiteral("slide-up"), QStringLiteral("slideUp")},
        {QStringLiteral("slide-down"), QStringLiteral("slideDown")}, {QStringLiteral("slide-left"), QStringLiteral("slideLeft")},
        {QStringLiteral("slide-right"), QStringLiteral("slideRight")}, {QStringLiteral("pop"), QStringLiteral("pop")},
        {QStringLiteral("blur-in"), QStringLiteral("blur")},     {QStringLiteral("typewriter"), QStringLiteral("typewriter")},
        {QStringLiteral("rise"), QStringLiteral("rise")},       {QStringLiteral("bounce"), QStringLiteral("bounce")},
        {QStringLiteral("wave"), QStringLiteral("wave")},
    };
    return kinds;
}

drift::LegacyTextAnimationView legacyTextAnimationToView(const drift::TextAnimationSlot &slot)
{
    const drift::TextAnimationSlotView full = textAnimationSlotToView(slot);
    const auto orDefault = [](const QVariant &value, const QVariant &fallback) {
        return value.isValid() ? value : fallback;
    };
    drift::LegacyTextAnimationView view;
    view.kind = QStringLiteral("none");
    if (slot.isActive())
        view.kind = legacyKindForPreset().value(slot.presetId, slot.presetId.isEmpty() ? QStringLiteral("custom") : slot.presetId);
    view.duration = orDefault(full.duration, 0.4);
    view.ease = orDefault(full.ease, QStringLiteral("easeOut"));
    view.unit = orDefault(full.unit, QStringLiteral("block"));
    view.stagger = orDefault(full.stagger, 0.06);
    view.order = orDefault(full.order, QStringLiteral("forward"));
    return view;
}

drift::ShadingLayerView shadingLayerToView(const drift::TextShadingLayer &layer)
{
    drift::ShadingLayerView view;
    view.id = layer.id;
    view.kind = drift::textLayerKindToString(layer.kind);
    view.enabled = layer.enabled;
    const drift::TextPaint &paint = layer.paint;
    view.paint.kind = drift::textPaintKindToString(paint.kind);
    view.paint.color = paint.color.name(QColor::HexArgb);
    const drift::TextGradient &g = paint.gradient;
    view.paint.gradient.kind = drift::textGradientKindToString(g.kind);
    for (const drift::TextGradientStop &stop : g.stops)
        view.paint.gradient.stops.append({stop.pos, stop.color.name(QColor::HexArgb)});
    view.paint.gradient.angle = g.angle;
    view.paint.gradient.offset = g.offset;
    view.paint.gradient.offsetSpeed = g.offsetSpeed;
    view.paint.gradient.scale = g.scale;
    view.paint.gradient.center = {g.center.x(), g.center.y()};
    view.paint.gradient.repeat = g.repeat;
    view.paint.gradient.oklab = g.oklab;
    view.paint.gradient.space = drift::textGradientSpaceToString(g.space);
    view.paint.texture.path = paint.texture.path;
    view.paint.texture.scale = paint.texture.scale;
    view.paint.texture.angle = paint.texture.angle;
    view.paint.texture.offset = {paint.texture.offset.x(), paint.texture.offset.y()};
    view.paint.texture.tile = paint.texture.tile;
    view.paint.texture.source = drift::textTextureSourceToString(paint.texture.source);
    view.paint.texture.asset = paint.texture.assetId;
    view.paint.texture.videoOffset = paint.texture.videoOffsetSec;
    view.paint.texture.videoSpeed = paint.texture.videoSpeed;
    view.paint.texture.videoLoop = paint.texture.videoLoop;
    view.paint.effect.id = paint.effect.id;
    for (auto it = paint.effect.params.constBegin(); it != paint.effect.params.constEnd(); ++it)
        view.paint.effect.params.append({it.key(), drift::vectorSlotTypeToString(it->type), slotValueToVariant(*it)});
    view.opacity = layer.opacity;
    view.blend = drift::blendModeToString(layer.blend);
    view.offsetX = layer.offsetX;
    view.offsetY = layer.offsetY;
    view.blur = layer.blur;
    view.width = layer.width;
    view.spread = layer.spread;
    view.scope = drift::textLayerScopeToString(layer.scope);
    view.strokeAlign = drift::strokeAlignToString(layer.strokeAlign);
    view.dash = drift::strokeDashToString(layer.dash);
    view.join = drift::strokeJoinToString(layer.join);
    view.cap = drift::strokeCapToString(layer.cap);
    view.miterLimit = layer.miterLimit;
    view.dashOffset = layer.dashOffset;
    view.sketchLength = layer.sketchLength;
    view.sketchDeviation = layer.sketchDeviation;
    view.sketchSeed = layer.sketchSeed;
    view.sketchBoilFrames = layer.sketchBoilFrames;
    view.knockout = layer.knockout;
    view.trimStart = layer.trimStart;
    view.trimEnd = layer.trimEnd;
    view.extrudeSteps = layer.extrudeSteps;
    view.extrudeAngle = layer.extrudeAngle;
    view.extrudeDarken = layer.extrudeDarken;
    view.extrudeMode = layer.extrudeLong ? QStringLiteral("long") : QStringLiteral("extrude");
    view.extrudeFade = layer.extrudeFade;
    view.extrudeColorEnd = layer.extrudeColorEnd.isValid() ? layer.extrudeColorEnd.name(QColor::HexArgb) : QString();
    return view;
}

QVariantMap shadingLayerViewToVariant(const drift::ShadingLayerView &view)
{
    // The keys drift::textShadingLayerToJson leaves out, except `cap`: the inspector reads it on
    // every layer, so it was always written.
    QVariantMap m = drift::json::toVariant(view).toMap();
    QVariantMap paint = m.value(QStringLiteral("paint")).toMap();
    if (view.paint.kind != drift::textPaintKindToString(drift::TextPaintKind::Gradient))
        paint.remove(QStringLiteral("gradient"));
    if (view.paint.kind != drift::textPaintKindToString(drift::TextPaintKind::Texture))
        paint.remove(QStringLiteral("texture"));
    if (view.paint.kind != drift::textPaintKindToString(drift::TextPaintKind::Effect))
        paint.remove(QStringLiteral("effect"));
    if (paint.contains(QStringLiteral("texture"))) {
        QVariantMap texture = paint.value(QStringLiteral("texture")).toMap();
        if (view.paint.texture.source != QLatin1String("video")) {
            for (const char *key : {"source", "asset", "videoOffset", "videoSpeed", "videoLoop"})
                texture.remove(QLatin1String(key));
        } else if (view.paint.texture.asset.isEmpty()) {
            texture.remove(QStringLiteral("asset"));
        }
        paint.insert(QStringLiteral("texture"), texture);
    }
    m.insert(QStringLiteral("paint"), paint);
    if (view.kind != drift::textLayerKindToString(drift::TextLayerKind::Stroke)) {
        for (const char *key : {"strokeAlign", "dash", "join", "miterLimit", "dashOffset"})
            m.remove(QLatin1String(key));
    } else if (view.miterLimit == 4.0) {
        m.remove(QStringLiteral("miterLimit"));
    }
    if (!(view.sketchLength > 0.0 || view.sketchDeviation > 0.0)) {
        for (const char *key : {"sketchLength", "sketchDeviation", "sketchSeed", "sketchBoilFrames"})
            m.remove(QLatin1String(key));
    } else if (view.sketchBoilFrames <= 0) {
        m.remove(QStringLiteral("sketchBoilFrames"));
    }
    if (!view.knockout)
        m.remove(QStringLiteral("knockout"));
    if (qFuzzyIsNull(view.trimStart) && qFuzzyCompare(view.trimEnd, 1.0)) {
        m.remove(QStringLiteral("trimStart"));
        m.remove(QStringLiteral("trimEnd"));
    }
    if (view.kind != drift::textLayerKindToString(drift::TextLayerKind::Extrude)) {
        for (const char *key : {"extrudeSteps", "extrudeAngle", "extrudeDarken"})
            m.remove(QLatin1String(key));
    }
    if (view.kind != drift::textLayerKindToString(drift::TextLayerKind::Extrude) || view.extrudeMode != QLatin1String("long")) {
        for (const char *key : {"extrudeMode", "extrudeFade", "extrudeColorEnd"})
            m.remove(QLatin1String(key));
    } else {
        if (view.extrudeFade == 0.0)
            m.remove(QStringLiteral("extrudeFade"));
        if (view.extrudeColorEnd.isEmpty())
            m.remove(QStringLiteral("extrudeColorEnd"));
    }
    return m;
}

QJsonObject deepMergeJson(QJsonObject base, const QJsonObject &patch)
{
    for (auto it = patch.constBegin(); it != patch.constEnd(); ++it) {
        if (it->isObject() && base.value(it.key()).isObject())
            base.insert(it.key(), deepMergeJson(base.value(it.key()).toObject(), it->toObject()));
        else
            base.insert(it.key(), *it);
    }
    return base;
}

void applyTextLayerPatch(drift::TextShadingLayer *layer, const QVariantMap &patch)
{
    const QString id = layer->id;
    if (auto parsed = drift::textShadingLayerFromJson(
            deepMergeJson(drift::textShadingLayerToJson(*layer), QJsonObject::fromVariantMap(patch)))) {
        *layer = std::move(*parsed);
        layer->id = id;
    }
}

bool applyLayerStackPatch(QList<drift::TextShadingLayer> &stack, const QVariantMap &m,
                          const drift::TextShadingLayer &fallback)
{
    bool edited = false;
    if (m.contains(QStringLiteral("layers"))) {
        QList<drift::TextShadingLayer> layers;
        for (const QVariant &v : m.value(QStringLiteral("layers")).toList()) {
            auto parsed = drift::textShadingLayerFromJson(QJsonObject::fromVariantMap(v.toMap()));
            if (!parsed)
                continue;
            drift::TextShadingLayer layer = std::move(*parsed);
            if (layer.id.isEmpty() || drift::findTextLayer(layers, layer.id))
                layer.id = drift::mintTextLayerId(layers);
            layers.append(layer);
        }
        if (layers.isEmpty())
            layers = {fallback};
        stack = layers;
        edited = true;
    }
    if (m.contains(QStringLiteral("layer"))) {
        const QVariantMap patch = m.value(QStringLiteral("layer")).toMap();
        drift::TextShadingLayer *layer = nullptr;
        if (patch.contains(QStringLiteral("id")))
            layer = drift::findTextLayer(stack, patch.value(QStringLiteral("id")).toString().toLower());
        else if (patch.contains(QStringLiteral("index"))) {
            const int index = patch.value(QStringLiteral("index")).toInt();
            if (index >= 0 && index < stack.size())
                layer = &stack[index];
        }
        if (layer) {
            QVariantMap fields = patch;
            fields.remove(QStringLiteral("id"));
            fields.remove(QStringLiteral("index"));
            applyTextLayerPatch(layer, fields);
            edited = true;
        }
    }
    return edited;
}

int naturalLayerIndex(const QList<drift::TextShadingLayer> &layers, drift::TextLayerKind kind)
{
    const auto rank = [](drift::TextLayerKind k) {
        switch (k) {
        case drift::TextLayerKind::Extrude:
            return 0;
        case drift::TextLayerKind::Shadow:
            return 1;
        case drift::TextLayerKind::Glow:
            return 2;
        case drift::TextLayerKind::Stroke:
            return 3;
        case drift::TextLayerKind::Fill:
            return 4;
        }
        return 4;
    };
    int index = 0;
    for (int i = 0; i < layers.size(); ++i) {
        if (rank(layers.at(i).kind) <= rank(kind))
            index = i + 1;
    }
    return index;
}

drift::TextHighlightView textHighlightToView(const drift::TextHighlight &h)
{
    drift::TextHighlightView view{h.enabled, h.color.name(QColor::HexArgb), h.padding, h.radius, h.tweenMs, {}};
    if (h.tweenMs > 0)
        view.ease = drift::textEaseSpecToJson(h.ease).toVariant();
    return view;
}

void applyTextHighlightPatch(drift::TextHighlight *highlight, const QVariantMap &m)
{
    if (m.contains(QStringLiteral("enabled")))
        highlight->enabled = m.value(QStringLiteral("enabled")).toBool();
    if (m.contains(QStringLiteral("color")))
        highlight->color = QColor(m.value(QStringLiteral("color")).toString());
    if (m.contains(QStringLiteral("padding")))
        highlight->padding = qMax(0.0, m.value(QStringLiteral("padding")).toDouble());
    if (m.contains(QStringLiteral("radius")))
        highlight->radius = qMax(0.0, m.value(QStringLiteral("radius")).toDouble());
    if (m.contains(QStringLiteral("tweenMs")))
        highlight->tweenMs = qBound(0, m.value(QStringLiteral("tweenMs")).toInt(), 2000);
    if (m.contains(QStringLiteral("ease")))
        if (auto ease = drift::textEaseSpecFromJson(QJsonValue::fromVariant(m.value(QStringLiteral("ease")))))
            highlight->ease = std::move(*ease);
}

drift::WordAccentView wordAccentToView(const drift::WordAccent &a)
{
    return {drift::wordAccentRuleToString(a.rule),
            a.n,
            a.phase,
            a.colorEnabled,
            a.color.name(QColor::HexArgb),
            a.sizeScale,
            a.outlineEnabled,
            a.outlineWidth,
            a.outlineColor.name(QColor::HexArgb),
            textHighlightToView(a.highlight)};
}

QList<drift::KeyValueEntry> wordRolesToEntries(const QMap<int, int> &roles)
{
    QList<drift::KeyValueEntry> entries;
    entries.reserve(roles.size());
    for (auto it = roles.constBegin(); it != roles.constEnd(); ++it)
        entries.append({QString::number(it.key()), it.value()});
    return entries;
}

drift::WordRoleView wordRoleToView(const drift::WordRoleStyle &r)
{
    drift::WordRoleView view;
    view.colorEnabled = r.colorEnabled;
    view.color = r.color.name(QColor::HexArgb);
    view.scale = r.scale;
    view.weight = r.weight;
    view.italic = r.italic;
    view.fontFamily = r.fontFamily;
    view.strokeEnabled = r.strokeEnabled;
    view.strokeColor = r.strokeColor.name(QColor::HexArgb);
    view.strokeWidth = r.strokeWidth;
    view.highlight = textHighlightToView(r.highlight);
    view.underline = {r.underline.enabled, r.underline.color.name(QColor::HexArgb), r.underline.width,
                      r.underline.offset, r.underline.sweep};
    view.emphasisAnimation = r.emphasisAnimation;
    return view;
}

drift::CaptionLayoutView captionLayoutToView(const drift::CaptionLayout &l)
{
    return {drift::captionChunkingToString(l.chunking), l.wordsPerLine, l.linesPerPage, l.maxChars,
            l.pauseBreakMs, l.positionY, drift::textCaseToString(l.caseOverride), l.hidePunctuation,
            drift::captionEmojiToString(l.emoji), l.autoEmphasis};
}

drift::TextSolidView textSolidToView(const drift::TextSolid &s)
{
    return {s.enabled,
            s.depth,
            s.bevelSize,
            s.bevelSegments,
            drift::textBevelProfileToString(s.bevelProfile),
            s.sideColor.isValid() ? s.sideColor.name(QColor::HexArgb) : QString(),
            s.bevelColor.isValid() ? s.bevelColor.name(QColor::HexArgb) : QString(),
            s.metallic,
            s.roughness,
            s.lightYaw,
            s.lightPitch,
            s.lightIntensity,
            s.ambient};
}

drift::TextStyleView textStyleToView(const drift::TextStyle &s, drift::TimeUs timelineStart)
{
    drift::TextStyleView view;
    view.packId = s.packId;
    view.fontFamily = s.fontFamily;
    view.pixelSize = s.pixelSize;
    view.fontWeight = s.fontWeight;
    view.italic = s.italic;
    for (const drift::TextShadingLayer &layer : s.layers)
        view.layers.append(shadingLayerToView(layer));
    view.lookId = s.lookId;
    view.lookParams = paramsToEntries(s.lookParams);
    view.pathBend = s.pathBend;
    view.align = drift::textAlignToString(s.align);
    view.valign = drift::textVAlignToString(s.valign);
    view.wordWrap = s.wordWrap;
    view.scroll = drift::textScrollToString(s.scroll);
    view.scrollEnterOffscreen = s.scrollEnterOffscreen;
    view.scrollExitOffscreen = s.scrollExitOffscreen;
    view.lineHeight = s.lineHeight;
    view.letterSpacing = s.letterSpacing;
    view.textCase = drift::textCaseToString(s.textCase);
    view.boxEnabled = s.boxEnabled;
    view.boxColor = s.boxColor.name(QColor::HexArgb);
    view.boxPadding = s.boxPadding;
    const QMarginsF padding = s.boxPaddingInsets();
    view.boxPaddingLeft = padding.left();
    view.boxPaddingTop = padding.top();
    view.boxPaddingRight = padding.right();
    view.boxPaddingBottom = padding.bottom();
    view.boxBorder = shadingLayerToView(s.boxBorder);
    view.boxRadius = s.boxRadius;
    view.boxFrame = s.boxFrame;
    view.wordHighlight = textHighlightToView(s.wordHighlight);
    view.underlineEnabled = s.underlineEnabled;
    view.underlineColor = s.underlineColor.name(QColor::HexArgb);
    view.underlineWidth = s.underlineWidth;
    view.underlineOffset = s.underlineOffset;
    view.strikethroughEnabled = s.strikethroughEnabled;
    view.accent = wordAccentToView(s.accent);
    view.animation = textAnimationSetToView(s.animation);
    for (const drift::WordRoleStyle &role : s.roles)
        view.roles.append(wordRoleToView(role));
    view.caption = captionLayoutToView(s.caption);
    view.solid3d = textSolidToView(s.solid3d);
    for (auto it = s.keyframes.constBegin(); it != s.keyframes.constEnd(); ++it) {
        if (!it->isEmpty())
            view.keyframes.append({it.key(), keyframeListToPoints(it.value(), timelineStart)});
    }

    // Read-only mirrors of the flat v6 look, kept one release for the inspector rows and agents
    // that still read them.
    view.color = s.primaryColor().name(QColor::HexArgb);
    const drift::TextShadingLayer *fill = drift::firstTextLayerOfKind(s.layers, drift::TextLayerKind::Fill, true);
    if (!fill)
        fill = drift::firstTextLayerOfKind(s.layers, drift::TextLayerKind::Fill, false);
    view.fillKind = QStringLiteral("solid");
    QColor secondary(255, 120, 0);
    if (fill && fill->paint.kind == drift::TextPaintKind::Gradient) {
        view.fillKind = fill->paint.gradient.kind == drift::TextGradientKind::Radial ? QStringLiteral("radialGradient")
                                                                                    : QStringLiteral("linearGradient");
        if (!fill->paint.gradient.stops.isEmpty())
            secondary = fill->paint.gradient.stops.last().color;
        view.gradientAngle = fill->paint.gradient.angle;
    }
    view.colorSecondary = secondary.name(QColor::HexArgb);
    const drift::TextShadingLayer *stroke = drift::firstTextLayerOfKind(s.layers, drift::TextLayerKind::Stroke, false);
    view.outlineEnabled = stroke && stroke->enabled;
    view.outlineWidth = stroke ? stroke->width : 2.0;
    view.outlineColor = (stroke ? stroke->paint.color : QColor(Qt::black)).name(QColor::HexArgb);
    const drift::TextShadingLayer *shadow = drift::firstTextLayerOfKind(s.layers, drift::TextLayerKind::Shadow, false);
    view.shadowEnabled = shadow && shadow->enabled;
    view.shadowOffsetX = shadow ? shadow->offsetX : 0.0;
    view.shadowOffsetY = shadow ? shadow->offsetY : 4.0;
    view.shadowBlur = shadow ? shadow->blur : 8.0;
    view.shadowOpacity = shadow ? shadow->opacity : 0.6;
    view.shadowColor = (shadow ? shadow->paint.color : QColor(Qt::black)).name(QColor::HexArgb);
    const drift::TextShadingLayer *glow = drift::firstTextLayerOfKind(s.layers, drift::TextLayerKind::Glow, false);
    view.glowEnabled = glow && glow->enabled;
    view.glowColor = (glow ? glow->paint.color : QColor(Qt::white)).name(QColor::HexArgb);
    view.glowRadius = glow ? glow->blur : 18.0;
    view.glowOpacity = glow ? glow->opacity : 0.8;
    view.animIn = legacyTextAnimationToView(s.animation.in);
    view.animOut = legacyTextAnimationToView(s.animation.out);
    return view;
}

namespace {

QVariantMap trimmedHighlightVariant(const drift::TextHighlightView &highlight)
{
    QVariantMap m = drift::json::toVariant(highlight).toMap();
    if (highlight.tweenMs <= 0) {
        m.remove(QStringLiteral("tweenMs"));
        m.remove(QStringLiteral("ease"));
    }
    return m;
}

// The role as the project file's JSON writes it, which is also what the patch format reads.
QVariantMap wordRoleViewToVariant(const drift::WordRoleView &role)
{
    QVariantMap m = drift::json::toVariant(role).toMap();
    m.insert(QStringLiteral("highlight"), trimmedHighlightVariant(role.highlight));
    if (role.weight <= 0)
        m.remove(QStringLiteral("weight"));
    if (role.italic < 0)
        m.remove(QStringLiteral("italic"));
    else
        m.insert(QStringLiteral("italic"), role.italic == 1);
    if (role.fontFamily.isEmpty())
        m.remove(QStringLiteral("fontFamily"));
    if (!role.underline.enabled)
        m.remove(QStringLiteral("underline"));
    if (role.emphasisAnimation.isEmpty())
        m.remove(QStringLiteral("emphasisAnimation"));
    return m;
}

QVariantList wordRoleViewsToVariant(const QList<drift::WordRoleView> &roles)
{
    QVariantList out;
    out.reserve(roles.size());
    for (const drift::WordRoleView &role : roles)
        out.append(wordRoleViewToVariant(role));
    return out;
}

QVariantMap textSolidViewToVariant(const drift::TextSolidView &solid)
{
    QVariantMap m = drift::json::toVariant(solid).toMap();
    if (solid.sideColor.isEmpty())
        m.remove(QStringLiteral("sideColor"));
    if (solid.bevelColor.isEmpty())
        m.remove(QStringLiteral("bevelColor"));
    return m;
}

} // namespace

QVariantMap textStyleViewToVariant(const drift::TextStyleView &view)
{
    QVariantMap m = drift::json::toVariant(view).toMap();
    m.insert(QStringLiteral("roles"), wordRoleViewsToVariant(view.roles));
    m.insert(QStringLiteral("solid3d"), textSolidViewToVariant(view.solid3d));
    QVariantList layers;
    layers.reserve(view.layers.size());
    for (const drift::ShadingLayerView &layer : view.layers)
        layers.append(shadingLayerViewToVariant(layer));
    m.insert(QStringLiteral("layers"), layers);
    if (view.boxBorder == shadingLayerToView(drift::TextStyle::defaultBoxBorder()))
        m.remove(QStringLiteral("boxBorder"));
    else
        m.insert(QStringLiteral("boxBorder"), shadingLayerViewToVariant(view.boxBorder));
    if (qFuzzyCompare(view.boxPaddingLeft, view.boxPadding) && qFuzzyCompare(view.boxPaddingTop, view.boxPadding)
        && qFuzzyCompare(view.boxPaddingRight, view.boxPadding)
        && qFuzzyCompare(view.boxPaddingBottom, view.boxPadding)) {
        for (const char *key : {"boxPaddingLeft", "boxPaddingTop", "boxPaddingRight", "boxPaddingBottom"})
            m.remove(QLatin1String(key));
    }
    m.insert(QStringLiteral("lookParams"), entriesToMap(view.lookParams));
    m.insert(QStringLiteral("animation"), textAnimationSetViewToVariant(view.animation));
    // Only scrolling styles carry the keys, which keeps agent-facing clip rows small.
    if (view.scroll == drift::textScrollToString(drift::TextScroll::None)) {
        m.remove(QStringLiteral("scroll"));
        m.remove(QStringLiteral("scrollEnterOffscreen"));
        m.remove(QStringLiteral("scrollExitOffscreen"));
    }
    if (view.keyframes.isEmpty())
        m.remove(QStringLiteral("keyframes"));
    // The map builder wrote each of these only when the style had them.
    if (view.roles.isEmpty())
        m.remove(QStringLiteral("roles"));
    if (view.caption == captionLayoutToView({}))
        m.remove(QStringLiteral("caption"));
    if (view.solid3d == textSolidToView({}))
        m.remove(QStringLiteral("solid3d"));
    if (!view.boxFrame)
        m.remove(QStringLiteral("boxFrame"));
    // A highlight carries its tween only when it glides.
    const auto trimHighlight = [](QVariantMap highlight) {
        if (highlight.value(QStringLiteral("tweenMs")).toInt() <= 0) {
            highlight.remove(QStringLiteral("tweenMs"));
            highlight.remove(QStringLiteral("ease"));
        }
        return highlight;
    };
    m.insert(QStringLiteral("wordHighlight"), trimHighlight(m.value(QStringLiteral("wordHighlight")).toMap()));
    QVariantMap accent = m.value(QStringLiteral("accent")).toMap();
    accent.insert(QStringLiteral("highlight"), trimHighlight(accent.value(QStringLiteral("highlight")).toMap()));
    m.insert(QStringLiteral("accent"), accent);
    return m;
}

namespace {
// Keys of `after` whose value differs from `before`, recursing into maps for `depth` more levels.
QVariantMap diffVariantMaps(const QVariantMap &before, const QVariantMap &after, int depth)
{
    QVariantMap patch;
    for (auto it = after.constBegin(); it != after.constEnd(); ++it) {
        const QVariant old = before.value(it.key());
        if (before.contains(it.key()) && old == it.value())
            continue;
        if (depth > 0 && before.contains(it.key()) && old.metaType() == QMetaType::fromType<QVariantMap>()
            && it->metaType() == QMetaType::fromType<QVariantMap>())
            patch.insert(it.key(), diffVariantMaps(old.toMap(), it->toMap(), depth - 1));
        else
            patch.insert(it.key(), it.value());
    }
    return patch;
}

// textStyleViewToVariant leaves some keys out of a style that has none of them; an edit that
// removes the value must still send it.
QVariantMap textStyleVariantWithRemovableKeys(const drift::TextStyleView &view)
{
    QVariantMap m = textStyleViewToVariant(view);
    const QVariantMap full = drift::json::toVariant(view).toMap();
    for (const char *key : {"scroll", "scrollEnterOffscreen", "scrollExitOffscreen", "keyframes", "boxFrame",
                            "boxPaddingLeft", "boxPaddingTop", "boxPaddingRight", "boxPaddingBottom"}) {
        if (!m.contains(QLatin1String(key)))
            m.insert(QLatin1String(key), full.value(QLatin1String(key)));
    }
    m.insert(QStringLiteral("boxBorder"), shadingLayerViewToVariant(view.boxBorder));
    // The groups go whole, with the solid's two colours present even when empty: an empty one is
    // how an edit gives the colour back to the text colour.
    m.insert(QStringLiteral("roles"), wordRoleViewsToVariant(view.roles));
    m.insert(QStringLiteral("caption"), full.value(QStringLiteral("caption")));
    m.insert(QStringLiteral("solid3d"), full.value(QStringLiteral("solid3d")));
    return m;
}
} // namespace

QVariantMap textStyleViewPatch(const drift::TextStyleView &before, const drift::TextStyleView &after)
{
    const QVariantMap a = textStyleVariantWithRemovableKeys(before);
    const QVariantMap b = textStyleVariantWithRemovableKeys(after);
    QVariantMap patch;
    for (auto it = b.constBegin(); it != b.constEnd(); ++it) {
        const QVariant old = a.value(it.key());
        if (a.contains(it.key()) && old == it.value())
            continue;
        // The patch merges caption and solid3d one key deep and the other groups at every level.
        if (old.metaType() == QMetaType::fromType<QVariantMap>() && it->metaType() == QMetaType::fromType<QVariantMap>())
            patch.insert(it.key(), diffVariantMaps(old.toMap(), it->toMap(),
                                                   it.key() == QLatin1String("caption") || it.key() == QLatin1String("solid3d") ? 0 : 3));
        else
            patch.insert(it.key(), it.value());
    }
    return patch;
}

QVariantMap shadingLayerViewPatch(const drift::ShadingLayerView &before, const drift::ShadingLayerView &after)
{
    // The full gadget map, not shadingLayerViewToVariant: that drops keys by kind, and a dropped
    // key could not carry its edit back to the default.
    QVariantMap patch = diffVariantMaps(drift::json::toVariant(before).toMap(),
                                        drift::json::toVariant(after).toMap(), 3);
    patch.remove(QStringLiteral("id"));
    return patch;
}

QVariantMap textAnimationSlotViewPatch(const drift::TextAnimationSlotView &before,
                                       const drift::TextAnimationSlotView &after)
{
    return diffVariantMaps(textAnimationSlotViewToVariant(before), textAnimationSlotViewToVariant(after), 1);
}

QVariant vectorSlotValueToVariant(const drift::VectorSlotValue &v)
{
    switch (v.type) {
    case drift::VectorSlotValue::Type::Color:
        return v.color.name(QColor::HexArgb);
    case drift::VectorSlotValue::Type::Scalar:
        return v.scalar;
    case drift::VectorSlotValue::Type::Vec2:
        return QVariantList{v.vec2.x(), v.vec2.y()};
    case drift::VectorSlotValue::Type::Text:
        return v.text;
    case drift::VectorSlotValue::Type::Image:
        return v.image;
    }
    return {};
}

drift::PdfSourceView pdfSourceToView(const drift::PdfSource &s, drift::TimeUs timelineStart)
{
    drift::PdfSourceView view;
    view.path = s.path;
    view.pageCount = s.pageCount;
    view.firstPage = s.firstPage;
    view.lastPage = s.lastPage;
    view.layout = drift::pdfLayoutToString(s.layout);
    view.gridColumns = s.gridColumns;
    view.gap = s.gap;
    view.addonAvailable = drift::pdfium::available();
    view.scrollX = s.scrollX;
    view.scrollY = s.scrollY;
    view.zoom = s.zoom;
    for (auto it = s.keyframes.cbegin(); it != s.keyframes.cend(); ++it) {
        if (!it->isEmpty())
            view.keyframes.append({it.key(), keyframeListToPoints(it.value(), timelineStart)});
    }
    return view;
}

bool isSplatSourcePath(const QString &path)
{
    return QFileInfo(path).suffix().compare(QLatin1String("glb"), Qt::CaseInsensitive) != 0;
}

drift::Model3dSourceView model3dSourceToView(const drift::Model3dSource &m, drift::TimeUs timelineStart)
{
    drift::Model3dSourceView view;
    view.path = m.path;
    for (const drift::Model3dAnimationRef &a : m.animations)
        view.animations.append({a.name, drift::usToSeconds(a.durationUs)});
    view.animation = m.animation;
    view.loop = drift::vectorLoopToString(m.loop);
    view.offset = drift::usToSeconds(m.startOffsetUs);
    view.isSplat = isSplatSourcePath(m.path);
    drift::model3dScalar(m, QStringLiteral("ambient"), &view.ambient);
    drift::model3dScalar(m, QStringLiteral("modelScale"), &view.modelScale);
    drift::model3dScalar(m, QStringLiteral("modelScaleZ"), &view.modelScaleZ);
    for (int n = 0; n < drift::kModelLightCount; ++n) {
        const QString prefix = QStringLiteral("light%1_").arg(n + 1);
        drift::ModelLightView light;
        light.enabled = m.lights[size_t(n)].enabled;
        light.color = m.lights[size_t(n)].color.name();
        drift::model3dScalar(m, prefix + QLatin1String("x"), &light.x);
        drift::model3dScalar(m, prefix + QLatin1String("y"), &light.y);
        drift::model3dScalar(m, prefix + QLatin1String("z"), &light.z);
        drift::model3dScalar(m, prefix + QLatin1String("intensity"), &light.intensity);
        drift::model3dScalar(m, prefix + QLatin1String("radius"), &light.radius);
        drift::model3dScalar(m, prefix + QLatin1String("cone"), &light.cone);
        drift::model3dScalar(m, prefix + QLatin1String("aimX"), &light.aimX);
        drift::model3dScalar(m, prefix + QLatin1String("aimY"), &light.aimY);
        view.lights.append(light);
    }
    for (auto it = m.keyframes.cbegin(); it != m.keyframes.cend(); ++it) {
        if (!it->isEmpty())
            view.keyframes.append({it.key(), keyframeListToPoints(it.value(), timelineStart)});
    }
    view.warning = drift::modelAssetWarning(m.path);
    return view;
}

QList<QPair<QString, double>> legacyModel3dPoseWrites(const drift::Clip &clip, const QString &key,
                                                      double value, drift::TimeUs /*relative*/,
                                                      double projectHeight)
{
    if (clip.type != drift::ClipType::Model3d)
        return {};
    // Old rotations were about glTF's y-up, z-toward-the-viewer axes; the clip's are about the world's
    // y-down, z-away ones, a half turn about X from glTF's: X is shared, Y and Z turn the other way.
    if (key == QLatin1String("rotX"))
        return {{QStringLiteral("rotationX"), value}};
    if (key == QLatin1String("rotY"))
        return {{QStringLiteral("rotationY"), -value}};
    if (key == QLatin1String("rotZ"))
        return {{QStringLiteral("rotation"), -value}};
    if (key == QLatin1String("depth"))
        return {{QStringLiteral("perspective"), projectHeight / (2.0 * qBound(0.01, value, 1.0))}};
    if (key == QLatin1String("scale")) {
        const QSizeF face = drift::modelClipFaceSize(clip.model3d.aabbMin, clip.model3d.aabbMax,
                                                     qMax(0.01, value) * projectHeight);
        const double frameW = clip.frameW > 0.0 ? clip.frameW : face.width();
        const double frameH = clip.frameH > 0.0 ? clip.frameH : face.height();
        return {{QStringLiteral("scaleX"), face.width() / qMax(1.0, frameW)},
                {QStringLiteral("scaleY"), face.height() / qMax(1.0, frameH)}};
    }
    return {};
}

bool isLegacyModel3dPoseKey(const QString &key)
{
    return key == QLatin1String("scale") || key == QLatin1String("depth")
           || key == QLatin1String("rotX") || key == QLatin1String("rotY")
           || key == QLatin1String("rotZ");
}

drift::Mask maskFromView(const drift::MaskView &v)
{
    drift::Mask mask;
    mask.shape = drift::maskShapeFromString(v.shape);
    mask.x = v.x;
    mask.y = v.y;
    mask.w = v.w;
    mask.h = v.h;
    mask.rotation = v.rotation;
    mask.feather = v.feather;
    mask.roundness = v.roundness;
    mask.invert = v.invert;
    mask.lockAspect = v.lockAspect;
    mask.op = drift::maskOpFromString(v.op);
    mask.enabled = v.enabled;
    mask.name = v.name;
    mask.mediaPath = v.mediaPath;
    mask.mediaFgrPath = v.mediaFgrPath;
    mask.mediaSrcOffsetUs = drift::TimeUs(v.mediaSrcOffsetUs);
    mask.mediaFit = drift::maskMediaFitFromString(v.mediaFit);
    mask.mediaChannel = drift::maskMediaChannelFromString(v.mediaChannel);
    mask.sequenceId = v.sequenceId;
    mask.mediaLoop = v.mediaLoop;
    mask.mediaTimeBase = drift::maskMediaTimeBaseFromString(v.mediaTimeBase);
    mask.vertices = drift::MaskVertexView::toShapes(v.points);
    return mask;
}

TransitionView transitionToView(const drift::Project &project, const drift::Track &track, const drift::Transition &t)
{
    drift::TimeUs startUs = 0;
    drift::TimeUs endUs = 0;
    const bool hasWindow = drift::transitionWindow(track, t, startUs, endUs);
    const drift::Clip *fromClip = drift::clipById(track, t.fromClipId);
    const drift::Clip *toClip = drift::clipById(track, t.toClipId);
    const bool overlapping = fromClip && toClip && drift::clipsPhysicallyOverlap(*fromClip, *toClip);
    const drift::TimeUs durationUs = hasWindow ? (endUs - startUs) : t.durationUs;

    const TransitionPresetEntry *def = transitionDefForId(t.kindId);

    TransitionView view;
    // Whether each side has media past the cut: without it, that side dips instead of crossfading.
    if (fromClip && toClip && !overlapping && hasWindow) {
        view.handles.known = true;
        view.handles.handleOut = drift::clipHandleAfterUs(*fromClip, drift::sourceDurationForClip(project, *fromClip))
                                 >= endUs - fromClip->timelineEnd();
        view.handles.handleIn = drift::clipHandleBeforeUs(*toClip, drift::sourceDurationForClip(project, *toClip))
                                >= toClip->timelineStart - startUs;
    }

    // Current value per parameter, so the properties panel can build its sliders. Transition
    // params never animate, so the rows carry no keyframes.
    if (def) {
        const QMap<QString, QVariant> resolved = resolvedTransitionParameters(t, *def);
        for (const drift::EffectParamSpec &p : def->meta.parameters)
            view.params.append(paramSpecToRow(p, resolved, {}, QString(), 0));
    }

    view.id = t.id;
    view.fromClipId = t.fromClipId;
    view.toClipId = t.toClipId;
    view.kind = t.kindId;
    view.duration = drift::usToSeconds(durationUs);
    view.start = hasWindow ? drift::usToSeconds(startUs) : 0.0;
    view.end = hasWindow ? drift::usToSeconds(endUs) : 0.0;
    view.overlapping = overlapping;
    view.label = def ? def->meta.displayName : t.kindId;
    view.easingCurve = drift::fadeCurveToString(t.easingCurve);
    view.easingHandles = {t.easingShape.handle1().x(), t.easingShape.handle1().y(),
                          t.easingShape.handle2().x(), t.easingShape.handle2().y()};
    view.audioOnly = track.type == drift::TrackType::Audio;
    view.audioCurve = def && !def->audioCurve.isEmpty() ? def->audioCurve : QStringLiteral("crossfade");
    return view;
}

QVariant transitionViewToVariant(const TransitionView &view)
{
    QVariantMap map = drift::json::toVariant(view).toMap();
    QVariantList params;
    for (const EffectParamRow &row : view.params) {
        params.append(QVariantMap{
            {QStringLiteral("key"), row.key},
            {QStringLiteral("label"), row.label},
            {QStringLiteral("min"), row.min},
            {QStringLiteral("max"), row.max},
            {QStringLiteral("default"), row.defaultValue},
            {QStringLiteral("isBoolean"), row.isBoolean},
            {QStringLiteral("type"), row.type},
            {QStringLiteral("value"), row.value},
        });
    }
    map.insert(QStringLiteral("params"), params);
    QVariantMap handles;
    if (view.handles.known) {
        handles.insert(QStringLiteral("out"), view.handles.handleOut);
        handles.insert(QStringLiteral("in"), view.handles.handleIn);
    }
    map.insert(QStringLiteral("handles"), handles);
    return map;
}

bool isSyntheticTimelineClip(drift::ClipType type)
{
    return type == drift::ClipType::Text || type == drift::ClipType::Subtitle
           || type == drift::ClipType::Shape || type == drift::ClipType::Image
           || type == drift::ClipType::Vector || type == drift::ClipType::Model3d
           || type == drift::ClipType::Pdf || type == drift::ClipType::Procedural
           || type == drift::ClipType::Generator
           || type == drift::ClipType::Adjustment;
}

drift::TimeUs syntheticClipMaxDurationUs()
{
    return drift::secondsToUs(86400.0);
}

void syncSyntheticSourceRange(drift::Clip &clip)
{
    // A mask adjustment's srcIn is where its matte media starts playing, so a head-trim or split
    // moves it; everything else synthetic always starts at 0.
    const bool keepsSrcIn = clip.type == drift::ClipType::Adjustment
                            && clip.adjustmentKind == drift::AdjustmentKind::Mask;
    clip.srcIn = keepsSrcIn ? qMax<drift::TimeUs>(0, clip.srcIn) : 0;
    clip.srcOut = clip.srcIn + qMin(clip.sourceSpanUs(), syntheticClipMaxDurationUs());
}

bool parseIndexedProp(const QString &prop, QLatin1String prefix, int *effectIndex, QString *paramKey)
{
    if (!prop.startsWith(prefix))
        return false;
    const int start = int(prefix.size());
    const int dot = prop.indexOf(QLatin1Char('.'), start);
    if (dot < 0 || dot == start || dot + 1 >= prop.size())
        return false;
    bool ok = false;
    const int index = QStringView(prop).mid(start, dot - start).toInt(&ok);
    if (!ok || index < 0)
        return false;
    *effectIndex = index;
    *paramKey = prop.mid(dot + 1);
    return true;
}

bool parseEffectProp(const QString &prop, int *effectIndex, QString *paramKey)
{
    return parseIndexedProp(prop, QLatin1String("fx."), effectIndex, paramKey);
}

bool parseAudioEffectProp(const QString &prop, int *effectIndex, QString *paramKey)
{
    return parseIndexedProp(prop, QLatin1String("afx."), effectIndex, paramKey);
}

bool parseMaskProp(const QString &prop, QString *key)
{
    if (!prop.startsWith(QLatin1String("mask.")))
        return false;
    const QString suffix = prop.mid(5);
    if (!drift::maskKeyframeProperties().contains(suffix))
        return false;
    *key = suffix;
    return true;
}

bool parseTextProp(const drift::TextStyle &style, const QString &prop, QString *key)
{
    if (!prop.startsWith(QLatin1String("text.")))
        return false;
    const QString canonical = drift::textKeyframeCanonicalKey(prop.mid(5), style);
    if (canonical.isEmpty())
        return false;
    *key = canonical;
    return true;
}

bool parseShapeProp(const drift::Clip &clip, const QString &prop, QString *key)
{
    if (clip.type != drift::ClipType::Shape || !prop.startsWith(QLatin1String("shape.")))
        return false;
    const QString canonical = drift::shapeKeyframeCanonicalKey(prop.mid(6), clip.shapeStyle);
    if (canonical.isEmpty())
        return false;
    *key = canonical;
    return true;
}

bool parseVectorProp(const drift::Clip &clip, const QString &prop, QString *key)
{
    if (clip.type != drift::ClipType::Vector || !prop.startsWith(QLatin1String("vector.svg.")))
        return false;
    const QString candidate = prop.mid(7);
    double probe = 0.0;
    if (!drift::vectorSlotScalar(clip.vector, candidate, &probe))
        return false;
    *key = candidate;
    return true;
}

bool parseModel3dProp(const drift::Clip &clip, const QString &prop, QString *key)
{
    if (clip.type != drift::ClipType::Model3d || !prop.startsWith(QLatin1String("model3d.")))
        return false;
    const QString candidate = prop.mid(8);
    double probe = 0.0;
    if (!drift::model3dScalar(clip.model3d, candidate, &probe))
        return false;
    *key = candidate;
    return true;
}

bool parsePdfProp(const drift::Clip &clip, const QString &prop, QString *key)
{
    if (clip.type != drift::ClipType::Pdf || !prop.startsWith(QLatin1String("pdf.")))
        return false;
    const QString candidate = prop.mid(4);
    double probe = 0.0;
    if (!drift::pdfScalar(clip.pdf, candidate, &probe))
        return false;
    *key = candidate;
    return true;
}

QList<drift::EffectParamSpec> proceduralSpecsFor(const drift::Clip &clip)
{
    if (clip.type == drift::ClipType::Generator) {
        const drift::GeneratorKind *kind = drift::generatorKind(clip.procedural.packageId);
        return kind ? kind->parameters : QList<drift::EffectParamSpec>{};
    }
    return proceduralForId(clip.procedural.packageId).parameters;
}

bool parseProceduralProp(const drift::Clip &clip, const QString &prop, QString *key)
{
    if ((clip.type != drift::ClipType::Procedural && clip.type != drift::ClipType::Generator)
        || !prop.startsWith(QLatin1String("proc.")))
        return false;
    const QString candidate = prop.mid(5);
    for (const drift::EffectParamSpec &spec : proceduralSpecsFor(clip)) {
        if (spec.key == candidate) {
            if (spec.isText() || spec.isVec2() || spec.isRegion())
                return false;
            *key = candidate;
            return true;
        }
        if (!candidate.startsWith(spec.key + QLatin1Char('.')))
            continue;
        const QString channel = candidate.mid(spec.key.size() + 1);
        const bool valid = (spec.isColor() && QStringLiteral("rgb").contains(channel) && channel.size() == 1)
            || (spec.isColor() && spec.alpha && channel == QLatin1String("a"))
            || (spec.isVec2() && (channel == QLatin1String("x") || channel == QLatin1String("y")))
            || (spec.isRegion() && QStringList{QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("w"),
                                                QStringLiteral("h")}.contains(channel));
        if (!valid)
            return false;
        *key = candidate;
        return true;
    }
    return false;
}

void tiltNewSolidText(drift::Clip &clip, bool wasSolid)
{
    constexpr double kTiltY = -20.0;
    constexpr double kTiltX = 10.0;
    if (wasSolid || !clip.textStyle.solid3d.enabled || clip.layer3d)
        return;
    clip.layer3d = true;
    if (clip.rotationY.isEmpty())
        clip.rotationY.setKeyframe(0, kTiltY);
    if (clip.rotationX.isEmpty())
        clip.rotationX.setKeyframe(0, kTiltX);
}

void clearClipPose3d(drift::Clip &clip)
{
    clip.rotationX = {};
    clip.rotationY = {};
    clip.positionZ = {};
    clip.perspective = {};
    clip.anchorX = {};
    clip.anchorY = {};
    clip.anchorZ = {};
    clip.layer3d = false;
    // Depth sorting only means anything with a pose, so switching 3D off takes it with it.
    clip.depthOcclude = false;
}

drift::KeyframeTrack<double> *transformTrackForProp(drift::Clip &clip, const QString &prop)
{
    if (prop == QStringLiteral("opacity"))
        return &clip.opacity;
    if (prop == QStringLiteral("positionX"))
        return &clip.positionX;
    if (prop == QStringLiteral("positionY"))
        return &clip.positionY;
    if (prop == QStringLiteral("scaleX"))
        return &clip.scaleX;
    if (prop == QStringLiteral("scaleY"))
        return &clip.scaleY;
    if (prop == QStringLiteral("rotation"))
        return &clip.rotation;
    if (prop == QStringLiteral("rotationX"))
        return &clip.rotationX;
    if (prop == QStringLiteral("rotationY"))
        return &clip.rotationY;
    if (prop == QStringLiteral("z"))
        return &clip.positionZ;
    if (prop == QStringLiteral("perspective"))
        return &clip.perspective;
    if (prop == QStringLiteral("anchorX"))
        return &clip.anchorX;
    if (prop == QStringLiteral("anchorY"))
        return &clip.anchorY;
    if (prop == QStringLiteral("anchorZ"))
        return &clip.anchorZ;
    if (prop == QStringLiteral("volume"))
        return &clip.volume;
    return nullptr;
}

drift::KeyframeTrack<double> *keyframeTrackForProp(drift::Clip &clip, const QString &prop,
                                                   bool createIfMissing)
{
    QString maskKey;
    if (parseMaskProp(prop, &maskKey)) {
        if (createIfMissing)
            return &clip.mask.keyframes[maskKey];
        const auto it = clip.mask.keyframes.find(maskKey);
        return it == clip.mask.keyframes.end() ? nullptr : &it.value();
    }
    QString textKey;
    if (parseTextProp(clip.textStyle, prop, &textKey)) {
        if (createIfMissing)
            return &clip.textStyle.keyframes[textKey];
        const auto it = clip.textStyle.keyframes.find(textKey);
        return it == clip.textStyle.keyframes.end() ? nullptr : &it.value();
    }
    QString shapeKey;
    if (parseShapeProp(clip, prop, &shapeKey)) {
        if (createIfMissing)
            return &clip.shapeStyle.keyframes[shapeKey];
        const auto it = clip.shapeStyle.keyframes.find(shapeKey);
        return it == clip.shapeStyle.keyframes.end() ? nullptr : &it.value();
    }
    QString vectorKey;
    if (parseVectorProp(clip, prop, &vectorKey)) {
        if (createIfMissing)
            return &clip.vector.keyframes[vectorKey];
        const auto it = clip.vector.keyframes.find(vectorKey);
        return it == clip.vector.keyframes.end() ? nullptr : &it.value();
    }
    QString modelKey;
    if (parseModel3dProp(clip, prop, &modelKey)) {
        if (createIfMissing)
            return &clip.model3d.keyframes[modelKey];
        const auto it = clip.model3d.keyframes.find(modelKey);
        return it == clip.model3d.keyframes.end() ? nullptr : &it.value();
    }
    QString procKey;
    if (parseProceduralProp(clip, prop, &procKey)) {
        if (createIfMissing)
            return &clip.procedural.paramKeyframes[procKey];
        const auto it = clip.procedural.paramKeyframes.find(procKey);
        return it == clip.procedural.paramKeyframes.end() ? nullptr : &it.value();
    }
    QString pdfKey;
    if (parsePdfProp(clip, prop, &pdfKey)) {
        if (createIfMissing)
            return &clip.pdf.keyframes[pdfKey];
        const auto it = clip.pdf.keyframes.find(pdfKey);
        return it == clip.pdf.keyframes.end() ? nullptr : &it.value();
    }

    int effectIndex = -1;
    QString paramKey;
    // Audio params are all scalars (floats and switches), so any declared one can carry a track.
    if (parseAudioEffectProp(prop, &effectIndex, &paramKey)) {
        if (effectIndex >= clip.audioEffects.size())
            return nullptr;
        drift::Effect &effect = clip.audioEffects[effectIndex];
        if (createIfMissing)
            return &effect.paramKeyframes[paramKey];
        const auto it = effect.paramKeyframes.find(paramKey);
        return it == effect.paramKeyframes.end() ? nullptr : &it.value();
    }
    if (!parseEffectProp(prop, &effectIndex, &paramKey))
        return transformTrackForProp(clip, prop);

    if (effectIndex >= clip.effects.size())
        return nullptr;

    drift::Effect &effect = clip.effects[effectIndex];

    // File and clip params are not animatable, and a colour or vec2 only through its channel
    // tracks ("<key>.r", "<key>.x"): the track type is double all the way down.
    if (const EffectPresetEntry *def = effectDefForId(effect.catalogId)) {
        for (const drift::EffectParamSpec &spec : def->meta.parameters) {
            if (spec.key == paramKey && spec.isText())
                return nullptr;
        }
    }

    if (createIfMissing)
        return &effect.paramKeyframes[paramKey];
    const auto it = effect.paramKeyframes.find(paramKey);
    return it == effect.paramKeyframes.end() ? nullptr : &it.value();
}

const drift::KeyframeTrack<double> *keyframeTrackForProp(const drift::Clip &clip, const QString &prop)
{
    return keyframeTrackForProp(const_cast<drift::Clip &>(clip), prop, /*createIfMissing=*/false);
}

bool writeMaskScalar(drift::Mask &mask, const QString &key, double value)
{
    if (key == QStringLiteral("x"))
        mask.x = value;
    else if (key == QStringLiteral("y"))
        mask.y = value;
    else if (key == QStringLiteral("w"))
        mask.w = value;
    else if (key == QStringLiteral("h"))
        mask.h = value;
    else if (key == QStringLiteral("rotation"))
        mask.rotation = value;
    else if (key == QStringLiteral("feather"))
        mask.feather = value;
    else if (key == QStringLiteral("roundness"))
        mask.roundness = value;
    else
        return false;
    return true;
}

namespace {
// "<colour>.r/.g/.b/.a" is a keyframe track only; the static value is the hex under the colour's
// own key, so a channel write updates that hex instead of adding a "<colour>.r" entry.
void storeParamValue(QMap<QString, QVariant> &parameters, const QString &key, double value)
{
    const bool colorChannel = key.size() > 2 && key.at(key.size() - 2) == QLatin1Char('.')
                              && QStringLiteral("rgba").contains(key.back());
    const QString base = colorChannel ? key.chopped(2) : QString();
    const QString hex = colorChannel ? parameters.value(base).toString() : QString();
    if (!colorChannel || !hex.startsWith(QLatin1Char('#'))) {
        parameters.insert(key, value);
        return;
    }
    QColor color(hex.left(7));
    const int v = qBound(0, int(std::lround(value * 255.0)), 255);
    const QChar channel = key.back();
    if (channel == QLatin1Char('r'))
        color.setRed(v);
    else if (channel == QLatin1Char('g'))
        color.setGreen(v);
    else if (channel == QLatin1Char('b'))
        color.setBlue(v);
    QString stored = color.name(QColor::HexRgb);
    if (channel == QLatin1Char('a'))
        stored += QStringLiteral("%1").arg(v, 2, 16, QLatin1Char('0'));
    else if (hex.size() == 9)
        stored += hex.right(2);
    parameters.insert(base, stored);
}
} // namespace

bool writeClipPropValue(drift::Clip &clip, const QString &prop, drift::TimeUs relative, double value,
                        bool autoKey, bool force)
{
    // A mask scalar mirrors an effect param: the static member holds the last value so clearing
    // the track leaves the mask where the user put it, rather than snapping to the struct default.
    QString maskKey;
    if (parseMaskProp(prop, &maskKey)) {
        const auto existing = clip.mask.keyframes.constFind(maskKey);
        const bool keyed = existing != clip.mask.keyframes.constEnd() && !existing->isEmpty();
        if (!keyed && !force && !autoKey)
            return writeMaskScalar(clip.mask, maskKey, value);
        if (!writeKeyframeValue(clip.mask.keyframes[maskKey], relative, value, autoKey, force))
            return false;
        writeMaskScalar(clip.mask, maskKey, value);
        return true;
    }

    // Same again for a text scalar: the style member is the static home.
    QString textKey;
    if (parseTextProp(clip.textStyle, prop, &textKey)) {
        const auto existing = clip.textStyle.keyframes.constFind(textKey);
        const bool keyed = existing != clip.textStyle.keyframes.constEnd() && !existing->isEmpty();
        if (!keyed && !force && !autoKey)
            return drift::setTextStyleScalar(clip.textStyle, textKey, value);
        if (!writeKeyframeValue(clip.textStyle.keyframes[textKey], relative, value, autoKey, force))
            return false;
        drift::setTextStyleScalar(clip.textStyle, textKey, value);
        return true;
    }

    QString shapeKey;
    if (parseShapeProp(clip, prop, &shapeKey)) {
        const auto existing = clip.shapeStyle.keyframes.constFind(shapeKey);
        const bool keyed = existing != clip.shapeStyle.keyframes.constEnd() && !existing->isEmpty();
        if (!keyed && !force && !autoKey)
            return drift::setShapeStyleScalar(clip.shapeStyle, shapeKey, value);
        if (!writeKeyframeValue(clip.shapeStyle.keyframes[shapeKey], relative, value, autoKey, force))
            return false;
        drift::setShapeStyleScalar(clip.shapeStyle, shapeKey, value);
        return true;
    }
    QString vectorKey;
    if (parseVectorProp(clip, prop, &vectorKey)) {
        const auto existing = clip.vector.keyframes.constFind(vectorKey);
        const bool keyed = existing != clip.vector.keyframes.constEnd() && !existing->isEmpty();
        if (!keyed && !force && !autoKey)
            return drift::setVectorSlotScalar(clip.vector, vectorKey, value);
        if (!writeKeyframeValue(clip.vector.keyframes[vectorKey], relative, value, autoKey, force))
            return false;
        drift::setVectorSlotScalar(clip.vector, vectorKey, value);
        return true;
    }
    QString modelKey;
    if (parseModel3dProp(clip, prop, &modelKey)) {
        const auto existing = clip.model3d.keyframes.constFind(modelKey);
        const bool keyed = existing != clip.model3d.keyframes.constEnd() && !existing->isEmpty();
        if (!keyed && !force && !autoKey)
            return drift::setModel3dScalar(clip.model3d, modelKey, value);
        if (!writeKeyframeValue(clip.model3d.keyframes[modelKey], relative, value, autoKey, force))
            return false;
        drift::setModel3dScalar(clip.model3d, modelKey, value);
        return true;
    }
    QString procKey;
    if (parseProceduralProp(clip, prop, &procKey)) {
        const auto store = [&] { storeParamValue(clip.procedural.parameters, procKey, value); };
        const auto existing = clip.procedural.paramKeyframes.constFind(procKey);
        const bool keyed = existing != clip.procedural.paramKeyframes.constEnd() && !existing->isEmpty();
        if (!keyed && !force && !autoKey) {
            store();
            return true;
        }
        if (!writeKeyframeValue(clip.procedural.paramKeyframes[procKey], relative, value, autoKey, force))
            return false;
        store();
        return true;
    }
    QString pdfKey;
    if (parsePdfProp(clip, prop, &pdfKey)) {
        const auto existing = clip.pdf.keyframes.constFind(pdfKey);
        const bool keyed = existing != clip.pdf.keyframes.constEnd() && !existing->isEmpty();
        if (!keyed && !force && !autoKey)
            return drift::setPdfScalar(clip.pdf, pdfKey, value);
        if (!writeKeyframeValue(clip.pdf.keyframes[pdfKey], relative, value, autoKey, force))
            return false;
        drift::setPdfScalar(clip.pdf, pdfKey, value);
        return true;
    }

    int effectIndex = -1;
    QString paramKey;
    if (parseAudioEffectProp(prop, &effectIndex, &paramKey)) {
        if (effectIndex >= clip.audioEffects.size())
            return false;
        drift::Effect &effect = clip.audioEffects[effectIndex];
        const auto existing = effect.paramKeyframes.constFind(paramKey);
        const bool keyed = existing != effect.paramKeyframes.constEnd() && !existing->isEmpty();
        if ((keyed || force || autoKey)
            && !writeKeyframeValue(effect.paramKeyframes[paramKey], relative, value, autoKey, force))
            return false;
        effect.parameters.insert(paramKey, value);
        return true;
    }
    if (!parseEffectProp(prop, &effectIndex, &paramKey)) {
        drift::KeyframeTrack<double> *kt = transformTrackForProp(clip, prop);
        if (!kt || !writeKeyframeValue(*kt, relative, value, autoKey, force))
            return false;
        // A 3D value written to a flat clip would do nothing, so writing one makes it a 3D layer.
        if (kt == &clip.rotationX || kt == &clip.rotationY || kt == &clip.positionZ
            || kt == &clip.perspective || kt == &clip.anchorZ) {
            clip.layer3d = true;
        }
        return true;
    }

    if (effectIndex >= clip.effects.size())
        return false;

    drift::Effect &effect = clip.effects[effectIndex];
    const auto existing = effect.paramKeyframes.constFind(paramKey);
    const bool keyed = existing != effect.paramKeyframes.constEnd() && !existing->isEmpty();
    if (!keyed && !force && !autoKey) {
        storeParamValue(effect.parameters, paramKey, value);
        return true;
    }
    if (!writeKeyframeValue(effect.paramKeyframes[paramKey], relative, value, autoKey, force))
        return false;
    storeParamValue(effect.parameters, paramKey, value);
    return true;
}

QList<drift::KeyframePointView> keyframeListToPoints(const drift::KeyframeTrack<double> &track, drift::TimeUs timelineStart)
{
    QList<drift::KeyframePointView> out;
    for (auto it = track.keyframes().constBegin(); it != track.keyframes().constEnd(); ++it) {
        const drift::Keyframe<double> &key = it.value();
        // Handle dx reaches QML in seconds, matching `seconds`, so the curve editor can work
        // in one unit throughout instead of converting on every drag.
        drift::KeyframePointView point;
        point.seconds = drift::usToSeconds(timelineStart + it.key());
        point.value = key.value;
        point.inDx = drift::usToSeconds(static_cast<drift::TimeUs>(key.inDx));
        point.inDy = key.inDy;
        point.outDx = drift::usToSeconds(static_cast<drift::TimeUs>(key.outDx));
        point.outDy = key.outDy;
        point.corner = key.corner;
        point.hold = key.hold;
        point.easing = drift::interpolationToString(track.easingAt(it.key()));
        point.custom = track.hasCustomTangents(it.key());
        point.fn = drift::easingFnToString(key.fn);
        point.fnAmp = key.fnAmplitude;
        point.fnPeriod = key.fnPeriod;
        out.append(point);
    }
    return out;
}

drift::KeyframeTrackView keyframeTrackToView(const drift::KeyframeTrack<double> &track, drift::TimeUs timelineStart)
{
    return {keyframeListToPoints(track, timelineStart)};
}

void fitClipLayoutToCanvas(drift::Clip &clip, int mediaW, int mediaH, int canvasW, int canvasH)
{
    canvasW = qMax(1, canvasW);
    canvasH = qMax(1, canvasH);
    clearClipLayout(clip);
    if (mediaW <= 0 || mediaH <= 0)
        return;
    const double scale = qMin(static_cast<double>(canvasW) / mediaW, static_cast<double>(canvasH) / mediaH);
    clip.frameW = mediaW * scale;
    clip.frameH = mediaH * scale;
}

void placeModelClipLayout(drift::Clip &clip, int canvasH)
{
    const QSizeF face =
        drift::modelClipFaceSize(clip.model3d.aabbMin, clip.model3d.aabbMax, 0.5 * canvasH);
    clearClipLayout(clip);
    clip.frameW = face.width();
    clip.frameH = face.height();
    clip.layer3d = true;
}

void probeModel3dSource(drift::Model3dSource &source)
{
    source.animations.clear();
    source.aabbMin = {};
    source.aabbMax = {};
    if (isSplatSourcePath(source.path)) {
        source.animation = 0;
        if (const auto splat = drift::model3d::loadSplatSceneCached(source.path)) {
            source.aabbMin = (*splat)->fitMin;
            source.aabbMax = (*splat)->fitMax;
        }
        return;
    }
    const auto asset = drift::loadModelAssetCached(source.path);
    if (!asset)
        return;
    for (const drift::ModelAnimationInfo &info : asset->animations)
        source.animations.append({info.name, info.durationUs});
    drift::modelClipBounds(*asset, &source.aabbMin, &source.aabbMax);
    source.animation = qBound(0, source.animation, qMax(0, source.animations.size() - 1));
}

bool assetHasTrim(const drift::AssetView &asset)
{
    return asset.trimInSeconds > 0.0 || asset.trimOutSeconds >= 0.0;
}

drift::TimeUs trimmedClipDurationUs(const drift::AssetView &asset, drift::TimeUs fullDurationUs)
{
    if (!assetHasTrim(asset))
        return fullDurationUs;
    const drift::TimeUs trimIn = qBound<drift::TimeUs>(
        0, drift::secondsToUs(asset.trimInSeconds), fullDurationUs);
    const double trimOutSeconds = asset.trimOutSeconds;
    const drift::TimeUs trimOut =
        trimOutSeconds < 0.0
            ? fullDurationUs
            : qBound<drift::TimeUs>(trimIn + 1, drift::secondsToUs(trimOutSeconds), fullDurationUs);
    return trimOut - trimIn;
}

void applyAssetLayout(drift::Clip &clip, const drift::AssetView &asset, int canvasW, int canvasH)
{
    int mediaW = asset.width;
    int mediaH = asset.height;
    // "effectiveRotation" folds in any bin-preview override over the probed rotationDegrees
    // (AssetLibrary::assetAt). The clip carries the bin's correction as its own from here on, so
    // its orientation stays put even if the bin asset's override changes later.
    const int rotation = asset.effectiveRotation;
    if (rotation == 90 || rotation == 270)
        std::swap(mediaW, mediaH);
    if (clip.type == drift::ClipType::Video || clip.type == drift::ClipType::Image) {
        clip.sourceFrame = asset.sourceFrame;
        if (mediaW > 0 && mediaH > 0) {
            mediaW = qMax(1, qRound(mediaW * clip.sourceFrame.width()));
            mediaH = qMax(1, qRound(mediaH * clip.sourceFrame.height()));
        }
    }
    if (clip.type == drift::ClipType::Model3d)
        placeModelClipLayout(clip, canvasH);
    else
        fitClipLayoutToCanvas(clip, mediaW, mediaH, canvasW, canvasH);
    clip.rotationCorrection = asset.rotationCorrection;

    // A bin-preview trim is non-destructive (AssetLibrary::setAssetTrim never touches the file),
    // so a freshly placed clip has to start at that saved range itself rather than the caller's
    // default full-source srcIn/srcOut — the same idea as the rotation bake-in just above.
    if (assetHasTrim(asset)) {
        const drift::TimeUs durationUs = drift::secondsToUs(asset.durationSeconds);
        const drift::TimeUs trimIn = qBound<drift::TimeUs>(0, drift::secondsToUs(asset.trimInSeconds), durationUs);
        clip.timelineDuration = trimmedClipDurationUs(asset, durationUs);
        clip.srcIn = trimIn;
        clip.srcOut = trimIn + clip.timelineDuration;
    }
}

void applyDefaultVisualLayout(drift::Clip &clip, int canvasW, int canvasH, double shapeAspect)
{
    canvasW = qMax(1, canvasW);
    canvasH = qMax(1, canvasH);
    if (clip.type == drift::ClipType::Shape) {
        const double aspect = shapeAspect > 0.01 ? shapeAspect : 1.6;
        double h = canvasH * 0.30;
        double w = h * aspect;
        if (w > canvasW * 0.6) {
            w = canvasW * 0.6;
            h = w / aspect;
        }
        setClipFrameBox(clip, (canvasW - w) / 2.0, (canvasH - h) / 2.0, w, h);
        return;
    }
    if (clip.type == drift::ClipType::Text) {
        clip.textLayoutMode = drift::TextLayoutMode::AutoHeight;
        clip.textPaddingInsideBounds = true;
        setClipFrameBox(clip, 0, canvasH * 0.35, canvasW, canvasH * 0.30);
        return;
    }
    if (clip.type == drift::ClipType::Subtitle) {
        setClipFrameBox(clip, 0, canvasH * 0.78, canvasW, canvasH * 0.18);
        return;
    }
    // Stickers / generic images without metadata: a modest box on the canvas centre.
    const double side = qMin(canvasW, canvasH) * 0.25;
    setClipFrameBox(clip, (canvasW - side) / 2.0, (canvasH - side) / 2.0, side, side);
}

bool assetHasAudioStreams(const drift::Project &project, AssetLibrary *library, const QString &assetId)
{
    const drift::MediaAsset *asset = project.asset(assetId);
    if (!asset)
        return false;

    if (asset->hasAudioKnown)
        return asset->hasAudio;
    if (asset->channels > 0 || asset->sampleRate > 0)
        return true;
    if (library)
        library->ensureAudioPresence(assetId);
    return false;
}

QList<StreamInfo> cachedAudioStreams(const QString &path)
{
    if (path.isEmpty())
        return {};

    struct Entry {
        qint64 size = -1;
        qint64 mtimeMs = -1;
        QList<StreamInfo> streams;
    };
    static QHash<QString, Entry> cache;
    static QMutex mutex;
    // A project references a bounded set of media, but one-shot probes of files that never land
    // on a timeline would otherwise accumulate for the life of the process.
    constexpr int kMaxEntries = 256;

    const QFileInfo info(path);
    const qint64 size = info.size();
    const qint64 mtimeMs = info.lastModified().toMSecsSinceEpoch();

    {
        QMutexLocker locker(&mutex);
        const auto it = cache.constFind(path);
        if (it != cache.constEnd() && it->size == size && it->mtimeMs == mtimeMs)
            return it->streams;
    }

    const QList<StreamInfo> streams = MediaProbe::audioStreams(path);

    QMutexLocker locker(&mutex);
    if (cache.size() >= kMaxEntries)
        cache.clear();
    cache.insert(path, Entry{size, mtimeMs, streams});
    return streams;
}

bool clipHasEmbeddedAudio(const drift::Project &project, AssetLibrary *library, const drift::Clip &clip)
{
    // A composite plays its nested mix, which is there to separate even while it is silent.
    if (clip.type == drift::ClipType::Composite)
        return !clip.suppressEmbeddedAudio;
    if (clip.type != drift::ClipType::Video || clip.suppressEmbeddedAudio || clip.path.isEmpty())
        return false;
    if (!clip.assetId.isEmpty())
        return assetHasAudioStreams(project, library, clip.assetId);
    return !cachedAudioStreams(clip.path).isEmpty();
}

drift::Clip makeAudioCompanionFromVideo(const drift::Clip &videoClip, const QString &linkId,
                                        int audioStreamIndex, const QString &customName)
{
    drift::Clip audio;
    audio.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    audio.linkId = linkId;
    audio.sourceVideoClipId = videoClip.id;
    audio.assetId = videoClip.assetId;
    audio.type = drift::ClipType::Audio;
    audio.audioStreamIndex = audioStreamIndex;
    audio.name = customName.isEmpty() ? videoClip.name : customName;
    audio.path = videoClip.path;
    audio.sequenceId = videoClip.sequenceId;
    audio.timelineStart = videoClip.timelineStart;
    audio.timelineDuration = videoClip.timelineDuration;
    audio.srcIn = videoClip.srcIn;
    audio.srcOut = videoClip.srcOut;
    audio.speed = videoClip.speed;
    audio.preservePitch = videoClip.preservePitch;
    // Mirror the whole retiming, not just the scalar: a curve supersedes `speed` outright, so a
    // companion without it plays the ramped source at a constant rate and drifts against the
    // picture until the next edit runs it through syncLinkedTiming.
    audio.speedCurve = videoClip.speedCurve;
    audio.reverse = videoClip.reverse;
    audio.fadeInUs = videoClip.fadeInUs;
    audio.fadeOutUs = videoClip.fadeOutUs;
    audio.fadeInCurve = videoClip.fadeInCurve;
    audio.fadeInShape = videoClip.fadeInShape;
    audio.fadeOutCurve = videoClip.fadeOutCurve;
    audio.fadeOutShape = videoClip.fadeOutShape;
    audio.volume = videoClip.volume;
    audio.pan = videoClip.pan;
    return audio;
}

void migrateAudioEffectsToCompanion(drift::Project &project, const QString &videoClipId,
                                    const QString &audioClipId)
{
    int videoTrack = -1;
    int videoClipIdx = -1;
    if (!findClipById(project, videoClipId, &videoTrack, &videoClipIdx))
        return;

    QList<drift::Clip> moved;
    for (const int laneIndex : drift::adjustmentLaneIndexes(project, videoTrack)) {
        drift::Track &lane = project.tracks()[laneIndex];
        for (int c = lane.clips.size() - 1; c >= 0; --c) {
            const drift::Clip &adjustment = lane.clips.at(c);
            if (adjustment.adjustmentKind == drift::AdjustmentKind::AudioEffects
                && adjustment.linkedClipId == videoClipId) {
                moved.prepend(lane.clips.takeAt(c));
            }
        }
    }
    if (moved.isEmpty())
        return;

    for (drift::Clip &adjustment : moved)
        adjustment.linkedClipId = audioClipId;

    // One at a time, re-resolving the audio track each round: ensureAdjustmentLane mints ids and
    // may insert a lane, and it is also what puts two overlapping adjustments on separate lanes
    // instead of stacking them into one.
    for (const drift::Clip &adjustment : moved) {
        int audioTrack = -1;
        int audioClipIdx = -1;
        if (!findClipById(project, audioClipId, &audioTrack, &audioClipIdx))
            return;
        const int laneIndex =
            drift::ensureAdjustmentLane(project, audioTrack, drift::AdjustmentKind::AudioEffects,
                                        adjustment.timelineStart, adjustment.timelineDuration);
        if (laneIndex < 0)
            return;
        project.tracks()[laneIndex].clips.append(adjustment);
    }
}

int videoTrackOrdinal(const drift::Project &project, int trackIndex)
{
    if (trackIndex < 0 || trackIndex >= project.tracks().size())
        return -1;
    if (project.tracks().at(trackIndex).type != drift::TrackType::Video)
        return -1;

    int ordinal = 0;
    for (int t = 0; t < trackIndex; ++t) {
        if (project.tracks().at(t).type == drift::TrackType::Video)
            ++ordinal;
    }
    return ordinal;
}

int ownerVideoOrdinalForAudioTrack(const drift::Project &project, int audioTrackIndex)
{
    if (audioTrackIndex < 0 || audioTrackIndex >= project.tracks().size())
        return -1;

    const drift::Track &audioTrack = project.tracks().at(audioTrackIndex);
    if (audioTrack.type != drift::TrackType::Audio)
        return -1;

    for (const drift::Clip &audioClip : audioTrack.clips) {
        if (audioClip.sourceVideoClipId.isEmpty() && audioClip.linkId.isEmpty())
            continue;

        for (int t = 0; t < project.tracks().size(); ++t) {
            const drift::Track &videoTrack = project.tracks().at(t);
            if (videoTrack.type != drift::TrackType::Video)
                continue;

            for (const drift::Clip &videoClip : videoTrack.clips) {
                if ((!audioClip.sourceVideoClipId.isEmpty()
                     && videoClip.id == audioClip.sourceVideoClipId)
                    || (!audioClip.linkId.isEmpty() && !videoClip.linkId.isEmpty()
                        && videoClip.linkId == audioClip.linkId)) {
                    return videoTrackOrdinal(project, t);
                }
            }
        }
    }

    // Ordinary/imported audio tracks do not have a linked video owner.
    return -1;
}

int audioTrackInsertIndexForVideoTrack(const drift::Project &project,
                                       int sourceVideoTrackIndex)
{
    const int sourceOrdinal =
        videoTrackOrdinal(project, sourceVideoTrackIndex);

    if (sourceOrdinal < 0)
        return project.tracks().size();

    int lastVideoTrack = -1;
    int firstAudioTrack = -1;
    int lastAudioTrack = -1;

    for (int t = 0; t < project.tracks().size(); ++t) {
        const drift::TrackType type = project.tracks().at(t).type;

        if (type == drift::TrackType::Video)
            lastVideoTrack = t;

        if (type != drift::TrackType::Audio)
            continue;

        if (firstAudioTrack < 0)
            firstAudioTrack = t;

        lastAudioTrack = t;

        const int ownerOrdinal =
            ownerVideoOrdinalForAudioTrack(project, t);

        // An unrelated audio track marks the end of the linked-companion block.
        if (ownerOrdinal < 0)
            return t;

        // Insert before the first companion belonging to a lower video track.
        if (ownerOrdinal > sourceOrdinal)
            return t;
    }

    // No audio tracks yet: begin the audio group immediately below all videos.
    if (firstAudioTrack < 0)
        return qBound(0, lastVideoTrack + 1, project.tracks().size());

    // All existing companion tracks belong to videos above this one.
    return lastAudioTrack + 1;
}

bool detachEmbeddedAudioFromVideo(drift::Project &project,
                                  AssetLibrary *library,
                                  int videoTrackIndex,
                                  int videoClipIndex)
{
    if (videoTrackIndex < 0
        || videoTrackIndex >= project.tracks().size())
        return false;

    if (videoClipIndex < 0
        || videoClipIndex >= project.tracks().at(videoTrackIndex).clips.size())
        return false;

    drift::Clip &videoClip =
        project.tracks()[videoTrackIndex].clips[videoClipIndex];

    if (!clipHasEmbeddedAudio(project, library, videoClip))
        return false;

    const QString linkId =
        videoClip.linkId.isEmpty()
            ? QUuid::createUuid().toString(QUuid::WithoutBraces)
            : videoClip.linkId;

    videoClip.linkId = linkId;
    videoClip.suppressEmbeddedAudio = true;

    // Build the companion before inserting into project.tracks(); QList insertion
    // may relocate Track objects and invalidate references into that container.
    const drift::Clip audioClip =
        makeAudioCompanionFromVideo(
            videoClip,
            linkId,
            videoClip.audioStreamIndex);
    const QString videoClipId = videoClip.id;

    const int insertAt =
        audioTrackInsertIndexForVideoTrack(
            project,
            videoTrackIndex);

    drift::Track audioTrack;
    audioTrack.type = drift::TrackType::Audio;
    audioTrack.clips.append(audioClip);

    project.tracks().insert(insertAt, audioTrack);

    migrateAudioEffectsToCompanion(project, videoClipId, audioClip.id);

    return true;
}

QList<QPair<int, int>> selectionWithLinkedPartners(const drift::Project &project, int trackIndex, int clipIndex)
{
    QList<QPair<int, int>> pairs;
    if (trackIndex < 0 || trackIndex >= project.tracks().size())
        return pairs;
    const drift::Track &track = project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return pairs;

    pairs.append(qMakePair(trackIndex, clipIndex));
    for (const drift::ClipRef &ref : drift::linkedPartners(project, track.clips.at(clipIndex))) {
        const QPair<int, int> linked(ref.trackIndex, ref.clipIndex);
        if (!pairs.contains(linked))
            pairs.append(linked);
    }
    return pairs;
}

bool declaresParam(const QList<drift::EffectParamSpec> &parameters, const QString &key)
{
    for (const drift::EffectParamSpec &param : parameters) {
        if (param.key == key)
            return true;
        // A vec2 is stored as "<key>.x" / "<key>.y", so each axis is writable on its own.
        if (param.isVec2() && (key == param.key + QLatin1String(".x") || key == param.key + QLatin1String(".y")))
            return true;
        if (param.isRegion()) {
            for (const char *axis : {".x", ".y", ".w", ".h"}) {
                if (key == param.key + QLatin1String(axis))
                    return true;
            }
        }
    }
    return false;
}

bool declaresParam(const drift::EffectPresetMeta &meta, const QString &key)
{
    return declaresParam(meta.parameters, key);
}

int clipIndexById(const drift::Track &track, const QString &id)
{
    for (int i = 0; i < track.clips.size(); ++i) {
        if (track.clips.at(i).id == id)
            return i;
    }
    return -1;
}

QString newClipId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

void applyShapeStylePatch(drift::ShapeStyle &s, const QVariantMap &m)
{
    applyLayerStackPatch(s.layers, m, drift::solidFillLayer(QColor(0, 180, 255), QStringLiteral("fill")));

    const auto fillLayer = [&]() -> drift::TextShadingLayer * {
        if (drift::TextShadingLayer *fill = drift::firstTextLayerOfKind(s.layers, drift::TextLayerKind::Fill, false))
            return fill;
        s.layers.prepend(drift::solidFillLayer(s.primaryColor(), QStringLiteral("fill")));
        return &s.layers.first();
    };
    const auto strokeLayer = [&]() -> drift::TextShadingLayer * {
        if (drift::TextShadingLayer *stroke = drift::firstTextLayerOfKind(s.layers, drift::TextLayerKind::Stroke, false))
            return stroke;
        s.setStroke(0.0);
        return drift::firstTextLayerOfKind(s.layers, drift::TextLayerKind::Stroke, false);
    };

    if (m.contains(QStringLiteral("fill"))) {
        drift::TextShadingLayer *fill = fillLayer();
        const QColor color(m.value(QStringLiteral("fill")).toString());
        fill->paint.color = color;
        if (!fill->paint.gradient.stops.isEmpty())
            fill->paint.gradient.stops.first().color = color;
    }
    if (m.contains(QStringLiteral("fillSecondary"))) {
        drift::TextShadingLayer *fill = fillLayer();
        const QColor color(m.value(QStringLiteral("fillSecondary")).toString());
        if (fill->paint.gradient.stops.size() < 2)
            fill->paint.gradient.stops = {{0.0, fill->paint.color}, {1.0, color}};
        else
            fill->paint.gradient.stops.last().color = color;
    }
    if (m.contains(QStringLiteral("gradientAngle")))
        fillLayer()->paint.gradient.angle = m.value(QStringLiteral("gradientAngle")).toDouble();
    if (m.contains(QStringLiteral("fillKind"))) {
        drift::TextShadingLayer *fill = fillLayer();
        const QString kind = m.value(QStringLiteral("fillKind")).toString();
        fill->enabled = kind != QLatin1String("none");
        if (kind == QLatin1String("solid")) {
            fill->paint.kind = drift::TextPaintKind::Solid;
        } else if (kind == QLatin1String("linear") || kind == QLatin1String("radial")) {
            fill->paint.kind = drift::TextPaintKind::Gradient;
            fill->paint.gradient.kind = kind == QLatin1String("radial") ? drift::TextGradientKind::Radial
                                                                        : drift::TextGradientKind::Linear;
        }
    }
    if (m.contains(QStringLiteral("stroke")))
        strokeLayer()->paint.color = QColor(m.value(QStringLiteral("stroke")).toString());
    if (m.contains(QStringLiteral("strokeWidth"))) {
        drift::TextShadingLayer *stroke = strokeLayer();
        stroke->width = qBound(0.0, m.value(QStringLiteral("strokeWidth")).toDouble(), 200.0);
        stroke->enabled = stroke->width > 0.0;
    }
    if (m.contains(QStringLiteral("strokeStyle"))) {
        drift::TextShadingLayer *stroke = strokeLayer();
        const QString style = m.value(QStringLiteral("strokeStyle")).toString();
        stroke->enabled = style != QLatin1String("none") && stroke->width > 0.0;
        if (style != QLatin1String("none"))
            stroke->dash = drift::strokeDashFromString(style);
    }

    if (m.contains(QStringLiteral("cornerRadius")))
        s.cornerRadius = qBound(0.0, m.value(QStringLiteral("cornerRadius")).toDouble(), 2000.0);
    if (m.contains(QStringLiteral("points")))
        s.points = qBound(3, m.value(QStringLiteral("points")).toInt(), 60);
    if (m.contains(QStringLiteral("innerRatio")))
        s.innerRatio = qBound(0.05, m.value(QStringLiteral("innerRatio")).toDouble(), 0.95);
    if (m.contains(QStringLiteral("headSize")))
        s.headSize = qBound(0.05, m.value(QStringLiteral("headSize")).toDouble(), 0.9);
    if (m.contains(QStringLiteral("thickness")))
        s.thickness = qBound(0.05, m.value(QStringLiteral("thickness")).toDouble(), 1.0);
    if (m.contains(QStringLiteral("tailX")))
        s.tailX = qBound(0.08, m.value(QStringLiteral("tailX")).toDouble(), 0.92);
    if (m.contains(QStringLiteral("tailSize")))
        s.tailSize = qBound(0.05, m.value(QStringLiteral("tailSize")).toDouble(), 0.5);
    if (m.contains(QStringLiteral("sweep")))
        s.sweep = qBound(1.0, m.value(QStringLiteral("sweep")).toDouble(), 359.0);
    // A path replaces the outline, so the keys that animated the old one go.
    if (m.contains(QStringLiteral("path"))) {
        QVector<drift::ShapeContour> contours;
        if (drift::contoursFromSvgPath(m.value(QStringLiteral("path")).toString(), &contours, nullptr)) {
            s.kind = drift::ShapeKind::Path;
            s.contours = contours;
            s.pathKeys.clear();
        }
    } else if (m.contains(QStringLiteral("contours"))) {
        s.contours = shapeContoursFromVariant(m.value(QStringLiteral("contours")).toList());
        s.pathKeys.clear();
    }
    if (m.contains(QStringLiteral("fillRule")))
        s.fillRule = m.value(QStringLiteral("fillRule")).toString() == QLatin1String("evenodd") ? Qt::OddEvenFill
                                                                                              : Qt::WindingFill;
}

QVector<drift::ShapeContour> shapeContoursFromVariant(const QVariantList &list)
{
    QVector<drift::ShapeContour> out;
    for (const QVariant &entry : list) {
        const QVariantMap map = entry.toMap();
        drift::ShapeContour contour;
        contour.closed = map.value(QStringLiteral("closed"), true).toBool();
        for (const QVariant &vertex : map.value(QStringLiteral("vertices")).toList()) {
            const QVariantMap v = vertex.toMap();
            const auto num = [&v](const char *key) { return v.value(QLatin1String(key)).toDouble(); };
            // The overlay's JS still edits `smooth`; a mode it did not touch is kept only while the two agree.
            const bool smooth = v.value(QStringLiteral("smooth")).toBool();
            drift::TangentMode mode = smooth ? drift::TangentMode::Mirrored : drift::TangentMode::Corner;
            if (v.contains(QStringLiteral("mode"))) {
                const drift::TangentMode given = drift::tangentModeFromString(v.value(QStringLiteral("mode")).toString());
                if (drift::tangentModeIsSmooth(given) == smooth)
                    mode = given;
            }
            contour.vertices.append({QPointF(num("x"), num("y")), QPointF(num("inX"), num("inY")),
                                     QPointF(num("outX"), num("outY")), mode});
        }
        if (!contour.vertices.isEmpty())
            out.append(contour);
    }
    return out;
}

drift::Mask clipMatte(const drift::Project &project, int trackIndex, int clipIndex)
{
    for (const drift::ClipRef &ref : drift::linkedMaskAdjustments(project, trackIndex, clipIndex)) {
        const drift::Mask &mask = project.tracks().at(ref.trackIndex).clips.at(ref.clipIndex).mask;
        if (mask.isMedia())
            return mask;
    }
    return {};
}

bool clipHasMatte(const drift::Project &project, int trackIndex, int clipIndex)
{
    return clipMatte(project, trackIndex, clipIndex).isMedia();
}
} // namespace drift::appcontroller_detail
