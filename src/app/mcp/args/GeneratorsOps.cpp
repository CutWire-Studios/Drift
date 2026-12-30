#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/GeneratorsArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::json_schema<drift::mcp::AddGeneratorArgs>
{
    schema id{.description = "Kind or preset id from list_generators"};
    schema at{.description = "Start seconds (default: playhead)"};
    schema track{.description = "Optional destination graphic track; omitted picks or creates one"};
    schema duration{.description = "Clip length in seconds (default depends on the kind)"};
    schema seed{.description = "Random seed for noise and particles"};
    schema name{.description = "Clip name"};
    schema params{.description = "Starting param values by key, e.g. {\"color\": \"#ff0000\", \"emitter.x\": 0.3}"};
};

template <>
struct glz::json_schema<drift::mcp::SetGeneratorArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema params{.description = "Param values by key"};
    schema seed{.description = "Random seed"};
};

namespace drift::mcp {

void addGeneratorsOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opListGenerators>({
        .name = "list_generators",
        .toolbox = "generators",
        .when = "See the built-in generator clips and presets",
        .description = "Returns {generators:[{id, name, category, description, defaultDuration, params:[{key, label, type, "
                       "min, max, default, options?, alpha?}]}], presets:[{id, name, kind, duration, params?}]}. Kinds: gen.solid, gen.transparent, gen.gradient, "
                       "gen.noise, gen.bars, gen.grid, gen.checker, gen.countdown, gen.particles. A preset is a kind with "
                       "starting params (particles.confetti, .fireworks, .sparks, .snow, .rain, .smoke, .magicdust, .bubbles); "
                       "its params are what it has already decided, so read them before overriding one — .fireworks "
                       "sets rainbow, which colours itself over colorStart/colorMid/colorEnd. "
                       "Enum params take the option's index, bool params 0/1 or true/false, colours \"#rrggbb\" or "
                       "\"#rrggbbaa\" — eight digits are always alpha-last, never Qt's \"#aarrggbb\", and the "
                       "opacity is kept only by params the reply marks alpha:true. A value that is not a colour "
                       "fails bad_args. Point params take either [x, y] or the two keys \"<key>.x\" "
                       "and \"<key>.y\".",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAddGenerator>({
        .name = "add_generator",
        .toolbox = "generators",
        .when = "Place a solid, transparent, gradient, noise, test pattern, countdown or particle clip",
        .description = "Add a generator clip on a graphic track, creating one when needed; it fills the canvas (resize it "
                       "like any clip) and works in preview and export. A transparent generator draws nothing by itself "
                       "and can host effects. id is a kind or preset id from list_generators. "
                       "params sets starting values and set_keyframe on proc.<key> animates them (colours, gradient angle "
                       "and offset, noise offset and speed, the particle emitter position as proc.emitter.x / proc.emitter.y). "
                       "A countdown draws its number with the clip's text style (set_text). Particles are simulated from the "
                       "clip start with a fixed step, so a scrub and an export show the same frame; seed changes the "
                       "randomness. A moving emitter follows a tracker through the ordinary tracking tools on the clip. "
                       "Returns {id, track, index, kind}.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetGenerator>({
        .name = "set_generator",
        .toolbox = "generators",
        .when = "Change a generator or procedural clip's params",
        .description = "Set static param values on a generator clip or an add_procedural clip (not keyframes - use "
                       "set_keyframe with proc.<key> for animation). params is keyed like add_generator's, against the "
                       "kind's schema from list_generators or the package's from list_procedurals; the seed is set with "
                       "seed. One undo step per param.",
    }));
}

} // namespace drift::mcp
