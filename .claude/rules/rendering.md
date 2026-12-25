---
paths:
  - "src/playback/**"
  - "src/engine/gpu/**"
  - "src/engine/compositor/**"
  - "src/engine/render2d/**"
  - "src/engine/render3d/**"
---

# Playback and rendering

- The playback and render paths run every frame: no per-frame heap churn, disk access or blocking
  calls there.
- The scene camera moves every layer, flat ones included, unless the clip's `ignoreCamera` is on.
  The 3D workspace view ignores that switch. Under a 3D transform layer, flat clips go through the 2D
  `TransformParent::matrix`, models and world-space procedural clips through its 4x4s.
- Layers draw in track order, not depth order.
- Alpha is a frequent source of bugs (`GlTarget::premultiplied`): read the code before assuming
  straight or premultiplied alpha.
- Anything sized in pixels must be sized relative to the clip, not the frame, or preview (half
  resolution) and export will differ.
- Text on the preview is drawn by the compositor. Never put a Qt text item over a clip.
