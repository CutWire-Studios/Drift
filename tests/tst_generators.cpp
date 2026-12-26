#include <QtTest>

#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <limits>

#include "core/project/Project.h"
#include "core/project/sources/GeneratorKinds.h"
#include "core/text/TextScriptPresets.h"
#include "engine/compositor/ScriptedText.h"
#include "engine/procedural/TextScript.h"
#include "engine/render2d/generators/ParticleSim.h"

#ifdef DRIFT_WITH_SKIA
#include "engine/render2d/generators/SkiaGeneratorPainter.h"
#include "engine/render2d/skia/SkiaRuntime.h"
#endif

using namespace drift;

namespace {

ProceduralSource particleSource(const QString &presetId, int seed = 7)
{
    const GeneratorPreset *preset = generatorPreset(presetId);
    const GeneratorKind *kind = generatorKind(preset ? preset->kindId : presetId);
    ProceduralSource s;
    s.packageId = kind->id;
    s.parameters = generatorDefaultParameters(*kind, preset ? preset->params : QMap<QString, QVariant>{});
    s.seed = seed;
    return s;
}

bool samePositions(const particles::Frame &a, const particles::Frame &b)
{
    if (a.particles.size() != b.particles.size())
        return false;
    for (size_t i = 0; i < a.particles.size(); ++i) {
        const particles::Particle &p = a.particles[i];
        const particles::Particle &q = b.particles[i];
        if (p.x != q.x || p.y != q.y || p.age != q.age || p.id != q.id || p.rot != q.rot)
            return false;
    }
    return true;
}

particles::TextEmitter textEmitter(TextParticleMode mode, int count, float span = 1.0f)
{
    particles::TextEmitter e;
    e.mode = mode;
    for (int i = 0; i < count; ++i) {
        particles::TextSample s;
        s.x = float(i % 200);
        s.y = float(i / 200);
        s.event = span * float(i % 200) / 200.0f;
        s.word = quint16((i % 200) < 100 ? 0 : 1);
        e.samples.push_back(s);
    }
    e.finalize();
    return e;
}

bool sameGrains(const particles::Frame &a, const particles::Frame &b)
{
    if (!samePositions(a, b))
        return false;
    for (size_t i = 0; i < a.particles.size(); ++i)
        if (a.particles[i].rgba != b.particles[i].rgba || a.particles[i].vx != b.particles[i].vx)
            return false;
    return true;
}

particles::Particle particleAt(double age, double life)
{
    particles::Particle q;
    q.age = float(age);
    q.life = float(life);
    return q;
}

double opacityOf(const particles::Params &p, double age, double life)
{
    const particles::Particle q = particleAt(age, life);
    const double lifeFraction = life > 0.0 ? std::clamp(age / life, 0.0, 1.0) : 0.0;
    return particles::opacityAt(p, q, lifeFraction);
}

ProceduralSource controlledParticleSource()
{
    const GeneratorKind *kind = generatorKind(QStringLiteral("gen.particles"));
    ProceduralSource s;
    s.packageId = kind->id;
    s.seed = 11;
    s.parameters = generatorDefaultParameters(*kind);
    const auto set = [&](const char *key, const QVariant &value) {
        s.parameters.insert(QString::fromLatin1(key), value);
    };
    set("rate", 0.0);
    set("burst", 1);
    set("burstEvery", 0.0);
    set("burstAtPoint", true);
    set("emitterShape", 0);
    set("emitter.x", 0.5);
    set("emitter.y", 0.5);
    set("life", 10.0);
    set("lifeVar", 0.0);
    set("speed", 0.0);
    set("speedVar", 0.0);
    set("gravity", 0.0);
    set("wind", 0.0);
    set("drag", 0.0);
    set("turbulence", 0.0);
    set("spin", 0.0);
    set("spinVar", 0.0);
    set("size", 80.0);
    set("sizeVar", 0.0);
    set("sizeEnd", 1.0);
    set("sprite", 3);
    set("blend", 0);
    set("opacityMode", 1);
    set("fadeInTime", 2.0);
    set("fadeOutTime", 3.0);
    set("colorStart", QStringLiteral("#ffffffff"));
    set("colorMid", QStringLiteral("#ffffffff"));
    set("colorEnd", QStringLiteral("#ffffffff"));
    set("randomRotation", false);
    set("prewarm", 0.0);
    set("alignVelocity", false);
    set("rainbow", false);
    return s;
}

} // namespace

class GeneratorsTest : public QObject
{
    Q_OBJECT

private slots:
    void kindsAndPresetsAreConsistent();
    void projectRoundTrip();
    void olderProjectsLoadWithoutScripts();
    void particleSimIsDeterministic();
    void particleCheckpointsAreKept();
    void particleEmitterKeyframesMoveTheSpawn();
    void particleBurstAndPrewarm();
    void opacityBehaviorAndFadeMath();
    void opacityFadeEdgesAndLifeVariation();
    void opacityInvalidValuesAndOldProjects();
    void textProfilesStayLinearAndUnchanged();
    void presetsAndSimulationStayUnchanged();
    void textParticlesAreDeterministic();
    void textParticleCapHolds();
    void textParticlesFollowRevealOrder();
    void textSparkleShedsFromTheActiveWord();
    void textScriptResults();
    void textScriptErrorsAndLimits();
    void textScriptPresetsRun();
    void scriptedTextFindsSourceTime();
#ifdef DRIFT_WITH_SKIA
    void paintersDrawEveryKind();
    void paintersAreDeterministic();
    void solidAndTimeDrivenFlags();
    void fadePainterRendersAlphaSpritesAndImages();
    void fadePainterBlendModesAndOpacityModes();
    void fadePresetsRenderAndStayDeterministic();
#endif
};

void GeneratorsTest::kindsAndPresetsAreConsistent()
{
    QVERIFY(generatorKinds().size() >= 8);
    for (const GeneratorKind &kind : generatorKinds()) {
        QVERIFY2(kind.id.startsWith(QLatin1String("gen.")), qPrintable(kind.id));
        QVERIFY(!kind.parameters.isEmpty()
                || kind.id == QLatin1String("gen.solid") || kind.id == QLatin1String("gen.transparent"));
        QSet<QString> keys;
        for (const EffectParamSpec &spec : kind.parameters) {
            QVERIFY2(!keys.contains(spec.key), qPrintable(kind.id + " duplicate " + spec.key));
            keys.insert(spec.key);
            if (spec.isEnum())
                QVERIFY(spec.options.size() >= 2);
        }
        const QMap<QString, QVariant> defaults = generatorDefaultParameters(kind);
        for (const EffectParamSpec &spec : kind.parameters) {
            if (spec.isVec2())
                QVERIFY(defaults.contains(spec.key + QStringLiteral(".x")));
            else
                QVERIFY2(defaults.contains(spec.key), qPrintable(spec.key));
        }
    }
    const GeneratorKind *transparent = generatorKind(QStringLiteral("gen.transparent"));
    QVERIFY(transparent);
    QVERIFY(transparent->parameters.isEmpty());
    QVERIFY(!transparent->timeDriven);
    QCOMPARE(generatorPresets().size(), 8);
    for (const GeneratorPreset &preset : generatorPresets()) {
        const GeneratorKind *kind = generatorKind(preset.kindId);
        QVERIFY(kind);
        for (auto it = preset.params.constBegin(); it != preset.params.constEnd(); ++it) {
            bool known = false;
            for (const EffectParamSpec &spec : kind->parameters)
                known = known || spec.key == it.key() || it.key().startsWith(spec.key + QLatin1Char('.'));
            QVERIFY2(known, qPrintable(preset.id + " sets unknown " + it.key()));
        }
    }
}

void GeneratorsTest::projectRoundTrip()
{
    QCOMPARE(Project::kCurrentVersion, 57);
    Project project;
    project.tracks().clear();
    Track track;
    track.type = TrackType::Shape;
    Clip gen;
    gen.id = QStringLiteral("g1");
    gen.type = ClipType::Generator;
    gen.timelineDuration = secondsToUs(4);
    gen.procedural = particleSource(QStringLiteral("particles.confetti"), 42);
    KeyframeTrack<double> ex;
    ex.setKeyframe(0, 0.2);
    ex.setKeyframe(secondsToUs(2), 0.8);
    gen.procedural.paramKeyframes.insert(QStringLiteral("emitter.x"), ex);
    track.clips.append(gen);

    Track textTrack;
    textTrack.type = TrackType::Text;
    Clip text;
    text.id = QStringLiteral("t1");
    text.type = ClipType::Text;
    text.timelineDuration = secondsToUs(2);
    text.textScript = QStringLiteral("return timecode(ctx.timeline, ctx.fps)\n");
    textTrack.clips.append(text);
    project.tracks().append(track);
    project.tracks().append(textTrack);

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), Project::kCurrentVersion);
    const auto loadedParsed = Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const Project loaded = *loadedParsed;
    const Clip &g = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(g.type, ClipType::Generator);
    QCOMPARE(g.procedural.packageId, QStringLiteral("gen.particles"));
    QCOMPARE(g.procedural.seed, 42);
    QCOMPARE(g.procedural.parameters, gen.procedural.parameters);
    QVERIFY(g.procedural.paramKeyframes.contains(QStringLiteral("emitter.x")));
    QCOMPARE(g.procedural.paramKeyframes.value(QStringLiteral("emitter.x")).evaluateAt(secondsToUs(1)), 0.5);
    QCOMPARE(loaded.tracks().at(1).clips.at(0).textScript, text.textScript);
    QCOMPARE(clipTypeFromString(clipTypeToString(ClipType::Generator)), ClipType::Generator);
}

void GeneratorsTest::olderProjectsLoadWithoutScripts()
{
    Project project;
    project.tracks().clear();
    Track textTrack;
    textTrack.type = TrackType::Text;
    Clip text;
    text.id = QStringLiteral("t1");
    text.type = ClipType::Text;
    text.textContent = QStringLiteral("hello");
    textTrack.clips.append(text);
    project.tracks().append(textTrack);
    QJsonObject json = project.toJson();
    json.insert(QStringLiteral("version"), 33);
    const auto loadedParsed = Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks().at(0).clips.at(0).textScript, QString());
    QCOMPARE(loaded.tracks().at(0).clips.at(0).textContent, QStringLiteral("hello"));
}

void GeneratorsTest::particleSimIsDeterministic()
{
    particles::clearCache();
    const ProceduralSource source = particleSource(QStringLiteral("particles.fireworks"));
    const double aspect = 16.0 / 9.0;
    const TimeUs t = secondsToUs(3.37);

    const particles::Frame direct = particles::simulateUncached(source, aspect, t);
    QVERIFY(!direct.particles.empty());

    // Cached, reached by scrubbing forward in jumps, backwards, then straight there.
    particles::simulate(QStringLiteral("c"), source, aspect, secondsToUs(1.0));
    particles::simulate(QStringLiteral("c"), source, aspect, secondsToUs(5.0));
    particles::simulate(QStringLiteral("c"), source, aspect, secondsToUs(0.5));
    const particles::Frame scrubbed = particles::simulate(QStringLiteral("c"), source, aspect, t);
    QVERIFY(samePositions(direct, scrubbed));

    // Frame by frame at 30 fps, the way playback and export step.
    particles::clearCache();
    particles::Frame stepped;
    for (TimeUs us = 0; us <= t; us += 33333)
        stepped = particles::simulate(QStringLiteral("p"), source, aspect, us);
    const particles::Frame again = particles::simulateUncached(source, aspect, 33333 * (t / 33333));
    QVERIFY(samePositions(stepped, again));

    ProceduralSource other = source;
    other.seed = 8;
    QVERIFY(!samePositions(direct, particles::simulateUncached(other, aspect, t)));
}

void GeneratorsTest::particleCheckpointsAreKept()
{
    particles::clearCache();
    const ProceduralSource source = particleSource(QStringLiteral("particles.sparks"));
    particles::simulate(QStringLiteral("cp"), source, 16.0 / 9.0, secondsToUs(6.0));
    QCOMPARE(particles::cachedCheckpointCount(QStringLiteral("cp")), 3);
    // Editing the clip drops the checkpoints of the old parameters.
    ProceduralSource edited = source;
    edited.parameters.insert(QStringLiteral("gravity"), 50.0);
    particles::simulate(QStringLiteral("cp"), edited, 16.0 / 9.0, secondsToUs(1.0));
    QCOMPARE(particles::cachedCheckpointCount(QStringLiteral("cp")), 0);
}

void GeneratorsTest::particleEmitterKeyframesMoveTheSpawn()
{
    ProceduralSource source = particleSource(QStringLiteral("particles.sparks"));
    source.parameters.insert(QStringLiteral("gravity"), 0.0);
    source.parameters.insert(QStringLiteral("speed"), 0.0);
    source.parameters.insert(QStringLiteral("drag"), 0.0);
    source.parameters.insert(QStringLiteral("life"), 30.0);
    KeyframeTrack<double> ex;
    ex.setKeyframe(0, 0.1);
    ex.setKeyframe(secondsToUs(4), 0.9);
    source.paramKeyframes.insert(QStringLiteral("emitter.x"), ex);
    const double aspect = 2.0;
    const particles::Frame f = particles::simulateUncached(source, aspect, secondsToUs(4.0));
    QVERIFY(f.particles.size() > 100);
    float lo = 1e9f, hi = -1e9f;
    for (const particles::Particle &p : f.particles) {
        lo = std::min(lo, p.x);
        hi = std::max(hi, p.x);
    }
    // Early particles spawned near x = 0.1 * 2000, late ones near 0.9 * 2000.
    QVERIFY(lo < 400.0f);
    QVERIFY(hi > 1500.0f);
}

void GeneratorsTest::particleBurstAndPrewarm()
{
    ProceduralSource burst = particleSource(QStringLiteral("particles.confetti"));
    const particles::Frame early = particles::simulateUncached(burst, 1.0, secondsToUs(0.1));
    QCOMPARE(int(early.particles.size()), 160);

    ProceduralSource snow = particleSource(QStringLiteral("particles.snow"));
    const particles::Frame start = particles::simulateUncached(snow, 1.0, 0);
    QVERIFY2(start.particles.size() > 500, "pre-warmed snow is already falling at the clip start");
    snow.parameters.insert(QStringLiteral("prewarm"), 0.0);
    QVERIFY(particles::simulateUncached(snow, 1.0, 0).particles.empty());
}

void GeneratorsTest::opacityBehaviorAndFadeMath()
{
    const GeneratorKind *kind = generatorKind(QStringLiteral("gen.particles"));
    QVERIFY(kind);
    const EffectParamSpec *modeSpec = nullptr;
    const EffectParamSpec *fadeInSpec = nullptr;
    const EffectParamSpec *fadeOutSpec = nullptr;
    for (const EffectParamSpec &spec : kind->parameters) {
        if (spec.key == QLatin1String("opacityMode"))
            modeSpec = &spec;
        else if (spec.key == QLatin1String("fadeInTime"))
            fadeInSpec = &spec;
        else if (spec.key == QLatin1String("fadeOutTime"))
            fadeOutSpec = &spec;
    }
    QVERIFY(modeSpec && modeSpec->isEnum());
    QVERIFY(modeSpec->options.contains(QStringLiteral("Linear")));
    QVERIFY(modeSpec->options.contains(QStringLiteral("Fade in/out")));
    QCOMPARE(modeSpec->defaultValue, 0.0);
    QVERIFY(fadeInSpec && fadeInSpec->type == EffectParamType::Float);
    QVERIFY(fadeOutSpec && fadeOutSpec->type == EffectParamType::Float);
    QCOMPARE(fadeInSpec->min, 0.0);
    QCOMPARE(fadeInSpec->max, 30.0);
    QCOMPARE(fadeInSpec->defaultValue, 0.5);
    QCOMPARE(fadeOutSpec->min, 0.0);
    QCOMPARE(fadeOutSpec->max, 30.0);
    QCOMPARE(fadeOutSpec->defaultValue, 0.5);

    const QMap<QString, QVariant> defaults = generatorDefaultParameters(*kind);
    QCOMPARE(defaults.value(QStringLiteral("opacityMode")).toInt(), 0);
    QCOMPARE(defaults.value(QStringLiteral("fadeInTime")).toDouble(), 0.5);
    QCOMPARE(defaults.value(QStringLiteral("fadeOutTime")).toDouble(), 0.5);

    for (const GeneratorPreset &preset : generatorPresets()) {
        QVERIFY2(!preset.params.contains(QStringLiteral("opacityMode")), qPrintable(preset.id));
        QVERIFY2(!preset.params.contains(QStringLiteral("fadeInTime")), qPrintable(preset.id));
        QVERIFY2(!preset.params.contains(QStringLiteral("fadeOutTime")), qPrintable(preset.id));
    }

    particles::Params linear;
    linear.opacityMode = particles::OpacityMode::Linear;
    linear.opacity = 0.25;
    linear.opacityEnd = 0.9;
    linear.fadeInTime = 7.0;
    linear.fadeOutTime = 11.0;
    for (double age : {0.0, 0.1, 1.0, 3.5, 9.9, 10.0, 12.0}) {
        const double lifeFraction = std::clamp(age / 10.0, 0.0, 1.0);
        const double expected = linear.opacity + (linear.opacityEnd - linear.opacity) * lifeFraction;
        QVERIFY(std::abs(opacityOf(linear, age, 10.0) - expected) < 1e-12);
    }

    particles::Params fade;
    fade.opacityMode = particles::OpacityMode::Fade;
    fade.opacity = 0.0; // ignored in Fade, even when both legacy endpoints are zero
    fade.opacityEnd = 0.0;
    fade.fadeInTime = 2.0;
    fade.fadeOutTime = 3.0;
    const auto near = [](double got, double expected) { return std::abs(got - expected) < 1e-6; };
    QVERIFY(near(opacityOf(fade, 0.0, 10.0), 0.0));
    QVERIFY(near(opacityOf(fade, 1.0, 10.0), 0.5));
    QVERIFY(near(opacityOf(fade, 2.0, 10.0), 1.0));
    QVERIFY(near(opacityOf(fade, 5.0, 10.0), 1.0));
    QVERIFY(near(opacityOf(fade, 7.0, 10.0), 1.0));
    QVERIFY(near(opacityOf(fade, 8.5, 10.0), 0.5));
    QVERIFY(near(opacityOf(fade, 9.5, 10.0), 0.5 / 3.0));
    QVERIFY(near(opacityOf(fade, 10.0, 10.0), 0.0));
    QVERIFY(near(opacityOf(fade, 11.0, 10.0), 0.0));
    for (int i = 0; i <= 120; ++i) {
        const double v = opacityOf(fade, i * 0.1, 10.0);
        QVERIFY(v >= 0.0 && v <= 1.0);
    }
}

void GeneratorsTest::opacityFadeEdgesAndLifeVariation()
{
    const auto near = [](double got, double expected) { return std::abs(got - expected) < 1e-5; };
    particles::Params p;
    p.opacityMode = particles::OpacityMode::Fade;

    p.fadeInTime = 0.0;
    p.fadeOutTime = 3.0;
    QVERIFY(near(opacityOf(p, 0.0, 10.0), 1.0));
    QVERIFY(near(opacityOf(p, 7.0, 10.0), 1.0));
    QVERIFY(near(opacityOf(p, 8.5, 10.0), 0.5));
    QVERIFY(near(opacityOf(p, 10.0, 10.0), 0.0));

    p.fadeInTime = 2.0;
    p.fadeOutTime = 0.0;
    QVERIFY(near(opacityOf(p, 0.0, 10.0), 0.0));
    QVERIFY(near(opacityOf(p, 1.0, 10.0), 0.5));
    QVERIFY(near(opacityOf(p, 2.0, 10.0), 1.0));
    QVERIFY(near(opacityOf(p, 9.99, 10.0), 1.0));
    QVERIFY(near(opacityOf(p, 10.0, 10.0), 0.0));

    p.fadeInTime = 0.0;
    p.fadeOutTime = 0.0;
    QVERIFY(near(opacityOf(p, 0.0, 10.0), 1.0));
    QVERIFY(near(opacityOf(p, 9.99, 10.0), 1.0));
    QVERIFY(near(opacityOf(p, 10.0, 10.0), 0.0));

    // Transitions longer than the lifetime are scaled to the particle's real duration.
    p.fadeInTime = 2.0;
    p.fadeOutTime = 0.0;
    QVERIFY(near(opacityOf(p, 0.0, 0.5), 0.0));
    QVERIFY(near(opacityOf(p, 0.25, 0.5), 0.5));
    QVERIFY(near(opacityOf(p, 0.5, 0.5), 0.0));

    p.fadeInTime = 0.0;
    p.fadeOutTime = 2.0;
    QVERIFY(near(opacityOf(p, 0.0, 0.5), 1.0));
    QVERIFY(near(opacityOf(p, 0.25, 0.5), 0.5));
    QVERIFY(near(opacityOf(p, 0.5, 0.5), 0.0));

    // The sum exceeds the lifespan: preserve the 8:6 proportion and meet at one peak of 1.
    p.fadeInTime = 8.0;
    p.fadeOutTime = 6.0;
    const double scaledIn = 10.0 * 8.0 / 14.0;
    QVERIFY(near(opacityOf(p, 0.0, 10.0), 0.0));
    QVERIFY(near(opacityOf(p, scaledIn * 0.5, 10.0), 0.5));
    QVERIFY(near(opacityOf(p, scaledIn, 10.0), 1.0));
    QVERIFY(near(opacityOf(p, 10.0 - 0.5, 10.0), 0.5 / (10.0 - scaledIn)));
    for (int i = 0; i <= 200; ++i) {
        const double v = opacityOf(p, i * 0.05, 10.0);
        QVERIFY(std::isfinite(v) && v >= 0.0 && v <= 1.0);
    }

    // Huge equal times do not overflow into NaN; the proportion is 50/50.
    p.fadeInTime = std::numeric_limits<double>::max();
    p.fadeOutTime = std::numeric_limits<double>::max();
    QVERIFY(near(opacityOf(p, 2.5, 10.0), 0.5));
    QVERIFY(near(opacityOf(p, 5.0, 10.0), 1.0));
    QVERIFY(near(opacityOf(p, 7.5, 10.0), 0.5));

    // lifeVar: the same fade times follow each particle's own lifetime.
    p.fadeInTime = 2.0;
    p.fadeOutTime = 3.0;
    QVERIFY(near(opacityOf(p, 3.0, 4.0), 1.0 / 2.4));
    QVERIFY(near(opacityOf(p, 3.0, 12.0), 1.0));

    // Minimum particle lifetime.
    p.fadeInTime = 2.0;
    p.fadeOutTime = 3.0;
    QVERIFY(near(opacityOf(p, 0.0, 0.05), 0.0));
    QVERIFY(near(opacityOf(p, 0.01, 0.05), 0.5));
    QVERIFY(near(opacityOf(p, 0.025, 0.05), 0.025 / 0.03));
    QVERIFY(near(opacityOf(p, 0.05, 0.05), 0.0));
    QVERIFY(near(opacityOf(p, 1.0, 0.0), 0.0));

    // Fade times are evaluated at the clip time of the frame and shared by all live particles.
    ProceduralSource source = controlledParticleSource();
    KeyframeTrack<double> fadeInTrack;
    fadeInTrack.setKeyframe(0, 0.0);
    fadeInTrack.setKeyframe(secondsToUs(2.0), 2.0);
    source.paramKeyframes.insert(QStringLiteral("fadeInTime"), fadeInTrack);
    KeyframeTrack<double> fadeOutTrack;
    fadeOutTrack.setKeyframe(0, 3.0);
    fadeOutTrack.setKeyframe(secondsToUs(2.0), 5.0);
    source.paramKeyframes.insert(QStringLiteral("fadeOutTime"), fadeOutTrack);
    QCOMPARE(particles::Params::read(source, secondsToUs(1.0)).fadeInTime, 1.0);
    QCOMPARE(particles::Params::read(source, secondsToUs(2.0)).fadeInTime, 2.0);
    QCOMPARE(particles::Params::read(source, secondsToUs(1.0)).fadeOutTime, 4.0);
    QCOMPARE(source.resolvedAt(secondsToUs(1.0)).parameters.value(QStringLiteral("fadeInTime")).toDouble(), 1.0);
}

void GeneratorsTest::opacityInvalidValuesAndOldProjects()
{
    ProceduralSource old = controlledParticleSource();
    for (const QString &key : {QStringLiteral("opacityMode"), QStringLiteral("fadeInTime"), QStringLiteral("fadeOutTime")})
        old.parameters.remove(key);
    const particles::Params oldParams = particles::Params::read(old, 0);
    QVERIFY(oldParams.opacityMode == particles::OpacityMode::Linear);
    QCOMPARE(oldParams.opacity, 1.0);
    QCOMPARE(oldParams.opacityEnd, 0.0);

    ProceduralSource bad = controlledParticleSource();
    bad.parameters.insert(QStringLiteral("opacityMode"), -1);
    QVERIFY(particles::Params::read(bad, 0).opacityMode == particles::OpacityMode::Linear);
    bad.parameters.insert(QStringLiteral("opacityMode"), 99);
    QVERIFY(particles::Params::read(bad, 0).opacityMode == particles::OpacityMode::Fade);
    bad.parameters.insert(QStringLiteral("opacityMode"), std::numeric_limits<double>::quiet_NaN());
    QVERIFY(particles::Params::read(bad, 0).opacityMode == particles::OpacityMode::Linear);
    bad.parameters.insert(QStringLiteral("fadeInTime"), -3.0);
    bad.parameters.insert(QStringLiteral("fadeOutTime"), std::numeric_limits<double>::quiet_NaN());
    const particles::Params sanitized = particles::Params::read(bad, 0);
    QCOMPARE(sanitized.fadeInTime, 0.0);
    QCOMPARE(sanitized.fadeOutTime, 0.0);
    bad.parameters.insert(QStringLiteral("fadeInTime"), std::numeric_limits<double>::infinity());
    QCOMPARE(particles::Params::read(bad, 0).fadeInTime, 0.0);

    Project project;
    project.tracks().clear();
    Track track;
    track.type = TrackType::Shape;
    Clip clip;
    clip.id = QStringLiteral("fade-clip");
    clip.type = ClipType::Generator;
    clip.timelineDuration = secondsToUs(4.0);
    clip.procedural = controlledParticleSource();
    clip.procedural.parameters.insert(QStringLiteral("opacityMode"), 1);
    clip.procedural.parameters.insert(QStringLiteral("fadeInTime"), 2.5);
    clip.procedural.parameters.insert(QStringLiteral("fadeOutTime"), 3.5);
    KeyframeTrack<double> fadeInTrack;
    fadeInTrack.setKeyframe(0, 0.5);
    fadeInTrack.setKeyframe(secondsToUs(2.0), 2.5);
    clip.procedural.paramKeyframes.insert(QStringLiteral("fadeInTime"), fadeInTrack);
    track.clips.append(clip);
    project.tracks().append(track);

    const auto loaded = Project::fromJson(project.toJson());
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    const Clip &reopened = loaded->tracks().at(0).clips.at(0);
    QCOMPARE(reopened.procedural.parameters.value(QStringLiteral("opacityMode")).toInt(), 1);
    QCOMPARE(reopened.procedural.parameters.value(QStringLiteral("fadeInTime")).toDouble(), 2.5);
    QCOMPARE(reopened.procedural.parameters.value(QStringLiteral("fadeOutTime")).toDouble(), 3.5);
    QVERIFY(reopened.procedural.paramKeyframes.contains(QStringLiteral("fadeInTime")));
    QCOMPARE(reopened.procedural.paramKeyframes.value(QStringLiteral("fadeInTime")).evaluateAt(secondsToUs(1.0)), 1.5);
}

void GeneratorsTest::textProfilesStayLinearAndUnchanged()
{
    for (const TextParticleMode mode : {TextParticleMode::Disintegrate, TextParticleMode::Dust, TextParticleMode::Sparkle}) {
        TextAnimParticles look;
        look.mode = mode;
        look.life = 3.0;
        const particles::Params p = particles::textParams(look);
        QVERIFY(p.opacityMode == particles::OpacityMode::Linear);
        QCOMPARE(p.opacity, 1.0);
        QCOMPARE(p.opacityEnd, 0.0);
        QCOMPARE(p.fadeInTime, 0.0);
        QCOMPARE(p.fadeOutTime, 0.0);
        QCOMPARE(p.twinkle, mode == TextParticleMode::Sparkle);
        for (double fraction : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            const double age = fraction * 3.0;
            const double base = 1.0 - fraction;
            QVERIFY(std::abs(opacityOf(p, age, 3.0) - base) < 1e-6);
        }
    }
}

void GeneratorsTest::presetsAndSimulationStayUnchanged()
{
    particles::clearCache();
    for (const GeneratorPreset &preset : generatorPresets()) {
        ProceduralSource linear = particleSource(preset.id);
        ProceduralSource fade = linear;
        fade.parameters.insert(QStringLiteral("opacityMode"), 1);
        fade.parameters.insert(QStringLiteral("fadeInTime"), 0.2);
        fade.parameters.insert(QStringLiteral("fadeOutTime"), 0.5);
        for (double t : {0.5, 1.2, 3.3}) {
            const particles::Frame a = particles::simulateUncached(linear, 16.0 / 9.0, secondsToUs(t));
            const particles::Frame b = particles::simulateUncached(fade, 16.0 / 9.0, secondsToUs(t));
            QCOMPARE(b.particles.size(), a.particles.size());
            QVERIFY2(samePositions(a, b), qPrintable(preset.id));
        }
    }
}

void GeneratorsTest::textParticlesAreDeterministic()
{
    particles::clearCache();
    TextAnimParticles look;
    look.turbulence = 120.0;
    for (const TextParticleMode mode : {TextParticleMode::Disintegrate, TextParticleMode::Dust, TextParticleMode::Sparkle}) {
        look.mode = mode;
        const particles::TextEmitter emitter = textEmitter(mode, 2000, 1.4f);
        const double t = 1.1237;
        const particles::Frame direct = particles::simulateTextUncached(emitter, look, t);
        QVERIFY(!direct.particles.empty() || mode == TextParticleMode::Sparkle);

        // Forward past a few checkpoints, back before them, then onto the target.
        particles::simulateText(emitter, look, 0.9);
        particles::simulateText(emitter, look, 2.0);
        QVERIFY(particles::cachedTextCheckpointCount(emitter, look) > 0);
        particles::simulateText(emitter, look, 0.3);
        QVERIFY(sameGrains(direct, particles::simulateText(emitter, look, t)));
        QVERIFY(sameGrains(particles::simulateTextUncached(emitter, look, 0.31), particles::simulateText(emitter, look, 0.31)));
    }

    look.mode = TextParticleMode::Disintegrate;
    const particles::TextEmitter emitter = textEmitter(look.mode, 500);
    TextAnimParticles other = look;
    other.seed = look.seed + 1;
    QVERIFY(!sameGrains(particles::simulateTextUncached(emitter, look, 0.8), particles::simulateTextUncached(emitter, other, 0.8)));
}

void GeneratorsTest::textParticleCapHolds()
{
    particles::clearCache();
    TextAnimParticles look;
    look.life = 5.0;
    const particles::TextEmitter emitter = textEmitter(TextParticleMode::Disintegrate, particles::textParticleCap() + 10000, 0.5f);
    QVERIFY(int(emitter.samples.size()) > particles::textParticleCap());
    QCOMPARE(int(particles::simulateTextUncached(emitter, look, 1.0).particles.size()), particles::textParticleCap());
    QCOMPARE(int(particles::simulateText(emitter, look, 1.0).particles.size()), particles::textParticleCap());

    look.mode = TextParticleMode::Sparkle;
    look.rate = 2000.0;
    const particles::TextEmitter sparkle = textEmitter(look.mode, 300);
    QVERIFY(int(particles::simulateTextUncached(sparkle, look, 30.0).particles.size()) <= particles::textParticleCap());
}

void GeneratorsTest::textParticlesFollowRevealOrder()
{
    particles::clearCache();
    const particles::TextEmitter out = textEmitter(TextParticleMode::Disintegrate, 1000, 1.0f);
    QCOMPARE(out.emittedCount(-0.1), 0);
    QCOMPARE(out.emittedCount(1.5), int(out.samples.size()));
    for (size_t k = 1; k < out.order.size(); ++k)
        QVERIFY(out.samples[size_t(out.order[k])].x >= out.samples[size_t(out.order[k - 1])].x);
    // The pixels that have left by t are the ones whose events are due.
    const int half = out.emittedCount(0.5);
    QVERIFY(half > 0 && half < int(out.samples.size()));
    for (int k = 0; k < half; ++k)
        QVERIFY(out.samples[size_t(out.order[size_t(k)])].event <= 0.5f);
    QVERIFY(out.samples[size_t(out.order[size_t(half)])].event > 0.5f);

    // Every grain in flight at t has a home pixel that is already hidden.
    TextAnimParticles look;
    look.speed = 0.0;
    const particles::Frame frame = particles::simulateText(out, look, 0.5);
    QCOMPARE(int(frame.particles.size()), half);

    // Dust is the reverse: everything is hidden at the start, nothing once the last pixel has landed.
    const particles::TextEmitter in = textEmitter(TextParticleMode::Dust, 1000, 1.0f);
    QCOMPARE(in.emittedCount(0.0), int(in.samples.size()));
    QVERIFY(in.emittedCount(0.5) < int(in.samples.size()));
    QCOMPARE(in.emittedCount(in.eventMax + 0.01), 0);
    QVERIFY(particles::simulateText(in, look, in.eventMax + 0.01).particles.empty());
    // The left edge lands first, so the hidden pixels at 0.5 are the right-hand ones.
    for (int k = 0; k < in.emittedCount(0.5); ++k)
        QVERIFY(in.samples[size_t(in.order[size_t(k)])].event >= 0.5f);
}

void GeneratorsTest::textSparkleShedsFromTheActiveWord()
{
    particles::clearCache();
    particles::TextEmitter emitter = textEmitter(TextParticleMode::Sparkle, 400);
    emitter.wordStart = {0.0f, 1.0f};
    emitter.wordEnd = {1.0f, 2.0f};
    emitter.finalize();
    TextAnimParticles look;
    look.mode = TextParticleMode::Sparkle;
    look.speed = 0.0;
    look.life = 0.5;
    look.rate = 200.0;
    const particles::Frame first = particles::simulateText(emitter, look, 0.9);
    QVERIFY(!first.particles.empty());
    for (const particles::Particle &q : first.particles)
        QVERIFY(q.x < 100.0f);
    const particles::Frame second = particles::simulateText(emitter, look, 1.9);
    QVERIFY(!second.particles.empty());
    for (const particles::Particle &q : second.particles)
        QVERIFY(q.x >= 100.0f);
    QVERIFY(particles::simulateText(emitter, look, 2.8).particles.empty());
}

void GeneratorsTest::textScriptResults()
{
    TextScriptContext ctx;
    ctx.timelineTime = 3725.5;
    ctx.clipTime = 2.0;
    ctx.duration = 4.0;
    ctx.fps = 25;
    ctx.projectName = "demo";
    QCOMPARE(QString::fromStdString(evaluateTextScript("return timecode(ctx.timeline, ctx.fps)", ctx).text),
             QStringLiteral("01:02:05:12"));
    QCOMPARE(QString::fromStdString(evaluateTextScript("return ctx.frame", ctx).text), QStringLiteral("50"));
    QCOMPARE(QString::fromStdString(evaluateTextScript("return ctx.project .. '!'", ctx).text), QStringLiteral("demo!"));
    QCOMPARE(QString::fromStdString(evaluateTextScript("return {'a', 'b'}", ctx).text), QStringLiteral("a\nb"));
    QCOMPARE(QString::fromStdString(evaluateTextScript("return commas(lerp(0, 12500, ease('linear', ctx.progress)))", ctx).text),
             QStringLiteral("6,250"));
    QCOMPARE(QString::fromStdString(evaluateTextScript("return tostring(ctx.source)", ctx).text), QStringLiteral("nil"));
    ctx.hasSource = true;
    ctx.sourceTime = 10.0;
    QCOMPARE(QString::fromStdString(evaluateTextScript("return timecode(ctx.source or ctx.timeline, 25)", ctx).text),
             QStringLiteral("00:00:10:00"));
    // Same inputs, same text.
    const TextScriptResult a = evaluateTextScript("return string.format('%.3f', ctx.clipTime * 1.5)", ctx);
    const TextScriptResult b = evaluateTextScript("return string.format('%.3f', ctx.clipTime * 1.5)", ctx);
    QCOMPARE(a.text, b.text);
}

void GeneratorsTest::textScriptErrorsAndLimits()
{
    TextScriptContext ctx;
    TextScriptResult r = evaluateTextScript("return nope.x", ctx);
    QVERIFY(!r.error.empty());
    QVERIFY(r.text.empty());
    QVERIFY2(QString::fromStdString(r.error).contains(QStringLiteral("script:1")), r.error.c_str());

    r = evaluateTextScript("return (", ctx);
    QVERIFY(!r.error.empty());

    // The sandbox has no clock, files or randomness.
    QCOMPARE(QString::fromStdString(evaluateTextScript("return tostring(os) .. tostring(io) .. tostring(math.random)", ctx).text),
             QStringLiteral("nilnilnil"));

    QElapsedTimer timer;
    timer.start();
    r = evaluateTextScript("while true do end", ctx);
    QVERIFY(!r.error.empty());
    QVERIFY(timer.elapsed() < 2000);

    r = evaluateTextScript("return function() end", ctx);
    QVERIFY(!r.error.empty());
}

void GeneratorsTest::textScriptPresetsRun()
{
    TextScriptContext ctx;
    ctx.timelineTime = 12.0;
    ctx.clipTime = 1.5;
    ctx.duration = 3.0;
    QVERIFY(textScriptPresets().size() >= 7);
    for (const TextScriptPreset &preset : textScriptPresets()) {
        const TextScriptResult r = evaluateTextScript(preset.script.toStdString(), ctx);
        QVERIFY2(r.error.empty(), qPrintable(preset.id + ": " + QString::fromStdString(r.error)));
        QVERIFY2(!r.text.empty(), qPrintable(preset.id));
    }
    QCOMPARE(QString::fromStdString(evaluateTextScript(textScriptPreset(QStringLiteral("loader"))->script.toStdString(), ctx).text),
             QStringLiteral("#####-----  50%"));
    QCOMPARE(QString::fromStdString(evaluateTextScript(textScriptPreset(QStringLiteral("stopwatch"))->script.toStdString(), ctx).text),
             QStringLiteral("00:01.50"));
}

void GeneratorsTest::scriptedTextFindsSourceTime()
{
    Project project;
    project.tracks().clear();
    project.setFps(25);
    Track video;
    video.type = TrackType::Video;
    Clip v;
    v.id = QStringLiteral("v");
    v.type = ClipType::Video;
    v.timelineStart = secondsToUs(2);
    v.timelineDuration = secondsToUs(10);
    v.srcIn = secondsToUs(100);
    v.srcOut = secondsToUs(110);
    video.clips.append(v);
    Track textTrack;
    textTrack.type = TrackType::Text;
    Clip text;
    text.id = QStringLiteral("t");
    text.type = ClipType::Text;
    text.timelineStart = 0;
    text.timelineDuration = secondsToUs(12);
    text.textScript = QStringLiteral("return timecode(ctx.source or -1, ctx.fps)");
    textTrack.clips.append(text);
    project.tracks().append(video);
    project.tracks().append(textTrack);
    const ScriptedText r = scriptedTextAt(project, project.tracks().at(1).clips.at(0), secondsToUs(5));
    QVERIFY2(r.error.isEmpty(), qPrintable(r.error));
    QCOMPARE(r.text, QStringLiteral("00:01:43:00"));
}

#ifdef DRIFT_WITH_SKIA
namespace {

skia::GeneratorPaintRequest requestFor(const QString &id, TimeUs t, QSize size = QSize(320, 180))
{
    skia::GeneratorPaintRequest r;
    r.source = particleSource(id);
    r.resolved = r.source;
    r.clipId = QStringLiteral("clip-") + id;
    r.layoutRect = QRectF(0, 0, size.width(), size.height());
    r.renderScale = size.height() / 1080.0;
    r.clipTimeUs = t;
    r.textStyle.fontFamily = QStringLiteral("Inter");
    return r;
}

int inkOf(const QImage &image)
{
    int ink = 0;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x)
            ink += qAlpha(line[x]) > 8;
    }
    return ink;
}

skia::GeneratorPaintRequest requestForSource(const ProceduralSource &source, TimeUs t,
                                             QSize size = QSize(320, 180))
{
    skia::GeneratorPaintRequest r;
    r.source = source;
    r.resolved = source.resolvedAt(t);
    r.clipId = QStringLiteral("clip-fade-test");
    r.layoutRect = QRectF(0, 0, size.width(), size.height());
    r.renderScale = size.height() / 1080.0;
    r.clipTimeUs = t;
    r.textStyle.fontFamily = QStringLiteral("Inter");
    return r;
}

QImage rasterOf(const skia::GeneratorPaintRequest &request)
{
    const skia::GeneratorPainterResult result = skia::makeGeneratorPainter(request);
    if (!result.painter)
        return {};
    return skia::SkiaRuntime::rasterize(*result.painter);
}

QColor straightCentre(const QImage &image)
{
    return image.convertToFormat(QImage::Format_ARGB32).pixelColor(160, 90);
}

} // namespace

void GeneratorsTest::paintersDrawEveryKind()
{
    for (const GeneratorKind &kind : generatorKinds()) {
        const skia::GeneratorPaintRequest r = requestFor(kind.id, secondsToUs(1.2));
        const skia::GeneratorPainterResult result = skia::makeGeneratorPainter(r);
        QVERIFY2(result.painter, qPrintable(kind.id));
        QCOMPARE(result.painter->size(), QSize(320, 180));
        const QImage image = skia::SkiaRuntime::rasterize(*result.painter);
        QCOMPARE(image.size(), QSize(320, 180));
        if (kind.id == QLatin1String("gen.transparent"))
            QCOMPARE(inkOf(image), 0);
        else
            QVERIFY2(inkOf(image) > (kind.id == QLatin1String("gen.particles") ? 30 : 1000), qPrintable(kind.id));
    }
    for (const GeneratorPreset &preset : generatorPresets()) {
        const skia::GeneratorPaintRequest r = requestFor(preset.id, secondsToUs(1.2));
        const QImage image = skia::SkiaRuntime::rasterize(*skia::makeGeneratorPainter(r).painter);
        QVERIFY2(inkOf(image) > 20, qPrintable(preset.id));
    }
}

void GeneratorsTest::paintersAreDeterministic()
{
    for (const QString &id : {QStringLiteral("gen.noise"), QStringLiteral("gen.countdown"), QStringLiteral("particles.fireworks"),
                              QStringLiteral("gen.gradient"), QStringLiteral("gen.bars")}) {
        const TimeUs t = secondsToUs(2.35);
        const QImage a = skia::SkiaRuntime::rasterize(*skia::makeGeneratorPainter(requestFor(id, t)).painter);
        // Seek away and back, as a scrub does.
        skia::makeGeneratorPainter(requestFor(id, secondsToUs(0.4)));
        const QImage b = skia::SkiaRuntime::rasterize(*skia::makeGeneratorPainter(requestFor(id, t)).painter);
        QVERIFY2(a == b, qPrintable(id));
    }
    const QImage n0 = skia::SkiaRuntime::rasterize(*skia::makeGeneratorPainter(requestFor(QStringLiteral("gen.noise"), 0)).painter);
    const QImage n1 = skia::SkiaRuntime::rasterize(*skia::makeGeneratorPainter(requestFor(QStringLiteral("gen.noise"), secondsToUs(1))).painter);
    QVERIFY2(n0 != n1, "the noise moves with time");
}

void GeneratorsTest::solidAndTimeDrivenFlags()
{
    skia::GeneratorPaintRequest solid = requestFor(QStringLiteral("gen.solid"), 0);
    solid.source.parameters.insert(QStringLiteral("color"), QStringLiteral("#ff0000ff"));
    solid.resolved = solid.source;
    const skia::GeneratorPainterResult result = skia::makeGeneratorPainter(solid);
    QVERIFY(result.painter->cacheKey() != 0);
    const QImage image = skia::SkiaRuntime::rasterize(*result.painter).convertToFormat(QImage::Format_ARGB32);
    QCOMPARE(image.pixel(10, 10), qRgba(255, 0, 0, 255));
    QVERIFY(!skia::generatorIsTimeDriven(solid));

    skia::GeneratorPaintRequest keyed = solid;
    KeyframeTrack<double> r;
    r.setKeyframe(0, 0.0);
    r.setKeyframe(secondsToUs(1), 1.0);
    keyed.source.paramKeyframes.insert(QStringLiteral("color.r"), r);
    QVERIFY(skia::generatorIsTimeDriven(keyed));
    QCOMPARE(skia::makeGeneratorPainter(keyed).painter->cacheKey(), quint64(0));

    QVERIFY(skia::generatorIsTimeDriven(requestFor(QStringLiteral("gen.noise"), 0)));
    QVERIFY(skia::generatorIsTimeDriven(requestFor(QStringLiteral("particles.snow"), 0)));
    QVERIFY(!skia::generatorIsTimeDriven(requestFor(QStringLiteral("gen.bars"), 0)));
}

void GeneratorsTest::fadePainterRendersAlphaSpritesAndImages()
{
    const ProceduralSource source = controlledParticleSource();
    const auto renderAt = [&](const ProceduralSource &s, double seconds) {
        const QImage image = rasterOf(requestForSource(s, secondsToUs(seconds)));
        return image;
    };

    const QImage early = renderAt(source, 1.0);
    const int earlyAlpha = qAlpha(early.pixel(160, 90));
    QVERIFY2(earlyAlpha > 110 && earlyAlpha < 140, qPrintable(QString::number(earlyAlpha)));
    const QImage hold = renderAt(source, 5.0);
    QVERIFY2(qAlpha(hold.pixel(160, 90)) > 240, qPrintable(QString::number(qAlpha(hold.pixel(160, 90)))));
    const QImage late = renderAt(source, 8.5);
    const int lateAlpha = qAlpha(late.pixel(160, 90));
    QVERIFY2(lateAlpha > 110 && lateAlpha < 145, qPrintable(QString::number(lateAlpha)));
    const QImage dead = renderAt(source, 10.2);
    QCOMPARE(qAlpha(dead.pixel(160, 90)), 0);

    // Fade ignores opacity/opacityEnd, even when both legacy values are zero.
    ProceduralSource legacyZero = source;
    legacyZero.parameters.insert(QStringLiteral("opacity"), 0.0);
    legacyZero.parameters.insert(QStringLiteral("opacityEnd"), 0.0);
    QVERIFY2(qAlpha(renderAt(legacyZero, 5.0).pixel(160, 90)) > 240,
             "Fade must not read opacity/opacityEnd");

    // Linear remains the historical formula and an old clip without the new keys matches it.
    ProceduralSource linear = source;
    linear.parameters.insert(QStringLiteral("opacityMode"), 0);
    linear.parameters.insert(QStringLiteral("opacity"), 0.5);
    linear.parameters.insert(QStringLiteral("opacityEnd"), 0.5);
    ProceduralSource old = linear;
    for (const QString &key : {QStringLiteral("opacityMode"), QStringLiteral("fadeInTime"), QStringLiteral("fadeOutTime")})
        old.parameters.remove(key);
    const QImage linearImage = renderAt(linear, 5.0);
    const QImage oldImage = renderAt(old, 5.0);
    QVERIFY2(linearImage == oldImage, "old projects without the new keys must render as Linear");
    const int linearAlpha = qAlpha(linearImage.pixel(160, 90));
    QVERIFY2(linearAlpha > 118 && linearAlpha < 138, qPrintable(QString::number(linearAlpha)));

    // Tinted colour survives the Fade factor in the alpha channel.
    ProceduralSource red = source;
    for (const char *key : {"colorStart", "colorMid", "colorEnd"})
        red.parameters.insert(QString::fromLatin1(key), QStringLiteral("#ff0000ff"));
    const QColor redHold = straightCentre(renderAt(red, 5.0));
    QVERIFY(redHold.red() > 240 && redHold.green() < 10 && redHold.blue() < 10 && redHold.alpha() > 240);
    const QColor redEarly = straightCentre(renderAt(red, 1.0));
    QVERIFY(redEarly.red() > 240 && redEarly.alpha() > 110 && redEarly.alpha() < 145);

    // Image sprites keep their own alpha multiplied by the Fade profile.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("sprite.png"));
    QImage spriteImage(32, 32, QImage::Format_ARGB32);
    spriteImage.fill(QColor(255, 255, 255, 128));
    QVERIFY(spriteImage.save(path));
    ProceduralSource imageSprite = source;
    imageSprite.parameters.insert(QStringLiteral("sprite"), 7);
    imageSprite.parameters.insert(QStringLiteral("size"), 200.0);
    skia::GeneratorPaintRequest imageRequest = requestForSource(imageSprite, secondsToUs(5.0));
    imageRequest.spriteImagePath = path;
    const QImage imageHold = rasterOf(imageRequest);
    const int imageHoldAlpha = qAlpha(imageHold.pixel(160, 90));
    QVERIFY2(imageHoldAlpha > 112 && imageHoldAlpha < 144, qPrintable(QString::number(imageHoldAlpha)));
    imageRequest.clipTimeUs = secondsToUs(1.0);
    imageRequest.source = imageSprite;
    imageRequest.resolved = imageSprite.resolvedAt(secondsToUs(1.0));
    const int imageEarlyAlpha = qAlpha(rasterOf(imageRequest).pixel(160, 90));
    QVERIFY2(imageEarlyAlpha > 48 && imageEarlyAlpha < 82, qPrintable(QString::number(imageEarlyAlpha)));
}

void GeneratorsTest::fadePainterBlendModesAndOpacityModes()
{
    ProceduralSource two = controlledParticleSource();
    two.parameters.insert(QStringLiteral("burst"), 2);
    two.parameters.insert(QStringLiteral("burstAtPoint"), true);
    two.parameters.insert(QStringLiteral("size"), 90.0);
    for (const char *key : {"colorStart", "colorMid", "colorEnd"})
        two.parameters.insert(QString::fromLatin1(key), QStringLiteral("#808080ff"));

    const auto render = [&](const ProceduralSource &s, double seconds) {
        return rasterOf(requestForSource(s, secondsToUs(seconds)));
    };
    ProceduralSource normal = two;
    normal.parameters.insert(QStringLiteral("blend"), 0);
    ProceduralSource additive = two;
    additive.parameters.insert(QStringLiteral("blend"), 1);

    const int normalEarly = qAlpha(render(normal, 1.0).pixel(160, 90));
    const int additiveEarly = qAlpha(render(additive, 1.0).pixel(160, 90));
    QVERIFY(normalEarly > 100);
    QVERIFY2(additiveEarly > normalEarly, qPrintable(QStringLiteral("%1 vs %2").arg(additiveEarly).arg(normalEarly)));
    QVERIFY(render(normal, 5.0) != render(additive, 5.0));

    ProceduralSource linear = normal;
    linear.parameters.insert(QStringLiteral("opacityMode"), 0);
    linear.parameters.insert(QStringLiteral("opacity"), 0.5);
    linear.parameters.insert(QStringLiteral("opacityEnd"), 0.5);
    const int linearHold = qAlpha(render(linear, 5.0).pixel(160, 90));
    const int fadeHold = qAlpha(render(normal, 5.0).pixel(160, 90));
    QVERIFY2(fadeHold > linearHold, qPrintable(QStringLiteral("%1 vs %2").arg(fadeHold).arg(linearHold)));
}

void GeneratorsTest::fadePresetsRenderAndStayDeterministic()
{
    for (const GeneratorPreset &preset : generatorPresets()) {
        const ProceduralSource base = particleSource(preset.id);
        ProceduralSource old = base;
        for (const QString &key : {QStringLiteral("opacityMode"), QStringLiteral("fadeInTime"), QStringLiteral("fadeOutTime")})
            old.parameters.remove(key);
        ProceduralSource linear = base;
        linear.parameters.insert(QStringLiteral("opacityMode"), 0);
        QVERIFY2(rasterOf(requestForSource(old, secondsToUs(1.2))) == rasterOf(requestForSource(linear, secondsToUs(1.2))),
                 qPrintable(preset.id));

        ProceduralSource fade = base;
        fade.parameters.insert(QStringLiteral("opacityMode"), 1);
        fade.parameters.insert(QStringLiteral("fadeInTime"), 0.2);
        fade.parameters.insert(QStringLiteral("fadeOutTime"), 0.5);
        const QImage frame = rasterOf(requestForSource(fade, secondsToUs(1.2)));
        QVERIFY2(inkOf(frame) > 20, qPrintable(preset.id));

        const TimeUs t = secondsToUs(2.35);
        const QImage a = rasterOf(requestForSource(fade, t));
        rasterOf(requestForSource(fade, secondsToUs(0.4)));
        const QImage b = rasterOf(requestForSource(fade, t));
        QVERIFY2(a == b, qPrintable(preset.id));
    }
}
#endif

QTEST_GUILESS_MAIN(GeneratorsTest)
#include "tst_generators.moc"
