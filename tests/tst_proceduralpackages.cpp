#include "app/scenegraph/SceneCompiler.h"
#include "app/scenegraph/SceneOps.h"
#include "engine/packages/assets/FontCatalog.h"
#include "engine/packages/procedurals/ProceduralAssets.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralIncludes.h"
#include "engine/packages/procedurals/ProceduralMaterialShaders.h"
#include "engine/packages/procedurals/ProceduralPackageLoader.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"
#include "engine/packages/procedurals/ProceduralTrust.h"
#include "engine/procedural/ProceduralEvaluator.h"
#include "engine/procedural/ProceduralMaterials.h"
#include "engine/render3d/models/ModelAsset.h"
#include "engine/render3d/procedural/ProceduralClipRenderer.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#ifdef Q_OS_LINUX
#include <sys/inotify.h>
#include <unistd.h>
#endif

namespace {

void writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

const char *kManifest = R"({
  "id": "test.waves", "displayName": "Waves", "category": "Test",
  "parameters": [ { "identifier": "amount", "type": "float", "min": 0, "max": 10, "default": 2 } ]
})";

void makePackage(const QString &dir, const QByteArray &manifest = kManifest)
{
    writeFile(dir + "/procedural.json", manifest);
    writeFile(dir + "/main.lua", "scene:add(geo.box(1,1,1), 'main')");
    writeFile(dir + "/main.vert", "#version 330 core\nvoid main(){}");
    writeFile(dir + "/main.frag", "#version 330 core\nvoid main(){}");
}

QByteArray pngBytes(int width, int height, Qt::GlobalColor color)
{
    QImage image(width, height, QImage::Format_RGBA8888);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

QByteArray le32(quint32 v)
{
    QByteArray b(4, '\0');
    for (int i = 0; i < 4; ++i)
        b[i] = char((v >> (8 * i)) & 0xff);
    return b;
}

template <typename T>
QByteArray raw(std::initializer_list<T> values)
{
    return QByteArray(reinterpret_cast<const char *>(values.begin()), qsizetype(values.size() * sizeof(T)));
}

// A binary glTF: `json` plus one buffer view per chunk, in order.
QByteArray glb(const QByteArray &body, const QList<QByteArray> &chunks)
{
    QByteArray bin;
    QJsonArray views;
    for (const QByteArray &chunk : chunks) {
        views.append(QJsonObject{{"buffer", 0}, {"byteOffset", bin.size()}, {"byteLength", chunk.size()}});
        bin += chunk;
        bin += QByteArray((4 - bin.size() % 4) % 4, '\0');
    }
    QJsonObject root = QJsonDocument::fromJson(body).object();
    root.insert("bufferViews", views);
    root.insert("buffers", QJsonArray{QJsonObject{{"byteLength", bin.size()}}});

    QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Compact);
    json += QByteArray((4 - json.size() % 4) % 4, ' ');
    return "glTF" + le32(2) + le32(quint32(12 + 8 + json.size() + 8 + bin.size())) + le32(quint32(json.size())) + "JSON"
           + json + le32(quint32(bin.size())) + QByteArray("BIN\0", 4) + bin;
}

// A unit quad facing glTF's +Z, as two one-triangle primitives' worth of data: mesh 0 (textured,
// with normals) sits on a plain node and on a mirrored one, mesh 1 (no normals, BLEND) on a third.
// `rigged` parents the last two to the first and moves the second by 2 along x within a second.
QByteArray quadGlb(bool rigged = false)
{
    QList<QByteArray> chunks{
        raw<float>({-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}),
        raw<float>({0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1}),
        raw<float>({0, 1, 1, 1, 1, 0, 0, 0}),
        raw<quint16>({0, 1, 2}),
        raw<quint16>({0, 2, 3}),
        pngBytes(2, 2, Qt::red),
        pngBytes(4, 4, Qt::blue),
    };
    QByteArray body = R"({
      "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0, 1, 2]}],
      "nodes": [{"mesh": 0}, {"mesh": 0, "scale": [-1, 1, 1]}, {"mesh": 1}],
      "meshes": [
        {"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3, "material": 0}]},
        {"primitives": [{"attributes": {"POSITION": 0}, "indices": 4, "material": 1}]}
      ],
      "accessors": [
        {"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3", "min": [-1, -1, 0], "max": [1, 1, 0]},
        {"bufferView": 1, "componentType": 5126, "count": 4, "type": "VEC3"},
        {"bufferView": 2, "componentType": 5126, "count": 4, "type": "VEC2"},
        {"bufferView": 3, "componentType": 5123, "count": 3, "type": "SCALAR"},
        {"bufferView": 4, "componentType": 5123, "count": 3, "type": "SCALAR"}
      ],
      "images": [{"bufferView": 5, "mimeType": "image/png"}, {"bufferView": 6, "mimeType": "image/png"}],
      "textures": [{"source": 0}, {"source": 1}],
      "materials": [
        {"pbrMetallicRoughness": {"baseColorFactor": [0.5, 0.25, 1, 0.75], "metallicFactor": 0.25,
                                  "roughnessFactor": 0.5, "baseColorTexture": {"index": 0},
                                  "metallicRoughnessTexture": {"index": 1}},
         "normalTexture": {"index": 1}, "occlusionTexture": {"index": 1}, "emissiveTexture": {"index": 0},
         "emissiveFactor": [1, 0.5, 0], "alphaMode": "MASK", "alphaCutoff": 0.25, "doubleSided": true},
        {"alphaMode": "BLEND"}
      ]
    })";
    if (rigged) {
        body.replace(R"([{"nodes": [0, 1, 2]}])", R"([{"nodes": [0]}])");
        body.replace(R"("nodes": [{"mesh": 0},)", R"("nodes": [{"mesh": 0, "children": [1, 2]},)");
        body.replace(R"("images": [)", R"("animations": [{"name": "Slide",
            "samplers": [{"input": 5, "output": 6}],
            "channels": [{"sampler": 0, "target": {"node": 1, "path": "translation"}}]}], "images": [)");
        body.replace(R"({"bufferView": 4, "componentType": 5123, "count": 3, "type": "SCALAR"})",
                     R"({"bufferView": 4, "componentType": 5123, "count": 3, "type": "SCALAR"},
            {"bufferView": 7, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [1]},
            {"bufferView": 8, "componentType": 5126, "count": 2, "type": "VEC3"})");
        chunks << raw<float>({0, 1}) << raw<float>({0, 0, 0, 2, 0, 0});
    }
    return glb(body, chunks);
}

// A strip 1 wide and 2 tall facing +Z, skinned to two joints: "Hip" at its foot holds the lower half, "Head"
// half way up the top edge. The armature is scaled by 0.01, as exporters that work in centimetres do.
// "Walk" (1 s) moves the hip one width along x, "Nod" (2 s) turns the head by 90 degrees about z, and the
// third, which has no name, turns the hip half round about y in 1 s. `morphs` adds a morph target that "Walk" drives.
QByteArray puppetGlb(bool morphs = false)
{
    QByteArray body = R"({
      "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}],
      "nodes": [{"name": "Armature", "scale": [0.01, 0.01, 0.01], "children": [1, 3]}, {"name": "Hip", "children": [2]},
                {"name": "Head", "translation": [0, 100, 0]}, {"name": "Body", "mesh": 0, "skin": 0}],
      "skins": [{"joints": [1, 2], "inverseBindMatrices": 6}],
      "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "JOINTS_0": 2, "WEIGHTS_0": 3},
                                  "indices": 4}]}],
      "accessors": [
        {"bufferView": 0, "componentType": 5126, "count": 6, "type": "VEC3", "min": [-0.5, 0, 0], "max": [0.5, 2, 0]},
        {"bufferView": 1, "componentType": 5126, "count": 6, "type": "VEC3"},
        {"bufferView": 2, "componentType": 5121, "count": 6, "type": "VEC4"},
        {"bufferView": 3, "componentType": 5126, "count": 6, "type": "VEC4"},
        {"bufferView": 4, "componentType": 5123, "count": 12, "type": "SCALAR"},
        {"bufferView": 5, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [1]},
        {"bufferView": 6, "componentType": 5126, "count": 2, "type": "MAT4"},
        {"bufferView": 7, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [2]},
        {"bufferView": 8, "componentType": 5126, "count": 2, "type": "VEC3"},
        {"bufferView": 9, "componentType": 5126, "count": 2, "type": "VEC4"},
        {"bufferView": 10, "componentType": 5126, "count": 2, "type": "VEC4"}
      ],
      "animations": [
        {"name": "Walk", "samplers": [{"input": 5, "output": 8}],
         "channels": [{"sampler": 0, "target": {"node": 1, "path": "translation"}}]},
        {"name": "Nod", "samplers": [{"input": 7, "output": 9}],
         "channels": [{"sampler": 0, "target": {"node": 2, "path": "rotation"}}]},
        {"samplers": [{"input": 5, "output": 10}],
         "channels": [{"sampler": 0, "target": {"node": 1, "path": "rotation"}}]}
      ]
    })";
    if (morphs) {
        body.replace(R"("indices": 4})", R"("indices": 4, "targets": [{"POSITION": 1}]})");
        body.replace(R"([{"input": 5, "output": 8}])", R"([{"input": 5, "output": 8}, {"input": 5, "output": 5}])");
        body.replace(R"("path": "translation"}}])",
                     R"("path": "translation"}}, {"sampler": 1, "target": {"node": 3, "path": "weights"}}])");
    }
    const float half = std::sqrt(0.5f);
    return glb(body, {
        raw<float>({-0.5f, 0, 0, 0.5f, 0, 0, -0.5f, 1, 0, 0.5f, 1, 0, -0.5f, 2, 0, 0.5f, 2, 0}),
        raw<float>({0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1}),
        raw<quint8>({0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0}),
        raw<float>({1, 0, 0, 0, 1, 0, 0, 0, 0.5f, 0.5f, 0, 0, 0.5f, 0.5f, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0}),
        raw<quint16>({0, 1, 3, 0, 3, 2, 2, 3, 5, 2, 5, 4}),
        raw<float>({0, 1}),
        raw<float>({100, 0, 0, 0, 0, 100, 0, 0, 0, 0, 100, 0, 0, 0, 0, 1,
                    100, 0, 0, 0, 0, 100, 0, 0, 0, 0, 100, 0, 0, -100, 0, 1}),
        raw<float>({0, 2}),
        raw<float>({0, 0, 0, 100, 0, 0}),
        raw<float>({0, 0, 0, 1, 0, 0, half, half}),
        raw<float>({0, 0, 0, 1, 0, 1, 0, 0}),
    });
}

// The package's scene as a clip evaluates it.
drift::ProceduralScene evaluated(const drift::ProceduralPackage &pkg)
{
    const auto eval = drift::procedural3d::makeEvalRequest(pkg, {}, 0, 30, {320, 180}, {}, 0, false);
    return drift::ProceduralEvaluator::evaluate(eval.source, eval.params, eval.time, eval.camera, eval.canvas,
                                                eval.budgets, eval.frame, eval.seed, eval.assets, eval.shaders);
}

// Compiles and links the pair as GlRuntime hands it to an ES 3.0 context (Android, the web) and to a
// desktop one. Returns what glslangValidator says about it, empty when it is content.
QString validated(const QString &validator, const QString &vert, const QString &frag)
{
    const auto es = [](const QString &source, bool fragment) {
        return QByteArray("#version 300 es\nprecision highp float;\nprecision highp int;\n")
               + (fragment ? "precision highp sampler2D;\n" : "") + source.mid(source.indexOf('\n') + 1).toUtf8();
    };
    QTemporaryDir dir;
    writeFile(dir.path() + "/es.vert", es(vert, false));
    writeFile(dir.path() + "/es.frag", es(frag, true));
    writeFile(dir.path() + "/desktop.vert", vert.toUtf8());
    writeFile(dir.path() + "/desktop.frag", frag.toUtf8());
    for (const char *kind : {"/es", "/desktop"}) {
        QProcess process;
        process.start(validator, {"-l", dir.path() + kind + ".vert", dir.path() + kind + ".frag"});
        if (!process.waitForFinished() || process.exitCode() != 0)
            return QString::fromLatin1(kind) + ": " + QString::fromUtf8(process.readAllStandardOutput());
    }
    return {};
}

drift::ProceduralPackage load(const QString &dir)
{
    return ProceduralPackageLoader::loadPackage(dir);
}

QByteArray fileBytes(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// What the graph library writes, as far as a package is concerned.
QByteArray sceneFor(const QByteArray &lua, const QByteArray &note = "a")
{
    return "{\n  \"format\": 1,\n  \"lua\": {\"sha256\": \"" + ProceduralSceneFile::luaHash(lua).toLatin1()
        + "\", \"generator\": 1},\n  \"nodes\": [{\"id\": \"" + note + "\"}]\n}\n";
}

// The same names, sizes and times in both folders.
void copyTimes(const QString &from, const QString &to)
{
    QFile file(to);
    QVERIFY(file.open(QIODevice::ReadWrite));
    QVERIFY(file.setFileTime(QFileInfo(from).lastModified(), QFileDevice::FileModificationTime));
}

// What the user allowing the package in `dir` does.
void trust(const QString &dir)
{
    ProceduralTrust::trust({ProceduralPackageLoader::loadPackage(dir, nullptr, {}, /*hashContent=*/true).contentHash});
}

QByteArray textManifest(const QByteArray &texts)
{
    return R"({"id": "test.title", "texts": )" + texts + "}";
}

drift::ProceduralPackage textPackage(const QString &dir, const QByteArray &texts, const QByteArray &lua = {})
{
    makePackage(dir, textManifest(texts));
    if (!lua.isNull())
        writeFile(dir + "/main.lua", lua);
    QString error;
    const auto pkg = ProceduralPackageLoader::loadPackage(dir, &error);
    if (!pkg.valid)
        qWarning("%s", qPrintable(error));
    return pkg;
}

struct Box
{
    float min[3] = {1e9f, 1e9f, 1e9f};
    float max[3] = {-1e9f, -1e9f, -1e9f};
    float size(int axis) const { return max[axis] - min[axis]; }
    void add(const float *p)
    {
        for (int a = 0; a < 3; ++a) {
            min[a] = std::min(min[a], p[a]);
            max[a] = std::max(max[a], p[a]);
        }
    }
};

Box boundsOf(const std::vector<drift::ProceduralModelPart> &parts)
{
    Box box;
    for (const auto &part : parts)
        for (std::size_t i = 0; i + 2 < part.mesh->position.size(); i += 3)
            box.add(&part.mesh->position[i]);
    return box;
}

// How many triangles have a normal that does not point the way they are wound.
int turnedFaces(const drift::ProceduralMesh &mesh)
{
    int count = 0;
    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const auto at = [&](std::size_t corner, std::size_t axis) { return mesh.position[mesh.indices[t + corner] * 3 + axis]; };
        const QVector3D a(at(1, 0) - at(0, 0), at(1, 1) - at(0, 1), at(1, 2) - at(0, 2));
        const QVector3D b(at(2, 0) - at(0, 0), at(2, 1) - at(0, 1), at(2, 2) - at(0, 2));
        const float *n = &mesh.normal[mesh.indices[t] * 3];
        count += QVector3D::dotProduct(QVector3D::crossProduct(a, b), QVector3D(n[0], n[1], n[2])) <= 0.f;
    }
    return count;
}

// A package of the models with this script. `near`, `at` and `of` help it check positions.
drift::ProceduralPackage modelPackage(const QString &dir, const QMap<QString, QByteArray> &models, const QByteArray &lua)
{
    makePackage(dir);
    for (auto it = models.cbegin(); it != models.cend(); ++it)
        writeFile(dir + "/" + it.key(), it.value());
    writeFile(dir + "/main.lua", R"(
        function near(p, x, y, z)
            if math.abs(p[1] - x) + math.abs(p[2] - y) + math.abs(p[3] - z) > 1e-4 then
                error(string.format("got %f %f %f, expected %f %f %f", p[1], p[2], p[3], x, y, z), 2)
            end
        end
        function at(mesh, i) return mesh:get("position")[i] end
        function of(m, x, y, z) return {m:apply(x, y, z)} end
    )" + lua);
    return load(dir);
}

QString errorsOf(const drift::ProceduralScene &scene)
{
    QStringList out;
    for (const std::string &error : scene.errors)
        out.append(QString::fromStdString(error));
    return out.join('\n');
}

QStringList rolesOf(const std::vector<drift::ProceduralModelPart> &parts)
{
    QStringList out;
    for (const auto &part : parts)
        out.append(QString::fromStdString(part.role));
    return out;
}

} // namespace

class TstProceduralPackages : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
        QStandardPaths::setTestModeEnabled(true);
        QFile::remove(ProceduralTrust::storePath());
    }

    void validPackageLoads()
    {
        QTemporaryDir tmp;
        makePackage(tmp.path() + "/waves");
        QString err;
        const auto pkg = ProceduralPackageLoader::loadPackage(tmp.path() + "/waves", &err);
        QVERIFY2(pkg.valid, qPrintable(err));
        QCOMPARE(pkg.id, QString("test.waves"));
        QCOMPARE(pkg.displayName, QString("Waves"));
        QCOMPARE(pkg.category, QString("test"));
        QCOMPARE(pkg.parameters.size(), 1);
        QCOMPARE(pkg.parameters.at(0).key, QString("amount"));
        QCOMPARE(pkg.parameters.at(0).defaultValue, 2.0);
        QVERIFY(pkg.luaSource.contains("scene:add"));
        QCOMPARE(pkg.shaders.size(), 1);
        QVERIFY(pkg.shaders.contains("main"));
        QVERIFY(!pkg.shaders["main"].vert.isEmpty());
        QVERIFY(!pkg.shaders["main"].frag.isEmpty());
        QCOMPARE(pkg.sourceHash.size(), 64);
        const auto budgets = drift::ProceduralBudgets::forPlatform();
        QCOMPARE(pkg.maxVertices, budgets.maxVertices);
        QCOMPARE(pkg.maxInstances, budgets.maxInstances);
    }

    void boolDefaultAcceptsJsonBoolAndNumber()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/bools";
        makePackage(dir, R"({"id": "user.bools", "displayName": "Bools", "parameters": [
            {"identifier": "jsonTrue", "type": "bool", "defaultValue": true},
            {"identifier": "jsonFalse", "type": "bool", "defaultValue": false},
            {"identifier": "one", "type": "bool", "defaultValue": 1},
            {"identifier": "alias", "type": "boolean", "default": true}
        ]})");
        QString err;
        const auto pkg = ProceduralPackageLoader::loadPackage(dir, &err);
        QVERIFY2(pkg.valid, qPrintable(err));
        QCOMPARE(pkg.parameters.size(), 4);
        QCOMPARE(pkg.parameters.at(0).defaultValue, 1.0);
        QCOMPARE(pkg.parameters.at(1).defaultValue, 0.0);
        QCOMPARE(pkg.parameters.at(2).defaultValue, 1.0);
        QCOMPARE(pkg.parameters.at(3).defaultValue, 1.0);
    }

    void missingPartnerRejected_data()
    {
        QTest::addColumn<QString>("remove");
        QTest::newRow("no frag") << "main.frag";
        QTest::newRow("no vert") << "main.vert";
    }
    void missingPartnerRejected()
    {
        QFETCH(QString, remove);
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/other.vert", "x");
        writeFile(dir + "/other.frag", "x");
        QVERIFY(QFile::remove(dir + "/" + remove));
        QString err;
        const auto pkg = ProceduralPackageLoader::loadPackage(dir, &err);
        QVERIFY(!pkg.valid);
        QVERIFY2(err.contains("main."), qPrintable(err));
    }

    void missingLuaRejected()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        QVERIFY(QFile::remove(dir + "/main.lua"));
        QString err;
        QVERIFY(!ProceduralPackageLoader::loadPackage(dir, &err).valid);
        QVERIFY2(err.contains("main.lua"), qPrintable(err));
    }

    void packageWithoutShaders()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        writeFile(dir + "/procedural.json", kManifest);
        writeFile(dir + "/main.lua", "scene:add(geo.sphere(10), 'drift.pbr', {roughness = params.amount / 10})");
        QString err;
        const auto pkg = ProceduralPackageLoader::loadPackage(dir, &err);
        QVERIFY2(pkg.valid, qPrintable(err));
        QVERIFY(pkg.shaders.isEmpty());
        QCOMPARE(pkg.sourceHash.size(), 64);
        const auto scene = evaluated(pkg);
        QVERIFY2(scene.ok(), scene.ok() ? "" : scene.errors.front().c_str());
        QCOMPARE(scene.meshes.at(0).uniforms.at("roughness"), std::vector<float>{0.2f});
    }

    void reservedShaderPrefixRejected_data()
    {
        QTest::addColumn<QStringList>("files");
        QTest::addColumn<QString>("named");
        QTest::newRow("existing name") << QStringList{"drift.pbr.vert", "drift.pbr.frag"} << "drift.pbr.vert";
        QTest::newRow("new name") << QStringList{"drift.mine.vert", "drift.mine.frag"} << "drift.mine.vert";
        QTest::newRow("half") << QStringList{"drift.pbr.frag"} << "drift.pbr.frag";
    }
    void reservedShaderPrefixRejected()
    {
        QFETCH(QStringList, files);
        QFETCH(QString, named);
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        for (const QString &file : files)
            writeFile(dir + "/" + file, "#version 330 core\nvoid main(){}");
        QString err;
        QVERIFY(!ProceduralPackageLoader::loadPackage(dir, &err).valid);
        QVERIFY2(err.contains(named) && err.contains("reserved"), qPrintable(err));
    }

    void unknownShaderNamesFailTheScene_data()
    {
        QTest::addColumn<bool>("ownShaders");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QStringList>("expected");
        QTest::newRow("not in the package") << true << "mian" << QStringList{"main.lua:1:", "'mian'", "has main"};
        QTest::newRow("no shaders at all") << false << "main" << QStringList{"'main'", "none of its own", "drift."};
        QTest::newRow("not a built-in") << true << "drift.gld" << QStringList{"'drift.gld'", "drift.pbr", "drift.gold"};
    }
    void unknownShaderNamesFailTheScene()
    {
        QFETCH(bool, ownShaders);
        QFETCH(QString, name);
        QFETCH(QStringList, expected);
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        if (ownShaders)
            makePackage(dir);
        else
            writeFile(dir + "/procedural.json", kManifest);
        writeFile(dir + "/main.lua", "scene:add(geo.box(1, 1, 1), '" + name.toUtf8() + "')");
        const auto pkg = load(dir);
        QVERIFY2(pkg.valid, qPrintable(pkg.errorMessage));
        const auto scene = evaluated(pkg);
        QCOMPARE(scene.errors.size(), size_t(1));
        const QString error = QString::fromStdString(scene.errors.front());
        for (const QString &part : expected)
            QVERIFY2(error.contains(part), qPrintable(error));
    }

    void oversizedFileRejected()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/main.frag", QByteArray(ProceduralPackageLoader::kMaxShaderBytes + 1, 'a'));
        QString err;
        QVERIFY(!ProceduralPackageLoader::loadPackage(dir, &err).valid);
        QVERIFY2(err.contains("main.frag"), qPrintable(err));

        makePackage(dir);
        writeFile(dir + "/main.lua", QByteArray(ProceduralPackageLoader::kMaxLuaBytes + 1, 'a'));
        QVERIFY(!ProceduralPackageLoader::loadPackage(dir).valid);
    }

    void tooManyShaderPairsRejected()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        for (int i = 0; i < ProceduralPackageLoader::kMaxShaderPairs; ++i) {
            writeFile(QString("%1/s%2.vert").arg(dir).arg(i), "x");
            writeFile(QString("%1/s%2.frag").arg(dir).arg(i), "x");
        }
        QVERIFY(!ProceduralPackageLoader::loadPackage(dir).valid);
    }

    void sourceHashTracksEveryFile()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        const QString base = ProceduralPackageLoader::loadPackage(dir).sourceHash;
        QCOMPARE(ProceduralPackageLoader::loadPackage(dir).sourceHash, base);

        for (const char *file : {"main.lua", "main.vert", "main.frag", "procedural.json"}) {
            makePackage(dir);
            QFile f(dir + "/" + file);
            QVERIFY(f.open(QIODevice::Append));
            f.write("\n ");
            f.close();
            const auto pkg = ProceduralPackageLoader::loadPackage(dir);
            QVERIFY2(pkg.valid, qPrintable(pkg.errorMessage));
            QVERIFY2(pkg.sourceHash != base, qPrintable(file));
        }
    }

    // What ProceduralTrust remembers: names and bytes, whatever the folder or the times.
    void contentHashCoversNamesAndBytesOnly()
    {
        QTemporaryDir tmp;
        const auto hash = [](const QString &dir) {
            return ProceduralPackageLoader::loadPackage(dir, nullptr, {}, /*hashContent=*/true).contentHash;
        };
        const auto make = [&](const QString &name) {
            const QString dir = tmp.path() + "/" + name;
            makePackage(dir);
            writeFile(dir + "/shared.glsl", "// shared");
            writeFile(dir + "/a.png", pngBytes(4, 4, Qt::red));
            return dir;
        };
        const QString dir = make("one");
        const QString base = hash(dir);
        QCOMPARE(base.size(), 64);
        QVERIFY(ProceduralPackageLoader::loadPackage(dir).contentHash.isEmpty());

        const QString copy = make("two");
        QFile picture(copy + "/a.png");
        QVERIFY(picture.open(QIODevice::ReadWrite));
        QVERIFY(picture.setFileTime(QDateTime::currentDateTime().addDays(-2), QFileDevice::FileModificationTime));
        picture.close();
        QCOMPARE(hash(copy), base);

        for (const char *file : {"procedural.json", "main.lua", "main.vert", "main.frag", "shared.glsl"}) {
            const QString changed = make(QString("changed-") + file);
            QFile f(changed + "/" + file);
            QVERIFY(f.open(QIODevice::Append) && f.write("\n") == 1);
            f.close();
            QVERIFY2(hash(changed) != base, file);
        }
        // Same size and same time, other pixels.
        const QString swapped = make("swapped");
        const QByteArray before = pngBytes(4, 4, Qt::red);
        QByteArray after = before;
        after[after.size() - 1] = char(after.back() ^ 1);
        const QDateTime time = QFileInfo(swapped + "/a.png").lastModified();
        writeFile(swapped + "/a.png", after);
        QFile asset(swapped + "/a.png");
        QVERIFY(asset.open(QIODevice::ReadWrite) && asset.setFileTime(time, QFileDevice::FileModificationTime));
        asset.close();
        QVERIFY(hash(swapped) != base);
        const QString renamed = make("renamed");
        QVERIFY(QFile::rename(renamed + "/a.png", renamed + "/b.png"));
        QVERIFY(hash(renamed) != base);
    }

    void maxVerticesClamped()
    {
        const auto budgets = drift::ProceduralBudgets::forPlatform();
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir, R"({"id":"a","maxVertices":99999999999,"maxInstances":99999999999})");
        auto pkg = ProceduralPackageLoader::loadPackage(dir);
        QVERIFY(pkg.valid);
        QCOMPARE(pkg.maxVertices, budgets.maxVertices);
        QCOMPARE(pkg.maxInstances, budgets.maxInstances);

        makePackage(dir, R"({"id":"a","maxVertices":1234,"maxInstances":56})");
        pkg = ProceduralPackageLoader::loadPackage(dir);
        QCOMPARE(pkg.maxVertices, std::size_t(1234));
        QCOMPARE(pkg.maxInstances, std::size_t(56));
    }

    void includesExpandWithLineDirectives()
    {
        const QMap<QString, QString> files{
            {"a.glsl", "#include \"b.glsl\"\nfloat a() { return b(); }\n"},
            {"b.glsl", "float b() { return 1.0; }\n"},
        };
        const auto out = ProceduralIncludes::expand(
            "#version 330 core\n#include \"a.glsl\"\n#include \"b.glsl\" // again\nvoid main(){}\n", "main.frag",
            files);
        QVERIFY2(out.has_value(), qPrintable(out ? QString() : out.error()));
        QCOMPARE(out->files, (QStringList{"main.frag", "a.glsl", "b.glsl"}));
        QCOMPARE(out->source, QString("#version 330 core\n"
                                      "#line 2 0\n"
                                      "#line 1 1\n"
                                      "#line 1 2\n"
                                      "float b() { return 1.0; }\n"
                                      "#line 2 1\n"
                                      "float a() { return b(); }\n"
                                      "#line 3 0\n"
                                      "\n"
                                      "void main(){}\n"));

        const auto bare = ProceduralIncludes::expand("// x\n#include \"b.glsl\"", "main.vert", files);
        QVERIFY(bare.has_value());
        QCOMPARE(bare->source, QString("#line 1 0\n \n#line 1 1\nfloat b() { return 1.0; }\n#line 3 0\n"));
    }

    void commentedIncludesLeaveSourceUntouched()
    {
        const QString source = "#version 330 core\n// #include \"nope.glsl\"\n/*\n#include <drift/nope.glsl>\n*/\n"
                               "// kept \\\n#include \"nope.glsl\"\nvoid main(){}\n";
        const auto out = ProceduralIncludes::expand(source, "main.frag", {});
        QVERIFY2(out.has_value(), qPrintable(out ? QString() : out.error()));
        QCOMPARE(out->source, source);
        QVERIFY(out->files.isEmpty());
    }

    void builtinInclude()
    {
        const auto out = ProceduralIncludes::expand("#include <drift/normalmap.glsl>\nvoid main(){}", "main.frag", {});
        QVERIFY(out.has_value());
        QVERIFY(out->source.contains("vec3 driftNormalMap(vec3 n, vec3 worldPos, vec2 uv, vec3 mapSample)"));
        QCOMPARE(out->files, (QStringList{"main.frag", "drift/normalmap.glsl"}));
    }

    void shadowIncludeIsValidEs()
    {
        const QString validator = QStandardPaths::findExecutable("glslangValidator");
        if (validator.isEmpty())
            QSKIP("glslangValidator is not installed");
        const auto out = ProceduralIncludes::expand("#version 330 core\n#include <drift/shadow.glsl>\nin vec3 v_world;\n"
                                                    "uniform int u_lightCount;\nout vec4 fragColor;\nvoid main()\n{\n"
                                                    "float lit = 1.0;\nfor (int i = 0; i < u_lightCount; ++i)\n"
                                                    "lit *= driftShadow(i, v_world, vec3(0.0, 0.0, -1.0));\n"
                                                    "fragColor = vec4(lit);\n}\n",
                                                    "main.frag", {});
        QVERIFY2(out.has_value(), qPrintable(out ? QString() : out.error()));
        // As GlRuntime translates it for ES, and as it compiles on the desktop.
        const QString body = out->source.mid(out->source.indexOf('\n') + 1);
        QTemporaryDir dir;
        writeFile(dir.path() + "/es.frag", "#version 300 es\nprecision highp float;\nprecision highp int;\n"
                                           "precision highp sampler2D;\n" + body.toUtf8());
        writeFile(dir.path() + "/desktop.frag", out->source.toUtf8());
        for (const QString &file : {dir.path() + "/es.frag", dir.path() + "/desktop.frag"}) {
            QProcess process;
            process.start(validator, {file});
            QVERIFY(process.waitForFinished());
            QVERIFY2(process.exitCode() == 0, process.readAllStandardOutput().constData());
        }
    }

    void builtinMaterialsAreValidEs_data()
    {
        QTest::addColumn<QString>("name");
        for (const drift::ProceduralMaterial &material : drift::proceduralMaterials())
            QTest::newRow(material.name) << QString(material.name);
    }
    void builtinMaterialsAreValidEs()
    {
        QFETCH(QString, name);
        const drift::ProceduralShaderPair *pair = drift::builtinProceduralShader(name);
        QVERIFY(pair);
        QVERIFY(!pair->frag.contains("#include"));
        const QString validator = QStandardPaths::findExecutable("glslangValidator");
        if (validator.isEmpty())
            QSKIP("glslangValidator is not installed");
        const QString log = validated(validator, pair->vert, pair->frag);
        QVERIFY2(log.isEmpty(), qPrintable(log));
        // As a draw that Light clips reach compiles it.
        const auto sceneLit = [](QString source) {
            return source.insert(source.indexOf('\n') + 1, QStringLiteral("#define %1 1\n").arg(ProceduralIncludes::kSceneLightsMarker));
        };
        const QString litLog = validated(validator, sceneLit(pair->vert), sceneLit(pair->frag));
        QVERIFY2(litLog.isEmpty(), qPrintable(litLog));
    }

    void lightingIncludeInAPackageShader()
    {
        // Beside <drift/shadow.glsl>, which it includes itself.
        const auto out = ProceduralIncludes::expand("#version 330 core\n#include <drift/shadow.glsl>\n"
                                                    "#include <drift/lighting.glsl>\nin vec3 v_world;\nout vec4 fragColor;\n"
                                                    "void main()\n{\nvec3 n = vec3(0.0, 0.0, -1.0);\nvec3 diffuse, specular;\n"
                                                    "driftLights(v_world, n, n, vec3(0.04), 0.5, diffuse, specular);\n"
                                                    "fragColor = vec4(diffuse + specular + driftEnvironmentDiffuse(n), 1.0);\n}\n",
                                                    "main.frag", {});
        QVERIFY2(out.has_value(), qPrintable(out ? QString() : out.error()));
        QCOMPARE(out->files, (QStringList{"main.frag", "drift/shadow.glsl", "drift/lighting.glsl", "drift/color.glsl"}));
        const QString validator = QStandardPaths::findExecutable("glslangValidator");
        if (validator.isEmpty())
            QSKIP("glslangValidator is not installed");
        const QString log = validated(validator, "#version 330 core\nin vec3 a_position;\nout vec3 v_world;\n"
                                                 "void main() { v_world = a_position; gl_Position = vec4(a_position, 1.0); }\n",
                                      out->source);
        QVERIFY2(log.isEmpty(), qPrintable(log));
    }

    void badIncludesNameFileAndLine_data()
    {
        QTest::addColumn<QString>("include");
        QTest::addColumn<QString>("expected");
        QTest::newRow("missing") << "#include \"nope.glsl\"" << "main.frag:2: unknown include \"nope.glsl\"";
        QTest::newRow("unknown builtin") << "#include <drift/nope.glsl>" << "main.frag:2: unknown include";
        QTest::newRow("builtin quoted") << "#include \"drift/normalmap.glsl\"" << "main.frag:2: unknown include";
        QTest::newRow("cycle") << "#include \"loop.glsl\"" << "back.glsl:1: include cycle through \"loop.glsl\"";
        QTest::newRow("malformed") << "#include loop.glsl" << "main.frag:2: malformed #include";
        QTest::newRow("version") << "#include \"ver.glsl\"" << "ver.glsl:1: #version";
    }
    void badIncludesNameFileAndLine()
    {
        QFETCH(QString, include);
        QFETCH(QString, expected);
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/loop.glsl", "#include \"back.glsl\"\n");
        writeFile(dir + "/back.glsl", "#include \"loop.glsl\"\n");
        writeFile(dir + "/ver.glsl", "#version 330 core\n");
        writeFile(dir + "/main.frag", "#version 330 core\n" + include.toUtf8() + "\nvoid main(){}");
        QString err;
        QVERIFY(!ProceduralPackageLoader::loadPackage(dir, &err).valid);
        QVERIFY2(err.contains(expected), qPrintable(err));
    }

    void packageShadersAreExpanded()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/common.glsl", "const float kOne = 1.0;\n");
        writeFile(dir + "/main.frag", "#version 330 core\n#include \"common.glsl\"\nvoid main(){}");
        const auto pkg = load(dir);
        QVERIFY2(pkg.valid, qPrintable(pkg.errorMessage));
        QVERIFY(pkg.shaders["main"].frag.contains("const float kOne"));
        QCOMPARE(pkg.shaders["main"].fragFiles, (QStringList{"main.frag", "common.glsl"}));
        QCOMPARE(pkg.shaders["main"].vert, QString("#version 330 core\nvoid main(){}"));
        QVERIFY(pkg.shaders["main"].vertFiles.isEmpty());

        writeFile(dir + "/common.glsl", "const float kOne = 2.0;\n");
        QVERIFY(load(dir).sourceHash != pkg.sourceHash);
    }

    void plainPackageHashIsUnchanged()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/thumbnail.webp", "x");
        QCryptographicHash hash(QCryptographicHash::Sha256);
        for (const char *name : {"procedural.json", "main.lua", "main.vert", "main.frag"}) {
            QFile file(dir + "/" + name);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray bytes = file.readAll();
            hash.addData(name + QByteArray(1, '\0') + QByteArray::number(bytes.size()) + QByteArray(1, '\0') + bytes);
        }
        const auto pkg = load(dir);
        QCOMPARE(pkg.sourceHash, QString::fromLatin1(hash.result().toHex()));
        QVERIFY(pkg.assetFiles.isEmpty());
        QVERIFY(!drift::proceduralAssetSet(pkg));
    }

    void assetFilesListedAndHashedByStat()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir, R"({"id":"a","thumbnail":"thumb.png"})");
        writeFile(dir + "/thumb.png", pngBytes(2, 2, Qt::red));
        const QString base = load(dir).sourceHash;

        writeFile(dir + "/hull.PNG", "aaaa");
        const auto pkg = load(dir);
        QCOMPARE(pkg.assetFiles.size(), 1);
        QCOMPARE(pkg.assetFiles[0].name, QString("hull.PNG"));
        QCOMPARE(pkg.assetFiles[0].size, 4);
        QVERIFY(pkg.sourceHash != base);

        QFile file(dir + "/hull.PNG");
        QVERIFY(file.open(QIODevice::ReadWrite));
        const QDateTime modified = file.fileTime(QFileDevice::FileModificationTime);
        file.write("bbbb");
        file.flush();
        QVERIFY(file.setFileTime(modified, QFileDevice::FileModificationTime));
        file.close();
        QCOMPARE(load(dir).sourceHash, pkg.sourceHash);

        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.setFileTime(modified.addSecs(5), QFileDevice::FileModificationTime));
        file.close();
        QVERIFY(load(dir).sourceHash != pkg.sourceHash);
    }

    void fileLimits()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        for (int i = 0; i < ProceduralPackageLoader::kMaxAssetFiles; ++i)
            writeFile(QString("%1/t%2.jpg").arg(dir).arg(i), "x");
        QVERIFY(load(dir).valid);
        writeFile(dir + "/more.jpeg", "x");
        QVERIFY(load(dir).errorMessage.contains("asset files"));

        const QString big = tmp.path() + "/big";
        makePackage(big);
        QFile file(big + "/a.glb");
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.resize(ProceduralPackageLoader::kMaxAssetBytes + 1));
        file.close();
        QVERIFY(load(big).errorMessage.contains("MiB"));

        const QString includes = tmp.path() + "/inc";
        makePackage(includes);
        for (int i = 0; i <= ProceduralPackageLoader::kMaxIncludeFiles; ++i)
            writeFile(QString("%1/i%2.glsl").arg(includes).arg(i), "x");
        QVERIFY(load(includes).errorMessage.contains(".glsl"));
        QVERIFY(QFile::remove(includes + "/i0.glsl"));
        QVERIFY(load(includes).valid);
        writeFile(includes + "/i1.glsl", QByteArray(ProceduralPackageLoader::kMaxShaderBytes + 1, 'a'));
        QVERIFY(load(includes).errorMessage.contains("i1.glsl"));
    }

    void modelPartsAndTextures()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/quad.glb", quadGlb());
        writeFile(dir + "/plate.png", pngBytes(3, 2, Qt::green));
        const auto pkg = load(dir);
        QVERIFY2(pkg.valid, qPrintable(pkg.errorMessage));

        const auto set = drift::proceduralAssetSet(pkg);
        QVERIFY(set);
        QCOMPARE(drift::proceduralAssetSet(pkg), set);
        QVERIFY(drift::proceduralAssetErrors(pkg).isEmpty());
        QCOMPARE(set->textures, (std::set<std::string>{"plate.png", "quad.glb#0", "quad.glb#1"}));
        QCOMPARE(set->models.size(), std::size_t(1));
        const auto &parts = set->models.at("quad.glb");
        QCOMPARE(parts.size(), std::size_t(3));

        for (const drift::ProceduralModelPart &part : parts) {
            const drift::ProceduralMesh &mesh = *part.mesh;
            QCOMPARE(mesh.vertexCount(), std::size_t(3));
            QCOMPARE(mesh.indices.size(), std::size_t(3));
            QCOMPARE(mesh.normal.size(), std::size_t(9));
            QCOMPARE(mesh.uv.size(), std::size_t(6));
            const auto at = [&mesh](int corner, int axis) { return mesh.position[mesh.indices[corner] * 3 + axis]; };
            const float cross = (at(1, 0) - at(0, 0)) * (at(2, 1) - at(0, 1))
                                - (at(1, 1) - at(0, 1)) * (at(2, 0) - at(0, 0));
            // Facing the viewer is -Z, in the normals and in the winding alike.
            QVERIFY(cross < 0.f);
            for (std::size_t v = 0; v < 3; ++v)
                QCOMPARE(mesh.normal[v * 3 + 2], -1.f);
        }

        // glTF's (-1, -1), the bottom-left, lands at +y in the scene.
        QCOMPARE(parts[0].mesh->position[0], -0.5f);
        QCOMPARE(parts[0].mesh->position[1], 0.5f);
        QCOMPARE(parts[0].mesh->uv[1], 1.f);

        const drift::ProceduralModelPart &textured = parts[0];
        QCOMPARE(textured.baseColor, (std::array<float, 4>{0.5f, 0.25f, 1.f, 0.75f}));
        QCOMPARE(textured.metallic, 0.25f);
        QCOMPARE(textured.roughness, 0.5f);
        QCOMPARE(textured.emissive, (std::array<float, 3>{1.f, 0.5f, 0.f}));
        QVERIFY(textured.alpha == drift::ProceduralModelPart::Alpha::Mask);
        QCOMPARE(textured.alphaCutoff, 0.25f);
        QVERIFY(textured.doubleSided);
        QCOMPARE(textured.baseColorTexture, std::string("quad.glb#0"));
        QCOMPARE(textured.emissiveTexture, std::string("quad.glb#0"));
        QCOMPARE(textured.normalTexture, std::string("quad.glb#1"));
        QCOMPARE(textured.metallicRoughnessTexture, std::string("quad.glb#1"));
        QCOMPARE(textured.occlusionTexture, std::string("quad.glb#1"));
        QVERIFY(parts[2].alpha == drift::ProceduralModelPart::Alpha::Blend);
        QVERIFY(parts[2].normalTexture.empty());

        QString warning;
        QVERIFY(drift::loadModelAsset(dir + "/quad.glb", &warning));
        QVERIFY2(!warning.contains("ignored"), qPrintable(warning));

        const QImage embedded = drift::proceduralTexture(pkg, "quad.glb#1");
        QCOMPARE(embedded.size(), QSize(4, 4));
        QCOMPARE(embedded.format(), QImage::Format_RGBA8888);
        QCOMPARE(embedded.pixelColor(0, 0), QColor(Qt::blue));
        QCOMPARE(drift::proceduralTexture(pkg, "plate.png").size(), QSize(3, 2));
        QVERIFY(drift::proceduralTexture(pkg, "quad.glb#2").isNull());
        QVERIFY(drift::proceduralTexture(pkg, "other.png").isNull());

        const auto eval = drift::procedural3d::makeEvalRequest(pkg, {}, 0, 30, {320, 180}, {}, 0, false);
        QCOMPARE(eval.assets, set);
    }

    // An unmoved pose gives the parts geo.model gives without one: rigid and skinned, whatever the node order.
    void restPoseMatchesThePlainModel()
    {
        QTemporaryDir tmp;
        const QString data = QStringLiteral(DRIFT_TEST_DATA_DIR "/model/");
        const auto pkg = modelPackage(tmp.path() + "/p", {{"box.glb", fileBytes(data + "BoxAnimated.glb")},
                                                          {"rigged.glb", fileBytes(data + "RiggedSimple.glb")},
                                                          {"quad.glb", quadGlb(true)},
                                                          {"puppet.glb", puppetGlb()}}, "");
        const auto set = drift::proceduralAssetSet(pkg);
        QVERIFY(set);
        QVERIFY(drift::proceduralAssetErrors(pkg).isEmpty() && drift::proceduralAssetWarnings(pkg).isEmpty());
        QCOMPARE(set->rigs.size(), std::size_t(4));
        for (const auto &[file, rig] : set->rigs) {
            const auto &plain = set->models.at(file);
            QCOMPARE(rig->parts.size(), plain.size());
            const auto pose = rig->restPose();
            for (std::size_t i = 0; i < plain.size(); ++i) {
                const auto mesh = pose->mesh(i);
                const drift::ProceduralMesh &expected = *plain[i].mesh;
                QVERIFY(mesh->indices == expected.indices && mesh->uv == expected.uv);
                QCOMPARE(mesh->position.size(), expected.position.size());
                QCOMPARE(mesh->normal.size(), expected.normal.size());
                if (file == "rigged.glb") {
                    // The plain model places a skinned mesh by its own node, which glTF says to ignore. Here that
                    // is a quarter turn about the cylinder's axis.
                    std::array<float, 3> low, high;
                    QVERIFY(mesh->bounds(low, high));
                    for (std::size_t a = 0; a < 3; ++a)
                        QVERIFY(std::abs(low[a] + high[a]) < 1e-4f);
                    QVERIFY(std::abs(high[0] - low[0] - 1.f) < 1e-4f);
                    continue;
                }
                for (std::size_t k = 0; k < expected.position.size(); ++k) {
                    QVERIFY2(std::abs(mesh->position[k] - expected.position[k]) < 1e-4f, file.c_str());
                    QVERIFY2(std::abs(mesh->normal[k] - expected.normal[k]) < 1e-3f, file.c_str());
                }
                QCOMPARE(rig->parts[i].baseColor, plain[i].baseColor);
                QCOMPARE(rig->parts[i].baseColorTexture, plain[i].baseColorTexture);
                QCOMPARE(rig->parts[i].normalTexture, plain[i].normalTexture);
                QVERIFY(rig->parts[i].alpha == plain[i].alpha);
            }
        }
    }

    void posesInScripts_data()
    {
        QTest::addColumn<QByteArray>("lua");
        // On the scene's axes the puppet is x -0.5..0.5, y 1 (feet) to -1 (top); the head is at the origin.
        QTest::newRow("animations are listed") << QByteArray(R"(
            local list = geo.animations("puppet.glb")
            assert(#list == 3 and list[1].name == "Walk" and list[2].name == "Nod" and list[3].name == "")
            assert(list[1].duration == 1 and list[2].duration == 2)
            assert(#geo.animations("still.glb") == 0))");
        QTest::newRow("by name and by index, held outside the range") << QByteArray(R"(
            for _, which in ipairs({"Walk", 1}) do
                for t, x in pairs({[-1] = 0, [0] = 0, [0.25] = 0.25, [1] = 1, [7] = 1}) do
                    local mesh = geo.model("puppet.glb", geo.pose("puppet.glb", which, t))[1].mesh
                    near(at(mesh, 1), x - 0.5, 1, 0)
                    near(at(mesh, 6), x - 0.5, -1, 0)
                end
            end)");
        QTest::newRow("a rigid file") << QByteArray(R"(
            local rest, moved = geo.model("quad.glb"), geo.model("quad.glb", geo.pose("quad.glb", "Slide", 0.5))
            local still, slid = 0, 0
            for i = 1, 3 do
                local by = at(moved[i].mesh, 1)[1] - at(rest[i].mesh, 1)[1]
                if math.abs(by) < 1e-5 then still = still + 1
                elseif math.abs(by - 0.5) < 1e-5 then slid = slid + 1 end -- 1 of the file's units, 2 wide
            end
            assert(still == 2 and slid == 1))");
        QTest::newRow("rotations and bends") << QByteArray(R"(
            local mesh = geo.model("puppet.glb", geo.pose("puppet.glb", "Nod", 2))[1].mesh
            near(at(mesh, 1), -0.5, 1, 0)    -- the feet stay
            near(at(mesh, 6), -1, 0.5, 0)    -- the top left corner went from up to the left
            local away = geo.model("puppet.glb", geo.pose("puppet.glb", 3, 1))[1].mesh
            near(away:get("normal")[1], 0, 0, 1))");
        QTest::newRow("weights are shares of their sum") << QByteArray(R"(
            local function hip(layers)
                return of(geo.pose("puppet.glb", layers):node("Hip"), 0, 0, 0)
            end
            local walk, nod = {animation = "Walk", time = 1, weight = 1}, {animation = "Nod", time = 0, weight = 3}
            near(hip({walk, nod}), 0.25, 1, 0)
            near(hip({nod, walk}), 0.25, 1, 0)
            near(hip({walk, nod, {animation = 3, time = 0, weight = 4}}), 0.125, 1, 0)
            near(hip({{animation = "Walk", time = 1}}), 1, 1, 0)
            nod.weight = 0
            near(hip({nod, walk}), 1, 1, 0))");
        QTest::newRow("rotations blend along the arc") << QByteArray(R"(
            local pose = geo.pose("puppet.glb", {{animation = "Nod", time = 0}, {animation = "Nod", time = 2}})
            local h = math.sqrt(0.5)
            near(of(pose:node("Head"), 0, -1, 0), -h, -h, 0))");
        QTest::newRow("nodes are read in the model's space") << QByteArray(R"(
            local pose = geo.pose("puppet.glb", "Walk", 1)
            assert(table.concat(pose:nodes(), " ") == "Armature Hip Head Body")
            local frame, full = pose:node("Head")
            near(of(frame, 0, -1, 0), 1, -1, 0)     -- a width above the head, on the scene's axes
            near(of(full, 0, -100, 0), 1, -1, 0)    -- the same in the file's centimetres
            near(of(pose:get("Head"), 0, 0, 0), 0, -100, 0)
            near(of(pose:node(3), 0, 0, 0), 1, 0, 0))");
        QTest::newRow("nodes are moved") << QByteArray(R"(
            local quarter = mat.rotate(0, 0, math.pi / 2)  -- clockwise on screen
            for _, space in ipairs({"node", "model"}) do
                local pose = geo.pose("puppet.glb"):offset("Head", quarter, space)
                near(at(geo.model("puppet.glb", pose)[1].mesh, 6), 1, -0.5, 0)  -- the top left corner
            end
            -- With the hip turned half round, the head's own z points the other way.
            local own = geo.pose("puppet.glb", 3, 1):offset("Head", quarter)
            near(of(own:node("Head"), 0, -1, 0), -1, 0, 0)
            local model = geo.pose("puppet.glb", 3, 1):offset("Head", quarter, "model")
            near(of(model:node("Head"), 0, -1, 0), 1, 0, 0)
            local far = geo.pose("puppet.glb"):offset("Hip", mat.translate(0.5, 0, 0), "model")
            near(of(far:node("Hip"), 0, 0, 0), 0.5, 1, 0)
            local set = geo.pose("puppet.glb"):set("Hip", mat.translate(25, 0, 0))
            near(of(set:node("Head"), 0, 0, 0), 0.25, 0, 0))");
        QTest::newRow("a posed mesh is the script's own") << QByteArray(R"(
            local pose = geo.pose("puppet.glb")
            local a, b = geo.model("puppet.glb", pose)[1].mesh, geo.model("puppet.glb", pose)[1].mesh
            a:transform(mat.translate(10, 0, 0))
            near(at(b, 1), -0.5, 1, 0)
            near(at(geo.model("puppet.glb")[1].mesh, 1), -0.5, 1, 0))");
    }

    void posesInScripts()
    {
        QFETCH(QByteArray, lua);
        QTemporaryDir tmp;
        const auto pkg = modelPackage(tmp.path() + "/p",
                                      {{"puppet.glb", puppetGlb()}, {"quad.glb", quadGlb(true)}, {"still.glb", quadGlb()}}, lua);
        const drift::ProceduralScene scene = evaluated(pkg);
        QVERIFY2(scene.ok(), qPrintable(errorsOf(scene)));
    }

    void poseErrors_data()
    {
        QTest::addColumn<QByteArray>("lua");
        QTest::addColumn<QString>("error");
        const auto row = [](const char *lua, const char *error) { QTest::newRow(lua) << QByteArray(lua) << QString(error); };
        row("geo.pose('puppet.glb', 'Run', 0)", "unknown animation 'Run' (available: Walk, Nod, #3)");
        row("geo.pose('puppet.glb', 4, 0)", "unknown animation '4' (available: Walk, Nod, #3)");
        row("geo.pose('puppet.glb', 0, 0)", "unknown animation '0'");
        row("geo.pose('puppet.glb', 1.5, 0)", "unknown animation '1.5'");
        row("geo.pose('puppet.glb', '', 0)", "unknown animation ''");
        row("geo.pose('puppet.glb', true, 0)", "expected a name or an index, got boolean");
        row("geo.pose('puppet.glb', 'Walk')", "the time must be a finite number");
        row("geo.pose('puppet.glb', 'Walk', 0/0)", "the time must be a finite number");
        row("geo.pose('puppet.glb', 'Walk', 1/0)", "the time must be a finite number");
        row("geo.pose('puppet.glb', {})", "need a weight above 0");
        row("geo.pose('puppet.glb', {{animation = 1, time = 0, weight = 0}})", "need a weight above 0");
        row("geo.pose('puppet.glb', {{animation = 1, time = 0, weight = -1}})", "must not be negative");
        row("geo.pose('puppet.glb', {{name = 'Walk', time = 0}})", "not 'name'");
        row("geo.pose('puppet.glb', {'Walk'})", "layer 1 must be a table");
        row("geo.pose('still.glb')", "'still.glb' cannot be posed: it has no animations or skins");
        row("geo.pose('cat.glb')", "geo.pose: unknown model 'cat.glb' (available: puppet.glb, still.glb)");
        row("geo.animations('cat.glb')", "geo.animations: unknown model 'cat.glb'");
        row("geo.model('puppet.glb', 'Walk')", "expected a pose made with geo.pose");
        row("geo.model('still.glb', geo.pose('puppet.glb'))", "the pose is of another model than 'still.glb'");
        row("geo.pose('puppet.glb'):node('Tail')", "unknown node 'Tail' (available: Armature, Hip, Head, Body)");
        row("geo.pose('puppet.glb'):offset('Head', mat.identity(), 'world')", "invalid option 'world'");
        row("geo.pose('puppet.glb'):set('Hip', mat.scale(0)):offset('Head', mat.identity(), 'model')",
            "the parent of 'Head' is scaled to nothing");
        row("while true do geo.pose('puppet.glb') end", "exceeded");
        row("local p = geo.pose('puppet.glb') while true do geo.model('puppet.glb', p) end", "exceeded");
    }

    void poseErrors()
    {
        QFETCH(QByteArray, lua);
        QFETCH(QString, error);
        QTemporaryDir tmp;
        const auto pkg = modelPackage(tmp.path() + "/p", {{"puppet.glb", puppetGlb()}, {"still.glb", quadGlb()}}, lua);
        const drift::ProceduralScene scene = evaluated(pkg);
        QVERIFY(!scene.ok() && scene.meshes.empty());
        QVERIFY2(errorsOf(scene).contains(error), qPrintable(errorsOf(scene)));
    }

    void posedFacesPointOutwards()
    {
        QTemporaryDir tmp;
        const auto pkg = modelPackage(tmp.path() + "/p", {{"puppet.glb", puppetGlb()}, {"quad.glb", quadGlb(true)}}, R"(
            local function add(file, pose)
                for _, part in ipairs(geo.model(file, pose)) do scene:add(part.mesh, "main") end
            end
            for _, t in ipairs({0, 0.7, 2}) do add("puppet.glb", geo.pose("puppet.glb", "Nod", t)) end
            local flip = mat.scale(-1, 1, 1)
            add("puppet.glb", geo.pose("puppet.glb"):offset("Armature", flip))
            add("puppet.glb", geo.pose("puppet.glb"):offset("Armature", mat.scale(1, 3, 0.5) * mat.rotate(1, 0, 0)))
            add("quad.glb", geo.pose("quad.glb", "Slide", 1))
            add("quad.glb", geo.pose("quad.glb"):offset(1, flip))
        )");
        const drift::ProceduralScene scene = evaluated(pkg);
        QVERIFY2(scene.ok(), qPrintable(errorsOf(scene)));
        QCOMPARE(scene.meshes.size(), std::size_t(11));
        for (const drift::ProceduralMeshEntry &entry : scene.meshes)
            QCOMPARE(turnedFaces(*entry.mesh), 0);
    }

    void posesFollowTimeInTheSceneCache()
    {
        QTemporaryDir tmp;
        const QByteArray add = " for _, p in ipairs(geo.model('puppet.glb', pose)) do scene:add(p.mesh, 'main') end";
        const auto pkg = modelPackage(tmp.path() + "/p", {{"puppet.glb", puppetGlb()}},
                                      "local pose = geo.pose('puppet.glb', 'Walk', time % geo.animations('puppet.glb')[1].duration)" + add);
        drift::ProceduralSceneCache cache(64 * 1024 * 1024);
        const auto at = [&](const drift::ProceduralPackage &package, drift::TimeUs time) {
            return cache.evaluate(drift::procedural3d::makeEvalRequest(package, {}, time, 30, {320, 180}, {}, 0, false));
        };
        const auto first = at(pkg, 250'000);
        QVERIFY2(first->ok(), qPrintable(errorsOf(*first)));
        QVERIFY(first->timeRead);
        const auto second = at(pkg, 500'000);
        const auto looped = at(pkg, 1'250'000);
        QVERIFY(first->meshHashes != second->meshHashes);
        QCOMPARE(looped->meshHashes, first->meshHashes);
        QCOMPARE(at(pkg, 250'000), first);

        const auto held = modelPackage(tmp.path() + "/held", {{"puppet.glb", puppetGlb()}},
                                       "local pose = geo.pose('puppet.glb', 'Walk', 0.5)" + add);
        const auto still = at(held, 0);
        QVERIFY(!still->timeRead);
        QCOMPARE(at(held, 500'000), still);
        QCOMPARE(still->meshHashes, second->meshHashes);
    }

    void morphTargetsAreWarnedAbout()
    {
        QTemporaryDir tmp;
        const auto pkg = modelPackage(tmp.path() + "/p", {{"puppet.glb", puppetGlb(true)}}, R"(
            geo.pose("puppet.glb", "Nod", 0)
            print("quiet so far")
            geo.pose("puppet.glb", "Walk", 0)
            geo.pose("puppet.glb", "Walk", 1))");
        const drift::ProceduralScene scene = evaluated(pkg);
        QVERIFY2(scene.ok(), qPrintable(errorsOf(scene)));
        QCOMPARE(scene.log.size(), std::size_t(2));
        QVERIFY(scene.log[1].find("morph targets are not animated") != std::string::npos);
        const QStringList warnings = drift::proceduralAssetWarnings(pkg);
        QCOMPARE(warnings.size(), 1);
        QVERIFY2(warnings.front().startsWith("puppet.glb: morph targets"), qPrintable(warnings.front()));
    }

    void brokenAssetsAreReported()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/bad.glb", "not a model");
        writeFile(dir + "/bad.png", "not an image");
        const auto pkg = load(dir);
        QVERIFY(pkg.valid);
        const auto set = drift::proceduralAssetSet(pkg);
        QVERIFY(set && set->models.empty() && set->textures.empty());
        const QStringList errors = drift::proceduralAssetErrors(pkg);
        QCOMPARE(errors.size(), 2);
        QVERIFY2(errors[0].startsWith("bad.glb: "), qPrintable(errors[0]));
        QVERIFY2(errors[1].startsWith("bad.png: "), qPrintable(errors[1]));
    }

    void decodedImagesAreCapped()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/wide.png", pngBytes(drift::kMaxProceduralTextureEdge * 2, 8, Qt::red));
        const auto pkg = load(dir);
        const QImage image = drift::proceduralTexture(pkg, "wide.png");
        QCOMPARE(image.size(), QSize(drift::kMaxProceduralTextureEdge, 4));
        QVERIFY(QFile::remove(dir + "/wide.png"));
        QCOMPARE(drift::proceduralTexture(pkg, "wide.png").cacheKey(), image.cacheKey());
    }

    void overridesStandInForFiles()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        const QByteArray lua = "scene:add(geo.sphere(params.size), 'main')";
        const QByteArray manifest = R"({"id": "test.waves", "displayName": "Edited",
            "parameters": [{"identifier": "size", "type": "float", "min": 0, "max": 10, "default": 3}]})";
        const QStringList before = QDir(dir).entryList(QDir::Files);
        const QByteArray luaBefore = fileBytes(dir + "/main.lua");

        QString err;
        const auto edited = ProceduralPackageLoader::loadPackage(dir, &err, {manifest, lua});
        QVERIFY2(edited.valid, qPrintable(err));
        QCOMPARE(edited.displayName, QString("Edited"));
        QCOMPARE(edited.parameters.at(0).key, QString("size"));
        QVERIFY(edited.shaders.contains("main"));
        const auto scene = evaluated(edited);
        QVERIFY2(scene.ok(), scene.ok() ? "" : scene.errors.front().c_str());
        QCOMPARE(QDir(dir).entryList(QDir::Files), before);
        QCOMPARE(fileBytes(dir + "/main.lua"), luaBefore);
        QCOMPARE(fileBytes(dir + "/procedural.json"), QByteArray(kManifest));

        // Written out, it is the same package.
        writeFile(dir + "/main.lua", lua);
        writeFile(dir + "/procedural.json", manifest);
        QCOMPARE(load(dir).sourceHash, edited.sourceHash);

        QVERIFY(QFile::remove(dir + "/main.lua"));
        QVERIFY(ProceduralPackageLoader::loadPackage(dir, nullptr, {{}, lua}).valid);
        QCOMPARE(ProceduralPackageLoader::loadPackage(dir, nullptr, {"{", lua}).valid, false);
        QVERIFY(ProceduralPackageLoader::loadPackage(dir, nullptr, {{}, QByteArray(ProceduralPackageLoader::kMaxLuaBytes + 1, ' ')})
                    .errorMessage.contains("main.lua exceeds"));
        QVERIFY(ProceduralPackageLoader::loadPackage(dir, nullptr, {QByteArray(ProceduralPackageLoader::kMaxManifestBytes + 1, ' '), lua})
                    .errorMessage.contains("procedural.json exceeds"));

        writeFile(tmp.path() + "/secret.png", pngBytes(2, 2, Qt::red));
        const QByteArray escaping = R"({"id": "test.waves", "thumbnail": "../secret.png"})";
        QVERIFY(!ProceduralPackageStore::loadProjectPackage(dir, &err, {escaping, lua}).valid);
        QVERIFY2(err.contains("outside its folder"), qPrintable(err));
    }

    void assetsAreDecodedOnceOverManyEdits()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/quad.glb", quadGlb());
        writeFile(dir + "/plate.png", pngBytes(3, 2, Qt::green));
        const auto first = load(dir);
        const auto set = drift::proceduralAssetSet(first);
        QVERIFY(set);
        const qint64 plate = drift::proceduralTexture(first, "plate.png").cacheKey();
        const qint64 embedded = drift::proceduralTexture(first, "quad.glb#1").cacheKey();
        QSet<QString> hashes;
        for (int i = 0; i < 100; ++i) {
            const auto pkg = ProceduralPackageLoader::loadPackage(
                dir, nullptr, {{}, "scene:add(geo.box(1, 1, " + QByteArray::number(i + 1) + "), 'main')"});
            QVERIFY(pkg.valid);
            hashes.insert(pkg.sourceHash);
            QCOMPARE(drift::proceduralAssetSet(pkg), set);
            QCOMPARE(drift::proceduralTexture(pkg, "plate.png").cacheKey(), plate);
            QCOMPARE(drift::proceduralTexture(pkg, "quad.glb#1").cacheKey(), embedded);
        }
        QCOMPARE(hashes.size(), 100);

        writeFile(dir + "/plate.png", pngBytes(5, 2, Qt::green));
        QCOMPARE(drift::proceduralTexture(load(dir), "plate.png").size(), QSize(5, 2));
    }

    void aFileMissingForAMomentIsReadLater()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/plate.png", pngBytes(3, 2, Qt::green));
        const auto pkg = load(dir);
        QVERIFY(QFile::rename(dir + "/plate.png", dir + "/aside"));
        QVERIFY(drift::proceduralTexture(pkg, "plate.png").isNull());
        QVERIFY(drift::proceduralAssetSet(pkg)->textures.empty());
        QVERIFY(QFile::rename(dir + "/aside", dir + "/plate.png"));
        const auto edited = ProceduralPackageLoader::loadPackage(dir, nullptr, {{}, "-- edited"});
        QCOMPARE(edited.assetHash, pkg.assetHash);
        QCOMPARE(drift::proceduralTexture(edited, "plate.png").size(), QSize(3, 2));
        QCOMPARE(drift::proceduralAssetSet(edited)->textures.size(), std::size_t(1));
    }

    void equalStampsInTwoFoldersAreTwoPictures()
    {
        QTemporaryDir tmp;
        const QString a = tmp.path() + "/a/procedurals/p";
        const QString b = tmp.path() + "/b/procedurals/p";
        for (const QString &dir : {a, b})
            makePackage(dir);
        // A PNG and one that differs in its pixels only, so in no size.
        writeFile(a + "/plate.png", pngBytes(1, 1, Qt::red));
        writeFile(b + "/plate.png", pngBytes(1, 1, Qt::blue));
        QCOMPARE(QFileInfo(a + "/plate.png").size(), QFileInfo(b + "/plate.png").size());
        copyTimes(a + "/plate.png", b + "/plate.png");

        const auto first = ProceduralPackageStore::loadProjectPackage(a);
        const auto second = ProceduralPackageStore::loadProjectPackage(b);
        QCOMPARE(load(a).sourceHash, load(b).sourceHash);
        QVERIFY(first.sourceHash != second.sourceHash);
        QVERIFY(first.assetHash != second.assetHash);
        QCOMPARE(drift::proceduralTexture(first, "plate.png").pixelColor(0, 0), QColor(Qt::red));
        QCOMPARE(drift::proceduralTexture(second, "plate.png").pixelColor(0, 0), QColor(Qt::blue));
    }

    void pinTakenBeforeTheFirstScanKeepsTheFiles()
    {
        QTemporaryDir tmp;
        const QString root = tmp.path() + "/one";
        makePackage(root + "/waves");
        trust(root + "/waves");
        const QString before = QString::fromUtf8(fileBytes(root + "/waves/main.lua"));
        const auto cleanup = qScopeGuard([] {
            setActiveProceduralProject({}, {});
            unregisterProceduralProject("one");
        });
        setActiveProceduralProject("one", root);
        const ProceduralCatalogPin pin("one");
        writeFile(root + "/waves/main.lua", "-- later");
        QCOMPARE(proceduralForId("test.waves", pin.projectId()).luaSource, before);
    }

    void overrideLastsUntilTheFolderIsReadAgain()
    {
        QTemporaryDir tmp;
        const QString library = tmp.path() + "/library";
        const QString root = tmp.path() + "/one";
        makePackage(library + "/lib", R"({"id": "test.lib"})");
        makePackage(root + "/waves");
        makePackage(tmp.path() + "/two/waves");
        trust(root + "/waves");
        const auto cleanup = qScopeGuard([] {
            setActiveProceduralProject({}, {});
            unregisterProceduralProject("one");
            unregisterProceduralProject("two");
        });
        reloadProceduralCatalog({library});
        const auto edit = [](const QString &dir, const QByteArray &lua) {
            return ProceduralPackageStore::loadProjectPackage(dir, nullptr, {{}, lua});
        };
        QVERIFY(!replaceProceduralPackage(edit(root + "/waves", "-- 1"))); // no project is open

        setActiveProceduralProject("one", root);
        const QString onDisk = proceduralForId("test.waves").luaSource;
        QVERIFY(replaceProceduralPackage(edit(root + "/waves", "-- 1")));
        QCOMPARE(proceduralForId("test.waves").luaSource, QString("-- 1"));
        QCOMPARE(proceduralForId("test.waves", "one").luaSource, QString("-- 1"));
        QCOMPARE(proceduralIds(), (QStringList{"test.lib", "test.waves"}));

        // Work under way draws one version, whatever happens next.
        const ProceduralCatalogPin pin("one");
        QVERIFY(replaceProceduralPackage(edit(root + "/waves", "-- 2")));
        QCOMPARE(proceduralForId("test.waves", pin.projectId()).luaSource, QString("-- 1"));
        QCOMPARE(ProceduralCatalogPin(pin.projectId()).projectId().isEmpty(), false);

        QVERIFY(!replaceProceduralPackage({}));
        QVERIFY(!replaceProceduralPackage(ProceduralPackageLoader::loadPackage(root + "/waves", nullptr, {"{", {}})));
        QVERIFY(!replaceProceduralPackage(edit(library + "/lib", "-- lib")));
        QVERIFY(!replaceProceduralPackage(edit(tmp.path() + "/two/waves", "-- two")));
        QVERIFY(!replaceProceduralPackage(ProceduralPackageStore::loadProjectPackage(root + "/waves", nullptr, {R"({"id": "test.other"})", {}})));
        QCOMPARE(proceduralForId("test.waves").luaSource, QString("-- 2"));

        // Another project, then back: the files again.
        setActiveProceduralProject("two", tmp.path() + "/two");
        QVERIFY(!replaceProceduralPackage(edit(root + "/waves", "-- late")));
        QCOMPARE(proceduralForId("test.waves").luaSource, onDisk);
        QCOMPARE(proceduralForId("test.waves", "one").luaSource, QString("-- 2")); // until it is opened again
        setActiveProceduralProject("one", root);
        QCOMPARE(proceduralForId("test.waves").luaSource, onDisk);

        QVERIFY(replaceProceduralPackage(edit(root + "/waves", "-- 3")));
        reloadProceduralCatalog({library});
        QCOMPARE(proceduralForId("test.waves").luaSource, onDisk);
        QCOMPARE(proceduralForId("test.waves", pin.projectId()).luaSource, QString("-- 1"));
        QCOMPARE(fileBytes(root + "/waves/main.lua"), onDisk.toUtf8());
    }

    void aWithheldPackageCannotBeReplaced()
    {
        QTemporaryDir tmp;
        const QString root = tmp.path() + "/one";
        makePackage(root + "/waves", R"({"id": "test.foreign"})");
        const auto cleanup = qScopeGuard([] {
            setActiveProceduralProject({}, {});
            unregisterProceduralProject("one");
        });
        setActiveProceduralProject("one", root);
        const auto edited = ProceduralPackageStore::loadProjectPackage(root + "/waves", nullptr, {{}, "-- edited"});
        QVERIFY(proceduralForId("test.foreign").codeWithheld);
        QVERIFY(!replaceProceduralPackage(edited));
        QVERIFY(proceduralForId("test.foreign").luaSource.isEmpty());

        // Work under way keeps what it started with.
        const ProceduralCatalogPin pin("one");
        acceptWithheldProcedurals();
        QVERIFY(!proceduralForId("test.foreign").codeWithheld);
        QVERIFY(proceduralForId("test.foreign", pin.projectId()).codeWithheld);
        QVERIFY(replaceProceduralPackage(edited));
    }

    void sceneWritesKeepWhatWasAllowed()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        const auto trusted = [&] {
            return ProceduralTrust::isTrusted(
                ProceduralPackageLoader::loadPackage(dir, nullptr, {}, /*hashContent=*/true).contentHash);
        };
        makePackage(dir, R"({"id": "test.kept"})");
        writeFile(dir + "/main.lua", "-- one");
        trust(dir);
        // The graph makes the script, so it counts as code.
        writeFile(dir + "/scene.json", sceneFor("-- one"));
        QVERIFY(!trusted());
        QVERIFY(ProceduralSceneFile::write(dir, sceneFor("-- two"), {}, "-- two").has_value());
        QVERIFY(!trusted());

        trust(dir);
        QVERIFY(ProceduralSceneFile::write(dir, sceneFor("-- three"), {}, "-- three").has_value());
        QVERIFY(trusted());
        QVERIFY(ProceduralSceneFile::write(dir, sceneFor("-- three", "b"), {}, {}).has_value());
        QVERIFY(trusted());
    }

    void sceneFileStates()
    {
        using ProceduralSceneFile::State;
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        const QString hash = load(dir).sourceHash;
        QCOMPARE(ProceduralSceneFile::state(dir), State::Script);
        writeFile(dir + "/main.lua", "-- one\n-- two\n");
        writeFile(dir + "/scene.json", sceneFor("-- one\n-- two\n"));
        QCOMPARE(ProceduralSceneFile::state(dir), State::Graph);
        writeFile(dir + "/main.lua", "-- one\r\n-- two\r\n");
        QCOMPARE(ProceduralSceneFile::state(dir), State::Graph);
        writeFile(dir + "/main.lua", "-- one\n-- 2\n");
        QCOMPARE(ProceduralSceneFile::state(dir), State::ChangedOutside);
        for (const QByteArray &broken : {QByteArray("{"), QByteArray("{}"), QByteArray("[]"), QByteArray(),
                                         sceneFor("-- one\n-- 2\n") + QByteArray(ProceduralSceneFile::kMaxBytes, ' ')}) {
            writeFile(dir + "/scene.json", broken);
            QCOMPARE(ProceduralSceneFile::state(dir), State::ChangedOutside);
            QVERIFY(load(dir).valid);
        }
        // The graph is no part of what is drawn.
        makePackage(dir);
        QCOMPARE(load(dir).sourceHash, hash);
        // The published test vector, so that the graph library's hash can be held against it.
        QCOMPARE(ProceduralSceneFile::luaHash("abc"),
                 QString("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }

    void sceneWritesAreOrdered_data()
    {
        QTest::addColumn<QByteArray>("manifest");
        QTest::addColumn<QByteArray>("lua");
        QTest::addColumn<QStringList>("order");
        QTest::newRow("all") << QByteArray(R"({"id": "b"})") << QByteArray("-- new")
                             << QStringList{"scene.json", "procedural.json", "main.lua"};
        QTest::newRow("script") << QByteArray() << QByteArray("-- new") << QStringList{"scene.json", "main.lua"};
        QTest::newRow("graph") << QByteArray() << QByteArray() << QStringList{"scene.json"};
        QTest::newRow("manifest") << QByteArray(R"({"id": "b"})") << QByteArray()
                                  << QStringList{"scene.json", "procedural.json", "scene.json"};
        QTest::newRow("same script") << QByteArray(R"({"id": "b"})") << QByteArray("-- old\r\n")
                                     << QStringList{"scene.json", "procedural.json", "main.lua", "scene.json"};
    }
    void sceneWritesAreOrdered()
    {
#ifndef Q_OS_LINUX
        QSKIP("watches the folder with inotify");
#else
        QFETCH(QByteArray, manifest);
        QFETCH(QByteArray, lua);
        QFETCH(QStringList, order);
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/main.lua", "-- old\n");
        writeFile(dir + "/scene.json", sceneFor("-- old\n"));
        const QByteArray scene = sceneFor(lua.isEmpty() ? QByteArray("-- old\n") : lua, "b");

        const int watch = inotify_init1(IN_NONBLOCK);
        QVERIFY(watch >= 0);
        const auto closeWatch = qScopeGuard([watch] { ::close(watch); });
        QVERIFY(inotify_add_watch(watch, QFile::encodeName(dir).constData(), IN_MOVED_TO) >= 0);
        const auto written = ProceduralSceneFile::write(
            dir, scene, manifest.isEmpty() ? std::nullopt : std::optional(manifest), lua.isEmpty() ? std::nullopt : std::optional(lua));
        QVERIFY2(written.has_value(), written ? "" : qPrintable(written.error()));

        alignas(inotify_event) char buffer[8192];
        const ssize_t size = ::read(watch, buffer, sizeof buffer);
        QStringList moved;
        for (ssize_t at = 0; at < size;) {
            const auto *event = reinterpret_cast<const inotify_event *>(buffer + at);
            moved.append(QString::fromUtf8(event->name));
            at += ssize_t(sizeof(inotify_event) + event->len);
        }
        QCOMPARE(moved, order);
        QCOMPARE(ProceduralSceneFile::state(dir), ProceduralSceneFile::State::Graph);
        QCOMPARE(fileBytes(dir + "/scene.json"), scene);
        if (!manifest.isEmpty())
            QCOMPARE(fileBytes(dir + "/procedural.json"), manifest);
        if (!lua.isEmpty())
            QCOMPARE(fileBytes(dir + "/main.lua"), lua);
        QCOMPARE(QDir(dir).entryList(QDir::Files | QDir::Hidden).size(), 5); // no temporary file stays
#endif
    }

    void interruptedSceneWrites()
    {
        // Every state a crash can leave, in the order sceneWritesAreOrdered holds write() to.
        using ProceduralSceneFile::State;
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/main.lua", "-- old");
        writeFile(dir + "/scene.json", sceneFor("-- old"));
        writeFile(dir + "/scene.json", sceneFor("-- new", "b"));
        QCOMPARE(ProceduralSceneFile::state(dir), State::ChangedOutside);
        writeFile(dir + "/procedural.json", R"({"id": "b"})");
        QCOMPARE(ProceduralSceneFile::state(dir), State::ChangedOutside);

        // Nothing goes over the script until the user has chosen the graph.
        const QByteArray scene = sceneFor("-- newer", "c");
        QVERIFY(!ProceduralSceneFile::write(dir, scene, {}, "-- newer"));
        QCOMPARE(fileBytes(dir + "/main.lua"), QByteArray("-- old"));
        QCOMPARE(fileBytes(dir + "/scene.json"), sceneFor("-- new", "b"));
        QVERIFY(ProceduralSceneFile::write(dir, scene, {}, "-- newer", /*restore=*/true).has_value());
        QCOMPARE(ProceduralSceneFile::state(dir), State::Graph);
    }

    void failedSceneWritesPutTheFilesBack()
    {
        using ProceduralSceneFile::State;
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        makePackage(dir);
        writeFile(dir + "/main.lua", "-- old");
        const QByteArray old = sceneFor("-- old");
        writeFile(dir + "/scene.json", old);

        // Of another script, or too large: refused before anything is written.
        QVERIFY(!ProceduralSceneFile::write(dir, sceneFor("-- other"), {}, "-- new"));
        QVERIFY(!ProceduralSceneFile::write(dir, sceneFor("-- new"), {}, {}));
        QVERIFY(!ProceduralSceneFile::write(dir, old + QByteArray(ProceduralSceneFile::kMaxBytes, ' '), {}, {}));

        QVERIFY(QFile::remove(dir + "/procedural.json"));
        QVERIFY(QDir().mkpath(dir + "/procedural.json/x"));
        QVERIFY(!ProceduralSceneFile::write(dir, sceneFor("-- new"), QByteArray(kManifest), "-- new"));
        QCOMPARE(fileBytes(dir + "/scene.json"), old);
        QCOMPARE(fileBytes(dir + "/main.lua"), QByteArray("-- old"));
        QCOMPARE(ProceduralSceneFile::state(dir), State::Graph);
    }

    void refusesBadTexts_data()
    {
        QTest::addColumn<QByteArray>("texts");
        QTest::addColumn<QString>("expected");
        const auto row = [](const char *name, const QByteArray &texts, const char *expected) {
            QTest::newRow(name) << texts << QString::fromUtf8(expected);
        };
        const auto entry = [](const QByteArray &fields) { return R"({"t": {"text": "a", )" + fields + "}}"; };
        row("a list", "[]", "must be an object");
        row("not an entry", R"({"t": "a"})", "not an object");
        row("no name", R"({"": {"text": "a"}})", "name");
        row("no text", R"({"t": {}})", "\"text\"");
        row("a number for text", R"({"t": {"text": 3}})", "\"text\"");
        row("too long", "{\"t\": {\"text\": \"" + QByteArray(501, 'a') + "\"}}", "500 characters");
        row("control characters", R"({"t": {"text": "a\u0007"}})", "control");
        row("empty font", entry(R"("font": " ")"), "font");
        row("long font", entry("\"font\": \"" + QByteArray(101, 'f') + "\""), "font");
        row("weight", entry(R"("weight": 1001)"), "weight");
        row("fraction of a weight", entry(R"("weight": 400.5)"), "weight");
        row("italic", entry(R"("italic": 1)"), "italic");
        row("size 0", entry(R"("size": 0)"), "size");
        row("huge size", entry(R"("size": 1e300)"), "size");
        row("size as text", entry(R"("size": "9")"), "size");
        row("depth", entry(R"("depth": -1)"), "depth");
        row("bevel", entry(R"("bevel": 201)"), "bevel");
        row("segments", entry(R"("bevelSegments": 9)"), "bevelSegments");
        row("alignment", entry(R"("align": "justify")"), "align");
        QByteArray many = "{";
        for (int i = 0; i < 17; ++i)
            many += (i ? "," : "") + QByteArray("\"t") + QByteArray::number(i) + "\": {\"text\": \"a\"}";
        row("too many", many + "}", "16 texts");
    }

    void refusesBadTexts()
    {
        QFETCH(QByteArray, texts);
        QFETCH(QString, expected);
        QTemporaryDir tmp;
        makePackage(tmp.path(), textManifest(texts));
        QString error;
        QVERIFY(!ProceduralPackageLoader::loadPackage(tmp.path(), &error).valid);
        QVERIFY2(error.contains(expected), qPrintable(error));
    }

    void textsKeyTheAssetsAndNotTheScript()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/p";
        const auto pkg = textPackage(dir, R"({"t": {"text": "Ab", "unknownKey": 1}})");
        QVERIFY(pkg.valid);
        QCOMPARE(pkg.texts.size(), 1);
        QCOMPARE(pkg.texts.first().font, QString("Inter"));
        QCOMPARE(pkg.texts.first().size, 200.0);
        QVERIFY(!pkg.assetHash.isEmpty());
        const auto edited = ProceduralPackageLoader::loadPackage(dir, nullptr, {{}, "-- edited"});
        QCOMPARE(edited.assetHash, pkg.assetHash);
        QCOMPARE(drift::proceduralAssetSet(edited), drift::proceduralAssetSet(pkg));
        const auto other = textPackage(dir, R"({"t": {"text": "Ac"}})");
        QVERIFY(other.assetHash != pkg.assetHash);
    }

    void textBecomesMeshesInPixels()
    {
#ifndef DRIFT_WITH_SKIA
        QSKIP("built without Skia");
#endif
        QTemporaryDir tmp;
        const auto pkg = textPackage(tmp.path(), R"({
            "solid": {"text": "HI", "size": 200, "depth": 40, "bevel": 4},
            "flat": {"text": "HI", "size": 200, "depth": 40, "bevel": 0},
            "double": {"text": "HI", "size": 400, "depth": 40, "bevel": 0},
            "blank": {"text": " "}
        })", "for _, p in ipairs(geo.text('solid')) do scene:add(p.mesh, 'main', {tint = p.role == 'side'}) end");
        const auto set = drift::proceduralAssetSet(pkg);
        QVERIFY(set);
        const auto &solid = set->texts.at("solid");
        QCOMPARE(rolesOf(solid), (QStringList{"front", "side", "bevel"}));
        QCOMPARE(rolesOf(set->texts.at("flat")), (QStringList{"front", "side"}));

        const Box box = boundsOf(solid);
        QVERIFY2(box.size(1) > 120 && box.size(1) < 180, qPrintable(QString::number(box.size(1))));
        QVERIFY(box.size(0) > 100 && box.size(0) < 300);
        QCOMPARE(box.size(2), 40.f);
        for (int axis = 0; axis < 3; ++axis)
            QVERIFY(std::abs(box.min[axis] + box.max[axis]) < 0.01f);
        QVERIFY(std::abs(boundsOf(set->texts.at("double")).size(1) - 2 * boundsOf(set->texts.at("flat")).size(1)) < 1.f);
        // The front face looks at the viewer, at -z.
        const auto &front = *solid.front().mesh;
        float nearest = 0, toward = 0;
        for (std::size_t i = 0; i < front.vertexCount(); ++i) {
            if (front.position[i * 3 + 2] < nearest) {
                nearest = front.position[i * 3 + 2];
                toward = front.normal[i * 3 + 2];
            }
        }
        QCOMPARE(nearest, -20.f);
        QCOMPARE(toward, -1.f);

        const auto scene = evaluated(pkg);
        QVERIFY2(scene.ok(), scene.errors.empty() ? "" : scene.errors.front().c_str());
        QCOMPARE(scene.meshes.size(), std::size_t(3));
        QCOMPARE(set->textErrors.at("blank"), std::string("no outlines to extrude"));
    }

    void alignedLinesShareAnEdge()
    {
#ifndef DRIFT_WITH_SKIA
        QSKIP("built without Skia");
#endif
        // How far the short first line's middle is from the block's, the long line being the wider.
        const auto offset = [](const char *align) {
            QTemporaryDir tmp;
            const auto pkg = textPackage(tmp.path(), "{\"t\": {\"text\": \"I\\nHHHHHH\", \"bevel\": 0, \"align\": \""
                                                             + QByteArray(align) + "\"}}");
            const auto parts = drift::proceduralAssetSet(pkg)->texts.at("t");
            Box first;
            const auto &front = *parts.front().mesh;
            for (std::size_t i = 0; i < front.vertexCount(); ++i)
                if (front.position[i * 3 + 1] < 0)
                    first.add(&front.position[i * 3]);
            const float half = boundsOf(parts).size(0) / 2;
            return std::array<float, 2>{first.min[0] + half, half - first.max[0]}; // margins left and right
        };
        const auto left = offset("left"), center = offset("center"), right = offset("right");
        QVERIFY2(left[0] < 15 && left[1] > 200, qPrintable(QString("%1 %2").arg(left[0]).arg(left[1])));
        QVERIFY2(right[1] < 15 && right[0] > 200, qPrintable(QString("%1 %2").arg(right[0]).arg(right[1])));
        QVERIFY2(std::abs(center[0] - center[1]) < 10, qPrintable(QString("%1 %2").arg(center[0]).arg(center[1])));
    }

    void missingFontDrawsAnotherAndSaysSo()
    {
#ifndef DRIFT_WITH_SKIA
        QSKIP("built without Skia");
#endif
        QTemporaryDir tmp;
        const auto pkg = textPackage(tmp.path(), R"({"t": {"text": "Ab", "font": "No Such Family 7f3a"}})");
        QVERIFY(!drift::proceduralAssetSet(pkg)->texts.at("t").empty());
        QVERIFY(drift::proceduralAssetErrors(pkg).isEmpty());
        const QStringList warnings = drift::proceduralAssetWarnings(pkg);
        QCOMPARE(warnings.size(), 1);
        QVERIFY2(warnings.first().contains("No Such Family 7f3a") && warnings.first().contains("not installed"),
                 qPrintable(warnings.first()));
    }

    void aFontThatArrivesIsUsed()
    {
#ifndef DRIFT_WITH_SKIA
        QSKIP("built without Skia");
#endif
        QTemporaryDir tmp, none;
        const auto restore = qScopeGuard([] { reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)}); });
        reloadFontCatalog({none.path()});
        const auto pkg = textPackage(tmp.path(), R"({"t": {"text": "Drift", "font": "Anton", "weight": 400}})");
        const auto before = drift::proceduralAssetSet(pkg);
        const auto eval = drift::procedural3d::makeEvalRequest(pkg, {}, 0, 30, {320, 180}, {}, 0, false);
        if (drift::proceduralAssetWarnings(pkg).isEmpty())
            QSKIP("Anton is installed on this system");
        reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
        QVERIFY(drift::proceduralAssetWarnings(pkg).isEmpty());
        QVERIFY(boundsOf(drift::proceduralAssetSet(pkg)->texts.at("t")).size(0) != boundsOf(before->texts.at("t")).size(0));
        QVERIFY(drift::procedural3d::makeEvalRequest(pkg, {}, 0, 30, {320, 180}, {}, 0, false).sourceHash != eval.sourceHash);
    }

    void textErrorsReachTheScript()
    {
        QTemporaryDir tmp;
        auto pkg = textPackage(tmp.path(), R"({"t": {"text": "a"}})", "geo.text('other')");
        auto scene = evaluated(pkg);
        QVERIFY(!scene.ok());
        QVERIFY2(scene.errors.front().find("unknown text 'other' (the manifest's texts are: t)") != std::string::npos,
                 scene.errors.front().c_str());
#ifndef DRIFT_WITH_SKIA
        pkg = textPackage(tmp.path(), R"({"t": {"text": "a"}})", "geo.text('t')");
        scene = evaluated(pkg);
        QVERIFY(!scene.ok());
        QVERIFY(scene.errors.front().find("text needs a build with Skia") != std::string::npos);
#else
        // Over the package's own vertex limit.
        makePackage(tmp.path(), R"({"id": "test.title", "maxVertices": 500, "texts": {"t": {"text": "Hello"}}})");
        writeFile(tmp.path() + "/main.lua", "geo.text('t')");
        pkg = load(tmp.path());
        scene = evaluated(pkg);
        QVERIFY(!scene.ok());
        QVERIFY2(scene.errors.front().find("geo.text: 't': the texts exceed the vertex limit (500)") != std::string::npos,
                 scene.errors.front().c_str());
#endif
    }

    // The graph's manifest entry is what the loader reads and geo.text finds.
    void textNodeRuns()
    {
#ifndef DRIFT_WITH_SKIA
        QSKIP("built without Skia");
#endif
        using drift::scenegraph::SceneOp;
        SceneOp add, wire;
        add.kind = SceneOp::Kind::Add;
        add.type = "text";
        add.node = "title";
        wire.kind = SceneOp::Kind::Connect;
        wire.from = "title.geometry";
        wire.to = "out.geometry";
        const auto edit = drift::scenegraph::applyOps(drift::scenegraph::emptyScene(), {add, wire});
        QVERIFY(edit.ok());
        const auto compiled = drift::scenegraph::compile(edit.doc, {});
        QVERIFY(compiled.ok());
        QTemporaryDir tmp;
        const auto pkg = textPackage(tmp.path(), QJsonDocument(compiled.texts).toJson(), compiled.lua);
        const auto scene = evaluated(pkg);
        QVERIFY2(scene.ok(), scene.errors.empty() ? "" : scene.errors.front().c_str());
        QCOMPARE(scene.meshes.size(), std::size_t(3));
    }

    void costOfATitle()
    {
#ifndef DRIFT_WITH_SKIA
        QSKIP("built without Skia");
#endif
        QTemporaryDir tmp;
        QElapsedTimer timer;
        // The first layout of the process loads the fonts.
        drift::proceduralAssetSet(textPackage(tmp.path() + "/warm", R"({"t": {"text": "x"}})"));
        const auto pkg = textPackage(tmp.path() + "/p", R"({"t": {"text": "Summer in the Mountains"}})",
                                     "for _, p in ipairs(geo.text('t')) do scene:add(p.mesh, 'main') end");
        timer.start();
        const auto set = drift::proceduralAssetSet(pkg);
        const double build = double(timer.nsecsElapsed()) / 1e6;
        timer.start();
        for (int i = 0; i < 1000; ++i)
            drift::proceduralAssetSet(pkg);
        const double cached = double(timer.nsecsElapsed()) / 1e9 * 1000;
        timer.start();
        const auto scene = evaluated(pkg);
        const double run = double(timer.nsecsElapsed()) / 1e6;
        std::size_t vertices = 0, triangles = 0;
        for (const auto &part : set->texts.at("t")) {
            vertices += part.mesh->vertexCount();
            triangles += part.mesh->indices.size() / 3;
        }
        qInfo("title: build %.1f ms, cached lookup %.1f us, script %.2f ms, %zu vertices, %zu triangles", build, cached, run,
              vertices, triangles);
        QVERIFY(scene.ok());
    }

    void catalogScansAndReloads()
    {
        QTemporaryDir tmp;
        makePackage(tmp.path() + "/a");
        makePackage(tmp.path() + "/broken");
        QFile::remove(tmp.path() + "/broken/main.lua");
        reloadProceduralCatalog({tmp.path()});
        QCOMPARE(proceduralIds(), QStringList{"test.waves"});
        QVERIFY(hasProcedural("test.waves"));
        QCOMPARE(proceduralForId("test.waves").displayName, QString("Waves"));
        QVERIFY(!proceduralForId("nope").valid);

        QTemporaryDir empty;
        reloadProceduralCatalog({empty.path()});
        QVERIFY(proceduralCatalog().isEmpty());
    }
};

// A GUI application: laying out text registers fonts with QFontDatabase.
QTEST_MAIN(TstProceduralPackages)
#include "tst_proceduralpackages.moc"
