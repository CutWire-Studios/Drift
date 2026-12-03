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
- The scene camera moves every layer, flat ones included. Layers draw in track order, not depth
  order.
- Alpha is a frequent source of bugs (`GlTarget::premultiplied`): read the code before assuming
  straight or premultiplied alpha.
- Anything sized in pixels must be sized relative to the clip, not the frame, or preview (half
  resolution) and export will differ.
- Text on the preview is drawn by the compositor. Never put a Qt text item over a clip.
