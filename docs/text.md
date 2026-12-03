# Text: looks, animators and presets

How a text or subtitle clip is modelled, drawn and animated since project format 7. The
user-facing surface is the Text tab (Type · Look · Animate) and the `text` MCP toolbox
(`docs/MCP.md`); this page is the map underneath.

## Model (`src/core`)

- **`TextStyle`** (`TextStyle.h`): font, size, weight, italic, layout (align, wrap, line height,
  letter spacing, bend), decorations (box, word pill, underline, word accent), the shading stack
  `layers`, the `animation` set, `lookId` / `lookParams`, and `keyframes`.
- **`TextShadingLayer`** (`TextShading.h`): `kind` fill | stroke | shadow | glow | extrude;
  `paint` solid | gradient | texture | effect; `opacity`, `blend`, `offsetX/Y`, `blur`, `width`
  (stroke width / extrude depth), `spread`, `strokeAlign` center | outside | inside (the legacy
  `strokeOutside` bool reads as outside / center), `dash` solid | dash | dot | dashdot with
  `dashOffset` (in stroke widths), `knockout`, `trimStart/End`, `sketchLength/Deviation/Seed`
  (a hand-drawn wobble on fills and strokes), `extrude*`, `scope` all | base | accent.
  `layers[0]` is drawn first. A fill or stroke with a `texture` paint whose `source` is `video` plays a
  bin video (or image) through the text: `texture.asset` is the bin asset id (an unmatched legacy
  `texture.path` still plays), with `videoOffset`, `videoSpeed` and `videoLoop`. It is composited on
  the GPU through the layer's coverage matte and honours the stack order: the layers beneath it are
  one Skia raster, the video shows through its matte over that, and the layers above it (up to the
  next video layer) are a further raster drawn over the result. Any number of video layers work, each
  with its own decoder stream. A video on top of the stack costs one matte and no extra raster. The
  box, pills, echo, underline, caret and particles belong to the bottom raster. A blend mode or
  `knockout` on a layer above a video acts within its own raster, not on the video. Ids are lowercase and stable; the four migrated ones are `shadow`,
  `glow`, `stroke`, `fill`. The `Text` prefix is historical: `ShapeStyle` carries the same stack
  (project format 8), painted by `SkiaShapePainter` through the shared `SkiaShading` helpers, with
  a fresh shape's layers named `fill` and `stroke`.
- **`TextGradient`**: multi-stop, linear | radial | sweep, `angle`, `offset` (keyframable, in
  box widths), `offsetSpeed` (box widths per second: a moving gradient), `scale`, `center`,
  `repeat`, `oklab`, `space` block | line | word | glyph | accentRun (the box it maps onto).
- **`TextAnimationSet`** (`TextAnimator.h`): slots `in`, `out`, `loop` (`TextAnimationSlot`:
  preset id + typed params, or inline `animators`), `caret`, `anchorGrouping`,
  `anchorAlignment`.
- **`TextAnimator`**: `selectors` × `props`. A selector yields a coverage weight per fragment
  (character / character-with-spaces / word / line / block); the props are the deltas applied at
  coverage 1 (position, scale, rotation, skew, opacity, fill/stroke colour and opacity, blur,
  tracking, line spacing, stroke width, wipe). Drivers: `curves` (After Effects range selector:
  start/end/offset/amount/ease/smoothness, shapes square … smooth, modes add … difference),
  `stagger` (per-unit ramps with an ease, the classic reveal), `wiggle` (sine / triangle /
  noise over absolute time), `karaoke` (the spoken word). Composition and coverage maths are a
  port of Skottie's `modules/skottie/src/text`.
- Time: props are curves over the slot's **progress** 0..1 (`TextAnimParam`, keys at
  `progress × 1e6`). In runs from the window start, Out ends at the window end (stagger ranks
  mirrored), Loop is periodic (`periodUs`) or one pass over the whole window ("hold" motion). A
  subtitle cue is its own window.
- **Presets** (`TextAnimationPreset.h`, `presets/text-animations/*.json`, user files in
  `AppData/text-animations/`): a recipe with `{param}` references and `{"$": id, "mul", "add"}`
  scaled numbers, expanded by `resolvePresetSlot`. `"selectors": ["stagger"]` is the standard
  reveal selector; `"commonParams": true` (default for In/Out presets) adds duration, stagger,
  unit, order and ease. `resolveTextAnimation` caches the expanded set per style.
- **GLSL slots**: a slot whose preset is `anim:<packageId>` runs an `animations/<id>` package over the
  text clip's isolated layer instead of the animator engine (`appendTextShaderAnims` in
  `FrameCompositor.cpp`; progress from `shaderTextSlotProgress`). With `requires: glyphIndex` the glyph
  raster is requested and drawn onto the canvas like the text. See `docs/custom-effects.md`.
- **Looks** (`TextLook.h`): recipes that rewrite the stack from a few params; the style keeps
  `lookId` + `lookParams` so sliders regenerate it. A hand edit of a layer clears the id.
- **Keyframe keys**: `pixelSize`, `letterSpacing`, `lineHeight`, `boxPadding`, `pathBend`, and
  `layer.<id>.<opacity|offsetX|offsetY|blur|width|spread|trimStart|trimEnd|dashOffset|
  sketchLength|sketchDeviation|color.r|g|b|a|gradient.angle|gradient.offset|gradient.scale|
  gradient.center.x|y|gradient.stop.<n>.pos|effect.<param>>` (the layer registry is shared
  with shapes: `shadingLayerKeyframeFields` / `shadingLayerScalar` in `TextShading.h`).
  `textKeyframeCanonicalKey` maps the v6 names (`outlineWidth`, `shadowBlur`, `glowRadius`,
  `gradientAngle`, `color.r`…) onto the migrated layers.
- **Migration**: `textStyleFromJson` reads both forms forever (the user preset library shares
  it). v6 flat fields become the four layers (disabled ones kept so toggling restores their
  values); `animIn/animOut` kinds become preset slots (`wave` moves to `loop`).

## Rendering (`src/engine`)

- `TextLayout` (QTextLayout) lays the text out once per text/size change into a cached
  `FragmentSet`: per-word or per-grapheme pieces plus the metadata the engine needs
  (`textanim::FragmentInfo`). `splitFor` picks characters when any selector works per character
  or the line is bent.
- `FrameCompositor::fillTextLayer` resolves the animation, evaluates the frame
  (`textanim::evaluateTextAnimation`) and hands both to `SkiaTextPainter::makeTextPainter`.
  Whole-block motion (animators whose selectors are all domain block) rides on the GPU layer;
  everything else is drawn per fragment.
- `AnimatedTextPainter` draws layer by layer: box, pills, then for every enabled layer the
  fragments (bucketed by their animator blur), so every stroke sits under every fill. Fragments
  mid-fade get their own translucent layer so a stroke never shows through the glyph. Strokes are
  Skia strokes (width × 2 clipped to one side for outside / inside, plain width centred; trim →
  dash → sketch path effects), shadows/glows are blurred silhouettes on a saveLayer, extrude
  is N offset copies, wipes are `kDstIn` gradient draws (block) or shader mask filters
  (fragment). The image is sized for the whole animation (`animationBounds` envelope) so its rect
  never moves; the held pose is cached, moving frames and time-driven paints are not.
- `SkiaTextEffects`: gradients built in unit space and mapped with a local matrix; textures
  (`SkImage::makeShader`, LRU by path); the SkSL registry. Every effect shares the uniforms
  `uOrigin, uSize, uTime, uProgress, uSeed, uSpeed, uIntensity, uScale, uWidth, uAngle,
  uAmount, uBlock, uBands, uFlicker, uEdge, uColorA, uColorB` and the child shader `base`; the
  effect's declared params (`textShaderEffectSpecs()`) fill them.
- Thumbnails: `image://textanim/<slot>/<id>?w=&h=&frames=` (a 6-column sprite grid of the preset
  on canned text), `image://textlook/<id>?text=&font=&weight=&italic=&rev=`, and
  `image://textstyle/<packId>` all render through `renderTextCard` on the CPU.

## Solid (3D) text

`TextStyle::solid3d` (`TextSolid`, JSON key `solid3d`, project format 46; lengths in em) turns the
glyph outlines into an extruded, bevelled solid drawn by the model renderer instead of painted.

- `buildTextMesh` (`render3d/text/TextMesh`) builds one mesh per layout and solid (cached on the layout
  key and the params): three primitives for the whole block (front and back caps, walls, bevel), every
  vertex naming its piece's palette row in `joints[0]`.
- `makeSolidTextRequest` (`render3d/text/TextSolidDraw`) fills that palette each frame from
  `skia::textPieceRows`, which runs the painter's own `computePieceMatrices` on the same request, so the
  bend, the animators, the Karaoke scale and the anchor grouping move the solid exactly as they move flat
  text. The request is a `ModelDrawRequest` with `placement = TextBlock`: `textClipWorld` puts one mesh px
  on one world px with the front face at the clip's `positionZ`. The layer is drawn into a canvas-sized
  target like a model clip, so the clip's effect chain, masks, opacity, 3D pose, scene camera and depth
  occlusion all apply. One key light (`lightYaw`, `lightPitch`, `lightIntensity`, `ambient`) lights it.
- `FrameCompositor::solid3dFallbackReason(clipId)` says why a clip is flat at its last built frame
  (empty when it is solid), for the inspector. The renderer reports a change through
  `FrameCompositor::setSolid3dFallbackListener`; `AppController` posts it to the GUI thread as
  `solid3dFallbackChanged(clipId)`, and `solid3dFallbackReason(track, clip)` reads it. The clip map
  carries it as `solid3dFallback` for MCP.
- UI: the "3D text" section (`TextInspectorSolidSection`) sits in the Text tab's Style page under the
  Effect section, and in the phone's Effects tab (same `showLook` slices). It sets the keys through
  `setTextStyle({solid3d:{...}})` (sliders preview through `previewSetTextStyle` inside one preview drag)
  and shows the fallback reason. MCP: `set_text({style:{solid3d:{...}}})`.
- Turning solid text on from a style edit (`setTextStyle`) or a style pack on a flat clip also makes the
  clip a 3D layer tilted -20 deg about Y and 10 deg about X, in the same undo step
  (`tiltNewSolidText`). Loading a project never does.

What 3D mode does not draw, because it maps onto no part of the solid:

- Strokes, shadows, glows and extrude layers, the stack's other fills, gradient / texture / shader
  paints and video fills. The front colour is the first enabled fill (a gradient gives its first stop);
  the side and bevel colours default to darker shades of it.
- Per-piece colour and opacity: accent and role colours, word marks, the animators' fill colour and
  fade (a piece below 0.1% opacity or hidden is not drawn; the block's opacity fades the whole solid).
- Wipes, per-piece blur, particles / grains, glyph substitution (scramble). Block blur still works, as an
  effect on the layer.
- Box, word pills, highlights, underlines, strikethrough, role underlines and the Active pill.
- Colour glyphs (emoji): their piece is not drawn, and a block of nothing else is painted flat.
- Glyph-index effects and shader text animations that read the glyph index are dropped from the clip's
  chain for as long as the block is solid.
- A block over 2048 pieces or 500k vertices is painted flat. The inline text editor always shows flat text.

## Adding things

- **A preset**: drop a JSON file in `presets/text-animations/` (see `type-on-blur.json`); it is
  validated by `tst_core::textAnimationPresetsAreWellFormed`.
- **A look**: add a row to `textLooks()` and a branch to `applyTextLook` (`TextLook.cpp`).
- **A style pack**: add a block to `buildPresets()` (`TextStyle.cpp`) using the gradient / effect
  / extrude layer helpers there; every pack carries In and Out slots and may carry a Loop.
  `tst_core::textPresetsAreWellFormed` checks the slots resolve and no animator recolours a
  gradient or effect fill; `tst_skia::textPacksRender` rasterises each one.
- **Clip effects on a style pack**: add `"effects": [{"id": "text.rgb_split", "params": {...}}]` next
  to `style` in the pack JSON (`id` is an effect catalog id, `params` overrides its defaults).
  Applying the pack adds these to the clip's effect stack, marked `fromStyle`; applying another pack
  swaps only the marked ones and keeps effects the user added. A missing effect id is kept on the
  stack and reported. Saving a style from a clip captures the marked effects only. Older apps ignore
  the key and apply the style alone, so an addon pack that uses it should set `minAppVersion` to the
  release that first reads it.
- **A shader effect**: add its SkSL to `kEffects` in `SkiaTextEffects.cpp` and its params to
  `textShaderEffectSpecs()` in `TextShading.cpp`; `tst_skia::skslEffectsCompileAndRender` compiles
  every id on the CPU path and on Ganesh.
- **An animator prop**: extend `TextAnimatorProps`, `applyFragmentProps`, the JSON in
  `TextAnimator.cpp`, and the painter's `drawPiece`.

## Not done yet

- Glyph substitution (decoder / scramble presets) needs per-frame re-layout of substituted
  characters.
- Text on a user-drawn path: `Bend` only builds the arc from `pathBend`; a `PathPlacement` over
  `SkContourMeasure` is the generalisation.
- Per-character 3D, wiggly selectors with correlation, and expression selectors from After
  Effects are reported as unsupported by the Lottie importer.
