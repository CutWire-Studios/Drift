#include "app/editor/appcontroller/AppControllerInternal.h"
#include "app/editor/ProjectFileController.h"
#include "app/jobs/JobRegistry.h"
#include "app/mcp/McpController.h"
#include "app/jobs/vision/SegmentationController.h"
#include "core/storage/StorageManager.h"
#include "engine/ml/audio/BeatThis.h"
#include "engine/ml/audio/SeparateStems.h"
#include "engine/ml/audio/StemSeparator.h"
#include "engine/ml/speech/SpeechAudio.h"
#include "engine/packages/effects/EffectTemplateCatalog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QtConcurrent>

using namespace drift::appdetail;
using namespace drift::appcontroller_detail;

namespace {

QVariantMap rhythmFailure(const char *code, const QString &message)
{
    return QVariantMap{{QStringLiteral("error"), QString::fromLatin1(code)},
                       {QStringLiteral("message"), message}};
}

// A clip whose file can supply a beat grid.
bool carriesBeatSource(const drift::Clip &clip)
{
    if (clip.path.isEmpty() || !clip.sequenceId.isEmpty() || !clip.enabled)
        return false;
    return clip.type == drift::ClipType::Audio
           || (clip.type == drift::ClipType::Video && !clip.suppressEmbeddedAudio);
}

QString sectionKindName(drift::RhythmSectionKind kind)
{
    switch (kind) {
    case drift::RhythmSectionKind::Intro:
        return QStringLiteral("intro");
    case drift::RhythmSectionKind::Verse:
        return QStringLiteral("verse");
    case drift::RhythmSectionKind::Chorus:
        return QStringLiteral("chorus");
    case drift::RhythmSectionKind::Break:
        return QStringLiteral("break");
    case drift::RhythmSectionKind::Drop:
        return QStringLiteral("drop");
    case drift::RhythmSectionKind::Outro:
        return QStringLiteral("outro");
    }
    return {};
}

QString hitBandName(drift::RhythmHitBand band)
{
    switch (band) {
    case drift::RhythmHitBand::Kick:
        return QStringLiteral("kick");
    case drift::RhythmHitBand::Snare:
        return QStringLiteral("snare");
    case drift::RhythmHitBand::Hat:
        return QStringLiteral("hat");
    }
    return {};
}

// Everything the timeline view of one source depends on: the stored map, its corrections and where
// each clip of the file plays. An edit that leaves this unchanged does not touch the view.
QByteArray beatViewKey(const drift::SourceRhythm &rhythm, const QList<const drift::Clip *> &clips)
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    const auto add = [&hash](auto value) { hash.addData(QByteArrayView(reinterpret_cast<const char *>(&value), sizeof(value))); };
    add(rhythm.source.size);
    add(rhythm.source.mtimeMs);
    // The beats themselves, not their count: a re-analysis of the same file (forced, or by another
    // tracker) can land the same number of beats in different places.
    add(rhythm.detected.source);
    for (const drift::RhythmBeat &b : rhythm.detected.beats)
        add(b.seconds);
    add(rhythm.detected.onsets.size());
    const drift::RhythmCorrections &c = rhythm.corrections;
    add(c.offsetSeconds);
    add(c.tempoScale);
    add(c.downbeatShift);
    add(c.beatsPerBar);
    for (double t : c.added)
        add(t);
    hash.addData("|", 1);
    for (double t : c.removed)
        add(t);
    for (const drift::Clip *clip : clips) {
        add(clip->timelineStart);
        add(clip->timelineDuration);
        add(clip->srcIn);
        add(clip->srcOut);
        add(clip->speed);
        add(clip->reverse);
        add(clip->loop);
        add(clip->loopOffsetUs);
        add(clip->hasSpeedCurve());
    }
    return hash.result();
}

// The music of `path` without its vocals, at the analysis rate and `samples` long, as the source of
// drum hits and onsets: singing puts transients in the snare and hat bands that are not hits. The
// stem addon separates vocals from the rest, not drums, so this is the closest it gets to a drum
// stem. Separating costs far more than the analysis, so the stem is kept in the cache per version
// of the file. Empty when separation failed or was cancelled; the mix stands in then.
std::vector<float> rhythmHitSource(const QString &path, size_t samples, const std::function<bool(double)> &progress,
                                   bool *cancelled)
{
    const drift::SourceFingerprint version = drift::SourceFingerprint::of(path);
    const QByteArray key = QCryptographicHash::hash(
        QStringLiteral("%1|%2|%3").arg(version.path).arg(version.size).arg(version.mtimeMs).toUtf8(),
        QCryptographicHash::Sha1);
    const QDir dir(drift::storage::dir(drift::storage::Location::RhythmStems));
    const QString stem = dir.filePath(QString::fromLatin1(key.toHex()) + QStringLiteral(".flac"));
    if (!QFileInfo::exists(stem)) {
        if (!dir.mkpath(QStringLiteral(".")))
            return {};
        const drift::TimeUs duration =
            static_cast<drift::TimeUs>(samples) * drift::kUsPerSecond / drift::mcpdetail::kBeatAnalysisRate;
        bool refused = false;
        const auto report = [&](double fraction) {
            refused = refused || !progress(fraction);
            return !refused;
        };
        if (const auto separated = drift::separateStemRange(path, 0, duration, QString(), stem, report); !separated) {
            if (refused)
                *cancelled = true;
            else
                qWarning("rhythm: no stem for hits, using the mix: %s", qPrintable(separated.error()));
            return {};
        }
    }
    std::vector<float> mono = drift::readMono(stem, 0, -1, drift::mcpdetail::kBeatAnalysisRate, {}, cancelled);
    if (mono.empty())
        return {};
    mono.resize(samples, 0.0f);
    return mono;
}

} // namespace

double AppController::timelineToSourceSeconds(const drift::Clip &clip, double timelineSeconds)
{
    return drift::usToSeconds(clip.timelineToSourceUsUnclamped(drift::secondsToUs(timelineSeconds)));
}

// Which clip's file drives the timeline beat grid. The user's own pick (Project::beatSourceClipId)
// wins while that clip exists. Otherwise it is the file with the most audio on the audio tracks, which
// is the music in almost every project: dialogue and effects are short or sit on other tracks, and a
// song split into pieces still adds up. AstClassifier's music presence would be a better test but
// costs a model run, so it is not consulted. With no such file the grid falls back to a render of the
// whole mix over the requested range, which is not saved.
const drift::Clip *AppController::beatSourceClip() const
{
    if (const QString picked = m_project.beatSourceClipId(); !picked.isEmpty()) {
        const QPair<int, int> at = m_mcpController->locateClip(picked);
        if (isValidClipIndex(at.first, at.second)) {
            const drift::Clip &clip = m_project.tracks().at(at.first).clips.at(at.second);
            if (carriesBeatSource(clip))
                return &clip;
        }
    }

    struct Candidate
    {
        QString path;
        drift::TimeUs total = 0;
        const drift::Clip *longest = nullptr;
    };
    QList<Candidate> candidates;
    for (const drift::Track &track : m_project.tracks()) {
        if (track.type != drift::TrackType::Audio)
            continue;
        for (const drift::Clip &clip : track.clips) {
            if (clip.type != drift::ClipType::Audio || !carriesBeatSource(clip))
                continue;
            auto it = std::find_if(candidates.begin(), candidates.end(),
                                   [&](const Candidate &c) { return c.path == clip.path; });
            if (it == candidates.end()) {
                candidates.append({clip.path, 0, &clip});
                it = std::prev(candidates.end());
            }
            it->total += clip.timelineDuration;
            if (clip.timelineDuration > it->longest->timelineDuration)
                it->longest = &clip;
        }
    }
    const Candidate *best = nullptr;
    for (const Candidate &c : std::as_const(candidates)) {
        if (!best || c.total > best->total)
            best = &c;
    }
    if (!best || drift::usToSeconds(best->total) < drift::RhythmAnalysis::kMinAnalysisSec)
        return nullptr;
    return best->longest;
}

bool AppController::setBeatSourceClip(const QString &clipId, QVariantMap *failure)
{
    if (!clipId.isEmpty()) {
        const QPair<int, int> at = m_mcpController->locateClip(clipId);
        if (!isValidClipIndex(at.first, at.second)) {
            *failure = rhythmFailure("not_found", tr("Unknown clip"));
            return false;
        }
        if (!carriesBeatSource(m_project.tracks().at(at.first).clips.at(at.second))) {
            *failure = rhythmFailure("bad_args", tr("A beat source must be an enabled audio or video clip with sound"));
            return false;
        }
    }
    if (m_project.beatSourceClipId() == clipId)
        return true;
    const drift::Project before = m_project;
    m_project.setBeatSourceClipId(clipId);
    pushProjectEdit(before, tr("Set beat source"));
    finishEdit(tr("Set beat source"));
    return true;
}

drift::RhythmMap AppController::sourceRhythm(const QString &path) const
{
    const drift::SourceRhythm *stored = m_project.rhythmForPath(path);
    return stored ? drift::effectiveRhythm(*stored) : drift::RhythmMap{};
}

bool AppController::adoptCachedRhythm(const QString &path)
{
    const auto it = m_rhythmCache.constFind(path);
    if (it == m_rhythmCache.cend() || !it->source.matches(path))
        return false;
    m_project.rhythm().append(*it);
    return true;
}

void AppController::storeRhythm(const drift::SourceRhythm &detected)
{
    drift::SourceRhythm entry = detected;
    if (const drift::SourceRhythm *old = m_project.rhythmForPath(detected.source.path);
        old && old->source.size == detected.source.size && old->source.mtimeMs == detected.source.mtimeMs) {
        entry.corrections = old->corrections;
    }
    if (drift::SourceRhythm *slot = m_project.editableRhythmForPath(detected.source.path))
        *slot = entry;
    else
        m_project.rhythm().append(entry);
    entry.corrections = {};
    m_rhythmCache.insert(detected.source.path, entry);
    m_mcpController->bumpEditRevision();
    m_projectFile->setDirty(true);
}

void AppController::startRhythmAnalysis(const QString &path, bool force, bool dspOnly,
                                        std::function<void(const QVariantMap &)> done)
{
    if (!force) {
        if (!m_project.rhythmForPath(path))
            adoptCachedRhythm(path);
        const drift::SourceRhythm *stored = m_project.rhythmForPath(path);
        if (stored && stored->source.matches(path) && (!dspOnly || stored->detected.source == drift::RhythmSource::Dsp)) {
            done({});
            return;
        }
    }
    if (m_beatAnalysisRunning) {
        done(rhythmFailure("conflict", tr("A beat analysis is already running")));
        return;
    }
    if (!path.startsWith(QLatin1String("content://")) && !QFileInfo::exists(path)) {
        done(rhythmFailure("not_found", tr("The media file is missing")));
        return;
    }

    m_beatAnalysisRunning = true;
    emit beatAnalysisChanged();

    const drift::SourceFingerprint fingerprint = drift::SourceFingerprint::of(path);
    auto result = std::make_shared<drift::RhythmMap>();
    m_beatJobId = m_jobs->start(
        QStringLiteral("rhythm"), path, JobRegistry::Lane::Analysis,
        [path, result, dspOnly](JobContext &ctx) {
            // Checked here rather than at startup, so an addon installed since is used straight away.
            const bool useStems = !dspOnly && drift::StemSeparator::modelPresent();
            const bool useBeatThis = !dspOnly && drift::BeatThis::modelPresent();
            // Rough shares of the wall time: separation and the beat model each dwarf the decode.
            const double decoded = useStems || useBeatThis ? 0.15 : 0.9;
            const double separated = useStems ? (useBeatThis ? 0.6 : 0.9) : decoded;
            const auto phase = [&ctx](double from, double to) {
                return [&ctx, from, to](double fraction) {
                    ctx.progress(from + (to - from) * fraction);
                    return !ctx.cancelled();
                };
            };

            ctx.progress(0.0, QObject::tr("Decoding the audio"));
            bool cancelled = false;
            // From the file's start, whatever any clip trims: one map then serves every clip of the file.
            const std::vector<float> mono =
                drift::readMono(path, 0, -1, drift::mcpdetail::kBeatAnalysisRate, phase(0.0, decoded), &cancelled);
            if (cancelled)
                return;
            if (mono.empty())
                return ctx.fail(QStringLiteral("not_found"), QObject::tr("Nothing could be decoded from that file"));

            std::vector<float> hits;
            if (useStems) {
                ctx.progress(decoded, QObject::tr("Separating the vocals"));
                hits = rhythmHitSource(path, mono.size(), phase(decoded, separated), &cancelled);
                if (cancelled || ctx.cancelled())
                    return;
            }
            drift::BeatThisActivation activation;
            if (useBeatThis) {
                ctx.progress(separated, QObject::tr("Finding the beats"));
                drift::BeatThis &model = drift::BeatThis::instance();
                activation = model.activations(mono.data(), static_cast<qint64>(mono.size()), phase(separated, 0.9));
                if (ctx.cancelled())
                    return;
                if (activation.beat.empty())
                    qWarning("rhythm: Beat This! did not run, using the DSP tracker: %s", qPrintable(model.lastError()));
            }

            ctx.progress(0.9, QObject::tr("Finding the rhythm"));
            *result = drift::RhythmAnalysis::analyze({.mono = mono.data(),
                                                      .frameCount = static_cast<int>(mono.size()),
                                                      .sampleRate = drift::mcpdetail::kBeatAnalysisRate,
                                                      .startSeconds = 0.0,
                                                      .hitSource = hits.empty() ? nullptr : hits.data(),
                                                      .beatActivation = activation.beat.empty() ? nullptr : activation.beat.data(),
                                                      .downbeatActivation = activation.downbeat.empty() ? nullptr : activation.downbeat.data(),
                                                      .activationFrames = static_cast<int>(activation.beat.size()),
                                                      .activationRate = drift::BeatThis::kFps});
            ctx.succeed({{QStringLiteral("beats"), static_cast<int>(result->beats.size())},
                         {QStringLiteral("bpm"), result->bpm}});
        },
        [this, fingerprint, result, done = std::move(done)](const QJsonObject &job) -> QJsonObject {
            m_beatAnalysisRunning = false;
            m_beatJobId.clear();
            QVariantMap failure;
            if (job.value(QStringLiteral("ok")).toBool()) {
                storeRhythm({fingerprint, *result, {}});
            } else {
                const QJsonObject error = job.value(QStringLiteral("error")).toObject();
                failure = rhythmFailure(error.value(QStringLiteral("code")).toString().toLatin1().constData(),
                                        error.value(QStringLiteral("message")).toString());
            }
            emit beatAnalysisChanged();
            done(failure);
            return {};
        });
}

QVariantMap AppController::analyzeRhythmSource(const QString &path, bool force, bool dspOnly)
{
    QVariantMap result;
    bool finished = false;
    QEventLoop loop;
    startRhythmAnalysis(path, force, dspOnly, [&](const QVariantMap &failure) {
        result = failure;
        finished = true;
        loop.quit();
    });
    if (!finished)
        loop.exec();
    return result;
}

void AppController::cancelBeatAnalysis()
{
    if (!m_beatJobId.isEmpty())
        m_jobs->cancel(m_beatJobId);
}

drift::RhythmMap AppController::analyzeClipBeats(const QString &clipId, QVariantMap *failure)
{
    const QPair<int, int> at = m_mcpController->locateClip(clipId);
    if (at.first < 0 || at.second < 0 || !isValidClipIndex(at.first, at.second)) {
        *failure = rhythmFailure("not_found", tr("Unknown clip"));
        return {};
    }
    // A copy: analysing waits in a nested event loop, and an edit meanwhile would move the clip.
    const drift::Clip clip = m_project.tracks().at(at.first).clips.at(at.second);
    if (!carriesBeatSource(clip)) {
        *failure = rhythmFailure("bad_args", tr("Beats come from an audio or video clip"));
        return {};
    }
    *failure = analyzeRhythmSource(clip.path, false, false);
    if (!failure->isEmpty())
        return {};
    const drift::SourceRhythm *stored = m_project.rhythmForPath(clip.path);
    if (!stored) {
        *failure = rhythmFailure("not_found", tr("The analysis was undone"));
        return {};
    }
    const drift::Clip *only[] = {&clip};
    drift::RhythmMap map = drift::rhythmOnTimeline(drift::effectiveRhythm(*stored), only);
    if (map.beats.size() < 2)
        *failure = rhythmFailure("not_found", tr("No steady beat found in that clip"));
    return map;
}

QVariantMap AppController::correctBeats(const QString &clipId, const QString &path, const drift::RhythmCorrectionEdit &c)
{
    if (c.tempoScale && *c.tempoScale != 0.5 && *c.tempoScale != 1.0 && *c.tempoScale != 2.0)
        return rhythmFailure("bad_args", tr("The tempo scale is 0.5, 1 or 2"));
    if (c.beatsPerBar && (*c.beatsPerBar < 0 || *c.beatsPerBar == 1 || *c.beatsPerBar > 12))
        return rhythmFailure("bad_args", tr("Beats per bar is 2 to 12, or 0 for the detected meter"));

    // The clip that turns timeline seconds into source seconds. Without one the times are source seconds.
    std::optional<drift::Clip> clip;
    QString file = path;
    if (!clipId.isEmpty()) {
        const QPair<int, int> at = m_mcpController->locateClip(clipId);
        if (!isValidClipIndex(at.first, at.second))
            return rhythmFailure("not_found", tr("Unknown clip"));
        clip = m_project.tracks().at(at.first).clips.at(at.second);
        file = clip->path;
    } else if (file.isEmpty()) {
        const drift::Clip *source = beatSourceClip();
        if (!source)
            return rhythmFailure("not_found", tr("There is no music clip to correct; pass a clip or a file"));
        clip = *source;
        file = clip->path;
    }
    if (!m_project.rhythmForPath(file) && !adoptCachedRhythm(file))
        return rhythmFailure("not_found", tr("Analyse the file first"));

    const auto toSource = [&clip](double t) { return clip ? timelineToSourceSeconds(*clip, t) : t; };
    const double shift = clip ? c.shift * clip->effectiveSpeed() * (clip->reverse ? -1.0 : 1.0) : c.shift;

    // Copy before taking the writable entry: the copy shares the list until the first write.
    const drift::Project before = m_project;
    drift::SourceRhythm *stored = m_project.editableRhythmForPath(file);
    drift::RhythmCorrections &corr = stored->corrections;
    const drift::RhythmCorrections unchanged = corr;

    if (c.reset)
        corr = {};
    if (shift != 0.0) {
        corr.offsetSeconds += shift;
        // Beats the user added or removed stay attached to the grid they were made on.
        for (double &t : corr.added)
            t += shift;
        for (double &t : corr.removed)
            t += shift;
    }
    if (c.tempoScale)
        corr.tempoScale = *c.tempoScale;
    corr.downbeatShift += c.downbeatShift;
    if (c.beatsPerBar)
        corr.beatsPerBar = *c.beatsPerBar;

    QVariantList ignoredAdd;
    QVariantList ignoredRemove;
    for (double t : c.remove) {
        const double at = toSource(t);
        const drift::RhythmMap grid = drift::effectiveRhythm(*stored);
        const qsizetype beat = drift::rhythmBeatNear(grid, at);
        if (beat < 0) {
            ignoredRemove.append(t);
            continue;
        }
        const double exact = grid.beats[beat].seconds;
        const auto added = std::find_if(corr.added.begin(), corr.added.end(),
                                        [exact](double a) { return std::abs(a - exact) < 0.001; });
        if (added != corr.added.end())
            corr.added.erase(added);
        else
            corr.removed.append(exact);
    }
    for (double t : c.add) {
        const double at = toSource(t);
        if (drift::rhythmBeatNear(drift::effectiveRhythm(*stored), at) >= 0) {
            ignoredAdd.append(t);
            continue;
        }
        // Adding back where a beat was removed restores that beat instead of stacking a second one.
        bool restored = false;
        for (qsizetype i = 0; i < corr.removed.size() && !restored; ++i) {
            drift::SourceRhythm trial = *stored;
            trial.corrections.removed.removeAt(i);
            if (drift::rhythmBeatNear(drift::effectiveRhythm(trial), at) >= 0) {
                corr = trial.corrections;
                restored = true;
            }
        }
        if (!restored)
            corr.added.append(at);
    }

    if (corr != unchanged) {
        pushProjectEdit(before, tr("Correct beats"));
        finishEdit(tr("Correct beats"));
    }
    return QVariantMap{{QStringLiteral("path"), file},
                       {QStringLiteral("ignoredAdd"), ignoredAdd},
                       {QStringLiteral("ignoredRemove"), ignoredRemove}};
}

void AppController::resumePendingEffectTemplate()
{
    if (!m_pendingEffectTemplate || !m_pendingEffectTemplate->valid())
        return;
    const PendingEffectTemplate pending = *m_pendingEffectTemplate;
    const EffectTemplateEntry *entry = effectTemplateForId(pending.templateId);
    if (!entry || pending.trackIndex < 0 || pending.trackIndex >= m_project.tracks().size())
        return;
    const drift::Track &track = m_project.tracks()[pending.trackIndex];
    if (pending.clipIndex < 0 || pending.clipIndex >= track.clips.size()
        || !beatAnalysisReadyForClip(track.clips[pending.clipIndex], entry->sync)) {
        return;
    }
    const bool needsSegment = (entry->requiresSegmentation || entry->usesMultiTrack())
                              && !clipHasMatte(m_project, pending.trackIndex, pending.clipIndex);
    if (needsSegment) {
        if (m_segmentation->available() && !m_segmentation->running())
            m_segmentation->openSegmentationForTemplate(pending.trackIndex, pending.clipIndex);
    } else {
        m_pendingEffectTemplate.reset();
        applyEffectTemplateInternal(pending.trackIndex, pending.clipIndex, *entry);
    }
}

void AppController::analyzeBeats(double startSeconds, double durSeconds)
{
    if (m_beatAnalysisRunning)
        return;

    if (const drift::Clip *source = beatSourceClip()) {
        const quint64 generation = m_beatAnalysisGeneration;
        startRhythmAnalysis(source->path, false, false, [this, generation](const QVariantMap &failure) {
            if (!failure.isEmpty()) {
                m_pendingEffectTemplate.reset();
                if (failure.value(QStringLiteral("error")).toString() != QLatin1String("cancelled"))
                    setLastMessage(failure.value(QStringLiteral("message")).toString(), QStringLiteral("warning"));
                return;
            }
            // Cleared since: the user no longer wants the grid this job was for.
            if (generation != m_beatAnalysisGeneration)
                return;
            refreshBeatView(true);
            resumePendingEffectTemplate();
        });
        return;
    }

    if (durSeconds <= 0.0)
        return;
    // No music clip to read: render the mix over the range. The project is snapshotted so the
    // off-thread mixer never races the live one, and so is the fingerprint, so an edit landing
    // mid-analysis is caught by the staleness check rather than baked in.
    const drift::TimeUs startUs = drift::secondsToUs(startSeconds);
    const drift::TimeUs durUs = drift::secondsToUs(durSeconds);
    const quint64 generation = ++m_beatAnalysisGeneration;

    m_beatAnalysisRunning = true;
    emit beatAnalysisChanged();

    const drift::Project snap = m_project;
    const QByteArray fingerprint = audioLayoutFingerprint();
    (void)QtConcurrent::run([this, snap, startUs, durUs, startSeconds, durSeconds, generation, fingerprint] {
        const drift::RhythmMap analysis = runBeatAnalysis(snap, startUs, durUs, startSeconds);
        QMetaObject::invokeMethod(
            this,
            [this, analysis, startSeconds, durSeconds, generation, fingerprint] {
                if (generation != m_beatAnalysisGeneration)
                    return; // the user moved on; this result is for a range nobody is looking at
                applyBeatAnalysis(analysis, startSeconds, durSeconds, fingerprint);
            },
            Qt::QueuedConnection);
    });
}

void AppController::applyBeatAnalysis(const drift::RhythmMap &analysis, double startSeconds, double durSeconds,
                                      const QByteArray &fingerprint)
{
    m_beatFromMix = true;
    m_beatAudioFingerprint = fingerprint;
    m_beatViewKey.clear();
    m_beatAnalysisRunning = false;
    publishBeatView(analysis, startSeconds, durSeconds);
    resumePendingEffectTemplate();
}

void AppController::publishBeatView(const drift::RhythmMap &timeline, double rangeStart, double rangeDuration)
{
    BeatAnalysisView view;
    view.rangeStart = rangeStart;
    view.rangeDuration = rangeDuration;
    view.bpm = timeline.bpm;
    view.confidence = timeline.confidence;
    view.beatsPerBar = timeline.beatsPerBar;
    view.firstDownbeat = timeline.firstDownbeat();
    view.beats = timeline.beatTimes();
    view.salience.reserve(timeline.beats.size());
    for (const drift::RhythmBeat &b : timeline.beats) {
        view.salience.append(b.salience);
        if (b.isDownbeat())
            view.downbeats.append(b.seconds);
    }
    view.onsets.reserve(timeline.onsets.size());
    for (const drift::RhythmOnset &o : timeline.onsets) {
        const auto next = std::lower_bound(view.beats.cbegin(), view.beats.cend(), o.seconds - 0.06);
        const bool nearBeat = next != view.beats.cend() && std::abs(*next - o.seconds) < 0.06;
        view.onsets.append({o.seconds, o.strength, nearBeat});
    }
    for (const drift::RhythmHit &h : timeline.hits)
        view.hits.append({h.seconds, h.strength, hitBandName(h.band)});
    for (const drift::RhythmSection &s : timeline.sections)
        view.sections.append({s.startSeconds, s.endSeconds, s.energy, s.group, sectionKindName(s.kind)});
    view.drops = timeline.drops;

    m_beatMap = timeline;
    m_beatAnalysis = view;
    rebuildBeatSnapTargets();
    emit beatAnalysisChanged();
}

void AppController::refreshBeatView(bool show)
{
    if (m_beatAnalysis.isEmpty() && !show)
        return;
    if (m_beatFromMix && !show) {
        if (audioLayoutFingerprint() != m_beatAudioFingerprint)
            clearBeatAnalysis();
        return;
    }

    const drift::Clip *source = beatSourceClip();
    if (!source) {
        if (!m_beatAnalysis.isEmpty() && !m_beatFromMix)
            clearBeatAnalysis();
        return;
    }
    const QString path = source->path;
    if (!m_project.rhythmForPath(path))
        adoptCachedRhythm(path);
    const drift::SourceRhythm *stored = m_project.rhythmForPath(path);
    if (!stored) {
        // A different file drives the grid now (the music was deleted, or another clip picked). The
        // old grid stays up until its replacement is ready.
        if (!m_beatAnalysisRunning && !m_beatFromMix)
            analyzeBeats(0.0, 0.0);
        return;
    }

    QList<const drift::Clip *> clips;
    for (const drift::Track &track : m_project.tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (clip.path == path && carriesBeatSource(clip))
                clips.append(&clip);
        }
    }
    const QByteArray key = beatViewKey(*stored, clips);
    if (!m_beatFromMix && key == m_beatViewKey && !m_beatAnalysis.isEmpty())
        return;

    const drift::RhythmMap timeline = drift::rhythmOnTimeline(drift::effectiveRhythm(*stored), clips);
    m_beatFromMix = false;
    m_beatViewKey = key;
    publishBeatView(timeline, timeline.startSeconds, timeline.durationSeconds);
}

// Beats first — they are the musically meaningful grid — then onsets that do not already
// sit within a snap threshold of an accepted target. Without the thinning, a dense onset
// list would leave no un-snapped position on the timeline.
void AppController::rebuildBeatSnapTargets()
{
    m_beatSnapTargets.clear();

    if (m_beatGridVisible) {
        for (const drift::RhythmBeat &b : std::as_const(m_beatMap.beats))
            m_beatSnapTargets.append(drift::secondsToUs(b.seconds));
    }
    if (!m_onsetsVisible)
        return;

    for (const drift::RhythmOnset &o : std::as_const(m_beatMap.onsets)) {
        const drift::TimeUs at = drift::secondsToUs(o.seconds);
        bool crowded = false;
        for (drift::TimeUs existing : std::as_const(m_beatSnapTargets)) {
            if (qAbs(existing - at) < drift::kSnapThresholdUs) {
                crowded = true;
                break;
            }
        }
        if (!crowded)
            m_beatSnapTargets.append(at);
    }
}

void AppController::setBeatGridVisible(bool visible)
{
    if (m_beatGridVisible == visible)
        return;
    m_beatGridVisible = visible;
    rebuildBeatSnapTargets();
    emit beatAnalysisChanged();
}

void AppController::setOnsetsVisible(bool visible)
{
    if (m_onsetsVisible == visible)
        return;
    m_onsetsVisible = visible;
    rebuildBeatSnapTargets();
    emit beatAnalysisChanged();
}

void AppController::clearBeatAnalysis()
{
    // Bump the generation so an in-flight job cannot repopulate what we just cleared.
    ++m_beatAnalysisGeneration;
    if (m_beatAnalysis.isEmpty() && !m_beatAnalysisRunning && !m_beatGridVisible && !m_onsetsVisible)
        return;
    m_beatAnalysis = {};
    m_beatMap = {};
    m_beatSnapTargets.clear();
    m_beatAudioFingerprint.clear();
    m_beatViewKey.clear();
    m_beatFromMix = false;
    // A file analysis keeps running and still lands in the project; only a mix render is abandoned.
    if (m_beatJobId.isEmpty())
        m_beatAnalysisRunning = false;
    // The layer toggles come down with the data. Leaving them lit over an empty result
    // would show two active buttons and nothing drawn.
    m_beatGridVisible = false;
    m_onsetsVisible = false;
    emit beatAnalysisChanged();
}

AppController::BeatState AppController::beatState() const
{
    return {m_beatMap,         m_beatAnalysis, m_beatSnapTargets, m_beatAudioFingerprint, m_beatViewKey,
            m_beatFromMix,     m_beatGridVisible, m_onsetsVisible};
}

void AppController::restoreBeatState(const BeatState &state)
{
    // A newer analysis started since wins; so does one still running.
    if (m_beatAnalysisRunning || !m_beatAnalysis.isEmpty() || state.analysis.isEmpty())
        return;
    ++m_beatAnalysisGeneration;
    m_beatMap = state.map;
    m_beatAnalysis = state.analysis;
    m_beatSnapTargets = state.snapTargets;
    m_beatAudioFingerprint = state.fingerprint;
    m_beatViewKey = state.viewKey;
    m_beatFromMix = state.fromMix;
    m_beatGridVisible = state.gridVisible;
    m_onsetsVisible = state.onsetsVisible;
    emit beatAnalysisChanged();
}
