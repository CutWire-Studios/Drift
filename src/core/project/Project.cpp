#include "core/project/Project.h"

#include "core/project/sources/SourcesJson.h"
#include "core/project/ProjectJson.h"
#include "core/project/ProjectMigrateJson.h"
#include "core/project/SaveFileJson.h"

#include "core/base/CameraEuler.h"
#include "core/project/clip/Clip.h"
#include "core/project/SubtitleCue.h"
#include "core/edit/TimelineOps.h"

#include <QDir>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>
#include <QtMath>

#include <algorithm>
#include <type_traits>

namespace drift {

static_assert(std::is_aggregate_v<Bookmark>);

namespace {

using json::Generic;
using Object = Generic::object_t;

template <class T>
QJsonObject toObject(const T &value)
{
    return QJsonDocument::fromJson(json::write(value)).object();
}

Generic *member(Object &object, std::string_view key)
{
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &it->second;
}

QString stringOf(Object &object, std::string_view key)
{
    const Generic *value = member(object, key);
    return value && value->is_string() ? QString::fromStdString(value->get_string()) : QString();
}

double numberOf(Object &object, std::string_view key, double fallback)
{
    const Generic *value = member(object, key);
    return value && value->is_number() ? value->as_number() : fallback;
}

bool boolOf(Object &object, std::string_view key, bool fallback)
{
    const Generic *value = member(object, key);
    return value && value->is_boolean() ? value->get_boolean() : fallback;
}

void put(Generic &doc, std::string_view key, Generic value)
{
    doc[key] = std::move(value);
}

Generic string(const QString &text)
{
    Generic out;
    out.data = text.toStdString();
    return out;
}

Generic integer(TimeUs value)
{
    Generic out;
    out.data = int64_t(value);
    return out;
}

Generic flag(bool value)
{
    Generic out;
    out.data = value;
    return out;
}

Generic emptyArray()
{
    Generic out;
    out.data = Generic::array_t{};
    return out;
}

Generic emptyObject()
{
    Generic out;
    out.data = Object{};
    return out;
}

QString mintId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

// Clip animations are written with kind "none" in files before v48; the wrapper keeps that spelling
// so files stay byte-identical until the format moves.
QJsonObject clipToJson(const Clip &clip)
{
    QJsonObject object = toObject(clip);
    for (const QString &key : {QStringLiteral("animIn"), QStringLiteral("animOut")}) {
        QJsonObject anim = object.value(key).toObject();
        if (!anim.contains(QStringLiteral("kind")))
            anim.insert(QStringLiteral("kind"), QStringLiteral("none"));
        object.insert(key, anim);
    }
    return object;
}

KeyframeTrack<double> singleKeyframe(double value)
{
    KeyframeTrack<double> track;
    track.setKeyframe(0, value);
    return track;
}

// Until migrateClipLayoutTo31 runs, a clip read from a version <= 30 file holds its old top-left rect
// in positionX/positionY/scaleX/scaleY, as x/y/width/height, so the earlier migrations that work
// in that model can run unchanged.
void applyLegacyFractionalLayout(Clip &clip, const KeyframeTrack<double> &posX,
                                 const KeyframeTrack<double> &posY, const KeyframeTrack<double> &scale,
                                 int canvasW, int canvasH)
{
    const double cx = (posX.isEmpty() ? 0.5 : posX.evaluateAt(0)) * canvasW;
    const double cy = (posY.isEmpty() ? 0.5 : posY.evaluateAt(0)) * canvasH;
    const double s = scale.isEmpty() ? 1.0 : scale.evaluateAt(0);
    const double w = qMax(1.0, canvasW * s);
    const double h = qMax(1.0, canvasH * s);
    clip.positionX = singleKeyframe(cx - w * 0.5);
    clip.positionY = singleKeyframe(cy - h * 0.5);
    clip.scaleX = singleKeyframe(w);
    clip.scaleY = singleKeyframe(h);

    // Preserve the shape of the primary legacy track. Only Hold actually survives the collapse
    // to a single key — with nothing to interpolate towards, Linear and Ease are the same
    // thing — but Hold means "stay here", which still reads on a lone key.
    if (!posX.isEmpty()) {
        const Interpolation mode = posX.easingAt(posX.keyframes().firstKey());
        for (KeyframeTrack<double> *kt :
             {&clip.positionX, &clip.positionY, &clip.scaleX, &clip.scaleY}) {
            if (!kt->isEmpty())
                kt->setEasing(kt->keyframes().firstKey(), mode);
        }
    }
}

// Before version 30 an animation of kind "fade" owned the edge's opacity ramp and every motion
// kind also faded opacity in while it ran. Opacity and volume now belong to the fade layer alone,
// so those ramps move there and the animation slot keeps only transform motion.
void migrateClipFadeLayers(Clip &clip, int version)
{
    const bool visual = clip.type != ClipType::Audio && clip.type != ClipType::Subtitle;
    const auto edge = [&](ClipAnimation &anim, TimeUs &fadeUs, FadeCurve &curve, FadeShape &shape) {
        if (anim.kindId == QLatin1String("fade")) {
            if (anim.durationUs > 0) {
                fadeUs = anim.durationUs;
                curve = anim.curve;
                shape = anim.shape;
            }
            anim = ClipAnimation{};
        } else if (version < 30 && visual && isBuiltinClipAnimation(anim.kindId)
                   && anim.durationUs > 0 && fadeUs == 0) {
            fadeUs = anim.kindId == QLatin1String("bounce") ? anim.durationUs / 4 : anim.durationUs;
            curve = anim.curve;
            shape = anim.shape;
        }
    };
    edge(clip.animIn, clip.fadeInUs, clip.fadeInCurve, clip.fadeInShape);
    edge(clip.animOut, clip.fadeOutUs, clip.fadeOutCurve, clip.fadeOutShape);
}

} // namespace

void normalizeClipAfterRead(Clip &clip)
{
    // Only meaningful with a 3D pose, so a file that somehow carries it without one is read as
    // off rather than trusted: the compositor enforces the same rule.
    clip.depthOcclude = clip.layer3d && clip.depthOcclude;
}

void migrateClipV1Json(json::Generic &clip, const QList<QString> &assetOrder)
{
    auto *old = clip.get_if<Object>();
    if (!old)
        return;
    Generic out = emptyObject();
    put(out, "id", string(mintId()));
    for (const char *key : {"name", "path", "textContent", "thumbnailPath", "filmstripPath"}) {
        if (const Generic *value = member(*old, key); value && value->is_string())
            put(out, key, *value);
    }
    put(out, "type", string(clipTypeToString(clipTypeFromString(stringOf(*old, "kind")))));
    if (const Generic *frame = member(*old, "sourceFrame"))
        put(out, "sourceFrame", *frame);
    if (const Generic *angle = member(*old, "sourceFrameAngle"); angle && angle->is_number())
        put(out, "sourceFrameAngle", *angle);
    put(out, "timelineStartUs", integer(secondsToUs(numberOf(*old, "start", 0.0))));
    put(out, "timelineDurationUs", integer(secondsToUs(numberOf(*old, "duration", 0.0))));
    put(out, "srcInUs", integer(secondsToUs(numberOf(*old, "inPoint", 0.0))));
    put(out, "srcOutUs", integer(secondsToUs(numberOf(*old, "outPoint", 0.0))));
    const int assetIndex = int(numberOf(*old, "assetIndex", -1));
    if (assetIndex >= 0 && assetIndex < assetOrder.size())
        put(out, "assetId", string(assetOrder.at(assetIndex)));
    clip = std::move(out);
}

void migrateClipJson(json::Generic &clip, int version, int canvasW, int canvasH, QString *legacyStabilizePath)
{
    auto *object = clip.get_if<Object>();
    if (!object)
        return;

    if (!object->contains(std::string_view("id")))
        put(clip, "id", string(mintId()));

    // C4 then C3: a bake from before applied settings were recorded counts the current sliders as
    // the ones it was made with, and the key itself is only an input to StabilizeController.
    const QString stabilizePath = stringOf(*object, "stabilizePath");
    if (!stabilizePath.isEmpty() && numberOf(*object, "stabilizeAppliedSmoothing", -1) < 0) {
        put(clip, "stabilizeAppliedSmoothing", integer(TimeUs(numberOf(*object, "stabilizeSmoothing", 15))));
        put(clip, "stabilizeAppliedTripod", flag(boolOf(*object, "stabilizeTripod", false)));
        put(clip, "stabilizeAppliedMode", string(stabilizeModeToString(StabilizeMode::Bake)));
    }
    object->erase(std::string_view("stabilizePath"));
    if (legacyStabilizePath)
        *legacyStabilizePath = stabilizePath;

    // C2: one shared fade curve and shape before the per-edge keys. A shape that is missing reads
    // as the default diagonal, which an empty point list stands for.
    const Generic legacyCurve = member(*object, "fadeCurve") ? *member(*object, "fadeCurve") : Generic{};
    const Generic legacyShape = member(*object, "fadeShape") ? *member(*object, "fadeShape") : emptyArray();
    for (const char *edge : {"fadeIn", "fadeOut"}) {
        const std::string curveKey = std::string(edge) + "Curve";
        const std::string shapeKey = std::string(edge) + "Shape";
        if (!object->contains(std::string_view(curveKey)) && legacyCurve.is_string())
            put(clip, curveKey, legacyCurve);
        if (!object->contains(std::string_view(shapeKey)))
            put(clip, shapeKey, legacyShape);
    }
    object->erase(std::string_view("fadeCurve"));
    object->erase(std::string_view("fadeShape"));

    // C1: a constant volume before it became a track. A missing one was full volume.
    if (const Generic *volume = member(*object, "volume"); !volume || !volume->is_object()) {
        const double constant = volume && volume->is_number() ? volume->as_number() : 1.0;
        put(clip, "volume", json::toGeneric(singleKeyframe(constant)));
    }

    // C5-C7: the layout keys of the format the file was written in; the other format's are removed.
    const auto isObjectMember = [&](std::string_view key) {
        const Generic *value = member(*object, key);
        return value && value->is_object();
    };
    if (version >= 31) {
        for (const char *key : {"x", "y", "width", "height", "posX", "posY", "scale"})
            object->erase(std::string_view(key));
    } else {
        for (const char *key : {"positionX", "positionY", "scaleX", "scaleY", "frameW", "frameH"})
            object->erase(std::string_view(key));
        if (isObjectMember("x") || isObjectMember("width")) {
            const std::pair<const char *, const char *> renames[] = {
                {"x", "positionX"}, {"y", "positionY"}, {"width", "scaleX"}, {"height", "scaleY"}};
            for (const auto &[from, to] : renames) {
                if (isObjectMember(from)) {
                    Generic track = *member(*object, from);
                    put(clip, to, std::move(track));
                }
                object->erase(std::string_view(from));
            }
            for (const char *key : {"posX", "posY", "scale"})
                object->erase(std::string_view(key));
        } else {
            const auto legacyTrack = [&](std::string_view key) -> std::optional<KeyframeTrack<double>> {
                Generic *value = member(*object, key);
                if (!value || !value->is_object())
                    return KeyframeTrack<double>{};
                migrateKeyframesJson(*value);
                Expected<KeyframeTrack<double>> parsed = json::readGeneric<KeyframeTrack<double>>(*value);
                if (!parsed) {
                    qWarning().noquote() << "Unreadable keyframes:" << parsed.error();
                    return std::nullopt;
                }
                return std::move(*parsed);
            };
            const std::optional<KeyframeTrack<double>> posX = legacyTrack("posX");
            const std::optional<KeyframeTrack<double>> posY = legacyTrack("posY");
            const std::optional<KeyframeTrack<double>> scale = legacyTrack("scale");
            if (!posX || !posY || !scale)
                return;
            Clip scratch;
            applyLegacyFractionalLayout(scratch, *posX, *posY, *scale, qMax(1, canvasW), qMax(1, canvasH));
            put(clip, "positionX", json::toGeneric(scratch.positionX));
            put(clip, "positionY", json::toGeneric(scratch.positionY));
            put(clip, "scaleX", json::toGeneric(scratch.scaleX));
            put(clip, "scaleY", json::toGeneric(scratch.scaleY));
            for (const char *key : {"posX", "posY", "scale"})
                object->erase(std::string_view(key));
        }
    }

    // The file keys are timelineStartUs and timelineDurationUs. QJson ignored the unsuffixed
    // names, but a strict read stops on them, so later keys such as type never load.
    object->erase(std::string_view("timelineStart"));
    object->erase(std::string_view("timelineDuration"));

    for (const char *key : {"volume", "opacity", "positionX", "positionY", "scaleX", "scaleY", "rotation", "rotationX",
                            "rotationY", "z", "perspective", "anchorX", "anchorY", "anchorZ"}) {
        if (Generic *track = member(*object, key); track && track->is_object())
            migrateKeyframesJson(*track);
    }

    // C8: any 3D pose track implies the 3D layer switch.
    if (!boolOf(*object, "layer3d", false)) {
        for (const char *key : {"rotationX", "rotationY", "z", "perspective", "anchorX", "anchorY", "anchorZ"}) {
            Generic *track = member(*object, key);
            Generic *keys = track && track->is_object() ? member(*track->get_if<Object>(), "keyframes") : nullptr;
            const auto *array = keys ? keys->get_if<Generic::array_t>() : nullptr;
            if (array && !array->empty()) {
                put(clip, "layer3d", flag(true));
                break;
            }
        }
    }

    // C9-C11: a missing slot reads as an empty animation, whose curve is the old ease-out default.
    for (const char *key : {"animIn", "animOut"}) {
        if (!member(*object, key))
            put(clip, key, emptyObject());
        migrateClipAnimationJson(*member(*object, key));
    }

    if (Generic *mask = member(*object, "mask"); mask && mask->is_object())
        migrateMaskJson(*mask);
    for (const char *key : {"effects", "audioEffects"}) {
        Generic *list = member(*object, key);
        auto *effects = list ? list->get_if<Generic::array_t>() : nullptr;
        if (!effects)
            continue;
        for (Generic &effect : *effects)
            migrateEffectJson(effect);
    }
}

void migrateAssetJson(json::Generic &asset, int version)
{
    auto *object = asset.get_if<Object>();
    if (!object)
        return;

    if (version < 2) {
        // R6: the v1 asset kept its length in seconds and had no id; nothing else of it was read.
        Generic out = emptyObject();
        put(out, "id", string(mintId()));
        for (const char *key : {"name", "kind", "duration", "path", "thumbnailPath", "filmstripPath"}) {
            if (const Generic *value = member(*object, key); value && value->is_string())
                put(out, key, *value);
        }
        put(out, "durationUs", integer(secondsToUs(numberOf(*object, "durationSeconds", 0.0))));
        if (const Generic *frame = member(*object, "sourceFrame"))
            put(out, "sourceFrame", *frame);
        asset = std::move(out);
        return;
    }

    if (!object->contains(std::string_view("id")))
        put(asset, "id", string(mintId()));
    // R12: an asset that never recorded whether it has audio, but has an audio format, has audio.
    if (!object->contains(std::string_view("hasAudio"))
        && (numberOf(*object, "channels", 0) > 0 || numberOf(*object, "sampleRate", 0) > 0))
        put(asset, "hasAudio", flag(true));
}

void migrateTrackJson(json::Generic &track)
{
    auto *object = track.get_if<Object>();
    if (!object)
        return;

    // R10: projects before clipDisplay only had a waveform-instead-of-filmstrip flag.
    if (!object->contains(std::string_view("clipDisplay")) && boolOf(*object, "showWaveform", false))
        put(track, "clipDisplay", string(QStringLiteral("waveform")));
    object->erase(std::string_view("showWaveform"));

    // R11: the display used to be written as its number.
    if (const Generic *display = member(*object, "clipDisplay"); display && display->is_number()) {
        static const char *const names[] = {"video", "both", "waveform"};
        // Not qBound: MSVC 19.52 (/O2) miscompiled qBound(0, int(...), 2) here, loading the result's
        // address from the stack slot that held the literal 0, and every v48 file crashed on load.
        const int number = int(display->as_number());
        const int index = number < 0 ? 0 : (number > 2 ? 2 : number);
        put(track, "clipDisplay", string(QString::fromLatin1(names[index])));
    }
}

void migrateBookmarkJson(json::Generic &bookmark, int version)
{
    auto *object = bookmark.get_if<Object>();
    if (!object)
        return;

    // R7: v1 wrote the time in seconds.
    if (version < 2)
        put(bookmark, "timeUs", integer(secondsToUs(numberOf(*object, "seconds", 0.0))));
    object->erase(std::string_view("seconds"));

    // A colour that is not a colour is a flag on the theme colour, as it always was.
    if (const Generic *color = member(*object, "color");
        color && !(color->is_string() && QColor::isValidColorName(QString::fromStdString(color->get_string()))))
        object->erase(std::string_view("color"));
}

void migrateTransitionJson(json::Generic &transition)
{
    auto *object = transition.get_if<Object>();
    if (object && !object->contains(std::string_view("easingShape")))
        put(transition, "easingShape", emptyArray());
}

namespace {

QJsonObject transitionToJson(const Transition &t)
{
    return toObject(t);
}

QJsonObject assetToJson(const MediaAsset &asset)
{
    return toObject(AssetEntry{asset, {}});
}

} // namespace

QJsonObject clipJson(const Clip &clip)
{
    return clipToJson(clip);
}

QJsonObject assetJson(const MediaAsset &asset)
{
    return assetToJson(asset);
}

QJsonObject transitionJson(const Transition &transition)
{
    return transitionToJson(transition);
}

void Project::resetToDefaultTimeline()
{
    Track track;
    track.type = TrackType::Video;
    m_tracks = {track};
    ensureTrackIds();
    m_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_createdAt = QDateTime::currentDateTimeUtc();
    m_modifiedAt = m_createdAt;
}

void Project::ensureTrackIds()
{
    drift::ensureTrackIds(m_tracks);
}

QString projectPathKey(const QString &id)
{
    if (id.isEmpty())
        return {};
    const QUuid uuid = QUuid::fromString(id);
    if (!uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id)
        return id;
    return QLatin1Char('x')
        + QString::fromLatin1(QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex().left(32));
}

QString bundleMediaKey(const QString &id, const QString &bundlePath)
{
    const QString key = projectPathKey(id);
    if (!key.isEmpty())
        return key;
    const QByteArray path = QFileInfo(bundlePath).absoluteFilePath().toUtf8();
    return QLatin1Char('b')
        + QString::fromLatin1(QCryptographicHash::hash(path, QCryptographicHash::Sha256).toHex().left(32));
}

void ensureTrackIds(QList<Track> &tracks)
{
    QSet<QString> seen;
    for (Track &track : tracks) {
        // A duplicated id is as bad as a missing one — a copy/paste of a whole track would
        // otherwise give two tracks the same parent handle.
        if (track.id.isEmpty() || seen.contains(track.id))
            track.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        seen.insert(track.id);
    }

    for (Track &track : tracks) {
        if (track.parentTrackId.isEmpty())
            continue;
        // An orphaned lane becomes a standalone adjustment track rather than vanishing: losing
        // the parent must not silently delete the user's effects.
        if (!seen.contains(track.parentTrackId) || track.parentTrackId == track.id) {
            track.parentTrackId.clear();
            track.adjustmentScope = AdjustmentScope::AllBelow;
        }
    }

    // Default labels ("Video 2") take each track's own number, so adding, deleting or reordering
    // tracks renumbers nothing. A track without one (new, or from a project saved before numbers)
    // or with one already taken lower down gets the next free number of its kind. When several
    // need one, they're numbered from the bottom up, since new tracks go on top, except audio:
    // extracted and companion audio goes below the rest, so audio counts from the top, which also
    // keeps the labels a project saved before numbers showed for its audio.
    QHash<QString, int> highest;
    QHash<QString, QSet<int>> used;
    QList<int> pending;
    for (int i = int(tracks.size()) - 1; i >= 0; --i) {
        Track &track = tracks[i];
        const QString kind = trackNumberKind(track);
        if (kind.isEmpty()) {
            track.number = 0;
            continue;
        }
        if (track.number > 0 && !used.value(kind).contains(track.number)) {
            used[kind].insert(track.number);
            highest[kind] = qMax(highest.value(kind), track.number);
        } else {
            pending.append(i);
        }
    }
    const auto assign = [&](int i) {
        Track &track = tracks[i];
        track.number = ++highest[trackNumberKind(track)];
    };
    for (const int i : std::as_const(pending)) // bottom up
        if (tracks.at(i).type != TrackType::Audio)
            assign(i);
    for (auto it = pending.crbegin(); it != pending.crend(); ++it) // top down
        if (tracks.at(*it).type == TrackType::Audio)
            assign(*it);
}

int Project::trackIndexById(const QString &id) const
{
    if (id.isEmpty())
        return -1;
    for (int i = 0; i < m_tracks.size(); ++i) {
        if (m_tracks.at(i).id == id)
            return i;
    }
    return -1;
}

TimeUs Project::durationUs() const
{
    return sequenceDurationUs(m_activeSequenceId);
}

const QList<Track> &Project::sequenceTracks(const QString &id) const
{
    if (id == m_activeSequenceId)
        return m_tracks;
    if (id.isEmpty())
        return m_rootTracks;
    static const TrackList kNone;
    const auto it = m_sequences.constFind(id);
    return it == m_sequences.constEnd() ? kNone : it->tracks;
}

TimeUs Project::sequenceDurationUs(const QString &id) const
{
    TimeUs maxEnd = 0;
    for (const Track &track : sequenceTracks(id)) {
        for (const Clip &clip : track.clips)
            maxEnd = qMax(maxEnd, clip.timelineEnd());
    }
    return maxEnd;
}

bool Project::activateSequence(const QString &id)
{
    if (id == m_activeSequenceId)
        return true;
    if (!id.isEmpty() && !m_sequences.contains(id))
        return false;
    TrackList &from = m_activeSequenceId.isEmpty() ? m_rootTracks : m_sequences[m_activeSequenceId].tracks;
    from.swap(m_tracks);
    TrackList &to = id.isEmpty() ? m_rootTracks : m_sequences[id].tracks;
    m_tracks.swap(to);
    to.clear();
    m_activeSequenceId = id;
    return true;
}

Project Project::sequenceView(const QString &id) const
{
    Project view = *this;
    view.activateSequence(id);
    return view;
}

Project Project::exportView(const QString &id) const
{
    Project view = sequenceView(id);
    view.forEachTrackList([](QList<Track> &tracks) {
        for (Track &track : tracks) {
            if (track.excludeFromExport) {
                track.hidden = true;
                track.muted = true;
                track.solo = false;
            }
        }
    });
    return view;
}

bool Project::hasExportExcludedTracks() const
{
    bool any = false;
    forEachTrackList([&any](const QList<Track> &tracks) {
        for (const Track &track : tracks)
            any = any || track.excludeFromExport;
    });
    return any;
}

QString Project::addSequence(TrackList tracks, const QString &preferredId)
{
    Sequence sequence;
    sequence.id = !preferredId.isEmpty() ? preferredId : QUuid::createUuid().toString(QUuid::WithoutBraces);
    sequence.tracks = std::move(tracks);
    drift::ensureTrackIds(sequence.tracks);
    m_sequences.insert(sequence.id, sequence);
    return sequence.id;
}

void Project::removeSequence(const QString &id)
{
    if (id.isEmpty() || id == m_activeSequenceId)
        return;
    m_sequences.remove(id);
    m_openSequenceTabs.removeAll(id);
}

namespace {

void detachEffect(Effect &effect)
{
    effect.parameters.detach();
    for (auto it = effect.parameters.begin(); it != effect.parameters.end(); ++it)
        it.value().detach();
    effect.paramKeyframes.detach();
    for (auto it = effect.paramKeyframes.begin(); it != effect.paramKeyframes.end(); ++it)
        it.value().detachSharedData();
}

void detachClip(Clip &clip)
{
    clip.opacity.detachSharedData();
    clip.positionX.detachSharedData();
    clip.positionY.detachSharedData();
    clip.scaleX.detachSharedData();
    clip.scaleY.detachSharedData();
    clip.rotation.detachSharedData();
    clip.rotationX.detachSharedData();
    clip.rotationY.detachSharedData();
    clip.positionZ.detachSharedData();
    clip.perspective.detachSharedData();
    clip.anchorX.detachSharedData();
    clip.anchorY.detachSharedData();
    clip.anchorZ.detachSharedData();
    clip.volume.detachSharedData();
    for (const SpatialParam &param : kSpatialParams)
        (clip.spatial.*param.track).detachSharedData();
    clip.light.intensity.detachSharedData();
    clip.light.range.detachSharedData();
    clip.light.cone.detachSharedData();
    clip.light.rotation.detachSharedData();
    clip.lens.focusDistance.detachSharedData();
    clip.lens.fStop.detachSharedData();
    clip.lens.fogStart.detachSharedData();
    clip.lens.fogDensity.detachSharedData();
    clip.speedCurve.detachSharedData();
    clip.mask.vertices.detach();
    clip.mask.pathKeys.detach();
    clip.mask.mediaPatches.detach();
    for (auto it = clip.mask.pathKeys.begin(); it != clip.mask.pathKeys.end(); ++it)
        it.value().detach();
    clip.mask.keyframes.detach();
    for (auto it = clip.mask.keyframes.begin(); it != clip.mask.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.subtitleCues.detach();
    clip.vector.slotValues.detach();
    clip.vector.keyframes.detach();
    for (auto it = clip.vector.keyframes.begin(); it != clip.vector.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.model3d.animations.detach();
    clip.model3d.keyframes.detach();
    for (auto it = clip.model3d.keyframes.begin(); it != clip.model3d.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.procedural.parameters.detach();
    clip.procedural.paramKeyframes.detach();
    for (auto it = clip.procedural.paramKeyframes.begin(); it != clip.procedural.paramKeyframes.end(); ++it)
        it.value().detachSharedData();
    clip.pdf.pageSizes.detach();
    clip.pdf.keyframes.detach();
    for (auto it = clip.pdf.keyframes.begin(); it != clip.pdf.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.textStyle.keyframes.detach();
    for (auto it = clip.textStyle.keyframes.begin(); it != clip.textStyle.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.shapeStyle.layers.detach();
    clip.shapeStyle.keyframes.detach();
    for (auto it = clip.shapeStyle.keyframes.begin(); it != clip.shapeStyle.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.effects.detach();
    for (Effect &effect : clip.effects)
        detachEffect(effect);
    clip.audioEffects.detach();
    for (Effect &effect : clip.audioEffects)
        detachEffect(effect);
}

void detachTrack(Track &track)
{
    track.clips.detach();
    for (Clip &clip : track.clips)
        detachClip(clip);
    track.transitions.detach();
    for (Transition &transition : track.transitions) {
        transition.parameters.detach();
        for (auto it = transition.parameters.begin(); it != transition.parameters.end(); ++it)
            it.value().detach();
    }
}

} // namespace

Project Project::detachedCopy() const
{
    Project out = *this;
    out.m_tracks.detach();
    for (Track &track : out.m_tracks)
        detachTrack(track);
    out.m_rootTracks.detach();
    for (Track &track : out.m_rootTracks)
        detachTrack(track);
    out.m_sequences.detach();
    for (Sequence &sequence : out.m_sequences) {
        sequence.tracks.detach();
        for (Track &track : sequence.tracks)
            detachTrack(track);
    }
    out.m_openSequenceTabs.detach();
    out.m_bookmarks.detach();
    out.m_rhythm.detach();
    out.m_assetOrder.detach();
    out.m_assetsById.detach();
    out.m_binFolderOrder.detach();
    out.m_binFoldersById.detach();
    out.m_transcripts.detach();
    return out;
}

const SourceRhythm *Project::rhythmForPath(const QString &path) const
{
    for (const SourceRhythm &r : m_rhythm) {
        if (r.source.path == path)
            return &r;
    }
    return nullptr;
}

SourceRhythm *Project::editableRhythmForPath(const QString &path)
{
    for (SourceRhythm &r : m_rhythm) {
        if (r.source.path == path)
            return &r;
    }
    return nullptr;
}

void Project::setTranscript(const QString &assetId, TranscriptPtr transcript)
{
    if (transcript)
        m_transcripts.insert(assetId, std::move(transcript));
    else
        m_transcripts.remove(assetId);
}

QString Project::addAsset(MediaAsset asset)
{
    if (asset.id.isEmpty())
        asset.id = QUuid::createUuid().toString(QUuid::WithoutBraces);

    m_assetsById.insert(asset.id, asset);
    if (!m_assetOrder.contains(asset.id))
        m_assetOrder.append(asset.id);
    return asset.id;
}

MediaAsset *Project::asset(const QString &id)
{
    auto it = m_assetsById.find(id);
    return it == m_assetsById.end() ? nullptr : &it.value();
}

const MediaAsset *Project::asset(const QString &id) const
{
    auto it = m_assetsById.constFind(id);
    return it == m_assetsById.constEnd() ? nullptr : &it.value();
}

QString Project::textureSourcePath(const TextTexture &texture) const
{
    if (const MediaAsset *source = texture.assetId.isEmpty() ? nullptr : asset(texture.assetId))
        return source->path;
    return texture.path;
}

int Project::assetIndex(const QString &id) const
{
    return static_cast<int>(m_assetOrder.indexOf(id));
}

QString Project::assetIdAt(int index) const
{
    if (index < 0 || index >= m_assetOrder.size())
        return {};
    return m_assetOrder.at(index);
}

QString Project::addBinFolder(BinFolder folder)
{
    if (folder.id.isEmpty())
        folder.id = QUuid::createUuid().toString(QUuid::WithoutBraces);

    m_binFoldersById.insert(folder.id, folder);
    if (!m_binFolderOrder.contains(folder.id))
        m_binFolderOrder.append(folder.id);
    return folder.id;
}

BinFolder *Project::binFolder(const QString &id)
{
    auto it = m_binFoldersById.find(id);
    return it == m_binFoldersById.end() ? nullptr : &it.value();
}

const BinFolder *Project::binFolder(const QString &id) const
{
    auto it = m_binFoldersById.constFind(id);
    return it == m_binFoldersById.constEnd() ? nullptr : &it.value();
}

int Project::binFolderIndex(const QString &id) const
{
    return static_cast<int>(m_binFolderOrder.indexOf(id));
}

QString Project::binFolderIdAt(int index) const
{
    if (index < 0 || index >= m_binFolderOrder.size())
        return {};
    return m_binFolderOrder.at(index);
}

namespace {

constexpr double kDefaultClipPerspectiveLegacy = 2000.0;

// A legacy model track with one sign flipped, tangents included.
KeyframeTrack<double> scaledTrack(const KeyframeTrack<double> &source, double sign)
{
    KeyframeTrack<double> out;
    out.setEnabled(source.enabled());
    for (auto it = source.keyframes().constBegin(); it != source.keyframes().constEnd(); ++it) {
        Keyframe<double> key = it.value();
        key.value *= sign;
        key.inDy *= sign;
        key.outDy *= sign;
        out.setKeyframe(it.key(), key);
    }
    return out;
}

// Version 22 moved the 3D world from "origin at the canvas centre, +z toward the viewer" (left-
// handed) to "origin at the canvas top-left, +z away" (right-handed), After Effects style. In
// stored terms that is a conjugation by F = diag(1, 1, -1) plus the origin shift, which the
// layout does not see (the layout was already the rect's top-left corner):
//  - positionZ changes sign;
//  - F Rx(a) F = Rx(-a) and F Ry(b) F = Ry(-b), F Rz(c) F = Rz(c): rotationX and rotationY change
//    sign (tangents too) and the in-plane rotation stays, in the unchanged X, Y, Z order;
//  - model lights already ran z away from the viewer, so they now agree with the clips and stay;
//  - an empty perspective track used to mean 2000 px and now means "derive from the project
//    height", so a 3D layer that relied on it gets the old value written down.
// Version 45 moved a text video fill from a file path to a bin asset. A path the bin already holds becomes
// a reference to that asset; any other path stays as it was, and the fill keeps playing it from there.
void migrateTextVideoFillsTo45(Project &project)
{
    QHash<QString, QString> assetByPath;
    for (const QString &id : project.assetOrder())
        if (const MediaAsset *asset = project.asset(id))
            assetByPath.insert(QDir::cleanPath(asset->path), id);
    project.forEachTrackList([&](QList<Track> &tracks) {
        for (Track &track : tracks) {
            for (Clip &clip : track.clips) {
                for (TextShadingLayer &layer : clip.textStyle.layers) {
                    TextTexture &texture = layer.paint.texture;
                    if (!videoFillOf(layer) || !texture.assetId.isEmpty())
                        continue;
                    const QString id = assetByPath.value(QDir::cleanPath(texture.path));
                    if (id.isEmpty())
                        continue;
                    texture.assetId = id;
                    texture.path.clear();
                }
            }
        }
    });
}

// Before version 55 a clip transform kept its static value as a lone key at 0, so a property that had
// only ever been set read as animated wherever keys were listed. That key becomes the static value.
void migrateStaticTransformsTo55(Project &project)
{
    project.forEachTrackList([](QList<Track> &tracks) {
        for (Track &track : tracks) {
            for (Clip &clip : track.clips) {
                for (KeyframeTrack<double> *kt :
                     {&clip.opacity, &clip.positionX, &clip.positionY, &clip.scaleX, &clip.scaleY, &clip.rotation,
                      &clip.rotationX, &clip.rotationY, &clip.positionZ, &clip.perspective, &clip.anchorX,
                      &clip.anchorY, &clip.anchorZ, &clip.volume}) {
                    if (kt->keyframes().size() != 1 || kt->keyframes().firstKey() != 0)
                        continue;
                    const double value = kt->keyframes().first().value;
                    *kt = {};
                    kt->setStaticValue(value);
                }
            }
        }
    });
}

// Camera clips are skipped here; migrateCameraTo22 rewrites them.
void migrateWorldTo22(QList<Track> &tracks)
{
    for (Track &track : tracks) {
        for (Clip &clip : track.clips) {
            if (isCameraClip(clip))
                continue;
            clip.rotationX = scaledTrack(clip.rotationX, -1.0);
            clip.rotationY = scaledTrack(clip.rotationY, -1.0);
            clip.positionZ = scaledTrack(clip.positionZ, -1.0);
            if (clip.layer3d && clip.perspective.isEmpty())
                clip.perspective.setKeyframe(0, kDefaultClipPerspectiveLegacy);
        }
    }
}

// Version 22 also reworked the camera. It used to be stored in a camera frame (canvas-centred, y
// down, +z toward the viewer) as C = Rx·Ry·Rz·T(P) with the eye at C·(0, 0, d), d being the
// "perspective" track. It is now stored as the eye itself in the world (x, y, positionZ), the yaw-
// first rotation Ry·Rx·Rz (rotationY, rotationX, rotation) and the zoom (perspective). For every
// time at which any of the old tracks has a key, and at the clip start, the old camera is
// evaluated and written back as one key of each new track, so the image is identical at those
// times. The keys are plain linear ones: the tangents and eases of the old tracks described paths
// through the old parameters, and between keys the new tracks interpolate the eye and the angles
// directly, so the in-between path can differ. Euler angles are unwrapped from key to key so
// interpolation never spins the long way round.
void migrateCameraTo22(QList<Track> &tracks, double width, double height)
{
    QHash<QString, double> lensAtStart;
    for (Track &track : tracks) {
        for (Clip &clip : track.clips) {
            if (!isCameraClip(clip))
                continue;
            const KeyframeTrack<double> *sources[] = {&clip.positionX, &clip.positionY, &clip.positionZ,
                                                      &clip.rotationX,  &clip.rotationY,  &clip.rotation,
                                                      &clip.perspective};
            lensAtStart.insert(clip.id, std::max(1.0, clip.perspective.isEmpty()
                                                          ? kDefaultClipPerspectiveLegacy
                                                          : clip.perspective.evaluateAt(0)));
            QList<TimeUs> times{0};
            for (const KeyframeTrack<double> *source : sources)
                times.append(source->keyframes().keys());
            std::sort(times.begin(), times.end());
            times.erase(std::unique(times.begin(), times.end()), times.end());

            const auto at = [](const KeyframeTrack<double> &t, TimeUs time, double fallback) {
                return t.isEmpty() ? fallback : t.evaluateAt(time);
            };
            KeyframeTrack<double> x, y, z, rx, ry, rz, zoom;
            double previous[3] = {0.0, 0.0, 0.0};
            for (const TimeUs time : times) {
                const double d = std::max(1.0, at(clip.perspective, time, kDefaultClipPerspectiveLegacy));
                const double p[3] = {at(clip.positionX, time, 0.0), at(clip.positionY, time, 0.0),
                                     at(clip.positionZ, time, 0.0)};
                const double rot[3] = {at(clip.rotationX, time, 0.0), at(clip.rotationY, time, 0.0),
                                       at(clip.rotation, time, 0.0)};
                const QMatrix4x4 world = cameraWorldFromLegacy(p, rot, d, width, height);
                const QVector3D eye = world.map(QVector3D(0.f, 0.f, 0.f));
                QMatrix4x4 turn = world;
                turn.setColumn(3, QVector4D(0.f, 0.f, 0.f, 1.f));
                double angles[3];
                cameraEulerFromMatrix(turn, previous, angles);
                std::copy(angles, angles + 3, previous);
                x.setKeyframe(time, double(eye.x()));
                y.setKeyframe(time, double(eye.y()));
                z.setKeyframe(time, double(eye.z()));
                rx.setKeyframe(time, angles[0]);
                ry.setKeyframe(time, angles[1]);
                rz.setKeyframe(time, angles[2]);
                zoom.setKeyframe(time, d);
            }
            clip.positionX = x;
            clip.positionY = y;
            clip.positionZ = z;
            clip.rotationX = rx;
            clip.rotationY = ry;
            clip.rotation = rz;
            clip.perspective = zoom;
            clip.anchorX = {};
            clip.anchorY = {};
            clip.anchorZ = {};
            clip.aimAtTarget = false;
        }
    }
    // A stabilizing tracker target remembers the camera it replaced in the old numbers; read them
    // again as the eye and the yaw-first angles. The lens is taken at the camera clip's start.
    for (Track &track : tracks) {
        for (Clip &clip : track.clips) {
            for (MotionTracker &tracker : clip.motionTrackers) {
                for (TrackerTarget &target : tracker.targets) {
                    const auto lens = lensAtStart.constFind(target.clipId);
                    if (target.restCamera.size() < 6 || lens == lensAtStart.constEnd())
                        continue;
                    const double p[3] = {target.restCamera.at(0), target.restCamera.at(1), target.restCamera.at(2)};
                    const double rot[3] = {target.restCamera.at(3), target.restCamera.at(4), target.restCamera.at(5)};
                    const QMatrix4x4 world = cameraWorldFromLegacy(p, rot, lens.value(), width, height);
                    const QVector3D eye = world.map(QVector3D(0.f, 0.f, 0.f));
                    QMatrix4x4 turn = world;
                    turn.setColumn(3, QVector4D(0.f, 0.f, 0.f, 1.f));
                    const double nearest[3] = {0.0, 0.0, 0.0};
                    double angles[3];
                    cameraEulerFromMatrix(turn, nearest, angles);
                    target.restCamera = {double(eye.x()), double(eye.y()), double(eye.z()), angles[0], angles[1], angles[2]};
                }
            }
        }
    }
}

// Version 13 made a model clip a 3D layer like any other. Its pose used to live on the model: a
// size as a fraction of the project height, a "depth" lens, and rotations about glTF's y-up axes,
// with x/y the model centre's offset from the canvas centre. Now the clip's rect is the
// model's bounding-box front face, its rotations are the clip's, and the lens is its perspective.
void migrateModelPoseToTransform(QList<Track> &tracks, double width, double height)
{
    for (Track &track : tracks) {
        for (Clip &clip : track.clips) {
            if (clip.type != ClipType::Model3d)
                continue;
            const Model3dSource::LegacyPose old = clip.model3d.legacyPose;
            clip.model3d.legacyPose = {};
            const auto legacyTrack = [&old](const char *key) -> const KeyframeTrack<double> * {
                const auto it = old.keyframes.constFind(QLatin1String(key));
                return it != old.keyframes.constEnd() && !it->isEmpty() && it->enabled() ? &*it
                                                                                        : nullptr;
            };

            // The front face for one unit of span, from the rest bounds (a unit cube if unprobed).
            const QVector3D extent = clip.model3d.aabbMax - clip.model3d.aabbMin;
            const double largest = std::max({double(extent.x()), double(extent.y()), double(extent.z())});
            const double faceX = largest > 1e-6 ? std::max(double(extent.x()), largest * 1e-3) / largest : 1.0;
            const double faceY = largest > 1e-6 ? std::max(double(extent.y()), largest * 1e-3) / largest : 1.0;

            // Size and position are resampled together wherever either was keyed.
            const KeyframeTrack<double> *scale = legacyTrack("scale");
            QList<TimeUs> times;
            for (const KeyframeTrack<double> *t :
                 std::initializer_list<const KeyframeTrack<double> *>{scale, &clip.positionX, &clip.positionY}) {
                if (t)
                    times.append(t->keyframes().keys());
            }
            std::sort(times.begin(), times.end());
            times.erase(std::unique(times.begin(), times.end()), times.end());
            if (times.isEmpty())
                times.append(0);
            KeyframeTrack<double> x;
            KeyframeTrack<double> y;
            KeyframeTrack<double> w;
            KeyframeTrack<double> h;
            for (const TimeUs t : times) {
                const double span = std::max(0.01, scale ? scale->evaluateAt(t) : old.scale) * height;
                const double faceW = faceX * span;
                const double faceH = faceY * span;
                const double offsetX = clip.positionX.isEmpty() ? 0.0 : clip.positionX.evaluateAt(t);
                const double offsetY = clip.positionY.isEmpty() ? 0.0 : clip.positionY.evaluateAt(t);
                x.setKeyframe(t, offsetX + (width - faceW) / 2.0);
                y.setKeyframe(t, offsetY + (height - faceH) / 2.0);
                w.setKeyframe(t, faceW);
                h.setKeyframe(t, faceH);
            }
            clip.positionX = x;
            clip.positionY = y;
            clip.scaleX = w;
            clip.scaleY = h;

            // glTF's y is up and the canvas's is down: X and Z turn the other way round.
            const auto rotationTrack = [&](const char *key, double value, double sign) {
                if (const KeyframeTrack<double> *keyed = legacyTrack(key))
                    return scaledTrack(*keyed, sign);
                KeyframeTrack<double> out;
                if (!qFuzzyIsNull(value))
                    out.setKeyframe(0, sign * value);
                return out;
            };
            clip.rotationX = rotationTrack("rotX", old.rotX, -1.0);
            clip.rotationY = rotationTrack("rotY", old.rotY, 1.0);
            clip.rotation = rotationTrack("rotZ", old.rotZ, -1.0);

            // The old lens put the eye height / (2 * depth) px from the model's plane.
            const auto lens = [height](double depth) { return height / (2.0 * std::max(0.01, depth)); };
            KeyframeTrack<double> perspective;
            if (const KeyframeTrack<double> *depth = legacyTrack("depth")) {
                for (auto it = depth->keyframes().constBegin(); it != depth->keyframes().constEnd(); ++it)
                    perspective.setKeyframe(it.key(), lens(it.value().value));
            } else {
                perspective.setKeyframe(0, lens(old.depth));
            }
            clip.perspective = perspective;
            clip.positionZ = {};
            clip.layer3d = true;
        }
    }
}

// Version 31 moved the layout from a top-left rect (x, y, width, height) to a frame placed by its
// anchor (position, scale, frame size). Reading a version <= 30 file leaves the old rect in
// positionX/positionY/scaleX/scaleY, and the old anchor in anchorX/anchorY in px from the rect's
// top-left (empty = rect centre). One axis of it converts like this: the frame is the clip's new
// 100% size, the scale is the old size over it, the anchor is divided by that scale into frame
// pixels, and the position is the old anchor's place on the canvas. Position keys land wherever
// the top-left, the size or the anchor had one, with the easing of the first of those that does.
void migrateLayoutAxis(KeyframeTrack<double> &position, KeyframeTrack<double> &size,
                       KeyframeTrack<double> &anchor, double frame, double canvas)
{
    const KeyframeTrack<double> oldX = position;
    const KeyframeTrack<double> oldSize = size;
    const KeyframeTrack<double> oldAnchor = anchor;
    const auto valueAt = [](const KeyframeTrack<double> &track, TimeUs t, double fallback) {
        return track.isEmpty() ? fallback : track.evaluateAt(t);
    };

    KeyframeTrack<double> scale;
    if (oldSize.isEmpty()) {
        if (!qFuzzyCompare(canvas / frame + 1.0, 2.0))
            scale.setKeyframe(0, canvas / frame);
    } else {
        scale = scaledTrack(oldSize, 1.0 / frame);
    }

    QList<TimeUs> times = oldX.keyframes().keys() + oldSize.keyframes().keys() + oldAnchor.keyframes().keys();
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());

    // The old anchor sat a fixed number of px from the corner however big the box was; the new one
    // is in frame px, so it is keyed wherever the size is as well to hold the same point.
    KeyframeTrack<double> newAnchor;
    if (!oldAnchor.isEmpty()) {
        newAnchor.setEnabled(oldAnchor.enabled());
        for (const TimeUs t : times) {
            const double factor = valueAt(oldSize, t, canvas) / frame;
            const double divisor = std::abs(factor) > 1e-9 ? factor : 1.0;
            Keyframe<double> key;
            bool own = false;
            if (oldAnchor.keyframes().contains(t)) {
                key = oldAnchor.keyframes().value(t);
                own = true;
            } else if (oldSize.keyframes().contains(t)) {
                key = oldSize.keyframes().value(t);
            } else {
                key = oldX.keyframes().value(t);
            }
            key.value = oldAnchor.evaluateAt(t) / divisor;
            key.inDy = own ? key.inDy / divisor : 0.0;
            key.outDy = own ? key.outDy / divisor : 0.0;
            newAnchor.setKeyframe(t, key);
        }
    }
    KeyframeTrack<double> newPosition;
    for (const TimeUs t : times) {
        const double extent = valueAt(oldSize, t, canvas);
        Keyframe<double> key;
        double tangentScale = 1.0;
        if (oldX.keyframes().contains(t)) {
            key = oldX.keyframes().value(t);
        } else if (oldSize.keyframes().contains(t)) {
            key = oldSize.keyframes().value(t);
            tangentScale = oldAnchor.isEmpty() ? 0.5 : 0.0;
        } else {
            key = oldAnchor.keyframes().value(t);
        }
        key.value = valueAt(oldX, t, 0.0) + (oldAnchor.isEmpty() ? extent / 2.0 : oldAnchor.evaluateAt(t));
        key.inDy *= tangentScale;
        key.outDy *= tangentScale;
        newPosition.setKeyframe(t, key);
    }
    newPosition.setEnabled(!(
        (oldX.isEmpty() || !oldX.enabled()) && (oldSize.isEmpty() || !oldSize.enabled())
        && (oldAnchor.isEmpty() || !oldAnchor.enabled())));

    position = newPosition;
    size = scale;
    anchor = newAnchor;
}

void migrateClipLayoutTo31(const Project &project, Clip &clip)
{
    if (clip.type == ClipType::Audio)
        return;
    if (isCameraClip(clip)) {
        clip.scaleX = {};
        clip.scaleY = {};
        return;
    }

    const double canvasW = qMax(1, project.width());
    const double canvasH = qMax(1, project.height());
    const bool textual = clip.type == ClipType::Text || clip.type == ClipType::Subtitle
                         || clip.type == ClipType::Shape;
    const bool media = clip.type == ClipType::Video || clip.type == ClipType::Image
                       || clip.type == ClipType::Pdf || clip.type == ClipType::Vector
                       || clip.type == ClipType::Model3d;
    // A text or shape box was its own size and stays at what it was when the clip starts.
    QSizeF frame = textual ? QSizeF(clip.scaleX.isEmpty() ? canvasW : clip.scaleX.evaluateAt(0),
                                    clip.scaleY.isEmpty() ? canvasH : clip.scaleY.evaluateAt(0))
                           : clipFitFrameSize(project, clip);
    frame = QSizeF(qMax(1.0, frame.width()), qMax(1.0, frame.height()));

    if (clip.stabilizeHasRestPose) {
        const double restW = clip.stabilizeRestW > 0.0 ? clip.stabilizeRestW : canvasW;
        const double restH = clip.stabilizeRestH > 0.0 ? clip.stabilizeRestH : canvasH;
        clip.stabilizeRestX += restW / 2.0;
        clip.stabilizeRestY += restH / 2.0;
        clip.stabilizeRestW = restW / frame.width();
        clip.stabilizeRestH = restH / frame.height();
    }

    migrateLayoutAxis(clip.positionX, clip.scaleX, clip.anchorX, frame.width(), canvasW);
    migrateLayoutAxis(clip.positionY, clip.scaleY, clip.anchorY, frame.height(), canvasH);
    if (media || (textual && !qFuzzyCompare(frame.width() + 1.0, canvasW + 1.0))) {
        clip.frameW = frame.width();
    }
    if (media || (textual && !qFuzzyCompare(frame.height() + 1.0, canvasH + 1.0))) {
        clip.frameH = frame.height();
    }
}

} // namespace

Expected<Project> Project::fromDoc(ProjectDoc doc, int version, const LegacyCarry *carry)
{
    const auto fail = [](const QString &message) { return std::unexpected(message); };

    // Document format, which is bumped independently of the .drift container revision
    // ProjectBundle gates on — a newer document inside a 1.x container passes that check. Without
    // this, whatever the newer version added is dropped on read and can then be saved back over
    // the original, which looks like a successful open.
    if (version > kCurrentVersion) {
        return fail(QCoreApplication::translate(
            "Project",
            "This project was saved by a newer version of Drift "
            "(project format %1; this build reads up to %2).")
                        .arg(version)
                        .arg(kCurrentVersion));
    }

    Project project;
    project.setName(doc.projectName);
    project.setFps(doc.fps);
    project.setResolution(doc.width, doc.height);
    project.setSampleRate(doc.sampleRate);
    project.setSpatialAudio(doc.spatialAudio);
    project.setBackground(doc.background);

    for (SavedAsset &entry : doc.assets) {
        const QString id = project.addAsset(std::move(entry.asset));
        if (entry.transcript)
            project.setTranscript(id, std::move(entry.transcript));
    }
    for (const BinFolder &folder : doc.binFolders) {
        if (!folder.id.isEmpty())
            project.addBinFolder(folder);
    }

    const auto takeTracks = [&](QList<Track> tracks) {
        for (Track &track : tracks) {
            track.number = qMax(0, track.number);
            track.heightScale = qBound(0.6, track.heightScale, 4.0);
            if (!track.isTransformLayer())
                track.spanEndTrackId.clear();
            for (Clip &clip : track.clips) {
                normalizeClipAfterRead(clip);
                sortSubtitleCues(clip.subtitleCues);
                migrateClipFadeLayers(clip, version);
            }
        }
        return TrackList(std::move(tracks));
    };

    // The Project ctor seeds a 1-track default, so clearing first is required — otherwise only
    // the first saved track loads. An empty timeline is a real save (`[]`) and becomes that default.
    project.m_tracks.clear();
    if (doc.tracks.isEmpty())
        project.resetToDefaultTimeline();
    else
        project.m_tracks = takeTracks(std::move(doc.tracks));

    for (Sequence &sequence : doc.sequences) {
        if (sequence.id.isEmpty())
            continue;
        sequence.tracks = takeTracks(std::move(sequence.tracks));
        drift::ensureTrackIds(sequence.tracks);
        project.m_sequences.insert(sequence.id, std::move(sequence));
    }
    for (const QString &id : doc.openSequenceTabs) {
        if (project.m_sequences.contains(id) && !project.m_openSequenceTabs.contains(id))
            project.m_openSequenceTabs.append(id);
    }

    if (carry) {
        const auto apply = [&](QList<Track> &tracks) {
            for (Track &track : tracks) {
                for (Clip &clip : track.clips) {
                    if (const auto path = carry->stabilizePathByClipId.constFind(clip.id);
                        path != carry->stabilizePathByClipId.cend())
                        clip.legacyStabilizePath = path.value();
                    if (const auto pose = carry->poseByClipId.constFind(clip.id); pose != carry->poseByClipId.cend())
                        clip.model3d.legacyPose = pose.value();
                }
            }
        };
        project.forEachTrackList(apply);
    }

    // Lanes address their parent by id, so ids must exist before the migration runs; the second
    // pass covers the tracks the migration itself mints.
    project.ensureTrackIds();
    if (version < 4) {
        liftAdjustmentClipsToOwnTracks(project);
        // Same pass the editor runs after every edit, so load and runtime cannot drift apart on
        // where a stack is allowed to live.
        hoistClipEffectsToAdjustmentLanes(project);
    }
    if (version < 5) {
        // Masks moved off the clip onto their own adjustment lane, so they became timed and
        // combinable. Runs after the v4 pass, which is what mints the track ids a lane needs.
        migrateClipMasksToAdjustmentLanes(project);
    }
    project.forEachTrackList([](QList<Track> &tracks) {
        tracks.removeIf([](const Track &track) { return track.isAdjustmentLane() && track.clips.isEmpty(); });
    });
    if (version < 13) {
        const double width = project.width();
        const double height = project.height();
        project.forEachTrackList(
            [width, height](QList<Track> &tracks) { migrateModelPoseToTransform(tracks, width, height); });
    }
    if (version < 22) {
        const double width = project.width();
        const double height = project.height();
        project.forEachTrackList([width, height](QList<Track> &tracks) {
            migrateWorldTo22(tracks);
            migrateCameraTo22(tracks, width, height);
        });
    }
    if (version < 31) {
        const Project &loaded = project;
        project.forEachTrackList([&loaded](QList<Track> &tracks) {
            for (Track &track : tracks) {
                for (Clip &clip : track.clips)
                    migrateClipLayoutTo31(loaded, clip);
            }
        });
    }
    if (version < 45)
        migrateTextVideoFillsTo45(project);
    // Last: the earlier migrations still write a transform's static value as a key at 0.
    if (version < 55)
        migrateStaticTransformsTo55(project);
    // A dangling span end has no earlier state to recover from here, so it is cleared.
    project.forEachTrackList([](QList<Track> &tracks) {
        normalizeTransformLayers(tracks);
        normalizeCameraLayers(tracks);
        normalizeLightLayers(tracks);
        drift::ensureTrackIds(tracks);
    });
    // Version 6 added ClipType::Vector. Nothing to migrate; the bump exists so an older build
    // refuses the file instead of loading those clips as videos with no path.
    // Version 7 turned the flat text look into shading layers and the animIn/animOut kinds into
    // preset slots; textStyleFromJson migrates both in place.
    // Version 8 did the same for shapes: the flat fill/stroke became the shading stack and the
    // stroke moved from a half-width inset to an Inside layer, so a translucent stroke now sits
    // over the fill instead of beside it. shapeStyleFromJson migrates in place.
    // Version 9 added ClipType::Model3d. Nothing to migrate; same reasoning as version 6.
    // Version 10 added composite clips and the nested sequences they play. Nothing to migrate.
    // Version 11 added transform layers (Range adjustment tracks holding Transform clips). Nothing
    // to migrate; an older build would load them as effect adjustments with no effects.
    // Version 12 added the scene camera (a Camera adjustment track holding Camera clips). Nothing
    // to migrate; the bump is a gate, as for versions 6 and 9. An older build would load the
    // camera as an effect adjustment with no effects and render the whole sequence from the
    // default viewpoint — every shot framed wrongly, with nothing on screen to say why.
    // Version 13 moved a model clip's pose off the model onto the clip's transform (above).
    // Version 14 added ClipType::Pdf. Nothing to migrate; the bump is a gate, as for versions 6
    // and 9. An older build would load those clips as videos with no path.
    // Version 15 replaced a model clip's one directional key light with four point/spot lights.
    // Model3dSource::fromJson turns the old key light into light 1. The bump is a gate: an older
    // build would drop the lights and fall back to its default key light.
    // Version 16 added function-eased keyframe segments (elastic/bounce). Nothing to migrate; the
    // bump is a gate, as for versions 6 and 9. An older build would play them as straight lines.
    // Version 18 added motion trackers, the mask media time base and asset mask roles. Nothing to
    // migrate; the bump is a gate, as for versions 6 and 9. An older build would drop the
    // trackers and play a track-spanning matte by the masked clip's source time.
    // Version 21 added Mask::cropShape, the clip Shape picker's mask marker. Nothing to migrate; the
    // bump is a gate, as for versions 6 and 9. An older build would drop the marker and no longer
    // treat the mask as the clip's shape.
    // Version 23 added the teleprompter script. Nothing to migrate; the bump is a gate so an older
    // build does not silently drop the script on save.
    // Version 22 moved the 3D world to After Effects' convention (migrateWorldTo22 above).
    // Version 53 added TextLayoutMode::AutoSize. Nothing to migrate; the bump is a gate: an older build
    // would read it as a fixed box and save it as one.
    // Version 52 added Clip::ignoreCamera. Absent means false; nothing to migrate. The bump is a
    // gate: an older build would drop the flag on save.
    // Version 51 records the last applied saved-style fingerprint. Older projects carry an
    // empty fingerprint; the preset history identifies elements using an earlier saved look.
    // Version 50 added Clip::textLayoutMode / textPaddingInsideBounds and TextStyle::boxPadding* /
    // boxBorder. Absent keys keep legacy fixed-box layout and uniform padding; nothing to migrate.
    // The bump is a gate so an older build does not drop them on save.
    // Version 49 is the Glaze save root ({version, project, session, undoHistory, __recovery}).
    // migrateToV49 rewrites older files, including flat version-48 documents, before this runs.
    // Version 48 added the clip motionBlur object. Absent means off; nothing to migrate. The bump is a
    // gate: an older build would drop the setting on save.
    // Version 47 added Background::blurScalePercent. Absent means 100%; nothing to migrate. The bump
    // is a gate: an older build would drop the scale on save.
    // Version 46 added TextStyle::solid3d (extruded, bevelled text). Absent means flat text; the bump exists so
    // an older build refuses the file instead of dropping the key on save.
    // Version 44 added Effect::fromStyle (an effect a text style pack attached, swapped when another pack
    // is applied). Absent means false; nothing to migrate. The bump is a gate: an older build would drop
    // the marker on save, and the next style change would then leave the pack's effects stacked.
    // Version 43 added the `particles` text-animator prop (grains shed by a text clip's own pixels).
    // Absent keys are the defaults; nothing to migrate. The bump is a gate: an older build would drop
    // it on save.
    // Version 42 added TextShadingLayer::extrudeLong / extrudeFade / extrudeColorEnd (long shadow) and the
    // `glow` text-animator prop. Absent keys are the defaults; nothing to migrate. The bump is a gate: an
    // older build would drop them on save.
    // Version 45 made a text video fill reference a bin asset (TextTexture::assetId); migrateTextVideoFillsTo45
    // converts the paths the bin holds.
    // Version 41 added TextTexture::source / videoOffset / videoSpeed / videoLoop (a video fill for text) and
    // TextStyle::boxFrame (the box panel spans the clip's frame, for knockout text). Absent keys are the
    // defaults; nothing to migrate. The bump is a gate: an older build would drop them on save.
    // Version 40 added TextHighlight::tweenMs / ease (the Active pill's glide), WordRoleStyle::underline
    // (a per-role, optionally sweeping word underline), Karaoke selector envelopes and a role's now-played
    // emphasisAnimation. Absent keys are the defaults, so older projects render as before; nothing to
    // migrate. The bump is a gate: an older build would drop the new keys on save.
    // Version 57 added scene lights: AdjustmentKind::Light and Environment on AdjustmentScope::Light
    // tracks with the Clip::light object, and Clip::sceneLighting / castShadow on the clips they reach. Absent keys
    // mean Off and true, so older projects render as before; nothing to migrate. The bump is a gate:
    // an older build cannot read the new kinds and would drop the settings on save. Clip::sceneToneMap and
    // sceneExposure joined it before its release; absent they mean none and 1, the look from before them. So did
    // Clip::lens on Camera clips (depth of field and fog), written only when it differs from the defaults: absent
    // means both off, so a Camera clip without lens settings saves to the same bytes as before.
    // Version 56 keeps a project's user procedural packages with the project instead of in the user's
    // library. The document itself is unchanged: opening it copies the library packages its clips use
    // (ProjectFileController::openPackages). The bump is a gate: an older build would save the project
    // without its packages.
    // Version 55 moved a static clip transform from a lone key at 0 to the track's static value
    // (migrateStaticTransformsTo55 above).
    // Version 54 added rhythm maps per media file (ProjectDoc::rhythm) and the clip the user picked to
    // drive the beat grid. Files without them have no analysis yet; nothing to migrate. The bump is a
    // gate, as for versions 6 and 9: an older build would drop the maps and the user's beat corrections
    // on save.
    // Version 39 added CueWord::locked (a role or emoji a person chose, which auto emphasis keeps) and
    // CueWord::confidence. Nothing to migrate; the bump is a gate, as for versions 6 and 9: an older
    // build would drop the lock on load and re-run emphasis over the user's choice after a save.
    // Version 38 added TextStyle::caption (the caption layout block) and SubtitleCue::styleId /
    // styleOverride. Absent keys are the defaults, so older projects render as before; nothing to
    // migrate. The bump is a gate: an older build would drop the layout and the per-cue styles on save.
    // Version 37 added TextStyle::roles (the word role palette) and Clip::textWordRoles. Absent roles
    // derive from the accent rule, so older projects render as before; nothing to migrate. The bump
    // is a gate: an older build would drop the palette and the per-word roles on save.
    // Version 36 added SubtitleCue::words, the per-word timing of a cue. A cue without a words array
    // is a legacy one and keeps interpolating word times from its text; nothing to migrate. The bump
    // is a gate, as for versions 6 and 9: an older build would drop the words on load and save the
    // cue back without them.
    // Version 35 added generatedBy on clips, tracks and assets: the project-folder script that made the
    // item, which the editor locks and the script replaces. Nothing to migrate; the bump is a gate, as
    // for versions 6 and 9. An older build would drop the key on load and save the item back as plain,
    // unlocked data that the next script run duplicates.
    // Version 34 added ClipType::Generator and the text clip script (Clip::textScript). Nothing to
    // migrate; the bump is a gate, as for versions 6 and 9. An older build would load generators as
    // videos with no path and show a scripted text clip's placeholder text.
    // Version 24 added ClipType::Procedural. Nothing to migrate; the bump is a gate, as for versions
    // 6 and 9. An older build would load those clips as videos with no path.
    // Version 25 added looping clips. Nothing to migrate; the bump is a gate, as for versions 6
    // and 9. An older build would cut a looped clip off at the end of its first pass.
    // Version 26 added mask roundness. Nothing to migrate; the bump is a gate, as for versions 6
    // and 9. An older build would draw a rounded rectangle mask with sharp corners.
    // Version 27 added the Split mask shape. Nothing to migrate; the bump is a gate, as for
    // versions 6 and 9. An older build would read the shape as none and drop the mask.
    // Version 28 added the Sequence mask shape. Nothing to migrate; the bump is a gate, as for
    // versions 6 and 9. An older build would read the shape as none and drop the mask.
    // Version 33 added Mask::faceSlot, the marker on a mask generated from a face track. Nothing
    // to migrate; the bump is a gate, as for versions 6 and 9. An older build would drop the
    // marker and then lay a second set of face masks over the first instead of replacing them.
    // Version 32 made Freeform mask vertices bezier (handles and a tangent mode). A format 31 polygon
    // point is already a valid corner vertex, so there is nothing to migrate; an older build would
    // drop the handles and draw the curve as a polygon.
    // Version 31 replaced the top-left layout rect with a frame placed by its anchor
    // (migrateClipLayoutTo31 above). An older build would read every clip as sitting at the canvas
    // centre at full size.
    // Version 30 split edge fades from clip animations: fade is per-edge curve and owns opacity and
    // volume, animations are transform-only with a string kind id. Old files migrate on read, so
    // an older build would drop the per-edge curves and read the moved fades as one shared curve.
    // Version 29 added disabled clips. Nothing to migrate; the bump is a gate, as for versions 6
    // and 9. An older build would play a disabled clip and could export it.
    // Version 20 added stabilize tracker targets. Nothing to migrate; the bump is a gate, as for
    // versions 6 and 9. An older build would drop the targets and leave the clip unlocked.

    project.m_bookmarks = std::move(doc.bookmarks);
    project.m_rhythm = std::move(doc.rhythm);
    project.m_beatSourceClipId = doc.beatSourceClipId;

    project.clearWorkArea();
    if (doc.workAreaInUs && doc.workAreaOutUs) {
        project.setWorkAreaInUs(*doc.workAreaInUs);
        project.setWorkAreaOutUs(*doc.workAreaOutUs);
        if (!project.hasWorkArea())
            project.clearWorkArea();
    }

    // After the track block: an empty timeline routes through resetToDefaultTimeline(), which mints
    // a fresh id and timestamps. Read them last so a saved project keeps its own.
    if (!doc.id.isEmpty())
        project.m_id = doc.id;
    project.m_author = doc.author;
    project.m_description = doc.description;
    project.m_teleprompterScript = doc.teleprompterScript;
    if (doc.createdAt.isValid())
        project.m_createdAt = doc.createdAt;
    project.m_modifiedAt = doc.modifiedAt.isValid() ? doc.modifiedAt : project.m_createdAt;

    return project;
}

namespace {

const auto tracksOf = [](const QList<Track> &tracks) {
    QList<Track> out;
    out.reserve(tracks.size());
    for (const Track &track : tracks)
        out.append(track);
    return out;
};

} // namespace

ProjectDoc Project::toDoc(bool includeTranscripts) const
{
    ProjectDoc doc;
    doc.projectName = m_name;
    doc.id = m_id;
    doc.author = m_author;
    doc.description = m_description;
    doc.teleprompterScript = m_teleprompterScript;
    doc.createdAt = m_createdAt;
    doc.modifiedAt = m_modifiedAt;
    doc.fps = m_fps;
    doc.width = m_width;
    doc.height = m_height;
    doc.sampleRate = m_sampleRate;
    doc.spatialAudio = m_spatialAudio;
    doc.background = m_background;
    doc.bookmarks = m_bookmarks;
    doc.rhythm = m_rhythm;
    std::sort(doc.rhythm.begin(), doc.rhythm.end(),
              [](const SourceRhythm &a, const SourceRhythm &b) { return a.source.path < b.source.path; });
    doc.beatSourceClipId = m_beatSourceClipId;
    doc.openSequenceTabs = m_openSequenceTabs;
    if (hasWorkArea()) {
        doc.workAreaInUs = m_workAreaInUs;
        doc.workAreaOutUs = m_workAreaOutUs;
    }
    // Written as if the main timeline were open, so which tab is active never changes the file.
    doc.tracks = tracksOf(rootTracks());
    QStringList sequenceIds = m_sequences.keys();
    sequenceIds.sort();
    for (const QString &id : sequenceIds) {
        Sequence sequence;
        sequence.id = id;
        sequence.tracks = tracksOf(sequenceTracks(id));
        doc.sequences.append(std::move(sequence));
    }
    for (const QString &id : m_assetOrder) {
        const MediaAsset *assetPtr = asset(id);
        if (!assetPtr)
            continue;
        SavedAsset saved{*assetPtr, {}};
        if (includeTranscripts)
            saved.transcript = m_transcripts.value(id);
        doc.assets.append(std::move(saved));
    }
    for (const QString &id : m_binFolderOrder) {
        if (const BinFolder *folderPtr = binFolder(id))
            doc.binFolders.append(*folderPtr);
    }
    return doc;
}

QJsonObject Project::toJson(bool includeTranscripts) const
{
    // Flat project document: version plus the project object. Save files split the root in
    // writeProjectFile; the folder and the tests that round-trip a project keep this shape.
    QJsonObject doc = QJsonDocument::fromJson(json::write(toDoc(includeTranscripts))).object();
    doc.insert(QStringLiteral("version"), kCurrentVersion);
    return doc;
}

QByteArray Project::toCompactJson() const
{
    return json::write(toDoc(false));
}

QString Project::contentHash() const
{
    return QString::fromLatin1(
        QCryptographicHash::hash(toCompactJson(), QCryptographicHash::Sha256).toHex());
}

namespace {

using Generic = json::Generic;
using Object = Generic::object_t;

Generic *field(Object &object, std::string_view key)
{
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &it->second;
}

bool hasField(const Object &object, std::string_view key)
{
    return object.contains(key);
}

// A current flat project document ({version, tracks, ...}) is what toJson and the project folder
// still hand around. The save root is {version, project}. Wrap the flat one so one reader handles both.
void wrapFlatProject(Generic &root, int version)
{
    auto *object = root.get_if<Object>();
    if (!object)
        return;
    // The project folder keeps guides next to the project document. A strict project object has
    // no session keys, so they move up beside it, the way an old save's session keys do.
    static constexpr const char *kSessionKeys[] = {
        "playheadUs", "playheadSeconds", "snapEnabled", "rippleEnabled", "allowClipOverlap",
        "mediaViewMode", "mediaGridMode", "loopWorkArea", "undoHistorySettings", "guides"};
    Generic session;
    session.data = Object{};
    bool anySession = false;
    for (const char *key : kSessionKeys) {
        if (!hasField(*object, key))
            continue;
        const auto it = object->find(std::string_view(key));
        session[key] = std::move(it->second);
        object->erase(it);
        anySession = true;
    }
    object->erase(std::string_view("version"));
    Generic project = std::move(root);
    root = Generic{};
    root.data = Object{};
    root["version"].data = int64_t(version);
    root["project"] = std::move(project);
    if (anySession)
        root["session"] = std::move(session);
}

QString newerThanThisBuild(int version)
{
    return QCoreApplication::translate(
               "Project",
               "This project was saved by a newer version of Drift "
               "(project format %1; this build reads up to %2).")
        .arg(version)
        .arg(Project::kCurrentVersion);
}

} // namespace

Expected<Project> Project::fromJson(const QJsonObject &object)
{
    const auto loaded = readProjectFile(QJsonDocument(object).toJson(QJsonDocument::Compact));
    if (!loaded)
        return std::unexpected(loaded.error());
    return std::move(loaded->project);
}

Expected<LoadedSave> readProjectFile(QByteArrayView bytes)
{
    Generic root;
    const std::string_view text(bytes.data(), size_t(bytes.size()));
    if (const auto ec = glz::read<json::detail::kReadOpts>(root, text))
        return std::unexpected(QStringLiteral("Invalid project file"));
    auto *object = root.get_if<Object>();
    if (!object)
        return std::unexpected(QStringLiteral("Invalid project file"));

    int version = 1;
    if (const Generic *value = field(*object, "version"); value && value->is_number())
        version = int(value->as_number());
    if (version > Project::kCurrentVersion)
        return std::unexpected(newerThanThisBuild(version));

    const bool flat = hasField(*object, "tracks") && !hasField(*object, "project");
    LegacyCarry carry;
    QList<MigratedState> migrated;
    if (version < Project::kCurrentVersion)
        migrateToV49(root, version, carry, migrated);
    else if (flat)
        wrapFlatProject(root, version);
    object = root.get_if<Object>();
    if (!object)
        return std::unexpected(QStringLiteral("Invalid project file"));

    Generic *projectValue = field(*object, "project");
    auto *projectObject = projectValue ? projectValue->get_if<Object>() : nullptr;
    const Generic *tracks = projectObject ? field(*projectObject, "tracks") : nullptr;
    if (!tracks || !tracks->is_array())
        return std::unexpected(QCoreApplication::translate("Project", "This file isn’t a Drift project."));

    auto file = json::read<json::wire::SaveFile>(json::writeGeneric(root));
    if (!file)
        return std::unexpected(file.error());

    auto project = Project::fromDoc(file->project, version, version < Project::kCurrentVersion ? &carry : nullptr);
    if (!project)
        return std::unexpected(project.error());

    LoadedSave loaded;
    loaded.project = std::move(*project);
    loaded.session = file->session;
    loaded.recovery = file->recovery;
    if (file->undoHistory && !file->undoHistory->steps.empty()) {
        StoredHistory history;
        bool ok = true;
        history.states.reserve(qsizetype(file->undoHistory->states.size()));
        for (size_t i = 0; i < file->undoHistory->states.size(); ++i) {
            int stateVersion = version;
            const LegacyCarry *stateCarry = nullptr;
            if (i < size_t(migrated.size())) {
                stateVersion = migrated.at(int(i)).version;
                stateCarry = &migrated.at(int(i)).carry;
            }
            auto state = Project::fromDoc(std::move(file->undoHistory->states[i]), stateVersion, stateCarry);
            if (!state) {
                ok = false;
                break;
            }
            history.states.append(std::move(*state));
        }
        if (ok) {
            for (const json::wire::HistoryStep &step : file->undoHistory->steps) {
                if (step.before < 0 || step.before >= history.states.size() || step.after < 0
                    || step.after >= history.states.size()) {
                    ok = false;
                    break;
                }
                history.steps.append({step.before, step.after, step.text});
            }
        }
        if (ok) {
            history.index = qBound(0, file->undoHistory->index, int(history.steps.size()));
            loaded.history = std::move(history);
        }
    }
    return loaded;
}

QByteArray writeProjectFile(const Project &project, const SaveParts &parts, bool pretty)
{
    json::wire::SaveFile file;
    file.version = Project::kCurrentVersion;
    file.project = project.toDoc(true);
    file.session = parts.session;
    file.undoHistory = parts.history;
    file.recovery = parts.recovery;
    return json::write(file, pretty);
}

namespace {

// A non-empty QString owns a data block: its header plus the UTF-16 payload, rounded up the way
// the allocator hands out blocks. An empty one owns nothing but the shared null.
qint64 stringBytes(const QString &text)
{
    return text.isEmpty() ? 0 : 32 + qint64(text.size()) * 2;
}

// QMap keeps a red-black tree node per key: the key, the value and the links between them.
qint64 keyframeBytes(const KeyframeTrack<double> &track)
{
    return qint64(track.keyframes().size()) * (qint64(sizeof(TimeUs)) + qint64(sizeof(Keyframe<double>)) + 48);
}

// The clip's own animation. This list mirrors the tracks clipToJson writes; a track missing here
// costs the estimate the keys on it, nothing worse.
qint64 clipKeyframeBytes(const Clip &clip)
{
    qint64 bytes = 0;
    for (const KeyframeTrack<double> *track :
         {&clip.opacity, &clip.positionX, &clip.positionY, &clip.scaleX, &clip.scaleY,
          &clip.rotation, &clip.volume, &clip.rotationX, &clip.rotationY, &clip.positionZ,
          &clip.perspective, &clip.anchorX, &clip.anchorY, &clip.anchorZ,
          &clip.light.intensity, &clip.light.range, &clip.light.cone, &clip.light.rotation,
          &clip.lens.focusDistance, &clip.lens.fStop, &clip.lens.fogStart, &clip.lens.fogDensity})
        bytes += keyframeBytes(*track);
    for (const SpatialParam &param : kSpatialParams)
        bytes += keyframeBytes(clip.spatial.*param.track);
    return bytes;
}

qint64 effectsBytes(const QList<Effect> &effects)
{
    qint64 bytes = 0;
    for (const Effect &effect : effects) {
        bytes += qint64(sizeof(Effect)) + stringBytes(effect.name) + stringBytes(effect.catalogId);
        for (auto it = effect.parameters.cbegin(); it != effect.parameters.cend(); ++it)
            bytes += stringBytes(it.key()) + qint64(sizeof(QVariant)) + 48;
        for (auto it = effect.paramKeyframes.cbegin(); it != effect.paramKeyframes.cend(); ++it)
            bytes += stringBytes(it.key()) + 48 + keyframeBytes(it.value());
    }
    return bytes;
}

// Captions dominate a transcribed project: a cue per line, a word per token, each with its own
// text and timing.
qint64 cuesBytes(const QList<SubtitleCue> &cues)
{
    qint64 bytes = 0;
    for (const SubtitleCue &cue : cues) {
        bytes += qint64(sizeof(SubtitleCue)) + stringBytes(cue.text) + stringBytes(cue.source)
            + stringBytes(cue.styleId);
        // A style override is parsed JSON: nodes, not the text it came from.
        bytes += qint64(cue.styleOverride.size()) * 96;
        for (const CueWord &word : cue.words)
            bytes += qint64(sizeof(CueWord)) + stringBytes(word.text) + stringBytes(word.emoji)
                + (word.style ? 48 + stringBytes(word.style->color) : 0);
    }
    return bytes;
}

// A tracker holds a sample per analysed frame, and a planar one a 3x3 homography as well, so a
// few minutes of tracked footage outweighs everything else on the clip.
qint64 trackersBytes(const QList<MotionTracker> &trackers)
{
    qint64 bytes = 0;
    for (const MotionTracker &tracker : trackers) {
        bytes += qint64(sizeof(MotionTracker)) + stringBytes(tracker.id) + stringBytes(tracker.name);
        for (const TrackPoint &point : tracker.points)
            bytes += qint64(sizeof(TrackPoint))
                + qint64(point.samples.size()) * (qint64(sizeof(TimeUs)) + qint64(sizeof(TrackSample)) + 48);
        bytes += qint64(tracker.planarRegion.size()) * qint64(sizeof(QPointF));
        bytes += qint64(tracker.homographies.size())
            * (qint64(sizeof(TimeUs)) + qint64(sizeof(std::array<double, 9>)) + 48);
        bytes += qint64(tracker.targets.size()) * qint64(sizeof(TrackerTarget));
    }
    return bytes;
}

qint64 clipBytes(const Clip &clip)
{
    // sizeof(Clip) covers the scalars and the empty containers; only what they point at is added.
    qint64 bytes = qint64(sizeof(Clip)) + stringBytes(clip.id) + stringBytes(clip.assetId)
        + stringBytes(clip.name) + stringBytes(clip.label) + stringBytes(clip.textContent)
        + stringBytes(clip.textScript) + stringBytes(clip.path) + stringBytes(clip.sequenceId);
    bytes += cuesBytes(clip.subtitleCues);
    bytes += clipKeyframeBytes(clip);
    bytes += effectsBytes(clip.effects) + effectsBytes(clip.audioEffects);
    bytes += trackersBytes(clip.motionTrackers);
    return bytes;
}

qint64 tracksBytes(const QList<Track> &tracks)
{
    qint64 bytes = 0;
    for (const Track &track : tracks) {
        bytes += qint64(sizeof(Track)) + stringBytes(track.id) + stringBytes(track.name);
        bytes += qint64(track.transitions.size()) * qint64(sizeof(Transition));
        for (const Clip &clip : track.clips)
            bytes += clipBytes(clip);
    }
    return bytes;
}

} // namespace

qint64 Project::estimatedBytes() const
{
    qint64 bytes = qint64(sizeof(Project)) + stringBytes(m_name) + stringBytes(m_description)
        + stringBytes(m_teleprompterScript);
    bytes += tracksBytes(m_tracks);
    for (const Sequence &sequence : m_sequences)
        bytes += tracksBytes(sequence.tracks);
    for (const MediaAsset &asset : m_assetsById)
        bytes += qint64(sizeof(MediaAsset)) + stringBytes(asset.path) + stringBytes(asset.name)
            + stringBytes(asset.thumbnailPath);
    bytes += qint64(m_bookmarks.size()) * qint64(sizeof(Bookmark));
    for (const SourceRhythm &r : m_rhythm) {
        bytes += qint64(r.detected.beats.size()) * qint64(sizeof(RhythmBeat))
                 + qint64(r.detected.onsets.size()) * qint64(sizeof(RhythmOnset))
                 + qint64(r.detected.hits.size()) * qint64(sizeof(RhythmHit))
                 + qint64(r.detected.energy.size()) * qint64(sizeof(float));
    }
    return bytes;
}

} // namespace drift
