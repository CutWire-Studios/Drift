#include <QtTest>

#include "core/project/media/SourceFrameFit.h"
#include "core/project/ProjectDiff.h"
#include "core/project/Project.h"
#include "core/interchange/InterchangeReport.h"
#include "core/project/SubtitleCue.h"
#include "core/project/Transcript.h"
#include "core/edit/commands/ProjectCommands.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/text/animation/TextAnimator.h"
#include "core/effects/EffectStackStore.h"
#include "core/text/TextPresetStore.h"
#include "core/project/sources/Model3dSource.h"
#include "core/project/sources/VectorSource.h"
#include "core/edit/TimelineOps.h"
#include "core/edit/CutOps.h"
#include "core/project/Transition.h"
#include "CoreTestSupport.h"
#include "CoreTest.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QRegularExpression>
#include <QUuid>

void CoreTest::insertTrackAtTopAllowsDuplicateTypes()
{
    drift::Project project;
    QCOMPARE(project.tracks().size(), 1);
    QCOMPARE(project.tracks()[0].type, drift::TrackType::Video);

    const int first = drift::insertTrackAtTopForClipType(project, drift::ClipType::Video);
    QCOMPARE(first, 0);
    QCOMPARE(project.tracks().size(), 2);
    QCOMPARE(project.tracks()[0].type, drift::TrackType::Video);
    QCOMPARE(project.tracks()[1].type, drift::TrackType::Video);

    const int second = drift::insertTrackAtTopForClipType(project, drift::ClipType::Audio);
    QCOMPARE(second, 0);
    QCOMPARE(project.tracks().size(), 3);
    QCOMPARE(project.tracks()[0].type, drift::TrackType::Audio);
}

void CoreTest::loopedClipMapsSplitsAndMerges()
{
    using drift::secondsToUs;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-loop");
    clip.assetId = QStringLiteral("asset-loop");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = secondsToUs(10.0);
    clip.timelineDuration = secondsToUs(7.0);
    clip.srcIn = secondsToUs(1.0);
    clip.srcOut = secondsToUs(3.0);
    clip.loop = true;
    clip.loopOffsetUs = secondsToUs(0.5);
    QVERIFY(clip.loops());
    QCOMPARE(clip.loopPeriodUs(), secondsToUs(2.0));

    // Starts half a second into the range, wraps back to srcIn 1.5 s later.
    QCOMPARE(clip.timelineToSourceUs(secondsToUs(10.0)), secondsToUs(1.5));
    QCOMPARE(clip.timelineToSourceUs(secondsToUs(11.0)), secondsToUs(2.5));
    QCOMPARE(clip.timelineToSourceUs(secondsToUs(11.5)), secondsToUs(1.0));
    QCOMPARE(clip.timelineToSourceUs(secondsToUs(16.0)), secondsToUs(1.5));
    QCOMPARE(clip.sourceUsToClipLocalUs(secondsToUs(1.0)), secondsToUs(1.5));

    drift::Clip reversed = clip;
    reversed.reverse = true;
    QCOMPARE(reversed.timelineToSourceUs(secondsToUs(10.0)), secondsToUs(2.5));
    QCOMPARE(reversed.timelineToSourceUs(secondsToUs(11.5)), secondsToUs(3.0));

    // Speed keeps the length and fits more passes into it.
    drift::Clip fast = clip;
    fast.speed = 2.0;
    fast.syncSrcOutFromSpeed(secondsToUs(60.0));
    QCOMPARE(fast.timelineDuration, secondsToUs(7.0));
    QCOMPARE(fast.timelineToSourceUs(secondsToUs(11.0)), secondsToUs(1.5));

    // A split keeps the range on both halves and the tail resumes where the head stopped.
    drift::Clip head = clip;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, secondsToUs(3.0)));
    QCOMPARE(head.srcIn, clip.srcIn);
    QCOMPARE(head.srcOut, clip.srcOut);
    QCOMPARE(tail.srcIn, clip.srcIn);
    QCOMPARE(tail.srcOut, clip.srcOut);
    QCOMPARE(tail.loopOffsetUs, secondsToUs(1.5));
    for (const double t : {13.0, 14.25, 16.9})
        QCOMPARE(tail.timelineToSourceUs(secondsToUs(t)), clip.timelineToSourceUs(secondsToUs(t)));

    QVERIFY(drift::clipsCanMerge(head, tail));
    const drift::Clip merged = drift::mergeClips(head, tail);
    QCOMPARE(merged.timelineDuration, clip.timelineDuration);
    QCOMPARE(merged.loopOffsetUs, clip.loopOffsetUs);

    drift::Project project;
    project.tracks()[0].clips.append(clip);
    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks()[0].clips[0].loop, true);
    QCOMPARE(loaded.tracks()[0].clips[0].loopOffsetUs, secondsToUs(0.5));
}

// A cut should be invisible: play the two halves and you should see exactly what the whole clip
// showed. Key times are clip-relative, so the tail has to carry its curve back onto its own start
// and keep the value the animation held at the cut. Before this, the tail replayed the whole
// animation `offset` later.
void CoreTest::splitCarriesTheAnimationOntoBothHalves()
{
    drift::Clip head;
    head.id = QStringLiteral("head");
    head.type = drift::ClipType::Video;
    head.timelineStart = 0;
    head.timelineDuration = drift::secondsToUs(8.0);
    head.srcIn = 0;
    head.srcOut = drift::secondsToUs(8.0);
    head.positionX.setKeyframe(0, 0.0);
    head.positionX.setKeyframe(drift::secondsToUs(8.0), 800.0);

    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(4.0)));

    // The head keeps its keys, including the one past the cut: it still shapes the curve inside
    // the range the head now covers.
    QCOMPARE(head.positionX.keyframes().size(), 2);
    QCOMPARE(head.positionX.evaluateAt(drift::secondsToUs(4.0)), 400.0);

    // The tail starts where the head left off and ends where the original did.
    QCOMPARE(tail.positionX.evaluateAt(0), 400.0);
    QCOMPARE(tail.positionX.evaluateAt(drift::secondsToUs(4.0)), 800.0);

    // Same value either side of the cut, which is what makes the split invisible.
    QCOMPARE(head.positionX.evaluateAt(head.timelineDuration), tail.positionX.evaluateAt(0));

    // Effect parameter curves ride along the same way.
    drift::Clip graded;
    graded.id = QStringLiteral("graded");
    graded.type = drift::ClipType::Video;
    graded.timelineDuration = drift::secondsToUs(4.0);
    graded.srcIn = 0;
    graded.srcOut = drift::secondsToUs(4.0);
    drift::Effect effect;
    effect.catalogId = QStringLiteral("adjust.contrast");
    effect.paramKeyframes[QStringLiteral("contrast")].setKeyframe(0, 0.0);
    effect.paramKeyframes[QStringLiteral("contrast")].setKeyframe(drift::secondsToUs(4.0), 1.0);
    graded.effects.append(effect);

    drift::Clip gradedTail;
    QVERIFY(drift::splitClipAtOffset(graded, gradedTail, drift::secondsToUs(2.0)));
    QCOMPARE(gradedTail.effects.size(), 1);
    QCOMPARE(gradedTail.effects.at(0).paramKeyframes.value(QStringLiteral("contrast")).evaluateAt(0),
             0.5);
}

void CoreTest::clipSplitMergeRoundTrip()
{
    drift::Clip head;
    head.id = QStringLiteral("head");
    head.type = drift::ClipType::Video;
    head.assetId = QStringLiteral("asset-a");
    head.path = QStringLiteral("/tmp/a.mp4");
    head.timelineStart = 0;
    head.timelineDuration = drift::secondsToUs(4.0);
    head.srcIn = drift::secondsToUs(1.0);
    head.srcOut = drift::secondsToUs(5.0);
    head.speed = 1.0;

    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(2.0)));
    tail.id = QStringLiteral("tail");
    QCOMPARE(head.timelineDuration, drift::secondsToUs(2.0));
    QCOMPARE(tail.timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(head.srcOut, drift::secondsToUs(3.0));
    QCOMPARE(tail.srcIn, drift::secondsToUs(3.0));
    QVERIFY(drift::clipsCanMerge(head, tail));

    const drift::Clip merged = drift::mergeClips(head, tail);
    QCOMPARE(merged.timelineDuration, drift::secondsToUs(4.0));
    QCOMPARE(merged.srcIn, drift::secondsToUs(1.0));
    QCOMPARE(merged.srcOut, drift::secondsToUs(5.0));

    // Reverse split: earlier half maps to higher source.
    drift::Clip rev;
    rev.id = QStringLiteral("rev");
    rev.type = drift::ClipType::Video;
    rev.assetId = QStringLiteral("asset-a");
    rev.path = QStringLiteral("/tmp/a.mp4");
    rev.timelineStart = 0;
    rev.timelineDuration = drift::secondsToUs(4.0);
    rev.srcIn = drift::secondsToUs(1.0);
    rev.srcOut = drift::secondsToUs(5.0);
    rev.reverse = true;
    drift::Clip revTail;
    QVERIFY(drift::splitClipAtOffset(rev, revTail, drift::secondsToUs(2.0)));
    revTail.id = QStringLiteral("rev-tail");
    QCOMPARE(rev.srcIn, drift::secondsToUs(3.0));
    QCOMPARE(rev.srcOut, drift::secondsToUs(5.0));
    QCOMPARE(revTail.srcIn, drift::secondsToUs(1.0));
    QCOMPARE(revTail.srcOut, drift::secondsToUs(3.0));
    QVERIFY(drift::clipsCanMerge(rev, revTail));
}

void CoreTest::subtitleClipsMergeWithGaps()
{
    auto subtitleClip = [](const QString &id, double startSec, double durSec,
                           const QList<drift::SubtitleCue> &cues) {
        drift::Clip clip;
        clip.id = id;
        clip.type = drift::ClipType::Subtitle;
        clip.timelineStart = drift::secondsToUs(startSec);
        clip.timelineDuration = drift::secondsToUs(durSec);
        clip.srcIn = 0;
        clip.srcOut = clip.timelineDuration;
        clip.subtitleCues = cues;
        return clip;
    };
    auto cue = [](double s, double e, const QString &text) {
        return drift::SubtitleCue{drift::secondsToUs(s), drift::secondsToUs(e), text, {}, {}, {}, {}};
    };

    drift::Clip a = subtitleClip(QStringLiteral("a"), 10.0, 2.0, {cue(0.0, 1.0, QStringLiteral("one"))});
    a.textStyle.pixelSize = 80;
    a.positionX.setKeyframe(0, 123.0);
    drift::Clip b = subtitleClip(QStringLiteral("b"), 15.0, 3.0, {cue(0.5, 2.0, QStringLiteral("three"))});
    b.textStyle.pixelSize = 30;
    b.fadeOutUs = drift::secondsToUs(0.25);
    const drift::Clip c = subtitleClip(QStringLiteral("c"), 12.0, 1.0, {cue(0.0, 1.0, QStringLiteral("two"))});

    QVERIFY(!drift::subtitleClipsCanMerge({a}));
    drift::Clip video = a;
    video.type = drift::ClipType::Video;
    QVERIFY(!drift::subtitleClipsCanMerge({a, video}));
    QVERIFY(drift::subtitleClipsCanMerge({b, a, c}));

    const drift::Clip merged = drift::mergeSubtitleClips({b, a, c});
    QCOMPARE(merged.id, QStringLiteral("a"));
    QCOMPARE(merged.timelineStart, drift::secondsToUs(10.0));
    QCOMPARE(merged.timelineDuration, drift::secondsToUs(8.0));
    QCOMPARE(merged.srcIn, drift::TimeUs{0});
    QCOMPARE(merged.srcOut, drift::secondsToUs(8.0));
    QCOMPARE(merged.textStyle.pixelSize, 80);
    QCOMPARE(merged.positionX.keyframes().size(), 1);
    QCOMPARE(merged.fadeOutUs, drift::secondsToUs(0.25));
    QCOMPARE(merged.subtitleCues.size(), 3);
    QCOMPARE(merged.subtitleCues.at(0).text, QStringLiteral("one"));
    QCOMPARE(merged.subtitleCues.at(0).startUs, drift::TimeUs{0});
    QCOMPARE(merged.subtitleCues.at(1).text, QStringLiteral("two"));
    QCOMPARE(merged.subtitleCues.at(1).startUs, drift::secondsToUs(2.0));
    QCOMPARE(merged.subtitleCues.at(1).endUs, drift::secondsToUs(3.0));
    QCOMPARE(merged.subtitleCues.at(2).text, QStringLiteral("three"));
    QCOMPARE(merged.subtitleCues.at(2).startUs, drift::secondsToUs(5.5));
    QCOMPARE(merged.subtitleCues.at(2).endUs, drift::secondsToUs(7.0));
    QCOMPARE(merged.name, drift::subtitleClipName(merged.subtitleCues));

    drift::Clip head = merged;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(4.0)));
    tail.id = QStringLiteral("tail");
    const drift::Clip rejoined = drift::mergeSubtitleClips({tail, head});
    QCOMPARE(rejoined.timelineStart, merged.timelineStart);
    QCOMPARE(rejoined.timelineDuration, merged.timelineDuration);
    QCOMPARE(rejoined.subtitleCues.size(), merged.subtitleCues.size());
    for (int i = 0; i < merged.subtitleCues.size(); ++i) {
        QCOMPARE(rejoined.subtitleCues.at(i).startUs, merged.subtitleCues.at(i).startUs);
        QCOMPARE(rejoined.subtitleCues.at(i).endUs, merged.subtitleCues.at(i).endUs);
        QCOMPARE(rejoined.subtitleCues.at(i).text, merged.subtitleCues.at(i).text);
    }
}

void CoreTest::subtitlesFollowRetimedClip()
{
    auto cue = [](double s, double e, const QString &text, const QString &source) {
        return drift::SubtitleCue{drift::secondsToUs(s), drift::secondsToUs(e), text, source, {}, {}, {}};
    };

    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    // A 10 s clip at 2 s, with captions generated across all of it.
    drift::Clip video;
    video.id = QStringLiteral("v");
    video.type = drift::ClipType::Video;
    video.assetId = QStringLiteral("asset");
    video.timelineStart = drift::secondsToUs(2.0);
    video.timelineDuration = drift::secondsToUs(10.0);
    video.srcIn = 0;
    video.srcOut = drift::secondsToUs(10.0);
    project.tracks()[1].clips.append(video);

    drift::Clip subs;
    subs.id = QStringLiteral("s");
    subs.type = drift::ClipType::Subtitle;
    subs.timelineStart = video.timelineStart;
    subs.timelineDuration = video.timelineDuration;
    subs.srcOut = subs.timelineDuration;
    subs.subtitleCues = {
        cue(1.0, 2.0, QStringLiteral("one"), QStringLiteral("asset")),
        cue(6.0, 8.0, QStringLiteral("two"), QStringLiteral("asset")),
        cue(9.0, 9.5, QStringLiteral("typed"), QString()),
    };
    project.tracks()[0].clips.append(subs);

    // Double speed: the clip plays in 5 s and every linked cue lands at half its offset.
    const drift::Project before = project;
    drift::Clip &fast = project.tracks()[1].clips[0];
    fast.speed = 2.0;
    fast.timelineDuration = drift::secondsToUs(5.0);
    drift::retimeLinkedSubtitles(before, project);

    const drift::Clip &out = project.tracks().at(0).clips.at(0);
    QCOMPARE(out.timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(out.timelineDuration, drift::secondsToUs(5.0));
    QCOMPARE(out.srcOut, out.timelineDuration);
    QCOMPARE(out.subtitleCues.size(), 3);
    QCOMPARE(out.subtitleCues.at(0).startUs, drift::secondsToUs(0.5));
    QCOMPARE(out.subtitleCues.at(0).endUs, drift::secondsToUs(1.0));
    QCOMPARE(out.subtitleCues.at(1).startUs, drift::secondsToUs(3.0));
    QCOMPARE(out.subtitleCues.at(1).endUs, drift::secondsToUs(4.0));
    // A hand-written cue isn't tied to the media and stays where it was put.
    QCOMPARE(out.subtitleCues.at(2).text, QStringLiteral("typed"));
    QCOMPARE(out.subtitleCues.at(2).startUs, drift::secondsToUs(9.0));

    // Reversed, the words play back to front: "two" now comes first.
    const drift::Project forward = project;
    project.tracks()[1].clips[0].reverse = true;
    drift::retimeLinkedSubtitles(forward, project);
    const drift::Clip &rev = project.tracks().at(0).clips.at(0);
    QCOMPARE(rev.timelineDuration, drift::secondsToUs(5.0));
    QCOMPARE(rev.subtitleCues.at(0).text, QStringLiteral("two"));
    QCOMPARE(rev.subtitleCues.at(0).startUs, drift::secondsToUs(1.0));
    QCOMPARE(rev.subtitleCues.at(0).endUs, drift::secondsToUs(2.0));

    // Nothing retimed: nothing moves.
    const drift::Project same = project;
    drift::retimeLinkedSubtitles(same, project);
    QCOMPARE(project.tracks().at(0).clips.at(0).subtitleCues.at(0).startUs, drift::secondsToUs(1.0));
}

// A pre-v5 project put one mask directly on the clip under the old "matte" spelling. It has to
// come back as a Media mask on a linked adjustment, and — the part that is easy to get wrong —
// full-frame: the old shape ignored its rect entirely, so the serialized w/h defaults of 0.6
// would suddenly crop the cutout to 60% of the frame.
void CoreTest::legacyClipMaskMigratesToAnAdjustmentLane()
{
    const QJsonObject clip{
        {QStringLiteral("id"), QStringLiteral("clip-1")},
        {QStringLiteral("type"), QStringLiteral("video")},
        {QStringLiteral("timelineStartUs"), 0},
        {QStringLiteral("timelineDurationUs"), qint64(drift::secondsToUs(3.0))},
        {QStringLiteral("mask"),
         QJsonObject{{QStringLiteral("shape"), QStringLiteral("matte")},
                     {QStringLiteral("w"), 0.6},
                     {QStringLiteral("h"), 0.6},
                     {QStringLiteral("invert"), true},
                     {QStringLiteral("mattePath"), QStringLiteral("/tmp/mattes/old.mkv")},
                     {QStringLiteral("matteSrcOffsetUs"), qint64(drift::secondsToUs(2.0))}}},
    };
    const QJsonObject json{
        {QStringLiteral("version"), 4},
        {QStringLiteral("tracks"),
         QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("video")},
                                {QStringLiteral("clips"), QJsonArray{clip}}}}},
    };

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    // Nothing left on the clip; one lane carrying it instead.
    QCOMPARE(loaded.tracks().at(0).clips.at(0).mask.shape, drift::MaskShape::None);
    const QList<drift::LaneMask> masks =
        drift::laneMasksAt(loaded, 0, drift::secondsToUs(1.0), loaded.tracks().at(0).clips.at(0).id);
    QCOMPARE(masks.size(), 1);
    const drift::Mask &mask = masks.constFirst().mask;
    QCOMPARE(mask.shape, drift::MaskShape::Media);
    QCOMPARE(mask.mediaPath, QStringLiteral("/tmp/mattes/old.mkv"));
    QCOMPARE(mask.mediaSrcOffsetUs, drift::secondsToUs(2.0));
    QCOMPARE(mask.invert, true);
    QCOMPARE(mask.w, 1.0);
    QCOMPARE(mask.h, 1.0);

    // Pinned to the clip, so every later move/trim keeps it aligned.
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(loaded, 0, 0);
    QCOMPARE(pinned.size(), 1);
    const drift::Clip &adjustment =
        loaded.tracks().at(pinned.constFirst().trackIndex).clips.at(pinned.constFirst().clipIndex);
    QCOMPARE(adjustment.linkedClipId, QStringLiteral("clip-1"));
    QCOMPARE(adjustment.timelineDuration, drift::secondsToUs(3.0));
}

void CoreTest::physicalOverlapTransitionWindow()
{
    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip clipA;
    clipA.id = QStringLiteral("a");
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(2.0);

    drift::Clip clipB;
    clipB.id = QStringLiteral("b");
    clipB.timelineStart = drift::secondsToUs(1.5);
    clipB.timelineDuration = drift::secondsToUs(2.0);

    track.clips.append(clipA);
    track.clips.append(clipB);

    QVERIFY(drift::clipsPhysicallyOverlap(clipA, clipB));
    QCOMPARE(drift::physicalOverlapDurationUs(clipA, clipB), drift::secondsToUs(0.5));

    drift::Transition transition;
    transition.fromClipId = clipA.id;
    transition.toClipId = clipB.id;
    transition.durationUs = drift::secondsToUs(1.0); // ignored when overlapping

    drift::TimeUs startUs = 0;
    drift::TimeUs endUs = 0;
    QVERIFY(drift::transitionWindow(track, transition, startUs, endUs));
    QCOMPARE(startUs, drift::secondsToUs(1.5));
    QCOMPARE(endUs, drift::secondsToUs(2.0));
}

void CoreTest::adjacentTransitionWindowClampsToClipExtents()
{
    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip clipA;
    clipA.id = QStringLiteral("a");
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(6.9);

    drift::Clip clipB;
    clipB.id = QStringLiteral("b");
    clipB.timelineStart = drift::secondsToUs(6.9);
    clipB.timelineDuration = drift::secondsToUs(12.0);

    track.clips.append(clipA);
    track.clips.append(clipB);

    drift::Transition transition;
    transition.fromClipId = clipA.id;
    transition.toClipId = clipB.id;
    transition.durationUs = drift::secondsToUs(23.6);

    drift::TimeUs startUs = 0;
    drift::TimeUs endUs = 0;
    QVERIFY(drift::transitionWindow(track, transition, startUs, endUs));
    // Unclamped this is −4.9s … 18.7s (cut 6.9s ± 11.8s). The window must stay inside the clips.
    QCOMPARE(startUs, clipA.timelineStart);
    QVERIFY(startUs >= 0);
    QVERIFY(endUs <= clipB.timelineEnd());
    QCOMPARE(endUs, clipA.timelineEnd() + transition.durationUs / 2);
}

void CoreTest::clampClipStartNoOverlapPushesPastBlockers()
{
    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip blocker;
    blocker.id = QStringLiteral("blocker");
    blocker.timelineStart = drift::secondsToUs(1.0);
    blocker.timelineDuration = drift::secondsToUs(2.0);
    track.clips.append(blocker);

    drift::Clip moving;
    moving.id = QStringLiteral("moving");
    moving.timelineDuration = drift::secondsToUs(1.0);

    const QSet<QString> exclude{moving.id};
    // Dropping into the blocker should land just after it.
    QCOMPARE(drift::clampClipStartNoOverlap(track, exclude, drift::secondsToUs(1.5),
                                            moving.timelineDuration),
             drift::secondsToUs(3.0));
    // Abutting the blocker is allowed.
    QCOMPARE(drift::clampClipStartNoOverlap(track, exclude, drift::secondsToUs(3.0),
                                            moving.timelineDuration),
             drift::secondsToUs(3.0));
    // Clear space before the blocker stays put.
    QCOMPARE(drift::clampClipStartNoOverlap(track, exclude, 0, moving.timelineDuration), 0);
}

void CoreTest::placeClipStartNoOverlapPrefersLeftSlot()
{
    drift::Track track;
    track.type = drift::TrackType::Video;
    drift::Clip first;
    first.id = QStringLiteral("first");
    first.timelineStart = 0;
    first.timelineDuration = drift::secondsToUs(1.0);
    drift::Clip blocker;
    blocker.id = QStringLiteral("blocker");
    blocker.timelineStart = drift::secondsToUs(4.0);
    blocker.timelineDuration = drift::secondsToUs(2.0);
    track.clips = {first, blocker};

    const QSet<QString> exclude{QStringLiteral("moving")};
    const drift::TimeUs one = drift::secondsToUs(1.0);
    // Running into the blocker from the left lands against its left edge.
    QCOMPARE(drift::placeClipStartNoOverlap(track, exclude, drift::secondsToUs(3.5), one),
             drift::secondsToUs(3.0));
    // Starting inside the blocker still pushes past it.
    QCOMPARE(drift::placeClipStartNoOverlap(track, exclude, drift::secondsToUs(4.5), one),
             drift::secondsToUs(6.0));
    // Clear space stays put.
    QCOMPARE(drift::placeClipStartNoOverlap(track, exclude, drift::secondsToUs(2.0), one),
             drift::secondsToUs(2.0));
    // The left slot is only 3 s wide, so a 3.5 s clip has no room.
    QCOMPARE(drift::placeClipStartNoOverlap(track, exclude, drift::secondsToUs(1.5),
                                            drift::secondsToUs(3.5)),
             drift::TimeUs(-1));

    QCOMPARE(drift::groupShiftNoOverlap({{&track, drift::secondsToUs(3.5), one}}, exclude),
             std::optional<drift::TimeUs>(-drift::secondsToUs(0.5)));
    QVERIFY(!drift::groupShiftNoOverlap({{&track, drift::secondsToUs(1.5), drift::secondsToUs(3.5)}},
                                        exclude));
}

void CoreTest::clampTrimEdgesIgnoreExistingOverlaps()
{
    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip left;
    left.id = QStringLiteral("left");
    left.timelineStart = 0;
    left.timelineDuration = drift::secondsToUs(2.0);

    drift::Clip mid;
    mid.id = QStringLiteral("mid");
    mid.timelineStart = drift::secondsToUs(1.0); // already overlaps left
    mid.timelineDuration = drift::secondsToUs(2.0);

    drift::Clip right;
    right.id = QStringLiteral("right");
    right.timelineStart = drift::secondsToUs(4.0);
    right.timelineDuration = drift::secondsToUs(1.0);

    track.clips.append(left);
    track.clips.append(mid);
    track.clips.append(right);

    const QSet<QString> excludeMid{mid.id};
    // Extending mid left must not jump past the already-overlapping left clip.
    QCOMPARE(drift::clampClipStartAgainstLeftNeighbors(track, excludeMid, mid.timelineStart,
                                                       drift::secondsToUs(0.5)),
             drift::secondsToUs(0.5));
    // Extending mid right stops at the abutting/gapped right neighbor.
    QCOMPARE(drift::clampClipEndNoOverlap(track, excludeMid, mid.timelineEnd(),
                                          drift::secondsToUs(4.5)),
             drift::secondsToUs(4.0));
}

void CoreTest::transformSpanFollowsTrackEdits()
{
    QList<drift::Track> tracks;
    drift::insertTransformTrack(tracks, 0, QStringLiteral("v3"));
    tracks[0].id = QStringLiteral("layer");
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v1")));
    tracks.append(namedTrack(drift::TrackType::Audio, QStringLiteral("a1")));
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v2")));
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v3")));
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v4")));

    // Audio inside the range is not moved.
    QCOMPARE(drift::transformSpanTrackIndexes(tracks, 0), (QList<int>{1, 3, 4}));
    QCOMPARE(drift::transformLayersCovering(tracks, 4), QList<int>{0});
    QVERIFY(drift::transformLayersCovering(tracks, 5).isEmpty());

    // A track inserted inside the range is covered.
    tracks.insert(2, namedTrack(drift::TrackType::Text, QStringLiteral("t1")));
    QCOMPARE(drift::transformSpanTrackIndexes(tracks, 0), (QList<int>{1, 2, 4, 5}));

    // A lane named as the end resolves to its parent.
    drift::Track lane = namedTrack(drift::TrackType::Adjustment, QStringLiteral("lane"));
    lane.adjustmentScope = drift::AdjustmentScope::ParentTrack;
    lane.parentTrackId = QStringLiteral("v2");
    tracks.insert(5, lane);
    tracks[0].spanEndTrackId = QStringLiteral("lane");
    QCOMPARE(drift::transformSpanEndIndex(tracks, 0), 4);
    drift::normalizeTransformLayers(tracks);
    QCOMPARE(tracks.at(0).spanEndTrackId, QStringLiteral("v2"));
    tracks.removeAt(5);
    tracks[0].spanEndTrackId = QStringLiteral("v3");

    // The end deleted: the span moves up to the nearest survivor that was inside it.
    const QList<drift::Track> before = tracks;
    tracks.removeAt(5);
    drift::normalizeTransformLayers(tracks, &before);
    QCOMPARE(tracks.at(0).spanEndTrackId, QStringLiteral("v2"));

    // With nothing to recover from, a dangling end is cleared.
    tracks[0].spanEndTrackId = QStringLiteral("gone");
    drift::normalizeTransformLayers(tracks);
    QVERIFY(tracks.at(0).spanEndTrackId.isEmpty());
    QVERIFY(drift::transformSpanTrackIndexes(tracks, 0).isEmpty());

    // The end moved above the layer: nothing covered, but the id is kept for the way back.
    tracks[0].spanEndTrackId = QStringLiteral("v2");
    tracks.move(4, 0);
    drift::normalizeTransformLayers(tracks);
    QCOMPARE(tracks.at(1).spanEndTrackId, QStringLiteral("v2"));
    QCOMPARE(drift::transformSpanEndIndex(tracks, 1), -1);
    tracks.move(0, 4);
    QCOMPARE(drift::transformSpanEndIndex(tracks, 0), 4);

    // Nested layers compose outermost first.
    drift::insertTransformTrack(tracks, 2, QStringLiteral("v2"));
    QCOMPARE(drift::transformLayersCovering(tracks, 5), (QList<int>{0, 2}));
}

void CoreTest::transformNormalizerLiftsStrays()
{
    QList<drift::Track> tracks;
    drift::insertTransformTrack(tracks, 0, QStringLiteral("v1"));
    drift::Clip transform = drift::makeTransformClip(0, drift::secondsToUs(2.0));
    transform.linkedClipId = QStringLiteral("someone");
    tracks[0].clips.append(transform);
    drift::Clip effects;
    effects.id = QStringLiteral("fx");
    effects.type = drift::ClipType::Adjustment;
    effects.timelineDuration = drift::secondsToUs(2.0);
    tracks[0].clips.append(effects);
    drift::Track standalone = namedTrack(drift::TrackType::Adjustment, QStringLiteral("adj"));
    drift::Clip stray = drift::makeTransformClip(0, drift::secondsToUs(1.0));
    standalone.clips.append(stray);
    tracks.append(standalone);
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v1")));
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v2")));

    drift::normalizeTransformLayers(tracks);
    drift::ensureTrackIds(tracks);

    // The effects clip left the layer for a standalone track directly below it.
    QCOMPARE(tracks.at(0).clips.size(), 1);
    QVERIFY(tracks.at(0).clips.at(0).linkedClipId.isEmpty());
    QVERIFY(tracks.at(1).isAdjustment() && !tracks.at(1).isTransformLayer());
    QCOMPARE(tracks.at(1).clips.at(0).id, QStringLiteral("fx"));
    // The stray transform clip got a layer of its own, covering the next track down.
    QVERIFY(tracks.at(2).isTransformLayer());
    QCOMPARE(tracks.at(2).clips.at(0).id, stray.id);
    QCOMPARE(tracks.at(2).spanEndTrackId, QStringLiteral("v1"));
    QVERIFY(tracks.at(3).clips.isEmpty());
    for (const drift::Track &track : tracks) {
        for (const drift::Clip &clip : track.clips)
            QVERIFY(track.acceptsClip(clip));
    }
}

// #48: default labels ("Video 2") used to count tracks by position, so adding a track on top
// renumbered every track of its kind below it. Each track now keeps a number.
void CoreTest::trackNumbersStayPutWhenTracksAreAdded()
{
    QList<drift::Track> tracks{namedTrack(drift::TrackType::Video, QStringLiteral("v"))};
    drift::ensureTrackIds(tracks);
    QCOMPARE(tracks.at(0).number, 1);

    // New tracks go on top and take the next free number of their kind.
    tracks.prepend(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    tracks.prepend(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::ensureTrackIds(tracks);
    QCOMPARE(tracks.at(2).number, 1);
    QCOMPARE(tracks.at(1).number, 2);
    QCOMPARE(tracks.at(0).number, 1);

    // Deleting and reordering renumber nothing.
    tracks.removeAt(1);
    tracks.move(0, 1);
    drift::ensureTrackIds(tracks);
    QCOMPARE(tracks.at(0).number, 1);
    QCOMPARE(tracks.at(0).type, drift::TrackType::Video);
    QCOMPARE(tracks.at(1).number, 1);

    // A copied track brings its number along; the copy higher up takes the next free one.
    drift::Track copy = tracks.at(0);
    copy.id.clear();
    tracks.prepend(copy);
    drift::ensureTrackIds(tracks);
    QCOMPARE(tracks.at(1).number, 1);
    QCOMPARE(tracks.at(0).number, 2);

    // Kinds count on their own: transform layers apart from adjustment tracks; nested lanes and
    // the camera layer show no number.
    drift::Track adjustment{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Track transform{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    transform.adjustmentScope = drift::AdjustmentScope::Range;
    drift::Track lane{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lane.adjustmentScope = drift::AdjustmentScope::ParentTrack;
    lane.parentTrackId = tracks.at(1).id;
    drift::Track camera{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    camera.adjustmentScope = drift::AdjustmentScope::Camera;
    tracks.prepend(lane);
    tracks.prepend(adjustment);
    tracks.prepend(transform);
    tracks.prepend(camera);
    drift::ensureTrackIds(tracks);
    QCOMPARE(tracks.at(0).number, 0);
    QCOMPARE(tracks.at(1).number, 1);
    QCOMPARE(tracks.at(2).number, 1);
    QCOMPARE(tracks.at(3).number, 0);
}

void CoreTest::trackNumbersAreAssignedOnLoad()
{
    drift::Project project;
    project.tracks() = {
        namedTrack(drift::TrackType::Video, QStringLiteral("v-top")),
        namedTrack(drift::TrackType::Audio, QStringLiteral("a-top")),
        namedTrack(drift::TrackType::Video, QStringLiteral("v-bottom")),
        namedTrack(drift::TrackType::Audio, QStringLiteral("a-bottom")),
    };
    // A project saved before numbers: none in the file.
    QJsonObject json = project.toJson();
    QJsonArray saved = json.value(QStringLiteral("tracks")).toArray();
    for (int i = 0; i < saved.size(); ++i) {
        QJsonObject track = saved.at(i).toObject();
        QVERIFY(!track.contains(QStringLiteral("number")));
        saved[i] = track;
    }

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    drift::Project loaded = *loadedParsed;
    // Video counts from the bottom (new tracks go on top); audio from the top (extracted audio
    // goes below), which keeps the labels such a project showed for its audio.
    QCOMPARE(loaded.tracks().at(2).number, 1);
    QCOMPARE(loaded.tracks().at(0).number, 2);
    QCOMPARE(loaded.tracks().at(1).number, 1);
    QCOMPARE(loaded.tracks().at(3).number, 2);

    // Saved and loaded as they are.
    loaded.tracks().move(0, 3);
    const auto againParsed = drift::Project::fromJson(loaded.toJson());
    QVERIFY2(againParsed.has_value(), againParsed ? "" : qPrintable(againParsed.error()));
    const drift::Project again = *againParsed;
    QCOMPARE(again.tracks().at(3).id, QStringLiteral("v-top"));
    QCOMPARE(again.tracks().at(3).number, 2);
    QCOMPARE(again.tracks().at(2).id, QStringLiteral("a-bottom"));
    QCOMPARE(again.tracks().at(2).number, 2);
}

namespace {

// An angle laid out on the timeline the way a synced multicam track is: the clip sits at
// `timelineStart` and its media is already lined up there.
drift::Clip makeAngleClip(const QString &path, drift::TimeUs timelineStart,
                          drift::TimeUs duration, drift::TimeUs srcIn)
{
    drift::Clip clip;
    clip.id = QStringLiteral("angle-") + path;
    clip.assetId = QStringLiteral("asset-") + path;
    clip.path = path;
    clip.name = path;
    clip.type = drift::ClipType::Video;
    clip.timelineStart = timelineStart;
    clip.timelineDuration = duration;
    clip.srcIn = srcIn;
    clip.srcOut = srcIn + duration;
    return clip;
}
} // namespace

void CoreTest::retargetClipToSourceKeepsPlacementAndSyncsSource()
{
    // Program segment occupying [4s, 7s).
    drift::Clip program = makeAngleClip(QStringLiteral("cam1.mp4"), drift::secondsToUs(4.0),
                                        drift::secondsToUs(3.0), drift::secondsToUs(10.0));
    // The program clip carries a look the switch must not throw away.
    program.opacity.setKeyframe(drift::secondsToUs(4.0), 0.5);
    program.fadeInUs = drift::secondsToUs(0.25);
    program.effects.append(drift::Effect{});

    // The angle starts at 2s on the timeline, reading its media from 30s.
    const drift::Clip angle = makeAngleClip(QStringLiteral("cam2.mp4"), drift::secondsToUs(2.0),
                                            drift::secondsToUs(20.0), drift::secondsToUs(30.0));

    drift::retargetClipToSource(program, angle, drift::secondsToUs(120.0));

    // Placement is untouched: the switch fills the slot the program already had.
    QCOMPARE(program.timelineStart, drift::secondsToUs(4.0));
    QCOMPARE(program.timelineDuration, drift::secondsToUs(3.0));

    // Media identity now comes from the angle.
    QCOMPARE(program.path, QStringLiteral("cam2.mp4"));
    QCOMPARE(program.assetId, QStringLiteral("asset-cam2.mp4"));

    // The frame the angle was showing at 4s: 30s + (4s - 2s) = 32s.
    QCOMPARE(program.srcIn, drift::secondsToUs(32.0));
    QCOMPARE(program.srcOut, drift::secondsToUs(35.0));
    // And that is exactly what the angle itself maps 4s to, which is the whole point.
    QCOMPARE(program.srcIn, angle.timelineToSourceUs(drift::secondsToUs(4.0)));

    // The treatment survives — switching camera changes pixels, not grade.
    QCOMPARE(program.opacity.keyframes().size(), 1);
    QCOMPARE(program.fadeInUs, drift::secondsToUs(0.25));
    QCOMPARE(program.effects.size(), 1);
}

void CoreTest::retargetClipToSourceClearsPerSourceState()
{
    drift::Clip program = makeAngleClip(QStringLiteral("cam1.mp4"), drift::secondsToUs(1.0),
                                        drift::secondsToUs(2.0), 0);
    program.linkId = QStringLiteral("pair-1");
    program.faceTrackPath = QStringLiteral("/cache/cam1.faces");
    program.faceTrackSrcOffsetUs = drift::secondsToUs(5.0);
    program.speedCurve.setPoints({{0.0, 1.0}, {1.0, 2.0}});
    QVERIFY(program.hasSpeedCurve());

    const drift::Clip angle = makeAngleClip(QStringLiteral("cam2.mp4"), 0, drift::secondsToUs(10.0), 0);
    drift::retargetClipToSource(program, angle, drift::secondsToUs(10.0));

    // All of these are indexed against media that is no longer under this clip.
    QVERIFY(program.linkId.isEmpty());
    QVERIFY(program.faceTrackPath.isEmpty());
    QCOMPARE(program.faceTrackSrcOffsetUs, drift::TimeUs{0});
    QVERIFY(!program.hasSpeedCurve());
}

void CoreTest::slipClipSourceKeepsPlacement()
{
    using drift::secondsToUs;
    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.srcIn = secondsToUs(3.0);
    clip.srcOut = secondsToUs(11.0);
    clip.timelineStart = secondsToUs(5.0);
    clip.timelineDuration = secondsToUs(8.0);
    clip.opacity.setKeyframe(secondsToUs(1.0), 0.5);

    const drift::SlipLimits limits = drift::slipLimits(clip, secondsToUs(20.0));
    QCOMPARE(limits.minUs, -secondsToUs(3.0));
    QCOMPARE(limits.maxUs, secondsToUs(9.0));

    drift::slipClipSource(clip, secondsToUs(2.0));
    QCOMPARE(clip.srcIn, secondsToUs(5.0));
    QCOMPARE(clip.srcOut, secondsToUs(13.0));
    QCOMPARE(clip.timelineStart, secondsToUs(5.0));
    QCOMPARE(clip.timelineDuration, secondsToUs(8.0));
    QVERIFY(clip.opacity.keyframes().contains(secondsToUs(1.0)));

    // At 2x the length stays too.
    drift::Clip fast = clip;
    fast.speed = 2.0;
    fast.timelineDuration = secondsToUs(4.0);
    drift::slipClipSource(fast, secondsToUs(-1.0));
    QCOMPARE(fast.srcIn, secondsToUs(4.0));
    QCOMPARE(fast.timelineDuration, secondsToUs(4.0));

    // Reversed, the clip still plays its window backward: it starts at srcOut.
    drift::Clip back = clip;
    back.reverse = true;
    QCOMPARE(back.timelineToSourceUs(back.timelineStart), back.srcOut);
    drift::slipClipSource(back, secondsToUs(2.0));
    QCOMPARE(back.timelineToSourceUs(back.timelineStart), secondsToUs(15.0));
}

void CoreTest::slipClipSourceLoopsShiftThePhase()
{
    using drift::secondsToUs;
    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.loop = true;
    clip.srcIn = 0;
    clip.srcOut = secondsToUs(2.0);
    clip.timelineStart = secondsToUs(1.0);
    clip.timelineDuration = secondsToUs(10.0);
    QVERIFY(clip.loops());

    const drift::SlipLimits limits = drift::slipLimits(clip, secondsToUs(2.0));
    QVERIFY(limits.minUs < -secondsToUs(1000.0));
    QVERIFY(limits.maxUs > secondsToUs(1000.0));

    drift::slipClipSource(clip, secondsToUs(0.5));
    QCOMPARE(clip.loopOffsetUs, secondsToUs(0.5));
    QCOMPARE(clip.timelineToSourceUs(clip.timelineStart), secondsToUs(0.5));
    drift::slipClipSource(clip, secondsToUs(1.75));
    QCOMPARE(clip.loopOffsetUs, secondsToUs(0.25));
    QCOMPARE(clip.srcIn, drift::TimeUs{0});
    QCOMPARE(clip.srcOut, secondsToUs(2.0));
    QCOMPARE(clip.timelineDuration, secondsToUs(10.0));

    drift::Clip back = clip;
    back.reverse = true;
    back.loopOffsetUs = 0;
    drift::slipClipSource(back, secondsToUs(0.5));
    QCOMPARE(back.loopOffsetUs, secondsToUs(1.5));
}

void CoreTest::slipClipSourceKeepsTheRamp()
{
    using drift::secondsToUs;
    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.srcIn = secondsToUs(1.0);
    clip.srcOut = secondsToUs(5.0);
    clip.speedCurve.setPoints({{0.0, 1.0}, {1.0, 2.0}});
    QVERIFY(clip.hasSpeedCurve());
    clip.syncDurationFromSpeedCurve();
    const drift::TimeUs duration = clip.timelineDuration;
    QCOMPARE(duration, clip.speedCurve.retimedDurationUs(clip.srcOut - clip.srcIn));

    drift::slipClipSource(clip, secondsToUs(2.0));
    QCOMPARE(clip.srcIn, secondsToUs(3.0));
    QCOMPARE(clip.srcOut, secondsToUs(7.0));
    clip.syncDurationFromSpeedCurve();
    QCOMPARE(clip.timelineDuration, duration);
}

// Masks are not reachable from retargetClipToSource — they live on the adjustments pinned to the
// clip — so the switch clears them separately, and only the baked ones. Media coverage is pixels
// segmented out of cam1 and would cut cam2 to cam1's silhouette; a shape describes the framing,
// not the footage, and belongs with the transform and effects that already survive.
void CoreTest::retargetClipToSourceKeepsAGeometricMask()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks()[0].clips.append(makeAngleClip(QStringLiteral("cam1.mp4"),
                                                   drift::secondsToUs(1.0),
                                                   drift::secondsToUs(2.0), 0));

    drift::Mask ellipse;
    ellipse.shape = drift::MaskShape::Ellipse;
    ellipse.x = 0.25;
    ellipse.feather = 12.0;
    drift::setLinkedMask(project, 0, 0, ellipse);
    QCOMPARE(drift::laneMasksAt(project, 0, drift::secondsToUs(1.5), project.tracks().at(0).clips.at(0).id).size(), 1);
    // A pinned mask belongs to its clip alone, whatever else the track draws at that instant.
    QVERIFY(drift::laneMasksAt(project, 0, drift::secondsToUs(1.5), QStringLiteral("other")).isEmpty());

    drift::clearLinkedMasks(project, 0, 0, /*mediaOnly=*/true);

    const QList<drift::LaneMask> kept = drift::laneMasksAt(project, 0, drift::secondsToUs(1.5), project.tracks().at(0).clips.at(0).id);
    QCOMPARE(kept.size(), 1);
    QCOMPARE(kept.constFirst().mask.shape, drift::MaskShape::Ellipse);
    QCOMPARE(kept.constFirst().mask.x, 0.25);
    QCOMPARE(kept.constFirst().mask.feather, 12.0);

    // The same call does drop a matte, which is the half the multicam switch is there for.
    drift::setLinkedMask(project, 0, 0,
                         drift::fullFrameMediaMask(QStringLiteral("/cache/cam1.matte.mp4"),
                                                   drift::secondsToUs(2.0)));
    drift::clearLinkedMasks(project, 0, 0, /*mediaOnly=*/true);
    QVERIFY(drift::laneMasksAt(project, 0, drift::secondsToUs(1.5), project.tracks().at(0).clips.at(0).id).isEmpty());
}

// setLinkedMask replaces, which is what a full-replacement write (MCP, paste) means. Dropping a
// second mask onto a clip means something else entirely, so it has its own call.
void CoreTest::addLinkedMaskStacksRatherThanReplacing()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks()[0].clips.append(makeAngleClip(QStringLiteral("cam1.mp4"),
                                                   drift::secondsToUs(1.0),
                                                   drift::secondsToUs(2.0), 0));

    drift::Mask ellipse;
    ellipse.shape = drift::MaskShape::Ellipse;
    const drift::ClipRef first = drift::addLinkedMask(project, 0, 0, ellipse);
    QVERIFY(first.trackIndex >= 0);

    drift::Mask star;
    star.shape = drift::MaskShape::Star;
    star.op = drift::MaskOp::Subtract;
    // The clip has not moved: the lane goes in below it.
    const drift::ClipRef second = drift::addLinkedMask(project, 0, 0, star);
    QVERIFY(second.trackIndex >= 0);

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(project, 0, 0);
    QCOMPARE(pinned.size(), 2);

    // Both reach the compositor, in lane order, with their ops intact.
    const QList<drift::LaneMask> stack = drift::laneMasksAt(project, 0, drift::secondsToUs(1.5), project.tracks().at(0).clips.at(0).id);
    QCOMPARE(stack.size(), 2);
    QCOMPARE(stack.at(0).mask.shape, drift::MaskShape::Ellipse);
    QCOMPARE(stack.at(1).mask.shape, drift::MaskShape::Star);
    QCOMPARE(stack.at(1).mask.op, drift::MaskOp::Subtract);
    // Distinct ids, or the reader pool would decode both under one cursor.
    QVERIFY(stack.at(0).adjustmentId != stack.at(1).adjustmentId);

    // The replacing call still collapses the stack to one, which is what it promises.
    drift::Mask heart;
    heart.shape = drift::MaskShape::Heart;
    drift::setLinkedMask(project, 0, 0, heart);
    QCOMPARE(drift::linkedMaskAdjustments(project, 0, 0).size(), 1);
}

// Dropping a mask on empty track space masks whatever the track shows over that span, so the
// adjustment is pinned to nothing and keeps its own edges. liftAdjustmentClipsToOwnTracks must
// leave it where it is — it only hoists adjustments sitting on a *video* track.
void CoreTest::laneMaskIsUnpinnedAndSurvivesTheLiftPass()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks()[0].clips.append(makeAngleClip(QStringLiteral("cam1.mp4"),
                                                   drift::secondsToUs(0.0),
                                                   drift::secondsToUs(4.0), 0));

    drift::Mask bars;
    bars.shape = drift::MaskShape::Bars;
    const drift::ClipRef ref = drift::addLaneMask(project, 0, bars, drift::secondsToUs(1.0),
                                                  drift::secondsToUs(2.0));
    QVERIFY(ref.trackIndex >= 0);
    QVERIFY(project.tracks().at(ref.trackIndex).isAdjustmentLane());

    const drift::Clip &adjustment = project.tracks().at(ref.trackIndex).clips.at(ref.clipIndex);
    QVERIFY2(adjustment.linkedClipId.isEmpty(), "a lane mask must not pin itself to a clip");
    QCOMPARE(adjustment.timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(adjustment.timelineDuration, drift::secondsToUs(2.0));

    // It is not pinned, so it does not belong to a clip — only to the span.
    QVERIFY(drift::linkedMaskAdjustments(project, 0, 0).isEmpty());
    QVERIFY(drift::laneMasksAt(project, 0, drift::secondsToUs(0.5), project.tracks().at(0).clips.at(0).id).isEmpty());
    QCOMPARE(drift::laneMasksAt(project, 0, drift::secondsToUs(2.0), project.tracks().at(0).clips.at(0).id).size(), 1);

    drift::liftAdjustmentClipsToOwnTracks(project);
    QVERIFY(project.tracks().at(ref.trackIndex).isAdjustmentLane());
    QCOMPARE(drift::laneMasksAt(project, 0, drift::secondsToUs(2.0), project.tracks().at(0).clips.at(0).id).size(), 1);
}

void CoreTest::retargetClipToSourceShrinksWhenMediaRunsOut()
{
    // A four-second slot...
    drift::Clip program = makeAngleClip(QStringLiteral("cam1.mp4"), drift::secondsToUs(0.0),
                                        drift::secondsToUs(4.0), 0);
    // ...pointed at an angle whose media only has 1.5 s left from the sync point.
    const drift::Clip angle = makeAngleClip(QStringLiteral("cam2.mp4"), 0, drift::secondsToUs(10.0),
                                            drift::secondsToUs(8.5));

    drift::retargetClipToSource(program, angle, drift::secondsToUs(10.0));

    QCOMPARE(program.srcIn, drift::secondsToUs(8.5));
    QCOMPARE(program.srcOut, drift::secondsToUs(10.0));
    // Pulled back to what is actually there rather than freezing on the last frame.
    QCOMPARE(program.timelineDuration, drift::secondsToUs(1.5));
}

void CoreTest::applyMulticamSwitchPunchesAndRecuts()
{
    const drift::TimeUs start = 0;
    const drift::TimeUs end = drift::secondsToUs(10.0);
    QList<drift::MulticamCut> cuts;

    // Unedited: the topmost camera is already live, so picking it does nothing.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 0, start, 0),
             drift::MulticamSwitchResult::NoOp);
    QVERIFY(cuts.isEmpty());
    QCOMPARE(drift::multicamAngleAt(cuts, start, end, drift::secondsToUs(3.0), 0), 0);

    // Pick-then-play: a switch at the start assigns the whole span.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, start, 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(cuts.size(), 1);
    QCOMPARE(cuts.at(0).angle, 1);
    QCOMPARE(drift::multicamAngleAt(cuts, start, end, drift::secondsToUs(4.0), 0), 1);

    // Recut in the middle: left half keeps camera 1, from 4s camera 2 takes over.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 2, drift::secondsToUs(4.0), 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(cuts.size(), 2);
    QCOMPARE(cuts.at(0).timeUs, start);
    QCOMPARE(cuts.at(0).angle, 1);
    QCOMPARE(cuts.at(1).timeUs, drift::secondsToUs(4.0));
    QCOMPARE(cuts.at(1).angle, 2);
    QCOMPARE(drift::multicamAngleAt(cuts, start, end, drift::secondsToUs(3.0), 0), 1);
    QCOMPARE(drift::multicamAngleAt(cuts, start, end, drift::secondsToUs(4.0), 0), 2);

    const QList<drift::MulticamInterval> intervals = drift::multicamIntervals(cuts, start, end, 0);
    QCOMPARE(intervals.size(), 2);
    QCOMPARE(intervals.at(0).endUs, drift::secondsToUs(4.0));
    QCOMPARE(intervals.at(1).endUs, end);

    // Switching on an existing cut only changes that interval.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 0, drift::secondsToUs(4.0), 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(cuts.at(1).angle, 0);
}

void CoreTest::applyMulticamSwitchMergesAdjacentSameCamera()
{
    const drift::TimeUs start = 0;
    const drift::TimeUs end = drift::secondsToUs(10.0);
    QList<drift::MulticamCut> cuts;
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, drift::secondsToUs(3.0), 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(cuts.size(), 2);

    // Punching camera 0 at 3s makes both halves the initial camera, so the seam goes.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 0, drift::secondsToUs(3.0), 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(cuts.size(), 1);
    QCOMPARE(cuts.at(0).angle, 0);
    QCOMPARE(cuts.at(0).timeUs, start);
}

void CoreTest::applyMulticamSwitchRejectsEdges()
{
    const drift::TimeUs start = 0;
    const drift::TimeUs end = drift::secondsToUs(10.0);
    QList<drift::MulticamCut> cuts;

    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, drift::secondsToUs(-1.0), 0),
             drift::MulticamSwitchResult::OutOfRange);
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, end, 0),
             drift::MulticamSwitchResult::OutOfRange);

    // Closer to the start than a clip is allowed to be.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, drift::minClipDurationUs(0) / 2, 0),
             drift::MulticamSwitchResult::TooCloseToEdge);
    QVERIFY(cuts.isEmpty());

    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, drift::secondsToUs(5.0), 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, drift::secondsToUs(5.0), 0),
             drift::MulticamSwitchResult::NoOp);
}

void CoreTest::sliceClipToTimelineRangeKeepsSourceInSync()
{
    drift::Clip src = makeAngleClip(QStringLiteral("cam.mp4"), 0, drift::secondsToUs(10.0),
                                    drift::secondsToUs(20.0));
    drift::Clip slice;
    QVERIFY(drift::sliceClipToTimelineRange(src, drift::secondsToUs(2.0), drift::secondsToUs(5.0),
                                            slice));
    QCOMPARE(slice.timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(slice.timelineDuration, drift::secondsToUs(3.0));
    QCOMPARE(slice.srcIn, drift::secondsToUs(22.0));
    QCOMPARE(slice.srcOut, drift::secondsToUs(25.0));
    QCOMPARE(slice.path, QStringLiteral("cam.mp4"));

    drift::Clip miss;
    QVERIFY(!drift::sliceClipToTimelineRange(src, drift::secondsToUs(11.0), drift::secondsToUs(12.0),
                                             miss));
    QVERIFY(!drift::sliceClipToTimelineRange(src, 0, drift::minClipDurationUs(0) / 2, miss));
}

namespace {

// A caption clip of `cues` lines, each `words` words long, the way a transcription leaves it.
drift::Clip captionedClip(int cues, int words)
{
    drift::Clip clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.type = drift::ClipType::Subtitle;
    clip.timelineDuration = drift::secondsToUs(cues * 1.6);
    for (int i = 0; i < cues; ++i) {
        drift::SubtitleCue cue;
        cue.startUs = drift::secondsToUs(i * 1.6);
        cue.endUs = cue.startUs + drift::secondsToUs(1.4);
        QStringList tokens;
        for (int w = 0; w < words; ++w) {
            drift::CueWord word;
            word.text = QStringLiteral("word%1").arg(w);
            word.startUs = drift::secondsToUs(w * 0.2);
            word.endUs = word.startUs + drift::secondsToUs(0.2);
            word.confidence = 0.9f;
            tokens.append(word.text);
            cue.words.append(word);
        }
        cue.text = tokens.join(QLatin1Char(' '));
        clip.subtitleCues.append(cue);
    }
    return clip;
}
} // namespace

void CoreTest::estimatedBytesTracksWhatASnapshotCosts()
{
    // The history budget divides this into its allowance, so an estimate that drifts far from
    // what a copy really costs would hand out the wrong number of undo steps. Compact JSON is
    // the one measure of a project's bulk that is already in the tree; the live structures hold
    // more than their text (per-string headers, QMap nodes), never less, so the estimate sits
    // above the serialised size and within a small factor of it.
    drift::Project project;
    QVERIFY(project.estimatedBytes() > 0);

    project.tracks().first().clips.append(captionedClip(500, 7));
    const qint64 estimate = project.estimatedBytes();
    const qint64 serialised = project.toCompactJson().size();
    QVERIFY2(estimate >= serialised,
             qPrintable(QStringLiteral("estimate %1 < serialised %2").arg(estimate).arg(serialised)));
    QVERIFY2(estimate < serialised * 4,
             qPrintable(QStringLiteral("estimate %1 is %2x the serialised %3")
                            .arg(estimate).arg(double(estimate) / double(serialised)).arg(serialised)));

    // Four times the captions, near enough four times the cost: the budget relies on this
    // tracking content rather than being dominated by a flat per-project term.
    drift::Project bigger;
    bigger.tracks().first().clips.append(captionedClip(2000, 7));
    const double ratio = double(bigger.estimatedBytes()) / double(estimate);
    QVERIFY2(ratio > 3.0 && ratio < 5.0, qPrintable(QStringLiteral("ratio %1").arg(ratio)));
}

void CoreTest::estimatedBytesCountsCueWordsAndTrackerSamples()
{
    // The two containers that grow with the length of the footage rather than with the number of
    // clips. Both were invisible to a step-counted history limit.
    drift::Project words;
    words.tracks().first().clips.append(captionedClip(200, 1));
    drift::Project manyWords;
    manyWords.tracks().first().clips.append(captionedClip(200, 10));
    QVERIFY(manyWords.estimatedBytes() > words.estimatedBytes() * 3);

    drift::Project tracked;
    drift::Clip clip;
    clip.id = QStringLiteral("c1");
    clip.timelineDuration = drift::secondsToUs(60);
    const qint64 bare = [&] {
        drift::Project p;
        p.tracks().first().clips.append(clip);
        return p.estimatedBytes();
    }();
    drift::MotionTracker tracker;
    tracker.id = QStringLiteral("t1");
    drift::TrackPoint point;
    for (int frame = 0; frame < 1800; ++frame)
        point.samples.insert(drift::secondsToUs(frame / 30.0), drift::TrackSample{});
    tracker.points.append(point);
    clip.motionTrackers.append(tracker);
    tracked.tracks().first().clips.append(clip);
    // A minute of point tracking at 30 fps is tens of kilobytes per snapshot, not a rounding error.
    QVERIFY(tracked.estimatedBytes() - bare > 1800 * 24);
}

void CoreTest::transcriptSurvivesUndoRedo()
{
    drift::Project project;
    drift::Project before = project;
    project.setName(QStringLiteral("Edited"));
    drift::ProjectSnapshotCommand cmd(&project, before, project, QStringLiteral("rename"));
    project.setTranscript(QStringLiteral("a1"), sampleTranscript());
    cmd.undo();
    QCOMPARE(project.name(), before.name());
    QVERIFY(project.transcript(QStringLiteral("a1")));
    cmd.redo();
    QCOMPARE(project.name(), QStringLiteral("Edited"));
    QVERIFY(project.transcript(QStringLiteral("a1")));
}

namespace {
drift::Clip rippleClip(const char *id, double start, double dur, const char *link = "")
{
    drift::Clip c;
    c.id = QString::fromLatin1(id);
    c.timelineStart = drift::secondsToUs(start);
    c.timelineDuration = drift::secondsToUs(dur);
    c.srcOut = c.timelineDuration;
    c.linkId = QString::fromLatin1(link);
    return c;
}
double rippleStart(const drift::Project &project, const char *id)
{
    for (const drift::Track &t : project.tracks())
        for (const drift::Clip &c : t.clips)
            if (c.id == QLatin1String(id))
                return drift::usToSeconds(c.timelineStart);
    return -1;
}
} // namespace

void CoreTest::rippleGroupsFollowLinksAcrossTracks()
{
    drift::Project project;
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.clips = {rippleClip("a", 0, 2), rippleClip("b", 2, 2, "ab"), rippleClip("c", 5, 1)};
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    // b's audio starts earlier (a J-cut); d links on to a third track.
    a1.clips = {rippleClip("b-audio", 1.5, 2.5, "ab"), rippleClip("d", 4, 1, "dv")};
    drift::Track v2{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v2.clips = {rippleClip("d-video", 4, 1, "dv"), rippleClip("e", 7, 1)};
    drift::Track other{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    other.clips = {rippleClip("music", 3, 4)};
    drift::Track lane{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lane.clips = {rippleClip("grade", 2, 2)};
    project.tracks() = {v1, a1, v2, other, lane};

    QCOMPARE(drift::rippleTrackGroup(project, 0), (QSet<int>{0, 1, 2}));
    QCOMPARE(drift::rippleTrackGroup(project, 3), (QSet<int>{3}));
    QVERIFY(drift::rippleTrackGroup(project, 4).isEmpty());

    const QStringList moved =
        drift::rippleTracks(project, drift::rippleTrackGroup(project, 0), drift::secondsToUs(2), drift::secondsToUs(1));
    QCOMPARE(rippleStart(project, "a"), 0.0);
    QCOMPARE(rippleStart(project, "b"), 3.0);
    QCOMPARE(rippleStart(project, "b-audio"), 2.5); // the J-cut partner keeps its offset
    QCOMPARE(rippleStart(project, "d"), 5.0);
    QCOMPARE(rippleStart(project, "d-video"), 5.0); // through the third track
    QCOMPARE(rippleStart(project, "e"), 8.0);
    QCOMPARE(rippleStart(project, "music"), 3.0);
    QCOMPARE(rippleStart(project, "grade"), 2.0);
    QCOMPARE(moved.size(), 6);
    QVERIFY(drift::rippleTracks(project, {0}, 0, drift::secondsToUs(1),
                                {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")})
                .isEmpty());
}

// An all-tracks close moves every track that is empty over the gap by its full width; a track with a
// clip in the gap, or a locked one, stays and is reported.
void CoreTest::closeGapOnEmptyTracksMovesEveryFreeTrack()
{
    const auto sec = [](double v) { return drift::secondsToUs(v); };
    drift::Project project;
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.clips = {rippleClip("a", 0, 10), rippleClip("b", 12, 2)};
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    a1.clips = {rippleClip("m1", 0, 10), rippleClip("m2", 12, 8)};
    drift::Track a2{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    a2.clips = {rippleClip("span", 9, 4), rippleClip("tail", 15, 1)};
    drift::Track t1{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    t1.locked = true;
    t1.clips = {rippleClip("t", 13, 1)};
    drift::Track adj{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    adj.clips = {rippleClip("g", 12, 1)};
    // A nested lane's pinned clip sits in the gap; it neither blocks nor moves.
    drift::Track lane{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lane.adjustmentScope = drift::AdjustmentScope::ParentTrack;
    lane.parentTrackId = QStringLiteral("p");
    drift::Clip pinned = rippleClip("pin", 10.5, 1);
    pinned.linkedClipId = QStringLiteral("a");
    lane.clips = {pinned};
    project.tracks() = {v1, a1, a2, t1, adj, lane};

    drift::EmptyTracksGapClose result;
    QVERIFY(drift::closeGapOnEmptyTracks(project, 0, sec(10), sec(12), &result));
    QCOMPARE(rippleStart(project, "b"), 10.0);
    QCOMPARE(rippleStart(project, "m2"), 10.0);
    QCOMPARE(rippleStart(project, "g"), 10.0);
    QCOMPARE(rippleStart(project, "tail"), 15.0);
    QCOMPARE(rippleStart(project, "t"), 13.0);
    QCOMPARE(rippleStart(project, "span"), 9.0);
    QCOMPARE(rippleStart(project, "pin"), 10.5);
    QCOMPARE(result.movedTracks, (QList<int>{0, 1, 4}));
    QCOMPARE(result.skipped.size(), 2);
    QCOMPARE(result.skipped.at(0).track, 2);
    QCOMPARE(result.skipped.at(0).reason, QStringLiteral("clip_in_gap"));
    QCOMPARE(result.skipped.at(0).blocker, QStringLiteral("span"));
    QCOMPARE(result.skipped.at(1).track, 3);
    QCOMPARE(result.skipped.at(1).reason, QStringLiteral("locked"));

    // A linked group with a clip in the gap on one track stays as a whole, the other track reported.
    drift::Project linked;
    drift::Track lv1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lv1.clips = {rippleClip("a", 0, 10), rippleClip("b", 12, 2)};
    drift::Track lv2{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lv2.clips = {rippleClip("x", 12, 2, "L")};
    drift::Track la3{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    la3.clips = {rippleClip("z", 10.5, 0.5), rippleClip("y", 12, 2, "L")};
    linked.tracks() = {lv1, lv2, la3};
    drift::EmptyTracksGapClose linkedResult;
    QVERIFY(drift::closeGapOnEmptyTracks(linked, 0, sec(10), sec(12), &linkedResult));
    QCOMPARE(rippleStart(linked, "b"), 10.0);
    QCOMPARE(rippleStart(linked, "x"), 12.0);
    QCOMPARE(rippleStart(linked, "y"), 12.0);
    QCOMPARE(linkedResult.movedTracks, (QList<int>{0}));
    QCOMPARE(linkedResult.skipped.size(), 2);
    QCOMPARE(linkedResult.skipped.at(0).track, 1);
    QCOMPARE(linkedResult.skipped.at(0).reason, QStringLiteral("linked"));
    QCOMPARE(linkedResult.skipped.at(1).track, 2);
    QCOMPARE(linkedResult.skipped.at(1).reason, QStringLiteral("clip_in_gap"));

    // The origin's own group cannot close: false, nothing changed, and the reason says why.
    drift::Track ov{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    ov.clips = {rippleClip("a", 0, 10), rippleClip("b", 12, 2, "L")};
    drift::Track oa{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    oa.clips = {rippleClip("z", 10.5, 0.5), rippleClip("y", 12, 2, "L")};
    drift::Project origin;
    origin.tracks() = {ov, oa};
    drift::GapTrackSkip why;
    drift::EmptyTracksGapClose none;
    QVERIFY(!drift::closeGapOnEmptyTracks(origin, 0, sec(10), sec(12), &none, &why));
    QCOMPARE(why.reason, QStringLiteral("clip_in_gap"));
    QCOMPARE(why.blocker, QStringLiteral("z"));
    QCOMPARE(rippleStart(origin, "b"), 12.0);
    QCOMPARE(rippleStart(origin, "y"), 12.0);
}

void CoreTest::closeRippleRangesShiftsEachGroupOnce()
{
    // A linked pair deleted from video and audio: one cleared range per track, but the following
    // pair moves back once (2 s), not once per track.
    drift::Project project;
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.clips = {rippleClip("next", 6, 2, "n")};
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    a1.clips = {rippleClip("next-audio", 6, 2, "n")};
    project.tracks() = {v1, a1};
    QStringList moved;
    QVERIFY(drift::closeRippleRanges(project, {{0, 0, drift::secondsToUs(2)}, {1, 0, drift::secondsToUs(2)}}, nullptr, &moved));
    QCOMPARE(rippleStart(project, "next"), 4.0);
    QCOMPARE(rippleStart(project, "next-audio"), 4.0);
    QCOMPARE(moved.size(), 2);

    // Overlapping cleared ranges close by their union (6 s), not the sum (8 s).
    drift::Project overlap;
    drift::Track single{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    single.clips = {rippleClip("later", 10, 1)};
    overlap.tracks() = {single};
    QVERIFY(drift::closeRippleRanges(overlap, {{0, 0, drift::secondsToUs(4)}, {0, drift::secondsToUs(2), drift::secondsToUs(6)}}));
    QCOMPARE(rippleStart(overlap, "later"), 4.0);

    // A link held only by a deleted clip still joins its tracks when the groups come from before
    // the delete: the two followers close together over the union, once.
    {
        drift::Project was;
        drift::Track wv{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        wv.clips = {rippleClip("v", 2, 2, "only"), rippleClip("v-next", 6, 1)};
        drift::Track wa{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        wa.clips = {rippleClip("a", 1, 3, "only"), rippleClip("a-next", 6, 1)};
        was.tracks() = {wv, wa};
        drift::Project now = was;
        now.tracks()[0].clips.removeFirst();
        now.tracks()[1].clips.removeFirst();
        QVERIFY(drift::closeRippleRanges(now, {{0, drift::secondsToUs(2), drift::secondsToUs(4)},
                                               {1, drift::secondsToUs(1), drift::secondsToUs(4)}},
                                         nullptr, nullptr, &was));
        QCOMPARE(rippleStart(now, "v-next"), 3.0);
        QCOMPARE(rippleStart(now, "a-next"), 3.0);
    }

    // An earlier loose partner shifted with its clip would land on a clip that stayed: refused.
    {
        drift::Project loose;
        drift::Track lv{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        lv.clips = {rippleClip("follower", 7, 1, "l")};
        drift::Track la{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        la.clips = {rippleClip("still", 0, 1), rippleClip("partner", 2, 1, "l")};
        loose.tracks() = {lv, la};
        QString hit;
        QVERIFY(!drift::closeRippleRanges(loose, {{0, drift::secondsToUs(5), drift::secondsToUs(7)}}, &hit));
        QVERIFY(!hit.isEmpty());
        QCOMPARE(rippleStart(loose, "follower"), 7.0);
        QCOMPARE(rippleStart(loose, "partner"), 2.0);
    }

    // A clip of the group inside a range to close blocks it, and nothing changes.
    drift::Project blocked;
    drift::Track bv{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    bv.clips = {rippleClip("pair", 6, 2, "p")};
    drift::Track ba{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    ba.clips = {rippleClip("inside", 1, 1), rippleClip("pair-audio", 6, 2, "p")};
    blocked.tracks() = {bv, ba};
    QString blocker;
    QVERIFY(!drift::closeRippleRanges(blocked, {{0, 0, drift::secondsToUs(4)}}, &blocker));
    QCOMPARE(blocker, QStringLiteral("inside"));
    QCOMPARE(rippleStart(blocked, "pair"), 6.0);

    // Two earlier partners: one lands exactly on 0, the other would cross it. The blocker is the
    // one that clamped.
    drift::Project clamping;
    drift::Track cv{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    cv.clips = {rippleClip("first", 3, 1), rippleClip("later", 6, 1, "c")};
    drift::Track ca{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    ca.clips = {rippleClip("lands-on-zero", 2, 1, "c")};
    drift::Track cb{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    cb.clips = {rippleClip("crosses-zero", 1, 1, "c")};
    clamping.tracks() = {cv, ca, cb};
    blocker.clear();
    QVERIFY(!drift::closeRippleRanges(clamping, {{0, drift::secondsToUs(4), drift::secondsToUs(6)}}, &blocker));
    QCOMPARE(blocker, QStringLiteral("crosses-zero"));
    QCOMPARE(rippleStart(clamping, "later"), 6.0);
}

// The new piece of a split gets the next free " (N)" for its base name on the track, so the
// halves can be told apart. A year in parentheses is part of the name, not a piece number.
void CoreTest::splitPieceNamesAreNumberedPerTrack()
{
    drift::Track track;
    const auto add = [&track](const QString &name) {
        drift::Clip clip;
        clip.name = name;
        track.clips.append(clip);
    };
    add(QStringLiteral("80 shot.mp4"));
    QCOMPARE(drift::nextSplitPieceName(track, QStringLiteral("80 shot.mp4")), QStringLiteral("80 shot.mp4 (2)"));
    add(QStringLiteral("80 shot.mp4 (2)"));
    QCOMPARE(drift::nextSplitPieceName(track, QStringLiteral("80 shot.mp4")), QStringLiteral("80 shot.mp4 (3)"));
    // Splitting a numbered piece continues the same sequence.
    QCOMPARE(drift::nextSplitPieceName(track, QStringLiteral("80 shot.mp4 (2)")), QStringLiteral("80 shot.mp4 (3)"));

    add(QStringLiteral("Trip (2018)"));
    QCOMPARE(drift::nextSplitPieceName(track, QStringLiteral("Trip (2018)")), QStringLiteral("Trip (2018) (2)"));
    QCOMPARE(drift::nextSplitPieceName(track, QString()), QString());
    // A name past the piece-number range is still taken.
    drift::Track crowded;
    for (const QString &name : {QStringLiteral("Shot"), QStringLiteral("Shot (999)"), QStringLiteral("Shot (1000)")}) {
        drift::Clip clip;
        clip.name = name;
        crowded.clips.append(clip);
    }
    QCOMPARE(drift::nextSplitPieceName(crowded, QStringLiteral("Shot")), QStringLiteral("Shot (1001)"));
    // Another track numbers independently.
    QCOMPARE(drift::nextSplitPieceName(drift::Track{}, QStringLiteral("80 shot.mp4")), QStringLiteral("80 shot.mp4 (2)"));
}

void CoreTest::splitClipClearsInnerFades()
{
    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.timelineDuration = drift::secondsToUs(10);
    clip.srcOut = drift::secondsToUs(10);
    clip.fadeInUs = drift::secondsToUs(1);
    clip.fadeOutUs = drift::secondsToUs(2);
    clip.audioFadeInUs = drift::secondsToUs(0.03);
    clip.audioFadeOutUs = drift::secondsToUs(0.03);
    clip.animIn.kindId = QStringLiteral("slideUp");
    clip.animIn.durationUs = drift::secondsToUs(1);
    clip.animOut.kindId = QStringLiteral("slideUp");
    clip.animOut.durationUs = drift::secondsToUs(1);

    drift::Clip head = clip;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(4)));
    QCOMPARE(head.fadeInUs, drift::secondsToUs(1));
    QCOMPARE(head.fadeOutUs, 0);
    QCOMPARE(head.audioFadeOutUs, 0);
    QVERIFY(head.animOut.isNone());
    QCOMPARE(tail.fadeInUs, 0);
    QCOMPARE(tail.audioFadeInUs, 0);
    QVERIFY(tail.animIn.isNone());
    QCOMPARE(tail.fadeOutUs, drift::secondsToUs(2));
    QCOMPARE(head.fadeMultiplier(drift::secondsToUs(3.99)), 1.0);

    // Too close to an edge for an interactive split, fine for the cut engine's floor.
    drift::Clip h2 = clip;
    QVERIFY(!drift::splitClipAtOffset(h2, tail, drift::secondsToUs(0.005), 100));
    QVERIFY(drift::splitClipAtOffsetMin(h2, tail, drift::secondsToUs(0.005), drift::secondsToUs(0.001)));

    drift::Clip h3 = clip;
    QVERIFY(drift::splitClipAtOffset(h3, tail, drift::secondsToUs(0.01), 100));
    drift::Clip h4 = clip;
    QVERIFY(drift::splitClipAtOffset(h4, tail, h4.timelineDuration - drift::minClipDurationUs(100), 100));
}

void CoreTest::splitThenMergeRestoresFades()
{
    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.assetId = QStringLiteral("a1");
    clip.timelineDuration = drift::secondsToUs(10);
    clip.srcOut = drift::secondsToUs(10);
    clip.fadeInUs = drift::secondsToUs(1);
    clip.fadeOutUs = drift::secondsToUs(2);
    drift::Clip head = clip;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(4)));
    QVERIFY(drift::clipsCanMerge(head, tail));
    const drift::Clip merged = drift::mergeClips(head, tail);
    QCOMPARE(merged.fadeInUs, clip.fadeInUs);
    QCOMPARE(merged.fadeOutUs, clip.fadeOutUs);
    QCOMPARE(merged.timelineDuration, clip.timelineDuration);
}

void CoreTest::audioEdgeMultiplierRamps()
{
    drift::Clip clip;
    clip.timelineStart = drift::secondsToUs(1);
    clip.timelineDuration = drift::secondsToUs(1);
    QCOMPARE(clip.audioEdgeMultiplier(drift::secondsToUs(1.5)), 1.0);
    clip.audioFadeInUs = drift::secondsToUs(0.1);
    clip.audioFadeOutUs = drift::secondsToUs(0.1);
    QVERIFY(clip.audioEdgeMultiplier(drift::secondsToUs(1.0)) < 0.01);
    QVERIFY(clip.audioEdgeMultiplier(drift::secondsToUs(1.05)) > 0.3);
    QVERIFY(clip.audioEdgeMultiplier(drift::secondsToUs(1.05)) < 0.7);
    QCOMPARE(clip.audioEdgeMultiplier(drift::secondsToUs(1.5)), 1.0);
    QVERIFY(clip.audioEdgeMultiplier(drift::secondsToUs(2.0)) < 0.01);
    QCOMPARE(clip.audioEdgeMultiplier(drift::secondsToUs(1.0), true, false), 1.0);
    QVERIFY(clip.audioEdgeMultiplier(drift::secondsToUs(0.99)) < 0.01);
}

void CoreTest::audioFadesRoundTripAndLeaveOpacity()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("c1");
    clip.type = drift::ClipType::Audio;
    clip.timelineDuration = drift::secondsToUs(2);
    clip.srcOut = drift::secondsToUs(2);
    clip.audioFadeInUs = drift::secondsToUs(0.03);
    clip.audioFadeOutUs = drift::secondsToUs(0.05);
    project.tracks() = {drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}};
    project.tracks()[0].clips.append(clip);
    const drift::Project back = drift::Project::fromJson(project.toJson()).value();
    QCOMPARE(back.tracks().at(0).clips.at(0).audioFadeInUs, drift::secondsToUs(0.03));
    QCOMPARE(back.tracks().at(0).clips.at(0).audioFadeOutUs, drift::secondsToUs(0.05));
    QCOMPARE(clip.fadeMultiplier(0), 1.0);

    drift::Clip partner;
    drift::syncLinkedTiming(partner, clip);
    QCOMPARE(partner.audioFadeOutUs, drift::secondsToUs(0.05));
}

namespace {
drift::Clip cutFixture()
{
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.assetId = QStringLiteral("a");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = drift::secondsToUs(10);
    clip.timelineDuration = drift::secondsToUs(10);
    clip.srcIn = drift::secondsToUs(5);
    clip.srcOut = drift::secondsToUs(15);
    clip.fadeInUs = drift::secondsToUs(0.5);
    clip.fadeOutUs = drift::secondsToUs(1);
    return clip;
}
drift::TimeRangeUs sec(double a, double b)
{
    return {drift::secondsToUs(a), drift::secondsToUs(b)};
}
} // namespace

void CoreTest::keptIntervalsMergeAndDropSlivers()
{
    const drift::Clip clip = cutFixture();
    const auto kept = drift::keptTimelineIntervals(
        clip, {sec(12, 13), sec(12.5, 14), sec(14.02, 16), sec(0, 10.03), sec(19.5, 30)},
        drift::secondsToUs(0.05));
    // 14–14.02 is a sliver and goes; 10–10.03 is inside the removal.
    QCOMPARE(kept.size(), 2);
    QCOMPARE(kept[0].startUs, drift::secondsToUs(10.03));
    QCOMPARE(kept[0].endUs, drift::secondsToUs(12));
    QCOMPARE(kept[1].startUs, drift::secondsToUs(16));
    QCOMPARE(kept[1].endUs, drift::secondsToUs(19.5));
}

void CoreTest::packedSegmentsPackAndDeclick()
{
    const drift::Clip clip = cutFixture();
    const auto segs = drift::packedSegments(clip, {sec(10, 12), sec(16, 20)}, drift::secondsToUs(0.03));
    QCOMPARE(segs.size(), 2);
    QCOMPARE(segs[0].timelineStart, drift::secondsToUs(10));
    QCOMPARE(segs[0].srcIn, drift::secondsToUs(5));
    QCOMPARE(segs[0].srcOut, drift::secondsToUs(7));
    QCOMPARE(segs[1].timelineStart, drift::secondsToUs(12));
    QCOMPARE(segs[1].srcIn, drift::secondsToUs(11));
    QCOMPARE(segs[1].timelineDuration, drift::secondsToUs(4));
    // Outer edges keep the clip's fades; the cut between them gets only the audio de-click.
    QCOMPARE(segs[0].fadeInUs, drift::secondsToUs(0.5));
    QCOMPARE(segs[0].fadeOutUs, 0);
    QCOMPARE(segs[0].audioFadeInUs, 0);
    QCOMPARE(segs[0].audioFadeOutUs, drift::secondsToUs(0.03));
    QCOMPARE(segs[1].fadeInUs, 0);
    QCOMPARE(segs[1].audioFadeInUs, drift::secondsToUs(0.03));
    QCOMPARE(segs[1].fadeOutUs, drift::secondsToUs(1));
    QCOMPARE(segs[1].audioFadeOutUs, 0);
    QVERIFY(drift::packedSegments(clip, {}, 0).isEmpty());
}

void CoreTest::segmentsFromSourceRangesReorder()
{
    const drift::Clip clip = cutFixture();
    const auto segsResult = drift::segmentsFromSourceRanges(clip, {sec(20, 22), sec(1, 2), sec(2, 3)},
                                                            drift::secondsToUs(30), 0, drift::secondsToUs(0.03));
    QVERIFY2(segsResult.has_value(), segsResult ? "" : qPrintable(segsResult.error()));
    const QList<drift::Clip> &segs = *segsResult;
    // The last two touch and play as one.
    QCOMPARE(segs.size(), 2);
    QCOMPARE(segs[0].srcIn, drift::secondsToUs(20));
    QCOMPARE(segs[0].timelineStart, drift::secondsToUs(10));
    QCOMPARE(segs[1].srcIn, drift::secondsToUs(1));
    QCOMPARE(segs[1].srcOut, drift::secondsToUs(3));
    QCOMPARE(segs[1].timelineStart, drift::secondsToUs(12));
    QCOMPARE(segs[0].audioFadeInUs, drift::secondsToUs(0.03));

    const auto padded = drift::segmentsFromSourceRanges(clip, {sec(0.02, 1), sec(29.5, 29.99)},
                                                        drift::secondsToUs(30), drift::secondsToUs(0.05), 0).value();
    QCOMPARE(padded[0].srcIn, 0);
    QCOMPARE(padded[1].srcOut, drift::secondsToUs(30));
}

void CoreTest::segmentsFromSourceRangesReverseAndSpeed()
{
    drift::Clip clip = cutFixture();
    clip.speed = 2.0;
    clip.timelineDuration = drift::secondsToUs(5);
    auto segs = drift::segmentsFromSourceRanges(clip, {sec(6, 8)}, drift::secondsToUs(30), 0, 0).value();
    QCOMPARE(segs.size(), 1);
    QCOMPARE(segs[0].timelineDuration, drift::secondsToUs(1));
    clip.reverse = true;
    segs = drift::segmentsFromSourceRanges(clip, {sec(6, 8), sec(10, 12)}, drift::secondsToUs(30), 0, 0).value();
    QCOMPARE(segs.size(), 2);
    QVERIFY(segs[0].reverse);
    QCOMPARE(segs[0].timelineToSourceUs(segs[0].timelineStart), drift::secondsToUs(8));
}

void CoreTest::segmentsFromSourceRangesRejectsSpeedCurve()
{
    drift::Clip clip = cutFixture();
    clip.speedCurve = drift::SpeedCurve::flat(1.5);
    QVERIFY(clip.hasSpeedCurve());
    const auto refused = drift::segmentsFromSourceRanges(clip, {sec(6, 8)}, drift::secondsToUs(30), 0, 0);
    QVERIFY(!refused.has_value());
    QVERIFY(!refused.error().isEmpty());
}

void CoreTest::sourceRangeToTimelineMapsSpeedAndReverse()
{
    drift::Clip clip = cutFixture();
    drift::TimeRangeUs out;
    QVERIFY(drift::sourceRangeToTimeline(clip, sec(6, 7), out));
    QCOMPARE(out.startUs, drift::secondsToUs(11));
    QCOMPARE(out.endUs, drift::secondsToUs(12));
    QVERIFY(!drift::sourceRangeToTimeline(clip, sec(0, 4), out));
    clip.speed = 2.0;
    clip.timelineDuration = drift::secondsToUs(5);
    QVERIFY(drift::sourceRangeToTimeline(clip, sec(7, 9), out));
    QCOMPARE(out.startUs, drift::secondsToUs(11));
    QCOMPARE(out.endUs, drift::secondsToUs(12));
    clip.reverse = true;
    QVERIFY(drift::sourceRangeToTimeline(clip, sec(13, 15), out));
    QCOMPARE(out.startUs, drift::secondsToUs(10));
    QCOMPARE(out.endUs, drift::secondsToUs(11));
}

void CoreTest::audioHandlesForwardReverseSpeed()
{
    drift::Clip clip;
    clip.srcIn = drift::secondsToUs(2);
    clip.srcOut = drift::secondsToUs(5);
    clip.timelineDuration = drift::secondsToUs(3);
    const drift::TimeUs media = drift::secondsToUs(10);
    QCOMPARE(drift::clipHandleBeforeUs(clip, media), drift::secondsToUs(2));
    QCOMPARE(drift::clipHandleAfterUs(clip, media), drift::secondsToUs(5));
    clip.speed = 2.0;
    QCOMPARE(drift::clipHandleBeforeUs(clip, media), drift::secondsToUs(1));
    clip.reverse = true;
    // Reversed, the timeline's "before" is the media after srcOut.
    QCOMPARE(drift::clipHandleBeforeUs(clip, media), drift::secondsToUs(2.5));
    QCOMPARE(drift::clipHandleAfterUs(clip, media), drift::secondsToUs(1));
    clip.speedCurve = drift::SpeedCurve::flat(1.5);
    QCOMPARE(drift::clipHandleAfterUs(clip, media), 0);
    // The unclamped mapping walks on past the edges.
    drift::Clip fwd;
    fwd.srcIn = drift::secondsToUs(2);
    fwd.srcOut = drift::secondsToUs(5);
    fwd.timelineStart = drift::secondsToUs(10);
    fwd.timelineDuration = drift::secondsToUs(3);
    QCOMPARE(fwd.timelineToSourceUsUnclamped(drift::secondsToUs(13.5)), drift::secondsToUs(5.5));
    QCOMPARE(fwd.timelineToSourceUsUnclamped(drift::secondsToUs(9.5)), drift::secondsToUs(1.5));
}

void CoreTest::audioTransitionEdgeOwnsButtCutOnly()
{
    drift::Track track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Clip a;
    a.id = QStringLiteral("a");
    a.srcIn = 0;
    a.srcOut = drift::secondsToUs(1);
    a.timelineDuration = drift::secondsToUs(1);
    drift::Clip b = a;
    b.id = QStringLiteral("b");
    b.timelineStart = drift::secondsToUs(1);
    b.srcIn = drift::secondsToUs(1);
    b.srcOut = drift::secondsToUs(2);
    track.clips = {a, b};
    drift::Transition t;
    t.fromClipId = a.id;
    t.toClipId = b.id;
    t.durationUs = drift::secondsToUs(0.4);
    track.transitions = {t};
    const drift::TimeUs media = drift::secondsToUs(2);
    const drift::AudioTransitionEdge ea = drift::audioTransitionEdgeFor(track, a, media);
    QVERIFY(ea.ownsOut && !ea.ownsIn);
    QVERIFY(ea.outHasHandle);
    QCOMPARE(ea.extendAfterUs, drift::secondsToUs(0.2));
    const drift::AudioTransitionEdge eb = drift::audioTransitionEdgeFor(track, b, media);
    QVERIFY(eb.ownsIn && eb.inHasHandle);
    QCOMPARE(eb.extendBeforeUs, drift::secondsToUs(0.2));
    // B's media ends where it does: nothing past it, and a dip for that side.
    track.clips[1].srcIn = 0;
    track.clips[1].srcOut = drift::secondsToUs(1);
    QVERIFY(!drift::audioTransitionEdgeFor(track, track.clips[1], media).inHasHandle);
    QCOMPARE(drift::effectiveAudioCurve(QStringLiteral("crossfade"), false), QStringLiteral("dip"));
    QCOMPARE(drift::effectiveAudioCurve(QStringLiteral("crossfade"), true), QStringLiteral("crossfade"));
    // Overlapping clips have real audio across the window: no ownership.
    track.clips[1].timelineStart = drift::secondsToUs(0.8);
    QVERIFY(!drift::audioTransitionEdgeFor(track, track.clips[0], media).ownsOut);
}

void CoreTest::transcriptWordsFollowClipsOnTimeline()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("a1");
    asset.kind = drift::MediaKind::Audio;
    project.addAsset(asset);
    project.setTranscript(QStringLiteral("a1"), sampleTranscript());
    project.tracks() = {drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}};
    // Plays source 2.5–4 s at 2x from timeline 10 s, then source 0–1 s reversed at 20 s.
    drift::Clip fast;
    fast.id = QStringLiteral("fast");
    fast.assetId = QStringLiteral("a1");
    fast.srcIn = drift::secondsToUs(2.5);
    fast.srcOut = drift::secondsToUs(4.0);
    fast.speed = 2.0;
    fast.timelineStart = drift::secondsToUs(10);
    fast.timelineDuration = drift::secondsToUs(0.75);
    drift::Clip rev = fast;
    rev.id = QStringLiteral("rev");
    rev.srcIn = 0;
    rev.srcOut = drift::secondsToUs(1.0);
    rev.speed = 1.0;
    rev.reverse = true;
    rev.timelineStart = drift::secondsToUs(20);
    rev.timelineDuration = drift::secondsToUs(1.0);
    project.tracks()[0].clips = {fast, rev};

    const auto all = drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100));
    // fast: (laughter) 2.5–2.9, Next 3.0–3.3, speaker, 3.3–3.6, here 3.6–3.9; rev: Hello, space, world.
    QCOMPARE(all.size(), 7);
    QCOMPARE(all[1].word.text, QStringLiteral("Next"));
    QCOMPARE(all[1].word.startUs, drift::secondsToUs(10.25));
    QCOMPARE(all[1].word.endUs, drift::secondsToUs(10.4));
    QCOMPARE(all[1].index, 5);
    // Reversed: "world." (source 0.85–1.2 → clipped to 1.0) plays first, at 20.0–20.15.
    QCOMPARE(all[4].word.text, QStringLiteral("world."));
    QCOMPARE(all[4].word.startUs, drift::secondsToUs(20.0));
    QCOMPARE(drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100), QStringLiteral("rev")).size(), 3);
}

void CoreTest::transcriptWordsFollowTrackAudibility()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("a1");
    asset.kind = drift::MediaKind::Audio;
    project.addAsset(asset);
    project.setTranscript(QStringLiteral("a1"), sampleTranscript());
    project.tracks() = {drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}, drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}};
    drift::Clip a;
    a.id = QStringLiteral("a");
    a.assetId = QStringLiteral("a1");
    a.srcIn = 0;
    a.srcOut = drift::secondsToUs(5.0);
    a.timelineStart = 0;
    a.timelineDuration = drift::secondsToUs(5.0);
    drift::Clip b = a;
    b.id = QStringLiteral("b");
    b.timelineStart = drift::secondsToUs(10);
    project.tracks()[0].clips = {a};
    project.tracks()[1].clips = {b};

    const auto count = [&](const QString &id) {
        int n = 0;
        for (const auto &w : drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100)))
            n += w.clipId == id;
        return n;
    };
    const int base = count(QStringLiteral("a"));
    QVERIFY(base > 0);
    QCOMPARE(count(QStringLiteral("b")), base);

    project.tracks()[1].solo = true;
    QCOMPARE(count(QStringLiteral("a")), 0);
    QCOMPARE(count(QStringLiteral("b")), base);
    project.tracks()[1].hidden = true;
    QCOMPARE(drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100)).size(), 0);
    project.tracks()[1].hidden = false;
    project.tracks()[1].muted = true;
    QCOMPARE(drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100)).size(), 0);
    project.tracks()[1].solo = false;
    QCOMPARE(count(QStringLiteral("a")), base);
    QCOMPARE(count(QStringLiteral("b")), 0);

    project.tracks()[1].muted = false;
    project.tracks()[0].hidden = true;
    QCOMPARE(count(QStringLiteral("a")), 0);
    QCOMPARE(count(QStringLiteral("b")), base);

    // A named clip is read whatever its track's state.
    project.tracks()[1].solo = true;
    QCOMPARE(drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100), QStringLiteral("a")).size(), base);
}

void CoreTest::clipLabelsRoundTripAndNumberCopies()
{
    // Saved and loaded; an unlabelled clip writes no key.
    drift::Project project;
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip intro;
    intro.id = QStringLiteral("intro");
    intro.type = drift::ClipType::Text;
    intro.timelineDuration = drift::secondsToUs(2.0);
    intro.label = QStringLiteral("intro");
    drift::Clip plain = intro;
    plain.id = QStringLiteral("plain");
    plain.label.clear();
    plain.timelineStart = drift::secondsToUs(5.0);
    project.tracks()[0].clips = {intro, plain};
    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks().at(0).clips.at(0).label, QStringLiteral("intro"));
    QVERIFY(loaded.tracks().at(0).clips.at(1).label.isEmpty());
    const QString saved = QString::fromUtf8(QJsonDocument(json).toJson(QJsonDocument::Compact));
    QCOMPARE(saved.count(QStringLiteral("\"label\"")), 1);

    // Parsing and matching.
    QCOMPARE(drift::splitLabel(QStringLiteral("intro.3")), qMakePair(QStringLiteral("intro"), 3));
    QCOMPARE(drift::splitLabel(QStringLiteral("v1.0")), qMakePair(QStringLiteral("v1.0"), 1));
    QCOMPARE(drift::splitLabel(QStringLiteral("take.1")), qMakePair(QStringLiteral("take.1"), 1));
    QVERIFY(drift::labelMatches(QStringLiteral("intro.2"), QStringLiteral("intro")));
    QVERIFY(!drift::labelMatches(QStringLiteral("intro"), QStringLiteral("intro.2")));
    QVERIFY(!drift::labelMatches(QStringLiteral("introduction"), QStringLiteral("intro")));

    // A split copy and a duplicate take the next numbers, left to right; the original keeps its
    // label, a linked pair shares one number, and a new clip with a fresh label is left alone.
    drift::Project after = project;
    drift::Clip tail = intro;
    tail.id = QStringLiteral("tail");
    tail.timelineStart = drift::secondsToUs(1.0);
    tail.linkId = QStringLiteral("pair");
    drift::Clip tailAudio = tail;
    tailAudio.id = QStringLiteral("tail-audio");
    tailAudio.type = drift::ClipType::Audio;
    drift::Clip copy = intro;
    copy.id = QStringLiteral("copy");
    copy.timelineStart = drift::secondsToUs(8.0);
    drift::Clip fresh = intro;
    fresh.id = QStringLiteral("fresh");
    fresh.label = QStringLiteral("outro");
    after.tracks()[0].clips += {copy, tail, fresh};
    after.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    after.tracks()[1].clips = {tailAudio};
    QCOMPARE(drift::numberCopiedLabels(project, after), 3);
    const auto labelOf = [&after](const QString &id) {
        for (const drift::Track &track : after.tracks())
            for (const drift::Clip &clip : track.clips)
                if (clip.id == id)
                    return clip.label;
        return QString();
    };
    QCOMPARE(labelOf(QStringLiteral("intro")), QStringLiteral("intro"));
    QCOMPARE(labelOf(QStringLiteral("tail")), QStringLiteral("intro.2"));
    QCOMPARE(labelOf(QStringLiteral("tail-audio")), QStringLiteral("intro.2"));
    QCOMPARE(labelOf(QStringLiteral("copy")), QStringLiteral("intro.3"));
    QCOMPARE(labelOf(QStringLiteral("fresh")), QStringLiteral("outro"));

    // A clip replaced by a new one (speed ramp, subtitle conversion, cut and paste) keeps its
    // label: nothing else holds it.
    drift::Project replaced = project;
    drift::Clip successor = intro;
    successor.id = QStringLiteral("successor");
    replaced.tracks()[0].clips = {successor, plain};
    QCOMPARE(drift::numberCopiedLabels(project, replaced), 0);
    QCOMPARE(replaced.tracks().at(0).clips.at(0).label, QStringLiteral("intro"));
    // Two pieces replacing it: the first keeps the label, the second is numbered.
    drift::Project pieces = replaced;
    drift::Clip piece = successor;
    piece.id = QStringLiteral("piece");
    piece.timelineStart = drift::secondsToUs(1.0);
    pieces.tracks()[0].clips.append(piece);
    QCOMPARE(drift::numberCopiedLabels(project, pieces), 1);
    QCOMPARE(pieces.tracks().at(0).clips.at(0).label, QStringLiteral("intro"));
    QCOMPARE(pieces.tracks().at(0).clips.at(2).label, QStringLiteral("intro.2"));

    // The top number in use doesn't overflow: the copy takes the lowest free one.
    drift::Project top = project;
    top.tracks()[0].clips[0].label = QStringLiteral("intro.2147483647");
    drift::Project topAfter = top;
    drift::Clip topCopy = top.tracks().at(0).clips.at(0);
    topCopy.id = QStringLiteral("top-copy");
    topAfter.tracks()[0].clips.append(topCopy);
    QCOMPARE(drift::numberCopiedLabels(top, topAfter), 1);
    QCOMPARE(topAfter.tracks().at(0).clips.last().label, QStringLiteral("intro.2"));
}

void CoreTest::diffProjectsReportsClipChanges()
{
    drift::Project from;
    drift::Track video{.id = QStringLiteral("v1"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    const auto clip = [](const char *id, double start, double dur) {
        drift::Clip c;
        c.id = QString::fromLatin1(id);
        c.type = drift::ClipType::Video;
        c.assetId = QStringLiteral("asset");
        c.name = c.id;
        c.timelineStart = drift::secondsToUs(start);
        c.timelineDuration = drift::secondsToUs(dur);
        c.srcIn = 0;
        c.srcOut = c.timelineDuration;
        return c;
    };
    video.clips = {clip("a", 0, 4), clip("b", 4, 2), clip("c", 6, 1)};
    from.tracks() = {video};

    drift::Project to = from;
    QVERIFY(drift::diffProjects(from, to).isEmpty());
    // A split at 2: "a" gets shorter, "a2" carries on from it.
    drift::Clip &a = to.tracks()[0].clips[0];
    a.timelineDuration = drift::secondsToUs(2);
    a.srcOut = a.timelineDuration;
    drift::Clip a2 = clip("a2", 2, 2);
    a2.srcIn = drift::secondsToUs(2);
    a2.srcOut = drift::secondsToUs(4);
    to.tracks()[0].clips.append(a2);
    // "b" renamed and moved to a new track; "c" deleted.
    drift::Clip b = to.tracks()[0].clips[1];
    b.name = QStringLiteral("Renamed");
    b.timelineStart = drift::secondsToUs(5);
    to.tracks()[0].clips.removeAt(1);
    to.tracks()[0].clips.removeAt(1);
    drift::Track second{.id = QStringLiteral("v2"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    second.clips = {b};
    to.tracks().append(second);

    const drift::ProjectDiff diff = drift::diffProjects(from, to);
    QHash<QString, drift::ClipDiff> byId;
    for (const drift::ClipDiff &row : diff.clips)
        byId.insert(row.id, row);
    QCOMPARE(byId.size(), 4);
    QCOMPARE(byId.value(QStringLiteral("a")).change, QStringLiteral("changed"));
    QCOMPARE(byId.value(QStringLiteral("a")).fields, (QStringList{QStringLiteral("duration"), QStringLiteral("out")}));
    QCOMPARE(byId.value(QStringLiteral("a2")).change, QStringLiteral("added"));
    QCOMPARE(byId.value(QStringLiteral("a2")).splitFrom, QStringLiteral("a"));
    QCOMPARE(byId.value(QStringLiteral("b")).track, 1);
    QCOMPARE(byId.value(QStringLiteral("b")).fromTrack, 0);
    QCOMPARE(byId.value(QStringLiteral("b")).fields,
             (QStringList{QStringLiteral("track"), QStringLiteral("name"), QStringLiteral("start")}));
    QCOMPARE(byId.value(QStringLiteral("c")).change, QStringLiteral("removed"));
    QCOMPARE(diff.tracks.size(), 1);
    QCOMPARE(diff.tracks.first().change, QStringLiteral("added"));
    QCOMPARE(diff.tracks.first().id, QStringLiteral("v2"));

    const QJsonObject json = drift::projectDiffToJson(diff);
    QCOMPARE(json.value(QStringLiteral("clips")).toArray().size(), 4);
    QVERIFY(!json.contains(QStringLiteral("assets")));

    // A trimmed clip with an unrelated piece of the same media after it is not a split.
    drift::Project trimmed = from;
    trimmed.tracks()[0].clips[2].timelineDuration = drift::secondsToUs(0.5);
    drift::Clip unrelated = clip("u", 6.5, 0.5);
    unrelated.srcIn = drift::secondsToUs(8);
    trimmed.tracks()[0].clips.append(unrelated);
    for (const drift::ClipDiff &row : drift::diffProjects(from, trimmed).clips)
        QVERIFY(row.splitFrom.isEmpty());

    // Opening a composite swaps the open tracks: not an edit. An edit inside it is reported with
    // its sequence.
    drift::Project nested = from;
    drift::Track inner{.id = QStringLiteral("inner"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    inner.clips = {clip("n", 0, 1)};
    const QString sequence = nested.addSequence({inner});
    drift::Project opened = nested;
    QVERIFY(opened.activateSequence(sequence));
    QVERIFY(drift::diffProjects(nested, opened).isEmpty());
    opened.tracks()[0].clips[0].name = QStringLiteral("Inner renamed");
    const drift::ProjectDiff insideDiff = drift::diffProjects(nested, opened);
    QCOMPARE(insideDiff.clips.size(), 1);
    QCOMPARE(insideDiff.clips.first().sequence, sequence);
    QCOMPARE(insideDiff.clips.first().fields, QStringList{QStringLiteral("name")});

    // Project-level state: bookmarks and the background are edits too.
    drift::Project marked = from;
    marked.bookmarks().append({drift::secondsToUs(1), QStringLiteral("here"), {}});
    QCOMPARE(drift::diffProjects(from, marked).settings, QStringList{QStringLiteral("bookmarks")});

    // A duplicated id on two tracks is matched by occurrence: identical states are identical, and
    // removing the second copy is reported.
    drift::Project twins = from;
    drift::Track twinTrack{.id = QStringLiteral("v3"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    twinTrack.clips = {clip("a", 9, 1)};
    twins.tracks().append(twinTrack);
    QVERIFY(drift::diffProjects(twins, twins).isEmpty());
    drift::Project oneTwin = twins;
    oneTwin.tracks()[1].clips.clear();
    const drift::ProjectDiff twinDiff = drift::diffProjects(twins, oneTwin);
    QCOMPARE(twinDiff.clips.size(), 1);
    QCOMPARE(twinDiff.clips.first().change, QStringLiteral("removed"));
    QCOMPARE(twinDiff.clips.first().track, 1);

    // A real id that looks like a duplicate's key ("a#1") is still its own clip.
    drift::Project lookalike = twins;
    drift::Track lookalikeTrack{.id = QStringLiteral("v4"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lookalikeTrack.clips = {clip("a#1", 20, 3)};
    lookalike.tracks().append(lookalikeTrack);
    QVERIFY(drift::diffProjects(lookalike, lookalike).isEmpty());

    // An asset's bin trim is a change to it, though its name and path stay.
    drift::Project withAsset = from;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset");
    asset.name = QStringLiteral("Take 1");
    asset.path = QStringLiteral("/media/take1.mp4");
    asset.durationUs = drift::secondsToUs(10.0);
    withAsset.assets().insert(asset.id, asset);
    drift::Project binTrimmed = withAsset;
    binTrimmed.assets()[asset.id].trimInUs = drift::secondsToUs(1.0);
    const drift::ProjectDiff assetDiff = drift::diffProjects(withAsset, binTrimmed);
    QCOMPARE(assetDiff.assets.size(), 1);
    QCOMPARE(assetDiff.assets.first().change, QStringLiteral("changed"));
    // A thumbnail or a frame-rate probe filled in the background is not an edit.
    drift::Project cached = withAsset;
    cached.assets()[asset.id].thumbnailPath = QStringLiteral("/cache/thumb.jpg");
    cached.assets()[asset.id].frameRateKnown = true;
    cached.assets()[asset.id].variableFrameRate = true;
    QVERIFY(drift::diffProjects(withAsset, cached).isEmpty());
    // A refresh of the file changed in place (same name and path, new length) is a change.
    drift::Project refreshed = withAsset;
    refreshed.assets()[asset.id].durationUs = drift::secondsToUs(12.0);
    QCOMPARE(drift::diffProjects(withAsset, refreshed).assets.size(), 1);
    // An import's probe filling in a placeholder is not an edit, even when it corrects the kind
    // guessed from the extension (an audio-only .mp4).
    drift::Project placeholder = from;
    drift::MediaAsset pending;
    pending.id = QStringLiteral("pending");
    pending.name = QStringLiteral("voice.mp4");
    pending.path = QStringLiteral("/media/voice.mp4");
    pending.kind = drift::MediaKind::Video;
    placeholder.assets().insert(pending.id, pending);
    drift::Project probed = placeholder;
    drift::MediaAsset &filled = probed.assets()[pending.id];
    filled.kind = drift::MediaKind::Audio;
    filled.durationUs = drift::secondsToUs(30.0);
    filled.sampleRate = 48000;
    filled.codecName = QStringLiteral("aac");
    QVERIFY(drift::diffProjects(placeholder, probed).isEmpty());
    // A lazy audio check that lands first (a sample rate) still leaves it a placeholder.
    drift::Project heard = placeholder;
    heard.assets()[pending.id].sampleRate = 48000;
    QVERIFY(drift::diffProjects(heard, probed).isEmpty());
    // A static 3D model has no length, size or codec once imported, only its fingerprint: a
    // refresh that changes it is a change.
    drift::Project model = from;
    drift::MediaAsset glb;
    glb.id = QStringLiteral("glb");
    glb.path = QStringLiteral("/media/chair.glb");
    glb.kind = drift::MediaKind::Model3d;
    glb.sourceSize = 4096;
    glb.sourceModifiedMs = 1000;
    model.assets().insert(glb.id, glb);
    drift::Project animated = model;
    animated.assets()[glb.id].durationUs = drift::secondsToUs(2.0);
    animated.assets()[glb.id].sourceSize = 8192;
    QCOMPARE(drift::diffProjects(model, animated).assets.size(), 1);
    // A lazy audio check on a probed asset is not an edit either.
    drift::Project audioKnown = withAsset;
    audioKnown.assets()[asset.id].hasAudioKnown = true;
    audioKnown.assets()[asset.id].hasAudio = false;
    QVERIFY(drift::diffProjects(withAsset, audioKnown).isEmpty());
    // Once probed, a known 0 is a value: a refresh that turns the rotation from 0 to 90 is a change.
    drift::Project rotated = withAsset;
    rotated.assets()[asset.id].rotationDegrees = 90;
    QCOMPARE(drift::diffProjects(withAsset, rotated).assets.size(), 1);
}

void CoreTest::trackAudibleFollowsMixerRule_data()
{
    QTest::addColumn<bool>("muted");
    QTest::addColumn<bool>("hidden");
    QTest::addColumn<bool>("solo");
    QTest::addColumn<bool>("anySolo");
    QTest::addColumn<bool>("expected");

    QTest::newRow("plain") << false << false << false << false << true;
    QTest::newRow("muted") << true << false << false << false << false;
    QTest::newRow("hidden") << false << true << false << false << false;
    QTest::newRow("silenced by another's solo") << false << false << false << true << false;
    QTest::newRow("soloed and muted") << true << false << true << true << false;
    QTest::newRow("soloed") << false << false << true << true << true;
    QTest::newRow("soloed and hidden") << false << true << true << true << false;
}

void CoreTest::trackAudibleFollowsMixerRule()
{
    QFETCH(bool, muted);
    QFETCH(bool, hidden);
    QFETCH(bool, solo);
    QFETCH(bool, anySolo);
    QFETCH(bool, expected);

    drift::Track track;
    track.muted = muted;
    track.hidden = hidden;
    track.solo = solo;
    QCOMPARE(drift::trackAudible(track, anySolo), expected);

    QList<drift::Track> tracks;
    QVERIFY(!drift::anyTrackSoloed(tracks));
    tracks.append(drift::Track{});
    QVERIFY(!drift::anyTrackSoloed(tracks));
    tracks.append(track);
    QCOMPARE(drift::anyTrackSoloed(tracks), solo);
}

void CoreTest::muteAllButClipClearsSolo()
{
    drift::Project project;
    project.tracks().clear();
    for (int i = 0; i < 2; ++i) {
        drift::Track track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        drift::Clip clip;
        clip.id = QStringLiteral("clip%1").arg(i);
        clip.type = drift::ClipType::Audio;
        clip.timelineDuration = drift::secondsToUs(1.0);
        clip.srcOut = clip.timelineDuration;
        track.clips.append(clip);
        project.tracks().append(track);
    }
    project.tracks()[1].solo = true;

    drift::muteAllButClip(project, QStringLiteral("clip0"));
    QVERIFY(!drift::anyTrackSoloed(project.tracks()));
    QVERIFY(!project.tracks().at(0).muted);
    QVERIFY(project.tracks().at(1).muted);
}

void CoreTest::projectPathKeyKeepsUuidsAndHashesTheRest()
{
    const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QCOMPARE(drift::projectPathKey(uuid), uuid);
    QCOMPARE(drift::projectPathKey(QString()), QString());
    const QRegularExpression hashed(QStringLiteral("^x[0-9a-f]{32}$"));
    for (const QString &id : {QStringLiteral("../x"), QStringLiteral("a/b"), QStringLiteral(".."),
                              QStringLiteral("C:\\x"), QStringLiteral("CON"),
                              QStringLiteral("{") + uuid + QStringLiteral("}"), uuid.toUpper()}) {
        const QString key = drift::projectPathKey(id);
        QVERIFY2(hashed.match(key).hasMatch(), qPrintable(id + QStringLiteral(" -> ") + key));
        QCOMPARE(drift::projectPathKey(id), key); // stable
    }
    QVERIFY(drift::projectPathKey(QStringLiteral("../x")) != drift::projectPathKey(QStringLiteral("../y")));
    const QList<QString> extra{QString::fromLatin1("a\0b", 3), QString(10000, QLatin1Char('a')),
                               QStringLiteral("00000000-0000-0000-0000-000000000000")};
    for (const QString &id : extra) // the nil UUID is not one Drift mints, so it is hashed too
        QVERIFY(hashed.match(drift::projectPathKey(id)).hasMatch());
    // A bundle with no id gets a folder of its own, named by where it is.
    const QString a = drift::bundleMediaKey(QString(), QStringLiteral("/tmp/a.drift"));
    QVERIFY(QRegularExpression(QStringLiteral("^b[0-9a-f]{32}$")).match(a).hasMatch());
    QCOMPARE(drift::bundleMediaKey(QString(), QStringLiteral("/tmp/a.drift")), a);
    QVERIFY(a != drift::bundleMediaKey(QString(), QStringLiteral("/tmp/b.drift")));
    QCOMPARE(drift::bundleMediaKey(uuid, QStringLiteral("/tmp/a.drift")), uuid);
}

void CoreTest::fitCropInsideRotation()
{
    using drift::fitCropInsideRotation;
    using drift::sourceFrameCovered;
    const double W = 1920, H = 1080;
    const auto sameBox = [](const QRectF &a, const QRectF &b) {
        return qAbs(a.x() - b.x()) < 1e-9 && qAbs(a.y() - b.y()) < 1e-9
               && qAbs(a.width() - b.width()) < 1e-9 && qAbs(a.height() - b.height()) < 1e-9;
    };
    const auto pxAspect = [&](const QRectF &r) { return (r.width() * W) / (r.height() * H); };

    // Angle 0 is the identity.
    QVERIFY(sameBox(fitCropInsideRotation(QRectF(0, 0, 1, 1), 0, W, H), QRectF(0, 0, 1, 1)));
    QVERIFY(sameBox(fitCropInsideRotation(QRectF(0.25, 0.25, 0.5, 0.5), 0, W, H), QRectF(0.25, 0.25, 0.5, 0.5)));

    // 3 degrees on the full frame: the box shrinks about the centre, keeps its aspect, covers.
    {
        const QRectF full(0, 0, 1, 1);
        QVERIFY(!sourceFrameCovered(full, 3, W, H));
        const QRectF fit = fitCropInsideRotation(full, 3, W, H);
        QVERIFY(fit.width() < 1.0 && fit.height() < 1.0);
        QVERIFY(qAbs(pxAspect(fit) - W / H) < 1e-3);
        QVERIFY(qAbs(fit.center().x() - 0.5) < 1e-9 && qAbs(fit.center().y() - 0.5) < 1e-9);
        QVERIFY(sourceFrameCovered(fit, 3, W, H));
    }

    // Over a spread of angles and boxes: covered, aspect kept, never larger than the base.
    const QList<QRectF> boxes{QRectF(0, 0, 1, 1), QRectF(0.25, 0.25, 0.5, 0.5), QRectF(0.6, 0.1, 0.3, 0.3)};
    for (const double angle : {-45.0, -10.0, -1.0, 0.5, 5.0, 30.0, 60.0}) {
        for (const QRectF &base : boxes) {
            const QRectF fit = fitCropInsideRotation(base, angle, W, H);
            QVERIFY2(sourceFrameCovered(fit, angle, W, H), qPrintable(QStringLiteral("angle %1").arg(angle)));
            QVERIFY(qAbs(pxAspect(fit) - pxAspect(base)) < 1e-3 * pxAspect(base));
            QVERIFY(fit.width() <= base.width() + 1e-9);
        }
    }

    // Minimal shrink: a box that already fits is returned as it is.
    {
        const QRectF inside(0.3, 0.3, 0.4, 0.4);
        QVERIFY(sourceFrameCovered(inside, 2, W, H));
        QVERIFY(sameBox(fitCropInsideRotation(inside, 2, W, H), inside));
    }

    // A thin strip along the top: fitted, covered, and not squeezed below the size floor.
    {
        const QRectF strip(0, 0, 1, 0.1);
        const QRectF fit = fitCropInsideRotation(strip, 10, W, H);
        QVERIFY(sourceFrameCovered(fit, 10, W, H));
        QVERIFY(fit.height() >= 0.08 - 1e-3 || qAbs(fit.center().y() - 0.5) < 1e-9);
    }

    // 90 degrees on 16:9: the biggest 16:9 box inside the portrait band is 1080 x 607.5.
    {
        const QRectF fit = fitCropInsideRotation(QRectF(0, 0, 1, 1), 90, W, H);
        QVERIFY(sourceFrameCovered(fit, 90, W, H));
        QVERIFY(qAbs(fit.width() - 0.5625) < 1e-3);
        QVERIFY(qAbs(fit.height() - 0.5625) < 1e-3);
    }

    // Quarter-turned clip (1920x1080 shown 1080x1920): the fit uses the displayed size. A centred
    // full-width 30%-height box at 10 degrees needs a smaller scale than with the raw size.
    {
        const QRectF box(0, 0.35, 1, 0.3);
        const QRectF raw = fitCropInsideRotation(box, 10, 1920, 1080);
        const QRectF turned = fitCropInsideRotation(box, 10, 1080, 1920);
        QVERIFY(sourceFrameCovered(turned, 10, 1080, 1920));
        QVERIFY(!sourceFrameCovered(raw, 10, 1080, 1920));
        QVERIFY(turned.width() < raw.width());
        QVERIFY(qAbs(turned.width() - 0.93) < 0.02);
    }

    // Portrait, square sources and +-180.
    for (const QSizeF &src : {QSizeF(1080, 1920), QSizeF(1000, 1000)}) {
        for (const double angle : {-30.0, 7.0, 45.0}) {
            const QRectF fit = fitCropInsideRotation(QRectF(0, 0, 1, 1), angle, src.width(), src.height());
            QVERIFY(sourceFrameCovered(fit, angle, src.width(), src.height()));
            QVERIFY(fit.width() < 1.0);
        }
    }
    for (const double angle : {180.0, -180.0}) {
        const QRectF full(0, 0, 1, 1);
        QVERIFY(sourceFrameCovered(full, angle, W, H));
        QVERIFY(sameBox(fitCropInsideRotation(full, angle, W, H), full));
        const QRectF off(0.1, 0.2, 0.3, 0.4);
        QVERIFY(sameBox(fitCropInsideRotation(off, angle, W, H), off));
    }

    // A very thin box next to the edge is not collapsed to nothing.
    {
        const QRectF thin(0, 0, 1, 0.002);
        const QRectF fit = fitCropInsideRotation(thin, 5, W, H);
        QVERIFY(sourceFrameCovered(fit, 5, W, H));
        QVERIFY(fit.width() > 0.1 && fit.height() > 0.0005);
    }

    // Unknown source size: identity.
    QVERIFY(sameBox(fitCropInsideRotation(QRectF(0, 0, 1, 1), 5, 0, 0), QRectF(0, 0, 1, 1)));
    QVERIFY(sourceFrameCovered(QRectF(0, 0, 1, 1), 5, 0, 0));
}
