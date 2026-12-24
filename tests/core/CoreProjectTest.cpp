#include <QtTest>

#include "core/project/GuideSet.h"
#include "core/project/ProjectDiff.h"
#include "core/animation/ClipAnimation.h"
#include "core/animation/Keyframe.h"
#include "core/project/Project.h"
#include "core/project/RhythmMap.h"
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

void CoreTest::projectMetadataRoundTrip()
{
    drift::Project project;
    const QString id = project.id();
    QVERIFY(!id.isEmpty());

    project.setName(QStringLiteral("Documentary"));
    project.setAuthor(QStringLiteral("Ada"));
    project.setDescription(QStringLiteral("Rough cut"));
    const QDateTime created(QDate(2026, 3, 4), QTime(5, 6, 7), QTimeZone::UTC);
    project.setCreatedAt(created);
    project.setModifiedAt(created.addDays(2));

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.id(), id);
    QCOMPARE(loaded.name(), QStringLiteral("Documentary"));
    QCOMPARE(loaded.author(), QStringLiteral("Ada"));
    QCOMPARE(loaded.description(), QStringLiteral("Rough cut"));
    QCOMPARE(loaded.createdAt(), created);
    QCOMPARE(loaded.modifiedAt(), created.addDays(2));

    // An empty timeline routes through resetToDefaultTimeline() during the load, which mints a
    // fresh id — the saved one has to survive that.
    QVERIFY(loaded.tracks().size() > 0);
    QCOMPARE(drift::Project::fromJson(loaded.toJson()).value().id(), id);

    // Two fresh projects are distinct documents, not the same one.
    QVERIFY(drift::Project().id() != drift::Project().id());
}

void CoreTest::clipEnabledRoundTrip()
{
    drift::Project project;
    drift::Clip off;
    off.enabled = false;
    project.tracks()[0].clips.append(off);
    project.tracks()[0].clips.append(drift::Clip{});
    const QJsonObject json = project.toJson();
    const QJsonArray clips = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                 .value(QStringLiteral("clips")).toArray();
    QCOMPARE(clips.at(0).toObject().value(QStringLiteral("enabled")).toBool(true), false);
    QVERIFY(!clips.at(1).toObject().contains(QStringLiteral("enabled")));
    const auto loaded = drift::Project::fromJson(json).value();
    QCOMPARE(loaded.tracks()[0].clips[0].enabled, false);
    QCOMPARE(loaded.tracks()[0].clips[1].enabled, true);
}

void CoreTest::sourceFramingRoundTrip()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.width = 3840;
    asset.height = 2160;
    asset.path = QStringLiteral("original.mp4");
    asset.sourceFrame = QRectF(0.25, 0.25, 0.5, 0.5);
    const QString id = project.addAsset(asset);
    drift::Clip clip;
    clip.assetId = id;
    clip.path = asset.path;
    clip.sourceFrame = QRectF(0.1, 0.2, 0.3, 0.4);
    project.tracks()[0].clips.append(clip);
    const auto loaded = drift::Project::fromJson(project.toJson()).value();
    QCOMPARE(loaded.asset(id)->width, 3840);
    QCOMPARE(loaded.asset(id)->height, 2160);
    QCOMPARE(loaded.asset(id)->path, asset.path);
    QCOMPARE(loaded.asset(id)->sourceFrame, asset.sourceFrame);
    QCOMPARE(loaded.tracks()[0].clips[0].sourceFrame, clip.sourceFrame);
    drift::Project plain;
    drift::MediaAsset plainAsset;
    plainAsset.path = asset.path;
    plain.addAsset(plainAsset);
    plain.tracks()[0].clips.append(drift::Clip{});
    QVERIFY(!QJsonDocument(plain.toJson()).toJson().contains("sourceFrame"));
    QCOMPARE(drift::sourceFrameFromJson({}), QRectF(0, 0, 1, 1));
    QCOMPARE(drift::normalizedSourceFrame(-1, 4, 2, 0.5), QRectF(0, 0.5, 1, 0.5));
}

void CoreTest::clipPose3dRoundTrip()
{
    drift::Project project;
    drift::Clip clip;
    clip.layer3d = true;
    clip.ignoreCamera = true;
    clip.rotationX.setKeyframe(0, 15.0);
    clip.rotationY.setKeyframe(0, -30.0);
    clip.rotationY.setKeyframe(500'000, 45.0);
    clip.positionZ.setKeyframe(0, -400.0);
    clip.perspective.setKeyframe(0, 1200.0);
    project.tracks()[0].clips.append(clip);
    const auto loaded = drift::Project::fromJson(project.toJson()).value();
    const drift::Clip &back = loaded.tracks()[0].clips[0];
    QVERIFY(back.layer3d);
    QVERIFY(back.ignoreCamera);
    QCOMPARE(back.rotationX.evaluateAt(0), 15.0);
    QCOMPARE(back.rotationY.evaluateAt(0), -30.0);
    QCOMPARE(back.rotationY.evaluateAt(500'000), 45.0);
    QCOMPARE(back.positionZ.evaluateAt(0), -400.0);
    QCOMPARE(back.perspective.evaluateAt(0), 1200.0);

    // A flat clip writes none of it and reads back empty tracks.
    drift::Project plain;
    plain.tracks()[0].clips.append(drift::Clip{});
    const QByteArray json = QJsonDocument(plain.toJson()).toJson();
    QVERIFY(!json.contains("rotationX") && !json.contains("perspective") && !json.contains("layer3d")
            && !json.contains("ignoreCamera"));
    const drift::Clip flat = drift::Project::fromJson(plain.toJson()).value().tracks()[0].clips[0];
    QVERIFY(!flat.layer3d);
    QVERIFY(!flat.ignoreCamera);

    // Tilt data without the switch (older files, hand-written JSON) comes up as a 3D layer.
    QJsonObject json3d = plain.toJson();
    QJsonArray tracks = json3d.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
    QJsonObject tilted = clips.at(0).toObject();
    tilted.insert(QStringLiteral("rotationY"), project.toJson()
                      .value(QStringLiteral("tracks")).toArray().at(0).toObject()
                      .value(QStringLiteral("clips")).toArray().at(0).toObject()
                      .value(QStringLiteral("rotationY")));
    clips.replace(0, tilted);
    track.insert(QStringLiteral("clips"), clips);
    tracks.replace(0, track);
    json3d.insert(QStringLiteral("tracks"), tracks);
    json3d.insert(QStringLiteral("version"), 48);
    const drift::Clip migrated = drift::Project::fromJson(json3d).value().tracks()[0].clips[0];
    QVERIFY(migrated.layer3d);
    QCOMPARE(migrated.rotationY.evaluateAt(0), -30.0);
    QVERIFY(flat.rotationX.isEmpty() && flat.rotationY.isEmpty() && flat.positionZ.isEmpty()
            && flat.perspective.isEmpty());
}

void CoreTest::projectSerializationRoundTrip()
{
    drift::Project project;
    project.setName(QStringLiteral("Test Project"));
    project.setFps(24);
    project.setResolution(1280, 720);

    drift::MediaAsset asset;
    asset.name = QStringLiteral("clip.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/tmp/clip.mp4");
    asset.durationUs = drift::secondsToUs(10.0);
    const QString assetId = project.addAsset(asset);

    drift::Clip clip;
    clip.id = QStringLiteral("clip-1");
    clip.assetId = assetId;
    clip.type = drift::ClipType::Video;
    clip.name = asset.name;
    clip.path = asset.path;
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.timelineDuration = drift::secondsToUs(5.0);
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(5.0);
    project.tracks()[0].clips.append(clip);

    project.bookmarks().append({.timeUs = drift::secondsToUs(3.0), .label = QStringLiteral("Mark"), .color = {}});
    project.setWorkAreaInUs(drift::secondsToUs(1.0));
    project.setWorkAreaOutUs(drift::secondsToUs(4.0));

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.name(), project.name());
    QCOMPARE(loaded.fps(), 24);
    QCOMPARE(loaded.width(), 1280);
    QCOMPARE(loaded.tracks().size(), 1);
    QCOMPARE(loaded.tracks()[0].clips.size(), 1);
    QCOMPARE(loaded.tracks()[0].clips[0].timelineStart, clip.timelineStart);
    QCOMPARE(loaded.bookmarks().size(), 1);
    QCOMPARE(loaded.bookmarks()[0].label, QStringLiteral("Mark"));
    QVERIFY(loaded.hasWorkArea());
    QCOMPARE(loaded.workAreaInUs(), drift::secondsToUs(1.0));
    QCOMPARE(loaded.workAreaOutUs(), drift::secondsToUs(4.0));
}

void CoreTest::bookmarkColourRoundTrip()
{
    drift::Project project;
    project.bookmarks().append({.timeUs = drift::secondsToUs(1.0),
                                .label = QStringLiteral("Intro"),
                                .color = QColor(QStringLiteral("#e5484d"))});
    project.bookmarks().append(
        {.timeUs = drift::secondsToUs(2.0), .label = QStringLiteral("Plain"), .color = {}});

    const QJsonObject json = project.toJson();
    // A flag on the theme colour writes no colour at all, so projects that never used one are
    // unchanged and still open in a build without them.
    const QJsonArray marks = json.value(QStringLiteral("bookmarks")).toArray();
    QCOMPARE(marks.size(), 2);
    QCOMPARE(marks.at(0).toObject().value(QStringLiteral("color")).toString(),
             QStringLiteral("#e5484d"));
    QVERIFY(!marks.at(1).toObject().contains(QStringLiteral("color")));

    const drift::Project loaded = drift::Project::fromJson(json).value();
    QCOMPARE(loaded.bookmarks().size(), 2);
    QCOMPARE(loaded.bookmarks().at(0).color, QColor(QStringLiteral("#e5484d")));
    QVERIFY(!loaded.bookmarks().at(1).color.isValid());

    // A colour change alone is an edit: without it autosave and the unsaved-changes prompt
    // would both let one go.
    drift::Project recoloured = loaded;
    recoloured.bookmarks()[1].color = QColor(QStringLiteral("#3e9bff"));
    QCOMPARE(drift::diffProjects(loaded, recoloured).settings,
             QStringList{QStringLiteral("bookmarks")});
}

void CoreTest::compositeSequenceRoundTrip()
{
    drift::Project project;
    drift::Clip inner;
    inner.id = QStringLiteral("inner");
    inner.type = drift::ClipType::Shape;
    inner.timelineStart = 0;
    inner.timelineDuration = drift::secondsToUs(4.0);
    inner.srcOut = inner.timelineDuration;
    drift::TrackList innerTracks = {drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {inner}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}};
    const QString sequenceId = project.addSequence(innerTracks);

    drift::MediaAsset asset;
    asset.kind = drift::MediaKind::Composite;
    asset.name = QStringLiteral("Composite 1");
    asset.sequenceId = sequenceId;
    const QString assetId = project.addAsset(asset);

    drift::Clip outer;
    outer.id = QStringLiteral("outer");
    outer.type = drift::ClipType::Composite;
    outer.assetId = assetId;
    outer.sequenceId = sequenceId;
    outer.timelineDuration = drift::secondsToUs(2.0);
    outer.srcOut = outer.timelineDuration;
    project.tracks()[0].clips.append(outer);
    project.openSequenceTabs().append(sequenceId);

    // Saving while the composite is open must write the same document as from the main timeline.
    const QByteArray fromMain = project.toCompactJson();
    QVERIFY(project.activateSequence(sequenceId));
    QCOMPARE(project.toCompactJson(), fromMain);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QVERIFY(loaded.activeSequenceId().isEmpty());
    QCOMPARE(loaded.openSequenceTabs(), QStringList{sequenceId});
    QCOMPARE(loaded.tracks().at(0).clips.at(0).type, drift::ClipType::Composite);
    QCOMPARE(loaded.tracks().at(0).clips.at(0).sequenceId, sequenceId);
    QCOMPARE(loaded.asset(assetId)->kind, drift::MediaKind::Composite);
    QCOMPARE(loaded.asset(assetId)->sequenceId, sequenceId);
    QCOMPARE(loaded.sequenceTracks(sequenceId).at(0).clips.at(0).id, QStringLiteral("inner"));
    QCOMPARE(drift::sourceDurationForClip(loaded, loaded.tracks().at(0).clips.at(0)),
             drift::secondsToUs(4.0));
}

void CoreTest::activateSequenceSwapsTracks()
{
    drift::Project project;
    const QString mainTrackId = project.tracks().at(0).id;
    const QString sequenceId =
        project.addSequence({drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}});

    QVERIFY(!project.activateSequence(QStringLiteral("missing")));
    QVERIFY(project.activateSequence(sequenceId));
    QCOMPARE(project.activeSequenceId(), sequenceId);
    QCOMPARE(project.tracks().at(0).type, drift::TrackType::Audio);
    QCOMPARE(project.rootTracks().at(0).id, mainTrackId);

    // Edits made while open land in the sequence, and a snapshot carries them independently.
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    const drift::Project snapshot = project.detachedCopy();
    QVERIFY(project.activateSequence({}));
    QCOMPARE(project.tracks().at(0).id, mainTrackId);
    QCOMPARE(project.sequenceTracks(sequenceId).size(), 2);
    QCOMPARE(snapshot.activeSequenceId(), sequenceId);
    QCOMPARE(snapshot.tracks().size(), 2);

    project.removeSequence(sequenceId);
    QVERIFY(!project.hasSequence(sequenceId));
}

void CoreTest::exportViewLeavesOutReviewTracks()
{
    drift::Project project;
    drift::Clip shot;
    shot.id = QStringLiteral("shot");
    shot.type = drift::ClipType::Shape;
    shot.timelineDuration = drift::secondsToUs(2.0);
    shot.srcOut = shot.timelineDuration;
    project.tracks()[0].clips.append(shot);
    drift::Clip script = shot;
    script.id = QStringLiteral("script");
    script.type = drift::ClipType::Subtitle;
    script.timelineDuration = drift::secondsToUs(10.0);
    drift::Track review{.id = QStringLiteral("review"), .type = drift::TrackType::Subtitle, .clips = {script}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    review.excludeFromExport = true;
    review.solo = true;
    project.tracks().append(review);
    drift::Track innerReview{.id = QStringLiteral("inner-review"), .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    innerReview.excludeFromExport = true;
    const QString sequenceId = project.addSequence({innerReview, drift::Track{.id = QStringLiteral("inner-kept"), .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}});
    QVERIFY(project.hasExportExcludedTracks());

    // Saved only when set, and loaded back.
    const QJsonObject saved = QJsonDocument::fromJson(project.toCompactJson()).object();
    const QJsonArray savedTracks = saved.value(QStringLiteral("tracks")).toArray();
    QVERIFY(!savedTracks.at(0).toObject().contains(QStringLiteral("excludeFromExport")));
    QVERIFY(savedTracks.at(1).toObject().value(QStringLiteral("excludeFromExport")).toBool());
    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QVERIFY(!loaded.tracks().at(0).excludeFromExport);
    QVERIFY(loaded.tracks().at(1).excludeFromExport);
    QVERIFY(loaded.sequenceTracks(sequenceId).at(0).excludeFromExport);

    // The export copy hides and mutes them everywhere and drops their solo; the project keeps
    // showing them.
    const drift::Project view = project.exportView({});
    QVERIFY(view.tracks().at(1).hidden);
    QVERIFY(view.tracks().at(1).muted);
    QVERIFY(!view.tracks().at(1).solo);
    QVERIFY(!view.tracks().at(0).hidden);
    QVERIFY(!view.tracks().at(0).muted);
    QVERIFY(view.sequenceTracks(sequenceId).at(0).hidden);
    QVERIFY(!view.sequenceTracks(sequenceId).at(1).hidden);
    QVERIFY(!project.tracks().at(1).hidden);
    QVERIFY(project.tracks().at(1).solo);
    // The composite's own timeline, as flattening renders it.
    const drift::Project inside = project.exportView(sequenceId);
    QCOMPARE(inside.activeSequenceId(), sequenceId);
    QVERIFY(inside.tracks().at(0).hidden);
    QVERIFY(inside.rootTracks().at(1).hidden);

    // The change feed names it.
    drift::Project toggled = project;
    toggled.tracks()[1].excludeFromExport = false;
    const drift::ProjectDiff diff = drift::diffProjects(project, toggled);
    QCOMPARE(diff.tracks.size(), 1);
    QCOMPARE(diff.tracks.first().fields, QStringList{QStringLiteral("exclude_from_export")});
    // Still flagged inside the composite.
    QVERIFY(toggled.hasExportExcludedTracks());
}

void CoreTest::binFolderSerializationRoundTrip()
{
    drift::Project project;

    drift::BinFolder root;
    root.name = QStringLiteral("B-Roll");
    const QString rootFolderId = project.addBinFolder(root);

    drift::BinFolder nested;
    nested.name = QStringLiteral("Drone");
    nested.parentId = rootFolderId;
    const QString nestedFolderId = project.addBinFolder(nested);

    drift::MediaAsset asset;
    asset.name = QStringLiteral("aerial.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/tmp/aerial.mp4");
    asset.folderId = nestedFolderId;
    const QString assetId = project.addAsset(asset);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.binFolders().size(), 2);
    QVERIFY(loaded.binFolder(rootFolderId));
    QCOMPARE(loaded.binFolder(rootFolderId)->parentId, QString());
    QVERIFY(loaded.binFolder(nestedFolderId));
    QCOMPARE(loaded.binFolder(nestedFolderId)->parentId, rootFolderId);
    QVERIFY(loaded.asset(assetId));
    QCOMPARE(loaded.asset(assetId)->folderId, nestedFolderId);
}

// The VFR check result and the edit-friendly mark save with the project; an asset never checked
// stays unknown, so a loaded project knows to check it rather than reading it as constant-rate.
void CoreTest::assetFrameRateMarksRoundTrip()
{
    drift::Project project;

    drift::MediaAsset converted;
    converted.kind = drift::MediaKind::Video;
    converted.path = QStringLiteral("/tmp/converted.mp4");
    converted.frameRateKnown = true;
    converted.editFriendly = true;
    const QString convertedId = project.addAsset(converted);

    drift::MediaAsset phone;
    phone.kind = drift::MediaKind::Video;
    phone.path = QStringLiteral("/tmp/phone.mp4");
    phone.frameRateKnown = true;
    phone.variableFrameRate = true;
    const QString phoneId = project.addAsset(phone);

    drift::MediaAsset unchecked;
    unchecked.kind = drift::MediaKind::Video;
    unchecked.path = QStringLiteral("/tmp/unchecked.mp4");
    const QString uncheckedId = project.addAsset(unchecked);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    QVERIFY(loaded.asset(convertedId)->editFriendly);
    QVERIFY(loaded.asset(convertedId)->frameRateKnown);
    QVERIFY(!loaded.asset(convertedId)->variableFrameRate);
    QVERIFY(loaded.asset(phoneId)->frameRateKnown);
    QVERIFY(loaded.asset(phoneId)->variableFrameRate);
    QVERIFY(!loaded.asset(phoneId)->editFriendly);
    QVERIFY(!loaded.asset(uncheckedId)->frameRateKnown);
}

// The size and modification time recorded at probe time save with the project, and are what
// tells a file rewritten in place from the one the asset was read from. Without a record (an
// older project) there is nothing to compare, which must not read as "changed".
void CoreTest::assetSourceFingerprintRoundTripsAndDetectsChange()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vo.wav"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(1000, 'a'));
    }

    drift::Project project;
    drift::MediaAsset stamped;
    stamped.kind = drift::MediaKind::Audio;
    stamped.path = path;
    drift::stampSourceFingerprint(stamped);
    QCOMPARE(stamped.sourceSize, qint64(1000));
    const QString stampedId = project.addAsset(stamped);

    drift::MediaAsset unstamped;
    unstamped.kind = drift::MediaKind::Audio;
    unstamped.path = path;
    const QString unstampedId = project.addAsset(unstamped);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::MediaAsset *back = loaded.asset(stampedId);
    QCOMPARE(back->sourceSize, stamped.sourceSize);
    QCOMPARE(back->sourceModifiedMs, stamped.sourceModifiedMs);
    QVERIFY(!drift::sourceChangedOnDisk(*back));
    QVERIFY(!drift::sourceFingerprintKnown(*loaded.asset(unstampedId)));

    // Rewritten at the same path with other content.
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QByteArray(400, 'b'));
    }
    QVERIFY(drift::sourceChangedOnDisk(*back));
    QVERIFY(!drift::sourceChangedOnDisk(*loaded.asset(unstampedId)));
}

void CoreTest::binFolderDeletionMovesChildrenToParent()
{
    drift::Project project;

    drift::BinFolder parent;
    parent.name = QStringLiteral("Interviews");
    const QString parentId = project.addBinFolder(parent);

    drift::BinFolder child;
    child.name = QStringLiteral("Day 1");
    child.parentId = parentId;
    const QString childId = project.addBinFolder(child);

    drift::MediaAsset asset;
    asset.name = QStringLiteral("clip.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/tmp/clip.mp4");
    asset.folderId = childId;
    const QString assetId = project.addAsset(asset);

    // Mirrors BinFolderListModel::deleteFolder + AssetLibrary::reparentAssetsInFolder:
    // reparent everything that pointed at the deleted folder up to its own parent, then
    // remove the folder row.
    const QString deletedParentId = project.binFolder(childId)->parentId;
    for (const QString &id : project.binFolderOrder()) {
        drift::BinFolder *folder = project.binFolder(id);
        if (folder && folder->parentId == childId)
            folder->parentId = deletedParentId;
    }
    for (const QString &id : project.assetOrder()) {
        drift::MediaAsset *a = project.asset(id);
        if (a && a->folderId == childId)
            a->folderId = deletedParentId;
    }
    project.binFolders().remove(childId);
    project.binFolderOrder().removeAll(childId);

    QCOMPARE(project.binFolders().size(), 1);
    QVERIFY(!project.binFolder(childId));
    QVERIFY(project.binFolder(parentId));
    QCOMPARE(project.asset(assetId)->folderId, parentId);
}

// A colour parameter is stored as a "#rrggbb" string rather than a number, so it has to survive the
// project file as one. Effect params round-trip through QVariant, and a silent coercion to double
// here would reach the shader as black.
void CoreTest::effectColorParamSurvivesRoundTrip()
{
    drift::Project project;

    drift::Clip clip;
    clip.id = QStringLiteral("clip-1");
    clip.type = drift::ClipType::Video;
    clip.timelineDuration = drift::secondsToUs(5.0);

    drift::Effect effect;
    effect.catalogId = QStringLiteral("face_retouch");
    effect.parameters.insert(QStringLiteral("lipColor"), QStringLiteral("#b03048"));
    effect.parameters.insert(QStringLiteral("lipstick"), 0.8);
    effect.parameters.insert(QStringLiteral("lipCustom"), true);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks()[0].clips.size(), 1);
    const drift::Effect &out = loaded.tracks()[0].clips[0].effects.at(0);

    const QVariant shade = out.parameters.value(QStringLiteral("lipColor"));
    QCOMPARE(shade.typeId(), QMetaType::QString);
    QCOMPARE(shade.toString(), QStringLiteral("#b03048"));
    QCOMPARE(out.parameters.value(QStringLiteral("lipstick")).toDouble(), 0.8);
    QCOMPARE(out.parameters.value(QStringLiteral("lipCustom")).toBool(), true);
}

void CoreTest::clipMotionBlurRoundTrip()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-mb");
    clip.type = drift::ClipType::Text;
    clip.timelineDuration = drift::secondsToUs(1.0);
    project.tracks()[0].clips.append(clip);

    const auto clipJson = [](const QJsonObject &json) {
        return json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
            .value(QStringLiteral("clips")).toArray().at(0).toObject();
    };
    QVERIFY(!clipJson(project.toJson()).contains(QStringLiteral("motionBlur")));

    drift::Project toggled = project;
    toggled.tracks()[0].clips[0].motionBlur = {true, 90.0, drift::MotionBlurQuality::High};
    const drift::ProjectDiff diff = drift::diffProjects(project, toggled);
    QCOMPARE(diff.clips.size(), 1);
    QCOMPARE(diff.clips.first().fields, QStringList{QStringLiteral("transform")});

    QJsonObject json = toggled.toJson();
    QVERIFY(clipJson(json).contains(QStringLiteral("motionBlur")));
    auto loaded = drift::Project::fromJson(json);
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    const drift::ClipMotionBlur &mb = loaded->tracks()[0].clips[0].motionBlur;
    QVERIFY(mb.enabled);
    QCOMPARE(mb.shutterAngle, 90.0);
    QCOMPARE(mb.quality, drift::MotionBlurQuality::High);

    QJsonObject clipObject = clipJson(json);
    clipObject.insert(QStringLiteral("motionBlur"),
                      QJsonObject{{QStringLiteral("enabled"), true},
                                  {QStringLiteral("shutterAngle"), 500.0},
                                  {QStringLiteral("quality"), QStringLiteral("high")}});
    QJsonObject track = json.value(QStringLiteral("tracks")).toArray().at(0).toObject();
    track.insert(QStringLiteral("clips"), QJsonArray{clipObject});
    json.insert(QStringLiteral("tracks"), QJsonArray{track});
    loaded = drift::Project::fromJson(json);
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    QCOMPARE(loaded->tracks()[0].clips[0].motionBlur.shutterAngle, 360.0);
    QCOMPARE(loaded->tracks()[0].clips[0].motionBlur.quality, drift::MotionBlurQuality::High);
}

void CoreTest::clipTransformSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-transform");
    clip.type = drift::ClipType::Text;
    clip.name = QStringLiteral("Title");
    clip.textContent = QStringLiteral("Hello");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.positionX.setKeyframe(0, 100.0);
    clip.positionY.setKeyframe(0, 200.0);
    clip.scaleX.setKeyframe(0, 640.0);
    clip.scaleY.setKeyframe(0, 360.0);
    clip.rotation.setKeyframe(0, 45.0);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.positionX.evaluateAt(0), 100.0);
    QCOMPARE(loadedClip.positionY.evaluateAt(0), 200.0);
    QCOMPARE(loadedClip.scaleX.evaluateAt(0), 640.0);
    QCOMPARE(loadedClip.scaleY.evaluateAt(0), 360.0);
    QCOMPARE(loadedClip.rotation.evaluateAt(0), 45.0);
}

void CoreTest::legacyFractionalTransformMigration()
{
    // Old projects stored center-normalized posX/posY + scale; load them as
    // top-left pixel layout on the project canvas.
    auto kf = [](double value) {
        return QJsonObject{
            {QStringLiteral("interpolation"), QStringLiteral("linear")},
            {QStringLiteral("keyframes"),
             QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0.0},
                                    {QStringLiteral("value"), value}}}},
        };
    };
    const QJsonObject root{
        {QStringLiteral("version"), 2},
        {QStringLiteral("projectName"), QStringLiteral("LegacyTransform")},
        {QStringLiteral("fps"), 30},
        {QStringLiteral("width"), 1920},
        {QStringLiteral("height"), 1080},
        {QStringLiteral("tracks"),
         QJsonArray{
             QJsonObject{
                 {QStringLiteral("type"), QStringLiteral("video")},
                 {QStringLiteral("clips"),
                  QJsonArray{
                      QJsonObject{
                          {QStringLiteral("id"), QStringLiteral("legacy-clip")},
                          {QStringLiteral("type"), QStringLiteral("video")},
                          {QStringLiteral("name"), QStringLiteral("v")},
                          {QStringLiteral("timelineStartUs"), 0},
                          {QStringLiteral("timelineDurationUs"), 1000000},
                          {QStringLiteral("srcInUs"), 0},
                          {QStringLiteral("srcOutUs"), 1000000},
                          {QStringLiteral("posX"), kf(0.5)},
                          {QStringLiteral("posY"), kf(0.5)},
                          {QStringLiteral("scale"), kf(1.0)},
                      },
                  }},
             },
         }},
    };

    const auto loadedParsed = drift::Project::fromJson(root);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QVERIFY(!loaded.tracks().isEmpty());
    QVERIFY(!loaded.tracks()[0].clips.isEmpty());
    const drift::Clip &clip = loaded.tracks()[0].clips[0];
    QCOMPARE(drift::clipLayoutAt(clip, 0, QSizeF(1920, 1080)).box(), QRectF(0.0, 0.0, 1920.0, 1080.0));
}

void CoreTest::volumeKeyframeSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-volume");
    clip.type = drift::ClipType::Audio;
    clip.name = QStringLiteral("Audio");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.volume.setKeyframe(0, 1.0);
    clip.volume.setKeyframe(drift::secondsToUs(2.0), 0.5);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.volume.evaluateAt(0), 1.0);
    QCOMPARE(loadedClip.volume.evaluateAt(drift::secondsToUs(2.0)), 0.5);
    QCOMPARE(loadedClip.volume.evaluateAt(drift::secondsToUs(1.0)), 0.75);
}

void CoreTest::projectLoadsLegacyV1Format()
{
    const QJsonObject root{
        {QStringLiteral("version"), 1},
        {QStringLiteral("projectName"), QStringLiteral("Legacy")},
        {QStringLiteral("assets"),
         QJsonArray{
             QJsonObject{
                 {QStringLiteral("name"), QStringLiteral("a.mp4")},
                 {QStringLiteral("kind"), QStringLiteral("video")},
                 {QStringLiteral("durationSeconds"), 12.0},
                 {QStringLiteral("path"), QStringLiteral("/tmp/a.mp4")},
             },
         }},
        {QStringLiteral("tracks"),
         QJsonArray{
             QJsonObject{
                 {QStringLiteral("type"), QStringLiteral("video")},
                 {QStringLiteral("clips"),
                  QJsonArray{
                      QJsonObject{
                          {QStringLiteral("name"), QStringLiteral("a.mp4")},
                          {QStringLiteral("kind"), QStringLiteral("video")},
                          {QStringLiteral("path"), QStringLiteral("/tmp/a.mp4")},
                          {QStringLiteral("start"), 1.0},
                          {QStringLiteral("duration"), 4.0},
                          {QStringLiteral("inPoint"), 0.5},
                          {QStringLiteral("outPoint"), 4.5},
                          {QStringLiteral("assetIndex"), 0},
                      },
                  }},
             },
             QJsonObject{{QStringLiteral("type"), QStringLiteral("text")}},
             QJsonObject{{QStringLiteral("type"), QStringLiteral("audio")}},
         }},
    };

    const auto projectParsed = drift::Project::fromJson(root);
    QVERIFY2(projectParsed.has_value(), projectParsed ? "" : qPrintable(projectParsed.error()));
    const drift::Project project = *projectParsed;
    QCOMPARE(project.name(), QStringLiteral("Legacy"));
    QCOMPARE(project.tracks()[0].clips.size(), 1);
    QCOMPARE(project.tracks()[0].clips[0].timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(project.tracks()[0].clips[0].srcIn, drift::secondsToUs(0.5));
    QVERIFY(!project.tracks()[0].clips[0].assetId.isEmpty());
}

// fromJson used to have no failure path at all: every field fell back to a default and the
// errorOut param was only ever cleared. Both of these loaded as a plausible-looking project.
void CoreTest::projectRejectsUnreadableDocuments()
{
    // A document from a future format. The .drift container revision is bumped separately, so
    // ProjectBundle's own gate does not catch this.
    {
        drift::Project project;
        QJsonObject json = project.toJson();
        json[QStringLiteral("version")] = drift::Project::kCurrentVersion + 1;

        const auto newer = drift::Project::fromJson(json);
        QVERIFY(!newer.has_value());
        QVERIFY(newer.error().contains(QStringLiteral("newer version")));
    }

    // Not a project document. Anything without a tracks array used to come back as an empty
    // project named "Untitled Project", which could then be saved back over the original.
    {
        QVERIFY(!drift::Project::fromJson(QJsonObject{}).has_value());

        QVERIFY(!drift::Project::fromJson(QJsonObject{{QStringLiteral("hello"), QStringLiteral("world")}})
                     .has_value());
    }

    // The current version, and an empty timeline, both still load.
    {
        drift::Project project;
        project.tracks().clear();
        const auto loadedParsed = drift::Project::fromJson(project.toJson());
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.tracks().size(), 1); // empty timeline falls back to one video track
    }
}

void CoreTest::trackAllowsClipTypes()
{
    drift::Track videoTrack{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(videoTrack.allowsClipType(drift::ClipType::Video));
    QVERIFY(!videoTrack.allowsClipType(drift::ClipType::Image));
    QVERIFY(!videoTrack.allowsClipType(drift::ClipType::Audio));

    drift::Track audioTrack{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(audioTrack.allowsClipType(drift::ClipType::Audio));
    QVERIFY(!audioTrack.allowsClipType(drift::ClipType::Video));

    drift::Track shapeTrack{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(shapeTrack.allowsClipType(drift::ClipType::Image));
    QVERIFY(shapeTrack.allowsClipType(drift::ClipType::Shape));
    QVERIFY(shapeTrack.allowsClipType(drift::ClipType::Vector));
    QVERIFY(!shapeTrack.allowsClipType(drift::ClipType::Video));

    drift::Track subtitleTrack{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(subtitleTrack.allowsClipType(drift::ClipType::Subtitle));
    QVERIFY(!subtitleTrack.allowsClipType(drift::ClipType::Text));
}

void CoreTest::multiTrackSerializationRoundTrip()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .muted = true, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .clipDisplay = drift::Track::ClipDisplay::Waveform, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .hidden = true, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-v2");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.timelineDuration = drift::secondsToUs(2.0);
    project.tracks()[2].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks().size(), 4);
    QCOMPARE(loaded.tracks()[0].type, drift::TrackType::Video);
    QVERIFY(loaded.tracks()[0].muted);
    QCOMPARE(loaded.tracks()[1].type, drift::TrackType::Audio);
    QCOMPARE(loaded.tracks()[1].clipDisplay, drift::Track::ClipDisplay::Waveform);
    QCOMPARE(loaded.tracks()[2].type, drift::TrackType::Video);
    QVERIFY(loaded.tracks()[2].hidden);
    QCOMPARE(loaded.tracks()[2].clips.size(), 1);
    QCOMPARE(loaded.tracks()[2].clips[0].id, QStringLiteral("clip-v2"));
    QCOMPARE(loaded.tracks()[3].type, drift::TrackType::Text);
}

void CoreTest::blendModeRoundTripsEveryMode()
{
    for (int i = 0; i <= int(drift::BlendMode::Luminosity); ++i) {
        const auto mode = drift::BlendMode(i);
        drift::Project project;
        project.tracks().clear();
        project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        drift::Clip clip;
        clip.id = QStringLiteral("clip-blend");
        clip.type = drift::ClipType::Text;
        clip.timelineDuration = drift::secondsToUs(1.0);
        clip.blendMode = mode;
        project.tracks()[0].clips.append(clip);

        const auto loadedParsed = drift::Project::fromJson(project.toJson());
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.tracks().at(0).clips.at(0).blendMode, mode);
    }

    QJsonObject json = [] {
        drift::Project project;
        project.tracks().clear();
        project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        drift::Clip clip;
        clip.id = QStringLiteral("clip-blend");
        clip.type = drift::ClipType::Text;
        clip.timelineDuration = drift::secondsToUs(1.0);
        clip.blendMode = drift::BlendMode::Multiply;
        project.tracks()[0].clips.append(clip);
        return project.toJson();
    }();
    QJsonArray tracks = json.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
    QJsonObject clipJson = clips.at(0).toObject();
    clipJson.insert(QStringLiteral("blendMode"), QStringLiteral("notAMode"));
    clips.replace(0, clipJson);
    track.insert(QStringLiteral("clips"), clips);
    tracks.replace(0, track);
    json.insert(QStringLiteral("tracks"), tracks);
    const auto loaded = drift::Project::fromJson(json);
    QVERIFY(!loaded.has_value());
}

void CoreTest::sketchSeedKeyframable()
{
    drift::TextShadingLayer stroke = drift::strokeLayer(4.0, Qt::white);
    QVERIFY(drift::shadingLayerKeyframeFields(stroke).contains(QStringLiteral("sketchSeed")));

    QVERIFY(drift::setShadingLayerScalar(stroke, QStringLiteral("sketchSeed"), 41.6));
    QCOMPARE(stroke.sketchSeed, 42);
    QVERIFY(drift::setShadingLayerScalar(stroke, QStringLiteral("sketchSeed"), -3.0));
    QCOMPARE(stroke.sketchSeed, 0);

    double seed = -1.0;
    QVERIFY(drift::shadingLayerScalar(stroke, QStringLiteral("sketchSeed"), &seed));
    QCOMPARE(seed, 0.0);
}

void CoreTest::shapeStyleSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-shape");
    clip.type = drift::ClipType::Shape;
    clip.name = QStringLiteral("Hexagon");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::imageClipDurationUs();
    clip.shapeStyle.kind = drift::ShapeKind::Hexagon;
    clip.shapeStyle.layers = drift::defaultShapeLayers(QColor(10, 20, 30, 200), QColor(40, 50, 60, 128), Qt::white, 6.0);
    drift::TextShadingLayer &fill = clip.shapeStyle.layers[0];
    fill.paint.kind = drift::TextPaintKind::Gradient;
    fill.paint.gradient.angle = 35.0;
    fill.paint.gradient.offsetSpeed = 0.25;
    drift::TextShadingLayer &stroke = clip.shapeStyle.layers[1];
    stroke.dash = drift::StrokeDash::DashDot;
    stroke.dashOffset = 1.5;
    stroke.strokeAlign = drift::StrokeAlign::Center;
    stroke.join = drift::StrokeJoin::Bevel;
    stroke.trimEnd = 0.6;
    stroke.sketchLength = 8.0;
    stroke.sketchDeviation = 2.0;
    stroke.sketchSeed = 7;
    stroke.sketchBoilFrames = 3;
    clip.shapeStyle.layers.append(drift::shadowLayer(Qt::black, 3.0, 5.0, 10.0, 0.5, QStringLiteral("shadow")));
    clip.shapeStyle.cornerRadius = 18.0;
    clip.shapeStyle.points = 9;
    clip.shapeStyle.innerRatio = 0.33;
    clip.shapeStyle.headSize = 0.55;
    clip.shapeStyle.thickness = 0.22;
    clip.shapeStyle.tailX = 0.7;
    clip.shapeStyle.tailSize = 0.15;
    clip.shapeStyle.keyframes[QStringLiteral("cornerRadius")].setKeyframe(0, 0.0);
    clip.shapeStyle.keyframes[QStringLiteral("cornerRadius")].setKeyframe(drift::kUsPerSecond, 40.0);
    clip.shapeStyle.keyframes[QStringLiteral("layer.stroke.width")].setKeyframe(0, 2.0);
    clip.shapeStyle.keyframes[QStringLiteral("layer.stroke.width")].setKeyframe(drift::kUsPerSecond, 12.0);
    clip.positionX.setKeyframe(0, 100.0);
    clip.positionY.setKeyframe(0, 200.0);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.type, drift::ClipType::Shape);
    const drift::ShapeStyle &style = loadedClip.shapeStyle;
    QCOMPARE(style.kind, drift::ShapeKind::Hexagon);
    QCOMPARE(style.layers.size(), 3);
    QCOMPARE(style.layers[0].id, QStringLiteral("fill"));
    QCOMPARE(style.layers[0].kind, drift::TextLayerKind::Fill);
    QCOMPARE(style.layers[0].paint.kind, drift::TextPaintKind::Gradient);
    QCOMPARE(style.layers[0].paint.gradient.stops.size(), 2);
    QCOMPARE(style.layers[0].paint.gradient.stops[0].color, QColor(10, 20, 30, 200));
    QCOMPARE(style.layers[0].paint.gradient.stops[1].color, QColor(40, 50, 60, 128));
    QCOMPARE(style.layers[0].paint.gradient.angle, 35.0);
    QCOMPARE(style.layers[0].paint.gradient.offsetSpeed, 0.25);
    QCOMPARE(style.layers[1].id, QStringLiteral("stroke"));
    QCOMPARE(style.layers[1].kind, drift::TextLayerKind::Stroke);
    QCOMPARE(style.layers[1].width, 6.0);
    QCOMPARE(style.layers[1].paint.color, QColor(255, 255, 255));
    QCOMPARE(style.layers[1].dash, drift::StrokeDash::DashDot);
    QCOMPARE(style.layers[1].dashOffset, 1.5);
    QCOMPARE(style.layers[1].strokeAlign, drift::StrokeAlign::Center);
    QCOMPARE(style.layers[1].join, drift::StrokeJoin::Bevel);
    QCOMPARE(style.layers[1].trimEnd, 0.6);
    QCOMPARE(style.layers[1].sketchLength, 8.0);
    QCOMPARE(style.layers[1].sketchDeviation, 2.0);
    QCOMPARE(style.layers[1].sketchSeed, 7);
    QCOMPARE(style.layers[1].sketchBoilFrames, 3);
    QCOMPARE(style.layers[0].sketchBoilFrames, 0);
    QCOMPARE(style.layers[2].kind, drift::TextLayerKind::Shadow);
    QCOMPARE(style.layers[2].offsetY, 5.0);
    QCOMPARE(style.cornerRadius, 18.0);
    QCOMPARE(style.points, 9);
    QCOMPARE(style.innerRatio, 0.33);
    QCOMPARE(style.headSize, 0.55);
    QCOMPARE(style.thickness, 0.22);
    QCOMPARE(style.tailX, 0.7);
    QCOMPARE(style.tailSize, 0.15);
    QCOMPARE(style.keyframes.size(), 2);
    QVERIFY(style.isAnimated());
    const drift::ShapeStyle mid = style.resolvedAt(drift::kUsPerSecond / 2);
    QVERIFY(mid.cornerRadius > 10.0 && mid.cornerRadius < 30.0);
    QVERIFY(mid.layers[1].width > 4.0 && mid.layers[1].width < 10.0);
    QCOMPARE(loadedClip.positionX.evaluateAt(0), 100.0);
    QCOMPARE(loadedClip.positionY.evaluateAt(0), 200.0);
    QCOMPARE(json.value(QStringLiteral("version")).toInt(),
             drift::Project::kCurrentVersion);
}

void CoreTest::sourceLabAnnotationsRoundTrip()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-lab");
    asset.name = QStringLiteral("lab.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.durationUs = drift::secondsToUs(30);
    asset.rating = 1;
    asset.ranges.append({QStringLiteral("r1"), drift::secondsToUs(1), drift::secondsToUs(4), 1,
                         QStringLiteral("Intro"), QStringLiteral("good take")});
    asset.ranges.append({QStringLiteral("r2"), drift::secondsToUs(5), drift::secondsToUs(9), -1, {}, {}});
    asset.markers.append({QStringLiteral("m1"), drift::secondsToUs(2), QStringLiteral("Cue"), QStringLiteral("note")});
    project.addAsset(asset);
    project.setTeleprompterScript(QStringLiteral("Hello\nworld"));

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    QCOMPARE(drift::Project::kCurrentVersion, 57);

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.teleprompterScript(), QStringLiteral("Hello\nworld"));
    const drift::MediaAsset *back = loaded.asset(QStringLiteral("asset-lab"));
    QVERIFY(back);
    QCOMPARE(back->rating, 1);
    QCOMPARE(back->ranges.size(), 2);
    QCOMPARE(back->ranges[0].id, QStringLiteral("r1"));
    QCOMPARE(back->ranges[0].inUs, drift::secondsToUs(1));
    QCOMPARE(back->ranges[0].outUs, drift::secondsToUs(4));
    QCOMPARE(back->ranges[0].rating, 1);
    QCOMPARE(back->ranges[0].name, QStringLiteral("Intro"));
    QCOMPARE(back->ranges[0].note, QStringLiteral("good take"));
    QCOMPARE(back->ranges[1].rating, -1);
    QCOMPARE(back->markers.size(), 1);
    QCOMPARE(back->markers[0].id, QStringLiteral("m1"));
    QCOMPARE(back->markers[0].timeUs, drift::secondsToUs(2));
    QCOMPARE(back->markers[0].name, QStringLiteral("Cue"));
    QCOMPARE(back->markers[0].note, QStringLiteral("note"));
}

void CoreTest::maskFramePatchesRoundTripAndLookUpByMediaTime()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-cutout");
    clip.type = drift::ClipType::Adjustment;
    clip.adjustmentKind = drift::AdjustmentKind::Mask;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.mask = drift::fullFrameMediaMask(QStringLiteral("/tmp/cutout.mkv"));
    clip.mask.mediaPatches.insert(drift::secondsToUs(1), QStringLiteral("/tmp/fix-a.png"));
    clip.mask.mediaPatches.insert(drift::secondsToUs(2), QStringLiteral("/tmp/fix-b.png"));
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const QJsonArray patches = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                   .value(QStringLiteral("clips")).toArray().at(0).toObject()
                                   .value(QStringLiteral("mask")).toObject().value(QStringLiteral("patches")).toArray();
    QCOMPARE(patches.size(), 2);

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Mask &mask = loaded.tracks().at(0).clips.at(0).mask;
    QCOMPARE(mask.mediaPatches.size(), 2);
    QCOMPARE(mask.mediaPatches.value(drift::secondsToUs(1)), QStringLiteral("/tmp/fix-a.png"));
    QCOMPARE(mask.mediaPatches.value(drift::secondsToUs(2)), QStringLiteral("/tmp/fix-b.png"));
    QCOMPARE(mask.mediaPath, QStringLiteral("/tmp/cutout.mkv"));

    const drift::TimeUs frame = drift::frameDurationUs(30);
    const drift::TimeUs t = drift::secondsToUs(1);
    QCOMPARE(mask.patchAt(t, frame / 2), QStringLiteral("/tmp/fix-a.png"));
    QCOMPARE(mask.patchAt(t + frame / 2 - 1, frame / 2), QStringLiteral("/tmp/fix-a.png"));
    QCOMPARE(mask.patchAt(t - frame / 2, frame / 2), QStringLiteral("/tmp/fix-a.png"));
    QVERIFY(mask.patchAt(t + frame, frame / 2).isEmpty());
    QVERIFY(mask.patchAt(t - frame, frame / 2).isEmpty());
    QCOMPARE(mask.patchAt(drift::secondsToUs(2) + 1, frame / 2), QStringLiteral("/tmp/fix-b.png"));
    QCOMPARE(mask.patchKeyAt(drift::secondsToUs(3), frame / 2), drift::TimeUs(-1));
    QVERIFY(drift::Mask{}.patchAt(0, frame).isEmpty());
}

void CoreTest::maskFaceSlotRoundTrip()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip generated;
    generated.id = QStringLiteral("mask-face");
    generated.type = drift::ClipType::Adjustment;
    generated.adjustmentKind = drift::AdjustmentKind::Mask;
    generated.timelineDuration = drift::secondsToUs(4.0);
    generated.mask.shape = drift::MaskShape::Ellipse;
    generated.mask.faceSlot = 1;

    drift::Clip drawn;
    drawn.id = QStringLiteral("mask-drawn");
    drawn.type = drift::ClipType::Adjustment;
    drawn.adjustmentKind = drift::AdjustmentKind::Mask;
    drawn.timelineDuration = drift::secondsToUs(4.0);
    drawn.mask.shape = drift::MaskShape::Ellipse;

    project.tracks()[0].clips.append(generated);
    project.tracks()[0].clips.append(drawn);

    const QJsonObject json = project.toJson();
    const QJsonArray clips = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                 .value(QStringLiteral("clips")).toArray();
    QCOMPARE(clips.at(0).toObject().value(QStringLiteral("mask")).toObject()
                 .value(QStringLiteral("faceSlot")).toInt(-1), 1);
    // Written only when set, so a hand-drawn mask carries no marker at all rather than a -1 that
    // every older project would then be missing.
    QVERIFY(!clips.at(1).toObject().value(QStringLiteral("mask")).toObject()
                 .contains(QStringLiteral("faceSlot")));

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks().at(0).clips.at(0).mask.faceSlot, 1);
    // A mask with no marker loads as "not generated", which is what keeps regeneration from
    // deleting it.
    QCOMPARE(loaded.tracks().at(0).clips.at(1).mask.faceSlot, -1);
}

void CoreTest::projectWithoutMaskPatchesLoadsEmpty()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-plain");
    clip.type = drift::ClipType::Adjustment;
    clip.adjustmentKind = drift::AdjustmentKind::Mask;
    clip.mask = drift::fullFrameMediaMask(QStringLiteral("/tmp/cutout.mkv"));
    project.tracks()[0].clips.append(clip);

    QJsonObject json = project.toJson();
    const QJsonObject maskJson = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                     .value(QStringLiteral("clips")).toArray().at(0).toObject()
                                     .value(QStringLiteral("mask")).toObject();
    QVERIFY(!maskJson.contains(QStringLiteral("patches")));

    json[QStringLiteral("version")] = 18;
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QVERIFY(loaded.tracks().at(0).clips.at(0).mask.mediaPatches.isEmpty());
    QVERIFY(loaded.tracks().at(0).clips.at(0).mask.isMedia());
}

void CoreTest::maskingTrackingFieldsRoundTrip()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-m");
    asset.name = QStringLiteral("matte.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.maskRole = QStringLiteral("alpha");
    project.addAsset(asset);

    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-mask");
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.mask.shape = drift::MaskShape::Media;
    clip.mask.mediaPath = QStringLiteral("/tmp/m.png");
    clip.mask.mediaTimeBase = drift::MaskMediaTimeBase::Adjustment;

    drift::MotionTracker tracker;
    tracker.id = QStringLiteral("t1");
    tracker.name = QStringLiteral("Hat");
    tracker.kind = drift::MotionTracker::Kind::Planar;
    tracker.solve = drift::MotionTracker::Solve::Perspective;
    tracker.referenceUs = drift::secondsToUs(1);
    tracker.minConfidence = 0.6;
    drift::TrackPoint point;
    point.samples.insert(drift::secondsToUs(1), drift::TrackSample{QPointF(0.2, 0.3), 0.9f, false});
    point.samples.insert(drift::secondsToUs(2), drift::TrackSample{QPointF(0.25, 0.35), 0.4f, true});
    tracker.points.append(point);
    tracker.planarRegion = {QPointF(0.1, 0.1), QPointF(0.9, 0.1), QPointF(0.9, 0.9), QPointF(0.1, 0.9)};
    tracker.homographies.insert(drift::secondsToUs(2), std::array<double, 9>{1, 0, 0.1, 0, 1, 0.2, 0, 0, 1});
    tracker.targets.append(drift::TrackerTarget{QStringLiteral("adj-1"), drift::TrackerTarget::Mode::FollowClip, false, false, {}, 0, drift::TrackerTarget::Via::Clip, 1.0, {}});
    clip.motionTrackers.append(tracker);
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    const drift::MediaAsset *backAsset = loaded.asset(QStringLiteral("asset-m"));
    QVERIFY(backAsset);
    QCOMPARE(backAsset->maskRole, QStringLiteral("alpha"));

    const drift::Clip &backClip = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(backClip.mask.shape, drift::MaskShape::Media);
    QCOMPARE(backClip.mask.mediaPath, QStringLiteral("/tmp/m.png"));
    QCOMPARE(backClip.mask.mediaTimeBase, drift::MaskMediaTimeBase::Adjustment);

    QCOMPARE(backClip.motionTrackers.size(), 1);
    const drift::MotionTracker &backTracker = backClip.motionTrackers.at(0);
    QCOMPARE(backTracker.id, QStringLiteral("t1"));
    QCOMPARE(backTracker.name, QStringLiteral("Hat"));
    QCOMPARE(backTracker.kind, drift::MotionTracker::Kind::Planar);
    QCOMPARE(backTracker.solve, drift::MotionTracker::Solve::Perspective);
    QCOMPARE(backTracker.referenceUs, drift::secondsToUs(1));
    QCOMPARE(backTracker.minConfidence, 0.6);

    QCOMPARE(backTracker.points.size(), 1);
    const drift::TrackPoint &backPoint = backTracker.points.at(0);
    QCOMPARE(backPoint.samples.size(), 2);
    const drift::TrackSample first = backPoint.samples.value(drift::secondsToUs(1));
    QCOMPARE(first.pos, QPointF(0.2, 0.3));
    QVERIFY(!first.userKey);
    const drift::TrackSample second = backPoint.samples.value(drift::secondsToUs(2));
    QCOMPARE(second.pos, QPointF(0.25, 0.35));
    QVERIFY(qFuzzyCompare(second.confidence, 0.4f));
    QVERIFY(second.userKey);

    QCOMPARE(backTracker.planarRegion.size(), 4);
    QCOMPARE(backTracker.planarRegion.at(2), QPointF(0.9, 0.9));

    QCOMPARE(backTracker.homographies.size(), 1);
    const std::array<double, 9> matrix = backTracker.homographies.value(drift::secondsToUs(2));
    QCOMPARE(matrix[2], 0.1);
    QCOMPARE(matrix[5], 0.2);
    QCOMPARE(matrix[8], 1.0);

    QCOMPARE(backTracker.targets.size(), 1);
    QCOMPARE(backTracker.targets.at(0).clipId, QStringLiteral("adj-1"));
    QCOMPARE(backTracker.targets.at(0).mode, drift::TrackerTarget::Mode::FollowClip);
}

void CoreTest::motionTrackerJsonUnchanged()
{
    drift::MotionTracker tracker;
    tracker.id = QStringLiteral("t1");
    tracker.name = QStringLiteral("T");
    tracker.kind = drift::MotionTracker::Kind::Planar;
    tracker.solve = drift::MotionTracker::Solve::Perspective;
    tracker.referenceUs = 1000;
    tracker.minConfidence = 0.5;
    drift::TrackPoint point;
    point.patternSize = QSizeF(0.1, 0.2);
    point.searchSize = QSizeF(0.3, 0.4);
    point.samples.insert(0, drift::TrackSample{QPointF(0.5, 0.25), 0.5f, false});
    point.samples.insert(1000, drift::TrackSample{QPointF(0.75, 0.5), 1.0f, true});
    tracker.points.append(point);
    tracker.planarRegion = {QPointF(0, 0), QPointF(1, 0)};
    tracker.homographies.insert(1000, std::array<double, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1});
    drift::TrackerTarget target;
    target.clipId = QStringLiteral("c");
    target.mode = drift::TrackerTarget::Mode::Stabilize;
    target.centerOnTrack = true;
    target.hasRest = true;
    target.restRect = QRectF(0.1, 0.2, 0.3, 0.4);
    target.restRotation = 15;
    target.via = drift::TrackerTarget::Via::Camera;
    target.zoom = 2.0;
    target.restCamera = {1, 2, 3};
    tracker.targets.append(target);
    tracker.targets.append(drift::TrackerTarget{QStringLiteral("m"), drift::TrackerTarget::Mode::Mask, false, false, {}, 0, drift::TrackerTarget::Via::Clip, 1.0, {}});

    QCOMPARE(QJsonDocument(drift::toJson(tracker)).toJson(QJsonDocument::Compact),
             QByteArray(R"({"homographies":[[1000,1,0,0,0,1,0,0,0,1]],"id":"t1","kind":"planar","minConfidence":0.5,)"
                        R"("name":"T","points":[{"pattern":[0.1,0.2],"samples":[[0,0.5,0.25,0.5,0],[1000,0.75,0.5,1,1]],)"
                        R"("search":[0.3,0.4]}],"referenceUs":1000,"region":[[0,0],[1,0]],"solve":"perspective",)"
                        R"("targets":[{"anchor":"center","clipId":"c","mode":"stabilize","rest":[0.1,0.2,0.3,0.4,15],)"
                        R"("restCamera":[1,2,3],"via":"camera","zoom":2},{"anchor":"offset","clipId":"m","mode":"mask"}]})"));
    const drift::MotionTracker back = drift::motionTrackerFromJson(drift::toJson(tracker)).value();
    QCOMPARE(drift::toJson(back), drift::toJson(tracker));
    QCOMPARE(back.targets.at(0).via, drift::TrackerTarget::Via::Camera);
    QCOMPARE(back.points.at(0).samples.value(1000).userKey, true);
    QCOMPARE(drift::trackerTargetModeFromString(QStringLiteral("nonsense")), drift::TrackerTarget::Mode::Mask);
    QCOMPARE(drift::motionTrackerSolveToString(drift::MotionTracker::Solve::TranslateRotateScale),
             QStringLiteral("translateRotateScale"));
}

void CoreTest::assetWithoutSourceLabKeysLoadsEmpty()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-plain");
    asset.kind = drift::MediaKind::Video;
    project.addAsset(asset);

    QJsonObject json = project.toJson();
    const QJsonObject assetJson = json.value(QStringLiteral("assets")).toArray().at(0).toObject();
    QVERIFY(!assetJson.contains(QStringLiteral("ranges")));
    QVERIFY(!assetJson.contains(QStringLiteral("markers")));
    QVERIFY(!assetJson.contains(QStringLiteral("rating")));

    json[QStringLiteral("version")] = 16;
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::MediaAsset *back = loaded.asset(QStringLiteral("asset-plain"));
    QVERIFY(back);
    QVERIFY(back->ranges.isEmpty());
    QVERIFY(back->markers.isEmpty());
    QCOMPARE(back->rating, 0);
}

void CoreTest::sourceLabRebaseMath()
{
    using drift::secondsToUs;
    const drift::TimeUs trimIn = secondsToUs(2);
    const drift::TimeUs newDuration = secondsToUs(4);
    // 2x speed: source 2..10 s becomes 0..4 s.
    QCOMPARE(drift::rebaseSourceTime(secondsToUs(6), trimIn, 2.0, newDuration), secondsToUs(2));
    QCOMPARE(drift::rebaseSourceTime(secondsToUs(1), trimIn, 2.0, newDuration), 0);
    QCOMPARE(drift::rebaseSourceTime(secondsToUs(30), trimIn, 2.0, newDuration), newDuration);
    // Half speed stretches.
    QCOMPARE(drift::rebaseSourceTime(secondsToUs(3), trimIn, 0.5, secondsToUs(100)), secondsToUs(2));

    const QList<drift::SourceRange> ranges{
        {QStringLiteral("in"), secondsToUs(4), secondsToUs(6), 1, QStringLiteral("a"), {}},
        {QStringLiteral("before"), 0, secondsToUs(1), 0, {}, {}},
        {QStringLiteral("after"), secondsToUs(11), secondsToUs(12), 0, {}, {}},
        {QStringLiteral("straddle"), secondsToUs(1), secondsToUs(4), 0, {}, {}}};
    const QList<drift::SourceRange> kept = drift::rebaseRanges(ranges, trimIn, 2.0, newDuration);
    QCOMPARE(kept.size(), 2);
    QCOMPARE(kept[0].id, QStringLiteral("in"));
    QCOMPARE(kept[0].inUs, secondsToUs(1));
    QCOMPARE(kept[0].outUs, secondsToUs(2));
    QCOMPARE(kept[0].rating, 1);
    QCOMPARE(kept[1].id, QStringLiteral("straddle"));
    QCOMPARE(kept[1].inUs, 0);
    QCOMPARE(kept[1].outUs, secondsToUs(1));

    const QList<drift::SourceMarker> markers{{QStringLiteral("m1"), secondsToUs(4), {}, {}},
                                             {QStringLiteral("m2"), secondsToUs(1), {}, {}},
                                             {QStringLiteral("m3"), secondsToUs(11), {}, {}}};
    const QList<drift::SourceMarker> keptMarkers = drift::rebaseMarkers(markers, trimIn, 2.0, newDuration);
    QCOMPARE(keptMarkers.size(), 1);
    QCOMPARE(keptMarkers[0].id, QStringLiteral("m1"));
    QCOMPARE(keptMarkers[0].timeUs, secondsToUs(1));
}

// A project saved before format 8 carries the flat fill/stroke keys — possibly only the original
// four — and must load as the equivalent layer stack: a fill under an inside stroke, both with
// the stable ids the catalog uses.
void CoreTest::legacyShapeStyleLoadsWithDefaults()
{
    const auto load = [](const QJsonObject &shapeStyle) {
        const QJsonObject json{
            {QStringLiteral("version"), 7},
            {QStringLiteral("tracks"),
             QJsonArray{QJsonObject{
                 {QStringLiteral("type"), QStringLiteral("shape")},
                 {QStringLiteral("clips"),
                  QJsonArray{QJsonObject{
                      {QStringLiteral("id"), QStringLiteral("legacy-shape")},
                      {QStringLiteral("type"), QStringLiteral("shape")},
                      {QStringLiteral("timelineDurationUs"), qint64(drift::imageClipDurationUs())},
                      {QStringLiteral("shapeStyle"), shapeStyle}}}}}}}};
        const auto loaded = drift::Project::fromJson(json);
        if (!loaded)
            qWarning() << loaded.error();
        return loaded.value_or(drift::Project{}).tracks()[0].clips[0].shapeStyle;
    };

    const drift::ShapeStyle minimal = load({{QStringLiteral("kind"), QStringLiteral("pentagon")},
                                           {QStringLiteral("fill"), QStringLiteral("#ffa060ff")},
                                           {QStringLiteral("stroke"), QStringLiteral("#ffffffff")},
                                           {QStringLiteral("strokeWidth"), 4.0}});
    const drift::ShapeStyle defaults;
    QCOMPARE(minimal.kind, drift::ShapeKind::Pentagon);
    QCOMPARE(minimal.layers.size(), 2);
    QCOMPARE(minimal.layers[0].id, QStringLiteral("fill"));
    QCOMPARE(minimal.layers[0].kind, drift::TextLayerKind::Fill);
    QVERIFY(minimal.layers[0].enabled);
    QCOMPARE(minimal.layers[0].paint.kind, drift::TextPaintKind::Solid);
    QCOMPARE(minimal.layers[0].paint.color, QColor(160, 96, 255));
    QCOMPARE(minimal.primaryColor(), QColor(160, 96, 255));
    QCOMPARE(minimal.layers[1].id, QStringLiteral("stroke"));
    QCOMPARE(minimal.layers[1].kind, drift::TextLayerKind::Stroke);
    QVERIFY(minimal.layers[1].enabled);
    QCOMPARE(minimal.layers[1].width, 4.0);
    QCOMPARE(minimal.layers[1].paint.color, QColor(Qt::white));
    QCOMPARE(minimal.layers[1].strokeAlign, drift::StrokeAlign::Inside);
    QCOMPARE(minimal.layers[1].dash, drift::StrokeDash::Solid);
    QCOMPARE(minimal.cornerRadius, defaults.cornerRadius);
    QCOMPARE(minimal.points, defaults.points);
    QCOMPARE(minimal.innerRatio, defaults.innerRatio);
    QVERIFY(minimal.keyframes.isEmpty());

    const drift::ShapeStyle gradient = load({{QStringLiteral("kind"), QStringLiteral("star")},
                                            {QStringLiteral("fillKind"), QStringLiteral("linear")},
                                            {QStringLiteral("fill"), QStringLiteral("#ff102030")},
                                            {QStringLiteral("fillSecondary"), QStringLiteral("#ff405060")},
                                            {QStringLiteral("gradientAngle"), 35.0},
                                            {QStringLiteral("strokeStyle"), QStringLiteral("dashdot")},
                                            {QStringLiteral("strokeWidth"), 6.0},
                                            {QStringLiteral("points"), 7}});
    QCOMPARE(gradient.layers[0].paint.kind, drift::TextPaintKind::Gradient);
    QCOMPARE(gradient.layers[0].paint.gradient.kind, drift::TextGradientKind::Linear);
    QCOMPARE(gradient.layers[0].paint.gradient.angle, 35.0);
    QCOMPARE(gradient.layers[0].paint.gradient.stops.size(), 2);
    QCOMPARE(gradient.layers[0].paint.gradient.stops[0].color, QColor(16, 32, 48));
    QCOMPARE(gradient.layers[0].paint.gradient.stops[1].color, QColor(64, 80, 96));
    QCOMPARE(gradient.layers[1].dash, drift::StrokeDash::DashDot);
    QCOMPARE(gradient.layers[1].width, 6.0);
    QCOMPARE(gradient.points, 7);

    const drift::ShapeStyle hollow = load({{QStringLiteral("kind"), QStringLiteral("ellipse")},
                                          {QStringLiteral("fillKind"), QStringLiteral("none")},
                                          {QStringLiteral("fill"), QStringLiteral("#ff00ff00")},
                                          {QStringLiteral("strokeStyle"), QStringLiteral("none")}});
    QVERIFY(!hollow.layers[0].enabled);
    QCOMPARE(hollow.layers[0].paint.color, QColor(0, 255, 0));
    QVERIFY(!hollow.layers[1].enabled);
}

// Slices S1-S4 take the pre-v48 shapes to the current one, and leave the current one alone.
void CoreTest::vectorSourceSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-vector");
    clip.type = drift::ClipType::Vector;
    clip.name = QStringLiteral("Loader");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.speed = 2.0;
    clip.reverse = true;
    clip.vector.kind = drift::VectorKind::Lottie;
    clip.vector.source = QStringLiteral("{\"v\":\"5.7.4\",\"fr\":30,\"ip\":0,\"op\":60,\"w\":200,\"h\":100,\"layers\":[]}");
    clip.vector.hash = drift::vectorSourceHash(clip.vector.source.toUtf8());
    clip.vector.width = 200;
    clip.vector.height = 100;
    clip.vector.fps = 30.0;
    clip.vector.durationUs = drift::secondsToUs(2.0);
    clip.vector.title = QStringLiteral("Spinner");
    clip.vector.fit = drift::VectorFit::Cover;
    clip.vector.loop = drift::VectorLoop::PingPong;
    clip.vector.startOffsetUs = drift::secondsToUs(0.25);
    clip.vector.slotValues.insert(QStringLiteral("accent"), drift::VectorSlotValue::fromColor(QColor(10, 20, 30, 200)));
    clip.vector.slotValues.insert(QStringLiteral("speed"), drift::VectorSlotValue::fromScalar(1.5));
    clip.vector.slotValues.insert(QStringLiteral("anchor"), drift::VectorSlotValue::fromVec2(QPointF(12.5, -3.0)));
    clip.vector.slotValues.insert(QStringLiteral("label"), drift::VectorSlotValue::fromText(QStringLiteral("Hi \u00e9")));
    clip.vector.slotValues.insert(QStringLiteral("logo"), drift::VectorSlotValue::fromImage(QStringLiteral("/tmp/logo.png")));
    project.tracks()[0].clips.append(clip);

    // Non-vector clips must not grow a document key.
    drift::Clip shape;
    shape.id = QStringLiteral("clip-shape");
    shape.type = drift::ClipType::Shape;
    project.tracks()[0].clips.append(shape);

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const QJsonArray clips = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                 .value(QStringLiteral("clips")).toArray();
    QVERIFY(clips.at(0).toObject().contains(QStringLiteral("vector")));
    QVERIFY(!clips.at(1).toObject().contains(QStringLiteral("vector")));

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks()[0].clips[0];
    QCOMPARE(c.type, drift::ClipType::Vector);
    QCOMPARE(c.speed, 2.0);
    QCOMPARE(c.reverse, true);
    QCOMPARE(c.vector.kind, drift::VectorKind::Lottie);
    QCOMPARE(c.vector.source, clip.vector.source);
    QVERIFY(c.vector.isInline());
    QCOMPARE(c.vector.hash, clip.vector.hash);
    QCOMPARE(c.vector.hash.size(), 64);
    QCOMPARE(c.vector.width, 200);
    QCOMPARE(c.vector.height, 100);
    QCOMPARE(c.vector.fps, 30.0);
    QCOMPARE(c.vector.durationUs, drift::secondsToUs(2.0));
    QCOMPARE(c.vector.title, QStringLiteral("Spinner"));
    QCOMPARE(c.vector.fit, drift::VectorFit::Cover);
    QCOMPARE(c.vector.loop, drift::VectorLoop::PingPong);
    QCOMPARE(c.vector.startOffsetUs, drift::secondsToUs(0.25));
    QCOMPARE(c.vector.slotValues.size(), 5);
    QCOMPARE(c.vector.slotValues.value(QStringLiteral("accent")), drift::VectorSlotValue::fromColor(QColor(10, 20, 30, 200)));
    QCOMPARE(c.vector.slotValues.value(QStringLiteral("speed")), drift::VectorSlotValue::fromScalar(1.5));
    QCOMPARE(c.vector.slotValues.value(QStringLiteral("anchor")), drift::VectorSlotValue::fromVec2(QPointF(12.5, -3.0)));
    QCOMPARE(c.vector.slotValues.value(QStringLiteral("label")), drift::VectorSlotValue::fromText(QStringLiteral("Hi \u00e9")));
    QCOMPARE(c.vector.slotValues.value(QStringLiteral("logo")), drift::VectorSlotValue::fromImage(QStringLiteral("/tmp/logo.png")));
    QVERIFY(c.vector.slotValues.value(QStringLiteral("speed")) != drift::VectorSlotValue::fromScalar(2.0));
    QVERIFY(c.vector.slotValues.value(QStringLiteral("speed")) != drift::VectorSlotValue::fromText(QStringLiteral("1.5")));

    // A file-backed source round-trips too and reads as not inline.
    drift::VectorSource file;
    file.kind = drift::VectorKind::Svg;
    file.path = QStringLiteral("/media/icon.svg");
    const drift::VectorSource fileLoaded = drift::VectorSource::fromJson(file.toJson()).value();
    QCOMPARE(fileLoaded.kind, drift::VectorKind::Svg);
    QCOMPARE(fileLoaded.path, file.path);
    QVERIFY(!fileLoaded.isInline());
    QVERIFY(!fileLoaded.isEmpty());
    QVERIFY(drift::VectorSource().isEmpty());
    QCOMPARE(drift::VectorSource::fromJson(QJsonObject()).value().loop, drift::VectorLoop::Hold);

    QCOMPARE(drift::clipTypeFromString(QStringLiteral("vector")), drift::ClipType::Vector);
    QCOMPARE(drift::clipTypeToString(drift::ClipType::Vector), QStringLiteral("vector"));
    QCOMPARE(drift::mediaKindFromString(QStringLiteral("vector")), drift::MediaKind::Vector);
    QCOMPARE(drift::mediaKindToString(drift::MediaKind::Vector), QStringLiteral("vector"));
}

void CoreTest::dotLottieUnpacks()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QByteArray anim = "{\"v\":\"5.7.4\",\"fr\":30,\"ip\":0,\"op\":30,\"w\":10,\"h\":10,\"layers\":[]}";
    const QString bundle = dir.filePath("spinner.lottie");
    QVERIFY(writeStoredZip(bundle, {
        {QStringLiteral("manifest.json"), "{\"animations\":[{\"id\":\"b\"},{\"id\":\"a\"}]}"},
        {QStringLiteral("animations/a.json"), anim},
        {QStringLiteral("animations/b.json"), anim},
        {QStringLiteral("images/img_0.png"), QByteArray("png-bytes")},
    }));
    QVERIFY(drift::isDotLottiePath(bundle));
    QVERIFY(!drift::isDotLottiePath(dir.filePath("x.json")));

    const auto unpacked = drift::unpackDotLottie(bundle, dir.filePath("unpacked"));
    QVERIFY2(unpacked.has_value(), unpacked ? "" : qPrintable(unpacked.error()));
    const QStringList out = *unpacked;
    QCOMPARE(out.size(), 2);
    // Manifest order, named after the bundle plus the animation id.
    QCOMPARE(QFileInfo(out[0]).fileName(), QStringLiteral("spinner-b.json"));
    QCOMPARE(QFileInfo(out[1]).fileName(), QStringLiteral("spinner-a.json"));
    QFile extracted(out[0]);
    QVERIFY(extracted.open(QIODevice::ReadOnly));
    QCOMPARE(extracted.readAll(), anim);
    QVERIFY(QFile::exists(QFileInfo(out[0]).dir().filePath(QStringLiteral("images/img_0.png"))));
    // Idempotent: the same bundle maps to the same files.
    QCOMPARE(drift::unpackDotLottie(bundle, dir.filePath("unpacked")).value_or(QStringList()), out);

    // One animation keeps the bundle's own name; a broken bundle fails with a message.
    const QString single = dir.filePath("hello.lottie");
    QVERIFY(writeStoredZip(single, {{QStringLiteral("animations/anim.json"), anim}}));
    const QStringList one = drift::unpackDotLottie(single, dir.filePath("unpacked")).value_or(QStringList());
    QCOMPARE(one.size(), 1);
    QCOMPARE(QFileInfo(one[0]).fileName(), QStringLiteral("hello.json"));
    QFile junk(dir.filePath("junk.lottie"));
    QVERIFY(junk.open(QIODevice::WriteOnly));
    junk.write("not a zip");
    junk.close();
    const auto brokenUnpack = drift::unpackDotLottie(junk.fileName(), dir.filePath("unpacked"));
    QVERIFY(!brokenUnpack.has_value());
    QVERIFY(!brokenUnpack.error().isEmpty());
}

void CoreTest::vectorClipIsSyntheticOnGraphicTracks()
{
    QCOMPARE(drift::trackTypeForClipType(drift::ClipType::Vector), drift::TrackType::Shape);

    drift::Project project;
    drift::Clip clip;
    clip.type = drift::ClipType::Vector;
    clip.timelineDuration = drift::secondsToUs(12.0);
    clip.srcOut = drift::secondsToUs(12.0);
    // No media behind it: the source range is a convention, like an image's.
    QCOMPARE(drift::sourceDurationForClip(project, clip), drift::imageClipDurationUs());

    // Speed and reverse are the ordinary clip remap; the vector renderer folds what comes out.
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(4.0);
    clip.speed = 2.0;
    QCOMPARE(clip.timelineToSourceUs(drift::secondsToUs(1.5)), drift::secondsToUs(1.0));
    clip.reverse = true;
    QCOMPARE(clip.timelineToSourceUs(drift::secondsToUs(1.5)), drift::secondsToUs(3.0));
}

void CoreTest::proceduralSourceSerializationAndSplit()
{
    drift::Track shapeTrack{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(shapeTrack.allowsClipType(drift::ClipType::Procedural));
    QVERIFY(!(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}).allowsClipType(drift::ClipType::Procedural));
    QCOMPARE(drift::clipTypeFromString(drift::clipTypeToString(drift::ClipType::Procedural)),
             drift::ClipType::Procedural);

    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-proc");
    clip.type = drift::ClipType::Procedural;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    clip.procedural.packageId = QStringLiteral("missing.pkg");
    clip.procedural.seed = 42;
    clip.procedural.parameters.insert(QStringLiteral("count"), 12);
    clip.procedural.parameters.insert(QStringLiteral("tint"), QStringLiteral("#ff8800"));
    clip.procedural.paramKeyframes[QStringLiteral("speed")].setKeyframe(0, 0.0);
    clip.procedural.paramKeyframes[QStringLiteral("speed")].setKeyframe(drift::secondsToUs(4.0), 4.0);
    project.tracks()[0].clips.append(clip);
    drift::Clip shape;
    shape.id = QStringLiteral("clip-shape");
    shape.type = drift::ClipType::Shape;
    project.tracks()[0].clips.append(shape);

    const QJsonObject json = project.toJson();
    const QJsonArray clips = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                 .value(QStringLiteral("clips")).toArray();
    QVERIFY(clips.at(0).toObject().contains(QStringLiteral("procedural")));
    QVERIFY(!clips.at(1).toObject().contains(QStringLiteral("procedural")));

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks()[0].clips[0];
    QCOMPARE(c.type, drift::ClipType::Procedural);
    QCOMPARE(c.procedural.packageId, QStringLiteral("missing.pkg"));
    QCOMPARE(c.procedural.seed, 42);
    QCOMPARE(c.procedural.parameters.value(QStringLiteral("count")).toInt(), 12);
    QCOMPARE(c.procedural.parameters.value(QStringLiteral("tint")).toString(), QStringLiteral("#ff8800"));
    const auto &track = c.procedural.paramKeyframes.value(QStringLiteral("speed"));
    QCOMPARE(track.keyframes().size(), 2);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(2.0)), 2.0);

    drift::Clip head = clip;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(2.0)));
    QCOMPARE(tail.procedural.packageId, QStringLiteral("missing.pkg"));
    QCOMPARE(head.procedural.paramKeyframes.value(QStringLiteral("speed")).evaluateAt(drift::secondsToUs(2.0)), 2.0);
    const auto &tailTrack = tail.procedural.paramKeyframes.value(QStringLiteral("speed"));
    QCOMPARE(tailTrack.evaluateAt(0), 2.0);
    QCOMPARE(tailTrack.evaluateAt(drift::secondsToUs(2.0)), 4.0);
}

void CoreTest::proceduralAndPdfJsonUnchanged()
{
    const auto compact = [](const QJsonObject &object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); };

    drift::ProceduralSource procedural;
    procedural.packageId = QStringLiteral("p");
    procedural.seed = 7;
    procedural.parameters.insert(QStringLiteral("a"), 1);
    procedural.parameters.insert(QStringLiteral("b"), QStringLiteral("x"));
    procedural.paramKeyframes[QStringLiteral("a")].setKeyframe(0, 1.0);
    procedural.paramKeyframes[QStringLiteral("empty")];
    QCOMPARE(compact(procedural.toJson()),
             QByteArray(R"({"packageId":"p","paramKeyframes":{"a":{"keyframes":[{"timeUs":0,"value":1}]}},)"
                        R"("parameters":{"a":1,"b":"x"},"seed":7})"));
    const drift::ProceduralSource procBack = drift::ProceduralSource::fromJson(procedural.toJson()).value();
    QCOMPARE(procBack.packageId, QStringLiteral("p"));
    QCOMPARE(procBack.seed, 7);
    QCOMPARE(procBack.parameters.value(QStringLiteral("b")).toString(), QStringLiteral("x"));
    QCOMPARE(procBack.paramKeyframes.size(), 1);

    drift::PdfSource pdf;
    pdf.path = QStringLiteral("/a.pdf");
    pdf.pageCount = 2;
    pdf.pageSizes = {QSizeF(612, 792), QSizeF(595.5, 842)};
    pdf.layout = drift::PdfLayout::Grid;
    pdf.gridColumns = 3;
    pdf.gap = 8.0;
    pdf.scrollX = 0.5;
    pdf.zoom = 1.25;
    pdf.keyframes[QStringLiteral("zoom")].setKeyframe(0, 1.0);
    pdf.keyframes[QStringLiteral("zoom")].setKeyframe(1000000, 2.0);
    QCOMPARE(compact(pdf.toJson()),
             QByteArray(R"({"firstPage":1,"gap":8,"gridColumns":3,"keyframes":{"zoom":{"keyframes":)"
                        R"([{"timeUs":0,"value":1},{"timeUs":1000000,"value":2}]}},"lastPage":0,"layout":"grid",)"
                        R"("pageCount":2,"pageSizes":[[612,792],[595.5,842]],"path":"/a.pdf","scrollX":0.5,)"
                        R"("scrollY":0,"zoom":1.25})"));
    const drift::PdfSource pdfBack = drift::PdfSource::fromJson(pdf.toJson()).value();
    QCOMPARE(pdfBack.layout, drift::PdfLayout::Grid);
    QCOMPARE(pdfBack.pageSizes, pdf.pageSizes);
    QCOMPARE(pdfBack.keyframes.value(QStringLiteral("zoom")).keyframes().size(), 2);
    // Values are clamped as they are read, as they always were.
    QJsonObject wild = pdf.toJson();
    wild.insert(QStringLiteral("zoom"), 1000.0);
    wild.insert(QStringLiteral("gridColumns"), 0);
    QCOMPARE(drift::PdfSource::fromJson(wild).value().zoom, 64.0);
    QCOMPARE(drift::PdfSource::fromJson(wild).value().gridColumns, 1);
}

void CoreTest::model3dSourceSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-model");
    clip.type = drift::ClipType::Model3d;
    clip.name = QStringLiteral("Robot");
    clip.path = QStringLiteral("/media/robot.glb");
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.model3d.path = clip.path;
    clip.model3d.animations = {{QStringLiteral("Idle"), drift::secondsToUs(2.0)},
                               {QString(), drift::secondsToUs(0.5)}};
    clip.model3d.aabbMin = QVector3D(-0.5f, -0.25f, -0.125f);
    clip.model3d.aabbMax = QVector3D(0.5f, 0.25f, 0.125f);
    clip.model3d.animation = 1;
    clip.model3d.loop = drift::VectorLoop::PingPong;
    clip.model3d.startOffsetUs = drift::secondsToUs(0.25);
    drift::ModelLight &spot = clip.model3d.lights[1];
    spot.enabled = true;
    spot.x = 0.2;
    spot.y = 0.7;
    spot.z = 1.0;
    spot.color = QColor(QStringLiteral("#123456"));
    spot.intensity = 2.0;
    spot.radius = 1.5;
    spot.cone = 40.0;
    spot.aimX = 0.3;
    spot.aimY = 0.6;
    clip.model3d.lights[0].enabled = false;
    clip.model3d.ambient = 0.1;
    clip.model3d.keyframes[QStringLiteral("light2_intensity")].setKeyframe(0, 0.0);
    clip.model3d.keyframes[QStringLiteral("light2_intensity")].setKeyframe(drift::secondsToUs(2.0), 2.0);
    project.tracks()[0].clips.append(clip);

    // Non-model clips must not grow a model3d key.
    drift::Clip shape;
    shape.id = QStringLiteral("clip-shape");
    shape.type = drift::ClipType::Shape;
    project.tracks()[0].clips.append(shape);

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const QJsonArray clips = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                 .value(QStringLiteral("clips")).toArray();
    QVERIFY(clips.at(0).toObject().contains(QStringLiteral("model3d")));
    QVERIFY(!clips.at(1).toObject().contains(QStringLiteral("model3d")));

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks()[0].clips[0];
    QCOMPARE(c.type, drift::ClipType::Model3d);
    QCOMPARE(c.path, clip.path);
    QCOMPARE(c.model3d.path, clip.path);
    QCOMPARE(c.model3d.animations.size(), 2);
    QCOMPARE(c.model3d.animations.at(0).name, QStringLiteral("Idle"));
    QCOMPARE(c.model3d.animations.at(0).durationUs, drift::secondsToUs(2.0));
    QCOMPARE(c.model3d.animations.at(1).durationUs, drift::secondsToUs(0.5));
    QCOMPARE(c.model3d.aabbMin, clip.model3d.aabbMin);
    QCOMPARE(c.model3d.aabbMax, clip.model3d.aabbMax);
    QVERIFY(c.model3d.hasAabb());
    QCOMPARE(c.model3d.animation, 1);
    QCOMPARE(c.model3d.animationDurationUs(), drift::secondsToUs(0.5));
    QCOMPARE(c.model3d.loop, drift::VectorLoop::PingPong);
    QCOMPARE(c.model3d.startOffsetUs, drift::secondsToUs(0.25));
    QVERIFY(!c.model3d.lights[0].enabled);
    const drift::ModelLight &loadedSpot = c.model3d.lights[1];
    QVERIFY(loadedSpot.enabled);
    QCOMPARE(loadedSpot.x, 0.2);
    QCOMPARE(loadedSpot.y, 0.7);
    QCOMPARE(loadedSpot.z, 1.0);
    QCOMPARE(loadedSpot.color, QColor(QStringLiteral("#123456")));
    QCOMPARE(loadedSpot.intensity, 2.0);
    QCOMPARE(loadedSpot.radius, 1.5);
    QCOMPARE(loadedSpot.cone, 40.0);
    QCOMPARE(loadedSpot.aimX, 0.3);
    QCOMPARE(loadedSpot.aimY, 0.6);
    QCOMPARE(c.model3d.ambient, 0.1);
    QCOMPARE(c.model3d.keyframes.size(), 1);
    QCOMPARE(c.model3d.keyframes.value(QStringLiteral("light2_intensity")).evaluateAt(drift::secondsToUs(1.0)), 1.0);
    // A current file carries no legacy pose, so nothing is migrated on the way back in.
    QVERIFY(!c.model3d.legacyPose.present);
    QVERIFY(c.model3d.isAnimated());

    QCOMPARE(drift::Model3dSource::fromJson(QJsonObject()).value().loop, drift::VectorLoop::Loop);
    QVERIFY(drift::Model3dSource().isEmpty());
    QVERIFY(!drift::Model3dSource().hasAabb());
    QCOMPARE(drift::Model3dSource().animationDurationUs(), 0);

    QCOMPARE(drift::clipTypeFromString(QStringLiteral("model3d")), drift::ClipType::Model3d);
    QCOMPARE(drift::clipTypeToString(drift::ClipType::Model3d), QStringLiteral("model3d"));
    QCOMPARE(drift::mediaKindFromString(QStringLiteral("model3d")), drift::MediaKind::Model3d);
    QCOMPARE(drift::mediaKindToString(drift::MediaKind::Model3d), QStringLiteral("model3d"));

    QCOMPARE(drift::trackTypeForClipType(drift::ClipType::Model3d), drift::TrackType::Shape);
    drift::Track shapeTrack{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(shapeTrack.allowsClipType(drift::ClipType::Model3d));
    drift::Track videoTrack{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(!videoTrack.allowsClipType(drift::ClipType::Model3d));
    drift::Clip synthetic;
    synthetic.type = drift::ClipType::Model3d;
    synthetic.timelineDuration = drift::secondsToUs(12.0);
    synthetic.srcOut = drift::secondsToUs(12.0);
    QCOMPARE(drift::sourceDurationForClip(project, synthetic), drift::imageClipDurationUs());
}

void CoreTest::model3dJsonUnchanged()
{
    drift::Model3dSource m;
    m.path = QStringLiteral("/m.glb");
    m.animations = {{QStringLiteral("walk"), 2000000}};
    m.aabbMin = QVector3D(-0.5f, 0.0f, 0.25f);
    m.aabbMax = QVector3D(0.5f, 1.0f, 0.75f);
    m.loop = drift::VectorLoop::PingPong;
    m.startOffsetUs = 7;
    m.lights[1].enabled = true;
    m.lights[1].color = QColor(QStringLiteral("#102030"));
    m.modelScale = 2.0;
    const QJsonObject json = m.toJson();
    QStringList expected{QStringLiteral("aabbMax"), QStringLiteral("aabbMin"), QStringLiteral("ambient"),
                         QStringLiteral("animation"), QStringLiteral("animations"), QStringLiteral("loop"),
                         QStringLiteral("modelScale"), QStringLiteral("modelScaleZ"), QStringLiteral("path"),
                         QStringLiteral("startOffsetUs")};
    for (int n = 1; n <= drift::kModelLightCount; ++n) {
        for (const char *name : {"aimX", "aimY", "color", "cone", "enabled", "intensity", "radius", "x", "y", "z"})
            expected.append(QStringLiteral("light%1_%2").arg(n).arg(QLatin1String(name)));
    }
    expected.sort();
    QCOMPARE(json.keys(), expected);
    QCOMPARE(QJsonDocument(json.value(QStringLiteral("aabbMin")).toArray()).toJson(QJsonDocument::Compact),
             QByteArray("[-0.5,0,0.25]"));
    QCOMPARE(QJsonDocument(json.value(QStringLiteral("animations")).toArray()).toJson(QJsonDocument::Compact),
             QByteArray(R"([{"durationUs":2000000,"name":"walk"}])"));
    QCOMPARE(json.value(QStringLiteral("loop")).toString(), QStringLiteral("pingpong"));
    QCOMPARE(json.value(QStringLiteral("light2_color")).toString(), QStringLiteral("#102030"));
    QCOMPARE(json.value(QStringLiteral("light1_color")).toString(), QStringLiteral("#fff1e0"));
    QVERIFY(json.value(QStringLiteral("light2_enabled")).toBool());
    QCOMPARE(json.value(QStringLiteral("light1_x")).toDouble(), 1.6);
    QCOMPARE(json.value(QStringLiteral("modelScale")).toDouble(), 2.0);
    QVERIFY(!json.contains(QStringLiteral("keyframes")));

    m.keyframes[QStringLiteral("ambient")].setKeyframe(0, 0.5);
    const drift::Model3dSource back = drift::Model3dSource::fromJson(m.toJson()).value();
    QCOMPARE(back.toJson(), m.toJson());
    QCOMPARE(back.keyframes.size(), 1);
    QCOMPARE(back.lights[1].color, QColor(QStringLiteral("#102030")));
}

void CoreTest::model3dScalarClampsAndResolves()
{
    drift::Model3dSource m;
    // Ambient and the two model scales, then eight numbers for each of the four lights.
    QCOMPARE(drift::model3dKeyframeProperties().size(), 3 + 4 * 8);
    for (const QString &key : drift::model3dKeyframeProperties()) {
        double v = -1.0;
        QVERIFY2(drift::model3dScalar(m, key, &v), qPrintable(key));
    }
    QVERIFY(!drift::model3dScalar(m, QStringLiteral("nope"), nullptr));
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("nope"), 1.0));
    // The pose moved onto the clip's transform; these are no longer the model's.
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("scale"), 1.0));
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("rotY"), 1.0));

    QVERIFY(drift::setModel3dScalar(m, QStringLiteral("ambient"), -1.0));
    QCOMPARE(m.ambient, 0.0);
    QVERIFY(drift::setModel3dScalar(m, QStringLiteral("light1_intensity"), -1.0));
    QCOMPARE(m.lights[0].intensity, 0.0);
    QVERIFY(drift::setModel3dScalar(m, QStringLiteral("light2_z"), 9.0));
    QCOMPARE(m.lights[1].z, 3.0);
    QVERIFY(drift::setModel3dScalar(m, QStringLiteral("light3_cone"), 1.0));
    QCOMPARE(m.lights[2].cone, 10.0);
    QVERIFY(drift::setModel3dScalar(m, QStringLiteral("light4_aimX"), 0.25));
    QCOMPARE(m.lights[3].aimX, 0.25);
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("light5_x"), 0.5));
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("light1_enabled"), 1.0));
    // The old key light is gone.
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("lightYaw"), 1.0));

    // The switch and the colour are plain options, not numbers.
    QVERIFY(drift::setModel3dLightOption(m, QStringLiteral("light3_enabled"), true));
    QVERIFY(m.lights[2].enabled);
    QVERIFY(drift::setModel3dLightOption(m, QStringLiteral("light3_color"), QStringLiteral("#ff0000")));
    QCOMPARE(m.lights[2].color, QColor(Qt::red));
    QVERIFY(!drift::setModel3dLightOption(m, QStringLiteral("light3_color"), QStringLiteral("nope")));
    QVERIFY(!drift::setModel3dLightOption(m, QStringLiteral("light3_x"), 0.5));

    QVERIFY(!m.isAnimated());
    m.keyframes[QStringLiteral("light1_y")].setKeyframe(0, 0.2);
    m.keyframes[QStringLiteral("light1_y")].setKeyframe(drift::secondsToUs(1.0), 0.6);
    QVERIFY(m.isAnimated());
    const drift::Model3dSource baked = m.resolvedAt(drift::secondsToUs(0.5));
    QCOMPARE(baked.lights[0].y, 0.4);
    QVERIFY(baked.keyframes.isEmpty());
    QVERIFY(!baked.isAnimated());
    QCOMPARE(baked.lights[3].aimX, 0.25);

    // A disabled track leaves the static value alone.
    const double staticY = m.lights[0].y;
    m.keyframes[QStringLiteral("light1_y")].setEnabled(false);
    QVERIFY(!m.isAnimated());
    QCOMPARE(m.resolvedAt(drift::secondsToUs(0.5)).lights[0].y, staticY);

    m.animations = {{QStringLiteral("a"), drift::secondsToUs(1.0)}};
    m.animation = 5;
    QCOMPARE(m.animationDurationUs(), 0);
    m.animation = 0;
    QCOMPARE(m.animationDurationUs(), drift::secondsToUs(1.0));
}

// Format 55: a transform's static value is no longer a lone key at 0. An older file's lone key at 0
// becomes the static value; a lone key elsewhere and real animation stay keys.
void CoreTest::staticTransformKeyMigratesToStaticValue()
{
    drift::Project legacy;
    legacy.tracks().clear();
    legacy.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Video;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.srcOut = clip.timelineDuration;
    clip.positionX.setKeyframe(0, 700.0);
    clip.scaleX.setKeyframe(0, 1.5);
    clip.scaleX.setEnabled(false);
    clip.rotation.setKeyframe(0, 0.0);
    clip.rotation.setKeyframe(drift::secondsToUs(2.0), 90.0);
    clip.opacity.setKeyframe(drift::secondsToUs(1.0), 0.5);
    legacy.tracks()[0].clips.append(clip);
    QJsonObject json = legacy.toJson();
    json.insert(QStringLiteral("version"), 54);

    const auto loaded = drift::Project::fromJson(json);
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    const drift::Clip &c = loaded->tracks().at(0).clips.at(0);
    QVERIFY(!c.positionX.isAnimated());
    QCOMPARE(c.positionX.staticValue(), 700.0);
    QVERIFY(!c.scaleX.isAnimated());
    QVERIFY(c.scaleX.enabled());
    QCOMPARE(c.scaleX.evaluateAt(drift::secondsToUs(2.0)), 1.5);
    QCOMPARE(c.rotation.keyframes().size(), 2);
    QVERIFY(!c.rotation.hasStaticValue());
    QCOMPARE(c.opacity.keyframes().keys(), QList<drift::TimeUs>{drift::secondsToUs(1.0)});
    QVERIFY(c.positionY.isEmpty());
    QVERIFY(drift::clipKeyTimes(c).contains(drift::secondsToUs(2.0)));
}

void CoreTest::staticTransformValueRoundTrips()
{
    drift::KeyframeTrack<double> track;
    track.setStaticValue(42.0);
    QVERIFY(!track.isEmpty());
    QVERIFY(!track.isAnimated());
    QCOMPARE(track.evaluateAt(drift::secondsToUs(5.0)), 42.0);
    const auto back = drift::keyframesFromJson(drift::keyframesToJson(track));
    QVERIFY(back.has_value());
    QCOMPARE(*back, track);

    // Keys win while there are any; the static value comes back once they are gone.
    drift::KeyframeTrack<double> keyed = track;
    keyed.setKeyframe(drift::secondsToUs(1.0), 7.0);
    QCOMPARE(keyed.evaluateAt(0), 7.0);
    const auto keyedBack = drift::keyframesFromJson(drift::keyframesToJson(keyed));
    QVERIFY(keyedBack.has_value());
    QCOMPARE(*keyedBack, keyed);
    keyed.removeKeyframe(drift::secondsToUs(1.0));
    QCOMPARE(keyed.evaluateAt(0), 42.0);
}

void CoreTest::model3dPoseMigratesToTransform()
{
    // A format 12 model clip: pose on the model, x/y the centre's offset from the canvas centre.
    QJsonObject model{
        {QStringLiteral("path"), QStringLiteral("/media/robot.glb")},
        {QStringLiteral("aabbMin"), QJsonArray{-1.0, -0.5, -0.25}},
        {QStringLiteral("aabbMax"), QJsonArray{1.0, 0.5, 0.25}},
        {QStringLiteral("scale"), 0.5},
        {QStringLiteral("depth"), 0.25},
        {QStringLiteral("rotX"), 10.0},
        {QStringLiteral("rotY"), 30.0},
        {QStringLiteral("rotZ"), 5.0},
        {QStringLiteral("lightYaw"), 45.0},
    };
    drift::KeyframeTrack<double> spin;
    spin.setKeyframe(0, 0.0);
    spin.setKeyframe(drift::secondsToUs(2.0), 90.0);
    model.insert(QStringLiteral("keyframes"),
                 QJsonObject{{QStringLiteral("rotY"), drift::keyframesToJson(spin)}});

    drift::Project legacy;
    legacy.setResolution(1920, 1080);
    legacy.tracks().clear();
    legacy.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("m");
    clip.type = drift::ClipType::Model3d;
    clip.path = QStringLiteral("/media/robot.glb");
    clip.timelineDuration = drift::secondsToUs(3.0);
    legacy.tracks()[0].clips.append(clip);
    drift::KeyframeTrack<double> offsetX;
    offsetX.setKeyframe(0, -200.0);
    drift::KeyframeTrack<double> offsetY;
    offsetY.setKeyframe(0, 100.0);
    QJsonObject json = legacy.toJson();
    json.insert(QStringLiteral("version"), 12);
    QJsonArray tracks = json.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
    QJsonObject clipJson = clips.at(0).toObject();
    clipJson.insert(QStringLiteral("model3d"), model);
    clipJson.insert(QStringLiteral("x"), drift::keyframesToJson(offsetX));
    clipJson.insert(QStringLiteral("y"), drift::keyframesToJson(offsetY));
    clips[0] = clipJson;
    track.insert(QStringLiteral("clips"), clips);
    tracks[0] = track;
    json.insert(QStringLiteral("tracks"), tracks);

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks().at(0).clips.at(0);
    // Largest extent (x, 2 units) spanned half the height: a 540 x 270 front face, centred where
    // the old offset put the model (960 - 200, 540 + 100).
    const drift::ClipLayout layout = drift::clipLayoutAt(c, 0, QSizeF(1920, 1080));
    QCOMPARE(layout.box(), QRectF(490.0, 505.0, 540.0, 270.0));
    QCOMPARE(layout.posX, 760.0);
    QCOMPARE(layout.posY, 640.0);
    // glTF's up is the canvas's down: X and Z flipped at format 13, and the format 22 world (z away
    // from the viewer) flips X and Y again — so, from glTF, X keeps its sign and Y and Z turn.
    QCOMPARE(c.rotationX.evaluateAt(0), 10.0);
    QCOMPARE(c.rotation.evaluateAt(0), -5.0);
    QCOMPARE(c.rotationY.evaluateAt(drift::secondsToUs(1.0)), -45.0);
    QCOMPARE(c.rotationY.keyframes().size(), 2);
    // The old lens put the eye height / (2 * depth) from the model.
    QCOMPARE(c.perspective.evaluateAt(0), 1080.0 / 0.5);
    QVERIFY(c.layer3d);
    // The old key light (yaw 45, the default pitch 20) stands 2.5 clip heights out along its
    // direction as light 1, in a frame twice as wide as it is tall.
    const drift::ModelLight &key = c.model3d.lights[0];
    QVERIFY(key.enabled);
    const double yaw = 45.0 * M_PI / 180.0;
    const double pitch = 20.0 * M_PI / 180.0;
    QVERIFY(std::abs(key.x - (0.5 + 2.5 * std::sin(yaw) * std::cos(pitch) / 2.0)) < 1e-6);
    QVERIFY(std::abs(key.y - (0.5 - 2.5 * std::sin(pitch))) < 1e-6);
    QVERIFY(std::abs(key.z - (-2.5 * std::cos(yaw) * std::cos(pitch))) < 1e-6);
    QCOMPARE(key.radius, 5.0);
    QCOMPARE(key.intensity, 1.25);
    QVERIFY(!c.model3d.lights[1].enabled);
    QVERIFY(c.model3d.keyframes.isEmpty());
    QVERIFY(!c.model3d.legacyPose.present);
}

void CoreTest::model3dKeyLightKeysMigrate()
{
    // Before format 15: one key light, its yaw swept a quarter turn.
    drift::KeyframeTrack<double> sweep;
    sweep.setKeyframe(0, 0.0);
    sweep.setKeyframe(drift::secondsToUs(1.0), 90.0);
    drift::KeyframeTrack<double> fade;
    fade.setKeyframe(0, 1.0);
    fade.setKeyframe(drift::secondsToUs(1.0), 0.0);
    const drift::Model3dSource m = drift::Model3dSource::fromJson(QJsonObject{
        {QStringLiteral("path"), QStringLiteral("/media/robot.glb")},
        {QStringLiteral("lightYaw"), 0.0},
        {QStringLiteral("lightPitch"), 0.0},
        {QStringLiteral("lightIntensity"), 1.0},
        {QStringLiteral("keyframes"), QJsonObject{{QStringLiteral("lightYaw"), drift::keyframesToJson(sweep)},
                                                  {QStringLiteral("lightIntensity"), drift::keyframesToJson(fade)}}},
    }).value();
    QVERIFY(m.lights[0].enabled);
    QVERIFY(!m.keyframes.contains(QStringLiteral("lightYaw")));
    QVERIFY(!m.keyframes.contains(QStringLiteral("lightIntensity")));
    // Straight at the viewer at the start, off to the right (and clamped there) at the end.
    const drift::KeyframeTrack<double> x = m.keyframes.value(QStringLiteral("light1_x"));
    const drift::KeyframeTrack<double> z = m.keyframes.value(QStringLiteral("light1_z"));
    QCOMPARE(x.keyframes().size(), 2);
    QCOMPARE(x.evaluateAt(0), 0.5);
    QCOMPARE(z.evaluateAt(0), -2.5);
    QCOMPARE(x.evaluateAt(drift::secondsToUs(1.0)), 2.0);
    QVERIFY(std::abs(z.evaluateAt(drift::secondsToUs(1.0))) < 1e-6);
    const drift::KeyframeTrack<double> brightness = m.keyframes.value(QStringLiteral("light1_intensity"));
    QCOMPARE(brightness.evaluateAt(0), 1.25);
    QCOMPARE(brightness.evaluateAt(drift::secondsToUs(1.0)), 0.0);

    // A current file is read as written, old key or not.
    QJsonObject current = m.toJson();
    QVERIFY(current.contains(QStringLiteral("light1_enabled")));
    current.insert(QStringLiteral("lightYaw"), 90.0);
    QCOMPARE(drift::Model3dSource::fromJson(current).value().lights[0].x, m.lights[0].x);
}

// S5, S6 and S7 over a model object, each idempotent.
void CoreTest::foldVectorTimeTable_data()
{
    QTest::addColumn<qint64>("anim");
    QTest::addColumn<qint64>("duration");
    QTest::addColumn<int>("loop");
    QTest::addColumn<bool>("visible");
    QTest::addColumn<qint64>("expected");
    const qint64 d = drift::secondsToUs(2.0);
    const qint64 s = drift::kUsPerSecond;
    using L = drift::VectorLoop;
    QTest::newRow("still ignores loop") << 5 * s << qint64(0) << int(L::Loop) << true << qint64(0);
    QTest::newRow("hold inside") << s << d << int(L::Hold) << true << s;
    QTest::newRow("hold clamps end") << 5 * s << d << int(L::Hold) << true << d;
    QTest::newRow("hold clamps start") << -s << d << int(L::Hold) << true << qint64(0);
    QTest::newRow("loop inside") << s << d << int(L::Loop) << true << s;
    QTest::newRow("loop wraps") << 5 * s << d << int(L::Loop) << true << s;
    QTest::newRow("loop at boundary") << 4 * s << d << int(L::Loop) << true << qint64(0);
    QTest::newRow("loop negative") << -s / 2 << d << int(L::Loop) << true << d - s / 2;
    QTest::newRow("pingpong forward") << s / 2 << d << int(L::PingPong) << true << s / 2;
    QTest::newRow("pingpong back") << 3 * s << d << int(L::PingPong) << true << s;
    QTest::newRow("pingpong turn") << d << d << int(L::PingPong) << true << d;
    QTest::newRow("pingpong second cycle") << 4 * s + s / 2 << d << int(L::PingPong) << true << s / 2;
    QTest::newRow("pingpong negative") << -s / 2 << d << int(L::PingPong) << true << s / 2;
    QTest::newRow("hide inside") << s << d << int(L::Hide) << true << s;
    QTest::newRow("hide at end") << d << d << int(L::Hide) << true << d;
    QTest::newRow("hide after") << d + 1 << d << int(L::Hide) << false << qint64(0);
    QTest::newRow("hide before") << qint64(-1) << d << int(L::Hide) << false << qint64(0);
}

void CoreTest::foldVectorTimeTable()
{
    QFETCH(qint64, anim);
    QFETCH(qint64, duration);
    QFETCH(int, loop);
    QFETCH(bool, visible);
    QFETCH(qint64, expected);
    drift::TimeUs out = -1;
    QCOMPARE(drift::foldVectorTime(anim, duration, drift::VectorLoop(loop), &out), visible);
    if (visible)
        QCOMPARE(out, expected);
}

// Guards ~28 hand-written path formulas: a typo shows up as an empty path or one that escapes the
// layout rect and gets clipped out of the layer.
void CoreTest::shapeCatalogPathsFitBounds()
{
    const QRectF bounds(0, 0, 200, 120);
    QVERIFY(!drift::shapeCatalog().isEmpty());

    for (const drift::ShapeCatalogEntry &entry : drift::shapeCatalog()) {
        const QPainterPath path = drift::shapePath(entry.style, bounds);
        QVERIFY2(!path.isEmpty(), qPrintable(entry.id));
        QVERIFY2(entry.aspect > 0.0, qPrintable(entry.id));

        // Cubic control points can bow a hair outside the hull, so allow a small tolerance.
        const QRectF box = path.boundingRect();
        QVERIFY2(box.width() > bounds.width() * 0.3, qPrintable(entry.id));
        // A straight line preset is flat by nature.
        if (entry.id != QLatin1String("line")) {
            QVERIFY2(bounds.adjusted(-1, -1, 1, 1).contains(box), qPrintable(entry.id));
            QVERIFY2(box.height() > bounds.height() * 0.3, qPrintable(entry.id));
        }

        // Ids are what QML and the drag mime data carry, so every one must resolve.
        QVERIFY2(drift::shapeCatalogEntry(entry.id) != nullptr, qPrintable(entry.id));
    }
}

void CoreTest::shapeCatalogMakeEditableRebuildsOutline()
{
    const QRectF bounds(0, 0, 200, 120);
    for (const drift::ShapeCatalogEntry &entry : drift::shapeCatalog()) {
        const QPainterPath original = drift::shapePath(entry.style, bounds);
        drift::ShapeStyle editable = entry.style;
        editable.kind = drift::ShapeKind::Path;
        editable.contours = drift::contoursFromPainterPath(original, bounds);
        editable.fillRule = original.fillRule();
        QVERIFY2(!editable.contours.isEmpty(), qPrintable(entry.id));
        const QPainterPath rebuilt = drift::shapePath(editable, bounds);

        const QRectF a = original.boundingRect();
        const QRectF b = rebuilt.boundingRect();
        QVERIFY2(qAbs(a.left() - b.left()) < 1e-3 && qAbs(a.top() - b.top()) < 1e-3 && qAbs(a.width() - b.width()) < 1e-3
                     && qAbs(a.height() - b.height()) < 1e-3,
                 qPrintable(entry.id));
        int mismatches = 0;
        for (int y = 0; y < 60; ++y) {
            for (int x = 0; x < 100; ++x) {
                const QPointF pt((x + 0.5) * 2.0, (y + 0.5) * 2.0);
                mismatches += original.contains(pt) != rebuilt.contains(pt);
            }
        }
        QVERIFY2(mismatches == 0, qPrintable(QStringLiteral("%1: %2 mismatches").arg(entry.id).arg(mismatches)));
    }
}

void CoreTest::cloudHasNoHoleWhereTwoPuffsOverlap()
{
    const QRectF bounds(0, 0, 160, 100);
    const QPainterPath path = drift::shapePath(drift::shapeCatalogEntry(QStringLiteral("cloud"))->style, bounds);
    // Midpoint of the two big upper puffs, in the cloud's design space mapped onto the bounds.
    QVERIFY(path.contains(QPointF((0.68 - 0.04) / 1.44 * bounds.width(), (0.39 - 0.06) / 0.82 * bounds.height())));
    // Midpoint of the left puff and the base.
    QVERIFY(path.contains(QPointF((0.30 - 0.04) / 1.44 * bounds.width(), (0.70 - 0.06) / 0.82 * bounds.height())));
    QVERIFY(path.contains(bounds.center()));

    drift::ShapeStyle thought = drift::shapeCatalogEntry(QStringLiteral("thought-bubble"))->style;
    const QPainterPath bubble = drift::shapePath(thought, QRectF(0, 0, 140, 100));
    QVERIFY(bubble.contains(QPointF(70, 40)));
}

void CoreTest::shapePathStyleJsonRoundTrip()
{
    drift::ShapeStyle style;
    style.kind = drift::ShapeKind::Path;
    style.fillRule = Qt::OddEvenFill;
    style.layers[1].cap = drift::StrokeCap::Square;
    style.contours = {drift::ShapeContour{{{QPointF(0.1, 0.2), {}, QPointF(0.1, 0.0), drift::TangentMode::Mirrored},
                                           {QPointF(0.9, 0.8), QPointF(-0.1, 0.0), {}, drift::TangentMode::Corner}},
                                          false},
                      drift::ShapeContour{{{QPointF(0, 0), {}, {}, drift::TangentMode::Corner}, {QPointF(1, 0), {}, {}, drift::TangentMode::Corner},
                                           {QPointF(0.5, 1), {}, {}, drift::TangentMode::Corner}},
                                          true}};
    auto moved = style.contours;
    moved[0].vertices[1].p = QPointF(0.5, 0.5);
    style.pathKeys.insert(0, style.contours);
    style.pathKeys.insert(drift::kUsPerSecond, moved);

    const drift::ShapeStyle loaded = drift::shapeStyleFromJson(drift::shapeStyleToJson(style)).value();
    QCOMPARE(loaded.kind, drift::ShapeKind::Path);
    QCOMPARE(loaded.fillRule, Qt::OddEvenFill);
    QCOMPARE(loaded.layers[1].cap, drift::StrokeCap::Square);
    QCOMPARE(loaded.contours, style.contours);
    QCOMPARE(loaded.pathKeys, style.pathKeys);
    QCOMPARE(drift::shapeStyleHash(loaded), drift::shapeStyleHash(style));

    const QJsonObject plain = drift::shapeStyleToJson(drift::ShapeStyle{});
    QVERIFY(!plain.contains(QStringLiteral("contours")));
    QVERIFY(!plain.contains(QStringLiteral("pathKeys")));
    QVERIFY(!plain.contains(QStringLiteral("fillRule")));
    QCOMPARE(drift::shapeKindFromString(QStringLiteral("path")), drift::ShapeKind::Path);
    QCOMPARE(drift::shapeKindToString(drift::ShapeKind::XMark), QStringLiteral("x-mark"));
    QVERIFY(drift::shapeStyleFromJson(drift::shapeStyleToJson(*&drift::shapeCatalogEntry(QStringLiteral("pie"))->style)).value()
                .sweep == 270.0);
}

// Contours are written through Glaze; the output still carries the legacy `smooth` beside `mode`
// (the v48 switch-over stops writing it), and reads back through the S2 slice.
void CoreTest::shapeContourJsonUnchanged()
{
    const auto compact = [](const QJsonValue &value) {
        return QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact);
    };
    drift::ShapeStyle style;
    style.kind = drift::ShapeKind::Path;
    style.fillRule = Qt::OddEvenFill;
    style.contours = {drift::ShapeContour{{{QPointF(0.1, 0.2), {}, {}, drift::TangentMode::Corner},
                                           {QPointF(0.5, 0.5), QPointF(-0.1, 0.0), QPointF(0.1, 0.0), drift::TangentMode::Mirrored},
                                           {QPointF(0.75, 0.5), QPointF(-0.2, 0.0), QPointF(0.1, 0.0), drift::TangentMode::Aligned},
                                           {QPointF(1.0, 1.0), {}, QPointF(0.2, 0.0), drift::TangentMode::Free}},
                                          false}};
    style.pathKeys.insert(5, style.contours);
    const QJsonObject json = drift::shapeStyleToJson(style);
    const QByteArray vertices =
        R"([{"closed":false,"vertices":[{"x":0.1,"y":0.2},)"
        R"({"inX":-0.1,"inY":0,"mode":"mirrored","outX":0.1,"outY":0,"x":0.5,"y":0.5},)"
        R"({"inX":-0.2,"inY":0,"mode":"aligned","outX":0.1,"outY":0,"x":0.75,"y":0.5},)"
        R"({"mode":"free","outX":0.2,"outY":0,"x":1,"y":1}]}])";
    QCOMPARE(compact(json.value(QStringLiteral("contours"))), vertices);
    QCOMPARE(json.value(QStringLiteral("fillRule")).toString(), QStringLiteral("evenodd"));
    const QJsonObject key = json.value(QStringLiteral("pathKeys")).toArray().at(0).toObject();
    QCOMPARE(key.value(QStringLiteral("t")).toInteger(), 5);
    QCOMPARE(compact(key.value(QStringLiteral("contours"))), vertices);
    const drift::ShapeStyle back = drift::shapeStyleFromJson(json).value();
    QCOMPARE(back.contours, style.contours);
    QCOMPARE(back.pathKeys, style.pathKeys);
    QCOMPARE(back.fillRule, Qt::OddEvenFill);
}

void CoreTest::shapePathKeysInterpolateOrHold()
{
    const auto contour = [](double x, int count, bool closed = true) {
        drift::ShapeContour c;
        c.closed = closed;
        for (int i = 0; i < count; ++i)
            c.vertices.append({QPointF(x + i, 0.0), {}, QPointF(x, 0.0), drift::TangentMode::Corner});
        return QVector<drift::ShapeContour>{c};
    };
    drift::ShapeStyle style;
    style.kind = drift::ShapeKind::Path;
    QVERIFY(!style.isAnimated());
    style.pathKeys.insert(0, contour(0.0, 3));
    style.pathKeys.insert(drift::kUsPerSecond, contour(1.0, 3));
    style.pathKeys.insert(2 * drift::kUsPerSecond, contour(5.0, 4));
    QVERIFY(style.isAnimated());

    const drift::ShapeStyle mid = style.resolvedAt(drift::kUsPerSecond / 2);
    QCOMPARE(mid.contours.first().vertices.first().p.x(), 0.5);
    QCOMPARE(mid.contours.first().vertices.first().out.x(), 0.5);
    QVERIFY(mid.pathKeys.isEmpty());
    // Vertex counts differ between the last two keys: the earlier key holds.
    const drift::ShapeStyle held = style.resolvedAt(drift::kUsPerSecond + drift::kUsPerSecond / 2);
    QCOMPARE(held.contours.first().vertices.size(), 3);
    QCOMPARE(held.contours.first().vertices.first().p.x(), 1.0);
    QCOMPARE(style.resolvedAt(2 * drift::kUsPerSecond).contours.first().vertices.size(), 4);
    QCOMPARE(style.resolvedAt(10 * drift::kUsPerSecond).contours.first().vertices.size(), 4);

    drift::ShapeStyle flip = style;
    flip.pathKeys.clear();
    flip.pathKeys.insert(0, contour(0.0, 3, true));
    flip.pathKeys.insert(drift::kUsPerSecond, contour(1.0, 3, false));
    QVERIFY(flip.resolvedAt(drift::kUsPerSecond / 2).contours.first().closed);
}

void CoreTest::shapeStrokeCapJson()
{
    drift::TextShadingLayer layer = drift::strokeLayer(4.0, Qt::white, QStringLiteral("stroke"));
    QVERIFY(!drift::textShadingLayerToJson(layer).contains(QStringLiteral("cap")));
    layer.cap = drift::StrokeCap::Butt;
    const QJsonObject json = drift::textShadingLayerToJson(layer);
    QCOMPARE(json.value(QStringLiteral("cap")).toString(), QStringLiteral("butt"));
    QCOMPARE(drift::textShadingLayerFromJson(json).value().cap, drift::StrokeCap::Butt);
    QVERIFY(drift::textLayersHash({layer}) != drift::textLayersHash({drift::strokeLayer(4.0, Qt::white, QStringLiteral("stroke"))}));
}

void CoreTest::effectCatalogIdSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-effects");
    clip.type = drift::ClipType::Video;
    clip.name = QStringLiteral("Video");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);

    drift::Effect effect;
    effect.name = QStringLiteral("eq");
    effect.catalogId = QStringLiteral("adjust.contrast");
    effect.parameters.insert(QStringLiteral("contrast"), 1.4);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.effects.size(), 1);
    QCOMPARE(loadedClip.effects[0].catalogId, QStringLiteral("adjust.contrast"));
    QCOMPARE(loadedClip.effects[0].parameters.value(QStringLiteral("contrast")).toDouble(), 1.4);
    // Projects written before animated params existed carry no paramKeyframes at all.
    QVERIFY(loadedClip.effects[0].paramKeyframes.isEmpty());
}

// An animated effect parameter is only worth anything if it survives a save/load, and the static
// value has to come back alongside it — that is what an un-keyed frame falls back to.
void CoreTest::effectParamKeyframeSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-animated-effect");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);

    drift::Effect effect;
    effect.catalogId = QStringLiteral("adjust.contrast");
    effect.parameters.insert(QStringLiteral("contrast"), 1.4);
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.5);
    track.setKeyframe(drift::secondsToUs(2.0), 2.5);
    track.setEasing(0, drift::Interpolation::Ease);
    track.setEasing(drift::secondsToUs(2.0), drift::Interpolation::Ease);
    effect.paramKeyframes.insert(QStringLiteral("contrast"), track);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Effect &loadedEffect = loaded.tracks()[0].clips[0].effects[0];
    QCOMPARE(loadedEffect.parameters.value(QStringLiteral("contrast")).toDouble(), 1.4);
    const drift::KeyframeTrack<double> &loadedTrack =
        loadedEffect.paramKeyframes.value(QStringLiteral("contrast"));
    QCOMPARE(loadedTrack.keyframes().size(), 2);
    QVERIFY(loadedTrack.easingAt(0) == drift::Interpolation::Ease);
    QVERIFY(loadedTrack.easingAt(drift::secondsToUs(2.0)) == drift::Interpolation::Ease);

    // valueAt is what the compositor reads: the track wins where it has keys, and an unkeyed
    // param falls back to the static value.
    QCOMPARE(loadedEffect.valueAt(QStringLiteral("contrast"), 0).toDouble(), 0.5);
    QCOMPARE(loadedEffect.valueAt(QStringLiteral("contrast"), drift::secondsToUs(2.0)).toDouble(), 2.5);
    const double mid = loadedEffect.valueAt(QStringLiteral("contrast"), drift::secondsToUs(1.0)).toDouble();
    QVERIFY(mid > 0.5 && mid < 2.5);
    QCOMPARE(loadedEffect.valueAt(QStringLiteral("nosuch"), 0).isValid(), false);

    // resolvedAt bakes the animated params down; everything else is carried through untouched.
    const drift::Effect resolved = loadedEffect.resolvedAt(drift::secondsToUs(2.0));
    QCOMPARE(resolved.parameters.value(QStringLiteral("contrast")).toDouble(), 2.5);
    QCOMPARE(resolved.catalogId, QStringLiteral("adjust.contrast"));
}

// Plain Project copy shares QMap payloads with the source. Mutating keyframes on the live
// project must not touch a compositor snapshot (and must not race a concurrent reader).
void CoreTest::detachedCopyIsolatesKeyframesFromLiveMutations()
{
    drift::Project live;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-detach");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.opacity.setKeyframe(0, 1.0);

    drift::Effect effect;
    effect.catalogId = QStringLiteral("adjust.contrast");
    effect.parameters.insert(QStringLiteral("contrast"), 1.0);
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.5);
    effect.paramKeyframes.insert(QStringLiteral("contrast"), track);
    clip.effects.append(effect);
    live.tracks()[0].clips.append(clip);

    const drift::Project snapshot = live.detachedCopy();
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).opacity.evaluateAt(0), 1.0);
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).effects.at(0).valueAt(QStringLiteral("contrast"), 0).toDouble(),
             0.5);

    // Mutate every COW container the compositor reads — list structure and nested maps.
    live.tracks()[0].clips[0].opacity.setKeyframe(0, 0.25);
    live.tracks()[0].clips[0].opacity.setKeyframe(drift::secondsToUs(1.0), 0.0);
    live.tracks()[0].clips[0].effects[0].paramKeyframes[QStringLiteral("contrast")].setKeyframe(
        0, 2.0);
    live.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("contrast"), 2.0);
    drift::Clip extra;
    extra.id = QStringLiteral("clip-extra");
    extra.type = drift::ClipType::Video;
    live.tracks()[0].clips.append(extra);

    QCOMPARE(snapshot.tracks().size(), 1);
    QCOMPARE(snapshot.tracks().at(0).clips.size(), 1);
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).opacity.evaluateAt(0), 1.0);
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).opacity.keyframes().size(), 1);
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).effects.at(0).valueAt(QStringLiteral("contrast"), 0).toDouble(),
             0.5);
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).effects.at(0).parameters.value(QStringLiteral("contrast")).toDouble(),
             1.0);

    const drift::Effect resolved =
        snapshot.tracks().at(0).clips.at(0).effects.at(0).resolvedAt(0);
    QCOMPARE(resolved.parameters.value(QStringLiteral("contrast")).toDouble(), 0.5);
}

// A beat-synced template applies several effects and per-param keyframes in one edit; all of
// that has to survive save/load so scrubbing after reopen matches what preview showed.
void CoreTest::effectTemplateStackSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-template");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);

    drift::Effect shake;
    shake.catalogId = QStringLiteral("beat_shake");
    shake.parameters.insert(QStringLiteral("amount"), 0.0);
    drift::KeyframeTrack<double> amountTrack;
    amountTrack.setKeyframe(0, 0.7);
    amountTrack.setKeyframe(drift::secondsToUs(0.18), 0.0);
    amountTrack.setKeyframe(drift::secondsToUs(1.0), 0.65);
    amountTrack.setKeyframe(drift::secondsToUs(1.09), 0.0);
    shake.paramKeyframes.insert(QStringLiteral("amount"), amountTrack);
    clip.effects.append(shake);

    drift::Effect strobe;
    strobe.catalogId = QStringLiteral("strobe_flash");
    strobe.parameters.insert(QStringLiteral("flash"), 0.0);
    drift::KeyframeTrack<double> flashTrack;
    flashTrack.setKeyframe(0, 0.5);
    flashTrack.setKeyframe(drift::secondsToUs(0.09), 0.0);
    strobe.paramKeyframes.insert(QStringLiteral("flash"), flashTrack);
    clip.effects.append(strobe);

    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.effects.size(), 2);
    QCOMPARE(loadedClip.effects[0].catalogId, QStringLiteral("beat_shake"));
    QCOMPARE(loadedClip.effects[1].catalogId, QStringLiteral("strobe_flash"));

    const drift::KeyframeTrack<double> &loadedAmount =
        loadedClip.effects[0].paramKeyframes.value(QStringLiteral("amount"));
    QCOMPARE(loadedAmount.keyframes().size(), 4);
    QCOMPARE(loadedAmount.keyframes().value(0).value, 0.7);
    QCOMPARE(loadedAmount.keyframes().value(drift::secondsToUs(1.0)).value, 0.65);

    const drift::KeyframeTrack<double> &loadedFlash =
        loadedClip.effects[1].paramKeyframes.value(QStringLiteral("flash"));
    QCOMPARE(loadedFlash.keyframes().size(), 2);
    QCOMPARE(loadedFlash.keyframes().value(0).value, 0.5);
    QCOMPARE(loadedClip.effects[1].valueAt(QStringLiteral("flash"), 0).toDouble(), 0.5);
}

// Audio effects live in a separate list from video effects on the clip and must survive a project
// round-trip independently — a regression here silently drops a clip's sound design on reload.
void CoreTest::audioEffectSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-audio-fx");
    clip.type = drift::ClipType::Audio;
    clip.name = QStringLiteral("Audio");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);

    drift::Effect telephone;
    telephone.name = QStringLiteral("Telephone");
    telephone.catalogId = QStringLiteral("transmission.telephone");
    clip.audioEffects.append(telephone);

    drift::Effect bitcrush;
    bitcrush.name = QStringLiteral("Bitcrush");
    bitcrush.catalogId = QStringLiteral("texture.bitcrush");
    bitcrush.parameters.insert(QStringLiteral("bits"), 6.0);
    bitcrush.parameters.insert(QStringLiteral("mix"), 0.7);
    clip.audioEffects.append(bitcrush);

    // A video effect on the same clip must not bleed into the audio list and vice versa.
    drift::Effect contrast;
    contrast.catalogId = QStringLiteral("adjust.contrast");
    clip.effects.append(contrast);

    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.audioEffects.size(), 2);
    QCOMPARE(loadedClip.audioEffects[0].catalogId, QStringLiteral("transmission.telephone"));
    QCOMPARE(loadedClip.audioEffects[1].catalogId, QStringLiteral("texture.bitcrush"));
    QCOMPARE(loadedClip.audioEffects[1].parameters.value(QStringLiteral("bits")).toDouble(), 6.0);
    QCOMPARE(loadedClip.audioEffects[1].parameters.value(QStringLiteral("mix")).toDouble(), 0.7);
    QCOMPARE(loadedClip.effects.size(), 1);
    QCOMPARE(loadedClip.effects[0].catalogId, QStringLiteral("adjust.contrast"));
}

void CoreTest::rgbSplitEffectParametersSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-rgb-split");
    clip.type = drift::ClipType::Video;
    clip.name = QStringLiteral("Video");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);

    drift::Effect effect;
    effect.name = QStringLiteral("rgb_split");
    effect.catalogId = QStringLiteral("rgb_split");
    effect.parameters.insert(QStringLiteral("amount"), 12.0);
    effect.parameters.insert(QStringLiteral("angle"), 45.0);
    effect.parameters.insert(QStringLiteral("animated"), true);
    effect.parameters.insert(QStringLiteral("speed"), 2.5);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.effects.size(), 1);
    QCOMPARE(loadedClip.effects[0].catalogId, QStringLiteral("rgb_split"));
    const QMap<QString, QVariant> &params = loadedClip.effects[0].parameters;
    QCOMPARE(params.value(QStringLiteral("amount")).toDouble(), 12.0);
    QCOMPARE(params.value(QStringLiteral("angle")).toDouble(), 45.0);
    QCOMPARE(params.value(QStringLiteral("animated")).toBool(), true);
    QCOMPARE(params.value(QStringLiteral("speed")).toDouble(), 2.5);
}

void CoreTest::blockGlitchEffectParametersSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-block-glitch");
    clip.type = drift::ClipType::Video;
    clip.name = QStringLiteral("Video");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);

    drift::Effect effect;
    effect.name = QStringLiteral("block_glitch");
    effect.catalogId = QStringLiteral("block_glitch");
    effect.parameters.insert(QStringLiteral("intensity"), 0.5);
    effect.parameters.insert(QStringLiteral("blockSize"), 48.0);
    effect.parameters.insert(QStringLiteral("shiftAmount"), 36.0);
    effect.parameters.insert(QStringLiteral("frequency"), 0.4);
    effect.parameters.insert(QStringLiteral("seed"), 7.0);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.effects.size(), 1);
    QCOMPARE(loadedClip.effects[0].catalogId, QStringLiteral("block_glitch"));
    const QMap<QString, QVariant> &params = loadedClip.effects[0].parameters;
    QCOMPARE(params.value(QStringLiteral("intensity")).toDouble(), 0.5);
    QCOMPARE(params.value(QStringLiteral("blockSize")).toDouble(), 48.0);
    QCOMPARE(params.value(QStringLiteral("shiftAmount")).toDouble(), 36.0);
    QCOMPARE(params.value(QStringLiteral("frequency")).toDouble(), 0.4);
    QCOMPARE(params.value(QStringLiteral("seed")).toDouble(), 7.0);
}

void CoreTest::clipReverseAndFlipSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-flip");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcIn = drift::secondsToUs(1.0);
    clip.srcOut = drift::secondsToUs(3.0);
    clip.reverse = true;
    clip.flipH = true;
    clip.flipV = true;
    clip.speed = 1.5;
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &out = loaded.tracks()[0].clips[0];
    QCOMPARE(out.reverse, true);
    QCOMPARE(out.flipH, true);
    QCOMPARE(out.flipV, true);
    QCOMPARE(out.speed, 1.5);
}

void CoreTest::clipLinkFieldsSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-v");
    clip.linkId = QStringLiteral("link-abc");
    clip.suppressEmbeddedAudio = true;
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &out = loaded.tracks()[0].clips[0];
    QCOMPARE(out.linkId, QStringLiteral("link-abc"));
    QCOMPARE(out.suppressEmbeddedAudio, true);
}

void CoreTest::maskAndTransitionSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clipA;
    clipA.id = QStringLiteral("clip-a");
    clipA.type = drift::ClipType::Video;
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(2.0);
    clipA.speed = 2.0;
    clipA.mask.shape = drift::MaskShape::Ellipse;
    clipA.mask.w = 0.5;
    clipA.mask.feather = 4.0;

    drift::Clip clipB;
    clipB.id = QStringLiteral("clip-b");
    clipB.type = drift::ClipType::Video;
    clipB.timelineStart = drift::secondsToUs(2.0);
    clipB.timelineDuration = drift::secondsToUs(2.0);

    project.tracks()[0].clips.append(clipA);
    project.tracks()[0].clips.append(clipB);

    drift::Transition transition;
    transition.id = QStringLiteral("tr-1");
    transition.fromClipId = clipA.id;
    transition.toClipId = clipB.id;
    transition.kindId = QStringLiteral("dip");
    transition.durationUs = drift::secondsToUs(0.5);
    project.tracks()[0].transitions.append(transition);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks()[0].clips[0].speed, 2.0);
    QCOMPARE(loaded.tracks()[0].clips[0].mask.shape, drift::MaskShape::Ellipse);
    QCOMPARE(loaded.tracks()[0].transitions.size(), 1);
    QCOMPARE(loaded.tracks()[0].transitions[0].kindId, QStringLiteral("dip"));
    QCOMPARE(loaded.tracks()[0].transitions[0].fromClipId, QStringLiteral("clip-a"));
}

// A segmentation result is only as durable as its matte reference: losing the path or the source
// offset on reload would silently slide the mask off the subject.
void CoreTest::matteMaskSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-matte");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    project.tracks()[0].clips.append(clip);

    drift::Mask matte = drift::fullFrameMediaMask(QStringLiteral("/tmp/mattes/abc.mkv"),
                                                  drift::secondsToUs(1.5));
    matte.mediaFgrPath = QStringLiteral("/tmp/mattes/abc.fgr.mkv");
    matte.invert = true;
    matte.op = drift::MaskOp::Intersect;
    matte.mediaChannel = drift::MaskMediaChannel::Alpha;
    drift::setLinkedMask(project, 0, 0, matte);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const QList<drift::LaneMask> masks = drift::laneMasksAt(loaded, 0, 0, loaded.tracks().at(0).clips.at(0).id);
    QCOMPARE(masks.size(), 1);
    const drift::Mask &mask = masks.constFirst().mask;
    QCOMPARE(mask.shape, drift::MaskShape::Media);
    QCOMPARE(mask.mediaPath, QStringLiteral("/tmp/mattes/abc.mkv"));
    QCOMPARE(mask.mediaFgrPath, QStringLiteral("/tmp/mattes/abc.fgr.mkv"));
    QCOMPARE(mask.mediaSrcOffsetUs, drift::secondsToUs(1.5));
    QCOMPARE(mask.invert, true);
    QCOMPARE(mask.op, drift::MaskOp::Intersect);
    QCOMPARE(mask.mediaChannel, drift::MaskMediaChannel::Alpha);
}

void CoreTest::faceTrackSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-face");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.faceTrackPath = QStringLiteral("/tmp/facetracks/abc.json");
    clip.faceTrackSrcOffsetUs = drift::secondsToUs(2.25);
    clip.depthPath = QStringLiteral("/tmp/depth/abc.driftdepth");
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &out = loaded.tracks()[0].clips[0];
    QCOMPARE(out.faceTrackPath, QStringLiteral("/tmp/facetracks/abc.json"));
    QCOMPARE(out.faceTrackSrcOffsetUs, drift::secondsToUs(2.25));
    QCOMPARE(out.depthPath, QStringLiteral("/tmp/depth/abc.driftdepth"));

    // A project written before face tracking existed carries neither key, and must still load with
    // the clip simply having no track rather than failing.
    QJsonObject legacy = json;
    QJsonArray legacyTracks = legacy.value(QStringLiteral("tracks")).toArray();
    QJsonObject legacyTrack = legacyTracks.at(0).toObject();
    QJsonArray legacyClips = legacyTrack.value(QStringLiteral("clips")).toArray();
    QJsonObject legacyClip = legacyClips.at(0).toObject();
    legacyClip.remove(QStringLiteral("faceTrackPath"));
    legacyClip.remove(QStringLiteral("faceTrackSrcOffsetUs"));
    legacyClip.remove(QStringLiteral("depthPath"));
    legacyClips.replace(0, legacyClip);
    legacyTrack.insert(QStringLiteral("clips"), legacyClips);
    legacyTracks.replace(0, legacyTrack);
    legacy.insert(QStringLiteral("tracks"), legacyTracks);

    const auto oldParsed = drift::Project::fromJson(legacy);
    QVERIFY2(oldParsed.has_value(), oldParsed ? "" : qPrintable(oldParsed.error()));
    const drift::Project old = *oldParsed;
    QVERIFY(old.tracks()[0].clips[0].faceTrackPath.isEmpty());
    QCOMPARE(old.tracks()[0].clips[0].faceTrackSrcOffsetUs, drift::TimeUs(0));
    QVERIFY(old.tracks()[0].clips[0].depthPath.isEmpty());
}

void CoreTest::emojiClipSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-emoji");
    clip.type = drift::ClipType::Image;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.path = QStringLiteral("/tmp/emoji/1f600.png");
    clip.emoji = QStringLiteral("\U0001F600");
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    // The sequence is what survives a move between machines; the cached raster path does not.
    QCOMPARE(loaded.tracks()[0].clips[0].emoji, QStringLiteral("\U0001F600"));

    // A sticker or any other image clip written before the picker existed has no key at all.
    QJsonObject legacy = json;
    QJsonArray legacyTracks = legacy.value(QStringLiteral("tracks")).toArray();
    QJsonObject legacyTrack = legacyTracks.at(0).toObject();
    QJsonArray legacyClips = legacyTrack.value(QStringLiteral("clips")).toArray();
    QJsonObject legacyClip = legacyClips.at(0).toObject();
    legacyClip.remove(QStringLiteral("emoji"));
    legacyClips.replace(0, legacyClip);
    legacyTrack.insert(QStringLiteral("clips"), legacyClips);
    legacyTracks.replace(0, legacyTrack);
    legacy.insert(QStringLiteral("tracks"), legacyTracks);

    const auto oldParsed = drift::Project::fromJson(legacy);
    QVERIFY2(oldParsed.has_value(), oldParsed ? "" : qPrintable(oldParsed.error()));
    const drift::Project old = *oldParsed;
    QVERIFY(old.tracks()[0].clips[0].emoji.isEmpty());
}

// The pre-shader enum serialized exactly these strings, so a project written by an older build
// must still resolve to the right transition package.
static drift::Project projectWithTransition(const QString &kindId,
                                            const QMap<QString, QVariant> &params = {})
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clipA;
    clipA.id = QStringLiteral("a");
    clipA.type = drift::ClipType::Video;
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(1.0);

    drift::Clip clipB;
    clipB.id = QStringLiteral("b");
    clipB.type = drift::ClipType::Video;
    clipB.timelineStart = drift::secondsToUs(1.0);
    clipB.timelineDuration = drift::secondsToUs(1.0);

    project.tracks()[0].clips.append(clipA);
    project.tracks()[0].clips.append(clipB);

    drift::Transition transition;
    transition.id = QStringLiteral("tr");
    transition.fromClipId = clipA.id;
    transition.toClipId = clipB.id;
    transition.kindId = kindId;
    transition.parameters = params;
    project.tracks()[0].transitions.append(transition);
    return project;
}

void CoreTest::allTransitionKindsRoundTrip()
{
    const QStringList kinds = {
        QStringLiteral("crossfade"),  QStringLiteral("dip"),        QStringLiteral("dip_white"),
        QStringLiteral("wipe_left"),  QStringLiteral("wipe_right"), QStringLiteral("wipe_up"),
        QStringLiteral("wipe_down"),  QStringLiteral("push_left"),  QStringLiteral("zoom_in"),
    };

    for (const QString &kind : kinds) {
        const drift::Project project = projectWithTransition(kind);
        const auto loadedParsed = drift::Project::fromJson(project.toJson());
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.tracks()[0].transitions[0].kindId, kind);
    }
}

void CoreTest::transitionParametersRoundTrip()
{
    QMap<QString, QVariant> params;
    params.insert(QStringLiteral("softness"), 0.25);
    params.insert(QStringLiteral("invert"), true);

    const drift::Project project = projectWithTransition(QStringLiteral("luma_fade"), params);
    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    const drift::Transition &t = loaded.tracks()[0].transitions[0];
    QCOMPARE(t.kindId, QStringLiteral("luma_fade"));
    QCOMPARE(t.parameters.value(QStringLiteral("softness")).toDouble(), 0.25);
    QCOMPARE(t.parameters.value(QStringLiteral("invert")).toBool(), true);
}

// A project file written before transitions became packages has no "parameters" key at all.
void CoreTest::legacyTransitionJsonStillLoads()
{
    QJsonObject legacy = projectWithTransition(QStringLiteral("wipe_up")).toJson();
    QJsonArray tracks = legacy.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray transitions = track.value(QStringLiteral("transitions")).toArray();
    QJsonObject t = transitions.at(0).toObject();
    t.remove(QStringLiteral("parameters"));
    transitions.replace(0, t);
    track.insert(QStringLiteral("transitions"), transitions);
    tracks.replace(0, track);
    legacy.insert(QStringLiteral("tracks"), tracks);

    const auto loadedParsed = drift::Project::fromJson(legacy);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks()[0].transitions[0].kindId, QStringLiteral("wipe_up"));
    QVERIFY(loaded.tracks()[0].transitions[0].parameters.isEmpty());
}

void CoreTest::transitionEasingCurveRoundTrips()
{
    drift::Project project = projectWithTransition(QStringLiteral("crossfade"));
    drift::Transition &t = project.tracks()[0].transitions[0];
    t.easingCurve = drift::FadeCurve::Custom;
    drift::FadeShape shape;
    shape.setPoints({QPointF(0.0, 0.0), QPointF(0.4, 0.1), QPointF(1.0, 1.0)});
    t.easingShape = shape;

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    const drift::Transition &out = loaded.tracks()[0].transitions[0];
    QCOMPARE(out.easingCurve, drift::FadeCurve::Custom);
    QCOMPARE(out.easingShape.points().size(), shape.points().size());
    QCOMPARE(out.easingShape.gainAt(0.4), shape.gainAt(0.4));

    // A transition that was never eased must serialize exactly as it did before the field
    // existed, so projects written by older builds stay byte-identical on re-save.
    const drift::Project plain = projectWithTransition(QStringLiteral("crossfade"));
    const QJsonObject plainJson =
        plain.toJson().value(QStringLiteral("tracks")).toArray().at(0).toObject()
            .value(QStringLiteral("transitions")).toArray().at(0).toObject();
    QVERIFY(!plainJson.contains(QStringLiteral("easingCurve")));
    QVERIFY(!plainJson.contains(QStringLiteral("easingShape")));
}

void CoreTest::transitionEasingRemapsProgress()
{
    drift::Transition t;
    const drift::TimeUs start = 0;
    const drift::TimeUs end = 1'000'000;
    const drift::TimeUs quarter = 250'000;

    // Linear is the historical behaviour and must stay bit-identical to the plain overload.
    QCOMPARE(drift::transitionProgress(t, quarter, start, end),
             drift::transitionProgress(quarter, start, end));

    t.easingCurve = drift::FadeCurve::Smooth;
    const double eased = drift::transitionProgress(t, quarter, start, end);
    QVERIFY(eased < 0.25);                                    // smoothstep starts slow
    QCOMPARE(drift::transitionProgress(t, start, start, end), 0.0);
    QCOMPARE(drift::transitionProgress(t, end, start, end), 1.0);

    // Endpoints stay pinned for a custom shape too, or the transition would not resolve to the
    // incoming clip.
    t.easingCurve = drift::FadeCurve::Custom;
    drift::FadeShape shape;
    shape.setPoints({QPointF(0.0, 0.0), QPointF(0.5, 0.9), QPointF(1.0, 1.0)});
    t.easingShape = shape;
    QCOMPARE(drift::transitionProgress(t, start, start, end), 0.0);
    QCOMPARE(drift::transitionProgress(t, end, start, end), 1.0);
    QVERIFY(drift::transitionProgress(t, 500'000, start, end) > 0.8);
}

void CoreTest::bezierCurveShapesProgress()
{
    drift::FadeShape shape;
    // CSS ease-in: slow to start, so the midpoint sits below the diagonal.
    shape.setHandles(QPointF(0.42, 0.0), QPointF(1.0, 1.0));
    QCOMPARE(shape.bezierAt(0.0), 0.0);
    QCOMPARE(shape.bezierAt(1.0), 1.0);
    QVERIFY(shape.bezierAt(0.5) < 0.5);

    // Mirror it and the midpoint must rise above the diagonal.
    drift::FadeShape out;
    out.setHandles(QPointF(0.0, 0.0), QPointF(0.58, 1.0));
    QVERIFY(out.bezierAt(0.5) > 0.5);

    // Handles on the thirds are the identity cubic, so it must track linear closely.
    drift::FadeShape straight;
    straight.setHandles(QPointF(1.0 / 3.0, 1.0 / 3.0), QPointF(2.0 / 3.0, 2.0 / 3.0));
    for (double t = 0.0; t <= 1.0; t += 0.1)
        QVERIFY(qAbs(straight.bezierAt(t) - t) < 1e-6);

    // Monotonic: a fold-back would make progress run backwards mid-transition.
    double previous = -1.0;
    for (int i = 0; i <= 100; ++i) {
        const double v = shape.bezierAt(i / 100.0);
        QVERIFY(v >= previous - 1e-9);
        previous = v;
    }

    // Handles are clamped into the unit box on the way in.
    drift::FadeShape clamped;
    clamped.setHandles(QPointF(-2.0, 5.0), QPointF(3.0, -1.0));
    QCOMPARE(clamped.handle1(), QPointF(0.0, 1.0));
    QCOMPARE(clamped.handle2(), QPointF(1.0, 0.0));

    // And it reaches shapedProgress under the Bezier curve, not the polyline.
    drift::FadeShape eased;
    eased.setHandles(QPointF(0.42, 0.0), QPointF(1.0, 1.0));
    QCOMPARE(drift::shapedProgress(0.5, drift::FadeCurve::Bezier, eased), eased.bezierAt(0.5));
    QCOMPARE(drift::shapedProgress(0.5, drift::FadeCurve::Linear, eased), 0.5);
}

void CoreTest::bezierShapeRoundTrips()
{
    drift::Project project = projectWithTransition(QStringLiteral("crossfade"));
    drift::Transition &t = project.tracks()[0].transitions[0];
    t.easingCurve = drift::FadeCurve::Bezier;
    t.easingShape.setHandles(QPointF(0.17, 0.67), QPointF(0.83, 0.67));

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Transition &out = loaded.tracks()[0].transitions[0];
    QCOMPARE(out.easingCurve, drift::FadeCurve::Bezier);
    QCOMPARE(out.easingShape.handle1(), QPointF(0.17, 0.67));
    QCOMPARE(out.easingShape.handle2(), QPointF(0.83, 0.67));

    // A shape that was never given handles still writes the bare array older builds expect,
    // rather than being promoted to the object form.
    drift::FadeShape polyline;
    polyline.setPoints({QPointF(0.0, 0.0), QPointF(0.5, 0.8), QPointF(1.0, 1.0)});
    QVERIFY(!polyline.hasHandles());
    QVERIFY(polyline.toJson().isArray());
    QVERIFY(drift::FadeShape::fromJson(polyline.toJson()).gainAt(0.5) > 0.7);

    drift::FadeShape bezier;
    bezier.setHandles(QPointF(0.2, 0.1), QPointF(0.8, 0.9));
    QVERIFY(bezier.toJson().isObject());
}

void CoreTest::transitionAudioCurves()
{
    // crossfade: linear, sums to 1 at every point.
    const auto mid = drift::transitionAudioGains(QStringLiteral("crossfade"), 0.5);
    QCOMPARE(mid.outgoing, 0.5);
    QCOMPARE(mid.incoming, 0.5);

    // dip: silent at the midpoint, matching the visual dip through black.
    const auto dip = drift::transitionAudioGains(QStringLiteral("dip"), 0.5);
    QCOMPARE(dip.outgoing, 0.0);
    QCOMPARE(dip.incoming, 0.0);
    QCOMPARE(drift::transitionAudioGains(QStringLiteral("dip"), 0.0).outgoing, 1.0);
    QCOMPARE(drift::transitionAudioGains(QStringLiteral("dip"), 1.0).incoming, 1.0);

    // hold: no ducking at all.
    const auto hold = drift::transitionAudioGains(QStringLiteral("hold"), 0.5);
    QCOMPARE(hold.outgoing, 1.0);
    QCOMPARE(hold.incoming, 1.0);
}

void CoreTest::backgroundSerialization()
{
    // Default background is opaque black / Color and must survive a round-trip.
    {
        drift::Project project;
        const drift::Project loaded = drift::Project::fromJson(project.toJson()).value();
        QCOMPARE(loaded.background().kind, drift::BackgroundKind::Color);
        QCOMPARE(loaded.background().color, QColor(Qt::black));
        QCOMPARE(loaded.background().blurScalePercent, 100);
    }

    // Non-default background settings round-trip, and older projects default to 100% blur scale.
    {
        drift::Project project;
        drift::Background bg;
        bg.kind = drift::BackgroundKind::Blur;
        bg.color = QColor(QStringLiteral("#ff2563eb"));
        bg.blurStrength = 42.0;
        project.setBackground(bg);
        QJsonObject legacyJson = project.toJson();
        QVERIFY(!legacyJson.value(QStringLiteral("background")).toObject().contains(QStringLiteral("blurScalePercent")));
        legacyJson.insert(QStringLiteral("version"), 46);
        const auto legacyParsed = drift::Project::fromJson(legacyJson);
        QVERIFY2(legacyParsed.has_value(), legacyParsed ? "" : qPrintable(legacyParsed.error()));
        QCOMPARE(legacyParsed->background().kind, drift::BackgroundKind::Blur);
        QCOMPARE(legacyParsed->background().blurScalePercent, 100);
        const drift::Project legacy = *legacyParsed;

        bg.blurScalePercent = 275;
        project.setBackground(bg);
        const auto loadedParsed = drift::Project::fromJson(project.toJson());
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.background().kind, drift::BackgroundKind::Blur);
        QCOMPARE(loaded.background().color, QColor(QStringLiteral("#ff2563eb")));
        QCOMPARE(loaded.background().blurStrength, 42.0);
        QCOMPARE(loaded.background().blurScalePercent, 275);
        QCOMPARE(drift::diffProjects(legacy, loaded).settings, QStringList{QStringLiteral("background")});

        QJsonObject json = project.toJson();
        QJsonObject background = json.value(QStringLiteral("background")).toObject();
        for (const int scale : {75, 450}) {
            background.insert(QStringLiteral("blurScalePercent"), scale);
            json.insert(QStringLiteral("background"), background);
            QCOMPARE(drift::Project::fromJson(json).value().background().blurScalePercent, qBound(100, scale, 400));
        }
    }

    {
        drift::Project project;
        drift::Background bg;
        bg.kind = drift::BackgroundKind::Transparent;
        project.setBackground(bg);

        const auto loadedParsed = drift::Project::fromJson(project.toJson());
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.background().kind, drift::BackgroundKind::Transparent);
    }

    // Projects saved before this field default to solid black.
    {
        const QJsonObject root{
            {QStringLiteral("version"), 3},
            {QStringLiteral("projectName"), QStringLiteral("NoBackground")},
            {QStringLiteral("fps"), 30},
            {QStringLiteral("width"), 1920},
            {QStringLiteral("height"), 1080},
            {QStringLiteral("tracks"), QJsonArray{}},
        };
        const auto loadedParsed = drift::Project::fromJson(root);
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.background().kind, drift::BackgroundKind::Color);
        QCOMPARE(loaded.background().color, QColor(Qt::black));
    }
}

// Each legacy branch of the project core types is a slice over the generic document; they rewrite an
// old shape into the current one, and running one again changes nothing.
// The meta writes exactly what the hand-written QJsonObject code did.
void CoreTest::fadeSerializationAndMultiplier()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("fade-clip");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.fadeInUs = drift::secondsToUs(1.0);
    clip.fadeOutUs = drift::secondsToUs(2.0);
    clip.fadeInCurve = drift::FadeCurve::Linear;
    clip.fadeOutCurve = drift::FadeCurve::EqualPower;
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks()[0].clips[0];
    QCOMPARE(c.fadeInUs, drift::secondsToUs(1.0));
    QCOMPARE(c.fadeOutUs, drift::secondsToUs(2.0));
    QCOMPARE(c.fadeInCurve, drift::FadeCurve::Linear);
    QCOMPARE(c.fadeOutCurve, drift::FadeCurve::EqualPower);

    // Linear ramp in: at the very edge gain is 0, at the fade midpoint 0.5, and
    // fully present between the fades. Fade-out has its own curve.
    QCOMPARE(c.fadeMultiplier(c.timelineStart), 0.0);
    QVERIFY(qAbs(c.fadeMultiplier(c.timelineStart + drift::secondsToUs(0.5)) - 0.5) < 1e-6);
    QVERIFY(qAbs(c.fadeMultiplier(c.timelineStart + drift::secondsToUs(1.5)) - 1.0) < 1e-6);
    QVERIFY(qAbs(c.fadeMultiplier(c.timelineEnd() - drift::secondsToUs(1.0)) - 0.5) > 1e-3);
    QVERIFY(qAbs(c.fadeMultiplier(c.timelineEnd() - drift::secondsToUs(1.0))
                 - drift::shapedProgress(0.5, drift::FadeCurve::EqualPower, {})) < 1e-6);

    // Presets must diverge early in the fade so Smooth / Natural are audible and visible.
    // (Smoothstep equals Linear at t=0.5, so sample at quarter-fade.)
    drift::Clip smooth = c;
    smooth.fadeInCurve = drift::FadeCurve::Smooth;
    drift::Clip natural = c;
    natural.fadeInCurve = drift::FadeCurve::EqualPower;
    const drift::TimeUs earlyIn = c.timelineStart + drift::secondsToUs(0.25);
    const double linearEarly = c.fadeMultiplier(earlyIn);
    const double smoothEarly = smooth.fadeMultiplier(earlyIn);
    const double naturalEarly = natural.fadeMultiplier(earlyIn);
    QVERIFY(smoothEarly < linearEarly - 0.05);
    QVERIFY(naturalEarly > linearEarly + 0.05);

    // Custom shape round-trips and drives the multiplier.
    drift::Clip custom = c;
    custom.fadeInCurve = drift::FadeCurve::Custom;
    custom.fadeInShape.setPoints({QPointF(0.0, 0.0), QPointF(0.5, 0.25), QPointF(1.0, 1.0)});
    project.tracks()[0].clips[0] = custom;
    const auto customLoadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(customLoadedParsed.has_value(), customLoadedParsed ? "" : qPrintable(customLoadedParsed.error()));
    const drift::Project customLoaded = *customLoadedParsed;
    const drift::Clip &cc = customLoaded.tracks()[0].clips[0];
    QCOMPARE(cc.fadeInCurve, drift::FadeCurve::Custom);
    QVERIFY(!cc.fadeInShape.isEmpty());
    QCOMPARE(cc.fadeOutCurve, drift::FadeCurve::EqualPower);
    QCOMPARE(customLoaded.toJson().value(QStringLiteral("version")).toInt(),
             drift::Project::kCurrentVersion);
    const drift::TimeUs midIn = c.timelineStart + drift::secondsToUs(0.5);
    QVERIFY(qAbs(cc.fadeMultiplier(midIn) - 0.25) < 1e-6);

    // A clip with no fades is always fully present.
    drift::Clip plain;
    plain.timelineStart = 0;
    plain.timelineDuration = drift::secondsToUs(2.0);
    QCOMPARE(plain.fadeMultiplier(drift::secondsToUs(1.0)), 1.0);
}

void CoreTest::projectV29FadeMigration()
{
    const auto animJson = [](const QString &kind, double seconds, const QString &curve) {
        return QJsonObject{{QStringLiteral("kind"), kind},
                           {QStringLiteral("durationUs"), seconds * 1000000.0},
                           {QStringLiteral("curve"), curve}};
    };
    const auto clipJson = [&](const QString &id, const QString &type, const QJsonObject &fields) {
        QJsonObject o{{QStringLiteral("id"), id},
                      {QStringLiteral("type"), type},
                      {QStringLiteral("timelineStartUs"), 0},
                      {QStringLiteral("timelineDurationUs"), 10000000.0},
                      {QStringLiteral("srcInUs"), 0},
                      {QStringLiteral("srcOutUs"), 10000000.0}};
        for (auto it = fields.begin(); it != fields.end(); ++it)
            o.insert(it.key(), it.value());
        return o;
    };
    const auto load = [](int version, const QJsonArray &clips, drift::TrackType) {
        QJsonObject root{{QStringLiteral("version"), version},
                         {QStringLiteral("tracks"),
                          QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("video")},
                                                 {QStringLiteral("clips"), clips}}}}};
        const drift::Project project = drift::Project::fromJson(root).value();
        return project;
    };

    // Rule 1: legacy shared curve applies to both edges.
    {
        const drift::Project p = load(29, QJsonArray{clipJson(QStringLiteral("a"), QStringLiteral("shape"),
                                  {{QStringLiteral("fadeInUs"), 1000000}, {QStringLiteral("fadeOutUs"), 2000000},
                                   {QStringLiteral("fadeCurve"), QStringLiteral("linear")}})}, drift::TrackType::Video);
        const drift::Clip &c = p.tracks()[0].clips[0];
        QCOMPARE(c.fadeInCurve, drift::FadeCurve::Linear);
        QCOMPARE(c.fadeOutCurve, drift::FadeCurve::Linear);
        QCOMPARE(c.fadeInUs, drift::secondsToUs(1.0));
        QCOMPARE(c.fadeOutUs, drift::secondsToUs(2.0));
    }
    // Rule 2: a fade animation overrides the edge fade and empties the slot.
    {
        const drift::Project p = load(29, QJsonArray{clipJson(QStringLiteral("a"), QStringLiteral("shape"),
                                  {{QStringLiteral("fadeInUs"), 500000},
                                   {QStringLiteral("fadeCurve"), QStringLiteral("smooth")},
                                   {QStringLiteral("animIn"), animJson(QStringLiteral("fade"), 1.5, QStringLiteral("equalPower"))}})}, drift::TrackType::Video);
        const drift::Clip &c = p.tracks()[0].clips[0];
        QCOMPARE(c.fadeInUs, drift::secondsToUs(1.5));
        QCOMPARE(c.fadeInCurve, drift::FadeCurve::EqualPower);
        QCOMPARE(c.fadeOutCurve, drift::FadeCurve::Smooth);
        QVERIFY(c.animIn.isNone());
    }
    // Rule 3: motion on a visual clip becomes a matching fade where the edge had none.
    {
        const drift::Project p = load(29, QJsonArray{
            clipJson(QStringLiteral("a"), QStringLiteral("shape"),
                     {{QStringLiteral("animIn"), animJson(QStringLiteral("slideUp"), 0.8, QStringLiteral("linear"))},
                      {QStringLiteral("animOut"), animJson(QStringLiteral("bounce"), 0.8, QStringLiteral("smooth"))}}),
            clipJson(QStringLiteral("b"), QStringLiteral("shape"),
                     {{QStringLiteral("fadeInUs"), 300000},
                      {QStringLiteral("animIn"), animJson(QStringLiteral("pop"), 0.8, QStringLiteral("linear"))}})}, drift::TrackType::Video);
        const drift::Clip &a = p.tracks()[0].clips[0];
        QCOMPARE(a.animIn.kindId, QStringLiteral("slideUp"));
        QCOMPARE(a.fadeInUs, drift::secondsToUs(0.8));
        QCOMPARE(a.fadeInCurve, drift::FadeCurve::Linear);
        QCOMPARE(a.animOut.kindId, QStringLiteral("bounce"));
        QCOMPARE(a.fadeOutUs, drift::secondsToUs(0.2));
        const drift::Clip &b = p.tracks()[0].clips[1];
        QCOMPARE(b.fadeInUs, drift::secondsToUs(0.3));
        QCOMPARE(b.animIn.kindId, QStringLiteral("pop"));
    }
    // Version 30 files get no motion -> fade conversion, but a stray fade kind still moves.
    {
        const drift::Project p = load(30, QJsonArray{clipJson(QStringLiteral("a"), QStringLiteral("shape"),
                                  {{QStringLiteral("animIn"), animJson(QStringLiteral("slideUp"), 0.8, QStringLiteral("linear"))},
                                   {QStringLiteral("animOut"), animJson(QStringLiteral("fade"), 0.4, QStringLiteral("linear"))}})}, drift::TrackType::Video);
        const drift::Clip &c = p.tracks()[0].clips[0];
        QCOMPARE(c.fadeInUs, drift::TimeUs{0});
        QCOMPARE(c.animIn.kindId, QStringLiteral("slideUp"));
        QCOMPARE(c.fadeOutUs, drift::secondsToUs(0.4));
        QVERIFY(c.animOut.isNone());
    }
}

namespace {

struct OldLayout
{
    drift::KeyframeTrack<double> x;
    drift::KeyframeTrack<double> y;
    drift::KeyframeTrack<double> w;
    drift::KeyframeTrack<double> h;
    drift::KeyframeTrack<double> anchorX;
    drift::KeyframeTrack<double> anchorY;
};
drift::KeyframeTrack<double> linearKeys(std::initializer_list<std::pair<drift::TimeUs, double>> keys)
{
    drift::KeyframeTrack<double> track;
    for (const auto &key : keys)
        track.setKeyframe(key.first, key.second);
    return track;
}
// A version 30 document: a one-clip project whose layout keys are rewritten to the old rect names.
QJsonObject makeV30Project(drift::ClipType type, const drift::MediaAsset *asset, const OldLayout &old)
{
    drift::Project project;
    project.setResolution(1920, 1080);
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = type;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    if (asset)
        clip.assetId = project.addAsset(*asset);
    if (type == drift::ClipType::Text)
        clip.textContent = QStringLiteral("hello");
    project.tracks()[0].clips.append(clip);

    QJsonObject json = project.toJson();
    json.insert(QStringLiteral("version"), 30);
    QJsonArray tracks = json.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
    QJsonObject clipJson = clips.at(0).toObject();
    for (const char *key : {"positionX", "positionY", "scaleX", "scaleY", "frameW", "frameH"})
        clipJson.remove(QLatin1String(key));
    const auto put = [&clipJson](const char *key, const drift::KeyframeTrack<double> &track) {
        clipJson.insert(QLatin1String(key), drift::keyframesToJson(track));
    };
    put("x", old.x);
    put("y", old.y);
    put("width", old.w);
    put("height", old.h);
    if (!old.anchorX.isEmpty())
        put("anchorX", old.anchorX);
    if (!old.anchorY.isEmpty())
        put("anchorY", old.anchorY);
    clips[0] = clipJson;
    track.insert(QStringLiteral("clips"), clips);
    tracks[0] = track;
    json.insert(QStringLiteral("tracks"), tracks);
    return json;
}
// Old box and 2D pivot (the box centre, or the anchor's px from the top-left when it is set) against
// the migrated clip's layout, at several clip-relative times.
void verifyV30Layout(const QJsonObject &json, const OldLayout &old, const QList<drift::TimeUs> &times)
{
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &clip = loaded.tracks().at(0).clips.at(0);
    const auto at = [](const drift::KeyframeTrack<double> &track, drift::TimeUs t, double fallback) {
        return track.isEmpty() ? fallback : track.evaluateAt(t);
    };
    for (const drift::TimeUs t : times) {
        const double w = at(old.w, t, 1920.0);
        const double h = at(old.h, t, 1080.0);
        const QRectF box(at(old.x, t, 0.0), at(old.y, t, 0.0), w, h);
        const QPointF pivot(box.x() + at(old.anchorX, t, w / 2.0), box.y() + at(old.anchorY, t, h / 2.0));
        const drift::ClipLayout layout = drift::clipLayoutAt(clip, t, QSizeF(1920, 1080));
        QVERIFY(qAbs(layout.box().x() - box.x()) < 1e-6);
        QVERIFY(qAbs(layout.box().y() - box.y()) < 1e-6);
        QVERIFY(qAbs(layout.box().width() - box.width()) < 1e-6);
        QVERIFY(qAbs(layout.box().height() - box.height()) < 1e-6);
        QVERIFY(qAbs(layout.pivot().x() - pivot.x()) < 1e-6);
        QVERIFY(qAbs(layout.pivot().y() - pivot.y()) < 1e-6);
    }
}
drift::MediaAsset videoAsset(int width, int height)
{
    drift::MediaAsset asset;
    asset.name = QStringLiteral("m.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/tmp/m.mp4");
    asset.width = width;
    asset.height = height;
    asset.durationUs = drift::secondsToUs(10.0);
    return asset;
}
} // namespace

void CoreTest::layoutMigrationV30Static()
{
    OldLayout old;
    old.x = linearKeys({{0, 100.0}});
    old.y = linearKeys({{0, 50.0}});
    old.w = linearKeys({{0, 400.0}});
    old.h = linearKeys({{0, 300.0}});
    const drift::MediaAsset asset = videoAsset(1000, 1000);
    verifyV30Layout(makeV30Project(drift::ClipType::Video, &asset, old), old, {0, drift::secondsToUs(1.0)});
    const drift::Project loaded = drift::Project::fromJson(makeV30Project(drift::ClipType::Video, &asset, old)).value();
    const drift::Clip &clip = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(clip.frameW, 1080.0);
    QCOMPARE(clip.frameH, 1080.0);
    QVERIFY(clip.anchorX.isEmpty());
}

void CoreTest::layoutMigrationV30LinearKeys()
{
    const drift::TimeUs end = drift::secondsToUs(2.0);
    OldLayout old;
    old.x = linearKeys({{0, 0.0}, {end, 800.0}});
    old.y = linearKeys({{0, 100.0}, {end, 300.0}});
    old.w = linearKeys({{0, 400.0}, {end, 800.0}});
    old.h = linearKeys({{0, 300.0}, {end, 600.0}});
    const drift::MediaAsset asset = videoAsset(1920, 1080);
    verifyV30Layout(makeV30Project(drift::ClipType::Video, &asset, old), old,
                    {0, drift::secondsToUs(0.5), drift::secondsToUs(1.0), end, drift::secondsToUs(3.0)});
}

void CoreTest::layoutMigrationV30EmptyLayoutMediaAspect()
{
    const OldLayout old;
    const drift::MediaAsset asset = videoAsset(1000, 500);
    const QJsonObject json = makeV30Project(drift::ClipType::Video, &asset, old);
    verifyV30Layout(json, old, {0, drift::secondsToUs(2.0)});
    const drift::Project loaded = drift::Project::fromJson(json).value();
    const drift::Clip &clip = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(clip.frameW, 1920.0);
    QCOMPARE(clip.frameH, 960.0);
    QVERIFY(clip.positionX.isEmpty());
    QVERIFY(clip.scaleX.isEmpty());
    QCOMPARE(clip.scaleY.evaluateAt(0), 1080.0 / 960.0);
}

void CoreTest::layoutMigrationV30ExplicitAnchor()
{
    const drift::TimeUs end = drift::secondsToUs(2.0);
    const drift::MediaAsset asset = videoAsset(1920, 1080);
    const auto with3d = [](QJsonObject json) {
        QJsonArray tracks = json.value(QStringLiteral("tracks")).toArray();
        QJsonObject track = tracks.at(0).toObject();
        QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
        QJsonObject clipJson = clips.at(0).toObject();
        clipJson.insert(QStringLiteral("layer3d"), true);
        clips[0] = clipJson;
        track.insert(QStringLiteral("clips"), clips);
        tracks[0] = track;
        json.insert(QStringLiteral("tracks"), tracks);
        return json;
    };

    OldLayout fixed;
    fixed.x = linearKeys({{0, 100.0}, {end, 500.0}});
    fixed.y = linearKeys({{0, 200.0}});
    fixed.w = linearKeys({{0, 400.0}});
    fixed.h = linearKeys({{0, 300.0}});
    fixed.anchorX = linearKeys({{0, 100.0}});
    fixed.anchorY = linearKeys({{0, 50.0}});
    verifyV30Layout(with3d(makeV30Project(drift::ClipType::Video, &asset, fixed)), fixed,
                    {0, drift::secondsToUs(0.5), drift::secondsToUs(1.0), end});

    OldLayout resized = fixed;
    resized.x = linearKeys({{0, 100.0}});
    resized.w = linearKeys({{0, 400.0}, {end, 800.0}});
    resized.h = linearKeys({{0, 300.0}, {end, 600.0}});
    verifyV30Layout(with3d(makeV30Project(drift::ClipType::Video, &asset, resized)), resized, {0, end});
}

void CoreTest::layoutMigrationV30Text()
{
    OldLayout old;
    old.x = linearKeys({{0, 0.0}});
    old.y = linearKeys({{0, 378.0}});
    old.w = linearKeys({{0, 1920.0}});
    old.h = linearKeys({{0, 324.0}});
    const QJsonObject json = makeV30Project(drift::ClipType::Text, nullptr, old);
    verifyV30Layout(json, old, {0, drift::secondsToUs(2.0)});
    const drift::Project loaded = drift::Project::fromJson(json).value();
    const drift::Clip &clip = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(clip.frameW, 0.0);
    QCOMPARE(clip.frameH, 324.0);
    QCOMPARE(clip.scaleX.evaluateAt(0), 1.0);
    QCOMPARE(clip.positionY.evaluateAt(0), 540.0);
}

void CoreTest::layoutV31RoundTrip()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Image;
    clip.frameW = 800.0;
    clip.frameH = 450.0;
    clip.positionX.setKeyframe(0, 100.0);
    clip.positionX.setKeyframe(drift::secondsToUs(1.0), 300.0);
    clip.positionY.setKeyframe(0, 200.0);
    clip.scaleX.setKeyframe(0, 1.5);
    clip.scaleY.setKeyframe(0, 0.5);
    clip.anchorX.setKeyframe(0, 10.0);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const QJsonObject clipJson = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                     .value(QStringLiteral("clips")).toArray().at(0).toObject();
    QVERIFY(!clipJson.contains(QStringLiteral("x")));
    QVERIFY(!clipJson.contains(QStringLiteral("width")));
    QCOMPARE(clipJson.value(QStringLiteral("frameW")).toDouble(), 800.0);

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &back = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(back.frameW, 800.0);
    QCOMPARE(back.frameH, 450.0);
    QCOMPARE(back.positionX.keyframes().size(), 2);
    QCOMPARE(back.positionX.evaluateAt(drift::secondsToUs(1.0)), 300.0);
    QCOMPARE(back.positionY.evaluateAt(0), 200.0);
    QCOMPARE(back.scaleX.evaluateAt(0), 1.5);
    QCOMPARE(back.scaleY.evaluateAt(0), 0.5);
    QCOMPARE(back.anchorX.evaluateAt(0), 10.0);
    QVERIFY(back.anchorY.isEmpty());
}

// A canvas resize must not move or rescale anything: clips that relied on the
// implicit full-canvas size get that size frozen, so they overflow the smaller
// frame instead of shrinking with it.
void CoreTest::rebaseClipLayoutFreezesImplicitSize()
{
    drift::Project project;
    project.setResolution(1920, 1080);

    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip implicitSize; // no transform keyframes at all
    implicitSize.type = drift::ClipType::Video;
    track.clips.append(implicitSize);

    drift::Clip explicitSize;
    explicitSize.type = drift::ClipType::Image;
    explicitSize.frameW = 640.0;
    explicitSize.frameH = 360.0;
    explicitSize.positionX.setKeyframe(0, 420.0);
    explicitSize.positionY.setKeyframe(0, 230.0);
    track.clips.append(explicitSize);

    drift::Clip audio; // audio carries no layout; must be left alone
    audio.type = drift::ClipType::Audio;
    track.clips.append(audio);

    project.tracks().clear(); // drop the default timeline; this test owns the document
    project.tracks().append(track);

    // Crop to a 1520x1080 window starting 400px in from the left.
    drift::rebaseClipLayout(project, 1920, 1080, 1520, 1080, 400.0, 0.0);
    project.setResolution(1520, 1080);

    const drift::Track &out = project.tracks().at(0);

    // The implicit clip keeps its original 1920x1080 footprint and is pushed
    // left by the crop origin, so it now overflows both sides of the frame.
    QCOMPARE(out.clips.at(0).frameW, 1920.0);
    QCOMPARE(out.clips.at(0).frameH, 1080.0);
    QCOMPARE(drift::clipLayoutAt(out.clips.at(0), 0, QSizeF(1520, 1080)).box(),
             QRectF(-400.0, 0.0, 1920.0, 1080.0));
    QVERIFY(out.clips.at(0).positionY.isEmpty());

    // Explicit sizes are untouched; only the position shifts.
    QCOMPARE(out.clips.at(1).frameW, 640.0);
    QCOMPARE(out.clips.at(1).frameH, 360.0);
    QCOMPARE(drift::clipLayoutAt(out.clips.at(1), 0, QSizeF(1520, 1080)).box(),
             QRectF(-300.0, 50.0, 640.0, 360.0));

    QCOMPARE(out.clips.at(2).frameW, 0.0);
    QVERIFY(out.clips.at(2).positionX.isEmpty());
}

// Animated positions must shift wholesale, so the motion path is preserved
// relative to the content rather than being flattened to one value.
void CoreTest::rebaseClipLayoutShiftsKeyframedPosition()
{
    drift::Project project;
    project.setResolution(1920, 1080);

    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.positionX.setKeyframe(0, 0.0);
    clip.positionX.setKeyframe(drift::secondsToUs(2.0), 800.0);
    clip.positionY.setKeyframe(0, 200.0);
    track.clips.append(clip);

    project.tracks().clear(); // drop the default timeline; this test owns the document
    project.tracks().append(track);

    drift::rebaseClipLayout(project, 1920, 1080, 1920, 1080, 120.0, 60.0);

    const drift::Clip &out = project.tracks().at(0).clips.at(0);
    QCOMPARE(out.positionX.keyframes().size(), 2);
    QCOMPARE(out.positionX.evaluateAt(0), -120.0);
    QCOMPARE(out.positionX.evaluateAt(drift::secondsToUs(2.0)), 680.0);
    QCOMPARE(out.positionY.evaluateAt(0), 140.0);

    // A muted animation stays muted after the shift.
    project.tracks()[0].clips[0].positionX.setEnabled(false);
    drift::rebaseClipLayout(project, 1920, 1080, 1920, 1080, 10.0, 0.0);
    QVERIFY(!project.tracks().at(0).clips.at(0).positionX.enabled());
}

void CoreTest::transformLayerRoundTrips()
{
    drift::Project project;
    project.tracks().clear();
    drift::Track layer{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    layer.id = QStringLiteral("layer");
    layer.adjustmentScope = drift::AdjustmentScope::Range;
    layer.spanEndTrackId = QStringLiteral("v2");
    drift::Clip transform;
    transform.id = QStringLiteral("tf");
    transform.type = drift::ClipType::Adjustment;
    transform.adjustmentKind = drift::AdjustmentKind::Transform;
    transform.timelineDuration = drift::secondsToUs(5.0);
    transform.scaleX.setKeyframe(0, 0.5);
    transform.rotation.setKeyframe(0, 15.0);
    layer.clips.append(transform);
    QVERIFY(layer.acceptsClip(transform));
    // Its box shows the whole canvas, so a canvas resize scales it like a composite's.
    QVERIFY(drift::clipBoxIsCanvasReferenced(transform));
    project.tracks().append(layer);
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.id = QStringLiteral("v1");
    drift::Track v2{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v2.id = QStringLiteral("v2");
    project.tracks().append(v1);
    project.tracks().append(v2);
    drift::Track effects{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(!effects.acceptsClip(transform));

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(),
             drift::Project::kCurrentVersion);
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Track &loadedLayer = loaded.tracks().at(0);
    QVERIFY(loadedLayer.isTransformLayer());
    QCOMPARE(loadedLayer.spanEndTrackId, QStringLiteral("v2"));
    const drift::Clip &loadedClip = loadedLayer.clips.at(0);
    QCOMPARE(loadedClip.adjustmentKind, drift::AdjustmentKind::Transform);
    QCOMPARE(loadedClip.scaleX.evaluateAt(0), 0.5);
    QCOMPARE(loadedClip.rotation.evaluateAt(0), 15.0);
    QVERIFY(!json.value(QStringLiteral("tracks")).toArray().at(1).toObject().contains(QStringLiteral("spanEndTrackId")));
}

void CoreTest::lightLayerRoundTripsAndNormalizes()
{
    drift::Project project;
    project.tracks().clear();
    drift::Track graphics;
    graphics.id = QStringLiteral("g");
    graphics.type = drift::TrackType::Shape;
    drift::Clip model;
    model.id = QStringLiteral("model");
    model.type = drift::ClipType::Model3d;
    model.timelineDuration = drift::secondsToUs(5.0);
    graphics.clips.append(model);
    project.tracks().append(graphics);
    project.ensureTrackIds();

    // The settings are off and unwritten by default.
    const auto clipJson = [](const drift::Project &p, int track, int clip = 0) {
        return p.toJson().value(QStringLiteral("tracks")).toArray().at(track).toObject()
            .value(QStringLiteral("clips")).toArray().at(clip).toObject();
    };
    QCOMPARE(project.tracks().at(0).clips.at(0).sceneLighting, drift::SceneLighting::Off);
    QCOMPARE(project.tracks().at(0).clips.at(0).sceneToneMap, drift::SceneToneMap::None);
    QCOMPARE(project.tracks().at(0).clips.at(0).sceneExposure, 1.0);
    for (const char *key : {"light", "sceneLighting", "castShadow", "sceneToneMap", "sceneExposure"})
        QVERIFY2(!clipJson(project, 0).contains(QLatin1String(key)), key);

    // A project of the version before lights differs from its new self in the version alone. Loaded
    // once first, which fills in the fade shapes a clip built by hand leaves empty.
    QJsonObject old = drift::Project::fromJson(project.toJson()).value().toJson();
    old[QStringLiteral("version")] = 56;
    const auto migrated = drift::Project::fromJson(old);
    QVERIFY(migrated.has_value());
    QJsonObject saved = migrated->toJson();
    QCOMPARE(saved.value(QStringLiteral("version")).toInt(), 57);
    saved[QStringLiteral("version")] = 56;
    QCOMPARE(saved, old);

    QCOMPARE(drift::insertLightTrack(project.tracks()), 0);
    const drift::Track &lightTrack = project.tracks().at(0);
    QVERIFY(lightTrack.isLightLayer() && !lightTrack.isTransformLayer() && !lightTrack.isCameraLayer());
    drift::Clip light = drift::makeLightClip(0, drift::secondsToUs(5.0));
    QVERIFY(drift::isLightClip(light) && light.aimAtTarget);
    QVERIFY(lightTrack.acceptsClip(light));
    QVERIFY(!lightTrack.acceptsClip(drift::makeCameraClip(0, 1000)));
    QVERIFY(!lightTrack.acceptsClip(drift::makeTransformClip(0, 1000)));
    drift::Track effects;
    effects.type = drift::TrackType::Adjustment;
    QVERIFY(!effects.acceptsClip(light));

    // Defaults leave the keyed values out.
    project.tracks()[0].clips.append(light);
    const QJsonObject bare = clipJson(project, 0).value(QStringLiteral("light")).toObject();
    QCOMPARE(bare.value(QStringLiteral("type")).toString(), QStringLiteral("spot"));
    QVERIFY(!bare.contains(QStringLiteral("intensity")) && !bare.contains(QStringLiteral("cone")));

    drift::Clip &edited = project.tracks()[0].clips[0];
    edited.light.type = drift::LightType::Directional;
    edited.light.color = QColor(10, 20, 30);
    edited.light.intensity.setKeyframe(0, 2.0);
    edited.light.intensity.setKeyframe(drift::secondsToUs(1.0), 4.0);
    edited.light.range.setStaticValue(500.0);
    edited.light.cone.setStaticValue(35.0);
    edited.light.castsShadow = false;
    edited.light.shadowArea = 1200.0;
    project.tracks()[1].clips[0].sceneLighting = drift::SceneLighting::Replace;
    project.tracks()[1].clips[0].castShadow = false;
    project.tracks()[1].clips[0].sceneToneMap = drift::SceneToneMap::Agx;
    project.tracks()[1].clips[0].sceneExposure = 2.5;
    project.ensureTrackIds();
    QCOMPARE(project.tracks().at(0).number, 1);
    QCOMPARE(drift::trackDefaultLabel(project.tracks().at(0)), QStringLiteral("Light 1"));

    const auto parsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    QCOMPARE(drift::Project::fromJson(parsed->toJson()).value().toJson(), parsed->toJson());
    QVERIFY(parsed->tracks().at(0).isLightLayer());
    const drift::LightSource &back = parsed->tracks().at(0).clips.at(0).light;
    QCOMPARE(back.type, drift::LightType::Directional);
    QCOMPARE(back.color, QColor(10, 20, 30));
    QCOMPARE(back.intensity.evaluateAt(drift::secondsToUs(1.0)), 4.0);
    QCOMPARE(back.range.staticValue(), 500.0);
    QCOMPARE(back.cone.staticValue(), 35.0);
    QVERIFY(!back.castsShadow);
    QCOMPARE(back.shadowArea, 1200.0);
    QCOMPARE(parsed->tracks().at(1).clips.at(0).sceneLighting, drift::SceneLighting::Replace);
    QVERIFY(!parsed->tracks().at(1).clips.at(0).castShadow);
    QCOMPARE(parsed->tracks().at(1).clips.at(0).sceneToneMap, drift::SceneToneMap::Agx);
    QCOMPARE(parsed->tracks().at(1).clips.at(0).sceneExposure, 2.5);
    QCOMPARE(clipJson(project, 1).value(QStringLiteral("sceneToneMap")).toString(), QStringLiteral("agx"));
    // An exposure written by hand past the range is held to it.
    QJsonObject bright = project.toJson();
    {
        QJsonArray tracks = bright.value(QStringLiteral("tracks")).toArray();
        QJsonObject track = tracks.at(1).toObject();
        QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
        QJsonObject clip = clips.at(0).toObject();
        clip[QStringLiteral("sceneExposure")] = 40.0;
        clips[0] = clip;
        track[QStringLiteral("clips")] = clips;
        tracks[1] = track;
        bright[QStringLiteral("tracks")] = tracks;
    }
    QCOMPARE(drift::Project::fromJson(bright).value().tracks().at(1).clips.at(0).sceneExposure, drift::kMaxSceneExposure);

    // The light's keys belong to the clip like any other: they show as key times and move with a split.
    QVERIFY(drift::clipKeyTimes(project.tracks().at(0).clips.at(0)).contains(drift::secondsToUs(1.0)));

    // Unlike cameras, several light tracks and lights that overlap are left alone.
    drift::Project several = *parsed;
    drift::insertLightTrack(several.tracks());
    several.tracks()[0].clips.append(drift::makeLightClip(0, drift::secondsToUs(5.0)));
    several.ensureTrackIds();
    const QString hash = several.contentHash();
    drift::normalizeLightLayers(several.tracks());
    QCOMPARE(several.contentHash(), hash);
    QCOMPARE(drift::trackDefaultLabel(several.tracks().at(0)), QStringLiteral("Light 2"));

    // An adjustment track holding lights alone becomes a light track where it stands.
    drift::Project stray = *parsed;
    drift::Track standalone;
    standalone.id = QStringLiteral("fx");
    standalone.type = drift::TrackType::Adjustment;
    drift::Clip pinned = drift::makeLightClip(0, drift::secondsToUs(1.0));
    pinned.linkedClipId = QStringLiteral("model");
    standalone.clips.append(pinned);
    stray.tracks().append(standalone);
    drift::normalizeLightLayers(stray.tracks());
    QCOMPARE(stray.tracks().size(), 3);
    QVERIFY(stray.tracks().at(2).isLightLayer());
    QVERIFY(stray.tracks().at(2).clips.at(0).linkedClipId.isEmpty());

    // One among other clips moves to a light track on top, and the others off a light track.
    drift::Project mixed = *parsed;
    drift::Clip effect;
    effect.id = QStringLiteral("effect");
    effect.type = drift::ClipType::Adjustment;
    effect.timelineDuration = drift::secondsToUs(1.0);
    standalone.clips.append(effect);
    mixed.tracks().append(standalone);
    drift::Clip lost = effect;
    lost.id = QStringLiteral("lost");
    mixed.tracks()[0].clips.append(lost);
    drift::normalizeLightLayers(mixed.tracks());
    QCOMPARE(mixed.tracks().size(), 5);
    QVERIFY(mixed.tracks().at(0).isLightLayer());
    QCOMPARE(mixed.tracks().at(0).clips.at(0).id, pinned.id);
    QVERIFY(mixed.tracks().at(1).isLightLayer());
    QCOMPARE(mixed.tracks().at(1).clips.size(), 1);
    QCOMPARE(mixed.tracks().at(2).clips.at(0).id, QStringLiteral("lost"));
    QCOMPARE(mixed.tracks().at(4).clips.size(), 1);
    QCOMPARE(mixed.tracks().at(4).clips.at(0).id, QStringLiteral("effect"));
}

void CoreTest::environmentClipRoundTripsAndNormalizes()
{
    drift::Project project;
    project.tracks().clear();
    drift::insertLightTrack(project.tracks());
    const drift::Clip bare = drift::makeEnvironmentClip(0, drift::secondsToUs(5.0));
    QVERIFY(drift::isEnvironmentClip(bare) && !drift::isLightClip(bare));
    QVERIFY(project.tracks().at(0).acceptsClip(bare));
    drift::Track effects;
    effects.type = drift::TrackType::Adjustment;
    QVERIFY(!effects.acceptsClip(bare));

    project.tracks()[0].clips.append(bare);
    const auto written = [](const drift::Project &p) {
        return p.toJson().value(QStringLiteral("tracks")).toArray().at(0).toObject()
            .value(QStringLiteral("clips")).toArray().at(0).toObject();
    };
    QCOMPARE(written(project).value(QStringLiteral("adjustmentKind")).toString(), QStringLiteral("environment"));
    QJsonObject light = written(project).value(QStringLiteral("light")).toObject();
    QVERIFY(!light.contains(QStringLiteral("rig")) && !light.contains(QStringLiteral("rotation")));

    drift::Clip &edited = project.tracks()[0].clips[0];
    edited.light.rig = drift::EnvironmentRig::ThreePoint;
    edited.light.intensity.setStaticValue(0.5);
    edited.light.rotation.setKeyframe(0, 0.0);
    edited.light.rotation.setKeyframe(drift::secondsToUs(2.0), 90.0);
    project.ensureTrackIds();
    QCOMPARE(written(project).value(QStringLiteral("light")).toObject().value(QStringLiteral("rig")).toString(),
             QStringLiteral("threePoint"));
    const auto parsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    const drift::Clip &back = parsed->tracks().at(0).clips.at(0);
    QVERIFY(parsed->tracks().at(0).isLightLayer() && drift::isEnvironmentClip(back));
    QCOMPARE(back.light.rig, drift::EnvironmentRig::ThreePoint);
    QCOMPARE(back.light.intensity.staticValue(), 0.5);
    QCOMPARE(back.light.rotation.evaluateAt(drift::secondsToUs(1.0)), 45.0);
    QCOMPARE(drift::Project::fromJson(parsed->toJson()).value().toJson(), parsed->toJson());
    QVERIFY(drift::clipKeyTimes(back).contains(drift::secondsToUs(2.0)));

    // It shares the light tracks: at home beside a light, and lifted onto one from anywhere else.
    drift::Project mixed = *parsed;
    mixed.tracks()[0].clips.append(drift::makeLightClip(drift::secondsToUs(5.0), drift::secondsToUs(1.0)));
    const QString hash = mixed.contentHash();
    drift::normalizeLightLayers(mixed.tracks());
    QCOMPARE(mixed.contentHash(), hash);
    effects.id = QStringLiteral("fx");
    drift::Clip effect;
    effect.id = QStringLiteral("effect");
    effect.type = drift::ClipType::Adjustment;
    effects.clips = {effect, bare};
    mixed.tracks().append(effects);
    drift::normalizeLightLayers(mixed.tracks());
    QCOMPARE(mixed.tracks().size(), 3);
    QVERIFY(mixed.tracks().at(0).isLightLayer());
    QCOMPARE(mixed.tracks().at(0).clips.at(0).id, bare.id);
    QCOMPARE(mixed.tracks().at(2).clips.size(), 1);
}

void CoreTest::cameraLayerRoundTripsAndNormalizes()
{
    drift::Project project;
    project.tracks().clear();
    const int track = drift::insertCameraTrack(project.tracks());
    QCOMPARE(track, 0);
    QVERIFY(project.tracks().at(0).isCameraLayer());
    // A camera is not a transform layer, and must not be mistaken for one — they share the
    // Adjustment track type and would otherwise both answer to the span machinery.
    QVERIFY(!project.tracks().at(0).isTransformLayer());
    QCOMPARE(drift::transformSpanEndIndex(project.tracks(), 0), -1);

    drift::Clip camera = drift::makeCameraClip(0, drift::secondsToUs(5.0));
    QVERIFY(drift::isCameraClip(camera));
    camera.positionX.setKeyframe(0, 0.0);
    camera.positionX.setKeyframe(drift::secondsToUs(2.0), 120.0);
    camera.rotationY.setKeyframe(0, 15.0);
    camera.perspective.setKeyframe(0, 900.0);
    QVERIFY(project.tracks().at(0).acceptsClip(camera));
    project.tracks()[0].clips.append(camera);

    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.id = QStringLiteral("v1");
    project.tracks().append(v1);
    project.ensureTrackIds();

    // A camera clip belongs on a camera track and nowhere else.
    drift::Track effects{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(!effects.acceptsClip(camera));
    drift::Track range{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    range.adjustmentScope = drift::AdjustmentScope::Range;
    QVERIFY(!range.acceptsClip(camera));

    // Round-trip, including the keyframes the camera animates through.
    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const int loadedTrack = drift::cameraTrackIndex(loaded.tracks());
    QCOMPARE(loadedTrack, 0);
    QCOMPARE(loaded.tracks().at(loadedTrack).clips.size(), 1);
    const drift::Clip &back = loaded.tracks().at(loadedTrack).clips.constFirst();
    QVERIFY(drift::isCameraClip(back));
    QCOMPARE(back.positionX.evaluateAt(drift::secondsToUs(2.0)), 120.0);
    QCOMPARE(back.rotationY.evaluateAt(0), 15.0);
    QCOMPARE(back.perspective.evaluateAt(0), 900.0);

    // cameraClipAt is what the compositor asks, so it has to agree about the clip's extent.
    QVERIFY(drift::cameraClipAt(loaded.tracks(), 0) != nullptr);
    QVERIFY(drift::cameraClipAt(loaded.tracks(), drift::secondsToUs(4.9)) != nullptr);
    QVERIFY(drift::cameraClipAt(loaded.tracks(), drift::secondsToUs(5.5)) == nullptr);

    // A hidden camera track is bypassed, as a hidden transform layer is.
    drift::Project hidden = loaded;
    hidden.tracks()[0].hidden = true;
    QVERIFY(drift::cameraClipAt(hidden.tracks(), 0) == nullptr);
    // So is a disabled clip.
    drift::Project disabled = loaded;
    disabled.tracks()[0].clips[0].enabled = false;
    QVERIFY(drift::cameraClipAt(disabled.tracks(), 0) == nullptr);

    // Two camera tracks collapse to one, keeping every clip.
    drift::Project doubled = loaded;
    const int second = drift::insertCameraTrack(doubled.tracks());
    doubled.tracks()[second].clips.append(
        drift::makeCameraClip(drift::secondsToUs(6.0), drift::secondsToUs(2.0)));
    drift::normalizeCameraLayers(doubled.tracks());
    int cameraTracks = 0;
    for (const drift::Track &t : doubled.tracks())
        cameraTracks += t.isCameraLayer() ? 1 : 0;
    QCOMPARE(cameraTracks, 1);
    QCOMPARE(doubled.tracks().at(drift::cameraTrackIndex(doubled.tracks())).clips.size(), 2);

    // A camera clip left on an ordinary track is moved onto the camera track, not dropped.
    drift::Project stray = loaded;
    stray.tracks()[1].clips.append(
        drift::makeCameraClip(drift::secondsToUs(8.0), drift::secondsToUs(1.0)));
    drift::normalizeCameraLayers(stray.tracks());
    QCOMPARE(stray.tracks().at(1).clips.size(), 0);
    QCOMPARE(stray.tracks().at(drift::cameraTrackIndex(stray.tracks())).clips.size(), 2);

    // ...and with no camera track at all, one is made for it.
    drift::Project orphan;
    orphan.tracks().clear();
    orphan.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    orphan.tracks()[0].clips.append(drift::makeCameraClip(0, drift::secondsToUs(1.0)));
    orphan.ensureTrackIds();
    drift::normalizeCameraLayers(orphan.tracks());
    QVERIFY(drift::cameraTrackIndex(orphan.tracks()) >= 0);
    QCOMPARE(orphan.tracks().at(drift::cameraTrackIndex(orphan.tracks())).clips.size(), 1);

    // Overlapping cameras would make "the camera now" ambiguous, so the earlier one is trimmed
    // back to where the next begins.
    drift::Project overlapping = loaded;
    overlapping.tracks()[0].clips.append(
        drift::makeCameraClip(drift::secondsToUs(2.0), drift::secondsToUs(5.0)));
    drift::normalizeCameraLayers(overlapping.tracks());
    const drift::Track &lane = overlapping.tracks().at(drift::cameraTrackIndex(overlapping.tracks()));
    QCOMPARE(lane.clips.size(), 2);
    QCOMPARE(lane.clips.at(0).timelineEnd(), lane.clips.at(1).timelineStart);
    QCOMPARE(lane.clips.at(0).timelineEnd(), drift::secondsToUs(2.0));

    // A non-camera clip on the camera track is lifted off onto a track of its own.
    drift::Project mixed = loaded;
    drift::Clip image;
    image.id = QStringLiteral("img");
    image.type = drift::ClipType::Image;
    image.timelineDuration = drift::secondsToUs(1.0);
    mixed.tracks()[0].clips.append(image);
    drift::normalizeCameraLayers(mixed.tracks());
    const int lane2 = drift::cameraTrackIndex(mixed.tracks());
    for (const drift::Clip &clip : mixed.tracks().at(lane2).clips)
        QVERIFY(drift::isCameraClip(clip));
    bool imageSurvived = false;
    for (const drift::Track &t : mixed.tracks()) {
        for (const drift::Clip &clip : t.clips)
            imageSurvived = imageSurvived || clip.id == QStringLiteral("img");
    }
    QVERIFY(imageSurvived);

    // A project with no camera at all must not be touched by the pass.
    drift::Project untouched;
    const QString beforeHash = untouched.contentHash();
    drift::normalizeCameraLayers(untouched.tracks());
    QCOMPARE(untouched.contentHash(), beforeHash);
}

void CoreTest::trackDefaultLabelUsesTheNumber()
{
    drift::Track video{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    video.number = 3;
    QCOMPARE(drift::trackDefaultLabel(video), QStringLiteral("Video 3"));
    video.name = QStringLiteral("B-roll");
    QCOMPARE(drift::trackDefaultLabel(video), QStringLiteral("B-roll"));
    drift::Track transform{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    transform.adjustmentScope = drift::AdjustmentScope::Range;
    transform.number = 1;
    QCOMPARE(drift::trackDefaultLabel(transform), QStringLiteral("Transform 1"));
    drift::Track camera{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    camera.adjustmentScope = drift::AdjustmentScope::Camera;
    QCOMPARE(drift::trackDefaultLabel(camera), QStringLiteral("Camera"));
    drift::Track shape{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    shape.number = 2;
    QCOMPARE(drift::trackDefaultLabel(shape), QStringLiteral("Graphic 2"));
    // A nested lane is named after what it holds, as its row in the timeline is.
    drift::Track lane{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lane.adjustmentScope = drift::AdjustmentScope::ParentTrack;
    lane.parentTrackId = QStringLiteral("v");
    QCOMPARE(drift::trackDefaultLabel(lane), QStringLiteral("Effects"));
    drift::Clip mask;
    mask.type = drift::ClipType::Adjustment;
    mask.adjustmentKind = drift::AdjustmentKind::Mask;
    lane.clips = {mask};
    QCOMPARE(drift::trackDefaultLabel(lane), QStringLiteral("Mask"));
    lane.clips.first().adjustmentKind = drift::AdjustmentKind::AudioEffects;
    QCOMPARE(drift::trackDefaultLabel(lane), QStringLiteral("Audio FX"));

    // A label that changes shows in the change feed.
    drift::Project from;
    from.tracks() = {namedTrack(drift::TrackType::Video, QStringLiteral("v"))};
    from.tracks()[0].number = 1;
    drift::Project to = from;
    to.tracks()[0].number = 2;
    const drift::ProjectDiff diff = drift::diffProjects(from, to);
    QCOMPARE(diff.tracks.size(), 1);
    QCOMPARE(diff.tracks.first().fields, QStringList{QStringLiteral("number")});
}

// A canvas resize reaches every sequence, and a composite's box scales with the canvas it shows,
// so a point of nested content lands on the same spot of the (shifted) main frame as before.
void CoreTest::rebaseClipLayoutHoldsNestedContentStill()
{
    drift::Project project;
    project.setResolution(1920, 1080);

    drift::Track inner;
    inner.type = drift::TrackType::Video;
    drift::Clip nested;
    nested.type = drift::ClipType::Image;
    nested.positionX.setKeyframe(0, 500.0);
    nested.frameW = 400.0;
    inner.clips.append(nested);
    const QString sequenceId = project.addSequence({inner});

    drift::Track outer;
    outer.type = drift::TrackType::Video;
    drift::Clip identity;
    identity.type = drift::ClipType::Composite;
    identity.sequenceId = sequenceId;
    outer.clips.append(identity);
    drift::Clip placed = identity;
    placed.positionX.setKeyframe(0, 630.0);
    placed.positionY.setKeyframe(0, 450.0);
    placed.scaleX.setKeyframe(0, 0.5);
    placed.scaleY.setKeyframe(0, 720.0 / 1080.0);
    placed.rotation.setKeyframe(0, 30.0);
    placed.flipH = true;
    outer.clips.append(placed);
    project.tracks().clear();
    project.tracks().append(outer);

    const auto toMain = [](const drift::Clip &clip, double W, double H, QPointF q) {
        const drift::ClipLayout l = drift::clipLayoutAt(clip, 0, QSizeF(W, H));
        const double a = qDegreesToRadians(l.rotation);
        const double lx = l.scaleX * ((clip.flipH ? -1.0 : 1.0) * (q.x() - W / 2) + W / 2 - l.anchorX);
        const double ly = l.scaleY * ((clip.flipV ? -1.0 : 1.0) * (q.y() - H / 2) + H / 2 - l.anchorY);
        return QPointF(l.posX + std::cos(a) * lx - std::sin(a) * ly,
                       l.posY + std::sin(a) * lx + std::cos(a) * ly);
    };
    const QPointF q(700.0, 250.0);
    const QPointF origin(200.0, 100.0);
    const QPointF beforeIdentity = toMain(project.tracks().at(0).clips.at(0), 1920, 1080, q);
    const QPointF beforePlaced = toMain(project.tracks().at(0).clips.at(1), 1920, 1080, q);

    drift::rebaseClipLayout(project, 1920, 1080, 1000, 800, origin.x(), origin.y());
    project.setResolution(1000, 800);

    const drift::Clip &movedNested = project.sequenceTracks(sequenceId).at(0).clips.at(0);
    QCOMPARE(movedNested.positionX.evaluateAt(0), 300.0);
    QCOMPARE(movedNested.frameW, 400.0);

    const drift::Clip &identityAfter = project.tracks().at(0).clips.at(0);
    QVERIFY(identityAfter.scaleX.isEmpty());
    QVERIFY(identityAfter.scaleY.isEmpty());
    QVERIFY(identityAfter.positionX.isEmpty());
    const QPointF afterIdentity = toMain(identityAfter, 1000, 800, q - origin);
    QVERIFY(qAbs(afterIdentity.x() - (beforeIdentity.x() - origin.x())) < 1e-6);
    QVERIFY(qAbs(afterIdentity.y() - (beforeIdentity.y() - origin.y())) < 1e-6);

    const QPointF afterPlaced = toMain(project.tracks().at(0).clips.at(1), 1000, 800, q - origin);
    QVERIFY(qAbs(afterPlaced.x() - (beforePlaced.x() - origin.x())) < 1e-6);
    QVERIFY(qAbs(afterPlaced.y() - (beforePlaced.y() - origin.y())) < 1e-6);
}

namespace {

// A stack exercising everything the payload has to carry: two video effects, one of them
// disabled, a keyframed param with hand-dragged tangents, a corner key, a hold key, a track
// switched off, and an audio effect on the other side of the payload.
drift::EffectStackPreset sampleStack()
{
    drift::EffectStackPreset stack;
    stack.label = QStringLiteral("Neon grade");
    stack.sourceDurationUs = 2000000;

    drift::Effect blur;
    blur.name = QStringLiteral("gblur");
    blur.catalogId = QStringLiteral("blur.gaussian");
    blur.parameters.insert(QStringLiteral("sigma"), 8.5);
    blur.parameters.insert(QStringLiteral("wireframe"), true);
    blur.parameters.insert(QStringLiteral("shade"), QStringLiteral("#b03048"));

    drift::KeyframeTrack<double> sigma;
    drift::Keyframe<double> first;
    first.value = 0.0;
    first.outDx = 500000.0;
    first.outDy = 2.0;
    first.corner = true;
    sigma.setKeyframe(0, first);
    drift::Keyframe<double> mid;
    mid.value = 4.0;
    mid.hold = true;
    sigma.setKeyframe(1000000, mid);
    drift::Keyframe<double> last;
    last.value = 8.5;
    last.inDx = -500000.0;
    last.inDy = -2.0;
    sigma.setKeyframe(2000000, last);
    sigma.setEnabled(false);
    blur.paramKeyframes.insert(QStringLiteral("sigma"), sigma);
    stack.effects.append(blur);

    drift::Effect contrast;
    contrast.name = QStringLiteral("eq");
    contrast.catalogId = QStringLiteral("adjust.contrast");
    contrast.parameters.insert(QStringLiteral("contrast"), 1.4);
    contrast.enabled = false;
    stack.effects.append(contrast);

    drift::Effect echo;
    echo.name = QStringLiteral("Echo");
    echo.catalogId = QStringLiteral("space.echo");
    echo.parameters.insert(QStringLiteral("mix"), 0.35);
    stack.audioEffects.append(echo);

    return stack;
}
void compareEffects(const QList<drift::Effect> &got, const QList<drift::Effect> &want)
{
    QCOMPARE(got.size(), want.size());
    for (int i = 0; i < got.size(); ++i) {
        QCOMPARE(got.at(i).name, want.at(i).name);
        QCOMPARE(got.at(i).catalogId, want.at(i).catalogId);
        QCOMPARE(got.at(i).enabled, want.at(i).enabled);
        QCOMPARE(got.at(i).parameters, want.at(i).parameters);

        const auto &gotTracks = got.at(i).paramKeyframes;
        const auto &wantTracks = want.at(i).paramKeyframes;
        QCOMPARE(gotTracks.keys(), wantTracks.keys());
        for (auto it = wantTracks.constBegin(); it != wantTracks.constEnd(); ++it) {
            const drift::KeyframeTrack<double> &g = gotTracks.value(it.key());
            QCOMPARE(g.enabled(), it.value().enabled());
            QCOMPARE(g.keyframes().keys(), it.value().keyframes().keys());
            for (auto k = it.value().keyframes().constBegin();
                 k != it.value().keyframes().constEnd(); ++k) {
                QVERIFY(g.keyframes().value(k.key()) == k.value());
            }
        }
    }
}
} // namespace

// The payload is written to the system clipboard, exported to a file and stored in the library, so
// everything a user tuned has to survive a trip through JSON unchanged.
void CoreTest::effectStackJsonRoundTrip()
{
    const drift::EffectStackPreset stack = sampleStack();
    const QJsonObject object = drift::effectStackToJson(stack);

    QCOMPARE(object.value(QStringLiteral("drift")).toString(), QStringLiteral("effectStack"));
    QCOMPARE(object.value(QStringLiteral("version")).toInt(), 1);
    // An export carries no library id; only a stored preset does.
    QVERIFY(!object.contains(QStringLiteral("id")));

    const QByteArray json = QJsonDocument(object).toJson(QJsonDocument::Compact);
    const drift::EffectStackPreset back =
        drift::effectStackFromJson(QJsonDocument::fromJson(json).object());

    QCOMPARE(back.label, stack.label);
    QCOMPARE(back.sourceDurationUs, stack.sourceDurationUs);
    compareEffects(back.effects, stack.effects);
    compareEffects(back.audioEffects, stack.audioEffects);
}

// The marker check is what makes it safe to auto-detect a paste off the system clipboard, which is
// shared with every other application and usually holds prose. It must not regress.
void CoreTest::effectStackRejectsForeignPayloads()
{
    QVERIFY(drift::effectStackFromJson(QJsonObject{}).isEmpty());

    QJsonObject stripped = drift::effectStackToJson(sampleStack());
    QVERIFY(!drift::effectStackFromJson(stripped).isEmpty()); // control
    stripped.remove(QStringLiteral("drift"));
    QVERIFY(drift::effectStackFromJson(stripped).isEmpty());

    // A payload from a future build may carry fields this one would silently drop; pasting half a
    // stack is worse than pasting none.
    QJsonObject newer = drift::effectStackToJson(sampleStack());
    newer.insert(QStringLiteral("version"), 99);
    QVERIFY(drift::effectStackFromJson(newer).isEmpty());
}

void CoreTest::effectKeyframeRescaleIsProportional()
{
    const drift::EffectStackPreset stack = sampleStack();

    QList<drift::Effect> effects = stack.effects;
    drift::rescaleEffectKeyframes(effects, 2000000, 6000000);
    const drift::KeyframeTrack<double> &track =
        effects.first().paramKeyframes.value(QStringLiteral("sigma"));

    QCOMPARE(track.keyframes().keys(), (QList<drift::TimeUs>{0, 3000000, 6000000}));
    QCOMPARE(track.enabled(), false); // a track switched off must stay switched off

    // dx is microseconds on the same axis as the key time and scales with it; dy is in the
    // parameter's own units and must not move, or every ease flattens or exaggerates.
    const drift::Keyframe<double> first = track.keyframes().value(0);
    QCOMPARE(first.outDx, 1500000.0);
    QCOMPARE(first.outDy, 2.0);
    QCOMPARE(first.value, 0.0);
    QVERIFY(first.corner);
    QVERIFY(track.keyframes().value(3000000).hold);
    const drift::Keyframe<double> last = track.keyframes().value(6000000);
    QCOMPARE(last.inDx, -1500000.0);
    QCOMPARE(last.inDy, -2.0);

    // Degenerate and identity cases leave the stack alone.
    for (const QPair<drift::TimeUs, drift::TimeUs> &pair :
         QList<QPair<drift::TimeUs, drift::TimeUs>>{{0, 4000000}, {2000000, 0}, {2000000, 2000000}}) {
        QList<drift::Effect> untouched = stack.effects;
        drift::rescaleEffectKeyframes(untouched, pair.first, pair.second);
        compareEffects(untouched, stack.effects);
    }

    // A key past the source duration scales past the target rather than being clamped, matching
    // how a trim leaves keys sitting beyond the new edge.
    QList<drift::Effect> overhang = stack.effects;
    drift::rescaleEffectKeyframes(overhang, 1000000, 2000000);
    QCOMPARE(overhang.first().paramKeyframes.value(QStringLiteral("sigma")).keyframes().lastKey(),
             drift::TimeUs{4000000});
}

void CoreTest::userEffectPresetsRoundTrip()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestEffectPresets"));

    drift::EffectStackStore &store = drift::EffectStackStore::instance();
    QFile::remove(drift::EffectStackStore::storePath());
    store.reload();
    QVERIFY(store.presets().isEmpty());

    const drift::EffectStackPreset stack = sampleStack();
    QVERIFY(store.add(QStringLiteral("   "), stack).isEmpty());       // blank label
    QVERIFY(store.add(QStringLiteral("Empty"), {}).isEmpty());        // nothing to save

    const QString id = store.add(QStringLiteral("  Neon grade  "), stack);
    QVERIFY(!id.isEmpty());
    QVERIFY(drift::isUserEffectPresetId(id));

    store.reload();
    QCOMPARE(store.presets().size(), 1);
    const drift::EffectStackPreset stored = store.presets().first();
    QCOMPARE(stored.label, QStringLiteral("Neon grade")); // trimmed
    QCOMPARE(stored.sourceDurationUs, stack.sourceDurationUs);
    compareEffects(stored.effects, stack.effects);
    compareEffects(stored.audioEffects, stack.audioEffects);

    QVERIFY(store.rename(id, QStringLiteral("Neon night")));
    QVERIFY(!store.rename(QStringLiteral("user:nope"), QStringLiteral("Nothing")));
    QCOMPARE(store.presetForId(id)->label, QStringLiteral("Neon night"));

    // Re-importing your own export adds a copy rather than clobbering the original.
    const QString path = QDir(QDir::tempPath()).filePath(QStringLiteral("drift-stack.json"));
    QFile::remove(path);
    QVERIFY(store.exportToFile(id, path));
    const QString importedId = store.importFromFile(path);
    QVERIFY(!importedId.isEmpty());
    QVERIFY(importedId != id);
    QCOMPARE(store.presets().size(), 2);
    compareEffects(store.presetForId(importedId)->effects, stack.effects);
    QFile::remove(path);

    QVERIFY(store.remove(id));
    QVERIFY(!store.remove(id));
    store.reload();
    QCOMPARE(store.presets().size(), 1);
    QCOMPARE(store.presets().first().id, importedId);

    QFile::remove(drift::EffectStackStore::storePath());
    store.reload();
    QCoreApplication::setOrganizationName(org);
    QCoreApplication::setApplicationName(app);
    QStandardPaths::setTestModeEnabled(false);
}

void CoreTest::sourceLabAndGuideJsonUnchanged()
{
    const auto compact = [](const QJsonObject &object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); };

    const drift::SourceRange range{QStringLiteral("r"), 1000, 2000, 1, QStringLiteral("n"), QString()};
    QCOMPARE(compact(drift::toJson(range)), QByteArray(R"({"id":"r","inUs":1000,"name":"n","outUs":2000,"rating":1})"));
    QCOMPARE(drift::sourceRangeFromJson(drift::toJson(range)).value(), range);
    QJsonObject wildRange = drift::toJson(range);
    wildRange.insert(QStringLiteral("rating"), 5);
    QCOMPARE(drift::sourceRangeFromJson(wildRange).value().rating, 1);
    const drift::SourceMarker marker{QStringLiteral("m"), 5, QString(), QStringLiteral("x")};
    QCOMPARE(compact(drift::toJson(marker)), QByteArray(R"({"id":"m","note":"x","timeUs":5})"));
    QCOMPARE(drift::sourceMarkerFromJson(drift::toJson(marker)).value(), marker);

    drift::GuideSet set;
    set.id = QStringLiteral("s");
    set.name = QStringLiteral("n");
    drift::GuideItem line;
    line.id = QStringLiteral("v1");
    line.pos = 0.25;
    line.locked = true;
    drift::GuideItem rect;
    rect.id = QStringLiteral("r");
    rect.kind = drift::GuideKind::Rect;
    rect.color = QColor(255, 0, 0);
    rect.left = rect.top = rect.right = rect.bottom = 0.1;
    drift::GuideItem aspect;
    aspect.id = QStringLiteral("a");
    aspect.kind = drift::GuideKind::Aspect;
    aspect.aspectW = 4;
    aspect.aspectH = 5;
    set.items = {line, rect, aspect};
    QCOMPARE(compact(drift::guideSetToJson(set)),
             QByteArray(R"({"id":"s","items":[{"color":"#ffffff","id":"v1","kind":"v","locked":true,"opacity":0.5,"pos":0.25},)"
                        R"({"bottom":0.1,"color":"#ff0000","id":"r","kind":"rect","left":0.1,"opacity":0.5,"right":0.1,"top":0.1},)"
                        R"({"aspectH":5,"aspectW":4,"color":"#ffffff","id":"a","kind":"aspect","opacity":0.5}],"name":"n"})"));
    const drift::GuideSet back = drift::guideSetFromJson(drift::guideSetToJson(set)).value();
    QCOMPARE(back.items, set.items);
    QCOMPARE(drift::guideKindFromString(QStringLiteral("nonsense")), drift::GuideKind::Vertical);
    QCOMPARE(drift::guideKindToString(drift::GuideKind::Horizontal), QStringLiteral("h"));
}

namespace {

// Eight beats half a second apart from 1.0 s, bar 0 starting on the first.
drift::SourceRhythm steadyRhythm()
{
    drift::SourceRhythm rhythm;
    rhythm.source = {QStringLiteral("/media/song.wav"), 1234, 5678};
    drift::RhythmMap &map = rhythm.detected;
    map.rhythmic = true;
    map.bpm = 120.0;
    map.confidence = 0.8;
    map.beatsPerBar = 4;
    map.durationSeconds = 12.0;
    for (int i = 0; i < 8; ++i) {
        drift::RhythmBeat b;
        b.seconds = 1.0 + 0.5 * i;
        b.confidence = 0.9f;
        b.bar = i / 4;
        b.beatInBar = static_cast<qint8>(i % 4);
        b.salience = b.beatInBar == 0 ? 1.0f : 0.4f;
        map.beats.append(b);
    }
    map.beats[5].extrapolated = true;
    map.onsets = {{1.02, 0.5f}, {1.5, 1.0f}};
    map.hits = {{1.0, 0.9f, drift::RhythmHitBand::Kick}, {1.5, 0.4f, drift::RhythmHitBand::Hat}};
    map.sections = {{0.0, 3.0, 0.4f, 0, drift::RhythmSectionKind::Intro}, {3.0, 12.0, 0.9f, 1, drift::RhythmSectionKind::Drop}};
    map.drops = {3.0};
    map.energy = {0.0f, 0.5f, 1.0f, 0.25f};
    return rhythm;
}

QList<double> timesOf(const drift::RhythmMap &map)
{
    return map.beatTimes();
}

} // namespace

void CoreTest::rhythmMapsRoundTripInTheProject()
{
    drift::Project project;
    drift::SourceRhythm rhythm = steadyRhythm();
    rhythm.corrections.offsetSeconds = 0.125;
    rhythm.corrections.tempoScale = 2.0;
    rhythm.corrections.downbeatShift = -1;
    rhythm.corrections.beatsPerBar = 3;
    rhythm.corrections.added = {2.25};
    rhythm.corrections.removed = {3.5};
    project.rhythm().append(rhythm);
    project.setBeatSourceClipId(QStringLiteral("music"));

    const auto parsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    QCOMPARE(parsed->beatSourceClipId(), QStringLiteral("music"));
    const drift::SourceRhythm *back = parsed->rhythmForPath(QStringLiteral("/media/song.wav"));
    QVERIFY(back);
    QCOMPARE(back->source.size, qint64(1234));
    QCOMPARE(back->source.mtimeMs, qint64(5678));
    QCOMPARE(back->detected.beats.size(), 8);
    QCOMPARE(back->detected.beats[3].seconds, 2.5);
    QCOMPARE(back->detected.beats[3].beatInBar, qint8(3));
    QCOMPARE(back->detected.beats[5].extrapolated, true);
    QCOMPARE(back->detected.beats[4].extrapolated, false);
    QCOMPARE(back->detected.beats[0].salience, 1.0f);
    QCOMPARE(back->detected.onsets.size(), 2);
    QCOMPARE(back->detected.hits[1].band, drift::RhythmHitBand::Hat);
    QCOMPARE(back->detected.sections.size(), 2);
    QCOMPARE(back->detected.sections[1].kind, drift::RhythmSectionKind::Drop);
    QCOMPARE(back->detected.drops, QList<double>{3.0});
    QCOMPARE(back->detected.energy.size(), 4);
    QCOMPARE(back->detected.energy[1], 0.5f);
    QCOMPARE(back->detected.bpm, 120.0);
    QCOMPARE(back->corrections, rhythm.corrections);

    // Nothing analysed: no keys at all, so a project without rhythm stays what an older build wrote.
    const QJsonObject empty = drift::Project().toJson();
    QVERIFY(!empty.contains(QStringLiteral("rhythm")));
    QVERIFY(!empty.contains(QStringLiteral("beatSourceClipId")));
}

void CoreTest::projectBeforeRhythmMapsLoadsEmpty()
{
    QJsonObject json = drift::Project().toJson();
    json.insert(QStringLiteral("version"), 53);
    const auto parsed = drift::Project::fromJson(json);
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    QVERIFY(parsed->rhythm().isEmpty());
    QVERIFY(parsed->beatSourceClipId().isEmpty());
    QCOMPARE(parsed->toJson().value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
}

void CoreTest::rhythmCorrectionsReshapeTheGrid()
{
    const drift::SourceRhythm base = steadyRhythm();
    QCOMPARE(timesOf(drift::effectiveRhythm(base)), timesOf(base.detected));

    drift::SourceRhythm shifted = base;
    shifted.corrections.offsetSeconds = 0.1;
    drift::RhythmMap map = drift::effectiveRhythm(shifted);
    QCOMPARE(map.beats.size(), 8);
    QVERIFY(qAbs(map.beats[0].seconds - 1.1) < 1e-9);
    QVERIFY(qAbs(map.beats[7].seconds - 4.6) < 1e-9);
    QCOMPARE(map.beats[0].bar, 0);
    QVERIFY(map.beats[0].salience > map.beats[1].salience);

    drift::SourceRhythm half = base;
    half.corrections.tempoScale = 0.5;
    map = drift::effectiveRhythm(half);
    QCOMPARE(map.beats.size(), 4);
    QVERIFY(qAbs(map.bpm - 60.0) < 1e-6);
    QCOMPARE(map.beats[0].seconds, 1.0);
    QCOMPARE(map.beats[1].seconds, 2.0);
    QVERIFY(map.beats[0].isDownbeat());

    drift::SourceRhythm twice = base;
    twice.corrections.tempoScale = 2.0;
    map = drift::effectiveRhythm(twice);
    QCOMPARE(map.beats.size(), 15);
    QVERIFY(qAbs(map.bpm - 240.0) < 1e-6);
    QCOMPARE(map.beats[1].seconds, 1.25);

    drift::SourceRhythm edited = base;
    edited.corrections.removed = {2.0};
    edited.corrections.added = {2.3};
    map = drift::effectiveRhythm(edited);
    QCOMPARE(map.beats.size(), 8);
    QVERIFY(!timesOf(map).contains(2.0));
    QVERIFY(timesOf(map).contains(2.3));
    const QList<double> edited_times = timesOf(map);
    QVERIFY(std::is_sorted(edited_times.cbegin(), edited_times.cend()));

    // An added time next to an existing beat is that beat, not a second one.
    drift::SourceRhythm duplicate = base;
    duplicate.corrections.added = {2.01};
    QCOMPARE(drift::effectiveRhythm(duplicate).beats.size(), 8);

    drift::SourceRhythm downbeat = base;
    downbeat.corrections.downbeatShift = 2;
    map = drift::effectiveRhythm(downbeat);
    QVERIFY(map.beats[2].isDownbeat());
    QCOMPARE(map.beats[0].bar, -1);
    QCOMPARE(map.beats[0].beatInBar, qint8(2));
    QCOMPARE(map.beats[6].bar, 1);
    QVERIFY(map.beats[2].salience > map.beats[3].salience);

    drift::SourceRhythm waltz = base;
    waltz.corrections.beatsPerBar = 3;
    map = drift::effectiveRhythm(waltz);
    QCOMPARE(map.beatsPerBar, 3);
    QCOMPARE(map.beats[3].beatInBar, qint8(0));
    QCOMPARE(map.beats[3].bar, 1);
    QCOMPARE(map.beats[6].bar, 2);

    // Detected data stays as it was: the corrections are a layer on top.
    QCOMPARE(base.detected.beats.size(), 8);
}

void CoreTest::rhythmMapsThroughTrimAndSpeed()
{
    const drift::SourceRhythm rhythm = steadyRhythm();

    drift::Clip clip;
    clip.type = drift::ClipType::Audio;
    clip.timelineStart = drift::secondsToUs(10.0);
    clip.srcIn = drift::secondsToUs(2.0);
    clip.srcOut = drift::secondsToUs(4.0);
    clip.speed = 2.0;
    clip.timelineDuration = drift::secondsToUs(1.0);

    const drift::Clip *clips[] = {&clip};
    const drift::RhythmMap map = drift::rhythmOnTimeline(rhythm.detected, clips);
    // Source beats at 2.0, 2.5, 3.0, 3.5 fall inside the trim; 4.0 is the cut and is dropped.
    QCOMPARE(map.beats.size(), 4);
    QCOMPARE(map.beats[0].seconds, 10.0);
    QCOMPARE(map.beats[1].seconds, 10.25);
    QCOMPARE(map.beats[3].seconds, 10.75);
    QVERIFY(qAbs(map.bpm - 240.0) < 1e-6);
    QCOMPARE(map.onsets.size(), 0);
    QCOMPARE(map.drops, QList<double>{10.5});
    QCOMPARE(map.sections.size(), 2);
    QCOMPARE(map.sections[0].startSeconds, 10.0);
    QCOMPARE(map.sections[0].endSeconds, 10.5);
    QCOMPARE(map.startSeconds, 10.0);
    QCOMPARE(map.durationSeconds, 1.0);

    // Moving the clip moves the grid without touching the analysis.
    clip.timelineStart = drift::secondsToUs(20.0);
    const drift::RhythmMap moved = drift::rhythmOnTimeline(rhythm.detected, clips);
    QCOMPARE(moved.beats[0].seconds, 20.0);
}

void CoreTest::cameraLensSavesOnlyWhenSet()
{
    drift::Project project;
    project.tracks().clear();
    drift::insertCameraTrack(project.tracks());
    drift::Clip camera = drift::makeCameraClip(0, drift::secondsToUs(5.0));
    camera.positionX.setKeyframe(0, 100.0);
    project.tracks()[0].clips.append(camera);
    project.ensureTrackIds();
    // The camera clip as written; the project around it carries times of its own.
    const auto bytes = [](const drift::Project &p) {
        const QJsonObject clip = p.toJson().value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                     .value(QStringLiteral("clips")).toArray().at(0).toObject();
        return QJsonDocument(clip).toJson(QJsonDocument::Compact);
    };

    // A camera without lens settings writes no lens, and a loaded one saves to the same bytes again.
    // (The first load fills in defaults such as the fade shapes, so the loaded form is the reference.)
    const QByteArray unset = bytes(project);
    QVERIFY(!unset.contains("\"lens\""));
    const auto reloaded = drift::Project::fromJson(project.toJson());
    QVERIFY2(reloaded.has_value(), reloaded ? "" : qPrintable(reloaded.error()));
    const QByteArray plain = bytes(*reloaded);
    QVERIFY(!plain.contains("\"lens\""));
    QCOMPARE(bytes(*drift::Project::fromJson(reloaded->toJson())), plain);
    QCOMPARE(reloaded->tracks().at(0).clips.at(0).lens, drift::CameraLens{});

    // Every field round-trips, keys included.
    drift::Project edited = *reloaded;
    drift::CameraLens &lens = edited.tracks()[0].clips[0].lens;
    lens.depthOfField = true;
    lens.focusDistance.setKeyframe(0, 1800.0);
    lens.focusDistance.setKeyframe(drift::secondsToUs(2.0), 3200.0);
    lens.fStop.setStaticValue(1.4);
    lens.fog = true;
    lens.fogColor = QColor(10, 20, 30);
    lens.fogStart.setStaticValue(2500.0);
    lens.fogDensity.setKeyframe(drift::secondsToUs(1.0), 3.5);
    const QByteArray set = bytes(edited);
    QVERIFY(set.contains("\"lens\""));
    const auto parsed = drift::Project::fromJson(edited.toJson());
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    QVERIFY(parsed->tracks().at(0).clips.at(0).lens == lens);
    QCOMPARE(bytes(*parsed), set);

    // Back at the defaults it is gone from the file again.
    lens = drift::CameraLens{};
    QCOMPARE(bytes(edited), plain);

    // Only a Camera clip writes it: the field means nothing on any other clip.
    drift::Project other;
    other.tracks().clear();
    drift::insertLightTrack(other.tracks());
    drift::Clip light = drift::makeLightClip(0, drift::secondsToUs(5.0));
    light.lens.depthOfField = true;
    other.tracks()[0].clips.append(light);
    other.ensureTrackIds();
    QVERIFY(!bytes(other).contains("\"lens\""));

    // Out-of-range values in a file load as written; lensFromClip clamps them where they are read.
    QJsonObject root = edited.toJson();
    QJsonArray tracks = root.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
    QJsonObject clip = clips.at(0).toObject();
    clip.insert(QStringLiteral("lens"), QJsonObject{{QStringLiteral("depthOfField"), true},
                                                    {QStringLiteral("fStop"),
                                                     QJsonObject{{QStringLiteral("value"), 500.0}}}});
    clips.replace(0, clip);
    track.insert(QStringLiteral("clips"), clips);
    tracks.replace(0, track);
    root.insert(QStringLiteral("tracks"), tracks);
    const auto odd = drift::Project::fromJson(root);
    QVERIFY2(odd.has_value(), odd ? "" : qPrintable(odd.error()));
    QVERIFY(odd->tracks().at(0).clips.at(0).lens.depthOfField);
    QCOMPARE(odd->tracks().at(0).clips.at(0).lens.fStop.staticValue(), 500.0);
}

void CoreTest::cameraLensKeysFollowSplitAndShift()
{
    drift::Clip camera = drift::makeCameraClip(0, drift::secondsToUs(4.0));
    camera.lens.focusDistance.setKeyframe(0, 1000.0);
    camera.lens.focusDistance.setKeyframe(drift::secondsToUs(4.0), 3000.0);
    camera.lens.fStop.setKeyframe(drift::secondsToUs(3.0), 8.0);
    camera.lens.fogStart.setKeyframe(drift::secondsToUs(1.0), 500.0);
    camera.lens.fogDensity.setKeyframe(drift::secondsToUs(3.5), 2.0);

    // Split at 2 s: the tail starts where the head left off.
    drift::Clip head = camera;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(2.0)));
    QCOMPARE(tail.lens.focusDistance.evaluateAt(0), 2000.0);
    QVERIFY(tail.lens.fStop.keyframes().contains(drift::secondsToUs(1.0)));
    QVERIFY(tail.lens.fogDensity.keyframes().contains(drift::secondsToUs(1.5)));
    QCOMPARE(head.lens.focusDistance.evaluateAt(drift::secondsToUs(1.0)), 1500.0);

    // A trim of the start shifts every curve the clip has; the timeline's key markers list them too.
    drift::Clip trimmed = camera;
    drift::shiftClipKeyframes(trimmed, -drift::secondsToUs(1.0));
    QVERIFY(trimmed.lens.fogStart.keyframes().contains(0));
    QVERIFY(trimmed.lens.fStop.keyframes().contains(drift::secondsToUs(2.0)));
    QVERIFY(trimmed.lens.fogDensity.keyframes().contains(drift::secondsToUs(2.5)));
    QVERIFY(trimmed.lens.focusDistance.keyframes().contains(drift::secondsToUs(3.0)));
    const QList<drift::TimeUs> times = drift::clipKeyTimes(camera);
    for (const drift::TimeUs t : {drift::secondsToUs(1.0), drift::secondsToUs(3.0), drift::secondsToUs(3.5)})
        QVERIFY(times.contains(t));
}
