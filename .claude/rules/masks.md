---
paths:
  - "src/core/edit/MaskSpace.*"
  - "src/core/effects/Mask.*"
  - "src/app/editor/sessions/Mask*"
  - "src/ui/manip/**"
  - "src/qml/components/manip/**"
---

# Masks

Masks are normalized to the clip's own frame, not the canvas and not the raster of a text or shape
layer, which is larger by its bleed (for text with an automatic size, the box as laid out), and travel with the clip's
transform. Whole-block text motion (a text animation, a scroll) does not move them: the text moves
behind the mask. On-canvas mask UI follows the clip's transformed rect. Masks are Mask-kind adjustment
clips linked to the media clip; edit the adjustment clip, not the media clip.
