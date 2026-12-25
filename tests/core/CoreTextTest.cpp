#include <QtTest>

#include "core/animation/Keyframe.h"
#include "core/project/Project.h"
#include "core/project/SubtitleCue.h"
#include "core/project/Transcript.h"
#include "core/edit/commands/ProjectCommands.h"
#include "core/text/animation/LottieTextImport.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/text/animation/TextAnimator.h"
#include "core/text/TextLook.h"
#include "core/text/TextShading.h"
#include "core/effects/EffectStackStore.h"
#include "core/text/TextPresetStore.h"
#include "core/project/sources/Model3dSource.h"
#include "core/project/sources/VectorSource.h"
#include "core/edit/CutOps.h"
#include "CoreTest.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointF>
#include <QSet>
#include <QStandardPaths>
#include <cmath>

void CoreTest::textStyleAndBlendModeSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-textstyle");
    clip.type = drift::ClipType::Text;
    clip.name = QStringLiteral("Title");
    clip.textContent = QStringLiteral("Hello");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.blendMode = drift::BlendMode::Multiply;
    clip.textStyle.fontFamily = QStringLiteral("Courier New");
    clip.textStyle.pixelSize = 88;
    clip.textStyle.fontWeight = 300;
    clip.textStyle.italic = true;
    clip.textStyle.align = drift::TextAlign::Right;
    clip.textStyle.valign = drift::TextVAlign::Bottom;
    clip.textStyle.wordWrap = false;
    clip.textStyle.lineHeight = 1.6;
    clip.textStyle.letterSpacing = 3.5;
    clip.textStyle.layers = {drift::shadowLayer(QColor(0, 128, 255), -3.0, 7.0, 11.0, 0.42),
                             drift::glowLayer(QColor(0, 255, 128), 21.0, 0.55),
                             drift::strokeLayer(2.5, QColor(255, 0, 0)),
                             drift::solidFillLayer(QColor(10, 20, 30, 200))};
    clip.textStyle.boxEnabled = true;
    clip.textStyle.boxColor = QColor(0, 0, 0, 100);
    clip.textStyle.boxPadding = 12.0;
    clip.textStyle.boxRadius = 5.0;
    clip.textStyle.packId = QStringLiteral("hormozi");
    clip.textStyle.wordHighlight = {true, QColor(12, 34, 56), 9.0, 3.0, 0, {}};
    clip.textStyle.underlineEnabled = true;
    clip.textStyle.underlineColor = QColor(200, 100, 50);
    clip.textStyle.underlineWidth = 7.5;
    clip.textStyle.underlineOffset = 2.5;
    clip.textStyle.accent.rule = drift::WordAccentRule::EveryNth;
    clip.textStyle.accent.n = 3;
    clip.textStyle.accent.phase = 1;
    clip.textStyle.accent.colorEnabled = true;
    clip.textStyle.accent.color = QColor(9, 8, 7);
    clip.textStyle.accent.sizeScale = 1.4;
    clip.textStyle.accent.outlineEnabled = true;
    clip.textStyle.accent.outlineWidth = 4.5;
    clip.textStyle.accent.outlineColor = QColor(1, 2, 3);
    clip.textStyle.accent.highlight = {true, QColor(60, 70, 80), 11.0, 6.0, 0, {}};
    clip.textStyle.animation.in = drift::legacyTextAnimationSlot(
        QStringLiteral("pop"), drift::secondsToUs(0.3), QStringLiteral("back"), QStringLiteral("block"), 60000, QStringLiteral("forward"));
    clip.textStyle.animation.out = drift::legacyTextAnimationSlot(
        QStringLiteral("slideDown"), drift::secondsToUs(0.25), QStringLiteral("easeInOut"), QStringLiteral("block"), 60000, QStringLiteral("forward"));
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    const drift::TextStyle &s = loadedClip.textStyle;
    QCOMPARE(loadedClip.blendMode, drift::BlendMode::Multiply);
    QCOMPARE(s.fontFamily, QStringLiteral("Courier New"));
    QCOMPARE(s.pixelSize, 88);
    QCOMPARE(s.fontWeight, 300);
    QCOMPARE(s.italic, true);
    QCOMPARE(s.primaryColor(), QColor(10, 20, 30, 200));
    QCOMPARE(s.align, drift::TextAlign::Right);
    QCOMPARE(s.valign, drift::TextVAlign::Bottom);
    QCOMPARE(s.wordWrap, false);
    QCOMPARE(s.lineHeight, 1.6);
    QCOMPARE(s.letterSpacing, 3.5);
    QCOMPARE(s.layers.size(), 4);
    QCOMPARE(s.layers[0].kind, drift::TextLayerKind::Shadow);
    QVERIFY(s.layers[0].enabled);
    QCOMPARE(s.layers[0].offsetX, -3.0);
    QCOMPARE(s.layers[0].offsetY, 7.0);
    QCOMPARE(s.layers[0].blur, 11.0);
    QCOMPARE(s.layers[0].opacity, 0.42);
    QCOMPARE(s.layers[0].paint.color, QColor(0, 128, 255));
    QCOMPARE(s.layers[1].kind, drift::TextLayerKind::Glow);
    QCOMPARE(s.layers[1].paint.color, QColor(0, 255, 128));
    QCOMPARE(s.layers[1].blur, 21.0);
    QCOMPARE(s.layers[1].opacity, 0.55);
    QCOMPARE(s.layers[2].kind, drift::TextLayerKind::Stroke);
    QCOMPARE(s.layers[2].width, 2.5);
    QCOMPARE(s.layers[2].paint.color, QColor(255, 0, 0));
    QCOMPARE(drift::textStrokeWidth(s, false), 2.5);
    QCOMPARE(s.layers[3].id, QStringLiteral("fill"));
    QCOMPARE(s.boxEnabled, true);
    QCOMPARE(s.boxColor, QColor(0, 0, 0, 100));
    QCOMPARE(s.boxPadding, 12.0);
    QCOMPARE(s.boxRadius, 5.0);
    QCOMPARE(s.packId, QStringLiteral("hormozi"));
    QCOMPARE(s.wordHighlight.enabled, true);
    QCOMPARE(s.wordHighlight.color, QColor(12, 34, 56));
    QCOMPARE(s.wordHighlight.padding, 9.0);
    QCOMPARE(s.wordHighlight.radius, 3.0);
    QCOMPARE(s.underlineEnabled, true);
    QCOMPARE(s.underlineColor, QColor(200, 100, 50));
    QCOMPARE(s.underlineWidth, 7.5);
    QCOMPARE(s.underlineOffset, 2.5);
    QCOMPARE(s.accent.rule, drift::WordAccentRule::EveryNth);
    QCOMPARE(s.accent.n, 3);
    QCOMPARE(s.accent.phase, 1);
    QCOMPARE(s.accent.colorEnabled, true);
    QCOMPARE(s.accent.color, QColor(9, 8, 7));
    QCOMPARE(s.accent.sizeScale, 1.4);
    QCOMPARE(s.accent.outlineEnabled, true);
    QCOMPARE(s.accent.outlineWidth, 4.5);
    QCOMPARE(s.accent.outlineColor, QColor(1, 2, 3));
    QCOMPARE(s.accent.highlight.enabled, true);
    QCOMPARE(s.accent.highlight.color, QColor(60, 70, 80));
    QCOMPARE(s.accent.highlight.padding, 11.0);
    QCOMPARE(s.accent.highlight.radius, 6.0);
    QCOMPARE(s.animation.in.presetId, QStringLiteral("pop"));
    QCOMPARE(s.animation.in.params.value(QStringLiteral("duration")).scalar, 0.3);
    QCOMPARE(s.animation.in.params.value(QStringLiteral("ease")).text, QStringLiteral("back"));
    QCOMPARE(s.animation.out.presetId, QStringLiteral("slide-down"));
    QCOMPARE(s.animation.out.params.value(QStringLiteral("duration")).scalar, 0.25);
    QCOMPARE(s.animation.out.params.value(QStringLiteral("ease")).text, QStringLiteral("easeInOut"));
}

void CoreTest::legacyBoldMigratesToFontWeight()
{
    // Projects written before the weight ladder carried a bold flag instead.
    const auto weightForLegacy = [](const QJsonObject &textStyle) {
        QJsonObject clip{
            {QStringLiteral("id"), QStringLiteral("c1")},
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("textContent"), QStringLiteral("Hi")},
            {QStringLiteral("timelineStart"), 0},
            {QStringLiteral("timelineDuration"), 1000000},
            {QStringLiteral("textStyle"), textStyle},
        };
        QJsonObject track{
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("clips"), QJsonArray{clip}},
        };
        QJsonObject project{
            {QStringLiteral("version"), 2},
            {QStringLiteral("width"), 1920},
            {QStringLiteral("height"), 1080},
            {QStringLiteral("fps"), 30},
            {QStringLiteral("tracks"), QJsonArray{track}},
        };
        const drift::Project loaded = drift::Project::fromJson(project).value();
        return loaded.tracks().at(0).clips.at(0).textStyle.fontWeight;
    };

    QCOMPARE(weightForLegacy({{QStringLiteral("bold"), true}}), 700);
    QCOMPARE(weightForLegacy({{QStringLiteral("bold"), false}}), 400);
    // A style object with neither key keeps the struct default.
    QCOMPARE(weightForLegacy({{QStringLiteral("pixelSize"), 40}}), 700);
    // A new-format style wins over any stale bold flag.
    QCOMPARE(weightForLegacy({{QStringLiteral("bold"), false}, {QStringLiteral("fontWeight"), 900}}), 900);

    // Pre-outlineEnabled projects treated any positive width as on.
    {
        QJsonObject clip{
            {QStringLiteral("id"), QStringLiteral("c1")},
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("textContent"), QStringLiteral("Hi")},
            {QStringLiteral("timelineStart"), 0},
            {QStringLiteral("timelineDuration"), 1000000},
            {QStringLiteral("textStyle"), QJsonObject{{QStringLiteral("outlineWidth"), 3.0}}},
        };
        QJsonObject track{
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("clips"), QJsonArray{clip}},
        };
        QJsonObject project{
            {QStringLiteral("version"), 2},
            {QStringLiteral("width"), 1920},
            {QStringLiteral("height"), 1080},
            {QStringLiteral("fps"), 30},
            {QStringLiteral("tracks"), QJsonArray{track}},
        };
        const auto loadedParsed = drift::Project::fromJson(project);
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(drift::textStrokeWidth(loaded.tracks().at(0).clips.at(0).textStyle, false), 3.0);
    }
}

void CoreTest::textStyleCatalogLoadsEveryFile()
{
    const QStringList files = QDir(QStringLiteral(":/text-styles")).entryList({QStringLiteral("*.json")});
    QVERIFY(files.size() >= 35);
    const QList<drift::TextPreset> presets = drift::textPresets();
    QCOMPARE(presets.size(), files.size());
    for (const char *id : {"plain", "title", "hormozi", "karaoke-pop", "word-background", "editorial"})
        QVERIFY2(drift::textPresetForId(QLatin1String(id)).has_value(), id);
    for (const drift::TextPreset &preset : presets) {
        QVERIFY(files.contains(preset.id + QStringLiteral(".json")));
        const std::optional<drift::TextPreset> again = drift::textPresetFromJson(drift::textPresetToJson(preset));
        QVERIFY(again.has_value());
        QCOMPARE(drift::textStyleToJson(again->style), drift::textStyleToJson(preset.style));
        QVERIFY(preset.category == "text" || preset.category == "caption" || preset.category == "both");
    }
    for (int i = 1; i < presets.size(); ++i)
        QVERIFY(presets.at(i - 1).order <= presets.at(i).order);
    QVERIFY(drift::textPresetIsCaption(*drift::textPresetForId(QStringLiteral("hormozi"))));
    QVERIFY(!drift::textPresetIsCaption(*drift::textPresetForId(QStringLiteral("neon"))));
}

void CoreTest::textPresetEffectsRoundTrip()
{
    const QJsonObject json{
        {QStringLiteral("id"), QStringLiteral("fx-pack")},
        {QStringLiteral("style"), drift::textStyleToJson(drift::TextStyle{})},
        {QStringLiteral("effects"),
         QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("text.rgb_split")},
                                {QStringLiteral("params"), QJsonObject{{QStringLiteral("amount"), 7.5}}}},
                    QJsonObject{{QStringLiteral("params"), QJsonObject{}}}}}, // no id: dropped
    };
    const std::optional<drift::TextPreset> preset = drift::textPresetFromJson(json);
    QVERIFY(preset.has_value());
    QCOMPARE(preset->effects.size(), 1);
    QCOMPARE(preset->effects.first().id, QStringLiteral("text.rgb_split"));
    QCOMPARE(preset->effects.first().params.value(QStringLiteral("amount")).toDouble(), 7.5);

    const std::optional<drift::TextPreset> again = drift::textPresetFromJson(drift::textPresetToJson(*preset));
    QVERIFY(again.has_value());
    QCOMPARE(again->effects.size(), 1);
    QCOMPARE(again->effects.first().id, preset->effects.first().id);
    QCOMPARE(again->effects.first().params, preset->effects.first().params);

    // A pack without effects writes no key, so existing packs round-trip byte for byte.
    drift::TextPreset plain = *preset;
    plain.effects.clear();
    QVERIFY(!drift::textPresetToJson(plain).contains(QStringLiteral("effects")));

    drift::Effect effect;
    effect.catalogId = QStringLiteral("text.rgb_split");
    effect.fromStyle = true;
    const QList<drift::Effect> back = drift::effectsFromJson(drift::effectsToJson({effect})).value();
    QCOMPARE(back.size(), 1);
    QVERIFY(back.first().fromStyle);
    QVERIFY(!drift::effectsFromJson(drift::effectsToJson({drift::Effect{}})).value().first().fromStyle);

    for (const char *id : {"glitch", "glitch-caption"}) {
        const std::optional<drift::TextPreset> glitch = drift::textPresetForId(QLatin1String(id));
        QVERIFY2(glitch.has_value(), id);
        QCOMPARE(glitch->effects.size(), 1);
        QCOMPARE(glitch->effects.first().id, QStringLiteral("text.rgb_split"));
    }
}

void CoreTest::longShadowAndGlowPropRoundTrip()
{
    drift::TextShadingLayer layer = drift::solidFillLayer(QColor(10, 20, 30), QStringLiteral("shadow"));
    layer.kind = drift::TextLayerKind::Extrude;
    const QJsonObject plain = drift::textShadingLayerToJson(layer);
    QVERIFY(!plain.contains(QStringLiteral("extrudeMode")));
    QVERIFY(!plain.contains(QStringLiteral("extrudeFade")));
    QVERIFY(!plain.contains(QStringLiteral("extrudeColorEnd")));

    QList<drift::TextShadingLayer> stacked{layer};
    layer.extrudeLong = true;
    layer.extrudeFade = 0.6;
    layer.extrudeColorEnd = QColor(255, 0, 0, 0);
    layer.width = 180.0;
    const QJsonObject json = drift::textShadingLayerToJson(layer);
    QCOMPARE(json.value(QStringLiteral("extrudeMode")).toString(), QStringLiteral("long"));
    const drift::TextShadingLayer back = drift::textShadingLayerFromJson(json).value();
    QVERIFY(back.extrudeLong);
    QCOMPARE(back.extrudeFade, 0.6);
    QCOMPARE(back.extrudeColorEnd, QColor(255, 0, 0, 0));
    QCOMPARE(drift::textShadingLayerToJson(back), json);
    const quint64 longHash = drift::textLayersHash({layer});
    QVERIFY(longHash != drift::textLayersHash(stacked));
    layer.extrudeFade = 0.3;
    QVERIFY(longHash != drift::textLayersHash({layer}));
    layer.extrudeFade = 0.6;
    layer.extrudeColorEnd = QColor(0, 255, 0, 0);
    QVERIFY(longHash != drift::textLayersHash({layer}));

    drift::TextAnimationSet set;
    drift::TextAnimator flick;
    flick.props.glow = 40.0;
    flick.props.hasGlow = true;
    set.loop.animators = {flick};
    const quint64 before = drift::textAnimationSetHash(set);
    const drift::TextAnimationSet round = drift::textAnimationSetFromJson(drift::textAnimationSetToJson(set)).value();
    QVERIFY(round.loop.animators.at(0).props.hasGlow);
    QCOMPARE(round.loop.animators.at(0).props.glow.value, 40.0);
    QCOMPARE(drift::textAnimationSetHash(round), before);
    set.loop.animators[0].props.glow = 80.0;
    QVERIFY(drift::textAnimationSetHash(set) != before);
}

void CoreTest::textPresetsAreWellFormed()
{
    const QList<drift::TextPreset> presets = drift::textPresets();
    QVERIFY(!presets.isEmpty());

    QSet<QString> ids;
    for (const drift::TextPreset &preset : presets) {
        QVERIFY(!preset.id.isEmpty());
        QVERIFY(!preset.label.isEmpty());
        QVERIFY(!preset.sampleText.isEmpty());
        QVERIFY(!ids.contains(preset.id));
        ids.insert(preset.id);
        QVERIFY(preset.style.pixelSize > 0);
        QVERIFY(!preset.style.fontFamily.isEmpty());
        QVERIFY(preset.style.fontWeight >= 100 && preset.style.fontWeight <= 900);
        QCOMPARE(drift::textStyleForPresetId(preset.id)->fontFamily, preset.style.fontFamily);
        QCOMPARE(drift::textPresetForId(preset.id)->label, preset.label);

        // A pack's accent has to be usable: a stride that advances, a size that renders, and an
        // override that actually changes something when a rule picks words out.
        const drift::WordAccent &accent = preset.style.accent;
        QVERIFY(accent.n >= 1);
        QVERIFY(accent.phase >= 0);
        QVERIFY(accent.sizeScale > 0.0);
        if (accent.rule != drift::WordAccentRule::None) {
            QVERIFY(accent.colorEnabled || accent.outlineEnabled || accent.highlight.enabled
                    || !qFuzzyCompare(accent.sizeScale, 1.0)
                    || drift::textRoleStyle(preset.style, drift::kRoleActive).underline.enabled);
        }
        if (accent.colorEnabled)
            QVERIFY(accent.color.isValid());
        if (accent.highlight.enabled)
            QVERIFY(accent.highlight.color.isValid());

        // The layer stack: unique ids, gradients with something to blend, effects the renderer knows.
        QSet<QString> layerIds;
        bool paintedFill = false;
        for (const drift::TextShadingLayer &layer : preset.style.layers) {
            QVERIFY2(!layerIds.contains(layer.id), qPrintable(preset.id + QLatin1Char(' ') + layer.id));
            layerIds.insert(layer.id);
            if (layer.paint.kind == drift::TextPaintKind::Gradient)
                QVERIFY2(layer.paint.gradient.stops.size() >= 2, qPrintable(preset.id));
            if (layer.paint.kind == drift::TextPaintKind::Effect)
                QVERIFY2(drift::textShaderEffectSpec(layer.paint.effect.id), qPrintable(preset.id));
            paintedFill = paintedFill || layer.paint.kind != drift::TextPaintKind::Solid;
        }

        // Every slot names a catalogue preset that offers that slot, and none of them recolours
        // the fill (an animator fillColor would flatten a gradient or effect to a solid).
        const drift::TextAnimationSet &anim = preset.style.animation;
        // Plain and Bold are deliberately static; everything else animates both ways.
        QVERIFY2(anim.in.isActive() == anim.out.isActive(), qPrintable(preset.id));
        const auto check = [&](const drift::TextAnimationSlot &slot, drift::TextAnimSlotKind kind) {
            if (!slot.isActive())
                return;
            const std::optional<drift::TextAnimationPreset> ap =
                drift::TextAnimationPresetCatalog::instance().presetForId(slot.presetId);
            QVERIFY2(ap && ap->supportsSlot(kind), qPrintable(preset.id + QLatin1Char(' ') + slot.presetId));
            const drift::ResolvedPresetSlot resolved = drift::resolvePresetSlot(*ap, slot.params, kind);
            QVERIFY2(resolved.valid, qPrintable(preset.id + QLatin1Char(' ') + slot.presetId));
            if (paintedFill)
                for (const drift::TextAnimator &a : resolved.animators)
                    QVERIFY2(!a.props.hasFillColor, qPrintable(preset.id + QLatin1Char(' ') + slot.presetId));
        };
        check(anim.in, drift::TextAnimSlotKind::In);
        check(anim.out, drift::TextAnimSlotKind::Out);
        check(anim.loop, drift::TextAnimSlotKind::Loop);
    }
    QVERIFY(!drift::textStyleForPresetId(QStringLiteral("nope")));
}

void CoreTest::karaokeWordIndexTracksTheCue()
{
    const QString text = QStringLiteral("Number of thumbnails that");
    const drift::TimeUs start = drift::secondsToUs(2.0);
    const drift::TimeUs end = drift::secondsToUs(4.0);

    // Before the window there is no spoken word at all.
    QCOMPARE(drift::activeWordIndexAt(text, start, end, drift::secondsToUs(1.0)), -1);
    QCOMPARE(drift::activeWordIndexAt(text, start, start, drift::secondsToUs(2.5)), -1);

    // Inside it the index only ever advances, starts at the first word and ends on the last.
    QCOMPARE(drift::activeWordIndexAt(text, start, end, start), 0);
    int previous = 0;
    for (int step = 1; step <= 20; ++step) {
        const drift::TimeUs at = start + (end - start) * step / 21;
        const int index = drift::activeWordIndexAt(text, start, end, at);
        QVERIFY(index >= previous);
        QVERIFY(index < 4);
        previous = index;
    }
    QCOMPARE(drift::activeWordIndexAt(text, start, end, end - 1), 3);
    // Past the end (rounding at a cue boundary) keeps the last word lit rather than blanking it.
    QCOMPARE(drift::activeWordIndexAt(text, start, end, end), 3);
}

void CoreTest::textStyleKeyframesSerialization()
{
    drift::TextStyle style;
    style.pixelSize = 40;
    drift::setSolidFill(style, QColor(255, 0, 0));
    // A static style writes no keyframes key at all, so older files stay byte-identical.
    QVERIFY(!drift::textStyleToJson(style).contains(QStringLiteral("keyframes")));
    QVERIFY(!style.isAnimated());

    style.keyframes[QStringLiteral("pixelSize")].setKeyframe(0, 40.0);
    style.keyframes[QStringLiteral("pixelSize")].setKeyframe(drift::secondsToUs(2.0), 80.0);
    style.keyframes[QStringLiteral("layer.fill.color.g")].setKeyframe(0, 0.0);
    style.keyframes[QStringLiteral("layer.fill.color.g")].setKeyframe(drift::secondsToUs(1.0), 1.0);
    style.keyframes[QStringLiteral("pathBend")]; // empty: must not be written
    QVERIFY(style.isAnimated());

    const drift::TextStyle mid = style.resolvedAt(drift::secondsToUs(1.0));
    QCOMPARE(mid.pixelSize, 60);
    QCOMPARE(mid.primaryColor().greenF(), 1.0);
    QCOMPARE(mid.primaryColor().redF(), 1.0);
    QVERIFY(mid.isAnimated()); // the copy keeps its tracks so renderers can tell it apart
    QCOMPARE(style.resolvedAt(0).pixelSize, 40);

    const QJsonObject json = drift::textStyleToJson(style);
    const QJsonObject keys = json.value(QStringLiteral("keyframes")).toObject();
    QCOMPARE(keys.size(), 2);
    QVERIFY(keys.contains(QStringLiteral("pixelSize")));
    QVERIFY(!keys.contains(QStringLiteral("pathBend")));

    // Through the whole project file.
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("t");
    clip.type = drift::ClipType::Text;
    clip.textContent = QStringLiteral("Grow");
    clip.textStyle = style;
    clip.timelineDuration = drift::secondsToUs(3.0);
    project.tracks()[0].clips.append(clip);
    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::TextStyle &back = loaded.tracks()[0].clips[0].textStyle;
    QVERIFY(back.isAnimated());
    QCOMPARE(back.keyframes.size(), 2);
    QCOMPARE(back.resolvedAt(drift::secondsToUs(2.0)).pixelSize, 80);
    QVERIFY(qAbs(back.resolvedAt(drift::secondsToUs(0.5)).primaryColor().greenF() - 0.5) < 0.001);

    // A gradient fill and a bend round-trip too and default to a plain solid fill on a straight line.
    drift::TextStyle look;
    drift::TextShadingLayer *fill = drift::firstTextLayerOfKind(look.layers, drift::TextLayerKind::Fill, false);
    fill->paint.kind = drift::TextPaintKind::Gradient;
    fill->paint.gradient.stops = {{0.0, QColor(255, 0, 0)}, {1.0, QColor(1, 2, 3, 4)}};
    fill->paint.gradient.angle = 33.0;
    look.pathBend = -40.0;
    const drift::TextStyle lookBack = drift::textStyleFromJson(drift::textStyleToJson(look)).value();
    const drift::TextShadingLayer *fillBack = drift::firstTextLayerOfKind(lookBack.layers, drift::TextLayerKind::Fill, false);
    QVERIFY(fillBack);
    QCOMPARE(fillBack->paint.kind, drift::TextPaintKind::Gradient);
    QCOMPARE(fillBack->paint.gradient.stops.last().color, QColor(1, 2, 3, 4));
    QCOMPARE(fillBack->paint.gradient.angle, 33.0);
    QCOMPARE(lookBack.pathBend, -40.0);
    const drift::TextStyle bare = drift::textStyleFromJson(QJsonObject{{QStringLiteral("pixelSize"), 12}}).value();
    QCOMPARE(drift::firstTextLayerOfKind(bare.layers, drift::TextLayerKind::Fill, true)->paint.kind, drift::TextPaintKind::Solid);
    QCOMPARE(bare.pathBend, 0.0);

    // Legacy key names keep resolving onto the layers they became.
    double scalar = 0;
    QVERIFY(drift::textStyleScalar(style, QStringLiteral("color.r"), &scalar));
    QCOMPARE(scalar, 1.0);
    QVERIFY(drift::textStyleScalar(style, QStringLiteral("layer.fill.color.r"), &scalar));
    QVERIFY(!drift::textStyleScalar(style, QStringLiteral("nope"), &scalar));
    QVERIFY(!drift::textStyleScalar(style, QStringLiteral("glowRadius"), &scalar)); // no glow layer on a fresh style
    QVERIFY(drift::textKeyframeProperties(style).contains(QStringLiteral("layer.fill.color.r")));
    QCOMPARE(drift::textKeyframeCanonicalKey(QStringLiteral("color.g"), style), QStringLiteral("layer.fill.color.g"));
}

void CoreTest::textEaseParsesCubicBezier()
{
    using namespace drift;
    const TextEaseSpec e = textEaseSpecFromJson(QJsonValue(QStringLiteral("cubic-bezier(0.1, -0.4, 0.6, 1.2)"))).value();
    QCOMPARE(e.kind, TextEaseKind::Bezier);
    QCOMPARE(e.c1, QPointF(0.1, -0.4));
    QCOMPARE(e.c2, QPointF(0.6, 1.2));
    QCOMPARE(textEaseSpecFromJson(QJsonValue(QStringLiteral("back"))).value().kind, TextEaseKind::Back);
    QCOMPARE(textEaseSpecFromJson(QJsonValue(QStringLiteral("cubic-bezier(2,0,1,1)"))).value().kind,
             TextEaseKind::EaseOut);
}

// The user library shares TextStyle's project-file codec, so the risk is not the fields but the
// wiring around them: the id namespace, disk round-trip, and that a saved pack stops claiming
// whatever built-in it was edited from.
void CoreTest::userTextPresetsRoundTrip()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestTextPresets"));

    drift::TextPresetStore &store = drift::TextPresetStore::instance();
    QFile::remove(drift::TextPresetStore::storePath());
    store.reload();
    QVERIFY(store.presets().isEmpty());

    drift::TextStyle style;
    style.fontFamily = QStringLiteral("Archivo Black");
    style.pixelSize = 91;
    style.fontWeight = 400;
    style.layers = {drift::glowLayer(QColor(12, 240, 90), 18.0, 0.8), drift::solidFillLayer(Qt::white)};
    style.underlineEnabled = true;
    style.accent.rule = drift::WordAccentRule::EveryNth;
    style.accent.n = 3;
    style.accent.highlight.enabled = true;
    style.animation.in = drift::legacyTextAnimationSlot(QStringLiteral("bounce"), 400000, QStringLiteral("easeOut"),
                                                        QStringLiteral("word"), 33000, QStringLiteral("forward"));
    style.animation.out = drift::legacyTextAnimationSlot(QStringLiteral("blur"), 400000, QStringLiteral("easeOut"),
                                                         QStringLiteral("block"), 60000, QStringLiteral("forward"));
    style.packId = QStringLiteral("impact"); // must not survive: a saved pack is its own style

    drift::TextStyle expected = style;
    expected.packId.clear();

    const QString id = store.add(QStringLiteral("  Neon punch  "), style,
                                 QStringLiteral("Hello there"));
    QVERIFY(drift::isUserTextPresetId(id));
    QCOMPARE(store.presets().size(), 1);
    QCOMPARE(store.presets().first().label, QStringLiteral("Neon punch"));
    QVERIFY(store.add(QStringLiteral("   "), style, QStringLiteral("x")).isEmpty());

    // Resolvable through the shared entry point the preview provider and applyTextPreset use,
    // while staying out of the built-in catalog.
    QVERIFY(drift::textPresetForId(id).has_value());
    QCOMPARE(drift::textStyleForPresetId(id)->pixelSize, 91);
    for (const drift::TextPreset &builtin : drift::textPresets())
        QVERIFY(builtin.id != id);

    store.reload();
    QCOMPARE(store.presets().size(), 1);
    const drift::TextPreset reloaded = store.presets().first();
    QCOMPARE(reloaded.id, id);
    QCOMPARE(reloaded.sampleText, QStringLiteral("Hello there"));
    QVERIFY(reloaded.style.packId.isEmpty());
    QVERIFY(drift::textStyleToJson(reloaded.style) == drift::textStyleToJson(expected));

    QVERIFY(store.rename(id, QStringLiteral("Renamed")));
    QVERIFY(!store.rename(QStringLiteral("user:missing"), QStringLiteral("x")));
    QVERIFY(!store.rename(id, QStringLiteral("   ")));
    store.reload();
    QCOMPARE(store.presets().first().label, QStringLiteral("Renamed"));

    const QString exportPath =
        QDir(QDir::tempPath()).filePath(QStringLiteral("drift-style-test.drifttextstyle"));
    QFile::remove(exportPath);
    QVERIFY(store.exportToFile(id, exportPath));
    const QString importedId = store.importFromFile(exportPath);
    QVERIFY(!importedId.isEmpty());
    QVERIFY(importedId != id); // a shared file never overwrites an existing entry
    QCOMPARE(store.presets().size(), 2);
    QVERIFY(drift::textStyleToJson(store.presetForId(importedId)->style)
            == drift::textStyleToJson(expected));
    QFile::remove(exportPath);

    drift::TextStyle edited = expected;
    edited.boxEnabled = true;
    edited.pixelSize = 37.0;
    QVERIFY(store.update(id, edited));
    QVERIFY(!store.update(QStringLiteral("user:missing"), edited));
    store.reload();
    const auto updated = store.presetForId(id);
    QVERIFY(updated.has_value());
    QCOMPARE(updated->label, QStringLiteral("Renamed"));
    QCOMPARE(updated->sampleText, QStringLiteral("Hello there"));
    QCOMPARE(updated->style.pixelSize, 37.0);
    QCOMPARE(store.presetForId(importedId)->style.pixelSize, expected.pixelSize);

    QVERIFY(store.remove(id));
    QVERIFY(!store.remove(id));
    store.reload();
    QCOMPARE(store.presets().size(), 1);
    QCOMPARE(store.presets().first().id, importedId);
    QVERIFY(!drift::textPresetForId(id));

    QFile::remove(drift::TextPresetStore::storePath());
    store.reload();
    QCoreApplication::setOrganizationName(org);
    QCoreApplication::setApplicationName(app);
    QStandardPaths::setTestModeEnabled(false);
}

namespace {

using namespace drift;
using namespace drift::textanim;

QList<FragmentInfo> charFragments(int n, double advance = 20.0)
{
    QList<FragmentInfo> out;
    for (int i = 0; i < n; ++i) {
        FragmentInfo f;
        f.charIndex = i;
        f.nonSpaceIndex = i;
        f.wordIndex = i;
        f.lineIndex = 0;
        f.advance = advance;
        f.ascent = 16.0;
        f.textStart = i;
        f.textLength = 1;
        out.append(f);
    }
    return out;
}
Domains charDomains(int n)
{
    Domains d;
    d.chars = n;
    d.nonSpaceChars = n;
    d.words = n;
    d.lines = 1;
    return d;
}
TextRangeSelector curves(TextSelectorShape shape, TextSelectorUnits units, double start, double end,
                         TextSelectorDomain domain = TextSelectorDomain::Chars)
{
    TextRangeSelector s;
    s.driver = TextSelectorDriver::Curves;
    s.domain = domain;
    s.units = units;
    s.shape = shape;
    s.start = start;
    s.end = end;
    s.smoothness = 100.0;
    return s;
}
// Coverage 1 on every character: a square over the whole domain with no smoothing.
TextRangeSelector fullCoverage()
{
    TextRangeSelector s = curves(TextSelectorShape::Square, TextSelectorUnits::Percent, 0, 100);
    s.smoothness = 0.0;
    return s;
}
TextRangeSelector stagger(TimeUs staggerUs, TimeUs durationUs, TextEaseKind ease = TextEaseKind::Linear,
                          TextSelectorDomain domain = TextSelectorDomain::CharsExcludingSpaces)
{
    TextRangeSelector s;
    s.driver = TextSelectorDriver::Stagger;
    s.domain = domain;
    s.staggerUs = staggerUs;
    s.durationUs = durationUs;
    s.ease.kind = ease;
    return s;
}
EvalContext contextAt(TimeUs t, TimeUs windowUs = 1'000'000)
{
    EvalContext c;
    c.windowStartUs = 0;
    c.windowDurationUs = windowUs;
    c.timelineUs = t;
    c.emPx = 64.0;
    c.boxWidthPx = 400.0;
    c.boxHeightPx = 100.0;
    c.renderScale = 1.0;
    c.alignFactor = 0.5;
    return c;
}
QList<double> coverages(const TextRangeSelector &sel, int n, double progress = 0.0)
{
    QList<double> out;
    for (int i = 0; i < n; ++i)
        out.append(rangeSelectorCoverage(sel, i, n, progress));
    return out;
}
QList<double> opacities(const Frame &frame)
{
    QList<double> out;
    for (const FragmentProps &p : frame.props)
        out.append(p.opacity);
    return out;
}
bool listsClose(const QList<double> &a, const QList<double> &b, double tol = 1e-6)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i)
        if (std::abs(a[i] - b[i]) > tol)
            return false;
    return true;
}
QString show(const QList<double> &v)
{
    QStringList parts;
    for (double d : v)
        parts << QString::number(d, 'f', 4);
    return parts.join(QLatin1String(", "));
}
} // namespace

#define VERIFY_LIST(actual, expected) \
    QVERIFY2(listsClose(actual, expected), qPrintable(QStringLiteral("got [%1] want [%2]").arg(show(actual), show(expected))))

void CoreTest::rangeSelectorCoverageMatchesSkottie()
{
    using S = TextSelectorShape;
    using U = TextSelectorUnits;
    // A square over the first half with full smoothness: the ramp lands exactly on the edge.
    VERIFY_LIST(coverages(curves(S::Square, U::Percent, 0, 50), 4), (QList<double>{1, 1, 0, 0}));
    VERIFY_LIST(coverages(curves(S::Square, U::Percent, 0, 37.5), 4), (QList<double>{1, 0.5, 0, 0}));
    VERIFY_LIST(coverages(curves(S::RampUp, U::Index, 0, 4), 4), (QList<double>{0.125, 0.375, 0.625, 0.875}));
    VERIFY_LIST(coverages(curves(S::Triangle, U::Percent, 0, 100), 4), (QList<double>{0.25, 0.75, 0.75, 0.25}));

    // Ease-high 100 % bends the ramp through the unit cubic (0,0),(0,1): y = 0.5 maps to 0.8899.
    TextRangeSelector eased = curves(S::RampUp, U::Index, 0, 1);
    eased.easeHi = 100.0;
    QVERIFY(std::abs(rangeSelectorCoverage(eased, 0, 1, 0.0) - 0.8899) < 0.005);

    TextRangeSelector negated = curves(S::RampUp, U::Index, 0, 4);
    negated.amount = -100.0;
    VERIFY_LIST(coverages(negated, 4), (QList<double>{-0.125, -0.375, -0.625, -0.875}));

    // Index units with the default "everything" end cover the whole domain.
    VERIFY_LIST(coverages(curves(S::Square, U::Index, 0, kTextSelectorIndexEnd), 4), (QList<double>{1, 1, 1, 1}));

    // Round starts steep, Smooth starts flat; both are 0 outside and 1 in the middle.
    const QList<double> round = coverages(curves(S::Round, U::Percent, 0, 100), 8);
    const QList<double> smooth = coverages(curves(S::Smooth, U::Percent, 0, 100), 8);
    QVERIFY(round[0] > smooth[0]);
    QVERIFY(std::abs(round[3] - 1.0) < 0.05 && std::abs(smooth[3] - 1.0) < 0.05);

    // Animated selector params read the slot progress.
    TextRangeSelector moving = curves(S::Square, U::Percent, 0, 50);
    moving.offset.curve.setKeyframe(0, 0.0);
    moving.offset.curve.setKeyframe(kProgressScale, 50.0);
    VERIFY_LIST(coverages(moving, 4, 1.0), (QList<double>{0, 0, 1, 1}));

    // Two selectors compose through the second one's mode.
    TextAnimator animator;
    animator.selectors = {curves(S::Square, U::Percent, 0, 50), curves(S::RampUp, U::Index, 0, 4)};
    animator.selectors[1].mode = TextSelectorMode::Intersect;
    animator.props.opacity = 0.0;
    animator.props.hasOpacity = true;
    ResolvedSlots resolved;
    resolved.in = {animator};
    const Frame frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(4), charDomains(4), contextAt(0));
    VERIFY_LIST(opacities(frame), (QList<double>{0.875, 0.625, 1, 1}));
}

void CoreTest::staggerMatchesMovingRamp()
{
    const TextRangeSelector sel = stagger(100'000, 200'000);
    QList<double> cov;
    for (int i = 0; i < 4; ++i)
        cov.append(staggerCoverage(sel, i, 150'000));
    VERIFY_LIST(cov, (QList<double>{0.25, 0.75, 1, 1}));
    // The same thing as an AE ramp whose window is duration/stagger units wide.
    VERIFY_LIST(coverages(curves(TextSelectorShape::RampUp, TextSelectorUnits::Index, 0, 2), 4), cov);

    const TextRangeSelector step = stagger(100'000, 0);
    QList<double> stepCov;
    for (int i = 0; i < 4; ++i)
        stepCov.append(staggerCoverage(step, i, 150'000));
    VERIFY_LIST(stepCov, (QList<double>{0, 0, 1, 1}));

    // An Out slot mirrors the resolved so the last fragment leaves exactly at the window end.
    TextAnimator fade;
    fade.selectors = {sel};
    fade.props.opacity = 0.0;
    fade.props.hasOpacity = true;
    ResolvedSlots resolved;
    resolved.out = {fade};
    const Frame out = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(4), charDomains(4), contextAt(850'000));
    VERIFY_LIST(opacities(out), (QList<double>{0, 0, 0.25, 0.75}));
    const Frame settled = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(4), charDomains(4), contextAt(300'000));
    VERIFY_LIST(opacities(settled), (QList<double>{1, 1, 1, 1}));
    QVERIFY(settled.isStatic);

    QList<double> ranks;
    for (int i = 0; i < 4; ++i)
        ranks.append(reindexForOrder(i, 4, TextAnimOrder::CenterOut, 0));
    VERIFY_LIST(ranks, (QList<double>{1.5, 0.5, 0.5, 1.5}));
    QCOMPARE(maxReindex(4, TextAnimOrder::CenterOut), 1.5);
    QCOMPARE(maxReindex(4, TextAnimOrder::Backward), 3.0);

    // Seed 0 is the legacy shuffle (TextRaster's table), so old projects keep their order.
    for (int i = 0; i < 8; ++i) {
        const quint32 h = qHash(static_cast<quint32>(i) * 2654435761u) ^ 0x9e3779b9u;
        const double legacy = (h & 0xffffu) / 65535.0 * 7;
        QCOMPARE(reindexForOrder(i, 8, TextAnimOrder::Random, 0), legacy);
    }
    QVERIFY(reindexForOrder(3, 8, TextAnimOrder::Random, 7) != reindexForOrder(3, 8, TextAnimOrder::Random, 0));
}

void CoreTest::animatorCompositionOrder()
{
    TextAnimator a;
    a.selectors = {fullCoverage()};
    a.props.position.x = 10.0;
    a.props.scaleX = 200.0;
    TextAnimator b = a;
    b.props.position.x = 5.0;
    b.props.position.y = 5.0;
    b.props.scaleX = 50.0;
    ResolvedSlots resolved;
    resolved.in = {a, b};
    Frame frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(1), charDomains(1), contextAt(0));
    QCOMPARE(frame.props[0].dx, 15.0);
    QCOMPARE(frame.props[0].dy, 5.0);
    QVERIFY(qFuzzyCompare(frame.props[0].scaleX, 1.0));
    QVERIFY(!frame.isStatic);

    // Half coverage lerps opacity and colour toward the target.
    TextAnimator half;
    half.selectors = {fullCoverage()};
    half.selectors[0].amount = 50.0;
    half.props.opacity = 0.0;
    half.props.hasOpacity = true;
    half.props.fillColor = Qt::black;
    half.props.hasFillColor = true;
    resolved.in = {half};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(1), charDomains(1), contextAt(0));
    QVERIFY(qFuzzyCompare(frame.props[0].opacity, 0.5));
    QVERIFY(frame.props[0].fillColor.has_value());
    QVERIFY(qAbs(frame.props[0].fillColor->red() - 128) <= 2);

    // Units: em and box lengths resolve against the context, capped by maxPx.
    TextAnimator units;
    units.selectors = {fullCoverage()};
    units.props.position.y = 0.35;
    units.props.position.unit = TextLengthUnit::Box;
    resolved.in = {units};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(1), charDomains(1), contextAt(0));
    QCOMPARE(frame.props[0].dy, 35.0);
    units.props.position.maxPx = 20.0;
    resolved.in = {units};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(1), charDomains(1), contextAt(0));
    QCOMPARE(frame.props[0].dy, 20.0);

    // A Back ease overshoots: the pop scales past 1 near the end, opacity stays clamped.
    TextAnimator pop;
    pop.selectors = {stagger(0, 1'000'000, TextEaseKind::Back)};
    pop.props.scaleX = 60.0;
    pop.props.opacity = 0.0;
    pop.props.hasOpacity = true;
    resolved.in = {pop};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(1), charDomains(1), contextAt(800'000));
    QVERIFY2(frame.props[0].scaleX > 1.0 && frame.props[0].scaleX < 1.1, qPrintable(QString::number(frame.props[0].scaleX)));
    QCOMPARE(frame.props[0].opacity, 1.0);

    // Whole-block animators fold into the layer props and leave the fragments alone.
    TextAnimator fade;
    fade.selectors = {stagger(0, 400'000, TextEaseKind::Linear, TextSelectorDomain::All)};
    fade.props.opacity = 0.0;
    fade.props.hasOpacity = true;
    resolved.in = {fade};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(2), charDomains(2), contextAt(100'000));
    QVERIFY(qFuzzyCompare(frame.block.opacity, 0.25));
    QCOMPARE(frame.props[0].opacity, 1.0);
    QVERIFY(!frame.isStatic);
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(2), charDomains(2), contextAt(1'000'000));
    QCOMPARE(frame.block.opacity, 1.0);
    QVERIFY(frame.isStatic);
    QCOMPARE(frame.poseHash, quint64(0));

    // Loops never settle: a wiggle keeps the frame live and moves fragments out of phase.
    TextAnimator wave;
    TextRangeSelector wiggle;
    wiggle.driver = TextSelectorDriver::Wiggle;
    wiggle.domain = TextSelectorDomain::Chars;
    wave.selectors = {wiggle};
    wave.props.position.y = 10.0;
    ResolvedSlots loopOnly;
    loopOnly.loop = {wave};
    frame = evaluateTextAnimation(TextAnimationSet{}, loopOnly, charFragments(3), charDomains(3), contextAt(100'000));
    QVERIFY(!frame.isStatic);
    QVERIFY(!qFuzzyCompare(frame.props[0].dy + 100.0, frame.props[1].dy + 100.0));
    QVERIFY(std::abs(frame.props[0].dy) <= 10.0);

    // Karaoke lights the spoken word only.
    TextAnimator karaoke;
    TextRangeSelector spoken;
    spoken.driver = TextSelectorDriver::Karaoke;
    spoken.domain = TextSelectorDomain::Words;
    karaoke.selectors = {spoken};
    karaoke.props.scaleX = 120.0;
    loopOnly.loop = {karaoke};
    EvalContext ctx = contextAt(0);
    ctx.activeWordIndex = 1;
    frame = evaluateTextAnimation(TextAnimationSet{}, loopOnly, charFragments(3), charDomains(3), ctx);
    QCOMPARE(frame.props[0].scaleX, 1.0);
    QVERIFY(qFuzzyCompare(frame.props[1].scaleX, 1.2));
}

void CoreTest::karaokeEnvelopeCoverage()
{
    TextRangeSelector spoken;
    spoken.driver = TextSelectorDriver::Karaoke;
    spoken.domain = TextSelectorDomain::Words;
    spoken.ease.kind = TextEaseKind::Linear;

    EvalContext ctx = contextAt(0);
    ctx.words.startUs = {0, 500'000, 1'000'000};
    ctx.words.endUs = {500'000, 1'000'000, 1'500'000};
    ctx.activeWordIndex = 1;
    ctx.timelineUs = 560'000;
    resolveActiveWord(ctx);
    QCOMPARE(ctx.activeWordStartUs, TimeUs(500'000));
    QCOMPARE(ctx.previousWordIndex, 0);
    QCOMPARE(ctx.wordSwitchUs, TimeUs(500'000));

    // No envelope fields: binary, exactly as before.
    QCOMPARE(karaokeCoverage(spoken, 1, ctx), 1.0);
    QCOMPARE(karaokeCoverage(spoken, 0, ctx), 0.0);

    // A pulse: up over the attack, back down over the release, then gone.
    spoken.attackUs = 120'000;
    spoken.releaseUs = 120'000;
    spoken.pulse = true;
    const auto at = [&](TimeUs sinceStart, int word) {
        ctx.timelineUs = 500'000 + sinceStart;
        return karaokeCoverage(spoken, word, ctx);
    };
    QVERIFY(qAbs(at(0, 1)) < 1e-9);
    QVERIFY(qAbs(at(60'000, 1) - 0.5) < 1e-9);
    QVERIFY(qAbs(at(120'000, 1) - 1.0) < 1e-9);
    QVERIFY(qAbs(at(180'000, 1) - 0.5) < 1e-9);
    QVERIFY(qAbs(at(240'000, 1)) < 1e-9);
    QCOMPARE(at(60'000, 0), 0.0);

    // Without a pulse the word holds at 1 and the previous one fades out from the switch.
    spoken.pulse = false;
    QVERIFY(qAbs(at(60'000, 1) - 0.5) < 1e-9);
    QVERIFY(qAbs(at(400'000, 1) - 1.0) < 1e-9);
    QVERIFY(qAbs(at(60'000, 0) - 0.5) < 1e-9);
    QVERIFY(qAbs(at(120'000, 0)) < 1e-9);

    // Accumulate: every started word stays lit, each ramping from its own start.
    TextRangeSelector blur = spoken;
    blur.releaseUs = 0;
    blur.attackUs = 100'000;
    blur.accumulate = true;
    ctx.timelineUs = 550'000;
    QCOMPARE(karaokeCoverage(blur, 0, ctx), 1.0);
    QVERIFY(qAbs(karaokeCoverage(blur, 1, ctx) - 0.5) < 1e-9);
    QCOMPARE(karaokeCoverage(blur, 2, ctx), 0.0);

    // Without word times it degrades to the binary form.
    EvalContext bare = contextAt(0);
    bare.activeWordIndex = 1;
    QCOMPARE(karaokeCoverage(spoken, 1, bare), 1.0);
    QCOMPARE(karaokeCoverage(spoken, 0, bare), 0.0);
    QCOMPARE(karaokeCoverage(blur, 0, bare), 1.0);

    const TextRangeSelector loaded = textRangeSelectorFromJson(textRangeSelectorToJson(blur)).value();
    QCOMPARE(loaded.attackUs, blur.attackUs);
    QCOMPARE(loaded.accumulate, true);
    QCOMPARE(loaded.pulse, false);
    spoken.pulse = true;
    const TextRangeSelector pulsed = textRangeSelectorFromJson(textRangeSelectorToJson(spoken)).value();
    QCOMPARE(pulsed.releaseUs, spoken.releaseUs);
    QCOMPARE(pulsed.pulse, true);
    QCOMPARE(pulsed.ease.kind, TextEaseKind::Linear);
    // The plain selector writes none of it.
    TextRangeSelector plain;
    plain.driver = TextSelectorDriver::Karaoke;
    QVERIFY(!textRangeSelectorToJson(plain).contains(QStringLiteral("attackUs")));
    TextAnimationSet a, b;
    a.loop.animators = {TextAnimator{.name = {}, .selectors = {spoken}, .props = {}}};
    b.loop.animators = {TextAnimator{.name = {}, .selectors = {plain}, .props = {}}};
    QVERIFY(textAnimationSetHash(a) != textAnimationSetHash(b));
}

void CoreTest::wordAnimationFiresInsideItsWindow()
{
    TextRangeSelector reveal;
    reveal.driver = TextSelectorDriver::Stagger;
    reveal.domain = TextSelectorDomain::Words;
    reveal.staggerUs = 0;
    reveal.durationUs = 200'000;
    reveal.ease.kind = TextEaseKind::Linear;
    TextAnimator animator;
    animator.selectors = {reveal};
    animator.props.scaleX = 200.0;
    animator.props.scaleY = 200.0;
    ResolvedSlots resolved;
    resolved.in = {animator};
    TextAnimationSet set;

    const auto fire = [&](TimeUs t) {
        Frame frame;
        frame.props.resize(3);
        EvalContext ctx = contextAt(t, 2'000'000);
        applyWordAnimation(frame, set, resolved, charFragments(3), 1, 500'000, 1'000'000, ctx);
        return frame;
    };
    // Before the word starts nothing happens, and the frame stays static.
    Frame frame = fire(400'000);
    QVERIFY(frame.isStatic);
    QCOMPARE(frame.props[1].scaleX, 1.0);
    // 100 ms into a 200 ms linear reveal: halfway from 2x back to rest, on that word alone.
    frame = fire(600'000);
    QVERIFY(!frame.isStatic);
    QVERIFY(qAbs(frame.props[1].scaleX - 1.5) < 1e-6);
    QVERIFY(frame.props[1].wordAnchor);
    QCOMPARE(frame.props[0].scaleX, 1.0);
    QCOMPARE(frame.props[2].scaleX, 1.0);
    // Once settled the raster is time-independent again.
    frame = fire(800'000);
    QVERIFY(frame.isStatic);
    QCOMPARE(frame.props[1].scaleX, 1.0);
}

void CoreTest::captionHighlightAndUnderlineRoundTrip()
{
    TextStyle style;
    WordRoleStyle active;
    active.highlight.enabled = true;
    active.highlight.tweenMs = 180;
    active.highlight.ease.kind = TextEaseKind::Back;
    active.underline.enabled = true;
    active.underline.sweep = true;
    active.underline.width = 5.0;
    active.underline.offset = 7.0;
    active.underline.color = QColor(1, 2, 3);
    style.roles = {WordRoleStyle{}, active};
    const TextStyle loaded = textStyleFromJson(textStyleToJson(style)).value();
    QCOMPARE(loaded.roles.size(), 2);
    QVERIFY(loaded.roles.at(1) == active);
    QCOMPARE(loaded.roles.at(1).highlight.tweenMs, 180);
    QCOMPARE(loaded.roles.at(1).highlight.ease.kind, TextEaseKind::Back);
    QVERIFY(loaded.roles.at(1).underline.sweep);

    // A snapping pill and no underline write nothing extra.
    WordRoleStyle plain;
    plain.highlight.enabled = true;
    const QJsonObject json = wordRolesToJson({plain}).at(0).toObject();
    QVERIFY(!json.value(QStringLiteral("highlight")).toObject().contains(QStringLiteral("tweenMs")));
    QVERIFY(!json.contains(QStringLiteral("underline")));
}

void CoreTest::textParticleAnimators()
{
    TextAnimator a;
    a.props.particles.enabled = true;
    a.props.particles.mode = TextParticleMode::Dust;
    a.props.particles.count = 1234;
    a.props.particles.revealAngle = 45.0;
    a.props.particles.scatter = 0.6;
    a.props.particles.rate = 33.0;
    a.props.particles.speed = 410.0;
    a.props.particles.sprite = 4;
    a.props.particles.additive = true;
    a.props.particles.textColor = false;
    a.props.particles.color = QColor(12, 200, 99, 128);
    a.props.particles.seed = 9;
    const TextAnimator back = textAnimatorFromJson(textAnimatorToJson(a)).value();
    QVERIFY(back.props.particles.enabled);
    QCOMPARE(back.props.particles.mode, TextParticleMode::Dust);
    QCOMPARE(back.props.particles.count, 1234);
    QCOMPARE(back.props.particles.revealAngle, 45.0);
    QCOMPARE(back.props.particles.scatter, 0.6);
    QCOMPARE(back.props.particles.sprite, 4);
    QVERIFY(back.props.particles.additive && !back.props.particles.textColor);
    QCOMPARE(back.props.particles.color, QColor(12, 200, 99, 128));
    QCOMPARE(back.props.particles.seed, 9);
    QCOMPARE(textAnimatorToJson(back), textAnimatorToJson(a));
    QVERIFY(!textAnimatorToJson(TextAnimator{}).value(QStringLiteral("props")).toObject().contains(QStringLiteral("particles")));

    for (const char *id : {"dust-in", "disintegrate", "sparkles-active-word"}) {
        const std::optional<TextAnimationPreset> preset = TextAnimationPresetCatalog::instance().presetForId(QLatin1String(id));
        QVERIFY2(preset.has_value(), id);
        const TextAnimSlotKind kind = preset->slotKinds.first();
        const ResolvedPresetSlot slot = resolvePresetSlot(*preset, {}, kind);
        QVERIFY2(slot.valid && !slot.animators.isEmpty(), id);
        QVERIFY2(slot.animators.first().props.particles.enabled, id);
    }
    const auto particlesOf = [](const char *id, TextAnimSlotKind kind) {
        return resolvePresetSlot(*TextAnimationPresetCatalog::instance().presetForId(QLatin1String(id)), {}, kind)
            .animators.first().props.particles;
    };
    QCOMPARE(particlesOf("dust-in", TextAnimSlotKind::In).mode, TextParticleMode::Dust);
    QCOMPARE(particlesOf("disintegrate", TextAnimSlotKind::Out).mode, TextParticleMode::Disintegrate);
    QCOMPARE(particlesOf("sparkles-active-word", TextAnimSlotKind::Loop).mode, TextParticleMode::Sparkle);
    QCOMPARE(particlesOf("disintegrate", TextAnimSlotKind::Out).count, 6000);

    TextAnimationSet set;
    set.loop.animators = {a};
    TextAnimator changed = a;
    changed.props.particles.size += 1.0;
    TextAnimationSet other;
    other.loop.animators = {changed};
    QVERIFY(textAnimationSetHash(set) != textAnimationSetHash(other));

    // The slot's block carries the grains' clock while they are in flight, and drops them once settled.
    TextAnimationSet out;
    out.out.durationUs = 1'000'000;
    TextAnimator disintegrate;
    disintegrate.props.particles.enabled = true;
    ResolvedSlots resolved;
    resolved.out = {disintegrate};
    const auto at = [&](TimeUs t) {
        return evaluateTextAnimation(out, resolved, charFragments(4), charDomains(4), contextAt(t, 3'000'000));
    };
    QVERIFY(!at(1'000'000).block.particles.enabled);
    const Frame mid = at(2'500'000);
    QVERIFY(mid.block.particles.enabled && !mid.isStatic);
    QCOMPARE(mid.block.particleSlotSec, 1.0);
    QVERIFY(qAbs(mid.block.particleClockSec - 0.5) < 1e-6);
    QVERIFY(at(3'000'000).block.particles.enabled);

    TextAnimationSet in;
    in.in.durationUs = 1'000'000;
    TextAnimator dust;
    dust.props.particles.enabled = true;
    dust.props.particles.mode = TextParticleMode::Dust;
    resolved.in = {dust};
    const auto dustAt = [&](TimeUs t) {
        return evaluateTextAnimation(in, resolved, charFragments(4), charDomains(4), contextAt(t, 3'000'000));
    };
    QVERIFY(dustAt(0).block.particles.enabled);
    const Frame landed = dustAt(1'000'000);
    QVERIFY(!landed.block.particles.enabled && landed.isStatic);
}

void CoreTest::scrambleSliceEchoAnimators()
{
    TextAnimator a;
    a.props.slice = {true, 7, 12.0, 90.0};
    a.props.scramble = {true, QStringLiteral("01"), 30.0};
    a.props.echo.enabled = true;
    a.props.echo.count = 6;
    a.props.echo.rainbow = true;
    a.props.echo.offsetX = 2.5;
    const TextAnimator back = textAnimatorFromJson(textAnimatorToJson(a)).value();
    QCOMPARE(back.props.slice.count, 7);
    QCOMPARE(back.props.slice.angleDeg, 12.0);
    QCOMPARE(back.props.slice.offsetPx, 90.0);
    QCOMPARE(back.props.scramble.charset, QStringLiteral("01"));
    QCOMPARE(back.props.scramble.rateHz, 30.0);
    QCOMPARE(back.props.echo.count, 6);
    QVERIFY(back.props.echo.rainbow);
    QCOMPARE(back.props.echo.offsetX, 2.5);
    QCOMPARE(textAnimatorToJson(back), textAnimatorToJson(a));

    const TextAnimator plain;
    QVERIFY(!textAnimatorToJson(plain).value(QStringLiteral("props")).toObject().contains(QStringLiteral("scramble")));
    const auto hashWith = [](const TextAnimator &an) {
        TextAnimationSet set;
        set.loop.animators = {an};
        return textAnimationSetHash(set);
    };
    TextAnimator changed = a;
    QCOMPARE(hashWith(changed), hashWith(a));
    changed.props.slice.count = 8;
    QVERIFY(hashWith(changed) != hashWith(a));
    changed = a;
    changed.props.scramble.charset = QStringLiteral("AB");
    QVERIFY(hashWith(changed) != hashWith(a));
    changed = a;
    changed.props.echo.rainbow = false;
    QVERIFY(hashWith(changed) != hashWith(a));

    // Scramble: deterministic per (seed, tick), drawn from the charset, settled once coverage is 0.
    TextRangeSelector reveal;
    reveal.driver = TextSelectorDriver::Stagger;
    reveal.domain = TextSelectorDomain::Chars;
    reveal.staggerUs = 100'000;
    reveal.durationUs = 100'000;
    reveal.ease.kind = TextEaseKind::Linear;
    TextAnimator scrambler;
    scrambler.selectors = {reveal};
    scrambler.props.scramble = {true, QStringLiteral("XYZ"), 10.0};
    ResolvedSlots resolved;
    resolved.in = {scrambler};
    const TextAnimationSet set;
    const auto evalAt = [&](TimeUs t) {
        return evaluateTextAnimation(set, resolved, charFragments(3), charDomains(3), contextAt(t));
    };
    const Frame first = evalAt(20'000);
    const Frame again = evalAt(20'000);
    QVERIFY(!first.isStatic);
    for (int i = 0; i < 3; ++i) {
        QVERIFY(first.props[i].scrambleCp != 0);
        QVERIFY(QStringLiteral("XYZ").contains(QChar(first.props[i].scrambleCp)));
        QCOMPARE(first.props[i].scrambleCp, again.props[i].scrambleCp);
    }
    QCOMPARE(scrambleGlyph(scrambler.props.scramble, 4, 250'000), scrambleGlyph(scrambler.props.scramble, 4, 299'000));
    // Character 0 settles first; the last one is still scrambling then.
    const Frame mid = evalAt(150'000);
    QCOMPARE(mid.props[0].scrambleCp, char32_t(0));
    QVERIFY(mid.props[2].scrambleCp != 0);
    const Frame done = evalAt(600'000);
    QVERIFY(done.isStatic);
    for (const FragmentProps &p : done.props)
        QCOMPARE(p.scrambleCp, char32_t(0));

    // Slice: a block reveal that reports progress while sliding and nothing once settled.
    TextAnimator slicer;
    slicer.selectors = {reveal};
    slicer.selectors[0].domain = TextSelectorDomain::All;
    slicer.selectors[0].staggerUs = 0;
    slicer.selectors[0].durationUs = 400'000;
    slicer.props.slice.enabled = true;
    slicer.props.slice.offsetPx = 100.0;
    resolved.in = {slicer};
    Frame frame = evalAt(100'000);
    QVERIFY(!frame.isStatic);
    QVERIFY(qAbs(frame.block.sliceProgress - 0.25) < 1e-9);
    QCOMPARE(frame.block.sliceOffsetPx, 100.0);
    frame = evalAt(500'000);
    QVERIFY(frame.isStatic);
    QVERIFY(frame.block.sliceProgress < 0.0);
    const Bounds bounds = animationBounds(resolved, contextAt(0));
    QCOMPARE(bounds.maxExtraPx, 100.0);

    // Echo: a loop with no selectors is on at full strength and never static.
    TextAnimator echo;
    echo.props.echo.enabled = true;
    resolved.in.clear();
    resolved.loop = {echo};
    TextAnimationSet looping;
    looping.loop.animators = {echo};
    frame = evaluateTextAnimation(looping, resolved, charFragments(3), charDomains(3), contextAt(300'000));
    QVERIFY(!frame.isStatic);
    QCOMPARE(frame.block.echoAmount, 1.0);
    QVERIFY(animationBounds(resolved, contextAt(0)).maxGrow > 0.0);
}

void CoreTest::captionLibraryPresetsBehave()
{
    const auto resolveLoop = [](const char *id) {
        return resolvePresetSlot(*TextAnimationPresetCatalog::instance().presetForId(QLatin1String(id)), {},
                                 TextAnimSlotKind::Loop);
    };
    EvalContext ctx = contextAt(0, 3'000'000);
    ctx.words.startUs = {0, 500'000, 1'000'000};
    ctx.words.endUs = {500'000, 1'000'000, 1'500'000};
    const auto frameAt = [&](const char *id, TimeUs t, int active) {
        const ResolvedPresetSlot slot = resolveLoop(id);
        ResolvedSlots resolved;
        resolved.loop = slot.animators;
        TextAnimationSet set;
        set.loop.animators = slot.animators;
        EvalContext c = ctx;
        c.timelineUs = t;
        c.activeWordIndex = active;
        resolveActiveWord(c);
        return evaluateTextAnimation(set, resolved, charFragments(3), charDomains(3), c);
    };

    // pop-overshoot: the active word peaks at 115 % after the attack and is back at 100 % after the release.
    QVERIFY(frameAt("pop-overshoot", 530'000, 1).props[1].scaleX > 1.0);
    QVERIFY(qAbs(frameAt("pop-overshoot", 560'000, 1).props[1].scaleX - 1.15) < 1e-6);
    QVERIFY(qAbs(frameAt("pop-overshoot", 700'000, 1).props[1].scaleX - 1.0) < 1e-6);
    QCOMPARE(frameAt("pop-overshoot", 560'000, 1).props[0].scaleX, 1.0);

    // supersize holds the word at 140 % once the attack is over.
    QVERIFY(qAbs(frameAt("supersize", 800'000, 1).props[1].scaleX - 1.4) < 1e-6);

    // blur-in-accumulate: not-yet-spoken words are hidden, spoken ones are clear and sharp.
    const Frame blur = frameAt("blur-in-accumulate", 1'100'000, 1);
    QVERIFY(blur.props[0].opacity > 0.999);
    QVERIFY(blur.props[1].opacity > 0.999);
    QCOMPARE(blur.props[2].opacity, 0.0);
    QCOMPARE(blur.props[0].blurPx, 0.0);
    const Frame mid = frameAt("blur-in-accumulate", 560'000, 1);
    QVERIFY(mid.props[1].opacity > 0.0 && mid.props[1].opacity < 1.0);
    QVERIFY(mid.props[1].blurPx > 0.0);

    // shake moves only the active word.
    const Frame shake = frameAt("shake", 777'000, 1);
    QCOMPARE(shake.props[0].dx, 0.0);
    QCOMPARE(shake.props[2].dx, 0.0);
    QVERIFY(frameAt("shake", 777'000, 1).props[1].dx == shake.props[1].dx);

    // tracking-tighten starts wide and ends at rest, with the caret.
    const ResolvedPresetSlot tighten = resolvePresetSlot(
        *TextAnimationPresetCatalog::instance().presetForId(QStringLiteral("tracking-tighten")), {}, TextAnimSlotKind::In);
    QCOMPARE(tighten.animators.size(), 2);
    QVERIFY(tighten.caret && tighten.caret->enabled);
    QCOMPARE(tighten.animators[1].props.trackingUnit, TextLengthUnit::Em);
    QVERIFY(tighten.animators[1].props.tracking.value > 0.0);

    // slice / decoder / echo presets resolve to the new props.
    const auto firstProps = [](const char *id, TextAnimSlotKind kind) {
        return resolvePresetSlot(*TextAnimationPresetCatalog::instance().presetForId(QLatin1String(id)), {}, kind)
            .animators.first().props;
    };
    QCOMPARE(firstProps("slice-wipe", TextAnimSlotKind::In).slice.count, 5);
    QVERIFY(firstProps("decoder", TextAnimSlotKind::In).scramble.enabled);
    QVERIFY(!firstProps("echo", TextAnimSlotKind::Loop).echo.rainbow);
    QVERIFY(firstProps("rainbow-echo", TextAnimSlotKind::Loop).echo.rainbow);

    // popline: the Active role carries a sweeping underline and the pop.
    const std::optional<TextPreset> popline = textPresetForId(QStringLiteral("popline"));
    QVERIFY(popline.has_value());
    const WordRoleStyle active = textRoleStyle(popline->style, kRoleActive);
    QVERIFY(active.underline.enabled && active.underline.sweep);
    QCOMPARE(active.emphasisAnimation, QStringLiteral("pop-overshoot"));
    QVERIFY(TextAnimationPresetCatalog::instance().presetForId(active.emphasisAnimation).has_value());
}

// A version 44 file names a text video fill by path. The path of a bin asset becomes a reference to
// it, and a path the bin does not hold keeps playing from where it was.
void CoreTest::textVideoFillMigratesToBinAsset()
{
    drift::Project project;
    drift::MediaAsset media;
    media.id = QStringLiteral("bin-video");
    media.name = QStringLiteral("loop.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/media/loop.mp4");
    project.addAsset(media);

    const auto videoLayer = [](const QString &path) {
        drift::TextShadingLayer layer = drift::solidFillLayer(Qt::white);
        layer.paint.kind = drift::TextPaintKind::Texture;
        layer.paint.texture.source = drift::TextTextureSource::Video;
        layer.paint.texture.path = path;
        return layer;
    };
    drift::Clip clip;
    clip.id = QStringLiteral("text");
    clip.type = drift::ClipType::Text;
    clip.textStyle.layers = {videoLayer(QStringLiteral("/media/loop.mp4")), videoLayer(QStringLiteral("/elsewhere/other.mp4"))};
    drift::Track track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(clip);
    project.tracks() = {track};

    QJsonObject json = project.toJson();
    json.insert(QStringLiteral("version"), 44);
    drift::Project loaded = drift::Project::fromJson(json).value();
    const QList<drift::TextShadingLayer> &layers = loaded.tracks().at(0).clips.at(0).textStyle.layers;
    QCOMPARE(layers.at(0).paint.texture.assetId, QStringLiteral("bin-video"));
    QVERIFY(layers.at(0).paint.texture.path.isEmpty());
    QVERIFY(layers.at(1).paint.texture.assetId.isEmpty());
    QCOMPARE(layers.at(1).paint.texture.path, QStringLiteral("/elsewhere/other.mp4"));
    QCOMPARE(loaded.textureSourcePath(layers.at(0).paint.texture), QStringLiteral("/media/loop.mp4"));
    QCOMPARE(loaded.textureSourcePath(layers.at(1).paint.texture), QStringLiteral("/elsewhere/other.mp4"));

    // The current version round-trips the reference untouched.
    const drift::Project again = drift::Project::fromJson(loaded.toJson()).value();
    QCOMPARE(again.tracks().at(0).clips.at(0).textStyle.layers.at(0).paint.texture.assetId, QStringLiteral("bin-video"));
}

void CoreTest::textVideoFillRoundTrip()
{
    drift::TextShadingLayer layer = drift::solidFillLayer(Qt::white);
    layer.paint.kind = drift::TextPaintKind::Texture;
    layer.paint.texture.path = QStringLiteral("/media/loop.mp4");
    layer.paint.texture.source = drift::TextTextureSource::Video;
    layer.paint.texture.videoOffsetSec = 1.5;
    layer.paint.texture.videoSpeed = 0.5;
    layer.paint.texture.videoLoop = false;
    layer.paint.texture.tile = false;

    const QJsonObject json = drift::textShadingLayerToJson(layer);
    const QJsonObject texture = json.value(QStringLiteral("paint")).toObject().value(QStringLiteral("texture")).toObject();
    QCOMPARE(texture.value(QStringLiteral("source")).toString(), QStringLiteral("video"));
    QCOMPARE(texture.value(QStringLiteral("videoOffset")).toDouble(), 1.5);
    QCOMPARE(texture.value(QStringLiteral("videoSpeed")).toDouble(), 0.5);
    QCOMPARE(texture.value(QStringLiteral("videoLoop")).toBool(true), false);
    const drift::TextShadingLayer back = drift::textShadingLayerFromJson(json).value();
    QCOMPARE(back.paint.texture.source, drift::TextTextureSource::Video);
    QCOMPARE(back.paint.texture.path, QStringLiteral("/media/loop.mp4"));
    QCOMPARE(back.paint.texture.videoOffsetSec, 1.5);
    QCOMPARE(back.paint.texture.videoSpeed, 0.5);
    QVERIFY(!back.paint.texture.videoLoop);
    QVERIFY(drift::videoFillOf(back));
    QCOMPARE(drift::textLayersHash({layer}) == drift::textLayersHash({back}), true);

    // An image texture writes none of the video keys, and a plain fill is not a video fill.
    layer.paint.texture.source = drift::TextTextureSource::Image;
    const QJsonObject still = drift::textShadingLayerToJson(layer).value(QStringLiteral("paint")).toObject()
                                  .value(QStringLiteral("texture")).toObject();
    QVERIFY(!still.contains(QStringLiteral("source")) && !still.contains(QStringLiteral("videoLoop")));
    QVERIFY(!drift::videoFillOf(layer));
    QVERIFY(drift::textLayersHash({layer}) != drift::textLayersHash({back}));
    QVERIFY(drift::videoFillLayerIndices({drift::solidFillLayer(Qt::white)}).isEmpty());
    QCOMPARE(drift::videoFillLayerIndices({drift::solidFillLayer(Qt::white), back}), QList<int>{1});
    drift::TextShadingLayer hidden = back;
    hidden.enabled = false;
    QCOMPARE(drift::videoFillLayerIndices({back, drift::solidFillLayer(Qt::white), hidden, back}), (QList<int>{0, 3}));

    // A bin asset replaces the path, survives the round trip, and is the fill without a path.
    drift::TextShadingLayer bin = back;
    bin.paint.texture.path.clear();
    bin.paint.texture.assetId = QStringLiteral("asset-1");
    const drift::TextShadingLayer binBack = drift::textShadingLayerFromJson(drift::textShadingLayerToJson(bin)).value();
    QCOMPARE(binBack.paint.texture.assetId, QStringLiteral("asset-1"));
    QVERIFY(binBack.paint.texture.path.isEmpty());
    QVERIFY(drift::videoFillOf(binBack));
    QVERIFY(drift::textLayersHash({bin}) != drift::textLayersHash({back}));
    QCOMPARE(drift::videoFillAssetIds({bin, back, drift::solidFillLayer(Qt::white)}), QStringList{QStringLiteral("asset-1")});

    // The knockout panel flag survives the style round trip.
    drift::TextStyle style;
    style.boxEnabled = true;
    style.boxFrame = true;
    style.layers.first().knockout = true;
    const drift::TextStyle loaded = drift::textStyleFromJson(drift::textStyleToJson(style)).value();
    QVERIFY(loaded.boxFrame);
    QVERIFY(loaded.layers.first().knockout);
    QVERIFY(!drift::textStyleFromJson(drift::textStyleToJson(drift::TextStyle{})).value().boxFrame);
}

void CoreTest::textVideoFillTiming()
{
    drift::TextTexture t;
    t.videoOffsetSec = 2.0;
    t.videoSpeed = 2.0;
    QCOMPARE(drift::textVideoSourceUs(t, 1'500'000, 0), qint64(5'000'000));
    QCOMPARE(drift::textVideoSourceUs(t, 0, 0), qint64(2'000'000));
    QCOMPARE(drift::textVideoSourceUs(t, -500'000, 0), qint64(2'000'000));
    // Looping folds into the file's length; holding clamps to its last frame.
    QCOMPARE(drift::textVideoSourceUs(t, 1'500'000, 4'000'000), qint64(1'000'000));
    t.videoLoop = false;
    QCOMPARE(drift::textVideoSourceUs(t, 1'500'000, 4'000'000), qint64(3'999'999));
    QCOMPARE(drift::textVideoSourceUs(t, 100'000, 4'000'000), qint64(2'200'000));
    t.videoSpeed = 0.0;
    QCOMPARE(drift::textVideoSourceUs(t, 1'000'000, 0), qint64(2'010'000));
}

void CoreTest::textVideoFillTransformFitsTheBox()
{
    drift::TextTexture t;
    t.tile = false;
    const QRectF box(100, 100, 200, 100);
    const QSizeF video(400, 400);
    // Cover: a 400x400 video scaled to 200x200 around the box centre (200, 150).
    QTransform m = drift::textVideoFillTransform(t, box, video);
    QCOMPARE(m.map(QPointF(200, 150)), QPointF(0.5, 0.5));
    QCOMPARE(m.map(QPointF(100, 50)), QPointF(0.0, 0.0));
    QCOMPARE(m.map(QPointF(300, 250)), QPointF(1.0, 1.0));
    // Twice the scale halves the visible part of the video.
    t.scale = 2.0;
    m = drift::textVideoFillTransform(t, box, video);
    QCOMPARE(m.map(QPointF(200, 150)), QPointF(0.5, 0.5));
    QCOMPARE(m.map(QPointF(300, 250)), QPointF(0.75, 0.75));
    // A turn of 180 degrees flips the picture about the centre.
    t.scale = 1.0;
    t.angle = 180.0;
    m = drift::textVideoFillTransform(t, box, video);
    const QPointF flipped = m.map(QPointF(100, 50));
    QVERIFY(qAbs(flipped.x() - 1.0) < 1e-9 && qAbs(flipped.y() - 1.0) < 1e-9);
    // Tiled: native pixels from the box's corner.
    t.angle = 0.0;
    t.tile = true;
    m = drift::textVideoFillTransform(t, box, video);
    QCOMPARE(m.map(QPointF(100, 100)), QPointF(0.0, 0.0));
    QCOMPARE(m.map(QPointF(300, 100)), QPointF(0.5, 0.0));
}

void CoreTest::trackingLineAdjust()
{
    TextAnimator track;
    track.selectors = {fullCoverage()};
    track.props.tracking = 10.0;
    ResolvedSlots resolved;
    resolved.in = {track};
    EvalContext ctx = contextAt(0);
    Frame frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(3), charDomains(3), ctx);
    QList<double> dx;
    for (const FragmentProps &p : frame.props)
        dx.append(p.dx);
    VERIFY_LIST(dx, (QList<double>{-10, 0, 10}));

    ctx.alignFactor = 0.0;
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(3), charDomains(3), ctx);
    dx.clear();
    for (const FragmentProps &p : frame.props)
        dx.append(p.dx);
    VERIFY_LIST(dx, (QList<double>{0, 10, 20}));

    // A collapsing typewriter gives a hidden fragment's advance back, so the visible run re-centres.
    TextAnimator type;
    type.selectors = {stagger(100'000, 0)};
    type.props.opacity = 0.0;
    type.props.hasOpacity = true;
    type.collapseHidden = true;
    resolved.in = {type};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(3, 20.0), charDomains(3), contextAt(150'000));
    QVERIFY(frame.collapseHidden);
    QVERIFY(!frame.props[0].hidden && !frame.props[1].hidden && frame.props[2].hidden);
    QCOMPARE(frame.props[0].dx, 10.0);
    QCOMPARE(frame.props[1].dx, 10.0);

    // Line spacing shifts later lines down by the per-line average; the first line stays put.
    QList<FragmentInfo> frags = charFragments(4);
    frags[2].lineIndex = 1;
    frags[3].lineIndex = 1;
    Domains domains = charDomains(4);
    domains.lines = 2;
    TextAnimator spacing;
    spacing.selectors = {fullCoverage()};
    spacing.props.lineSpacing = 8.0;
    resolved.in = {spacing};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, frags, domains, contextAt(0));
    QCOMPARE(frame.props[0].dy, 0.0);
    QCOMPARE(frame.props[1].dy, 0.0);
    QCOMPARE(frame.props[2].dy, 8.0);
    QCOMPARE(frame.props[3].dy, 8.0);
}

void CoreTest::caretTiming()
{
    TextAnimationSet set;
    set.caret.enabled = true;
    set.in.delayUs = 200'000; // the caret's lead: it blinks alone before the first character
    TextAnimator type;
    type.selectors = {stagger(67'000, 0)};
    type.props.opacity = 0.0;
    type.props.hasOpacity = true;
    ResolvedSlots resolved;
    resolved.in = {type};
    const QList<FragmentInfo> frags = charFragments(8);
    const Domains domains = charDomains(8);

    Frame frame = evaluateTextAnimation(set, resolved, frags, domains, contextAt(0));
    QVERIFY(frame.caret.visible);
    QCOMPARE(frame.caret.afterFragment, -1);
    QVERIFY(!frame.isStatic);
    QVERIFY(qFuzzyCompare(frame.caret.widthPx, 0.08 * 64.0));
    QVERIFY(qFuzzyCompare(frame.caret.heightPx, 64.0));
    QCOMPARE(frame.caret.color, QColor(Qt::white));

    frame = evaluateTextAnimation(set, resolved, frags, domains, contextAt(250'000));
    QVERIFY(!frame.caret.visible); // 200 ms on, 300 ms off
    QCOMPARE(frame.caret.afterFragment, 0);

    frame = evaluateTextAnimation(set, resolved, frags, domains, contextAt(600'000));
    QVERIFY(frame.caret.visible);
    QCOMPARE(frame.caret.afterFragment, 5);

    // Gone once the reveal (200 ms lead + 7 × 67 ms) has finished, unless told to stay.
    frame = evaluateTextAnimation(set, resolved, frags, domains, contextAt(1'000'000));
    QVERIFY(!frame.caret.visible);
    set.caret.holdAfterUs = -1;
    frame = evaluateTextAnimation(set, resolved, frags, domains, contextAt(1'000'000));
    QVERIFY(frame.caret.visible);
    QCOMPARE(frame.caret.afterFragment, 7);
}

void CoreTest::animationBoundsCoverTheEnvelope()
{
    TextAnimator slide;
    slide.selectors = {stagger(0, 400'000, TextEaseKind::EaseOut, TextSelectorDomain::All)};
    slide.props.position.y = 0.35;
    slide.props.position.unit = TextLengthUnit::Box;
    slide.props.blur = 24.0;
    slide.props.scaleX = 300.0;
    TextAnimator drift;
    drift.props.tracking = 10.0;
    ResolvedSlots resolved;
    resolved.in = {slide};
    resolved.loop = {drift};
    const Bounds b = animationBounds(resolved, contextAt(0));
    QCOMPARE(b.maxDx, 0.0);
    QVERIFY(std::abs(b.maxDy - 35.0 * 1.15) < 1e-9);
    QCOMPARE(b.maxBlurPx, 24.0);
    QVERIFY(std::abs(b.maxScale - 3.0 * 1.15) < 1e-9);
    QCOMPARE(b.maxTrackingPx, 10.0);

    TextEaseSpec bezier;
    bezier.kind = TextEaseKind::Bezier;
    QCOMPARE(bezier.value(0.0), 0.0);
    QCOMPARE(bezier.value(1.0), 1.0);
    QVERIFY(std::abs(bezier.value(0.5) - 0.5) < 1e-6);
    TextEaseSpec back;
    back.kind = TextEaseKind::Back;
    QVERIFY(back.value(0.8) > 1.0);
    TextEaseSpec smooth;
    smooth.kind = TextEaseKind::Smooth;
    QCOMPARE(smooth.value(0.5), 0.5);
    QVERIFY(smooth.value(0.25) < 0.25);

    // Curves over progress reuse the keyframe track.
    TextAnimParam ramp;
    ramp.curve.setKeyframe(0, 2.0);
    ramp.curve.setKeyframe(kProgressScale, 21.0);
    QVERIFY(std::abs(ramp.at(0.5) - 11.5) < 1e-6);
    QCOMPARE(ramp.maxAbs(), 21.0);
}

void CoreTest::textStyleMigratesFromV6()
{
    // The exact object a version-6 file carries (textStyleToJson before the layer stack).
    const QJsonObject v6{
        {QStringLiteral("fontFamily"), QStringLiteral("Anton")},
        {QStringLiteral("pixelSize"), 72},
        {QStringLiteral("color"), QStringLiteral("#ff102030")},
        {QStringLiteral("fillKind"), QStringLiteral("linearGradient")},
        {QStringLiteral("colorSecondary"), QStringLiteral("#ff0000ff")},
        {QStringLiteral("gradientAngle"), 45.0},
        {QStringLiteral("outlineEnabled"), true},
        {QStringLiteral("outlineWidth"), 5.0},
        {QStringLiteral("outlineColor"), QStringLiteral("#ffff0000")},
        {QStringLiteral("shadowEnabled"), true},
        {QStringLiteral("shadowOffsetX"), 2.0},
        {QStringLiteral("shadowOffsetY"), 6.0},
        {QStringLiteral("shadowBlur"), 12.0},
        {QStringLiteral("shadowOpacity"), 0.7},
        {QStringLiteral("shadowColor"), QStringLiteral("#ff000000")},
        {QStringLiteral("glowEnabled"), false},
        {QStringLiteral("glowColor"), QStringLiteral("#ffffffff")},
        {QStringLiteral("glowRadius"), 20.0},
        {QStringLiteral("glowOpacity"), 0.9},
        {QStringLiteral("animInKind"), QStringLiteral("pop")},
        {QStringLiteral("animInDurationUs"), 350000},
        {QStringLiteral("animInEase"), QStringLiteral("back")},
        {QStringLiteral("animInUnit"), QStringLiteral("word")},
        {QStringLiteral("animInStaggerUs"), 80000},
        {QStringLiteral("animInOrder"), QStringLiteral("centerOut")},
        {QStringLiteral("animOutKind"), QStringLiteral("slideDown")},
        {QStringLiteral("animOutDurationUs"), 250000},
        {QStringLiteral("animOutEase"), QStringLiteral("easeInOut")},
        {QStringLiteral("keyframes"), QJsonObject{{QStringLiteral("outlineWidth"),
                                                   QJsonObject{{QStringLiteral("keyframes"), QJsonArray{QJsonObject{{QStringLiteral("time"), 0}, {QStringLiteral("value"), 5.0}}}}}}}},
    };
    const drift::TextStyle s = drift::textStyleFromJson(v6).value();
    QCOMPARE(s.layers.size(), 4);
    QCOMPARE(s.layers[0].id, QStringLiteral("shadow"));
    QVERIFY(s.layers[0].enabled);
    QCOMPARE(s.layers[0].offsetX, 2.0);
    QCOMPARE(s.layers[0].offsetY, 6.0);
    QCOMPARE(s.layers[0].blur, 12.0);
    QCOMPARE(s.layers[0].opacity, 0.7);
    QCOMPARE(s.layers[1].id, QStringLiteral("glow"));
    QVERIFY(!s.layers[1].enabled); // kept, so switching it on restores the radius
    QCOMPARE(s.layers[1].blur, 20.0);
    QCOMPARE(s.layers[2].id, QStringLiteral("stroke"));
    QVERIFY(s.layers[2].enabled);
    QCOMPARE(s.layers[2].width, 5.0);
    QCOMPARE(s.layers[2].paint.color, QColor(255, 0, 0));
    QCOMPARE(s.layers[3].id, QStringLiteral("fill"));
    QCOMPARE(s.layers[3].paint.kind, drift::TextPaintKind::Gradient);
    QCOMPARE(s.layers[3].paint.gradient.kind, drift::TextGradientKind::Linear);
    QCOMPARE(s.layers[3].paint.gradient.stops.first().color, QColor(16, 32, 48));
    QCOMPARE(s.layers[3].paint.gradient.stops.last().color, QColor(0, 0, 255));
    QCOMPARE(s.layers[3].paint.gradient.angle, 45.0);
    QCOMPARE(s.primaryColor(), QColor(16, 32, 48));
    QCOMPARE(s.animation.in.presetId, QStringLiteral("pop"));
    QCOMPARE(s.animation.in.params.value(QStringLiteral("duration")).scalar, 0.35);
    QCOMPARE(s.animation.in.params.value(QStringLiteral("ease")).text, QStringLiteral("back"));
    QCOMPARE(s.animation.in.params.value(QStringLiteral("unit")).text, QStringLiteral("word"));
    QCOMPARE(s.animation.in.params.value(QStringLiteral("stagger")).scalar, 0.08);
    QCOMPARE(s.animation.in.params.value(QStringLiteral("order")).text, QStringLiteral("centerOut"));
    QCOMPARE(s.animation.out.presetId, QStringLiteral("slide-down"));
    QVERIFY(!s.animation.loop.isActive());
    // The keyframe track followed its field onto the stroke layer.
    QVERIFY(s.keyframes.contains(QStringLiteral("layer.stroke.width")));
    QVERIFY(!s.keyframes.contains(QStringLiteral("outlineWidth")));

    // A Wave entrance was continuous; it becomes the loop slot.
    drift::TextStyle wave = drift::textStyleFromJson(QJsonObject{{QStringLiteral("animInKind"), QStringLiteral("wave")},
                                                                 {QStringLiteral("animInUnit"), QStringLiteral("character")}}).value();
    QVERIFY(!wave.animation.in.isActive());
    QCOMPARE(wave.animation.loop.presetId, QStringLiteral("wave"));
    // Pre-outlineEnabled files: a positive width means on.
    QCOMPARE(drift::textStrokeWidth(drift::textStyleFromJson(QJsonObject{{QStringLiteral("outlineWidth"), 3.0}}).value(), false), 3.0);
    // Nothing at all: one white fill, no animation.
    const drift::TextStyle bare = drift::textStyleFromJson(QJsonObject{{QStringLiteral("pixelSize"), 12}}).value();
    QCOMPARE(bare.layers.size(), 4);
    QCOMPARE(bare.primaryColor(), QColor(Qt::white));
    QVERIFY(!bare.animation.isActive());
}

namespace drift {
QJsonValue substituteTextAnimationParams(const QJsonValue &v, const QMap<QString, VectorSlotValue> &params,
                                         const TextAnimationPreset &preset);
}

void CoreTest::textPresetBoolParamsSubstituteAsBools()
{
    const std::optional<drift::TextAnimationPreset> typewriter =
        drift::TextAnimationPresetCatalog::instance().presetForId(QStringLiteral("typewriter"));
    QVERIFY(typewriter.has_value());
    QMap<QString, drift::VectorSlotValue> params = typewriter->defaultParams();
    params.insert(QStringLiteral("collapse"), drift::VectorSlotValue::fromScalar(1.0));
    params.insert(QStringLiteral("caret"), drift::VectorSlotValue::fromScalar(0.0));

    const QJsonArray animators = drift::substituteTextAnimationParams(typewriter->animators, params, *typewriter).toArray();
    QVERIFY(animators.at(0).toObject().value(QStringLiteral("collapseHidden")).isBool());
    QVERIFY(animators.at(0).toObject().value(QStringLiteral("collapseHidden")).toBool());
    const QJsonObject caret = drift::substituteTextAnimationParams(typewriter->caret, params, *typewriter).toObject();
    QVERIFY(caret.value(QStringLiteral("enabled")).isBool());
    QVERIFY(!caret.value(QStringLiteral("enabled")).toBool());
    // A scalar parameter is still a number.
    QVERIFY(caret.value(QStringLiteral("leadUs")).isDouble());

    const drift::ResolvedPresetSlot slot = drift::resolvePresetSlot(*typewriter, params, drift::TextAnimSlotKind::In);
    QVERIFY(slot.animators.at(0).collapseHidden);
    QVERIFY(!slot.caret || !slot.caret->enabled);
}

void CoreTest::textSolid3dRoundTrip()
{
    // Flat text carries no key, so projects without solid text stay byte-identical.
    drift::TextStyle flat;
    QVERIFY(!drift::textStyleToJson(flat).contains(QStringLiteral("solid3d")));
    QVERIFY(!drift::textStyleFromJson(drift::textStyleToJson(flat)).value().solid3d.enabled);

    drift::TextStyle s;
    s.solid3d.enabled = true;
    s.solid3d.depth = 0.4;
    s.solid3d.bevelSize = 0.05;
    s.solid3d.bevelSegments = 5;
    s.solid3d.bevelProfile = drift::TextBevelProfile::Chamfer;
    s.solid3d.sideColor = QColor(10, 20, 30);
    s.solid3d.metallic = 0.7;
    s.solid3d.roughness = 0.2;
    s.solid3d.lightYaw = -40.0;
    s.solid3d.lightPitch = 35.0;
    s.solid3d.lightIntensity = 1.5;
    s.solid3d.ambient = 0.2;
    const QJsonObject json = drift::textStyleToJson(s);
    QVERIFY(json.contains(QStringLiteral("solid3d")));
    const drift::TextStyle back = drift::textStyleFromJson(json).value();
    QCOMPARE(back.solid3d, s.solid3d);
    // An unset colour stays unset (the darkened front colour), it does not come back black.
    QVERIFY(!back.solid3d.bevelColor.isValid());
    QCOMPARE(back.solid3d.bevelFor(QColor(200, 100, 50)), QColor(200, 100, 50).darker(125));
    QCOMPARE(back.solid3d.sideFor(QColor(200, 100, 50)), QColor(10, 20, 30));

    // Out-of-range values are clamped on read.
    QJsonObject wild = json;
    QJsonObject solid = wild.value(QStringLiteral("solid3d")).toObject();
    solid.insert(QStringLiteral("bevelSegments"), 99);
    solid.insert(QStringLiteral("depth"), -3.0);
    wild.insert(QStringLiteral("solid3d"), solid);
    const drift::TextStyle clamped = drift::textStyleFromJson(wild).value();
    QCOMPARE(clamped.solid3d.bevelSegments, 8);
    QCOMPARE(clamped.solid3d.depth, 0.0);

    // Through a project: written, read, and a flat clip stays flat (loading never turns 3D on).
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("t");
    clip.type = drift::ClipType::Text;
    clip.textStyle = s;
    drift::Track track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(clip);
    project.tracks() = {track};
    const drift::Project loaded = drift::Project::fromJson(project.toJson()).value();
    const drift::Clip &read = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(read.textStyle.solid3d, s.solid3d);
    QVERIFY(!read.layer3d);
    QVERIFY(read.rotationX.isEmpty() && read.rotationY.isEmpty());
}

// A project saved by the previous format has no solid3d key anywhere and loads as flat text.
void CoreTest::textSolid3dFormat45Loads()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("t");
    clip.type = drift::ClipType::Text;
    clip.textContent = QStringLiteral("Hello");
    drift::Track track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(clip);
    project.tracks() = {track};
    QJsonObject json = project.toJson();
    json.insert(QStringLiteral("version"), 45);
    QVERIFY(!QJsonDocument(json).toJson().contains("solid3d"));
    const auto parsed = drift::Project::fromJson(json);
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    const drift::Project &loaded = *parsed;
    const drift::Clip &read = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(read.textContent, QStringLiteral("Hello"));
    QCOMPARE(read.textStyle.solid3d, drift::TextSolid{});
    QVERIFY(!read.textStyle.solid3d.enabled);
    QCOMPARE(loaded.toJson().value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
}

void CoreTest::textStyleV7RoundTrip()
{
    drift::TextStyle s;
    drift::TextShadingLayer fill = drift::solidFillLayer(Qt::white, QStringLiteral("fill"));
    fill.paint.kind = drift::TextPaintKind::Gradient;
    fill.paint.gradient.kind = drift::TextGradientKind::Sweep;
    fill.paint.gradient.stops = {{0.0, Qt::red}, {0.5, Qt::green}, {1.0, Qt::blue}};
    fill.paint.gradient.offsetSpeed = 0.25;
    fill.paint.gradient.repeat = true;
    fill.paint.gradient.space = drift::TextGradientSpace::Word;
    drift::TextShadingLayer sheen = drift::solidFillLayer(Qt::white, QStringLiteral("sheen"));
    sheen.paint.kind = drift::TextPaintKind::Effect;
    sheen.paint.effect.id = QStringLiteral("shine");
    sheen.paint.effect.params.insert(QStringLiteral("speed"), drift::VectorSlotValue::fromScalar(0.7));
    sheen.blend = drift::BlendMode::Screen;
    drift::TextShadingLayer stroke = drift::strokeLayer(3.0, Qt::black, QStringLiteral("stroke"));
    stroke.trimStart = 0.1;
    stroke.trimEnd = 0.9;
    drift::TextShadingLayer extrude = drift::solidFillLayer(QColor(40, 40, 40), QStringLiteral("depth"));
    extrude.kind = drift::TextLayerKind::Extrude;
    extrude.width = 9.0;
    extrude.extrudeSteps = 5;
    s.layers = {extrude, stroke, fill, sheen};
    s.lookId = QStringLiteral("neon");
    s.lookParams.insert(QStringLiteral("glow"), drift::VectorSlotValue::fromScalar(20.0));

    drift::TextAnimator rise;
    drift::TextRangeSelector sel;
    sel.driver = drift::TextSelectorDriver::Curves;
    sel.domain = drift::TextSelectorDomain::Chars;
    sel.shape = drift::TextSelectorShape::RampUp;
    sel.offset.curve.setKeyframe(0, -100.0);
    sel.offset.curve.setKeyframe(drift::kProgressScale, 0.0);
    rise.selectors = {sel};
    rise.props.position.y = 0.4;
    rise.props.position.unit = drift::TextLengthUnit::Em;
    rise.props.opacity = 0.0;
    rise.props.hasOpacity = true;
    rise.props.fillColor = Qt::magenta;
    rise.props.hasFillColor = true;
    rise.props.wipe.enabled = true;
    s.animation.in.animators = {rise};
    s.animation.in.durationUs = 900000;
    s.animation.loop.presetId = QStringLiteral("wave");
    s.animation.loop.periodUs = 1500000;
    s.animation.caret.enabled = true;
    s.animation.caret.shape = drift::TextCaret::Shape::Block;
    s.animation.anchorGrouping = drift::TextAnchorGrouping::Word;

    const QJsonObject json = drift::textStyleToJson(s);
    QVERIFY(json.contains(QStringLiteral("layers")));
    QVERIFY(!json.contains(QStringLiteral("color")));
    const drift::TextStyle back = drift::textStyleFromJson(json).value();
    QCOMPARE(drift::textStyleToJson(back), json);
    QCOMPARE(back.layers.size(), 4);
    QCOMPARE(back.layers[2].paint.gradient.stops.size(), 3);
    QCOMPARE(back.layers[2].paint.gradient.space, drift::TextGradientSpace::Word);
    QCOMPARE(back.layers[3].paint.effect.params.value(QStringLiteral("speed")).scalar, 0.7);
    QCOMPARE(back.layers[1].trimEnd, 0.9);
    QCOMPARE(back.layers[0].extrudeSteps, 5);
    QCOMPARE(back.lookId, QStringLiteral("neon"));
    QCOMPARE(back.animation.in.animators.size(), 1);
    QCOMPARE(back.animation.in.animators[0].selectors[0].shape, drift::TextSelectorShape::RampUp);
    QVERIFY(!back.animation.in.animators[0].selectors[0].offset.isConstant());
    QVERIFY(back.animation.in.animators[0].props.hasFillColor);
    QVERIFY(back.animation.in.animators[0].props.wipe.enabled);
    QCOMPARE(back.animation.in.durationUs, 900000);
    QCOMPARE(back.animation.loop.periodUs, 1500000);
    QCOMPARE(back.animation.caret.shape, drift::TextCaret::Shape::Block);
    QCOMPARE(back.animation.anchorGrouping, drift::TextAnchorGrouping::Word);
    // A constant param is a plain number in the file; a curve is an object.
    const QJsonObject animator = json.value(QStringLiteral("animation")).toObject().value(QStringLiteral("in")).toObject()
                                     .value(QStringLiteral("animators")).toArray().first().toObject();
    QVERIFY(animator.value(QStringLiteral("props")).toObject().value(QStringLiteral("opacity")).isDouble());
    QVERIFY(animator.value(QStringLiteral("selectors")).toArray().first().toObject().value(QStringLiteral("offset")).isObject());
}

// A slot that names a GLSL package keeps "anim:<id>" and its params through JSON, and its progress
// follows the built-in slots: In after the delay, Out before the end, Loop periodic or over the window.
void CoreTest::shaderTextSlotRoundTripsAndTimes()
{
    using namespace drift;
    TextAnimationSlot slot;
    slot.presetId = QStringLiteral("anim:text_glyph_rise");
    slot.params.insert(QStringLiteral("rise"), VectorSlotValue::fromScalar(0.2));
    slot.params.insert(QStringLiteral("ease"), VectorSlotValue::fromText(QStringLiteral("linear")));
    slot.delayUs = secondsToUs(0.5);
    slot.periodUs = secondsToUs(2.0);
    QVERIFY(isShaderTextAnimationId(slot.presetId));
    QVERIFY(!isShaderTextAnimationId(QStringLiteral("fade")));
    QCOMPARE(shaderTextAnimationPackageId(slot.presetId), QStringLiteral("text_glyph_rise"));

    const TextAnimationSlot back = textAnimationSlotFromJson(textAnimationSlotToJson(slot)).value();
    QCOMPARE(back.presetId, slot.presetId);
    QCOMPARE(back.params.value(QStringLiteral("rise")).scalar, 0.2);
    QCOMPARE(back.params.value(QStringLiteral("ease")).text, QStringLiteral("linear"));
    QCOMPARE(back.delayUs, slot.delayUs);
    QCOMPARE(back.periodUs, slot.periodUs);

    const TimeUs start = secondsToUs(10.0);
    const TimeUs window = secondsToUs(6.0);
    const TimeUs dflt = secondsToUs(1.0);
    const auto at = [&](TextAnimSlotKind kind, double seconds) {
        return shaderTextSlotProgress(kind, slot, dflt, start, window, start + secondsToUs(seconds));
    };
    // In: held at 0 through the delay, then over the default 1 s, then nothing left to draw.
    QCOMPARE(*at(TextAnimSlotKind::In, 0.0), 0.0);
    QVERIFY(qAbs(*at(TextAnimSlotKind::In, 1.0) - 0.5) < 1e-9);
    QVERIFY(!at(TextAnimSlotKind::In, 1.5));
    // Out: not started until its duration (plus delay) before the end, then 0 -> 1.
    QVERIFY(!at(TextAnimSlotKind::Out, 4.0));
    QVERIFY(qAbs(*at(TextAnimSlotKind::Out, 5.0) - 0.5) < 1e-9);
    QCOMPARE(*at(TextAnimSlotKind::Out, 6.0), 1.0);
    // Loop: the phase of the 2 s period, and one pass over the whole window when the period is 0.
    QVERIFY(qAbs(*at(TextAnimSlotKind::Loop, 3.5) - 0.75) < 1e-9);
    slot.periodUs = 0;
    slot.params.insert(QStringLiteral("period"), VectorSlotValue::fromScalar(0.0));
    QVERIFY(qAbs(*at(TextAnimSlotKind::Loop, 3.0) - 0.5) < 1e-9);
    slot.enabled = false;
    QVERIFY(!at(TextAnimSlotKind::Loop, 3.0));
}

void CoreTest::textAnimationPresetsAreWellFormed()
{
    using namespace drift;
    const QList<TextAnimationPreset> presets = TextAnimationPresetCatalog::instance().presets();
    QVERIFY(presets.size() >= 11);
    QSet<QString> ids;
    for (const TextAnimationPreset &preset : presets) {
        QVERIFY2(!ids.contains(preset.id), qPrintable(preset.id));
        ids.insert(preset.id);
        QVERIFY(!preset.label.isEmpty());
        QVERIFY(!preset.slotKinds.isEmpty());
        const bool reveal = preset.supportsSlot(TextAnimSlotKind::In) || preset.supportsSlot(TextAnimSlotKind::Out);
        if (reveal) {
            for (const char *key : {"duration", "stagger", "unit", "order", "ease"})
                QVERIFY2(preset.param(QLatin1String(key)), qPrintable(preset.id + QLatin1String(": ") + QLatin1String(key)));
        }
        for (TextAnimSlotKind kind : preset.slotKinds) {
            const ResolvedPresetSlot resolved = resolvePresetSlot(preset, {}, kind);
            QVERIFY2(resolved.valid && !resolved.animators.isEmpty(), qPrintable(preset.id));
            // Every reference resolved: the JSON has no "{...}" strings left once substituted.
            for (const TextAnimator &a : resolved.animators)
                QVERIFY2(!QJsonDocument(textAnimatorToJson(a)).toJson().contains("{unit}"), qPrintable(preset.id));
        }
    }
    for (const char *id : {"fade", "slide-up", "slide-down", "slide-left", "slide-right", "pop", "blur-in", "typewriter",
                           "rise", "bounce", "wave", "glitch-in", "flip", "squash", "flicker-in", "sway", "skew-slide",
                           "pop-overshoot", "supersize", "blur-in-accumulate", "rise-by-line", "tracking-tighten", "shake",
                           "slice-wipe", "decoder", "echo", "rainbow-echo", "neon-flicker", "neon-flicker-in"})
        QVERIFY2(ids.contains(QLatin1String(id)), id);

    // Out mirrors the displacement so an exit leaves the way its entrance arrived.
    const TextAnimationPreset slideUp = *TextAnimationPresetCatalog::instance().presetForId(QStringLiteral("slide-up"));
    const ResolvedPresetSlot in = resolvePresetSlot(slideUp, {}, TextAnimSlotKind::In);
    const ResolvedPresetSlot out = resolvePresetSlot(slideUp, {}, TextAnimSlotKind::Out);
    QCOMPARE(in.animators[0].props.position.y.value, 0.35);
    QCOMPARE(out.animators[0].props.position.y.value, -0.35);
    // A param override reaches the recipe, typed.
    QMap<QString, VectorSlotValue> params;
    params.insert(QStringLiteral("unit"), VectorSlotValue::fromText(QStringLiteral("character")));
    params.insert(QStringLiteral("stagger"), VectorSlotValue::fromScalar(0.05));
    const ResolvedPresetSlot chars = resolvePresetSlot(slideUp, params, TextAnimSlotKind::In);
    QCOMPARE(chars.animators[0].selectors[0].domain, TextSelectorDomain::CharsExcludingSpaces);
    QCOMPARE(chars.animators[0].selectors[0].staggerUs, 50000);
    // The typewriter's caret comes with the preset and sets the slot's lead delay.
    params.clear();
    params.insert(QStringLiteral("caret"), VectorSlotValue::fromScalar(1.0));
    const ResolvedPresetSlot typed = resolvePresetSlot(
        *TextAnimationPresetCatalog::instance().presetForId(QStringLiteral("typewriter")), params, TextAnimSlotKind::In);
    QVERIFY(typed.caret && typed.caret->enabled);
    QCOMPARE(typed.delayUs, 200000);
    QCOMPARE(typed.animators[0].selectors[0].durationUs, 0);
    // A curve-driven In (no selectors) reads its length from the duration param and ends settled.
    const ResolvedPresetSlot flicker = resolvePresetSlot(
        *TextAnimationPresetCatalog::instance().presetForId(QStringLiteral("flicker-in")), {}, TextAnimSlotKind::In);
    QCOMPARE(flicker.durationUs, 900000);
    QVERIFY(flicker.animators[0].selectors.isEmpty());
    QCOMPARE(flicker.animators[0].props.opacity.at(0.0), 0.0);
    QCOMPARE(flicker.animators[0].props.opacity.at(0.19), 0.0);
    QCOMPARE(flicker.animators[0].props.opacity.at(1.0), 100.0);
}

// Every legacy kind renders the same numbers through the engine as TextRaster::applyAnimation
// did (formulas copied here, since that file is gone).
void CoreTest::legacyTextAnimationParity()
{
    using namespace drift;
    using namespace drift::textanim;
    struct Legacy
    {
        const char *kind;
        double dx, dy, scale, opacity, blur; // at settled = 0.25 with a linear ease, box 400×100
    };
    const double a = 0.25, away = 0.75, travelX = 0.35 * 400.0, travelY = 0.35 * 100.0;
    const Legacy expected[] = {
        {"fade", 0, 0, 1, a, 0},
        {"slideUp", 0, away * travelY, 1, a, 0},
        {"slideDown", 0, -away * travelY, 1, a, 0},
        {"slideLeft", away * travelX, 0, 1, a, 0},
        {"slideRight", -away * travelX, 0, 1, a, 0},
        {"pop", 0, 0, 0.6 + 0.4 * a, a, 0},
        {"blur", 0, 0, 1, a, away * 24.0},
        {"rise", 0, away * travelY, 0.9 + 0.1 * a, a, 0},
    };
    for (const Legacy &e : expected) {
        TextAnimationSet set;
        set.in = legacyTextAnimationSlot(QLatin1String(e.kind), 400000, QStringLiteral("linear"), QStringLiteral("block"),
                                         60000, QStringLiteral("forward"));
        const ResolvedTextAnimation anim = resolveTextAnimation(set);
        QVERIFY2(!anim.resolved.in.isEmpty(), e.kind);
        EvalContext ctx;
        ctx.windowStartUs = 0;
        ctx.windowDurationUs = 2'000'000;
        ctx.timelineUs = 100'000; // settled 0.25 of 400 ms
        ctx.boxWidthPx = 400;
        ctx.boxHeightPx = 100;
        ctx.emPx = 64;
        QList<FragmentInfo> frags(3);
        Domains domains;
        domains.chars = domains.nonSpaceChars = domains.words = 3;
        domains.lines = 1;
        const Frame frame = evaluateTextAnimation(anim.set, anim.resolved, frags, domains, ctx);
        const QString why = QStringLiteral("%1: dx %2 dy %3 scale %4 opacity %5 blur %6")
                                .arg(QLatin1String(e.kind)).arg(frame.block.dx).arg(frame.block.dy)
                                .arg(frame.block.scale).arg(frame.block.opacity).arg(frame.block.blurPx);
        QVERIFY2(qAbs(frame.block.dx - e.dx) < 1e-6, qPrintable(why));
        QVERIFY2(qAbs(frame.block.dy - e.dy) < 1e-6, qPrintable(why));
        QVERIFY2(qAbs(frame.block.scale - e.scale) < 1e-6, qPrintable(why));
        QVERIFY2(qAbs(frame.block.opacity - e.opacity) < 1e-6, qPrintable(why));
        QVERIFY2(qAbs(frame.block.blurPx - e.blur) < 1e-6, qPrintable(why));
        // Whole-block kinds leave the fragments alone.
        QCOMPARE(frame.props[0].opacity, 1.0);
    }

    // Per-word stagger lands on the fragments instead; the block stays put.
    TextAnimationSet words;
    words.in = legacyTextAnimationSlot(QStringLiteral("fade"), 200000, QStringLiteral("linear"), QStringLiteral("word"),
                                       100000, QStringLiteral("forward"));
    const ResolvedTextAnimation anim = resolveTextAnimation(words);
    EvalContext ctx;
    ctx.windowDurationUs = 2'000'000;
    ctx.timelineUs = 150'000;
    QList<FragmentInfo> frags(4);
    for (int i = 0; i < 4; ++i) {
        frags[i].charIndex = frags[i].nonSpaceIndex = frags[i].wordIndex = i;
        frags[i].advance = 20;
    }
    Domains domains;
    domains.chars = domains.nonSpaceChars = domains.words = 4;
    domains.lines = 1;
    const Frame frame = evaluateTextAnimation(anim.set, anim.resolved, frags, domains, ctx);
    QCOMPARE(frame.block.opacity, 1.0);
    QVERIFY(qAbs(frame.props[0].opacity - 0.75) < 1e-6);
    QVERIFY(qAbs(frame.props[1].opacity - 0.25) < 1e-6);
    QCOMPARE(frame.props[2].opacity, 0.0);

    // Bounce: opacity ramps in a quarter of the duration, the position bounces in.
    TextAnimationSet bounce;
    bounce.in = legacyTextAnimationSlot(QStringLiteral("bounce"), 400000, QStringLiteral("easeOut"), QStringLiteral("block"),
                                        60000, QStringLiteral("forward"));
    const ResolvedTextAnimation b = resolveTextAnimation(bounce);
    ctx.timelineUs = 40'000; // settled 0.1
    ctx.boxHeightPx = 100;
    const Frame bf = evaluateTextAnimation(b.set, b.resolved, frags, domains, ctx);
    QVERIFY(qAbs(bf.block.opacity - 0.4) < 1e-6);
    QVERIFY(bf.block.dy > 0.0);
}

void CoreTest::textKeyframeKeysAreDynamic()
{
    using namespace drift;
    TextStyle s;
    QStringList keys = textKeyframeProperties(s);
    QVERIFY(keys.contains(QStringLiteral("pixelSize")));
    QVERIFY(keys.contains(QStringLiteral("layer.fill.color.r")));
    QVERIFY(!keys.contains(QStringLiteral("layer.fill.gradient.angle")));
    TextShadingLayer *fill = firstTextLayerOfKind(s.layers, TextLayerKind::Fill, false);
    fill->paint.kind = TextPaintKind::Gradient;
    keys = textKeyframeProperties(s);
    QVERIFY(keys.contains(QStringLiteral("layer.fill.gradient.angle")));
    QVERIFY(keys.contains(QStringLiteral("layer.fill.gradient.offset")));
    QVERIFY(keys.contains(QStringLiteral("layer.fill.gradient.stop.1.pos")));
    QVERIFY(!keys.contains(QStringLiteral("layer.fill.color.r")));
    s.layers.prepend(shadowLayer(Qt::black, 0, 4, 8, 0.6, QStringLiteral("sh")));
    QVERIFY(textKeyframeProperties(s).contains(QStringLiteral("layer.sh.blur")));
    QVERIFY(textKeyframeProperties(s).contains(QStringLiteral("layer.sh.spread")));
    TextShadingLayer effect = solidFillLayer(Qt::white, QStringLiteral("fx"));
    effect.paint.kind = TextPaintKind::Effect;
    effect.paint.effect.id = QStringLiteral("shine");
    effect.paint.effect.params.insert(QStringLiteral("speed"), VectorSlotValue::fromScalar(0.5));
    s.layers.append(effect);
    QVERIFY(textKeyframeProperties(s).contains(QStringLiteral("layer.fx.effect.speed")));

    double v = 0;
    QVERIFY(setTextStyleScalar(s, QStringLiteral("layer.sh.blur"), 12.0));
    QVERIFY(textStyleScalar(s, QStringLiteral("layer.sh.blur"), &v));
    QCOMPARE(v, 12.0);
    QVERIFY(setTextStyleScalar(s, QStringLiteral("layer.fill.gradient.offset"), 0.5));
    QCOMPARE(findTextLayer(s.layers, QStringLiteral("fill"))->paint.gradient.offset, 0.5);
    QVERIFY(setTextStyleScalar(s, QStringLiteral("layer.fx.effect.speed"), 2.0));
    QCOMPARE(s.layers.last().paint.effect.params.value(QStringLiteral("speed")).scalar, 2.0);
    QVERIFY(!setTextStyleScalar(s, QStringLiteral("layer.nope.blur"), 1.0));
    QVERIFY(!setTextStyleScalar(s, QStringLiteral("layer.sh.gradient.angle"), 1.0));
    // Legacy aliases resolve only when the layer they name exists.
    QCOMPARE(textKeyframeCanonicalKey(QStringLiteral("shadowBlur"), s), QString());
    s.layers[0].id = QStringLiteral("shadow");
    QCOMPARE(textKeyframeCanonicalKey(QStringLiteral("shadowBlur"), s), QStringLiteral("layer.shadow.blur"));
    QCOMPARE(textKeyframeLabel(QStringLiteral("layer.shadow.blur"), s), QStringLiteral("Shadow · Blur"));
    QCOMPARE(textKeyframeLabel(QStringLiteral("pixelSize"), s), QStringLiteral("Text size"));
    s.layers.append(strokeLayer(1, Qt::black, QStringLiteral("s1")));
    s.layers.append(strokeLayer(2, Qt::black, QStringLiteral("s2")));
    QCOMPARE(textKeyframeLabel(QStringLiteral("layer.s2.width"), s), QStringLiteral("Stroke 2 · Width"));
}

void CoreTest::textLooksRegenerate()
{
    using namespace drift;
    QVERIFY(textLookForId(QStringLiteral("echo")));
    QVERIFY(!textLookForId(QStringLiteral("nope")));
    TextStyle s;
    setSolidFill(s, QColor(200, 30, 30));
    QMap<QString, VectorSlotValue> params;
    params.insert(QStringLiteral("count"), VectorSlotValue::fromScalar(3));
    QVERIFY(applyTextLook(s, QStringLiteral("echo"), params));
    QCOMPARE(s.lookId, QStringLiteral("echo"));
    QCOMPARE(s.layers.size(), 4); // 3 echoes + the fill
    QCOMPARE(s.layers.last().kind, TextLayerKind::Fill);
    QCOMPARE(s.primaryColor(), QColor(200, 30, 30));
    params.insert(QStringLiteral("count"), VectorSlotValue::fromScalar(2));
    QVERIFY(applyTextLook(s, QStringLiteral("echo"), params));
    QCOMPARE(s.layers.size(), 3);
    QVERIFY(applyTextLook(s, QStringLiteral("neon"), {}));
    QCOMPARE(firstTextLayerOfKind(s.layers, TextLayerKind::Glow, true) != nullptr, true);
    QVERIFY(applyTextLook(s, QStringLiteral("hollow"), {}));
    QVERIFY(!firstTextLayerOfKind(s.layers, TextLayerKind::Fill, true));
    QVERIFY(firstTextLayerOfKind(s.layers, TextLayerKind::Stroke, true));
    QVERIFY(applyTextLook(s, QStringLiteral("gradient"), {}));
    QCOMPARE(firstTextLayerOfKind(s.layers, TextLayerKind::Fill, true)->paint.kind, TextPaintKind::Gradient);
    QVERIFY(applyTextLook(s, QStringLiteral("background"), {}));
    QVERIFY(s.boxEnabled);
    QVERIFY(!applyTextLook(s, QStringLiteral("nope"), {}));
    QVERIFY(textGradientPresets().size() >= 10);
    QVERIFY(textShaderEffectSpecs().size() == 6);
}

void CoreTest::lottieTextImport()
{
    using namespace drift;
    QFile fixture(QStringLiteral(DRIFT_TEST_DATA_DIR "/text-animations/lottie-text-animator.json"));
    QVERIFY2(fixture.open(QIODevice::ReadOnly), qPrintable(fixture.fileName()));
    const QByteArray json = fixture.readAll();

    const lottie::TextImportReport report = lottie::inspectLottieText(json);
    QVERIFY(report.ok);
    QCOMPARE(report.layers.size(), 1);
    QCOMPARE(report.layers[0].name, QStringLiteral("Fade Up By Characters"));
    QCOMPARE(report.layers[0].animatorCount, 1); // the expression selector's animator is dropped
    QVERIFY(!report.layers[0].unsupported.isEmpty());

    QStringList warnings;
    const auto preset = lottie::importLottieTextPreset(json, {}, &warnings);
    QVERIFY2(preset.has_value(), preset ? "" : qPrintable(preset.error()));
    QCOMPARE(preset->id, QStringLiteral("fade-up-by-characters"));
    QCOMPARE(preset->category, QStringLiteral("imported"));
    QVERIFY(preset->slotKinds.contains(TextAnimSlotKind::In)); // away at the start, at rest at the end
    QVERIFY(warnings.join(QLatin1Char('\n')).contains(QStringLiteral("expression")));
    QVERIFY(warnings.join(QLatin1Char('\n')).contains(QStringLiteral("3D rotation")));
    QCOMPARE(preset->params.size(), 1);
    QCOMPARE(preset->params[0].id, QStringLiteral("duration"));
    QCOMPARE(preset->params[0].defaultValue.scalar, 1.0);

    const ResolvedPresetSlot resolved = resolvePresetSlot(*preset, {}, TextAnimSlotKind::In);
    QVERIFY(resolved.valid);
    QCOMPARE(resolved.animators.size(), 1);
    QCOMPARE(resolved.durationUs, 1'000'000);
    const TextAnimator &a = resolved.animators[0];
    QCOMPARE(a.selectors.size(), 1);
    QCOMPARE(a.selectors[0].driver, TextSelectorDriver::Curves);
    QCOMPARE(a.selectors[0].shape, TextSelectorShape::Square);
    QCOMPARE(a.selectors[0].domain, TextSelectorDomain::Chars);
    QVERIFY(!a.selectors[0].offset.isConstant());
    QVERIFY(qAbs(a.selectors[0].offset.at(0.0)) < 1e-6);
    QVERIFY(qAbs(a.selectors[0].offset.at(1.0) + 100.0) < 1e-6);
    // Lottie's eased handles became relative tangents. The fixture's easing is symmetric, so the
    // midpoint is still linear; the quarter points are where a linearized curve would differ.
    QVERIFY(qAbs(a.selectors[0].offset.at(0.25) + 10.59) < 0.5);
    QVERIFY(qAbs(a.selectors[0].offset.at(0.75) + 89.41) < 0.5);
    QVERIFY(a.props.hasOpacity);
    QCOMPARE(a.props.opacity.value, 0.0);
    QCOMPARE(a.props.position.y.value, 40.0);
    QCOMPARE(a.props.position.unit, TextLengthUnit::Px);

    // Round-trips through the preset file format that the user library uses.
    const auto back = TextAnimationPreset::fromJson(preset->toJson());
    QVERIFY2(back.has_value(), back ? "" : qPrintable(back.error()));
    QCOMPARE(back->params.size(), 1);
    QCOMPARE(back->animators.size(), 1);
    QCOMPARE(resolvePresetSlot(*back, {}, TextAnimSlotKind::In).animators[0].selectors[0].shape, TextSelectorShape::Square);

    // Not a text document at all.
    const auto notText = lottie::importLottieTextPreset("{\"layers\":[]}", {}, &warnings);
    QVERIFY(!notText.has_value());
    QVERIFY(!notText.error().isEmpty());
}
