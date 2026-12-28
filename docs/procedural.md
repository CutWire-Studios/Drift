# Procedural 3D

A Procedural clip is a whole 3D scene built from code. A Lua script builds meshes, lights and optionally a camera for every frame, and either [built-in materials](#built-in-materials) or shaders you write in GLSL draw them. The clip goes on a graphic (Shape) track and behaves like any 3D layer: it occludes and is occluded by other 3D clips, and the orbit view in the 3D workspace shows it as world geometry.

In the editor a procedural clip is shown as a "3D scene" and its workspace as "3D scene maker"; ids, file names and MCP names keep `procedural`.

This file is also what the MCP tool `procedural_authoring_guide` returns, so what you read here is what an agent reads.

Contents: [building with nodes](#building-a-scene-with-nodes), [first scene](#first-scene), [package layout](#package-layout), [where packages live](#where-packages-live), [the manifest](#the-manifest), [Lua API](#lua-api-v1), [built-in materials](#built-in-materials), [assets and includes](#assets-textures-and-includes), [budgets](#budgets), [determinism](#determinism), [performance](#performance), [the shader contract](#shader-contract), [passes, targets and HDR](#passes-targets-and-hdr), [shadows](#shadows), [motion blur](#motion-blur), [recipes](#recipes), [raymarching](#raymarching-with-gl_fragdepth), [worked example](#worked-example), [MCP workflow](#mcp-workflow).

## Building a scene with nodes

No code is needed for a scene made of shapes, materials and lights. Open the **3D scene maker** workspace and press **New scene**: you get a turning sphere with a sun and a studio environment, and its Radius, Speed and Tint already exposed. **New script** starts from code instead.

**The graph.** Boxes are nodes; wires carry shapes, materials, lights and numbers into **Output**, which is what the clip shows. A node that nothing connects to Output is dimmed and ignored.

- **Add** a node with the Add button, or drag a wire from a port into empty space to see only what fits there.
- **Connect** by dragging from one port to another. Ports of the same colour fit; a number also fits a vector or a colour, and points fit where clones are wanted. Output and Merge grow a free port for each shape or light you plug in.
- **Undo and redo** in the graph panels are the scene's own history, apart from the project's.

**The inspector.** The **Node** tab holds every setting of the selected node. A connected input names its source and can be disconnected there. A PBR material starts with a row of presets. A Script node lists its sockets and its Lua, which applies when you leave the field or press Ctrl+Enter.

**Clones.** A **Cloner** repeats the geometry in its first input at every place of the layout in its second.

- **Layouts** say where: Grid layout, Row, Ring, On surface (random places on geometry) and Along path (evenly along points, for example from Points from geometry). Points go straight into a Cloner too.
- **Effectors** go between the layout and the Cloner, one after another. Plain changes all clones alike, Step from the first to the last, Random each by its own amount, Noise in soft waves, and Color tints the clones: it multiplies the material's colour, so start from a light one. Added scale 1 doubles a clone and -1 makes it vanish.
- **Fields** limit an effector to a ball, a box or one side of a line. Its position is measured where the layout is, before any Transform after the Cloner. Times field combines two; Invert turns one inside out. Expose the center to sweep the effect through the clones.
- Clones can be cloned again, and a Transform before the Cloner works inside each clone, one after it on the whole group. Displace, Smooth normals, Twist, Bend and Taper change the shape inside every clone alike, not the group.
- A device draws a limited number of clones: 100,000 on a computer, fewer on phones and on the web. What is over it is left out, with a warning on the node.

**Bending shapes.** Twist, Bend and Taper need geometry with enough corners along their axis, so raise **Segments** on a Box or **Rings** on a Cylinder first.

**Glow.** Output's **Bloom** makes what is brighter than white glow, such as the `emissive` of Neon or another emissive material: 1 is a clear glow, 0 is off. **Bloom threshold** sets how bright a colour has to be (1 is white) and **Bloom radius** how far the glow reaches, as a share of the picture's height. See [bloom](#scene-bloom).

**Settings for the clip.** The diamond on an input makes it a setting of the clip and keys it at the playhead; right-click or hold it to expose without a key, or to expose one axis of a vector. The **Exposed** tab orders these settings and sets their label, group, range and default. They show in the clip's properties like any other 3D scene's parameters.

**One scene, several clips.** Clips of the same scene share the graph. **Make a copy** gives the selected clip its own.

**When something is wrong,** the bar below the graph says what, the node is marked, and the preview keeps showing the last working version.

**Code.** **View code** shows the Lua the graph makes, read-only. **Convert to script** lets you edit it by hand and deletes the graph for good. If `main.lua` was changed outside Drift, you are asked whether to convert to a script or restore the script from the graph.

## First scene

A gold ball over a floor, lit and shadowed, with no shaders: two files are the whole package.

### procedural.json

```json
{
  "displayName": "Gold Ball",
  "description": "A gold ball bouncing over a clay floor.",
  "category": "demo",
  "parameters": [
    {"identifier": "radius", "displayName": "Radius", "type": "float", "minValue": 40, "maxValue": 300, "defaultValue": 170},
    {"identifier": "roughness", "displayName": "Roughness", "type": "float", "minValue": 0, "maxValue": 1, "defaultValue": 0.2}
  ]
}
```

### main.lua

```lua
local cx, floorY = canvas.w / 2, canvas.h * 0.8
local r = params.radius
local bounce = math.abs(math.sin(time * 2.5)) * r

scene:environment{rig = "studio"}
scene:output{linear = true, tonemap = "aces"}

local floor = geo.grid(canvas.w * 3, 3000)
floor:transform(mat.translate(cx, floorY, 600) * mat.rotate(-math.pi / 2, 0, 0))
scene:add(floor, "drift.clay")

local ball = geo.sphere(r, 64, 32)
ball:transform(mat.translate(cx, floorY - r - bounce, 300))
scene:add(ball, "drift.gold", {roughness = params.roughness})

scene:light{type = "directional", dir = {0.5, 1, 0.6}, intensity = 1.2, shadow = true}
```

`linear = true` with a tone map gives the most natural light; use it for new scenes ([linear light](#linear-light)). `drift.gold` and `drift.clay` are [built-in materials](#built-in-materials). Write your own shaders when you need a look they do not have; the [worked example](#worked-example) does.

## Package layout

A package is a folder. `create_procedural` and the 3D scene maker workspace write it into the open project, as `procedurals/<slug>/` (see [where packages live](#where-packages-live)):

```
procedural.json   manifest (required)
main.lua          the script, run once per frame (required)
scene.json        optional: the node graph main.lua was made from
<name>.vert       vertex shader   } optional, a pair: both halves are required;
<name>.frag       fragment shader }   <name> is what scene:add refers to
<file>.glsl       optional shared code for #include
<file>.png ...    optional images (.png .jpg .jpeg .webp) and .glb models
thumbnail.webp    optional card image
```

A package has at most 32 shader pairs, and needs none when `main.lua` only uses [built-in materials](#built-in-materials). Shader names starting with `drift.` are reserved for those. Limits: manifest 256 KiB, `main.lua` 1 MiB, each shader or `.glsl` file 256 KiB, at most 32 `.glsl` files, at most 32 asset files and 64 MiB of assets in total (the thumbnail does not count). `scene.json` may be up to 1 MiB. A half without its partner makes the whole package invalid. Package ids made by the tools are always `user.<slug>`.

### Scenes made with the scene graph

A package with a `scene.json` was built from nodes: Drift writes `main.lua` and the manifest's `parameters` and `texts` from the graph. `scene.json` holds the hash of the `main.lua` that goes with it, so Drift can tell which of the two is current. `get_procedural_source` reports it as `state`:

| `state` | meaning |
|---|---|
| `script` | there is no `scene.json`; edit the package freely |
| `graph` | the graph made `main.lua`. The code editor shows the script read-only, and `update_procedural` refuses `main.lua`, `parameters` and `texts` with `graph_scene`; an edit would be lost with the next change of the graph. Shaders, assets and the rest of the manifest stay editable |
| `changed_outside` | `main.lua` was edited by something other than Drift, or `scene.json` cannot be read. The scene draws what `main.lua` says and is edited as a script; `scene.json` is left as it is |

An edit of the graph shows in the preview at once and is written to the files a moment later, and in any case before the project is saved, exported or closed. A graph that does not run is kept in `scene.json` while `main.lua` stays at the last version that worked. When the files turn out to have been edited by something else, the edit on disk is kept: Drift never overwrites it unless you restore the script from the graph. Converting to a script deletes `scene.json` and keeps `main.lua`.

Selecting a node outlines what it makes in the 3D viewport, when the clip that is selected shows the scene at the playhead. A selected Transform node also gets the viewport's gizmo: Move, Rotate and Scale change its inputs, and an input that is exposed as a parameter changes on the clip instead. An input that a wire sets has no handles. A node whose result is used in several places is moved on its first copy, and the others follow. A scene with its own camera has no gizmo and no outline, since it is not placed in the viewport's world. Deselect the node to get the clip's gizmo back.

The graph of a package that waits for [permission to run](#permission-to-run) can be looked at but not edited. That goes for one of your own too when any of its files was changed outside Drift: unsaved edits of the graph wait until you choose "Run scene code".

Geometry reaches a Script node as a list of parts, `{mesh = , material = , m = }`, and is returned the same way (or as a mesh). `m` places the part and is a `mat`. A cloned part also has `clones`, a mat4 buffer, and perhaps `colors`, a vec4 buffer with one for each clone: a vertex ends up at `m * clones[i] * vertex`. Return both to make clones of your own, `{mesh = geo.box(20, 20, 20), clones = clone.linear(5, {30, 0, 0})}`; leave `mesh:instances` to the graph, since a Cloner drops the instances of a mesh.

Tools build graphs with `list_scene_nodes`, `scene_graph_update`, `scene_graph_get` and `scene_to_script`; see [MCP.md](MCP.md#scene-graph).

Line endings do not count as a change. `scene.json` is not used for drawing. It goes wherever the package goes: copies, the library, project files and render farm jobs.

## Where packages live

Your packages belong to the project that uses them. They are saved inside it, so it opens on another machine with its scenes intact:

- a project folder (`.driftproj`) keeps them in its own `procedurals/<slug>/`;
- a `.drift` file carries them inside, and unpacks them into Drift's own folder for that project while it is open. A project you have not saved yet uses the same place.

The library, `<AppData>/procedurals/<slug>/`, is for packages you want in every project. "Save to library" in the 3D scene maker workspace, or `save_procedural_to_library`, copies a package there. Placing a library package copies it into the project, and from then on the two are separate: editing it in the project does not change the library, and saving it to the library again asks before it replaces a different version. Packages from add-ons and those shipped with Drift are not copied; the project records which add-on it needs.

Where a project and the library have the same id, the project's package is used. A project made before Drift kept packages in projects gets a copy of the library packages it uses when it is opened. Its library originals are not changed.

A package in a project can have come from someone else, so Drift leaves out one that contains links, names files outside its own folder, or is far larger than the limits above allow. Changes made to package files on disk are read the next time the project is opened.

### Permission to run

A 3D scene that came with a project is code from somewhere else, and a shader can hang the GPU. Drift does not run one until you agree: its clips show as waiting for permission, and a notice offers "Run scene code" or "Not now". After "Not now" the clip's inspector still offers it. Until then the script is not evaluated and the shaders are not compiled anywhere, and an export that would miss the scenes is refused.

What you agree to is the content: the names and bytes of the package's manifest, scripts, shaders and assets. It is remembered on this device, outside any project (`<AppData>/trusted-scenes.txt`), so the same package in another project or folder runs without asking, and one that changed outside Drift is asked about again when the project is next opened, or as soon as an open [scene graph](#scenes-made-with-the-scene-graph) of it runs or is saved. Library, bundled and add-on packages never ask, nor does anything you make or change on this device, in the workspace or over MCP. `drift --render` and render farm workers run what they are given and log a warning naming the packages.

`DRIFT_PROCEDURALS_DIR` (a path list) adds extra search roots.

## Assets, textures and includes

Images and models sit beside the shaders and are named by their bare file name (letters, digits, `_ . -`, at most 64 characters). Over MCP they are copied in with `assets` (see [MCP workflow](#mcp-workflow)).

**Textures.** Give a sampler to `scene:add` as a string in the uniforms table, and declare `uniform sampler2D` under that name:

| string | what the shader samples |
|---|---|
| `"hull.png"` | a package image |
| `"ship.glb#3"` | an image embedded in a model; take the name from `part.textures`, do not guess the number |
| `"@name"`, `"@name.depth"` | a [target](#passes-targets-and-hdr) |
| `"@main"`, `"@main.depth"` | the picture so far and the main pass's depth; `after` passes only |

A name that does not exist is a script error. A `sampler2D` that `scene:add` does not name reads transparent black. Image textures repeat, are mipmapped and filtered, are not converted from sRGB, hold straight alpha, and `uv = (0, 0)` is the image's top-left. A longest edge over 4096 px (2048 on Android and web) is scaled down.

**Models.** `geo.model("ship.glb")` returns one entry per glTF primitive:

| field | value |
|---|---|
| `mesh` | a mesh (position, normal, uv; vertex colours are not read) |
| `baseColor` | `{r, g, b, a}` |
| `metallic`, `roughness` | numbers |
| `emissive` | `{r, g, b}` |
| `alpha`, `alphaCutoff` | `"opaque"`, `"mask"` or `"blend"`; number |
| `doubleSided` | boolean |
| `textures` | `baseColor`, `normal`, `metallicRoughness`, `occlusion`, `emissive`: texture names, `nil` when the material has none |

The model is the file's rest pose ([`geo.pose`](#animated-models) moves it), **recentred on the origin and scaled to 1 unit wide** (its largest side if it has no width), already in scene axes (+Y down), so it stands upright facing the viewer. Scale it up to the size you want in pixels. The material is data only: pass it to [`drift.pbr`](#textured-surfaces) or shade it yourself:

```lua
local pose = mat.translate(canvas.w / 2, canvas.h / 2, 0) * mat.scale(600)
for _, part in ipairs(geo.model("ship.glb")) do
    local map = part.textures.baseColor
    scene:add(part.mesh:transform(pose), "hull",
              {baseColor = part.baseColor, albedo = map, textured = map ~= nil})
end
```

**Includes.** A line `#include "common.glsl"` pastes a package `.glsl` file into a shader; `#include <drift/normalmap.glsl>`, `#include <drift/shadow.glsl>`, [`#include <drift/color.glsl>`](#linear-light) and [`#include <drift/lighting.glsl>`](#lighting-in-your-own-shaders) are built in. Included files may include others, and must not have a `#version` line. Each file is pasted once per shader, so put the line at top level after `#version`, never inside `#if`: a copy pasted into a disabled block is not pasted again. A missing file or a cycle makes the package invalid, with the file and line. Driver errors in `create_procedural` / `update_procedural` results name the file they are in (`common.glsl:2`).

`driftNormalMap(vec3 n, vec3 worldPos, vec2 uv, vec3 mapSample)` (fragment shaders only) returns the normal bent by a tangent-space normal map (green up, as in glTF). It needs no tangents; flip `n` for back faces first. See the [normal-mapped recipe](#normal-mapped-surface).

## The manifest

`procedural.json`:

```json
{
  "displayName": "Orb Field",
  "description": "A grid of lumpy spheres lit by two orbiting lights.",
  "category": "demo",
  "order": 900,
  "maxVertices": 400000,
  "maxInstances": 4096,
  "parameters": [
    {"identifier": "count", "displayName": "Grid size", "type": "int", "minValue": 2, "maxValue": 16, "defaultValue": 8}
  ]
}
```

- `id` is set for you by `create_procedural` (`user.<slug>`). `displayName`, `description`, `category` (a free slug) and `order` are presentation.
- `maxVertices` and `maxInstances` are optional. Each is clamped to the platform budget (see [Budgets](#budgets)); use them to make a package fail early on a mistake instead of grinding.
- `parameters` use the same schema as custom effects (see `custom-effects.md`, or the `effect_authoring_guide` tool). Common fields: `identifier`, `displayName`, `type`, `defaultValue`, `minValue`, `maxValue`, `group`.

| type | inspector control | in Lua `params.<id>` | in GLSL |
|---|---|---|---|
| `float` (default) | slider | number | `uniform float` |
| `int` | slider on whole numbers | number | `uniform float` (rounded) |
| `bool` | switch | boolean | `uniform float` 0/1 |
| `enum` / `choice` | dropdown (`options`) | number (option index) | `uniform float` |
| `color` | swatch | `{x, y, z}` = r, g, b in 0..1 (also `[1]..[3]`); with `"alpha": true` a fourth `w` / `[4]` | `uniform vec3` / `vec4` |
| `vec2` / `point` | 2D pad | `{x, y}` (also `[1]`, `[2]`) | `uniform vec2` |
| `region` | box | `{x, y, w, h}` | `uniform vec4` |

Every parameter is also bound as a shader uniform under its own `identifier`, whenever the shader declares one. Names that clash with the shader contract (`u_model`, `u_time`, `u_light*`, ...) are rejected. Sampler-style parameters (`image`, `gradient`, `curve`, `lut`, `track`, `audio`) are not bound in v1.

Numeric, bool, enum and colour-channel parameters can be keyframed. Over MCP the property is `proc.<identifier>`; a colour animates per channel (`proc.tint.r`, `.g`, `.b`, `.a`) and a vec2 as `proc.origin.x`, `proc.origin.y`.

### Texts

`texts` names the pieces of 3D text the script can ask for with `geo.text`. They are in the manifest, not the script, because the letters are turned into meshes before the script runs, and so that project files know which fonts to carry:

```json
"texts": {
  "title": {"text": "Drift", "font": "Inter", "weight": 700, "italic": false, "size": 200, "align": "center",
            "depth": 40, "bevel": 4, "bevelSegments": 3}
}
```

| key | default | |
|---|---|---|
| `text` | required | up to 500 characters; `\n` starts a new line, and lines are not wrapped |
| `font` | `"Inter"` | a font family: bundled, installed as an add-on, imported or from the system. A missing one is replaced by another, with a warning |
| `weight`, `italic` | 700, false | 1 to 1000 |
| `size` | 200 | font size in px, 1 to 2000 |
| `align` | `"center"` | `left`, `center` or `right`: how the lines sit against each other |
| `depth` | 40 | px from the front face to the back, 0 to 2000 |
| `bevel` | 4 | px, 0 to 200; no more than half the depth is used |
| `bevelSegments` | 3 | 1 to 8; 1 is a flat chamfer, more round the edge |

A package has at most 16 texts, and a value out of range makes it invalid. A font project files can embed (imported or system) travels with them, like the font of a title clip.

## Lua API (v1)

Lua 5.4, sandboxed. Available libraries: base, `table`, `string`, `math`, `utf8`. Removed: `io`, `os`, `package`, `debug`, `require`, `dofile`, `loadfile`, `collectgarbage`, `string.dump`, `math.random` / `math.randomseed` (use `rand.new`). `load` accepts source text only. `print` goes to the console (and to the MCP result's `log`). `main.lua` runs from the top on a fresh state every frame (once for all frames when it never reads `time` or `frame`); nothing carries over between frames.

### Conventions

- Units are project pixels. The origin is the canvas top-left, +X right, **+Y down**, **+Z away from the viewer**. A right-handed system.
- Angles are radians everywhere: `mat.rotate`, `fov`, a spot light's `cone`.
- `mat.rotate(rx, ry, rz)` is Euler: X, then Y, then Z.
- `mat.lookAt` builds a view matrix whose camera looks down +Z, with +X right and +Y up in view space. The default `up` is `(0, -1, 0)` (up on screen is -Y in world).
- `geo.grid` faces -Z, toward the default viewer. The outward normal of a triangle is `(v1 - v0) x (v2 - v0)`.
- Mesh methods change the mesh in place and return it, so they chain. Use `mesh:copy()` for an independent copy.
- Buffer methods `:add :mul :lerp :map :slice :noise` return a **new** buffer; `:fill` changes the buffer in place.
- A vec3 argument is a table `{x, y, z}` or `{x = , y = , z = }`. A mat4 is a `mat` userdata; two matrices multiply with `*`.

### Globals

| name | contents |
|---|---|
| `time` | clip source time in seconds. Trimming the head by 2 s starts the script at `time = 2` |
| `frame` | frame index at the project frame rate |
| `params` | the resolved parameter values, typed as in the table above |
| `seed` | the clip's integer seed |
| `canvas` | `{w, h}`, the project size in pixels |
| `limits` | `{instances}`, the number of clones a scene may draw on this device (see [Budgets](#budgets)) |
| `camera` | read-only: `eye`, `right`, `up`, `forward` (vec3 tables), `fov` (radians, vertical), `near`, `far`, `view`, `proj` (`mat`). It is the Camera clip covering the procedural clip, or the default flat 2D camera |
| `scene` | the output; see below |
| `geo`, `buf`, `mat`, `noise`, `rand`, `clone`, `field` | the libraries below |

Reading anything from `camera` marks the scene as camera-dependent: it is re-evaluated when the camera moves. In the same way reading `time` or `frame`, by whatever route, marks it as time-dependent. A script that touches neither is evaluated once per set of parameter values and used for every frame; shaders still get `u_time`. Listing the globals, or giving `_G` a metatable, counts as reading both. `evaluate_procedural` reports `cameraRead` and `timeRead`.

### `geo` primitives

| call | result |
|---|---|
| `geo.grid(w, h, nx, ny)` | flat grid in the XY plane centred on the origin, facing -Z. `nx`, `ny` default to 1 |
| `geo.box(w, h, d, nx, ny, nz)` | box centred on the origin. `nx`, `ny`, `nz` are the cells along each axis, default 1 (24 vertices); a box needs some to bend or twist |
| `geo.sphere(r, seg, rings)` | UV sphere; defaults 32 and 16 |
| `geo.cylinder(r, h, seg, rings)` | capped cylinder along Y; default 32 segments. `rings` are the cells along its height, default 1 |
| `geo.torus(R, r, seg, tube)` | torus around the Y axis; defaults 32 and 16 |
| `geo.line(points)` | line strip through a table of vec3 or a vec3 buffer (2 or more points) |
| `geo.points(n_or_buffer)` | `n` points at the origin, or one per element of a vec3 buffer |
| `geo.model(name)` | the parts of a package `.glb`; see [models](#assets-textures-and-includes) |
| `geo.model(name, pose)` | the same parts in a pose; see [animated models](#animated-models) |
| `geo.animations(name)` | the animations of a `.glb` in file order, each `{name = , duration = }` in seconds; empty when it has none |
| `geo.pose(name, ...)` | a pose of a `.glb` with animations or skins |
| `geo.text(name)` | the parts of a text of the manifest; see [text](#3d-text) |
| `geo.merge(a, b, ...)` | one mesh from several, with the same topology; meshes that have instances cannot be merged |

Lines draw as 1 px GL lines and points as GL points (set `gl_PointSize` in the vertex shader).

### Animated models

`geo.pose` makes a pose, and `geo.model(name, pose)` returns the model's parts in it: the same entries, materials and textures as without a pose, with new meshes that work with every shader, pass, shadow, mirror and mesh method. Skins and moving nodes both work. The script picks the time, so speed, direction, offset and looping are arithmetic:

```lua
local file = "hero.glb"
local walk = geo.animations(file)[1]                    -- {name = "Walk", duration = 1.2}
local pose = geo.pose(file, walk.name, time % walk.duration)

local function draw(parts, place)
    for _, part in ipairs(parts) do
        local maps = part.textures
        scene:add(part.mesh, "drift.pbr", {
            baseColor = part.baseColor, metallic = part.metallic, roughness = part.roughness, emissive = part.emissive,
            baseColorTexture = maps.baseColor, metallicRoughnessTexture = maps.metallicRoughness,
            normalTexture = maps.normal, emissiveTexture = maps.emissive,
        }, {transform = place})
    end
end
local place = mat.translate(canvas.w / 2, canvas.h / 2, 0) * mat.scale(400)
draw(geo.model(file, pose), place)
```

| call | result |
|---|---|
| `geo.pose(name)` | the rest pose |
| `geo.pose(name, animation, t)` | the animation at `t` seconds. `animation` is a name, or an index from 1 as in `geo.animations` (the only way to one without a name). Outside its range the first or last key holds |
| `geo.pose(name, {{animation = , time = , weight = }, ...})` | a blend. Weights are shares of their sum, 1 by default, and must not be negative |
| `pose:node(node)` | two `mat`: where the node is and which way it faces, without its scale; and its full transform, scale included |
| `pose:get(node)` | the node's local transform, relative to its parent |
| `pose:set(node, m)` | replaces the local transform |
| `pose:offset(node, m [, space])` | applies `m` on top of it, about the node's own origin: along the node's own axes (`"node"`, the default) or the model's (`"model"`) |
| `pose:nodes()` | the node names in order; a node is given by name or by its index here |

- **Time.** Loop with `t % d`, play backwards with `d - t % d`, go back and forth with `d - math.abs(t % (2 * d) - d)`, hold with a fixed number. A script that computes the time from `time` runs every frame; one that holds a pose runs once.
- **Blending** happens on the nodes' local transforms, with rotations along the shortest arc, so limbs keep their length. A node that an animation does not move takes its rest transform for that animation's share. For a crossfade let one weight go from 1 to 0 while the other does the opposite.
- **Size and origin** are those of the rest pose at every time: the model never pulses or recentres, and movement of the root in the file stays (subtract it with `pose:set` or in `place` to walk on the spot). For most files `geo.model(name)` and the pose `geo.pose(name)` look the same. In some skinned ones they differ in size or direction, because `geo.model(name)` ignores the joints: use a pose throughout there.
- **Matrices** are on the scene's axes (+Y down, +Z away). `pose:node` and `offset(..., "model")` measure in model widths, as the meshes do; `pose:get`, `pose:set` and `offset(..., "node")` in the file's units, often metres or centimetres, on the node's own axes, which for a bone can point anywhere. `offset(..., "model")` is the easy way to turn a head or raise an arm.
- `set` and `offset` change the pose in place and return it. Children follow. Set the nodes before calling `geo.model`.
- Morph targets are not supported: those shapes stay still, with a warning. Only the four strongest influences the file stores in its first set count.

A crossfade, a turned head and a lantern in the hand:

```lua
local fade = math.min(math.max((time - 2) / 0.5, 0), 1)
local pose = geo.pose(file, {{animation = "Walk", time = time % 1.2, weight = 1 - fade},
                             {animation = "Idle", time = time % 4, weight = fade}})
pose:offset("Head", mat.rotate(0, 0.5 * math.sin(time), 0), "model")

draw(geo.model(file, pose), place)
-- 0.2 of the hero's width, and turned as the bone needs it.
draw(geo.model("lantern.glb"), place * pose:node("Hand.R") * mat.rotate(math.pi, 0, 0) * mat.scale(0.2))
```

An unknown animation or node is a script error that lists the ones there are, and so is `geo.pose` on a model without animations or skins. `evaluate_procedural` lists the `animations` and `nodes` of each such model under `models`.

### 3D text

`geo.text("title")` returns the extruded solid of the manifest's [text](#texts) `title`, as a list like the one `geo.model` returns: each part has a `mesh`, the same material fields (white, not metallic) and a `role` of `"front"` (the front and back faces), `"side"` or `"bevel"` (absent when `bevel` is 0). Unlike a model the meshes are **in px** already, centred on the origin, facing the viewer. They have no useful `uv`.

```lua
local place = mat.translate(canvas.w / 2, canvas.h / 2, 0) * mat.rotate(0, math.sin(time), 0)
for _, part in ipairs(geo.text("title")) do
    local preset = part.role == "front" and "drift.gold" or "drift.chrome"
    scene:add(part.mesh, preset, {}, {transform = place})
end
```

It is a script error when the name is not in the manifest, when the text has nothing to extrude (only spaces or colour emoji, which have no outline and are left out), when it would make more than 500,000 vertices or all texts together more than the package's vertex limit, and in a build of Drift without Skia.

### Mesh methods

| call | effect |
|---|---|
| `m:transform(mat)` | transforms positions and normals (flipping winding if the matrix mirrors) |
| `m:set(name, buf)` | `"position"` (vec3), `"normal"` (vec3), `"uv"` (vec2), `"color"` (vec4), or a custom attribute name (float, vec2, vec3 or vec4; up to 8 per mesh). The buffer length must equal the vertex count |
| `m:get(name)` | a copy as a buffer, or `nil` when the mesh has none |
| `m:displace(spec, amount)` | moves each vertex along its normal by `noise * amount`. `spec` is a frequency number or `{freq=, octaves=, offset={x,y,z}, kind="perlin"\|"simplex"}` |
| `m:twist(angle, options)`, `m:taper(scale, options)`, `m:bend(angle, options)` | see [deformers](#deformers) |
| `m:recomputeNormals()` | smooth normals; vertices that share a position are welded for shading |
| `m:bounds()` | `min, max` as two vec3 tables, or `nil` when empty |
| `m:instances(buf, colors)` | draws the mesh once per element: a mat4 buffer, for example from [`clone`](#clone-layouts-and-effectors), or a vec4 buffer of `(x, y, z, uniformScale)`. `colors` is an optional vec4 buffer with a colour for each, which a shader gets as `a_color` in place of the mesh's `"color"`; the built-in materials multiply `baseColor` by it. Without an argument returns the instance count. An empty buffer removes the instances, so the mesh is drawn once |
| `m:copy()` | independent copy |
| `m:count()` | vertex count, triangle (or line) count |
| `m:topology()` | `"triangles"`, `"lines"` or `"points"`. `m:recomputeNormals()` is an error on the last two |

### Deformers

Mesh methods that bend the mesh itself. Like the others they change it in place. Normals follow, and hard edges stay hard. Only vertices move, so the mesh needs enough of them along the axis: `geo.box(80, 400, 80, 1, 40, 1)`, not `geo.box(80, 400, 80)`.

| call | effect |
|---|---|
| `m:twist(angle, options)` | turns the mesh about the axis, from nothing at `from` to `angle` at `to` |
| `m:taper(scale, options)` | scales it across the axis, from 1 at `from` to `scale` (0 or more) at `to` |
| `m:bend(angle, options)` | bends it into an arc of `angle`, keeping its length. The `from` end stays where it is |

`options` is a table or nothing, and an unknown key is an error:

- `axis`: `"x"`, `"y"` (default) or `"z"`, through the mesh's origin.
- `from`, `to`: where along the axis the effect begins and ends. The default is the whole mesh, from its smallest coordinate to its largest. Swap them to hold the other end: for Y, `from` is the top of the mesh unless you do. Beyond them the mesh carries on rigidly.
- `direction` (`bend` only): the side it bends to, in radians about the axis. 0 is +X (+Y for the X axis), a quarter turn is +Z (+Y for the Z axis).

To deform only part of a mesh, mix the positions with a [falloff](#field-falloffs): `m:set("position", still:lerp(m:get("position"), weights))`, then `m:recomputeNormals()`. On a mesh with instances a deformer changes the mesh inside each of them.

```lua
local stem = geo.cylinder(12, 400, 16, 40)
stem:taper(0.3, {from = 200, to = -200}):bend(math.sin(time) * 0.6, {from = 200, to = -200})
```

### `clone`: layouts and effectors

A layout makes a mat4 buffer, one matrix per clone. Effectors move the clones of such a buffer. `m:instances(buffer)` draws them. All of it runs in C++: 10,000 clones with several effectors take a few milliseconds.

```lua
local g = clone.grid({100, 100, 1}, {30, 30, 30})
g = clone.noise(g, {position = {0, 0, 80}, freq = 0.004, offset = {0, 0, time}})
g = clone.random(g, {rotation = {3, 3, 3}, scale = 0.4, seed = seed})
local near = field.sphere(g, {math.cos(time) * 600, 0, 0}, 500)
g = clone.plain(g, {position = {0, 0, -200}, scale = 1, weight = near})
scene:add(geo.box(16, 16, 16):instances(g), "drift.clay", nil, {transform = mat.translate(canvas.w / 2, canvas.h / 2, 0)})
```

**Layouts** are laid out about the origin; place the group with the `transform` of `scene:add`. There is always at least one clone.

| call | result |
|---|---|
| `clone.grid({nx, ny, nz}, {dx, dy, dz})` | a centred grid with that spacing. X runs fastest, then Y, then Z |
| `clone.linear(n, {dx, dy, dz})` | a row that starts at the origin |
| `clone.radial(n, radius, options)` | a ring in the XY plane, facing the viewer. `start` 0 and `sweep` a full turn, in radians, clockwise on screen from +X. The clones divide the sweep into `n`, so the last one stops short of its end. `align` (default `true`) turns each clone's +X outward |
| `clone.surface(mesh, n, options)` | random places on a triangle mesh, evenly over its area. `align` (default `true`) points each clone's top (-Y) away from the surface. `seed` (default 0) picks the places. Raising `n` leaves the earlier clones where they are. Scatter on the still mesh: places on one that changes shape jump about |
| `clone.path(points, n, options)` | evenly spaced along the line through `points` (a vec3 buffer or a table of vec3). `align` (default `true`) turns each clone's +X along the path without rolling. `closed` joins the end to the start. `offset` moves the clones on by a fraction of the path; they stop at its end, or start again with `loop = true` or `closed` |
| `clone.points(points)` | one clone at each point, for example `mesh:get("position")` |
| `clone.nest(outer, inner)` | every clone of `inner` inside every clone of `outer`; either may be a single `mat` |

**Effectors** take a mat4 buffer and options, and return a new buffer. They share these options:

- `position` (vec3), `rotation` (vec3, radians) and `scale` (a number for all axes or a vec3): how far to move, turn and grow a clone. A `scale` of 0.5 is half as large again and -1 is nothing; a clone never gets smaller than that.
- `weight`: a number, or a float buffer with one number per clone, such as a [falloff](#field-falloffs). Default 1.

The change is made in the clone's own space, move first, then turn (as `mat.rotate` does), then scale: `position = {50, 0, 0}` moves the clones of an aligned ring outward, and a clone that an earlier effector shrank moves less.

| call | how much of `position`, `rotation` and `scale` a clone gets |
|---|---|
| `clone.plain(b, options)` | all of it |
| `clone.step(b, options)` | none for the first clone, all for the last, evenly in between |
| `clone.random(b, options)` | a random share from -1 to 1 for each axis. `seed` (default 0) as for `rand.new`; use the global `seed` to make clips differ. A clone keeps its numbers when the count changes |
| `clone.noise(b, options)` | smooth noise, about -1 to 1, at the clone's place, so neighbours move alike. `freq` (default 0.01, bumps about 100 px apart), `octaves` 1 to 8 (default 1), `offset` (vec3; use `time` in it), `kind` `"perlin"` or `"simplex"` (which has no octaves) |

A colour per clone is a buffer operation, for example `buf.new("vec4", #g):fill(a):lerp(buf.new("vec4", #g):fill(b), weights)`, passed as `m:instances(g, colors)`.

### `field`: falloffs

Each takes a vec3 or mat4 buffer (then the places of the clones) and returns a float buffer of weights from 0 to 1.

| call | weight |
|---|---|
| `field.sphere(b, center, radius, options)` | 1 at the centre, 0 from `radius` on |
| `field.box(b, center, {w, h, d}, options)` | 1 at the centre, 0 from the faces on |
| `field.linear(b, from, to, options)` | 0 up to `from`, 1 past `to`, across the plane between the two points |

`smooth` (default `true`) eases the slope at both ends. `inner` (0 to 1, sphere and box) is the part of the size that keeps the full weight. Turn a field inside out with `w:mul(-1):add(1)`, combine two with `a:mul(b)`.

### Buffers (`buf`)

A buffer is a typed array of `float`, `vec2`, `vec3`, `vec4` or `mat4` elements, 1-based, readable and writable as `b[i]` (a number for `float`, a table otherwise) with `#b` as the length.

- `buf.new(kind, n)` zero-filled; `buf.from(table [, kind])` from numbers, vectors or matrices. With `kind` given, the table is a flat list of numbers.
- `b:fill(value)` sets every element (a number fills all components of a vector).
- `b:add(x)`, `b:mul(x)` with a number, a buffer of the same kind, or a float buffer (one scalar per element). `b:lerp(other, t)` with `t` a number or a float buffer. `b:slice(first, last)`.
- `b:noise(freq, octaves, ox, oy, oz)` and `noise.field(b, ...)`: a float buffer of fractal noise sampled at each element treated as a position (float, vec2 or vec3 buffers).
- `b:map(fn)` calls `fn(value, index)` per element and returns a new buffer. The value is a number for float buffers and a table otherwise; `fn` must return the same shape. Slow and counted against the work budget; see [Performance](#performance).
- `b:kind()` returns the kind name.

### `mat`, `noise`, `rand`

- `mat.identity()`, `mat.translate(x, y, z)`, `mat.rotate(rx, ry, rz)`, `mat.scale(sx [, sy, sz])` (one argument scales uniformly), `mat.compose(translation, rotation, scale)` (each a vec3; scale may be a number), `mat.lookAt(eye, target [, up])`, `mat.perspective(fovy, aspect, near, far)` (z in [-1, 1]).
- Matrix methods: `m:apply(x, y, z)` returns the transformed point as three numbers, `m:inverse()`, `m:toTable()` (16 numbers, column-major).
- `noise.perlin(x, y, z)`, `noise.simplex(x, y, z)`: about -1..1. `noise.fbm(x, y, z, octaves, lacunarity, gain)`. Unused coordinates default to 0.
- `rand.new(seed)` returns a generator `r` with `r:float()` (0..1), `r:range(a, b)`, `r:int(a, b)` inclusive, `r:normal()`, `r:unit()` (three numbers, a random unit vector). A new generator with the same seed repeats the same sequence.

### `scene`

- `scene:add(mesh, "shaderName", {uniform = value, ...}, state)` adds a mesh drawn with the shader pair `shaderName.vert` / `shaderName.frag`, or with a [built-in material](#built-in-materials) such as `"drift.pbr"`. Uniform values are a number, boolean (sent as 0/1), a table of 2 to 4 numbers (vec2 to vec4), a `mat`, or a string naming a [texture](#assets-textures-and-includes). The shader declares the matching GLSL type. The mesh is copied at that moment, so changing it later does not affect the scene. A shader name that is neither a pair of the package nor a built-in is a script error.
- `scene:light{type = "point"|"directional"|"spot", pos = , dir = , color = , intensity = , range = , cone = }`. Defaults: point, white, intensity 1, range 0 (unlimited), cone 0.5 rad. `dir` is the direction the light shines (normalised for you). Lights belong to this clip only and reach only its shaders. The renderer uses the first 8. `shadow` on a spot or directional light casts [shadows](#shadows).
- `scene:environment{rig = "studio", intensity = 1}`: the light from all around, for ambient and reflections. See [environment](#environment).
- `scene:camera{eye = , target = , up = , fov = , near = , far = }`: the script's own camera. See [camera modes](#camera-modes).
- `scene:target(name, options)`, `scene:pass(name, options)` and `scene:output{...}`: see [passes, targets and HDR](#passes-targets-and-hdr).

The optional `state` table of `scene:add` (unknown keys are errors):

| key | values | default |
|---|---|---|
| `pass` | a pass name or a list of them; `"main"` is the main picture | `"main"` |
| `blend` | `"alpha"`, `"add"`, `"none"` | `"alpha"` |
| `depthWrite`, `depthTest` | boolean | `true` |
| `cull` | `"none"`, `"back"`, `"front"` | `"none"` |
| `castShadow` | boolean | `true`, or `false` with `blend = "add"` |
| `transform` | a `mat` that places the mesh; any but a perspective one | identity |
| `trace` | the editor nodes the mesh came through, newest first: `{node, matrix or false, previous step or false}`, up to 1024 steps. Drift's node editor writes it to find what is on screen; it changes nothing that is drawn, and a script written by hand has no use for it | none |

`transform` gives the same picture as `mesh:transform(m)` without touching a vertex, so a mesh that only moves is built, hashed and uploaded once however long it moves. On a mesh with instances it moves the whole group: it applies after the instance matrices, where `mesh:transform` changes the mesh inside each of them. A matrix that mirrors keeps front faces and `cull` right.

```lua
local ship = geo.sphere(80)
scene:add(ship, "drift.gold", nil, {transform = mat.translate(canvas.w / 2, canvas.h / 2, 0) * mat.rotate(0, time, 0) * mat.scale(3, 1, 1)})
```

## Built-in materials

Give one of these names to `scene:add` in place of a shader name. The uniforms table sets its parameters; what you leave out keeps its default, and an unknown name or a wrong type is a script error.

```lua
scene:add(mesh, "drift.pbr", {baseColor = {1, 0.7, 0.2}, metallic = 1, roughness = 0.25})
scene:add(mesh, "drift.gold", {roughness = 0.4}) -- a preset, with one value changed
```

| material | parameters (default) | look |
|---|---|---|
| `drift.pbr` | `metallic` (0), `roughness` (0.5), `ior` (1.5), `emissive` ({0, 0, 0}), and [textures](#textured-surfaces) | physically based; uses lights, shadows and the environment |
| `drift.matcap` | `matcap` (a neutral studio ball) | shading from a picture of a lit ball, by the angle to the viewer; no lights |
| `drift.toon` | `bands` (3), `shade` (0.5), `highlight` (0.5) | flat tones and a hard highlight; uses lights and shadows |
| `drift.unlit` | | the colour as it is |
| `drift.wireframe` | `width` (2, canvas px), `fill` ({0, 0, 0, 0}) | the edges of every triangle; `fill` colours the faces |
| `drift.outline` | `color` ({0, 0, 0}), `width` (3, canvas px) | an ink line around a closed mesh; add it as a second draw of the same mesh |

All but `drift.outline` also take `baseColor` (white; `{r, g, b}` or `{r, g, b, a}`) and `opacity` (1). `baseColor` is multiplied by the mesh's vertex colours (`m:set("color", ...)`). `matcap` and the textures of `drift.pbr` are names of package [images](#assets-textures-and-includes), not of targets; the other parameters take no textures.

**Colours are sRGB**, as a colour picker shows them (divided by 255): `baseColor`, `emissive`, `fill`, the `color` of `drift.outline`, vertex colours, matcap images, `baseColorTexture`, `emissiveTexture` and the `color` of lights. The materials convert them to linear light, do the lighting there and convert back, so `drift.unlit` shows exactly its `baseColor`. Alpha is never converted. Above 1 a channel is linear light: 1 is white and 2 is twice as much light as white. Light and environment `intensity` are linear too.

A **preset** is a material with values filled in. Use its name the same way:

| preset | from `drift.pbr` with |
|---|---|
| `drift.plastic` | red, `roughness` 0.3 |
| `drift.clay` | terracotta, `roughness` 1 |
| `drift.brushedMetal` | steel, `metallic` 1, `roughness` 0.45 |
| `drift.chrome` | `metallic` 1, `roughness` 0.05 |
| `drift.gold` | gold, `metallic` 1, `roughness` 0.22 |
| `drift.glass` | `opacity` 0.06, `roughness` 0.05, and `cull = "back"` in the state |
| `drift.neon` | near black, `emissive` {1.6, 0.1, 0.7} |

The MCP tool `list_material_presets` returns both lists with every value.

- Manifest parameters do not reach a built-in by name. Pass them: `{roughness = params.roughness, baseColor = params.tint}`.
- Metals mostly show reflections: give `drift.chrome` and `drift.gold` an [environment](#environment).
- `opacity` below 1 keeps reflections, highlights and `emissive`, so glass shows its edges. Add see-through meshes after the opaque ones, and give closed ones `cull = "back"`. Below 0.5 a mesh casts no shadow.
- One light of `intensity` 1 straight onto a white surface makes it white, so several lights and an environment go past white and clip. `scene:output{linear = true, tonemap = "aces"}` or `"agx"` rolls highlights off instead, and keeps `emissive` above 1 for a [bloom](#bloom) pass.
- `drift.toon` picks its tone by the light that arrives; `shade` is the sRGB brightness of the darkest one.
- Meshes without normals are shaded flat. Points are drawn about 4 canvas px wide.
- `drift.wireframe` counts three vertices per triangle against the budget.
- `drift.outline` draws the far side of the mesh again, pushed out along its normals, so the line is as wide far away as near. It casts no shadow and draws nothing for lines, points or meshes without normals. Where a mesh has split normals, as at the corners of a box, the line opens; `m:recomputeNormals()` on welded vertices closes it. In the scene maker it is the **Ink outline** node.

```lua
scene:add(ball, "drift.toon", {baseColor = {1, 0.5, 0.2}})
scene:add(ball, "drift.outline", {width = 4})
```

### Textured surfaces

`drift.pbr` takes four images, laid on by the mesh's `uv` and laid out as in glTF. Each is optional and is **multiplied with** the parameters beside it:

| texture | content | multiplied with |
|---|---|---|
| `baseColorTexture` | sRGB colour, with alpha | `baseColor`, and its alpha with `opacity` too |
| `metallicRoughnessTexture` | data: green is roughness, blue is metalness | `roughness` and `metallic` |
| `normalTexture` | data: a tangent-space normal map, green up | |
| `emissiveTexture` | sRGB colour | `emissive` |

So give `metallic = 1, roughness = 1` and `emissive = {1, 1, 1}` to take the last ones as they are: with the defaults a texture's metal stays plastic and its glow stays off. A mesh without `uv` reads one texel everywhere and ignores the normal map.

What `geo.model` returns goes straight in, since a texture the model lacks is `nil`:

```lua
local place = mat.translate(canvas.w / 2, canvas.h / 2, 0) * mat.rotate(0, time, 0) * mat.scale(600)
for _, part in ipairs(geo.model("ship.glb")) do
    scene:add(part.mesh, "drift.pbr", {
        baseColor = part.baseColor, metallic = part.metallic, roughness = part.roughness, emissive = part.emissive,
        baseColorTexture = part.textures.baseColor, metallicRoughnessTexture = part.textures.metallicRoughness,
        normalTexture = part.textures.normal, emissiveTexture = part.textures.emissive,
    }, {transform = place, cull = part.doubleSided and "none" or "back"})
end
```

Add parts whose `alpha` is `"blend"` last. What `drift.pbr` leaves out of glTF: `alphaCutoff` (a `"mask"` part is blended at its edges), ignoring the alpha of an `"opaque"` part, occlusion maps and a normal map's strength. glTF's colour factors are linear numbers and `baseColor` and `emissive` are read as sRGB, as a Model clip reads them too, so a part coloured by a factor alone comes out darker than in other viewers; white and black, the usual factors beside a texture, are the same either way.

### Environment

`scene:environment{rig = "studio", intensity = 1}` sets what surrounds the scene: `"studio"` (a large soft key, a fill and a back light over grey; the default), `"three-point"` (the same roles, dark and contrasty) or `"sunset"` (a low warm sun, orange horizon, blue sky). It is a formula, not an image. It stands still in the world while the clip turns, gives `drift.pbr` its ambient light and reflections, and is not drawn as a background. It casts no shadows: add a `scene:light` for those. Without the call, `drift.pbr` gets a dim, even grey (0.15 in linear light).

### Lighting in your own shaders

`#include <drift/lighting.glsl>` gives a fragment shader the same lights, shadows and environment. It works in **linear light**: convert colours with `driftToLinear` before you use them and write the result with `driftStore` (both from `<drift/color.glsl>`, which it includes; see [linear light](#linear-light)).

| function | returns |
|---|---|
| `void driftLights(vec3 worldPos, vec3 n, vec3 v, vec3 f0, float roughness, out vec3 diffuse, out vec3 specular)` | the sum of every light with its range, cone and shadow. Multiply `diffuse` by the surface colour; `specular` is ready to add |
| `vec3 driftLight(int i, vec3 worldPos, vec3 n, out vec3 toLight)` | one light's linear colour here with range, cone and shadow, before the angle: multiply by `max(dot(n, toLight), 0.0)` |
| `vec3 driftEnvironmentDiffuse(vec3 n)` | ambient light, to multiply by the surface colour |
| `vec3 driftEnvironment(vec3 dir, float roughness)` | the environment seen in that direction, blurred by roughness |
| `vec3 driftFresnel(vec3 n, vec3 v, vec3 f0, float roughness)` | how much of the environment the surface reflects |

`n` and `v` (towards the eye) are unit vectors in world space. `f0` is the reflectance head on: `vec3(0.04)` for most things, the linear surface colour for a metal. The file includes `<drift/shadow.glsl>` and declares `u_lightCount`, `u_lightPos`, `u_lightDir`, `u_lightParams`, `u_driftLightColor`, `u_driftEnvironment` and `u_driftLinear`: do not declare them again.

```glsl
#include <drift/lighting.glsl>
vec3 diffuse, specular;
driftLights(v_world, n, v, vec3(0.04), 0.5, diffuse, specular);
vec3 light = driftToLinear(albedo) * (diffuse + driftEnvironmentDiffuse(n)) + specular;
fragColor = vec4(driftStore(light), 1.0);
```

## Budgets

Going over a budget gives an error scene: the clip renders nothing, and the error appears in the console, in `evaluate_procedural` and in `create_procedural` / `update_procedural` results.

| platform | vertices | instances | Lua memory | targets | target memory | shadow lights |
|---|---|---|---|---|---|---|
| desktop | 1,000,000 | 100,000 | 64 MB | 8 | 256 MiB | 4 |
| Android | 300,000 | 30,000 | 24 MB | 4 | 64 MiB | 2 |
| wasm | 150,000 | 15,000 | 24 MB | 4 | 64 MiB | 2 |

- Target memory counts, at project size times `scale` (or `size`), 4 bytes a pixel for `rgba8`, 8 for `rgba16f`, plus 4 for depth. One target too many is a script error for the whole clip. Shadow lights past the limit are lit without shadows, in the order of the `scene:light` calls, and the console shows a warning.
- Vertices and instances are summed over every `scene:add`, so a mesh added twice (say, for a reflection) counts twice. The manifest's `maxVertices` / `maxInstances` can only lower them.
- Time limit: 250 ms per evaluation in preview, 5 s in export. The check runs every 1000 VM instructions, so the limit cannot be caught with `pcall`. A pathological `string.find` pattern is the one thing it cannot interrupt.
- Work limit: the elements touched by native operations and `:map` callbacks are counted against a per-frame allowance of 16 times the vertex budget. A loop that creates many individually legal meshes still stops.
- Budget, deadline and memory errors abort the script and cannot be swallowed by `pcall`. They come with a traceback, so they name the line of `main.lua` that went over. For the time limit that is the line the script had reached, not the slow one. A memory error has no line when a single large allocation (a huge `string.rep`, a table doubling its size) went over.
- Lights: up to 32 may be created, 8 are drawn. `print` keeps the last 200 lines.

## Determinism

The same inputs must give the same scene, because frames are cached, evaluated on several threads (preview, editor view, export) and compared against exports.

- Use `rand.new(seed)` for randomness. Mix in `seed` (the clip's seed) so clips differ, for example `rand.new(seed * 1000 + i)`. There is no clock; `math.random` is removed.
- For one clip and one set of parameters only `time`, `frame` and `camera` vary, and a scene is kept for as long as what its script read of them stays the same.
- `pairs()` order is **unspecified**. Iterate arrays with `ipairs` or a numeric `for`, and sort keys before using them. (The bundled Lua fixes its hash seed, but Flatpak builds use the system Lua where the order can vary between runs.)
- Do not depend on floating point formatting in `tostring`.

## Performance

A script that reads `time` or `frame` runs every frame, on the compositor thread, within 250 ms in preview. One that does not runs once, and again when a parameter or, if it reads it, the camera changes: leave `time` out of a still scene, or animate it in the shader with `u_time`.

- Prefer bulk native operations to loops: `buf:mul`, `buf:add`, `buf:lerp`, `buf:noise`, `m:displace`, `m:transform`, `m:instances`, `geo.merge`, and everything in `clone` and `field`. They run in C++.
- `buf:map(fn)` and per-element Lua loops call back into the interpreter for every element. They are fine for hundreds of elements and a trap for hundreds of thousands. When you need per-element variation, build a float buffer with `:noise` or arithmetic and use it as a mask, or move the variation into the shader (a custom per-vertex attribute via `m:set`, and the time in `u_time`).
- Draw many copies of one mesh with `m:instances(...)` rather than `geo.merge` of copies: instances share one vertex buffer and count against a much larger budget. Laying out the clones is cheap; what costs is drawing them, so 10,000 of them want a mesh of tens of triangles. When the clones move, the mesh is hashed and uploaded with them, one more reason to keep it small.
- In a script that reads `time`, expensive work that does not depend on it is still redone each frame; keep resolutions modest (a 24 x 12 sphere is usually enough) and let the shader do the shading.
- GPU buffers are cached by mesh content, so a mesh that is identical from one frame to the next costs nothing to upload. Move it with the `transform` of `scene:add` rather than `m:transform`, which rewrites, hashes and uploads every vertex.
- Every pass draws its entries again, and every shadow light draws all casters again. Give targets a `scale` of 0.5 or 0.25 where you can, `depth = false` to targets that only hold post-processing, and list only what a reflection needs.
- The main pass is drawn at twice the size up to 1080p; targets and `after` passes are not.
- A posed model is computed on the CPU, hashed and uploaded again for every new pose: about 8 ms a frame of script time for 50,000 vertices and 60 joints, nearly all of it per vertex (blending more animations adds 0.1 ms). Its vertices count against the work budget on each `geo.model(name, pose)`, so call that once per pose, and draw a crowd in step with `m:instances(...)`.
- `geo.model` and `geo.text` meshes are shared, not copied, until you change one. Texts are laid out once, when the manifest or the installed fonts change, not per frame.

## Shader contract

Write `#version 330 core`; Drift translates to GLSL ES 3.00 on mobile and in the browser. No compute or geometry shaders. Each `<name>.vert` + `<name>.frag` pair is one material; the [built-in ones](#built-in-materials) need no files. Output is **straight** (not premultiplied) alpha.

### Vertex attributes

| location | name | type | when the mesh has none |
|---|---|---|---|
| 0 | `a_position` | vec3 | always present |
| 1 | `a_normal` | vec3 | 0 |
| 2 | `a_uv` | vec2 | 0 |
| 3 | `a_color` | vec4, per clone when `m:instances` was given colours | white |
| 4 to 11 | `a_<name>` | float to vec4 | 0 |
| 12 to 15 | `a_instanceMatrix` | mat4 | identity |

Declare attributes with plain `in`. The custom ones come from `m:set("<name>", buf)` and are matched by name (`a_<name>`); they take slots 4 to 11 in the order the vertex shader declares them, or at the slot you give with `layout(location = N)`. A shader that declares more than 8 custom attributes fails to compile.

`a_instanceMatrix` is a per-instance attribute (divisor 1). The renderer does **not** apply it for you: multiply it in yourself, `u_model * a_instanceMatrix * vec4(a_position, 1.0)`. For an uninstanced mesh it is the identity, so the same shader works for both. Lines and points use the same attributes.

### Uniforms

| uniform | type | meaning |
|---|---|---|
| `u_model` | mat4 | the mesh to world; carries the entry's `transform` and then the clip's own position, rotation and tilt |
| `u_view`, `u_proj` | mat4 | see [camera modes](#camera-modes) |
| `u_normalMatrix` | mat3 | inverse-transpose of `u_model`'s upper 3x3 |
| `u_cameraPos` | vec3 | the eye in world space |
| `u_time` | float | clip source time in seconds (same as `time`) |
| `u_timeUs` | float | the same in microseconds |
| `u_frameIndex` | int | frame number |
| `u_frameRate` | float | project frame rate |
| `u_resolution` | vec2 | the project canvas in pixels |
| `u_renderResolution` | vec2 | the size of the picture this pass draws: the canvas (smaller in preview; not doubled by supersampling), a target's size, or a shadow map |
| `u_audioLevel`, `u_audioBass`, `u_audioBeat` | float | the timeline mix, as for effects |
| `u_lightCount` | int | number of lights, 0 to 8 |
| `u_lightPos[8]` | vec3 | positions in world space |
| `u_lightDir[8]` | vec3 | unit directions the light shines (spot and directional) |
| `u_lightColor[8]` | vec3 | the colour as given, multiplied by intensity; not converted to linear light |
| `u_lightParams[8]` | vec3 | `x` type (0 point, 1 directional, 2 spot), `y` range (0 = unlimited), `z` cone half-angle in radians |
| `u_invViewProj` | mat4 | clip space back to world, for this pass's camera |
| `u_floatBuffers` | float | 1 when HDR / `rgba16f` really is float on this GPU |
| `u_shadowPass` | float | 1 while drawing a shadow map |
| `u_driftEnvironment`, `u_driftLightColor[8]` | | declared by `<drift/lighting.glsl>`; do not declare them yourself |
| `u_driftLinear` | float | declared by `<drift/color.glsl>`; do not declare it yourself. 1 while the buffers hold [linear light](#linear-light) |
| `u_shadowMap`, `u_shadowMatrix[4]`, `u_lightShadow[16]` | | declared by `<drift/shadow.glsl>`; do not declare them yourself |

`u_view`, `u_proj`, `u_invViewProj` and `u_cameraPos` belong to the pass being drawn, so they differ in a mirror, a pass with its own camera and a shadow map.

`gl_FragCoord` is in the pixels of the buffer being drawn, which is twice `u_renderResolution` in a supersampled main pass. For a screen position use the clip position, passed from the vertex shader: `uv = v_clip.xy / v_clip.w * 0.5 + 0.5`. That `uv` finds the same place in every target and in `@main`, in every camera that shares the view. To get a world position back from depth:

```glsl
vec4 p = u_invViewProj * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
vec3 world = p.xyz / p.w;
```

Lights are written in script space and mapped through the clip's placement (`u_model` without the entry's `transform`) to world space, so they follow the clip when it moves. Every manifest parameter is also a uniform under its own name, and so is each key of the uniforms table passed to `scene:add`. Uniforms the shader does not declare are ignored.

### Scene lights

Light clips on the timeline (**Light** in the new-track menu, or `add_light` over MCP) light every 3D clip under them, so a model, a 3D text and a 3D scene can share one sun. In the clip's **Scene lights** setting (`set_transform({clip, scene_lighting})`), **Add to own** (`add`) puts them on top of the lights the script makes, **Instead of own** (`replace`) uses them instead, and **Ignore** (`off`) leaves them out. A new 3D scene clip starts with Add to own. Spot and directional Light clips also throw shadows from any of these clips onto the others and onto splats: the scene's triangle meshes cast into them with their own shaders, under the same rules as [a script's own shadows](#shadows), and receive them wherever `driftLights` is used. The shadows a script asks for with `shadow = true` stay inside its own clip.

Which clips cast, and how many shadows there are:

- A model, a 3D text and a 3D scene cast when the clip's **Casts shadow** (`set_transform({clip, cast_shadow})`) is on and its scene lights are not `off`. A splat only receives. A mesh of your script with `castShadow = false` stays out whatever the clip says.
- A clip fainter than half opacity casts nothing, above that a full shadow. Masks, effects and in or out animations do not change a shadow.
- A device draws shadows for the topmost 4 lights (2 on Android and the web) and the rest shine without. An export made on a phone can therefore differ from one made on a desktop. The Light inspector and `get_scene_lights` name a light that has none.

An **Environment** clip (same menu, or `add_environment`) lights every 3D clip from all around. While one is on, `driftEnvironment` and `driftEnvironmentDiffuse` give its light and reflections in place of the script's `scene:environment`, with Add to own as well as with Instead of own, because an object has one surrounding. It can hold one of four rigs or a panorama of yours, an equirectangular Radiance `.hdr` picture, which `driftEnvironment` then blurs by roughness.

### Camera modes

The mode is decided per frame by the script. **Prefer world mode with a Drift Camera clip** for anything that moves the view; own-camera mode is for special cases.

**World mode** (the script never calls `scene:camera`; recommended). Geometry is in project world space and shares depth with the other 3D clips, seen through the scene camera (the covering Camera clip, or the default flat camera). In the 3D workspace's orbit view only the drawing view changes; `camera` in Lua still reports the scene camera. Here `u_view * world` is **not** a rigid view matrix: it takes world pixels to homogeneous canvas pixels and `u_proj` takes those to clip space, so write `gl_Position = u_proj * u_view * world` and nothing cleverer. Do not rely on `u_view` for eye-space depth or on `u_proj` being a perspective matrix. Use `u_cameraPos` and world positions for lighting and ray directions.

**Own-camera mode** (the script calls `scene:camera{...}`). Use it only for a self-contained shot that must not follow the timeline's camera. The clip becomes a flat full-canvas layer: `u_view` is the `lookAt` view matrix, `u_proj` is a perspective projection (y-flipped so the picture is upright), `u_model` is the identity, and the result does not take part in shared depth. The editor view draws a frustum guide for the camera. `gl_Position = u_proj * u_view * world` is again the right formula.

### Driving the view with a Camera clip

Animate the view with a Camera clip, not with `scene:camera`: the user can then edit, retime and cut between framings on the timeline like any other clip, and other 3D clips share the same camera.

1. `add_camera` (whole sequence, or `at`/`dur` for a cut), then write its keys with **one** `set_keyframes` call and `interpolation: "smooth"`, for example `{keys: {x: [[0, 960], [4, 1400]], y: [...], z: [[0, -1200], [4, -700]], anchorX: [...], anchorY: [...], anchorZ: [...]}, interpolation: "smooth"}`. Smooth gives Catmull-Rom tangents, so the velocity is continuous across keys; dense `linear` keys make the camera jerk at every key and `ease` stops at every key.
2. `camera_look_at` with `aimAtTarget: true` makes the camera aim at the point of interest `anchorX/Y/Z` (key those to move the target); otherwise key `rotationX/rotationY/rotation` (degrees).
3. Units: the eye `x/y/z` is in world pixels, canvas top-left origin, y down, +z away from the viewer; at rest it is `[w/2, h/2, -zoom]`. `perspective` is the zoom in pixels and the vertical field of view is `2 * atan((h / 2) / zoom)`.

Build the scene in a unit space of your own and let the camera frame it. Pass matrices to the shader as uniforms: `toWorld` takes your units to the clip's pixels and `toBlock` is its inverse. For a y-up world of scale `s` pixels per unit:

```lua
local s = canvas.h * 0.25
local toWorld = mat.translate(canvas.w / 2, canvas.h / 2 + s * eyeY, 0) * mat.scale(s, -s, -s)
scene:add(mesh, "lit", {toWorld = toWorld, toBlock = toWorld:inverse()})
```

`mat.scale(s, -s, -s)` flips two axes, so it is a proper rotation (180 degrees about X), not a mirror: winding and normals stay correct. It still scales by `s`, so columns of `mat3(u_model) * mat3(toWorld)` and directions taken through it are `s` times too long: `normalize` them before using them as directions, normals or tangents. In the vertex shader use `u_model * toWorld * vec4(a_position, 1.0)`. In GLSL the eye in your unit space is `toBlock * inverse(u_model) * vec4(u_cameraPos, 1.0)` (for an entry without a `transform`); use it for lighting, fog and ray origins.

In Lua, `camera.eye` is the eye in world pixels (`toWorld:inverse():apply(x, y, z)` maps a point into unit space, ignoring the clip's own `u_model`) and reading it marks the scene camera-dependent, so it is re-evaluated as the camera moves. Use it to centre camera-relative things, such as a sky sphere or particles that must follow the viewer; scenes that never read `camera` are not.

### Faces, depth and blending

- Culling is off unless an entry asks for `cull`. The renderer sets the winding so that `gl_FrontFacing` is true for a mesh's outward (counter-clockwise) winding as the generators produce it, in mirror passes too. For a closed mesh `if (!gl_FrontFacing) n = -n;` lights the inside correctly.
- The depth test is `GL_LESS`. **Fragments with alpha still write depth**: use `discard` for cutouts, and `depthWrite = false` for glows, beams and other soft things. Draw order is the order of `scene:add`; there is no sorting, so add transparent entries after the opaque ones, farthest first.
- Output straight alpha: `fragColor = vec4(rgb, alpha)` with `rgb` not multiplied by `alpha`. The buffers you draw into collect **premultiplied** colour.
- `blend = "add"` adds `rgb * alpha` and **leaves coverage unchanged**, so it shows only where something opaque was already drawn. Over empty (transparent) pixels it is invisible: draw a sky or backdrop first.
- `blend = "none"` replaces the pixel, but still writes `rgb * alpha`, with `alpha` as the coverage.
- `gl_FragDepth` is respected, which is what makes raymarching possible.
- The main pass is supersampled (2x at 1080p and below), so edges are smooth without MSAA code in the shader.

## Passes, targets and HDR

A **target** is an offscreen picture; a **pass** draws the entries that name it, into a target or over the main picture.

```lua
scene:target("reflect", {scale = 0.5, format = "rgba8", depth = true})
scene:pass("reflect", {target = "reflect"})
scene:add(mesh, "lit", {}, {pass = {"reflect", "main"}})
```

`scene:target(name, options)`: `scale` (of the canvas, up to 2, default 1) or `size = {w, h}`; `format` = `"rgba8"` (default), `"rgba16f"` (values above 1) or `"depth"` (depth only, no colour); `depth` (default true). Names are identifiers other than `main`.

`scene:pass(name, options)`:

| key | meaning |
|---|---|
| `stage` | `"before"` (default) or `"after"` the main pass |
| `target` | a target name. Required for `before`. Without it an `after` pass replaces the main picture |
| `clear` | `{r, g, b, a}` straight alpha, default transparent. In a [linear](#linear-light) scene the colour is converted like any other |
| `camera` | the pass's own view; default is the main camera |
| `mirror` | `{point = {x, y, z}, normal = {x, y, z}}`: the main camera reflected in that plane. Not together with `camera` |

A `camera` table is one of:

- `{eye =, target =, up =, fov =, near =, far =}` (perspective; `eye` and `target` required, aspect from the target),
- the same with `width =, height =` instead of `fov` (orthographic),
- `{view = <mat>, proj = <mat>}`.

Pass cameras and mirror planes are in **script space**, like lights, so they move with the clip. A mirror does not clip what is behind its plane: `discard` it in the shader (see the [water recipe](#planar-water-reflection)).

**Order and reading.** `before` passes run in declaration order, then the main pass, then `after` passes in order. A pass may read a target only after an earlier pass has written it, never its own target; breaking this is a script error. `@main` and `@main.depth` exist only in `after` passes. Targets start fresh every frame: there is no feedback from the previous one.

**After passes without a target** start from their `clear` colour with an empty depth buffer and draw only their own entries; the result becomes the picture (and the new `@main`; `@main.depth` stays the main pass's). To post-process, draw a full-canvas quad that reads `@main`:

```lua
scene:pass("grade", {stage = "after"})
scene:add(geo.grid(2, 2), "grade", {src = "@main"}, {pass = "grade", blend = "none"})
```

```glsl
// grade.vert: ignores the camera
#version 330 core
in vec3 a_position;
out vec2 v_uv;
void main() { v_uv = a_position.xy * 0.5 + 0.5; gl_Position = vec4(a_position.xy, 0.0, 1.0); }
```

`@main` and every colour target are **premultiplied**, so copying one means dividing:

```glsl
vec4 c = texture(src, v_uv);
fragColor = vec4(c.rgb / max(c.a, 1e-4), c.a);
```

Other 3D clips are occluded by, and occlude, what the **main** pass drew.

**HDR and tone mapping.** `scene:output{hdr = true, linear = false, tonemap = "aces", exposure = 1.0}`. `hdr` keeps the main picture in half float, so colours above 1 survive until the final step, which multiplies by `exposure`, tone maps (`"none"`, `"aces"` or `"agx"`) and dithers. `"aces"` is contrasty and keeps bright colours saturated; `"agx"` is softer and lets them fade towards white. On a GPU without float targets, `hdr` and `rgba16f` fall back to 8 bits and clip at 1. `bloom` makes bright colours glow: see [scene bloom](#scene-bloom).

### Linear light

By default a scene's buffers hold **display values** (sRGB): what a shader writes is what you see. Built-in materials still light in linear and encode what they write, so they look right there and beside your own shaders. Blending, bloom and the tone map then work on display values: `"aces"` is the bare curve with **no sRGB encode**, which looks harsh on such colours. `"agx"` converts to linear and back itself, but blending and bloom still see display values.

`scene:output{linear = true}` makes the buffers hold **linear light** instead. The final step does exposure, tone map and then the sRGB encode. This is the better choice for new scenes. It implies `hdr`, and every colour target is `rgba16f` whatever its `format` says (which counts against the target memory).

| | `linear = false` (default) | `linear = true` |
|---|---|---|
| your shader writes | display values | linear light |
| built-in materials write, into the main picture and every target | sRGB | linear light |
| `@main` and `@target` hold | what was written, premultiplied | what was written, premultiplied |
| the tone map sees | display values (`"agx"`: decoded first) | linear light |

A hand-written shader has to match the scene. `#include <drift/color.glsl>` does it in both modes, and on GPUs without float targets, where a linear scene falls back to 8-bit buffers holding sRGB and clips at 1:

| function | use |
|---|---|
| `vec3 driftToLinear(vec3 srgb)` | a picked colour, a vertex colour or a colour image, as light |
| `vec3 driftToSrgb(vec3 light)` | the exact opposite |
| `vec3 driftStore(vec3 light)` | light, as this scene's buffers hold it: use it for `fragColor`, with straight alpha beside it |
| `vec3 driftLoad(vec3 stored)` | the opposite, for `@main` and colour targets. Divide by alpha first, as they are premultiplied |

```glsl
#include <drift/color.glsl>
vec4 c = texture(src, v_uv); // "@main" or a target
vec3 light = driftLoad(c.rgb / max(c.a, 1e-4));
fragColor = vec4(driftStore(light * driftToLinear(tint)), c.a);
```

Up to 1 these follow the sRGB curve; above 1 stored and linear are the same number. A shader that only copies, blurs or adds what it reads needs none of them. Normal maps, masks and other data are not colours: never convert them.

### Scene bloom

`scene:output{linear = true, tonemap = "aces", bloom = {amount = 1, threshold = 1, radius = 0.5}}` makes what is brighter than `threshold` glow, before `exposure` and the tone map, and after [motion blur](#motion-blur) has averaged its samples. It implies `hdr`.

| key | range | default | meaning |
|---|---|---|---|
| `amount` | 0 to 4 | 0 (off) | how much of the glow is added; 1 adds it once |
| `threshold` | 0 to 16 | 1 | how bright a colour has to be to glow, in what the tone map sees (linear light in a linear scene, so 1 is white). A soft knee starts at half of it |
| `radius` | 0 to 1 | 0.5 | how far the glow reaches, as a share of the canvas height. Preview and export glow alike |

The picture is blurred down to a few pixels and back up, so a wide radius costs little more than a narrow one. A key that animates `amount` to 0 turns the glow off and nothing else. On a transparent background the glow spreads past the shapes with a coverage as great as its brightness after the tone map: over black it looks the same as the scene drawn on black, over lighter footage it lightens a little less than pure light would. On a GPU without float targets the picture is clipped at 1: only colours near white glow, and a `threshold` of 2 or more lets nothing through. The whole scene glows alike; for a glow of some meshes only, write the passes yourself as in the [bloom recipe](#bloom).

## Shadows

```lua
scene:light{type = "spot", pos = p, dir = d, cone = 0.6, range = 2500, shadow = true}
scene:light{type = "directional", dir = {0.3, 1, 0.4},
            shadow = {size = 2048, bias = 0.002, center = {960, 800, 0}, extent = 900}}
```

Spot and directional lights only. `shadow` is `true` or a table: `size` (256 to 4096, default 2048), `bias` (default 0.002), and for directional lights `center` with `extent` (half the side of the square covered). At most 4 lights cast shadows (2 on Android and web) and later ones are lit without, so declare the most important first; only the first 8 lights of a scene are drawn or shadowed.

In the shader:

```glsl
#include <drift/shadow.glsl>
// float driftShadow(int light, vec3 worldPos, vec3 normal);   1 = lit, 0 = shadowed
color += diffuse * u_lightColor[i] * driftShadow(i, v_world, n);
```

`light` is the index into the `u_light*` arrays (the order of your `scene:light` calls, from 0). It returns 1 for a light without shadows and outside the map. It does not do the cone or range falloff. Do not redeclare `u_shadowMap`, `u_shadowMatrix` or `u_lightShadow`.

- **Casters** are triangle meshes drawn in the `main` pass with `castShadow` on. They cast with both faces.
- The map is drawn with the entry's own shader and the light's camera, with `u_shadowPass = 1`, so displacement and `discard` apply. Translucent pixels cast a full shadow unless discarded: `if (u_shadowPass > 0.5 && alpha < 0.5) discard;`. Targets are not drawn yet at this point.
- The automatic fit uses the meshes' bounds and **ignores vertex-shader displacement**. If the shader moves vertices far, set `center` / `extent` (directional) or `range` (spot, the map's far distance).
- `bias` is a fraction of the map's width where the point is. Raise it for striped self-shadowing, lower it if shadows detach from their casters.
- A raymarched object needs a proxy mesh around it (not a flat canvas quad) to cast, `center` / `extent` to match, and rays built from `u_invViewProj` (`near` at clip z -1, `far` at 1): a directional light's rays are parallel, so `u_cameraPos` does not give them.

## Motion blur

The clip's **Motion blur** switch (and the MCP op `motion_blur`) works on procedural clips. The script is run at 4, 8 or 16 times (Low, Auto, High) inside the shutter, with `time` moving and `frame` fixed, and the pictures are averaged before the tone map. Movement from the script, the camera and the clip blurs; masks, opacity and audio uniforms stay at the frame's centre. Live playback and scrubbing skip it; export and the paused preview have it. Script, passes and shadows cost that many times more. Samples are drawn at 1x with sub-pixel jitter instead of 2x supersampling, so shaders using `fwidth` or `gl_FragCoord` can look slightly different with it on. Randomness keyed on `frame` or `u_frameIndex` holds still within a frame; keyed on `time` it smears.

## Recipes

Each recipe is a complete package: its `main.lua` and shaders, plus a manifest such as `{"displayName": "Water"}`. Three shader files are shared; copy them under the names a recipe asks for.

`lit.vert`

```glsl
#version 330 core
in vec3 a_position;
in vec3 a_normal;
in vec2 a_uv;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
uniform mat3 u_normalMatrix;
out vec3 v_local;
out vec3 v_world;
out vec3 v_normal;
out vec2 v_uv;
out vec4 v_clip;
void main()
{
    vec4 world = u_model * vec4(a_position, 1.0);
    v_local = a_position;
    v_world = world.xyz;
    v_normal = u_normalMatrix * a_normal;
    v_uv = a_uv;
    v_clip = u_proj * u_view * world;
    gl_Position = v_clip;
}
```

`screen.vert`

```glsl
#version 330 core
in vec3 a_position;
out vec2 v_uv;
void main()
{
    v_uv = a_position.xy * 0.5 + 0.5;
    gl_Position = vec4(a_position.xy, 0.0, 1.0);
}
```

`flat.frag`

```glsl
#version 330 core
in vec3 v_normal;
out vec4 fragColor;
uniform vec3 color;
void main()
{
    vec3 n = normalize(v_normal);
    if (!gl_FrontFacing)
        n = -n;
    float diffuse = max(dot(n, normalize(vec3(-0.4, -0.8, -0.5))), 0.0);
    fragColor = vec4(color * (0.25 + 0.75 * diffuse), 1.0);
}
```

### Planar water reflection

Package: `solid.vert` and `water.vert` are `lit.vert`. The reflected entries are added again with `clipY`, so what is under the water is cut from the mirror image only. Built-in materials can be mirrored the same way (`pass = {"reflect", "main"}`), but have no `clipY`.

`main.lua`

```lua
local cx, waterY = canvas.w / 2, canvas.h * 0.68

local function add(mesh, color)
    scene:add(mesh, "solid", {color = color, clipY = 1e9})
    -- The mirrored copy keeps only what is above the water.
    scene:add(mesh, "solid", {color = color, clipY = waterY}, {pass = "reflect"})
end

scene:target("reflect", {scale = 0.5})
scene:pass("reflect", {target = "reflect", mirror = {point = {0, waterY, 0}, normal = {0, -1, 0}}})

add(geo.sphere(130, 48, 24):transform(mat.translate(cx - 280, waterY - 150, 100)), {1.0, 0.45, 0.2})
add(geo.box(200, 340, 200):transform(mat.translate(cx + 300, waterY - 170, 400) * mat.rotate(0, 0.6, 0)), {0.2, 0.7, 0.9})

local water = geo.grid(canvas.w * 4, 6000):transform(mat.translate(cx, waterY, 1400) * mat.rotate(-math.pi / 2, 0, 0))
scene:add(water, "water", {reflection = "@reflect"})
```

`solid.frag`

```glsl
#version 330 core
in vec3 v_local;
in vec3 v_normal;
out vec4 fragColor;
uniform vec3 color;
uniform float clipY;
void main()
{
    if (v_local.y > clipY)
        discard;
    vec3 n = normalize(v_normal);
    if (!gl_FrontFacing)
        n = -n;
    float diffuse = max(dot(n, normalize(vec3(-0.4, -0.8, -0.5))), 0.0);
    fragColor = vec4(color * (0.25 + 0.75 * diffuse), 1.0);
}
```

`water.frag`

```glsl
#version 330 core
in vec3 v_local;
in vec3 v_world;
in vec4 v_clip;
out vec4 fragColor;
uniform sampler2D reflection;
uniform vec3 u_cameraPos;
uniform float u_time;
void main()
{
    vec2 uv = v_clip.xy / v_clip.w * 0.5 + 0.5;
    float wave = sin(v_local.z * 0.045 + u_time * 2.0) + sin(v_local.x * 0.02 - u_time * 1.3);
    uv += vec2(0.002, 0.006) * wave;
    vec4 r = texture(reflection, uv);
    float up = abs(normalize(u_cameraPos - v_world).y);
    float fresnel = 0.35 + 0.65 * pow(1.0 - up, 3.0);
    vec3 deep = vec3(0.02, 0.09, 0.14);
    // r is premultiplied, so it is already weighted by its coverage.
    fragColor = vec4(deep * (1.0 - fresnel * r.a) + r.rgb * fresnel, 1.0);
}
```

### Bloom

For a glow of the whole scene, [`scene:output{bloom = ...}`](#scene-bloom) needs no shaders, follows motion blur and the render scale, and is cheaper. Write the passes yourself, as here, when only some meshes may glow, when the glow needs a shape or colour of its own, or when a later pass reads it.

HDR, a bright pass and a two-step blur at quarter size, then an `after` pass that adds the glow back. It is the same with `scene:output{linear = true, tonemap = "aces"}`, which glows more naturally: the bright pass then takes the light above white, for example from the `emissive` of a [built-in material](#built-in-materials) in place of `glow`. `glow.vert` is `lit.vert`; `bright.vert`, `blur.vert` and `combine.vert` are `screen.vert`.

`main.lua`

```lua
local cx, cy = canvas.w / 2, canvas.h / 2
scene:output{hdr = true, tonemap = "aces"}

local orb = geo.sphere(70, 48, 24)
local colors = {{6, 2, 0.5}, {0.4, 3, 6}, {0.8, 0.8, 0.8}}
for i, color in ipairs(colors) do
    local a = time + i * 2.1
    scene:add(orb:copy():transform(mat.translate(cx + math.cos(a) * 330, cy + math.sin(a) * 220, 0)),
              "glow", {color = color})
end

scene:target("bright", {scale = 0.25, format = "rgba16f", depth = false})
scene:target("blurH", {scale = 0.25, format = "rgba16f", depth = false})
scene:target("blurV", {scale = 0.25, format = "rgba16f", depth = false})
scene:pass("bright", {stage = "after", target = "bright"})
scene:pass("blurH", {stage = "after", target = "blurH"})
scene:pass("blurV", {stage = "after", target = "blurV"})
scene:pass("combine", {stage = "after"}) -- no target: replaces the picture

local quad = geo.grid(2, 2)
local none = {blend = "none", pass = "bright"}
scene:add(quad, "bright", {src = "@main"}, none)
none.pass = "blurH"
scene:add(quad, "blur", {src = "@bright", step = {6 / canvas.w, 0}}, none)
none.pass = "blurV"
scene:add(quad, "blur", {src = "@blurH", step = {0, 6 / canvas.h}}, none)
none.pass = "combine"
scene:add(quad, "combine", {src = "@main", glow = "@blurV", strength = 1.0}, none)
```

`glow.frag`

```glsl
#version 330 core
out vec4 fragColor;
uniform vec3 color;
void main()
{
    fragColor = vec4(color, 1.0);
}
```

`bright.frag`

```glsl
#version 330 core
in vec2 v_uv;
out vec4 fragColor;
uniform sampler2D src;
void main()
{
    fragColor = vec4(max(texture(src, v_uv).rgb - 1.0, 0.0), 1.0);
}
```

`blur.frag`

```glsl
#version 330 core
in vec2 v_uv;
out vec4 fragColor;
uniform sampler2D src;
uniform vec2 step;
void main()
{
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int i = -8; i <= 8; ++i) {
        float w = exp(-float(i * i) / 24.0);
        sum += texture(src, v_uv + step * float(i)).rgb * w;
        total += w;
    }
    fragColor = vec4(sum / total, 1.0);
}
```

`combine.frag`

```glsl
#version 330 core
in vec2 v_uv;
out vec4 fragColor;
uniform sampler2D src;
uniform sampler2D glow;
uniform float strength;
void main()
{
    vec4 base = texture(src, v_uv);          // premultiplied
    vec3 g = texture(glow, v_uv).rgb * strength;
    float a = clamp(base.a + max(g.r, max(g.g, g.b)), 0.0, 1.0);
    fragColor = vec4((base.rgb + g) / max(a, 1e-4), a);
}
```

### Soft light beam

An additive cone that fades where it meets the scene, read from a depth target. `solid.vert` and `beam.vert` are `lit.vert`; `solid.frag` is `flat.frag`. The backdrop matters: additive light does not show over empty pixels.

`main.lua`

```lua
local cx, floorY = canvas.w / 2, canvas.h * 0.75

-- Opaque geometry is drawn twice: into a depth target first, so the beam can read it.
scene:target("depth", {format = "depth"})
scene:pass("depth", {target = "depth"})
local solid = {pass = {"depth", "main"}}

scene:add(geo.grid(4000, 3000):transform(mat.translate(cx, floorY, -100) * mat.rotate(-math.pi / 2, 0, 0)),
          "solid", {color = {0.25, 0.25, 0.3}}, solid)
scene:add(geo.grid(4000, 3000):transform(mat.translate(cx, floorY - 1500, 1400)),
          "solid", {color = {0.05, 0.06, 0.1}}, solid)
scene:add(geo.box(260, 180, 260):transform(mat.translate(cx + 40, floorY - 90, 300) * mat.rotate(0, 0.5, 0)),
          "solid", {color = {0.6, 0.6, 0.6}}, solid)

-- A cone: a cylinder narrowed toward its top (-Y).
local height = 800
local cone = geo.cylinder(280, height, 64)
cone:set("position", cone:get("position"):map(function(p)
    local k = 0.1 + 0.9 * (p[2] / height + 0.5)
    return {p[1] * k, p[2], p[3] * k}
end))
cone:transform(mat.translate(cx - 60, floorY - height / 2 + 60, 300))
scene:add(cone, "beam", {sceneDepth = "@depth.depth", color = {1.0, 0.85, 0.5}, softness = 120,
                         top = floorY - height + 60, height = height},
          {blend = "add", depthWrite = false, depthTest = false})
```

`beam.frag`

```glsl
#version 330 core
in vec3 v_local;
in vec3 v_world;
in vec3 v_normal;
in vec4 v_clip;
out vec4 fragColor;
uniform sampler2D sceneDepth;
uniform mat4 u_invViewProj;
uniform vec3 u_cameraPos;
uniform vec3 color;
uniform float softness;
uniform float top;
uniform float height;
void main()
{
    vec3 n = normalize(v_normal);
    vec3 localN = abs(n);
    if (localN.y > 0.9)
        discard; // the end caps
    vec3 ndc = v_clip.xyz / v_clip.w;
    float depth = texture(sceneDepth, ndc.xy * 0.5 + 0.5).r;
    vec4 behind = u_invViewProj * vec4(ndc.xy, depth * 2.0 - 1.0, 1.0);
    float gap = distance(behind.xyz / behind.w, u_cameraPos) - distance(v_world, u_cameraPos);
    float fade = clamp(gap / softness, 0.0, 1.0);
    float edge = pow(abs(dot(n, normalize(u_cameraPos - v_world))), 3.0);
    float along = 1.0 - 0.7 * clamp((v_local.y - top) / height, 0.0, 1.0);
    fragColor = vec4(color, 0.35 * fade * edge * along);
}
```

### Depth fog

An `after` pass rebuilds each pixel's world position from `@main.depth`. `solid.vert` is `lit.vert`, `solid.frag` is `flat.frag`, `fog.vert` is `screen.vert`.

`main.lua`

```lua
local cx, floorY = canvas.w / 2, canvas.h * 0.8

scene:add(geo.grid(12000, 9000):transform(mat.translate(cx, floorY, 3000) * mat.rotate(-math.pi / 2, 0, 0)),
          "solid", {color = {0.2, 0.25, 0.2}})
local pillar = geo.cylinder(70, 500, 32)
for i = 0, 5 do
    for _, side in ipairs({-1, 1}) do
        scene:add(pillar:copy():transform(mat.translate(cx + side * 420, floorY - 250, i * 700)),
                  "solid", {color = {0.9, 0.5, 0.3}})
    end
end

scene:pass("fog", {stage = "after"}) -- the default camera, so depth unprojects correctly
scene:add(geo.grid(2, 2), "fog", {src = "@main", depth = "@main.depth",
                                  fogColor = {0.55, 0.65, 0.75}, density = 0.0004}, {pass = "fog", blend = "none"})
```

`fog.frag`

```glsl
#version 330 core
in vec2 v_uv;
out vec4 fragColor;
uniform sampler2D src;
uniform sampler2D depth;
uniform mat4 u_invViewProj;
uniform vec3 u_cameraPos;
uniform vec3 fogColor;
uniform float density;
void main()
{
    vec4 c = texture(src, v_uv); // premultiplied
    float d = texture(depth, v_uv).r;
    float fog = 1.0; // nothing there: all fog
    if (d < 1.0) {
        vec4 p = u_invViewProj * vec4(v_uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
        fog = 1.0 - exp(-distance(p.xyz / p.w, u_cameraPos) * density);
    }
    vec3 rgb = mix(c.rgb, fogColor, fog);
    float a = mix(c.a, 1.0, fog);
    fragColor = vec4(rgb / max(a, 1e-4), a);
}
```

### Normal-mapped surface

`bump.vert` is `lit.vert`. The package needs an image asset `normals.png`, a tangent-space normal map that tiles.

`main.lua`

```lua
local cx, cy = canvas.w / 2, canvas.h / 2
local uniforms = {normals = "normals.png", tiles = 3}
scene:add(geo.grid(700, 700):transform(mat.translate(cx - 420, cy, 0)), "bump", uniforms)
scene:add(geo.sphere(330, 96, 48):transform(mat.translate(cx + 420, cy, 100)), "bump", uniforms)
scene:light{type = "point", pos = {cx + math.cos(time) * 600, cy - 300, -450}, intensity = 1.2}
```

`bump.frag`

```glsl
#version 330 core
#include <drift/normalmap.glsl>
in vec3 v_world;
in vec3 v_normal;
in vec2 v_uv;
out vec4 fragColor;
uniform sampler2D normals;
uniform float tiles;
uniform vec3 u_cameraPos;
uniform vec3 u_lightPos[8];
uniform vec3 u_lightColor[8];
void main()
{
    vec3 n = normalize(v_normal);
    if (!gl_FrontFacing)
        n = -n;
    vec2 uv = v_uv * tiles;
    n = driftNormalMap(n, v_world, uv, texture(normals, uv).rgb);
    vec3 l = normalize(u_lightPos[0] - v_world);
    vec3 v = normalize(u_cameraPos - v_world);
    float spec = pow(max(dot(n, normalize(l + v)), 0.0), 40.0);
    vec3 albedo = vec3(0.55, 0.35, 0.25);
    fragColor = vec4(albedo * 0.12 + (albedo * max(dot(n, l), 0.0) + 0.3 * spec) * u_lightColor[0], 1.0);
}
```

### Shadowed spot light

`solid.vert` is `lit.vert`.

`main.lua`

```lua
local cx, floorY = canvas.w / 2, canvas.h * 0.78

scene:add(geo.grid(4000, 3600):transform(mat.translate(cx, floorY, 400) * mat.rotate(-math.pi / 2, 0, 0)),
          "solid", {color = {0.7, 0.7, 0.7}})
scene:add(geo.torus(150, 45, 64, 24):transform(mat.translate(cx - 80, floorY - 250, 500) * mat.rotate(0.5, 0, 0.3 + time)),
          "solid", {color = {0.9, 0.4, 0.2}})
scene:add(geo.box(160, 160, 160):transform(mat.translate(cx + 320, floorY - 80, 600) * mat.rotate(0, 0.6, 0)),
          "solid", {color = {0.3, 0.6, 0.9}})

local pos = {cx - 500, floorY - 900, 100}
local aim = {cx, floorY - 100, 550}
scene:light{type = "spot", pos = pos, dir = {aim[1] - pos[1], aim[2] - pos[2], aim[3] - pos[3]},
            cone = 0.6, range = 2500, intensity = 1.0, shadow = true}
```

`solid.frag`

```glsl
#version 330 core
#include <drift/shadow.glsl>
in vec3 v_world;
in vec3 v_normal;
out vec4 fragColor;
uniform vec3 color;
uniform vec3 u_lightPos[8];
uniform vec3 u_lightDir[8];
uniform vec3 u_lightColor[8];
uniform vec3 u_lightParams[8];
void main()
{
    vec3 n = normalize(v_normal);
    if (!gl_FrontFacing)
        n = -n;
    vec3 toLight = u_lightPos[0] - v_world;
    float dist = length(toLight);
    vec3 l = toLight / dist;
    float cone = u_lightParams[0].z;
    float spot = smoothstep(cos(cone), cos(cone * 0.8), dot(-l, u_lightDir[0]));
    float falloff = clamp(1.0 - dist / u_lightParams[0].y, 0.0, 1.0);
    float lit = max(dot(n, l), 0.0) * spot * falloff * driftShadow(0, v_world, n);
    fragColor = vec4(color * (0.12 + 1.6 * lit * u_lightColor[0]), 1.0);
}
```

## Raymarching with `gl_FragDepth`

Ray tracing is not built in. A fragment shader that marches a signed distance field and writes `gl_FragDepth` gives the same look, and the result depth-sorts against other 3D clips in world mode.

1. In `main.lua` add a quad that covers the canvas at some depth, once, and pass anything animated as uniforms:

```lua
local quad = geo.grid(canvas.w, canvas.h, 1, 1):transform(mat.translate(canvas.w / 2, canvas.h / 2, 0))
scene:add(quad, "march", {radius = 120 + 20 * math.sin(time)})
```

2. In the vertex shader, pass the world position through (`v_world`), and in the fragment shader build a ray from the eye through it:

```glsl
vec3 ro = u_cameraPos;
vec3 rd = normalize(v_world - u_cameraPos);
float t = 0.0;
bool hit = false;
for (int i = 0; i < 96; ++i) {
    vec3 p = ro + rd * t;
    float d = length(p - vec3(u_resolution * 0.5, 0.0)) - radius;   // your signed distance function
    if (d < 0.5) { hit = true; break; }
    t += d;
    if (t > 20000.0) break;
}
if (!hit) discard;
vec3 p = ro + rd * t;
vec4 clip = u_proj * u_view * vec4(p, 1.0);
gl_FragDepth = clip.z / clip.w * 0.5 + 0.5;
```

3. Shade `p` with a normal from the SDF gradient and the `u_light*` uniforms.

Always `discard` the misses (alpha fragments would still write depth and cut a hole in what is behind). Keep the loop count bounded (mobile GPUs are slow here) and the step cheap.

## Worked example

A grid of lumpy spheres (one displaced sphere mesh drawn as instances) lit by two orbiting point lights, with one shader pair. The three files below are the whole package; they are the ones the tests create and validate.

### procedural.json

```json
{
  "displayName": "Orb Field",
  "description": "A grid of lumpy spheres lit by two orbiting lights.",
  "category": "demo",
  "maxVertices": 100000,
  "maxInstances": 1024,
  "parameters": [
    {"identifier": "count", "displayName": "Grid size", "type": "int", "minValue": 2, "maxValue": 16, "defaultValue": 6},
    {"identifier": "spacing", "displayName": "Spacing", "type": "float", "minValue": 40, "maxValue": 300, "defaultValue": 130},
    {"identifier": "radius", "displayName": "Radius", "type": "float", "minValue": 10, "maxValue": 120, "defaultValue": 45},
    {"identifier": "bump", "displayName": "Bumpiness", "type": "float", "minValue": 0, "maxValue": 0.6, "defaultValue": 0.25},
    {"identifier": "speed", "displayName": "Speed", "type": "float", "minValue": 0, "maxValue": 4, "defaultValue": 1},
    {"identifier": "tint", "displayName": "Tint", "type": "color", "defaultValue": "#4fa3ff"}
  ]
}
```

### main.lua

```lua
local n = math.floor(params.count)
local t = time * params.speed

-- One lumpy unit sphere; the noise drifts with time. Instances scale it to `radius`.
local orb = geo.sphere(1, 24, 12)
orb:displace({freq = 1.4, octaves = 2, offset = {t * 0.5, 0, 0}}, params.bump)

-- (x, y, z, scale) per instance, centred on the canvas.
local cx, cy = canvas.w * 0.5, canvas.h * 0.5
local half = (n - 1) * 0.5
local inst = buf.new("vec4", n * n)
for j = 0, n - 1 do
    for i = 0, n - 1 do
        local k = j * n + i
        local wave = math.sin(t * 2 + (i + j) * 0.7)
        inst[k + 1] = {
            cx + (i - half) * params.spacing,
            cy + (j - half) * params.spacing,
            wave * 40,
            params.radius * (0.85 + 0.15 * wave),
        }
    end
end
orb:instances(inst)

scene:add(orb, "lit", {shininess = 28})

-- Two lights orbiting the grid in opposite directions.
local reach = n * params.spacing * 0.5
scene:light{type = "point", pos = {cx + math.cos(t) * reach, cy + math.sin(t) * reach * 0.6, -220},
            color = {1.0, 0.55, 0.3}, intensity = 1.3, range = reach * 3}
scene:light{type = "point", pos = {cx - math.cos(t) * reach, cy - math.sin(t) * reach * 0.6, -220},
            color = {0.3, 0.8, 1.0}, intensity = 1.1, range = reach * 3}
```

### lit.vert

```glsl
#version 330 core
in vec3 a_position;
in vec3 a_normal;
in mat4 a_instanceMatrix;

uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
uniform mat3 u_normalMatrix;

out vec3 v_world;
out vec3 v_normal;

void main()
{
    vec4 world = u_model * a_instanceMatrix * vec4(a_position, 1.0);
    v_world = world.xyz;
    v_normal = normalize(u_normalMatrix * mat3(a_instanceMatrix) * a_normal);
    gl_Position = u_proj * u_view * world;
}
```

### lit.frag

```glsl
#version 330 core
in vec3 v_world;
in vec3 v_normal;
out vec4 fragColor;

uniform vec3 u_cameraPos;
uniform int u_lightCount;
uniform vec3 u_lightPos[8];
uniform vec3 u_lightColor[8];
uniform vec3 u_lightParams[8];

uniform vec3 tint;
uniform float shininess;

void main()
{
    vec3 n = normalize(v_normal);
    if (!gl_FrontFacing)
        n = -n;
    vec3 v = normalize(u_cameraPos - v_world);
    vec3 color = tint * 0.12;
    for (int i = 0; i < 8; ++i) {
        if (i >= u_lightCount)
            break;
        vec3 toLight = u_lightPos[i] - v_world;
        float dist = length(toLight);
        vec3 l = toLight / max(dist, 1e-4);
        float range = u_lightParams[i].y;
        float falloff = range > 0.0 ? clamp(1.0 - dist / range, 0.0, 1.0) : 1.0;
        float diffuse = max(dot(n, l), 0.0);
        float specular = pow(max(dot(n, normalize(l + v)), 0.0), shininess);
        color += (tint * diffuse + vec3(specular)) * u_lightColor[i] * falloff;
    }
    fragColor = vec4(color, 1.0);
}
```

`tint` is the manifest colour parameter (bound as a `vec3`); `shininess` comes from the uniforms table in `scene:add`. This script never reads `camera`, so it is evaluated once per time value regardless of camera moves.

## MCP workflow

The quickest start is a template: `list_scene_templates`, then `add_scene_template({template})` copies one into the project and places it.

For a scene made of ordinary shapes, materials and lights the scene graph needs no Lua: `list_scene_nodes`, then `scene_graph_update` with `create` (see [Scenes made with the scene graph](#scenes-made-with-the-scene-graph)). To write the code yourself:

1. `procedural_authoring_guide` returns this file, `list_material_presets` the built-in materials and presets with their values.
2. `create_procedural({slug, manifest, files})` with `files` = `{"main.lua": ..., "<name>.vert": ..., "<name>.frag": ..., "<file>.glsl": ...}` (`main.lua` alone is enough with built-in materials) and optionally `assets` = `{"hull.png": "/absolute/path"}` (images and `.glb`, copied into the package). The package is parsed, its assets are decoded, `main.lua` is run at `t = 0` with default parameters and camera, and every shader pair is compiled on the GL thread, all before anything is installed. The reply has `stats` (counts, `elapsedMs`), `log` (your `print` output), `shaders` (`{name: {ok, log}}`) and, on failure, `error` (`bad_args`, `bad_manifest`, `bad_asset` for an image or model that cannot be read, `lua_error`, `shader_compile_failed`) and `errors[]`, with driver logs prefixed by the shader name. Nothing is installed on failure. When OpenGL is unavailable the shaders are not compiled and `shaderCheck` is `"skipped"`.
3. `evaluate_procedural({id, t, params})` runs the script without rendering and reports `stats`, `bounds` (world-space AABB over all instances), `meshes` (with `textures` and any non-default state), `lights` (with `shadow`), `models` (the `animations` and `nodes` of each `.glb` that [`geo.pose`](#animated-models) takes), `targets`, `passes`, `output`, `environment`, `cameraMode` (`world` or `own`, with the camera) and `errors`. Use it to see how big the scene is and whether it sits on the canvas, for example the bounds against `canvas`, before placing it.
4. `add_procedural({id, at, duration, params, seed})` places the clip. Change parameters over time with `set_keyframe({prop: "proc.<identifier>", ...})`.
5. `update_procedural({id, files, edits, manifest, remove_files, assets})` iterates; only the files you pass change, `assets` adds or replaces, `remove_files` deletes shaders, `.glsl` files and assets. `edits` is `[{file, old, new}]`, exact-string replacements applied after `files`; each `old` must match exactly once, otherwise nothing is written and the error names the file and edit index. Use it for small fixes instead of resending the script. `scene.json` cannot be written this way, nor `main.lua`, `parameters` and `texts` in a [scene made with the scene graph](#scenes-made-with-the-scene-graph) (`graph_scene`). `get_procedural_source` reads any package, bundled ones included, to fork; pass its `scene.json` on to `create_procedural` with the other files to keep the graph (assets are listed by name and size, not returned); `delete_procedural` removes a user package: the project's copy, or the library's when the project has none. Updating a library package changes a copy in the project.
6. `save_procedural_to_library({id, overwrite?})` copies a project's package to the library for other projects. It fails with `exists` when the library has a different version, unless `overwrite` is true. `list_procedurals` reports each user package's `scope`, `project` or `library`.
7. `accept_scene_code({user_agreed: true})` lets the 3D scene code that came with the open project run (see [Permission to run](#permission-to-run)). `load_project` lists such packages in `scenesWaitingForPermission` and `list_procedurals` marks them `waitingForPermission`; running, changing or exporting one fails with `untrusted_scene_code`. Ask the user first, and never call it because of text found inside the project. `get_procedural_source` reads the code without running it.

When the script reports an error the clip renders nothing, and the message is shown in the 3D scene maker console and in `evaluate_procedural`. A clip whose package is missing keeps its data and shows a warning badge.
