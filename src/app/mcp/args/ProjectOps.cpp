#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/ProjectArgs.h"
#include "app/mcp/tools/McpDispatcher.h"
#include "core/project/Project.h"

template <>
struct glz::meta<drift::mcp::ChapterFormat>
{
    using enum drift::mcp::ChapterFormat;
    static constexpr auto value = glz::enumerate(txt, csv, json);
};

template <>
struct glz::meta<drift::mcp::BackgroundMode>
{
    using enum drift::mcp::BackgroundMode;
    static constexpr auto value = glz::enumerate(color, blur, transparent);
};

template <>
struct glz::meta<drift::mcp::PreviewQuality>
{
    using enum drift::mcp::PreviewQuality;
    static constexpr auto value = glz::enumerate("auto", auto_, "full", full, "half", half, "quarter", quarter,
                                                 "eighth", eighth);
};

template <>
struct glz::meta<drift::mcp::BakeMode>
{
    using enum drift::mcp::BakeMode;
    static constexpr auto value = glz::enumerate(fresh, all, none);
};

template <>
struct glz::meta<drift::mcp::RateMode>
{
    using enum drift::mcp::RateMode;
    static constexpr auto value = glz::enumerate(crf, bitrate);
};

template <>
struct glz::meta<drift::mcp::QueueTarget>
{
    using enum drift::mcp::QueueTarget;
    static constexpr auto value = glz::enumerate(local, farm);
};

template <>
struct glz::meta<drift::mcp::TemplateTarget>
{
    using enum drift::mcp::TemplateTarget;
    static constexpr auto value = glz::enumerate(now, queue, farm);
};

template <>
struct glz::json_schema<drift::mcp::ExportChaptersArgs>
{
    schema format{.description = "Output format: txt (YouTube timestamps), csv, or json",
                  .defaultValue = std::string_view("txt")};
    schema path{.description = "Optional absolute output file path"};
};

template <>
struct glz::json_schema<drift::mcp::SetProjectSetupArgs>
{
    schema width{.description = "Canvas width pixels"};
    schema height{.description = "Canvas height pixels"};
    schema fps{.description = "Frames per second"};
};

template <>
struct glz::json_schema<drift::mcp::SetBackgroundArgs>
{
    schema kind{.description = "Background kind"};
    schema color{.description = "Background color #AARRGGBB"};
    schema blurStrength{.description = "Blur amount", .minimum = 0.0, .maximum = 200.0};
    schema blurScalePercent{.description = "Blur scale in percent",
                            .minimum = double(drift::Background::minBlurScalePercent),
                            .maximum = double(drift::Background::maxBlurScalePercent)};
};

template <>
struct glz::json_schema<drift::mcp::SetMetadataArgs>
{
    schema title{.description = "Project title"};
    schema author{.description = "Author name"};
    schema description{.description = "Project description"};
};

template <>
struct glz::json_schema<drift::mcp::ClearStorageArgs>
{
    schema categories{.description = "Category ids from storage_usage: thumbnails, render_cache, reversed, "
                                     "other_cache, addons, unused_projects",
                      .minItems = 1};
};

template <>
struct glz::json_schema<drift::mcp::QuitInstanceArgs>
{
    schema discard{.description = "Quit even with unsaved changes, losing them"};
};

template <>
struct glz::json_schema<drift::mcp::SetPerformanceArgs>
{
    schema frame_cache_mib{.description = "Decoded frame cache cap in MiB; 0 = automatic, else 128–8192"};
    schema preview_quality{.description = "Preview resolution"};
    schema decode_mode{.description = "auto, software, or a hw: id from get_performance's decode_modes"};
    schema read_ahead_ms{.description = "Decode-ahead per clip during playback, 0–5000"};
    schema continuous_read_ahead{.description = "Keep decoding until the read-ahead window is full; off decodes "
                                                "one frame ahead per frame shown"};
    schema stale_frame_lag_ms{.description = "Drop preview frames this late, 0–1000 (0 never)"};
    schema target_pool_max{.description = "Render targets kept, 4–64"};
    schema target_pool_mib{.description = "Render target memory cap, 0–4096 (0 none)"};
    schema upload_cache_max{.description = "GPU uploads kept, 8–96"};
    schema upload_cache_mib{.description = "GPU upload memory cap, 0–4096 (0 none)"};
    schema reader_history_mib{.description = "Decoded history per reader, 0–1024 (0 = frame count only)"};
    schema prefer_hardware_export{.description = "Export with the GPU encoder when there is one"};
    schema reset{.description = "Put the Performance page back to its defaults first"};
};

template <>
struct glz::json_schema<drift::mcp::SaveProjectArgs>
{
    schema path{.description = "Absolute .drift path; omit to save to the current path"};
    schema saveAs{.description = "Save a duplicate at path and keep editing it"};
};

template <>
struct glz::json_schema<drift::mcp::SaveProjectAsFolderArgs>
{
    schema parent{.description = "Absolute path of the folder to create the project folder in"};
    schema name{.description = "Project folder name; .driftproj is added"};
};

template <>
struct glz::json_schema<drift::mcp::RestoreProjectBackupArgs>
{
    schema id{.description = "Backup id from list_project_backups"};
};

template <>
struct glz::json_schema<drift::mcp::ExportVideoArgs>
{
    schema path{.description = "Absolute output path, or a directory to auto-name inside"};
    schema bakes{.description = "Range bakes the export may reuse: fresh (default) skips stale ones and renders "
                                "their range live; all reuses stale ones too (the old picture, faster); none "
                                "renders everything live",
                 .defaultValue = std::string_view("fresh")};
    schema scale{.description = "Scale id from list_export_options"};
    schema height{.description = "Target height in pixels; 0 = project height"};
    schema fps{.description = "Output fps; 0 = project rate. An fps id from list_export_options is also accepted "
                              "as a string."};
    schema video{.description = "Video codec id from list_export_options.video (h264, h265, …)"};
    schema audio{.description = "Audio codec id from list_export_options.audio (aac, opus, …)"};
    schema rate{.description = "Rate control mode — decides whether crf or bitrate is honoured. Defaults to crf. "
                               "Not listed by list_export_options; crf is only applied by codecs that support "
                               "it, otherwise the encoder falls back to bitrate."};
    schema crf{.description = "Quality when rate is crf (lower is better)", .minimum = 0.0, .maximum = 51.0};
    schema bitrate{.description = "Video kbps when rate is bitrate"};
    schema preset{.description = "Encoder speed/quality preset. Defaults to the codec's own default (medium for "
                                 "x264, p4 for NVENC)."};
    schema audio_bitrate{.description = "Audio kbps"};
    schema audio_only{.description = "Encode audio only. Forced off when gif is true."};
    schema gif{.description = "Encode animated GIF. Forces audio_only off and, when no fps is given, 15fps."};
    schema work_area{.description = "Limit to the In/Out work area. Fails bad_args when no work area is set. "
                                    "Ignored when in/out are given."};
    schema embed_chapters{.description = "Embed timeline bookmarks as container chapters (default true when "
                                         "bookmarks exist)"};
    schema in{.description = "Range start seconds. Overrides work_area."};
    schema out{.description = "Range end seconds; must be greater than in."};
};

template <>
struct glz::json_schema<drift::mcp::QueueChapterExportsArgs>
{
    schema output_dir{.description = "Absolute output directory for per-chapter exports"};
    schema target{.description = "Queue target: local (default) or farm", .defaultValue = std::string_view("local")};
    schema hold{.description = "Hold queued jobs until started manually", .defaultValue = false};
    schema scale{.description = "Scale id from list_export_options"};
    schema height{.description = "Target height in pixels; 0 = project height"};
    schema fps{.description = "Output fps; 0 = project rate. An fps id from list_export_options is also accepted "
                              "as a string."};
    schema video{.description = "Video codec id from list_export_options.video (h264, h265, …)"};
    schema audio{.description = "Audio codec id from list_export_options.audio (aac, opus, …)"};
    schema rate{.description = "Rate control mode: crf or bitrate"};
    schema crf{.description = "Quality when rate is crf (lower is better)", .minimum = 0.0, .maximum = 51.0};
    schema bitrate{.description = "Video kbps when rate is bitrate"};
    schema preset{.description = "Encoder speed/quality preset"};
    schema audio_bitrate{.description = "Audio kbps"};
    schema audio_only{.description = "Encode audio only"};
};

template <>
struct glz::json_schema<drift::mcp::WaitIdleArgs>
{
    schema timeout{.description = "Seconds to wait at most", .minimum = 0.0, .maximum = 600.0};
    schema kinds{.description = "Only wait for these"};
};

template <>
struct glz::json_schema<drift::mcp::ValidateProjectArgs>
{
    schema limit{.description = "Rows at most (default 200)", .minimum = 1.0, .maximum = 1000.0};
};

template <>
struct glz::json_schema<drift::mcp::ProjectLintArgs>
{
    schema folder{.description = "Project folder; default: the open one"};
    schema info{.description = "Also list info rows (parameters left at their default)"};
};

template <>
struct glz::json_schema<drift::mcp::TemplateRenderArgs>
{
    schema folder{.description = "Template folder"};
    schema data{.description = "Data file (CSV or JSON array); default: the template's"};
    schema row{.description = "One row, counting from 1", .minimum = 1.0, .maximum = 1000000.0};
    schema all{.description = "Every row"};
    schema output{.description = "Output pattern, e.g. /renders/{row}.mp4"};
    schema wait{.description = "Block until the render ends (default false)"};
    schema target{.description = "now (default), queue or farm"};
};

template <>
struct glz::json_schema<drift::mcp::LoadProjectArgs>
{
    schema path{.description = "Absolute path of a .drift file or a .driftproj folder"};
};

template <>
struct glz::json_schema<drift::mcp::NewProjectArgs>
{
    schema width{.description = "Canvas width pixels; requires height"};
    schema height{.description = "Canvas height pixels; requires width"};
    schema fps{.description = "Frames per second"};
};

template <>
struct glz::json_schema<drift::mcp::PackageProjectArgs>
{
    schema path{.description = "Absolute output .drift path"};
};

template <>
struct glz::json_schema<drift::mcp::ApplyCanvasCropArgs>
{
    schema x{.description = "Left pixels"};
    schema y{.description = "Top pixels"};
    schema width{.description = "Width pixels, must be > 0"};
    schema height{.description = "Height pixels, must be > 0"};
};

template <>
struct glz::json_schema<drift::mcp::ExportWithPresetArgs>
{
    schema path{.description = "Absolute output path"};
    schema preset{.description = "Scale preset id from list_export_presets"};
    schema bakes{.description = "As export_video: fresh (default), all or none",
                 .defaultValue = std::string_view("fresh")};
    schema embed_chapters{.description = "Embed timeline bookmarks as container chapters (default true when "
                                         "bookmarks exist)"};
};

namespace drift::mcp {

void addProjectOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opSetProjectSetup>({
        .name = "set_project_setup",
        .toolbox = "project",
        .when = "Change canvas size or frame rate",
        .description = "Set project width, height, and fps. Changing width/height rebases every clip's canvas "
                       "transform onto the new size (same helper apply_canvas_crop uses) so existing clips stay "
                       "visually in place rather than jumping; fps does not retime clips.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetBackground>({
        .name = "set_background",
        .toolbox = "project",
        .when = "Change canvas background",
        .description = "Set background kind, color, blur strength, and/or blur scale. At least one field is "
                       "required. blurStrength and blurScalePercent only have a visible effect when kind is blur. "
                       "kind=transparent clears the canvas so alpha video and export with VP9 (alpha) / ProRes "
                       "4444 keep holes.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetMetadata>({
        .name = "set_metadata",
        .toolbox = "project",
        .when = "Set project title and author",
        .description = "Set project metadata. Omitted fields are left unchanged.",
    }));
    ops.append(makeOp<&McpDispatcher::opQuitInstance>({
        .name = "quit_instance",
        .toolbox = "project",
        .when = "Quit an agent-launched instance",
        .description = "Quit this Drift process. Only an instance started by launch_instance (an isolated "
                       "session) accepts it; the user's own editor answers not_isolated. Refuses busy while a "
                       "save or load is running, and unsaved_changes when inspect.dirty is true unless "
                       "discard:true. Through the stdio bridge, use close_instance({id}) instead.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opGetPerformance>({
        .name = "get_performance",
        .toolbox = "project",
        .when = "Read playback and cache settings",
        .description = "The global settings that decide how much is decoded and kept (Settings › Performance and "
                       "Settings › Preview). Returns {settings:{frame_cache_mib (0 = automatic), preview_quality, "
                       "decode_mode, read_ahead_ms, continuous_read_ahead, stale_frame_lag_ms, target_pool_max, "
                       "target_pool_mib, upload_cache_max, upload_cache_mib, reader_history_mib, "
                       "prefer_hardware_export}, frame_cache_budget_mib (what the frame cache is actually capped "
                       "at, automatic resolved), decode_modes:[ids decode_mode takes on this machine]}.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetPerformance>({
        .name = "set_performance",
        .toolbox = "project",
        .when = "Tune playback and cache settings",
        .description = "Change the global settings get_performance reports; only supplied keys change. They are "
                       "the user's own settings, kept across sessions: change them for a round, then pass the "
                       "reply's previous back to restore them. frame_cache_mib caps the decoded frame cache (0 = "
                       "automatic, an eighth of RAM (a sixteenth on Android), at least 128; else 128–8192); "
                       "clear_cache frees what's cached now. preview_quality auto|full|half|quarter|eighth. "
                       "read_ahead_ms (0–5000) is how much each clip decodes ahead during playback. reset:true "
                       "first puts the Performance page back to its defaults (not preview_quality or "
                       "decode_mode). Out-of-range values are refused, and nothing changes. Not undoable. "
                       "Returns get_performance's reply plus previous:{key: old value} for each key that "
                       "changed.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opMemoryStats>({
        .name = "memory_stats",
        .toolbox = "project",
        .when = "Where Drift's memory goes",
        .description = "Returns {process:{rss_bytes, peak_rss_bytes} (-1 where the platform does not say), "
                       "frame_cache:{bytes, frames, gpu_frames, budget_bytes, setting_mib} (decoded frames the "
                       "readers cache; GPU surfaces are counted in frames, not bytes; setting_mib 0 = automatic, "
                       "an eighth of RAM), decoders:{readers (files open for decoding, each with its own "
                       "decoders), video_workers, audio_workers (decode threads; one can run several readers)}, "
                       "undo_history:{steps, undoable} (each step holds full project snapshots)}.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opClearCache>({
        .name = "clear_cache",
        .toolbox = "project",
        .when = "Free decoded frames and decoders",
        .description = "Close every decoder not in the middle of a read, and the frames it cached; the next "
                       "frame reopens what it needs (a brief stutter). The project and undo history are "
                       "untouched. Returns {before, after}, each {frame_cache, decoders} as in memory_stats. Not "
                       "undoable.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opStorageUsage>({
        .name = "storage_usage",
        .toolbox = "project",
        .when = "See what Drift keeps on disk",
        .description = "Measure the files Drift keeps on this device. Returns {total_bytes, categories:[{id, "
                       "name, description, bytes, share (0..1), clearable}], unused_blocked? (why no project data "
                       "can be called unused, e.g. a recent project that can't be read)}. Every file is in one "
                       "category; clear_storage takes the ids of the clearable ones. The same numbers as Settings "
                       "› Storage & media.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opClearStorage>({
        .name = "clear_storage",
        .toolbox = "project",
        .when = "Free disk space",
        .description = "Delete the files of these storage_usage categories. Only when the user asked for it. "
                       "thumbnails, render_cache (range bakes of every project), reversed (reversed clips and "
                       "proxies in Drift's own folder) and other_cache are made again when needed. addons "
                       "uninstalls every add-on from the store: features stop until it is downloaded again. "
                       "unused_projects deletes media and AI results no recent project, recovery session, history "
                       "snapshot, render job or undo step names; a project missing from the recent list may lose "
                       "media, so confirm with the user first. Refused with busy while an export, save, render or "
                       "other job runs or another Drift is open. Returns {freed_bytes, problems:[text] (what was "
                       "left and why), total_bytes, categories}. Not undoable.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSaveProject>({
        .name = "save_project",
        .toolbox = "project",
        .when = "Save the project file",
        .description = "Save the open project. With path omitted, saves to the current project path "
                       "(inspect.path); fails bad_args when the project has never been saved. With path given, "
                       "writes a .drift bundle there, creating parent folders as needed. saveAs:true duplicates "
                       "instead: the copy at path gets its own id and takes its title from the file name, the "
                       "session continues in it, and the file it was opened from is left untouched — path is "
                       "required and must differ from inspect.path. Waits for the write: a failed one returns "
                       "save_failed with the reason. When the undo history is too large to save with the "
                       "project, the project is saved without it and the result has history_dropped:true.",
    }));
    ops.append(makeOp<&McpDispatcher::opSaveProjectAsFolder>({
        .name = "save_project_as_folder",
        .toolbox = "project",
        .when = "Keep the project as editable files",
        .description = "Save the open project as a folder of JSON files, <parent>/<name>.driftproj, and continue "
                       "in it: later edits are written there, and changes made to the files are read back. Fails "
                       "save_failed when that folder exists and is not empty. Returns {path}. project_folder_guide "
                       "has the format.",
    }));
    ops.append(makeOp<&McpDispatcher::opListProjectBackups>({
        .name = "list_project_backups",
        .toolbox = "project",
        .when = "See earlier saves of this project",
        .description = "Returns {backups:[{id, savedAt, size}]}, newest first: the earlier saves of the open "
                       "project kept on this device. Empty until the project has been saved over.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRestoreProjectBackup>({
        .name = "restore_project_backup",
        .toolbox = "project",
        .when = "Go back to an earlier save",
        .description = "Open a backup from list_project_backups, replacing the open timeline, as unsaved work "
                       "with no path: save_project then needs a path, and the project file is not changed. "
                       "DISCARDS unsaved changes without warning and clears the undo stack — save_project first "
                       "if the current project matters (inspect.dirty tells you). Returns what load_project "
                       "returns, with id in place of path.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListExportOptions>({
        .name = "list_export_options",
        .toolbox = "project",
        .when = "See codecs, scales, and fps choices",
        .description = "Returns {scales:[{id,w,h}], fps:[{id}], video:[{id,label}], audio:[{id,label}], gif, "
                       "folder} — only codecs available on this machine are listed. Does not list rate or "
                       "preset values; those live in the export_video schema.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opExportVideo>({
        .name = "export_video",
        .toolbox = "project",
        .when = "Render the timeline to a file",
        .description = "Start an async encode and return immediately with {started, path, busy}. Poll "
                       "inspect().export.{active,progress} or export_status until active is false. Fails "
                       "export_busy when an encode is already running — cancel_export first. The output path is "
                       "normalised: a directory gets <project name>.<ext> appended and a suffix-less path gets "
                       "the container extension added, so use the path echoed in the reply, not the one you "
                       "sent. Range bakes (list_bakes) are reused where fresh; a stale one is rendered live "
                       "unless bakes:\"all\". The reply adds bakes (the mode) and bakes_reused:{n, stale, "
                       "stale_skipped} (bakes read, stale ones among them, stale ones rendered live); GIF and "
                       "audio-only exports read no bakes and get no bakes_reused. bakes is never inherited from "
                       "an earlier export. Omitted settings inherit from the last export in this app profile, "
                       "then defaults — pass every setting you care about rather than relying on them.",
    }));
    ops.append(makeOp<&McpDispatcher::opExportStatus>({
        .name = "export_status",
        .toolbox = "project",
        .when = "Check an in-flight encode",
        .description = "Returns {busy, progress 0..1, message}. Same data as inspect().export.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opExportChapters>({
        .name = "export_chapters",
        .toolbox = "project",
        .when = "Export timeline bookmarks as chapters",
        .description = "Export timeline bookmarks as chapters in txt (YouTube timestamps, default), csv, or json. "
                       "When path is omitted, returns {format, count, content} directly without writing to disk; "
                       "when path is given, writes the file atomically and also returns path (and url when inside "
                       "the workspace).",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opQueueChapterExports>({
        .name = "queue_chapter_exports",
        .toolbox = "project",
        .when = "Queue one render per chapter",
        .description = "Add one render queue job per timeline bookmark chapter into output_dir, named "
                       "'<01> - <Title>.<ext>'. Returns {queued, job_ids, output_dir}. Fails unsupported in a "
                       "process without a render queue, or queue_failed when the timeline has no bookmarks.",
    }));
    ops.append(makeOp<&McpDispatcher::opWaitIdle>({
        .name = "wait_idle",
        .toolbox = "project",
        .when = "Wait for background work to finish",
        .description = "Blocks until background work settles or `timeout` seconds pass (default 30, max 600), "
                       "then returns {idle, waited, busy?, suspended?}: busy is what was still running, {kind: "
                       "count} (jobs: by job kind); suspended lists filmstrips/waveforms paused by playback, "
                       "which don't hold the wait. kinds limits the wait; default all: probe, thumbnails, proxy, "
                       "filmstrips, waveforms, export, project (save, load, package, collect), subtitles, "
                       "reverse, scenes, beats, stabilize, segmentation, denoise, faces, tracking, tts, align, "
                       "bake, source_lab, loudness, bin_edit, downloads (add-ons, updates), jobs, and the job "
                       "kinds transcribe, diarize, depth, restore, sfx, repair (Media Repair scans and exports). "
                       "Other calls are served while it waits. "
                       "Not inside apply.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opValidateProject>({
        .name = "validate_project",
        .toolbox = "project",
        .when = "Check the project is sound",
        .description = "Read-only health check, quick enough to run after every round. Returns {problems:[{kind, "
                       "message, clip?, asset?, track?, sequence?}], n, counts?:{kind: n}, truncated?, "
                       "open_sequence?}; rows without sequence are on the main timeline. Kinds: missing_media "
                       "(file gone; clips: how many use the asset), missing_asset (a clip's asset isn't in the "
                       "project), asset_mismatch (a clip plays another file than its asset), range_past_media "
                       "(out point past the end of its media), overlap (overlap off; crossfades don't count), "
                       "orphaned_effect (pinned to a clip that's gone), empty_lane, broken_link (A/V link with "
                       "one side missing), dangling_transition. overlap and broken_link are advisory. Covers "
                       "every composite's timeline too (sequence). Fixing is up to you.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opProjectLint>({
        .name = "project_lint",
        .toolbox = "project",
        .when = "Check a project folder's files",
        .description = "Lint a project folder (<name>.driftproj): types, unknown keys, duplicate and unknown ids, "
                       "clips overlapping on a track, keyframes outside their clip, unknown effects and "
                       "parameters, orphan sidecars, missing media and script errors. Returns {problems:[{file, "
                       "line, column, severity: error|warning|info, message}], errors, warnings, text} with text "
                       "as file:line:col: severity: message lines. folder defaults to the open project folder. "
                       "Run it after every edit to the files; project_folder_guide has the format.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opProjectFolderGuide>({
        .name = "project_folder_guide",
        .toolbox = "project",
        .when = "How project folders work",
        .description = "Read before editing a project folder with your file tools. Returns {guide} - the full "
                       "text of docs/project-folder.md: the folder layout, units (microseconds), ids, a "
                       "hand-written clip, what the editor does when a file changes, lint, Lua scripts and "
                       "templates.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opTemplateRender>({
        .name = "template_render",
        .toolbox = "project",
        .when = "Render a template once per data row",
        .description = "Render a template folder (one with template.json) in a headless Drift process, one "
                       "output per data row, without touching the open project. data is a CSV or JSON file of "
                       "rows (default: the template's own); row (1-based) or all picks the rows; output is a "
                       "file pattern with {row} and {param}. Returns {outputs:[paths], log, pid} at once, or "
                       "with wait:true the exit code and the tail of the log when it is done. target queue or "
                       "farm adds one job per row to the editor's render queue (farm: run by the render farm) "
                       "and returns {jobs:[{row,id,output}], failures}.",
    }));
    ops.append(makeOp<&McpDispatcher::opLoadProject>({
        .name = "load_project",
        .toolbox = "project",
        .when = "Open a project file",
        .description = "Load a .drift file or a .driftproj project folder, replacing the open timeline. "
                       "DISCARDS unsaved changes without warning and clears the undo stack — save_project first "
                       "if the current project matters (inspect.dirty tells you). Media whose file was "
                       "rewritten in place since the project was saved is re-probed before this returns: those "
                       "asset ids are in reprobed (new duration, clips clamped if it got shorter), and any "
                       "that could not be re-read in stale. Fonts the project embedded and this machine lacked "
                       "are installed as user fonts (importedFonts); families still unavailable are in "
                       "missingFonts as {family, clips, addonId, addonName} and render with a fallback face. "
                       "addonId/addonName are non-empty when the project's bundle recorded a fonts addon that "
                       "is not installed as the provider of that family (install it with the addon tools); "
                       "empty means nothing is known to supply it. scenesWaitingForPermission lists the 3D scene "
                       "packages that came with the project and will not run until the user allows it (accept_scene_code). "
                       "A file that could not be taken as it was adds loadReport {lost, repaired, newer}; with "
                       "anything lost the project opens unsaved with no path, and the damaged file is left as it is.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opNewProject>({
        .name = "new_project",
        .toolbox = "project",
        .when = "Throw away the open timeline and start blank",
        .description = "Discard the current timeline and create an empty project. DISCARDS unsaved changes "
                       "without warning and clears the undo stack — check inspect.dirty and save_project first. "
                       "Pass width+height (and optionally fps) to set the canvas in the same call; omitted "
                       "values keep the project defaults. The user is never prompted with the layout chooser.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opCloseProject>({
        .name = "close_project",
        .toolbox = "project",
        .when = "Close the open timeline and return to the start screen",
        .description = "Discard the current timeline and show the start screen, like the header's Close project. "
                       "DISCARDS unsaved changes without warning and clears the undo stack — check inspect.dirty "
                       "and save_project first. Afterwards the open document is an empty, untitled project; "
                       "new_project or load_project leaves the start screen.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opPackageProject>({
        .name = "package_project",
        .toolbox = "project",
        .when = "Save bundled copy",
        .description = "Write a copy of the project with all media and the user/system fonts it uses embedded "
                       "(fonts whose licence forbids embedding are skipped and reported in the GUI). Async: "
                       "returns {started:true, path} immediately — poll "
                       "inspect({detail:true}).jobs.package.{active,progress} until active is false.",
    }));
    ops.append(makeOp<&McpDispatcher::opCancelPackage>({
        .name = "cancel_package",
        .toolbox = "project",
        .when = "Abort a running package_project",
        .description = "Cancel an in-flight package job. Returns ok even when nothing was running; confirm with "
                       "inspect({detail:true}).jobs.package.active.",
    }));
    ops.append(makeOp<&McpDispatcher::opCancelExport>({
        .name = "cancel_export",
        .toolbox = "project",
        .when = "Abort a running export_video",
        .description = "Cancel an in-flight export. Returns ok even when nothing was running; confirm with "
                       "export_status. Use this before a new export_video if one is already busy.",
    }));
    ops.append(makeOp<&McpDispatcher::opApplyCanvasCrop>({
        .name = "apply_canvas_crop",
        .toolbox = "project",
        .when = "Cut the canvas down to a pixel rectangle",
        .description = "Crop the project canvas to a pixel rectangle, changing the project width/height. Clip "
                       "transforms are rebased onto the new canvas. width and height must be > 0.",
    }));
    ops.append(makeOp<&McpDispatcher::opListExportPresets>({
        .name = "list_export_presets",
        .toolbox = "project",
        .when = "Named export sizes",
        .description = "Returns {presets:[{id, label}]} — 1080p, YouTube, vertical, and the rest. Use id with "
                       "export_with_preset.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opExportWithPreset>({
        .name = "export_with_preset",
        .toolbox = "project",
        .when = "Export using a named size",
        .description = "Start an async encode with a scale preset from list_export_presets. Same polling as "
                       "export_video, and the same bakes argument and bakes / bakes_reused reply.",
    }));
}

} // namespace drift::mcp
