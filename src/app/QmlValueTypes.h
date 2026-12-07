#pragma once

#include <QtQml/qqmlregistration.h>

#include "app/qmldata/KeyValueEntry.h"
#include "ui/preview/PreviewBox.h"

// QML value-type names for the view and entry gadgets of the app and ui layers (core gadgets are in
// src/ui/qmltypes/CoreValueTypes.h). The gadget lives next to its producer; this header only names
// it for QML, through a QML_FOREIGN wrapper since driftapp is a static library. Add
// QML_STRUCTURED_VALUE when QML constructs the value (a setter argument, a preview fixture).

struct KeyValueEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyValueEntry)
    QML_VALUE_TYPE(keyValueEntry)
    QML_STRUCTURED_VALUE
};

struct PreviewParentRefQml
{
    Q_GADGET
    QML_FOREIGN(drift::PreviewParentRef)
    QML_VALUE_TYPE(previewParentRef)
};

struct PreviewBoxQml
{
    Q_GADGET
    QML_FOREIGN(drift::PreviewBox)
    QML_VALUE_TYPE(previewBox)
    QML_STRUCTURED_VALUE
};

struct PreviewSelectionPositionsQml
{
    Q_GADGET
    QML_FOREIGN(drift::PreviewSelectionPositions)
    QML_VALUE_TYPE(previewSelectionPositions)
    QML_STRUCTURED_VALUE
};

struct PreviewViewAxisQml
{
    Q_GADGET
    QML_FOREIGN(drift::PreviewViewAxis)
    QML_VALUE_TYPE(previewViewAxis)
};

struct SceneCameraEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::SceneCameraEntry)
    QML_VALUE_TYPE(sceneCameraEntry)
};

struct GizmoStrokeQml
{
    Q_GADGET
    QML_FOREIGN(drift::GizmoStroke)
    QML_VALUE_TYPE(gizmoStroke)
};

struct GizmoHandleViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::GizmoHandleView)
    QML_VALUE_TYPE(gizmoHandleView)
};

struct GizmoGeometryViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::GizmoGeometryView)
    QML_VALUE_TYPE(gizmoGeometryView)
};

struct GizmoDragOptionsQml
{
    Q_GADGET
    QML_FOREIGN(drift::GizmoDragOptions)
    QML_VALUE_TYPE(gizmoDragOptions)
    QML_STRUCTURED_VALUE
};

struct GizmoLockGuideQml
{
    Q_GADGET
    QML_FOREIGN(drift::GizmoLockGuide)
    QML_VALUE_TYPE(gizmoLockGuide)
};

struct PreviewSnapOptionsQml
{
    Q_GADGET
    QML_FOREIGN(drift::PreviewSnapOptions)
    QML_VALUE_TYPE(previewSnapOptions)
    QML_STRUCTURED_VALUE
};

struct PreviewSnapMoveQml
{
    Q_GADGET
    QML_FOREIGN(drift::PreviewSnapMove)
    QML_VALUE_TYPE(previewSnapMove)
};

struct PreviewSnapResizeQml
{
    Q_GADGET
    QML_FOREIGN(drift::PreviewSnapResize)
    QML_VALUE_TYPE(previewSnapResize)
};

struct PreviewDropPlanQml
{
    Q_GADGET
    QML_FOREIGN(drift::PreviewDropPlan)
    QML_VALUE_TYPE(previewDropPlan)
    QML_STRUCTURED_VALUE
};

struct DepthLight3dViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::DepthLight3dView)
    QML_VALUE_TYPE(depthLight3dView)
};

struct DepthLight3dMoveQml
{
    Q_GADGET
    QML_FOREIGN(drift::DepthLight3dMove)
    QML_VALUE_TYPE(depthLight3dMove)
};

struct DepthLight3dAimQml
{
    Q_GADGET
    QML_FOREIGN(drift::DepthLight3dAim)
    QML_VALUE_TYPE(depthLight3dAim)
};

struct DepthEffectHandleQml
{
    Q_GADGET
    QML_FOREIGN(drift::DepthEffectHandle)
    QML_VALUE_TYPE(depthEffectHandle)
};

struct DepthEditorStateQml
{
    Q_GADGET
    QML_FOREIGN(drift::DepthEditorState)
    QML_VALUE_TYPE(depthEditorState)
};

struct MaskLayerViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::MaskLayerView)
    QML_VALUE_TYPE(maskLayerView)
};

struct MaskEditorStateQml
{
    Q_GADGET
    QML_FOREIGN(drift::MaskEditorState)
    QML_VALUE_TYPE(maskEditorState)
};
