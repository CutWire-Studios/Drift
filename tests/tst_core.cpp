#include <QtTest>

#include "core/animation/ClipAnimation.h"
#include "core/project/media/ImageSequence.h"
#include "core/animation/Keyframe.h"
#include "core/project/Project.h"
#include "core/project/clip/Stabilize.h"
#include "core/project/Transcript.h"
#include "core/edit/commands/ProjectCommands.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/text/animation/TextAnimator.h"
#include "core/effects/EffectStackStore.h"
#include "core/text/TextPresetStore.h"
#include "core/project/sources/Model3dSource.h"
#include "core/project/sources/VectorSource.h"
#include "core/edit/CutOps.h"
#include "core/CoreTestSupport.h"
#include "core/CoreTest.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointF>
#include <QTemporaryDir>
#include <cmath>

void CoreTest::timeConversion()
{
    QCOMPARE(drift::secondsToUs(1.0), drift::TimeUs{1'000'000});
    QCOMPARE(drift::usToSeconds(2'500'000), 2.5);
    QCOMPARE(drift::frameDurationUs(30), drift::TimeUs{33'333});
    QCOMPARE(drift::secondsToUs(8.04), drift::TimeUs{8'040'000});
    QCOMPARE(drift::secondsToUs(-8.04), drift::TimeUs{-8'040'000});
    QCOMPARE(drift::secondsToUs(0.0000004), drift::TimeUs{0});
    QCOMPARE(drift::secondsToUs(0.0000006), drift::TimeUs{1});
    QCOMPARE(drift::secondsToUs(0.0000005), drift::TimeUs{1});    // a half rounds away from zero
    QCOMPARE(drift::secondsToUs(-0.0000005), drift::TimeUs{-1});
    static_assert(drift::secondsToUs(0.5) == 500'000);
    for (drift::TimeUs us : {drift::TimeUs{8'040'000}, drift::TimeUs{1'234'567}, drift::TimeUs{3'599'999'999}})
        QCOMPARE(drift::secondsToUs(drift::usToSeconds(us)), us);
}

void CoreTest::keyframeHoldInterpolation()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(2.0), 1.0);
    // Hold is a property of the key you are leaving, not of the whole track.
    track.setEasing(0, drift::Interpolation::Hold);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(1.5)), 0.0);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(2.0)), 1.0);
}

void CoreTest::keyframeLinearInterpolation()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(2.0), 1.0);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(1.0)), 0.5);
}

void CoreTest::disabledKeyframesFreezeAtFirstKey()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(2.0), 1.0);
    QVERIFY(track.enabled());

    track.setEnabled(false);
    // Every sample reads as the first key while the animation is parked...
    QCOMPARE(track.evaluateAt(drift::secondsToUs(1.0)), 0.0);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(2.0)), 0.0);
    // ...and the keys themselves are untouched, so switching back on restores the curve exactly.
    QCOMPARE(track.keyframes().size(), 2);
    track.setEnabled(true);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(1.0)), 0.5);

    // The switch survives a save/load round trip.
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-kf");
    clip.type = drift::ClipType::Text;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.opacity = track;
    clip.opacity.setEnabled(false);
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::KeyframeTrack<double> &loadedTrack = loaded.tracks().at(0).clips.at(0).opacity;
    QVERIFY(!loadedTrack.enabled());
    QCOMPARE(loadedTrack.keyframes().size(), 2);
    // A project written before the switch existed loads with its animations on.
    QVERIFY(loaded.tracks().at(0).clips.at(0).positionX.enabled());
}

void CoreTest::keyframeSmoothTangents()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);
    track.setKeyframe(drift::secondsToUs(3.0), 4.0);
    track.setKeyframe(drift::secondsToUs(4.0), 4.0);
    track.setEasing(0, drift::Interpolation::Hold);
    track.setSmoothAll();

    const auto &keys = track.keyframes();
    const drift::Keyframe<double> first = keys.value(0);
    QVERIFY(!first.hold);
    QCOMPARE(first.inDx, 0.0);
    // One-sided slope at the ends: 10 over 1 s, handle a third of the segment.
    QCOMPARE(first.outDx, drift::kUsPerSecond / 3.0);
    QVERIFY(qAbs(first.outDy - 10.0 / 3.0) < 1e-9);

    // Middle key: slope is the chord between its neighbours, (4 - 0) / 3 s.
    const drift::Keyframe<double> mid = keys.value(drift::secondsToUs(1.0));
    QCOMPARE(mid.inDx, -drift::kUsPerSecond / 3.0);
    QCOMPARE(mid.outDx, 2.0 * drift::kUsPerSecond / 3.0);
    const double slope = 4.0 / (3.0 * drift::kUsPerSecond);
    QVERIFY(qAbs(mid.outDy - slope * mid.outDx) < 1e-9);
    QVERIFY(qAbs(mid.inDy - slope * mid.inDx) < 1e-9);

    const drift::Keyframe<double> last = keys.value(drift::secondsToUs(4.0));
    QCOMPARE(last.outDx, 0.0);
    QCOMPARE(last.outDy, 0.0);

    // C1: the velocity just before and after a key agrees.
    const drift::TimeUs key = drift::secondsToUs(1.0);
    const drift::TimeUs h = 1000;
    const double before = (track.evaluateAt(key) - track.evaluateAt(key - h)) / h;
    const double after = (track.evaluateAt(key + h) - track.evaluateAt(key)) / h;
    QVERIFY(qAbs(before - slope) < 0.03 * slope);
    QVERIFY(qAbs(after - slope) < 0.03 * slope);
    QCOMPARE(track.evaluateAt(key), 10.0);
}

void CoreTest::keyframeBezierTangents()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);

    // Sharp attack, long settle: the out-handle of the first key held flat and far to the
    // right pushes the curve above the straight line for most of the segment.
    drift::Keyframe<double> *first = track.keyframeRef(0);
    QVERIFY(first != nullptr);
    first->outDx = drift::secondsToUs(0.8);
    first->outDy = 9.0;
    QVERIFY(track.evaluateAt(drift::secondsToUs(0.25)) > 2.5);

    // The endpoints stay pinned no matter what the handles do.
    QCOMPARE(track.evaluateAt(0), 0.0);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(1.0)), 10.0);

    // A handle reaching past the segment must not fold the curve back on itself: time still
    // maps to exactly one value, so the result stays monotonic in a monotonic segment.
    first->outDx = drift::secondsToUs(5.0);
    first->outDy = 0.0;
    double prevValue = -1.0;
    for (int i = 0; i <= 20; ++i) {
        const double v = track.evaluateAt(drift::secondsToUs(i / 20.0));
        QVERIFY2(v >= prevValue - 1e-9, qPrintable(QStringLiteral("folded at %1").arg(i)));
        prevValue = v;
    }

    // Custom tangents match no preset, which is what leaves the chips unlit.
    QVERIFY(track.hasCustomTangents(0));
    track.setEasing(0, drift::Interpolation::Linear);
    QVERIFY(!track.hasCustomTangents(0));
}

void CoreTest::legacyTrackInterpolationMigratesLosslessly()
{
    // A project written before keyframes had tangents: one mode for the whole track.
    const auto legacyJson = [](const QString &mode) {
        return QJsonObject{
            {QStringLiteral("interpolation"), mode},
            {QStringLiteral("keyframes"),
             QJsonArray{
                 QJsonObject{{QStringLiteral("timeUs"), 0.0}, {QStringLiteral("value"), 0.0}},
                 QJsonObject{{QStringLiteral("timeUs"), 1'000'000.0},
                             {QStringLiteral("value"), 10.0}},
             }},
        };
    };

    // Build a real project, serialize it, then rewrite the keyframe block into the legacy
    // shape — so the loader is exercised exactly as it would be on an old file.
    drift::Project project;
    project.tracks().append(drift::Track{});
    drift::Clip clip;
    clip.id = QStringLiteral("c1");
    clip.timelineDuration = drift::secondsToUs(2.0);
    drift::Effect effect;
    effect.catalogId = QStringLiteral("adjust.contrast");
    drift::KeyframeTrack<double> seed;
    seed.setKeyframe(0, 0.0);
    seed.setKeyframe(drift::secondsToUs(1.0), 10.0);
    effect.paramKeyframes.insert(QStringLiteral("contrast"), seed);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);
    const QJsonObject baseJson = project.toJson();

    struct Case { const char *mode; double at0_25; };
    const Case cases[] = {
        {"linear", 2.5},     // straight line
        {"ease", 1.5625},    // smoothstep(0.25) * 10
        {"hold", 0.0},       // steps at the next key
    };

    for (const Case &c : cases) {
        QJsonObject projectJson = baseJson;
        QJsonArray tracks = projectJson.value(QStringLiteral("tracks")).toArray();
        QJsonObject trackJson = tracks[0].toObject();
        QJsonArray clips = trackJson.value(QStringLiteral("clips")).toArray();
        QJsonObject clipJson = clips[0].toObject();
        QJsonArray effects = clipJson.value(QStringLiteral("effects")).toArray();
        QJsonObject effectJson = effects[0].toObject();
        QJsonObject params;
        params.insert(QStringLiteral("contrast"), legacyJson(QString::fromLatin1(c.mode)));
        effectJson.insert(QStringLiteral("paramKeyframes"), params);
        effects[0] = effectJson;
        clipJson.insert(QStringLiteral("effects"), effects);
        clips[0] = clipJson;
        trackJson.insert(QStringLiteral("clips"), clips);
        tracks[0] = trackJson;
        projectJson.insert(QStringLiteral("tracks"), tracks);
        // The legacy interpolation key is rewritten only for documents from before format 49.
        projectJson.insert(QStringLiteral("version"), 48);

        const auto loadedParsed = drift::Project::fromJson(projectJson);
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;

        // The loader may materialise default tracks, so find the clip rather than index into it.
        const drift::Clip *found = nullptr;
        for (const drift::Track &t : loaded.tracks()) {
            for (const drift::Clip &cl : t.clips) {
                if (!cl.effects.isEmpty())
                    found = &cl;
            }
        }
        QVERIFY(found != nullptr);

        const drift::KeyframeTrack<double> &kt =
            found->effects[0].paramKeyframes.value(QStringLiteral("contrast"));
        QCOMPARE(kt.keyframes().size(), 2);
        const double got = kt.evaluateAt(drift::secondsToUs(0.25));
        QVERIFY2(std::abs(got - c.at0_25) < 0.01,
                 qPrintable(QStringLiteral("%1: got %2, expected %3")
                                .arg(QString::fromLatin1(c.mode)).arg(got).arg(c.at0_25)));
    }
}

void CoreTest::keyframeEaseInterpolation()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);
    track.setEasing(0, drift::Interpolation::Ease);
    track.setEasing(drift::secondsToUs(1.0), drift::Interpolation::Ease);

    // The Ease preset is flat tangents a third of the way to each neighbour, which is exactly
    // the smoothstep the old track-wide mode produced: t*t*(3-2t) at t=0.25 is 0.15625.
    const double eased = track.evaluateAt(drift::secondsToUs(0.25));
    QVERIFY2(std::abs(eased - 1.5625) < 0.01,
             qPrintable(QStringLiteral("eased %1, expected 1.5625").arg(eased)));
    QCOMPARE(drift::interpolationToString(drift::Interpolation::Ease), QStringLiteral("ease"));
    QCOMPARE(drift::interpolationFromString(QStringLiteral("ease")), drift::Interpolation::Ease);

    // Zero-length handles are a straight line, because x and y then share blend weights.
    drift::KeyframeTrack<double> linear;
    linear.setKeyframe(0, 0.0);
    linear.setKeyframe(drift::secondsToUs(1.0), 10.0);
    QCOMPARE(linear.evaluateAt(drift::secondsToUs(0.25)), 2.5);
}

void CoreTest::easingBezierPresetRoundTrips()
{
    for (const drift::EasingPreset &preset : drift::builtinEasingPresets()) {
        if (preset.spec.kind != drift::EasingSpec::Kind::Bezier)
            continue;
        drift::KeyframeTrack<double> track;
        track.setKeyframe(0, 0.0);
        track.setKeyframe(drift::secondsToUs(1.0), 10.0);
        track.setSegmentEasing(0, preset.spec);
        QVERIFY2(track.segmentEasing(0).approxEquals(preset.spec), qPrintable(preset.id));
    }

    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);
    track.setSegmentEasing(0, drift::findBuiltinEasingPreset(QStringLiteral("cubicOut"))->spec);
    QCOMPARE(drift::matchBuiltinEasingPreset(track.segmentEasing(0)), QStringLiteral("cubicOut"));
}

void CoreTest::easingBackOvershoots()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);
    track.setSegmentEasing(0, drift::findBuiltinEasingPreset(QStringLiteral("backOut"))->spec);

    bool overshot = false;
    for (int i = 1; i < 50; ++i) {
        if (track.evaluateAt(drift::secondsToUs(i / 50.0)) > 10.0)
            overshot = true;
    }
    QVERIFY(overshot);
}

void CoreTest::easingFunctionEndpointsExact()
{
    for (const drift::EasingPreset &preset : drift::builtinEasingPresets()) {
        if (preset.spec.kind != drift::EasingSpec::Kind::Function)
            continue;
        const drift::EasingSpec &spec = preset.spec;
        QCOMPARE(drift::evaluateEasingFn(spec.fn, 0.0, spec.amplitude, spec.period), 0.0);
        QCOMPARE(drift::evaluateEasingFn(spec.fn, 1.0, spec.amplitude, spec.period), 1.0);

        drift::KeyframeTrack<double> track;
        track.setKeyframe(0, 0.0);
        track.setKeyframe(drift::secondsToUs(1.0), 10.0);
        track.setSegmentEasing(0, spec);
        QCOMPARE(track.evaluateAt(0), 0.0);
        QCOMPARE(track.evaluateAt(drift::secondsToUs(1.0)), 10.0);
    }

    drift::KeyframeTrack<double> bounce;
    bounce.setKeyframe(0, 0.0);
    bounce.setKeyframe(drift::secondsToUs(1.0), 10.0);
    bounce.setSegmentEasing(0, drift::findBuiltinEasingPreset(QStringLiteral("bounceOut"))->spec);
    QVERIFY(std::abs(bounce.evaluateAt(drift::secondsToUs(0.25)) - 2.5) > 0.01);
}

void CoreTest::easingFunctionSerializationRoundTrip()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);
    drift::EasingSpec spec = drift::findBuiltinEasingPreset(QStringLiteral("elasticOut"))->spec;
    spec.amplitude = 1.5;
    spec.period = 0.4;
    track.setSegmentEasing(0, spec);

    const drift::KeyframeTrack<double> loaded =
        drift::keyframesFromJson(drift::keyframesToJson(track)).value();
    QVERIFY(loaded.keyframes() == track.keyframes());
    QCOMPARE(loaded.keyframes().value(0).fn, drift::EasingFn::ElasticOut);
    QCOMPARE(loaded.keyframes().value(0).fnAmplitude, 1.5);
    QCOMPARE(loaded.keyframes().value(0).fnPeriod, 0.4);
}

void CoreTest::easingCssRoundTrip()
{
    drift::EasingSpec hold;
    hold.kind = drift::EasingSpec::Kind::Hold;
    drift::EasingSpec elastic = drift::findBuiltinEasingPreset(QStringLiteral("elasticOut"))->spec;
    elastic.amplitude = 1.5;
    elastic.period = 0.4;
    const drift::EasingSpec specs[] = {
        drift::findBuiltinEasingPreset(QStringLiteral("backOut"))->spec,
        drift::EasingSpec{},
        hold,
        elastic,
    };
    for (const drift::EasingSpec &spec : specs) {
        const auto parsed = drift::EasingSpec::parseCss(spec.toCssString());
        QVERIFY(parsed.has_value());
        QVERIFY(parsed->approxEquals(spec));
    }

    QVERIFY(!drift::EasingSpec::parseCss(QStringLiteral("cubic-bezier(1.2,0,0,1)")).has_value());
    const auto bare = drift::EasingSpec::parseCss(QStringLiteral("0.25, 0.1, 0.25, 1"));
    QVERIFY(bare.has_value());
    QVERIFY(bare->approxEquals(drift::findBuiltinEasingPreset(QStringLiteral("ease"))->spec));
}

void CoreTest::easingSetSegmentOnLastKeyTargetsIncomingSegment()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 5.0);
    track.setKeyframe(drift::secondsToUs(2.0), 10.0);
    const drift::EasingSpec cubicIn = drift::findBuiltinEasingPreset(QStringLiteral("cubicIn"))->spec;
    track.setSegmentEasing(drift::secondsToUs(2.0), cubicIn);

    QVERIFY(track.segmentEasing(drift::secondsToUs(1.0)).approxEquals(cubicIn));
    QCOMPARE(track.segmentEasing(0).kind, drift::EasingSpec::Kind::Linear);
}

void CoreTest::keyframeNearestQuery()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(drift::secondsToUs(1.0), 5.0);
    QCOMPARE(track.nearestKeyframe(drift::secondsToUs(1.01), drift::secondsToUs(0.05)),
             drift::secondsToUs(1.0));
    QCOMPARE(track.nearestKeyframe(drift::secondsToUs(2.0), drift::secondsToUs(0.05)), drift::TimeUs{-1});
}

void CoreTest::clipSpeedSourceMapping()
{
    drift::Clip clip;
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcIn = drift::secondsToUs(2.0);
    clip.speed = 2.0;
    clip.srcOut = clip.srcIn + clip.sourceSpanUs();

    QCOMPARE(clip.sourceSpanUs(), drift::secondsToUs(8.0));
    QCOMPARE(clip.timelineToSourceUs(drift::secondsToUs(3.0)), drift::secondsToUs(6.0));

    clip.syncSrcOutFromSpeed(drift::secondsToUs(20.0));
    QCOMPARE(clip.srcOut, clip.srcIn + drift::secondsToUs(8.0));

    clip.reverse = true;
    // At timeline start → near srcOut; at +1s timeline with speed 2 → srcOut - 2s
    QCOMPARE(clip.timelineToSourceUs(drift::secondsToUs(1.0)), clip.srcOut);
    QCOMPARE(clip.timelineToSourceUs(drift::secondsToUs(2.0)), clip.srcOut - drift::secondsToUs(2.0));

    clip.reverse = false;
    const drift::TimeUs local = drift::secondsToUs(1.5);
    QCOMPARE(clip.sourceUsToClipLocalUs(clip.timelineToSourceUs(clip.timelineStart + local)), local);
}

void CoreTest::clipSpeedChangeKeepsSourceRange()
{
    drift::Clip clip;
    clip.srcIn = drift::secondsToUs(60.0);
    clip.srcOut = drift::secondsToUs(70.0);
    clip.timelineDuration = drift::secondsToUs(10.0);
    clip.speed = 2.0;

    clip.syncSrcOutFromSpeed(drift::secondsToUs(120.0));

    QCOMPARE(clip.srcOut, drift::secondsToUs(70.0));
    QCOMPARE(clip.timelineDuration, drift::secondsToUs(5.0));
}

void CoreTest::clipSpeedSyncAfterRebasedSrcInKeepsSpan()
{
    // Mirrors MediaBinController::rebindClipsToAsset when the media is replaced by a shorter
    // file and the clip's window starts past its end: srcIn is rebased to 0 and the clip keeps
    // its 10 s span instead of widening to the whole file.
    drift::Clip clip;
    clip.srcIn = drift::secondsToUs(60.0);
    clip.srcOut = drift::secondsToUs(70.0);
    clip.timelineDuration = drift::secondsToUs(10.0);

    clip.srcIn = 0;
    clip.srcOut = clip.srcIn + clip.sourceSpanUs();
    clip.syncSrcOutFromSpeed(drift::secondsToUs(30.0));

    QCOMPARE(clip.srcOut, drift::secondsToUs(10.0));
    QCOMPARE(clip.timelineDuration, drift::secondsToUs(10.0));
}

void CoreTest::piecewiseLinearBreakpointsCompressLinearMotion()
{
    QVector<QPointF> line;
    for (int i = 0; i < 80; ++i)
        line.append(QPointF(i * 2.0, i * 0.5));
    const QVector<int> linear = drift::piecewiseLinearBreakpoints(line, 0.5);
    QCOMPARE(linear.size(), 2);
    QCOMPARE(linear.first(), 0);
    QCOMPARE(linear.last(), 79);

    QVector<QPointF> corner;
    for (int i = 0; i <= 40; ++i)
        corner.append(QPointF(i, 0));
    for (int i = 41; i <= 80; ++i)
        corner.append(QPointF(40.0, i - 40.0));
    const QVector<int> broken = drift::piecewiseLinearBreakpoints(corner, 0.5);
    QCOMPARE(broken.size(), 3);
    QCOMPARE(broken.first(), 0);
    QCOMPARE(broken.last(), 80);
}

void CoreTest::stabilizePlanDoesNotKeyEveryFrame()
{
    const QString path = QDir::temp().filePath(QStringLiteral("drift-stab-plan-test.trf"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write("VID.STAB 1\n");
    const int frames = 60;
    for (int i = 0; i < frames; ++i) {
        // Constant 2px/frame pan: one linear segment after accumulation.
        file.write(QStringLiteral("Frame %1 (List 1 [(LM 2 0 10 10 16 0.5 0.9)])\n")
                       .arg(i)
                       .toLatin1());
    }
    file.close();

    drift::Clip clip;
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(2.0);
    clip.timelineDuration = clip.srcOut;
    clip.speed = 1.0;
    clip.frameW = 1280.0;
    clip.frameH = 720.0;

    const drift::StabilizePlan pan = drift::planStabilizeKeyframes(
        path, 0, clip, 30.0, 1.0, 1.0, /*smoothing=*/15, /*tripod=*/true, /*epsilon=*/1.0);
    QVERIFY(pan.keys.size() >= 2);
    QVERIFY(pan.keys.size() < frames / 4);

    const drift::StabilizePlan smoothed = drift::planStabilizeKeyframes(
        path, 0, clip, 30.0, 1.0, 1.0, /*smoothing=*/15, /*tripod=*/false, /*epsilon=*/1.0);
    QVERIFY(smoothed.keys.size() < frames / 2);

    // vid.stab applies C - S (tripod: the accumulated path). A +x local motion
    // must produce a +x clip offset; the old S - C sign doubled the shake.
    QVERIFY(!pan.keys.isEmpty());
    QVERIFY(pan.keys.last().dx > 1.0);

    // Smoothing's moving average is one-sided at t=0, so C-S starts with a DC
    // offset. We subtract that so the first key sits on the rest pose.
    QCOMPARE(smoothed.keys.first().timeUs, 0);
    QVERIFY(qAbs(smoothed.keys.first().dx) < 0.5);
    QVERIFY(qAbs(smoothed.keys.first().dy) < 0.5);
    QCOMPARE(pan.keys.first().timeUs, 0);
    QVERIFY(qAbs(pan.keys.first().dx) < 0.5);
    QVERIFY(qAbs(pan.keys.first().dy) < 0.5);

    QFile::remove(path);
}

void CoreTest::stabilizeApplyPlanScalesOffsetsByZoom()
{
    drift::Clip clip;
    clip.positionX.setKeyframe(0, 300.0);
    clip.positionY.setKeyframe(0, 400.0);
    clip.frameW = 400.0;
    clip.frameH = 400.0;

    drift::StabilizePlan plan;
    plan.keys.append({0, 0.0, 0.0});
    plan.keys.append({1'000'000, 20.0, -10.0});
    drift::applyStabilizePlan(clip, plan, QSizeF(1920, 1080));

    // maxAbs=20 → zoom = 1 + 2*20/400 = 1.1. The scale grows about the anchor, so the position
    // stays on the rest centre, and X/Y offsets are in that zoomed pixel grid.
    const double zoom = 1.1;
    QCOMPARE(clip.positionX.evaluateAt(0), 300.0);
    QCOMPARE(clip.positionY.evaluateAt(0), 400.0);
    QCOMPARE(clip.positionX.evaluateAt(1'000'000), 300.0 + 20.0 * zoom);
    QCOMPARE(clip.positionY.evaluateAt(1'000'000), 400.0 - 10.0 * zoom);
    QCOMPARE(clip.scaleX.evaluateAt(0), zoom);
    QCOMPARE(clip.scaleY.evaluateAt(0), zoom);
}

void CoreTest::stabilizeTrfAsciiAndBinaryParse()
{
    const QString asciiPath = QDir::temp().filePath(QStringLiteral("drift-stab-ascii.trf"));
    QFile ascii(asciiPath);
    QVERIFY(ascii.open(QIODevice::WriteOnly | QIODevice::Truncate));
    ascii.write("VID.STAB 1\n");
    ascii.write("Frame 0 (List 0 [])\n");
    ascii.write("Frame 1 (List 1 [(LM 4 -2 8 12 16 0.5 0.9)])\n");
    ascii.close();

    const QVector<QPointF> asciiFrames = drift::readTrfFrameTranslations(asciiPath);
    QVERIFY(asciiFrames.size() >= 2);
    QCOMPARE(asciiFrames.at(1).x(), 4.0);
    QCOMPARE(asciiFrames.at(1).y(), -2.0);

    const QString binaryPath = QDir::temp().filePath(QStringLiteral("drift-stab-binary.trf"));
    QFile binary(binaryPath);
    QVERIFY(binary.open(QIODevice::WriteOnly | QIODevice::Truncate));
    binary.write("TRF1", 4);
    const qint32 accuracy = 15, shakiness = 5, stepSize = 6;
    const double contrast = 0.25;
    binary.write(reinterpret_cast<const char *>(&accuracy), sizeof(accuracy));
    binary.write(reinterpret_cast<const char *>(&shakiness), sizeof(shakiness));
    binary.write(reinterpret_cast<const char *>(&stepSize), sizeof(stepSize));
    binary.write(reinterpret_cast<const char *>(&contrast), sizeof(contrast));
    const qint32 frameNum = 1;
    const qint32 count = 1;
    binary.write(reinterpret_cast<const char *>(&frameNum), sizeof(frameNum));
    binary.write(reinterpret_cast<const char *>(&count), sizeof(count));
    const qint16 vx = 7, vy = 3, fx = 10, fy = 20, size = 16;
    const double fieldContrast = 0.4, match = 0.8;
    binary.write(reinterpret_cast<const char *>(&vx), sizeof(vx));
    binary.write(reinterpret_cast<const char *>(&vy), sizeof(vy));
    binary.write(reinterpret_cast<const char *>(&fx), sizeof(fx));
    binary.write(reinterpret_cast<const char *>(&fy), sizeof(fy));
    binary.write(reinterpret_cast<const char *>(&size), sizeof(size));
    binary.write(reinterpret_cast<const char *>(&fieldContrast), sizeof(fieldContrast));
    binary.write(reinterpret_cast<const char *>(&match), sizeof(match));
    binary.close();

    const QVector<QPointF> binaryFrames = drift::readTrfFrameTranslations(binaryPath);
    QVERIFY(binaryFrames.size() >= 2);
    QCOMPARE(binaryFrames.at(1).x(), 7.0);
    QCOMPARE(binaryFrames.at(1).y(), 3.0);

    QFile::remove(asciiPath);
    QFile::remove(binaryPath);
}

void CoreTest::stabilizeModeSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-stab");
    clip.type = drift::ClipType::Video;
    clip.stabilizeMode = drift::StabilizeMode::Keyframes;
    clip.stabilizeSmoothing = 22;
    clip.stabilizeTripod = true;
    clip.stabilizeAppliedSmoothing = 22;
    clip.stabilizeAppliedTripod = true;
    clip.stabilizeAppliedMode = drift::StabilizeMode::Keyframes;
    clip.stabilizeHasRestPose = true;
    clip.stabilizeRestX = 12.0;
    clip.stabilizeRestY = 34.0;
    clip.stabilizeRestW = 0.5;
    clip.stabilizeRestH = 0.75;
    clip.stabilizeRestRot = 5.0;
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.stabilizeMode, drift::StabilizeMode::Keyframes);
    QCOMPARE(loadedClip.stabilizeSmoothing, 22);
    QCOMPARE(loadedClip.stabilizeTripod, true);
    QCOMPARE(loadedClip.stabilizeAppliedMode, drift::StabilizeMode::Keyframes);
    QCOMPARE(loadedClip.stabilizeHasRestPose, true);
    QCOMPARE(loadedClip.stabilizeRestX, 12.0);
    QCOMPARE(loadedClip.stabilizeRestY, 34.0);
    QCOMPARE(loadedClip.stabilizeRestW, 0.5);
    QCOMPARE(loadedClip.stabilizeRestH, 0.75);
    QCOMPARE(loadedClip.stabilizeRestRot, 5.0);
}

namespace {

// A ramp with no handles is linear in speed across pos, which keeps the expected values above
// closed-form rather than something only the implementation can produce.
drift::SpeedCurve linearRamp(double from, double to)
{
    drift::SpeedPoint start;
    start.pos = 0.0;
    start.speed = from;
    start.corner = true;
    drift::SpeedPoint end;
    end.pos = 1.0;
    end.speed = to;
    end.corner = true;

    drift::SpeedCurve curve;
    curve.setPoints({start, end});
    return curve;
}
drift::Clip curvedClip(const drift::SpeedCurve &curve, double srcInSec, double srcOutSec)
{
    drift::Clip clip;
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.srcIn = drift::secondsToUs(srcInSec);
    clip.srcOut = drift::secondsToUs(srcOutSec);
    clip.speedCurve = curve;
    clip.syncDurationFromSpeedCurve();
    return clip;
}
} // namespace

void CoreTest::speedCurveMatchesConstantSpeed()
{
    drift::Clip scalar;
    scalar.timelineStart = drift::secondsToUs(1.0);
    scalar.srcIn = drift::secondsToUs(2.0);
    scalar.srcOut = scalar.srcIn + drift::secondsToUs(8.0);
    scalar.speed = 2.0;
    scalar.timelineDuration = drift::secondsToUs(4.0);

    const drift::Clip curved = curvedClip(drift::SpeedCurve::flat(2.0), 2.0, 10.0);

    QCOMPARE(curved.timelineDuration, scalar.timelineDuration);
    for (int i = 0; i <= 20; ++i) {
        const drift::TimeUs at = scalar.timelineStart + (scalar.timelineDuration * i) / 20;
        QVERIFY(qAbs(curved.timelineToSourceUs(at) - scalar.timelineToSourceUs(at)) <= 2);
    }
}

void CoreTest::speedCurveRampRetimesDuration()
{
    // 1× ramping to 4× over a 10s source: ∫dp/(1+3p) = ln(4)/3.
    const drift::Clip clip = curvedClip(linearRamp(1.0, 4.0), 0.0, 10.0);

    const double expectedSeconds = 10.0 * std::log(4.0) / 3.0;
    QVERIFY(qAbs(drift::usToSeconds(clip.timelineDuration) - expectedSeconds) < 0.001);

    // And the inverse: p = (exp(3t/span) - 1) / 3.
    for (int i = 1; i < 10; ++i) {
        const double t = expectedSeconds * i / 10.0;
        const double expectedPos = (std::exp(3.0 * t / 10.0) - 1.0) / 3.0;
        const drift::TimeUs at = clip.timelineStart + drift::secondsToUs(t);
        const double actual = drift::usToSeconds(clip.timelineToSourceUs(at) - clip.srcIn) / 10.0;
        QVERIFY(qAbs(actual - expectedPos) < 0.002);
    }
}

void CoreTest::speedCurveMappingIsMonotonic()
{
    drift::SpeedPoint a;
    a.pos = 0.0;
    a.speed = 4.0;
    drift::SpeedPoint b;
    b.pos = 0.4;
    b.speed = 0.2;
    drift::SpeedPoint c;
    c.pos = 1.0;
    c.speed = 8.0;
    // Give the dip real tangents, so the flattening and not just the corner case is exercised.
    b.inDx = -0.1;
    b.outDx = 0.15;

    drift::SpeedCurve curve;
    curve.setPoints({a, b, c});
    const drift::Clip clip = curvedClip(curve, 0.0, 12.0);

    QVERIFY(clip.timelineDuration > 0);
    drift::TimeUs previous = -1;
    for (int i = 0; i <= 500; ++i) {
        const drift::TimeUs at = clip.timelineStart + (clip.timelineDuration * i) / 500;
        const drift::TimeUs source = clip.timelineToSourceUs(at);
        QVERIFY(source >= previous);
        QVERIFY(source >= clip.srcIn && source <= clip.srcOut);
        previous = source;
    }
}

void CoreTest::speedCurveSubRangePreservesShape()
{
    const drift::SpeedCurve curve = linearRamp(1.0, 4.0);
    const drift::SpeedCurve head = curve.subRange(0.0, 0.5);
    const drift::SpeedCurve tail = curve.subRange(0.5, 1.0);

    for (int i = 0; i <= 10; ++i) {
        const double f = i / 10.0;
        QVERIFY(qAbs(head.speedAt(f) - curve.speedAt(f * 0.5)) < 0.01);
        QVERIFY(qAbs(tail.speedAt(f) - curve.speedAt(0.5 + f * 0.5)) < 0.01);
    }
}

void CoreTest::speedCurveSerialization()
{
    drift::SpeedPoint mid;
    mid.pos = 0.5;
    mid.speed = 0.25;
    mid.inDx = -0.2;
    mid.inDy = 0.1;
    mid.outDx = 0.3;
    mid.outDy = -0.05;
    mid.corner = true;

    drift::SpeedPoint start;
    start.pos = 0.0;
    start.speed = 1.0;
    drift::SpeedPoint end;
    end.pos = 1.0;
    end.speed = 2.0;

    drift::SpeedCurve curve;
    curve.setPoints({start, mid, end});

    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-curve");
    clip.type = drift::ClipType::Video;
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(6.0);
    clip.speedCurve = curve;
    clip.syncDurationFromSpeedCurve();
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    const drift::Clip &out = loaded.tracks()[0].clips[0];
    QVERIFY(out.hasSpeedCurve());
    QCOMPARE(out.speedCurve.points().size(), 3);
    const drift::SpeedPoint &loadedMid = out.speedCurve.points().at(1);
    QCOMPARE(loadedMid.pos, 0.5);
    QCOMPARE(loadedMid.speed, 0.25);
    QCOMPARE(loadedMid.inDx, -0.2);
    QCOMPARE(loadedMid.outDx, 0.3);
    QCOMPARE(loadedMid.corner, true);
    QCOMPARE(out.speedCurve.retimedDurationUs(out.srcOut - out.srcIn), clip.timelineDuration);
}

void CoreTest::clipAnimationBezierHandlesRoundTrip()
{
    drift::ClipAnimation anim;
    anim.kindId = QStringLiteral("slideUp");
    anim.curve = drift::FadeCurve::Bezier;
    anim.shape.setHandles(QPointF(0.17, 0.67), QPointF(0.83, 0.2));

    const drift::ClipAnimation out = drift::clipAnimationFromJson(drift::clipAnimationToJson(anim));
    QCOMPARE(out.curve, drift::FadeCurve::Bezier);
    QVERIFY(out.shape.hasHandles());
    QCOMPARE(out.shape.handle1(), QPointF(0.17, 0.67));
    QCOMPARE(out.shape.handle2(), QPointF(0.83, 0.2));
}

void CoreTest::clipAnimationProgressWindows()
{
    const drift::TimeUs start = drift::secondsToUs(1.0);
    const drift::TimeUs dur = drift::secondsToUs(2.0);
    drift::ClipAnimation linear;
    linear.kindId = QStringLiteral("slideUp");
    linear.curve = drift::FadeCurve::Linear;
    linear.durationUs = drift::secondsToUs(0.5);

    QVERIFY(!drift::clipAnimationProgress(start, dur, drift::ClipAnimation{}, true, start).has_value());

    QCOMPARE(drift::clipAnimationProgress(start, dur, linear, true, start).value(), 0.0);
    QCOMPARE(drift::clipAnimationProgress(start, dur, linear, true, start + drift::secondsToUs(0.5)).value(), 1.0);
    QCOMPARE(drift::clipAnimationProgress(start, dur, linear, true, start + drift::secondsToUs(0.25)).value(), 0.5);
    QVERIFY(!drift::clipAnimationProgress(start, dur, linear, true, start - 1).has_value());
    QVERIFY(!drift::clipAnimationProgress(start, dur, linear, true, start + drift::secondsToUs(0.6)).has_value());

    const drift::TimeUs end = start + dur;
    QCOMPARE(drift::clipAnimationProgress(start, dur, linear, false, end - drift::secondsToUs(0.5)).value(), 0.0);
    QCOMPARE(drift::clipAnimationProgress(start, dur, linear, false, end).value(), 1.0);
    QVERIFY(!drift::clipAnimationProgress(start, dur, linear, false, end - drift::secondsToUs(0.6)).has_value());
    QVERIFY(!drift::clipAnimationProgress(start, dur, linear, false, end + 1).has_value());
}

// Easing specs and fade shapes are written through Glaze; these are the exact bytes the
// hand-written QJsonObject writers produced, so saved projects and preset files do not change.
void CoreTest::easingAndFadeShapeJsonUnchanged()
{
    const auto compact = [](const QJsonValue &value) {
        return value.isArray() ? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)
                               : QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
    };

    drift::EasingSpec hold;
    hold.kind = drift::EasingSpec::Kind::Hold;
    drift::EasingSpec elastic = drift::findBuiltinEasingPreset(QStringLiteral("elasticOut"))->spec;
    elastic.amplitude = 1.5;
    elastic.period = 0.4;
    drift::EasingSpec noFn;
    noFn.kind = drift::EasingSpec::Kind::Function;
    drift::EasingSpec bezier;
    bezier.kind = drift::EasingSpec::Kind::Bezier;
    bezier.x1 = 0.25;
    bezier.y1 = 0.1;
    bezier.x2 = 0.25;
    const std::pair<drift::EasingSpec, QByteArray> specs[] = {
        {drift::EasingSpec{}, R"({"kind":"linear"})"},
        {hold, R"({"kind":"hold"})"},
        {bezier, R"({"kind":"bezier","x1":0.25,"x2":0.25,"y1":0.1,"y2":1})"},
        {elastic, R"({"amplitude":1.5,"fn":"elasticOut","kind":"function","period":0.4})"},
        {noFn, R"({"amplitude":1,"fn":"","kind":"function","period":0.3})"},
    };
    for (const auto &[spec, bytes] : specs) {
        QCOMPARE(compact(spec.toJson()), bytes);
        QVERIFY(drift::EasingSpec::fromJson(spec.toJson()).approxEquals(spec, 0.0));
    }
    // Missing fields keep their defaults and fields another kind uses are ignored, as before.
    const drift::EasingSpec partial = drift::EasingSpec::fromJson(
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("bezier")}, {QStringLiteral("x1"), 0.3}});
    QCOMPARE(partial.x1, 0.3);
    QCOMPARE(partial.y2, 1.0);
    const drift::EasingSpec linear = drift::EasingSpec::fromJson(
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("linear")}, {QStringLiteral("x1"), 0.3}});
    QCOMPARE(linear.x1, 0.0);

    drift::FadeShape polyline;
    polyline.setPoints({QPointF(0.0, 0.0), QPointF(0.5, 0.8), QPointF(1.0, 1.0)});
    QCOMPARE(compact(polyline.toJson()), QByteArray(R"([{"g":0,"t":0},{"g":0.8,"t":0.5},{"g":1,"t":1}])"));
    QCOMPARE(compact(drift::FadeShape{}.toJson()), QByteArray("[]"));
    drift::FadeShape handles;
    handles.setHandles(QPointF(0.2, 0.1), QPointF(0.8, 0.9));
    QCOMPARE(compact(handles.toJson()), QByteArray(R"({"c1":[0.2,0.1],"c2":[0.8,0.9],"points":[]})"));

    QCOMPARE(drift::FadeShape::fromJson(polyline.toJson()).points(), polyline.points());
    const drift::FadeShape readHandles = drift::FadeShape::fromJson(handles.toJson());
    QVERIFY(readHandles.hasHandles());
    QCOMPARE(readHandles.handle2(), QPointF(0.8, 0.9));
    // An empty or missing shape stays unset, so that loading and saving does not change it. It gives the
    // same gains as the diagonal.
    for (const QJsonValue &unset : {QJsonValue(), QJsonValue(QJsonArray())}) {
        const drift::FadeShape shape = drift::FadeShape::fromJson(unset);
        QVERIFY(shape.isEmpty());
        QCOMPARE(shape.gainAt(0.3), 0.3);
        QCOMPARE(compact(shape.toJson()), QByteArray("[]"));
    }
}

// Keyframe tracks are written through Glaze; these are the bytes the hand-written writer produced,
// and the legacy track-wide interpolation is rewritten into per-key tangents by its slice.
void CoreTest::clipAnimationSerializationAndSample()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("anim-clip");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.animIn = {QStringLiteral("slideUp"), {}, drift::secondsToUs(1.0), drift::FadeCurve::Linear, {}};
    clip.animOut = {QStringLiteral("zoomIn"), {}, drift::secondsToUs(0.5), drift::FadeCurve::EqualPower, {}};
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks()[0].clips[0];
    QCOMPARE(c.animIn.kindId, QStringLiteral("slideUp"));
    QCOMPARE(c.animIn.durationUs, drift::secondsToUs(1.0));
    QCOMPARE(c.animIn.curve, drift::FadeCurve::Linear);
    QCOMPARE(c.animOut.kindId, QStringLiteral("zoomIn"));
    QCOMPARE(c.animOut.curve, drift::FadeCurve::EqualPower);

    // Motion no longer touches opacity: with no fade set the gain stays 1 through the animation.
    QCOMPARE(c.fadeMultiplier(drift::secondsToUs(0.5)), 1.0);
    const drift::ClipAnimSample midIn =
        drift::evaluateClipAnimation(c.timelineStart, c.timelineDuration, c.animIn, {},
                                     drift::secondsToUs(0.5), 100.0, 100.0);
    QVERIFY(midIn.dy > 0.0);

    drift::Clip zoom;
    zoom.timelineStart = 0;
    zoom.timelineDuration = drift::secondsToUs(2.0);
    zoom.animIn = {QStringLiteral("zoomIn"), {}, drift::secondsToUs(1.0), drift::FadeCurve::Linear, {}};
    const drift::ClipAnimSample zoomMid =
        drift::evaluateClipAnimation(zoom.timelineStart, zoom.timelineDuration, zoom.animIn, {},
                                     drift::secondsToUs(0.5), 100.0, 100.0);
    QVERIFY(qAbs(zoomMid.scale - 0.8) < 1e-6); // 0.6 + 0.4 * 0.5
    QVERIFY(zoomMid.scale < 1.0);

    // Smooth style bends motion progress vs linear at quarter-time.
    drift::Clip smoothZoom = zoom;
    smoothZoom.animIn.curve = drift::FadeCurve::Smooth;
    const drift::ClipAnimSample smoothMid =
        drift::evaluateClipAnimation(smoothZoom.timelineStart, smoothZoom.timelineDuration,
                                     smoothZoom.animIn, {}, drift::secondsToUs(0.25), 100.0, 100.0);
    const drift::ClipAnimSample linearQuarter =
        drift::evaluateClipAnimation(zoom.timelineStart, zoom.timelineDuration, zoom.animIn, {},
                                     drift::secondsToUs(0.25), 100.0, 100.0);
    QVERIFY(smoothMid.scale < linearQuarter.scale - 0.01);
}

void CoreTest::clipAnimationUnknownKindAndParametersRoundTrip()
{
    drift::ClipAnimation anim;
    anim.kindId = QStringLiteral("shader.ripple");
    anim.parameters.insert(QStringLiteral("strength"), 0.75);
    anim.parameters.insert(QStringLiteral("label"), QStringLiteral("x"));
    anim.durationUs = drift::secondsToUs(0.8);

    const QJsonObject json = drift::clipAnimationToJson(anim);
    QCOMPARE(json.value(QStringLiteral("kind")).toString(), QStringLiteral("shader.ripple"));
    QVERIFY(json.contains(QStringLiteral("parameters")));
    const drift::ClipAnimation back = drift::clipAnimationFromJson(json);
    QCOMPARE(back.kindId, QStringLiteral("shader.ripple"));
    QCOMPARE(back.parameters.value(QStringLiteral("strength")).toDouble(), 0.75);
    QCOMPARE(back.parameters.value(QStringLiteral("label")).toString(), QStringLiteral("x"));
    QCOMPARE(back.durationUs, drift::secondsToUs(0.8));

    QVERIFY(!drift::clipAnimationToJson(drift::ClipAnimation{}).contains(QStringLiteral("parameters")));
    QVERIFY(drift::clipAnimationFromJson(drift::clipAnimationToJson(drift::ClipAnimation{})).isNone());

    // evaluate ignores an id it does not know.
    const drift::ClipAnimSample sample =
        drift::evaluateClipAnimation(0, drift::secondsToUs(2.0), anim, anim, drift::secondsToUs(0.1), 100.0, 100.0);
    QCOMPARE(sample.dx, 0.0);
    QCOMPARE(sample.dy, 0.0);
    QCOMPARE(sample.scale, 1.0);

    // And it survives a whole-project save and load unchanged.
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Shape;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.animIn = anim;
    project.tracks()[0].clips.append(clip);
    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks()[0].clips[0].animIn.kindId, QStringLiteral("shader.ripple"));
    QCOMPARE(loaded.tracks()[0].clips[0].animIn.parameters.value(QStringLiteral("strength")).toDouble(), 0.75);
    QCOMPARE(loaded.tracks()[0].clips[0].fadeInUs, drift::TimeUs{0});
}

void CoreTest::transcriptJsonRoundTrip()
{
    const auto t = sampleTranscript();
    const auto back = drift::Transcript::fromJson(t->toJson());
    QVERIFY(back);
    QCOMPARE(back->words.size(), t->words.size());
    QCOMPARE(back->engine, t->engine);
    QCOMPARE(back->speakers.size(), 2);
    QVERIFY(back->diarized);
    QVERIFY(back->wordTimingsAligned);
    for (int i = 0; i < t->words.size(); ++i) {
        QCOMPARE(back->words[i].startUs, t->words[i].startUs);
        QCOMPARE(back->words[i].endUs, t->words[i].endUs);
        QCOMPARE(back->words[i].text, t->words[i].text);
        QCOMPARE(back->words[i].speaker, t->words[i].speaker);
        QCOMPARE(back->words[i].type, t->words[i].type);
        QCOMPARE(back->words[i].interpolated, t->words[i].interpolated);
    }
    QVERIFY(std::abs(back->words[2].confidence - 0.75f) < 1e-3f);
    QVERIFY(std::isnan(back->words[0].confidence));
}

void CoreTest::transcriptJsonUnchanged()
{
    drift::Transcript t;
    t.engine = QStringLiteral("e");
    t.language = QStringLiteral("en");
    t.createdAt = QDateTime(QDate(2024, 1, 2), QTime(3, 4, 5), QTimeZone::UTC);
    t.source = {QStringLiteral("/a"), 10, 20};
    t.wordTimingsAligned = true;
    t.speakers = {{QStringLiteral("s0"), QStringLiteral("A")}};
    drift::TranscriptWord hi;
    hi.startUs = 1000000;
    hi.endUs = 1500000;
    hi.text = QStringLiteral("hi");
    hi.speaker = 0;
    hi.confidence = 0.9f;
    drift::TranscriptWord um;
    um.startUs = 2000000;
    um.endUs = 2500000;
    um.text = QStringLiteral("um");
    um.type = drift::TranscriptTokenType::Filler;
    um.interpolated = true;
    t.words = {hi, um};
    QCOMPARE(QJsonDocument(t.toJson()).toJson(QJsonDocument::Compact),
             QByteArray(R"({"aligned":true,"c":[0.9,-1],"createdAt":"2024-01-02T03:04:05.000Z","d":[500,500],)"
                        R"("diarized":false,"engine":"e","i":[1],"k":"wf","language":"en","s":[0,-1],)"
                        R"("sourceMtime":20,"sourcePath":"/a","sourceSize":10,)"
                        R"("speakers":[{"id":"s0","label":"A"}],"t":[1000,2000],"x":["hi","um"]})"));
    const drift::TranscriptPtr back = drift::Transcript::fromJson(t.toJson());
    QVERIFY(back);
    QCOMPARE(back->words.size(), 2);
    QCOMPARE(back->words.at(1).type, drift::TranscriptTokenType::Filler);
    QVERIFY(back->words.at(1).interpolated);
    QVERIFY(std::isnan(back->words.at(1).confidence));
    QCOMPARE(back->toJson(), t.toJson());

    // Columns of different lengths are not a transcript.
    QJsonObject ragged = t.toJson();
    ragged.insert(QStringLiteral("d"), QJsonArray{500});
    QVERIFY(!drift::Transcript::fromJson(ragged));
    // A plain one has no optional columns.
    drift::Transcript plain;
    plain.words = {um};
    plain.words[0].interpolated = false;
    const QJsonObject plainJson = plain.toJson();
    QVERIFY(!plainJson.contains(QStringLiteral("s")));
    QVERIFY(!plainJson.contains(QStringLiteral("c")));
    QVERIFY(!plainJson.contains(QStringLiteral("i")));
    QVERIFY(!plainJson.contains(QStringLiteral("speakers")));
}

void CoreTest::transcriptWordsInRange()
{
    const auto t = sampleTranscript();
    QCOMPARE(t->wordsInRange(0, drift::secondsToUs(10)).size(), t->words.size());
    const QList<int> mid = t->wordsInRange(drift::secondsToUs(1.0), drift::secondsToUs(3.1));
    QCOMPARE(mid, (QList<int>{2, 3, 4, 5}));
    QVERIFY(t->wordsInRange(drift::secondsToUs(1.6), drift::secondsToUs(2.4)).isEmpty());
    QCOMPARE(t->speechTokenCount(), 6);
    QVERIFY(drift::isFillerWord(QStringLiteral("Umm,")));
    QVERIFY(!drift::isFillerWord(QStringLiteral("umbrella")));
}

void CoreTest::transcriptPhrasePacking()
{
    const auto t = sampleTranscript();
    const auto phrases = drift::packTranscriptPhrases(*t, 0, drift::secondsToUs(10),
                                                      drift::secondsToUs(0.7), 0, false, true);
    QCOMPARE(phrases.size(), 3);
    QCOMPARE(phrases[0].text, QStringLiteral("Hello world."));
    QCOMPARE(phrases[0].speaker, 0);
    QCOMPARE(phrases[1].text, QStringLiteral("(laughter)"));
    QCOMPARE(phrases[2].text, QStringLiteral("Next speaker, here"));
    QCOMPARE(phrases[2].firstWord, 5);
    QCOMPARE(phrases[2].lastWord, 7);

    const auto withFillers = drift::packTranscriptPhrases(*t, 0, drift::secondsToUs(10),
                                                          drift::secondsToUs(0.7), 0, true, false);
    QCOMPARE(withFillers.size(), 2);
    QCOMPARE(withFillers[0].text, QStringLiteral("Hello world. um"));

    const auto capped = drift::packTranscriptPhrases(*t, 0, drift::secondsToUs(10),
                                                     drift::secondsToUs(5), 1, false, false);
    QCOMPARE(capped.size(), 5);
}

void CoreTest::transcriptCuesUseMeasuredTimings()
{
    const auto t = sampleTranscript();
    const auto cues = drift::cuesFromTranscript(*t, 0, drift::secondsToUs(10), 42, 1, 1);
    QCOMPARE(cues.size(), 6);
    QCOMPARE(cues[0].startUs, drift::secondsToUs(0.5));
    QCOMPARE(cues[0].endUs, drift::secondsToUs(0.8));
    QCOMPARE(cues[4].text, QStringLiteral("speaker,"));
    QCOMPARE(cues[4].startUs, drift::secondsToUs(3.3));
}

void CoreTest::transcriptSavedWithAssetNotHashed()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("a1");
    asset.path = QStringLiteral("/tmp/x.mp4");
    asset.kind = drift::MediaKind::Video;
    project.addAsset(asset);
    const QString hashBefore = project.contentHash();
    project.setTranscript(QStringLiteral("a1"), sampleTranscript());
    QCOMPARE(project.contentHash(), hashBefore);

    const drift::Project back = drift::Project::fromJson(project.toJson()).value();
    QVERIFY(back.transcript(QStringLiteral("a1")));
    QCOMPARE(back.transcript(QStringLiteral("a1"))->words.size(), 8);

    // A transcript for an asset that no longer exists is not written.
    drift::Project orphan;
    orphan.setTranscript(QStringLiteral("gone"), sampleTranscript());
    QVERIFY(!drift::Project::fromJson(orphan.toJson()).value().transcript(QStringLiteral("gone")));
}

void CoreTest::imageSequencePathRoundTrip()
{
    const QString raw = QStringLiteral("/home/u/a#b/100%/render_%04d.png#start=1&fps=24:1");
    QVERIFY(!drift::isImageSequencePath(raw)); // unescaped '%' in the directory is not a pattern
    const QString path = QStringLiteral("/home/u/a#b/100%%/render_%04d.png#start=1&fps=24:1");
    const auto seq = drift::parseImageSequencePath(path);
    QVERIFY(seq.has_value());
    QCOMPARE(seq->pattern, QStringLiteral("/home/u/a#b/100%%/render_%04d.png"));
    QCOMPARE(seq->start, 1);
    QCOMPARE(seq->fpsNum, 24);
    QCOMPARE(seq->fpsDen, 1);
    QCOMPARE(drift::imageSequencePath(*seq), path);
    QCOMPARE(drift::imageSequenceFramePath(*seq, 7), QStringLiteral("/home/u/a#b/100%/render_0007.png"));
    QCOMPARE(QFileInfo(path).suffix().contains(QLatin1Char('#')), true);

    QVERIFY(drift::parseImageSequencePath(QStringLiteral("/x/shot.%d.exr#start=1001&fps=24000:1001")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/shot.exr#start=1&fps=24:1")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/%d_%d.png#start=1&fps=24:1")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/%s.png#start=1&fps=24:1")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/a_%d.png#start=1&fps=0:1")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/a_%d.png#start=1&fps=24:0")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/a_%d.png#start=-1&fps=24:1")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/a_%d.png")).has_value());
    QCOMPARE(drift::imageSequenceFramePath(*drift::parseImageSequencePath(QStringLiteral("/x/shot.%d.exr#start=1001&fps=24:1")), 1001),
             QStringLiteral("/x/shot.1001.exr"));
}

void CoreTest::imageSequenceFpsRationals()
{
    struct Case { double fps; int num; int den; };
    const Case cases[] = {{23.976, 24000, 1001}, {29.97, 30000, 1001}, {59.94, 60000, 1001},
                          {47.952, 48000, 1001}, {119.88, 120000, 1001}, {24.0, 24, 1},
                          {25.0, 25, 1}, {12.5, 25, 2}, {7.123, 7123, 1000}};
    for (const Case &c : cases) {
        drift::ImageSequence seq;
        drift::setImageSequenceFps(seq, c.fps);
        QCOMPARE(seq.fpsNum, c.num);
        QCOMPARE(seq.fpsDen, c.den);
    }
}

void CoreTest::imageSequenceDisplayName()
{
    drift::ImageSequence seq;
    seq.pattern = QStringLiteral("/a/b/render_%04d.png");
    seq.start = 1;
    QCOMPARE(drift::imageSequenceDisplayName(seq, 240), QStringLiteral("render_[0001-0240].png"));
    seq.pattern = QStringLiteral("/a/b/shot.%d.exr");
    seq.start = 1001;
    QCOMPARE(drift::imageSequenceDisplayName(seq, 10), QStringLiteral("shot.[1001-1010].exr"));
}

void CoreTest::imageSequenceDetection()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto touch = [&](const QString &name) -> QString {
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::WriteOnly))
            QTest::qFail("cannot create fixture file", __FILE__, __LINE__);
        return dir.filePath(name);
    };
    auto fileList = [&](const QString &fmt, int from, int to) {
        QStringList out;
        for (int i = from; i <= to; ++i)
            out << touch(fmt.arg(i, 4, 10, QLatin1Char('0')));
        return out;
    };

    // Padded run with a gap at 0006; 0007 and 0008 are selected but past it.
    QStringList padded = fileList(QStringLiteral("r_%1.png"), 1, 5);
    padded << touch(QStringLiteral("r_0007.png")) << touch(QStringLiteral("r_0008.png"));
    auto found = drift::detectImageSequences(padded);
    QCOMPARE(found.size(), 1);
    QCOMPARE(found[0].frameCount, 5);
    QCOMPARE(found[0].skippedAfterGap, 2);
    QCOMPARE(found[0].consumedPaths.size(), 7);
    QCOMPARE(found[0].sequence.start, 1);
    QCOMPARE(found[0].sequence.pattern, dir.filePath(QStringLiteral("r_%04d.png")));
    QCOMPARE(found[0].displayName, QStringLiteral("r_[0001-0005].png"));

    // One frame picked from a longer run on disk.
    found = drift::detectImageSequences({dir.filePath(QStringLiteral("r_0003.png"))});
    QCOMPARE(found.size(), 1);
    QCOMPARE(found[0].sequence.start, 3);
    QCOMPARE(found[0].frameCount, 3);
    QCOMPARE(found[0].skippedAfterGap, 0);

    // Unpadded, mixed widths (9, 10, 11).
    QStringList plain;
    for (int i = 9; i <= 11; ++i) {
        QFile f(dir.filePath(QStringLiteral("u%1.jpg").arg(i)));
        QVERIFY(f.open(QIODevice::WriteOnly));
        plain << f.fileName();
    }
    found = drift::detectImageSequences(plain);
    QCOMPARE(found.size(), 1);
    QCOMPARE(found[0].sequence.pattern, dir.filePath(QStringLiteral("u%d.jpg")));
    QCOMPARE(found[0].sequence.start, 9);
    QCOMPARE(found[0].frameCount, 3);

    // Numbered stills below the minimum, a non-image and an unnumbered image stay untouched.
    const QStringList few = {touch(QStringLiteral("p1.png")), touch(QStringLiteral("p2.png")),
                             touch(QStringLiteral("notes7.txt")), touch(QStringLiteral("cover.png"))};
    QVERIFY(drift::detectImageSequences(few).isEmpty());
    QCOMPARE(drift::detectImageSequences(few, 2).size(), 1);

    // Zero-padded runs of different widths are separate sequences, in input order.
    QStringList mixed;
    for (int i = 1; i <= 3; ++i)
        mixed << touch(QStringLiteral("m_%1.png").arg(i, 3, 10, QLatin1Char('0')));
    for (int i = 1; i <= 3; ++i)
        mixed << touch(QStringLiteral("m_%1.png").arg(i, 5, 10, QLatin1Char('0')));
    found = drift::detectImageSequences(mixed);
    QCOMPARE(found.size(), 2);
    QCOMPARE(found[0].sequence.pattern, dir.filePath(QStringLiteral("m_%03d.png")));
    QCOMPARE(found[1].sequence.pattern, dir.filePath(QStringLiteral("m_%05d.png")));
}

QTEST_MAIN(CoreTest)
