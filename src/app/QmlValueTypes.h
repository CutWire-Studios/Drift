#pragma once

#include <QtQml/qqmlregistration.h>

#include "app/qmldata/KeyValueEntry.h"
#include "ui/preview/PreviewBox.h"
#include "app/editor/sessions/MaskEditSession.h"
#include "app/editor/sessions/MaskingController.h"
#include "app/editor/sessions/PathEditSession.h"
#include "ui/preview/TrackerOverlayItem.h"
#include "app/editor/TimelineClipsModel.h"
#include "ui/timeline/TimelineTrackItem.h"
#include "ui/timeline/TimelineViewState.h"
#include "app/bin/SourceLabController.h"
#include "app/bin/MediaRepairViews.h"
#include "app/editor/sessions/EqCurveModel.h"
#include "app/editor/sessions/KeyframePointView.h"
#include "app/qmldata/KeyframePropDef.h"
#include "app/editor/sessions/KeyframeViews.h"
#include "ui/manip/CurveGraphModel.h"
#include "ui/manip/ManipQml.h"
#include "app/editor/sessions/CurveEditorController.h"
#include "app/qmldata/EasingViews.h"
#include "app/editor/GuideViews.h"
#include "app/editor/EffectCatalogViews.h"
#include "app/editor/EffectViews.h"
#include "app/editor/TimelineViews.h"
#include "app/editor/TextCatalogViews.h"
#include "app/editor/TextStyleViews.h"
#include "app/editor/CatalogViews.h"
#include "app/editor/GraphicClipViews.h"
#include "app/editor/ClipViews.h"
#include "app/editor/MaskView.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/keymap/Keymap.h"
#include "app/editor/ProjectFolderController.h"
#include "app/editor/InterchangeController.h"
#include "app/editor/AppController.h"
#include "app/editor/PreferencesController.h"
#include "app/editor/StorageValues.h"
#include "app/bin/AssetView.h"
#include "app/bin/ImageSequenceView.h"
#include "app/bin/MediaBinHealth.h"
#include "app/editor/AssetDropViews.h"
#include "app/platform/LaunchIntent.h"
#include "app/editor/WaveformChannelPeaks.h"
#include "app/online/downloads/DownloadCenter.h"
#include "app/online/addons/AddonManager.h"
#include "app/online/marketplace/MarketItem.h"
#include "app/online/marketplace/MarketplaceManifest.h"
#include "app/online/marketplace/StockInstaller.h"
#include "app/online/updates/UpdateChecker.h"
#include "app/procedural/ProceduralEditorController.h"
#include "app/forge/ForgeViews.h"
#include "app/scenegraph/SceneViews.h"
#include "ui/nodes/EdgeListModel.h"
#include "ui/nodes/NodeGraphController.h"
#include "ui/nodes/NodeListModel.h"
#include "app/jobs/audio/DuckValues.h"
#include "app/jobs/render/BakeValues.h"
#include "app/jobs/audio/TtsController.h"
#include "app/jobs/vision/DepthController.h"
#include "app/jobs/vision/RestoreController.h"
#include "engine/capture/CaptureDevices.h"
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
#include "app/farm/FarmCoordinator.h"
#include "app/farm/RenderQueue.h"
#endif
#include "app/jobs/vision/SegmentationController.h"
#include "app/jobs/vision/SceneValues.h"
#include "app/jobs/vision/TrackingValues.h"
#include "app/editor/LoudnessOutcome.h"
#include "app/mcp/AgentImageLog.h"
#include "app/mcp/ToolLogEntry.h"
#include "app/mcp/AudioResultViews.h"
#include "playback/PlaybackEngine.h"
#include "playback/stats/PlaybackDiagnostics.h"
#include "app/color/ColorController.h"
#include "app/editor/CameraState.h"
#include "app/editor/LightViews.h"
#include "ui/theme/ThemeManager.h"
#include "ui/color/CurvePlot.h"
#include "app/editor/ExportGadgets.h"
#include "app/editor/AudioDeviceGadgets.h"
#include "app/platform/Gamepad.h"
#include "app/surfaces/SurfaceGadgets.h"
#include "app/editor/sessions/SubtitleController.h"
#include "app/editor/sessions/CaptionStyleController.h"

// QML value-type names for the view and entry gadgets of the app and ui layers (core gadgets are in
// src/ui/qmltypes/CoreValueTypes.h). The gadget lives next to its producer; this header only names
// it for QML, through a QML_FOREIGN wrapper since driftapp is a static library. Add
// QML_STRUCTURED_VALUE when QML constructs the value (a setter argument, a preview fixture),
// unless the gadget has a QVariant member: Qt 6.11 cannot assign a JS value to one, so such a
// gadget takes a Q_INVOKABLE QVariantMap constructor and QML_CONSTRUCTIBLE_VALUE instead.

struct KeyValueEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyValueEntry)
    QML_VALUE_TYPE(keyValueEntry)
    QML_CONSTRUCTIBLE_VALUE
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

struct SceneLightMarkerQml
{
    Q_GADGET
    QML_FOREIGN(drift::SceneLightMarker)
    QML_VALUE_TYPE(sceneLightMarker)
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

struct CameraFocusPlaneQml
{
    Q_GADGET
    QML_FOREIGN(drift::CameraFocusPlane)
    QML_VALUE_TYPE(cameraFocusPlane)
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

struct BrushPresetViewQml
{
    Q_GADGET
    QML_FOREIGN(BrushPresetView)
    QML_VALUE_TYPE(brushPresetView)
};

struct ClipRefViewQml
{
    Q_GADGET
    QML_FOREIGN(ClipRefView)
    QML_VALUE_TYPE(clipRefView)
    QML_STRUCTURED_VALUE
};

struct MaskTargetViewQml
{
    Q_GADGET
    QML_FOREIGN(MaskTargetView)
    QML_VALUE_TYPE(maskTargetView)
    QML_STRUCTURED_VALUE
};

struct MaskStackRowViewQml
{
    Q_GADGET
    QML_FOREIGN(MaskStackRowView)
    QML_VALUE_TYPE(maskStackRowView)
};

struct ReframeViewQml
{
    Q_GADGET
    QML_FOREIGN(ReframeView)
    QML_VALUE_TYPE(reframeView)
};

struct PathHoverViewQml
{
    Q_GADGET
    QML_FOREIGN(PathHoverView)
    QML_VALUE_TYPE(pathHoverView)
    QML_STRUCTURED_VALUE
};

struct PathVertexViewQml
{
    Q_GADGET
    QML_FOREIGN(PathVertexView)
    QML_VALUE_TYPE(pathVertexView)
};

struct PathHandleViewQml
{
    Q_GADGET
    QML_FOREIGN(PathHandleView)
    QML_VALUE_TYPE(pathHandleView)
};

struct TrackerHitViewQml
{
    Q_GADGET
    QML_FOREIGN(TrackerHitView)
    QML_VALUE_TYPE(trackerHitView)
};

struct TrackerPointViewQml
{
    Q_GADGET
    QML_FOREIGN(TrackerPointView)
    QML_VALUE_TYPE(trackerPointView)
};

struct TimelineGapQml
{
    Q_GADGET
    QML_FOREIGN(TimelineGap)
    QML_VALUE_TYPE(timelineGap)
};

struct TimelineTransitionRegionQml
{
    Q_GADGET
    QML_FOREIGN(TransitionRegion)
    QML_VALUE_TYPE(timelineTransitionRegion)
};

struct TimelineClipInfoQml
{
    Q_GADGET
    QML_FOREIGN(TimelineClipInfo)
    QML_VALUE_TYPE(timelineClipInfo)
};

struct TimelineViewStyleQml
{
    Q_GADGET
    QML_FOREIGN(TimelineViewStyle)
    QML_VALUE_TYPE(timelineViewStyle)
    QML_STRUCTURED_VALUE
};

struct EffectBadgeQml
{
    Q_GADGET
    QML_FOREIGN(EffectBadge)
    QML_VALUE_TYPE(effectBadge)
};

struct MediaRepairReportQml
{
    Q_GADGET
    QML_FOREIGN(MediaRepairReport)
    QML_VALUE_TYPE(mediaRepairReport)
};

struct MediaRepairSpanQml
{
    Q_GADGET
    QML_FOREIGN(MediaRepairSpan)
    QML_VALUE_TYPE(mediaRepairSpan)
};

struct SourceLabRecipeQml
{
    Q_GADGET
    QML_FOREIGN(SourceLabRecipe)
    QML_VALUE_TYPE(sourceLabRecipe)
};

struct SourceLabPlanQml
{
    Q_GADGET
    QML_FOREIGN(SourceLabPlan)
    QML_VALUE_TYPE(sourceLabPlan)
    QML_STRUCTURED_VALUE
};

struct SourceLabExportOptionsQml
{
    Q_GADGET
    QML_FOREIGN(SourceLabExportOptions)
    QML_VALUE_TYPE(sourceLabExportOptions)
    QML_STRUCTURED_VALUE
};

struct SourceLabAutoSplitOptionsQml
{
    Q_GADGET
    QML_FOREIGN(SourceLabAutoSplitOptions)
    QML_VALUE_TYPE(sourceLabAutoSplitOptions)
};

struct EqDotQml
{
    Q_GADGET
    QML_FOREIGN(drift::EqDot)
    QML_VALUE_TYPE(eqDot)
};

struct EqRegionQml
{
    Q_GADGET
    QML_FOREIGN(drift::EqRegion)
    QML_VALUE_TYPE(eqRegion)
};

struct KeyframePointViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframePointView)
    QML_VALUE_TYPE(keyframePointView)
    QML_STRUCTURED_VALUE
};

struct KeyframeTrackViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeTrackView)
    QML_VALUE_TYPE(keyframeTrackView)
};

struct KeyframePropDefQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframePropDef)
    QML_VALUE_TYPE(keyframePropDef)
    QML_STRUCTURED_VALUE
};

struct KeyframeCollapseQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeCollapse)
    QML_VALUE_TYPE(keyframeCollapse)
};

struct KeyframeLaneColorQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeLaneColor)
    QML_VALUE_TYPE(keyframeLaneColor)
    QML_STRUCTURED_VALUE
};

struct KeyframeRefQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeRef)
    QML_VALUE_TYPE(keyframeRef)
    QML_STRUCTURED_VALUE
};

struct KeyframeScaleQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeScale)
    QML_VALUE_TYPE(keyframeScale)
    QML_STRUCTURED_VALUE
};

struct KeyframeSpanQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeSpan)
    QML_VALUE_TYPE(keyframeSpan)
};

struct KeyframeRangeQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeRange)
    QML_VALUE_TYPE(keyframeRange)
};

struct KeyframeLaneDotQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeLaneDot)
    QML_VALUE_TYPE(keyframeLaneDot)
};

struct KeyframeHitInfoQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeHitInfo)
    QML_VALUE_TYPE(keyframeHitInfo)
};

struct KeyframePropEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframePropEntry)
    QML_VALUE_TYPE(keyframePropEntry)
};

struct KeyframeRowQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeRow)
    QML_VALUE_TYPE(keyframeRow)
};

struct KeyframeCurveSeriesQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeCurveSeries)
    QML_VALUE_TYPE(keyframeCurveSeries)
    QML_STRUCTURED_VALUE
};

struct KeyframeGridTickQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeGridTick)
    QML_VALUE_TYPE(keyframeGridTick)
};

struct KeyframeLabelRangeQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeLabelRange)
    QML_VALUE_TYPE(keyframeLabelRange)
};

struct CurveGraphPointQml
{
    Q_GADGET
    QML_FOREIGN(drift::manip::CurveGraphPoint)
    QML_VALUE_TYPE(curveGraphPoint)
    QML_STRUCTURED_VALUE
};

struct CurveGraphKnobQml
{
    Q_GADGET
    QML_FOREIGN(drift::manip::CurveGraphKnob)
    QML_VALUE_TYPE(curveGraphKnob)
};

struct CurveGraphArmQml
{
    Q_GADGET
    QML_FOREIGN(drift::manip::CurveGraphArm)
    QML_VALUE_TYPE(curveGraphArm)
};

struct CurveGraphGridLineQml
{
    Q_GADGET
    QML_FOREIGN(drift::manip::CurveGraphGridLine)
    QML_VALUE_TYPE(curveGraphGridLine)
};

struct SnapValueResultQml
{
    Q_GADGET
    QML_FOREIGN(drift::manip::SnapValueResult)
    QML_VALUE_TYPE(snapValueResult)
};

struct FadeCurvePointQml
{
    Q_GADGET
    QML_FOREIGN(FadeCurvePoint)
    QML_VALUE_TYPE(fadeCurvePoint)
    QML_STRUCTURED_VALUE
};

struct EasingSpecViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::EasingSpecView)
    QML_VALUE_TYPE(easingSpecView)
    QML_STRUCTURED_VALUE
};

struct EasingPresetViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::EasingPresetView)
    QML_VALUE_TYPE(easingPresetView)
};

struct CurveStyleViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::CurveStyleView)
    QML_VALUE_TYPE(curveStyleView)
};

struct KeyframeSegmentEasingQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeSegmentEasing)
    QML_VALUE_TYPE(keyframeSegmentEasing)
};

struct GuideSetViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::GuideSetView)
    QML_VALUE_TYPE(guideSetView)
    QML_STRUCTURED_VALUE
};

struct EffectCatalogParamQml
{
    Q_GADGET
    QML_FOREIGN(EffectCatalogParam)
    QML_VALUE_TYPE(effectCatalogParam)
};

struct EffectCatalogItemQml
{
    Q_GADGET
    QML_FOREIGN(EffectCatalogItem)
    QML_VALUE_TYPE(effectCatalogItem)
};

struct AudioEffectItemQml
{
    Q_GADGET
    QML_FOREIGN(AudioEffectItem)
    QML_VALUE_TYPE(audioEffectItem)
};

struct CatalogCategoryQml
{
    Q_GADGET
    QML_FOREIGN(CatalogCategory)
    QML_VALUE_TYPE(catalogCategory)
};

struct EffectTemplateLayerItemQml
{
    Q_GADGET
    QML_FOREIGN(EffectTemplateLayerItem)
    QML_VALUE_TYPE(effectTemplateLayerItem)
};

struct EffectTemplateItemQml
{
    Q_GADGET
    QML_FOREIGN(EffectTemplateItem)
    QML_VALUE_TYPE(effectTemplateItem)
};

struct FacePropItemQml
{
    Q_GADGET
    QML_FOREIGN(FacePropItem)
    QML_VALUE_TYPE(facePropItem)
};

struct UserEffectPresetQml
{
    Q_GADGET
    QML_FOREIGN(UserEffectPreset)
    QML_VALUE_TYPE(userEffectPreset)
    QML_STRUCTURED_VALUE
};

struct TextParamSpecViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextParamSpecView)
    QML_VALUE_TYPE(textParamSpecView)
};

struct TextLookViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextLookView)
    QML_VALUE_TYPE(textLookView)
};

struct TextEffectViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextEffectView)
    QML_VALUE_TYPE(textEffectView)
};

struct TextGradientStopViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextGradientStopView)
    QML_VALUE_TYPE(textGradientStopView)
    QML_STRUCTURED_VALUE
};

struct TextGradientPresetViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextGradientPresetView)
    QML_VALUE_TYPE(textGradientPresetView)
};

struct TitleTemplateFieldViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TitleTemplateFieldView)
    QML_VALUE_TYPE(titleTemplateFieldView)
};

struct TitleTemplateViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TitleTemplateView)
    QML_VALUE_TYPE(titleTemplateView)
};

struct ClipAnimationKindViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::ClipAnimationKindView)
    QML_VALUE_TYPE(clipAnimationKindView)
};

struct FontCategoryViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::FontCategoryView)
    QML_VALUE_TYPE(fontCategoryView)
};

struct FontFamilyViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::FontFamilyView)
    QML_VALUE_TYPE(fontFamilyView)
};

struct SubtitleCueViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::SubtitleCueView)
    QML_VALUE_TYPE(subtitleCueView)
    QML_STRUCTURED_VALUE
};

struct InlineWordViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::InlineWordView)
    QML_VALUE_TYPE(inlineWordView)
};

struct KeyframeTrackEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyframeTrackEntry)
    QML_VALUE_TYPE(keyframeTrackEntry)
};

struct TextAnimationPresetViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextAnimationPresetView)
    QML_VALUE_TYPE(textAnimationPresetView)
};

struct TextAnimationCategoryViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextAnimationCategoryView)
    QML_VALUE_TYPE(textAnimationCategoryView)
};

struct TextAnimationImportViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextAnimationImportView)
    QML_VALUE_TYPE(textAnimationImportView)
};

struct TextScriptPresetViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextScriptPresetView)
    QML_VALUE_TYPE(textScriptPresetView)
};

struct TextScriptStatusViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextScriptStatusView)
    QML_VALUE_TYPE(textScriptStatusView)
    QML_STRUCTURED_VALUE
};

struct WhisperLanguageViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::WhisperLanguageView)
    QML_VALUE_TYPE(whisperLanguageView)
};

struct TextEffectParamEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextEffectParamEntry)
    QML_VALUE_TYPE(textEffectParamEntry)
};

struct TextGradientViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextGradientView)
    QML_VALUE_TYPE(textGradientView)
    QML_STRUCTURED_VALUE
};

struct TextTextureViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextTextureView)
    QML_VALUE_TYPE(textTextureView)
    QML_STRUCTURED_VALUE
};

struct TextShaderEffectViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextShaderEffectView)
    QML_VALUE_TYPE(textShaderEffectView)
};

struct TextPaintViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextPaintView)
    QML_VALUE_TYPE(textPaintView)
    QML_STRUCTURED_VALUE
};

struct ShadingLayerViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::ShadingLayerView)
    QML_VALUE_TYPE(shadingLayerView)
    QML_STRUCTURED_VALUE
};

struct FontVariableWeightQml
{
    Q_GADGET
    QML_FOREIGN(drift::FontVariableWeight)
    QML_VALUE_TYPE(fontVariableWeight)
};

struct TextRoleUnderlineViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextRoleUnderlineView)
    QML_VALUE_TYPE(textRoleUnderlineView)
};

struct TextRoleStyleViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextRoleStyleView)
    QML_VALUE_TYPE(textRoleStyleView)
};

struct TextHighlightViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextHighlightView)
    QML_VALUE_TYPE(textHighlightView)
};

struct WordAccentViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::WordAccentView)
    QML_VALUE_TYPE(wordAccentView)
};

struct TextAnimationSlotViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextAnimationSlotView)
    QML_VALUE_TYPE(textAnimationSlotView)
};

struct TextCaretViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextCaretView)
    QML_VALUE_TYPE(textCaretView)
};

struct TextAnimationSetViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextAnimationSetView)
    QML_VALUE_TYPE(textAnimationSetView)
};

struct LegacyTextAnimationViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::LegacyTextAnimationView)
    QML_VALUE_TYPE(legacyTextAnimationView)
};

struct TextStyleViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextStyleView)
    QML_VALUE_TYPE(textStyleView)
};

struct TextPresetViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextPresetView)
    QML_VALUE_TYPE(textPresetView)
};

struct StickerViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::StickerView)
    QML_VALUE_TYPE(stickerView)
};

struct StickerCategoryViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::StickerCategoryView)
    QML_VALUE_TYPE(stickerCategoryView)
};

struct StickerPackViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::StickerPackView)
    QML_VALUE_TYPE(stickerPackView)
};

struct StickerPackImportViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::StickerPackImportView)
    QML_VALUE_TYPE(stickerPackImportView)
};

struct EmojiViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::EmojiView)
    QML_VALUE_TYPE(emojiView)
};

struct ShapeViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::ShapeView)
    QML_VALUE_TYPE(shapeView)
};

struct ShapeCategoryViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::ShapeCategoryView)
    QML_VALUE_TYPE(shapeCategoryView)
};

struct GeneratorViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::GeneratorView)
    QML_VALUE_TYPE(generatorView)
};

struct GeneratorCategoryViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::GeneratorCategoryView)
    QML_VALUE_TYPE(generatorCategoryView)
};

struct ProceduralPackageViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::ProceduralPackageView)
    QML_VALUE_TYPE(proceduralPackageView)
};

struct PdfInspectViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::PdfInspectView)
    QML_VALUE_TYPE(pdfInspectView)
};

struct ProceduralDiagnosticsViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::ProceduralDiagnosticsView)
    QML_VALUE_TYPE(proceduralDiagnosticsView)
};

struct ProceduralClipOptionsQml
{
    Q_GADGET
    QML_FOREIGN(drift::ProceduralClipOptions)
    QML_VALUE_TYPE(proceduralClipOptions)
    QML_STRUCTURED_VALUE
};

struct GeneratorClipOptionsQml
{
    Q_GADGET
    QML_FOREIGN(drift::GeneratorClipOptions)
    QML_VALUE_TYPE(generatorClipOptions)
    QML_STRUCTURED_VALUE
};

struct ProceduralClipResultQml
{
    Q_GADGET
    QML_FOREIGN(drift::ProceduralClipResult)
    QML_VALUE_TYPE(proceduralClipResult)
};

struct GeneratorClipResultQml
{
    Q_GADGET
    QML_FOREIGN(drift::GeneratorClipResult)
    QML_VALUE_TYPE(generatorClipResult)
};

struct MaskViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::MaskView)
    QML_VALUE_TYPE(maskView)
    QML_STRUCTURED_VALUE
};

struct MaskVertexViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::MaskVertexView)
    QML_VALUE_TYPE(maskVertexView)
};

struct MaskKeyframeTrackEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::MaskKeyframeTrackEntry)
    QML_VALUE_TYPE(maskKeyframeTrackEntry)
};

struct MaskCatalogEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::MaskCatalogEntry)
    QML_VALUE_TYPE(maskCatalogEntry)
};

struct ProjectBackgroundQml
{
    Q_GADGET
    QML_FOREIGN(drift::ProjectBackground)
    QML_VALUE_TYPE(projectBackground)
    QML_STRUCTURED_VALUE
};

struct ProjectMetadataQml
{
    Q_GADGET
    QML_FOREIGN(drift::ProjectMetadata)
    QML_VALUE_TYPE(projectMetadata)
};

struct RecoveryInfoQml
{
    Q_GADGET
    QML_FOREIGN(drift::RecoveryInfo)
    QML_VALUE_TYPE(recoveryInfo)
};

struct BackupInfoQml
{
    Q_GADGET
    QML_FOREIGN(drift::BackupInfo)
    QML_VALUE_TYPE(backupInfo)
};

struct ProjectLoadReportQml
{
    Q_GADGET
    QML_FOREIGN(drift::ProjectLoadReport)
    QML_VALUE_TYPE(projectLoadReport)
};

struct RecentProjectQml
{
    Q_GADGET
    QML_FOREIGN(drift::RecentProject)
    QML_VALUE_TYPE(recentProject)
};

struct KeymapPresetQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeymapPreset)
    QML_VALUE_TYPE(keymapPreset)
};

struct KeymapCategoryQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeymapCategory)
    QML_VALUE_TYPE(keymapCategory)
};

struct KeymapActionQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeymapAction)
    QML_VALUE_TYPE(keymapAction)
};

struct InterchangeFormatInfoQml
{
    Q_GADGET
    QML_FOREIGN(drift::InterchangeFormatInfo)
    QML_VALUE_TYPE(interchangeFormatInfo)
};

struct InterchangeIssueInfoQml
{
    Q_GADGET
    QML_FOREIGN(drift::InterchangeIssueInfo)
    QML_VALUE_TYPE(interchangeIssueInfo)
};

struct InterchangeAnalysisQml
{
    Q_GADGET
    QML_FOREIGN(drift::InterchangeAnalysis)
    QML_VALUE_TYPE(interchangeAnalysis)
};

struct FolderProblemQml
{
    Q_GADGET
    QML_FOREIGN(drift::FolderProblem)
    QML_VALUE_TYPE(folderProblem)
};

struct FolderTemplateParamQml
{
    Q_GADGET
    QML_FOREIGN(drift::FolderTemplateParam)
    QML_VALUE_TYPE(folderTemplateParam)
};

struct FolderTemplateInfoQml
{
    Q_GADGET
    QML_FOREIGN(drift::FolderTemplateInfo)
    QML_VALUE_TYPE(folderTemplateInfo)
};

struct MissingFontFamilyQml
{
    Q_GADGET
    QML_FOREIGN(drift::MissingFontFamily)
    QML_VALUE_TYPE(missingFontFamily)
    QML_STRUCTURED_VALUE
};

struct MissingFontAddonQml
{
    Q_GADGET
    QML_FOREIGN(drift::MissingFontAddon)
    QML_VALUE_TYPE(missingFontAddon)
    QML_STRUCTURED_VALUE
};

struct MissingFontGroupsQml
{
    Q_GADGET
    QML_FOREIGN(drift::MissingFontGroups)
    QML_VALUE_TYPE(missingFontGroups)
    QML_STRUCTURED_VALUE
};

struct MissingAddonQml
{
    Q_GADGET
    QML_FOREIGN(drift::MissingAddon)
    QML_VALUE_TYPE(missingAddon)
};

struct HistorySettingsQml
{
    Q_GADGET
    QML_FOREIGN(drift::HistorySettings)
    QML_VALUE_TYPE(historySettings)
};

struct HistoryStatsQml
{
    Q_GADGET
    QML_FOREIGN(drift::HistoryStats)
    QML_VALUE_TYPE(historyStats)
};

struct HistorySnapshotQml
{
    Q_GADGET
    QML_FOREIGN(drift::HistorySnapshot)
    QML_VALUE_TYPE(historySnapshot)
};

struct HistorySnapshotListQml
{
    Q_GADGET
    QML_FOREIGN(drift::HistorySnapshotList)
    QML_VALUE_TYPE(historySnapshotList)
};

struct HistoryTakeQml
{
    Q_GADGET
    QML_FOREIGN(drift::HistoryTake)
    QML_VALUE_TYPE(historyTake)
};

struct HistoryJumpQml
{
    Q_GADGET
    QML_FOREIGN(drift::HistoryJump)
    QML_VALUE_TYPE(historyJump)
};

struct HistoryLimitResultQml
{
    Q_GADGET
    QML_FOREIGN(drift::HistoryLimitResult)
    QML_VALUE_TYPE(historyLimitResult)
};

struct UiLanguageQml
{
    Q_GADGET
    QML_FOREIGN(drift::UiLanguage)
    QML_VALUE_TYPE(uiLanguage)
};

struct AssetViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::AssetView)
    QML_VALUE_TYPE(assetView)
};

struct ImageSequenceViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::ImageSequenceView)
    QML_VALUE_TYPE(imageSequenceView)
};

struct HealthProblemQml
{
    Q_GADGET
    QML_FOREIGN(drift::HealthProblem)
    QML_VALUE_TYPE(healthProblem)
};

struct HealthCountQml
{
    Q_GADGET
    QML_FOREIGN(drift::HealthCount)
    QML_VALUE_TYPE(healthCount)
};

struct HealthReportQml
{
    Q_GADGET
    QML_FOREIGN(drift::HealthReport)
    QML_VALUE_TYPE(healthReport)
};

struct MissingAssetQml
{
    Q_GADGET
    QML_FOREIGN(drift::MissingAsset)
    QML_VALUE_TYPE(missingAsset)
};

struct MissingMediaReportQml
{
    Q_GADGET
    QML_FOREIGN(drift::MissingMediaReport)
    QML_VALUE_TYPE(missingMediaReport)
};

struct UnusedAssetQml
{
    Q_GADGET
    QML_FOREIGN(drift::UnusedAsset)
    QML_VALUE_TYPE(unusedAsset)
};

struct RemoveReportQml
{
    Q_GADGET
    QML_FOREIGN(drift::RemoveReport)
    QML_VALUE_TYPE(removeReport)
};

struct RelinkPairQml
{
    Q_GADGET
    QML_FOREIGN(drift::RelinkPair)
    QML_VALUE_TYPE(relinkPair)
};

struct RelinkRowQml
{
    Q_GADGET
    QML_FOREIGN(drift::RelinkRow)
    QML_VALUE_TYPE(relinkRow)
};

struct RelinkReportQml
{
    Q_GADGET
    QML_FOREIGN(drift::RelinkReport)
    QML_VALUE_TYPE(relinkReport)
};

struct LaunchIntentQml
{
    Q_GADGET
    QML_FOREIGN(drift::LaunchIntent)
    QML_VALUE_TYPE(launchIntent)
};

struct AssetDropPlanQml
{
    Q_GADGET
    QML_FOREIGN(drift::AssetDropPlan)
    QML_VALUE_TYPE(assetDropPlan)
};

struct AssetSetupSuggestionQml
{
    Q_GADGET
    QML_FOREIGN(drift::AssetSetupSuggestion)
    QML_VALUE_TYPE(assetSetupSuggestion)
};

struct WaveformChannelPeaksQml
{
    Q_GADGET
    QML_FOREIGN(drift::WaveformChannelPeaks)
    QML_VALUE_TYPE(waveformChannelPeaks)
    QML_STRUCTURED_VALUE
};

struct DownloadResultQml
{
    Q_GADGET
    QML_FOREIGN(DownloadResult)
    QML_VALUE_TYPE(downloadResult)
    QML_STRUCTURED_VALUE
};

struct DownloadJobQml
{
    Q_GADGET
    QML_FOREIGN(DownloadJob)
    QML_VALUE_TYPE(downloadJob)
    QML_STRUCTURED_VALUE
};

struct AddonRequirementQml
{
    Q_GADGET
    QML_FOREIGN(AddonRequirement)
    QML_VALUE_TYPE(addonRequirement)
    QML_STRUCTURED_VALUE
};

struct AddonRecommendationQml
{
    Q_GADGET
    QML_FOREIGN(AddonRecommendation)
    QML_VALUE_TYPE(addonRecommendation)
    QML_STRUCTURED_VALUE
};

struct AddonImageQml
{
    Q_GADGET
    QML_FOREIGN(AddonImage)
    QML_VALUE_TYPE(addonImage)
    QML_STRUCTURED_VALUE
};

struct AddonUnlockQml
{
    Q_GADGET
    QML_FOREIGN(AddonUnlock)
    QML_VALUE_TYPE(addonUnlock)
    QML_STRUCTURED_VALUE
};

struct AddonLinkQml
{
    Q_GADGET
    QML_FOREIGN(AddonLink)
    QML_VALUE_TYPE(addonLink)
    QML_STRUCTURED_VALUE
};

struct AddonRowQml
{
    Q_GADGET
    QML_FOREIGN(AddonRow)
    QML_VALUE_TYPE(addonRow)
    QML_STRUCTURED_VALUE
};

struct AddonQueueQml
{
    Q_GADGET
    QML_FOREIGN(AddonQueue)
    QML_VALUE_TYPE(addonQueue)
    QML_STRUCTURED_VALUE
};

struct AddonPlanAddedQml
{
    Q_GADGET
    QML_FOREIGN(AddonPlanAdded)
    QML_VALUE_TYPE(addonPlanAdded)
    QML_STRUCTURED_VALUE
};

struct AddonPlanMissingQml
{
    Q_GADGET
    QML_FOREIGN(AddonPlanMissing)
    QML_VALUE_TYPE(addonPlanMissing)
    QML_STRUCTURED_VALUE
};

struct AddonPlanQml
{
    Q_GADGET
    QML_FOREIGN(AddonPlan)
    QML_VALUE_TYPE(addonPlan)
    QML_STRUCTURED_VALUE
};

struct AddonEssentialQml
{
    Q_GADGET
    QML_FOREIGN(AddonEssential)
    QML_VALUE_TYPE(addonEssential)
    QML_STRUCTURED_VALUE
};

struct AddonQuickSetupQml
{
    Q_GADGET
    QML_FOREIGN(AddonQuickSetup)
    QML_VALUE_TYPE(addonQuickSetup)
    QML_STRUCTURED_VALUE
};

struct AddonUpdateQml
{
    Q_GADGET
    QML_FOREIGN(AddonUpdate)
    QML_VALUE_TYPE(addonUpdate)
    QML_STRUCTURED_VALUE
};

struct AddonAccelerationQml
{
    Q_GADGET
    QML_FOREIGN(AddonAcceleration)
    QML_VALUE_TYPE(addonAcceleration)
    QML_STRUCTURED_VALUE
};

struct AddonCustomEffectQml
{
    Q_GADGET
    QML_FOREIGN(AddonCustomEffect)
    QML_VALUE_TYPE(addonCustomEffect)
    QML_STRUCTURED_VALUE
};

struct AddonFileInfoQml
{
    Q_GADGET
    QML_FOREIGN(AddonFileInfo)
    QML_VALUE_TYPE(addonFileInfo)
    QML_STRUCTURED_VALUE
};

struct MarketLicenseQml
{
    Q_GADGET
    QML_FOREIGN(MarketLicense)
    QML_VALUE_TYPE(marketLicense)
    QML_STRUCTURED_VALUE
};

struct MarketVariantQml
{
    Q_GADGET
    QML_FOREIGN(MarketVariant)
    QML_VALUE_TYPE(marketVariant)
    QML_STRUCTURED_VALUE
};

struct MarketItemExtraQml
{
    Q_GADGET
    QML_FOREIGN(MarketItemExtra)
    QML_VALUE_TYPE(marketItemExtra)
    QML_STRUCTURED_VALUE
};

struct MarketItemQml
{
    Q_GADGET
    QML_FOREIGN(MarketItem)
    QML_VALUE_TYPE(marketItem)
    QML_STRUCTURED_VALUE
};

struct MarketInstallResultQml
{
    Q_GADGET
    QML_FOREIGN(MarketInstallResult)
    QML_VALUE_TYPE(marketInstallResult)
    QML_STRUCTURED_VALUE
};

struct MarketQuotaQml
{
    Q_GADGET
    QML_FOREIGN(MarketQuota)
    QML_VALUE_TYPE(marketQuota)
    QML_STRUCTURED_VALUE
};

struct MarketFilterOptionQml
{
    Q_GADGET
    QML_FOREIGN(MarketFilterOption)
    QML_VALUE_TYPE(marketFilterOption)
    QML_STRUCTURED_VALUE
};

struct MarketFilterQml
{
    Q_GADGET
    QML_FOREIGN(MarketFilter)
    QML_VALUE_TYPE(marketFilter)
    QML_STRUCTURED_VALUE
};

struct MarketProviderQml
{
    Q_GADGET
    QML_FOREIGN(MarketProvider)
    QML_VALUE_TYPE(marketProvider)
    QML_STRUCTURED_VALUE
};

struct MarketSubcategoryQml
{
    Q_GADGET
    QML_FOREIGN(MarketSubcategory)
    QML_VALUE_TYPE(marketSubcategory)
    QML_STRUCTURED_VALUE
};

struct MarketCategoryQml
{
    Q_GADGET
    QML_FOREIGN(MarketCategory)
    QML_VALUE_TYPE(marketCategory)
    QML_STRUCTURED_VALUE
};

struct MarketSourceQml
{
    Q_GADGET
    QML_FOREIGN(MarketSource)
    QML_VALUE_TYPE(marketSource)
    QML_STRUCTURED_VALUE
};

struct MarketSourceBindingQml
{
    Q_GADGET
    QML_FOREIGN(MarketSourceBinding)
    QML_VALUE_TYPE(marketSourceBinding)
    QML_STRUCTURED_VALUE
};

struct MarketActionQml
{
    Q_GADGET
    QML_FOREIGN(MarketAction)
    QML_VALUE_TYPE(marketAction)
    QML_STRUCTURED_VALUE
};

struct MarketSectionQml
{
    Q_GADGET
    QML_FOREIGN(MarketSection)
    QML_VALUE_TYPE(marketSection)
    QML_STRUCTURED_VALUE
};

struct MarketPageQml
{
    Q_GADGET
    QML_FOREIGN(MarketPage)
    QML_VALUE_TYPE(marketPage)
    QML_STRUCTURED_VALUE
};

struct StockDownloadInfoQml
{
    Q_GADGET
    QML_FOREIGN(StockDownloadInfo)
    QML_VALUE_TYPE(stockDownloadInfo)
};

struct UpdateDownloadJobQml
{
    Q_GADGET
    QML_FOREIGN(UpdateDownloadJob)
    QML_VALUE_TYPE(updateDownloadJob)
};

struct AddonCategoryQml
{
    Q_GADGET
    QML_FOREIGN(AddonCategory)
    QML_VALUE_TYPE(addonCategory)
};

struct AddonCollectionQml
{
    Q_GADGET
    QML_FOREIGN(AddonCollection)
    QML_VALUE_TYPE(addonCollection)
};

struct ProceduralConsoleLineQml
{
    Q_GADGET
    QML_FOREIGN(ProceduralConsoleLine)
    QML_VALUE_TYPE(proceduralConsoleLine)
};

struct ProceduralLiveShaderQml
{
    Q_GADGET
    QML_FOREIGN(ProceduralLiveShader)
    QML_VALUE_TYPE(proceduralLiveShader)
};

struct ProceduralAssetRowQml
{
    Q_GADGET
    QML_FOREIGN(ProceduralAssetRow)
    QML_VALUE_TYPE(proceduralAssetRow)
};

struct ProceduralLiveReportQml
{
    Q_GADGET
    QML_FOREIGN(ProceduralLiveReport)
    QML_VALUE_TYPE(proceduralLiveReport)
};

struct ForgeMetaViewQml
{
    Q_GADGET
    QML_FOREIGN(ForgeMetaView)
    QML_VALUE_TYPE(forgeMetaView)
};

struct ForgeParamViewQml
{
    Q_GADGET
    QML_FOREIGN(ForgeParamView)
    QML_VALUE_TYPE(forgeParamView)
};

struct ForgeCompileErrorQml
{
    Q_GADGET
    QML_FOREIGN(ForgeCompileError)
    QML_VALUE_TYPE(forgeCompileError)
};

struct ForgePassQml
{
    Q_GADGET
    QML_FOREIGN(ForgePass)
    QML_VALUE_TYPE(forgePass)
};

struct ForgePreviewTargetQml
{
    Q_GADGET
    QML_FOREIGN(ForgePreviewTarget)
    QML_VALUE_TYPE(forgePreviewTarget)
};

struct ForgeRecentProjectQml
{
    Q_GADGET
    QML_FOREIGN(ForgeRecentProject)
    QML_VALUE_TYPE(forgeRecentProject)
};

struct ForgeResultQml
{
    Q_GADGET
    QML_FOREIGN(ForgeResult)
    QML_VALUE_TYPE(forgeResult)
};

struct NodeItemQml
{
    Q_GADGET
    QML_FOREIGN(NodeItem)
    QML_VALUE_TYPE(nodeItem)
};

struct NodePortViewQml
{
    Q_GADGET
    QML_FOREIGN(NodePortView)
    QML_VALUE_TYPE(nodePortView)
    QML_STRUCTURED_VALUE
};

struct NodePortChoiceQml
{
    Q_GADGET
    QML_FOREIGN(NodePortChoice)
    QML_VALUE_TYPE(nodePortChoice)
    QML_STRUCTURED_VALUE
};

struct EdgeItemQml
{
    Q_GADGET
    QML_FOREIGN(EdgeItem)
    QML_VALUE_TYPE(edgeItem)
};

struct NodeContextActionQml
{
    Q_GADGET
    QML_FOREIGN(NodeContextAction)
    QML_VALUE_TYPE(nodeContextAction)
};

struct NodeQuickAddEntryQml
{
    Q_GADGET
    QML_FOREIGN(NodeQuickAddEntry)
    QML_VALUE_TYPE(nodeQuickAddEntry)
};

struct ForgeNodeOptionQml
{
    Q_GADGET
    QML_FOREIGN(ForgeNodeOption)
    QML_VALUE_TYPE(forgeNodeOption)
};

struct SceneSourceViewQml
{
    Q_GADGET
    QML_FOREIGN(SceneSourceView)
    QML_VALUE_TYPE(sceneSourceView)
};

struct SceneInputViewQml
{
    Q_GADGET
    QML_FOREIGN(SceneInputView)
    QML_VALUE_TYPE(sceneInputView)
};

struct SceneOptionViewQml
{
    Q_GADGET
    QML_FOREIGN(SceneOptionView)
    QML_VALUE_TYPE(sceneOptionView)
};

struct ScenePresetViewQml
{
    Q_GADGET
    QML_FOREIGN(ScenePresetView)
    QML_VALUE_TYPE(scenePresetView)
};

struct SceneSocketViewQml
{
    Q_GADGET
    QML_FOREIGN(SceneSocketView)
    QML_VALUE_TYPE(sceneSocketView)
};

struct SceneNodeInfoQml
{
    Q_GADGET
    QML_FOREIGN(SceneNodeInfo)
    QML_VALUE_TYPE(sceneNodeInfo)
    QML_STRUCTURED_VALUE
};

struct SceneExposedViewQml
{
    Q_GADGET
    QML_FOREIGN(SceneExposedView)
    QML_VALUE_TYPE(sceneExposedView)
};

struct ForgeNodeInfoQml
{
    Q_GADGET
    QML_FOREIGN(ForgeNodeInfo)
    QML_VALUE_TYPE(forgeNodeInfo)
    QML_STRUCTURED_VALUE
};

struct AudioNodeInfoQml
{
    Q_GADGET
    QML_FOREIGN(AudioNodeInfo)
    QML_VALUE_TYPE(audioNodeInfo)
    QML_STRUCTURED_VALUE
};

struct AudioRouteViewQml
{
    Q_GADGET
    QML_FOREIGN(AudioRouteView)
    QML_VALUE_TYPE(audioRouteView)
};

struct AudioLaneViewQml
{
    Q_GADGET
    QML_FOREIGN(AudioLaneView)
    QML_VALUE_TYPE(audioLaneView)
};

struct DuckSourceQml
{
    Q_GADGET
    QML_FOREIGN(drift::DuckSource)
    QML_VALUE_TYPE(duckSource)
};

struct DuckOptionsQml
{
    Q_GADGET
    QML_FOREIGN(drift::DuckOptions)
    QML_VALUE_TYPE(duckOptions)
    QML_STRUCTURED_VALUE
};

struct DuckResultQml
{
    Q_GADGET
    QML_FOREIGN(drift::DuckResult)
    QML_VALUE_TYPE(duckResult)
};

struct BakeEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::BakeEntry)
    QML_VALUE_TYPE(bakeEntry)
};

struct StorageCategoryQml
{
    Q_GADGET
    QML_FOREIGN(drift::StorageCategory)
    QML_VALUE_TYPE(storageCategory)
};

struct LanguageOptionQml
{
    Q_GADGET
    QML_FOREIGN(drift::LanguageOption)
    QML_VALUE_TYPE(languageOption)
};

struct DepthJobQml
{
    Q_GADGET
    QML_FOREIGN(drift::DepthJob)
    QML_VALUE_TYPE(depthJob)
};

struct RestoreModelQml
{
    Q_GADGET
    QML_FOREIGN(drift::RestoreModel)
    QML_VALUE_TYPE(restoreModel)
};

struct RestoreTargetInfoQml
{
    Q_GADGET
    QML_FOREIGN(drift::RestoreTargetInfo)
    QML_VALUE_TYPE(restoreTargetInfo)
};

struct RestoreSpeedQml
{
    Q_GADGET
    QML_FOREIGN(drift::RestoreSpeed)
    QML_VALUE_TYPE(restoreSpeed)
};

struct RestorePreviewStateQml
{
    Q_GADGET
    QML_FOREIGN(drift::RestorePreviewState)
    QML_VALUE_TYPE(restorePreviewState)
};

struct RestoreJobQml
{
    Q_GADGET
    QML_FOREIGN(drift::RestoreJob)
    QML_VALUE_TYPE(restoreJob)
};

struct CameraDeviceQml
{
    Q_GADGET
    QML_FOREIGN(drift::CameraDevice)
    QML_VALUE_TYPE(cameraDevice)
};

struct AudioInputDeviceQml
{
    Q_GADGET
    QML_FOREIGN(drift::AudioInputDevice)
    QML_VALUE_TYPE(audioInputDevice)
};

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
struct FarmWorkerQml
{
    Q_GADGET
    QML_FOREIGN(drift::farm::FarmWorkerView)
    QML_VALUE_TYPE(farmWorker)
};

struct TemplateBatchSummaryQml
{
    Q_GADGET
    QML_FOREIGN(drift::farm::TemplateBatchSummary)
    QML_VALUE_TYPE(templateBatchSummary)
};

struct ChapterBatchSummaryQml
{
    Q_GADGET
    QML_FOREIGN(drift::farm::ChapterBatchSummary)
    QML_VALUE_TYPE(chapterBatchSummary)
};
#endif

struct SegmentPointQml
{
    Q_GADGET
    QML_FOREIGN(drift::SegmentPoint)
    QML_VALUE_TYPE(segmentPoint)
    QML_STRUCTURED_VALUE
};

struct SceneRowQml
{
    Q_GADGET
    QML_FOREIGN(drift::SceneRow)
    QML_VALUE_TYPE(sceneRow)
    QML_STRUCTURED_VALUE
};

struct TrackerTargetViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TrackerTargetView)
    QML_VALUE_TYPE(trackerTargetView)
};

struct TrackerInfoQml
{
    Q_GADGET
    QML_FOREIGN(drift::TrackerInfo)
    QML_VALUE_TYPE(trackerInfo)
};

struct TrackerCandidateQml
{
    Q_GADGET
    QML_FOREIGN(drift::TrackerCandidate)
    QML_VALUE_TYPE(trackerCandidate)
};

struct TrackerDriverQml
{
    Q_GADGET
    QML_FOREIGN(drift::TrackerDriver)
    QML_VALUE_TYPE(trackerDriver)
};

struct TrackerClipRefQml
{
    Q_GADGET
    QML_FOREIGN(drift::TrackerClipRef)
    QML_VALUE_TYPE(trackerClipRef)
    QML_STRUCTURED_VALUE
};

struct LoudnessOutcomeQml
{
    Q_GADGET
    QML_FOREIGN(drift::LoudnessOutcome)
    QML_VALUE_TYPE(loudnessOutcome)
};

struct AgentImageViewQml
{
    Q_GADGET
    QML_FOREIGN(AgentImageView)
    QML_VALUE_TYPE(agentImageView)
    QML_STRUCTURED_VALUE
};

struct ToolLogEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::mcp::ToolLogEntry)
    QML_VALUE_TYPE(toolLogEntry)
};

struct AudioMomentViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::mcp::AudioMomentView)
    QML_VALUE_TYPE(audioMomentView)
};

struct AudioSearchViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::mcp::AudioSearchView)
    QML_VALUE_TYPE(audioSearchView)
};

struct AssetSoundRowQml
{
    Q_GADGET
    QML_FOREIGN(drift::mcp::AssetSoundRow)
    QML_VALUE_TYPE(assetSoundRow)
};

struct AssetSoundViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::mcp::AssetSoundView)
    QML_VALUE_TYPE(assetSoundView)
};

struct AudioSheetViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::mcp::AudioSheetView)
    QML_VALUE_TYPE(audioSheetView)
};

struct AudioSheetSectionQml
{
    Q_GADGET
    QML_FOREIGN(drift::mcp::AudioSheetSection)
    QML_VALUE_TYPE(audioSheetSection)
};

struct AudioSheetTaggedEventQml
{
    Q_GADGET
    QML_FOREIGN(drift::mcp::AudioSheetTaggedEvent)
    QML_VALUE_TYPE(audioSheetTaggedEvent)
};

struct AudioSheetSegmentQml
{
    Q_GADGET
    QML_FOREIGN(drift::mcp::AudioSheetSegment)
    QML_VALUE_TYPE(audioSheetSegment)
};

struct AudioSheetPresenceQml
{
    Q_GADGET
    QML_FOREIGN(drift::mcp::AudioSheetPresence)
    QML_VALUE_TYPE(audioSheetPresence)
};

struct DecodeModeOptionQml
{
    Q_GADGET
    QML_FOREIGN(drift::DecodeModeOption)
    QML_VALUE_TYPE(decodeModeOption)
};

struct DiagnosticsEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::DiagnosticsEntry)
    QML_VALUE_TYPE(diagnosticsEntry)
};

struct DiagnosticsSectionQml
{
    Q_GADGET
    QML_FOREIGN(drift::DiagnosticsSection)
    QML_VALUE_TYPE(diagnosticsSection)
};

struct CodecRowQml
{
    Q_GADGET
    QML_FOREIGN(drift::CodecRow)
    QML_VALUE_TYPE(codecRow)
};

struct DiagnosticsHintQml
{
    Q_GADGET
    QML_FOREIGN(drift::DiagnosticsHint)
    QML_VALUE_TYPE(diagnosticsHint)
};

struct DebugInfoQml
{
    Q_GADGET
    QML_FOREIGN(drift::DebugInfo)
    QML_VALUE_TYPE(debugInfo)
};

struct BenchmarkResultQml
{
    Q_GADGET
    QML_FOREIGN(drift::BenchmarkResult)
    QML_VALUE_TYPE(benchmarkResult)
};

struct PlaybackDiagnosticsInfoQml
{
    Q_GADGET
    QML_FOREIGN(drift::PlaybackDiagnosticsInfo)
    QML_VALUE_TYPE(playbackDiagnosticsInfo)
};

struct ColorFinishingEntryQml
{
    Q_GADGET
    QML_FOREIGN(ColorFinishingEntry)
    QML_VALUE_TYPE(colorFinishingEntry)
};

struct ColorFinishingParamQml
{
    Q_GADGET
    QML_FOREIGN(ColorFinishingParam)
    QML_VALUE_TYPE(colorFinishingParam)
};

struct CameraStateQml
{
    Q_GADGET
    QML_FOREIGN(CameraState)
    QML_VALUE_TYPE(cameraState)
};

struct ClipLightViewQml
{
    Q_GADGET
    QML_FOREIGN(ClipLightView)
    QML_VALUE_TYPE(clipLightView)
};

struct ClipLensViewQml
{
    Q_GADGET
    QML_FOREIGN(ClipLensView)
    QML_VALUE_TYPE(clipLensView)
};

struct ClipEnvironmentViewQml
{
    Q_GADGET
    QML_FOREIGN(ClipEnvironmentView)
    QML_VALUE_TYPE(clipEnvironmentView)
};

struct LightAimTargetQml
{
    Q_GADGET
    QML_FOREIGN(LightAimTarget)
    QML_VALUE_TYPE(lightAimTarget)
};

struct CameraMovePresetQml
{
    Q_GADGET
    QML_FOREIGN(CameraMovePreset)
    QML_VALUE_TYPE(cameraMovePreset)
};

struct ColorLookEntryQml
{
    Q_GADGET
    QML_FOREIGN(ColorLookEntry)
    QML_VALUE_TYPE(colorLookEntry)
};

struct ColorTargetFinishingQml
{
    Q_GADGET
    QML_FOREIGN(ColorTargetFinishing)
    QML_VALUE_TYPE(colorTargetFinishing)
};

struct ColorTargetQml
{
    Q_GADGET
    QML_FOREIGN(ColorTarget)
    QML_VALUE_TYPE(colorTarget)
};

struct ThemePickerEntryQml
{
    Q_GADGET
    QML_FOREIGN(ThemePickerEntry)
    QML_VALUE_TYPE(themePickerEntry)
};

struct ThemePreviewColorsQml
{
    Q_GADGET
    QML_FOREIGN(ThemePreviewColors)
    QML_VALUE_TYPE(themePreviewColors)
};

struct CurveChannelsQml
{
    Q_GADGET
    QML_FOREIGN(CurveChannels)
    QML_VALUE_TYPE(curveChannels)
    QML_STRUCTURED_VALUE
};

struct CurveChannelColorsQml
{
    Q_GADGET
    QML_FOREIGN(CurveChannelColors)
    QML_VALUE_TYPE(curveChannelColors)
    QML_STRUCTURED_VALUE
};

struct ExportOptionsQml
{
    Q_GADGET
    QML_FOREIGN(drift::ExportOptions)
    QML_VALUE_TYPE(exportOptions)
    QML_STRUCTURED_VALUE
};

struct ExportSizeForecastQml
{
    Q_GADGET
    QML_FOREIGN(drift::ExportSizeForecast)
    QML_VALUE_TYPE(exportSizeForecast)
};

struct ExportPresetQml
{
    Q_GADGET
    QML_FOREIGN(drift::ExportPreset)
    QML_VALUE_TYPE(exportPreset)
};

struct ExportScaleOptionQml
{
    Q_GADGET
    QML_FOREIGN(drift::ExportScaleOption)
    QML_VALUE_TYPE(exportScaleOption)
};

struct ExportFrameRateOptionQml
{
    Q_GADGET
    QML_FOREIGN(drift::ExportFrameRateOption)
    QML_VALUE_TYPE(exportFrameRateOption)
};

struct ExportVideoCodecQml
{
    Q_GADGET
    QML_FOREIGN(drift::ExportVideoCodec)
    QML_VALUE_TYPE(exportVideoCodec)
};

struct ExportAudioCodecQml
{
    Q_GADGET
    QML_FOREIGN(drift::ExportAudioCodec)
    QML_VALUE_TYPE(exportAudioCodec)
};

struct ExportHistoryEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::ExportHistoryEntry)
    QML_VALUE_TYPE(exportHistoryEntry)
};

struct AudioOutputDeviceQml
{
    Q_GADGET
    QML_FOREIGN(drift::AudioOutputDevice)
    QML_VALUE_TYPE(audioOutputDevice)
};

struct MicrophoneDeviceQml
{
    Q_GADGET
    QML_FOREIGN(drift::MicrophoneDevice)
    QML_VALUE_TYPE(microphoneDevice)
};

struct SurfaceDeviceControlQml
{
    Q_GADGET
    QML_FOREIGN(drift::SurfaceDeviceControl)
    QML_VALUE_TYPE(surfaceDeviceControl)
};

struct SurfaceDeviceEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::SurfaceDeviceEntry)
    QML_VALUE_TYPE(surfaceDeviceEntry)
};

struct SurfaceBindingEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::SurfaceBindingEntry)
    QML_VALUE_TYPE(surfaceBindingEntry)
};

struct SurfaceTargetEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::SurfaceTargetEntry)
    QML_VALUE_TYPE(surfaceTargetEntry)
};

struct MidiProtocolEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::MidiProtocolEntry)
    QML_VALUE_TYPE(midiProtocolEntry)
};

struct MidiPortEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::MidiPortEntry)
    QML_VALUE_TYPE(midiPortEntry)
};

struct PhoneEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::PhoneEntry)
    QML_VALUE_TYPE(phoneEntry)
};

struct GamepadDeviceQml
{
    Q_GADGET
    QML_FOREIGN(drift::GamepadDevice)
    QML_VALUE_TYPE(gamepadDevice)
};

struct SubtitleCueHitQml
{
    Q_GADGET
    QML_FOREIGN(drift::SubtitleCueHit)
    QML_VALUE_TYPE(subtitleCueHit)
};

struct EffectParamRowQml
{
    Q_GADGET
    QML_FOREIGN(EffectParamRow)
    QML_VALUE_TYPE(effectParamRow)
    QML_STRUCTURED_VALUE
};

struct EffectViewQml
{
    Q_GADGET
    QML_FOREIGN(EffectView)
    QML_VALUE_TYPE(effectView)
};

struct AudioChainViewQml
{
    Q_GADGET
    QML_FOREIGN(AudioChainView)
    QML_VALUE_TYPE(audioChainView)
};

struct EffectClipTargetQml
{
    Q_GADGET
    QML_FOREIGN(EffectClipTarget)
    QML_VALUE_TYPE(effectClipTarget)
    QML_STRUCTURED_VALUE
};

struct ShapeVertexViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::ShapeVertexView)
    QML_VALUE_TYPE(shapeVertexView)
    QML_STRUCTURED_VALUE
};

struct ShapeContourViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::ShapeContourView)
    QML_VALUE_TYPE(shapeContourView)
    QML_STRUCTURED_VALUE
};

struct ShapeStyleViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::ShapeStyleView)
    QML_VALUE_TYPE(shapeStyleView)
};

struct VectorSourceViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::VectorSourceView)
    QML_VALUE_TYPE(vectorSourceView)
};

struct VectorLayerViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::VectorLayerView)
    QML_VALUE_TYPE(vectorLayerView)
};

struct VectorSlotViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::VectorSlotView)
    QML_VALUE_TYPE(vectorSlotView)
};

struct VectorNamedPropertyViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::VectorNamedPropertyView)
    QML_VALUE_TYPE(vectorNamedPropertyView)
};

struct VectorMarkerViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::VectorMarkerView)
    QML_VALUE_TYPE(vectorMarkerView)
};

struct VectorSvgElementViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::VectorSvgElementView)
    QML_VALUE_TYPE(vectorSvgElementView)
};

struct VectorInspectViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::VectorInspectView)
    QML_VALUE_TYPE(vectorInspectView)
    QML_STRUCTURED_VALUE
};

struct VectorClipResultQml
{
    Q_GADGET
    QML_FOREIGN(drift::VectorClipResult)
    QML_VALUE_TYPE(vectorClipResult)
};

struct Model3dAnimationViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::Model3dAnimationView)
    QML_VALUE_TYPE(model3dAnimationView)
};

struct ModelLightViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::ModelLightView)
    QML_VALUE_TYPE(modelLightView)
};

struct Model3dSourceViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::Model3dSourceView)
    QML_VALUE_TYPE(model3dSourceView)
};

struct Model3dInspectViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::Model3dInspectView)
    QML_VALUE_TYPE(model3dInspectView)
};

struct Model3dClipResultQml
{
    Q_GADGET
    QML_FOREIGN(drift::Model3dClipResult)
    QML_VALUE_TYPE(model3dClipResult)
};

struct PdfSourceViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::PdfSourceView)
    QML_VALUE_TYPE(pdfSourceView)
};

struct PdfClipInspectViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::PdfClipInspectView)
    QML_VALUE_TYPE(pdfClipInspectView)
};

struct SlipPreviewQml
{
    Q_GADGET
    QML_FOREIGN(SlipPreview)
    QML_VALUE_TYPE(slipPreview)
};

struct SlipOutcomeQml
{
    Q_GADGET
    QML_FOREIGN(SlipOutcome)
    QML_VALUE_TYPE(slipOutcome)
};

struct TransitionHandlesQml
{
    Q_GADGET
    QML_FOREIGN(TransitionHandles)
    QML_VALUE_TYPE(transitionHandles)
};

struct TransitionViewQml
{
    Q_GADGET
    QML_FOREIGN(TransitionView)
    QML_VALUE_TYPE(transitionView)
};

struct TransitionKindViewQml
{
    Q_GADGET
    QML_FOREIGN(TransitionKindView)
    QML_VALUE_TYPE(transitionKindView)
};

struct TrackClipEntryQml
{
    Q_GADGET
    QML_FOREIGN(TrackClipEntry)
    QML_VALUE_TYPE(trackClipEntry)
};

struct TrackViewQml
{
    Q_GADGET
    QML_FOREIGN(TrackView)
    QML_VALUE_TYPE(trackView)
};

struct TrackRowMetricsQml
{
    Q_GADGET
    QML_FOREIGN(TrackRowMetrics)
    QML_VALUE_TYPE(trackRowMetrics)
    QML_STRUCTURED_VALUE
};

struct LaneSpanQml
{
    Q_GADGET
    QML_FOREIGN(LaneSpan)
    QML_VALUE_TYPE(laneSpan)
};

struct AdjustmentLaneViewQml
{
    Q_GADGET
    QML_FOREIGN(AdjustmentLaneView)
    QML_VALUE_TYPE(adjustmentLaneView)
};

struct MediaExtentQml
{
    Q_GADGET
    QML_FOREIGN(MediaExtent)
    QML_VALUE_TYPE(mediaExtent)
    QML_STRUCTURED_VALUE
};

struct AudioLevelsQml
{
    Q_GADGET
    QML_FOREIGN(AudioLevels)
    QML_VALUE_TYPE(audioLevels)
};

struct SequenceRefQml
{
    Q_GADGET
    QML_FOREIGN(SequenceRef)
    QML_VALUE_TYPE(sequenceRef)
};

struct MulticamAngleViewQml
{
    Q_GADGET
    QML_FOREIGN(MulticamAngleView)
    QML_VALUE_TYPE(multicamAngleView)
};

struct MulticamProgramClipQml
{
    Q_GADGET
    QML_FOREIGN(MulticamProgramClip)
    QML_VALUE_TYPE(multicamProgramClip)
};

struct BeatOnsetViewQml
{
    Q_GADGET
    QML_FOREIGN(BeatOnsetView)
    QML_VALUE_TYPE(beatOnsetView)
};

struct BeatSectionViewQml
{
    Q_GADGET
    QML_FOREIGN(BeatSectionView)
    QML_VALUE_TYPE(beatSectionView)
};

struct BeatHitViewQml
{
    Q_GADGET
    QML_FOREIGN(BeatHitView)
    QML_VALUE_TYPE(beatHitView)
};

struct BeatAnalysisViewQml
{
    Q_GADGET
    QML_FOREIGN(BeatAnalysisView)
    QML_VALUE_TYPE(beatAnalysisView)
};

struct TrimPreviewQml
{
    Q_GADGET
    QML_FOREIGN(TrimPreview)
    QML_VALUE_TYPE(trimPreview)
};

struct ClipTimeRangeQml
{
    Q_GADGET
    QML_FOREIGN(ClipTimeRange)
    QML_VALUE_TYPE(clipTimeRange)
};

struct TrackChoiceQml
{
    Q_GADGET
    QML_FOREIGN(TrackChoice)
    QML_VALUE_TYPE(trackChoice)
};

struct ReplaceCandidateQml
{
    Q_GADGET
    QML_FOREIGN(ReplaceCandidate)
    QML_VALUE_TYPE(replaceCandidate)
};

struct TransformSpanOptionQml
{
    Q_GADGET
    QML_FOREIGN(TransformSpanOption)
    QML_VALUE_TYPE(transformSpanOption)
};

struct TransformLayerCoverageQml
{
    Q_GADGET
    QML_FOREIGN(TransformLayerCoverage)
    QML_VALUE_TYPE(transformLayerCoverage)
};

struct AudioStreamViewQml
{
    Q_GADGET
    QML_FOREIGN(AudioStreamView)
    QML_VALUE_TYPE(audioStreamView)
};

struct ClipboardAttributesQml
{
    Q_GADGET
    QML_FOREIGN(ClipboardAttributes)
    QML_VALUE_TYPE(clipboardAttributes)
    QML_STRUCTURED_VALUE
};

struct PasteAttributeOptionsQml
{
    Q_GADGET
    QML_FOREIGN(PasteAttributeOptions)
    QML_VALUE_TYPE(pasteAttributeOptions)
    QML_STRUCTURED_VALUE
};

struct ClipAnimViewQml
{
    Q_GADGET
    QML_FOREIGN(ClipAnimView)
    QML_VALUE_TYPE(clipAnimView)
};

struct ClipKeyframesViewQml
{
    Q_GADGET
    QML_FOREIGN(ClipKeyframesView)
    QML_VALUE_TYPE(clipKeyframesView)
};

struct SpatialClipViewQml
{
    Q_GADGET
    QML_FOREIGN(SpatialClipView)
    QML_VALUE_TYPE(spatialClipView)
};

struct ProceduralClipViewQml
{
    Q_GADGET
    QML_FOREIGN(ProceduralClipView)
    QML_VALUE_TYPE(proceduralClipView)
};

struct GeneratorClipViewQml
{
    Q_GADGET
    QML_FOREIGN(GeneratorClipView)
    QML_VALUE_TYPE(generatorClipView)
};

struct TransformParentRefQml
{
    Q_GADGET
    QML_FOREIGN(TransformParentRef)
    QML_VALUE_TYPE(transformParentRef)
};

struct ClipViewQml
{
    Q_GADGET
    QML_FOREIGN(ClipView)
    QML_VALUE_TYPE(clipView)
};

struct CaptionChipViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::CaptionChipView)
    QML_VALUE_TYPE(captionChipView)
};

struct CaptionStyleCellQml
{
    Q_GADGET
    QML_FOREIGN(drift::CaptionStyleCell)
    QML_VALUE_TYPE(captionStyleCell)
};

struct CaptionCustomizationQml
{
    Q_GADGET
    QML_FOREIGN(drift::CaptionCustomization)
    QML_VALUE_TYPE(captionCustomization)
};

struct CueWordStyleViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::CueWordStyleView)
    QML_VALUE_TYPE(cueWordStyleView)
    QML_STRUCTURED_VALUE
};

struct CueWordViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::CueWordView)
    QML_VALUE_TYPE(cueWordView)
    QML_STRUCTURED_VALUE
};

struct SubtitleWordHitQml
{
    Q_GADGET
    QML_FOREIGN(drift::SubtitleWordHit)
    QML_VALUE_TYPE(subtitleWordHit)
};

struct WordUnderlineViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::WordUnderlineView)
    QML_VALUE_TYPE(wordUnderlineView)
};

struct WordRoleViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::WordRoleView)
    QML_VALUE_TYPE(wordRoleView)
};

struct CaptionLayoutViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::CaptionLayoutView)
    QML_VALUE_TYPE(captionLayoutView)
};

struct TextSolidViewQml
{
    Q_GADGET
    QML_FOREIGN(drift::TextSolidView)
    QML_VALUE_TYPE(textSolidView)
    QML_STRUCTURED_VALUE
};
