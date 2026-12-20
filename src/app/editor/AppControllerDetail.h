#pragma once

#include "core/project/clip/Clip.h"
#include "app/editor/AssetDropViews.h"
#include "app/editor/GraphicClipViews.h"
#include "app/editor/MaskView.h"
#include "core/effects/Mask.h"
#include "core/project/Project.h"
#include "core/project/Transition.h"

#include <QSet>
#include <QString>
#include <QUrl>

#include <QMatrix4x4>
#include <QTransform>
#include <QVariantList>
#include <QVariantMap>

#include <optional>

// Helpers private to AppController.cpp that PreviewController shares. Not API.
namespace drift::appdetail {

double clipTransformValue(const drift::KeyframeTrack<double> &track, drift::TimeUs relative,
                          double defaultValue);
// The edit rule (see drift::KeyWrite) for one track. Returns false when the edit belongs to the
// property's static value, which the caller owns: only it knows where that value lives.
bool keyTrackValue(drift::KeyframeTrack<double> &track, drift::TimeUs relative, double value,
                   drift::KeyWrite mode, bool record);
// The same for a clip transform, whose static value lives on the track. An edit that leaves the
// value where it is writes nothing; returns whether it wrote.
bool writeKeyframeValue(drift::KeyframeTrack<double> &track, drift::TimeUs relative, double value,
                        drift::KeyWrite mode, bool record);
// A timeline time as a key time on `clip`, clamped to the clip: a key outside it can never be seen.
drift::TimeUs clipRelativeUs(const drift::Clip &clip, drift::TimeUs timelineUs);
bool clipAcceptsPreviewTransform(const drift::Clip &clip);
// Drops position and scale (back to the canvas centre at 100%) and the frame (back to the canvas).
void clearClipLayout(drift::Clip &clip);
// Re-derives the frame of a media clip after its source orientation or crop changed; scale and
// position stay, so the clip keeps its percentage.
void refreshClipFrame(const drift::Project &project, drift::Clip &clip);
// A text, shape or sticker box: the frame is the box and the position its centre.
void setClipFrameBox(drift::Clip &clip, double x, double y, double w, double h);
MaskView maskToView(const drift::Mask &m, drift::TimeUs timelineStart = 0);
// The shape, vector, model and PDF views as MCP and the clip map write them: the serializer output
// minus the keys the old maps only wrote in some cases, with the renamed fields under their MCP
// names. A result writes its report's keys flat, beside the clip's id (when set), track and index
// (when >= 0) and its non-empty error lists.
QVariantMap shapeStyleViewToVariant(const ShapeStyleView &view);
QVariantMap vectorSourceViewToVariant(const VectorSourceView &view);
QVariantMap vectorSlotViewToVariant(const VectorSlotView &view);
QVariantMap vectorInspectViewToVariant(const VectorInspectView &view);
QVariantMap vectorClipResultToVariant(const VectorClipResult &result);
QVariantMap model3dSourceViewToVariant(const Model3dSourceView &view);
QVariantMap model3dInspectViewToVariant(const Model3dInspectView &view);
QVariantMap model3dClipResultToVariant(const Model3dClipResult &result);
QVariantMap pdfSourceViewToVariant(const PdfSourceView &view);
// A mask vertex as the {x, y, inX, inY, outX, outY, mode} map QML and MCP exchange; x/y is the
// anchor, so code that only reads a point's position keeps working. The reverse also takes a bare
// [x, y] pair, and anything without handles becomes a corner.
QVariantMap maskVertexToMap(const drift::ShapeVertex &v);
drift::ShapeVertex maskVertexFromVariant(const QVariant &value);
QVariantList maskVerticesToVariant(const QVector<drift::ShapeVertex> &vertices);
QVector<drift::ShapeVertex> maskVerticesFromVariant(const QVariantList &list);
QVariantList transformToList(const QTransform &t);
// A 2D homography as a 4x4 on (x, y, z, w) that leaves z alone: what a QtQuick Matrix4x4 needs.
QMatrix4x4 liftHomography(const QTransform &t);
std::optional<drift::ClipType> placeableClipType(const QString &kind);
bool isClipTargetedKind(const QString &kind);
drift::AssetDropPlan rejectDrop(const QString &message = QString());
// Carry keyframe times from a clip onto the retimed copy through the source moment each key sits on.
void remapKeyframesForRetime(drift::Clip &dst, const drift::Clip &src);

Transition *findTransition(Track &track, const QString &transitionId);
Transition *findTransitionBetween(Track &track, const QString &fromId, const QString &toId);

// The clips a video transition's two clips are linked to, when those sit back to back on one audio
// track: where the same transition's sound belongs once the audio has been separated out.
struct LinkedAudioPair
{
    int track = -1;
    QString fromId;
    QString toId;
    bool valid() const { return track >= 0; }
};
LinkedAudioPair linkedAudioPairFor(const Project &project, const Track &track,
                                   const QString &fromClipId, const QString &toClipId);
// The audio-track twin of a video transition, or null.
Transition *mirroredAudioTransition(Project &project, int trackIndex, const Transition &t);

void syncLinkedPartnersFrom(Project &project, const Clip &source,
                            const QSet<QString> &skipClipIds = {});

} // namespace drift::appdetail

// Defined in AppController.cpp; also used by MediaBinController.cpp.
bool writeTargetIsDisposable(const QUrl &url);
#ifdef Q_OS_ANDROID
QString materializeContentUrl(const QUrl &url);
#endif
