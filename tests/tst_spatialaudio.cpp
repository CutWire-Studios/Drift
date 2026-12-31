#include "core/spatial/ClipSpatial.h"
#include "engine/audio/spatial/EarLibrary.h"
#include "engine/audio/spatial/HrtfSet.h"
#include "engine/audio/spatial/SpatialDsp.h"
#include "engine/audio/spatial/SpatialRoomBus.h"
#include "engine/audio/spatial/SpatialSource.h"

#include <QFile>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <numbers>
#include <numeric>
#include <random>
#include <vector>

using namespace drift;

static std::atomic<int> allocations{0};

void *operator new(std::size_t size)
{
    ++allocations;
    if (void *p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc();
}
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }

namespace {

using Samples = std::vector<float>;
using Path = std::function<SpatialPlacement(int64_t)>;

struct Stereo
{
    Samples left;
    Samples right;
};

struct Render
{
    Samples left;
    Samples right;
    Samples sends; // channel by channel, as SpatialSends

    SpatialSends view() { return {sends.data(), left.size()}; }
    Samples late() const { return Samples(sends.end() - std::ptrdiff_t(left.size()), sends.end()); }
    Samples early(size_t direction) const
    {
        const auto from = sends.begin() + std::ptrdiff_t(direction * left.size());
        return Samples(from, from + std::ptrdiff_t(left.size()));
    }
};

QByteArray assetBytes()
{
    QFile file(QStringLiteral(":/hrtf/sadie2_ku100.hrtf"));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

std::shared_ptr<const HrtfSet> hrtf(double rate = 48000.0)
{
    static const QByteArray bytes = assetBytes();
    std::string error;
    auto set = HrtfSet::load(std::as_bytes(std::span(bytes.constData(), size_t(bytes.size()))), rate, &error);
    if (!set)
        qWarning("%s", error.c_str());
    return set;
}

Vec3 at(float azimuth, float elevation = 0.0f, float distance = 1.0f)
{
    return toCartesian({azimuth, elevation, distance});
}

Path still(const Vec3 &position, float width = 0.0f)
{
    return [=](int64_t) { return SpatialPlacement{position, width}; };
}

Samples interleaved(const Samples &left, const Samples &right)
{
    Samples x(2 * left.size());
    for (size_t i = 0; i < left.size(); ++i) {
        x[2 * i] = left[i];
        x[2 * i + 1] = right[i];
    }
    return x;
}

Render render(SpatialSource &source, const Stereo &in, const Path &path, size_t block = 1024, int64_t start = 0)
{
    const size_t frames = in.left.size();
    Render out{Samples(frames), Samples(frames), Samples((SpatialSends::kDirections + 1) * frames)};
    const Samples input = interleaved(in.left, in.right);
    Samples output(2 * frames);
    for (size_t i = 0; i < frames; i += block) {
        const size_t count = std::min(block, frames - i);
        const SpatialSends sends = out.view().from(std::ptrdiff_t(i));
        source.process(&input[2 * i], int(count), start + int64_t(i), path, &output[2 * i], &sends);
    }
    for (size_t i = 0; i < frames; ++i) {
        out.left[i] = output[2 * i];
        out.right[i] = output[2 * i + 1];
    }
    return out;
}

SpatialSource make(const SpatialSource::Settings &settings = {}, double rate = 48000.0)
{
    SpatialSource source;
    source.prepare(rate, hrtf(rate));
    source.setSettings(settings);
    return source;
}

SpatialSource::Settings speakers()
{
    SpatialSource::Settings s;
    s.output = SpatialOutput::Speakers;
    return s;
}

SpatialSource::Settings inRoom(SpatialRoomPreset preset)
{
    SpatialSource::Settings s;
    s.room = spatialRoom(preset);
    return s;
}

Stereo mono(const Samples &x) { return {x, x}; }

SpatialRoomBus busIn(const SpatialSource::Settings &settings, double rate = 48000.0)
{
    SpatialRoomBus bus;
    bus.prepare(rate);
    bus.setRoom(settings.room);
    bus.setOutput(settings.output, hrtf(rate));
    bus.reset();
    return bus;
}

// What the room makes of a source's sends, interleaved.
Samples throughRoom(SpatialRoomBus &bus, Render &r, size_t block = 1000)
{
    const size_t frames = r.left.size();
    Samples out(2 * frames);
    for (size_t i = 0; i < frames; i += block) {
        const size_t count = std::min(block, frames - i);
        const SpatialSends sends = bus.begin(int(count));
        for (size_t c = 0; c <= SpatialSends::kDirections; ++c)
            std::copy_n(r.view().early(c) + i, count, sends.early(c));
        bus.process(&out[2 * i], int(count));
    }
    return out;
}

Samples impulse(size_t frames)
{
    Samples x(frames);
    x[0] = 1.0f;
    return x;
}

Samples noise(size_t frames, unsigned seed = 1)
{
    std::mt19937 random(seed);
    Samples x(frames);
    for (float &v : x)
        v = 0.3f * (float(random() >> 8) / 8388608.0f - 1.0f);
    return x;
}

Samples sine(size_t frames, double hz, double rate = 48000.0)
{
    Samples x(frames);
    for (size_t i = 0; i < frames; ++i)
        x[i] = float(0.5 * std::sin(2.0 * std::numbers::pi * hz * double(i) / rate));
    return x;
}

double energy(const Samples &x, size_t from = 0)
{
    double sum = 0.0;
    for (size_t i = from; i < x.size(); ++i)
        sum += double(x[i]) * x[i];
    return sum;
}

double db(double powerRatio) { return 10.0 * std::log10(powerRatio + 1.0e-30); }

float peak(const Samples &x, size_t from = 0)
{
    float top = 0.0f;
    for (size_t i = from; i < x.size(); ++i)
        top = std::max(top, std::abs(x[i]));
    return top;
}

bool finite(const Samples &x)
{
    return std::all_of(x.begin(), x.end(), [](float v) { return std::isfinite(v); });
}

// Pink-ish: white noise through a -3 dB/octave set of one-poles (Kellet).
Samples pinkNoise(size_t frames, unsigned seed = 1)
{
    Samples x = noise(frames, seed);
    float b0 = 0, b1 = 0, b2 = 0;
    for (float &v : x) {
        b0 = 0.99765f * b0 + v * 0.0990460f;
        b1 = 0.96300f * b1 + v * 0.2965164f;
        b2 = 0.57000f * b2 + v * 1.0526913f;
        v = 0.3f * (b0 + b1 + b2 + v * 0.1848f);
    }
    return x;
}

// Loudness in dB after ITU-R BS.1770, whose filters are defined at 48 kHz.
double loudness(const Render &r)
{
    double sum = 0.0;
    for (const Samples *x : {&r.left, &r.right}) {
        double a1 = 0, a2 = 0, b1 = 0, b2 = 0;
        for (const float v : *x) {
            const double a = v + 1.69065929318241 * a1 - 0.73248077421585 * a2;
            const double shelf = 1.53512485958697 * a - 2.69169618940638 * a1 + 1.19839281085285 * a2;
            a2 = a1;
            a1 = a;
            const double b = shelf + 1.99004745483398 * b1 - 0.99007225036621 * b2;
            const double y = b - 2.0 * b1 + b2;
            b2 = b1;
            b1 = b;
            sum += y * y;
        }
    }
    return db(sum);
}

// Level in dB in third-octave steps, 1 to 12.5 kHz, where the shape of the outer ear shows.
std::vector<double> earBands(const Samples &x, double rate = 48000.0)
{
    std::vector<double> bands;
    for (double hz = 1000.0; hz < 13000.0; hz *= 1.26) {
        double sum = 0.0;
        for (const double f : {0.92 * hz, 0.96 * hz, hz, 1.04 * hz, 1.08 * hz}) {
            double re = 0.0;
            double im = 0.0;
            for (size_t i = 0; i < x.size(); ++i) {
                const double w = 2.0 * std::numbers::pi * f * double(i) / rate;
                re += x[i] * std::cos(w);
                im += x[i] * std::sin(w);
            }
            sum += re * re + im * im;
        }
        bands.push_back(db(sum));
    }
    return bands;
}

// How much two sounds differ in colour, whatever their levels: dB rms over the bands.
double colourDifference(const Samples &a, const Samples &b)
{
    const std::vector<double> x = earBands(a);
    const std::vector<double> y = earBands(b);
    double mean = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
        mean += (x[i] - y[i]) / double(x.size());
    double sum = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
        sum += std::pow(x[i] - y[i] - mean, 2.0) / double(x.size());
    return std::sqrt(sum);
}

// Linear-phase windowed-sinc low-pass; the high-pass is what it leaves behind.
Samples lowPassed(const Samples &x, double hz, double rate)
{
    constexpr int half = 200;
    std::vector<double> h(2 * half + 1);
    double sum = 0.0;
    for (int k = -half; k <= half; ++k) {
        const double t = std::numbers::pi * k;
        const double s = k == 0 ? 2.0 * hz / rate : std::sin(2.0 * hz / rate * t) / t;
        const double w = 0.42 + 0.5 * std::cos(t / half) + 0.08 * std::cos(2.0 * t / half);
        sum += h[size_t(k + half)] = s * w;
    }
    Samples y(x.size());
    for (int n = 0; n < int(x.size()); ++n) {
        double v = 0.0;
        for (int k = std::max(-half, n - int(x.size()) + 1); k <= std::min(half, n); ++k)
            v += h[size_t(k + half)] * x[size_t(n - k)];
        y[size_t(n)] = float(v / sum);
    }
    return y;
}

// How much later the left ear hears it, in microseconds, from the interaural cross-correlation
// below 1.5 kHz.
double itdMicroseconds(const Render &r, double rate)
{
    const Samples left = lowPassed(r.left, 1500.0, rate);
    const Samples right = lowPassed(r.right, 1500.0, rate);
    const int range = int(rate * 0.0012);
    std::vector<double> c;
    for (int lag = -range; lag <= range; ++lag) {
        double sum = 0.0;
        for (int n = range; n < int(left.size()) - range; ++n)
            sum += double(left[size_t(n)]) * right[size_t(n - lag)];
        c.push_back(sum);
    }
    const size_t i = std::clamp<size_t>(size_t(std::max_element(c.begin(), c.end()) - c.begin()), 1, c.size() - 2);
    const double shift = 0.5 * (c[i - 1] - c[i + 1]) / (c[i - 1] - 2.0 * c[i] + c[i + 1]);
    return (double(i) - range + shift) / rate * 1.0e6;
}

// An impulse in the middle, so the measuring filters see all of the response.
Render response(const SpatialPlacement &placement, const SpatialSource::Settings &settings = {}, double rate = 48000.0)
{
    SpatialSource source = make(settings, rate);
    Samples x(4096);
    x[1024] = 1.0f;
    return render(source, mono(x), still(placement.position, placement.widthDegrees));
}

double ildDb(const Render &r) { return db(energy(r.right) / energy(r.left)); }

// What a click looks like: broadband energy far above a pure tone. Returns the worst peak above
// 5 kHz while a 400 Hz tone plays, relative to the tone's own peak.
double clickDb(const Samples &x)
{
    const Samples low = lowPassed(x, 5000.0, 48000.0);
    float worst = 0.0f;
    for (size_t i = 1024; i + 1024 < x.size(); ++i)
        worst = std::max(worst, std::abs(x[i] - low[i]));
    return 20.0 * std::log10(worst / peak(x, 1024));
}

double clickDb(const Render &r) { return std::max(clickDb(r.left), clickDb(r.right)); }

} // namespace

class TestSpatialAudio : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void shippedEars_data();
    void shippedEars();
    void rejectsDamagedAssets();
    void coordinates();
    void interpolationIsContinuous();
    void interauralDifferences();
    void filtersAreExactAtEveryWidth();
    void mirrorSymmetry();
    void frontDiffersFromBack();
    void interauralDelayAtOtherRates_data();
    void interauralDelayAtOtherRates();
    void frontKeepsLevel();
    void stereoLevelConvention();
    void widthSeparatesChannels();
    void distanceLaw();
    void nearFieldAndAir();
    void motionIsClickFree_data();
    void motionIsClickFree();
    void blockSizesAndStartsAreBitIdentical_data();
    void blockSizesAndStartsAreBitIdentical();
    void resetForgets();
    void processAddsAndNeverAllocates();
    void speakersFoldAndSumToMono();
    void reflectionsFollowTheRoom();
    void reflectionsKeepTheirDirection();
    void roomLevels();
    void roomTail();
    void roomBusIgnoresBlockSizes();
    void changingEarsDoesNotClick();
    void extremesStayFinite();
    void oddSampleRates_data();
    void oddSampleRates();
    void benchmark();
};

void TestSpatialAudio::initTestCase()
{
    QVERIFY(hrtf());
    QCOMPARE(HrtfSet::taps(48000.0), 128);
    QCOMPARE(HrtfSet::leadFrames(48000.0), 0);
}

void TestSpatialAudio::shippedEars_data()
{
    QTest::addColumn<QString>("id");
    for (const char *id : {"standard", "ears1", "ears2", "ears3", "ears4", "ears5"})
        QTest::newRow(id) << QString::fromLatin1(id);
}

void TestSpatialAudio::shippedEars()
{
    QFETCH(QString, id);
    EarLibrary library{QString()};
    const auto set = library.load(id, 48000);
    QVERIFY(set);
    QCOMPARE(set == library.load(QStringLiteral("standard"), 48000), id == QLatin1String("standard"));

    const auto listen = [&](const Samples &x, const Vec3 &position) {
        SpatialSource source;
        source.prepare(48000.0, set);
        return render(source, mono(x), still(position));
    };
    Samples click(4096);
    click[1024] = 1.0f;

    // Changing ears changes neither the level nor much of the tone.
    const Samples pink = pinkNoise(96000);
    const Render ahead = listen(pink, at(0.0f));
    const double level = loudness(ahead) - loudness({pink, pink, {}});
    double around = 0.0;
    int directions = 0;
    for (int elevation = -30; elevation <= 60; elevation += 30) {
        for (int azimuth = 0; azimuth < 360; azimuth += 30) {
            const Render r = listen(click, at(float(azimuth), float(elevation)));
            around += energy(r.left) + energy(r.right);
            ++directions;
        }
    }
    around = db(around / (2.0 * directions));
    qInfo("%s: pink noise ahead %.2f dB, white from all around %.1f dB", qPrintable(id), level, around);
    QVERIFY(std::abs(level) < 0.25);

    // Later and quieter at the far ear, on both sides, by what a head does.
    for (const float azimuth : {30.0f, 60.0f, 90.0f, 135.0f}) {
        const Render right = listen(click, at(azimuth));
        const Render left = listen(click, at(-azimuth));
        const double itdRight = itdMicroseconds(right, 48000.0);
        const double itdLeft = itdMicroseconds(left, 48000.0);
        qInfo("  %3.0f degrees: ITD %+5.0f / %+5.0f us, ILD %+5.1f / %+5.1f dB", double(azimuth), itdRight, itdLeft,
              ildDb(right), ildDb(left));
        QVERIFY(itdRight > 200.0 && itdRight < 950.0 && itdLeft < -200.0 && itdLeft > -950.0);
        QVERIFY(ildDb(right) > 4.0 && ildDb(left) < -4.0);
    }

    // Front and back sound different; so do above and ahead.
    const Render front = listen(click, at(0.0f));
    const Render back = listen(click, at(180.0f));
    const Render above = listen(click, at(0.0f, 90.0f));
    const double behind = colourDifference(front.left, back.left);
    const double overhead = colourDifference(front.left, above.left);
    // The same for the two ears, which is nothing for the symmetric dummy head.
    double unlike = 0.0;
    for (const float azimuth : {0.0f, 45.0f, 90.0f, 135.0f, 180.0f})
        unlike = std::max(unlike, colourDifference(listen(click, at(azimuth)).right, listen(click, at(-azimuth)).left));
    qInfo("  colour: front to back %.1f dB, front to above %.1f dB, left ear to right ear %.1f dB", behind, overhead, unlike);
    QVERIFY(behind > 2.0);
    QVERIFY(overhead > 2.0);
    if (id == QLatin1String("standard"))
        QVERIFY(unlike < 0.01);
    else
        QVERIFY(unlike > 1.0);
}

void TestSpatialAudio::rejectsDamagedAssets()
{
    const QByteArray good = assetBytes();
    const auto loads = [](const QByteArray &b) {
        return HrtfSet::load(std::as_bytes(std::span(b.constData(), size_t(b.size()))), 48000.0) != nullptr;
    };
    QVERIFY(loads(good));
    QVERIFY(!loads({}));
    QVERIFY(!loads(good.first(100)));
    QVERIFY(!loads(good.chopped(1)));
    QByteArray version = good;
    version[4] = 9;
    QVERIFY(!loads(version));
    QByteArray corner = good;
    const qsizetype triangles = 24 + 706 * 28;
    corner[triangles] = char(0xff);
    corner[triangles + 1] = char(0xff);
    QVERIFY(!loads(corner));
    QByteArray repeated = good;
    repeated[triangles + 2] = repeated[triangles];
    repeated[triangles + 3] = repeated[triangles + 1];
    QVERIFY(!loads(repeated));
}

void TestSpatialAudio::coordinates()
{
    const Vec3 right = at(90.0f, 0.0f, 2.0f);
    QVERIFY(std::abs(right.x - 2.0f) < 1e-6f && std::abs(right.y) < 1e-6f && std::abs(right.z) < 1e-6f);
    QVERIFY(std::abs(at(0.0f).z - 1.0f) < 1e-6f);
    QVERIFY(std::abs(at(0.0f, 90.0f).y - 1.0f) < 1e-6f);
    const SphericalPosition back = toSpherical(at(-135.0f, 30.0f, 3.0f));
    QVERIFY(std::abs(back.azimuthDegrees + 135.0f) < 1e-3f);
    QVERIFY(std::abs(back.elevationDegrees - 30.0f) < 1e-3f);
    QVERIFY(std::abs(back.distance - 3.0f) < 1e-5f);

    SpatialOrbit orbit;
    orbit.radius = 2.0f;
    orbit.turnsPerSecond = 0.5;
    orbit.height = 1.0f;
    const Vec3 quarter = orbitPosition(orbit, 0.5);
    QVERIFY(std::abs(quarter.x - 2.0f) < 1e-5f && std::abs(quarter.z) < 1e-5f && quarter.y == 1.0f);
    orbit.clockwise = false;
    QVERIFY(std::abs(orbitPosition(orbit, 0.5).x + 2.0f) < 1e-5f);
    QVERIFY(std::abs(orbitPosition(orbit, 7200.5).x + 2.0f) < 1e-5f);
}

void TestSpatialAudio::interpolationIsContinuous()
{
    const auto set = hrtf();
    std::array<float, 128> a{};
    std::array<float, 128> b{};
    std::mt19937 random(5);
    const auto next = [&] { return float(random() >> 8) / 8388608.0f - 1.0f; };
    for (int i = 0; i < 20000; ++i) {
        Vec3 d{next(), next(), next()};
        const float r = length(d);
        if (r < 0.1f)
            continue;
        d = {d.x / r, d.y / r, d.z / r};
        Vec3 e{d.x + 0.001f * next(), d.y + 0.001f * next(), d.z + 0.001f * next()};
        const float s = length(e);
        e = {e.x / s, e.y / s, e.z / s};
        const float offsetA = set->interpolate(d, HrtfSet::Ear::Left, a.data());
        const float offsetB = set->interpolate(e, HrtfSet::Ear::Left, b.data());
        QVERIFY(std::abs(offsetA - offsetB) < 5.0e-6f);
        double difference = 0.0;
        double total = 0.0;
        for (size_t k = 0; k < a.size(); ++k) {
            difference += double(a[k] - b[k]) * (a[k] - b[k]);
            total += double(a[k]) * a[k];
        }
        QVERIFY2(difference < 0.01 * total, qPrintable(QString::number(difference / total)));
    }
}

void TestSpatialAudio::interauralDifferences()
{
    // Measured on the original SADIE II pairs by scripts/audio/bake_hrtf.py, averaged over both
    // sides: ITD below 1.5 kHz in microseconds, broadband ILD in dB.
    struct Row
    {
        float azimuth;
        double itd;
        double ild;
    };
    const Row rows[] = {{0, 0, 0}, {30, 314, 11.8}, {60, 689, 17.0}, {90, 789, 15.7}, {135, 443, 12.4}, {180, 0, 0}};
    for (const Row &row : rows) {
        const Render r = response({at(row.azimuth)});
        const double itd = itdMicroseconds(r, 48000.0);
        const double ild = ildDb(r);
        qInfo("azimuth %4.0f: ITD %6.1f us, ILD %5.1f dB", double(row.azimuth), itd, ild);
        QVERIFY(std::abs(itd - row.itd) < 25.0);
        QVERIFY(std::abs(ild - row.ild) < 0.5);
    }
    const double side = itdMicroseconds(response({at(90.0f)}), 48000.0);
    QVERIFY(side > 600.0 && side < 800.0);
}

void TestSpatialAudio::filtersAreExactAtEveryWidth()
{
    const Samples x = noise(600);
    const Samples h = noise(200);
    for (const size_t taps : {size_t(8), size_t(17), size_t(128), size_t(200)}) {
        for (size_t frames = 1; frames <= 64; ++frames) {
            Samples whole(frames, 0.0f);
            Samples plain(frames, 0.0f);
            Samples single(frames, 0.0f);
            convolve(&x[300], h.data(), taps, whole.data(), frames);
            convolveInline(&x[300], h.data(), taps, plain.data(), frames);
            for (size_t n = 0; n < frames; ++n)
                convolve(&x[300 + n], h.data(), taps, &single[n], 1);
            QVERIFY(whole == plain);
            QVERIFY(whole == single);
        }
    }
}

void TestSpatialAudio::mirrorSymmetry()
{
    // Both sides have triangles of their own, whose weights round differently in the last bits.
    double worst = 0.0;
    for (const float azimuth : {17.0f, 73.0f, 121.0f, 166.0f}) {
        for (const float elevation : {-40.0f, 0.0f, 33.0f}) {
            const Vec3 p = at(azimuth, elevation);
            const Render r = response({p});
            const Render l = response({{-p.x, p.y, p.z}});
            for (size_t i = 0; i < r.left.size(); ++i) {
                worst = std::max(worst, double(std::abs(r.left[i] - l.right[i])));
                worst = std::max(worst, double(std::abs(r.right[i] - l.left[i])));
            }
        }
    }
    qInfo("largest difference between mirrored responses: %.2g", worst);
    QVERIFY(worst < 5.0e-6);
}

void TestSpatialAudio::frontDiffersFromBack()
{
    // Both lie on the median plane, so only the spectrum tells them apart: the outer ear shadows
    // treble from behind.
    const auto treble = [](const Render &r) {
        const Samples low = lowPassed(r.left, 3000.0, 48000.0);
        Samples high = r.left;
        for (size_t i = 0; i < high.size(); ++i)
            high[i] -= low[i];
        return db(energy(high) / energy(low));
    };
    const Render front = response({at(0.0f)});
    const Render back = response({at(180.0f)});
    QVERIFY(std::abs(itdMicroseconds(front, 48000.0)) < 5.0 && std::abs(itdMicroseconds(back, 48000.0)) < 5.0);
    QVERIFY(std::abs(ildDb(front)) < 0.1 && std::abs(ildDb(back)) < 0.1);
    const double difference = treble(front) - treble(back);
    qInfo("treble above 3 kHz, front over back: %.1f dB", difference);
    QVERIFY(difference > 3.0);
}

void TestSpatialAudio::interauralDelayAtOtherRates_data()
{
    QTest::addColumn<double>("rate");
    QTest::newRow("44.1k") << 44100.0;
    QTest::newRow("96k") << 96000.0;
    QTest::newRow("22.05k") << 22050.0;
}

void TestSpatialAudio::interauralDelayAtOtherRates()
{
    QFETCH(double, rate);
    for (const float azimuth : {0.0f, 30.0f, 90.0f, 135.0f}) {
        const Render reference = response({at(azimuth)});
        const Render r = response({at(azimuth)}, {}, rate);
        QVERIFY(std::abs(itdMicroseconds(r, rate) - itdMicroseconds(reference, 48000.0)) < 10.0);
        // The same filter, so the same gain at a frequency both rates have.
        const auto gainAt = [](const Samples &x, double hz, double fs) {
            double re = 0.0;
            double im = 0.0;
            for (size_t i = 0; i < x.size(); ++i) {
                const double w = 2.0 * std::numbers::pi * hz * double(i) / fs;
                re += x[i] * std::cos(w);
                im += x[i] * std::sin(w);
            }
            return db(re * re + im * im);
        };
        for (const double hz : {200.0, 1000.0, 4000.0, 7000.0}) {
            QVERIFY(std::abs(gainAt(r.left, hz, rate) - gainAt(reference.left, hz, 48000.0)) < 0.5);
            QVERIFY(std::abs(gainAt(r.right, hz, rate) - gainAt(reference.right, hz, 48000.0)) < 0.5);
        }
    }
}

void TestSpatialAudio::frontKeepsLevel()
{
    const Samples x = pinkNoise(96000);
    for (const auto &settings : {SpatialSource::Settings{}, speakers()}) {
        SpatialSource source = make(settings);
        const Render r = render(source, mono(x), still(at(0.0f)));
        const double left = db(energy(r.left) / energy(x));
        const double right = db(energy(r.right) / energy(x));
        qInfo("front level: %.2f / %.2f dB", left, right);
        QVERIFY(std::abs(left) < 1.0);
        QVERIFY(std::abs(right - left) < 0.01);
    }
}

void TestSpatialAudio::stereoLevelConvention()
{
    const Samples x = noise(48000, 1);
    const Samples y = noise(48000, 2);
    SpatialSource source = make(speakers());
    const double same = energy(render(source, mono(x), still(at(0.0f))).left);
    source.reset();
    const double unrelated = energy(render(source, {x, y}, still(at(0.0f))).left);
    source.reset();
    const double oneSided = energy(render(source, {x, Samples(x.size())}, still(at(0.0f))).left);
    QVERIFY(std::abs(db(same / energy(x))) < 0.05);
    QVERIFY(std::abs(db(unrelated / energy(x)) + 3.0) < 0.2);
    QVERIFY(std::abs(db(oneSided / energy(x)) + 6.0) < 0.1);

    // Opening the width does not make a mono clip jump in level either.
    SpatialSource binaural = make();
    const Render narrow = render(binaural, mono(x), still(at(0.0f)));
    binaural.reset();
    const Render wide = render(binaural, mono(x), still(at(0.0f), 60.0f));
    const double change = db((energy(wide.left) + energy(wide.right)) / (energy(narrow.left) + energy(narrow.right)));
    qInfo("mono clip, width 60 against 0: %.2f dB", change);
    QVERIFY(std::abs(change) < 3.0);
}

void TestSpatialAudio::widthSeparatesChannels()
{
    const Samples x = impulse(2048);
    const Samples none(x.size());
    SpatialSource source = make();
    const Render l = render(source, {x, none}, still(at(0.0f), 60.0f));
    source.reset();
    const Render r = render(source, {none, x}, still(at(0.0f), 60.0f));
    const Render reference = response({at(30.0f)});
    QVERIFY(std::abs(ildDb(r) - ildDb(reference)) < 0.1);
    QVERIFY(std::abs(ildDb(l) + ildDb(reference)) < 0.1);
}

void TestSpatialAudio::distanceLaw()
{
    SpatialSource::Settings s;
    s.airAbsorption = 0.0f;
    const auto level = [&](float distance, const SpatialSource::Settings &settings) {
        const Render r = response({at(0.0f, 0.0f, distance)}, settings);
        return db(energy(r.left) + energy(r.right));
    };
    const double one = level(1.0f, s);
    QVERIFY(std::abs(level(2.0f, s) - one + 6.02) < 0.05);
    QVERIFY(std::abs(level(10.0f, s) - one + 20.0) < 0.05);
    QVERIFY(std::abs(level(0.2f, s) - one - 13.98) < 0.05);
    QVERIFY(level(0.0f, s) - one < 17.0);
    QVERIFY(std::abs(level(100.0f, s) - level(5000.0f, s)) < 0.01);
    s.rolloff = 0.5f;
    QVERIFY(std::abs(level(10.0f, s) - one + 10.0) < 0.05);
    s.rolloff = 0.0f;
    QVERIFY(std::abs(level(10.0f, s) - one) < 0.05);
}

void TestSpatialAudio::nearFieldAndAir()
{
    const double farIld = ildDb(response({at(90.0f, 0.0f, 1.0f)}));
    const double nearIld = ildDb(response({at(90.0f, 0.0f, 0.25f)}));
    QVERIFY(nearIld - farIld > 5.0 && nearIld - farIld < 9.0);

    const auto brightness = [](float distance) {
        const Render r = response({at(0.0f, 0.0f, distance)});
        const Samples low = lowPassed(r.left, 5000.0, 48000.0);
        Samples high = r.left;
        for (size_t i = 0; i < high.size(); ++i)
            high[i] -= low[i];
        return db(energy(high) / energy(low));
    };
    QVERIFY(brightness(1.0f) - brightness(10.0f) > 0.5);
    QVERIFY(brightness(10.0f) - brightness(50.0f) > 3.0);
}

void TestSpatialAudio::motionIsClickFree_data()
{
    QTest::addColumn<int>("path");
    QTest::addColumn<bool>("speakers");
    int id = 0;
    for (const char *name : {"full circle", "across the back", "over the poles", "through the head", "fly-by"}) {
        QTest::newRow(qPrintable(QStringLiteral("%1, headphones").arg(QLatin1String(name)))) << id << false;
        QTest::newRow(qPrintable(QStringLiteral("%1, speakers").arg(QLatin1String(name)))) << id << true;
        ++id;
    }
}

void TestSpatialAudio::motionIsClickFree()
{
    QFETCH(int, path);
    QFETCH(bool, speakers);
    const Path paths[] = {
        [](int64_t s) { return SpatialPlacement{orbitPosition({1.0f, 1.0, 0.0, 0.0f, true}, double(s) / 48000.0)}; },
        [](int64_t s) {
            // Back and forth over +/-180 degrees.
            return SpatialPlacement{at(180.0f + 20.0f * float(std::sin(double(s) * 6.0 / 48000.0)))};
        },
        [](int64_t s) {
            const double a = 2.0 * std::numbers::pi * double(s) / 48000.0;
            return SpatialPlacement{{0.02f, float(std::sin(a)), float(std::cos(a))}};
        },
        [](int64_t s) { return SpatialPlacement{{float(double(s) / 48000.0 * 2.0 - 1.0), 0.0f, 0.0f}}; },
        [](int64_t s) { return SpatialPlacement{{float(double(s) / 48000.0 * 40.0 - 20.0), 0.0f, 1.0f}}; }};
    const Path &moving = paths[path];
    const Stereo tone = mono(sine(48000, 400.0));

    SpatialSource::Settings settings;
    settings.output = speakers ? SpatialOutput::Speakers : SpatialOutput::Binaural;
    SpatialSource source = make(settings);
    const double smooth = clickDb(render(source, tone, moving));

    // The same path held for 1024 frames at a time and switched without a ramp, as a renderer that
    // updates once per block would play it.
    Render stepped{Samples(48000), Samples(48000), {}};
    for (int64_t block = 0; block * 1024 < 48000; ++block) {
        const SpatialPlacement held = moving(block * 1024);
        SpatialSource one = make(settings);
        const int64_t from = std::max<int64_t>(0, block * 1024 - 1024);
        const int64_t to = std::min<int64_t>(48000, block * 1024 + 1024);
        const Samples part(tone.left.begin() + from, tone.left.begin() + to);
        const Render r = render(one, mono(part), still(held.position));
        for (int64_t i = block * 1024; i < to; ++i) {
            stepped.left[size_t(i)] = r.left[size_t(i - from)];
            stepped.right[size_t(i)] = r.right[size_t(i - from)];
        }
    }
    const double broken = clickDb(stepped);
    qInfo("click level %.1f dB; stepped per block %.1f dB", smooth, broken);
    QVERIFY(smooth < -60.0);
    // Speakers hear nothing move along the median plane, so there is nothing to break there.
    if (!(speakers && path == 2))
        QVERIFY(broken > -50.0);
}

void TestSpatialAudio::blockSizesAndStartsAreBitIdentical_data()
{
    QTest::addColumn<double>("rate");
    QTest::addColumn<bool>("speakers");
    QTest::addColumn<float>("width");
    QTest::newRow("48k headphones") << 48000.0 << false << 0.0f;
    QTest::newRow("48k headphones wide") << 48000.0 << false << 50.0f;
    QTest::newRow("44.1k headphones") << 44100.0 << false << 30.0f;
    QTest::newRow("48k speakers") << 48000.0 << true << 30.0f;
}

void TestSpatialAudio::blockSizesAndStartsAreBitIdentical()
{
    QFETCH(double, rate);
    QFETCH(bool, speakers);
    QFETCH(float, width);
    SpatialSource::Settings settings = inRoom(SpatialRoomPreset::Hall);
    settings.output = speakers ? SpatialOutput::Speakers : SpatialOutput::Binaural;
    // Moves, rests, moves on, and jumps once.
    const Path path = [&](int64_t s) {
        const int64_t moved = s < 20000 ? s : s < 30000 ? 20000 : s - 10000;
        Vec3 p = orbitPosition({3.0f, 0.7, 10.0, 0.5f, true}, double(moved) / rate);
        if (s > 40000)
            p.z += 6.0f;
        return SpatialPlacement{p, s < 35000 ? width : 0.0f};
    };
    const size_t frames = 60000;
    const Stereo in{noise(frames, 3), noise(frames, 4)};
    SpatialSource source = make(settings, rate);
    const Render reference = render(source, in, path, 1024);
    QVERIFY(peak(reference.left) > 0.01f);

    for (const size_t block : {size_t(64), size_t(441), size_t(4096), size_t(37)}) {
        source.reset();
        const Render r = render(source, in, path, block);
        QVERIFY(r.left == reference.left);
        QVERIFY(r.right == reference.right);
        QVERIFY(r.sends == reference.sends);
    }
    for (const size_t start : {size_t(1), size_t(12345), size_t(21001), size_t(39999)}) {
        const auto from = [&](const Samples &x) { return Samples(x.begin() + std::ptrdiff_t(start), x.end()); };
        source.reset();
        const Render r = render(source, {from(in.left), from(in.right)}, path, 441, int64_t(start));
        const size_t primed = size_t(source.primeFrames());
        QVERIFY(primed < 12000);
        for (size_t i = primed; i < r.left.size(); ++i) {
            QCOMPARE(r.left[i], reference.left[start + i]);
            QCOMPARE(r.right[i], reference.right[start + i]);
            for (size_t c = 0; c <= SpatialSends::kDirections; ++c)
                QCOMPARE(r.sends[c * r.left.size() + i], reference.sends[c * frames + start + i]);
        }
    }
    // A jump without reset() resets by itself.
    const Render r = render(source, in, path, 1024, 0);
    QVERIFY(r.left == reference.left);

    // Negative timeline positions keep the same grid.
    source.reset();
    const Render early = render(source, in, path, 100, -777);
    source.reset();
    QVERIFY(early.left == render(source, in, path, 1024, -777).left);
}

void TestSpatialAudio::resetForgets()
{
    SpatialSource source = make(inRoom(SpatialRoomPreset::Cathedral));
    const Stereo loud = mono(noise(20000));
    render(source, loud, still(at(40.0f)));
    source.reset();
    const Render silent = render(source, mono(Samples(20000)), still(at(40.0f)));
    QCOMPARE(peak(silent.left), 0.0f);
    QCOMPARE(peak(silent.right), 0.0f);
    QCOMPARE(peak(silent.sends), 0.0f);

    // Without reset the tail ends where tailFrames() says.
    source.reset();
    Stereo burst = mono(noise(30000));
    for (Samples *x : {&burst.left, &burst.right})
        std::fill(x->begin() + 10000, x->end(), 0.0f);
    const Render r = render(source, burst, still(at(40.0f)));
    QVERIFY(peak(r.left, 10000) > 0.0f);
    QCOMPARE(peak(r.left, 10000 + size_t(source.tailFrames())), 0.0f);
    QCOMPARE(peak(r.right, 10000 + size_t(source.tailFrames())), 0.0f);
    for (size_t c = 0; c < SpatialSends::kDirections; ++c)
        QCOMPARE(peak(r.early(c), 10000 + size_t(source.tailFrames())), 0.0f);
}

void TestSpatialAudio::processAddsAndNeverAllocates()
{
    SpatialSource source = make(inRoom(SpatialRoomPreset::Hall));
    SpatialRoomBus bus;
    bus.prepare(48000.0);
    const Path path = [](int64_t s) {
        return SpatialPlacement{orbitPosition({2.0f, 1.0, 0.0, 0.0f, true}, double(s) / 48000.0), 40.0f};
    };
    const Samples x = noise(2 * 4096);
    Samples output(x.size());
    const auto otherEars = EarLibrary(QString()).load(QStringLiteral("ears2"), 48000);
    bus.setOutput(SpatialOutput::Binaural, hrtf());
    bus.begin(4096); // makes room for the longest block
    const int before = allocations;
    bus.setRoom(spatialRoom(SpatialRoomPreset::Hall));
    SpatialSends sends = bus.begin(4096);
    source.process(x.data(), 4096, 0, path, output.data(), &sends);
    bus.process(output.data(), 4096);
    source.setSettings(speakers());
    source.setHrtf(otherEars);
    bus.setOutput(SpatialOutput::Binaural, otherEars);
    sends = bus.begin(1000);
    source.process(x.data(), 1000, 9999, path, output.data(), &sends);
    bus.process(output.data(), 1000);
    source.reset();
    bus.reset();
    QCOMPARE(int(allocations), before);

    // What is already in the mix stays there, and the direct sound does not depend on the room.
    SpatialSource one = make();
    Samples clean(x.size());
    one.process(x.data(), 4096, 0, path, clean.data(), nullptr);
    one.reset();
    Samples onTop(x.size(), 0.25f);
    sends = bus.begin(4096);
    one.process(x.data(), 4096, 0, path, onTop.data(), &sends);
    for (size_t i = 0; i < x.size(); ++i)
        QCOMPARE(onTop[i], 0.25f + clean[i]);
}

void TestSpatialAudio::speakersFoldAndSumToMono()
{
    const auto sum = [](const Render &r) {
        Samples x = r.left;
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = 0.5f * (x[i] + r.right[i]);
        return x;
    };
    const Render front = response({at(0.0f)}, speakers());
    QCOMPARE(front.left, front.right);
    const double centre = energy(sum(front));
    for (float azimuth = -180.0f; azimuth <= 180.0f; azimuth += 15.0f) {
        const Render r = response({at(azimuth)}, speakers());
        // Constant power, up to the dulling of the rear.
        const double power = db((energy(r.left) + energy(r.right)) / (energy(front.left) + energy(front.right)));
        QVERIFY(power < 0.01 && power > (std::abs(azimuth) <= 90.0f ? -0.01 : -4.0));
        // No arrival difference, so the mono sum has no notches: at most the pan law's 3 dB.
        const Samples m = sum(r);
        const auto largest = std::max_element(m.begin(), m.end()) - m.begin();
        QCOMPARE(largest, std::max_element(front.left.begin(), front.left.end()) - front.left.begin());
        QVERIFY(*std::min_element(m.begin(), m.end()) > -1.0e-6f);
        const double tone = std::accumulate(m.begin(), m.end(), 0.0);
        QVERIFY(20.0 * std::log10(tone) > -3.02 && 20.0 * std::log10(tone) < 0.01);
        QVERIFY(azimuth <= 0.0f || azimuth >= 180.0f || energy(r.right) > energy(r.left));
    }
    QVERIFY(centre > 0.0);
    const Render back = response({at(180.0f)}, speakers());
    const Render folded = response({at(150.0f)}, speakers());
    const Render ahead = response({at(30.0f)}, speakers());
    QVERIFY(std::abs(ildDb(back)) < 0.01);
    QVERIFY(std::abs(ildDb(folded) - ildDb(ahead)) < 0.01);
}

void TestSpatialAudio::reflectionsFollowTheRoom()
{
    // Outdoors there is one reflection, off the ground 1.2 m below: 2.83 m instead of 1.5 m.
    const Render outside = response({at(20.0f, 0.0f, 1.5f)}, inRoom(SpatialRoomPreset::Outdoors));
    Samples ground(outside.left.size());
    for (size_t c = 0; c < SpatialSends::kDirections; ++c) {
        const Samples channel = outside.early(c);
        // From below, the three directions there and the level ones between them.
        if (SpatialSends::directions()[c].y > 0.1f)
            QCOMPARE(peak(channel), 0.0f);
        for (size_t i = 0; i < ground.size(); ++i)
            ground[i] += channel[i];
    }
    const auto first = std::find_if(ground.begin(), ground.end(), [](float v) { return std::abs(v) > 1.0e-3f; });
    const double late = double(first - ground.begin()) - 1024.0;
    const double expected = (std::hypot(1.5, 2.4) - 1.5) / 343.0 * 48000.0;
    QVERIFY2(std::abs(late - expected) < 2.0, qPrintable(QStringLiteral("%1 %2").arg(late).arg(expected)));

    // What reaches the ears of it is as late after the direct sound.
    Render r = response({at(0.0f, 0.0f, 1.5f)}, inRoom(SpatialRoomPreset::Outdoors));
    SpatialSource::Settings settings = inRoom(SpatialRoomPreset::Outdoors);
    settings.room.lateLevel = 0.0f;
    std::fill(r.view().late(), r.view().late() + r.left.size(), 0.0f);
    SpatialRoomBus bus = busIn(settings);
    const Samples heard = throughRoom(bus, r);
    const auto start = [](const Samples &x, size_t stride) {
        const float top = peak(x);
        size_t i = 0;
        while (std::abs(x[i * stride]) < 0.3f * top)
            ++i;
        return double(i);
    };
    QVERIFY(std::abs(start(heard, 2) - start(r.left, 1) - (std::hypot(1.5, 2.4) - 1.5) / 343.0 * 48000.0) < 20.0);
}

void TestSpatialAudio::reflectionsKeepTheirDirection()
{
    // One wall at a time, a source 1 m to the front: where does its reflection come from?
    struct Row
    {
        SpatialRoom::Wall wall;
        Vec3 from;
    };
    const Row rows[] = {{SpatialRoom::Front, {0, 0, 1}}, {SpatialRoom::Back, {0, 0, -1}}, {SpatialRoom::Ceiling, {0, 1, 0}},
                        {SpatialRoom::Floor, {0, -1, 0}}, {SpatialRoom::Left, {-1, 0, 0}}, {SpatialRoom::Right, {1, 0, 0}}};
    std::vector<Samples> heard;
    for (const Row &row : rows) {
        SpatialSource::Settings settings = inRoom(SpatialRoomPreset::LivingRoom);
        settings.room.reflectivity.fill(0.0f);
        settings.room.reflectivity[row.wall] = 0.8f;
        settings.room.damping = 0.0f;
        settings.room.lateLevel = 0.0f;
        Render r = response({at(0.0f)}, settings);
        Vec3 centre;
        double total = 0.0;
        for (size_t c = 0; c < SpatialSends::kDirections; ++c) {
            const double power = energy(r.early(c));
            const Vec3 &d = SpatialSends::directions()[c];
            centre = {centre.x + float(power) * d.x, centre.y + float(power) * d.y, centre.z + float(power) * d.z};
            total += power;
        }
        QVERIFY(total > 0.0);
        const float towards = (centre.x * row.from.x + centre.y * row.from.y + centre.z * row.from.z) / length(centre);
        QVERIFY2(towards > 0.75f, qPrintable(QStringLiteral("wall %1: %2").arg(int(row.wall)).arg(double(towards))));
        SpatialRoomBus bus = busIn(settings);
        const Samples both = throughRoom(bus, r);
        Samples left(both.size() / 2);
        for (size_t i = 0; i < left.size(); ++i)
            left[i] = both[2 * i];
        heard.push_back(left);
    }
    const double back = colourDifference(heard[0], heard[1]);
    const double above = colourDifference(heard[0], heard[2]);
    const double below = colourDifference(heard[0], heard[3]);
    qInfo("reflections: front to back %.1f dB, front to above %.1f dB, front to below %.1f dB", back, above, below);
    QVERIFY(back > 1.5 && above > 1.5 && below > 1.5);

    // Whatever the direction, the fixed ones around it get the same power altogether.
    for (float azimuth = -180.0f; azimuth < 180.0f; azimuth += 7.0f) {
        SpatialSource::Settings settings = inRoom(SpatialRoomPreset::LivingRoom);
        settings.rolloff = 0.0f;
        settings.room.reflectivity.fill(0.0f);
        settings.room.earlyLevel = 1.0f;
        settings.room.reflectivity[SpatialRoom::Floor] = 0.8f;
        settings.room.damping = 0.0f;
        const Render r = response({at(azimuth, 10.0f)}, settings);
        double total = 0.0;
        for (size_t c = 0; c < SpatialSends::kDirections; ++c)
            total += energy(r.early(c));
        // The two-frame interpolation of the delay costs up to 3 dB of an impulse, halfway between frames.
        QVERIFY2(db(total / 0.64) < 0.1 && db(total / 0.64) > -3.1, qPrintable(QString::number(db(total / 0.64))));
    }
}

void TestSpatialAudio::roomLevels()
{
    // All of the room against the direct sound, pink noise, over both ears.
    const auto ratio = [](SpatialRoomPreset preset, float distance, SpatialOutput output, float azimuth) {
        SpatialSource::Settings settings = inRoom(preset);
        settings.output = output;
        SpatialSource source = make(settings);
        SpatialRoomBus bus = busIn(settings);
        Samples x = pinkNoise(96000 + size_t(bus.tailFrames()));
        std::fill(x.begin() + 96000, x.end(), 0.0f);
        Render r = render(source, mono(x), still(at(azimuth, 0.0f, distance)));
        return db(energy(throughRoom(bus, r)) / (energy(r.left) + energy(r.right)));
    };
    struct Row
    {
        SpatialRoomPreset preset;
        double low; // at 1.8 m, headphones
        double high;
    };
    const Row rows[] = {{SpatialRoomPreset::Studio, -10.5, -7.5},   {SpatialRoomPreset::LivingRoom, -5.5, -3.5},
                        {SpatialRoomPreset::SmallRoom, -4.0, 0.0}, {SpatialRoomPreset::Hall, -4.0, 0.0},
                        {SpatialRoomPreset::Cathedral, -4.0, 1.0}, {SpatialRoomPreset::Outdoors, -14.0, -8.0}};
    for (const Row &row : rows) {
        const double near = ratio(row.preset, 1.0f, SpatialOutput::Binaural, 0.0f);
        const double normal = ratio(row.preset, 1.8f, SpatialOutput::Binaural, 0.0f);
        const double far = ratio(row.preset, 4.0f, SpatialOutput::Binaural, 0.0f);
        const double behind = ratio(row.preset, 1.8f, SpatialOutput::Binaural, 180.0f);
        const double speakers = ratio(row.preset, 1.8f, SpatialOutput::Speakers, 0.0f);
        qInfo("%-10s room to direct: %.1f dB at 1 m, %.1f at 1.8 m, %.1f at 4 m; behind %.1f, speakers %.1f",
              qPrintable(spatialRoomPresetToString(row.preset)), near, normal, far, behind, speakers);
        QVERIFY(normal > row.low && normal < row.high);
        QVERIFY(normal - near > 2.0);
        QVERIFY(far - normal > 2.0);
        QVERIFY(std::abs(speakers - normal) < 3.0);
    }
}

void TestSpatialAudio::roomTail()
{
    for (const auto preset : {SpatialRoomPreset::SmallRoom, SpatialRoomPreset::LivingRoom, SpatialRoomPreset::Studio,
                              SpatialRoomPreset::Hall, SpatialRoomPreset::Cathedral, SpatialRoomPreset::Outdoors}) {
        SpatialRoomBus bus = busIn(inRoom(preset));
        SpatialSource source = make(inRoom(preset));
        const size_t burst = 24000;
        const size_t frames = burst + size_t(bus.tailFrames()) + 4800;
        Samples x = noise(frames);
        std::fill(x.begin() + std::ptrdiff_t(burst), x.end(), 0.0f);
        Render r = render(source, mono(x), still(at(0.0f)));
        std::fill(r.sends.begin(), r.sends.end() - std::ptrdiff_t(frames), 0.0f); // the reverb alone
        const Samples wet = throughRoom(bus, r, 500);
        const auto level = [&](size_t from) {
            double sum = 0.0;
            for (size_t i = 2 * from; i < 2 * (from + 4800); ++i)
                sum += double(wet[i]) * wet[i];
            return db(sum);
        };
        const double playing = level(burst - 4800);
        const double dry = db(2.0 * energy(Samples(x.begin() + 19200, x.begin() + 24000)));
        qInfo("preset %d: reverb %.1f dB below the clip at 1 m, %.1f dB more at the end of the tail", int(preset),
              dry - playing, playing - level(frames - 4800));
        QVERIFY(playing < dry - 5.0);
        QVERIFY(playing - level(frames - 4800) > 70.0);
    }
    SpatialSource dry = make();
    QCOMPARE(peak(render(dry, mono(noise(4096)), still(at(0.0f))).sends), 0.0f);
}

void TestSpatialAudio::roomBusIgnoresBlockSizes()
{
    for (const auto output : {SpatialOutput::Binaural, SpatialOutput::Speakers}) {
        for (const double rate : {44100.0, 48000.0}) {
            SpatialSource::Settings settings = inRoom(SpatialRoomPreset::Hall);
            settings.output = output;
            SpatialRoomBus bus = busIn(settings, rate);
            Render r{Samples(30000), Samples(30000), noise(30000 * (SpatialSends::kDirections + 1))};
            // The first sound is somewhere inside a block.
            for (size_t c = 0; c <= SpatialSends::kDirections; ++c)
                std::fill_n(r.view().early(c), 1234, 0.0f);
            const auto run = [&](size_t block) {
                bus.reset();
                return throughRoom(bus, r, block);
            };
            const Samples reference = run(1024);
            QVERIFY(peak(reference) > 0.01f);
            QVERIFY(finite(reference));
            QVERIFY(run(37) == reference);
            QVERIFY(run(4096) == reference);
        }
    }
}

void TestSpatialAudio::changingEarsDoesNotClick()
{
    EarLibrary library{QString()};
    const SpatialSource::Settings settings = inRoom(SpatialRoomPreset::LivingRoom);
    SpatialSource source = make(settings);
    SpatialRoomBus bus = busIn(settings);
    const Samples tone = sine(48000, 400.0);
    const Samples input = interleaved(tone, tone);
    Samples output(input.size());
    const char *ids[] = {"ears1", "ears2", "ears3", "ears4", "ears5", "standard"};
    int changes = 0;
    const Path path = still(at(70.0f, 0.0f, 1.5f));
    for (size_t i = 0; i < 48000; i += 480) {
        // Faster than the room fades over, too.
        if (i % 4800 == 2400 || i == 24480 || i == 24960) {
            const auto set = library.load(QString::fromLatin1(ids[changes++ % 6]), 48000);
            source.setHrtf(set);
            bus.setOutput(SpatialOutput::Binaural, set);
        }
        const SpatialSends sends = bus.begin(480);
        source.process(&input[2 * i], 480, int64_t(i), path, &output[2 * i], &sends);
        bus.process(&output[2 * i], 480);
    }
    QVERIFY(changes > 10);
    Stereo heard{Samples(48000), Samples(48000)};
    for (size_t i = 0; i < 48000; ++i) {
        heard.left[i] = output[2 * i];
        heard.right[i] = output[2 * i + 1];
    }
    const double click = std::max(clickDb(heard.left), clickDb(heard.right));
    qInfo("click level while the ears change: %.1f dB", click);
    QVERIFY(click < -50.0);
}

void TestSpatialAudio::extremesStayFinite()
{
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    constexpr float infinity = std::numeric_limits<float>::infinity();
    const Vec3 positions[] = {{0, 0, 0},          {1e-20f, 0, 0},      {0, 1e-7f, 0},   {0, 1, 0},
                              {0, -1, 0},         {1e30f, -1e30f, 1},  {nan, 0, 1},     {infinity, nan, -infinity},
                              {0.01f, 0, -0.01f}, {-5000, 3000, 2000}, {0, 0, -100000}, {0.2f, 0.2f, 0.2f}};
    for (const auto output : {SpatialOutput::Binaural, SpatialOutput::Speakers}) {
        SpatialSource::Settings s = inRoom(SpatialRoomPreset::Cathedral);
        s.output = output;
        SpatialSource source = make(s);
        // A new position every grid step, the harshest path there is.
        const Path path = [&](int64_t sample) {
            const int64_t step = sample / SpatialSource::kGrid;
            return SpatialPlacement{positions[size_t(step * 7 % 12)], step % 5 == 0 ? nan : float(step % 400)};
        };
        Samples x = noise(48000);
        x[100] = nan;
        x[200] = infinity;
        x[300] = 1.0e-40f;
        const Render r = render(source, mono(x), path);
        QVERIFY(finite(r.left) && finite(r.right) && finite(r.sends));
        QVERIFY(peak(r.sends) < 12.0f);
        QVERIFY2(peak(r.left) < 12.0f && peak(r.right) < 12.0f, qPrintable(QString::number(double(peak(r.left)))));
    }
    // Settings outside their ranges are brought back in.
    SpatialSource::Settings s;
    s.rolloff = nan;
    s.maxDistance = -5.0f;
    s.airAbsorption = infinity;
    SpatialSource source = make(s);
    QVERIFY(finite(render(source, mono(noise(4096)), still({50, 0, 0})).left));
}

void TestSpatialAudio::oddSampleRates_data()
{
    QTest::addColumn<double>("rate");
    for (const double rate : {8000.0, 11025.0, 22050.0, 32000.0, 88200.0, 192000.0})
        QTest::newRow(qPrintable(QString::number(rate))) << rate;
}

void TestSpatialAudio::oddSampleRates()
{
    QFETCH(double, rate);
    SpatialSource source = make(inRoom(SpatialRoomPreset::LivingRoom), rate);
    const Samples x = sine(size_t(rate), 440.0, rate);
    const Render r = render(source, mono(x), [&](int64_t s) {
        return SpatialPlacement{orbitPosition({1.0f, 1.0, 0.0, 0.0f, true}, double(s) / rate)};
    });
    QVERIFY(finite(r.left) && finite(r.right));
    QVERIFY(peak(r.left) > 0.2f && peak(r.left) < 1.6f);

    SpatialSource dry = make({}, rate);
    const Render front = render(dry, mono(x), still(at(0.0f)));
    const double level = db(energy(front.left, 2000) / energy(x, 2000));
    QVERIFY2(std::abs(level) < 2.0, qPrintable(QString::number(level)));
}

void TestSpatialAudio::benchmark()
{
    constexpr size_t seconds = 4;
    const size_t total = 48000 * seconds;
    const Samples in = interleaved(noise(total, 1), noise(total, 2));
    struct Case
    {
        const char *name;
        float width;
        double speed;
        SpatialRoomPreset room;
    };
    const Case cases[] = {{"moving, one point, no room", 0.0f, 0.3, SpatialRoomPreset::None},
                          {"moving, one point, hall", 0.0f, 0.3, SpatialRoomPreset::Hall},
                          {"moving, 60 degrees wide, hall", 60.0f, 0.3, SpatialRoomPreset::Hall},
                          {"resting, 60 degrees wide, hall", 60.0f, 0.0, SpatialRoomPreset::Hall}};
    for (const Case &c : cases) {
        for (const int count : {1, 8, 32}) {
            std::vector<SpatialSource> sources;
            for (int i = 0; i < count; ++i)
                sources.push_back(make(inRoom(c.room)));
            Samples output(2048);
            Samples buffer(1024 * (SpatialSends::kDirections + 1));
            const SpatialSends sends{buffer.data(), 1024};
            const std::clock_t start = std::clock();
            for (size_t i = 0; i + 1024 <= total; i += 1024) {
                for (int s = 0; s < count; ++s) {
                    const Path path = [&, s](int64_t sample) {
                        const SpatialOrbit orbit{2.0f, c.speed, s * 11.0, 0.3f, true};
                        return SpatialPlacement{orbitPosition(orbit, double(sample) / 48000.0), c.width};
                    };
                    sources[size_t(s)].process(&in[2 * i], 1024, int64_t(i), path, output.data(), &sends);
                }
            }
            const double took = double(std::clock() - start) / CLOCKS_PER_SEC;
            qInfo("%2d sources, %s: %.2f %% of one core", count, c.name, 100.0 * took / double(seconds));
        }
    }

    SpatialRoomBus bus = busIn(inRoom(SpatialRoomPreset::Hall));
    const Samples late = noise(total, 3);
    Samples output(2048);
    const std::clock_t start = std::clock();
    for (size_t i = 0; i + 1024 <= total; i += 1024) {
        std::copy_n(&late[i], 1024, bus.begin(1024).late());
        bus.process(output.data(), 1024);
    }
    qInfo("room bus: %.2f %% of one core", 100.0 * double(std::clock() - start) / CLOCKS_PER_SEC / double(seconds));
}

QTEST_GUILESS_MAIN(TestSpatialAudio)
#include "tst_spatialaudio.moc"
