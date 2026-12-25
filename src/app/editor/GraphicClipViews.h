#pragma once

#include <QList>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVector>
#include <QtCore/qobjectdefs.h>

#include "app/editor/TextStyleViews.h"
#include "app/editor/sessions/KeyframePointView.h"
#include "app/qmldata/KeyValueEntry.h"
#include "core/shapes/ShapeVertex.h"

namespace drift {

// Results and options of the shape, vector, 3D model, PDF, procedural and generator clip producers
// in AppController. QML reads the fields, MCP serializes the results through drift::json (app/mcp/ViewJson.h). Field names
// and C++ types are the keys and value types the old map builders wrote; keys those maps left out
// in some cases are dropped when the view is serialized (the appdetail *ViewToVariant helpers),
// not here. Keyframe times are timeline seconds.

struct PdfInspectView
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(int pageCount MEMBER pageCount FINAL)
    Q_PROPERTY(bool addonAvailable MEMBER addonAvailable FINAL)
    Q_PROPERTY(QString addonId MEMBER addonId FINAL)
public:
    bool ok = false;
    QString error;
    QString path;
    int pageCount = 0;
    bool addonAvailable = false;
    QString addonId;
    bool operator==(const PdfInspectView &) const = default;
};

// What the procedural clip's last render reported. `known` is false when the clip has no report.
struct ProceduralDiagnosticsView
{
    Q_GADGET
    Q_PROPERTY(bool known MEMBER known FINAL)
    Q_PROPERTY(QString packageId MEMBER packageId FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QStringList errors MEMBER errors FINAL)
    Q_PROPERTY(QStringList log MEMBER log FINAL)
    Q_PROPERTY(quint64 serial MEMBER serial FINAL)
public:
    bool known = false;
    QString packageId;
    QString error;
    QStringList errors;
    QStringList log;
    quint64 serial = 0;
    bool operator==(const ProceduralDiagnosticsView &) const = default;
};

struct ProceduralClipOptions
{
    Q_GADGET
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(int seed MEMBER seed FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> params MEMBER params FINAL)
public:
    double duration = 0.0; // seconds; 0 takes the default
    int seed = 0;
    QString name; // empty takes the package's name
    QList<drift::KeyValueEntry> params; // by parameter key, over the package's defaults
    bool operator==(const ProceduralClipOptions &) const = default;
};

struct GeneratorClipOptions
{
    Q_GADGET
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(bool seeded MEMBER seeded FINAL)
    Q_PROPERTY(int seed MEMBER seed FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> params MEMBER params FINAL)
public:
    double duration = 0.0; // seconds; 0 takes the kind's or preset's default
    bool seeded = false; // false: the seed is derived from the clip id
    int seed = 0;
    QString name; // empty takes the preset's or kind's label
    QList<drift::KeyValueEntry> params; // by parameter key, over the defaults
    bool operator==(const GeneratorClipOptions &) const = default;
};

struct ProceduralClipResult
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int index MEMBER index FINAL)
public:
    bool ok = false;
    QString error;
    QString id;
    int track = -1;
    int index = -1;
    bool operator==(const ProceduralClipResult &) const = default;
};

struct GeneratorClipResult
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
public:
    bool ok = false;
    QString error;
    QString id;
    int track = -1;
    int index = -1;
    QString kind;
    bool operator==(const GeneratorClipResult &) const = default;
};

// A path vertex in the clip's normalized box; tangents are offsets from the vertex. `smooth` is the
// overlay's older spelling of `mode` (mirrored or not); a `mode` that disagrees with it is dropped.
struct ShapeVertexView
{
    Q_GADGET
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double inX MEMBER inX FINAL)
    Q_PROPERTY(double inY MEMBER inY FINAL)
    Q_PROPERTY(double outX MEMBER outX FINAL)
    Q_PROPERTY(double outY MEMBER outY FINAL)
    Q_PROPERTY(bool smooth MEMBER smooth FINAL)
    Q_PROPERTY(QString mode MEMBER mode FINAL)
public:
    double x = 0.0;
    double y = 0.0;
    double inX = 0.0;
    double inY = 0.0;
    double outX = 0.0;
    double outY = 0.0;
    bool smooth = false;
    QString mode = QStringLiteral("corner");
    bool operator==(const ShapeVertexView &) const = default;
};

struct ShapeContourView
{
    Q_GADGET
    Q_PROPERTY(QList<drift::ShapeVertexView> vertices MEMBER vertices FINAL)
    Q_PROPERTY(bool closed MEMBER closed FINAL)
public:
    QList<ShapeVertexView> vertices;
    bool closed = true;

    static QList<ShapeContourView> fromShapes(const QVector<ShapeContour> &contours)
    {
        QList<ShapeContourView> out;
        out.reserve(contours.size());
        for (const ShapeContour &contour : contours) {
            ShapeContourView view;
            view.closed = contour.closed;
            view.vertices.reserve(contour.vertices.size());
            for (const ShapeVertex &v : contour.vertices)
                view.vertices.append({v.p.x(), v.p.y(), v.in.x(), v.in.y(), v.out.x(), v.out.y(), v.smooth(),
                                      tangentModeToString(v.mode)});
            out.append(view);
        }
        return out;
    }
    // Contours without vertices are dropped.
    static QVector<ShapeContour> toShapes(const QList<ShapeContourView> &contours)
    {
        QVector<ShapeContour> out;
        for (const ShapeContourView &view : contours) {
            ShapeContour contour;
            contour.closed = view.closed;
            for (const ShapeVertexView &v : view.vertices) {
                TangentMode mode = v.smooth ? TangentMode::Mirrored : TangentMode::Corner;
                const TangentMode given = tangentModeFromString(v.mode);
                if (tangentModeIsSmooth(given) == v.smooth)
                    mode = given;
                contour.vertices.append({QPointF(v.x, v.y), QPointF(v.inX, v.inY), QPointF(v.outX, v.outY), mode});
            }
            if (!contour.vertices.isEmpty())
                out.append(contour);
        }
        return out;
    }

    bool operator==(const ShapeContourView &) const = default;
};

// `path` (the contours as SVG path data) means something on Path shapes only; `pathKeyTimes` are
// the path keys' timeline seconds.
struct ShapeStyleView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QList<drift::ShadingLayerView> layers MEMBER layers FINAL)
    Q_PROPERTY(double cornerRadius MEMBER cornerRadius FINAL)
    Q_PROPERTY(int points MEMBER points FINAL)
    Q_PROPERTY(double innerRatio MEMBER innerRatio FINAL)
    Q_PROPERTY(double headSize MEMBER headSize FINAL)
    Q_PROPERTY(double thickness MEMBER thickness FINAL)
    Q_PROPERTY(double tailX MEMBER tailX FINAL)
    Q_PROPERTY(double tailSize MEMBER tailSize FINAL)
    Q_PROPERTY(double sweep MEMBER sweep FINAL)
    Q_PROPERTY(QString fillRule MEMBER fillRule FINAL)
    Q_PROPERTY(QList<drift::ShapeContourView> contours MEMBER contours FINAL)
    Q_PROPERTY(bool pathAnimated MEMBER pathAnimated FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QList<double> pathKeyTimes MEMBER pathKeyTimes FINAL)
    Q_PROPERTY(QList<drift::KeyframeTrackEntry> keyframes MEMBER keyframes FINAL)
public:
    QString kind;
    QList<ShadingLayerView> layers;
    double cornerRadius = 0.0;
    int points = 5;
    double innerRatio = 0.5;
    double headSize = 0.4;
    double thickness = 0.4;
    double tailX = 0.25;
    double tailSize = 0.2;
    double sweep = 270.0;
    QString fillRule;
    QList<ShapeContourView> contours;
    bool pathAnimated = false;
    QString path;
    QList<double> pathKeyTimes;
    QList<KeyframeTrackEntry> keyframes;
    bool operator==(const ShapeStyleView &) const = default;
};

// A vector clip's document metadata (the document itself has its own getter). `slots` holds the
// overrides by slot id. `isInline` is "inline" over MCP (a C++ keyword); `slots` is a Qt macro, so
// the overrides are `slotValues` here and "slots" over MCP.
struct VectorSourceView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(bool isInline MEMBER isInline FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QString hash MEMBER hash FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
    Q_PROPERTY(double fps MEMBER fps FINAL)
    Q_PROPERTY(double durationSec MEMBER durationSec FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString fit MEMBER fit FINAL)
    Q_PROPERTY(QString loop MEMBER loop FINAL)
    Q_PROPERTY(double offset MEMBER offset FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> slotValues MEMBER slotValues FINAL)
    Q_PROPERTY(QList<drift::KeyframeTrackEntry> keyframes MEMBER keyframes FINAL)
public:
    QString kind;
    bool isInline = false;
    QString path;
    QString hash;
    int width = 0;
    int height = 0;
    double fps = 0.0;
    double durationSec = 0.0;
    QString title;
    QString fit;
    QString loop;
    double offset = 0.0;
    QList<KeyValueEntry> slotValues;
    QList<KeyframeTrackEntry> keyframes;
    bool operator==(const VectorSourceView &) const = default;
};

struct VectorLayerView
{
    Q_GADGET
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(double width MEMBER width FINAL)
    Q_PROPERTY(double height MEMBER height FINAL)
    Q_PROPERTY(double inSec MEMBER inSec FINAL)
    Q_PROPERTY(double outSec MEMBER outSec FINAL)
public:
    QString name;
    double width = 0.0;
    double height = 0.0;
    double inSec = 0.0;
    double outSec = 0.0;
    bool operator==(const VectorLayerView &) const = default;
};

// A declared slot (`value` unset) or, from vectorSlots(), a slot with the clip's override in
// `value` (invalid, so undefined in QML and left out over MCP, when there is none).
struct VectorSlotView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QVariant value MEMBER value FINAL)
public:
    QString id;
    QString type;
    QVariant value;
    bool operator==(const VectorSlotView &) const = default;
};

struct VectorNamedPropertyView
{
    Q_GADGET
    Q_PROPERTY(QString node MEMBER node FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
public:
    QString node;
    QString type;
    bool operator==(const VectorNamedPropertyView &) const = default;
};

struct VectorMarkerView
{
    Q_GADGET
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(double t0 MEMBER t0 FINAL)
    Q_PROPERTY(double t1 MEMBER t1 FINAL)
public:
    QString name;
    double t0 = 0.0;
    double t1 = 0.0;
    bool operator==(const VectorMarkerView &) const = default;
};

struct VectorSvgElementView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString tag MEMBER tag FINAL)
    Q_PROPERTY(QStringList classes MEMBER classes FINAL)
    Q_PROPERTY(bool inDefs MEMBER inDefs FINAL)
    Q_PROPERTY(QString fill MEMBER fill FINAL)
    Q_PROPERTY(QString stroke MEMBER stroke FINAL)
    Q_PROPERTY(QString strokeWidth MEMBER strokeWidth FINAL)
    Q_PROPERTY(QString opacity MEMBER opacity FINAL)
public:
    QString id;
    QString tag;
    QStringList classes;
    bool inDefs = false;
    QString fill;
    QString stroke;
    QString strokeWidth;
    QString opacity;
    bool operator==(const VectorSvgElementView &) const = default;
};

// What a Lottie or SVG document declares (drift::vec::InspectReport). A failed report means only
// ok, error, kind and unsupported; `elements` is for SVG only. `slotInfos` is "slots" over MCP.
struct VectorInspectView
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString version MEMBER version FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(double fps MEMBER fps FINAL)
    Q_PROPERTY(double durationSec MEMBER durationSec FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
    Q_PROPERTY(QList<drift::VectorLayerView> layers MEMBER layers FINAL)
    Q_PROPERTY(QList<drift::VectorSlotView> slotInfos MEMBER slotInfos FINAL)
    Q_PROPERTY(QList<drift::VectorNamedPropertyView> namedProperties MEMBER namedProperties FINAL)
    Q_PROPERTY(QStringList fonts MEMBER fonts FINAL)
    Q_PROPERTY(QList<drift::VectorMarkerView> markers MEMBER markers FINAL)
    Q_PROPERTY(QStringList expressions MEMBER expressions FINAL)
    Q_PROPERTY(QStringList unsupported MEMBER unsupported FINAL)
    Q_PROPERTY(QStringList hints MEMBER hints FINAL)
    Q_PROPERTY(QList<drift::VectorSvgElementView> elements MEMBER elements FINAL)
public:
    bool ok = false;
    QString error;
    QString kind;
    QString version;
    QString title;
    double fps = 0.0;
    double durationSec = 0.0;
    int width = 0;
    int height = 0;
    QList<VectorLayerView> layers;
    QList<VectorSlotView> slotInfos;
    QList<VectorNamedPropertyView> namedProperties;
    QStringList fonts;
    QList<VectorMarkerView> markers;
    QStringList expressions;
    QStringList unsupported;
    QStringList hints;
    QList<VectorSvgElementView> elements;
    bool operator==(const VectorInspectView &) const = default;
};

// What adding a vector clip or swapping its document did: the document's report (`report.ok` false
// and `report.error` say why the call failed), the clip, and the slot overrides that were refused.
struct VectorClipResult
{
    Q_GADGET
    Q_PROPERTY(drift::VectorInspectView report MEMBER report FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(QStringList slotErrors MEMBER slotErrors FINAL)
public:
    VectorInspectView report;
    QString id;
    int track = -1;
    int index = -1;
    QStringList slotErrors;
    bool operator==(const VectorClipResult &) const = default;
};

struct Model3dAnimationView
{
    Q_GADGET
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(double durationSec MEMBER durationSec FINAL)
public:
    QString name;
    double durationSec = 0.0;
    bool operator==(const Model3dAnimationView &) const = default;
};

// One of the model clip's lights (drift::ModelLight); `color` is #rrggbb. Over MCP the lights are
// flat keys, light<n>_<field>.
struct ModelLightView
{
    Q_GADGET
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double z MEMBER z FINAL)
    Q_PROPERTY(double intensity MEMBER intensity FINAL)
    Q_PROPERTY(double radius MEMBER radius FINAL)
    Q_PROPERTY(double cone MEMBER cone FINAL)
    Q_PROPERTY(double aimX MEMBER aimX FINAL)
    Q_PROPERTY(double aimY MEMBER aimY FINAL)
public:
    bool enabled = false;
    QString color;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double intensity = 0.0;
    double radius = 0.0;
    double cone = 0.0;
    double aimX = 0.0;
    double aimY = 0.0;
    bool operator==(const ModelLightView &) const = default;
};

// A model clip's source: the file, its animations and the clip's playback, light and scale
// settings. `warning` is empty unless the file loaded with a problem.
struct Model3dSourceView
{
    Q_GADGET
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QList<drift::Model3dAnimationView> animations MEMBER animations FINAL)
    Q_PROPERTY(int animation MEMBER animation FINAL)
    Q_PROPERTY(QString loop MEMBER loop FINAL)
    Q_PROPERTY(double offset MEMBER offset FINAL)
    Q_PROPERTY(bool isSplat MEMBER isSplat FINAL)
    Q_PROPERTY(double ambient MEMBER ambient FINAL)
    Q_PROPERTY(double modelScale MEMBER modelScale FINAL)
    Q_PROPERTY(double modelScaleZ MEMBER modelScaleZ FINAL)
    Q_PROPERTY(QList<drift::ModelLightView> lights MEMBER lights FINAL)
    Q_PROPERTY(QList<drift::KeyframeTrackEntry> keyframes MEMBER keyframes FINAL)
    Q_PROPERTY(QString warning MEMBER warning FINAL)
public:
    QString path;
    QList<Model3dAnimationView> animations;
    int animation = 0;
    QString loop;
    double offset = 0.0;
    bool isSplat = false;
    double ambient = 0.0;
    double modelScale = 1.0;
    double modelScaleZ = 1.0;
    QList<ModelLightView> lights;
    QList<KeyframeTrackEntry> keyframes;
    QString warning;
    bool operator==(const Model3dSourceView &) const = default;
};

// What a model file holds. A splat has `splat` true, its splat count and, for a level of detail
// set, the lod fields (lodLevel -1 otherwise); a .glb has the mesh counts and maybe a `warning`.
struct Model3dInspectView
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(bool splat MEMBER splat FINAL)
    Q_PROPERTY(QList<drift::Model3dAnimationView> animations MEMBER animations FINAL)
    Q_PROPERTY(int splatCount MEMBER splatCount FINAL)
    Q_PROPERTY(int lodLevel MEMBER lodLevel FINAL)
    Q_PROPERTY(int lodLevels MEMBER lodLevels FINAL)
    Q_PROPERTY(qint64 totalSplatCount MEMBER totalSplatCount FINAL)
    Q_PROPERTY(int vertexCount MEMBER vertexCount FINAL)
    Q_PROPERTY(int primitiveCount MEMBER primitiveCount FINAL)
    Q_PROPERTY(int materialCount MEMBER materialCount FINAL)
    Q_PROPERTY(int textureCount MEMBER textureCount FINAL)
    Q_PROPERTY(QString warning MEMBER warning FINAL)
public:
    bool ok = false;
    QString error;
    QString path;
    bool splat = false;
    QList<Model3dAnimationView> animations;
    int splatCount = 0;
    int lodLevel = -1;
    int lodLevels = 0;
    qint64 totalSplatCount = 0;
    int vertexCount = 0;
    int primitiveCount = 0;
    int materialCount = 0;
    int textureCount = 0;
    QString warning;
    bool operator==(const Model3dInspectView &) const = default;
};

// A model clip's file report with the clip's source settings, and for an add or a replace the clip
// and the options that were not understood. `report.ok` false and `report.error` say why the call
// failed.
struct Model3dClipResult
{
    Q_GADGET
    Q_PROPERTY(drift::Model3dInspectView report MEMBER report FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(drift::Model3dSourceView model3d MEMBER model3d FINAL)
    Q_PROPERTY(QStringList unknownOptions MEMBER unknownOptions FINAL)
public:
    Model3dInspectView report;
    QString id;
    int track = -1;
    int index = -1;
    Model3dSourceView model3d;
    QStringList unknownOptions;
    bool operator==(const Model3dClipResult &) const = default;
};

// A PDF clip's source: the pages it shows, how, and the keyframeable scroll and zoom.
struct PdfSourceView
{
    Q_GADGET
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(int pageCount MEMBER pageCount FINAL)
    Q_PROPERTY(int firstPage MEMBER firstPage FINAL)
    Q_PROPERTY(int lastPage MEMBER lastPage FINAL)
    Q_PROPERTY(QString layout MEMBER layout FINAL)
    Q_PROPERTY(int gridColumns MEMBER gridColumns FINAL)
    Q_PROPERTY(double gap MEMBER gap FINAL)
    Q_PROPERTY(bool addonAvailable MEMBER addonAvailable FINAL)
    Q_PROPERTY(double scrollX MEMBER scrollX FINAL)
    Q_PROPERTY(double scrollY MEMBER scrollY FINAL)
    Q_PROPERTY(double zoom MEMBER zoom FINAL)
    Q_PROPERTY(QList<drift::KeyframeTrackEntry> keyframes MEMBER keyframes FINAL)
public:
    QString path;
    int pageCount = 0;
    int firstPage = 1;
    int lastPage = 0;
    QString layout;
    int gridColumns = 1;
    double gap = 0.0;
    bool addonAvailable = false;
    double scrollX = 0.0;
    double scrollY = 0.0;
    double zoom = 1.0;
    QList<KeyframeTrackEntry> keyframes;
    bool operator==(const PdfSourceView &) const = default;
};

struct PdfClipInspectView
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString addonId MEMBER addonId FINAL)
    Q_PROPERTY(drift::PdfSourceView pdf MEMBER pdf FINAL)
public:
    bool ok = false;
    QString error;
    QString addonId;
    PdfSourceView pdf;
    bool operator==(const PdfClipInspectView &) const = default;
};

} // namespace drift
