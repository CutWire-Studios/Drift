#include "engine/audio/spatial/EarLibrary.h"
#include "engine/audio/spatial/SofaFile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <thread>
#include <vector>

using namespace drift;

namespace {

// Written by tests/data/ears/make_fixtures.py: a ball with two ears.
QString fixture(const char *name) { return QStringLiteral(DRIFT_TEST_DATA_DIR "/ears/") + QLatin1String(name); }

QByteArray contents(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// How much later the left ear hears a direction, in microseconds, and by how much quieter, in dB.
struct Heard
{
    double itd;
    double ild;
};

Heard listen(const HrtfSet &set, float azimuth, float elevation = 0.0f)
{
    std::vector<float> filter(size_t(HrtfSet::taps(set.sampleRate())));
    std::array<double, 2> energy{};
    std::array<double, 2> arrival{};
    for (size_t e = 0; e < 2; ++e) {
        arrival[e] = double(set.interpolate(toCartesian({azimuth, elevation, 1.0f}),
                                            e == 0 ? HrtfSet::Ear::Left : HrtfSet::Ear::Right, filter.data()));
        for (const float tap : filter)
            energy[e] += double(tap) * double(tap);
    }
    return {(arrival[0] - arrival[1]) * 1.0e6, 10.0 * std::log10(energy[1] / energy[0])};
}

} // namespace

class TestEars : public QObject
{
    Q_OBJECT

private slots:
    void builtIn();
    void importedEars();
    void otherNotation();
    void refusesWhatItCannotUse_data();
    void refusesWhatItCannotUse();
    void survivesDamage();
    void sharedBetweenThreads();
};

void TestEars::builtIn()
{
    QTemporaryDir dir;
    EarLibrary library(dir.filePath(QStringLiteral("ears"))); // not there yet
    const QList<EarSet> sets = library.list();
    QCOMPARE(sets.size(), 6);
    QStringList ids;
    for (const EarSet &set : sets) {
        QVERIFY(set.builtin);
        ids.append(set.id);
        QVERIFY(library.contains(set.id));
        const auto loaded = library.load(set.id, 44100);
        QVERIFY(loaded);
        QCOMPARE(loaded->sampleRate(), 44100.0);
        QCOMPARE(library.load(set.id, 44100), loaded); // one for everybody
        QVERIFY(library.load(set.id, 48000) != loaded);
    }
    QCOMPARE(ids, (QStringList{"standard", "ears1", "ears2", "ears3", "ears4", "ears5"}));
    QCOMPARE(sets.at(0).name, QStringLiteral("Standard"));
    QCOMPARE(sets.at(5).name, QStringLiteral("Ears 5"));

    QVERIFY(!library.rename(QStringLiteral("ears1"), QStringLiteral("Mine")));
    QVERIFY(!library.remove(QStringLiteral("standard")));

    // Ears that are not here, whatever a project file calls them.
    for (const char *id : {"", "ears6", "custom-0123456789abcdef", "custom-../../../etc/passwd", "../x"}) {
        QVERIFY(!library.contains(QString::fromLatin1(id)));
        QCOMPARE(library.load(QString::fromLatin1(id), 48000), library.load(EarLibrary::standardId(), 48000));
    }
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("ears"))));
}

void TestEars::importedEars()
{
    QTemporaryDir dir;
    EarLibrary library(dir.path());
    quint64 revision = library.revision();
    const auto set = library.import(fixture("ball.sofa"), QStringLiteral("  My   ears "));
    QVERIFY2(set, set ? "" : qPrintable(set.error()));
    QCOMPARE(set->name, QStringLiteral("My ears"));
    QVERIFY(!set->builtin);
    QVERIFY(set->id.startsWith(QLatin1String("custom-")));
    QVERIFY(library.revision() != revision);
    QVERIFY(library.contains(set->id));
    QCOMPARE(library.list().size(), 7);
    QCOMPARE(library.list().last(), *set);

    // The ball: late on the far side by its formula, and level in front.
    const auto ears = library.load(set->id, 48000);
    QVERIFY(ears);
    QVERIFY(ears != library.load(EarLibrary::standardId(), 48000));
    for (const float azimuth : {40.0f, 60.0f, 80.0f, 140.0f}) {
        const double side = std::sin(double(azimuth) * 3.14159265358979 / 180.0);
        const double expected = 0.0875 / 343.0 * (side + std::asin(side)) * 1.0e6;
        const Heard right = listen(*ears, azimuth);
        const Heard left = listen(*ears, -azimuth);
        qInfo("%3.0f degrees: ITD %+.0f / %+.0f us, the ball's %.0f; ILD %+.1f / %+.1f dB", double(azimuth), right.itd,
              left.itd, expected, right.ild, left.ild);
        QVERIFY(std::abs(right.itd - expected) < 30.0 && std::abs(left.itd + expected) < 30.0);
        QVERIFY(right.ild > 1.0 && left.ild < -1.0);
    }
    // Its left ear is a little duller than its right one, and stays so.
    QVERIFY(listen(*ears, 0.0f).ild > 0.05);

    // Under the same id again, with a new name, and from the disk.
    const auto again = library.import(fixture("ball.sofa"));
    QVERIFY(again);
    QCOMPARE(again->id, set->id);
    QCOMPARE(again->name, QStringLiteral("ball"));
    QCOMPARE(library.list().size(), 7);
    QVERIFY(library.rename(set->id, QStringLiteral("Lab head")));
    QVERIFY(!library.rename(set->id, QStringLiteral("  ")));
    EarLibrary later(dir.path());
    QCOMPARE(later.list().last(), (EarSet{set->id, QStringLiteral("Lab head"), false}));
    QVERIFY(later.load(set->id, 48000) != later.load(EarLibrary::standardId(), 48000));

    revision = library.revision();
    QVERIFY(library.remove(set->id));
    QVERIFY(library.revision() != revision);
    QVERIFY(!library.contains(set->id));
    QVERIFY(!library.remove(set->id));
    QCOMPARE(library.load(set->id, 48000), library.load(EarLibrary::standardId(), 48000));
    QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 0);
}

void TestEars::otherNotation()
{
    // The same head at 44.1 kHz in cartesian coordinates, the right ear first, its arrival times in
    // Data.Delay and nothing measured below -40 degrees.
    QTemporaryDir dir;
    EarLibrary library(dir.path());
    const auto a = library.import(fixture("ball.sofa"));
    const auto b = library.import(fixture("cartesian.sofa"));
    QVERIFY(a);
    QVERIFY2(b, b ? "" : qPrintable(b.error()));
    const auto ball = library.load(a->id, 48000);
    const auto other = library.load(b->id, 48000);
    for (const float elevation : {-40.0f, 0.0f, 40.0f}) {
        for (float azimuth = -180.0f; azimuth < 180.0f; azimuth += 30.0f) {
            const Heard x = listen(*ball, azimuth, elevation);
            const Heard y = listen(*other, azimuth, elevation);
            QVERIFY2(std::abs(x.itd - y.itd) < 40.0 && std::abs(x.ild - y.ild) < 1.0,
                     qPrintable(QStringLiteral("%1/%2: %3 %4 us, %5 %6 dB").arg(double(azimuth)).arg(double(elevation))
                                    .arg(x.itd).arg(y.itd).arg(x.ild).arg(y.ild)));
        }
    }
    QVERIFY(std::abs(listen(*other, 0.0f, -90.0f).itd) < 1.0);
}

void TestEars::refusesWhatItCannotUse_data()
{
    QTest::addColumn<QString>("path");
    QTest::addColumn<QString>("says");
    QTemporaryDir &dir = *new QTemporaryDir(); // for the test function too
    dir.setAutoRemove(false);
    const auto write = [&](const char *name, const QByteArray &bytes, qint64 size) {
        const QString path = dir.filePath(QLatin1String(name));
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.resize(size))
            qFatal("cannot write %s", name);
        return path;
    };
    const QByteArray good = contents(fixture("ball.sofa"));
    QTest::newRow("no file") << dir.filePath(QStringLiteral("none.sofa")) << QStringLiteral("could not be opened");
    QTest::newRow("empty") << write("empty.sofa", {}, 0) << QStringLiteral("damaged or is not a SOFA file");
    QTest::newRow("text") << write("text.sofa", "hello", 5) << QStringLiteral("damaged or is not a SOFA file");
    QTest::newRow("half") << write("half.sofa", good.first(good.size() / 2), good.size() / 2)
                          << QStringLiteral("damaged or is not a SOFA file");
    QTest::newRow("too large") << write("large.sofa", good, 200 * 1024 * 1024 + 1) << QStringLiteral("larger than 200 MB");
    QTest::newRow("convention") << fixture("convention.sofa") << QStringLiteral("GeneralFIR");
    QTest::newRow("sparse") << fixture("sparse.sofa") << QStringLiteral("too few directions");
    QTest::newRow("front only") << fixture("front.sofa") << QStringLiteral("do not surround the head");
}

void TestEars::refusesWhatItCannotUse()
{
    QFETCH(QString, path);
    QFETCH(QString, says);
    QTemporaryDir dir;
    EarLibrary library(dir.path());
    const auto set = library.import(path);
    QVERIFY(!set);
    QVERIFY2(set.error().contains(says), qPrintable(set.error()));
    QCOMPARE(library.list().size(), 6);
    QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 0);
    if (!path.startsWith(QLatin1String(DRIFT_TEST_DATA_DIR)))
        QFile::remove(path);
}

void TestEars::survivesDamage()
{
    const QByteArray good = contents(fixture("ball.sofa"));
    QVERIFY(readSofa(good));
    int read = 0;
    const auto check = [&](const QByteArray &bytes) {
        const auto measurement = readSofa(bytes);
        if (!measurement)
            return !measurement.error().isEmpty();
        // What gets through is safe to work on, whatever it sounds like.
        ++read;
        const size_t samples = measurement->positions.size() * 2 * measurement->taps;
        return measurement->responses.size() == samples && measurement->delays.size() == measurement->positions.size()
               && std::all_of(measurement->responses.begin(), measurement->responses.end(), [](float x) { return std::isfinite(x); });
    };
    for (qsizetype size = 0; size < good.size(); size += 397)
        QVERIFY(check(good.first(size)));
    QRandomGenerator random(5);
    for (int i = 0; i < 1500; ++i) {
        QByteArray bad = good;
        const int flips = 1 + int(random.bounded(8));
        for (int k = 0; k < flips; ++k) {
            const qsizetype at = qsizetype(random.bounded(quint32(bad.size())));
            bad[at] = char(bad.at(at) ^ (1 << random.bounded(8)));
        }
        QVERIFY(check(bad));
    }
    qInfo("%d of the damaged files could still be read", read);
}

void TestEars::sharedBetweenThreads()
{
    QTemporaryDir dir;
    EarLibrary library(dir.path());
    std::atomic<bool> ok{true};
    std::atomic<bool> done{false};
    std::vector<std::thread> readers;
    for (int i = 0; i < 3; ++i) {
        readers.emplace_back([&] {
            while (!done) {
                for (const EarSet &set : library.list())
                    ok = ok && library.load(set.id, 48000) != nullptr;
            }
        });
    }
    const auto set = library.import(fixture("ball.sofa"));
    ok = ok && set && library.rename(set->id, QStringLiteral("x")) && library.remove(set->id);
    done = true;
    for (std::thread &reader : readers)
        reader.join();
    QVERIFY(ok);
}

QTEST_GUILESS_MAIN(TestEars)
#include "tst_ears.moc"
