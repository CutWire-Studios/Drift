#include <QtTest>

#include "core/project/ProjectJson.h"
#include "core/project/sources/SourcesJson.h"
#include "core/tracking/TrackingJson.h"
#include "core/text/TextJson.h"
#include "core/project/ProjectDiff.h"
#include "core/animation/ClipAnimation.h"
#include "core/animation/Keyframe.h"
#include "core/project/Project.h"
#include "core/project/SaveFileJson.h"
#include "core/shapes/ShapePath.h"
#include "core/project/SubtitleCue.h"
#include "core/project/Transcript.h"
#include "core/edit/commands/ProjectCommands.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/text/animation/TextAnimator.h"
#include "core/text/TextShading.h"
#include "core/effects/EffectStackStore.h"
#include "core/text/TextPresetStore.h"
#include "core/project/sources/Model3dSource.h"
#include "core/project/sources/VectorSource.h"
#include "core/project/sources/DotLottie.h"
#include "../TestZip.h"
#include "core/edit/TimelineOps.h"
#include "core/edit/CutOps.h"
#include "core/project/Transition.h"
#include "CoreTestSupport.h"
#include "CoreTest.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointF>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <cmath>

void CoreTest::shapeStyleJsonSlices()
{
    const auto compact = [](const QJsonValue &value) {
        return value.isArray() ? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)
                               : QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
    };
    const QJsonObject legacy{
        {QStringLiteral("kind"), QStringLiteral("circle")},
        {QStringLiteral("fill"), QStringLiteral("#ff102030")},
        {QStringLiteral("strokeWidth"), 6.0},
        {QStringLiteral("contours"),
         QJsonArray{QJsonObject{
             {QStringLiteral("closed"), true},
             {QStringLiteral("vertices"),
              QJsonArray{QJsonObject{{QStringLiteral("x"), 0.0}, {QStringLiteral("y"), 0.0}, {QStringLiteral("smooth"), true}},
                         QJsonObject{{QStringLiteral("x"), 1.0},
                                     {QStringLiteral("y"), 0.0},
                                     {QStringLiteral("smooth"), true},
                                     {QStringLiteral("mode"), QStringLiteral("aligned")}},
                         QJsonObject{{QStringLiteral("x"), 1.0}, {QStringLiteral("y"), 1.0}, {QStringLiteral("smooth"), false}}}}}}},
        {QStringLiteral("keyframes"),
         QJsonObject{{QStringLiteral("cornerRadius"), drift::keyframesToJson({})},
                     {QStringLiteral("layer.nope.width"), drift::keyframesToJson({})},
                     {QStringLiteral("bogus"), drift::keyframesToJson({})}}},
    };
    drift::json::Generic slice = drift::json::toGeneric(legacy);
    drift::migrateShapeStyleJson(slice);
    const QJsonObject migrated = drift::json::toQJson(slice).toObject();
    QCOMPARE(migrated.value(QStringLiteral("kind")).toString(), QStringLiteral("ellipse"));
    for (const char *key : {"fill", "fillSecondary", "fillKind", "stroke", "strokeWidth", "strokeStyle", "gradientAngle"})
        QVERIFY2(!migrated.contains(QLatin1String(key)), key);
    const QJsonArray layers = migrated.value(QStringLiteral("layers")).toArray();
    QCOMPARE(layers.size(), 2);
    QCOMPARE(layers.at(1).toObject().value(QStringLiteral("width")).toDouble(), 6.0);
    const QJsonArray vertices =
        migrated.value(QStringLiteral("contours")).toArray().at(0).toObject().value(QStringLiteral("vertices")).toArray();
    QCOMPARE(compact(vertices),
             QByteArray(R"([{"mode":"mirrored","x":0,"y":0},{"mode":"aligned","x":1,"y":0},{"x":1,"y":1}])"));
    QVERIFY(migrated.value(QStringLiteral("keyframes")).toObject().contains(QStringLiteral("cornerRadius")));
    QCOMPARE(migrated.value(QStringLiteral("keyframes")).toObject().size(), 1);

    const QByteArray once = drift::json::writeGeneric(slice);
    drift::migrateShapeStyleJson(slice);
    QCOMPARE(drift::json::writeGeneric(slice), once);

    // The wrapper reads the same thing, and what it writes is read back unchanged.
    const drift::ShapeStyle loaded = drift::shapeStyleFromJson(legacy).value();
    QCOMPARE(loaded.kind, drift::ShapeKind::Ellipse);
    QCOMPARE(loaded.contours.at(0).vertices.at(0).mode, drift::TangentMode::Mirrored);
    QCOMPARE(loaded.contours.at(0).vertices.at(1).mode, drift::TangentMode::Aligned);
    QCOMPARE(loaded.contours.at(0).vertices.at(2).mode, drift::TangentMode::Corner);
    QCOMPARE(loaded.keyframes.size(), 1);
    QCOMPARE(drift::shapeStyleFromJson(drift::shapeStyleToJson(loaded)).value().contours, loaded.contours);
}
void CoreTest::vectorSourceJsonUnchanged()
{
    drift::VectorSource source;
    source.kind = drift::VectorKind::Svg;
    source.source = QStringLiteral("<svg/>");
    source.hash = QStringLiteral("h");
    source.width = 10;
    source.height = 20;
    source.title = QStringLiteral("t");
    source.fit = drift::VectorFit::Cover;
    source.loop = drift::VectorLoop::PingPong;
    source.startOffsetUs = 5;
    source.slotValues.insert(QStringLiteral("c"), drift::VectorSlotValue::fromColor(QColor(255, 0, 0, 128)));
    source.slotValues.insert(QStringLiteral("n"), drift::VectorSlotValue::fromScalar(1.5));
    source.slotValues.insert(QStringLiteral("p"), drift::VectorSlotValue::fromVec2(QPointF(1, 2.5)));
    source.slotValues.insert(QStringLiteral("t"), drift::VectorSlotValue::fromText(QStringLiteral("hi")));
    source.slotValues.insert(QStringLiteral("i"), drift::VectorSlotValue::fromImage(QStringLiteral("/x.png")));
    QCOMPARE(QJsonDocument(source.toJson()).toJson(QJsonDocument::Compact),
             QByteArray(R"({"durationUs":0,"fit":"cover","fps":0,"hash":"h","height":20,"kind":"svg","loop":"pingpong",)"
                        R"("path":"","slots":{"c":{"type":"color","value":"#80ff0000"},)"
                        R"("i":{"type":"image","value":"/x.png"},"n":{"type":"scalar","value":1.5},)"
                        R"("p":{"type":"vec2","value":[1,2.5]},"t":{"type":"text","value":"hi"}},)"
                        R"("source":"<svg/>","startOffsetUs":5,"title":"t","width":10})"));
    const drift::VectorSource back = drift::VectorSource::fromJson(source.toJson()).value();
    QCOMPARE(back.fit, drift::VectorFit::Cover);
    QCOMPARE(back.loop, drift::VectorLoop::PingPong);
    QCOMPARE(back.slotValues, source.slotValues);

    // A slot whose value does not fit its type is an error in the strict reader.
    const auto mismatched = drift::json::read<drift::VectorSlotValue>(R"({"type":"color","value":3})");
    QVERIFY(!mismatched.has_value());
    QCOMPARE(drift::vectorLoopFromString(QStringLiteral("nonsense")), drift::VectorLoop::Hold);
    QCOMPARE(drift::vectorLoopToString(drift::VectorLoop::PingPong), QStringLiteral("pingpong"));

    // E1: a track-wide interpolation inside a source's keyframes is rewritten by the slice.
    drift::json::Generic slice = drift::json::toGeneric(QJsonObject{
        {QStringLiteral("keyframes"),
         QJsonObject{{QStringLiteral("svg.opacity"),
                      QJsonObject{{QStringLiteral("interpolation"), QStringLiteral("hold")},
                                  {QStringLiteral("keyframes"),
                                   QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0}, {QStringLiteral("value"), 0.0}},
                                              QJsonObject{{QStringLiteral("timeUs"), 100}, {QStringLiteral("value"), 1.0}}}}}}}}});
    drift::migrateVectorJson(slice);
    QVERIFY(!drift::json::writeGeneric(slice).contains("interpolation"));
    const QByteArray once = drift::json::writeGeneric(slice);
    drift::migrateVectorJson(slice);
    QCOMPARE(drift::json::writeGeneric(slice), once);
}
void CoreTest::model3dJsonSlices()
{
    drift::KeyframeTrack<double> spin;
    spin.setKeyframe(0, 0.0);
    spin.setKeyframe(drift::secondsToUs(1.0), 90.0);
    drift::json::Generic doc = drift::json::toGeneric(QJsonObject{
        {QStringLiteral("path"), QStringLiteral("/old.glb")},
        {QStringLiteral("scale"), 0.3},
        {QStringLiteral("rotY"), 45.0},
        {QStringLiteral("lightYaw"), 0.0},
        {QStringLiteral("keyframes"), QJsonObject{{QStringLiteral("rotX"), drift::keyframesToJson(spin)}}},
    });

    const drift::Model3dSource::LegacyPose pose = drift::takeModel3dLegacyPoseJson(doc);
    QVERIFY(pose.present);
    QCOMPARE(pose.scale, 0.3);
    QCOMPARE(pose.rotY, 45.0);
    QCOMPARE(pose.keyframes.value(QStringLiteral("rotX")).keyframes().size(), 2);
    QJsonObject taken = drift::json::toQJson(doc).toObject();
    QVERIFY(!taken.contains(QStringLiteral("scale")));
    QVERIFY(!taken.contains(QStringLiteral("rotY")));
    QVERIFY(!taken.value(QStringLiteral("keyframes")).toObject().contains(QStringLiteral("rotX")));
    QVERIFY(!drift::takeModel3dLegacyPoseJson(doc).present);

    drift::migrateModel3dJson(doc);
    const QJsonObject migrated = drift::json::toQJson(doc).toObject();
    QCOMPARE(migrated.value(QStringLiteral("loop")).toString(), QStringLiteral("hold"));
    QVERIFY(!migrated.contains(QStringLiteral("lightYaw")));
    QVERIFY(migrated.value(QStringLiteral("light1_enabled")).toBool());
    QVERIFY(!migrated.value(QStringLiteral("light2_enabled")).toBool());
    const QByteArray once = drift::json::writeGeneric(doc);
    drift::migrateModel3dJson(doc);
    QCOMPARE(drift::json::writeGeneric(doc), once);
    QVERIFY(drift::json::readGeneric<drift::Model3dSource>(doc).has_value());

    // A model written by this version keeps its own loop mode, and an empty object stays empty.
    drift::json::Generic current = drift::json::toGeneric(drift::Model3dSource{}.toJson());
    drift::migrateModel3dJson(current);
    QCOMPARE(drift::json::toQJson(current).toObject().value(QStringLiteral("loop")).toString(), QStringLiteral("loop"));
    drift::json::Generic empty = drift::json::toGeneric(QJsonObject());
    drift::migrateModel3dJson(empty);
    QVERIFY(drift::json::toQJson(empty).toObject().isEmpty());
}
void CoreTest::projectCoreJsonSlices()
{
    using drift::json::Generic;
    const auto generic = [](const QJsonObject &object) { return drift::json::toGeneric(object); };
    const auto object = [](const Generic &doc) { return drift::json::toQJson(doc).toObject(); };
    const auto keyAt = [](const QJsonObject &track, int index) {
        return track.value(QStringLiteral("keyframes")).toArray().at(index).toObject();
    };
    const auto idempotent = [](auto slice, Generic doc) {
        slice(doc);
        const QByteArray once = drift::json::writeGeneric(doc);
        slice(doc);
        QCOMPARE(drift::json::writeGeneric(doc), once);
    };

    // C1-C4, C8, C9-C11: a constant volume, shared fade keys, a stabilize bake, a pose track.
    const QJsonObject legacyClip{
        {QStringLiteral("volume"), 0.5},
        {QStringLiteral("fadeCurve"), QStringLiteral("linear")},
        {QStringLiteral("stabilizePath"), QStringLiteral("/tmp/s.mp4")},
        {QStringLiteral("stabilizeSmoothing"), 20},
        {QStringLiteral("rotationX"),
         QJsonObject{{QStringLiteral("keyframes"),
                      QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0}, {QStringLiteral("value"), 10.0}}}}}},
        {QStringLiteral("animIn"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("none")},
                                               {QStringLiteral("duration"), 0.25},
                                               {QStringLiteral("ease"), QStringLiteral("linear")}}},
    };
    Generic clip = generic(legacyClip);
    QString stabilizePath;
    drift::migrateClipJson(clip, 47, 1920, 1080, &stabilizePath);
    const QJsonObject migrated = object(clip);
    QVERIFY(!migrated.value(QStringLiteral("id")).toString().isEmpty());
    QCOMPARE(keyAt(migrated.value(QStringLiteral("volume")).toObject(), 0).value(QStringLiteral("value")).toDouble(), 0.5);
    QCOMPARE(migrated.value(QStringLiteral("fadeInCurve")).toString(), QStringLiteral("linear"));
    QCOMPARE(migrated.value(QStringLiteral("fadeOutCurve")).toString(), QStringLiteral("linear"));
    QVERIFY(!migrated.contains(QStringLiteral("fadeCurve")) && !migrated.contains(QStringLiteral("stabilizePath")));
    QCOMPARE(stabilizePath, QStringLiteral("/tmp/s.mp4"));
    QCOMPARE(migrated.value(QStringLiteral("stabilizeAppliedSmoothing")).toInt(), 20);
    QVERIFY(migrated.value(QStringLiteral("layer3d")).toBool());
    const QJsonObject animIn = migrated.value(QStringLiteral("animIn")).toObject();
    QVERIFY(!animIn.contains(QStringLiteral("kind")) && !animIn.contains(QStringLiteral("ease")));
    QCOMPARE(animIn.value(QStringLiteral("durationUs")).toInteger(), 250000);
    QCOMPARE(animIn.value(QStringLiteral("curve")).toString(), QStringLiteral("linear"));
    QCOMPARE(migrated.value(QStringLiteral("animOut")).toObject().value(QStringLiteral("curve")).toString(),
             QStringLiteral("equalPower"));
    QVERIFY(drift::json::readGeneric<drift::Clip>(clip).has_value());
    idempotent([](Generic &doc) { drift::migrateClipJson(doc, 47, 1920, 1080); }, clip);

    // C5, C7: a pixel layout before v31 is renamed, and v31 and later drop the old keys.
    const QJsonObject track{{QStringLiteral("keyframes"),
                             QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0}, {QStringLiteral("value"), 100.0}}}}};
    Generic pixel = generic({{QStringLiteral("id"), QStringLiteral("p")}, {QStringLiteral("x"), track}});
    drift::migrateClipJson(pixel, 30, 1920, 1080);
    QVERIFY(object(pixel).contains(QStringLiteral("positionX")) && !object(pixel).contains(QStringLiteral("x")));
    Generic modern = generic({{QStringLiteral("id"), QStringLiteral("p")}, {QStringLiteral("x"), track}});
    drift::migrateClipJson(modern, 31, 1920, 1080);
    QVERIFY(!object(modern).contains(QStringLiteral("x")));
    // C6: fractional layout is placed on the canvas.
    Generic fractional = generic({{QStringLiteral("id"), QStringLiteral("f")},
                                  {QStringLiteral("scale"), QJsonObject{{QStringLiteral("keyframes"),
                                       QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0}, {QStringLiteral("value"), 0.5}}}}}}});
    drift::migrateClipJson(fractional, 20, 1000, 500);
    QCOMPARE(keyAt(object(fractional).value(QStringLiteral("scaleX")).toObject(), 0).value(QStringLiteral("value")).toDouble(), 500.0);

    // R8: a v1 clip.
    Generic v1 = generic({{QStringLiteral("kind"), QStringLiteral("audio")}, {QStringLiteral("start"), 1.5},
                          {QStringLiteral("assetIndex"), 1}});
    drift::migrateClipV1Json(v1, {QStringLiteral("a0"), QStringLiteral("a1")});
    QCOMPARE(object(v1).value(QStringLiteral("assetId")).toString(), QStringLiteral("a1"));
    QCOMPARE(object(v1).value(QStringLiteral("timelineStartUs")).toInteger(), 1500000);
    QCOMPARE(object(v1).value(QStringLiteral("type")).toString(), QStringLiteral("audio"));

    // M1-M3: a pre-v5 matte and vertices of a length nothing wrote.
    Generic matte = generic({{QStringLiteral("shape"), QStringLiteral("matte")},
                             {QStringLiteral("mattePath"), QStringLiteral("/m.png")},
                             {QStringLiteral("points"), QJsonArray{QJsonArray{0.1, 0.2, 0.3}, QJsonArray{1.0}}}});
    drift::migrateMaskJson(matte);
    const QJsonObject mask = object(matte);
    QCOMPARE(mask.value(QStringLiteral("shape")).toString(), QStringLiteral("media"));
    QCOMPARE(mask.value(QStringLiteral("mediaPath")).toString(), QStringLiteral("/m.png"));
    QCOMPARE(mask.value(QStringLiteral("w")).toDouble(), 1.0);
    QCOMPARE(mask.value(QStringLiteral("points")).toArray().size(), 1);
    QCOMPARE(mask.value(QStringLiteral("points")).toArray().at(0).toArray().size(), 2);
    idempotent([](Generic &doc) { drift::migrateMaskJson(doc); }, matte);
    QVERIFY(!drift::json::read<drift::Mask>(R"({"points":[[1,2,3]]})").has_value());

    // R6, R12: a v1 asset, and an asset that never said whether it has audio.
    Generic v1Asset = generic({{QStringLiteral("name"), QStringLiteral("a")}, {QStringLiteral("durationSeconds"), 2.5},
                               {QStringLiteral("width"), 99}});
    drift::migrateAssetJson(v1Asset, 1);
    QCOMPARE(object(v1Asset).value(QStringLiteral("durationUs")).toInteger(), 2500000);
    QVERIFY(!object(v1Asset).contains(QStringLiteral("width")));
    QVERIFY(!object(v1Asset).value(QStringLiteral("id")).toString().isEmpty());
    Generic silent = generic({{QStringLiteral("id"), QStringLiteral("x")}, {QStringLiteral("channels"), 2}});
    drift::migrateAssetJson(silent, 2);
    QVERIFY(object(silent).value(QStringLiteral("hasAudio")).toBool());

    // R10, R11: the track display as a flag or a number.
    Generic waveform = generic({{QStringLiteral("showWaveform"), true}});
    drift::migrateTrackJson(waveform);
    QCOMPARE(object(waveform).value(QStringLiteral("clipDisplay")).toString(), QStringLiteral("waveform"));
    Generic number = generic({{QStringLiteral("clipDisplay"), 7}});
    drift::migrateTrackJson(number);
    QCOMPARE(object(number).value(QStringLiteral("clipDisplay")).toString(), QStringLiteral("waveform"));
    idempotent([](Generic &doc) { drift::migrateTrackJson(doc); }, number);

    // R7: a v1 bookmark in seconds, with a colour that is not one.
    Generic bookmark = generic({{QStringLiteral("seconds"), 1.5}, {QStringLiteral("color"), QStringLiteral("bogus")}});
    drift::migrateBookmarkJson(bookmark, 1);
    QCOMPARE(object(bookmark).value(QStringLiteral("timeUs")).toInteger(), 1500000);
    QVERIFY(!object(bookmark).contains(QStringLiteral("color")));
}
void CoreTest::projectCoreJsonUnchanged()
{
    const auto compact = [](const auto &value) { return drift::json::write(value); };

    drift::Bookmark bookmark;
    bookmark.timeUs = 5;
    bookmark.label = QStringLiteral("x");
    bookmark.color = QColor(QStringLiteral("#ff0000"));
    QCOMPARE(compact(bookmark), QByteArray(R"({"color":"#ff0000","label":"x","timeUs":5})"));
    QCOMPARE(compact(drift::BinFolder{QStringLiteral("f"), QStringLiteral("n"), QString()}),
             QByteArray(R"({"id":"f","name":"n","parentId":""})"));

    drift::ClipAnimation anim;
    QCOMPARE(compact(anim), QByteArray(R"({"curve":"smooth","durationUs":500000})"));
    QCOMPARE(drift::clipAnimationToJson(anim).value(QStringLiteral("kind")).toString(), QStringLiteral("none"));
    const drift::SpeedCurve flat = drift::SpeedCurve::flat(2.0);
    QCOMPARE(flat.toJson().size(), 2);
    QCOMPARE(flat.toJson().at(1).toObject().value(QStringLiteral("speed")).toDouble(), 2.0);
    QCOMPARE(drift::SpeedCurve::fromJson(flat.toJson()), flat);

    drift::Effect effect;
    effect.name = QStringLiteral("blur");
    QCOMPARE(compact(effect), QByteArray(R"({"catalogId":"","name":"blur","parameters":{}})"));
    effect.enabled = false;
    effect.paramKeyframes.insert(QStringLiteral("radius"), drift::KeyframeTrack<double>{});
    QCOMPARE(compact(effect), QByteArray(R"({"catalogId":"","enabled":false,"name":"blur","parameters":{}})"));

    drift::Mask mask;
    mask.shape = drift::MaskShape::Freeform;
    mask.vertices = {drift::ShapeVertex{.p = QPointF(0.5, 0.25), .in = {}, .out = {}},
                     drift::ShapeVertex{.p = QPointF(1, 1), .in = QPointF(0.1, 0), .out = QPointF(-0.1, 0),
                                        .mode = drift::TangentMode::Mirrored}};
    const Expected<drift::Mask> maskBack = drift::json::read<drift::Mask>(compact(mask));
    QVERIFY(maskBack.has_value());
    QCOMPARE(maskBack->vertices, mask.vertices);
    QVERIFY(compact(mask).contains(R"("points":[[0.5,0.25],[1,1,0.1,0,-0.1,0,"mirrored"]])"));

    drift::Transition transition;
    transition.id = QStringLiteral("t");
    QCOMPARE(compact(transition),
             QByteArray(R"({"durationUs":500000,"fromClipId":"","id":"t","kind":"crossfade","parameters":{},"toClipId":""})"));
    transition.easingCurve = drift::FadeCurve::Bezier;
    QVERIFY(compact(transition).contains(R"("easingCurve":"bezier","easingShape":)"));

    drift::Track track;
    track.id = QStringLiteral("v1");
    QVERIFY(compact(track).contains(R"("clipDisplay":"both")"));
    QVERIFY(!compact(track).contains("number"));
    const Expected<drift::Track> trackBack = drift::json::read<drift::Track>(compact(track));
    QVERIFY(trackBack.has_value());
    QCOMPARE(trackBack->clipDisplay, drift::Track::ClipDisplay::Both);

    drift::AssetEntry entry;
    entry.asset.id = QStringLiteral("a");
    entry.extras.transcript = drift::json::toGeneric(QJsonObject{{QStringLiteral("engine"), QStringLiteral("w")}});
    QVERIFY(compact(entry).contains(R"("transcript":{"engine":"w"})"));
    const Expected<drift::AssetEntry> entryBack = drift::json::read<drift::AssetEntry>(compact(entry));
    QVERIFY(entryBack.has_value() && entryBack->extras.transcript);

    drift::SubtitleCue cue;
    cue.text = QStringLiteral("hi");
    drift::CueWord word;
    word.text = QStringLiteral("hi");
    word.confidence = 0.12345f;
    cue.words = {word};
    QVERIFY(compact(cue).contains(R"("confidence":0.123)"));
}
void CoreTest::keyframeTrackJsonUnchanged()
{
    const auto compact = [](const QJsonObject &object) {
        return QJsonDocument(object).toJson(QJsonDocument::Compact);
    };

    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.5);
    track.setKeyframe(2'000'000, 1.5);
    track.setKeyframe(4'000'000, 3.0);
    drift::Keyframe<double> shaped;
    shaped.value = 2.0;
    shaped.inDx = -100.0;
    shaped.outDy = 0.25;
    shaped.corner = true;
    track.setKeyframe(1'000'000, shaped);
    track.setSegmentEasing(2'000'000, drift::findBuiltinEasingPreset(QStringLiteral("bounceOut"))->spec);
    track.setEasing(4'000'000, drift::Interpolation::Hold);
    QCOMPARE(compact(drift::keyframesToJson(track)),
             QByteArray(R"({"keyframes":[{"timeUs":0,"value":0.5},)"
                        R"({"corner":true,"inDx":-100,"inDy":0,"outDx":0,"outDy":0.25,"timeUs":1000000,"value":2},)"
                        R"({"fn":"bounceOut","fnAmp":1,"fnPeriod":0.3,"timeUs":2000000,"value":1.5},)"
                        R"({"hold":true,"timeUs":4000000,"value":3}]})"));
    const drift::KeyframeTrack<double> back = drift::keyframesFromJson(drift::keyframesToJson(track)).value();
    QCOMPARE(back.keyframes(), track.keyframes());
    QVERIFY(back.enabled());

    track.setEnabled(false);
    QVERIFY(drift::keyframesToJson(track).value(QStringLiteral("enabled")) == false);
    QVERIFY(!drift::keyframesFromJson(drift::keyframesToJson(track)).value().enabled());
    QCOMPARE(compact(drift::keyframesToJson({})), QByteArray(R"({"keyframes":[]})"));

    // E1: a legacy track-wide "ease" becomes flat tangents at a third of each gap, and the slice
    // leaves a v48 track alone.
    QJsonObject legacy{{QStringLiteral("interpolation"), QStringLiteral("ease")},
                       {QStringLiteral("keyframes"),
                        QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0}, {QStringLiteral("value"), 0.0}},
                                   QJsonObject{{QStringLiteral("timeUs"), 3000000}, {QStringLiteral("value"), 1.0}}}}};
    drift::json::Generic slice = drift::json::toGeneric(legacy);
    drift::migrateKeyframesJson(slice);
    QVERIFY(!drift::json::toQJson(slice).toObject().contains(QStringLiteral("interpolation")));
    const QByteArray once = drift::json::writeGeneric(slice);
    drift::migrateKeyframesJson(slice);
    QCOMPARE(drift::json::writeGeneric(slice), once);
    const drift::KeyframeTrack<double> eased = drift::keyframesFromJson(legacy).value();
    QCOMPARE(eased.keyframes().value(0).outDx, 1000000.0);
    QCOMPARE(eased.keyframes().value(3000000).inDx, -1000000.0);
    legacy.insert(QStringLiteral("interpolation"), QStringLiteral("hold"));
    QVERIFY(drift::keyframesFromJson(legacy).value().keyframes().value(0).hold);
}

void CoreTest::projectFormat49LoadsFlat48()
{
    drift::Project project;
    project.setName(QStringLiteral("Round"));
    project.setFps(24);
    const QByteArray saved = drift::writeProjectFile(project, {}, false);
    QVERIFY(saved.contains("\"version\":53"));
    QVERIFY(saved.contains("\"project\":"));
    const auto roundTrip = drift::readProjectFile(saved);
    QVERIFY2(roundTrip.has_value(), roundTrip ? "" : qPrintable(roundTrip.error()));
    QCOMPARE(roundTrip->project.name(), QStringLiteral("Round"));
    QCOMPARE(roundTrip->project.fps(), 24);

    // A flat version-48 document, including an integer clipDisplay, still loads.
    const QJsonObject flat{
        {QStringLiteral("version"), 48},
        {QStringLiteral("projectName"), QStringLiteral("Flat")},
        {QStringLiteral("fps"), 24},
        {QStringLiteral("width"), 1280},
        {QStringLiteral("height"), 720},
        {QStringLiteral("sampleRate"), 48000},
        {QStringLiteral("playheadSeconds"), 1.5},
        {QStringLiteral("tracks"),
         QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("t1")},
                                {QStringLiteral("type"), QStringLiteral("video")},
                                {QStringLiteral("clipDisplay"), 1},
                                {QStringLiteral("clips"), QJsonArray{}},
                                {QStringLiteral("transitions"), QJsonArray{}}}}},
        {QStringLiteral("assets"), QJsonArray{}},
        {QStringLiteral("bookmarks"), QJsonArray{}},
        {QStringLiteral("background"),
         QJsonObject{{QStringLiteral("kind"), QStringLiteral("color")},
                     {QStringLiteral("color"), QStringLiteral("#ff000000")}}},
    };
    const auto loaded = drift::readProjectFile(QJsonDocument(flat).toJson(QJsonDocument::Compact));
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    QCOMPARE(loaded->project.name(), QStringLiteral("Flat"));
    QCOMPARE(loaded->project.fps(), 24);
    QCOMPARE(loaded->project.width(), 1280);
    QCOMPARE(loaded->project.tracks().at(0).clipDisplay, drift::Track::ClipDisplay::Both);
    QVERIFY(loaded->session);
    QCOMPARE(loaded->session->playheadUs, drift::secondsToUs(1.5));
}
