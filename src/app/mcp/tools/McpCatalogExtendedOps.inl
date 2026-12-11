        ,
        { "remove_asset", "media", "Delete a bin row",
          "Remove an asset from the media bin. Refused with in_use while any clip uses it, on any "
          "timeline; list_assets({usage:true}) counts them. A composite asset is a whole timeline: "
          "removing it deletes that timeline and everything in it and closes its tab (editing falls "
          "back to the main timeline); refused with locked when that timeline has a locked track. One undo step.",
          objectSchema({{QStringLiteral("asset"), assetRefProp()}},
                       {QStringLiteral("asset")}),
          false, true },
        { "source_lab_import_chapters", "media", "Import embedded chapters into Source Lab",
          "Import embedded container chapters from a bin asset into Source Lab ranges in one undo "
          "step. Loads `asset` into Source Lab when given, or uses the currently loaded Source Lab "
          "asset when omitted. Returns {asset, imported, ranges}.",
          objectSchema({{QStringLiteral("asset"), assetRefProp()}}) },
        { "replace_asset", "media", "Swap source file",
          "Point an existing bin row at a different file. Every clip using the asset switches to the "
          "new media, keeping its trim and timeline position — trims past the new file's duration are "
          "clamped downstream. The file is always re-read, also when it is the same path with new "
          "content; the call waits for that (15s cap) and returns the asset as now probed (dur, kind) "
          "with reprobed:[id], or replace_failed; past the cap import_timeout, with pending:true to poll.",
          objectSchema({{QStringLiteral("asset"), assetRefProp()},
                        {QStringLiteral("path"), stringProp(QStringLiteral("Absolute path or file:// URL; must exist"))}},
                       {QStringLiteral("asset"), QStringLiteral("path")}) },
        { "refresh_asset", "media", "Re-read a file changed on disk",
          "Re-probe an asset's own file after it was rewritten at the same path, and drop every "
          "cached decode, thumbnail, waveform and preview proxy of the old content. Keeps the asset's "
          "name, bin trim and rotation; clips keep the asset and are clamped if the media got "
          "shorter. Blocks until the probe lands (15s cap). import_media of the same path does this "
          "on its own when the file's size or modification time changed; use this when they did "
          "not (e.g. a copy that preserved mtime). Returns {assets:[{id, index, name, kind, dur, "
          "pending}], stale} — stale:true means the file could not be re-read (or is now another "
          "kind of media) and the asset still describes the old file.",
          objectSchema({{QStringLiteral("asset"), assetRefProp()}}, {QStringLiteral("asset")}) },
        { "export_asset_image", "media", "Export a still from an asset",
          "Write an image file from a bin asset (its poster frame for video). Creates parent folders. "
          "The format follows the path's extension.",
          objectSchema({{QStringLiteral("asset"), assetRefProp()},
                        {QStringLiteral("path"), stringProp(QStringLiteral("Absolute output path, extension picks the format"))}},
                       {QStringLiteral("asset"), QStringLiteral("path")}) },
        { "import_media_bytes", "media", "Import from base64",
          "Decode base64 bytes to a file, then import it like import_media. ALWAYS pass an explicit "
          "`path`: with only `name` the file is written to a temporary directory that is deleted as "
          "soon as the call returns, leaving the asset pointing at a missing file. Returns the same "
          "shape as import_media.",
          objectSchema({{QStringLiteral("data"), stringProp(QStringLiteral("Base64-encoded file bytes"))},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Filename hint (e.g. clip.mp4). Used only when path is omitted."))},
                        {QStringLiteral("path"), stringProp(QStringLiteral("Absolute write path — strongly recommended; parent folders are created"))}},
                       {QStringLiteral("data")}) },
        // list_files and import_url: headless only (see headlessOnly() in McpCatalog.cpp).
        { "list_files", "media", "List files in the workspace",
          "Headless only. List one directory of the workspace: $DRIFT_WORKSPACE, else the folder "
          "Drift was started in. dir is relative to the workspace (default its root); absolute "
          "paths must lie inside it, and `..` or a symlink leading out is refused with bad_args. "
          "glob filters file names (`*.mp4`, `clip_??.mov`); folders are always listed. Returns "
          "{root, dir, entries:[{name, path, size, isDir, mtime}], truncated?}: path is absolute "
          "and goes straight to import_media, mtime is ISO 8601 UTC. At most 1000 entries, "
          "folders first.",
          objectSchema({{QStringLiteral("dir"), stringProp(QStringLiteral("Folder relative to the workspace root (default the root)"))},
                        {QStringLiteral("glob"), stringProp(QStringLiteral("Wildcard on file names, e.g. *.mp4"))}}),
          true, false, true },
        { "import_url", "media", "Download a file and import it",
          "Headless only. Download an http(s) URL into <workspace>/downloads/ and import it into "
          "the bin like import_media (import:false only downloads). Async: returns {job_id} at "
          "once; poll get_job({id}) until active is false, or wait_idle. The result is {path, "
          "name, bytes, url?, assets?:[ids]}; the new assets' probes may still be running, so "
          "wait_idle({kinds:[\"probe\"]}) before reading their duration. cancel_job stops it. The "
          "file name comes from name, else the server's Content-Disposition, else the URL path; an "
          "existing file is never replaced (a -2, -3 suffix is added). Not undoable.",
          objectSchema({{QStringLiteral("url"), stringProp(QStringLiteral("http:// or https:// URL"))},
                        {QStringLiteral("name"), stringProp(QStringLiteral("File name to save as; sanitised, folders dropped"))},
                        {QStringLiteral("import"), propWithDefault(boolProp(QStringLiteral("Import into the bin once downloaded")), true)}},
                       {QStringLiteral("url")}) },

        { "load_project", "project", "Open a project file",
          "Load a .drift bundle or a JSON document from Save as JSON, replacing the open timeline. "
          "JSON is an import: inspect.path stays empty and save_project still needs a .drift path. "
          "DISCARDS unsaved changes without warning and clears the undo stack — save_project first "
          "if the current project matters (inspect.dirty tells you). Media whose file was rewritten "
          "in place since the project was saved is re-probed before this returns: those asset ids "
          "are in reprobed (new duration, clips clamped if it got shorter), and any that could not "
          "be re-read in stale. Fonts the project embedded and this machine lacked are installed as user "
          "fonts (importedFonts); families still unavailable are in missingFonts as {family, clips, addonId, addonName} "
          "and render with a fallback face. addonId/addonName are non-empty when the project's bundle "
          "recorded a fonts addon that is not installed as the provider of that family (install it "
          "with the addon tools); empty means nothing is known to supply it.",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute .drift or .json path"))}},
                       {QStringLiteral("path")}),
          false, true },
        { "new_project", "project", "Throw away the open timeline and start blank",
          "Discard the current timeline and create an empty project. DISCARDS unsaved changes without "
          "warning and clears the undo stack — check inspect.dirty and save_project first. "
          "Pass width+height (and optionally fps) to set the canvas in the same call; omitted values keep "
          "the project defaults. The user is never prompted with the layout chooser.",
          objectSchema({{QStringLiteral("width"), integerProp(QStringLiteral("Canvas width pixels; requires height"))},
                        {QStringLiteral("height"), integerProp(QStringLiteral("Canvas height pixels; requires width"))},
                        {QStringLiteral("fps"), integerProp(QStringLiteral("Frames per second"))}}),
          false, true },
        { "close_project", "project", "Close the open timeline and return to the start screen",
          "Discard the current timeline and show the start screen, like the header's Close project. "
          "DISCARDS unsaved changes without warning and clears the undo stack — check inspect.dirty "
          "and save_project first. Afterwards the open document is an empty, untitled project; "
          "new_project or load_project leaves the start screen.",
          objectSchema({}),
          false, true },
        { "package_project", "project", "Save bundled copy",
          "Write a copy of the project with all media and the user/system fonts it uses embedded (fonts whose "
          "licence forbids embedding are skipped and reported in the GUI). Async: returns {started:true, path} "
          "immediately — poll inspect({detail:true}).jobs.package.{active,progress} until active is false.",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute output .drift path"))}},
                       {QStringLiteral("path")}) },
        { "cancel_package", "project", "Abort a running package_project",
          "Cancel an in-flight package job. Returns ok even when nothing was running; confirm with "
          "inspect({detail:true}).jobs.package.active.",
          objectSchema({}) },
        { "cancel_export", "project", "Abort a running export_video",
          "Cancel an in-flight export. Returns ok even when nothing was running; confirm with "
          "export_status. Use this before a new export_video if one is already busy.",
          objectSchema({}) },
        { "apply_canvas_crop", "project", "Cut the canvas down to a pixel rectangle",
          "Crop the project canvas to a pixel rectangle, changing the project width/height. Clip "
          "transforms are rebased onto the new canvas. width and height must be > 0.",
          objectSchema({{QStringLiteral("x"), numberProp(QStringLiteral("Left pixels"))},
                        {QStringLiteral("y"), numberProp(QStringLiteral("Top pixels"))},
                        {QStringLiteral("width"), numberProp(QStringLiteral("Width pixels, must be > 0"))},
                        {QStringLiteral("height"), numberProp(QStringLiteral("Height pixels, must be > 0"))}},
                       {QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("width"), QStringLiteral("height")}) },

        { "move_track", "timeline", "Change which lane sits above which",
          "Move a track from one index to another; the tracks between them shift. Every track index "
          "and every track+index clip reference you hold is invalidated — re-read inspect after this.",
          objectSchema({{QStringLiteral("from"), integerProp(QStringLiteral("Source track index"))},
                        {QStringLiteral("to"), integerProp(QStringLiteral("Destination track index"))}},
                       {QStringLiteral("from"), QStringLiteral("to")}) },
        { "set_track_waveform", "timeline", "Toggle the waveform drawing on a lane (cosmetic)",
          "Toggle waveform display on an audio/video track row. Cosmetic — does not affect rendering "
          "or export.",
          objectSchema({{QStringLiteral("track"), integerProp(QStringLiteral("Track index"))},
                        {QStringLiteral("show"), boolProp(QStringLiteral("Show waveform"))}},
                       {QStringLiteral("track"), QStringLiteral("show")}) },
        { "set_track_height", "timeline", "Resize a lane",
          "Set the track's row height multiplier, 0.6..4.0. Cosmetic — does not affect "
          "rendering or export.",
          objectSchema({{QStringLiteral("track"), integerProp(QStringLiteral("Track index"))},
                        {QStringLiteral("scale"), numberProp(QStringLiteral("Height multiplier"), 0.6, 4.0)}},
                       {QStringLiteral("track"), QStringLiteral("scale")}) },
        { "select_clip", "timeline", "Focus one clip",
          "Select exactly one clip, replacing any previous selection. REQUIRED before the "
          "selection-based ops, which take no clip argument: separate_audio, unlink_audio, link_clips, "
          "merge_clips, align_clip_left, align_clip_right, copy_selection, cut_selection. "
          "freeze_frame and paste_at_playhead are playhead-based — seek first, do not select.",
          objectSchema(clipRefProps()) },
        { "clear_selection", "timeline", "Deselect every clip so selection-based ops stop applying",
          "Clear the clip selection. Selection-based ops fail afterwards until you select again.",
          objectSchema({}) },
        { "select_all_clips", "timeline", "Select every clip before copy_selection or cut_selection",
          "Select every clip on the timeline. Useful before copy_selection or cut_selection.",
          objectSchema({}) },
        { "copy_selection", "timeline", "Copy to clipboard",
          "Copy the selected clips to the internal clipboard. Acts on the current selection — call "
          "select_clip or select_all_clips first. Paste with paste_at_playhead.",
          objectSchema({}) },
        { "cut_selection", "timeline", "Cut to clipboard",
          "Cut the selected clips to the internal clipboard, removing them from the timeline. Acts on "
          "the current selection — call select_clip or select_all_clips first.",
          objectSchema({}), false, true },
        { "paste_at_playhead", "timeline", "Drop the copied/cut clips at the playhead",
          "Paste the internal clipboard at the playhead. Requires an earlier copy_selection or "
          "cut_selection; returns ok with no effect when the clipboard is empty. Playhead-based — "
          "seek first; selecting a clip does not change where this lands. Returns {ids:[…], n} of "
          "the new clips.",
          objectSchema({}) },
        { "separate_audio", "timeline", "Pull a video clip's audio onto its own lane",
          "Detach the audio of the selected video clip onto its own audio track. Acts on the current "
          "selection — call select_clip first; fails bad_args when nothing separable is selected.",
          objectSchema({}) },
        { "unlink_audio", "timeline", "Break A/V link",
          "Break the link between paired audio/video clips in the selection so they can be moved and "
          "trimmed independently. Acts on the current selection — call select_clip first; fails "
          "bad_args when no linked clips are selected.",
          objectSchema({}) },
        { "link_clips", "timeline", "Pair clips so they move and trim together",
          "Link two or more selected, currently unlinked clips (typically a video and an audio from "
          "different media) so they select, move, split and delete together, and trimming one moves the "
          "others' matching edge by the same amount, while each keeps its own duration and speed. Acts on the current selection — call select_clips first; fails "
          "bad_args when fewer than two unlinked clips are selected.",
          objectSchema({}) },
        { "make_composite", "timeline", "Collapse clips into one composite clip",
          "Move the selected clips (with their linked audio and pinned adjustments) into a new nested "
          "timeline and put one composite clip in their place, plus a composite item in the bin. "
          "Acts on the current selection — call select_clips first. Only on the main timeline (one "
          "level of nesting: not inside a composite or a new_timeline timeline), and "
          "the selection must not already contain a composite. Returns {clip, sequence, asset}.",
          objectSchema({}) },
        { "dissolve_composite", "timeline", "Turn a composite back into its clips",
          "Release the selected composite clip's inner clips onto the main timeline at their original "
          "times, cut to the composite's trim, and remove the composite. The composite's own effects, "
          "transform, fades and keyframes are discarded. Fails when the composite is ramped, reversed "
          "or not at 1x, and with locked when a locked track would be changed or deleted (a main-timeline "
          "track the clips land on, or the composite's own timeline when this is its last instance). Acts on the current selection — call select_clip first.",
          objectSchema({}) },
        { "open_composite", "timeline", "Edit inside a composite",
          "Open a composite's timeline in its own tab and make it the timeline every other op edits "
          "(tracks, clips, inspect). Composites are the project's other timelines: the ones "
          "make_composite collapses clips into and the ones new_timeline starts. Name it by a "
          "composite clip (clip or track+index), by sequence id, or pass main:true to return to the "
          "main timeline; close_timeline closes a tab. Export always renders the main timeline. "
          "Not an undo step.",
          objectSchema(mergeProps({{QStringLiteral("sequence"), stringProp(QStringLiteral("Sequence id from list_composites"))},
                                   {QStringLiteral("main"), boolProp(QStringLiteral("Switch back to the main timeline"))}},
                                  clipRefProps())) },
        { "list_composites", "timeline", "Composites, their tabs and which is open",
          "List every composite, which means every timeline besides the main one (from make_composite "
          "or new_timeline, empty ones included): {sequence, asset, name, duration, open, active}. "
          "open: its tab is open; active marks the timeline being edited; activeSequence is empty on "
          "the main timeline. rename_asset({asset, name}) renames one; remove_asset deletes one no "
          "clip uses.",
          objectSchema({}), true },
        { "new_timeline", "timeline", "Start an empty timeline (a Short, alt cut)",
          "Create an empty timeline, as Assets panel \u2192 New timeline does: a composite with one video "
          "track at the project's canvas size and fps, plus its composite item in the bin. name "
          "defaults to the first free \"Timeline N\"; names need not be unique, and rename_asset "
          "renames it later. open (default true) opens its tab and makes it the timeline every other "
          "op edits (tracks, clips, inspect), as open_composite does; open:false leaves the edited "
          "timeline as it was. One undo step; redo recreates it without reopening it. It uses the project's canvas, fps and export settings, "
          "and export_video renders it only when given its sequence. Returns {sequence, asset, name, "
          "activeSequence}.",
          objectSchema({{QStringLiteral("name"), stringProp(QStringLiteral("Timeline name (default: the first free \"Timeline N\")"))},
                        {QStringLiteral("open"), boolProp(QStringLiteral("Open its tab and edit it (default true)"))},
                        {QStringLiteral("folder"), stringProp(QStringLiteral("Bin folder id (or unique name) for its bin item; \"\" for the bin root. Default: the folder the user is viewing"))}}) },
        { "close_timeline", "timeline", "Close a timeline's tab",
          "Close a composite timeline's tab (sequence from list_composites or new_timeline). When it "
          "is the timeline being edited, every op goes back to the main timeline. The timeline, its "
          "clips and its bin item stay; open_composite({sequence}) reopens it. The main timeline has "
          "no tab. A sequence whose tab isn't open is a no-op (closed:false). Not an undo step, and "
          "never makes the project unsaved on its own. Returns {closed, activeSequence}.",
          objectSchema({{QStringLiteral("sequence"), stringProp(QStringLiteral("Sequence id from list_composites"))}},
                       {QStringLiteral("sequence")}) },
        { "flatten_composite", "timeline", "Render a composite clip to a video file",
          "Render the composite clip's range to a new video file, add it to the bin and swap the "
          "clip (and audio separated from it) over to it. Async: returns {started:true}; poll "
          "export_status. Transparency around the composite's content becomes the project "
          "background.",
          objectSchema(clipRefProps()) },
        { "merge_clips", "timeline", "Join adjacent clips, or several subtitle clips into one",
          "Merge the selected adjacent clips on one track back into a single clip. Acts on the current "
          "selection — select the clips first; fails bad_args when the selection cannot be merged. "
          "Two or more subtitle clips on one track (select_clips) always merge, gaps allowed: the "
          "result spans first start to last end, holds every cue, and keeps the earliest clip's "
          "style and transform. Pass track instead to merge every subtitle clip on that track, "
          "ignoring the selection.",
          objectSchema({{QStringLiteral("track"),
                         integerProp(QStringLiteral("Merge every subtitle clip on this track"))}}) },
        { "align_clip_left", "timeline", "Snap start to zero",
          "Move the selected clip so it starts at 0. Acts on the current selection — call select_clip "
          "first.",
          objectSchema({}) },
        { "align_clip_right", "timeline", "Snap end to duration",
          "Move the selected clip so it ends at the project duration. Acts on the current selection — "
          "call select_clip first.",
          objectSchema({}) },
        { "set_clip_name", "timeline", "Rename a clip",
          "Set the clip's display name on the timeline. Cosmetic; does not touch the bin asset.",
          objectSchema(mergeProps({{QStringLiteral("name"), stringProp(QStringLiteral("New name, must be non-empty"))}},
                                  clipRefProps()),
                       {QStringLiteral("name")}) },
        { "set_clip_label", "timeline", "Tag a clip with a stable label",
          "Set the clip's label (empty clears it): a tag that survives renames, shown in the "
          "inspector. A split or duplicate gives the copy the next number (intro, intro.2, "
          "intro.3); the original keeps its label. Find clips by it with find_clips.",
          objectSchema(mergeProps({{QStringLiteral("label"), stringProp(QStringLiteral("Label; empty clears it"))}},
                                  clipRefProps()),
                       {QStringLiteral("label")}) },
        { "find_clips", "timeline", "Search clips by label or name",
          "Clips matching every filter given: label (exact; an unnumbered label also finds its "
          "numbered copies; \"\" finds unlabelled clips), name (case-insensitive substring), asset, track, kind. Returns "
          "clips:[{id, track, label, name, kind, start, duration, ...}] in timeline order.",
          objectSchema({{QStringLiteral("label"), stringProp(QStringLiteral("Label, e.g. intro"))},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Part of the name"))},
                        {QStringLiteral("asset"), assetRefProp()},
                        {QStringLiteral("track"), integerProp(QStringLiteral("Track index"))},
                        {QStringLiteral("kind"), stringProp(QStringLiteral("Clip kind, e.g. video, audio, text"))}},
                       {}),
          true, false, true },
        { "add_bookmark", "timeline", "Mark a time",
          "Add a bookmark at `at` seconds. Does not return its index — bookmarks are addressed by "
          "position in inspect({detail:true}).bookmarks, so re-read that before removing or updating.",
          objectSchema({{QStringLiteral("at"), numberProp(QStringLiteral("Seconds"))},
                        {QStringLiteral("label"), stringProp(QStringLiteral("Label"))}},
                       {QStringLiteral("at")}) },
        { "remove_bookmark", "timeline", "Remove a marker by its position in the bookmark list",
          "Remove a bookmark by its position in inspect({detail:true}).bookmarks. Later bookmarks shift "
          "down one index.",
          objectSchema({{QStringLiteral("index"), bookmarkIndexProp()}},
                       {QStringLiteral("index")}),
          false, true },
        { "update_bookmark", "timeline", "Move or relabel an existing marker",
          "Update a bookmark's time and/or label. Pass BOTH at and label: an omitted field is read back "
          "from the existing bookmark, and an out-of-range index is not checked on that path. Verify "
          "the index against inspect({detail:true}).bookmarks first.",
          objectSchema({{QStringLiteral("index"), bookmarkIndexProp()},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Seconds; omitted keeps the current time"))},
                        {QStringLiteral("label"), stringProp(QStringLiteral("Label; omitted keeps the current label"))}},
                       {QStringLiteral("index")}) },
        { "go_to_bookmark", "timeline", "Seek to bookmark",
          "Move the playhead to a bookmark, addressed by its position in "
          "inspect({detail:true}).bookmarks.",
          objectSchema({{QStringLiteral("index"), bookmarkIndexProp()}},
                       {QStringLiteral("index")}) },
        { "bookmark_chapters", "timeline", "Import clip chapters as bookmarks",
          "Import embedded container chapters from a timeline video or audio clip into timeline "
          "bookmarks in one undo step. Returns {added, bookmarks}.",
          objectSchema(clipRefProps()) },
        { "freeze_frame", "timeline", "Hold current frame",
          "Insert a still of the frame under the playhead as a new clip. Uses the playhead, not a clip "
          "argument and not the selection — seek first. Returns {id, track, index} of the new still.",
          objectSchema({}) },

        { "set_flip", "canvas", "Mirror a clip",
          "Set horizontal and/or vertical flip. Omitted axes keep their current value. At least one of "
          "flipH/flipV is required.",
          objectSchema(mergeProps({{QStringLiteral("flipH"), boolProp(QStringLiteral("Flip horizontally"))},
                                   {QStringLiteral("flipV"), boolProp(QStringLiteral("Flip vertically"))}},
                                  clipRefProps())) },
        { "get_clip_crop", "canvas", "Read which part of the source a clip shows",
          "Read a video or image clip's crop. Returns crop: {x, y, w, h} as fractions 0..1 of the "
          "displayed (rotation-corrected) source, angle (straighten, degrees clockwise), cropped "
          "false for the full, unturned frame, and, when the "
          "source size is known, sourceWidth/sourceHeight, the same window in source pixels, and "
          "covered (true when every point of the window shows picture, false when a straighten "
          "leaves transparent corners in it). The "
          "top-level positionX/positionY/scaleX/scaleY/frameW/frameH/box are the clip's canvas placement, not the crop.",
          objectSchema(clipRefProps()),
          true, false, true },
        { "set_clip_crop", "canvas", "Crop a clip to part of its source",
          "Crop a video or image clip to a window of its source, undoable like the inspector's crop. "
          "units normalized (default) takes fractions 0..1; pixels takes source pixels and needs the "
          "source size (see get_clip_crop). Omitted fields keep their current value; reset: true "
          "restores the full, unturned frame. angle straightens: the picture turns clockwise by that "
          "many degrees about its centre (negative = anticlockwise) and the window is cut from the "
          "turned picture, so a tilted horizon can be levelled. When angle is given without x/y/w/h, "
          "the window is refit to stay inside the turned picture: it keeps its centre and aspect and "
          "shrinks only as much as it must (fit, default true then; false keeps the window as is and "
          "leaves transparent corners). With an explicit window, fit defaults to false; fit: true "
          "fits that window. Turning back to 0 does not regrow the window: pass the window or reset. "
          "Omit angle to keep the current one. "
          "The window is clamped inside the source. The clip's frame "
          "(its fit size) follows the new crop's aspect, the way the inspector does it. Does not crop "
          "the project canvas (apply_canvas_crop). Returns crop as get_clip_crop does.",
          objectSchema(mergeProps({{QStringLiteral("x"), numberProp(QStringLiteral("Left edge"))},
                                   {QStringLiteral("y"), numberProp(QStringLiteral("Top edge"))},
                                   {QStringLiteral("w"), numberProp(QStringLiteral("Width, > 0"))},
                                   {QStringLiteral("h"), numberProp(QStringLiteral("Height, > 0"))},
                                   {QStringLiteral("angle"), numberProp(QStringLiteral("Straighten, degrees clockwise"), -180, 180)},
                                   {QStringLiteral("units"),
                                    propWithDefault(enumProp(QStringLiteral("Units of x/y/w/h"),
                                                             {QStringLiteral("normalized"), QStringLiteral("pixels")}),
                                                    QStringLiteral("normalized"))},
                                   {QStringLiteral("fit"), boolProp(QStringLiteral("Refit the window inside the turned picture; default true when only angle is given"))},
                                   {QStringLiteral("reset"), boolProp(QStringLiteral("Restore the full frame; ignores x/y/w/h/angle/fit"))}},
                                  clipRefProps())) },
        { "set_blend_mode", "canvas", "Blend a clip onto the layers below",
          "Set how the clip composites over the layers below it. Unrecognised values silently fall back "
          "to normal.",
          objectSchema(mergeProps({{QStringLiteral("mode"),
                                    enumProp(QStringLiteral("Blend mode; unknown values fall back to normal"),
                                             {QStringLiteral("normal"), QStringLiteral("multiply"),
                                              QStringLiteral("screen"), QStringLiteral("overlay"),
                                              QStringLiteral("add"), QStringLiteral("darken"),
                                              QStringLiteral("lighten"), QStringLiteral("colorBurn"),
                                              QStringLiteral("linearBurn"), QStringLiteral("darkerColor"),
                                              QStringLiteral("colorDodge"), QStringLiteral("lighterColor"),
                                              QStringLiteral("softLight"), QStringLiteral("hardLight"),
                                              QStringLiteral("vividLight"), QStringLiteral("linearLight"),
                                              QStringLiteral("pinLight"), QStringLiteral("hardMix"),
                                              QStringLiteral("difference"), QStringLiteral("exclusion"),
                                              QStringLiteral("subtract"), QStringLiteral("divide"),
                                              QStringLiteral("hue"), QStringLiteral("saturation"),
                                              QStringLiteral("color"), QStringLiteral("luminosity")})}},
                                  clipRefProps()),
                       {QStringLiteral("mode")}) },
        { "set_mask", "canvas", "Show only part of a clip: rectangle, ellipse, freeform, matte",
          "Set the clip's mask. This REPLACES the whole mask — it is not a patch. Every omitted key "
          "reverts to its default, and omitting `shape` turns the mask off entirely, so read the "
          "current mask from inspect({clips:true,detail:true}) and send it back with your changes "
          "merged in. lockAspect is the exception: omitted, the clip's current aspect lock is kept. "
          "To turn clips themselves into a mask, see use_as_mask and convert_clip_to_mask.",
          objectSchema(mergeProps({{QStringLiteral("mask"), maskSchema()}},
                                  clipRefProps()),
                       {QStringLiteral("mask")}) },
        { "use_as_mask", "canvas", "Make clips a live mask over the track below",
          "Use clips as a live mask, as the timeline's Use as mask (nested timeline) does: the clips move "
          "(with their linked partners) into a new composite timeline, and a mask clip over the same span "
          "on the first video track below the lowest of them renders that timeline live (its alpha), so "
          "it masks that track: a title or shape becomes a window onto the footage below. Main timeline "
          "only. Video, image, text, shape, vector and PDF clips; composites, audio, subtitles, adjustments, 3D "
          "and procedural clips are refused (type_mismatch), and so are clips with no video track below "
          "(bad_args). One undo step. Returns {sequence, asset, mask_clip}. open_composite({sequence}) "
          "edits what the mask shows. To change the mask (mediaChannel alpha|luma, fit, invert), read the "
          "whole mask from inspect, change the field and send it all back to set_mask: a partial mask "
          "turns it off. inspect shows sequence on the mask clip's row as sequenceId.",
          objectSchema({{QStringLiteral("clips"),
                         arrayProp(stringProp(QStringLiteral("Clip UUID")),
                                   QStringLiteral("The clips that become the mask, on the main timeline"))}},
                       {QStringLiteral("clips")}) },
        { "convert_clip_to_mask", "canvas", "Turn a video or image clip into a matte below",
          "Replace a video or image clip (and its linked audio) with a luma matte over the same span on "
          "the first video track below it, as the timeline's Convert to mask does: bright areas of the "
          "picture let the track below show. Refused for a retimed or reversed clip and with no video "
          "track below (bad_args with the reason), and for other clip kinds (type_mismatch; use_as_mask "
          "takes titles and shapes). One undo step. Returns {mask_clip}.",
          objectSchema(clipRefProps()), false, true },
        { "set_fade", "canvas", "Fade a clip's audio/video in or out over N seconds",
          "Set fade-in and fade-out lengths in seconds. Omitted ends keep their current value. A fade "
          "reveals the canvas background (the project background colour or blur), not black. Use "
          "set_fade_curve to change the fade's shape.",
          objectSchema(mergeProps({{QStringLiteral("in"), numberProp(QStringLiteral("Fade in seconds"))},
                                   {QStringLiteral("out"), numberProp(QStringLiteral("Fade out seconds"))}},
                                  clipRefProps())) },
        { "set_fade_curve", "canvas", "Make a fade linear, smooth, equal-power or custom",
          "Set the shape of this clip's fades, either by preset (`curve`) or by explicit control "
          "points (`points`, which selects the custom curve). Exactly one of the two is required; when "
          "both are sent, points wins. Passing points opens and closes a transient curve session and "
          "closes any fade-curve session already open. `edge` picks the fade-in, the fade-out or both "
          "(default both); each edge keeps its own curve.",
          objectSchema(mergeProps(
              {{QStringLiteral("curve"),
                enumProp(QStringLiteral("Fade curve preset. Unknown values fall back to smooth."),
                         {QStringLiteral("linear"), QStringLiteral("smooth"),
                          QStringLiteral("equalPower"), QStringLiteral("custom")})},
               {QStringLiteral("points"),
                arrayProp(objectSchema({{QStringLiteral("t"), numberProp(QStringLiteral("Time 0..1 across the fade"))},
                                        {QStringLiteral("g"), numberProp(QStringLiteral("Gain 0..1"))}}),
                          QStringLiteral("Custom curve points, at least two. Selects the custom curve."))},
               {QStringLiteral("edge"),
                enumProp(QStringLiteral("Which fade to shape (default both)"),
                         {QStringLiteral("in"), QStringLiteral("out"), QStringLiteral("both")})}},
              clipRefProps())) },
        { "set_clip_speed", "canvas", "Play a whole clip faster or slower (ramps: set_speed_curve)",
          "Set a single playback rate for the whole clip (1.0 = normal, 2.0 = double speed), 0.25..100. "
          "Keeps the timeline duration and scales the source span (srcOut = srcIn + duration × speed); "
          "the duration only changes when that span would run past the end of the source, where it "
          "becomes (source end − srcIn) / speed. So an untrimmed clip shrinks to fit when sped up, and "
          "a trimmed one plays further into its media. Works on video, audio and composite clips (a "
          "composite plays its nested timeline at that rate); other clips fail bad_args. Clears any "
          "speed curve — use set_speed_curve for a ramp.",
          objectSchema(mergeProps({{QStringLiteral("speed"), numberProp(QStringLiteral("Playback rate, e.g. 0.5 half speed, 2.0 double"))}},
                                  clipRefProps()),
                       {QStringLiteral("speed")}) },
        { "set_clip_preserve_pitch", "canvas", "Keep a sped-up or slowed clip's audio at its pitch",
          "When on (the default), a video or audio clip played faster or slower is time-stretched so its "
          "audio keeps its original pitch. Off lets the pitch follow the speed, like a tape played "
          "faster. Other clips fail bad_args.",
          objectSchema(mergeProps({{QStringLiteral("preservePitch"), boolProp(QStringLiteral("Keep the original pitch"))}},
                                  clipRefProps()),
                       {QStringLiteral("preservePitch")}) },
        { "set_clip_reverse", "canvas", "Play a clip backwards",
          "Play the clip backwards. For video this kicks off an async proxy render — poll "
          "inspect({detail:true}).jobs.reverseRender.{active,progress,status} until active is false before "
          "exporting, and cancel it with cancel_reverse_render.",
          objectSchema(mergeProps({{QStringLiteral("reverse"), boolProp(QStringLiteral("Reversed"))}},
                                  clipRefProps()),
                       {QStringLiteral("reverse")}) },
        { "set_clip_loop", "canvas", "Repeat a clip's trimmed range",
          "Loop a video or audio clip: its In/Out range (srcIn..srcOut) repeats for as long as the clip "
          "runs, so its duration is no longer limited by the source; compact clips then show loop:true. "
          "Lengthen or shorten it with set_duration; set_trim changes the repeated range and "
          "keeps the duration. Turning loop off cuts the clip back to one pass of the range from its head. Fails bad_args on "
          "other clip kinds and on clips with a speed curve.",
          objectSchema(mergeProps({{QStringLiteral("loop"), boolProp(QStringLiteral("Loop on or off"))}},
                                  clipRefProps()),
                       {QStringLiteral("loop")}) },
        { "set_clip_enabled", "canvas", "Enable or disable a clip",
          "A disabled clip stays on the timeline (shown striped) but is skipped by preview and export, "
          "picture and sound; compact clips then show enabled:false. Its linked audio/video partners "
          "follow, and the change is one undo step.",
          objectSchema(mergeProps({{QStringLiteral("enabled"), boolProp(QStringLiteral("Enabled (true) or disabled (false)"))}},
                                  clipRefProps()),
                       {QStringLiteral("enabled")}) },
        { "cancel_reverse_render", "canvas", "Stop reverse proxy",
          "Cancel the in-flight reverse proxy render. Returns ok even when nothing was running; "
          "confirm with inspect({detail:true}).jobs.reverseRender.active.",
          objectSchema({}) },
        { "set_animation", "canvas", "Slide/zoom/pop a clip on entrance or exit",
          "Set the clip's entrance (animIn) or exit (animOut) animation. Only the supplied fields "
          "change. Animations only move the clip; opacity is the fade (set_fade). Setting kind to fade "
          "clears the animation and turns on that edge's fade instead.",
          objectSchema(mergeProps({{QStringLiteral("which"), enumProp(QStringLiteral("Which end of the clip to animate"),
                                                                       {QStringLiteral("animIn"),
                                                                        QStringLiteral("animOut")})},
                                   {QStringLiteral("kind"),
                                    stringProp(QStringLiteral("Animation kind: none, fade (turns on the edge fade "
                                                              "instead), slideUp, slideDown, slideLeft, slideRight, "
                                                              "zoomIn, zoomOut, pop, spinCW, spinCCW, bounce, or an "
                                                              "animation package id from list_animations"))},
                                   {QStringLiteral("duration"), numberProp(QStringLiteral("Seconds"))},
                                   {QStringLiteral("ease"),
                                    enumProp(QStringLiteral("Easing; unknown values fall back to easeOut"),
                                             {QStringLiteral("linear"), QStringLiteral("easeInOut"),
                                              QStringLiteral("easeOut"), QStringLiteral("back")})},
                                   {QStringLiteral("curve"),
                                    enumProp(QStringLiteral("Fade curve used when kind is fade"),
                                             {QStringLiteral("linear"), QStringLiteral("smooth"),
                                              QStringLiteral("equalPower"), QStringLiteral("custom")})}},
                                  clipRefProps()),
                       {QStringLiteral("which")}) },
        { "set_shape_style", "canvas", "Restyle a shape clip's shading layers or geometry",
          "Patch a shape clip. A shape's look is a shading stack like a caption's (fill / stroke / "
          "shadow / glow / extrude layers, each solid, gradient, texture or effect painted): replace it "
          "with `layers`, patch one with `layer`, or use the legacy flat fill/stroke keys, which land on "
          "the \"fill\" and \"stroke\" layers. Only supplied keys change. Applies to shape clips only — "
          "silently does nothing on any other clip type. Numeric fields are validated against the ranges "
          "in the schema, and each geometry knob is read by a subset of shape kinds only. Every layer "
          "field and geometry knob is keyframable as shape.<key> (see set_keyframe).",
          objectSchema(mergeProps({{QStringLiteral("style"), shapeStyleSchema()}},
                                  clipRefProps()),
                       {QStringLiteral("style")}) },

        { "list_shapes", "shapes", "Find a shape id before add_shape",
          "Returns {shapes:[{id, label, cat, kind, aspect}], n} — cat is basic|arrows|bubbles|fun, "
          "aspect the default box width/height. Use id with add_shape or as set_shape_style style.kind.",
          objectSchema({{QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over id/label/cat"))}}),
          true, false, true },
        { "list_stickers", "shapes", "Find a sticker id before add_sticker",
          "Returns {stickers:[{id, label, cat}], n}. Use id with add_sticker.",
          objectSchema({{QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over id/label/cat"))}}),
          true, false, true },
        { "list_emoji", "shapes", "Search emoji by name or group before add_emoji",
          "Returns {emoji:[{id, label, cat}], n, groups:[…]} — id IS the emoji character, which is what "
          "add_emoji takes. q or group is required (the full catalog is ~1900 rows); q also matches "
          "hidden keywords.",
          objectSchema({{QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over name, group and keywords"))},
                        {QStringLiteral("group"), stringProp(QStringLiteral("Exact group name from the groups list"))},
                        {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Max rows"), 1, 2000), 50)}}),
          true, false, true },
        { "list_text_presets", "text", "Text style packs",
          "Returns {presets:[{id, label, sampleText, font, accent?, anim:{in?, out?, loop?}, effects?}], n} "
          "— accent is the word-accent rule of caption packs, anim the pack's animation preset ids, effects the clip effect ids it adds. "
          "Use id as the preset argument to add_text or apply_text_preset. q also matches font and "
          "accent.",
          objectSchema({{QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over id/label"))}}),
          true, false, true },
        { "list_fonts", "text", "Find a font family for set_text style.fontFamily",
          "Returns {fonts:[{id, label, cat}], n} for fonts available on this machine. label is the "
          "family name — use it as style.fontFamily in set_text.",
          objectSchema({{QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over id/label/cat"))},
                        {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Max rows"), 1, 2000), 100)}}),
          true, false, true },
        { "add_shape", "shapes", "Place a shape",
          "Add a builtin shape clip (5 s, centred), creating a shape track when needed. Returns "
          "{id, track, index}; an unknown id fails not_found. Style it afterwards with "
          "set_shape_style (layers fill + stroke, geometry knobs) and animate with set_keyframe "
          "shape.<key>.",
          objectSchema({{QStringLiteral("shape"), stringProp(QStringLiteral("Shape id from list_shapes"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))},
                        {QStringLiteral("track"), integerProp(QStringLiteral("Optional destination track; omitted picks or creates one"))}},
                       {QStringLiteral("shape")}) },
        { "add_sticker", "shapes", "Place a sticker",
          "Add a sticker clip, creating a track when needed. Returns {id, track, index}.",
          objectSchema({{QStringLiteral("sticker"), stringProp(QStringLiteral("Sticker id from list_stickers"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))}},
                       {QStringLiteral("sticker")}) },
        { "add_emoji", "shapes", "Put an emoji character on the timeline",
          "Add an emoji clip. Takes the emoji CHARACTER (e.g. \"🎬\"), not a catalog id. Graphics share "
          "one track type, so with the target span already occupied this stacks onto its own lane "
          "rather than sliding down the timeline; pass track to choose one. Returns {id, track, index}.",
          objectSchema({{QStringLiteral("emoji"), stringProp(QStringLiteral("The emoji character itself, e.g. 🎬"))},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Optional display name for the clip"))},
                        {QStringLiteral("track"), integerProp(QStringLiteral("Graphic track to place on (default: the first free one)"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))}},
                       {QStringLiteral("emoji")}) },

        { "add_text_layer", "text", "Add a fill / stroke / shadow / glow / extrude layer to a caption",
          "Append a shading layer to the clip's text look, at its natural place in the stack "
          "(shadows behind, strokes under the fills, fills on top) unless `at` is given. Returns "
          "{layerId}. Adjust it with set_text_layer; inspect the stack via clip.textStyle.layers. Also "
          "accepts a shape clip (its stack is clip.shapeStyle.layers); add_shape_layer is the same tool.",
          objectSchema(mergeProps({{QStringLiteral("kind"), enumProp(QStringLiteral("Layer kind"),
                                                                      {QStringLiteral("fill"), QStringLiteral("stroke"), QStringLiteral("shadow"), QStringLiteral("glow"), QStringLiteral("extrude")})},
                                   {QStringLiteral("at"), integerProp(QStringLiteral("Insert index (0 = back-most); omitted = natural position"))}},
                                  clipRefProps()),
                       {QStringLiteral("kind")}) },
        { "set_text_layer", "text", "Change one shading layer of a caption or shape",
          "Partial patch of one layer by id (or index). Nested objects (paint, paint.gradient, "
          "paint.effect) merge key by key. Paint kinds: solid, gradient (multi-stop, animatable "
          "offset, offsetSpeed for a moving gradient, space block|line|word|glyph|accentRun), "
          "texture (image path), effect (shine, shimmer, neon-pulse, glitch, chrome, dissolve). "
          "Strokes take strokeAlign center|outside|inside, a dash pattern with dashOffset, trimStart/"
          "trimEnd for a write-on, and sketchLength/sketchDeviation for a hand-drawn wobble. "
          "set_shape_layer is the same tool.",
          objectSchema(mergeProps({{QStringLiteral("id"), stringProp(QStringLiteral("Layer id"))},
                                   {QStringLiteral("index"), integerProp(QStringLiteral("Layer index, when no id"))},
                                   {QStringLiteral("layer"), textLayerSchema(QStringLiteral("Fields to change"))}},
                                  clipRefProps()),
                       {QStringLiteral("layer")}) },
        { "remove_text_layer", "text", "Delete a shading layer",
          "Remove the layer and any keyframes on it. Works on text and shape clips.",
          objectSchema(mergeProps({{QStringLiteral("id"), stringProp(QStringLiteral("Layer id"))}}, clipRefProps()),
                       {QStringLiteral("id")}) },
        { "move_text_layer", "text", "Reorder shading layers",
          "Move the layer to index `to` (0 = back-most, drawn first). Works on text and shape clips.",
          objectSchema(mergeProps({{QStringLiteral("id"), stringProp(QStringLiteral("Layer id"))},
                                   {QStringLiteral("to"), integerProp(QStringLiteral("Destination index"))}},
                                  clipRefProps()),
                       {QStringLiteral("id"), QStringLiteral("to")}) },
        { "add_shape_layer", "canvas", "Add a fill / stroke / shadow / glow / extrude layer to a shape",
          "Same as add_text_layer, on a shape clip: returns {layerId}; a fresh shape already has layers "
          "\"fill\" and \"stroke\". Inspect the stack via clip.shapeStyle.layers.",
          objectSchema(mergeProps({{QStringLiteral("kind"), enumProp(QStringLiteral("Layer kind"),
                                                                      {QStringLiteral("fill"), QStringLiteral("stroke"), QStringLiteral("shadow"), QStringLiteral("glow"), QStringLiteral("extrude")})},
                                   {QStringLiteral("at"), integerProp(QStringLiteral("Insert index (0 = back-most); omitted = natural position"))}},
                                  clipRefProps()),
                       {QStringLiteral("kind")}) },
        { "set_shape_layer", "canvas", "Change one shading layer of a shape",
          "Same as set_text_layer, on a shape clip: partial patch of one layer by id (or index).",
          objectSchema(mergeProps({{QStringLiteral("id"), stringProp(QStringLiteral("Layer id"))},
                                   {QStringLiteral("index"), integerProp(QStringLiteral("Layer index, when no id"))},
                                   {QStringLiteral("layer"), textLayerSchema(QStringLiteral("Fields to change"))}},
                                  clipRefProps()),
                       {QStringLiteral("layer")}) },
        { "remove_shape_layer", "canvas", "Delete a shape's shading layer",
          "Remove the layer and any keyframes on it.",
          objectSchema(mergeProps({{QStringLiteral("id"), stringProp(QStringLiteral("Layer id"))}}, clipRefProps()),
                       {QStringLiteral("id")}) },
        { "move_shape_layer", "canvas", "Reorder a shape's shading layers",
          "Move the layer to index `to` (0 = back-most, drawn first).",
          objectSchema(mergeProps({{QStringLiteral("id"), stringProp(QStringLiteral("Layer id"))},
                                   {QStringLiteral("to"), integerProp(QStringLiteral("Destination index"))}},
                                  clipRefProps()),
                       {QStringLiteral("id"), QStringLiteral("to")}) },
        { "list_text_looks", "text", "One-click text looks",
          "Returns {looks:[{id, label, params:[{id,type,label,default,min,max}]}]}: Plain, Shadow, "
          "Lift, Hollow, Splice, Outline, Echo, Glitch, Neon, Background, Curve, Gradient, Shine, "
          "Chrome, Holographic. apply_text_look rewrites the layer stack from one.",
          objectSchema({}), true, false, true },
        { "apply_text_look", "text", "Give a caption a look (Neon, Shadow, Gradient…)",
          "Rewrite the clip's shading stack from the look's recipe and its params. The style keeps "
          "the look id: re-applying the SAME look with params adjusts just those params (the rest "
          "stay as they are), a different look starts from its defaults. Editing a layer by hand "
          "detaches the look. Clears packId. Fails type_mismatch on a non-text clip.",
          objectSchema(mergeProps({{QStringLiteral("look"), stringProp(QStringLiteral("Look id from list_text_looks"))},
                                   {QStringLiteral("params"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                          {QStringLiteral("description"), QStringLiteral("Param overrides {id: value}")}}}},
                                  clipRefProps()),
                       {QStringLiteral("look")}) },
        { "list_text_animations", "text", "In / Out / Loop text animation presets",
          "Returns {presets:[{id, label, category, slots:[in|out|loop], sampleText, params:[…], "
          "flags:{unitLocked, orderLocked, easeLocked, durationLocked, mirrorForOut, mode}, builtIn, "
          "order}]}. `which` filters to one slot. Every In/Out preset takes duration, stagger, unit "
          "(block|character|word|line), order and ease plus its own params, except the controls its "
          "flags lock; Loop presets take period and amount. Categories: basic, character, word, "
          "kinetic, light, colour, hold, imported (user: ids from import_text_animation), shader. A shader "
          "entry (id \"anim:<packageId>\", flag shader:true, glyphAware:true when it reads the glyph "
          "index) is a GLSL animation package, the same kind list_animations shows plus loop-direction "
          "ones: it takes duration + ease (In/Out) or period (Loop) and its own params, and ignores "
          "unit, stagger and order.",
          objectSchema({{QStringLiteral("which"), enumProp(QStringLiteral("Slot to list for (default all)"),
                                                            {QStringLiteral("in"), QStringLiteral("out"), QStringLiteral("loop")})},
                        {QStringLiteral("q"), stringProp(QStringLiteral("Filter by id/label substring"))}}),
          true, false, true },
        { "set_text_animation", "text", "Animate a caption in, out, or while on screen",
          "Set one of the three animation slots. `preset` picks a preset (a different id resets the "
          "params to its defaults unless keepControls is true; \"none\" clears). `duration`, "
          "`stagger`, `unit`, `order`, `ease` and `params` then fine-tune it — check the preset's "
          "flags from list_text_animations first: unitLocked/orderLocked/easeLocked/durationLocked "
          "mean that control is ignored. `animators` installs an inline AE-style animator tree "
          "instead of a preset (expert). Loop slots take `period` (0 = one pass over the whole clip: "
          "hold motion like tracking-drift) and `amount`. `preset` may be an \"anim:<packageId>\" GLSL "
          "package from list_text_animations. Fails type_mismatch on a non-text clip.",
          objectSchema(mergeProps({{QStringLiteral("which"), enumProp(QStringLiteral("Slot"),
                                                                       {QStringLiteral("in"), QStringLiteral("out"), QStringLiteral("loop")})},
                                   {QStringLiteral("preset"), stringProp(QStringLiteral("Preset id, or none"))},
                                   {QStringLiteral("params"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                          {QStringLiteral("description"), QStringLiteral("Preset params {id: value}")}}},
                                   {QStringLiteral("duration"), numberProp(QStringLiteral("Seconds per unit"), 0.0, 10.0)},
                                   {QStringLiteral("stagger"), numberProp(QStringLiteral("Seconds between units"), 0.0, 2.0)},
                                   {QStringLiteral("unit"), enumProp(QStringLiteral("Unit"),
                                                                     {QStringLiteral("block"), QStringLiteral("character"), QStringLiteral("word"), QStringLiteral("line")})},
                                   {QStringLiteral("order"), enumProp(QStringLiteral("Order"),
                                                                      {QStringLiteral("forward"), QStringLiteral("backward"), QStringLiteral("centerOut"), QStringLiteral("random")})},
                                   {QStringLiteral("ease"), enumProp(QStringLiteral("Ease"),
                                                                     {QStringLiteral("linear"), QStringLiteral("easeIn"), QStringLiteral("easeOut"), QStringLiteral("easeInOut"), QStringLiteral("back"), QStringLiteral("bounce"), QStringLiteral("smooth")})},
                                   {QStringLiteral("period"), numberProp(QStringLiteral("Loop period seconds"), 0.0, 60.0)},
                                   {QStringLiteral("amount"), numberProp(QStringLiteral("Loop strength shortcut, for presets with an amount param"))},
                                   {QStringLiteral("delay"), numberProp(QStringLiteral("Seconds"), 0.0, 10.0)},
                                   {QStringLiteral("durationOverride"), numberProp(QStringLiteral("Seconds: total motion length overriding the preset's timing; 0 = preset default"), 0.0, 60.0)},
                                   {QStringLiteral("keepControls"), boolProp(QStringLiteral("When switching preset, keep duration/stagger/unit/order/ease/period/amount"))},
                                   {QStringLiteral("enabled"), boolProp(QStringLiteral("On/off"))},
                                   {QStringLiteral("animators"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                                             {QStringLiteral("description"), QStringLiteral("Inline animator tree (expert)")}}}},
                                  clipRefProps()),
                       {QStringLiteral("which")}) },
        { "clear_text_animation", "text", "Remove a caption's in/out/loop animation",
          "Empties the slot.",
          objectSchema(mergeProps({{QStringLiteral("which"), enumProp(QStringLiteral("Slot"),
                                                                       {QStringLiteral("in"), QStringLiteral("out"), QStringLiteral("loop")})}},
                                  clipRefProps()),
                       {QStringLiteral("which")}) },
        { "import_text_animation", "text", "Import an After Effects / Lottie text animation as a preset",
          "Reads a Lottie JSON (or .lottie) whose text layer carries animators, or a Drift preset "
          "file, and saves it as a user preset in the given slot's Imported category. Returns {id, "
          "unsupported:[…]} — the list says what the importer had to drop (expressions, 3D rotation…).",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute path to a .json / .lottie / .drifttextanim file"))},
                        {QStringLiteral("which"), enumProp(QStringLiteral("Slot to file it under (default: guessed from the motion)"),
                                                            {QStringLiteral("in"), QStringLiteral("out"), QStringLiteral("loop")})}},
                       {QStringLiteral("path")}) },
        { "apply_text_style_to_all", "text", "Copy a caption's style to every other subtitle clip",
          "Copies this clip's style (layers, look, animation; not its keyframes) to every other "
          "SUBTITLE clip on its track, or in the project with scope project — title (text) clips "
          "are left alone. Returns {changed}.",
          objectSchema(mergeProps({{QStringLiteral("scope"), enumProp(QStringLiteral("track (default) or project"),
                                                                       {QStringLiteral("track"), QStringLiteral("project")})}},
                                  clipRefProps())) },

        { "add_lottie", "motion", "Place a Lottie animation",
          "Add a Lottie (Bodymovin JSON) clip on a graphic track, creating one when needed. The "
          "document is the JSON text itself (inline, up to 8 MB) or an absolute .json path. Plays "
          "once at its own length unless duration is given; loop decides what happens past the "
          "end. Returns {id, track, index} plus the inspect summary: durationSec, width, height, "
          "fps, slots:[{id,type}], namedProperties, expressions, unsupported, hints. Read "
          "unsupported and expressions — Skottie evaluates no expressions, so an animation that "
          "relies on them renders static. A slot override that fails is reported in slotErrors "
          "and does not fail the add.",
          objectSchema({{QStringLiteral("json"), stringProp(QStringLiteral("Lottie JSON text, or an absolute path to a .json file"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))},
                        {QStringLiteral("track"), integerProp(QStringLiteral("Optional destination graphic track; omitted picks or creates one"))},
                        {QStringLiteral("duration"), numberProp(QStringLiteral("Clip length in seconds (default: the animation's own length)"))},
                        {QStringLiteral("fit"), enumProp(QStringLiteral("How the animation fills the clip box (default contain)"),
                                                          {QStringLiteral("contain"), QStringLiteral("cover"), QStringLiteral("stretch")})},
                        {QStringLiteral("loop"), enumProp(QStringLiteral("Past the animation's end: hold the last frame, loop, ping-pong, or hide (default hold)"),
                                                           {QStringLiteral("hold"), QStringLiteral("loop"), QStringLiteral("pingpong"), QStringLiteral("hide")})},
                        {QStringLiteral("offset"), numberProp(QStringLiteral("Seconds into the animation at the clip's start (default 0)"))},
                        {QStringLiteral("slots"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                              {QStringLiteral("description"), QStringLiteral("Slot overrides {id: value}, typed as in set_lottie_slot")}}},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Clip name (default: the document's title)"))}},
                       {QStringLiteral("json")}) },
        { "add_svg", "motion", "Place an SVG as a vector still",
          "Add an SVG clip on a graphic track, drawn as vectors at any size (unlike an image import, "
          "which rasterises once). The document is the SVG text itself or an absolute .svg path. "
          "SMIL animation and scripts are ignored and reported in unsupported. Returns {id, track, "
          "index, width, height, elements:[{id, tag, classes, inDefs, fill, stroke, strokeWidth, "
          "opacity}], unsupported, hints}. Restyle it through slots: svg.fill, svg.stroke, "
          "svg.strokeWidth, svg.opacity for the whole drawing (drawing-wide colours replace paints "
          "the file already has, so fill=\"none\" outlines stay hollow and no stroke is added), or "
          "svg.<elementId>.<fill|stroke|strokeWidth|opacity|visible> for one element from "
          "`elements`. Colour and scalar overrides are keyframable as vector.svg.<…> (colour "
          "channels .r/.g/.b/.a in 0..1); visible takes 0/1 and is not.",
          objectSchema({{QStringLiteral("svg"), stringProp(QStringLiteral("SVG text, or an absolute path to a .svg file"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))},
                        {QStringLiteral("track"), integerProp(QStringLiteral("Optional destination graphic track"))},
                        {QStringLiteral("duration"), numberProp(QStringLiteral("Clip length in seconds (default 5)"))},
                        {QStringLiteral("fit"), enumProp(QStringLiteral("How the drawing fills the clip box (default contain)"),
                                                          {QStringLiteral("contain"), QStringLiteral("cover"), QStringLiteral("stretch")})},
                        {QStringLiteral("slots"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                              {QStringLiteral("description"), QStringLiteral("Overrides {key: value}: svg.fill / svg.stroke (colour), svg.strokeWidth / svg.opacity (number), svg.<id>.<fill|stroke|strokeWidth|opacity|visible>")}}},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Clip name"))}},
                       {QStringLiteral("svg")}) },
        { "inspect_lottie", "motion", "Check a Lottie/SVG before or after placing it",
          "Parse a document and report what it declares and what this renderer will skip, without "
          "touching the timeline: version, fps, durationSec, width, height, layers, slots, "
          "namedProperties, fonts, markers, expressions (property paths that carry an expression — "
          "these render as their static value), unsupported, hints; for an SVG also elements:[{id, "
          "tag, classes, inDefs, fill, stroke, strokeWidth, opacity}], the ids set_lottie_slot's "
          "svg.<id>.* keys address. Give json, svg or path for a document, or clip for one already "
          "on the timeline.",
          objectSchema(mergeProps({{QStringLiteral("json"), stringProp(QStringLiteral("Lottie JSON text"))},
                                   {QStringLiteral("svg"), stringProp(QStringLiteral("SVG text"))},
                                   {QStringLiteral("path"), stringProp(QStringLiteral("Absolute .json or .svg path"))}},
                                  clipRefProps())),
          true, false, true },
        { "set_lottie_source", "motion", "Swap the document under a vector clip",
          "Replace the clip's Lottie/SVG document, keeping its position, length, fit and loop. Slot "
          "overrides survive only for slots the new document declares with the same type. Returns "
          "the inspect summary of the new document.",
          objectSchema(mergeProps({{QStringLiteral("json"), stringProp(QStringLiteral("Lottie JSON text"))},
                                   {QStringLiteral("svg"), stringProp(QStringLiteral("SVG text"))},
                                   {QStringLiteral("path"), stringProp(QStringLiteral("Absolute .json or .svg path"))}},
                                  clipRefProps())) },
        { "set_lottie_options", "motion", "Fit, loop, offset or name of a vector clip",
          "Change how a vector clip plays; only supplied keys change.",
          objectSchema(mergeProps({{QStringLiteral("fit"), enumProp(QStringLiteral("contain | cover | stretch"),
                                                                     {QStringLiteral("contain"), QStringLiteral("cover"), QStringLiteral("stretch")})},
                                   {QStringLiteral("loop"), enumProp(QStringLiteral("hold | loop | pingpong | hide"),
                                                                      {QStringLiteral("hold"), QStringLiteral("loop"), QStringLiteral("pingpong"), QStringLiteral("hide")})},
                                   {QStringLiteral("offset"), numberProp(QStringLiteral("Seconds into the animation at the clip's start"))},
                                   {QStringLiteral("name"), stringProp(QStringLiteral("Clip name"))}},
                                  clipRefProps())) },
        { "set_lottie_slot", "motion", "Override a Lottie slot (template input)",
          "Set one of the animation's declared slots — see list_lottie_slots or the slots array "
          "add_lottie returned. The value must match the slot's type: color takes \"#rrggbb\", "
          "\"#aarrggbb\", a colour name or [r,g,b,a] in 0..1; scalar a number; vec2 [x,y]; text a "
          "string; image an absolute image path. Pass value:null to remove the override (and any "
          "keyframes on it). Fails bad_args on an undeclared slot or a wrong type. Slots are the way "
          "to re-theme an animation; documents without slots can only be edited as JSON and re-sent "
          "with set_lottie_source. An SVG declares no slots and takes the svg.* override keys "
          "instead (see add_svg): svg.fill, svg.stroke, svg.strokeWidth, svg.opacity, or "
          "svg.<elementId>.<fill|stroke|strokeWidth|opacity|visible>.",
          objectSchema(mergeProps({{QStringLiteral("name"), stringProp(QStringLiteral("Slot id"))},
                                   {QStringLiteral("value"), QJsonObject{{QStringLiteral("description"), QStringLiteral("Typed value, or null to clear")}}}},
                                  clipRefProps()),
                       {QStringLiteral("name")}) },
        { "list_lottie_slots", "motion", "Slots a vector clip's document declares",
          "Returns {slots:[{id, type, value?}], n}: every declared slot with the clip's current "
          "override where one is set. For an SVG: the four whole-drawing svg.* keys plus whichever "
          "element overrides are set.",
          objectSchema(clipRefProps()), true, false, true },
        { "get_lottie_source", "motion", "Read a vector clip's document",
          "Returns {kind, inline, path, hash, source} — the full document text, which can be large. "
          "Read it to edit a document that has no slots, then send it back with set_lottie_source.",
          objectSchema(clipRefProps()), true, false, true },

        { "procedural_authoring_guide", "procedural", "How to write a procedural 3D package",
          "Read before create_procedural. Returns {guide} - the full authoring guide (docs/procedural.md): "
          "package layout and manifest, the Lua API, budgets, the shader contract with both camera modes "
          "(world mode + a keyframed Camera clip is the recommended way to animate the view; scene:camera "
          "is for special cases), the unit-space toWorld/toBlock pattern, and a complete worked example.",
          objectSchema({}), true, false, true },
        { "list_procedurals", "procedural", "See installed procedural packages",
          "Returns {procedurals:[{id, name, description, category, user, shaders:[names], params:[{key, "
          "label, type, min, max, default}]}]}. user:true marks packages made with create_procedural.",
          objectSchema({}), true, false, true },
        { "create_procedural", "procedural", "Write a new procedural 3D package",
          "Create a package from a manifest, main.lua and shader pairs. Before anything is installed it is "
          "parsed, main.lua is run at t=0 with default params and camera, and every shader pair is compiled on "
          "the GL thread; failures return bad_manifest, lua_error or shader_compile_failed with errors[], the "
          "Lua log and the driver log per shader, and leave nothing on disk. Returns {id, stats:{meshCount, "
          "vertexCount, instanceCount, triangleCount, elapsedMs}, log, shaders:{name:{ok, log}}, "
          "shaderCheck: ok|skipped, warnings?}. id is user.<slug> and works with add_procedural at once. "
          "Not undoable. Do not call scene:camera in main.lua unless the shot must be self-contained: "
          "leave the script in world mode and frame it with add_camera + set_keyframes (see the guide).",
          objectSchema({{QStringLiteral("slug"), stringProp(QStringLiteral("a-z, 0-9, _ (max 48); the id becomes user.<slug>"))},
                        {QStringLiteral("manifest"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                 {QStringLiteral("description"), QStringLiteral("procedural.json body (displayName, description, category, parameters, maxVertices, maxInstances); id is set for you")}}},
                        {QStringLiteral("files"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                              {QStringLiteral("description"), QStringLiteral("{\"main.lua\": \"<Lua>\", \"lit.vert\": \"<GLSL>\", \"lit.frag\": \"<GLSL>\"} - every shader needs both halves")}}}},
                       {QStringLiteral("slug"), QStringLiteral("manifest"), QStringLiteral("files")}) },
        { "update_procedural", "procedural", "Change a My Procedurals package",
          "Replaces parts of an existing user package by id, keeping the id so clips already using it pick the "
          "change up. Omitted manifest and files stay as they are; files overwrites or adds, remove_files drops "
          "shader files. edits patches files in place with exact-string replacements, applied in order "
          "after files (so a small fix does not need the whole script resent): each old must match its "
          "file exactly once, else the call fails bad_args naming the file and edit index and nothing is "
          "written. Validated like create_procedural. Bundled and add-on packages are refused "
          "(not_user_procedural) - fork those with create_procedural. Not undoable.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Existing user procedural id"))},
                        {QStringLiteral("manifest"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                 {QStringLiteral("description"), QStringLiteral("Full replacement manifest (optional)")}}},
                        {QStringLiteral("files"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                              {QStringLiteral("description"), QStringLiteral("Only the files to overwrite or add, e.g. {\"main.lua\": \"...\"}")}}},
                        {QStringLiteral("edits"), arrayProp(objectSchema({{QStringLiteral("file"), stringProp(QStringLiteral("File name, e.g. main.lua"))},
                                                                          {QStringLiteral("old"), stringProp(QStringLiteral("Exact text to replace; must occur exactly once in the file"))},
                                                                          {QStringLiteral("new"), stringProp(QStringLiteral("Replacement text (may be empty)"))}},
                                                                         {QStringLiteral("file"), QStringLiteral("old"), QStringLiteral("new")}),
                                                            QStringLiteral("Exact-string replacements applied to the package's files, in order, after `files`"))},
                        {QStringLiteral("remove_files"), arrayProp(stringProp(QStringLiteral("Shader file name")),
                                                                    QStringLiteral("Shader files to delete, e.g. [\"old.vert\", \"old.frag\"]"))}},
                       {QStringLiteral("id")}),
          false, false, true },
        { "get_procedural_source", "procedural", "Read a procedural package's code",
          "Returns {id, user, uses, manifest, files:{name: text}} for any package, bundled ones too, to learn "
          "from or fork. uses (user packages only) is how many clips in the project use it.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Id from list_procedurals"))}},
                       {QStringLiteral("id")}), true, false, true },
        { "delete_procedural", "procedural", "Remove a My Procedurals package",
          "Delete a user package. Refuses with in_use when the project has clips of it unless force:true "
          "(those clips keep their data and render nothing). Not undoable.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("User procedural id"))},
                        {QStringLiteral("force"), boolProp(QStringLiteral("Delete even if the project uses it"))}},
                       {QStringLiteral("id")}), false, true },
        { "list_generators", "generators", "See the built-in generator clips and presets",
          "Returns {generators:[{id, name, category, description, defaultDuration, params:[{key, label, type, "
          "min, max, default, options?}]}], presets:[{id, name, kind, duration}]}. Kinds: gen.solid, gen.gradient, "
          "gen.noise, gen.bars, gen.grid, gen.checker, gen.countdown, gen.particles. A preset is a kind with "
          "starting params (particles.confetti, .fireworks, .sparks, .snow, .rain, .smoke, .magicdust, .bubbles). "
          "Enum params take the option's index, bool params 0/1 or true/false, colours \"#rrggbb\" (or "
          "\"#rrggbbaa\" when the param has alpha), point params are two keys \"<key>.x\" and \"<key>.y\".",
          objectSchema({}), true, false, true },
        { "add_generator", "generators", "Place a solid, gradient, noise, test pattern, countdown or particle clip",
          "Add a generator clip on a graphic track, creating one when needed; it fills the canvas (resize it "
          "like any clip) and works in preview and export. id is a kind or preset id from list_generators. "
          "params sets starting values and set_keyframe on proc.<key> animates them (colours, gradient angle "
          "and offset, noise offset and speed, the particle emitter position as proc.emitter.x / proc.emitter.y). "
          "A countdown draws its number with the clip's text style (set_text). Particles are simulated from the "
          "clip start with a fixed step, so a scrub and an export show the same frame; seed changes the "
          "randomness. A moving emitter follows a tracker through the ordinary tracking tools on the clip. "
          "Returns {id, track, index, kind}.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Kind or preset id from list_generators"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))},
                        {QStringLiteral("track"), integerProp(QStringLiteral("Optional destination graphic track; omitted picks or creates one"))},
                        {QStringLiteral("duration"), numberProp(QStringLiteral("Clip length in seconds (default depends on the kind)"))},
                        {QStringLiteral("seed"), integerProp(QStringLiteral("Random seed for noise and particles"))},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Clip name"))},
                        {QStringLiteral("params"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                               {QStringLiteral("description"), QStringLiteral("Starting param values by key, e.g. {\"color\": \"#ff0000\", \"emitter.x\": 0.3}")}}}},
                       {QStringLiteral("id")}) },
        { "set_generator", "generators", "Change a generator clip's params",
          "Set static param values on a generator clip (not keyframes - use set_keyframe with proc.<key> for "
          "animation). params is keyed like add_generator's; the seed is set with seed. One undo step per param.",
          objectSchema(mergeProps({{QStringLiteral("params"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                         {QStringLiteral("description"), QStringLiteral("Param values by key")}}},
                                   {QStringLiteral("seed"), integerProp(QStringLiteral("Random seed"))}},
                                  clipRefProps())) },
        { "list_text_scripts", "text", "See the built-in text script presets",
          "Returns {presets:[{id, name, script}]}: timecode burn-in (timeline or source), frame counter, number "
          "ticker, stopwatch, date and clock, percentage loader. A script is Lua that returns the text for the "
          "frame: it reads ctx (time, timeline, duration, progress, frame, timelineFrame, fps, width, height, "
          "project, clip, source (seconds of the video under it, nil when none), now {year, month, day, hour, "
          "min, sec, wday}) and the helpers timecode(seconds, fps), lerp, clamp, ease(name, t), pad(n, width), "
          "commas(n). It runs in the procedural sandbox: no files, os, clock or random, and a 60 ms limit.",
          objectSchema({}), true, false, true },
        { "set_text_script", "text", "Make a text clip's content a Lua script",
          "Replace a text clip's words with the result of a script evaluated for every frame (timecode, "
          "counters, tickers, clocks), styled like any text. Pass script, or preset from list_text_scripts; an "
          "empty script switches scripting off. Returns {ok, text, error?}: text is what the script says at the "
          "playhead (or the clip start), error the Lua message when it fails (the clip then draws nothing).",
          objectSchema(mergeProps({{QStringLiteral("script"), stringProp(QStringLiteral("Lua source returning a string, a number or a list of strings"))},
                                   {QStringLiteral("preset"), stringProp(QStringLiteral("Preset id from list_text_scripts (used instead of script)"))}},
                                  clipRefProps())) },

        { "add_procedural", "procedural", "Place a procedural 3D clip",
          "Add a clip of an installed package on a graphic track, creating one when needed. It is a 3D layer "
          "the size of the canvas; the whole scene is built by main.lua each frame, in project pixels (origin "
          "top-left, y down, +z away); frame it with a Camera clip (add_camera, set_keyframes with "
          "interpolation \"smooth\" on positionX/positionY/z and anchorX/Y/Z, camera_look_at aimAtTarget) rather than "
          "scene:camera in the script. Params start at the manifest defaults; params sets "
          "starting values, and set_keyframe on proc.<key> animates them later (one key holds a constant). "
          "Returns {id, track, index}.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Package id from list_procedurals"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))},
                        {QStringLiteral("track"), integerProp(QStringLiteral("Optional destination graphic track; omitted picks or creates one"))},
                        {QStringLiteral("duration"), numberProp(QStringLiteral("Clip length in seconds (default 5)"))},
                        {QStringLiteral("seed"), integerProp(QStringLiteral("The script's `seed` global (default 0)"))},
                        {QStringLiteral("params"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                              {QStringLiteral("description"), QStringLiteral("Starting values by param key; unknown keys fail bad_args")}}},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Clip name (default: the package's name)"))}},
                       {QStringLiteral("id")}) },
        { "evaluate_procedural", "procedural", "Run a package's Lua and report the scene",
          "Runs main.lua on the spot (no rendering) and returns {cameraMode: world|own, cameraRead, stats:{"
          "meshCount, vertexCount, instanceCount, triangleCount, luaBytesPeak, elapsedMs}, bounds:{min, max}, "
          "meshes:[{shader, vertices, instances, uniforms}], lights, camera? (own mode), log (print output), "
          "errors}. Give id to try a package with default params plus params overrides, or clip to evaluate a "
          "placed clip as it renders at timeline second t (keyframes, seed and the covering Camera clip "
          "included; params overrides still apply). cameraMode is world when the Camera clip frames the scene "
          "(recommended) and own when the script called scene:camera. Without clip, t is the script's `time`. A script error "
          "returns ok:false lua_error with errors[]. Use it to check bounds and counts without exporting.",
          objectSchema(mergeProps({{QStringLiteral("id"), stringProp(QStringLiteral("Package id (when not evaluating a clip)"))},
                                   {QStringLiteral("t"), numberProp(QStringLiteral("Seconds: script time for id; timeline time for clip (default 0, or the clip start)"))},
                                   {QStringLiteral("params"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                         {QStringLiteral("description"), QStringLiteral("Param overrides by key, e.g. {\"count\": 12, \"tint\": \"#ff8800\"}")}}},
                                   {QStringLiteral("seed"), integerProp(QStringLiteral("Seed for id mode (default 0)"))},
                                   {QStringLiteral("width"), integerProp(QStringLiteral("Canvas width for id mode (default: project)"))},
                                   {QStringLiteral("height"), integerProp(QStringLiteral("Canvas height for id mode (default: project)"))}},
                                  clipRefProps())),
          true, false, true },

        { "add_model3d", "model3d", "Place a 3D model (.glb) or Gaussian splat",
          "Add a glTF binary, or a Gaussian splat scene (.sog, a 3DGS .ply, a .zip or folder bundle holding meta.json/lod-meta.json, or that meta.json), as a model clip on a graphic track, creating one when needed. A model "
          "clip is a 3D layer like any other: its box (positionX/positionY and scaleX/scaleY on its frame) is the front face of the "
          "model's bounding box, z pushes it in depth (+ away from the viewer), rotationX/rotationY/rotation "
          "turn it about the clip's anchor (intrinsic, X then Y then the in-plane spin, the same as a "
          "tilted clip; the world is right-handed, y down, z away), and "
          "perspective is the eye it is seen through when there is no scene camera — set them with "
          "set_transform or set_keyframe like any clip. It occludes and is occluded by other 3D "
          "layers when \"Occlude by depth\" is on in the editor. It starts centred with its largest extent half "
          "the canvas height. scale/depth/rotX/rotY/rotZ are older shorthands still accepted: scale "
          "resizes the box about its centre to that fraction of canvas height, depth sets the "
          "perspective, rotX/rotY/rotZ set the rotations about the model's glTF axes (+y up, +z toward "
          "the viewer; written as rotationX = rotX, rotationY = -rotY, rotation = -rotZ). "
          "modelScale (default 1) resizes the model about the anchor and modelScaleZ (default 1) "
          "multiplies its depth, which is otherwise the geometric mean of the box's width and height "
          "scales. "
          "It is lit by ambient plus up to four point or spot lights (lights), placed like 3D "
          "Relight's across the clip's rect and near or far of the model's centre; they follow the "
          "clip's position and size but not its rotation. Their numbers are keyframable as "
          "model3d.ambient, model3d.modelScale, model3d.modelScaleZ and model3d.light<n>_<x|y|z|intensity|radius|cone|aimX|aimY>. A light's z is in clip heights, + away from the viewer, like the world's. An animated file plays its first animation at its own length unless "
          "duration is given; loop decides what happens past the end. Returns {id, track, index, "
          "animations:[{name, durationSec}], vertexCount, warning?, model3d:{…}}. A splat has no animations or lights "
          "(those options have no effect) and reports splatCount instead of vertexCount.",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute path to a .glb, .sog, .ply, .zip or meta.json file"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))},
                        {QStringLiteral("track"), integerProp(QStringLiteral("Optional destination graphic track; omitted picks or creates one"))},
                        {QStringLiteral("duration"), numberProp(QStringLiteral("Clip length in seconds (default: the first animation's length, 5 s for a static model)"))},
                        {QStringLiteral("animation"), integerProp(QStringLiteral("Index into the file's animations (default 0)"))},
                        {QStringLiteral("loop"), enumProp(QStringLiteral("Past the animation's end: hold the last frame, loop, ping-pong, or hide (default loop)"),
                                                           {QStringLiteral("hold"), QStringLiteral("loop"), QStringLiteral("pingpong"), QStringLiteral("hide")})},
                        {QStringLiteral("offset"), numberProp(QStringLiteral("Seconds into the animation at the clip's start (default 0)"))},
                        {QStringLiteral("scale"), numberProp(QStringLiteral("Shorthand: largest extent as a fraction of canvas height (default 0.5); writes scaleX/scaleY"), 0.01, 10.0)},
                        {QStringLiteral("depth"), numberProp(QStringLiteral("Shorthand: perspective strength 0 (flat) .. 1 (strong); writes perspective"), 0.0, 1.0)},
                        {QStringLiteral("rotX"), numberProp(QStringLiteral("Shorthand: degrees about the model's X axis; writes rotationX = rotX"))},
                        {QStringLiteral("rotY"), numberProp(QStringLiteral("Shorthand: degrees about the model's up axis; writes rotationY = -rotY"))},
                        {QStringLiteral("rotZ"), numberProp(QStringLiteral("Shorthand: degrees about the model's Z axis; writes rotation = -rotZ"))},
                        {QStringLiteral("lights"), model3dLightsProp()},
                        {QStringLiteral("ambient"), numberProp(QStringLiteral("Ambient light 0..1 (default 0.35)"), 0.0, 1.0)},
                        {QStringLiteral("modelScale"), numberProp(QStringLiteral("Uniform size multiplier about the anchor (default 1)"), 0.01, 100.0)},
                        {QStringLiteral("modelScaleZ"), numberProp(QStringLiteral("Extra multiplier on the model's depth only (default 1)"), 0.01, 100.0)},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Clip name (default: the file name)"))}},
                       {QStringLiteral("path")}) },
        { "inspect_model3d", "model3d", "Check a .glb or splat before or after placing it",
          "Parse a model and report what it carries without touching the timeline: animations:[{name, "
          "durationSec}], vertexCount, primitiveCount, materialCount, textureCount, warning (what "
          "the loader had to skip — Draco compression, extra material textures, …). Give path for a "
          "file, or clip for one already on the timeline (adds its model3d options).",
          objectSchema(mergeProps({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute .glb, .sog, .ply, .zip or meta.json path"))}},
                                  clipRefProps())),
          true, false, true },
        { "set_model3d_source", "model3d", "Swap the file under a model clip",
          "Replace the clip's .glb or splat, keeping its transform, length, lighting and keyframes; the "
          "animation index is clamped to the new file. Returns the inspect summary of the new file.",
          objectSchema(mergeProps({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute .glb, .sog, .ply, .zip or meta.json path"))}},
                                  clipRefProps()),
                       {QStringLiteral("path")}) },
        { "set_model3d_options", "model3d", "Animation, loop or lighting of a model clip",
          "Change how a model clip plays and looks; only supplied keys change. Light values set here "
          "are plain (non-keyed) values — use set_keyframe with model3d.<key> to animate them. The "
          "model's placement is its clip transform (set_transform, rotationX/rotationY/z/"
          "perspective keyframes); scale/depth/rotX/rotY/rotZ are accepted as the shorthands "
          "add_model3d describes.",
          objectSchema(mergeProps({{QStringLiteral("animation"), integerProp(QStringLiteral("Index into the file's animations"))},
                                   {QStringLiteral("loop"), enumProp(QStringLiteral("hold | loop | pingpong | hide"),
                                                                      {QStringLiteral("hold"), QStringLiteral("loop"), QStringLiteral("pingpong"), QStringLiteral("hide")})},
                                   {QStringLiteral("offset"), numberProp(QStringLiteral("Seconds into the animation at the clip's start"))},
                                   {QStringLiteral("scale"), numberProp(QStringLiteral("Shorthand: largest extent as a fraction of canvas height; writes scaleX/scaleY"), 0.01, 10.0)},
                                   {QStringLiteral("depth"), numberProp(QStringLiteral("Shorthand: perspective strength 0..1; writes perspective"), 0.0, 1.0)},
                                   {QStringLiteral("rotX"), numberProp(QStringLiteral("Shorthand: writes rotationX = rotX"))},
                                   {QStringLiteral("rotY"), numberProp(QStringLiteral("Shorthand: writes rotationY = -rotY"))},
                                   {QStringLiteral("rotZ"), numberProp(QStringLiteral("Shorthand: writes rotation = -rotZ"))},
                                   {QStringLiteral("lights"), model3dLightsProp()},
                                   {QStringLiteral("ambient"), numberProp(QStringLiteral("Ambient light 0..1"), 0.0, 1.0)},
                                   {QStringLiteral("modelScale"), numberProp(QStringLiteral("Uniform size multiplier about the anchor"), 0.01, 100.0)},
                                   {QStringLiteral("modelScaleZ"), numberProp(QStringLiteral("Extra multiplier on the model's depth only"), 0.01, 100.0)},
                                   {QStringLiteral("name"), stringProp(QStringLiteral("Clip name"))}},
                                  clipRefProps())) },

        { "inspect_pdf", "media", "Page count of a PDF, and whether the viewer addon is installed",
          "Read-only. Give path for a file, or clip for a PDF clip already on the timeline (adds its "
          "options: firstPage, lastPage, layout, gridColumns, gap, scrollX, scrollY, zoom, keyframes). "
          "Returns pageCount (0 when the pdfium addon is missing), addonAvailable and addonId; "
          "install_addon with that id when it is missing.",
          objectSchema(mergeProps({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute .pdf path"))}},
                                  clipRefProps())),
          true, false, true },
        { "set_pdf_options", "media", "Pages shown and layout of a PDF clip",
          "Choose which pages a PDF clip shows and how they are laid out; only supplied keys change. "
          "Pages are 1-based and clamp to the document once its page count is known. Scrolling and "
          "zoom are not set here: keyframe pdf.scrollX, pdf.scrollY (page units) and pdf.zoom "
          "(0.1..10) with set_keyframe.",
          objectSchema(mergeProps({{QStringLiteral("firstPage"), integerProp(QStringLiteral("First page shown, 1-based"), 1, 9999)},
                                   {QStringLiteral("lastPage"), integerProp(QStringLiteral("Last page shown; 0 = through the last page"), 0, 9999)},
                                   {QStringLiteral("layout"), enumProp(QStringLiteral("Pages stacked in a column, side by side in a row, or in a grid"),
                                                                        {QStringLiteral("column"), QStringLiteral("row"), QStringLiteral("grid")})},
                                   {QStringLiteral("gridColumns"), integerProp(QStringLiteral("Columns of the grid layout"), 1, 20)},
                                   {QStringLiteral("gap"), numberProp(QStringLiteral("Space between pages in PDF points (default 12)"), 0.0, 200.0)}},
                                  clipRefProps())) },

        { "add_subtitle_clip", "subtitles", "Empty subtitle lane",
          "Add an empty subtitle clip, creating a subtitle track when needed. Returns {id, track, index}. "
          "Fill it with set_subtitle_cues or import_subtitle_into_clip.",
          objectSchema({{QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))}}) },
        { "import_subtitle_file", "subtitles", "Bring an .srt/.vtt file in as a new subtitle clip",
          "Import an .srt or .vtt file as a NEW subtitle clip. Returns {id, track, index}. Use "
          "import_subtitle_into_clip to fill an existing clip instead.",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute .srt or .vtt path"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))}},
                       {QStringLiteral("path")}) },
        { "import_subtitle_into_clip", "subtitles", "Load into clip",
          "Import a subtitle file into an existing subtitle clip, replacing its cues.",
          objectSchema(mergeProps({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute .srt or .vtt path"))}},
                                  clipRefProps()),
                       {QStringLiteral("path")}) },
        { "export_subtitle_file", "subtitles", "Save a subtitle clip's cues as .srt/.vtt",
          "Write a subtitle clip's cues to a file. The format follows the path's extension (.srt/.vtt). "
          "Cue times are clip-local unless timeline_times is true.",
          objectSchema(mergeProps({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute output path; extension picks the format"))},
                                   {QStringLiteral("timeline_times"), boolProp(QStringLiteral("Offset cues by the clip's start so they match the exported video"))}},
                                  clipRefProps()),
                       {QStringLiteral("path")}) },
        { "set_subtitle_cues", "subtitles", "Replace all cues",
          "REPLACE every cue on a subtitle clip. This is not a merge — cues you leave out are deleted, "
          "so read the current list from inspect({clips:true,cues:true}) or "
          "inspect({clips:true,detail:true}).subtitleCues first when editing. Times "
          "are seconds relative to the clip's start (clip-local). A cue without words keeps the "
          "words, styleId and styleOverride of the existing cue at the same index, re-synced to the new text.",
          objectSchema(mergeProps(
              {{QStringLiteral("cues"),
                arrayProp(objectSchema({{QStringLiteral("start"), numberProp(QStringLiteral("Start seconds"))},
                                        {QStringLiteral("end"), numberProp(QStringLiteral("End seconds"))},
                                        {QStringLiteral("text"), stringProp(QStringLiteral("Caption"))},
                                        {QStringLiteral("words"),
                                         arrayProp(objectSchema({{QStringLiteral("start"), numberProp(QStringLiteral("Seconds from cue start"))},
                                                                 {QStringLiteral("end"), numberProp(QStringLiteral("Seconds from cue start"))},
                                                                 {QStringLiteral("text"), stringProp(QStringLiteral("One word of text"))},
                                                                 {QStringLiteral("role"), integerProp(QStringLiteral("Word role 0-4"), 0, 4)},
                                                                 {QStringLiteral("emoji"), stringProp(QStringLiteral("Emoji shown with the word"))}}),
                                                   QStringLiteral("Optional per-word timing"))},
                                        {QStringLiteral("styleId"), stringProp(QStringLiteral("Optional caption style pack for this cue"))},
                                        {QStringLiteral("styleOverride"), objectSchema({})}}),
                           QStringLiteral("Full cue list; replaces the existing one"))}},
              clipRefProps()),
                       {QStringLiteral("cues")}) },
        { "upsert_subtitle_cue", "subtitles", "Edit cue at playhead",
          "Set the text of the cue under the playhead, creating one if there is none. Uses the "
          "playhead, not a time argument — seek first. Optional words give per-word timing.",
          objectSchema(mergeProps({{QStringLiteral("text"), stringProp(QStringLiteral("Caption text, must be non-empty"))},
                                   {QStringLiteral("words"),
                                    arrayProp(objectSchema({{QStringLiteral("start"), numberProp(QStringLiteral("Seconds from cue start"))},
                                                            {QStringLiteral("end"), numberProp(QStringLiteral("Seconds from cue start"))},
                                                            {QStringLiteral("text"), stringProp(QStringLiteral("One word of text"))},
                                                            {QStringLiteral("role"), integerProp(QStringLiteral("Word role 0-4 (2-4 emphasis); locks the word"), 0, 4)},
                                                            {QStringLiteral("emoji"), stringProp(QStringLiteral("Emoji shown with the word; locks it"))}}),
                                              QStringLiteral("Per-word timing; omit to keep or interpolate"))}},
                                  clipRefProps()),
                       {QStringLiteral("text")}) },
        { "set_subtitle_word", "subtitles", "Edit one caption word",
          "Edit one word of a cue (cue and word are 0-based indices). Times are seconds from the cue start "
          "and are clamped between the neighbouring words. Any of role, emoji, hidden, style or times "
          "locks the word so auto emphasis leaves it alone, unless locked is passed. An empty style {} "
          "clears the word's look override.",
          objectSchema(mergeProps({{QStringLiteral("cue"), integerProp(QStringLiteral("Cue index"), 0, 100000)},
                                   {QStringLiteral("word"), integerProp(QStringLiteral("Word index within the cue"), 0, 10000)},
                                   {QStringLiteral("start"), numberProp(QStringLiteral("Seconds from cue start"))},
                                   {QStringLiteral("end"), numberProp(QStringLiteral("Seconds from cue start"))},
                                   {QStringLiteral("text"), stringProp(QStringLiteral("Replacement text, one token"))},
                                   {QStringLiteral("role"), integerProp(QStringLiteral("Word role -1 inherit, 0 base, 2-4 emphasis"), -1, 4)},
                                   {QStringLiteral("emoji"), stringProp(QStringLiteral("Emoji shown with the word; empty clears"))},
                                   {QStringLiteral("hidden"), boolProp(QStringLiteral("Hide the word from the caption"))},
                                   {QStringLiteral("locked"), boolProp(QStringLiteral("Override the automatic lock"))},
                                   {QStringLiteral("style"), objectSchema({{QStringLiteral("color"), stringProp(QStringLiteral("#RRGGBB"))},
                                                                          {QStringLiteral("scale"), numberProp(QStringLiteral("Size factor, 1 = unchanged"))},
                                                                          {QStringLiteral("bold"), boolProp(QStringLiteral("Bold"))},
                                                                          {QStringLiteral("italic"), boolProp(QStringLiteral("Italic"))}})}},
                                  clipRefProps()),
                       {QStringLiteral("cue"), QStringLiteral("word")}) },
        { "split_subtitle_cue", "subtitles", "Split a cue before a word",
          "Cut a cue in two before the given word (index 1 or more); the second cue starts at that word's time.",
          objectSchema(mergeProps({{QStringLiteral("cue"), integerProp(QStringLiteral("Cue index"), 0, 100000)},
                                   {QStringLiteral("word"), integerProp(QStringLiteral("First word of the new cue"), 1, 10000)}},
                                  clipRefProps()),
                       {QStringLiteral("cue"), QStringLiteral("word")}) },
        { "merge_subtitle_cues", "subtitles", "Merge a cue with the next one",
          "Join a cue and the one after it into one cue, keeping per-word timing.",
          objectSchema(mergeProps({{QStringLiteral("cue"), integerProp(QStringLiteral("Index of the first cue"), 0, 100000)}},
                                  clipRefProps()),
                       {QStringLiteral("cue")}) },
        { "list_whisper_languages", "subtitles", "Pick a language id before generate_subtitles",
          "Returns {languages:[{id, label}]}. Pass an id as generate_subtitles.language.",
          objectSchema({}), true, false, true },
        { "generate_subtitles", "subtitles", "Auto transcribe, including word-by-word captions",
          "Transcribe audio with Whisper into a new subtitle clip. Sources: clips (several UUIDs), "
          "else track+start+end (every video/audio clip on that track in the range), else one clip "
          "ref. Several sources produce ONE subtitle clip spanning them; they must not overlap in "
          "time (bad_args). Async: returns {started:true} immediately — poll "
          "inspect({detail:true}).jobs.subtitleGen.{active,progress,status} until active is false. Cancel "
          "with cancel_subtitle_generation. For word-by-word captions pass max_words_per_cue:1. Run "
          "this AFTER remove_silence — silence removal shifts the timeline and would invalidate cue "
          "times.",
          objectSchema(mergeProps({{QStringLiteral("language"), stringProp(QStringLiteral("Language id from list_whisper_languages; omitted auto-detects"))},
                                   {QStringLiteral("max_words_per_cue"), numberProp(QStringLiteral("Cap words per caption; omit or 0 for the recommended length. Short caps drift slightly out of sync."))},
                                   {QStringLiteral("clips"), arrayProp(stringProp(QStringLiteral("Clip UUID")),
                                                                        QStringLiteral("Video/audio clips to caption together"))},
                                   {QStringLiteral("start"), numberProp(QStringLiteral("Range start seconds (with track and end)"))},
                                   {QStringLiteral("end"), numberProp(QStringLiteral("Range end seconds (with track and start)"))}},
                                  clipRefProps())) },
        { "transcribe", "transcript", "Word-level transcript of a clip's media",
          "Transcribe the whole source file behind an asset or clip, once: the result is stored on "
          "the asset (in source time) and survives every later cut, trim, reorder and undo, so "
          "get_transcript, cut_words and generate_subtitles reuse it. engine \"local\" = Whisper "
          "+ word-timing aligner (align-model addon for the language) + Silero VAD when "
          "installed; \"elevenlabs\" = Scribe, which keeps fillers (um, uh), tags audio events "
          "and can label speakers (BILLABLE, needs the user's key). Async: returns {jobs:[{asset, "
          "job_id}], cached:[asset]}; poll get_job. Already-transcribed media returns cached unless force.",
          objectSchema(mergeProps(
              {{QStringLiteral("asset"), stringProp(QStringLiteral("Asset id (alternative to clip)"))},
               {QStringLiteral("clips"), arrayProp(stringProp(QStringLiteral("Clip UUID")), QStringLiteral("Transcribe each clip's media"))},
               {QStringLiteral("engine"), propWithDefault(enumProp(QStringLiteral("Transcriber"), {QStringLiteral("local"), QStringLiteral("elevenlabs")}), QStringLiteral("local"))},
               {QStringLiteral("language"), stringProp(QStringLiteral("Language code (en, de, …); omit to auto-detect"))},
               {QStringLiteral("diarize"), propWithDefault(boolProp(QStringLiteral("Label who speaks each word (local needs diarize-model)")), false)},
               {QStringLiteral("num_speakers"), numberProp(QStringLiteral("Known speaker count; helps diarization"))},
               {QStringLiteral("align"), propWithDefault(boolProp(QStringLiteral("local: measure word timings with the aligner when one is installed")), true)},
               {QStringLiteral("keyterms"), arrayProp(stringProp(QStringLiteral("Term")), QStringLiteral("elevenlabs: names and jargon to bias recognition toward"))},
               {QStringLiteral("force"), propWithDefault(boolProp(QStringLiteral("Re-transcribe even if a transcript exists")), false)}},
              clipRefProps())) },
        { "get_transcript", "transcript", "Read what was said, with times",
          "The primary way to read footage. Pass asset (source seconds), clip (timeline seconds, "
          "only the part of the media that clip plays) or start+end (timeline, every audible clip). "
          "view phrases (default): lines broken on silence >= break_on_silence or speaker change, "
          "plus `compact` text \"[start-end] S1 text\" — the cheapest way to read a whole take. "
          "view words: every word with a stable index i (into the asset's transcript) for cut_words. "
          "Paginate with offset/limit; next_offset is set when more remain. Fillers and audio events "
          "are included unless include narrows it. `stale` = the source file changed since.",
          objectSchema(mergeProps(
              {{QStringLiteral("asset"), stringProp(QStringLiteral("Asset id"))},
               {QStringLiteral("start"), numberProp(QStringLiteral("Timeline start seconds (range mode)"))},
               {QStringLiteral("end"), numberProp(QStringLiteral("Timeline end seconds (range mode)"))},
               {QStringLiteral("view"), propWithDefault(enumProp(QStringLiteral("Shape of the answer"), {QStringLiteral("phrases"), QStringLiteral("words"), QStringLiteral("text")}), QStringLiteral("phrases"))},
               {QStringLiteral("break_on_silence"), propWithDefault(numberProp(QStringLiteral("phrases: start a new line after a gap this long (s)")), 0.7)},
               {QStringLiteral("max_words"), numberProp(QStringLiteral("phrases: cap words per line"))},
               {QStringLiteral("include"), arrayProp(enumProp(QStringLiteral("Token kind"), {QStringLiteral("fillers"), QStringLiteral("events")}), QStringLiteral("Only these extra token kinds (default: all)"))},
               {QStringLiteral("offset"), numberProp(QStringLiteral("First entry to return"))},
               {QStringLiteral("limit"), numberProp(QStringLiteral("Entries per page (phrases 200, words 400)"))}},
              clipRefProps())),
          true, false, true },
        { "cut_words", "transcript", "Cut words out of a clip",
          "Remove words from a clip by transcript index ([i, j] runs from get_transcript view "
          "words, stable across edits) or by text (\"um\", or match phrase for an exact word "
          "sequence). Cuts land between words: snap boundary (default) also takes the pause "
          "around the removed words, keeping `padding` of air beside the words that stay; snap "
          "silence cuts at the quietest point of each gap instead. Linked audio/video are cut "
          "together, what follows ripples, each cut gets a de-click ramp. One undo step. "
          "dry_run returns the plan without editing. Returns {removed:[{start,end,text}] "
          "(timeline, before the edit), removed_words, clips, delta}.",
          objectSchema(mergeProps(
              {{QStringLiteral("words"), arrayProp(arrayProp(numberProp(QStringLiteral("Word index")), QStringLiteral("[i, j] inclusive")),
                                                   QStringLiteral("Runs of word indices to remove"))},
               {QStringLiteral("text"), QJsonObject{{QStringLiteral("description"), QStringLiteral("A word or phrase (or a list) to remove wherever it is said in this clip")}}},
               {QStringLiteral("match"), propWithDefault(enumProp(QStringLiteral("text matches single words, or the whole phrase in order"), {QStringLiteral("word"), QStringLiteral("phrase")}), QStringLiteral("word"))},
               {QStringLiteral("snap"), propWithDefault(enumProp(QStringLiteral("Where in each gap to cut"), {QStringLiteral("boundary"), QStringLiteral("silence")}), QStringLiteral("boundary"))},
               {QStringLiteral("padding"), propWithDefault(numberProp(QStringLiteral("Air kept beside remaining words, seconds (0.03–0.2)"), 0.03, 0.2), 0.05)},
               {QStringLiteral("declick"), propWithDefault(numberProp(QStringLiteral("Audio ramp at each cut, seconds; 0 = off"), 0, 0.5), 0.03)},
               {QStringLiteral("dry_run"), propWithDefault(boolProp(QStringLiteral("Report the cuts without making them")), false)}},
              clipRefProps())) },
        { "keep_ranges", "transcript", "Keep only these source ranges of a clip",
          "Rebuild a clip from source-time ranges, in the order given (reordering is fine): an "
          "edit decision list for one clip. Ranges are source seconds (get_transcript({asset}) "
          "times), padded by `padding`, may reach outside the clip's current trim, and touching "
          "ranges play as one. Linked partners follow; later clips ripple; cut edges get a "
          "de-click ramp. Refuses speed-ramped clips. One undo step. Returns {clips:[{id, "
          "src_start, src_end, start, end}], duration, delta}.",
          objectSchema(mergeProps(
              {{QStringLiteral("ranges"), arrayProp(objectSchema({{QStringLiteral("start"), numberProp(QStringLiteral("Source seconds"))},
                                                                  {QStringLiteral("end"), numberProp(QStringLiteral("Source seconds"))}},
                                                                 {QStringLiteral("start"), QStringLiteral("end")}),
                                                    QStringLiteral("Source ranges to keep, in play order"))},
               {QStringLiteral("padding"), propWithDefault(numberProp(QStringLiteral("Seconds added to both ends of each range"), 0, 1), 0.0)},
               {QStringLiteral("declick"), propWithDefault(numberProp(QStringLiteral("Audio ramp at each cut, seconds; 0 = off"), 0, 0.5), 0.03)},
               {QStringLiteral("ripple"), propWithDefault(boolProp(QStringLiteral("Move later clips to follow the new length")), true)}},
              clipRefProps()),
                       {QStringLiteral("ranges")}) },
        { "assemble", "transcript", "Build a sequence from an edit decision list",
          "Place takes from several assets back to back: edl [{asset, start, end}] in source "
          "seconds, in play order (best take of each beat, any source). Appends to the end of "
          "`track` (default: the usual track for the first asset) unless `at` is given; video "
          "brings its linked audio. One undo step; nothing is left behind on failure. Returns "
          "{clips:[{id, src_start, src_end, start, end}], track, end}.",
          objectSchema({{QStringLiteral("edl"), arrayProp(objectSchema({{QStringLiteral("asset"), stringProp(QStringLiteral("Asset id"))},
                                                                        {QStringLiteral("start"), numberProp(QStringLiteral("Source seconds"))},
                                                                        {QStringLiteral("end"), numberProp(QStringLiteral("Source seconds"))}},
                                                                       {QStringLiteral("asset"), QStringLiteral("start"), QStringLiteral("end")}),
                                                          QStringLiteral("Ranges in play order"))},
                        {QStringLiteral("track"), numberProp(QStringLiteral("Target track index"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds to start at (default: after the track's last clip)"))},
                        {QStringLiteral("padding"), propWithDefault(numberProp(QStringLiteral("Seconds added to both ends of each range"), 0, 1), 0.0)},
                        {QStringLiteral("declick"), propWithDefault(numberProp(QStringLiteral("Audio ramp at each cut, seconds"), 0, 0.5), 0.03)}},
                       {QStringLiteral("edl")}) },
        { "diarize", "transcript", "Who speaks when",
          "Label speakers in an asset's (or clip's) whole source file with the local diarize-model "
          "addon. Async: returns {job_id}; the job result is {speakers, segments:[{start,end,speaker}]} "
          "in source seconds, and an existing transcript gets its words labelled S1, S2… (read with "
          "get_transcript). transcribe({diarize:true}) does both in one pass.",
          objectSchema(mergeProps(
              {{QStringLiteral("asset"), stringProp(QStringLiteral("Asset id (alternative to clip)"))},
               {QStringLiteral("num_speakers"), numberProp(QStringLiteral("Known speaker count; otherwise estimated"))},
               {QStringLiteral("threshold"), propWithDefault(numberProp(QStringLiteral("Cosine distance cut; lower finds more speakers"), 0, 2), 0.5)},
               {QStringLiteral("min_on"), propWithDefault(numberProp(QStringLiteral("Drop turns shorter than this (s)")), 0.3)},
               {QStringLiteral("min_off"), propWithDefault(numberProp(QStringLiteral("Bridge same-speaker gaps shorter than this (s)")), 0.5)}},
              clipRefProps())) },
        { "cancel_subtitle_generation", "subtitles", "Abort a running generate_subtitles",
          "Cancel in-flight subtitle generation. Returns ok even when nothing was running; confirm "
          "with inspect({detail:true}).jobs.subtitleGen.active.",
          objectSchema({}) },

        { "set_effect_enabled", "effects", "Bypass a video effect without losing its settings",
          "Bypass or re-enable one video effect without removing it; it keeps its stack position and "
          "parameters. Pick it by index (stack position) or by effect: a stack position, or a catalog "
          "id such as \"film.grain\" when the clip has exactly one effect of that id (bad_args lists "
          "the positions when it has several; not_found when there is no such effect). The reply's effectIndex is the stack position it changed.",
          objectSchema(effectOpProps({{QStringLiteral("index"), effectIndexProp()},
                                      {QStringLiteral("effect"),
                                       QJsonObject{{QStringLiteral("type"), QJsonArray{QStringLiteral("integer"), QStringLiteral("string")}},
                                                   {QStringLiteral("description"), QStringLiteral("The effect: stack position, or catalog id from list_effects")}}},
                                      {QStringLiteral("enabled"), boolProp(QStringLiteral("Enabled"))}}),
                       {QStringLiteral("clip"), QStringLiteral("enabled")}) },
        { "move_effect", "effects", "Change the order a clip's effects render in",
          "Move a video effect to a different stack position. Effects render in stack order, so this "
          "changes the result. All indices between from and to shift.",
          objectSchema(mergeProps({{QStringLiteral("from"), effectIndexProp()},
                                   {QStringLiteral("to"), integerProp(QStringLiteral("Destination stack position"))}},
                                  clipRefProps()),
                       {QStringLiteral("from"), QStringLiteral("to")}) },
        { "set_effect_color_param", "effects", "Color effect param",
          "Set a color-typed effect parameter. Use this instead of set_effect_param for params whose "
          "type is color in list_effects. Fails not_found on a key the effect has no colour parameter "
          "for, or a stack index that isn't there.",
          objectSchema(effectOpProps({{QStringLiteral("index"), effectIndexProp()},
                                   {QStringLiteral("key"), stringProp(QStringLiteral("Parameter key from list_effects"))},
                                   {QStringLiteral("value"), stringProp(QStringLiteral("Color #RRGGBB; alpha is not carried, effect colours bind as vec3"))}}),
                       {QStringLiteral("clip"), QStringLiteral("index"), QStringLiteral("key"), QStringLiteral("value")}) },
        { "set_audio_effect_enabled", "effects", "Toggle audio effect",
          "Bypass or re-enable an audio effect without removing it.",
          objectSchema(effectOpProps({{QStringLiteral("index"), effectIndexProp()},
                                   {QStringLiteral("enabled"), boolProp(QStringLiteral("Enabled"))}}),
                       {QStringLiteral("clip"), QStringLiteral("index"), QStringLiteral("enabled")}) },
        { "move_audio_effect", "effects", "Reorder audio effect",
          "Move an audio effect to a different stack position. Audio effects process in stack order.",
          objectSchema(mergeProps({{QStringLiteral("from"), effectIndexProp()},
                                   {QStringLiteral("to"), integerProp(QStringLiteral("Destination stack position"))}},
                                  clipRefProps()),
                       {QStringLiteral("from"), QStringLiteral("to")}) },
        { "list_effect_templates", "effects", "Find a preset bundle id before apply_effect_template",
          "Returns {templates:[{id, label, cat}]} — preset bundles of effects and parameters. Use id "
          "with apply_effect_template.",
          objectSchema({}), true, false, true },
        { "apply_effect_template", "effects", "Drop a preset effect bundle onto a clip",
          "Apply a preset effect pack to a clip, appending its effects to the clip's stack.",
          objectSchema(mergeProps({{QStringLiteral("template"), stringProp(QStringLiteral("Template id from list_effect_templates"))}},
                                  clipRefProps()),
                       {QStringLiteral("template")}) },
        { "set_transition_kind", "effects", "Change transition type",
          "Swap an existing transition to another kind. This clears its parameter overrides.",
          objectSchema({{QStringLiteral("track"), integerProp(QStringLiteral("Track index the transition lives on"))},
                        {QStringLiteral("id"), transitionIdProp()},
                        {QStringLiteral("kind"), stringProp(QStringLiteral("Transition id from list_transitions"))}},
                       {QStringLiteral("track"), QStringLiteral("id"), QStringLiteral("kind")}) },
        { "set_transition_duration", "effects", "Make a transition longer or shorter",
          "Set a transition's length in seconds. Ignored when the two clips physically overlap — the "
          "overlap dictates the duration there.",
          objectSchema({{QStringLiteral("track"), integerProp(QStringLiteral("Track index"))},
                        {QStringLiteral("id"), transitionIdProp()},
                        {QStringLiteral("duration"), numberProp(QStringLiteral("Seconds"))}},
                       {QStringLiteral("track"), QStringLiteral("id"), QStringLiteral("duration")}) },
        { "set_transition_param", "effects", "Tweak one numeric setting of a transition",
          "Set one numeric transition parameter. Fails not_found on an unknown transition id or a "
          "key the transition doesn't declare; take keys from the transition's params in "
          "list_transitions.",
          objectSchema({{QStringLiteral("track"), integerProp(QStringLiteral("Track index"))},
                        {QStringLiteral("id"), transitionIdProp()},
                        {QStringLiteral("key"), stringProp(QStringLiteral("Param key from list_transitions"))},
                        {QStringLiteral("value"), numberProp(QStringLiteral("Value"))}},
                       {QStringLiteral("track"), QStringLiteral("id"), QStringLiteral("key"),
                        QStringLiteral("value")}) },

        { "move_keyframe", "keyframes", "Move a key",
          "Move a keyframe from one time to another, optionally changing its value. `from` must match "
          "an existing key — confirm with list_keyframes. When value is omitted the property's current "
          "value at `from` is carried over.",
          objectSchema(mergeProps({{QStringLiteral("prop"), animPropProp()},
                                   {QStringLiteral("from"), numberProp(QStringLiteral("Existing key's timeline seconds"))},
                                   {QStringLiteral("to"), numberProp(QStringLiteral("New timeline seconds"))},
                                   {QStringLiteral("value"), numberProp(QStringLiteral("Optional new value; omitted keeps the value at `from`"))}},
                                  clipRefProps()),
                       {QStringLiteral("prop"), QStringLiteral("from"), QStringLiteral("to")}) },

        { "list_fade_curve", "speed", "Read custom fade shape",
          "Returns {points:[{t,g}]} for the clip's custom fade curve; `edge` (in|out, default in) picks the fade. Despite being a read, this opens "
          "and closes a transient session and will CLOSE any fade-curve session already open. Fails "
          "bad_args on clips that cannot carry a custom fade. Write with set_fade_curve (canvas).",
          objectSchema(mergeProps({{QStringLiteral("edge"),
                                    enumProp(QStringLiteral("Which fade to read (default in)"),
                                             {QStringLiteral("in"), QStringLiteral("out")})}},
                                  clipRefProps())), false, false, true },

        { "segmentation_status", "segmentation", "Check the cutout models are installed before segmenting",
          "Returns {available, model, backends}. Check available is true before any other segmentation "
          "op — the models ship separately and the session ops do not report their absence. backends "
          "lists what is installed: sam2 takes hint points and can cut out anything; rvm takes no "
          "points at all and cuts out people only, with a soft edge.",
          objectSchema({}), true, false, true },
        { "begin_segmentation_session", "segmentation", "Open segment UI state",
          "Open an interactive segmentation session on one frame of a clip. REQUIRED before "
          "set_segmentation_frame, add/remove/clear_segmentation_point, and run_segmentation — those "
          "ops do not check, and return ok while doing nothing when no session is open. Close with "
          "end_segmentation_session. Prefer segment_clip for a single one-shot cutout.",
          objectSchema(mergeProps({{QStringLiteral("at"), numberProp(QStringLiteral("Frame seconds (default: playhead)"))},
                                   {QStringLiteral("forTemplate"), boolProp(QStringLiteral("Template mode: produce a reusable mask instead of editing this clip"))}},
                                  clipRefProps())) },
        { "end_segmentation_session", "segmentation", "Abandon a segmentation session without applying it",
          "End the segmentation session, discarding its points without applying them. Always call this "
          "when abandoning a session — a stale session interferes with later segmentation ops.",
          objectSchema({}) },
        { "set_segmentation_frame", "segmentation", "Move an open segmentation session to another frame",
          "Move the segmentation preview to another frame. Requires an open session from "
          "begin_segmentation_session; returns ok with no effect otherwise.",
          objectSchema({{QStringLiteral("at"), numberProp(QStringLiteral("Seconds"))}},
                       {QStringLiteral("at")}) },
        { "add_segmentation_point", "segmentation", "Add SAM point",
          "Add an include or exclude hint point. Requires an open session; returns ok with no effect "
          "otherwise. Coordinates are normalised 0..1 across the frame, not pixels.",
          objectSchema({{QStringLiteral("x"), numberProp(QStringLiteral("X, 0..1 across the frame"))},
                        {QStringLiteral("y"), numberProp(QStringLiteral("Y, 0..1 down the frame"))},
                        {QStringLiteral("include"), propWithDefault(boolProp(QStringLiteral("true keeps this region, false excludes it")), true)}},
                       {QStringLiteral("x"), QStringLiteral("y")}) },
        { "remove_segmentation_point", "segmentation", "Remove SAM point",
          "Remove a hint point by the order it was added. Requires an open session; returns ok with no "
          "effect otherwise.",
          objectSchema({{QStringLiteral("index"), integerProp(QStringLiteral("0-based position in the order points were added"))}},
                       {QStringLiteral("index")}) },
        { "clear_segmentation_points", "segmentation", "Drop every hint point but keep the session open",
          "Remove all hint points but keep the session open. Requires an open session.",
          objectSchema({}) },
        { "run_segmentation", "segmentation", "Run from session",
          "Run segmentation using the session's current points. Requires an open session. Async and "
          "with no progress field — re-read inspect({clips:true,detail:true}) and compare to detect "
          "completion. Cancel with cancel_segmentation.",
          objectSchema({{QStringLiteral("output"),
                         propWithDefault(enumProp(QStringLiteral("adjustment adds the cutout as a mask layer on the clip's own lane, leaving the clip itself untouched. clips and mask are older spellings of the same thing, kept working."),
                                                  {QStringLiteral("adjustment"), QStringLiteral("clips"), QStringLiteral("mask")}),
                                         QStringLiteral("adjustment"))},
                        {QStringLiteral("backend"),
                propWithDefault(enumProp(QStringLiteral("sam2 needs hint points and cuts out anything; rvm ignores points and cuts out people automatically"),
                                         {QStringLiteral("sam2"), QStringLiteral("rvm")}),
                                QStringLiteral("sam2"))}}) },
        { "segment_clip", "segmentation", "Cut a subject out of a clip in one call",
          "Segment a clip with explicit points in a single call — no session needed. Prefer this over "
          "the session ops for scripted use. Async and with no progress field: re-read "
          "inspect({clips:true,detail:true}) and compare to detect completion. points are required for "
          "the sam2 backend and ignored by rvm, which finds people on its own. Works on video and image "
          "clips; an image gets a single matte that covers its whole duration.",
          objectSchema(mergeProps(
              {{QStringLiteral("points"),
                arrayProp(objectSchema({{QStringLiteral("x"), numberProp(QStringLiteral("X, 0..1 across the frame"))},
                                        {QStringLiteral("y"), numberProp(QStringLiteral("Y, 0..1 down the frame"))},
                                        {QStringLiteral("include"), boolProp(QStringLiteral("true keeps this region, false excludes it (default true)"))}}),
                           QStringLiteral("Hint points, at least one"))},
               {QStringLiteral("output"),
                propWithDefault(enumProp(QStringLiteral("adjustment adds the cutout as a mask layer on the clip's own lane, leaving the clip itself untouched. clips and mask are older spellings of the same thing, kept working."),
                                         {QStringLiteral("adjustment"), QStringLiteral("clips"), QStringLiteral("mask")}),
                                QStringLiteral("adjustment"))},
               {QStringLiteral("backend"),
                propWithDefault(enumProp(QStringLiteral("sam2 needs hint points and cuts out anything; rvm ignores points and cuts out people automatically"),
                                         {QStringLiteral("sam2"), QStringLiteral("rvm")}),
                                QStringLiteral("sam2"))}},
              clipRefProps())) },
        { "cancel_segmentation", "segmentation", "Stop segment job",
          "Cancel an in-flight segmentation. Returns ok even when nothing was running.",
          objectSchema({}) },

        { "denoise_status", "ai", "Check the denoise model is installed before apply_denoise",
          "Returns {available}. Check this before apply_denoise — the model ships separately.",
          objectSchema({}), true, false, true },
        { "apply_denoise", "ai", "Remove hiss/hum/background noise from a clip's audio",
          "Run AI audio denoise over the clip — this removes background noise (hiss, HVAC, rumble), "
          "not reverb. \"Sounds like a bathroom\" is reverb and this will not fix it. Async and with "
          "no progress field — re-read inspect({clips:true,detail:true}) and compare to detect "
          "completion. Cancel with cancel_denoise.",
          objectSchema(clipRefProps()) },
        { "cancel_denoise", "ai", "Abort a running apply_denoise",
          "Cancel an in-flight denoise. Returns ok even when nothing was running.",
          objectSchema({}) },
        { "voice_isolation_status", "ai", "Check the stem-separation model is installed before isolate_voice",
          "Returns {available}. Check this before isolate_voice — the model ships separately.",
          objectSchema({}), true, false, true },
        { "isolate_voice", "ai", "Split a clip's audio into vocals and accompaniment",
          "Run voice isolation over the clip, keeping the specified stem and adding it as a new audio clip "
          "above the original. This separates vocals from backing instruments. Async and with no progress "
          "field — re-read inspect({clips:true,detail:true}) and compare to detect completion. Cancel "
          "with cancel_voice_isolation.",
          objectSchema(mergeProps({{QStringLiteral("stem"),
                                    enumProp(QStringLiteral("Stem to keep: vocals keeps the voice, "
                                                           "accompaniment removes it"),
                                             {QStringLiteral("vocals"), QStringLiteral("accompaniment")})}},
                                  clipRefProps())) },
        { "cancel_voice_isolation", "ai", "Abort a running isolate_voice",
          "Cancel an in-flight voice isolation. Returns ok even when nothing was running.",
          objectSchema({}) },
        { "ai_capabilities", "ai", "What models are installed",
          "Which optional model add-ons are present and what each unlocks, plus the active ONNX "
          "Runtime. Call this before an op that needs a model, or after one fails, so you can "
          "tell the user exactly what to install instead of retrying. Returns "
          "{models:[{kind, installed, unlocks}], runtime, hint}. Missing models install with "
          "install_addon after list_addons; set_acceleration picks the ONNX Runtime.",
          objectSchema({}), true, false, true },
        { "face_detection_status", "ai", "Face track availability",
          "Returns {available}. Check this before detect_faces — the model ships separately.",
          objectSchema({}), true, false, true },
        { "detect_faces", "ai", "Track faces so auto_reframe can follow them",
          "Run face detection over a clip and store a face-track sidecar (per-frame anchors: eyes, "
          "nose, mouth, chin, forehead). Read it with list_face_track; auto_reframe consumes it to "
          "write transform keyframes that keep a face in frame. inspect({clips:true,detail:true}) "
          "reports hasFaceTrack. Async and with no progress field — re-read inspect and compare. "
          "Cancel with cancel_face_detection.",
          objectSchema(clipRefProps()) },
        { "cancel_face_detection", "ai", "Cancel face detect",
          "Cancel an in-flight face detection. Returns ok even when nothing was running.",
          objectSchema({}) },
        { "clear_face_track", "ai", "Remove face track",
          "Delete the stored face track from a clip, undoing detect_faces.",
          objectSchema(clipRefProps()), false, true },
        { "mask_faces", "ai", "Mask every face so a mask effect covers it",
          "Lay one keyframed ellipse mask on each face in a clip's face track, pinned to the clip "
          "and following the face. Run detect_faces first. This is how you blur or pixelate faces: "
          "add_effect the privacy_blur effect to the same clip, then call this. The effect reads "
          "the clip's folded mask stack, and a clip whose chain reads its masks is not cut out by "
          "them — so without such an effect these masks crop the clip to the faces instead of "
          "blurring them. Re-running replaces the masks an earlier call made and leaves "
          "hand-drawn masks alone. padding scales the detected oval, which traces the skin "
          "boundary and so leaves hair, ears and jaw outside it. Returns {faces}, the number "
          "masked.",
          objectSchema(mergeProps({{QStringLiteral("padding"),
                                    numberProp(QStringLiteral("Face oval scale, default 1.4"), 1.0, 3.0)}},
                                  clipRefProps())), false, false, true },
        { "list_capture_devices", "media", "Cameras and microphones available to record",
          "What this machine can record from: {screen, camera, platformChoosesScreen, "
          "cameras:[{id, description, isDefault}], audioInputs:[{id, description, isDefault, "
          "loopback}], systemAudioInput, systemAudio}. `screen` false means there is no "
          "screen-capture backend "
          "here at all. `platformChoosesScreen` true means the desktop shows its own share picker "
          "and a person has to answer it — see record_screen. `systemAudioInput` is usually empty: "
          "recording the machine's own sound needs a loopback device that most systems do not "
          "publish.",
          objectSchema({}), true, false, true },
        { "record_screen", "media", "Record the screen to a file in the bin",
          "Start recording the screen. The file lands in the media bin when the recording is "
          "stopped, not on the timeline. Pass audio_input from list_capture_devices to record "
          "sound; omit it for a silent recording. One recording at a time.\n\n"
          "IMPORTANT: where list_capture_devices reports platformChoosesScreen (every Wayland "
          "desktop), the compositor shows a share dialog that only a person sitting at the machine "
          "can answer, and nothing is recorded until they do. Tell the user to answer it rather "
          "than waiting or retrying. Returns {started}; poll capture_status.",
          objectSchema({{QStringLiteral("audio_input"),
                         stringProp(QStringLiteral("Audio input id from list_capture_devices"))},
                        {QStringLiteral("system_audio"),
                         boolProp(QStringLiteral("Record what the computer is playing instead of a "
                                                 "microphone. Exclusive with audio_input: the file "
                                                 "holds one audio track."))},
                        {QStringLiteral("fps"),
                         integerProp(QStringLiteral("Frames per second, 1-120, default 30"))}}) },
        { "record_camera", "media", "Record the webcam to a file in the bin",
          "Start recording a camera. Needs no dialog, unlike record_screen. camera defaults to the "
          "system's default camera; pass audio_input to record sound. The file lands in the bin on "
          "stop. Returns {started}; poll capture_status.",
          objectSchema({{QStringLiteral("camera"),
                         stringProp(QStringLiteral("Camera id from list_capture_devices"))},
                        {QStringLiteral("audio_input"),
                         stringProp(QStringLiteral("Audio input id from list_capture_devices"))},
                        {QStringLiteral("fps"),
                         integerProp(QStringLiteral("Frames per second, 1-120, default 30"))}}) },
        { "capture_status", "media", "Whether a recording is running",
          "Returns {recording, seconds, status}. `status` carries what the recording is waiting "
          "for, which is how to tell a share dialog nobody has answered from a recording that is "
          "actually running.",
          objectSchema({}), true, false, true },
        { "stop_recording", "media", "Finish the recording and add it to the bin",
          "Stop the running recording, finish writing the file and import it. Returns {stopped}. "
          "Ok even when nothing was running.",
          objectSchema({}) },
        { "cancel_recording", "media", "Throw the recording away",
          "Stop the running recording and delete its file. Returns {cancelled}. Ok even when "
          "nothing was running.",
          objectSchema({}), false, true },
        { "estimate_depth", "ai", "Estimate depth for the depth effects",
          "Estimate a video or image clip's depth with the depth-model addon (Video Depth Anything), "
          "which the depth effects read: depth.relight (3D lights), depth.focus (depth of field), "
          "depth.fog, depth.view, and depth.occlude (put a layer above it behind whatever is nearer). "
          "Without it those effects pass the frame through. Pass the media clip or the effects "
          "adjustment pinned to it. Slow: roughly 0.5 s per frame on CPU at quality \"draft\", about "
          "twice that at \"high\"; re-estimating the same pixels returns the cached result at once. "
          "Async: returns {job_id}; poll get_job, whose result is {path, frames, cached}, then "
          "inspect({clips:true,detail:true}) reports hasDepth. Cancel with cancel_job.",
          objectSchema(mergeProps(
              clipRefProps(),
              {{QStringLiteral("quality"),
                propWithDefault(enumProp(QStringLiteral("draft (short side 392) or high (518)"),
                                         {QStringLiteral("draft"), QStringLiteral("high")}),
                                QStringLiteral("draft"))}})) },
        { "clear_depth", "ai", "Remove estimated depth",
          "Detach the estimated depth from a clip, undoing estimate_depth. Its depth effects then pass "
          "the frame through.",
          objectSchema(clipRefProps()), false, true },
        { "sample_depth", "ai", "Read depth at a point",
          "Normalised depth (0 = farthest thing in the clip, 1 = nearest) at a point of the clip's "
          "frame, x/y in 0..1 from the top-left, at a timeline time (default: the playhead). Use it "
          "to set depth.focus focusDepth or depth.occlude depth from what is at a spot. Returns "
          "{depth}; errors when the clip has no depth (run estimate_depth).",
          objectSchema(mergeProps(
                           clipRefProps(),
                           {{QStringLiteral("x"), numberProp(QStringLiteral("0..1 across the clip's frame"), 0, 1)},
                            {QStringLiteral("y"), numberProp(QStringLiteral("0..1 down the clip's frame"), 0, 1)},
                            {QStringLiteral("time"), numberProp(QStringLiteral("Timeline seconds (default: playhead)"))}}),
                       {QStringLiteral("x"), QStringLiteral("y")}),
          true, false, true },

        { "audio_summary", "audio", "What carries sound",
          "List every clip that actually reaches the mix — audio clips, plus video clips whose "
          "embedded audio is not suppressed — with per-clip volume keyframe count, audio effect "
          "count, fades, and the asset's sampleRate/channels/hasAudio. Cheaper and far smaller than "
          "inspect({clips:true,detail:true}) when all you need is a range worth analysing. Also "
          "returns beats.{analysed, bpm, stale, gridVisible, onsetsVisible}, and soloed:[tracks] when any is soloed.",
          objectSchema({}), true, false, true },
        { "get_waveform", "audio", "See the amplitude",
          "Amplitude peaks as an array of numbers in 0..1, one per bucket, evenly spaced across the "
          "range. Three modes: pass clip (or track+index) for that clip's trimmed source window, "
          "asset for a media file, or neither (with start and duration) for the MIXED TIMELINE — "
          "every track summed with volume, fades, mutes and solo applied. WARNING: clip and asset mode "
          "read the source file, so clip speed, reverse and volume are NOT applied; only timeline "
          "mode is what you would actually hear. Silence reads as a true 0, so this is usable for "
          "finding dead air. Blocks while decoding, so the data is there on the first call. "
          "image:true returns a PNG instead — mixed lane, speech-band lane, silence shaded, onset "
          "ticks when detect_beats is current, the transcript's words (reply `words` carries their "
          "indices for cut_words) when the media is transcribed, optional spectrogram — plus a summary_buckets "
          "numeric summary; clip mode is then timeline-space (through the clip's volume and fades), "
          "asset mode draws the mixed lane only. image:true cannot be used inside apply.",
          objectSchema(mergeProps(
              {{QStringLiteral("asset"), assetRefProp()},
               {QStringLiteral("image"), propWithDefault(boolProp(QStringLiteral("Return a waveform PNG instead of numbers")), false)},
               {QStringLiteral("width"), propWithDefault(integerProp(QStringLiteral("image only: PNG width"), 200, 2000), 1400)},
               {QStringLiteral("height"), propWithDefault(integerProp(QStringLiteral("image only: PNG height (grows by 120 with a spectrogram)"), 120, 800), 300)},
               {QStringLiteral("words"), propWithDefault(boolProp(QStringLiteral("image: a lane of the transcript's words (with their indices in the reply) when the media is transcribed")), true)},
               {QStringLiteral("spectrogram"), propWithDefault(boolProp(QStringLiteral("image only: add a 64-bin log spectrogram lane")), false)},
               {QStringLiteral("summary_buckets"), propWithDefault(integerProp(QStringLiteral("image only: how many numeric peaks to return beside the image"), 1, 4096), 50)},
               {QStringLiteral("start"), numberProp(QStringLiteral("Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode, which always spans the whole trimmed clip."))},
               {QStringLiteral("duration"), numberProp(QStringLiteral("Range length in seconds, max 3600. Required for timeline mode; in asset mode omit it for the whole file."))},
               {QStringLiteral("buckets"), propWithDefault(integerProp(QStringLiteral("How many peaks to return"), 1, 4096), 400)}},
              clipRefProps())),
          true, false, true },
        { "detect_beats", "audio", "Find the tempo",
          "Detect beats and onsets over a range of the mixed timeline. BLOCKS until done (a few "
          "seconds for a long range) and returns bpm, confidence, beatsPerBar, firstDownbeat, "
          "beats (absolute timeline seconds) and onsets [{at, s}] where s is 0..1 strength. "
          "duration must be at least 4 seconds and at most 600. WARNING: bpm 0 means no trustworthy "
          "tempo was found — the beats array is then empty, but onsets are still valid and "
          "unit:\"onset\" works everywhere a grid is accepted. Re-running the same range returns "
          "the cached result with cached:true unless force is set. The result is transient: any "
          "edit that changes the mix drops it. Returns error conflict when the editor is already "
          "analysing. Long lists are trimmed to 2000 beats / 500 strongest onsets, flagged as "
          "truncated. Call set_beat_layers next to make these beats snap targets.",
          objectSchema({{QStringLiteral("start"), propWithDefault(numberProp(QStringLiteral("Range start in timeline seconds")), 0)},
                        {QStringLiteral("duration"), numberProp(QStringLiteral("Range length in seconds"), 4, 600)},
                        {QStringLiteral("force"), boolProp(QStringLiteral("Re-analyse even when this exact range is already cached"))}},
                       {QStringLiteral("duration")}) },
        { "set_beat_layers", "audio", "Arm beat snapping",
          "Show or hide the detected beat grid and onset markers. SIDE EFFECT, and the reason to "
          "call it: only visible layers become snap targets, so with grid:true every later "
          "place_clip, move_clip and move_to_track magnets to the nearest beat within 150 ms, and "
          "so do the user's own drags. Turn it off to place something at an exact time instead. "
          "Onsets are thinned against beats so a dense track still leaves un-snapped positions. "
          "Returns the resulting flags plus snapTargets and snapEnabled — snapping does nothing "
          "when snapEnabled is false.",
          objectSchema({{QStringLiteral("grid"), propWithDefault(boolProp(QStringLiteral("Show the beat grid")), true)},
                        {QStringLiteral("onsets"), propWithDefault(boolProp(QStringLiteral("Show onset markers")), false)}}) },
        { "bookmark_beats", "audio", "Beats as markers",
          "Write the detected grid into the project as bookmarks, which persist with the project, "
          "show in the bookmark lane, and are snap targets in their own right — this is how a grid "
          "outlives the transient analysis. Skips any beat within 150 ms of an existing bookmark, "
          "since stacked markers make the magnet ambiguous rather than stronger. Requires "
          "detect_beats first. Returns {added}.",
          objectSchema({{QStringLiteral("unit"), beatUnitProp()},
                        {QStringLiteral("start"), propWithDefault(numberProp(QStringLiteral("Only mark from this timeline second on")), 0)},
                        {QStringLiteral("duration"), numberProp(QStringLiteral("Only mark this many seconds; omit for the rest of the analysed range"))},
                        {QStringLiteral("min_strength"), propWithDefault(numberProp(QStringLiteral("For unit:\"onset\" only — drop onsets weaker than this"), 0, 1), 0.0)},
                        {QStringLiteral("label"), propWithDefault(stringProp(QStringLiteral("Label prefix; each mark gets its grid number appended")), QStringLiteral("Beat"))}}) },
        { "split_on_beats", "audio", "Cut to the beat",
          "Split one clip at every grid time strictly inside it — the beat-cut edit. Requires "
          "detect_beats first. Cuts run back to front so the clip id you passed stays valid "
          "throughout; it ends up naming the FIRST piece. Returns clips (all resulting ids in "
          "timeline order, including the original) and at (the times actually cut). One undo step "
          "however many cuts it makes. min_gap drops cuts that would leave a sliver.",
          objectSchema(mergeProps(
              {{QStringLiteral("unit"), beatUnitProp()},
               {QStringLiteral("min_strength"), propWithDefault(numberProp(QStringLiteral("For unit:\"onset\" only — drop onsets weaker than this"), 0, 1), 0.0)},
               {QStringLiteral("min_gap"), propWithDefault(numberProp(QStringLiteral("Skip a cut that would leave a piece shorter than this many seconds")), 0.1)}},
              clipRefProps())) },
        { "snap_clips_to_beats", "audio", "Quantise to the grid",
          "Move clip starts onto the nearest grid time. Requires detect_beats first. Pass clips "
          "(a list of UUIDs) or track (every clip on that lane); clips wins when both are given. "
          "Clips further than max_distance from any grid time are left alone and reported in "
          "skipped. WARNING: the placed time can still differ from the beat — overlap resolution "
          "pushes a clip to the next free gap when overlap is off — so read the `to` values back "
          "rather than assuming. One undo step for the whole pass.",
          objectSchema(mergeProps(
              {{QStringLiteral("clips"), arrayProp(stringProp(QStringLiteral("Clip UUID")), QStringLiteral("Clip UUIDs to quantise"))},
               {QStringLiteral("unit"), beatUnitProp()},
               {QStringLiteral("min_strength"), propWithDefault(numberProp(QStringLiteral("For unit:\"onset\" only — drop onsets weaker than this"), 0, 1), 0.0)},
               {QStringLiteral("max_distance"), propWithDefault(numberProp(QStringLiteral("Leave a clip alone when the nearest grid time is further than this many seconds")), 0.25)}},
              {{QStringLiteral("track"), integerProp(QStringLiteral("Quantise every clip on this track index; ignored when clips is given"))}})) },
        { "add_beat_markers", "audio", "Beat markers on a music clip",
          "Mark the beats of ONE audio or video clip (its own sound, not the mix) as project markers. "
          "BLOCKS a few seconds; no detect_beats needed. every: 1 each beat, 2 each second beat, 0 one "
          "per bar, counted from the first bar line. Clip 4 to 600 s. Returns {added, beats, bpm, "
          "confidence}; not_found when no steady beat. One undo step.",
          objectSchema(mergeProps(
              {{QStringLiteral("every"), propWithDefault(integerProp(QStringLiteral("Beats between markers; 0 = one per bar"), 0, 16), 1)}},
              clipRefProps())) },
        { "auto_cut_to_beat", "audio", "Cut clips together on the beat",
          "Lay video and image clips (in timeline order) end to end on a NEW video track so each cut "
          "lands on a beat of the music clip. BLOCKS while the music is analysed. Clips are trimmed to "
          "their slot; shorter footage leaves a gap (short). Stops when the music ends; unused clips "
          "stay put (unused). beats_per_cut 1, 2, 4 or 8; sync_downbeats cuts only on bar lines. "
          "Returns {placed:[{clip, start, duration}], track, bpm, short, unused}. One undo step.",
          objectSchema({{QStringLiteral("music"), stringProp(QStringLiteral("UUID of the music clip"))},
                        {QStringLiteral("clips"), arrayProp(stringProp(QStringLiteral("Clip UUID")), QStringLiteral("Video or image clips to cut together"))},
                        {QStringLiteral("beats_per_cut"), propWithDefault(integerProp(QStringLiteral("Beats between cuts"), 1, 16), 2)},
                        {QStringLiteral("from_playhead"), boolProp(QStringLiteral("Start at the playhead instead of the music's start"))},
                        {QStringLiteral("sync_downbeats"), propWithDefault(boolProp(QStringLiteral("Only cut on bar lines")), true)}},
                       {QStringLiteral("music"), QStringLiteral("clips")}) },
        { "set_volume", "audio", "Make a clip louder or quieter, or keyframe a duck",
          "Set a clip's volume. 1 is unity, 0 is silent, 2 is the maximum the mixer allows. "
          "Without `at` this sets the clip's constant level; with `at` it writes a keyframe at that "
          "TIMELINE second, which is how you ramp or duck. WARNING: once a clip has more than one "
          "volume keyframe, a call without `at` retargets the key nearest the playhead rather than "
          "flattening the animation — read the keys back with list_keyframes({prop:\"volume\"}). "
          "Track-level volume does not exist; mute a whole lane with set_track, or hear one alone with its solo.",
          objectSchema(mergeProps(
              {{QStringLiteral("value"), numberProp(QStringLiteral("Volume (1 = unity, 2 = mixer maximum)"), 0, 2)},
               {QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds for a keyframe; omit to set the constant level"))}},
              clipRefProps()),
              {QStringLiteral("value")}) },

        // --- scene ---
        { "detect_scenes", "scene", "Find the shots in a clip",
          "Scan a video clip for shot boundaries and rank each shot by how much is happening. "
          "ASYNC: returns {started:true} immediately — poll inspect({detail:true}).jobs.sceneDetect "
          "{active, progress, status} until active is false, then read the result with "
          "list_scenes or describe_clip. Returns {cached:true} instead when this clip and these "
          "settings were already scanned, in which case the result is ready at once.\n"
          "Unlike detect_beats, the analysis does NOT go stale on edits: it describes the source "
          "file, is cached against that file's timestamp, and survives edits, undo and reload. "
          "Re-trimming the clip does change the scanned range, so that scans afresh.\n"
          "with_objects needs the object-model addon; without it the op fails with a message "
          "naming what to install.",
          objectSchema(mergeProps(
              {{QStringLiteral("threshold"), propWithDefault(numberProp(QStringLiteral("Sensitivity on a mean-HSV-delta scale. Lower finds more cuts. The engine still falls back to an adaptive threshold when this one finds implausibly little on flat or graded footage"), 4, 100), 27.0)},
               {QStringLiteral("min_scene"), propWithDefault(numberProp(QStringLiteral("Shortest shot to emit, in seconds")), 0.5)},
               {QStringLiteral("with_objects"), propWithDefault(boolProp(QStringLiteral("Also label each shot with the objects in it. Slower; needs the object-model addon")), false)}},
              clipRefProps())) },
        { "list_scenes", "scene", "Read shots; sort:score for a highlight reel",
          "The shots found by detect_scenes, as {scenes:[{index, start, end, duration, "
          "timeline_start, timeline_end, motion, loudness, objects, score, labels}]}. start/end "
          "are seconds into the SOURCE file; timeline_start/timeline_end are the same moments on "
          "the timeline, already mapped through the clip's trim, speed and reverse — use those to "
          "seek or cut. score is 0..1 and combines motion, loudness and objects. thumb/timeline_thumb "
          "is each shot's representative frame.\n"
          "Pass clip (or track+index) for any clip that has been scanned; without one it reads the "
          "last scanned clip. Fails not_found for a clip that was never scanned.",
          objectSchema(mergeProps(
              {{QStringLiteral("label"), stringProp(QStringLiteral("Keep only shots containing this object class (needs with_objects)"))},
               {QStringLiteral("min_score"), propWithDefault(numberProp(QStringLiteral("Drop shots scoring below this"), 0, 1), 0.0)},
               {QStringLiteral("sort"), propWithDefault(enumProp(QStringLiteral("time = in order; score = most active first"), {QStringLiteral("time"), QStringLiteral("score")}), QStringLiteral("time"))},
               {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Return at most this many shots")), 200)}},
              clipRefProps())),
          true, false, true },
        { "describe_clip", "scene", "What is this footage",
          "One-call summary of the analysed clip, for forming an impression without walking every "
          "shot. Returns {clip, duration, scenes (count), cuts, shortest, longest, mean_score, objects_scanned, "
          "labels:[{name, scenes, seconds}] and top:[the highest-scoring shots]}. labels is empty "
          "unless detect_scenes ran with_objects.\n"
          "Pass clip (or track+index) for any clip that has been scanned; without one it reads the "
          "last scanned clip. Fails not_found for a clip that was never scanned.",
          objectSchema(mergeProps(
              {{QStringLiteral("top"), propWithDefault(integerProp(QStringLiteral("How many of the highest-scoring shots to include")), 5)}},
              clipRefProps())),
          true, false, true },
        { "find_scenes", "scene", "Search shots across the timeline",
          "Search every clip that has a cached analysis, not just the one last scanned — the op "
          "for gathering material: \"every shot with a person in it, best first\". Returns "
          "{scenes:[{clip, index, start, end, timeline_start, timeline_end, score, labels}]} "
          "sorted by score descending.\n"
          "Only clips already scanned by detect_scenes are searched; unscanned clips are listed "
          "in unscanned:[clip ids] so you know what you are missing.",
          objectSchema({{QStringLiteral("label"), stringProp(QStringLiteral("Keep only shots containing this object class"))},
                        {QStringLiteral("min_score"), propWithDefault(numberProp(QStringLiteral("Drop shots scoring below this"), 0, 1), 0.0)},
                        {QStringLiteral("track"), integerProp(QStringLiteral("Restrict to clips on this track index"))},
                        {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Return at most this many shots")), 50)}}),
          true, false, true },
        { "split_on_scenes", "scene", "Cut at every shot boundary",
          "Split one clip at every detected shot boundary strictly inside it. Requires "
          "detect_scenes on that clip first. Cuts run back to front so the clip id you passed "
          "stays valid throughout; it ends up naming the FIRST piece. Returns clips (all "
          "resulting ids in timeline order, including the original) and at (the timeline times "
          "actually cut). One undo step however many cuts it makes. min_gap drops cuts that would "
          "leave a sliver.",
          objectSchema(mergeProps(
              {{QStringLiteral("min_gap"), propWithDefault(numberProp(QStringLiteral("Skip a cut that would leave a piece shorter than this many seconds")), 0.1)},
               {QStringLiteral("min_score"), propWithDefault(numberProp(QStringLiteral("Only cut at boundaries opening a shot that scores at least this"), 0, 1), 0.0)}},
              clipRefProps())) },
        { "bookmark_scenes", "scene", "Mark the shots",
          "Write the detected shot boundaries into the project as bookmarks, which survive "
          "re-analysis and show on the timeline ruler. Requires detect_scenes first. Returns "
          "{added, at:[timeline seconds]}. One undo step.",
          objectSchema(mergeProps(
              {{QStringLiteral("min_score"), propWithDefault(numberProp(QStringLiteral("Only mark boundaries opening a shot that scores at least this"), 0, 1), 0.0)},
               {QStringLiteral("label"), stringProp(QStringLiteral("Only mark shots containing this object class"))},
               {QStringLiteral("prefix"), propWithDefault(stringProp(QStringLiteral("Bookmark label prefix; the shot number is appended")), QStringLiteral("Scene"))}},
              clipRefProps())) },

        { "set_ui_preferences", "ui", "Change UI preferences",
          "Set editor preferences; only supplied keys change. Note followSystem only acts when TRUE "
          "(it clears the dark-mode override); passing false does nothing — use set_theme to pin a "
          "theme. autoKey matters for set_transform: when on, transform writes become keyframes at the "
          "playhead. proxySuggestion sets what import_media does with slow-to-preview footage; only the "
          "user can choose always (Settings › Preview), since it transcodes every later import. "
          "useProxies makes preview read proxies where they exist (create them with create_proxies); "
          "export always reads the original media. proxySize is the short side of new proxies; "
          "proxies made at another size aren't used until made again. proxyLocation sets where new "
          "proxies and reversed renders are saved: beside (next to the original, default; Drift's cache "
          "when that folder refuses a write), cache (Drift's cache, pruned past its size limit) or "
          "folder (proxyFolder, an existing writable folder; Drift's cache while it's missing). Changing "
          "the folder moves or deletes nothing, but proxies in the previous folder are no longer found "
          "(choose it again to find them). "
          "Returns the resulting flags plus theme {overridden, dark}.",
          objectSchema({{QStringLiteral("autoKey"), boolProp(QStringLiteral("Auto-keyframe: transform edits create keyframes at the playhead"))},
                        {QStringLiteral("mediaGrid"), boolProp(QStringLiteral("Media bin grid mode"))},
                        {QStringLiteral("reopenLastProject"), boolProp(QStringLiteral("Reopen last project on launch"))},
                        {QStringLiteral("followSystem"), boolProp(QStringLiteral("true clears the theme override so the OS theme wins; false is a no-op"))},
                        {QStringLiteral("agentNotifications"),
                         enumProp(QStringLiteral("Which notifications your own calls raise on the user's screen while they run: all or problems (warnings and errors; default). none is user-only. Results that finish later (an export, a probe) still show. Global, kept across sessions"),
                                  {QStringLiteral("all"), QStringLiteral("problems")})},
                        {QStringLiteral("proxySuggestion"),
                         enumProp(QStringLiteral("What imports do with footage that would preview slowly: ask (a notification offers proxies; default) or never. always is user-only. Global, kept across sessions"),
                                  {QStringLiteral("ask"), QStringLiteral("never")})},
                        {QStringLiteral("useProxies"), boolProp(QStringLiteral("Preview reads proxies where they exist (Settings › Preview › Use proxies). Global, kept across sessions"))},
                        {QStringLiteral("proxySize"), integerProp(QStringLiteral("Short side of new proxies: 360, 540, 720 or 1080. Global, kept across sessions"))},
                        {QStringLiteral("proxyLocation"),
                         enumProp(QStringLiteral("Where new proxies and reversed clips are saved. Global, kept across sessions"),
                                  {QStringLiteral("beside"), QStringLiteral("cache"), QStringLiteral("folder")})},
                        {QStringLiteral("proxyFolder"), stringProp(QStringLiteral("Absolute path of an existing writable folder for proxyLocation folder. Global, kept across sessions"))}}) },

        { "get_camera_state", "timeline", "Read the scene camera's pose at a time",
          "The camera clip covering `at` (default the playhead), or `clip`, as it is posed then, "
          "keyframes included. Returns {active, at, clip, track, x, y, z, rotationX, rotationY, "
          "rotation, aimAtTarget, poi:[x,y,z], zoom, focalLength, fov, eye:[x,y,z]}; active:false when "
          "no camera covers that time. Units: x/y/z (and eye) are the camera's position in the 3D "
          "world: canvas px from the top-left, y down, +z away from the viewer, so a camera at rest "
          "has eye [w/2, h/2, -zoom]. rotationX/Y/rotation are pitch/yaw/roll in degrees, right-handed "
          "in that world and applied yaw first (+rotationX looks up, +rotationY looks toward +x, "
          "+rotation rolls clockwise on screen); the horizon stays level when roll is 0. With "
          "aimAtTarget the camera faces poi (a world point, level horizon) and the rotation is an "
          "extra offset in the camera's own frame. zoom is the distance in px at which the canvas "
          "fills the frame; focalLength is the same value in mm on a 36 x 24 mm film back and fov the "
          "vertical field of view in degrees (set zoom, i.e. perspective, to change any of them). "
          "Read-only.",
          objectSchema(mergeProps({{QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds (default: the playhead)"))}},
                                  clipRefProps())),
          true, false, true },
        { "reset_camera", "timeline", "Return the scene camera to rest",
          "Clears the camera clip's position, rotation and point of interest, keyframes included, and "
          "switches aimAtTarget off, and clears the zoom (perspective) back to its default, so it "
          "looks exactly like no camera. One undo step. `clip` defaults to "
          "the camera covering the playhead; not_found when there is no camera (add_camera).",
          objectSchema(clipRefProps()) },
        { "camera_look_at", "timeline", "Aim the scene camera at a clip or point",
          "Turns the camera in place (its eye stays put) so `target` lands at the canvas centre with a "
          "level horizon: rotationX/rotationY are set and the roll is reset to 0; zoom is kept. With "
          "aimAtTarget:true the camera instead stays locked on the target (a two-node camera): the "
          "point of interest is written (anchorX/Y/Z) and the rotation offset cleared; aimAtTarget:false "
          "switches that off again. "
          "target is a clip id (its centre in the 3D world, including z; transform-layer parents "
          "are ignored) or a world point {x,y,z} in canvas px from the top-left (y down, +z away "
          "from the viewer; z defaults to 0). `at` (default the playhead) is where the aim is "
          "computed and, with keyframe:true, where keys are written; a property that is already "
          "animated always takes a key, otherwise the plain value is written (like set_transform). "
          "One undo step. Returns the new pose and eye. Needs a camera: add_camera first. For a path "
          "over several keys, write the eye with set_keyframes and interpolation \"smooth\".",
          objectSchema(mergeProps(
              {{QStringLiteral("target"), QJsonObject{{QStringLiteral("type"), QJsonArray{QStringLiteral("string"), QStringLiteral("object")}},
                                                      {QStringLiteral("description"), QStringLiteral("Clip id to look at, or a world point {x,y,z} in canvas px from the canvas top-left (+z away)")}}},
               {QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds (default: the playhead)"))},
               {QStringLiteral("keyframe"), boolProp(QStringLiteral("Write keyframes at `at` instead of plain values"))},
               {QStringLiteral("aimAtTarget"), boolProp(QStringLiteral("true = lock on the target via the point of interest; false = free rotation (default: unchanged)"))}},
              clipRefProps()),
                       {QStringLiteral("target")}) },
        { "camera_move", "timeline", "Animate a classic camera move",
          "Writes a start and an end keyframe on the camera props the move changes, from the pose "
          "at `start`; one undo step. Moves and `amount` (default): dolly_in/dolly_out along the view "
          "direction (px, 300); truck_left/truck_right sideways (px, 200); crane_up/crane_down "
          "(px, 200); pan_left/pan_right and tilt_up/tilt_down turn the camera in place (degrees, 20 and "
          "15); orbit_left/orbit_right circle `target` about the vertical axis while keeping it "
          "centred (degrees, 45; target is a clip id or {x,y,z} world point, default the canvas "
          "centre); push_in/pull_out zoom the lens in or out (zoom x(1+amount) or x(1-amount), a "
          "fraction 0..0.9, default 0.35) without moving the eye; use dolly to "
          "move closer. Orbit keys interpolate pose linearly, so an orbit past ~90 degrees is a "
          "chord rather than an arc; split it. easing is ease (default) or linear. start..end must "
          "lie inside the camera clip (default: the one covering `start`). Needs add_camera first.",
          objectSchema(mergeProps(
              {{QStringLiteral("move"), enumProp(QStringLiteral("The move"),
                                                {QStringLiteral("dolly_in"), QStringLiteral("dolly_out"), QStringLiteral("push_in"),
                                                 QStringLiteral("pull_out"), QStringLiteral("pan_left"), QStringLiteral("pan_right"),
                                                 QStringLiteral("tilt_up"), QStringLiteral("tilt_down"), QStringLiteral("truck_left"),
                                                 QStringLiteral("truck_right"), QStringLiteral("crane_up"), QStringLiteral("crane_down"),
                                                 QStringLiteral("orbit_left"), QStringLiteral("orbit_right")})},
               {QStringLiteral("start"), numberProp(QStringLiteral("Timeline seconds the move begins"))},
               {QStringLiteral("end"), numberProp(QStringLiteral("Timeline seconds the move ends"))},
               {QStringLiteral("amount"), numberProp(QStringLiteral("Size: px, degrees or lens fraction depending on the move"))},
               {QStringLiteral("easing"), enumProp(QStringLiteral("Interpolation between the two keys"),
                                                  {QStringLiteral("ease"), QStringLiteral("linear")})},
               {QStringLiteral("target"), QJsonObject{{QStringLiteral("type"), QJsonArray{QStringLiteral("string"), QStringLiteral("object")}},
                                                      {QStringLiteral("description"), QStringLiteral("Orbit centre: clip id or {x,y,z} world point (default the canvas centre)")}}}},
              clipRefProps()),
                       {QStringLiteral("move"), QStringLiteral("start"), QStringLiteral("end")}) },

        { "set_preview_view", "ui", "Move the 3D viewport's free viewpoint",
          "Drive the preview panel's view; only supplied keys act, in this order: mode, reset, axis, "
          "ortho, fov, orientation, frame_selection, frame_all, orbit, pan, dolly, look_through. mode 3d shows the 3D "
          "viewport (the world from a free viewpoint with the scene camera and stage drawn in it) by "
          "opening a workspace that has one; 2d changes nothing, the Edit preview is always the "
          "camera's picture. reset returns to the overview. axis snaps to a standard view of the "
          "current target (leaves look_through). frame_selection frames the selected clip, or the "
          "whole stage when none. frame_all frames every clip at the playhead, the stage and the camera. ortho "
          "toggles the orthographic projection, fov is the editor lens in degrees (10-120), orientation is the "
          "gizmo's axes (world|local|view). orbit [dx,dy] is degrees, pan [dx,dy] canvas px, dolly wheel steps "
          "(+ toward the target). look_through true views through the scene camera (what exports), "
          "false returns to the free viewpoint. Navigation changes the viewpoint even while the 3D "
          "viewport is closed but is only seen in it. Editor state: not part of the project, not undoable. Returns {mode, "
          "look_through, target:[x,y,z], yaw, pitch, distance, fov, ortho, orientation, eye:[x,y,z]} in the 3D world (canvas "
          "px from the top-left, y down, +z away from the viewer). See it with capture({view:\"editor3d\"}).",
          objectSchema({{QStringLiteral("mode"), enumProp(QStringLiteral("3d shows the 3D viewport; 2d is accepted and does nothing"),
                                                         {QStringLiteral("2d"), QStringLiteral("3d")})},
                        {QStringLiteral("axis"), enumProp(QStringLiteral("Standard view of the current target"),
                                                         {QStringLiteral("front"), QStringLiteral("back"), QStringLiteral("left"),
                                                          QStringLiteral("right"), QStringLiteral("top"), QStringLiteral("bottom")})},
                        {QStringLiteral("orbit"), arrayProp(numberProp(QStringLiteral("Degrees")), QStringLiteral("[dx, dy] degrees of yaw and pitch"))},
                        {QStringLiteral("pan"), arrayProp(numberProp(QStringLiteral("Canvas px")), QStringLiteral("[dx, dy] canvas px the scene follows"))},
                        {QStringLiteral("dolly"), numberProp(QStringLiteral("Wheel steps; + moves toward the target"))},
                        {QStringLiteral("frame_selection"), boolProp(QStringLiteral("Frame the selected clip, or the whole stage"))},
                        {QStringLiteral("ortho"), boolProp(QStringLiteral("Orthographic projection for the free viewpoint"))},
                        {QStringLiteral("fov"), numberProp(QStringLiteral("Editor lens, vertical degrees (10-120, default 32)"))},
                        {QStringLiteral("orientation"), enumProp(QStringLiteral("Gizmo axes"), {QStringLiteral("world"), QStringLiteral("local"), QStringLiteral("view")})},
                        {QStringLiteral("frame_all"), boolProp(QStringLiteral("Frame every clip at the playhead, the stage and the camera"))},
                        {QStringLiteral("look_through"), boolProp(QStringLiteral("true = through the scene camera, false = free viewpoint"))},
                        {QStringLiteral("reset"), boolProp(QStringLiteral("Return to the overview viewpoint"))}}) },

        { "set_ripple", "timeline", "Ripple delete and trim",
          "Project setting. When on, deleting or shortening a clip pulls later clips on that track "
          "left to close the hole. Off (default): every delete leaves a gap. Not undoable.",
          objectSchema({{QStringLiteral("enabled"), boolProp(QStringLiteral("Ripple later clips into holes"))}},
                       {QStringLiteral("enabled")}) },
        { "close_gap", "timeline", "Close one hole on a track",
          "Shift every clip on `track` that starts at or after `at` left by the width of the gap "
          "whose left edge is `at` (typically the end of the preceding clip, or 0 for the hole before "
          "the first clip, which moves the track to the start of the timeline). Linked A/V partners "
          "follow. With overlap off this is how you delete without leaving a hole, or how you put an "
          "intro at the front: place then close_gap behind. When moving several clips toward zero with "
          "overlap off, sequence back-to-front or each move is pushed into the clip ahead. "
          "With all_tracks:true, every track that is empty over the gap closes it too, so unlinked "
          "audio, titles and layers keep their timing. A track with a clip in the gap stays (with the "
          "tracks linked to it), as does a locked track. The reply lists moved_tracks, "
          "skipped_tracks:[{track, reason: clip_in_gap|locked|linked, blocker}] and moved:[{id, start}]. "
          "Refused (nothing changes) when this track's own group cannot close, or when it is an "
          "adjustment track. `at` within a millisecond of a clip's end counts as that end.",
          objectSchema({{QStringLiteral("track"), integerProp(QStringLiteral("Track index"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Left edge of the hole, timeline seconds"))},
                        {QStringLiteral("all_tracks"), boolProp(QStringLiteral("Also close the gap on every other track that is empty over it"))}},
                       {QStringLiteral("track"), QStringLiteral("at")}) },
        { "close_gaps", "timeline", "Close every hole on a track",
          "Close every gap on `track` within [from, to] (seconds; default the whole track) in one undo "
          "step: the hole before the first clip and each hole between clips, latest first. Later "
          "clips move left, together with every track joined to this one by linked clips, so A/V "
          "stays in sync. A gap that a clip on such a track sits in (or whose close would drag "
          "an earlier linked clip along, or past 0) is left open and listed in skipped with that clip; "
          "a locked track or an adjustment track refuses the op. Returns closed:[{at, width}] and "
          "skipped:[{at, width, blocker}] at their positions before the op, and moved:[{id, start}]. "
          "all_tracks:true closes each gap on every track that is empty over it as well; moved_tracks "
          "and skipped_tracks:[{track, at, reason, blocker}] are added to the reply.",
          objectSchema({{QStringLiteral("track"), integerProp(QStringLiteral("Track index"))},
                        {QStringLiteral("from"), numberProp(QStringLiteral("Only gaps starting at or after this time (seconds)"))},
                        {QStringLiteral("to"), numberProp(QStringLiteral("Only gaps ending at or before this time (seconds)"))},
                        {QStringLiteral("all_tracks"), boolProp(QStringLiteral("Also close each gap on every other track that is empty over it"))}},
                       {QStringLiteral("track")}) },
        { "set_snap", "timeline", "Turn magnetic snapping on or off",
          "Editor snap-to-clips/beats/bookmarks. Not undoable.",
          objectSchema({{QStringLiteral("enabled"), boolProp(QStringLiteral("Snap on"))}},
                       {QStringLiteral("enabled")}) },
        { "set_loop_work_area", "playback", "Loop the In/Out range",
          "When on, playback loops over the work area. Not undoable.",
          objectSchema({{QStringLiteral("enabled"), boolProp(QStringLiteral("Loop the work area"))}},
                       {QStringLiteral("enabled")}) },
        { "select_clips", "timeline", "Select several clips",
          "Replace the selection with the given clips (UUIDs). Linked A/V partners are included.",
          objectSchema({{QStringLiteral("clips"),
                         arrayProp(stringProp(QStringLiteral("Clip UUID")),
                                   QStringLiteral("Clip UUIDs to select"))}},
                       {QStringLiteral("clips")}) },
        { "copy_clip_effects", "effects", "Copy a clip's effect stack",
          "Copy the clip's video and audio effects to the effect clipboard.",
          objectSchema(clipRefProps()) },
        { "paste_clip_effects", "effects", "Paste an effect stack",
          "Paste the effect clipboard onto a clip. Fails bad_args when the clipboard is empty.",
          objectSchema(clipRefProps()) },
        { "set_effect_string_param", "effects", "File/string effect param",
          "Set a file- or string-typed effect parameter (e.g. face_swap's sourceImage). Value is an "
          "absolute path or file:// URL. Fails bad_args without index or key, and not_found on a key "
          "the effect doesn't declare.",
          objectSchema(effectOpProps({{QStringLiteral("index"), effectIndexProp()},
                                   {QStringLiteral("key"), stringProp(QStringLiteral("Parameter key from list_effects"))},
                                   {QStringLiteral("value"), stringProp(QStringLiteral("Absolute path, file:// URL, or string value"))}}),
                       {QStringLiteral("clip"), QStringLiteral("index"), QStringLiteral("key"), QStringLiteral("value")}) },
        { "apply_text_preset", "text", "Restyle an existing title",
          "Apply a text style pack (builtin from list_text_presets, or a user: id from "
          "list_user_text_presets) to a text or subtitle clip. Replaces the whole style — font, "
          "layers AND the in/out/loop animation slots — and records it as packId. A pack with an effects "
          "list also adds those clip effects (marked as from the style); applying another pack swaps "
          "only those and keeps effects you added. An effect that is not installed is kept, and "
          "and shows once it is installed. Unknown id fails "
          "not_found; a non-text clip fails type_mismatch.",
          objectSchema(mergeProps({{QStringLiteral("preset"), stringProp(QStringLiteral("Preset id from list_text_presets"))}},
                                  clipRefProps()),
                       {QStringLiteral("preset")}) },
        { "list_caption_styles", "subtitles", "Caption style gallery",
          "Returns {styles:[{id, label, sampleText, tags, builtIn, fromAddon}], n}. chip is one of all, "
          "trending, word-pop, karaoke, box, minimal, emoji, cinematic, mine, addons (default all); q "
          "matches label and tags. Pass an id to apply_caption_style.",
          objectSchema({{QStringLiteral("chip"), stringProp(QStringLiteral("Gallery chip; default all"))},
                        {QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over label and tags"))}}),
          true, false, true },
        { "run_caption_emphasis", "subtitles", "Auto emphasis and emoji",
          "Score the words of a subtitle clip and give the key ones an emphasis role (2-4; keywords, "
          "numbers, names). from/to are 0-based cue indices (default all). emoji also places at most "
          "one emoji per caption page. Words set by hand or by upsert_subtitle_cue are locked and kept.",
          objectSchema(mergeProps({{QStringLiteral("from"), integerProp(QStringLiteral("First cue index"))},
                                   {QStringLiteral("to"), integerProp(QStringLiteral("Last cue index"))},
                                   {QStringLiteral("emoji"), boolProp(QStringLiteral("Also place emoji"))}},
                                  clipRefProps())) },
        { "apply_caption_style", "subtitles", "Style captions per clip or cue",
          "Apply a caption style id from list_caption_styles to a subtitle clip: its look, word paging "
          "(page, accumulate, single word, karaoke line), case, position. With cues (0-based indices) "
          "only those cues switch style and override the clip's; an empty style clears them. An empty "
          "style without cues is No style, the plain subtitle look.",
          objectSchema(mergeProps({{QStringLiteral("style"), stringProp(QStringLiteral("Style id from list_caption_styles; empty = none"))},
                                   {QStringLiteral("cues"), arrayProp(integerProp(QStringLiteral("Cue index")),
                                                                      QStringLiteral("Cue indices to restyle; omit for the whole clip"))}},
                                  clipRefProps())) },
        { "list_user_text_presets", "text", "User-saved text styles",
          "Returns {presets:[{id, label}]}. Apply with apply_user_text_preset.",
          objectSchema({}), true, false, true },
        { "apply_user_text_preset", "text", "Apply a saved text style",
          "Apply a user-saved text style from list_user_text_presets.",
          objectSchema(mergeProps({{QStringLiteral("preset"), stringProp(QStringLiteral("Preset id from list_user_text_presets"))}},
                                  clipRefProps()),
                       {QStringLiteral("preset")}) },
        { "save_text_preset", "text", "Save this clip's text style",
          "Save the clip's current text style as a user preset. Returns {id, label}.",
          objectSchema(mergeProps({{QStringLiteral("label"), stringProp(QStringLiteral("Preset name"))}},
                                  clipRefProps()),
                       {QStringLiteral("label")}) },
        { "rename_user_text_preset", "text", "Rename a saved text style",
          "Rename a user text preset. Not a project edit, so not undoable.",
          objectSchema({{QStringLiteral("preset"), stringProp(QStringLiteral("user: id from list_user_text_presets"))},
                        {QStringLiteral("label"), stringProp(QStringLiteral("New name"))}},
                       {QStringLiteral("preset"), QStringLiteral("label")}) },
        { "delete_user_text_preset", "text", "Delete a saved text style",
          "Delete a user text preset from disk. Clips that used it keep their style. Not undoable.",
          objectSchema({{QStringLiteral("preset"), stringProp(QStringLiteral("user: id from list_user_text_presets"))}},
                       {QStringLiteral("preset")}),
          false, true, true },
        { "export_user_text_preset", "text", "Write a saved text style to a file",
          "Export a user text preset as a .drifttext JSON file. Returns {path}.",
          objectSchema({{QStringLiteral("preset"), stringProp(QStringLiteral("user: id from list_user_text_presets"))},
                        {QStringLiteral("path"), stringProp(QStringLiteral("Absolute destination path"))}},
                       {QStringLiteral("preset"), QStringLiteral("path")}),
          false, false, true },
        { "import_user_text_preset", "text", "Load a text style file as a user preset",
          "Import a .drifttext file exported by export_user_text_preset. Returns {id, label}. Not undoable.",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute path to the file"))}},
                       {QStringLiteral("path")}) },
        { "rename_text_animation_preset", "text", "Rename an imported animation preset",
          "Rename a user: animation preset from import_text_animation. Not undoable.",
          objectSchema({{QStringLiteral("preset"), stringProp(QStringLiteral("user: id from list_text_animations"))},
                        {QStringLiteral("label"), stringProp(QStringLiteral("New name"))}},
                       {QStringLiteral("preset"), QStringLiteral("label")}) },
        { "delete_text_animation_preset", "text", "Delete an imported animation preset",
          "Delete a user: animation preset from disk. Slots that use it fall back to no motion. Not undoable.",
          objectSchema({{QStringLiteral("preset"), stringProp(QStringLiteral("user: id from list_text_animations"))}},
                       {QStringLiteral("preset")}),
          false, true, true },
        { "export_text_animation_preset", "text", "Write an imported animation preset to a file",
          "Export a user: animation preset as a .drifttextanim JSON file. Returns {path}.",
          objectSchema({{QStringLiteral("preset"), stringProp(QStringLiteral("user: id from list_text_animations"))},
                        {QStringLiteral("path"), stringProp(QStringLiteral("Absolute destination path"))}},
                       {QStringLiteral("preset"), QStringLiteral("path")}),
          false, false, true },
        { "list_gradient_presets", "text", "Ready-made gradient stop sets",
          "Returns {presets:[{id, label, kind, angle, stops:[{pos, color}]}], n}: sunset, ocean, "
          "candy, gold, chrome, rainbow, fire, ice, mono, holo, mint, berry. Copy stops/kind/angle "
          "into a layer's paint.gradient (set_text_layer / set_shape_layer), or pass the id as the "
          "gradient look's preset param.",
          objectSchema({{QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over id/label"))}}),
          true, false, true },
        { "list_text_effects", "text", "Shader effects a fill can be painted with",
          "Returns {effects:[{id, label, params:[{id, type, label, default, min, max, options?}]}], "
          "n}: shine, shimmer, neon-pulse, glitch, chrome, dissolve. Use as paint:{kind:\"effect\", "
          "effect:{id, params:{<id>:{type, value}}}} on a text or shape layer; scalar params keyframe "
          "as layer.<layerId>.effect.<param>.",
          objectSchema({}), true, false, true },
        { "duplicate_text_layer", "text", "Copy a shading layer in place",
          "Insert a copy of the layer right above it. Returns {layerId}. Works on text and shape "
          "clips; duplicate_shape_layer is the same tool.",
          objectSchema(mergeProps({{QStringLiteral("id"), stringProp(QStringLiteral("Layer id"))}}, clipRefProps()),
                       {QStringLiteral("id")}) },
        { "duplicate_shape_layer", "canvas", "Copy a shape's shading layer in place",
          "Same as duplicate_text_layer, on a shape clip: returns {layerId}.",
          objectSchema(mergeProps({{QStringLiteral("id"), stringProp(QStringLiteral("Layer id"))}}, clipRefProps()),
                       {QStringLiteral("id")}) },
        { "set_asset_rotation", "media", "Fix a sideways video in the bin",
          "Override the bin asset's orientation losslessly (the decoder rotates; nothing is "
          "re-encoded). degrees is absolute 0/90/180/270; -1 returns to the file's own rotation "
          "tag. Clips already on the timeline keep their own correction — use set_clip_orientation "
          "for those. Returns {asset, degrees, changed}.",
          objectSchema({{QStringLiteral("asset"), assetRefProp()},
                        {QStringLiteral("degrees"), integerProp(QStringLiteral("0, 90, 180, 270, or -1 for the file's tag"), -1, 359)}},
                       {QStringLiteral("asset"), QStringLiteral("degrees")}) },
        { "set_clip_orientation", "canvas", "Fix a sideways video clip",
          "Set a video clip's absolute orientation (0/90/180/270, snapped to the nearest quarter "
          "turn) as a lossless decode-time correction; the clip box is re-fitted when the aspect "
          "flips. inspect detail rows show it as orientation (absolute) and rotationCorrection "
          "(stored delta). Video clips only — fails type_mismatch otherwise.",
          objectSchema(mergeProps({{QStringLiteral("degrees"), integerProp(QStringLiteral("Absolute orientation in degrees"), 0, 359)}},
                                  clipRefProps()),
                       {QStringLiteral("degrees")}) },
        { "list_user_effect_presets", "effects", "User-saved effect stacks",
          "Returns {presets:[{id, label, effectCount, audioEffectCount, labels}]}.",
          objectSchema({}), true, false, true },
        { "apply_effect_preset", "effects", "Apply a saved effect stack",
          "Apply a user-saved effect stack from list_user_effect_presets onto a clip.",
          objectSchema(mergeProps({{QStringLiteral("preset"), stringProp(QStringLiteral("Preset id from list_user_effect_presets"))}},
                                  clipRefProps()),
                       {QStringLiteral("preset")}) },
        { "save_effect_preset", "effects", "Save this clip's effects",
          "Save the clip's current video+audio effect stack as a user preset, or with effect_index "
          "just that one effect (audio:true for an audio effect). Returns {id, label}.",
          objectSchema(mergeProps({{QStringLiteral("label"), stringProp(QStringLiteral("Preset name"))},
                                   {QStringLiteral("effect_index"), effectIndexProp()},
                                   {QStringLiteral("audio"), boolProp(QStringLiteral("effect_index is in the audio effect stack"))}},
                                  clipRefProps()),
                       {QStringLiteral("label")}) },
        { "rename_effect_preset", "effects", "Rename a saved effect stack",
          "Rename a preset from list_user_effect_presets. Not a project edit, so not undoable.",
          objectSchema({{QStringLiteral("preset"), stringProp(QStringLiteral("Preset id from list_user_effect_presets"))},
                        {QStringLiteral("label"), stringProp(QStringLiteral("New name"))}},
                       {QStringLiteral("preset"), QStringLiteral("label")}) },
        { "delete_effect_preset", "effects", "Delete a saved effect stack",
          "Delete a preset from disk. Clips that used it keep their effects. Not undoable.",
          objectSchema({{QStringLiteral("preset"), stringProp(QStringLiteral("Preset id from list_user_effect_presets"))}},
                       {QStringLiteral("preset")}),
          false, true, true },
        { "export_effect_preset", "effects", "Write a saved effect stack to a file",
          "Export a preset as a JSON file. Returns {path}.",
          objectSchema({{QStringLiteral("preset"), stringProp(QStringLiteral("Preset id from list_user_effect_presets"))},
                        {QStringLiteral("path"), stringProp(QStringLiteral("Absolute destination path"))}},
                       {QStringLiteral("preset"), QStringLiteral("path")}),
          false, false, true },
        { "import_effect_preset", "effects", "Load an effect stack file as a preset",
          "Import a file written by export_effect_preset. Returns {id, label}. Not undoable.",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute path to the file"))}},
                       {QStringLiteral("path")}) },
        { "effect_authoring_guide", "effects", "How to write a custom effect",
          "Read before create_effect. Returns {guide} — manifest grammar for effects, transitions and "
          "audio effects, every parameter type and the inspector control it becomes, GLSL rules, "
          "time effects (history: earlier source frames; previousOutput: the effect's last output) and "
          "working examples — plus {processors:[{processor, examples, params}]} for audio effects.",
          objectSchema({{QStringLiteral("kind"), effectKindProp()}}), true, false, true },
        { "create_effect", "effects", "Write a new effect into My Effects",
          "Create a GPU video effect, transition or audio effect from a manifest and shader sources. "
          "The package is parsed and its shaders compiled before anything is installed; failures "
          "return bad_manifest or shader_compile_failed with the driver log. Returns {id, kind, "
          "shaderCheck: ok|skipped|n/a}; id is user.<slug> and works with add_effect / "
          "add_transition / add_audio_effect immediately. Not undoable.",
          objectSchema({{QStringLiteral("kind"), effectKindProp()},
                        {QStringLiteral("slug"), stringProp(QStringLiteral("a-z, 0-9, _ (max 48); the id becomes user.<slug>"))},
                        {QStringLiteral("manifest"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                 {QStringLiteral("description"), QStringLiteral("effect.json / transition.json / audio-effect.json body; id is set for you")}}},
                        {QStringLiteral("files"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                              {QStringLiteral("description"), QStringLiteral("{\"main.frag\": \"<GLSL>\"} — .frag/.glsl sources named by the pipeline")}}},
                        {QStringLiteral("binary_files"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                     {QStringLiteral("description"), QStringLiteral("{\"name.png\": \"<base64>\"} — static textures, thumbnail.png")}}}},
                       {QStringLiteral("kind"), QStringLiteral("slug"), QStringLiteral("manifest")}) },
        { "update_effect", "effects", "Replace a My Effects package",
          "Same as create_effect but replaces an existing user package by id, keeping the id so "
          "clips already using it pick up the change. Bundled and add-on effects are refused "
          "(not_user_effect) — fork those with create_effect. Not undoable.",
          objectSchema({{QStringLiteral("kind"), effectKindProp()},
                        {QStringLiteral("id"), stringProp(QStringLiteral("Existing user effect id"))},
                        {QStringLiteral("manifest"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                 {QStringLiteral("description"), QStringLiteral("Full manifest body")}}},
                        {QStringLiteral("files"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                              {QStringLiteral("description"), QStringLiteral("All shader sources; the package is replaced, not merged")}}},
                        {QStringLiteral("binary_files"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                     {QStringLiteral("description"), QStringLiteral("{\"name.png\": \"<base64>\"}")}}}},
                       {QStringLiteral("kind"), QStringLiteral("id"), QStringLiteral("manifest")}),
          false, false, true },
        { "get_effect_source", "effects", "Read an effect's manifest and shaders",
          "Returns {id, kind, user, uses, manifest, files:{name: source}, binaryFiles:[names]} for any "
          "package-backed effect, transition or audio effect — bundled ones too, to learn from or fork. uses (user packages only) is how many times the project uses it.",
          objectSchema({{QStringLiteral("kind"), effectKindProp()},
                        {QStringLiteral("id"), stringProp(QStringLiteral("Id from list_effects / list_transitions / list_audio_effects"))}},
                       {QStringLiteral("kind"), QStringLiteral("id")}), true, false, true },
        { "import_effect", "effects", "Install a .driftfx file",
          "Install an effect, transition or audio effect package exported by export_effect or Drift "
          "Forge into My Effects. Returns {ids, kind, name}; the id works with add_effect / "
          "add_transition / add_audio_effect. Fails exists when that package is already installed "
          "unless overwrite:true. Not undoable.",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute path to the .driftfx file"))},
                        {QStringLiteral("overwrite"), boolProp(QStringLiteral("Replace an installed package with the same folder"))}},
                       {QStringLiteral("path")}) },
        { "delete_effect", "effects", "Remove a My Effects package",
          "Delete a user effect, transition or audio effect. Refuses with in_use when the project "
          "uses it unless force:true (those uses then render as passthrough). Not undoable.",
          objectSchema({{QStringLiteral("kind"), effectKindProp()},
                        {QStringLiteral("id"), stringProp(QStringLiteral("User effect id"))},
                        {QStringLiteral("force"), boolProp(QStringLiteral("Delete even if the project uses it"))}},
                       {QStringLiteral("kind"), QStringLiteral("id")}), false, true },
        { "export_effect", "effects", "Save a shareable .driftfx",
          "Pack a My Effects package into a .driftfx the user can import elsewhere. Without path, or "
          "when Drift is sandboxed (flatpak, snap) and path is outside its data folder, or the write "
          "fails, the file goes to Drift's exports folder instead. Returns {path, fellBack, reason?} "
          "— tell the user the returned path.",
          objectSchema({{QStringLiteral("kind"), effectKindProp()},
                        {QStringLiteral("id"), stringProp(QStringLiteral("User effect id"))},
                        {QStringLiteral("path"), stringProp(QStringLiteral("Absolute .driftfx output path (optional)"))},
                        {QStringLiteral("author"), stringProp(QStringLiteral("Shown in the import dialog"))},
                        {QStringLiteral("description"), stringProp(QStringLiteral("Shown in the import dialog"))}},
                       {QStringLiteral("kind"), QStringLiteral("id")}) },
        { "list_export_presets", "project", "Named export sizes",
          "Returns {presets:[{id, label}]} — 1080p, YouTube, vertical, and the rest. Use id with "
          "export_with_preset.",
          objectSchema({}), true, false, true },
        { "export_with_preset", "project", "Export using a named size",
          "Start an async encode with a scale preset from list_export_presets. Same polling as "
          "export_video, and the same bakes argument and bakes / bakes_reused reply.",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute output path"))},
                        {QStringLiteral("preset"), stringProp(QStringLiteral("Scale preset id from list_export_presets"))},
                        {QStringLiteral("bakes"), enumProp(QStringLiteral("As export_video: fresh (default), all or none"),
                                                           {QStringLiteral("fresh"), QStringLiteral("all"), QStringLiteral("none")})},
                        {QStringLiteral("embed_chapters"), boolProp(QStringLiteral("Embed timeline bookmarks as container chapters (default true when bookmarks exist)"))},
                        {QStringLiteral("embedChapters"), boolProp(QStringLiteral("Alias of embed_chapters"))}},
                       {QStringLiteral("path"), QStringLiteral("preset")}) },
        { "stabilize_clip", "canvas", "Stabilise shaky footage",
          "Start a two-pass stabilise on a video clip's source range. bake renders a '<name> (stabilized)' "
          "bin asset with the clip's audio, points the clip at it and deletes its linked audio clip. "
          "Re-running always starts from the original video. Async: poll "
          "inspect({clips:true,detail:true}) for that clip's stabilizing/stabilizeProgress/stabilizeStatus.",
          objectSchema(mergeProps(
              {{QStringLiteral("smoothing"), integerProp(QStringLiteral("Smoothing window, typical 10–30"))},
               {QStringLiteral("tripod"), boolProp(QStringLiteral("Lock camera translation"))},
               {QStringLiteral("mode"), enumProp(QStringLiteral("bake renders a stabilized bin asset; keyframes write transform keys"),
                                                 {QStringLiteral("bake"), QStringLiteral("keyframes")})}},
              clipRefProps())) },
        { "cancel_stabilize", "canvas", "Stop stabilise job",
          "Cancel an in-flight stabilize_clip. Returns ok even when nothing was running.",
          objectSchema(clipRefProps()) },
        { "remove_stabilize", "canvas", "Undo stabilize_clip's keyframes",
          "Restore the rest pose of a clip stabilized in keyframes mode. Errors on a bake: that is a "
          "bin asset of its own, so point the clip back at the original instead.",
          objectSchema(clipRefProps()), false, true },
        { "list_addons", "ai", "What add-ons exist",
          "Returns {addons:[{id, name, kind, version, state, installed, categories, tagline, requires}]}. "
          "state is available, queued, downloading, installing, installed, update-available, failed or "
          "needs-newer-app. requires lists the add-on ids it needs. system:true marks one baked into a "
          "read-only install (a container image), which an install_addon update shadows but nothing removes. "
          "Use id with install_addon; addon_details has the full store entry.",
          objectSchema({}), true, false, true },
        { "install_addon", "ai", "Install a model or pack",
          "Queue an add-on from list_addons for download and install, after whatever it requires "
          "(an AI model pulls in the AI engine). Downloads run one at a time. Async: poll list_addons "
          "for state. Returns the plan {ids, added:[{id, name, reason, forName}], missing, downloadSize}; "
          "ids is empty when nothing needed doing. Not undoable.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Add-on id from list_addons"))}},
                       {QStringLiteral("id")}) },
        { "install_addons", "ai", "Install several add-ons",
          "install_addon for a list, planned together so shared requirements download once. Returns the "
          "same plan. Not undoable.",
          objectSchema({{QStringLiteral("ids"),
                         arrayProp({{QStringLiteral("type"), QStringLiteral("string")}},
                                   QStringLiteral("Add-on ids from list_addons"))}},
                       {QStringLiteral("ids")}) },
        { "addon_details", "ai", "Describe an add-on",
          "The store entry for one add-on: name, tagline, summary, useCases, howTo, unlocks, requires "
          "(with installed flags), recommends, size, state and categories.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Add-on id from list_addons"))}},
                       {QStringLiteral("id")}), true, false, true },
        { "cancel_addon_install", "ai", "Stop an add-on install",
          "Cancel an in-flight install_addon. Not undoable.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Add-on id"))}},
                       {QStringLiteral("id")}) },
        { "set_acceleration", "ai", "Pick ONNX Runtime",
          "Set the ONNX Runtime used by AI features. A change may require an app restart. Not undoable.",
          objectSchema({{QStringLiteral("variant"), stringProp(QStringLiteral("Acceleration id (auto, cpu, cuda, …)"))}},
                       {QStringLiteral("variant")}) },
        { "list_face_track", "ai", "Read face anchors",
          "The per-frame face-track sidecar written by detect_faces. Returns {fps, n, frames:[{t, "
          "faces:[{cx, cy, rx, ry, valid}]}]}. t is source seconds. Long tracks are subsampled.",
          objectSchema(clipRefProps()), true, false, true },
        { "auto_reframe", "canvas", "Keep a face in frame",
          "Write positionX/positionY/scaleX/scaleY transform keyframes so the subject stays in frame at the requested aspect. "
          "Does not crop the project canvas, so a 16:9 timeline can still export a 9:16 deliverable. "
          "mode face follows list_face_track (run detect_faces first); center is a static centre crop; "
          "motion is face with heavier smoothing. Returns scale — how much of the source ends up "
          "across the canvas at the tightest point — plus upscaled:true when that is above 1, which "
          "means the crop is being blown up past the source's own resolution and will look soft.",
          objectSchema(mergeProps(
              {{QStringLiteral("aspect"), numberProp(QStringLiteral("Target width/height, e.g. 0.5625 for 9:16"))},
               {QStringLiteral("width"), integerProp(QStringLiteral("Target width pixels — only used to derive aspect when aspect is omitted"))},
               {QStringLiteral("height"), integerProp(QStringLiteral("Target height pixels — only used to derive aspect when aspect is omitted"))},
               {QStringLiteral("mode"),
                propWithDefault(enumProp(QStringLiteral("How to pick the crop"),
                                         {QStringLiteral("face"), QStringLiteral("center"),
                                          QStringLiteral("motion")}),
                                QStringLiteral("face"))}},
              clipRefProps())) },
        { "set_scene_threshold", "scene", "Tune shot detection",
          "Persist the default scene-detect sensitivity (4–100, lower finds more cuts).",
          objectSchema({{QStringLiteral("threshold"), numberProp(QStringLiteral("Sensitivity; lower finds more cuts"), 4, 100)}},
                       {QStringLiteral("threshold")}) },
        { "clear_scenes", "scene", "Drop the shot index",
          "Clear the in-memory scene analysis.",
          objectSchema({}), false, true },
        { "cancel_scene_detection", "scene", "Stop a scene scan",
          "Cancel an in-flight detect_scenes. Returns ok even when nothing was running.",
          objectSchema({}) },
        { "clear_beat_analysis", "audio", "Drop the beat grid",
          "Clear the transient beat analysis so the next detect_beats is not cached.",
          objectSchema({}), false, true },
        { "tts_generate", "voice", "Voiceover from text (billable)",
          "Speak `text` with an ElevenLabs or Fish Audio voice and import the MP3 into the bin (and "
          "onto the timeline with place). BILLABLE on the user's account. Needs a key and the user's "
          "consent (errors not_configured / consent_required tell you what to ask for). Async: "
          "returns {job_id}; the job result has {asset, clip?, duration, path}. Voice ids come from "
          "list_voices; omitted = the default set in Settings. provider \"local\" runs Chatterbox on "
          "this machine instead: free, no key, needs the tts-model addon (local_tts_status); voice is "
          "a list_local_voices id, language/exaggeration apply, and place defaults to off (bin only).",
          objectSchema({{QStringLiteral("provider"), propWithDefault(enumProp(QStringLiteral("Voice service"), {QStringLiteral("elevenlabs"), QStringLiteral("fish"), QStringLiteral("local")}), QStringLiteral("elevenlabs"))},
                        {QStringLiteral("text"), stringProp(QStringLiteral("What to say (≤5000 characters)"))},
                        {QStringLiteral("voice"), stringProp(QStringLiteral("Voice id (ElevenLabs voice_id / Fish reference_id / local list_local_voices id)"))},
                        {QStringLiteral("model"), stringProp(QStringLiteral("Model id; omitted = Settings default (eleven_multilingual_v2 / s2.1-pro)"))},
                        {QStringLiteral("language"), stringProp(QStringLiteral("ElevenLabs: ISO language code to enforce. local: Chatterbox language code (local_tts_status), default the last used"))},
                        {QStringLiteral("exaggeration"), numberProp(QStringLiteral("local only: expressiveness, default the last used (0.5 at first)"), 0.25, 2)},
                        {QStringLiteral("speed"), numberProp(QStringLiteral("Speaking rate (ElevenLabs 0.7–1.2, Fish 0.5–2)"))},
                        {QStringLiteral("stability"), numberProp(QStringLiteral("ElevenLabs voice setting"), 0, 1)},
                        {QStringLiteral("similarity_boost"), numberProp(QStringLiteral("ElevenLabs voice setting"), 0, 1)},
                        {QStringLiteral("style"), numberProp(QStringLiteral("ElevenLabs voice setting"), 0, 1)},
                        {QStringLiteral("place"), QJsonObject{{QStringLiteral("description"), QStringLiteral("true = at the playhead on a free audio lane; or {at, track}")}}}},
                       {QStringLiteral("text")}) },
        { "sfx_generate", "voice", "Sound effect from a prompt (billable)",
          "ElevenLabs text-to-sound-effects: import the result into the bin (and onto the timeline "
          "with place). BILLABLE. Async: returns {job_id}; the job result has {asset, clip?, duration}.",
          objectSchema({{QStringLiteral("prompt"), stringProp(QStringLiteral("Describe the sound"))},
                        {QStringLiteral("duration"), numberProp(QStringLiteral("Seconds (0.5–30); omitted = the model picks"))},
                        {QStringLiteral("prompt_influence"), propWithDefault(numberProp(QStringLiteral("How literally to follow the prompt"), 0, 1), 0.3)},
                        {QStringLiteral("loop"), propWithDefault(boolProp(QStringLiteral("Make it loop seamlessly")), false)},
                        {QStringLiteral("place"), QJsonObject{{QStringLiteral("description"), QStringLiteral("true = at the playhead; or {at, track}")}}}},
                       {QStringLiteral("prompt")}) },
        { "list_voices", "voice", "Voices you can speak with",
          "Voices on the user's ElevenLabs or Fish Audio account (and public ones they can use). "
          "Returns {voices:[{id, name, …}], next?, default_voice}; pass next back as page.",
          objectSchema({{QStringLiteral("provider"), propWithDefault(enumProp(QStringLiteral("Voice service"), {QStringLiteral("elevenlabs"), QStringLiteral("fish")}), QStringLiteral("elevenlabs"))},
                        {QStringLiteral("search"), stringProp(QStringLiteral("Filter by name"))},
                        {QStringLiteral("mine"), propWithDefault(boolProp(QStringLiteral("Fish: only the user's own voices")), false)},
                        {QStringLiteral("page"), QJsonObject{{QStringLiteral("description"), QStringLiteral("next from the previous page")}}},
                        {QStringLiteral("limit"), propWithDefault(numberProp(QStringLiteral("Voices per page"), 1, 100), 30)}}),
          true, false, true },
        { "cloud_provider_status", "voice", "Which cloud services are ready",
          "For elevenlabs and fish: {configured, key_source, consent, tts_model, default_voice, "
          "stt_model}. Keys are never returned.",
          objectSchema({}), true, false, true },
        { "local_tts_status", "voice", "Is local TTS ready",
          "Local Chatterbox voice model: {available, model_loaded, loading, running, addon_id, "
          "languages:[{code,label}], last_voice, last_language, last_exaggeration}. available false = "
          "install addon_id first. warm_up starts loading the model now (about a minute) so the next "
          "generation doesn't wait; it returns at once.",
          objectSchema({{QStringLiteral("warm_up"), propWithDefault(boolProp(QStringLiteral("Start loading the model if it isn't loaded")), false)}}),
          false, false, true },
        { "list_local_voices", "voice", "Local voice library",
          "Voices for tts_generate provider local and voiceover_from_subtitles: {voices:[{id, name, "
          "built_in, source}]}. The built-in voice has id \"default\".",
          objectSchema({}), true, false, true },
        { "add_voice", "voice", "Clone a voice from a sample",
          "Add a voice to the local library from 3-20 s of clean speech: a file (path, absolute) or "
          "a clip's source audio (clip; the clip's trimmed range unless in/out are given). in/out are "
          "seconds in the source file; a longer range keeps its first 20 s. Needs the tts-model addon. "
          "Async: returns {job_id}; the job result has {voice, name}.",
          objectSchema(mergeProps(clipRefProps(),
                       {{QStringLiteral("path"), stringProp(QStringLiteral("Absolute path of an audio or video file (instead of clip)"))},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Name for the voice"))},
                        {QStringLiteral("in"), numberProp(QStringLiteral("Sample start, seconds in the source file"))},
                        {QStringLiteral("out"), numberProp(QStringLiteral("Sample end, seconds in the source file"))}}),
                       {QStringLiteral("name")}) },
        { "rename_voice", "voice", "Rename a local voice",
          "Rename a cloned voice. The built-in voice can't be renamed.",
          objectSchema({{QStringLiteral("voice"), stringProp(QStringLiteral("Voice id from list_local_voices"))},
                        {QStringLiteral("name"), stringProp(QStringLiteral("New name"))}},
                       {QStringLiteral("voice"), QStringLiteral("name")}),
          false, false, true },
        { "remove_voice", "voice", "Delete a local voice",
          "Delete a cloned voice and its stored sample. The built-in voice can't be removed.",
          objectSchema({{QStringLiteral("voice"), stringProp(QStringLiteral("Voice id from list_local_voices"))}},
                       {QStringLiteral("voice")}),
          false, true },
        { "voiceover_from_subtitles", "voice", "Speak a subtitle clip",
          "Speak every caption of a subtitle clip with a local voice, each line placed at its cue "
          "time on new audio tracks (one undo step). Needs the tts-model addon. Async: returns "
          "{job_id}; the job result has {placed, longer} (longer = lines that ran past their caption).",
          objectSchema(mergeProps(clipRefProps(),
                       {{QStringLiteral("voice"), stringProp(QStringLiteral("list_local_voices id; omitted = the last used"))},
                        {QStringLiteral("language"), stringProp(QStringLiteral("Chatterbox language code (local_tts_status); omitted = the last used"))},
                        {QStringLiteral("exaggeration"), numberProp(QStringLiteral("Expressiveness; omitted = the last used"), 0.25, 2)}}),
                       {}) },
        { "get_teleprompter", "voice", "Read the teleprompter script and its settings",
          "Read the Teleprompter panel: {script, lines, chars, speed, font_size, overlay, "
          "follow_recording, playing, position}. script is saved with the project. speed (lines per "
          "second), font_size, overlay (the script shown over the preview) and follow_recording "
          "(scrolling starts, pauses and stops with audio recording) are the user's global settings. "
          "playing and position (lines scrolled) are the live scroll.",
          objectSchema({}), true, false, true },
        { "set_teleprompter", "voice", "Put a script in the teleprompter for the user to read",
          "Put a script in the Teleprompter panel for the user to read while recording a voice-over "
          "themselves, and set how it scrolls. Only supplied keys change. The script is saved with the "
          "project and, as in the panel, is not undoable: replacing a non-empty script that differs "
          "fails conflict unless replace:true, so read it with get_teleprompter first. A new script "
          "stops the scroll and starts from the top. speed, font_size, overlay and follow_recording are "
          "the user's global settings, kept across sessions. Returns the settings plus lines and chars "
          "(not the script).",
          objectSchema({{QStringLiteral("script"), stringProp(QStringLiteral("The whole script; \"\" clears it. Line breaks are kept (\\r\\n becomes \\n)"))},
                        {QStringLiteral("replace"), boolProp(QStringLiteral("Allow replacing a different, non-empty script (default false)"))},
                        {QStringLiteral("speed"), numberProp(QStringLiteral("Scroll speed in lines per second (panel default 0.6)"), 0.1, 5)},
                        {QStringLiteral("font_size"), integerProp(QStringLiteral("Text size in pixels (panel default 32)"), 12, 96)},
                        {QStringLiteral("overlay"), boolProp(QStringLiteral("Show the script over the preview"))},
                        {QStringLiteral("follow_recording"), boolProp(QStringLiteral("Scrolling starts, pauses and stops with audio recording"))}}),
          false, true },
        { "get_job", "ai", "Progress of a background job",
          "State of a job started by transcribe, diarize, tts_generate, sfx_generate, add_voice, voiceover_from_subtitles or a repair_* op: {id, kind, "
          "target, active, progress, status}; once active is false, ok plus result or error. "
          "inspect({detail:true}).jobs.list shows every recent job.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Job id"))}}, {QStringLiteral("id")}),
          true, false, true },
        { "cancel_job", "ai", "Stop a background job",
          "Cancel a running job by id. Returns {cancelled}; false when it had already finished.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Job id"))}}, {QStringLiteral("id")}) },
        { "repair_health", "media", "Is a bin video damaged?",
          "The quick structural check of a video asset's MP4/MOV container that runs on import (a few "
          "box headers, no decode): {asset, health, reason?}. health is ok, damaged or unknown; unknown "
          "for other containers and until the first check lands (a project just opened): "
          "wait_idle({kinds:[\"probe\"]}) and ask again. For the full picture add the file with "
          "repair_add_file and run repair_scan.",
          objectSchema({{QStringLiteral("asset"), stringProp(QStringLiteral("Asset id"))}}, {QStringLiteral("asset")}),
          true, false, true },
        { "repair_list", "media", "Files in the Media Repair workspace",
          "The Media Repair file list: {files:[{file, name, path, asset?, health, state, progress, verdict, "
          "frames, error?}], current}. state is idle, scanning, done, failed or cancelled; verdict pending, "
          "healthy, damaged or unrecoverable. Session-only, not saved with the project.",
          objectSchema({}), true, false, true },
        { "repair_add_file", "media", "Put a video in Media Repair",
          "Add a video file (path; it need not be in the bin, and a file whose index is lost usually "
          "can't be imported at all) or a bin asset to the Media Repair list. Returns {file} (the existing "
          "id when it is already listed). Then repair_scan.",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute path or file:// URL"))},
                        {QStringLiteral("asset"), stringProp(QStringLiteral("Video asset id, instead of path"))},
                        {QStringLiteral("current"), boolProp(QStringLiteral("Also make it the file the workspace shows (default false)"))}}) },
        { "repair_remove_file", "media", "Take a file out of Media Repair",
          "Remove a file from the Media Repair list, cancelling its scan. Nothing on disk changes.",
          objectSchema({{QStringLiteral("file"), stringProp(QStringLiteral("Media Repair file id"))}}, {QStringLiteral("file")}) },
        { "repair_set_reference", "media", "Give a damaged file a reference clip",
          "Set the reference clip for a file: a healthy recording from the same camera and settings, "
          "whose codec settings let frames recovered from a file without its index be decoded "
          "(repair_report needs_reference:true asks for one). path or asset; neither clears it. Takes "
          "effect on the next repair_scan.",
          objectSchema({{QStringLiteral("file"), stringProp(QStringLiteral("Media Repair file id"))},
                        {QStringLiteral("path"), stringProp(QStringLiteral("Reference clip path"))},
                        {QStringLiteral("asset"), stringProp(QStringLiteral("Reference clip asset id"))}},
                       {QStringLiteral("file")}) },
        { "repair_scan", "media", "Check a video for damage and find what is recoverable",
          "Scan a Media Repair file: walk the container, decode-check every frame when it opens, carve "
          "frames out of the raw data when its index is gone. Async: returns {job_id, file}; poll "
          "get_job or wait_idle({kinds:[\"repair\"]}), then read repair_report. cancel_job stops it. "
          "Scanning a file already being scanned returns that job.",
          objectSchema({{QStringLiteral("file"), stringProp(QStringLiteral("Media Repair file id"))},
                        {QStringLiteral("reference"), stringProp(QStringLiteral("Reference clip path to set first (see repair_set_reference)"))}},
                       {QStringLiteral("file")}) },
        { "repair_report", "media", "What a scan found",
          "The file's state and its last scan: {file, name, path, state, progress, verdict, container, "
          "opens, has_index, truncated_at, codec, width, height, fps, duration, frames, decoded_ok, "
          "concealed, errors, carved, recovered, recovered_keys, param_source, needs_reference, "
          "findings:[sentences], clean:{in, out}?, can_export_frames, can_rebuild, can_trim}. frames "
          "counts what repair_export_frames addresses. layout:true adds the byte layout as runs "
          "{offset, size, kind, health, partial?} over `cells` equal slices of the file (the indexed "
          "layout, or the recovered one when carved).",
          objectSchema({{QStringLiteral("file"), stringProp(QStringLiteral("Media Repair file id"))},
                        {QStringLiteral("layout"), boolProp(QStringLiteral("Include the byte layout (default false)"))},
                        {QStringLiteral("cells"), propWithDefault(integerProp(QStringLiteral("Layout resolution"), 8, 4096), 128)}},
                       {QStringLiteral("file")}),
          true, false, true },
        { "repair_export_frames", "media", "Save stills from a damaged video",
          "Write frames of a scanned file as images (damaged ones get a _damaged suffix). Async: returns "
          "{job_id, directory}; the job result has outputs:[paths] (and assets when import is true).",
          objectSchema({{QStringLiteral("file"), stringProp(QStringLiteral("Media Repair file id"))},
                        {QStringLiteral("directory"), stringProp(QStringLiteral("Output folder; omitted = a new folder beside the source"))},
                        {QStringLiteral("first"), integerProp(QStringLiteral("First frame (default 0)"))},
                        {QStringLiteral("last"), integerProp(QStringLiteral("Last frame, inclusive (default: the end)"))},
                        {QStringLiteral("keys_only"), boolProp(QStringLiteral("Keyframes only (default false)"))},
                        {QStringLiteral("format"), propWithDefault(enumProp(QStringLiteral("Image format"), {QStringLiteral("png"), QStringLiteral("jpg")}), QStringLiteral("png"))},
                        {QStringLiteral("import"), boolProp(QStringLiteral("Add the stills to the media bin (default false)"))}},
                       {QStringLiteral("file")}) },
        { "repair_rebuild", "media", "Rebuild a playable clip from a file without its index",
          "Wrap the frames recovered from a carved file (repair_report can_rebuild) into a new MP4, video "
          "only. Async: returns {job_id, output}.",
          objectSchema({{QStringLiteral("file"), stringProp(QStringLiteral("Media Repair file id"))},
                        {QStringLiteral("output"), stringProp(QStringLiteral("Output .mp4 path; omitted = <name>_rebuilt.mp4 beside the source"))},
                        {QStringLiteral("fps"), numberProp(QStringLiteral("Frame rate; omitted = the file's own, else 30"), 1, 240)},
                        {QStringLiteral("import"), boolProp(QStringLiteral("Add the clip to the media bin (default false)"))}},
                       {QStringLiteral("file")}) },
        { "repair_trim", "media", "Keep the clean part of a damaged video",
          "Stream-copy the longest clean stretch of a file that opens (repair_report clean, can_trim) into "
          "a new file, no re-encode. Async: returns {job_id, output, in, out}.",
          objectSchema({{QStringLiteral("file"), stringProp(QStringLiteral("Media Repair file id"))},
                        {QStringLiteral("output"), stringProp(QStringLiteral("Output path; omitted = <name>_trimmed beside the source"))},
                        {QStringLiteral("import"), boolProp(QStringLiteral("Add the copy to the media bin (default false)"))}},
                       {QStringLiteral("file")}) },
        { "detect_silence", "audio", "Find dead air",
          "Find ranges with no speech. method \"energy\" (default) thresholds speech-band amplitude; "
          "\"vad\" uses the Silero voice-activity model (addon vad-model), which ignores music, "
          "breath and room noise that energy mistakes for speech. BLOCKS. Pass clip for that clip, "
          "or start+duration for the mixed timeline. Returns {ranges:[{start,end}], threshold, "
          "source, method} in timeline seconds.",
          objectSchema(mergeProps(
              {{QStringLiteral("start"), numberProp(QStringLiteral("Timeline start seconds (timeline mode)"))},
               {QStringLiteral("duration"), numberProp(QStringLiteral("Range length seconds (timeline mode)"))},
               {QStringLiteral("method"), propWithDefault(enumProp(QStringLiteral("Detector"), {QStringLiteral("energy"), QStringLiteral("vad")}), QStringLiteral("energy"))},
               {QStringLiteral("threshold"), numberProp(QStringLiteral("energy: speech-band amplitude below which a bucket is silence (default 0.02). vad: speech probability below which audio is silence (default 0.5)"), 0, 1)},
               {QStringLiteral("min_duration"), propWithDefault(numberProp(QStringLiteral("Ignore silences shorter than this many seconds")), 0.35)},
               {QStringLiteral("padding"), propWithDefault(numberProp(QStringLiteral("Seconds of room tone to keep on each side of speech")), 0.08)}},
              clipRefProps())),
          true, false, true },
        { "remove_silence", "audio", "Cut dead air in one step",
          "Cut the silences out of a clip (or every clip on a track) and ripple what follows. Linked "
          "audio/video are cut together. Each cut edge gets a short audio-only de-click ramp. One "
          "undo step. Returns {removed:[{start,end}] (timeline seconds before the edit), clips:[surviving ids]}.",
          objectSchema(mergeProps(
              {{QStringLiteral("method"), propWithDefault(enumProp(QStringLiteral("Same as detect_silence"), {QStringLiteral("energy"), QStringLiteral("vad")}), QStringLiteral("energy"))},
               {QStringLiteral("threshold"), numberProp(QStringLiteral("Same as detect_silence"), 0, 1)},
               {QStringLiteral("min_duration"), propWithDefault(numberProp(QStringLiteral("Same as detect_silence")), 0.35)},
               {QStringLiteral("padding"), propWithDefault(numberProp(QStringLiteral("Same as detect_silence")), 0.08)},
               {QStringLiteral("declick"), propWithDefault(numberProp(QStringLiteral("Audio ramp in seconds at each cut; 0 turns it off"), 0, 0.5), 0.03)}},
              clipRefProps())) },
        { "analyze_loudness", "audio", "Measure LUFS and true peak",
          "Integrated loudness (EBU R128 / BS.1770) plus a 4×-interpolated true-peak estimate. Pass "
          "clip or start+duration. BLOCKS. Returns {lufs, true_peak_db, duration}.",
          objectSchema(mergeProps(
              {{QStringLiteral("start"), numberProp(QStringLiteral("Timeline start seconds (timeline mode)"))},
               {QStringLiteral("duration"), numberProp(QStringLiteral("Range length seconds (timeline mode)"))}},
              clipRefProps())),
          true, false, true },
        { "audio_measure", "audio", "Full loudness report",
          "Everything a loudness meter shows over a range: integrated LUFS, loudness range (LRA, needs 6 s), "
          "4x-oversampled true peak, sample peak, loudest momentary (0.4 s) and short-term (3 s) readings, "
          "clipping runs, and gaps (0.1 s loudness under max(-60, integrated-20) LUFS for at least 0.25 s: "
          "{start,end,level_lufs,kind:digital silence|near silence|drop,where?:lead-in|tail|whole file}). "
          "curve:true adds the momentary and short-term LUFS curves (thinned to 600 points; dt says the step). "
          "Three modes like get_waveform: clip (or track+index) measures that clip through its volume and fades "
          "on the timeline, asset a media file in source seconds (omit duration for the whole file), neither "
          "(with start and duration) the MIXED TIMELINE as it would export, master clipper off. Range is capped at "
          "3600 s. BLOCKS. A missing lufs/lra/true_peak_db key means it cannot be computed (all gated out, too "
          "short, or digital silence — then silent:true).",
          objectSchema(mergeProps(
              {{QStringLiteral("asset"), assetRefProp()},
               {QStringLiteral("curve"), propWithDefault(boolProp(QStringLiteral("Include the momentary and short-term loudness curves")), false)},
               {QStringLiteral("start"), numberProp(QStringLiteral("Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."))},
               {QStringLiteral("duration"), numberProp(QStringLiteral("Range length in seconds, max 3600. Required for timeline mode; in asset mode omit it for the whole file."))}},
              clipRefProps())),
          true, false, true },
        { "audio_events", "audio", "Find the hits and swells",
          "Sound events in a range: transient hits (superflux onsets on a 96-band log-mel, refined to the attack "
          "on 1 ms envelopes, so at is where the sound actually begins) and swells (whoosh / riser build-ups, "
          "timed at their peak). Each event has strength 0..1, level_db (dBFS peak), prominence_db (rise of the "
          "K-weighted level over the bed just before — the number to rank by; a hit after silence is huge), band "
          "(full, low < 200 Hz, high > 2 kHz) and length_ms. Use it to find where a sound effect lands, what is "
          "loud enough to be an accent, or to place a cut on a hit. Same clip / asset / timeline modes as "
          "audio_measure; range capped at 600 s. BLOCKS. Returns {n, swells, truncated, events:[{at,kind:hit|swell,"
          "strength,level_db,prominence_db,band,length_ms}]} in chronological order; over limit keeps the most "
          "prominent. Dense music always has some onset nearby, so read audio_sync's chance figures before "
          "trusting a match.",
          objectSchema(mergeProps(
              {{QStringLiteral("asset"), assetRefProp()},
               {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Most events to return, strongest kept"), 1, 500), 200)},
               {QStringLiteral("min_prominence_db"), propWithDefault(numberProp(QStringLiteral("Skip events less than this many dB over their bed (6 = deliberate accents)")), 0)},
               {QStringLiteral("start"), numberProp(QStringLiteral("Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."))},
               {QStringLiteral("duration"), numberProp(QStringLiteral("Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."))}},
              clipRefProps())),
          true, false, true },
        { "audio_sync", "audio", "Check sound lands on the cuts",
          "For each cut, the audio event that answers it. Cuts are the video-track clip boundaries inside the "
          "range, or pass at:[…] for explicit times (required in asset mode, which has no timeline). status: ok = "
          "an onset within tolerance_ms; near = within 100 ms; swell = a build-up peaking within 300 ms; peak = no "
          "onset, only a soft level peak within 150 ms (check it); off = only a strong onset within 250 ms; "
          "no_sound = nothing. offset_ms = sound minus picture (negative = sound early). stats carry hit rates "
          "next to chance_* — what random cue times would score at this event density — and accent_* for strong "
          "accents only (>= 6 dB over the bed, top 20%): on a dense mix read those, a plain hit rate means little "
          "when chance is high. no_sound lists the cuts with no hit. Same clip / asset / timeline modes as "
          "audio_measure; range capped at 600 s; at beyond 400 cues is trimmed (truncated:true). BLOCKS. Fix a "
          "miss by moving the sound clip by offset_ms.",
          objectSchema(mergeProps(
              {{QStringLiteral("asset"), assetRefProp()},
               {QStringLiteral("at"), arrayProp(numberProp(QStringLiteral("Seconds")), QStringLiteral("Cue times to check instead of the timeline's cuts (timeline seconds, or source seconds in asset mode)"))},
               {QStringLiteral("tolerance_ms"), propWithDefault(numberProp(QStringLiteral("How close an onset must be to count as ok (a frame is 33 at 30 fps)"), 5, 250), 40)},
               {QStringLiteral("start"), numberProp(QStringLiteral("Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."))},
               {QStringLiteral("duration"), numberProp(QStringLiteral("Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."))}},
              clipRefProps())),
          true, false, true },
        { "audio_tag", "audio", "Name the sounds and sections",
          "What a range sounds like, from the audio.clap addon (and audio.ast for speech and music). sections: the "
          "range cut where the sound changes (3 s windows merged while neighbours stay alike, split at strong "
          "timbre or level changes), each with a label (genre, instruments, mood, 'also:' sources from AST, ambience, "
          "voice), the top two vocabulary tags per category (music_genre, music_mood, instruments, ambience, voice) "
          "with z, and speech / music / silence probabilities. events: the most important hits and swells of "
          "audio_events (limit of them; those at a cut first), each with sound (WHOOSH, RISER, HIT, KEY, UI, STEP, "
          "FOLEY, NOTE, DRUM, VOICE), label, the top 3 sound tags with z, exposed (>= 12 dB over its bed, so the tag "
          "is more reliable) and sounds_like (calibrated vocabulary terms with verdict strong|plausible|weak). "
          "Tags on music mixes are guesses; trust exposed hits and z >= 2.5 sections. Same clip / asset / timeline "
          "modes as audio_measure; range capped at 600 s. BLOCKS (about a second per tagged event and per 2 s of "
          "section; a minute of audio takes tens of seconds on CPU). Missing addons return addon_missing.",
          objectSchema(mergeProps(
              {{QStringLiteral("asset"), assetRefProp()},
               {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Most events to tag, most important first"), 1, 96), 20)},
               {QStringLiteral("sections"), propWithDefault(boolProp(QStringLiteral("Also split the range into labelled sections")), true)},
               {QStringLiteral("at"), arrayProp(numberProp(QStringLiteral("Seconds")), QStringLiteral("Cut or cue times: events within 100 ms of one are always tagged (timeline seconds, or source seconds in asset mode)"))},
               {QStringLiteral("start"), numberProp(QStringLiteral("Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."))},
               {QStringLiteral("duration"), numberProp(QStringLiteral("Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."))}},
              clipRefProps())),
          true, false, true },
        { "audio_find", "audio", "Find a sound by name",
          "Where in a range a described sound happens. term is one of the 322 vocabulary terms (sound, music "
          "and ambience descriptions such as \"heavy rain\", \"a fast whoosh\", \"applause\", \"crisp hi-hats\"), or "
          "words that all appear in one (\"whoosh\" picks the shortest such term); the reply's term is the one used. "
          "There is no free-text search: anything else returns error unknown_term with the closest vocabulary terms in "
          "closest. Sliding windows plus excerpts around the strongest hits are scored with the calibrated CLAP "
          "match. Returns moments:[{start,end,z,cosine,verdict,source:window|event}] best first, non-overlapping, "
          "in the scope's seconds (timeline seconds, or source seconds in asset mode). z >= 3 strong (right 98% of "
          "the time on a held-out set), 2.5 plausible, 2 weak, below 2 nothing in this range sounds like the term. "
          "Same clip / asset / timeline modes as audio_measure; range capped at 600 s. BLOCKS (up to ~90 model "
          "runs). Needs the audio.clap addon (addon_missing otherwise).",
          objectSchema(mergeProps(
              {{QStringLiteral("term"), stringProp(QStringLiteral("A vocabulary term, e.g. \"heavy rain\", \"a door slam\", \"upbeat pop music\""))},
               {QStringLiteral("asset"), assetRefProp()},
               {QStringLiteral("top"), propWithDefault(integerProp(QStringLiteral("Most moments to return"), 1, 20), 5)},
               {QStringLiteral("start"), numberProp(QStringLiteral("Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."))},
               {QStringLiteral("duration"), numberProp(QStringLiteral("Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."))}},
              clipRefProps()), {QStringLiteral("term")}),
          true, false, true },
        { "audio_rank", "audio", "Rank media by a sound",
          "Rank media-bin audio and video assets by how well their sound matches one vocabulary term (same terms as "
          "audio_find; unknown_term lists the closest). Each file is embedded from up to six 10 s windows spread "
          "over it. Returns results:[{asset,name,z,cosine,verdict,near_silent,sounds_most_like}] best first; "
          "near-silent files (peak under -60 dBFS) rank last with verdict no match. z >= 3 strong, 2.5 plausible, "
          "2 weak. Pick a sound effect or a clip from the bin by what it sounds like. Files without an audio track "
          "are listed in skipped_no_audio. At most 100 assets per call. BLOCKS (roughly a second per asset). Needs "
          "the audio.clap addon.",
          objectSchema(
              {{QStringLiteral("term"), stringProp(QStringLiteral("A vocabulary term, e.g. \"a deep cinematic whoosh\", \"applause\""))},
               {QStringLiteral("assets"), arrayProp(assetRefProp(), QStringLiteral("Assets to rank; omit for every audio and video asset in the bin"))},
               {QStringLiteral("top"), propWithDefault(integerProp(QStringLiteral("Most results to return"), 1, 100), 5)}},
              {QStringLiteral("term")}),
          true, false, true },
        { "audio_presence", "audio", "Where speech and music are",
          "Speech, music and silence along a range, from the audio.ast addon (AudioSet classifier, 5.12 s windows "
          "every 2.56 s). Returns segments:[{start,end,kind}] with kind speech | music | speech+music | silence | "
          "other (sound that is neither), plus speech_seconds, music_seconds and silence_seconds. Music under "
          "speech reads as speech+music. A window counts as speech or music from probability 0.3. Use it to find "
          "where dialogue is before ducking music, or where nothing is said. Same clip / asset / timeline modes as "
          "audio_measure; range capped at 600 s. BLOCKS. Needs the audio.ast addon.",
          objectSchema(mergeProps(
              {{QStringLiteral("asset"), assetRefProp()},
               {QStringLiteral("start"), numberProp(QStringLiteral("Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."))},
               {QStringLiteral("duration"), numberProp(QStringLiteral("Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."))}},
              clipRefProps())),
          true, false, true },
        { "audio_sheet", "audio", "See the soundtrack",
          "One annotated image of the sound over a range, on a shared time axis: a frame after each cut, "
          "labelled hits and swells, a 30 Hz-16 kHz spectrogram (silence is black), the waveform, momentary and "
          "short-term loudness with the integrated level and gaps shaded yellow, beat ticks, and a marker per cut "
          "coloured by sync (green onset within tolerance, amber within 100 ms, blue swell, violet level peak "
          "only, red no hit) with dashed cut lines through every lane. Use it to judge a whole mix at a glance "
          "— where the sound dies, what clips, whether hits land on the cuts. Same clip / asset / timeline modes "
          "as audio_measure; range capped at 600 s (zoom with start+duration). BLOCKS. Returns a summary, the "
          "measure numbers, events, cuts, sync stats and items (as audio_measure / audio_sync) and an inline "
          "JPEG (long edge <= 1600 px); return:\"path\" writes the full-width PNG to this session's agent-image cache "
          "folder (deleted when Drift quits, or swept after a day if it crashed; import_media copies it into the project) and returns its path instead. Asset mode draws frames only for video files and only at the "
          "at times. With the audio.clap / audio.ast addons installed the sheet also gets a sections lane, sound "
          "names on the hits and a speech / music lane (tags:false skips that and its model time; the reply then "
          "carries sections, tagged_events and presence, or tags_missing naming the addons to install). image "
          "result cannot run inside apply unless return is path.",
          objectSchema(mergeProps(
              {{QStringLiteral("asset"), assetRefProp()},
               {QStringLiteral("at"), arrayProp(numberProp(QStringLiteral("Seconds")), QStringLiteral("Cue times to mark and sync-check instead of the timeline's cuts (timeline seconds, or source seconds in asset mode)"))},
               {QStringLiteral("frames"), propWithDefault(boolProp(QStringLiteral("Draw a frame after each cut")), true)},
               {QStringLiteral("tags"), propWithDefault(boolProp(QStringLiteral("Add sections, sound names and speech / music when audio.clap / audio.ast are installed")), true)},
               {QStringLiteral("width"), propWithDefault(integerProp(QStringLiteral("Sheet width in px"), 1000, 2400), 2000)},
               {QStringLiteral("return"), propWithDefault(enumProp(QStringLiteral("image is an inline JPEG; path writes the full-size PNG to disk"),
                                                                   {QStringLiteral("image"), QStringLiteral("path")}),
                                                          QStringLiteral("image"))},
               {QStringLiteral("start"), numberProp(QStringLiteral("Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."))},
               {QStringLiteral("duration"), numberProp(QStringLiteral("Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."))}},
              clipRefProps())),
          true, false, true },
        { "normalize_volume", "audio", "Match a LUFS target",
          "Measure the clip, then set its scalar volume so integrated loudness matches target_lufs. "
          "Clamped to 0..2.",
          objectSchema(mergeProps(
              {{QStringLiteral("target_lufs"), propWithDefault(numberProp(QStringLiteral("Target integrated LUFS")), -16.0)}},
              clipRefProps())) },
        { "duck_under", "audio", "Lower music under speech",
          "Write volume keyframes on this (music) clip that dip whenever speech is present on "
          "over_track or over_clips (all other tracks are ignored). Speech is found with the "
          "Silero voice model when installed (method auto/vad), otherwise by loudness (energy). "
          "amount is the volume multiplier during speech, or give reduce_db. Pauses shorter than "
          "hold + attack + release stay ducked. Re-running replaces the previous pass. One undo "
          "step. Returns {keys, speech, rest, ducked, method}.",
          objectSchema(mergeProps(
              {{QStringLiteral("over_track"), integerProp(QStringLiteral("Track whose non-silent ranges drive the duck"))},
               {QStringLiteral("over_clips"), arrayProp(stringProp(QStringLiteral("Clip UUID")), QStringLiteral("Speech clips; wins over over_track"))},
               {QStringLiteral("amount"), propWithDefault(numberProp(QStringLiteral("Multiplier during speech"), 0, 1), 0.3)},
               {QStringLiteral("attack"), propWithDefault(numberProp(QStringLiteral("Seconds to ramp down before speech")), 0.12)},
               {QStringLiteral("release"), propWithDefault(numberProp(QStringLiteral("Seconds to ramp back after speech")), 0.25)},
               {QStringLiteral("reduce_db"), numberProp(QStringLiteral("Reduction in dB (<= 0); overrides amount"), -60, 0)},
               {QStringLiteral("hold"), propWithDefault(numberProp(QStringLiteral("Pauses shorter than this stay ducked, seconds"), 0, 10), 0.5)},
               {QStringLiteral("sensitivity"), propWithDefault(numberProp(QStringLiteral("0 = only loud speech, 1 = quiet speech too"), 0, 1), 0.5)},
               {QStringLiteral("method"), propWithDefault(stringProp(QStringLiteral("auto, energy (loudness) or vad (voice model)")), QStringLiteral("auto"))}},
              clipRefProps())) },
        { "setup_multicam", "multicam", "Open a multi-camera session",
          "With two or more video clips selected, start punching those as angles. Otherwise place "
          "every video asset onto its own track and start a session. Returns {active, angles}.",
          objectSchema({}) },
        { "switch_angle", "multicam", "Cut to another camera",
          "Punch `angle` (0-based) at the playhead. Session-only until save_multicam_*; not undoable.",
          objectSchema({{QStringLiteral("angle"), integerProp(QStringLiteral("0-based angle index"))}},
                       {QStringLiteral("angle")}) },
        { "end_multicam", "multicam", "Abandon the session",
          "Close the multicam session without writing cuts into the project. Not undoable.",
          objectSchema({}) },
        { "save_multicam_separate", "multicam", "Keep each camera on its track",
          "Write the session as separate tracks and end it.",
          objectSchema({}) },
        { "save_multicam_combined", "multicam", "Bake a single program track",
          "Write the session as one combined program track and end it.",
          objectSchema({}) },
        { "market_status", "market", "See what the marketplace offers before searching it",
          "Whether this build has a marketplace and what it serves: {configured, offline, revision, features, "
          "sources:[{id, kind, label, mediaKind, searchable, canResolve, categories (with children), providers?, sorts?}]}. "
          "Sources are stock.<type> (video, photo, audio, music, greenscreen), drift-assets, sfx and "
          "community.<kind> (effect, transition, audio-effect, look, theme, effect-template). "
          "source:<id> returns that one source in full. layout:true adds pages:[{id, title, sections:[{id, type, "
          "title, source}]}] so a section can be searched by its \"page/section\" name. refresh:true re-reads the "
          "server's manifest first (waits up to 15 s).",
          objectSchema({{QStringLiteral("source"), stringProp(QStringLiteral("Source id for the full detail of one source"))},
                        {QStringLiteral("layout"), boolProp(QStringLiteral("Include the pages and sections"))},
                        {QStringLiteral("refresh"), boolProp(QStringLiteral("Re-fetch the manifest from the server first"))}}),
          true, false, true },
        { "market_search", "market", "Find stock media, Drift assets, sounds or community add-ons",
          "List one source, or run a section's own binding with section:\"page/section\" (its sort, category and "
          "page size become defaults). Returns {source, items:[{id, title, kind, dur?, w?, h?, by?, tags, category?, "
          "thumb, preview?, variants:n, installed}], next_cursor?, has_more, quota?, warnings?}. Omit q for the "
          "featured listing. category, sort and period use the values market_status lists for the source; "
          "provider \"*\" asks every provider; filters is a map of filter id to value. more:true fetches the next "
          "page of the previous search of that source (earlier ids stay valid); cursor restarts from a returned "
          "next_cursor. type is an alias for source:\"stock.<type>\". Blocks until the service answers. "
          "A resolve-only source needs market_resolve. Errors rate_limited, app_too_old and quota_exceeded come back "
          "as {ok:false, error, detail}.",
          objectSchema({{QStringLiteral("source"), stringProp(QStringLiteral("Source id from market_status"))},
                        {QStringLiteral("section"), stringProp(QStringLiteral("page/section from market_status({layout:true}); runs that section's binding"))},
                        {QStringLiteral("q"), stringProp(QStringLiteral("Free-text query; empty = featured"))},
                        {QStringLiteral("category"), stringProp(QStringLiteral("Category id from market_status"))},
                        {QStringLiteral("sort"), stringProp(QStringLiteral("Sort id from market_status"))},
                        {QStringLiteral("period"), stringProp(QStringLiteral("Trending window, for sources that have one"))},
                        {QStringLiteral("provider"), stringProp(QStringLiteral("Provider id; * searches all of them"))},
                        {QStringLiteral("filters"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}, {QStringLiteral("description"), QStringLiteral("Filter id -> value, using the filters market_status lists for the source")}}},
                        {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Items per page"), 1, 50), 24)},
                        {QStringLiteral("cursor"), stringProp(QStringLiteral("next_cursor from an earlier result"))},
                        {QStringLiteral("more"), boolProp(QStringLiteral("Fetch the next page of the previous search instead of a new one"))},
                        {QStringLiteral("type"), stringProp(QStringLiteral("Alias for source:\"stock.<type>\""))}}),
          true, false, false },
        { "market_item", "market", "Read one listing in full",
          "One item fetched from the service: description, license, variants:[{id, label, w, h}], thumb, preview, "
          "web_url, min_app_version, installed, install_state, extra. Use it to pick a variant for market_install.",
          objectSchema({{QStringLiteral("source"), stringProp(QStringLiteral("Source id"))},
                        {QStringLiteral("id"), stringProp(QStringLiteral("Item id from market_search"))}},
                       {QStringLiteral("source"), QStringLiteral("id")}),
          true, false, true },
        { "market_resolve", "market", "Turn a pasted page URL into a listing",
          "For sources that resolve links (YouTube-style) rather than search. Returns {item} with variants; pass its "
          "source and id to market_install. Can take a while: blocks for wait seconds (default 90).",
          objectSchema({{QStringLiteral("url"), stringProp(QStringLiteral("Page URL the user pasted"))},
                        {QStringLiteral("wait"), propWithDefault(integerProp(QStringLiteral("Seconds to wait for the link to resolve"), 1, 300), 90)}},
                       {QStringLiteral("url")}),
          true, false, false },
        { "market_preview", "market", "Look at a listing's thumbnail or preview",
          "Fetches the item's thumbnail (what:thumb) or preview (what:preview), caches it under the app cache and "
          "returns a downscaled JPEG as image content with meta {path, w, h, mime}. Video and audio previews return "
          "meta {path, mime, dur} only, no image. image:false returns just the meta. Not batchable in apply: call it "
          "directly.",
          objectSchema({{QStringLiteral("source"), stringProp(QStringLiteral("Source id"))},
                        {QStringLiteral("id"), stringProp(QStringLiteral("Item id"))},
                        {QStringLiteral("what"), propWithDefault(enumProp(QStringLiteral("Which image"), {QStringLiteral("thumb"), QStringLiteral("preview")}), QStringLiteral("thumb"))},
                        {QStringLiteral("image"), propWithDefault(boolProp(QStringLiteral("Return the image itself")), true)},
                        {QStringLiteral("max"), propWithDefault(integerProp(QStringLiteral("Longest side in pixels"), 128, 1024), 512)}},
                       {QStringLiteral("source"), QStringLiteral("id")}),
          true, false, true },
        { "market_install", "market", "Install a listing into the project or the app",
          "Install an item: stock media, Drift assets and sounds land in the media bin; community items install as an "
          "effect, theme, look or template; face props go to the face-prop library. Stock items SPEND the provider's "
          "per-machine quota (see market_search quota). Not undoable. Without wait it returns {job} at once; with wait:<seconds> "
          "(max 600) it blocks and returns {ok, job, result} where result is {asset} | {prop} | {effect} | {theme} | "
          "{look} | {template}. A failed or cancelled install comes back {ok:false, error, detail, job}. variant is a "
          "variant id from market_item; dir (stock only) is an absolute folder to save into. place:{at, track, new_track} "
          "puts the asset on the timeline once installed (needs wait > 0 and a bin asset) and adds {clip, placed, "
          "requested, reason?}; the placement is one undo step. An item that is still installing fails conflict.",
          objectSchema({{QStringLiteral("source"), stringProp(QStringLiteral("Source id"))},
                        {QStringLiteral("id"), stringProp(QStringLiteral("Item id from market_search or market_resolve"))},
                        {QStringLiteral("variant"), stringProp(QStringLiteral("Variant id from market_item (default: the source's default)"))},
                        {QStringLiteral("dir"), stringProp(QStringLiteral("Absolute folder to save into (stock sources only; default: Drift's own media area)"))},
                        {QStringLiteral("wait"), propWithDefault(integerProp(QStringLiteral("Seconds to block for completion; 0 returns immediately"), 0, 600), 0)},
                        {QStringLiteral("place"), objectSchema({{QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds (default: playhead)"))},
                                                                {QStringLiteral("track"), integerProp(QStringLiteral("Track index"))},
                                                                {QStringLiteral("new_track"), boolProp(QStringLiteral("Place on a new track"))}})}},
                       {QStringLiteral("source"), QStringLiteral("id")}),
          false, false, false },
        { "market_downloads", "market", "Poll marketplace, add-on and update downloads",
          "Every transfer the app runs: {active, jobs:[{id, kind, title, status, phase, progress, bytes, total, speed, "
          "error?, error_code?, retryable, cancellable, result?}]}. kind is stock | community | drift-asset | sfx | "
          "addon | update. status runs waiting -> queued/processing -> downloading -> importing/installing -> done, "
          "or failed/cancelled. result carries the asset id or path once done. kind filters; clear:true forgets "
          "finished jobs.",
          objectSchema({{QStringLiteral("kind"), stringProp(QStringLiteral("Only jobs of this kind"))},
                        {QStringLiteral("clear"), boolProp(QStringLiteral("Forget finished, failed and cancelled jobs"))}}),
          true, false, true },
        { "market_cancel_download", "market", "Stop a running download",
          "Cancel a running job of any kind by its id from market_downloads. Finished jobs fail conflict. Not undoable.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Job id from market_downloads"))}},
                       {QStringLiteral("id")}),
          false, true, true },
        { "market_retry_download", "market", "Retry a failed or cancelled download",
          "Restart a failed or cancelled job of any kind by its id from market_downloads. Stock retries spend quota "
          "again. Jobs that are not retryable fail conflict.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Job id from market_downloads"))}},
                       {QStringLiteral("id")}),
          false, false, false },
        { "market_open", "market", "Show the user a marketplace page",
          "Ask the app window to open the Marketplace on a page (ids from market_status({layout:true})), on the "
          "downloads tab (tab:\"downloads\"), or on one item's detail. Returns {opened:true} once requested; "
          "a headless instance has no window to show it in.",
          objectSchema({{QStringLiteral("page"), stringProp(QStringLiteral("Page id"))},
                        {QStringLiteral("tab"), stringProp(QStringLiteral("\"downloads\" for the downloads tab"))},
                        {QStringLiteral("item"), objectSchema({{QStringLiteral("source"), stringProp(QStringLiteral("Source id"))},
                                                               {QStringLiteral("id"), stringProp(QStringLiteral("Item id"))}},
                                                              {QStringLiteral("source"), QStringLiteral("id")})}}),
          false, false, true }
