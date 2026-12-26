#include "app/mcp/tools/McpCatalog.h"
#include "app/mcp/args/McpOpRegistry.h"
#include "app/mcp/protocol/McpJson.h"

#include "core/project/Project.h"
#include "core/shapes/ShapeStyle.h"

#include <QHash>
#include <QSet>

#include <algorithm>

namespace drift::mcp {
namespace {

struct Op {
    const char *name;
    const char *toolbox;
    const char *when;
    const char *description;
    QJsonObject schema;
    bool readOnly = false;
    bool destructive = false;
    bool idempotent = false;
};

const QList<Op> &ops()
{
    static const QList<Op> k = [] {
        QList<Op> all;
        for (const RegisteredOp &op : registeredOps())
            all.append(Op{op.spec.name, op.spec.toolbox, op.spec.when, op.spec.description, op.schema,
                          op.spec.readOnly, op.spec.destructive, op.spec.idempotent});
        return all;
    }();
    return k;
}

QJsonObject opTool(const Op &op)
{
    return toolDef(QString::fromUtf8(op.name),
                   QStringLiteral("When: %1. %2").arg(QString::fromUtf8(op.when),
                                                      QString::fromUtf8(op.description)),
                   op.schema,
                   toolAnnotations(op.readOnly, op.destructive, op.idempotent));
}

QJsonArray endpointList()
{
    QJsonArray endpoints;
    endpoints.append(QStringLiteral("/mcp"));
    for (const QString &name : toolboxNames()) {
        if (name != QStringLiteral("mcp"))
            endpoints.append(QStringLiteral("/mcp/") + name);
    }
    return endpoints;
}

const QHash<QString, int> &opIndex()
{
    static const QHash<QString, int> k = [] {
        QHash<QString, int> h;
        const QList<Op> &all = ops();
        for (int i = 0; i < all.size(); ++i)
            h.insert(QString::fromUtf8(all.at(i).name), i);
        return h;
    }();
    return k;
}

bool g_headlessOps = false;

// list_files is for an agent that has no filesystem of its own, only MCP: a container's files are
// reachable through nothing else. The editor has native file dialogs and the agent beside it has
// its own file tools, so in a window it stays out of the catalog — an approved exception to GUI
// and MCP parity. import_url is listed everywhere: a remote agent may hold only a URL to its media.
bool headlessOnly(const Op &op)
{
    return qstrcmp(op.name, "list_files") == 0;
}

bool opVisible(const Op &op)
{
    return g_headlessOps || !headlessOnly(op);
}

const Op *findOp(const QString &name)
{
    const int i = opIndex().value(canonicalOp(name), -1);
    if (i < 0 || !opVisible(ops().at(i)))
        return nullptr;
    return &ops().at(i);
}

QString matchKey(const QString &s)
{
    QString k = s.trimmed().toLower();
    k.replace(QLatin1Char('-'), QLatin1Char('_'));
    k.replace(QLatin1Char(' '), QLatin1Char('_'));
    k.replace(QLatin1Char('.'), QLatin1Char('_'));
    return k;
}

int levenshtein(const QString &a, const QString &b)
{
    QList<int> prev(b.size() + 1);
    QList<int> cur(b.size() + 1);
    for (int j = 0; j <= b.size(); ++j)
        prev[j] = j;
    for (int i = 1; i <= a.size(); ++i) {
        cur[0] = i;
        for (int j = 1; j <= b.size(); ++j) {
            const int cost = a.at(i - 1) == b.at(j - 1) ? 0 : 1;
            cur[j] = qMin(qMin(prev[j] + 1, cur[j - 1] + 1), prev[j - 1] + cost);
        }
        prev.swap(cur);
    }
    return prev[b.size()];
}

} // namespace

// market_download was renamed market_install; the old name still works but is not listed.
QString canonicalOp(const QString &name)
{
    return name == QLatin1String("market_download") ? QStringLiteral("market_install") : name;
}

QStringList toolboxNames()
{
    return {QStringLiteral("media"),     QStringLiteral("timeline"), QStringLiteral("canvas"),
            QStringLiteral("playback"),  QStringLiteral("text"),     QStringLiteral("effects"),
            QStringLiteral("project"),   QStringLiteral("keyframes"), QStringLiteral("speed"),
            QStringLiteral("ui"),        QStringLiteral("shapes"),   QStringLiteral("motion"),
            QStringLiteral("model3d"),   QStringLiteral("subtitles"), QStringLiteral("segmentation"), QStringLiteral("ai"),
            QStringLiteral("audio"),     QStringLiteral("scene"),    QStringLiteral("multicam"),
            QStringLiteral("market"),    QStringLiteral("transcript"), QStringLiteral("voice"),
            QStringLiteral("procedural"), QStringLiteral("generators")};
}

QStringList undoExemptOps()
{
    static const QStringList k = {
        QStringLiteral("import_media"),        QStringLiteral("import_media_bytes"),
        QStringLiteral("import_url"),
        QStringLiteral("market_install"),      QStringLiteral("market_download"),
        QStringLiteral("market_cancel_download"), QStringLiteral("market_retry_download"),
        QStringLiteral("market_open"),
        QStringLiteral("seek"),                QStringLiteral("seek_keyframe"),
        QStringLiteral("play"),
        QStringLiteral("open_composite"),      QStringLiteral("close_timeline"),
        QStringLiteral("flatten_composite"),
        QStringLiteral("pause"),               QStringLiteral("undo"),
        QStringLiteral("redo"),                QStringLiteral("undo_to"),
        QStringLiteral("take_snapshot"),       QStringLiteral("restore_snapshot"),
        QStringLiteral("clear_history"),       QStringLiteral("set_history_limit"),
        QStringLiteral("set_overlap"),         QStringLiteral("set_ripple"),
        QStringLiteral("set_snap"),            QStringLiteral("set_loop_work_area"),
        QStringLiteral("export_video"),
        QStringLiteral("export_chapters"),     QStringLiteral("queue_chapter_exports"),
        QStringLiteral("save_project"),        QStringLiteral("quit_instance"),
        QStringLiteral("save_project_as_folder"),
        QStringLiteral("clear_cache"),         QStringLiteral("set_performance"),
        QStringLiteral("clear_storage"),
        QStringLiteral("create_proxies"),      QStringLiteral("remove_proxies"),
        QStringLiteral("cancel_proxies"),
        // Range bakes: a cache outside the project.
        QStringLiteral("bake_range"), QStringLiteral("rebake"), QStringLiteral("delete_bake"), QStringLiteral("cancel_bake"),
        QStringLiteral("set_theme"),        QStringLiteral("set_preview_view"),
        QStringLiteral("set_shortcut"),        QStringLiteral("reset_shortcuts"),
        QStringLiteral("export_theme"),        QStringLiteral("import_theme"),
        QStringLiteral("select_theme"),
        QStringLiteral("set_beat_layers"),     QStringLiteral("detect_beats"),
        QStringLiteral("analyze_rhythm"),
        QStringLiteral("list_speed_curve"),    QStringLiteral("list_fade_curve"),
        QStringLiteral("install_addon"),       QStringLiteral("cancel_addon_install"),
        QStringLiteral("install_addons"),     QStringLiteral("save_title_template"),
        QStringLiteral("create_effect"),       QStringLiteral("update_effect"),
        QStringLiteral("delete_effect"),       QStringLiteral("export_effect"),
        QStringLiteral("create_procedural"),   QStringLiteral("update_procedural"),
        QStringLiteral("delete_procedural"),   QStringLiteral("save_procedural_to_library"),
        QStringLiteral("scene_graph_update"),  QStringLiteral("scene_to_script"),
        QStringLiteral("accept_scene_code"),
        QStringLiteral("set_acceleration"),    QStringLiteral("switch_angle"),
        QStringLiteral("end_multicam"),
        // Background work and stored analysis: nothing on the timeline changes.
        QStringLiteral("transcribe"),          QStringLiteral("diarize"),
        QStringLiteral("cancel_job"),          QStringLiteral("tts_generate"),
        QStringLiteral("sfx_generate"),        QStringLiteral("local_tts_status"),
        QStringLiteral("add_voice"),           QStringLiteral("rename_voice"),
        QStringLiteral("remove_voice"),        QStringLiteral("voiceover_from_subtitles"),
        // Media Repair: a session-only file list and files written outside the project.
        QStringLiteral("repair_add_file"),     QStringLiteral("repair_remove_file"),
        QStringLiteral("repair_set_reference"), QStringLiteral("repair_scan"),
        QStringLiteral("repair_export_frames"), QStringLiteral("repair_rebuild"),
        QStringLiteral("repair_trim"),
        // Saved with the project but kept out of undo, as the panel keeps it.
        QStringLiteral("set_teleprompter"),
        // Preset stores live on disk, outside the project and its history.
        QStringLiteral("rename_user_text_preset"),      QStringLiteral("delete_user_text_preset"),
        QStringLiteral("export_user_text_preset"),      QStringLiteral("import_user_text_preset"),
        QStringLiteral("rename_text_animation_preset"), QStringLiteral("delete_text_animation_preset"),
        QStringLiteral("export_text_animation_preset"),
        QStringLiteral("import_effect"),                QStringLiteral("rename_effect_preset"),
        QStringLiteral("delete_effect_preset"),         QStringLiteral("export_effect_preset"),
        QStringLiteral("import_effect_preset"),
    };
    return k;
}

QStringList selectionBasedOps()
{
    static const QStringList k = {
        QStringLiteral("separate_audio"), QStringLiteral("unlink_audio"), QStringLiteral("link_clips"),
        QStringLiteral("merge_clips"),    QStringLiteral("align_clip_left"),
        QStringLiteral("align_clip_right"), QStringLiteral("copy_selection"),
        QStringLiteral("cut_selection"),  QStringLiteral("make_composite"), QStringLiteral("dissolve_composite"),
    };
    return k;
}

QString agentGuideText()
{
    return QStringLiteral(
        "Drift MCP agent guide\n"
        "\n"
        "Workflow:\n"
        "1. Call catalog on POST /mcp (homepage), or search({q}) to find an op by keyword.\n"
        "2. Call toolbox({name}) or toolbox({ops:[…]}) for JSON schemas.\n"
        "3. Call apply({ops:[{tool, args}, …]}) to run one or many mutations in one undo step.\n"
        "4. Call inspect({clips:true, detail:true}) for clip UUIDs, effect stacks, mask/fade/speed, "
        "subtitle cues, face-track/stabilize fields, and job state. inspect always reports "
        "selection:{track,index,clip} (omitted when nothing is selected) and "
        "undo:{can,canRedo,depth,index,hash}. inspect({clips:true,cues:true}) adds subtitleCues without "
        "the rest of detail.\n"
        "5. To see the footage: activity() finds where things happen, frames() renders a contact\n"
        "   sheet of distinct moments, capture() gives one full-size still.\n"
        "\n"
        "Pinned endpoints (/mcp/media, /mcp/timeline, …) list toolbox ops directly. "
        "catalog, toolbox, search, and apply are only on /mcp; inspect, capture, frames, and activity work on both. "
        "Toolbox ops may also be called by name directly on /mcp instead of through apply, but only "
        "apply gives you one undo step for a batch.\n"
        "\n"
        "Batches: a big batch in one apply call is fine (and is one undo step); do not split it up to be\n"
        "careful. For animation paths use set_keyframes (many keys, many props, one op; interpolation\n"
        "\"smooth\" gives continuous velocity) rather than one set_keyframe per key.\n"
        "\n"        "Conventions:\n"
        "- Times are seconds. Track index 0 is the top lane.\n"
        "- Identify clips by UUID from inspect({clips:true}); track+index are positional and shift as\n"
        "  tracks and clips move. Clip-ref ops need one or the other — they never fall back to the\n"
        "  selection.\n"
        "- Clip overlap is off by default (place/move snap to the next gap; the reply reports\n"
        "  requested vs placed).\n"
        "- An op that changes the timeline adds geometry:[{id,track,start,dur,in,out}], the final\n"
        "  place of every clip it moved, trimmed or created (ripple followers and split pieces too),\n"
        "  and removed_clips:[ids], so no inspect is needed after it. A batch lists them once, on the\n"
        "  apply reply. Over 100 rows: geometry_truncated, geometry_total.\n"
        "- Every op returns {ok:true, …} or {ok:false, error:<code>, detail:<text>}. Codes: bad_args,\n"
        "  not_found, type_mismatch (also: wrong clip kind for the op), unknown_op, unknown_toolbox,\n"
        "  wrong_endpoint, wrong_toolbox, apply_failed, dry_run_failed, import_failed, import_timeout, export_busy,\n"
        "  export_failed, export_timeout, capture_failed, conflict, unsupported (no vector renderer\n"
        "  in this build), market_unavailable, market_error, rate_limited, app_too_old, quota_exceeded,\n"
        "  install_timeout, download_failed,\n"
        "  exists, in_use, not_user_effect, bad_manifest, shader_compile_failed, io_error.\n"
        "- apply is not atomic: on failure the ops before it stay applied; done lists only those.\n"
        "  apply({ops, atomic:true}) puts the project back instead (rolled_back:true); it refuses ops\n"
        "  that reach outside the project. apply({ops, dry_run:true}) runs nothing and lists problems.\n"
        "- Args of every op and homepage tool are read strictly against the schema: a wrong type, an\n"
        "  unknown key, a missing required key, a bad enum value or a number out of range is\n"
        "  bad_args, with the key named in detail.\n"
        "  Numbers are rounded to 3 dp except fps/pos.\n"
        "\n"
        "Selection-based ops take no clip argument and act on the current selection — call\n"
        "select_clip or select_clips first: separate_audio, unlink_audio, link_clips, merge_clips,\n"
        "align_clip_left, align_clip_right, copy_selection, cut_selection.\n"
        "merge_clips joins two abutting cuts of the same media, or any 2+ subtitle clips on one\n"
        "track (gaps allowed); merge_clips({track}) merges every subtitle clip on that track.\n"
        "freeze_frame and paste_at_playhead are playhead-based, not selection-based — seek first.\n"
        "\n"
        "History is linear, like git without branches. list_history returns every version (index 0 =\n"
        "Origin) with a SHA-256 hash of that version's compact project JSON. undo_to({hash}) or\n"
        "undo_to({index}) jumps; the next edit discards redo. take_snapshot writes <hash>.drift, a\n"
        "project file without media; restore_snapshot loads a disk copy only if it has fallen off\n"
        "the stack (and resets Origin).\n"
        "\n"
        "Timelines: the main one plus one per composite (list_composites). new_timeline({name}) starts\n"
        "an empty one and opens it; every op, inspect included, then edits it until\n"
        "open_composite({main:true}) or close_timeline({sequence}). export_video renders only the main one.\n"
        "\n"
        "wait_idle({timeout, kinds?}) waits for all background work (probes, thumbnails, proxies,\n"
        "filmstrips, waveforms and every job below) and returns {idle, waited, busy?, suspended?}.\n"
        "Call it directly, not inside apply.\n"
        "Async jobs return {started:true} immediately. Poll these fields, all of which need\n"
        "inspect({detail:true}) except export:\n"
        "- export_video      -> export.{active,progress}      (or export_status)\n"
        "- package_project   -> jobs.package.{active,progress}\n"
        "- generate_subtitles-> jobs.subtitleGen.{active,progress,status}\n"
        "- detect_scenes     -> jobs.sceneDetect.{active,progress,status}\n"
        "- set_clip_reverse  -> jobs.reverseRender.{active,progress,status}\n"
        "- create_proxies    -> proxy_status (queue and per-asset state; not under jobs)\n"
        "- bake_range, rebake -> list_bakes (busy, queued; progress on the baking row) or wait_idle({kinds:[\"bake\"]})\n"
        "- market_install    -> jobs.downloads.{active,byKind} (every download, addons and updates included),\n"
        "  or market_downloads for per-job status\n"
        "- transcribe, diarize, tts_generate, sfx_generate, add_voice, voiceover_from_subtitles return {job_id}: poll get_job({id});\n"
        "  inspect({detail:true}).jobs.list shows recent ones, finished included.\n"
        "jobs.* keys exist only while a job runs. Segmentation, denoise, and face detection report\n"
        "through the app's status only; re-read inspect({clips:true,detail:true}) and compare.\n"
        "\n"
        "Editing speech (transcript toolbox):\n"
        "1. transcribe({clip}) once per source; it survives every edit and undo.\n"
        "2. get_transcript({asset}) for a whole take in source seconds (compact lines), or\n"
        "   ({clip}) for what that clip plays on the timeline; view:\"words\" gives word indices.\n"
        "3. Cut with cut_words (fillers, retakes, slips), keep_ranges (one clip's EDL) or\n"
        "   assemble (best takes across sources). Cuts land between words with a de-click.\n"
        "4. Check each cut with get_waveform({image:true}) — it draws the words — and frames.\n"
        "\n"
        "Voice-overs the user records: set_teleprompter({script}) puts your script in the Teleprompter\n"
        "panel (saved with the project, not undoable). get_teleprompter first: replacing the user's own\n"
        "script needs replace:true, so ask before you do.\n"
        "\n"
        "Working to the music (audio toolbox):\n"
        "1. detect_beats({start, duration}) blocks and returns bpm, beats, downbeats and per-beat salience. The grid\n"
        "   comes from the music file (set_beat_source picks the clip; the default is the file with the most\n"
        "   audio on the audio tracks), is saved in the project, and follows the clips when they move or trim.\n"
        "   include_onsets:true adds the transients. detector says whether the beat-this-model addon or signal\n"
        "   processing found the beats; method:\"dsp\" skips the addons.\n"
        "2. analyze_rhythm({clip}) adds sections, drops, kick/snare/hat hits and the energy curve. If the grid is\n"
        "   wrong, correct_beats({shift, tempo_scale:0.5|2, add, remove, downbeat_shift, beats_per_bar}) fixes it;\n"
        "   corrections are undoable and survive re-analysis.\n"
        "3. set_beat_layers({grid:true}) turns those beats into snap targets, so place_clip,\n"
        "   move_clip and move_to_track magnet to the nearest beat within 150 ms from then on.\n"
        "4. split_on_beats and snap_clips_to_beats cut and quantise against the same grid;\n"
        "   bookmark_beats writes it into the project as markers.\n"
        "5. add_beat_markers({clip, every}) marks one music clip's beats without detect_beats;\n"
        "   auto_cut_to_beat({music, clips, beats_per_cut}) lays picture clips out so cuts land on beats.\n"
        "Beat times are timeline seconds. inspect({detail:true}).beats.stale only applies when no music clip\n"
        "exists and the grid was rendered from the mix (mode \"mix\").\n"
        "\n"
        "Listening to the mix (audio toolbox):\n"
        "1. audio_sheet({start, duration}) draws frames, hits, spectrogram, waveform, loudness and sync on one image.\n"
        "2. audio_measure gives LUFS, LRA, true peak, clipping and gaps; audio_events lists the hits and swells.\n"
        "3. audio_sync checks whether a sound lands on each cut and says by how many ms it misses; read its chance\n"
        "   figures before trusting a hit rate on dense music.\n"
        "4. With the audio.clap / audio.ast addons: audio_tag names the sections and the hits (z >= 2.5 is\n"
        "   believable, music mixes are guesses), audio_find locates a sound from the fixed vocabulary (an\n"
        "   unknown term lists the closest), audio_rank orders bin assets by it, audio_presence marks speech and\n"
        "   music. audio_sheet draws their sections and sound names when the addons are there.\n"
        "\n"
        "Custom effects (effects toolbox):\n"
        "1. effect_authoring_guide({kind}) for the manifest grammar, parameter types and time effects\n"
        "   (history, previousOutput: trails, echoes, temporal smoothing).\n"
        "2. get_effect_source on a bundled effect to fork it, or write one from scratch.\n"
        "3. create_effect({kind, slug, manifest, files}) — shaders are compiled first; fix and retry\n"
        "   on shader_compile_failed. The id (user.<slug>) lands in My Effects and works with\n"
        "   add_effect / add_transition / add_audio_effect straight away.\n"
        "4. update_effect to iterate, delete_effect to drop it, export_effect for a .driftfx.\n"
        "\n"
        "3D scenes from nodes, no code (procedural toolbox):\n"
        "0. list_scene_templates first: add_scene_template({template}) places a finished scene to change from there.\n"
        "1. list_scene_nodes for the types, then list_scene_nodes({type}) for the sockets of the ones you need.\n"
        "2. scene_graph_update({create:{slug, name}, ops:[add, connect, expose, ...]}); connect geometry, lights and\n"
        "   environment to the node called out. errors name the node to repair; published says if it is shown.\n"
        "3. add_procedural({id}) places it; set_keyframe on proc.<key> animates an exposed input.\n"
        "4. scene_graph_get to read it back; scene_graph_update({id, ops}) to change it. Use the Lua ops below\n"
        "   when no node does what you need: a script node takes Lua, scene_to_script gives up the graph.\n"
        "\n"
        "Procedural 3D (procedural toolbox):\n"
        "1. procedural_authoring_guide for the Lua API, the manifest and the shader contract.\n"
        "   Leave the script in world mode and move the view with add_camera + set_keyframes\n"
        "   (interpolation \"smooth\"); scene:camera is only for self-contained shots.\n"
        "   add_light lights this clip together with models and 3D text.\n"
        "2. create_procedural({slug, manifest, files:{\"main.lua\", \"<n>.vert\", \"<n>.frag\"}}) - the Lua is run and\n"
        "   the shaders compiled first; fix and retry on lua_error / shader_compile_failed.\n"
        "3. evaluate_procedural({id, t}) for counts, bounds, lights and print output; update_procedural to iterate\n"
        "   (edits:[{file, old, new}] patches a file without resending it).\n"
        "4. add_procedural({id}) places it; set_keyframe on proc.<key> animates a manifest param.\n"
        "   Packages are saved inside the project; save_procedural_to_library keeps one for other projects.\n"
        "\n"
        "Understanding the footage (scene toolbox):\n"
        "0. activity → frames → capture shows you the pictures before any scan: activity for\n"
        "   where content changes, frames for a labelled contact sheet, capture for one moment.\n"
        "1. detect_scenes({clip, with_objects:true}) starts a scan; poll\n"
        "   inspect({detail:true}).sceneDetect until active is false. A clip already scanned at\n"
        "   the same settings comes back {cached:true} straight away.\n"
        "2. describe_clip gives the one-call impression — shot count, pacing, what is in it.\n"
        "   list_scenes gives every shot, with timeline_start/timeline_end already mapped through\n"
        "   trim, speed and reverse so you can act on them directly.\n"
        "3. find_scenes({label}) searches EVERY scanned clip on the timeline, which is how you\n"
        "   gather material rather than inspect one clip at a time.\n"
        "4. split_on_scenes cuts a clip at its boundaries; bookmark_scenes marks them instead.\n"
        "Unlike beats this analysis is NOT transient: it describes the source file and is cached\n"
        "against that file's timestamp, so it survives edits, undo and reload. with_objects needs\n"
        "the object-model addon — ai_capabilities reports what is installed; list_addons /\n"
        "install_addon can install a missing model from the addon store.\n"
        "\n"
        "Finding media: import_media takes absolute paths only. Drift will not list folders. When\n"
        "the user gives a partial name, glob or search the host with YOUR own tools (find, ls,\n"
        "whatever the client exposes), then pass those absolute paths to import_media and confirm\n"
        "missing:[] is empty. Stock footage, Drift assets (3D models, Lottie, face props), sound effects and\n"
        "community add-ons (effects, looks, themes, templates) come from the market toolbox: market_status\n"
        "lists the sources, market_search finds items, market_preview shows one, and market_install({wait,\n"
        "place}) installs it and can drop it on the timeline in one call. market_downloads lists every\n"
        "transfer including add-on and update downloads.\n"
        "\n"
        "Titles and captions (text toolbox):\n"
        "1. list_text_presets, then add_text({text, preset}) or apply_text_preset on an existing\n"
        "   clip — a pack sets font, shading layers AND in/out/loop animation in one go.\n"
        "2. Refine: set_text({style}) for font/size/align/box/accent; apply_text_look for a one-click\n"
        "   look (neon, gradient, chrome…); add/set/remove/move/duplicate_text_layer to edit the\n"
        "   shading stack (fill/stroke/shadow/glow/extrude, each solid/gradient/texture/effect —\n"
        "   list_gradient_presets and list_text_effects give the ready-made paints).\n"
        "   For a finished multi-element look use list_title_templates, then insert_title_template.\n"
        "   set_text({style:{scroll:\"rollUp\"}}) rolls a text clip like credits over its duration.\n"
        "3. Motion: list_text_animations, then set_text_animation({which:in|out|loop, preset, …}).\n"
        "4. Keyframe text.<key> and text.layer.<id>.<field> with set_keyframe; capture to check.\n"
        "\n"
        "Shapes (shapes + canvas toolboxes):\n"
        "list_shapes → add_shape({shape}) → set_shape_style({style:{kind, layers|layer, cornerRadius,\n"
        "points, …}}); the same *_shape_layer ops as text edit its stack; keyframe shape.<key> and\n"
        "shape.layer.<id>.<field>. A fresh shape has layers \"fill\" and \"stroke\".\n"
        "Custom outlines: set_shape_style({style:{path:\"M 0 1 L 0.5 0 L 1 1 Z\"}}) draws any SVG path in the\n"
        "shape's 0..1 box (open sub-paths are lines; give them a stroke), and {kind:\"path\"} alone turns a\n"
        "preset into an editable path. Saved \"My shapes\" appear in list_shapes as user:<name> ids.\n"
        "\n"
        "Masks (canvas toolbox): set_mask replaces a clip's whole mask (lockAspect is kept when left out).\n"
        "use_as_mask({clips}) turns titles, shapes or footage into a live mask over the video track\n"
        "below, in one step: it returns {sequence, asset, mask_clip}, and open_composite({sequence}) edits what\n"
        "the mask shows. convert_clip_to_mask({clip}) turns one video or image clip into a luma matte.\n"
        "\n"
        "Long sessions and scripted rounds:\n"
        "- Every undo step holds full project snapshots, so a long round of batches fills memory and,\n"
        "  when history is saved with the project (set_history_limit({persist:true}); the default is the\n"
        "  session only), the saved file. Run batches that don't need their\n"
        "  own step as apply({ops, history:false}): it joins the newest step, whose hash changes, and\n"
        "  with no step to join it can't be undone. Cap history with set_history_limit({steps}) or free\n"
        "  it with clear_history({keep_last}) between rounds; history_stats and memory_stats show the cost.\n"
        "- With a step limit set, each new step can renumber list_history: keep hashes, not indices.\n"
        "- Decoded frames: clear_cache frees them; the frame cache cap is in Settings › Performance.\n"
        "- A stale bake still plays in the preview. export_video renders it live (bakes:\"fresh\", the default);\n"
        "  rebake({stale:true}) first if you want the speed. capture and frames always render live.\n"
        "- Replaced media stays in the bin. list_assets({usage:true}) counts each asset's clips;\n"
        "  remove_unused_assets({dry_run:true}) lists the unused ones; without dry_run it removes them\n"
        "  in one undo step.\n"
        "- delete_clip leaves the clip's effects (adjustments pinned to it) on the timeline, still\n"
        "  applying to whatever is under them; pass with_effects:true to delete them with it.\n"
        "\n"
        "Toolboxes: media, timeline, canvas, playback, text, effects, project, keyframes, speed, ui, "
        "shapes, motion, model3d, subtitles, segmentation, ai, audio, scene, multicam, market, procedural.\n");
}

QJsonObject catalogPayload(const CatalogArgs &args)
{
    struct Box {
        const char *name;
        const char *when;
    };
    static const Box boxes[] = {
        {"media", "Import (absolute paths only — resolve fuzzy names with your own filesystem tools), "
                   "read the media bin before placing clips, fix a sideways asset."},
        {"timeline", "Tracks, place/move/trim/split/delete clips, ripple/gap, overlap, selection, undo, timelines."},
        {"canvas", "Transform, flip, blend, mask, fade, constant speed, reverse, animation, stabilisation, orientation, shape styling (layers, geometry)."},
        {"playback", "Seek, play, pause, In/Out work area, range bakes for smooth playback."},
        {"text", "Title/caption clips: style packs, shading layers, looks, gradients/effects, in/out/loop animation presets, fonts."},
        {"effects", "Video/audio effects and transitions."},
        {"project", "Canvas size, background, metadata, save, and export."},
        {"keyframes", "Animate clip and effect properties over time."},
        {"speed", "Speed ramps (retimed clips) and reading custom fade curves."},
        {"ui", "Editor theme and keyboard shortcuts."},
        {"shapes", "Builtin shapes, stickers, emoji."},
        {"motion", "Lottie animations and SVG drawings as vector clips: add, inspect, re-theme through slots."},
        {"model3d", "3D models (.glb) and Gaussian splats (.sog, .ply, .zip, meta.json) as model clips: add, inspect, pick the animation, pose and light them."},
        {"subtitles", "Subtitle clips, import/export, Whisper generation."},
        {"segmentation", "SAM-style cutout and mask output."},
        {"ai", "Denoise, face detection, auto-reframe, model add-ons (list/install), acceleration."},
        {"audio", "Waveforms, silence, loudness (LUFS, LRA, true peak, gaps), sound events and cut sync, the audio sheet image, sound tags, sound search and speech/music detection (audio.clap / audio.ast addons), ducking, beat detection, beat-synced cuts, clip volume."},
        {"scene", "Detect shots, read what is in them, and cut or assemble against them."},
        {"multicam", "Multi-camera session: set up angles, switch at the playhead, save separate or combined."},
        {"market", "The Cutwire marketplace: stock media, Drift assets, sound effects and community add-ons. Browse sources, preview, install (optionally onto the timeline), and manage Downloads. Stock installs spend a per-machine quota."},
        {"transcript", "Transcript-first editing: transcribe once, read phrases/words with times, cut by words or by source ranges, assemble takes, label speakers."},
        {"procedural", "Procedural 3D clips: scenes built from nodes (list_scene_nodes, scene_graph_update), or from Lua with your own GLSL shaders. For Lua, read the guide, write packages into the project (or save them to your library), try them with evaluate_procedural, place them as clips and animate their params with proc.<key> keyframes."},
        {"generators", "Built-in generator clips: solid colour, transparent, gradient, noise, colour bars, grid, checkerboard, countdown leader and the particle emitter (confetti, fireworks, sparks, snow, rain, smoke, magic dust, bubbles). Place with add_generator, animate params with proc.<key> keyframes."},
        {"voice", "Voices: ElevenLabs / Fish Audio text-to-speech and ElevenLabs sound effects (billable, need the user's API key), plus local Chatterbox TTS with a cloneable voice library and subtitle voiceovers (free, needs the tts-model addon). Teleprompter script for a self-recorded voice-over."},
    };

    const bool brief = args.brief.value_or(false);
    QJsonArray toolboxes;
    for (const Box &box : boxes) {
        QJsonArray opEntries;
        for (const Op &op : ops()) {
            if (qstrcmp(op.toolbox, box.name) != 0 || !opVisible(op))
                continue;
            if (brief)
                opEntries.append(QString::fromUtf8(op.name));
            else
                opEntries.append(QStringLiteral("%1 — %2").arg(QString::fromUtf8(op.name), QString::fromUtf8(op.when)));
        }
        toolboxes.append(QJsonObject{
            {QStringLiteral("name"), QString::fromUtf8(box.name)},
            {QStringLiteral("when"), QString::fromUtf8(box.when)},
            {QStringLiteral("ops"), opEntries},
        });
    }

    QJsonObject out = ok({
        {QStringLiteral("toolboxes"), toolboxes},
        {QStringLiteral("limitations"),
         QJsonArray{
             QStringLiteral("apply is not atomic: on failure the ops before it stay applied; done lists only those, failed carries the error."),
             QStringLiteral("apply cannot run catalog, toolbox, search, inspect, capture, frames, activity, or apply; call those directly."),
             QStringLiteral("Clip-ref ops need clip (uuid) or track+index; they never fall back to the selection (read it from inspect.selection)."),
             QStringLiteral("Effect and transition parameter writes fail not_found on an unknown key or a stack index that is not there."),
             QStringLiteral("set_transform keys at the playhead (or at, inside the clip) when the property is animated (has any key) or autoKey (record keyframes) is on."),
             QStringLiteral("set_mask and set_subtitle_cues replace the whole mask / cue list; read the current one from inspect first."),
             QStringLiteral("Segmentation, denoise and face detection expose no progress field; diff inspect to detect completion."),
             QStringLiteral("Outside the undo stack (as are all read-only ops): %1. set_beat_layers changes the user's own snapping and cannot be undone.")
                 .arg(undoExemptOps().join(QStringLiteral(", "))),
             QStringLiteral("set_speed_curve returns a new clip id and the old UUID stops resolving; end the apply batch after it."),
             QStringLiteral("generate_subtitles makes a caption clip with fixed times: run it after cutting. From a transcribed asset it is instant and word-exact."),
             QStringLiteral("import_media takes absolute paths only; there is no directory listing, so find files with your own filesystem tools and check missing:[]."),
         }},
    });
    if (args.endpoints.value_or(false))
        out.insert(QStringLiteral("endpoints"), endpointList());
    if (args.guide.value_or(false))
        out.insert(QStringLiteral("guide"), agentGuideText());
    return out;
}

QJsonObject toolboxPayload(const QString &name, const QStringList &only)
{
    const QString key = name.trimmed().toLower();
    if (!key.isEmpty() && !toolboxNames().contains(key))
        return err("unknown_toolbox", QStringLiteral("Known: %1").arg(toolboxNames().join(QLatin1Char(' '))));
    if (key.isEmpty() && only.isEmpty())
        return err("bad_args", QStringLiteral("name (toolbox) or ops (op names) required"));

    QJsonArray tools;
    QJsonArray unknown;
    if (only.isEmpty()) {
        for (const Op &op : ops()) {
            if (key == QLatin1String(op.toolbox) && opVisible(op))
                tools.append(opTool(op));
        }
    } else {
        for (const QString &raw : only) {
            const Op *op = findOp(raw.trimmed());
            if (!op || (!key.isEmpty() && key != QLatin1String(op->toolbox))) {
                unknown.append(raw);
                continue;
            }
            tools.append(opTool(*op));
        }
    }
    QJsonObject out = ok({{QStringLiteral("tools"), tools}, {QStringLiteral("n"), tools.size()}});
    if (!key.isEmpty())
        out.insert(QStringLiteral("name"), key);
    if (!unknown.isEmpty())
        out.insert(QStringLiteral("unknown"), unknown);
    return out;
}

QJsonArray homepageTools()
{
    QJsonArray tools;
    for (const RegisteredOp &op : homepageOps()) {
        QJsonObject schema = op.schema;
        if (qstrcmp(op.spec.name, "toolbox") == 0) {
            QJsonObject props = schema.value(QStringLiteral("properties")).toObject();
            QJsonObject name = props.value(QStringLiteral("name")).toObject();
            name.insert(QStringLiteral("enum"), QJsonArray::fromStringList(toolboxNames()));
            props.insert(QStringLiteral("name"), name);
            schema.insert(QStringLiteral("properties"), props);
        }
        tools.append(toolDef(QString::fromUtf8(op.spec.name), QString::fromUtf8(op.spec.description), schema,
                             toolAnnotations(op.spec.readOnly, op.spec.destructive, op.spec.idempotent)));
    }
    // apply refuses wait_idle outright (a batch holds undo suspended), so the homepage lists it
    // beside the meta tools: a client that only calls what tools/list offers could not reach it
    // through apply either, and several ops tell the agent to wait.
    if (const Op *wait = findOp(QStringLiteral("wait_idle")))
        tools.append(opTool(*wait));
    return tools;
}

QJsonArray toolboxDirectTools(const QString &name)
{
    const QString key = name.trimmed().toLower();
    QJsonArray tools;
    for (const Op &op : ops()) {
        if (key == QLatin1String(op.toolbox) && opVisible(op))
            tools.append(opTool(op));
    }
    return tools;
}

bool isHomepageTool(const QString &name)
{
    static const QStringList k = {QStringLiteral("catalog"), QStringLiteral("toolbox"),
                                  QStringLiteral("inspect"), QStringLiteral("apply"),
                                  QStringLiteral("capture"), QStringLiteral("frames"),
                                  QStringLiteral("activity"), QStringLiteral("search")};
    return k.contains(name);
}

bool isKnownOp(const QString &name)
{
    return findOp(name) != nullptr;
}

void setHeadlessOps(bool enabled)
{
    g_headlessOps = enabled;
}

bool headlessOps()
{
    return g_headlessOps;
}

bool isReadOnlyOp(const QString &name)
{
    const Op *op = findOp(name);
    return op && op->readOnly;
}

QString toolboxForOp(const QString &name)
{
    const Op *op = findOp(name);
    return op ? QString::fromUtf8(op->toolbox) : QString();
}

QJsonObject opInputSchema(const QString &name)
{
    const Op *op = findOp(name);
    return op ? op->schema : QJsonObject();
}

QStringList opNames()
{
    static const QStringList all = [] {
        QStringList names;
        for (const Op &op : ops())
            names.append(QString::fromUtf8(op.name));
        return names;
    }();
    static const QStringList windowed = [] {
        QStringList names;
        for (const Op &op : ops()) {
            if (!headlessOnly(op))
                names.append(QString::fromUtf8(op.name));
        }
        return names;
    }();
    return g_headlessOps ? all : windowed;
}

QStringList nearestStrings(const QString &needle, const QStringList &pool, int max)
{
    const QString n = matchKey(needle);
    if (n.isEmpty())
        return {};
    QList<QPair<int, QString>> scored;
    for (const QString &candidate : pool) {
        const QString k = matchKey(candidate);
        const int d = levenshtein(n, k);
        const bool related = d <= 3 || (n.size() >= 4 && (k.contains(n) || n.contains(k)));
        if (related)
            scored.append({d, candidate});
    }
    std::stable_sort(scored.begin(), scored.end(),
                     [](const QPair<int, QString> &a, const QPair<int, QString> &b) { return a.first < b.first; });
    QStringList out;
    for (const auto &entry : scored) {
        if (out.size() >= max)
            break;
        out.append(entry.second);
    }
    return out;
}

QStringList nearestOps(const QString &name, int max)
{
    return nearestStrings(name, opNames(), max);
}

QJsonObject unknownOpError(const QString &name)
{
    if (name.trimmed().isEmpty())
        return err("unknown_op", QStringLiteral("tool name required"));
    if (isHomepageTool(name))
        return err("unknown_op", QStringLiteral("%1 is a homepage tool; call it directly, not inside apply").arg(name));
    QStringList suggestions;
    for (const QString &op : nearestOps(name))
        suggestions.append(QStringLiteral("%1 (%2)").arg(op, toolboxForOp(op)));
    if (suggestions.isEmpty())
        return err("unknown_op", QStringLiteral("unknown op %1; try search({q:\"…\"}) or catalog").arg(name));
    return err("unknown_op", QStringLiteral("unknown op %1; did you mean %2?").arg(name, suggestions.join(QStringLiteral(", "))));
}

QJsonObject searchOps(const QString &q, int limit, bool schema)
{
    const QStringList tokens = q.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (tokens.isEmpty())
        return err("bad_args", QStringLiteral("q required"));
    limit = qBound(1, limit, 50);

    QList<QPair<int, const Op *>> scored;
    for (const Op &op : ops()) {
        if (!opVisible(op))
            continue;
        const QString name = QString::fromUtf8(op.name);
        const QString toolbox = QString::fromUtf8(op.toolbox);
        const QString when = QString::fromUtf8(op.when).toLower();
        const QString description = QString::fromUtf8(op.description).toLower();
        const QJsonObject props = op.schema.value(QStringLiteral("properties")).toObject();
        int score = 0;
        for (const QString &token : tokens) {
            if (name == token)
                score += 100;
            else if (name.startsWith(token))
                score += 50;
            else if (name.contains(token))
                score += 30;
            if (toolbox == token)
                score += 20;
            if (when.contains(token))
                score += 20;
            if (description.contains(token))
                score += 10;
            bool inKeys = false;
            bool inDescriptions = false;
            for (auto it = props.begin(); it != props.end(); ++it) {
                if (it.key().toLower().contains(token))
                    inKeys = true;
                if (it.value().toObject().value(QStringLiteral("description")).toString().toLower().contains(token))
                    inDescriptions = true;
            }
            score += (inKeys ? 5 : 0) + (inDescriptions ? 5 : 0);
        }
        if (score > 0)
            scored.append({score, &op});
    }
    std::stable_sort(scored.begin(), scored.end(),
                     [](const QPair<int, const Op *> &a, const QPair<int, const Op *> &b) {
                         if (a.first != b.first)
                             return a.first > b.first;
                         return qstrcmp(a.second->name, b.second->name) < 0;
                     });

    QJsonArray hits;
    const bool inline_ = schema && scored.size() <= 3;
    for (const auto &entry : scored) {
        if (hits.size() >= limit)
            break;
        const Op &op = *entry.second;
        QJsonArray args;
        const QJsonObject props = op.schema.value(QStringLiteral("properties")).toObject();
        for (auto it = props.begin(); it != props.end(); ++it)
            args.append(it.key());
        QJsonObject row{
            {QStringLiteral("name"), QString::fromUtf8(op.name)},
            {QStringLiteral("toolbox"), QString::fromUtf8(op.toolbox)},
            {QStringLiteral("when"), QString::fromUtf8(op.when)},
            {QStringLiteral("args"), args},
            {QStringLiteral("required"), op.schema.value(QStringLiteral("required")).toArray()},
        };
        if (inline_)
            row.insert(QStringLiteral("inputSchema"), op.schema);
        hits.append(row);
    }
    return ok({{QStringLiteral("q"), q}, {QStringLiteral("hits"), hits}, {QStringLiteral("n"), hits.size()}});
}

QString homepageHtml()
{
    const QJsonObject cat = catalogPayload({.brief = true, .guide = {}, .endpoints = true});
    QString body = QStringLiteral(
        "<!doctype html><meta charset=utf-8><title>Drift MCP</title>"
        "<body style='font:14px/1.45 system-ui;max-width:42rem;margin:2rem auto;padding:0 1rem'>"
        "<h1>Drift agent access</h1>"
        "<p>This editor is exposing an MCP server on localhost. Any local process with the "
        "session token can edit the open project and capture frames.</p>"
        "<p><strong>Workflow:</strong> catalog or search({q}) → toolbox({name}) → "
        "apply({ops:[{tool,args}…]}); activity → frames → capture to see the footage.</p>"
        "<p>Agents: POST JSON-RPC to <code>/mcp</code> with "
        "<code>Authorization: Bearer …</code>.</p>"
        "<h2>Toolboxes</h2><ul>");
    const QJsonArray boxes = cat.value(QStringLiteral("toolboxes")).toArray();
    for (const QJsonValue &v : boxes) {
        const QJsonObject b = v.toObject();
        QStringList names;
        for (const QJsonValue &op : b.value(QStringLiteral("ops")).toArray())
            names.append(op.toString());
        body += QStringLiteral("<li><strong>%1</strong> — %2<br><code>%3</code></li>")
                    .arg(b.value(QStringLiteral("name")).toString(),
                         b.value(QStringLiteral("when")).toString(),
                         names.join(QStringLiteral(", ")));
    }
    QStringList endpointStrings;
    for (const QJsonValue &ep : cat.value(QStringLiteral("endpoints")).toArray())
        endpointStrings.append(QStringLiteral("<code>%1</code>").arg(ep.toString()));
    body += QStringLiteral("</ul><p>Pinned endpoints: %1.</p></body>").arg(endpointStrings.join(QStringLiteral(", ")));
    return body;
}

} // namespace drift::mcp
