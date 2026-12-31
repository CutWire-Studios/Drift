# Custom effects

A custom effect is a folder holding a JSON manifest, plus shaders for the GPU kinds. Drift loads it
the same way it loads the bundled packages. Folders under `<AppData>/effects`,
`<AppData>/transitions` and `<AppData>/audio-effects` appear under **My Effects** in the browsers.
They get there in one of three ways: imported from a `.driftfx` or a Drift Forge zip, dropped in by hand, or written by an
agent over MCP (see [MCP.md](MCP.md#custom-effects)).

| Kind | Manifest | Code | Reference |
|---|---|---|---|
| Video effect | `effect.json` | GLSL fragment shaders | [gpu-effects.md](gpu-effects.md) |
| Transition | `transition.json` | GLSL fragment shaders | [gpu-transitions.md](gpu-transitions.md) |
| Audio effect | `audio-effect.json` | none: a built-in processor, or a graph of built-in pedals | below |

The MCP op `effect_authoring_guide` returns the same material, written for agents. Keep the two in
step: its text lives in `src/app/mcp/tools/McpEffectAuthoring.cpp`.

## Parameters → inspector controls

Every entry in `parameters[]` becomes one control in the inspector. For GPU kinds it also becomes a
uniform named by its `identifier`.

| `type` | Control | GLSL | Fields |
|---|---|---|---|
| `float` (default) | Slider | `float` | `minValue`, `maxValue`, `defaultValue`; `step` snaps the slider. Keyframable |
| `int` | Slider snapping to whole numbers | `float` (rounded) | `minValue`, `maxValue`, `defaultValue`. Keyframable |
| `bool` | Switch | `float` 0/1 | `defaultValue` `true` / `false` or 1 / 0. Keyframable (rounds at 0.5) |
| `color` | Swatch and picker | `vec3`, or `vec4` with `"alpha": true` (adds an opacity slider) | `defaultValue` `"#rrggbb"` / `"#rrggbbaa"`; `swatches`: preset shades; `enables`: a bool parameter switched on when a colour is picked. Keyframable |
| `vec2` / `point` | 2D pad | `vec2` | `defaultValue` `[x, y]`; `minValue` / `maxValue` as `[lo, lo]` / `[hi, hi]` (one range shared by both axes). Keyframable per axis |
| `enum` / `choice` | Dropdown | `float` (option index) | `options`: at least two labels; `defaultValue` is an index |

Any parameter can set:
- `group`, to fold it into a named inspector section,
- `groupCollapsed`, to keep that section closed.

`fixedParams` binds hidden uniforms that the user never sees.

The engine also knows `file` and `clip` types, but they serve specific built-in effects (3D props,
depth occlusion). They are not for general packages.

## Video effects and transitions

These use the pipeline grammar from [gpu-effects.md](gpu-effects.md): intermediate buffers, static
textures, and passes that end in `"output": {"type": "canvas"}`.

Shaders are written as `#version 330 core`. They read `in vec2 v_texCoord` and write
`out vec4 fragColor`, where `v_texCoord.y == 0` is the top of the frame.

The engine binds:

| Uniform | Type | Meaning |
|---|---|---|
| `u_currentTexture`, `u_texture1`, … | sampler | Pass inputs, in order |
| `u_resolution` | `vec2` | Pixels |
| `u_time`, `u_timeUs` | `float` | Seconds and microseconds |
| `u_frameIndex` | `int` | Frame index at the project frame rate |
| `u_frameRate` | `float` | Project frame rate in frames per second |

Transitions also get `u_fromTexture`, `u_toTexture` and `u_progress`, and they must follow the
[determinism rule](gpu-transitions.md#the-determinism-rule).

An effect created over MCP must use `"backend": "gpu"`. `create_effect` and `update_effect` compile
every pass on the GL thread before installing, and return the driver log if compilation fails. At
render time, a shader that fails to compile leaves the frame unchanged.

## Audio effects

An audio effect has no DSP of its own. It either names one of the processors compiled into Drift,
or wires the compiled-in pedals into a graph. Both run in the mixer for preview and export alike,
and their `float`, `int` and `bool` parameters can be keyframed on the timeline like a video
effect's.

### A built-in processor

```json
{
  "id": "user.long_hall",
  "displayName": "Long Hall Echo",
  "category": "space",
  "backend": "juce",
  "processor": "echo",
  "prerollMs": 2000,
  "parameters": [ … identifiers the processor reads … ]
}
```

The processors are in `src/engine/audio/dsp/AudioEffectFactory.cpp`. To find the right identifiers,
copy them from a bundled effect that uses the same processor. The `processors` table in
`effect_authoring_guide` lists those effects. Then change `displayName`, the ranges and the
defaults to suit.

`prerollMs` is how much earlier audio the processor needs to produce a correct block from an
arbitrary start. Use 0 for stateless processors and the tail length for echoes.

### A graph of pedals (Drift 0.8.0 and later)

With `"processor": "graph"`, a `graph` object describes a pedalboard:

```json
{
  "id": "user.swirl",
  "displayName": "Swirl",
  "category": "space",
  "backend": "juce",
  "processor": "graph",
  "prerollMs": 0,
  "parameters": [
    { "identifier": "space", "displayName": "Space", "type": "float", "minValue": 0, "maxValue": 1, "defaultValue": 0.4 }
  ],
  "graph": {
    "version": 1,
    "modulators": [ { "id": "m1", "type": "lfo", "knobs": { "rate": 0.5 } } ],
    "chain": [
      { "id": "f", "type": "filter", "knobs": { "mode": 2, "cutoff": 900 },
        "mod": { "cutoff": [ { "from": "m1", "depth": 0.35 } ] } },
      { "id": "s", "type": "split", "mode": "parallel", "crossfade": true, "blend": { "param": "space" },
        "lanes": [ { "chain": [] },
                   { "chain": [ { "id": "c", "type": "convolution", "ir": "ir/room.wav", "knobs": { "mix": 1 } } ] } ] }
    ]
  }
}
```

- **chain** runs in order. Each node has an `id` and a `type`: a pedal from
  `src/engine/audio/dsp/graph/PedalCatalog.cpp` (`effect_authoring_guide` returns the same catalog as
  `pedals`), or `split`. `classic.<processor>` pedals are the processors above, so a legacy effect is
  a one-pedal graph.
- **knobs** map a knob id to a number, or to `{ "param": "<identifier>" }`, which makes it one of
  the effect's parameters and so a slider in the inspector. Missing knobs take their defaults. Choice
  knobs take the option's index.
- **split** runs 2–4 `lanes`. `"mode": "parallel"` feeds every lane the same sound and sums them;
  with `"crossfade": true` and two lanes it blends between them by `blend` instead. `"mode": "bands"`
  splits the sound at `crossovers` (Hz, one per lane boundary) into Linkwitz–Riley bands that sum
  back flat. Lanes with less latency are delayed to match. Splits nest at most two deep.
- **modulators** turn knobs over time: `lfo` (sine, triangle, square, saw or random, up to 20 Hz),
  `envelope` (follows the level of the graph input, or of a node's output with `"source": "<id>"`)
  and `steps` (`"steps": [0..1, …]`, up to 16). A node's `mod` maps a continuous knob to routes;
  `depth` is a fraction of the knob's range, from -1 to 1, and may itself be `{ "param": … }`.
  LFO and step phases follow the clip's own time, so a seek lands where continuous playback would.
- **bypass** (`true` or `{ "param": … }`) switches a pedal off, with a short crossfade.
- **ir** gives a convolution pedal its impulse response: a WAV file inside the package (16/24/32-bit
  PCM or 32-bit float, mono or stereo, up to 10 seconds and 10 MB). Paths outside the package are
  rejected.

`prerollMs` is a floor here: Drift measures a graph's tails itself (delays, reverbs, the IR's
length, envelope settling) and primes from whichever is longer.

A graph that doesn't validate is skipped when the catalog loads, with the reason in the log:
an unknown pedal or knob, a `param` that isn't declared, a route to a switch, a missing IR.
Packages that use graphs should declare `"minAppVersion": "0.8.0"`; Drift Forge does.

Drift Forge builds these graphs as a pedalboard with a live preview that runs the same DSP compiled
to WebAssembly (`wasm/`).

### Inspector hints and presets

These optional keys only change how the inspector shows an audio effect; none of them reaches the DSP,
and an older Drift ignores them.

- A parameter may carry `"advanced": true` (folded behind "More"), `"unit": "ms"` (shown after the
  value; the Forge's `ui.unit` is read too), `"scale": "log"` (a logarithmic slider; needs a
  `minValue` above 0) and `"tempoSync": true` (a time in milliseconds: the inspector offers 1/4, 1/8,
  dotted 1/8 and 1/8 triplet buttons, which use the BPM detected for the project and halve the time
  until it fits `maxValue`).
- A choice is the existing `"type": "enum"` with `"options": ["Plate", "Hall"]`; the value is the
  option's index.
- `"editor": "equalizer"` (top level) shows the draggable equalizer curve above the sliders. It is for
  a graph with an `eq` pedal, and every knob of that pedal must be a parameter with the knob's own id
  as its identifier; copy them from the bundled `utility.eq`. Needs Drift 1.1.0.
- `"presets": [ { "id": "wide", "displayName": "Wide", "values": { "space": 0.8 } } ]` adds preset
  chips. Applying one sets all its values as one undo step and leaves keyframes alone. A key the effect
  does not declare is ignored with a warning in the log, and values are clamped to the parameter's
  range. The Forge writes `"name"` instead of `"id"` and `"displayName"`; that is read too.

## Animations (`animation.json`)

An animation package is a folder `animations/<id>/` with `animation.json` and its fragment shaders,
in the same grammar as an effect (`parameters`, `pipeline`) with a single input, the clip's isolated
layer: `u_currentTexture`, canvas-sized, straight alpha, transparent outside the clip. `source_texture`
takes only `"index": 0`. It runs after the clip's transform, effects, masks, opacity and camera.

| Field | Notes |
|---|---|
| `directions` | Any of `"in"`, `"out"`, `"loop"`. Default `["in", "out"]`. `in` and `out` also appear in the clip's In/Out animation lists; `loop` is only for the Loop slot of a text clip |
| `defaultDurationMs` | Default length of an In/Out animation, and of a Loop's period. Default 500 |
| `requires` | `"glyphIndex"` (`nextFeatures`: `requires:glyphIndex`) compiles the glyph prelude into every pass, as for [effects](gpu-effects.md#text-effects-glyphindex). On a text clip it gives `driftGlyphOrder(uv)` and the other helpers; elsewhere they fall back to `uv.x` |

Uniforms: `u_progress` runs 0..1 across the animation (already eased), and `u_direction` is `0` for an In,
`1` for an Out and `2` for a Loop. For In and Out, write the shader once with
`float settled = mix(u_progress, 1.0 - u_progress, u_direction);` (0 hidden, 1 at rest). For a Loop
`u_progress` is the phase of one cycle, and the shader should return to the same picture at 0 and 1 (or
rest at 0 when it is a one-shot over the whole clip). Output must be a pure function of
`u_currentTexture`, `u_progress`, `u_direction`, the parameters and, with `glyphIndex`, the glyph helpers.

A text clip can use a package in its Animate page: In, Loop and Out slots list the packages whose
`directions` include the slot, under the **Shader** chip. The slot keeps `preset: "anim:<id>"` and the
package's parameters in `params`, plus `duration` and `ease` (In/Out) or `period` (Loop; 0 = one pass over
the whole clip). They run after any clip-level animation, in the order In, Loop, Out. Like clip animations
they are skipped in the editor-view and mask-view scenes.

## Sharing

A `.driftfx` file is the folder packed with zstd. It has a SHA-256 digest but no signature (see
`src/engine/addons/AddonPackage.h`). Users import one through the Import button in the effect browsers,
or **Install from file…** in the Marketplace and Extras windows. `export_effect` writes one for any
My Effects package.

The zip Drift Forge downloads installs the same way. It has no `manifest.json`: it holds one folder
with `effect.json`, `transition.json` or `audio-effect.json` (plus `forge.json`, whose `meta` gives
the author and version shown before installing), and that folder is copied to
`<AppData>/<kind>/<folder>`. A zip with the manifest at the top level instead of inside a folder is
not recognised.

To install by hand, copy the package folder into the matching `<AppData>` folder. The Marketplace's
**Custom effects** page lists everything in the three folders, removes packages, and its sidebar has
**Open custom effects folder** and **Refresh custom effects**, which rescans without a restart.
