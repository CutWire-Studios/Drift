#include "engine/packages/procedurals/ProceduralSceneFile.h"

#include "engine/packages/procedurals/ProceduralPackageLoader.h"
#include "engine/packages/procedurals/ProceduralTrust.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <limits>
#include <memory>
#include <vector>

namespace {

constexpr QLatin1StringView kManifest("procedural.json");
constexpr QLatin1StringView kLua("main.lua");

std::optional<QByteArray> readFile(const QString &path, qint64 cap)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > cap)
        return std::nullopt;
    return file.readAll();
}

// Empty when the document names none.
QString namedHash(const QByteArray &scene)
{
    return QJsonDocument::fromJson(scene).object().value(QStringLiteral("lua")).toObject()
        .value(QStringLiteral("sha256")).toString();
}

QByteArray withoutHash(const QByteArray &scene)
{
    QJsonObject root = QJsonDocument::fromJson(scene).object();
    QJsonObject lua = root.value(QStringLiteral("lua")).toObject();
    lua.insert(QStringLiteral("sha256"), QString());
    root.insert(QStringLiteral("lua"), lua);
    return QJsonDocument(root).toJson();
}

struct Step
{
    QString path;
    QByteArray bytes;
    std::unique_ptr<QSaveFile> file;
    bool existed = true; // when it is undone: what was there before
};

bool prepare(Step &step)
{
    step.file = std::make_unique<QSaveFile>(step.path);
    return step.file->open(QIODevice::WriteOnly) && step.file->write(step.bytes) == step.bytes.size()
        && step.file->flush();
}

QString contentHash(const QString &packageDir)
{
    return ProceduralPackageLoader::loadPackage(packageDir, nullptr, {}, /*hashContent=*/true).contentHash;
}

} // namespace

QString ProceduralSceneFile::fileName()
{
    return QStringLiteral("scene.json");
}

QString ProceduralSceneFile::luaHash(const QByteArray &lua)
{
    QByteArray text = lua;
    text.replace("\r\n", "\n");
    return QString::fromLatin1(QCryptographicHash::hash(text, QCryptographicHash::Sha256).toHex());
}

QString ProceduralSceneFile::stateName(State state)
{
    switch (state) {
    case State::Graph: return QStringLiteral("graph");
    case State::ChangedOutside: return QStringLiteral("changed_outside");
    case State::Script: break;
    }
    return QStringLiteral("script");
}

ProceduralSceneFile::State ProceduralSceneFile::state(const QString &packageDir)
{
    const QDir dir(packageDir);
    if (!QFileInfo::exists(dir.filePath(fileName())))
        return State::Script;
    const auto scene = readFile(dir.filePath(fileName()), kMaxBytes);
    const auto lua = readFile(dir.filePath(kLua), ProceduralPackageLoader::kMaxLuaBytes);
    return scene && lua && namedHash(*scene) == luaHash(*lua) ? State::Graph : State::ChangedOutside;
}

Expected<> ProceduralSceneFile::write(const QString &packageDir, const QByteArray &scene,
                                      const std::optional<QByteArray> &manifest, const std::optional<QByteArray> &lua,
                                      bool restore)
{
    const auto fail = [](const QString &message) { return std::unexpected(message); };
    const QDir dir(packageDir);
    if (scene.size() > kMaxBytes || (manifest && manifest->size() > ProceduralPackageLoader::kMaxManifestBytes)
        || (lua && lua->size() > ProceduralPackageLoader::kMaxLuaBytes))
        return fail(QCoreApplication::translate("ProceduralSceneFile", "The 3D scene is too large to save"));
    if (!restore && state(packageDir) == State::ChangedOutside)
        return fail(QCoreApplication::translate("ProceduralSceneFile", "The script of this 3D scene was changed outside the graph"));

    const auto oldLua = readFile(dir.filePath(kLua), ProceduralPackageLoader::kMaxLuaBytes);
    const auto newLua = lua ? lua : oldLua;
    if (!newLua || namedHash(scene) != luaHash(*newLua))
        return fail(QCoreApplication::translate("ProceduralSceneFile", "The scene graph does not match its script"));

    // While the script stays the same its hash cannot show that the manifest is still the old one, so
    // the graph goes without a hash until the manifest is there.
    const bool hashIsBlind = manifest && oldLua && luaHash(*oldLua) == luaHash(*newLua);
    std::vector<Step> steps;
    steps.push_back({dir.filePath(fileName()), hashIsBlind ? withoutHash(scene) : scene, {}});
    if (manifest)
        steps.push_back({dir.filePath(kManifest), *manifest, {}});
    if (lua)
        steps.push_back({dir.filePath(kLua), *lua, {}});
    if (hashIsBlind)
        steps.push_back({dir.filePath(fileName()), scene, {}});

    // A full disk shows here, before anything is replaced.
    for (Step &step : steps) {
        if (!prepare(step))
            return fail(QCoreApplication::translate("ProceduralSceneFile", "Couldn’t write %1: %2")
                            .arg(QDir::toNativeSeparators(step.path), step.file->errorString()));
    }
    const bool trusted = ProceduralTrust::isTrusted(contentHash(packageDir));
    std::vector<Step> undo;
    for (Step &step : steps) {
        const bool existed = QFileInfo::exists(step.path);
        const QByteArray old = readFile(step.path, std::numeric_limits<qint64>::max()).value_or(QByteArray());
        if (step.file->commit()) {
            undo.push_back({step.path, old, {}, existed});
            continue;
        }
        const QString why = step.file->errorString();
        for (auto it = undo.rbegin(); it != undo.rend(); ++it) {
            if (!it->existed)
                QFile::remove(it->path);
            else if (prepare(*it))
                it->file->commit();
        }
        return fail(QCoreApplication::translate("ProceduralSceneFile", "Couldn’t write %1: %2")
                        .arg(QDir::toNativeSeparators(step.path), why));
    }
    if (trusted)
        ProceduralTrust::trust({contentHash(packageDir)});
    return {};
}
