#include "app/scenegraph/SceneCompiler.h"
#include "app/scenegraph/SceneDoc.h"
#include "core/project/Project.h"
#include "engine/compositor/FrameCompositor.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

// Brings the 3D scene templates in line with their graphs: main.lua, the manifest's parameters and the
// hash in scene.json, then thumbnail.webp. With --check it also draws them at the sizes people edit in.
namespace {

constexpr int kThumbnail = 320;
constexpr drift::TimeUs kTime = 2000000;

QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString generate(const QString &dir)
{
    using namespace drift::scenegraph;
    const QDir folder(dir);
    ParseResult parsed = parseScene(readAll(folder.filePath(ProceduralSceneFile::fileName())));
    if (!parsed.ok())
        return parsed.message;
    AssetNames assets;
    assets.models = folder.entryList({QStringLiteral("*.glb")}, QDir::Files);
    assets.images = folder.entryList({QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.webp")}, QDir::Files);
    const CompileResult compiled = compile(parsed.doc, assets);
    for (const QList<NodeError> &found : {compiled.errors, compiled.warnings}) {
        if (!found.isEmpty())
            return found.first().node + QStringLiteral(": ") + found.first().message;
    }
    parsed.doc.luaSha256 = luaHash(compiled.lua);
    QJsonObject manifest = QJsonDocument::fromJson(readAll(folder.filePath(QStringLiteral("procedural.json")))).object();
    manifest.insert(QStringLiteral("parameters"), compiled.parameters);
    if (compiled.texts.isEmpty())
        manifest.remove(QStringLiteral("texts"));
    else
        manifest.insert(QStringLiteral("texts"), compiled.texts);
    const auto written = ProceduralSceneFile::write(dir, writeScene(parsed.doc), QJsonDocument(manifest).toJson(), compiled.lua, true);
    return written ? QString() : written.error();
}

QImage render(const drift::ProceduralPackage &package, QSize size)
{
    drift::Clip clip;
    clip.id = QStringLiteral("scene");
    clip.type = drift::ClipType::Procedural;
    clip.sceneLighting = drift::SceneLighting::Add;
    clip.timelineDuration = 2 * kTime;
    clip.procedural.packageId = package.id;
    for (const drift::EffectParamSpec &spec : package.parameters)
        spec.insertDefault(clip.procedural.parameters);
    drift::Track track;
    track.id = QStringLiteral("scenes");
    track.type = drift::TrackType::Shape;
    track.clips.append(clip);
    drift::Project project;
    project.setResolution(size.width(), size.height());
    project.setBackground({.kind = drift::BackgroundKind::Transparent});
    project.tracks() = {track};
    FrameCompositor compositor;
    compositor.setProject(&project);
    return compositor.compositeAt(kTime);
}

} // namespace

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QTextStream err(stderr);
    QTextStream out(stdout);

    QString root;
    QString only;
    QString checkDir;
    const QStringList args = app.arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString &a = args.at(i);
        if (a == QLatin1String("--templates") && i + 1 < args.size())
            root = args.at(++i);
        else if (a == QLatin1String("--only") && i + 1 < args.size())
            only = args.at(++i);
        else if (a == QLatin1String("--check") && i + 1 < args.size())
            checkDir = args.at(++i);
        else
            root.clear();
    }
    if (root.isEmpty()) {
        err << "usage: scenethumbs --templates scene-templates [--only folder] [--check DIR]\n"
               "  --check DIR also writes each template at 1920x1080, 1080x1920 and 3840x2160 to DIR\n";
        return 1;
    }

    const QDir templates(QDir(root).absolutePath());
    QStringList folders = templates.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    if (!only.isEmpty())
        folders = QStringList{only};
    int failed = 0;
    for (const QString &folder : std::as_const(folders)) {
        if (!QFile::exists(templates.filePath(folder + QLatin1Char('/') + ProceduralSceneFile::fileName())))
            continue; // a script
        const QString error = generate(templates.filePath(folder));
        if (!error.isEmpty()) {
            err << "FAIL " << folder << ": " << error << "\n";
            ++failed;
        }
    }
    if (failed)
        return 2;

    reloadProceduralCatalog({templates.absolutePath()});
    for (const drift::ProceduralPackage &package : libraryProcedurals()) {
        const QString folder = QDir(package.packageDir).dirName();
        if (!folders.contains(folder))
            continue;
        // Square, so that it also shows whether the scene fits a picture that is not 16:9.
        const QImage square = render(package, QSize(1080, 1080));
        const QString path = templates.filePath(folder + QStringLiteral("/thumbnail.webp"));
        if (square.isNull()
            || !square.scaled(kThumbnail, kThumbnail, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).save(path, "WEBP", 90)) {
            err << "FAIL " << path << "\n";
            ++failed;
            continue;
        }
        out << "wrote " << path << "\n";
        if (checkDir.isEmpty())
            continue;
        for (const QSize size : {QSize(1920, 1080), QSize(1080, 1920), QSize(3840, 2160)}) {
            const QString shot = QDir(checkDir).filePath(QStringLiteral("%1-%2x%3.png").arg(folder).arg(size.width()).arg(size.height()));
            if (!render(package, size).save(shot)) {
                err << "FAIL " << shot << "\n";
                ++failed;
            }
        }
    }
    return failed ? 2 : 0;
}
