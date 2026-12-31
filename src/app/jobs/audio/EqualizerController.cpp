#include "app/jobs/audio/EqualizerController.h"

#include "app/editor/AppController.h"
#include "app/editor/appcontroller/AppControllerInternal.h"
#include "engine/audio/AudioSpectrumTap.h"
#include "engine/packages/audio/AudioEffectCatalog.h"

#include <QFutureWatcher>
#include <QLocale>
#include <QtConcurrent>

#include <cmath>
#include <memory>

using namespace drift::appcontroller_detail;
using namespace drift::appdetail;

namespace {

QString hzText(double hz)
{
    const QLocale locale;
    return hz < 1000.0 ? EqualizerController::tr("%1 Hz").arg(locale.toString(hz, 'f', 0))
                       : EqualizerController::tr("%1 kHz").arg(locale.toString(hz / 1000.0, 'f', 1));
}

QString dbText(double db)
{
    return EqualizerController::tr("%1 dB").arg(QLocale().toString(std::abs(db), 'f', 1));
}

double staticValue(const drift::Effect &effect, const char *key, double fallback)
{
    return effect.parameters.value(QLatin1String(key), fallback).toDouble();
}

} // namespace

EqualizerController::EqualizerController(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
{
}

bool EqualizerController::reduceMud(int track, int clip, int effectIndex)
{
    return start(drift::EqHelp::ReduceMud, track, clip, effectIndex);
}

bool EqualizerController::addClarity(int track, int clip, int effectIndex)
{
    return start(drift::EqHelp::AddClarity, track, clip, effectIndex);
}

const drift::Effect *EqualizerController::equalizerAt(int track, int clip, int effectIndex) const
{
    if (!m_app->isValidClipIndex(track, clip))
        return nullptr;
    const drift::Clip *host = m_app->effectHostClip(track, clip, drift::AdjustmentKind::AudioEffects);
    if (!host || effectIndex < 0 || effectIndex >= host->audioEffects.size())
        return nullptr;
    const drift::Effect &effect = host->audioEffects.at(effectIndex);
    const AudioEffectEntry *def = audioEffectDefForId(effect.catalogId);
    return def && def->editor == QLatin1String("equalizer") ? &effect : nullptr;
}

QString EqualizerController::messageFor(int track, int clip, int effectIndex) const
{
    if (m_message.isEmpty() || effectIndex != m_effectIndex)
        return {};
    const drift::Effect *effect = equalizerAt(track, clip, effectIndex);
    if (!effect || m_app->effectHostClip(track, clip, drift::AdjustmentKind::AudioEffects)->id != m_hostId)
        return {};
    for (const drift::EqMove &move : m_moves) {
        const drift::EqBandSpec &spec = drift::kEqBands[move.band];
        if (std::abs(staticValue(*effect, spec.freqKey, spec.defaultFreq) - move.freq) > 0.5
            || std::abs(staticValue(*effect, spec.gainKey, 0.0) - move.gainDb) > 0.05) {
            return {};
        }
    }
    return m_message;
}

std::optional<EqualizerController::Request> EqualizerController::prepare(drift::EqHelp help, int track, int clip,
                                                                         int effectIndex) const
{
    const drift::Effect *effect = equalizerAt(track, clip, effectIndex);
    if (!effect)
        return std::nullopt;
    const drift::Clip *host = m_app->effectHostClip(track, clip, drift::AdjustmentKind::AudioEffects);
    Request request;
    request.help = help;
    request.hostId = host->id;
    request.effectIndex = effectIndex;
    request.catalogId = effect->catalogId;
    request.startUs = host->timelineStart;
    request.durationUs = host->timelineDuration;
    request.snapshot = m_app->m_project.detachedCopy();

    const drift::ClipRef source = m_app->sourceClipRef(track, clip);
    if (source.trackIndex < 0)
        return request;
    const drift::Track &sourceTrack = m_app->m_project.tracks().at(source.trackIndex);
    const drift::Clip &sourceClip = sourceTrack.clips.at(source.clipIndex);
    if (sourceClip.type != drift::ClipType::Adjustment) {
        request.sourceId = sourceClip.id;
        request.startUs = sourceClip.timelineStart;
        request.durationUs = sourceClip.timelineDuration;
    } else if (sourceTrack.isAdjustmentLane()) {
        for (drift::Track &other : request.snapshot.tracks())
            other.muted = other.muted || other.id != sourceTrack.parentTrackId;
    }
    return request;
}

bool EqualizerController::start(drift::EqHelp help, int track, int clip, int effectIndex)
{
    if (m_busy)
        return false;
    std::optional<Request> prepared = prepare(help, track, clip, effectIndex);
    if (!prepared)
        return false;
    m_busy = true;
    emit changed();

    const auto request = std::make_shared<Request>(std::move(*prepared));
    auto *watcher = new QFutureWatcher<drift::LongTermSpectrum>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, request] {
        watcher->deleteLater();
        m_busy = false;
        apply(*request, watcher->result());
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([request] {
        return drift::measureClipSpectrum(request->snapshot, request->sourceId, request->startUs, request->durationUs);
    }));
    return true;
}

bool EqualizerController::apply(const Request &request, const drift::LongTermSpectrum &spectrum)
{
    int track = -1;
    int clip = -1;
    if (!findClipById(m_app->m_project, request.hostId, &track, &clip))
        return false;
    const drift::Effect *found = equalizerAt(track, clip, request.effectIndex);
    if (!found || found->catalogId != request.catalogId)
        return false;
    // A drag still in the air would otherwise put its own "before" over this step.
    if (m_app->drag()->interacting())
        m_app->drag()->commit();

    const QList<drift::EqMove> moves = drift::adviseEq(request.help, spectrum);
    const drift::Project before = m_app->m_project;
    drift::Clip &host = m_app->m_project.tracks()[track].clips[clip];
    const drift::TimeUs relative = clipRelativeUs(host, m_app->playheadUs());
    QStringList parts;
    for (const drift::EqMove &move : moves) {
        const drift::EqBandSpec &spec = drift::kEqBands[move.band];
        const auto write = [&](const char *key, double value) {
            m_app->writeClipProp(host, QStringLiteral("afx.%1.%2").arg(request.effectIndex).arg(QLatin1String(key)),
                                 relative, value, drift::KeyWrite::Edit, m_app->recordKeyframes());
        };
        write(spec.freqKey, move.freq);
        write(spec.gainKey, move.gainDb);
        write(spec.qKey, move.q);
        const QString band = QLatin1String(spec.gainLabel);
        parts.append(move.gainDb < 0.0 ? tr("%1 turned down %2 at %3").arg(band, dbText(move.gainDb), hzText(move.freq))
                                       : tr("%1 turned up %2 at %3").arg(band, dbText(move.gainDb), hzText(move.freq)));
    }

    m_hostId = request.hostId;
    m_effectIndex = request.effectIndex;
    m_moves = moves;
    m_message = spectrum.isEmpty()
                    ? tr("%1. The clip could not be measured, so these are typical values.").arg(parts.join(tr(", ")))
                    : tr("%1, chosen from this clip's sound.").arg(parts.join(tr(", ")));
    m_app->pushProjectEdit(before, request.help == drift::EqHelp::ReduceMud ? tr("Reduce mud") : tr("Add clarity"));
    m_app->finishEdit(m_message);
    emit changed();
    return true;
}

void EqualizerController::followSpectrum(int track, int clip)
{
    drift::AudioSpectrumTap &tap = m_app->playback()->spectrumTap();
    const drift::ClipRef source = m_app->sourceClipRef(track, clip);
    if (source.trackIndex < 0) {
        tap.setTarget({});
        return;
    }
    const drift::Track &sourceTrack = m_app->m_project.tracks().at(source.trackIndex);
    const drift::Clip &sourceClip = sourceTrack.clips.at(source.clipIndex);
    if (sourceClip.type != drift::ClipType::Adjustment) {
        tap.setTarget(sourceClip.id);
        return;
    }
    if (!sourceTrack.isAdjustmentLane()) {
        tap.setTarget(drift::AudioSpectrumTap::kMasterBus);
        return;
    }
    const drift::TimeUs now = m_app->playheadUs();
    for (const drift::Track &parent : m_app->m_project.tracks()) {
        if (parent.id != sourceTrack.parentTrackId)
            continue;
        for (const drift::Clip &heard : parent.clips) {
            if (now >= heard.timelineStart && now < heard.timelineEnd()) {
                tap.setTarget(heard.id);
                return;
            }
        }
    }
    tap.setTarget({});
}

void EqualizerController::stopSpectrum()
{
    m_app->playback()->spectrumTap().setTarget({});
}
