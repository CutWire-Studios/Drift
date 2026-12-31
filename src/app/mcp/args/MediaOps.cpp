#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/MediaArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::PdfLayout>
{
    using enum drift::mcp::PdfLayout;
    static constexpr auto value = glz::enumerate(column, row, grid);
};

template <>
struct glz::meta<drift::mcp::RepairImageFormat>
{
    using enum drift::mcp::RepairImageFormat;
    static constexpr auto value = glz::enumerate(png, jpg);
};

template <>
struct glz::meta<drift::mcp::ImportUrlArgs>
{
    using T = drift::mcp::ImportUrlArgs;
    static constexpr auto modify = glz::object("import", &T::import_);
};

namespace {

const glz::schema kAssetRef{
    .description = "Asset id, bin index (a number), or exact asset name (case-insensitive). A numeric value is "
                   "tried as a bin index first, so prefer the id from list_assets."};
const glz::schema kProxyAssets{.description = "Asset ids, names or indexes"};

} // namespace

template <>
struct glz::json_schema<drift::mcp::ImportMediaArgs>
{
    schema paths{.description = "Absolute file paths from your own filesystem search"};
    schema folder{.description = "Bin folder id (or unique name) new files land in; \"\" for the bin root. Default: "
                                 "the folder the user is viewing. Paths already in the bin stay where they are"};
    schema previews{.description = "false: probe only; video and audio get no thumbnail or filmstrip until something "
                                   "needs one (the bin showing the file, or place_clip), which saves decoding on big "
                                   "scripted imports",
                    .defaultValue = true};
};

template <>
struct glz::json_schema<drift::mcp::ListAssetsArgs>
{
    schema usage{.description = "Add each asset's clip count"};
};

template <>
struct glz::json_schema<drift::mcp::RemoveUnusedAssetsArgs>
{
    schema dry_run{.description = "List what would go without removing it"};
};

template <>
struct glz::json_schema<drift::mcp::RelinkMediaArgs>
{
    schema from{.description = "Old folder or drive (absolute)"};
    schema to{.description = "New folder or drive (absolute)"};
    schema search_dir{.description = "Folder to search for missing files by name"};
    schema remap{.description = "Explicit old-path to new-path map to apply directly (skips size check)"};
    schema match_transcoded{.description = "With search_dir: also match files with the same stem and a different media extension"};
    schema ignore_size{.description = "Allow matches whose file size differs from the original"};
    schema dry_run{.description = "Report only"};
};

template <>
struct glz::json_schema<drift::mcp::CreateProxiesArgs>
{
    schema assets = kProxyAssets;
    schema clips{.description = "Clip ids whose assets get proxies"};
    schema all{.description = "Every video asset"};
    schema all_slow{.description = "Every video asset that would preview slowly"};
};

template <>
struct glz::json_schema<drift::mcp::ProxyStatusArgs>
{
    schema assets = kProxyAssets;
    schema clips{.description = "Clip ids"};
};

template <>
struct glz::json_schema<drift::mcp::RemoveProxiesArgs>
{
    schema assets = kProxyAssets;
    schema clips{.description = "Clip ids whose assets lose their proxies"};
    schema all{.description = "Every video asset"};
};

template <>
struct glz::json_schema<drift::mcp::RenameAssetArgs>
{
    schema asset = kAssetRef;
    schema name{.description = "New display name"};
};

template <>
struct glz::json_schema<drift::mcp::CreateFolderArgs>
{
    schema name{.description = "Folder name"};
    schema parent{.description = "Parent folder id (or unique name); omit or \"\" for the bin root"};
};

template <>
struct glz::json_schema<drift::mcp::MoveAssetToFolderArgs>
{
    schema asset = kAssetRef;
    schema folder{.description = "Folder id (or unique name); \"\" for the bin root"};
};

template <>
struct glz::json_schema<drift::mcp::RenameFolderArgs>
{
    schema folder{.description = "Folder id (or unique name)"};
    schema name{.description = "New name"};
};

template <>
struct glz::json_schema<drift::mcp::DeleteFolderArgs>
{
    schema folder{.description = "Folder id (or unique name)"};
    schema recursive{.description = "Also remove subfolders and their assets (default false)"};
};

template <>
struct glz::json_schema<drift::mcp::RemoveAssetArgs>
{
    schema asset = kAssetRef;
};

template <>
struct glz::json_schema<drift::mcp::SourceLabImportChaptersArgs>
{
    schema asset = kAssetRef;
};

template <>
struct glz::json_schema<drift::mcp::ReplaceAssetArgs>
{
    schema asset = kAssetRef;
    schema path{.description = "Absolute path or file:// URL; must exist"};
};

template <>
struct glz::json_schema<drift::mcp::RefreshAssetArgs>
{
    schema asset = kAssetRef;
};

template <>
struct glz::json_schema<drift::mcp::ExportAssetImageArgs>
{
    schema asset = kAssetRef;
    schema path{.description = "Absolute output path, extension picks the format"};
};

template <>
struct glz::json_schema<drift::mcp::ImportMediaBytesArgs>
{
    schema data{.description = "Base64-encoded file bytes"};
    schema name{.description = "Filename hint (e.g. clip.mp4). Used only when path is omitted."};
    schema path{.description = "Absolute write path — strongly recommended; parent folders are created"};
};

template <>
struct glz::json_schema<drift::mcp::ListFilesArgs>
{
    schema dir{.description = "Folder relative to the workspace root (default the root)"};
    schema glob{.description = "Wildcard on file names, e.g. *.mp4"};
};

template <>
struct glz::json_schema<drift::mcp::ImportUrlArgs>
{
    schema url{.description = "http:// or https:// URL"};
    schema name{.description = "File name to save as; sanitised, folders dropped"};
    schema dir{.description = "Folder to save into. Headless: relative to the workspace (default downloads/). "
                              "Otherwise: an absolute folder (default Drift's app data downloads/)"};
    schema import_{.description = "Import into the bin once downloaded", .defaultValue = true};
};

template <>
struct glz::json_schema<drift::mcp::InspectPdfArgs>
{
    schema path{.description = "Absolute .pdf path"};
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::SetPdfOptionsArgs>
{
    schema firstPage{.description = "First page shown, 1-based", .minimum = 1, .maximum = 9999};
    schema lastPage{.description = "Last page shown; 0 = through the last page", .minimum = 0, .maximum = 9999};
    schema layout{.description = "Pages stacked in a column, side by side in a row, or in a grid"};
    schema gridColumns{.description = "Columns of the grid layout", .minimum = 1, .maximum = 20};
    schema gap{.description = "Space between pages in PDF points (default 12)", .minimum = 0.0, .maximum = 200.0};
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::RecordScreenArgs>
{
    schema audio_input{.description = "Audio input id from list_capture_devices"};
    schema system_audio{.description = "Record what the computer is playing instead of a microphone. Exclusive "
                                       "with audio_input: the file holds one audio track."};
    schema fps{.description = "Frames per second, 1-120, default 30"};
};

template <>
struct glz::json_schema<drift::mcp::RecordCameraArgs>
{
    schema camera{.description = "Camera id from list_capture_devices"};
    schema audio_input{.description = "Audio input id from list_capture_devices"};
    schema fps{.description = "Frames per second, 1-120, default 30"};
};

template <>
struct glz::json_schema<drift::mcp::SetAssetRotationArgs>
{
    schema asset = kAssetRef;
    schema degrees{.description = "0, 90, 180, 270, or -1 for the file's tag", .minimum = -1, .maximum = 359};
};

template <>
struct glz::json_schema<drift::mcp::RepairHealthArgs>
{
    schema asset{.description = "Asset id"};
};

template <>
struct glz::json_schema<drift::mcp::RepairFileArgs>
{
    schema file{.description = "Media Repair file id"};
};

template <>
struct glz::json_schema<drift::mcp::RepairAddFileArgs>
{
    schema path{.description = "Absolute path or file:// URL"};
    schema asset{.description = "Video asset id, instead of path"};
    schema current{.description = "Also make it the file the workspace shows (default false)"};
};

template <>
struct glz::json_schema<drift::mcp::RepairSetReferenceArgs>
{
    schema file{.description = "Media Repair file id"};
    schema path{.description = "Reference clip path"};
    schema asset{.description = "Reference clip asset id"};
};

template <>
struct glz::json_schema<drift::mcp::RepairScanArgs>
{
    schema file{.description = "Media Repair file id"};
    schema reference{.description = "Reference clip path to set first (see repair_set_reference)"};
};

template <>
struct glz::json_schema<drift::mcp::RepairReportArgs>
{
    schema file{.description = "Media Repair file id"};
    schema layout{.description = "Include the byte layout (default false)"};
    schema cells{.description = "Layout resolution", .defaultValue = int64_t(128), .minimum = 8, .maximum = 4096};
};

template <>
struct glz::json_schema<drift::mcp::RepairExportFramesArgs>
{
    schema file{.description = "Media Repair file id"};
    schema directory{.description = "Output folder; omitted = a new folder beside the source"};
    schema first{.description = "First frame (default 0)"};
    schema last{.description = "Last frame, inclusive (default: the end)"};
    schema keys_only{.description = "Keyframes only (default false)"};
    schema format{.description = "Image format", .defaultValue = std::string_view("png")};
    schema import{.description = "Add the stills to the media bin (default false)"};
};

template <>
struct glz::json_schema<drift::mcp::RepairRebuildArgs>
{
    schema file{.description = "Media Repair file id"};
    schema output{.description = "Output .mp4 path; omitted = <name>_rebuilt.mp4 beside the source"};
    schema fps{.description = "Frame rate; omitted = the file's own, else 30", .minimum = 1, .maximum = 240};
    schema import{.description = "Add the clip to the media bin (default false)"};
};

template <>
struct glz::json_schema<drift::mcp::RepairTrimArgs>
{
    schema file{.description = "Media Repair file id"};
    schema output{.description = "Output path; omitted = <name>_trimmed beside the source"};
    schema import{.description = "Add the copy to the media bin (default false)"};
};

namespace drift::mcp {

void addMediaOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opImportMedia>({
        .name = "import_media",
        .toolbox = "media",
        .when = "Bring files into the bin",
        .description = "Import local media files and block until each probe finishes (15s cap). Paths must be "
                       "absolute (or file://). There is no directory-listing op: if the user named a file loosely "
                       "(\"GX010023.mp4 in Downloads\", \"the wedding clip\"), glob or search with YOUR own "
                       "filesystem tools, then pass the hits here. Returns {assets:[{id, index, name, kind, dur, "
                       "pending}]}, plus missing:[paths that do not exist] and refreshed:[paths already in the bin] "
                       "— treat a non-empty missing as \"search again\", not as a bin problem. A path already in "
                       "the bin whose file changed on disk (same path, new content) is re-probed in place: its id "
                       "is listed in reprobed and dur is the new length; clips keep the asset and are clamped if "
                       "the media got shorter (undoable, \"Media refreshed\"). An id in stale could not be "
                       "re-read and still describes the old file. On timeout returns "
                       "error import_timeout with the same assets array and pending:true on the stragglers. Adding "
                       "new files is not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opListAssets>({
        .name = "list_assets",
        .toolbox = "media",
        .when = "See what is in the bin",
        .description = "List imported assets. Returns {assets:[{index, id, name, kind, dur, w, h, folderId, proxy?}]}; "
                       "proxy, on videos, is the create_proxies state; "
                       "folderId \"\" is the bin root (see list_folders). usage:true adds clips, how many clips use "
                       "each asset (inside composites too), and derived, how many assets were made from it (a "
                       "stabilized render's original; in use even with clips 0; absent when none). There is no "
                       "recording timestamp — \"in the order I shot them\" cannot be recovered from this list; "
                       "sort by name or by the order they were imported.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveUnusedAssets>({
        .name = "remove_unused_assets",
        .toolbox = "media",
        .when = "Clear media no clip uses",
        .description = "Remove every asset no clip uses (inside composites too), in one undo step. Kept: "
                       "composite assets, each a whole nested timeline (kept_composites), and the originals of "
                       "stabilized renders, which re-stabilizing reads (kept_sources); remove_asset takes one "
                       "explicitly. dry_run:true only lists them. Returns {assets:[{id, name, kind}], removed, "
                       "dry_run, kept_composites, kept_sources}. The files on disk are untouched.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListMissingMedia>({
        .name = "list_missing_media",
        .toolbox = "media",
        .when = "Find media whose file is gone",
        .description = "Returns {missing:[{asset, name, path, clips}], n}: assets whose file isn't there any more "
                       "(moved, renamed, or on a drive this session can't see), with how many clips use each. Fix "
                       "them with relink_media.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRelinkMedia>({
        .name = "relink_media",
        .toolbox = "media",
        .when = "Point moved media at its new place",
        .description = "Relinks missing media in one undo step. {from, to}: a folder or drive that moved, e.g. "
                       "{from:\"/mnt/hd/VIDEOS\", to:\"/mnt/x/VIDEOS\"} (from may be another platform's path, e.g. "
                       "\"D:/footage\"): each missing file under from is pointed at the same place under to (assets, "
                       "clips, masks, transcripts, effect files). {search_dir}: finds each missing asset's file by name "
                       "under that folder; match_transcoded:true also matches the same stem with another media extension, "
                       "and ignore_size:true skips the byte-size check. {remap}: applies an explicit {oldPath: newPath} "
                       "map directly (skips size check, still checks existence and ownership; ignores dry_run). "
                       "Missing files of one name it can't tell apart (no known size, or the same "
                       "one) aren't guessed, and a search cut short at 200,000 files relinks nothing. A file is only "
                       "relinked when it's there, isn't another asset's, and is the "
                       "same size as before (unless ignore_size:true or remap); files still in place aren't touched. Returns {relinked:"
                       "[{from, to}], n (paths), matched (from/to only: paths under from), still_missing:[{path, "
                       "reason, tried?, asset?, candidates?}], still_missing_n, truncated?}; lists cut at 200. Error "
                       "locked when a locked track holds one of the clips (a dry_run can't foresee that). "
                       "dry_run:true reports without changing anything.",
    }));
    ops.append(makeOp<&McpDispatcher::opCreateProxies>({
        .name = "create_proxies",
        .toolbox = "media",
        .when = "Make preview proxies for footage",
        .description = "Queue preview proxies (small, fast-decoding copies preview reads instead of the original; "
                       "export always reads the original). Pick assets, the assets of clips, all:true (every video "
                       "in the bin) or all_slow:true (every video that would preview slowly: past 1080p, or "
                       "10-bit HEVC/AV1/VP9; probes each file, error timeout past a minute). A composite isn't a "
                       "video: pick the clips inside it. Built one at a time in the background: poll "
                       "proxy_status. Preview only reads them with useProxies on "
                       "(set_ui_preferences). Not undoable: a proxy is a cache. Returns {queued:[ids], already:"
                       "[{asset, state}], skipped:[{asset|clip, reason: not_video|missing|no_media|gone}], not_slow? (all_slow), queue:"
                       "{busy, progress, current, queued}, useProxies, proxySize, proxyLocation, proxyFolder}.",
    }));
    ops.append(makeOp<&McpDispatcher::opProxyStatus>({
        .name = "proxy_status",
        .toolbox = "media",
        .when = "Check preview proxies",
        .description = "Per-asset proxy state for video assets: none, queued, building, ready (made by Drift at "
                       "the current size) or linked (a file made elsewhere, matched by name). A failed build reads "
                       "none with error. Default every video asset; or pick assets/clips. Returns {proxies:[{asset, "
                       "name, state, error?, location?, path?}], counts:{state: n}, truncated? (rows cut at 500), queue:{busy, "
                       "progress, current, queued}, useProxies, proxySize, proxyLocation, proxyFolder}; picked assets or clips with no video "
                       "come back in skipped. location (ready/linked rows): beside, folder, cache or linked.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveProxies>({
        .name = "remove_proxies",
        .toolbox = "media",
        .when = "Delete preview proxies",
        .description = "Drop queued proxies, stop one being built and delete the proxies Drift made at the current "
                       "size (assets, clips or all:true). A linked proxy (made elsewhere) is never deleted. Not "
                       "undoable. Returns {removed:[ids], kept:[{asset|clip, reason: none|linked|not_video|"
                       "no_media}], queue, useProxies, proxySize, proxyLocation, proxyFolder}.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opCancelProxies>({
        .name = "cancel_proxies",
        .toolbox = "media",
        .when = "Stop building proxies",
        .description = "Empty the proxy queue (automatic ones from import included) and stop the one being built; "
                       "one whose last frames already landed may still finish. Proxies already made stay. Returns "
                       "{cancelled, queue, useProxies, proxySize, proxyLocation, proxyFolder}.",
    }));
    ops.append(makeOp<&McpDispatcher::opRenameAsset>({
        .name = "rename_asset",
        .toolbox = "media",
        .when = "Rename a bin row",
        .description = "Rename an asset in the bin. Does not rename the file on disk. On a composite asset it renames "
                       "that timeline, tab included.",
    }));
    ops.append(makeOp<&McpDispatcher::opListFolders>({
        .name = "list_folders",
        .toolbox = "media",
        .when = "See the bin's folder tree",
        .description = "List media-bin folders. Returns {folders:[{id, name, parentId, count}]}; parentId \"\" is "
                       "the bin root and count is the number of assets directly inside.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opCreateFolder>({
        .name = "create_folder",
        .toolbox = "media",
        .when = "Make a bin folder",
        .description = "Create a media-bin folder. Names need not be unique. Returns {id}.",
    }));
    ops.append(makeOp<&McpDispatcher::opMoveAssetToFolder>({
        .name = "move_asset_to_folder",
        .toolbox = "media",
        .when = "File an asset into a bin folder",
        .description = "Move a bin asset into a folder. Clips on the timeline are unaffected. Returns {asset, "
                       "folderId, changed}.",
    }));
    ops.append(makeOp<&McpDispatcher::opRenameFolder>({
        .name = "rename_folder",
        .toolbox = "media",
        .when = "Rename a bin folder",
        .description = "Rename a media-bin folder. Returns {id, name, changed}.",
    }));
    ops.append(makeOp<&McpDispatcher::opDeleteFolder>({
        .name = "delete_folder",
        .toolbox = "media",
        .when = "Remove a bin folder",
        .description = "Delete a media-bin folder. By default its assets and subfolders move up to its parent, "
                       "as in the app. recursive:true instead removes every subfolder and every asset under it "
                       "from the bin; it fails in_use (changing nothing) if any of those assets has clips on the "
                       "timeline, and locked if one of them is a timeline with a locked track. One undo step. Returns "
                       "{deleted:[folder ids], removedAssets}.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveAsset>({
        .name = "remove_asset",
        .toolbox = "media",
        .when = "Delete a bin row",
        .description = "Remove an asset from the media bin. Refused with in_use while any clip uses it, on any "
                       "timeline; list_assets({usage:true}) counts them. A composite asset is a whole timeline: "
                       "removing it deletes that timeline and everything in it and closes its tab (editing falls "
                       "back to the main timeline); refused with locked when that timeline has a locked track. One undo step.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSourceLabImportChapters>({
        .name = "source_lab_import_chapters",
        .toolbox = "media",
        .when = "Import embedded chapters into Source Lab",
        .description = "Import embedded container chapters from a bin asset into Source Lab ranges in one undo "
                       "step. Loads `asset` into Source Lab when given, or uses the currently loaded Source Lab "
                       "asset when omitted. Returns {asset, imported, ranges}.",
    }));
    ops.append(makeOp<&McpDispatcher::opReplaceAsset>({
        .name = "replace_asset",
        .toolbox = "media",
        .when = "Swap source file",
        .description = "Point an existing bin row at a different file. Every clip using the asset switches to the "
                       "new media, keeping its trim and timeline position — trims past the new file's duration are "
                       "clamped downstream. The file is always re-read, also when it is the same path with new "
                       "content; the call waits for that (15s cap) and returns the asset as now probed (dur, kind) "
                       "with reprobed:[id], or replace_failed; past the cap import_timeout, with pending:true to poll.",
    }));
    ops.append(makeOp<&McpDispatcher::opRefreshAsset>({
        .name = "refresh_asset",
        .toolbox = "media",
        .when = "Re-read a file changed on disk",
        .description = "Re-probe an asset's own file after it was rewritten at the same path, and drop every "
                       "cached decode, thumbnail, waveform and preview proxy of the old content. Keeps the asset's "
                       "name, bin trim and rotation; clips keep the asset and are clamped if the media got "
                       "shorter. Blocks until the probe lands (15s cap). import_media of the same path does this "
                       "on its own when the file's size or modification time changed; use this when they did "
                       "not (e.g. a copy that preserved mtime). Returns {assets:[{id, index, name, kind, dur, "
                       "pending}], stale} — stale:true means the file could not be re-read (or is now another "
                       "kind of media) and the asset still describes the old file.",
    }));
    ops.append(makeOp<&McpDispatcher::opExportAssetImage>({
        .name = "export_asset_image",
        .toolbox = "media",
        .when = "Export a still from an asset",
        .description = "Write an image file from a bin asset (its poster frame for video). Creates parent folders. "
                       "The format follows the path's extension.",
    }));
    ops.append(makeOp<&McpDispatcher::opImportMediaBytes>({
        .name = "import_media_bytes",
        .toolbox = "media",
        .when = "Import from base64",
        .description = "Decode base64 bytes to a file, then import it like import_media. ALWAYS pass an explicit "
                       "`path`: with only `name` the file is written to a temporary directory that is deleted as "
                       "soon as the call returns, leaving the asset pointing at a missing file. Returns the same "
                       "shape as import_media.",
    }));
    ops.append(makeOp<&McpDispatcher::opListFiles>({
        .name = "list_files",
        .toolbox = "media",
        .when = "List files in the workspace",
        .description = "Headless only. List one directory of the workspace: $DRIFT_WORKSPACE, else the folder "
                       "Drift was started in. dir is relative to the workspace (default its root); absolute "
                       "paths must lie inside it, and `..` or a symlink leading out is refused with bad_args. "
                       "glob filters file names (`*.mp4`, `clip_??.mov`); folders are always listed. Returns "
                       "{root, dir, entries:[{name, path, size, isDir, mtime}], truncated?}: path is absolute "
                       "and goes straight to import_media, mtime is ISO 8601 UTC. At most 1000 entries, "
                       "folders first.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opImportUrl>({
        .name = "import_url",
        .toolbox = "media",
        .when = "Download a file and import it",
        .description = "Download an http(s) URL (e.g. a CutWire Synth render_song url) into dir and import it "
                       "into the bin like import_media (import:false only downloads). Headless, dir is confined "
                       "to the workspace and defaults to <workspace>/downloads/; in the editor it is any absolute "
                       "folder and defaults to Drift's app data downloads/. Async: returns {job_id} at "
                       "once; poll get_job({id}) until active is false, or wait_idle. The result is {path, "
                       "name, bytes, url?, assets?:[ids]}; the new assets' probes may still be running, so "
                       "wait_idle({kinds:[\"probe\"]}) before reading their duration. cancel_job stops it. The "
                       "file name comes from name, else the server's Content-Disposition, else the URL path; an "
                       "existing file is never replaced (a -2, -3 suffix is added). Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opInspectPdf>({
        .name = "inspect_pdf",
        .toolbox = "media",
        .when = "Page count of a PDF, and whether the viewer addon is installed",
        .description = "Read-only. Give path for a file, or clip for a PDF clip already on the timeline (adds its "
                       "options: firstPage, lastPage, layout, gridColumns, gap, scrollX, scrollY, zoom, keyframes). "
                       "Returns pageCount (0 when the pdfium addon is missing), addonAvailable and addonId; "
                       "install_addon with that id when it is missing.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetPdfOptions>({
        .name = "set_pdf_options",
        .toolbox = "media",
        .when = "Pages shown and layout of a PDF clip",
        .description = "Choose which pages a PDF clip shows and how they are laid out; only supplied keys change. "
                       "Pages are 1-based and clamp to the document once its page count is known. Scrolling and "
                       "zoom are not set here: keyframe pdf.scrollX, pdf.scrollY (page units) and pdf.zoom "
                       "(0.1..10) with set_keyframe.",
    }));
    ops.append(makeOp<&McpDispatcher::opListCaptureDevices>({
        .name = "list_capture_devices",
        .toolbox = "media",
        .when = "Cameras and microphones available to record",
        .description = "What this machine can record from: {screen, camera, platformChoosesScreen, "
                       "cameras:[{id, description, isDefault}], audioInputs:[{id, description, isDefault, "
                       "loopback}], systemAudioInput, systemAudio}. `screen` false means there is no "
                       "screen-capture backend "
                       "here at all. `platformChoosesScreen` true means the desktop shows its own share picker "
                       "and a person has to answer it — see record_screen. `systemAudioInput` is usually empty: "
                       "recording the machine's own sound needs a loopback device that most systems do not "
                       "publish.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRecordScreen>({
        .name = "record_screen",
        .toolbox = "media",
        .when = "Record the screen to a file in the bin",
        .description = "Start recording the screen. The file lands in the media bin when the recording is "
                       "stopped, not on the timeline. Pass audio_input from list_capture_devices to record "
                       "sound; omit it for a silent recording. One recording at a time.\n\n"
                       "IMPORTANT: where list_capture_devices reports platformChoosesScreen (every Wayland "
                       "desktop), the compositor shows a share dialog that only a person sitting at the machine "
                       "can answer, and nothing is recorded until they do. Tell the user to answer it rather "
                       "than waiting or retrying. Returns {started}; poll capture_status.",
    }));
    ops.append(makeOp<&McpDispatcher::opRecordCamera>({
        .name = "record_camera",
        .toolbox = "media",
        .when = "Record the webcam to a file in the bin",
        .description = "Start recording a camera. Needs no dialog, unlike record_screen. camera defaults to the "
                       "system's default camera; pass audio_input to record sound. The file lands in the bin on "
                       "stop. Returns {started}; poll capture_status.",
    }));
    ops.append(makeOp<&McpDispatcher::opCaptureStatus>({
        .name = "capture_status",
        .toolbox = "media",
        .when = "Whether a recording is running",
        .description = "Returns {recording, seconds, status}. `status` carries what the recording is waiting "
                       "for, which is how to tell a share dialog nobody has answered from a recording that is "
                       "actually running.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opStopRecording>({
        .name = "stop_recording",
        .toolbox = "media",
        .when = "Finish the recording and add it to the bin",
        .description = "Stop the running recording, finish writing the file and import it. Returns {stopped}. "
                       "Ok even when nothing was running.",
    }));
    ops.append(makeOp<&McpDispatcher::opCancelRecording>({
        .name = "cancel_recording",
        .toolbox = "media",
        .when = "Throw the recording away",
        .description = "Stop the running recording and delete its file. Returns {cancelled}. Ok even when "
                       "nothing was running.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetAssetRotation>({
        .name = "set_asset_rotation",
        .toolbox = "media",
        .when = "Fix a sideways video in the bin",
        .description = "Override the bin asset's orientation losslessly (the decoder rotates; nothing is "
                       "re-encoded). degrees is absolute 0/90/180/270; -1 returns to the file's own rotation "
                       "tag. Clips already on the timeline keep their own correction — use set_clip_orientation "
                       "for those. Returns {asset, degrees, changed}.",
    }));
    ops.append(makeOp<&McpDispatcher::opRepairHealth>({
        .name = "repair_health",
        .toolbox = "media",
        .when = "Is a bin video damaged?",
        .description = "The quick structural check of a video asset's MP4/MOV container that runs on import (a few "
                       "box headers, no decode): {asset, health, reason?}. health is ok, damaged or unknown; unknown "
                       "for other containers and until the first check lands (a project just opened): "
                       "wait_idle({kinds:[\"probe\"]}) and ask again. For the full picture add the file with "
                       "repair_add_file and run repair_scan.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRepairList>({
        .name = "repair_list",
        .toolbox = "media",
        .when = "Files in the Media Repair workspace",
        .description = "The Media Repair file list: {files:[{file, name, path, asset?, health, state, progress, verdict, "
                       "frames, error?}], current}. state is idle, scanning, done, failed or cancelled; verdict pending, "
                       "healthy, damaged or unrecoverable. Session-only, not saved with the project.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRepairAddFile>({
        .name = "repair_add_file",
        .toolbox = "media",
        .when = "Put a video in Media Repair",
        .description = "Add a video file (path; it need not be in the bin, and a file whose index is lost usually "
                       "can't be imported at all) or a bin asset to the Media Repair list. Returns {file} (the existing "
                       "id when it is already listed). Then repair_scan.",
    }));
    ops.append(makeOp<&McpDispatcher::opRepairRemoveFile>({
        .name = "repair_remove_file",
        .toolbox = "media",
        .when = "Take a file out of Media Repair",
        .description = "Remove a file from the Media Repair list, cancelling its scan. Nothing on disk changes.",
    }));
    ops.append(makeOp<&McpDispatcher::opRepairSetReference>({
        .name = "repair_set_reference",
        .toolbox = "media",
        .when = "Give a damaged file a reference clip",
        .description = "Set the reference clip for a file: a healthy recording from the same camera and settings, "
                       "whose codec settings let frames recovered from a file without its index be decoded "
                       "(repair_report needs_reference:true asks for one). path or asset; neither clears it. Takes "
                       "effect on the next repair_scan.",
    }));
    ops.append(makeOp<&McpDispatcher::opRepairScan>({
        .name = "repair_scan",
        .toolbox = "media",
        .when = "Check a video for damage and find what is recoverable",
        .description = "Scan a Media Repair file: walk the container, decode-check every frame when it opens, carve "
                       "frames out of the raw data when its index is gone. Async: returns {job_id, file}; poll "
                       "get_job or wait_idle({kinds:[\"repair\"]}), then read repair_report. cancel_job stops it. "
                       "Scanning a file already being scanned returns that job.",
    }));
    ops.append(makeOp<&McpDispatcher::opRepairReport>({
        .name = "repair_report",
        .toolbox = "media",
        .when = "What a scan found",
        .description = "The file's state and its last scan: {file, name, path, state, progress, verdict, container, "
                       "opens, has_index, truncated_at, codec, width, height, fps, duration, frames, decoded_ok, "
                       "concealed, errors, carved, recovered, recovered_keys, param_source, needs_reference, "
                       "findings:[sentences], clean:{in, out}?, can_export_frames, can_rebuild, can_trim}. frames "
                       "counts what repair_export_frames addresses. layout:true adds the byte layout as runs "
                       "{offset, size, kind, health, partial?} over `cells` equal slices of the file (the indexed "
                       "layout, or the recovered one when carved).",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRepairExportFrames>({
        .name = "repair_export_frames",
        .toolbox = "media",
        .when = "Save stills from a damaged video",
        .description = "Write frames of a scanned file as images (damaged ones get a _damaged suffix). Async: returns "
                       "{job_id, directory}; the job result has outputs:[paths] (and assets when import is true).",
    }));
    ops.append(makeOp<&McpDispatcher::opRepairRebuild>({
        .name = "repair_rebuild",
        .toolbox = "media",
        .when = "Rebuild a playable clip from a file without its index",
        .description = "Wrap the frames recovered from a carved file (repair_report can_rebuild) into a new MP4, video "
                       "only. Async: returns {job_id, output}.",
    }));
    ops.append(makeOp<&McpDispatcher::opRepairTrim>({
        .name = "repair_trim",
        .toolbox = "media",
        .when = "Keep the clean part of a damaged video",
        .description = "Stream-copy the longest clean stretch of a file that opens (repair_report clean, can_trim) into "
                       "a new file, no re-encode. Async: returns {job_id, output, in, out}.",
    }));
}

} // namespace drift::mcp
