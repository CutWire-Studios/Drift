#include "engine/render3d/text/TextSolidDraw.h"

#include "engine/render3d/models/ModelAnimation.h"
#include "engine/render3d/models/ModelAsset.h"
#include "engine/render3d/text/TextMesh.h"

#include <QCoreApplication>
#include <QMatrix4x4>

#include <array>
#include <vector>

namespace drift::text {

namespace {

// The poses in flight between the compositor worker that fills one and the GL thread that uploads
// it. A pose nobody else holds is refilled instead of allocated.
constexpr size_t kPoseRing = 4;

std::shared_ptr<ModelPose> idlePose(int rows)
{
    thread_local std::array<std::shared_ptr<ModelPose>, kPoseRing> ring;
    thread_local size_t next = 0;
    for (std::shared_ptr<ModelPose> &slot : ring) {
        if (slot && slot.use_count() == 1) {
            slot->palette.resize(rows);
            return slot;
        }
    }
    std::shared_ptr<ModelPose> &slot = ring[next++ % kPoseRing];
    slot = std::make_shared<ModelPose>();
    slot->palette.resize(rows);
    return slot;
}

BevelProfile profileFor(const TextSolid &solid)
{
    return solid.bevelProfile == TextBevelProfile::Round && solid.bevelSegments > 0 ? BevelProfile::Round
                                                                                    : BevelProfile::Chamfer;
}

} // namespace

std::shared_ptr<const model3d::ModelDrawRequest> makeSolidTextRequest(const skia::TextPaintRequest &paint,
                                                                      const QRectF &rect, double rotation,
                                                                      double blockScale, const ClipPose3d &pose,
                                                                      const QSizeF &canvas, QString *reason)
{
    const FragmentSet &set = *paint.set;
    const TextSolid &solid = paint.style.solid3d;
    const auto refuse = [&](const QString &why) -> std::shared_ptr<const model3d::ModelDrawRequest> {
        *reason = why;
        return nullptr;
    };
    bool outlines = false;
    for (const StyledWord &word : set.frags)
        outlines = outlines || !word.colour;
    if (!outlines)
        return refuse(QCoreApplication::translate("TextSolid", "Emoji have no outline to extrude."));

    const double em = paint.style.pixelSize * paint.renderScale;
    const QColor front = paint.style.primaryColor();
    TextSolidParams params;
    params.depth = solid.depth * em;
    params.bevelSize = solid.bevelSize * em;
    params.bevelSegments = solid.bevelSegments;
    params.bevelProfile = profileFor(solid);
    params.front = front;
    params.side = solid.sideFor(front);
    params.bevel = solid.bevelFor(front);
    params.metallic = solid.metallic;
    params.roughness = solid.roughness;
    const std::shared_ptr<const TextMeshResult> mesh = buildTextMesh(set, params, reason);
    if (!mesh)
        return nullptr;
    const ModelRig &rig = *mesh->asset->rig;

    const int count = int(set.frags.size());
    thread_local std::vector<QMatrix4x4> rows;
    rows.resize(size_t(count));
    skia::textPieceRows(paint, rows.data());

    QMatrix4x4 norm;
    norm.scale(rig.restInvScale);
    norm.translate(-rig.restCentre);
    std::shared_ptr<ModelPose> pieces = idlePose(rig.paletteSize);
    for (int i = 0; i < count && i < rig.paletteSize; ++i)
        pieces->palette[i] = norm * rows[size_t(i)];

    auto out = std::make_shared<model3d::ModelDrawRequest>();
    out->placement = model3d::ModelPlacement::TextBlock;
    out->assetKey = mesh->gpuKey;
    out->asset = mesh->asset;
    out->pose = std::move(pieces);
    out->blockScale = blockScale;
    out->rect = rect;
    out->rotation = rotation;
    out->pose3d = pose;
    out->canvas = canvas;
    out->params.ambient = solid.ambient;
    for (ModelLight &light : out->params.lights)
        light.enabled = false;
    out->params.lights[0] = modelKeyLight(solid.lightYaw, solid.lightPitch, solid.lightIntensity,
                                          rect.width() / std::max(1.0, rect.height()));
    return out;
}

} // namespace drift::text
