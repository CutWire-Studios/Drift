// Not shipped or a test: writes what `verify.py contracts` validates with an independent JSON Schema
// validator. <out>/sample.driftproj is a small project folder from the real writer (splitProject +
// writeProjectFolder) with the generated schemas in its .drift/schema/, so every file's relative
// `$schema` resolves; <out>/mcp-tools.json is every MCP tool descriptor as tools/list serves it.

#include "app/mcp/tools/McpCatalog.h"
#include "core/project/Project.h"
#include "core/project/folder/ProjectFolder.h"
#include "core/project/folder/ProjectSchema.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTextStream>

using namespace drift;
using namespace drift::projdir;

namespace {

KeyframeTrack<double> ramp(int n)
{
    KeyframeTrack<double> track;
    for (int i = 0; i < n; ++i)
        track.setKeyframe(secondsToUs(i * 0.03), i * 0.025);
    return track;
}

Project sample(const QString &root)
{
    Project project;
    project.setName(QStringLiteral("Contracts Sample"));
    project.setId(QStringLiteral("00000000-0000-4000-8000-000000000001"));
    project.tracks().clear();

    MediaAsset video;
    video.name = QStringLiteral("Intro");
    video.path = root + QStringLiteral("/media/intro.mp4");
    video.kind = MediaKind::Video;
    video.durationUs = secondsToUs(10);
    const QString videoId = project.addAsset(video);
    MediaAsset music;
    music.name = QStringLiteral("Music");
    music.path = QStringLiteral("/elsewhere/music.wav");
    music.kind = MediaKind::Audio;
    music.durationUs = secondsToUs(30);
    const QString musicId = project.addAsset(music);

    Track v;
    v.id = QStringLiteral("t-video");
    v.name = QStringLiteral("Video");
    v.type = TrackType::Video;
    for (int i = 0; i < 2; ++i) {
        Clip clip;
        clip.id = QStringLiteral("v%1").arg(i);
        clip.assetId = videoId;
        clip.path = video.path;
        clip.timelineStart = secondsToUs(i * 2);
        clip.timelineDuration = secondsToUs(2);
        clip.srcIn = secondsToUs(i);
        clip.srcOut = clip.srcIn + secondsToUs(2);
        if (i == 1) {
            clip.opacity = ramp(40);
            Effect effect;
            effect.catalogId = QStringLiteral("adjust.contrast");
            effect.paramKeyframes.insert(QStringLiteral("contrast"), ramp(60));
            clip.effects.append(effect);
        }
        v.clips.append(clip);
    }
    Transition fade;
    fade.id = QStringLiteral("x0");
    fade.fromClipId = QStringLiteral("v0");
    fade.toClipId = QStringLiteral("v1");
    v.transitions.append(fade);

    Track t;
    t.id = QStringLiteral("t-text");
    t.name = QStringLiteral("Titles");
    t.type = TrackType::Text;
    Clip title;
    title.id = QStringLiteral("title");
    title.type = ClipType::Text;
    title.textContent = QStringLiteral("Hello");
    title.timelineDuration = secondsToUs(3);
    t.clips.append(title);

    Track a;
    a.id = QStringLiteral("t-audio");
    a.name = QStringLiteral("Music");
    a.type = TrackType::Audio;
    Clip song;
    song.id = QStringLiteral("song");
    song.type = ClipType::Audio;
    song.assetId = musicId;
    song.path = music.path;
    song.timelineDuration = secondsToUs(4);
    song.srcOut = secondsToUs(4);
    a.clips.append(song);

    project.tracks() = {v, t, a};

    Clip shape;
    shape.id = QStringLiteral("inner");
    shape.type = ClipType::Shape;
    shape.timelineDuration = secondsToUs(2);
    Track s;
    s.type = TrackType::Shape;
    s.clips = {shape};
    project.addSequence(TrackList{s});

    Bookmark mark;
    mark.timeUs = secondsToUs(1);
    mark.label = QStringLiteral("cut");
    project.bookmarks().append(mark);
    return project;
}

bool writeJson(const QString &path, const QJsonDocument &doc)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(doc.toJson()) >= 0;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTextStream err(stderr);
    const QStringList args = app.arguments();
    if (args.size() != 2) {
        err << "usage: contractsexport <output-dir>\n";
        return 2;
    }
    const QDir out(args.at(1));
    const QString folder = out.filePath(QStringLiteral("sample") + QLatin1String(kFolderSuffix));
    if (QFileInfo::exists(folder) && !QDir(folder).removeRecursively()) {
        err << "cannot clear " << folder << "\n";
        return 1;
    }

    FileMap files = splitProject(sample(folder).toJson(true), folder);
    files.insert(schemaFiles());
    const WriteReport report = writeProjectFolder(folder, files);
    if (!report.error.isEmpty()) {
        err << folder << ": " << report.error << "\n";
        return 1;
    }

    // Every op is listed, including the headless-only ones (list_files, import_url).
    mcp::setHeadlessOps(true);
    QJsonArray tools = mcp::homepageTools();
    for (const QString &box : mcp::toolboxNames()) {
        for (const QJsonValue &tool : mcp::toolboxDirectTools(box))
            tools.append(tool);
    }
    if (!writeJson(out.filePath(QStringLiteral("mcp-tools.json")), QJsonDocument(tools))) {
        err << "cannot write " << out.filePath(QStringLiteral("mcp-tools.json")) << "\n";
        return 1;
    }
    return 0;
}
