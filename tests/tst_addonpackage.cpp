#include "engine/addons/AddonPackage.h"
#include "engine/addons/AddonRegistry.h"
#include "engine/packages/GpuPackageParse.h"
#include "engine/packages/audio/AudioEffectCatalog.h"
#include "engine/packages/effects/EffectPackageLoader.h"
#include "engine/addons/PackageSearchPaths.h"
#include "engine/audio/dsp/AudioEffectRack.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include <QScopeGuard>

#include <cmath>

using namespace drift::addon;

template <typename T>
static QByteArray why(const Expected<T> &result)
{
    return result ? QByteArray() : result.error().toLocal8Bit();
}

// The fixture is a real package signed with the production key (tests/data/, built by the
// packer in the drift-addons repo). Damaged variants are produced by mutating bytes, so the
// tests exercise the actual trust root rather than a test-only key.

namespace {

std::vector<GpuPackageParse::ParamDoc> paramDocs(const QByteArray &array)
{
    const auto doc = GpuPackageParse::parseManifest(R"({"parameters":)" + array + "}");
    return doc ? doc->parameters : std::vector<GpuPackageParse::ParamDoc>();
}

} // namespace

class TestAddonPackage : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void readsManifestWithoutVerifying();
    void installsAndVerifies();
    void rejectsTamperedPayload();
    void rejectsTamperedSignature();
    void rejectsTruncatedFile();
    void rejectsBadMagic();
    void leavesNoStagingBehindOnFailure();
    void reportsCancellation();
    void installedAddonOutranksBundledContent();
    void installsForgeAudioEffectPackage();
    void installsForgeAudioGraphPackage();
    void parsesForgeInputFixtures();
    void refusesUnknownNextFeature();
    void parsesNewParamTypeDefaults();
    void refusesAudioScalarCollision();
    void refusesReservedSamplerName();
    void writesUserPackageThatInstalls();
    void writesUserAnimationPackageThatInstalls();
    void classifiesSignatures();
    void installsUnverifiedWhenAllowed();
    void parsesFolderManifest();

private:
    // Copy the fixture and flip one byte at `offset` (negative counts back from the end).
    QString corruptedCopy(const QString &name, qint64 offset) const;
    // Installs a Forge fixture and returns its effect folder. The fixtures target Drift 0.9.0, which
    // this build predates, so the copy's minAppVersion is lowered and the copy re-sealed. A user
    // container has no signature, only the digest of everything before it, so the re-seal is exact.
    void installForgeEffect(const QString &name, QString *packageDir);

    QString m_fixture;
    QTemporaryDir m_tmp;
};

void TestAddonPackage::initTestCase()
{
    m_fixture = QStringLiteral(DRIFT_TEST_DATA_DIR "/test.fixture-1.2.3.driftpkg");
    QVERIFY2(QFile::exists(m_fixture), qPrintable(m_fixture));
    QVERIFY(m_tmp.isValid());
}

namespace {

void writeText(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (file.open(QIODevice::WriteOnly))
        file.write(text);
}

} // namespace

void TestAddonPackage::installForgeEffect(const QString &name, QString *packageDir)
{
    QFile source(QStringLiteral(DRIFT_TEST_DATA_DIR "/") + name + QStringLiteral(".driftfx"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    QByteArray bytes = source.readAll();
    bytes.replace(R"("minAppVersion":"0.9.0")", R"("minAppVersion":"0.8.0")");
    bytes.chop(32);
    bytes.append(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256));

    const QString path = m_tmp.filePath(name + QStringLiteral(".driftfx"));
    writeText(path, bytes);
    const QString dest = m_tmp.filePath(name + QStringLiteral("-installed"));
    const auto installed = install(path, dest, {}, nullptr, Container::User);
    QVERIFY2(installed.has_value(), why(installed).constData());
    *packageDir = dest + QStringLiteral("/effects/") + name;
}

QString TestAddonPackage::corruptedCopy(const QString &name, qint64 offset) const
{
    const QString path = m_tmp.filePath(name);
    QFile::remove(path);
    if (!QFile::copy(m_fixture, path))
        return {};

    QFile file(path);
    if (!file.open(QIODevice::ReadWrite))
        return {};
    const qint64 pos = offset < 0 ? file.size() + offset : offset;
    file.seek(pos);
    char byte = 0;
    file.read(&byte, 1);
    byte = char(byte ^ 0xff);
    file.seek(pos);
    file.write(&byte, 1);
    file.close();
    return path;
}

void TestAddonPackage::readsManifestWithoutVerifying()
{
    const auto info = readManifest(m_fixture);
    QVERIFY2(info.has_value(), why(info).constData());
    QCOMPARE(info->id, QStringLiteral("test.fixture"));
    QCOMPARE(info->version, QStringLiteral("1.2.3"));
    QCOMPARE(info->provides.size(), 1);
    QCOMPARE(info->provides.first().kind, QStringLiteral("fonts"));
    QCOMPARE(info->provides.first().root, QStringLiteral("fonts"));
    QCOMPARE(info->files.size(), 3);
}

// tests/data/forge_fixture_echo.driftfx was exported by Drift Forge's audio editor, so this is the
// contract between the two repos: the user layout check, the install, and the audio catalog.
void TestAddonPackage::installsForgeAudioGraphPackage()
{
    // Exported by Drift Forge (scripts/make-drift-fixtures.ts): a filter swept by an LFO and followed
    // by an envelope, then a blend into a convolution room (its IR shipped in the package) and a
    // delay with a slider-bound footswitch.
    const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/forge_fixture_rack.driftfx");
    const auto manifest = readManifest(path, Container::User);
    QVERIFY2(manifest.has_value(), why(manifest).constData());
    QCOMPARE(manifest->minAppVersion, QStringLiteral("0.8.0"));

    const QString dest = m_tmp.filePath(QStringLiteral("forge-graph"));
    PackageInfo info;
    const auto installed = install(path, dest, {}, &info, Container::User);
    QVERIFY2(installed.has_value(), why(installed).constData());
    const QString root = dest + QStringLiteral("/audio-effects");
    QVERIFY(QFile::exists(root + QStringLiteral("/forge_fixture_rack/ir/room.wav")));

    reloadAudioEffectCatalog({root});
    const auto restore = qScopeGuard([] { reloadAudioEffectCatalog(); });
    const AudioEffectEntry *entry = audioEffectDefForId(QStringLiteral("forge_fixture_rack"));
    QVERIFY(entry);
    QCOMPARE(entry->processorId, QStringLiteral("graph"));
    QVERIFY(entry->graph);
    QCOMPARE(entry->graph->chain.size(), size_t(2));
    QCOMPARE(entry->graph->modulators.size(), size_t(2));
    const auto &lane = entry->graph->chain[1].lanes[1];
    QCOMPARE(lane.front().type, std::string("convolution"));
    QVERIFY(lane.front().ir && lane.front().ir->frames > 30000);
    QVERIFY(entry->prerollMs >= 700); // the room's tail, measured by Drift itself

    QStringList keys;
    for (const drift::EffectParamSpec &p : entry->parameters)
        keys << p.key;
    QCOMPARE(keys, (QStringList{QStringLiteral("tone"), QStringLiteral("space"), QStringLiteral("echo_off")}));

    // And it plays: through the same rack the mixer uses, loud enough to hear and never broken.
    drift::Effect effect;
    effect.catalogId = entry->id;
    const QVector<drift::AudioEffectSpec> specs = audioEffectSpecsFor({effect});
    drift::AudioEffectRack rack;
    QVERIFY(rack.configure(specs, 48000));
    rack.reset(0);
    QVector<float> audio(48000 * 2);
    for (int i = 0; i < 48000; ++i)
        audio[i * 2] = audio[i * 2 + 1] = 0.4f * float(std::sin(2.0 * M_PI * 440.0 * i / 48000.0));
    rack.process(audio.data(), 48000, 0);
    float peak = 0.0f;
    for (float v : audio) {
        QVERIFY(std::isfinite(v));
        peak = std::max(peak, std::abs(v));
    }
    QVERIFY2(peak > 0.01f, qPrintable(QString::number(peak)));
}

void TestAddonPackage::installsForgeAudioEffectPackage()
{
    const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/forge_fixture_echo.driftfx");
    const auto manifest = readManifest(path, Container::User);
    QVERIFY2(manifest.has_value(), why(manifest).constData());
    QCOMPARE(manifest->provides.size(), 1);
    QCOMPARE(manifest->provides.first().kind, QStringLiteral("audio-effects"));

    const QString dest = m_tmp.filePath(QStringLiteral("forge-audio"));
    PackageInfo info;
    const auto installed = install(path, dest, {}, &info, Container::User);
    QVERIFY2(installed.has_value(), why(installed).constData());
    const QString root = dest + QStringLiteral("/audio-effects");
    QVERIFY(QFile::exists(root + QStringLiteral("/forge_fixture_echo/audio-effect.json")));

    reloadAudioEffectCatalog({root});
    const AudioEffectEntry *entry = audioEffectDefForId(QStringLiteral("forge_fixture_echo"));
    QVERIFY(entry);
    QCOMPARE(entry->processorId, QStringLiteral("echo"));
    QCOMPARE(entry->parameters.first().defaultValue, 120.0);
    reloadAudioEffectCatalog();
}

void TestAddonPackage::writesUserPackageThatInstalls()
{
    const QString src = m_tmp.filePath(QStringLiteral("authored/tint"));
    QVERIFY(QDir().mkpath(src + QStringLiteral("/sub")));
    const QByteArray json = R"({"id":"user.tint","backend":"gpu"})";
    const QByteArray frag = "void main() {}\n";
    QFile a(src + QStringLiteral("/effect.json"));
    QVERIFY(a.open(QIODevice::WriteOnly));
    a.write(json);
    a.close();
    QFile b(src + QStringLiteral("/sub/main.frag"));
    QVERIFY(b.open(QIODevice::WriteOnly));
    b.write(frag);
    b.close();

    const QString out = m_tmp.filePath(QStringLiteral("tint.driftfx"));
    const auto written = writeUserPackage(src, QStringLiteral("effects"),
                                          QJsonObject{{QStringLiteral("id"), QStringLiteral("user.tint")},
                                                      {QStringLiteral("name"), QStringLiteral("Tint")},
                                                      {QStringLiteral("version"), QStringLiteral("1.0.0")}},
                                          out);
    QVERIFY2(written.has_value(), why(written).constData());
    QVERIFY(!QFile::exists(out + QStringLiteral(".partial")));

    const auto manifest = readManifest(out, Container::User);
    QVERIFY2(manifest.has_value(), why(manifest).constData());
    QCOMPARE(manifest->id, QStringLiteral("user.tint"));
    QCOMPARE(manifest->files.size(), 2);

    const QString dest = m_tmp.filePath(QStringLiteral("authored-install"));
    const auto installedPackage = install(out, dest, {}, nullptr, Container::User);
    QVERIFY2(installedPackage.has_value(), why(installedPackage).constData());
    QFile installed(dest + QStringLiteral("/effects/tint/sub/main.frag"));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), frag);
}

void TestAddonPackage::writesUserAnimationPackageThatInstalls()
{
    const QString src = m_tmp.filePath(QStringLiteral("authored/slide"));
    QVERIFY(QDir().mkpath(src));
    writeText(src + QStringLiteral("/animation.json"), R"({"id":"user.slide","backend":"gpu"})");
    writeText(src + QStringLiteral("/main.frag"), "void main() {}\n");

    const QString out = m_tmp.filePath(QStringLiteral("slide.driftfx"));
    const auto written = writeUserPackage(src, QStringLiteral("animations"),
                                          QJsonObject{{QStringLiteral("id"), QStringLiteral("user.slide")},
                                                      {QStringLiteral("name"), QStringLiteral("Slide")},
                                                      {QStringLiteral("version"), QStringLiteral("1.0.0")}},
                                          out);
    QVERIFY2(written.has_value(), why(written).constData());
    const auto manifest = readManifest(out, Container::User);
    QVERIFY2(manifest.has_value(), why(manifest).constData());
    QCOMPARE(manifest->provides.size(), 1);
    QCOMPARE(manifest->provides.first().kind, QStringLiteral("animations"));

    const QString dest = m_tmp.filePath(QStringLiteral("authored-anim-install"));
    const auto installed = install(out, dest, {}, nullptr, Container::User);
    QVERIFY2(installed.has_value(), why(installed).constData());
    QVERIFY(QFile::exists(dest + QStringLiteral("/animations/slide/animation.json")));
}

void TestAddonPackage::classifiesSignatures()
{
    const auto official = checkSignature(m_fixture);
    QVERIFY2(official.has_value(), why(official).constData());
    QCOMPARE(*official, SignatureCheck::Official);

    const QString sig = corruptedCopy(QStringLiteral("classify-sig.driftpkg"), -8);
    const auto unverified = checkSignature(sig);
    QVERIFY2(unverified.has_value(), why(unverified).constData());
    QCOMPARE(*unverified, SignatureCheck::Unverified);

    const QString payload = corruptedCopy(QStringLiteral("classify-payload.driftpkg"), -160);
    const auto corrupt = checkSignature(payload);
    QVERIFY(!corrupt);
    QVERIFY(!corrupt.error().isEmpty());
}

void TestAddonPackage::installsUnverifiedWhenAllowed()
{
    const QString sig = corruptedCopy(QStringLiteral("allowed-sig.driftpkg"), -8);
    const QString dest = m_tmp.filePath(QStringLiteral("allowed-sig"));
    const auto unverified = install(sig, dest, {}, nullptr, Container::Signed, false);
    QVERIFY2(unverified.has_value(), why(unverified).constData());
    QVERIFY(QFile::exists(dest + QStringLiteral("/fonts/testfamily/family.json")));

    // Lifting the signature requirement must not lift the content checks.
    const QString payload = corruptedCopy(QStringLiteral("allowed-payload.driftpkg"), -160);
    QVERIFY(!install(payload, m_tmp.filePath(QStringLiteral("allowed-payload")), {}, nullptr,
                     Container::Signed, false));
}

void TestAddonPackage::parsesFolderManifest()
{
    const auto info = parseFolderManifest(
        R"({"schema":1,"id":"my.fonts","version":"1.0.0","provides":[{"kind":"fonts","root":"fonts"}]})");
    QVERIFY2(info.has_value(), why(info).constData());
    QCOMPARE(info->id, QStringLiteral("my.fonts"));
    QVERIFY(info->files.isEmpty());
    QVERIFY(!hasNativeCode(*info));

    QVERIFY(!parseFolderManifest(
        R"({"schema":1,"id":"../escape","version":"1.0.0","provides":[{"kind":"fonts","root":"fonts"}]})"));
    QVERIFY(!parseFolderManifest(
        R"({"schema":1,"id":"a/b","version":"1.0.0","provides":[{"kind":"fonts","root":"fonts"}]})"));
}

void TestAddonPackage::installsAndVerifies()
{
    const QString dest = m_tmp.filePath(QStringLiteral("install"));
    PackageInfo info;
    const auto installed = install(m_fixture, dest, {}, &info);
    QVERIFY2(installed.has_value(), why(installed).constData());

    QCOMPARE(info.id, QStringLiteral("test.fixture"));
    QVERIFY(QFile::exists(dest + QStringLiteral("/fonts/testfamily/family.json")));
    QVERIFY(QFile::exists(dest + QStringLiteral("/fonts/testfamily/Test-Regular.ttf")));
    QVERIFY(!QDir(dest + QStringLiteral(".partial")).exists());

    QFile family(dest + QStringLiteral("/fonts/testfamily/family.json"));
    QVERIFY(family.open(QIODevice::ReadOnly));
    QCOMPARE(family.readAll(), QByteArray(R"({"id":"testfamily","family":"Test Family"})"));
    // Closed before reinstalling: Windows refuses to unlink an open file, so holding this handle
    // failed the reinstall below in removeRecursively() rather than in anything it means to test.
    family.close();

    // Installing again over an existing directory must succeed, not trip over the leftovers.
    const auto reinstalled = install(m_fixture, dest, {}, &info);
    QVERIFY2(reinstalled.has_value(), why(reinstalled).constData());
}

void TestAddonPackage::rejectsTamperedPayload()
{
    // Well inside the zstd frame: the per-file hash or the frame checksum must catch it, and
    // either way the signature over the whole prefix no longer matches.
    const QString path = corruptedCopy(QStringLiteral("payload.driftpkg"), -160);
    QVERIFY(!path.isEmpty());

    const auto result = install(path, m_tmp.filePath(QStringLiteral("bad-payload")), {}, nullptr);
    QVERIFY(!result);
    QVERIFY(!result.error().isEmpty());
}

void TestAddonPackage::rejectsTamperedSignature()
{
    const QString path = corruptedCopy(QStringLiteral("sig.driftpkg"), -8);
    QVERIFY(!path.isEmpty());

    const auto result = install(path, m_tmp.filePath(QStringLiteral("bad-sig")), {}, nullptr);
    QVERIFY(!result);
    QVERIFY2(result.error().contains(QStringLiteral("signature")), qPrintable(result.error()));
}

void TestAddonPackage::rejectsTruncatedFile()
{
    const QString path = m_tmp.filePath(QStringLiteral("short.driftpkg"));
    QVERIFY(QFile::copy(m_fixture, path));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadWrite));
    QVERIFY(file.resize(file.size() - 40));
    file.close();

    const auto result = install(path, m_tmp.filePath(QStringLiteral("truncated")), {}, nullptr);
    QVERIFY(!result);
    QVERIFY(!result.error().isEmpty());
}

void TestAddonPackage::rejectsBadMagic()
{
    const QString path = corruptedCopy(QStringLiteral("magic.driftpkg"), 2);
    QVERIFY(!path.isEmpty());

    const auto result = readManifest(path);
    QVERIFY(!result.has_value());
    QVERIFY2(result.error().contains(QStringLiteral("magic")), qPrintable(result.error()));
}

void TestAddonPackage::leavesNoStagingBehindOnFailure()
{
    const QString path = corruptedCopy(QStringLiteral("staging.driftpkg"), -8);
    QVERIFY(!path.isEmpty());
    const QString dest = m_tmp.filePath(QStringLiteral("staging-dest"));

    QVERIFY(!install(path, dest, {}, nullptr));
    QVERIFY(!QDir(dest).exists());
    QVERIFY(!QDir(dest + QStringLiteral(".partial")).exists());
}

void TestAddonPackage::reportsCancellation()
{
    const QString dest = m_tmp.filePath(QStringLiteral("cancelled"));
    const auto result = install(m_fixture, dest, [](qint64, qint64) { return false; }, nullptr);
    QVERIFY(!result);
    QCOMPARE(result.error(), QStringLiteral("cancelled"));
    QVERIFY(!QDir(dest).exists());
    QVERIFY(!QDir(dest + QStringLiteral(".partial")).exists());
}

// Effects and transitions ship with the build *and* exist as addons, so that a shader fix can be
// pushed without an app release. That only works if an installed package outranks the bundled one
// of the same id, and the catalogs resolve duplicates first-root-wins — so the ordering here is
// load-bearing, not cosmetic.
void TestAddonPackage::installedAddonOutranksBundledContent()
{
    QStandardPaths::setTestModeEnabled(true);
    auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    const QString installDir = drift::addon::addonInstallDir(QStringLiteral("test.fixture"));
    QDir(installDir).removeRecursively();

    PackageInfo info;
    const auto installed = install(m_fixture, installDir, {}, &info);
    QVERIFY2(installed.has_value(), why(installed).constData());
    const auto recorded = recordInstalledAddon(info);
    QVERIFY2(recorded.has_value(), why(recorded).constData());
    reloadAddonRegistry();

    const QStringList roots = PackageSearchPaths::defaultSearchPaths(
        QStringLiteral("DRIFT_UNSET_FOR_TEST"), QStringLiteral("fonts"), QStringLiteral("fonts"));

    const QString addonRoot = QDir(installDir).filePath(QStringLiteral("fonts"));
    const QString bundledRoot =
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("fonts"));

    QVERIFY2(roots.contains(addonRoot), qPrintable(roots.join(QStringLiteral(" | "))));
    QVERIFY2(roots.contains(bundledRoot), qPrintable(roots.join(QStringLiteral(" | "))));
    QVERIFY2(roots.indexOf(addonRoot) < roots.indexOf(bundledRoot),
             qPrintable(QStringLiteral("addon must outrank bundled: %1")
                            .arg(roots.join(QStringLiteral(" | ")))));

    const auto forgotten = forgetInstalledAddon(QStringLiteral("test.fixture"));
    QVERIFY2(forgotten.has_value(), why(forgotten).constData());
    QDir(installDir).removeRecursively();
    reloadAddonRegistry();
}

// Each Forge fixture is an effect exported with one kind of input block. They prove the parser
// accepts what Forge writes, and that the masks/depth/face requirements come through.
void TestAddonPackage::parsesForgeInputFixtures()
{
    struct Case
    {
        QString name;
        QStringList params; // "identifier:type"
        bool needsMask;
        bool needsDepth;
        bool needsFace;
    };
    const QList<Case> cases{
        {QStringLiteral("forge_fixture_track_matte"),
         {QStringLiteral("otherClip:track"), QStringLiteral("trackMask:trackMask")}, false, false, false},
        {QStringLiteral("forge_fixture_audio_bars"), {QStringLiteral("audio:audio")}, false, false, false},
        {QStringLiteral("forge_fixture_depth_mask"), {}, true, true, false},
        {QStringLiteral("forge_fixture_face"), {QStringLiteral("faceIndex:float")}, false, false, true},
    };
    for (const Case &c : cases) {
        QString dir;
        installForgeEffect(c.name, &dir);
        QVERIFY(!dir.isEmpty());

        QString error;
        const EffectPresetEntry entry = EffectPackageLoader::loadPackage(dir, &error);
        QVERIFY2(error.isEmpty(), qPrintable(c.name + QStringLiteral(": ") + error));
        QVERIFY(entry.isGpu);

        QStringList params;
        for (const drift::EffectParamSpec &spec : entry.meta.parameters)
            params << spec.key + QLatin1Char(':') + spec.typeName();
        QCOMPARE(params, c.params);
        QCOMPARE(entry.needsMask, c.needsMask);
        QCOMPARE(entry.needsDepth, c.needsDepth);
        QCOMPARE(entry.needsFace, c.needsFace);
    }
}

void TestAddonPackage::refusesUnknownNextFeature()
{
    const QString dir = m_tmp.filePath(QStringLiteral("hologram"));
    writeText(dir + QStringLiteral("/effect.json"),
              R"({"id":"hologram","backend":"compositor","nextFeatures":["param:int","param:hologram"]})");

    QString error;
    EffectPackageLoader::loadPackage(dir, &error);
    QVERIFY2(error.contains(QLatin1String("param:hologram")), qPrintable(error));
    QVERIFY2(error.contains(QLatin1String("needs a newer Drift")), qPrintable(error));
}

void TestAddonPackage::parsesNewParamTypeDefaults()
{
    const QString dir = m_tmp.filePath(QStringLiteral("inputs"));
    writeText(dir + QStringLiteral("/pic.png"), "png");

    const auto params = paramDocs(R"([
        {"identifier":"seed","type":"seed","defaultValue":42},
        {"identifier":"box","type":"region","shape":"ellipse","defaultValue":[0.1,0.2,0.3,0.4]},
        {"identifier":"pic","type":"image","defaultValue":"pic.png"},
        {"identifier":"grad","type":"gradient","defaultValue":[
            {"position":1,"color":"#00ff0080"},{"position":0,"color":"#ff0000"}]},
        {"identifier":"curve","type":"curve","defaultValue":[{"x":0,"y":0,"ease":"smooth"},{"x":1,"y":1}]},
        {"identifier":"src","type":"track"},
        {"identifier":"mask","type":"trackMask"},
        {"identifier":"sound","type":"audio"}
    ])");
    QCOMPARE(params.size(), size_t(8));
    QList<drift::EffectParamSpec> specs;
    const auto parsed = GpuPackageParse::parseParameters(params, &specs, true, dir);
    QVERIFY2(parsed.has_value(), why(parsed).constData());
    QCOMPARE(specs.size(), 8);

    QMap<QString, QVariant> values;
    for (const drift::EffectParamSpec &spec : std::as_const(specs))
        spec.insertDefault(values);

    QCOMPARE(specs.at(0).typeName(), QStringLiteral("seed"));
    QCOMPARE(values.value(QStringLiteral("seed")).toDouble(), 42.0);

    QCOMPARE(specs.at(1).typeName(), QStringLiteral("region"));
    QCOMPARE(specs.at(1).regionShape, QStringLiteral("ellipse"));
    QCOMPARE(values.value(QStringLiteral("box.x")).toDouble(), 0.1);
    QCOMPARE(values.value(QStringLiteral("box.y")).toDouble(), 0.2);
    QCOMPARE(values.value(QStringLiteral("box.w")).toDouble(), 0.3);
    QCOMPARE(values.value(QStringLiteral("box.h")).toDouble(), 0.4);
    QVERIFY(!values.contains(QStringLiteral("box")));

    QCOMPARE(specs.at(2).defaultString, QDir(dir).filePath(QStringLiteral("pic.png")));
    QCOMPARE(values.value(QStringLiteral("pic")).toString(), QDir(dir).filePath(QStringLiteral("pic.png")));

    const QJsonArray stops = QJsonDocument::fromJson(specs.at(3).defaultString.toUtf8()).array();
    QCOMPARE(stops.size(), 2);
    QCOMPARE(stops.at(0).toObject().value(QStringLiteral("position")).toDouble(), 1.0);
    QCOMPARE(stops.at(0).toObject().value(QStringLiteral("color")).toString(), QStringLiteral("#00ff0080"));
    QCOMPARE(stops.at(1).toObject().value(QStringLiteral("color")).toString(), QStringLiteral("#ff0000ff"));

    const QJsonArray keys = QJsonDocument::fromJson(specs.at(4).defaultString.toUtf8()).array();
    QCOMPARE(keys.size(), 2);
    QCOMPARE(keys.at(0).toObject().value(QStringLiteral("ease")).toString(), QStringLiteral("smooth"));
    QCOMPARE(keys.at(1).toObject().value(QStringLiteral("ease")).toString(), QStringLiteral("linear"));

    QCOMPARE(values.value(QStringLiteral("src")).toString(), QString());
    QCOMPARE(values.value(QStringLiteral("mask")).toString(), QString());
    QCOMPARE(values.value(QStringLiteral("sound")).toString(), QString());

    QList<drift::EffectParamSpec> bad;
    const auto missingImage = GpuPackageParse::parseParameters(
        paramDocs(R"([{"identifier":"pic","type":"image","defaultValue":"nope.png"}])"),
        &bad, true, dir);
    QVERIFY(!missingImage);
    QVERIFY2(missingImage.error().contains(QLatin1String("nope.png")), qPrintable(missingImage.error()));
    const auto badShape = GpuPackageParse::parseParameters(
        paramDocs(R"([{"identifier":"box","type":"region","shape":"hexagon","defaultValue":[0,0,1,1]}])"),
        &bad, true, dir);
    QVERIFY(!badShape);
    QVERIFY2(badShape.error().contains(QLatin1String("hexagon")), qPrintable(badShape.error()));
}

void TestAddonPackage::refusesAudioScalarCollision()
{
    QList<drift::EffectParamSpec> specs;
    const auto collision = GpuPackageParse::parseParameters(
        paramDocs(R"([
            {"identifier":"beat","type":"audio"},
            {"identifier":"beat_level","type":"float"}
        ])"),
        &specs, true);
    QVERIFY(!collision);
    QVERIFY2(collision.error().contains(QLatin1String("beat_level")), qPrintable(collision.error()));

    specs.clear();
    const auto accepted = GpuPackageParse::parseParameters(
        paramDocs(R"([{"identifier":"beat","type":"audio"}])"), &specs, true);
    QVERIFY2(accepted.has_value(), why(accepted).constData());
}

void TestAddonPackage::refusesReservedSamplerName()
{
    QList<drift::EffectParamSpec> specs;
    const auto result = GpuPackageParse::parseParameters(
        paramDocs(R"([{"identifier":"u_audioBeat","type":"track"}])"),
        &specs, true);
    QVERIFY(!result);
    QVERIFY2(result.error().contains(QLatin1String("reserved")), qPrintable(result.error()));
}

QTEST_MAIN(TestAddonPackage)
#include "tst_addonpackage.moc"
