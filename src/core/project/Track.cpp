#include "core/project/Track.h"

#include "core/project/ProjectJson.h"

namespace drift {

QString trackTypeToString(TrackType v)
{
    return json::enumName(v);
}

TrackType trackTypeFromString(const QString &s)
{
    return json::enumFromName<TrackType>(s).value_or(TrackType::Video);
}

QString adjustmentScopeToString(AdjustmentScope v)
{
    return json::enumName(v);
}

AdjustmentScope adjustmentScopeFromString(const QString &s)
{
    return json::enumFromName<AdjustmentScope>(s).value_or(AdjustmentScope::AllBelow);
}

bool Track::allowsClipType(ClipType clipType) const
{
    switch (type) {
    case TrackType::Audio:
        return clipType == ClipType::Audio;
    case TrackType::Text:
        return clipType == ClipType::Text;
    case TrackType::Subtitle:
        return clipType == ClipType::Subtitle;
    case TrackType::Shape:
        return clipType == ClipType::Image || clipType == ClipType::Shape
            || clipType == ClipType::Vector || clipType == ClipType::Model3d
            || clipType == ClipType::Pdf || clipType == ClipType::Procedural
            || clipType == ClipType::Generator;
    case TrackType::Video:
        return clipType == ClipType::Video || clipType == ClipType::Composite;
    case TrackType::Adjustment:
        return clipType == ClipType::Adjustment;
    }
    return false;
}

bool Track::acceptsClip(const Clip &clip) const
{
    if (!allowsClipType(clip.type))
        return false;
    if (clip.type != ClipType::Adjustment)
        return true;
    if ((clip.adjustmentKind == AdjustmentKind::Camera) != isCameraLayer())
        return false;
    const bool lights = clip.adjustmentKind == AdjustmentKind::Light || clip.adjustmentKind == AdjustmentKind::Environment;
    if (lights != isLightLayer())
        return false;
    return (clip.adjustmentKind == AdjustmentKind::Transform) == isTransformLayer();
}

QString trackNumberKind(const Track &track)
{
    if (track.isAdjustmentLane() || track.isCameraLayer())
        return {};
    if (track.isTransformLayer())
        return QStringLiteral("transform");
    if (track.isLightLayer())
        return QStringLiteral("light");
    return trackTypeToString(track.type);
}

QString trackDefaultLabel(const Track &track)
{
    if (!track.name.isEmpty())
        return track.name;
    if (track.isCameraLayer())
        return QStringLiteral("Camera");
    // A nested lane is named after what it holds, as its row in the timeline is.
    if (track.isAdjustmentLane()) {
        const AdjustmentKind kind = track.clips.isEmpty() ? AdjustmentKind::VideoEffects
                                                          : track.clips.first().adjustmentKind;
        return kind == AdjustmentKind::AudioEffects ? QStringLiteral("Audio FX")
               : kind == AdjustmentKind::Mask       ? QStringLiteral("Mask")
                                                    : QStringLiteral("Effects");
    }
    QString type;
    if (track.isTransformLayer()) {
        type = QStringLiteral("Transform");
    } else if (track.isLightLayer()) {
        type = QStringLiteral("Light");
    } else {
        switch (track.type) {
        case TrackType::Video: type = QStringLiteral("Video"); break;
        case TrackType::Audio: type = QStringLiteral("Audio"); break;
        case TrackType::Text: type = QStringLiteral("Text"); break;
        case TrackType::Subtitle: type = QStringLiteral("Subtitle"); break;
        case TrackType::Shape: type = QStringLiteral("Graphic"); break;
        case TrackType::Adjustment: type = QStringLiteral("Adjustment"); break;
        }
    }
    return track.number > 0 ? QStringLiteral("%1 %2").arg(type).arg(track.number) : type;
}

bool anyTrackSoloed(const QList<Track> &tracks)
{
    for (const Track &track : tracks) {
        if (track.solo)
            return true;
    }
    return false;
}

} // namespace drift

namespace drift::json {

template Expected<Track> read<Track>(QByteArrayView);
template QByteArray write<Track>(const Track &, bool);

} // namespace drift::json
