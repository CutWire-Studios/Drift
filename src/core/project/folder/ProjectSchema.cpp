#include "core/project/folder/ProjectSchema.h"

#include "core/base/Json.h"
#include "core/project/ProjectJson.h"
#include "core/project/SaveFileJson.h"
#include "core/project/parts/PartTypes.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace drift::projdir {

// Folder files that are not one of the project structs. Glaze meta lives here, not in an anonymous
// namespace: a reflected aggregate needs linkage.
struct TemplateParamFile
{
    std::optional<QString> defaultValue;
    std::optional<QString> label;
    QString name;
    std::optional<std::vector<QString>> options;
    QString type;
};

struct TemplateFile
{
    std::optional<QString> data;
    std::optional<QString> description;
    QString name;
    std::optional<QString> output;
    std::vector<TemplateParamFile> params;
};

struct SequenceFile
{
    QString id;
};

struct BinFile
{
    QStringList assetOrder;
    QList<BinFolder> folders;
};

struct MarkersFile
{
    QList<Bookmark> markers;
};

struct RhythmFile
{
    QString beatSourceClipId;
    decltype(ProjectDoc::rhythm) maps;
};

} // namespace drift::projdir

template <>
struct glz::meta<drift::projdir::TemplateParamFile>
{
    using T = drift::projdir::TemplateParamFile;
    static constexpr auto value = glz::object("default", &T::defaultValue, "label", &T::label, "name", &T::name,
                                              "options", &T::options, "type", &T::type);
};

template <>
struct glz::meta<drift::projdir::TemplateFile>
{
    using T = drift::projdir::TemplateFile;
    static constexpr auto value = glz::object("data", &T::data, "description", &T::description, "name", &T::name,
                                              "output", &T::output, "params", &T::params);
};

template <>
struct glz::meta<drift::projdir::SequenceFile>
{
    using T = drift::projdir::SequenceFile;
    static constexpr auto value = glz::object("id", &T::id);
};

template <>
struct glz::meta<drift::projdir::BinFile>
{
    using T = drift::projdir::BinFile;
    static constexpr auto value = glz::object("assetOrder", &T::assetOrder, "folders", &T::folders);
};

template <>
struct glz::meta<drift::projdir::MarkersFile>
{
    using T = drift::projdir::MarkersFile;
    static constexpr auto value = glz::object("markers", &T::markers);
};

template <>
struct glz::meta<drift::projdir::RhythmFile>
{
    using T = drift::projdir::RhythmFile;
    static constexpr auto value = glz::object("beatSourceClipId", &T::beatSourceClipId, "maps", &T::maps);
};

namespace drift::projdir {

namespace {

FieldDesc f(const char *key, const char *type, const char *doc, const char *items = "")
{
    FieldDesc d;
    d.key = QLatin1String(key);
    d.type = QLatin1String(type);
    d.doc = QLatin1String(doc);
    d.items = QLatin1String(items);
    return d;
}

FieldDesc e(const char *key, const QStringList &values, const char *doc)
{
    FieldDesc d = f(key, "string", doc);
    d.enumValues = values;
    return d;
}

FieldDesc req(FieldDesc d)
{
    d.required = true;
    return d;
}

QStringList clipTypes()
{
    QStringList out;
    for (int i = static_cast<int>(ClipType::Video); i <= static_cast<int>(ClipType::Generator); ++i)
        out.append(clipTypeToString(static_cast<ClipType>(i)));
    return out;
}

QStringList trackTypes()
{
    QStringList out;
    for (int i = static_cast<int>(TrackType::Video); i <= static_cast<int>(TrackType::Adjustment); ++i)
        out.append(trackTypeToString(static_cast<TrackType>(i)));
    return out;
}

QStringList adjustmentKinds()
{
    QStringList out;
    for (int i = static_cast<int>(AdjustmentKind::VideoEffects); i <= static_cast<int>(AdjustmentKind::Environment); ++i)
        out.append(adjustmentKindToString(static_cast<AdjustmentKind>(i)));
    return out;
}

QStringList adjustmentScopes()
{
    QStringList out;
    for (int i = static_cast<int>(AdjustmentScope::AllBelow); i <= static_cast<int>(AdjustmentScope::Light); ++i)
        out.append(adjustmentScopeToString(static_cast<AdjustmentScope>(i)));
    return out;
}

QStringList mediaKinds()
{
    QStringList out;
    for (int i = static_cast<int>(MediaKind::Video); i <= static_cast<int>(MediaKind::Other); ++i)
        out.append(mediaKindToString(static_cast<MediaKind>(i)));
    return out;
}

QList<FieldDesc> clipFields()
{
    return {
        req(f("id", "string", "Unique clip id. Ids are referenced by links, feature files and scripts; never reuse one.")),
        e("type", clipTypes(), "What the clip is. Decides which other keys matter."),
        f("assetId", "string", "Id of the asset in assets/ this clip plays. Empty for text, shapes and adjustments."),
        f("name", "string", "Display name."),
        f("label", "string", "Free label shown on the clip (set_clip_label)."),
        f("timelineStartUs", "number", "Where the clip starts on the timeline, in microseconds (1 s = 1000000)."),
        f("timelineDurationUs", "number", "How long the clip lasts on the timeline, in microseconds."),
        f("srcInUs", "number", "Start inside the source media, in microseconds."),
        f("srcOutUs", "number", "End inside the source media, in microseconds."),
        f("path", "string", "Media file. Relative to the project folder when inside it."),
        f("thumbnailPath", "string", "Cached thumbnail; written by the editor."),
        f("filmstripPath", "string", "Cached filmstrip; written by the editor."),
        f("linkId", "string", "Shared by the video and audio halves of one linked clip."),
        f("linkedClipId", "string", "Id of the clip this adjustment is pinned to."),
        f("sourceVideoClipId", "string", "Video clip an audio clip was split from."),
        f("linkLoose", "boolean", "Linked halves move independently."),
        f("suppressEmbeddedAudio", "boolean", "Mute the audio inside a video clip."),
        f("audioStreamIndex", "integer", "Which audio stream of the source to play."),
        e("adjustmentKind", adjustmentKinds(), "For adjustment clips: what the clip applies."),
        f("textContent", "string", "Text of a text clip."),
        f("textStyle", "object", "Font, size, colour, layout and outline of a text clip; solid3d extrudes and bevels the glyphs into lit 3D text."),
        f("textScript", "string", "Lua that builds per-frame text; see docs/text.md."),
        f("subtitleCues", "array", "Cues of a subtitle clip: {startUs, endUs, text}.", "object"),
        f("shapeStyle", "object", "Fill, stroke and geometry of a shape clip."),
        f("emoji", "string", "Emoji glyph sequence of an emoji clip."),
        f("blendMode", "string", "How the clip blends over what is below (normal, multiply, screen, ...)."),
        f("speed", "number", "Playback speed; 1 is normal."),
        f("speedCurve", "any", "Speed ramp keyframes."),
        f("reverse", "boolean", "Play backwards."),
        f("loop", "boolean", "Repeat the source to fill the clip."),
        f("loopOffsetUs", "number", "Loop phase, in microseconds."),
        f("flipH", "boolean", "Mirror horizontally."),
        f("flipV", "boolean", "Mirror vertically."),
        f("mask", "object", "Mask applied to the clip."),
        f("faceTrackPath", "string", "Face-tracking data file."),
        f("faceTrackSrcOffsetUs", "number", "Source offset of the face track."),
        f("depthPath", "string", "Depth map video."),
        e("stabilizeMode", {QStringLiteral("bake"), QStringLiteral("keyframes")}, "Stabilize mode."),
        f("stabilizeSmoothing", "number", "Stabilize smoothing."),
        f("stabilizeTripod", "boolean", "Stabilize as a locked-off tripod shot."),
        f("stabilizeAppliedSmoothing", "number", "Smoothing the baked stabilization used."),
        f("stabilizeAppliedTripod", "boolean", "Tripod flag the baked stabilization used."),
        f("stabilizeAppliedMode", "string", "Mode the baked stabilization used."),
        f("stabilizeHasRestPose", "boolean", "A rest pose was captured."),
        f("stabilizeRestX", "number", "Rest pose x."),
        f("stabilizeRestY", "number", "Rest pose y."),
        f("stabilizeRestW", "number", "Rest pose width."),
        f("stabilizeRestH", "number", "Rest pose height."),
        f("stabilizeRestRot", "number", "Rest pose rotation."),
        f("fadeInUs", "number", "Fade-in length, in microseconds."),
        f("fadeOutUs", "number", "Fade-out length, in microseconds."),
        f("fadeInCurve", "string", "Fade-in curve."),
        f("fadeOutCurve", "string", "Fade-out curve."),
        f("fadeInShape", "any", "Fade-in custom shape."),
        f("fadeOutShape", "any", "Fade-out custom shape."),
        f("audioFadeInUs", "number", "Audio fade-in length, in microseconds."),
        f("audioFadeOutUs", "number", "Audio fade-out length, in microseconds."),
        f("animIn", "object", "In animation: {kindId, durationUs, ...}."),
        f("animOut", "object", "Out animation."),
        f("volume", "keyframes", "Volume keyframes; the value is a gain (1 = unchanged)."),
        f("pan", "number", "Stereo pan, -1 to 1."),
        f("opacity", "keyframes", "Opacity keyframes, 0 to 1."),
        f("positionX", "keyframes", "Centre x in project pixels (keyframe times are clip-local, microseconds)."),
        f("positionY", "keyframes", "Centre y in project pixels."),
        f("scaleX", "keyframes", "Width in project pixels."),
        f("scaleY", "keyframes", "Height in project pixels."),
        f("rotation", "keyframes", "Rotation in degrees."),
        f("rotationX", "keyframes", "3D rotation around x, degrees."),
        f("rotationY", "keyframes", "3D rotation around y, degrees."),
        f("z", "keyframes", "3D depth."),
        f("perspective", "keyframes", "3D perspective."),
        f("anchorX", "keyframes", "Anchor point x."),
        f("anchorY", "keyframes", "Anchor point y."),
        f("anchorZ", "keyframes", "Anchor point z."),
        f("rotationCorrection", "number", "Rotation correction in degrees."),
        f("frameW", "number", "Frame width in pixels when not the media size."),
        f("frameH", "number", "Frame height in pixels when not the media size."),
        f("effects", "effects", "Video effects, applied in order."),
        f("audioEffects", "effects", "Audio effects, applied in order."),
        f("audioEffectsRing", "boolean", "Let reverb and echo tails ring on past the clip's end; true when absent."),
        f("audioEffectsBypassed", "boolean", "Play the clip without its own audio effects."),
        f("spatial", "object",
          "3D sound: {enabled, x, y, z, width, roomSend, orbit}. While enabled it replaces the clip's and the track's pan. "
          "x (right), y (up) and z (ahead) are metres from the listener, -100 to 100, default 0, 0, 1; width is the angle "
          "between the left and right channel, 0 to 180 degrees, default 30; roomSend, 0 to 2, default 1, scales the "
          "project's room. Those five are keyframes. orbit {enabled, secondsPerTurn (default 8), clockwise, phaseDegrees} "
          "turns the position around the listener."),
        f("hiddenInLane", "boolean", "Hide this adjustment's chip in its lane."),
        f("enabled", "boolean", "false disables the clip without removing it."),
        f("layer3d", "boolean", "Place the clip in 3D space."),
        f("depthOcclude", "boolean", "Occlude by depth in 3D."),
        f("ignoreCamera", "boolean", "The scene camera does not move this clip."),
        e("sceneLighting", {QStringLiteral("off"), QStringLiteral("add"), QStringLiteral("replace")},
          "What the scene's light clips do to this clip's 3D content: off (default), add to its own lights, or replace them."),
        f("castShadow", "boolean", "Throws shadows onto other clips lit by scene lights. Default true."),
        e("sceneToneMap", {QStringLiteral("none"), QStringLiteral("aces"), QStringLiteral("agx")},
          "Models, 3D text and splats under scene lights: the tone map of the lit result. Missing means none."),
        f("sceneExposure", "number", "Models, 3D text and splats under scene lights: light multiplier 0-8, default 1."),
        f("motionBlur", "object",
          "Transform motion blur: enabled, shutterAngle 0-360, quality auto|low|high."),
        f("aimAtTarget", "boolean", "Aim a camera or light clip at its target (anchorX/Y/Z)."),
        f("light", "object",
          "Light clips: {type: spot|directional|point, color, intensity, range (px, 0 = no falloff), "
          "cone (degrees), castsShadow, shadowArea (px, 0 = automatic)}; intensity, range and cone are keyframes. "
          "The light sits at positionX/positionY/z and aims at anchorX/anchorY/anchorZ. "
          "Environment clips, on the same tracks: {rig: even|studio|threePoint|sunset|file, intensity, rotation (degrees about "
          "the vertical axis)}; intensity and rotation are keyframes, and with rig file the clip's path is a .hdr panorama."),
        f("lens", "object",
          "Camera clips: {depthOfField, focusDistance (px from the eye along its view; default the zoom), fStop (0.5-64, "
          "default 2.8), fog, fogColor, fogStart (px from the eye; default the zoom), fogDensity (per frame height of "
          "distance past the start, 0-10, default 1)}; focusDistance, fStop, fogStart and fogDensity are keyframes. "
          "Missing means depth of field and fog off."),
        f("vector", "object", "Inline vector document of a vector clip."),
        f("model3d", "object", "3D model settings of a model3d clip."),
        f("pdf", "object", "PDF settings of a pdf clip."),
        f("procedural", "object", "Package id and parameters of a procedural or generator clip."),
        f("sequenceId", "string", "Id of the sequence a composite clip plays."),
        f("sourceFrame", "any", "Crop of the source as [x, y, w, h] fractions."),
        f("sourceFrameAngle", "number", "Rotation of the source crop."),
        f("motionTrackers", "array", "Motion trackers on this clip.", "object"),
        f("generatedBy", "string", "Script that produced this clip (scripts/x.lua). Such clips are locked in the editor and replaced when the script runs again; remove the key to take the clip over."),
    };
}

QList<KindDesc> build()
{
    QList<KindDesc> kinds;

    kinds.append({QStringLiteral("project"), QStringLiteral("Drift project"),
                  QStringLiteral("project.json: canvas, frame rate and project info."),
                  {
                      f("projectName", "string", "Project title."),
                      f("id", "string", "Stable project id; names the project's cache folders."),
                      f("author", "string", "Author."),
                      f("description", "string", "Description."),
                      f("createdAt", "string", "ISO 8601 creation time."),
                      f("modifiedAt", "string", "ISO 8601 time of the last save."),
                      f("fps", "integer", "Frames per second of the timeline."),
                      f("width", "integer", "Canvas width in pixels."),
                      f("height", "integer", "Canvas height in pixels."),
                      f("sampleRate", "integer", "Audio sample rate in Hz."),
                      f("spatialAudio", "object", "How clips with 3D sound are played: {ears: standard|ears1..ears5|custom-<hash>, output: headphones|speakers, room: none|smallRoom|livingRoom|studio|hall|cathedral|outdoors}. Missing means headphones, the standard ears and livingRoom."),
                      f("background", "object", "Canvas fill: {kind: color|blur|transparent, color, blurStrength, optional blurScalePercent (100–400, default 100)}."),
                      f("teleprompterScript", "string", "Teleprompter text."),
                      f("openSequenceTabs", "array", "Composite tabs open in the editor.", "string"),
                      f("workAreaInUs", "number", "Work area start, in microseconds."),
                      f("workAreaOutUs", "number", "Work area end, in microseconds."),
                  },
                  false});

    kinds.append({QStringLiteral("bin"), QStringLiteral("Media bin"),
                  QStringLiteral("bin.json: bin folders and the order of the asset list."),
                  {
                      f("assetOrder", "array", "Asset ids in bin order. Assets not listed follow in file-name order.", "string"),
                      f("folders", "array", "Bin folders: {id, name, parentId}.", "object"),
                  }});

    kinds.append({QStringLiteral("markers"), QStringLiteral("Markers"),
                  QStringLiteral("markers.json: timeline flags."),
                  {f("markers", "array", "Flags: {timeUs, label, color?}.", "object")}});

    kinds.append({QStringLiteral("guides"), QStringLiteral("Guides"),
                  QStringLiteral("guides.json: guide sets shown over the preview."),
                  {
                      f("enabled", "boolean", "Guides are visible."),
                      f("active", "array", "Ids of the active guide sets.", "string"),
                      f("sets", "array", "Custom guide sets.", "object"),
                  }});

    kinds.append({QStringLiteral("rhythm"), QStringLiteral("Rhythm"),
                  QStringLiteral("rhythm.json: beat maps of the clips that were analysed. Written by the editor."),
                  {
                      f("beatSourceClipId", "string", "Clip whose beats the timeline shows."),
                      f("maps", "array", "Beat maps, one per clip.", "object"),
                  }});

    kinds.append({QStringLiteral("asset"), QStringLiteral("Media asset"),
                  QStringLiteral("assets/<id>-<slug>.json: one media file in the bin."),
                  {
                      req(f("id", "string", "Unique asset id; clips refer to it with assetId.")),
                      e("kind", mediaKinds(), "Media kind."),
                      f("name", "string", "Display name."),
                      f("path", "string", "Media file. Relative to the project folder when inside it."),
                      f("durationUs", "number", "Duration in microseconds."),
                      f("duration", "string", "Duration label."),
                      f("width", "integer", "Width in pixels."),
                      f("height", "integer", "Height in pixels."),
                      f("fps", "number", "Frame rate."),
                      f("rotationDegrees", "number", "Rotation stored in the file."),
                      f("rotationOverride", "number", "Rotation the user set."),
                      f("trimInUs", "number", "Source trim start, in microseconds."),
                      f("trimOutUs", "number", "Source trim end, in microseconds."),
                      f("sampleRate", "integer", "Audio sample rate."),
                      f("channels", "integer", "Audio channels."),
                      f("codecName", "string", "Video codec."),
                      f("thumbnailPath", "string", "Cached thumbnail."),
                      f("filmstripPath", "string", "Cached filmstrip."),
                      f("hasAudio", "boolean", "The file has an audio stream."),
                      f("variableFrameRate", "boolean", "The file is variable frame rate."),
                      f("editFriendly", "boolean", "Transcoded to an edit-friendly codec."),
                      f("sourceUri", "string", "Android document URI the media came from."),
                      f("folderId", "string", "Bin folder id."),
                      f("sequenceId", "string", "Sequence of a composite asset."),
                      f("generator", "string", "Generator id of a generated asset."),
                      f("sourceSize", "number", "Size in bytes when probed."),
                      f("sourceModifiedMs", "number", "Modified time when probed."),
                      f("sourceFrame", "any", "Crop of the source as [x, y, w, h] fractions."),
                      f("rating", "integer", "Star rating."),
                      f("maskRole", "string", "Role of a mask asset."),
                      f("ranges", "array", "Marked source ranges.", "object"),
                      f("markers", "array", "Source markers.", "object"),
                      f("generatedBy", "string", "Script that produced this asset. See clips."),
                  }});

    kinds.append({QStringLiteral("transcript"), QStringLiteral("Transcript"),
                  QStringLiteral("transcripts/<assetId>.json: speech-to-text of one asset."),
                  {}, false});

    kinds.append({QStringLiteral("template"), QStringLiteral("Project template"),
                  QStringLiteral("template.json: makes the folder a template. Scripts read the params with param \"name\"; each row of the data file overrides the params of the same name for one render."),
                  {
                      f("name", "string", "Template name."),
                      f("description", "string", "What the template makes."),
                      f("params", "array", "Parameters: {name, type: text|media|color|number|choice, default, label?, options? (choice)}.", "object"),
                      f("data", "string", "Data file of rows (CSV or JSON array), relative to the folder, e.g. data/rows.csv."),
                      f("output", "string", "Output file pattern. {row} is the 1-based row number, {name} any parameter."),
                  }});

    kinds.append({QStringLiteral("clip"), QStringLiteral("Clip"),
                  QStringLiteral("One entry of a track's clips array. Any key can also be in its feature file beside track.json, but not in both."), clipFields()});

    kinds.append({QStringLiteral("track"), QStringLiteral("Track"),
                  QStringLiteral("timeline/tracks/NN-<type>-<name>/track.json: track settings and its clips, sorted by start. Track folders are read in NN order; the first is the bottom track."),
                  {
                      req(f("id", "string", "Unique track id.")),
                      e("type", trackTypes(), "Track type."),
                      f("name", "string", "Display name."),
                      f("number", "integer", "Number in the default track label."),
                      e("adjustmentScope", adjustmentScopes(), "What an adjustment track applies to."),
                      f("parentTrackId", "string", "Parent of a nested adjustment lane."),
                      f("spanEndTrackId", "string", "Last track a transform layer covers."),
                      f("muted", "boolean", "Track is muted."),
                      f("hidden", "boolean", "Track is hidden."),
                      f("locked", "boolean", "Track is locked against edits."),
                      f("solo", "boolean", "Track is soloed."),
                      f("volume", "number", "Track volume."),
                      f("pan", "number", "Track pan."),
                      e("clipDisplay", {QStringLiteral("video"), QStringLiteral("both"), QStringLiteral("waveform")},
                        "What a clip draws in the timeline: video, both or waveform."),
                      f("showChannelWaveforms", "boolean", "One waveform per channel."),
                      f("heightScale", "number", "Row height multiplier."),
                      f("lanesCollapsed", "boolean", "Nested lanes folded."),
                      f("excludeFromExport", "boolean", "Hidden and muted in exports."),
                      f("generatedBy", "string", "Script that created this track (scripts/x.lua). Its clips are replaced when the script runs again; remove the key to keep the track as it is."),
                      f("clips", "array", "Clips on this track, sorted by timelineStartUs.", "clip"),
                      f("transitions", "array", "Transitions between clips.", "object"),
                  }});

    kinds.append({QStringLiteral("sequence"), QStringLiteral("Sequence"),
                  QStringLiteral("sequences/<slug>/sequence.json: a nested timeline played by composite clips; its tracks are in the tracks/ folder beside it."),
                  {req(f("id", "string", "Sequence id; composite clips and assets refer to it with sequenceId."))}});

    for (const parts::ClipFeature &feature : parts::clipFeatures()) {
        KindDesc kind;
        kind.kind = feature.name;
        kind.title = QStringLiteral("Clip %1").arg(feature.name);
        kind.doc = QStringLiteral("%1.json beside track.json: these keys of the track's clips, by clip id. Same meaning as in the clip: %2.")
                       .arg(feature.name, feature.keys.join(QStringLiteral(", ")));
        kind.fields = {req(f("clips", "object", "Clip id to that clip's keys."))};
        kinds.append(kind);
    }
    return kinds;
}

template <class T>
QJsonObject glazeSchema()
{
    const auto written = glz::write_json_schema<T>();
    if (!written)
        return {};
    // Clang names the $defs of glaze's custom fields after their lambdas, including the header's
    // absolute path ("lambda at _home_me_drift_src_core_project_ProjectJson.h:321:24"). Keep only
    // the file name so the schemas written into a project don't depend on the build checkout.
    static const QRegularExpression lambdaPath(QStringLiteral("lambda at [^)]*?([A-Za-z0-9]+\\.h:\\d+:\\d+)"));
    QString text = QString::fromStdString(*written);
    text.replace(lambdaPath, QStringLiteral("lambda at \\1"));
    return QJsonDocument::fromJson(text.toUtf8()).object();
}

QJsonObject resolved(const QJsonObject &root, QJsonObject prop)
{
    if (prop.contains(QStringLiteral("$ref")))
        prop = root.value(QStringLiteral("$defs")).toObject().value(prop.value(QStringLiteral("$ref")).toString().mid(QStringLiteral("#/$defs/").size())).toObject();
    const QJsonArray anyOf = prop.value(QStringLiteral("anyOf")).toArray();
    if (!anyOf.isEmpty()) {
        for (const QJsonValue &item : anyOf) {
            const QJsonObject one = item.toObject();
            if (one.value(QStringLiteral("type")).toString() == QLatin1String("null"))
                continue;
            return resolved(root, one);
        }
    }
    return prop;
}

void overlayDocs(QJsonObject *schema, const KindDesc &kind)
{
    QJsonObject properties = schema->value(QStringLiteral("properties")).toObject();
    QJsonArray required = schema->value(QStringLiteral("required")).toArray();
    for (const FieldDesc &field : kind.fields) {
        if (!properties.contains(field.key)) {
            // Keys the struct does not have.
            QJsonObject prop;
            if (field.type == QLatin1String("array")) {
                prop.insert(QStringLiteral("type"), QStringLiteral("array"));
                if (!field.items.isEmpty() && field.items != QLatin1String("any"))
                    prop.insert(QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), field.items}});
            } else if (field.type == QLatin1String("string") || field.type == QLatin1String("number")
                       || field.type == QLatin1String("integer") || field.type == QLatin1String("boolean")
                       || field.type == QLatin1String("object")) {
                prop.insert(QStringLiteral("type"), field.type);
            }
            if (!field.enumValues.isEmpty())
                prop.insert(QStringLiteral("enum"), QJsonArray::fromStringList(field.enumValues));
            if (!field.doc.isEmpty())
                prop.insert(QStringLiteral("description"), field.doc);
            if (!prop.isEmpty())
                properties.insert(field.key, prop);
        }
        if (!properties.contains(field.key))
            continue;
        if (!field.doc.isEmpty()) {
            QJsonObject prop = properties.value(field.key).toObject();
            if (!prop.contains(QStringLiteral("description")))
                prop.insert(QStringLiteral("description"), field.doc);
            properties.insert(field.key, prop);
        }
        if (field.required && !required.contains(field.key))
            required.append(field.key);
    }
    properties.insert(QStringLiteral("$schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}});
    schema->insert(QStringLiteral("properties"), properties);
    if (!required.isEmpty())
        schema->insert(QStringLiteral("required"), required);
    if (kind.closed && !kind.fields.isEmpty())
        schema->insert(QStringLiteral("additionalProperties"), false);
}

void finish(QJsonObject *schema, const KindDesc &kind)
{
    schema->insert(QStringLiteral("$schema"), QStringLiteral("https://json-schema.org/draft/2020-12/schema"));
    schema->insert(QStringLiteral("$id"), QStringLiteral("drift:%1").arg(kind.kind));
    schema->insert(QStringLiteral("title"), kind.title);
    if (!kind.doc.isEmpty())
        schema->insert(QStringLiteral("description"), kind.doc);
}

// Glaze inlines a type that is used once, so a clip is the items schema of `clips` rather than a
// named $def. The folder schema, the lint and the tests look it up as `$defs/clip`.
QJsonObject clipObject(const QJsonObject &track)
{
    QJsonObject defs = track.value(QStringLiteral("$defs")).toObject();
    for (auto it = defs.constBegin(); it != defs.constEnd(); ++it) {
        const QJsonObject props = it->toObject().value(QStringLiteral("properties")).toObject();
        if (props.contains(QStringLiteral("timelineStartUs")))
            return it->toObject();
    }
    const QJsonObject clips = resolved(track, track.value(QStringLiteral("properties")).toObject().value(QStringLiteral("clips")).toObject());
    return resolved(track, clips.value(QStringLiteral("items")).toObject());
}

QJsonArray constantsOf(const QJsonObject &property)
{
    QJsonArray out;
    for (const QJsonValue &item : property.value(QStringLiteral("oneOf")).toArray()) {
        const QJsonValue constant = item.toObject().value(QStringLiteral("const"));
        if (constant.isString())
            out.append(constant);
    }
    return out;
}

void materialiseEnums(const QJsonObject &root, QJsonObject *object)
{
    QJsonObject properties = object->value(QStringLiteral("properties")).toObject();
    for (auto it = properties.begin(); it != properties.end(); ++it) {
        QJsonObject prop = it->toObject();
        const QJsonObject full = resolved(root, prop);
        const QJsonArray values = constantsOf(full);
        if (!values.isEmpty()) {
            prop.insert(QStringLiteral("enum"), values);
            prop.insert(QStringLiteral("type"), QStringLiteral("string"));
        } else {
            if (full.contains(QStringLiteral("enum")))
                prop.insert(QStringLiteral("enum"), full.value(QStringLiteral("enum")));
            if (full.contains(QStringLiteral("type")))
                prop.insert(QStringLiteral("type"), full.value(QStringLiteral("type")));
        }
        it.value() = prop;
    }
    object->insert(QStringLiteral("properties"), properties);
}

void aliasClip(QJsonObject *schema)
{
    QJsonObject clip = clipObject(*schema);
    if (clip.isEmpty())
        return;
    // Only in memory and in the undo history: a placeholder's own JSON is the clip on disk.
    QJsonObject properties = clip.value(QStringLiteral("properties")).toObject();
    properties.remove(QStringLiteral("unsupported"));
    clip.insert(QStringLiteral("properties"), properties);
    materialiseEnums(*schema, &clip);
    QJsonObject defs = schema->value(QStringLiteral("$defs")).toObject();
    defs.insert(QStringLiteral("clip"), clip);
    schema->insert(QStringLiteral("$defs"), defs);
}

QJsonObject clipSchema()
{
    QJsonObject track = glazeSchema<drift::Track>();
    aliasClip(&track);
    QJsonObject clip = track.value(QStringLiteral("$defs")).toObject().value(QStringLiteral("clip")).toObject();
    if (!clip.contains(QStringLiteral("type")))
        clip.insert(QStringLiteral("type"), QStringLiteral("object"));
    clip.insert(QStringLiteral("$defs"), track.value(QStringLiteral("$defs")));
    return clip;
}

} // namespace

const FieldDesc *KindDesc::field(const QString &key) const
{
    for (const FieldDesc &candidate : fields) {
        if (candidate.key == key)
            return &candidate;
    }
    return nullptr;
}

const QList<KindDesc> &kindDescriptions()
{
    static const QList<KindDesc> kinds = build();
    return kinds;
}

const KindDesc *kindDescription(const QString &kind)
{
    for (const KindDesc &candidate : kindDescriptions()) {
        if (candidate.kind == kind)
            return &candidate;
    }
    return nullptr;
}

QString kindForPath(const QString &relPath)
{
    if (relPath == QLatin1String("template.json"))
        return QStringLiteral("template");
    // Not every part is in a folder: the session is only saved in a .drift.
    const QString type = parts::partTypeForPath(relPath);
    return kindDescription(type) ? type : QString();
}

QString schemaPath(const QString &kind)
{
    return QStringLiteral(".drift/schema/%1.schema.json").arg(kind);
}

QString schemaRefFor(const QString &relPath)
{
    const QString kind = kindForPath(relPath);
    if (kind.isEmpty())
        return {};
    const qsizetype depth = relPath.count(QLatin1Char('/'));
    QString prefix;
    for (int i = 0; i < depth; ++i)
        prefix += QStringLiteral("../");
    return prefix + schemaPath(kind);
}

QJsonObject schemaFor(const QString &kind)
{
    static QHash<QString, QJsonObject> cache;
    if (const auto it = cache.constFind(kind); it != cache.cend())
        return *it;
    const KindDesc *desc = kindDescription(kind);
    if (!desc)
        return {};

    QJsonObject schema;
    if (kind == QLatin1String("project")) {
        schema = glazeSchema<drift::ProjectDoc>();
        QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
        for (const char *key : {"assets", "binFolders", "tracks", "bookmarks", "sequences", "guides", "rhythm", "beatSourceClipId"})
            properties.remove(QLatin1String(key));
        schema.insert(QStringLiteral("properties"), properties);
    } else if (kind == QLatin1String("asset")) {
        schema = glazeSchema<drift::MediaAsset>();
    } else if (kind == QLatin1String("track")) {
        schema = glazeSchema<drift::Track>();
        aliasClip(&schema);
        // The docs of the clip keys go where an editor looks for them.
        QJsonObject defs = schema.value(QStringLiteral("$defs")).toObject();
        QJsonObject clip = defs.value(QStringLiteral("clip")).toObject();
        overlayDocs(&clip, *kindDescription(QStringLiteral("clip")));
        defs.insert(QStringLiteral("clip"), clip);
        schema.insert(QStringLiteral("$defs"), defs);
        QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
        QJsonObject clips = properties.value(QStringLiteral("clips")).toObject();
        clips.insert(QStringLiteral("items"), QJsonObject{{QStringLiteral("$ref"), QStringLiteral("#/$defs/clip")}});
        properties.insert(QStringLiteral("clips"), clips);
        schema.insert(QStringLiteral("properties"), properties);
    } else if (kind == QLatin1String("clip")) {
        schema = clipSchema();
    } else if (kind == QLatin1String("bin")) {
        schema = glazeSchema<BinFile>();
    } else if (kind == QLatin1String("markers")) {
        schema = glazeSchema<MarkersFile>();
    } else if (kind == QLatin1String("rhythm")) {
        schema = glazeSchema<RhythmFile>();
    } else if (kind == QLatin1String("guides")) {
        schema = glazeSchema<drift::json::wire::GuidesDoc>();
    } else if (kind == QLatin1String("template")) {
        schema = glazeSchema<TemplateFile>();
    } else if (kind == QLatin1String("sequence")) {
        schema = glazeSchema<SequenceFile>();
    } else if (kind == QLatin1String("transcript")) {
        schema = QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}};
    } else if (const parts::ClipFeature *feature = parts::findClipFeature(kind)) {
        QJsonObject clip = clipSchema();
        overlayDocs(&clip, *kindDescription(QStringLiteral("clip")));
        const QJsonObject clipProps = clip.value(QStringLiteral("properties")).toObject();
        QJsonObject properties;
        for (const QString &key : feature->keys)
            properties.insert(key, clipProps.value(key));
        const QJsonObject entry{{QStringLiteral("type"), QStringLiteral("object")},
                                {QStringLiteral("properties"), properties},
                                {QStringLiteral("additionalProperties"), false}};
        schema = QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"),
             QJsonObject{{QStringLiteral("clips"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                               {QStringLiteral("additionalProperties"), entry}}}}},
            {QStringLiteral("$defs"), clip.value(QStringLiteral("$defs"))}};
    }

    if (kind != QLatin1String("transcript"))
        overlayDocs(&schema, *desc);
    if (parts::findPartType(parts::partTable(), kind) && kind != QLatin1String("transcript")) {
        QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
        properties.insert(QStringLiteral("$type"), QJsonObject{{QStringLiteral("const"), kind}});
        for (const char *key : {"$version", "$minReader"})
            properties.insert(QLatin1String(key), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}});
        schema.insert(QStringLiteral("properties"), properties);
    }
    finish(&schema, *desc);
    cache.insert(kind, schema);
    return schema;
}

QJsonObject schemaProperty(const QString &kind, const QString &key)
{
    const QJsonObject root = schemaFor(kind);
    return resolved(root, root.value(QStringLiteral("properties")).toObject().value(key).toObject());
}

FileMap schemaFiles()
{
    FileMap files;
    for (const KindDesc &kind : kindDescriptions())
        files.insert(schemaPath(kind.kind), canonicalJson(schemaFor(kind.kind)));
    return files;
}

} // namespace drift::projdir
