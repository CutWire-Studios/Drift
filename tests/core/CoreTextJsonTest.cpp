#include <QtTest>

#include "core/project/ProjectJson.h"
#include "core/project/sources/SourcesJson.h"
#include "core/tracking/TrackingJson.h"
#include "core/text/TextJson.h"
#include "core/animation/Keyframe.h"
#include "core/project/Project.h"
#include "core/project/SaveFileJson.h"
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

void CoreTest::textJsonKeepsItsBytes()
{
    // What the QJsonObject writers produced before the Glaze meta: the same keys, in the order
    // QJsonObject sorted them, so a v48 file diffs against v47 only where the shape changed.
    const QByteArray defaultStyle = R"X({"accent":{"color":"#ffffd640","colorEnabled":false,"highlight":{"color":"#ffe62828","enabled":false,"padding":6,"radius":4},"n":2,"outlineColor":"#ff000000","outlineEnabled":false,"outlineWidth":0,"phase":0,"rule":"none","sizeScale":1},"align":"center","animation":{},"boxColor":"#80000000","boxEnabled":false,"boxFrame":false,"boxPadding":8,"boxRadius":0,"fontFamily":"Inter","fontWeight":700,"italic":false,"layers":[{"blend":"normal","blur":0,"enabled":true,"id":"fill","kind":"fill","offsetX":0,"offsetY":0,"opacity":1,"paint":{"color":"#ffffffff","kind":"solid"},"scope":"all","spread":0,"width":2}],"letterSpacing":0,"lineHeight":1.2,"packId":"","pathBend":0,"pixelSize":64,"strikethroughEnabled":false,"textCase":"none","underlineColor":"#ffe62828","underlineEnabled":false,"underlineOffset":4,"underlineWidth":6,"valign":"center","wordHighlight":{"color":"#ffe62828","enabled":false,"padding":6,"radius":4},"wordWrap":true})X";
    QCOMPARE(drift::json::write(drift::TextStyle{}), defaultStyle);
    QCOMPARE(QJsonDocument(drift::textStyleToJson(drift::TextStyle{})).toJson(QJsonDocument::Compact), defaultStyle);

    const QJsonObject legacyLayer = QJsonDocument::fromJson(
        R"X({"kind":"stroke","strokeOutside":false,"width":4,"cap":"butt","miterLimit":500,"sketchLength":2,"sketchBoilFrames":99,"knockout":true,"trimStart":0.2,"trimEnd":0.8})X").object();
    QCOMPARE(drift::textShadingLayerToJson(drift::textShadingLayerFromJson(legacyLayer).value()),
             QJsonDocument::fromJson(R"X({"blend":"normal","blur":0,"cap":"butt","dash":"solid","dashOffset":0,"enabled":true,"id":"","join":"round","kind":"stroke","knockout":true,"miterLimit":100,"offsetX":0,"offsetY":0,"opacity":1,"paint":{"color":"#ffffffff","kind":"solid"},"scope":"all","sketchBoilFrames":24,"sketchDeviation":0,"sketchLength":2,"sketchSeed":0,"spread":0,"strokeAlign":"center","trimEnd":0.8,"trimStart":0.2,"width":4})X").object());

    const QJsonObject legacyAnimator = QJsonDocument::fromJson(
        R"X({"selectors":[{"driver":"wiggle","domain":"lines","order":"random"}],"props":{"position":{"x":5,"y":{"value":1,"curve":{"keyframes":[{"timeUs":0,"value":1}]}},"unit":"em","maxPx":3},"scale":200,"trackingUnit":"box","slice":{"count":3},"scramble":{"charset":"ab"}},"name":"n"})X").object();
    QCOMPARE(drift::textAnimatorToJson(drift::textAnimatorFromJson(legacyAnimator).value()),
             QJsonDocument::fromJson(R"X({"name":"n","props":{"position":{"maxPx":3,"unit":"em","x":5,"y":{"curve":{"keyframes":[{"timeUs":0,"value":1}]},"value":1}},"scaleX":200,"scaleY":200,"scramble":{"charset":"ab","enabled":true,"rateHz":20},"slice":{"angleDeg":0,"count":3,"enabled":true,"offsetPx":120},"trackingUnit":"box"},"selectors":[{"domain":"line","driver":"wiggle","wave":"sine"}]})X").object());

    const auto sorted = [](const QByteArray &bytes) { return QJsonDocument::fromJson(bytes).toJson(QJsonDocument::Compact) == bytes; };
    for (const drift::TextPreset &preset : drift::textPresets())
        QVERIFY2(sorted(drift::json::write(preset.style)), qPrintable(preset.id));
    for (const drift::TextAnimationPreset &preset : drift::TextAnimationPresetCatalog::instance().presets()) {
        for (const drift::TextAnimSlotKind kind : {drift::TextAnimSlotKind::In, drift::TextAnimSlotKind::Out, drift::TextAnimSlotKind::Loop}) {
            for (const drift::TextAnimator &animator : drift::resolvePresetSlot(preset, {}, kind).animators)
                QVERIFY2(sorted(drift::json::write(animator)), qPrintable(preset.id));
        }
    }
}
void CoreTest::textLegacySlicesMigrateInPlace()
{
    using drift::json::Generic;
    const auto parse = [](const char *text) { return *drift::json::parseGeneric(QByteArray(text)); };
    const auto twice = [](auto slice, Generic doc) {
        slice(doc);
        const QByteArray once = drift::json::writeGeneric(doc);
        slice(doc);
        return std::pair(doc, once == drift::json::writeGeneric(doc));
    };

    // T5-T9: strokeOutside, "centre", "dashDot", "mitre" and the "character" gradient space.
    {
        const auto [layer, idempotent] = twice(drift::migrateTextShadingLayerJson,
            parse(R"X({"kind":"stroke","strokeOutside":false,"dash":"dashDot","join":"mitre","paint":{"kind":"gradient","gradient":{"space":"character"}}})X"));
        QVERIFY(idempotent);
        const auto read = drift::json::readGeneric<drift::TextShadingLayer>(layer);
        QVERIFY2(read.has_value(), qPrintable(read ? "" : read.error()));
        QCOMPARE(read->strokeAlign, drift::StrokeAlign::Center);
        QCOMPARE(read->dash, drift::StrokeDash::DashDot);
        QCOMPARE(read->join, drift::StrokeJoin::Miter);
        QCOMPARE(read->paint.gradient.space, drift::TextGradientSpace::Glyph);
        const auto centre = twice(drift::migrateTextShadingLayerJson, parse(R"X({"kind":"stroke","strokeAlign":"centre"})X"));
        QCOMPARE(drift::json::readGeneric<drift::TextShadingLayer>(centre.first)->strokeAlign, drift::StrokeAlign::Center);
        const auto outward = twice(drift::migrateTextShadingLayerJson, parse(R"X({"kind":"stroke"})X"));
        QCOMPARE(drift::json::readGeneric<drift::TextShadingLayer>(outward.first)->strokeAlign, drift::StrokeAlign::Outside);
    }

    // T10-T14 and the numeric bools of preset substitution.
    {
        const auto [animator, idempotent] = twice(drift::migrateTextAnimatorJson, parse(R"X({
            "enabled":1,"collapseHidden":0,
            "selectors":[
              {"driver":"stagger","domain":"chars","ease":"cubic-bezier(0.1,0.2,0.3,0.4)"},
              {"driver":"stagger","domain":"words"},
              {"driver":"stagger","domain":"all"},
              {"driver":"karaoke"},
              {"driver":"karaoke","pulse":1,"accumulate":0},
              {"driver":"curves","units":"index","start":{"value":1,"curve":{"interpolation":"hold","keyframes":[{"timeUs":0,"value":1},{"timeUs":5,"value":2}]}}}],
            "props":{"scale":50,"wipe":{"angleDeg":3},"echo":{"count":2,"rainbow":1},"particles":{"additive":1,"textColor":0},"scramble":{}}})X"));
        QVERIFY(idempotent);
        const auto read = drift::json::readGeneric<drift::TextAnimator>(animator);
        QVERIFY2(read.has_value(), qPrintable(read ? "" : read.error()));
        QVERIFY(read->enabled);
        QVERIFY(!read->collapseHidden);
        QCOMPARE(read->selectors.size(), 6);
        QCOMPARE(read->selectors.at(0).domain, drift::TextSelectorDomain::CharsExcludingSpaces);
        QCOMPARE(read->selectors.at(0).ease.kind, drift::TextEaseKind::Bezier);
        QCOMPARE(read->selectors.at(0).ease.c2, QPointF(0.3, 0.4));
        QCOMPARE(read->selectors.at(1).domain, drift::TextSelectorDomain::Words);
        QCOMPARE(read->selectors.at(2).domain, drift::TextSelectorDomain::All);
        QVERIFY(!read->selectors.at(3).pulse);
        QVERIFY(read->selectors.at(4).pulse);
        QVERIFY(!read->selectors.at(4).accumulate);
        // An index selector with no `end` runs to the end of the text, not to 100.
        QCOMPARE(read->selectors.at(5).end.value, drift::kTextSelectorIndexEnd);
        QVERIFY(!read->selectors.at(5).start.curve.keyframes().isEmpty());
        QCOMPARE(read->props.scaleX.value, 50.0);
        QCOMPARE(read->props.scaleY.value, 50.0);
        QVERIFY(read->props.wipe.enabled);
        QVERIFY(read->props.echo.enabled);
        QVERIFY(read->props.echo.rainbow);
        QVERIFY(read->props.particles.enabled);
        QVERIFY(read->props.particles.additive);
        QVERIFY(!read->props.particles.textColor);
        QVERIFY(!read->props.scramble.enabled);

        // An out-of-range CSS ease was always the default ease.
        Generic ease = parse(R"X("cubic-bezier(2,0,1,1)")X");
        drift::migrateTextEaseJson(ease);
        QCOMPARE(drift::json::readGeneric<drift::TextEaseSpec>(ease)->kind, drift::TextEaseKind::EaseOut);
    }

    // T1-T4: a version-6 style becomes the layer stack, and its keyframe keys follow their fields.
    {
        const auto [style, idempotent] = twice(drift::migrateTextStyleJson, parse(R"X({
            "bold":false,"outlineWidth":3,"color":"#ff102030","animInKind":"slideUp","animInDurationUs":500000,
            "keyframes":{"outlineWidth":{"keyframes":[{"timeUs":0,"value":1}],"interpolation":"hold"},"shadowBlur":{"keyframes":[{"timeUs":0,"value":2}]},"nothing":{"keyframes":[]}}})X"));
        QVERIFY(idempotent);
        const auto read = drift::json::readGeneric<drift::TextStyle>(style);
        QVERIFY2(read.has_value(), qPrintable(read ? "" : read.error()));
        QCOMPARE(read->fontWeight, 400);
        QCOMPARE(read->layers.size(), 4);
        QCOMPARE(read->animation.in.presetId, QStringLiteral("slide-up"));
        QVERIFY(read->keyframes.contains(QStringLiteral("layer.stroke.width")));
        QVERIFY(read->keyframes.contains(QStringLiteral("layer.shadow.blur")));
        QCOMPARE(read->keyframes.size(), 2);
    }
}
void CoreTest::textStyleKeepsEmptyLayersFromV48()
{
    // The editor can delete the last layer, so a v48 file may hold none and must keep it that way.
    const QByteArray emptied = R"X({"layers":[],"pixelSize":40})X";
    const auto v48 = drift::json::readTolerant<drift::TextStyle>(emptied);
    QVERIFY(v48.has_value());
    QVERIFY(v48->layers.isEmpty());
    QVERIFY(drift::json::write(*v48).contains("\"layers\":[]"));

    // Every reader before v48 turned that into one white fill, and the migration keeps doing so.
    const drift::TextStyle old = drift::textStyleFromJson(QJsonDocument::fromJson(emptied).object()).value();
    QCOMPARE(old.layers.size(), 1);
    QCOMPARE(old.primaryColor(), QColor(Qt::white));
    QCOMPARE(old.pixelSize, 40);
}
void CoreTest::textAnimationVariantsRoundTrip()
{
    QCOMPARE(drift::json::write(drift::TextAnimParam(5.0)), QByteArray("5"));
    drift::TextAnimParam animated(2.0);
    animated.curve.setKeyframe(0, 1.0);
    const QByteArray curve = drift::json::write(animated);
    QCOMPARE(curve, QByteArray(R"X({"curve":{"keyframes":[{"timeUs":0,"value":1}]},"value":2})X"));
    const auto back = drift::json::read<drift::TextAnimParam>(curve);
    QVERIFY(back.has_value());
    QCOMPARE(back->value, 2.0);
    QVERIFY(!back->isConstant());
    QCOMPARE(drift::json::read<drift::TextAnimParam>(QByteArrayView("7.5"))->value, 7.5);

    QCOMPARE(drift::json::write(drift::TextEaseSpec{}), QByteArray(R"X("easeOut")X"));
    drift::TextEaseSpec bezier;
    bezier.kind = drift::TextEaseKind::Bezier;
    bezier.c1 = QPointF(0.1, 0.2);
    bezier.c2 = QPointF(0.3, 0.4);
    const QByteArray bytes = drift::json::write(bezier);
    QCOMPARE(bytes, QByteArray(R"X({"c1":[0.1,0.2],"c2":[0.3,0.4],"kind":"bezier"})X"));
    QCOMPARE(drift::json::read<drift::TextEaseSpec>(bytes)->c2, QPointF(0.3, 0.4));
    QCOMPARE(drift::json::read<drift::TextEaseSpec>(QByteArrayView(R"X("back")X"))->kind, drift::TextEaseKind::Back);
    QVERIFY(!drift::json::read<drift::TextEaseSpec>(QByteArrayView(R"X("wobble")X")).has_value());
}
void CoreTest::textBoxGeometryRoundTrip()
{
    drift::Project project;
    drift::Track track;
    track.type = drift::TrackType::Text;
    drift::Clip clip;
    clip.id = QStringLiteral("text-box");
    clip.type = drift::ClipType::Text;
    clip.textContent = QStringLiteral("Padding");
    clip.timelineDuration = drift::secondsToUs(5.0);
    clip.textLayoutMode = drift::TextLayoutMode::AutoHeight;
    clip.textPaddingInsideBounds = true;
    clip.textStyle.boxEnabled = true;
    clip.textStyle.boxPadding = 12.0;
    clip.textStyle.boxPaddingLeft = 23.0;
    clip.textStyle.boxPaddingRight = 47.0;
    clip.textStyle.boxBorder.enabled = true;
    clip.textStyle.boxBorder.width = 7.0;
    clip.textStyle.boxBorder.dash = drift::StrokeDash::Dash;
    track.clips.append(clip);
    project.tracks().clear();
    project.tracks().append(track);

    const QByteArray styleBytes = drift::json::write(clip.textStyle);
    QCOMPARE(QJsonDocument::fromJson(styleBytes).toJson(QJsonDocument::Compact), styleBytes);
    QVERIFY(!drift::json::write(drift::TextStyle{}).contains("\"boxBorder\""));
    QVERIFY(!drift::json::write(drift::TextStyle{}).contains("\"boxPaddingLeft\""));

    const auto loaded = drift::readProjectFile(drift::writeProjectFile(project, {}, false));
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    const auto &result = loaded->project.tracks().first().clips.first();
    QCOMPARE(result.textLayoutMode, drift::TextLayoutMode::AutoHeight);
    QVERIFY(result.textPaddingInsideBounds);
    QCOMPARE(drift::textLayoutModeFromString(drift::textLayoutModeToString(drift::TextLayoutMode::AutoSize)),
             drift::TextLayoutMode::AutoSize);
    QCOMPARE(result.textStyle.boxPaddingInsets(), QMarginsF(23.0, 12.0, 47.0, 12.0));
    QVERIFY(result.textStyle.boxBorder.enabled);
    QCOMPARE(result.textStyle.boxBorder.width, 7.0);
    QCOMPARE(result.textStyle.boxBorder.dash, drift::StrokeDash::Dash);

    const auto legacy = drift::textStyleFromJson({{QStringLiteral("boxPadding"), 17.0}});
    QVERIFY(legacy.has_value());
    QCOMPARE(legacy->boxPaddingInsets(), QMarginsF(17.0, 17.0, 17.0, 17.0));
    QVERIFY(!legacy->boxBorder.enabled);
    const drift::Clip oldClip;
    QCOMPARE(oldClip.textLayoutMode, drift::TextLayoutMode::FixedBox);
    QVERIFY(!oldClip.textPaddingInsideBounds);
    QVERIFY(!drift::json::write(oldClip).contains("\"textLayoutMode\""));
}
