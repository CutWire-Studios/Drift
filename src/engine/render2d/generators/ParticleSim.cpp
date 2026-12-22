#include "engine/render2d/generators/ParticleSim.h"

#include "core/project/sources/GeneratorKinds.h"

#include <QHash>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace drift::particles {

namespace {

constexpr double kPi = 3.14159265358979323846;

const QMap<QString, QVariant> &defaults()
{
    static const QMap<QString, QVariant> map = generatorDefaultParameters(*generatorKind(QStringLiteral("gen.particles")));
    return map;
}

QVariant valueOf(const ProceduralSource &source, const QString &key, TimeUs t)
{
    const QVariant v = source.valueAt(key, t);
    return v.isValid() ? v : defaults().value(key);
}

double num(const ProceduralSource &source, const char *key, TimeUs t)
{
    return valueOf(source, QString::fromLatin1(key), t).toDouble();
}

bool flag(const ProceduralSource &source, const char *key, TimeUs t)
{
    return valueOf(source, QString::fromLatin1(key), t).toDouble() > 0.5;
}

QColor colorOf(const ProceduralSource &source, const char *key)
{
    const QString hex = source.parameters.value(QString::fromLatin1(key), defaults().value(QString::fromLatin1(key))).toString();
    QColor c(hex.left(7));
    return c.isValid() ? c : QColor(Qt::white);
}

quint64 mix(quint64 x)
{
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

double rnd(quint64 seed, quint64 id, int channel)
{
    return double(mix(seed * 0x2545f4914f6cdd1dull ^ mix(id * 0x9e3779b1ull + quint64(channel))) >> 11)
           * (1.0 / 9007199254740992.0);
}

double lattice(qint64 ix, qint64 iy, qint64 iz, quint64 seed)
{
    return double(mix(seed ^ mix(quint64(ix) * 0x9e3779b97f4a7c15ull ^ mix(quint64(iy) * 0xc2b2ae3d27d4eb4full ^ quint64(iz))))
                  >> 11)
           * (1.0 / 9007199254740992.0);
}

double smooth(double t)
{
    return t * t * (3.0 - 2.0 * t);
}

double valueNoise(double x, double y, double z, quint64 seed)
{
    const double fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
    const qint64 ix = qint64(fx), iy = qint64(fy), iz = qint64(fz);
    const double tx = smooth(x - fx), ty = smooth(y - fy), tz = smooth(z - fz);
    const auto at = [&](int dx, int dy, int dz) { return lattice(ix + dx, iy + dy, iz + dz, seed); };
    const auto lerp = [](double a, double b, double t) { return a + (b - a) * t; };
    const double x00 = lerp(at(0, 0, 0), at(1, 0, 0), tx);
    const double x10 = lerp(at(0, 1, 0), at(1, 1, 0), tx);
    const double x01 = lerp(at(0, 0, 1), at(1, 0, 1), tx);
    const double x11 = lerp(at(0, 1, 1), at(1, 1, 1), tx);
    return lerp(lerp(x00, x10, ty), lerp(x01, x11, ty), tz);
}

struct State
{
    qint64 step = 0;
    double acc = 0.0;
    quint64 nextId = 0;
    qint64 nextBurst = 0;
    std::vector<Particle> alive;
};

Particle makeParticle(const Params &p, quint64 seed, quint64 id, double x, double y)
{
    const double dir = (p.angle + (rnd(seed, id, 2) - 0.5) * p.spread) * kPi / 180.0;
    const double speed = std::max(0.0, p.speed * (1.0 + (rnd(seed, id, 3) * 2.0 - 1.0) * p.speedVar));
    Particle q;
    q.id = quint32(id);
    q.x = float(x);
    q.y = float(y);
    q.vx = float(std::cos(dir) * speed);
    q.vy = float(std::sin(dir) * speed);
    q.life = float(std::max(0.05, p.life * (1.0 + (rnd(seed, id, 4) * 2.0 - 1.0) * p.lifeVar)));
    q.spin = float(p.spin + (rnd(seed, id, 5) * 2.0 - 1.0) * p.spinVar);
    q.sizeK = float(std::max(0.1, 1.0 + (rnd(seed, id, 6) * 2.0 - 1.0) * p.sizeVar));
    q.hue = float(rnd(seed, id, 7));
    q.rot = p.randomRotation ? float(rnd(seed, id, 8) * 360.0) : 0.0f;
    return q;
}

void spawn(State &s, const Params &p, quint64 seed, double aspect, double burstX, double burstY, bool fromBurstPoint)
{
    if (int(s.alive.size()) >= kMaxAlive) {
        ++s.nextId;
        return;
    }
    const double width = kUnitsHigh * aspect;
    const quint64 id = s.nextId++;
    double x = p.emitterX * width;
    double y = p.emitterY * kUnitsHigh;
    if (fromBurstPoint) {
        x = burstX;
        y = burstY;
    } else {
        const double u = rnd(seed, id, 0);
        const double v = rnd(seed, id, 1);
        switch (p.shape) {
        case EmitterShape::Point:
            break;
        case EmitterShape::Line:
            x += (u - 0.5) * p.emitterW * width;
            break;
        case EmitterShape::Rectangle:
            x += (u - 0.5) * p.emitterW * width;
            y += (v - 0.5) * p.emitterH * kUnitsHigh;
            break;
        case EmitterShape::Circle: {
            const double r = std::sqrt(u);
            const double th = 2.0 * kPi * v;
            x += std::cos(th) * r * p.emitterW * width * 0.5;
            y += std::sin(th) * r * p.emitterH * kUnitsHigh * 0.5;
            break;
        }
        case EmitterShape::TextMask:
            // Text-mask particles are seeded from the glyph pixels, not this emitter.
            break;
        }
    }
    s.alive.push_back(makeParticle(p, seed, id, x, y));
}

void stepPhysics(State &s, const Params &p, quint64 seed, double t)
{
    const double dt = kStep;
    const double drag = std::exp(-p.drag * dt);
    const double freq = p.turbulenceScale / 200.0;
    for (Particle &q : s.alive) {
        q.vx += float(p.wind * dt);
        q.vy += float(p.gravity * dt);
        if (p.turbulence > 0.0) {
            const double fx = (valueNoise(q.x * freq, q.y * freq, t * 0.5, seed) * 2.0 - 1.0) * p.turbulence;
            const double fy = (valueNoise(q.x * freq + 31.7, q.y * freq - 17.3, t * 0.5, seed + 1) * 2.0 - 1.0) * p.turbulence;
            q.vx += float(fx * dt);
            q.vy += float(fy * dt);
        }
        q.vx *= float(drag);
        q.vy *= float(drag);
        q.x += q.vx * float(dt);
        q.y += q.vy * float(dt);
        q.rot += q.spin * float(dt);
        q.age += float(dt);
    }
    s.alive.erase(std::remove_if(s.alive.begin(), s.alive.end(), [](const Particle &q) { return q.age >= q.life; }),
                  s.alive.end());
}

void advance(State &s, const ProceduralSource &source, double aspect, quint64 seed, double t0)
{
    const double t = t0 + double(s.step) * kStep;
    const TimeUs us = std::max<TimeUs>(0, secondsToUs(t));
    const Params p = Params::read(source, us);
    const double dt = kStep;
    stepPhysics(s, p, seed, t);

    if (p.rate > 0.0) {
        s.acc += p.rate * dt;
        const int n = int(s.acc);
        s.acc -= n;
        for (int i = 0; i < n; ++i)
            spawn(s, p, seed, aspect, 0, 0, false);
    }

    const bool repeating = p.burstEvery > 0.0;
    while (p.burst > 0 && t + 1e-9 >= double(s.nextBurst) * p.burstEvery && (repeating || s.nextBurst == 0)) {
        const quint64 burstKey = 0x100000000ull + quint64(s.nextBurst);
        double bx = 0, by = 0;
        if (p.burstAtPoint) {
            const double width = kUnitsHigh * aspect;
            bx = p.emitterX * width;
            by = p.emitterY * kUnitsHigh;
            if (p.shape != EmitterShape::Point) {
                const double u = rnd(seed, burstKey, 0), v = rnd(seed, burstKey, 1);
                bx += (u - 0.5) * p.emitterW * width;
                if (p.shape == EmitterShape::Rectangle || p.shape == EmitterShape::Circle)
                    by += (v - 0.5) * p.emitterH * kUnitsHigh;
            }
        }
        for (int i = 0; i < p.burst; ++i)
            spawn(s, p, seed, aspect, bx, by, p.burstAtPoint);
        ++s.nextBurst;
        if (!repeating)
            break;
    }
    ++s.step;
}

struct Entry
{
    quint64 key = 0;
    std::map<qint64, State> checkpoints;
    State last;
    bool hasLast = false;
};

QMutex g_mutex;
QHash<QString, Entry> g_cache;

quint64 sourceKey(const ProceduralSource &source, double aspect)
{
    const QByteArray bytes = QJsonDocument(source.toJson()).toJson(QJsonDocument::Compact);
    return quint64(qHash(bytes, 0x5eed)) ^ (quint64(qHash(QByteArray::number(aspect, 'g', 8), 7)) << 32);
}

Frame finish(const State &s, double t0, double t)
{
    const double rem = std::max(0.0, t - (t0 + double(s.step) * kStep));
    Frame out;
    out.particles = s.alive;
    if (rem > 0.0) {
        for (Particle &q : out.particles) {
            q.x += q.vx * float(rem);
            q.y += q.vy * float(rem);
            q.rot += q.spin * float(rem);
            q.age += float(rem);
        }
    }
    return out;
}

} // namespace

Params Params::read(const ProceduralSource &source, TimeUs t)
{
    Params p;
    p.shape = EmitterShape(std::clamp(int(num(source, "emitterShape", t)), 0, 3));
    p.emitterX = num(source, "emitter.x", t);
    p.emitterY = num(source, "emitter.y", t);
    p.emitterW = num(source, "emitterW", t);
    p.emitterH = num(source, "emitterH", t);
    p.rate = num(source, "rate", t);
    p.burst = int(num(source, "burst", t));
    p.burstEvery = num(source, "burstEvery", t);
    p.burstAtPoint = flag(source, "burstAtPoint", t);
    p.prewarm = num(source, "prewarm", 0);
    p.life = num(source, "life", t);
    p.lifeVar = num(source, "lifeVar", t);
    p.speed = num(source, "speed", t);
    p.speedVar = num(source, "speedVar", t);
    p.angle = num(source, "angle", t);
    p.spread = num(source, "spread", t);
    p.gravity = num(source, "gravity", t);
    p.wind = num(source, "wind", t);
    p.drag = num(source, "drag", t);
    p.turbulence = num(source, "turbulence", t);
    p.turbulenceScale = num(source, "turbulenceScale", t);
    p.spin = num(source, "spin", t);
    p.spinVar = num(source, "spinVar", t);
    p.randomRotation = flag(source, "randomRotation", t);
    p.alignVelocity = flag(source, "alignVelocity", t);
    p.stretch = num(source, "stretch", t);
    p.sprite = int(num(source, "sprite", t));
    p.spriteImage = source.parameters.value(QStringLiteral("spriteImage")).toString();
    p.additive = int(num(source, "blend", t)) == 1;
    p.size = num(source, "size", t);
    p.sizeVar = num(source, "sizeVar", t);
    p.sizeEnd = num(source, "sizeEnd", t);
    const double mode = num(source, "opacityMode", t);
    p.opacityMode = std::isfinite(mode) && std::lround(std::clamp(mode, 0.0, 1.0)) == 1
                        ? OpacityMode::Fade
                        : OpacityMode::Linear;
    p.opacity = num(source, "opacity", t);
    p.opacityEnd = num(source, "opacityEnd", t);
    const auto timeValue = [](double v) { return std::isfinite(v) && v > 0.0 ? v : 0.0; };
    p.fadeInTime = timeValue(num(source, "fadeInTime", t));
    p.fadeOutTime = timeValue(num(source, "fadeOutTime", t));
    p.colorStart = colorOf(source, "colorStart");
    p.colorMid = colorOf(source, "colorMid");
    p.colorEnd = colorOf(source, "colorEnd");
    p.rainbow = flag(source, "rainbow", t);
    return p;
}

double opacityAt(const Params &p, const Particle &q, double lifeFraction)
{
    if (p.opacityMode == OpacityMode::Linear)
        return p.opacity + (p.opacityEnd - p.opacity) * lifeFraction;

    const double age = double(q.age);
    const double life = double(q.life);
    if (!(life > 0.0) || age >= life)
        return 0.0;
    const double a = std::max(0.0, age);
    double fadeIn = std::max(0.0, p.fadeInTime);
    double fadeOut = std::max(0.0, p.fadeOutTime);
    const double sum = fadeIn + fadeOut;
    if (!std::isfinite(sum) || sum > life) {
        // The sum above may have overflowed; compute the ratio without using that sum as a denominator.
        double ratio = 0.0;
        if (fadeIn > 0.0 && fadeOut > 0.0) {
            ratio = fadeIn >= fadeOut ? 1.0 / (1.0 + fadeOut / fadeIn)
                                      : (fadeIn / fadeOut) / (1.0 + fadeIn / fadeOut);
        } else if (fadeIn > 0.0) {
            ratio = 1.0;
        }
        fadeIn = life * ratio;
        fadeOut = life - fadeIn;
    }
    if (fadeIn > 0.0 && a < fadeIn)
        return std::clamp(a / fadeIn, 0.0, 1.0);
    if (fadeOut > 0.0 && a > life - fadeOut)
        return std::clamp((life - a) / fadeOut, 0.0, 1.0);
    return 1.0;
}

Frame simulateUncached(const ProceduralSource &source, double aspect, TimeUs clipTimeUs)
{
    const double t0 = -Params::read(source, 0).prewarm;
    const double t = std::max<double>(0.0, usToSeconds(clipTimeUs));
    const qint64 target = qint64(std::floor((t - t0) / kStep + 1e-9));
    State s;
    const quint64 seed = quint64(quint32(source.seed));
    while (s.step < target)
        advance(s, source, aspect, seed, t0);
    return finish(s, t0, t);
}

Frame simulate(const QString &cacheId, const ProceduralSource &source, double aspect, TimeUs clipTimeUs)
{
    const double t0 = -Params::read(source, 0).prewarm;
    const double t = std::max<double>(0.0, usToSeconds(clipTimeUs));
    const qint64 target = qint64(std::floor((t - t0) / kStep + 1e-9));
    const quint64 seed = quint64(quint32(source.seed));
    const quint64 key = sourceKey(source, aspect);

    QMutexLocker lock(&g_mutex);
    if (g_cache.size() > 32 && !g_cache.contains(cacheId))
        g_cache.clear();
    Entry &entry = g_cache[cacheId];
    if (entry.key != key) {
        entry = Entry{};
        entry.key = key;
    }

    State s;
    if (entry.hasLast && entry.last.step <= target) {
        s = entry.last;
    } else {
        auto it = entry.checkpoints.upper_bound(target);
        if (it != entry.checkpoints.begin()) {
            --it;
            s = it->second;
        }
    }
    // A checkpoint can be nearer than the last played frame when playback restarts behind it.
    if (!entry.checkpoints.empty()) {
        auto it = entry.checkpoints.upper_bound(target);
        if (it != entry.checkpoints.begin()) {
            --it;
            if (it->first > s.step)
                s = it->second;
        }
    }

    while (s.step < target) {
        advance(s, source, aspect, seed, t0);
        if (s.step % kCheckpointSteps == 0 && int(entry.checkpoints.size()) < kMaxCheckpoints
            && entry.checkpoints.find(s.step) == entry.checkpoints.end())
            entry.checkpoints.emplace(s.step, s);
    }
    entry.last = s;
    entry.hasLast = true;
    return finish(s, t0, t);
}

int cachedCheckpointCount(const QString &cacheId)
{
    QMutexLocker lock(&g_mutex);
    const auto it = g_cache.constFind(cacheId);
    return it == g_cache.constEnd() ? 0 : int(it->checkpoints.size());
}

// --- TextMask emitter -------------------------------------------------------------------------

namespace {

constexpr size_t kTextCheckpointBudget = 400000; // particles held in one entry's checkpoints
constexpr int kMaxTextCacheEntries = 16;

quint64 foldBits(quint64 h, float v)
{
    quint32 bits;
    std::memcpy(&bits, &v, sizeof(bits));
    return mix(h ^ bits);
}

quint64 lookKey(const TextAnimParticles &q)
{
    quint64 h = mix(quint64(q.mode) + 1);
    for (const double v : {q.rate, q.size, q.sizeVar, q.life, q.lifeVar, q.speed, q.speedVar, q.direction, q.spread,
                           q.gravity, q.wind, q.drag, q.turbulence})
        h = foldBits(h, float(v));
    h = mix(h ^ quint64(q.sprite) ^ (quint64(q.additive) << 8) ^ (quint64(q.textColor) << 9) ^ (quint64(q.seed) << 32));
    return mix(h ^ q.color.rgba());
}

struct TextEntry
{
    std::map<qint64, State> checkpoints;
    State last;
    bool hasLast = false;
    size_t stored = 0;
};

QHash<quint64, TextEntry> g_textCache;

quint64 textKey(const TextEmitter &e, const TextAnimParticles &q)
{
    return mix(e.key ^ mix(lookKey(q)));
}

bool grainFits(const State &s)
{
    return int(s.alive.size()) < textParticleCap();
}

// The sim keeps the sample a grain came from in `rgba`; colours are not part of the cached state, so a
// re-sampled colour reaches grains of an already simulated emitter. finishText resolves it.
Particle grainFor(const TextEmitter &e, const Params &p, quint64 seed, int sample, quint64 id, double age)
{
    const TextSample &sm = e.samples[size_t(sample)];
    Particle q = makeParticle(p, seed, id, sm.x, sm.y);
    q.rgba = quint32(sample);
    q.x += q.vx * float(age);
    q.y += q.vy * float(age);
    q.rot += q.spin * float(age);
    q.age = float(age);
    return q;
}

int sparkleSample(const TextEmitter &e, double t, quint64 seed, quint64 id)
{
    const double u = rnd(seed, id, 9);
    if (e.wordStart.empty())
        return e.samples.empty() ? -1 : std::min(int(u * double(e.samples.size())), int(e.samples.size()) - 1);
    int word = -1;
    for (size_t w = 0; w < e.wordStart.size(); ++w)
        if (double(e.wordStart[w]) <= t && t < double(e.wordEnd[w]))
            word = int(w);
    if (word < 0)
        return -1;
    const int first = e.wordFirst[size_t(word)], last = e.wordFirst[size_t(word) + 1];
    if (last <= first)
        return -1;
    return e.wordList[size_t(first + std::min(int(u * double(last - first)), last - first - 1))];
}

void advanceText(State &s, const TextEmitter &e, const Params &p, const TextAnimParticles &look, quint64 seed)
{
    const double t0 = double(s.step) * kStep;
    const double t1 = double(s.step + 1) * kStep;
    stepPhysics(s, p, seed, t0);
    if (e.mode == TextParticleMode::Sparkle) {
        s.acc += look.rate * kStep;
        const int n = int(s.acc);
        s.acc -= n;
        for (int i = 0; i < n; ++i) {
            const quint64 id = s.nextId++;
            const int sample = sparkleSample(e, t1, seed, id);
            if (sample >= 0 && grainFits(s)) {
                s.alive.push_back(grainFor(e, p, seed, sample, id, 0.0));
            }
        }
    } else {
        while (size_t(s.nextId) < e.order.size()) {
            const int sample = e.order[size_t(s.nextId)];
            const double at = double(e.emitAt[size_t(sample)]);
            if (at >= t1)
                break;
            ++s.nextId;
            if (grainFits(s))
                s.alive.push_back(grainFor(e, p, seed, sample, quint64(sample), t1 - at));
        }
    }
    ++s.step;
}

Frame finishText(const State &s, const TextEmitter &e, const Params &p, const TextAnimParticles &look, quint64 seed,
                 double simT)
{
    const double rem = std::max(0.0, simT - double(s.step) * kStep);
    Frame out;
    out.particles.reserve(s.alive.size() + 16);
    out.particles = s.alive;
    if (rem > 0.0) {
        for (Particle &q : out.particles) {
            q.x += q.vx * float(rem);
            q.y += q.vy * float(rem);
            q.rot += q.spin * float(rem);
            q.age += float(rem);
        }
    }
    if (e.mode != TextParticleMode::Sparkle) {
        for (size_t i = size_t(s.nextId); i < e.order.size(); ++i) {
            const int sample = e.order[i];
            const double at = double(e.emitAt[size_t(sample)]);
            if (at > simT)
                break;
            if (int(out.particles.size()) < textParticleCap())
                out.particles.push_back(grainFor(e, p, seed, sample, quint64(sample), simT - at));
        }
    }
    for (Particle &q : out.particles)
        q.rgba = look.textColor ? e.samples[q.rgba].rgba : 0;
    return out;
}

qint64 textTarget(double simT)
{
    return qint64(std::floor(simT / kStep + 1e-9));
}

} // namespace

int textParticleCap()
{
#ifdef Q_OS_ANDROID
    return kMaxTextParticlesPhone;
#else
    return kMaxTextParticlesDesktop;
#endif
}

Params textParams(const TextAnimParticles &q)
{
    Params p;
    p.shape = EmitterShape::TextMask;
    p.life = q.life;
    p.lifeVar = q.lifeVar;
    p.speed = q.speed;
    p.speedVar = q.speedVar;
    p.angle = q.direction;
    p.spread = q.spread;
    p.gravity = q.gravity;
    p.wind = q.wind;
    p.drag = q.drag;
    p.turbulence = q.turbulence;
    p.turbulenceScale = 1.5;
    p.sprite = q.sprite;
    p.additive = q.additive;
    p.size = q.size;
    p.sizeVar = q.sizeVar;
    p.sizeEnd = q.mode == TextParticleMode::Sparkle ? 1.0 : 0.5;
    p.opacityMode = OpacityMode::Linear;
    p.opacity = 1.0;
    p.opacityEnd = 0.0;
    p.fadeInTime = 0.0;
    p.fadeOutTime = 0.0;
    p.colorStart = p.colorMid = p.colorEnd = q.color;
    p.twinkle = q.mode == TextParticleMode::Sparkle;
    return p;
}

void TextEmitter::finalize()
{
    const size_t n = samples.size();
    eventMin = eventMax = 0;
    if (n > 0) {
        eventMin = eventMax = samples[0].event;
        for (const TextSample &s : samples) {
            eventMin = std::min(eventMin, s.event);
            eventMax = std::max(eventMax, s.event);
        }
    }
    emitAt.resize(n);
    for (size_t i = 0; i < n; ++i)
        emitAt[i] = mode == TextParticleMode::Dust ? eventMax - samples[i].event : samples[i].event;
    order.resize(n);
    for (size_t i = 0; i < n; ++i)
        order[i] = int(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return emitAt[size_t(a)] != emitAt[size_t(b)] ? emitAt[size_t(a)] < emitAt[size_t(b)] : a < b; });

    wordFirst.clear();
    wordList.clear();
    const size_t words = wordStart.size();
    if (mode == TextParticleMode::Sparkle && words > 0) {
        wordFirst.assign(words + 1, 0);
        for (const TextSample &s : samples)
            ++wordFirst[std::min<size_t>(s.word, words - 1) + 1];
        for (size_t w = 0; w < words; ++w)
            wordFirst[w + 1] += wordFirst[w];
        wordList.resize(n);
        std::vector<int> fill(wordFirst.begin(), wordFirst.end() - 1);
        for (size_t i = 0; i < n; ++i)
            wordList[size_t(fill[std::min<size_t>(samples[i].word, words - 1)]++)] = int(i);
    }

    quint64 h = mix(quint64(mode) + 0x51);
    for (const TextSample &s : samples) {
        h = foldBits(h, s.x);
        h = foldBits(h, s.y);
        h = foldBits(h, s.event);
        h = mix(h ^ s.word);
    }
    for (size_t w = 0; w < words; ++w) {
        h = foldBits(h, wordStart[w]);
        h = foldBits(h, wordEnd[w]);
    }
    key = h;
}

double TextEmitter::simTime(double windowSec) const
{
    if (mode == TextParticleMode::Dust)
        return double(eventMax) - windowSec;
    return windowSec;
}

int TextEmitter::emittedCount(double windowSec) const
{
    if (mode == TextParticleMode::Sparkle)
        return 0;
    const double simT = simTime(windowSec);
    if (simT < 0.0)
        return 0;
    const auto it = std::upper_bound(order.begin(), order.end(), simT,
                                     [&](double v, int sample) { return v < double(emitAt[size_t(sample)]); });
    return int(it - order.begin());
}

Frame simulateTextUncached(const TextEmitter &emitter, const TextAnimParticles &look, double windowSec)
{
    const double simT = emitter.simTime(windowSec);
    if (simT < 0.0)
        return {};
    const Params p = textParams(look);
    const quint64 seed = quint64(quint32(look.seed));
    const qint64 target = textTarget(simT);
    State s;
    while (s.step < target)
        advanceText(s, emitter, p, look, seed);
    return finishText(s, emitter, p, look, seed, simT);
}

Frame simulateText(const TextEmitter &emitter, const TextAnimParticles &look, double windowSec)
{
    const double simT = emitter.simTime(windowSec);
    if (simT < 0.0)
        return {};
    const Params p = textParams(look);
    const quint64 seed = quint64(quint32(look.seed));
    const qint64 target = textTarget(simT);
    const int interval = emitter.mode == TextParticleMode::Sparkle ? kSparkleCheckpointSteps : kTextCheckpointSteps;
    const quint64 key = textKey(emitter, look);

    QMutexLocker lock(&g_mutex);
    if (g_textCache.size() >= kMaxTextCacheEntries && !g_textCache.contains(key))
        g_textCache.clear();
    TextEntry &entry = g_textCache[key];

    // The last played frame or the nearest checkpoint behind the target, whichever is closer.
    const State *from = entry.hasLast && entry.last.step <= target ? &entry.last : nullptr;
    auto it = entry.checkpoints.upper_bound(target);
    if (it != entry.checkpoints.begin()) {
        --it;
        if (!from || it->first > from->step)
            from = &it->second;
    }
    if (from != &entry.last) {
        if (from)
            entry.last = *from;
        else
            entry.last = State{};
        entry.hasLast = true;
    }

    State &s = entry.last;
    while (s.step < target) {
        advanceText(s, emitter, p, look, seed);
        if (s.step % interval == 0 && entry.stored + s.alive.size() <= kTextCheckpointBudget
            && entry.checkpoints.find(s.step) == entry.checkpoints.end()) {
            entry.stored += s.alive.size();
            entry.checkpoints.emplace(s.step, s);
        }
    }
    return finishText(s, emitter, p, look, seed, simT);
}

int textCacheEntryCount()
{
    QMutexLocker lock(&g_mutex);
    return int(g_textCache.size());
}

int cachedTextCheckpointCount(const TextEmitter &emitter, const TextAnimParticles &look)
{
    QMutexLocker lock(&g_mutex);
    const auto it = g_textCache.constFind(textKey(emitter, look));
    return it == g_textCache.constEnd() ? 0 : int(it->checkpoints.size());
}

void clearCache()
{
    QMutexLocker lock(&g_mutex);
    g_cache.clear();
    g_textCache.clear();
}

} // namespace drift::particles
