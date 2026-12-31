#include "app/editor/sessions/EqCurveModel.h"

#include "app/editor/AppController.h"
#include "app/jobs/audio/EqualizerController.h"
#include "engine/audio/AudioSpectrumTap.h"
#include "engine/audio/analysis/AudioFrameAnalysis.h"

#include <QLocale>

#include <algorithm>
#include <cmath>

using namespace drift;

namespace {

constexpr int kListenMs = 33;
constexpr int kWindow = 2048;
// A touch wobbles more than a mouse before it means to drag.
constexpr double kMouseSlackPx = 2.0;
constexpr double kTouchSlackPx = 6.0;

// Half an octave of averaging, in two passes: the bins are far apart in the bass and noisy in the
// treble, and it is the outline that is wanted.
std::array<float, 512> smoothed(std::array<float, 512> bins)
{
    constexpr int reach = 6;
    const int count = static_cast<int>(bins.size());
    for (int pass = 0; pass < 2; ++pass) {
        const std::array<float, 512> from = bins;
        for (int i = 0; i < count; ++i) {
            const int first = std::max(0, i - reach);
            const int last = std::min(count - 1, i + reach);
            float sum = 0.0f;
            for (int k = first; k <= last; ++k)
                sum += from[static_cast<std::size_t>(k)];
            bins[static_cast<std::size_t>(i)] = sum / static_cast<float>(last - first + 1);
        }
    }
    return bins;
}

double octaves()
{
    return std::log2(kEqMaxHz / kEqMinHz);
}

} // namespace

EqCurveModel::EqCurveModel(QObject *parent)
    : QObject(parent)
{
    m_listenTimer.setInterval(kListenMs);
    connect(&m_listenTimer, &QTimer::timeout, this, &EqCurveModel::listen);
    connect(this, &EqCurveModel::targetChanged, this, [this] {
        dropDrag();
        reload();
    });
}

EqCurveModel::~EqCurveModel()
{
    if (m_listening && m_equalizer)
        m_equalizer->stopSpectrum();
}

EqualizerController *EqCurveModel::equalizer() const
{
    return m_equalizer;
}

AppController *EqCurveModel::app() const
{
    return m_equalizer ? m_equalizer->app() : nullptr;
}

void EqCurveModel::setEqualizer(EqualizerController *equalizer)
{
    if (m_equalizer == equalizer)
        return;
    if (AppController *old = app()) {
        old->disconnect(this);
        old->drag()->disconnect(this);
        m_equalizer->disconnect(this);
    }
    m_equalizer = equalizer;
    if (AppController *now = app()) {
        connect(m_equalizer, &EqualizerController::changed, this, &EqCurveModel::changed);
        connect(now, &AppController::tracksChanged, this, &EqCurveModel::reload);
        connect(now, &AppController::playingChanged, this, &EqCurveModel::changed);
        connect(now, &AppController::recordKeyframesChanged, this, &EqCurveModel::changed);
        connect(now, &AppController::inspectorPlayheadChanged, this, [this] {
            if (m_anyKeyed)
                reload();
        });
        connect(now, &AppController::clipPropertiesPreviewed, this, [this](int track, int clip, const QStringList &keys) {
            const QString mine = QStringLiteral("afx.%1.").arg(m_effectIndex);
            if (track == m_track && clip == m_clip
                && std::any_of(keys.begin(), keys.end(), [&](const QString &key) { return key.startsWith(mine); }))
                reload();
        });
        connect(now->drag(), &manip::DragSession::cancelled, this, [this] {
            dropDrag();
            reload();
        });
    }
    emit targetChanged();
}

void EqCurveModel::setPlot(const QRectF &plot)
{
    if (m_plot == plot)
        return;
    m_plot = plot;
    emit plotChanged();
    emit changed();
}

double EqCurveModel::read(const char *key, double fallback) const
{
    return app()->propertyValueAt(m_track, m_clip, QStringLiteral("afx.%1.%2").arg(m_effectIndex).arg(QLatin1String(key)),
                                  app()->playheadSeconds(), fallback);
}

void EqCurveModel::reload()
{
    const Effect *effect = m_equalizer ? m_equalizer->equalizerAt(m_track, m_clip, m_effectIndex) : nullptr;
    m_valid = effect != nullptr;
    m_settings = EqSettings();
    m_keyed.fill(false);
    m_anyKeyed = false;
    if (effect) {
        const auto keyed = [effect](const char *key) {
            return key && !effect->paramKeyframes.value(QLatin1String(key)).isEmpty();
        };
        for (std::size_t i = 0; i < kEqBandCount; ++i) {
            const EqBandSpec &spec = kEqBands[i];
            EqBandSettings &band = m_settings.bands[i];
            band.freq = read(spec.freqKey, spec.defaultFreq);
            band.q = read(spec.qKey, spec.defaultQ);
            if (spec.gainKey)
                band.gainDb = read(spec.gainKey, 0.0);
            m_keyed[i] = keyed(spec.freqKey) || keyed(spec.gainKey) || keyed(spec.qKey);
            m_anyKeyed = m_anyKeyed || m_keyed[i];
        }
        m_settings.outputDb = read(kEqOutputKey, 0.0);
        m_anyKeyed = m_anyKeyed || keyed(kEqOutputKey);
    }
    emit changed();
}

double EqCurveModel::xOfHz(double hz) const
{
    return m_plot.left() + m_plot.width() * std::log2(hz / kEqMinHz) / octaves();
}

double EqCurveModel::hzOfX(double x) const
{
    return kEqMinHz * std::exp2((x - m_plot.left()) / m_plot.width() * octaves());
}

double EqCurveModel::yOfDb(double db) const
{
    return m_plot.center().y() - db / kEqGainRangeDb * m_plot.height() / 2.0;
}

double EqCurveModel::dbOfY(double y) const
{
    return (m_plot.center().y() - y) / (m_plot.height() / 2.0) * kEqGainRangeDb;
}

double EqCurveModel::dotDb(int band) const
{
    return kEqBands[static_cast<std::size_t>(band)].gainKey ? m_settings.bands[static_cast<std::size_t>(band)].gainDb : 0.0;
}

QList<EqDot> EqCurveModel::dots() const
{
    QList<EqDot> out;
    if (!m_valid)
        return out;
    for (int i = 0; i < static_cast<int>(kEqBandCount); ++i) {
        const EqBandSpec &spec = kEqBands[static_cast<std::size_t>(i)];
        const EqBandSettings &band = m_settings.bands[static_cast<std::size_t>(i)];
        EqDot dot;
        dot.x = xOfHz(band.freq);
        dot.y = yOfDb(dotDb(i));
        dot.selected = i == m_selected;
        dot.hot = i == m_hot;
        dot.off = spec.gainKey ? std::abs(band.gainDb) < 0.05 : std::abs(band.freq - spec.defaultFreq) < 0.5;
        out.append(dot);
    }
    return out;
}

QList<EqRegion> EqCurveModel::regions() const
{
    struct Named
    {
        QString label;
        QString hint;
        double from;
        double to;
    };
    const Named named[] = {
        {tr("Rumble"), tr("Traffic, wind, handling noise and deep bass"), 20, 150},
        {tr("Mud"), tr("Too much here sounds boxy or muffled"), 150, 500},
        {tr("Body"), tr("The core of voices and instruments"), 500, 2000},
        {tr("Presence"), tr("Clear consonants and attack; too much is harsh"), 2000, 6000},
        {tr("Air"), tr("Breath, sparkle and hiss"), 6000, 20000},
    };
    QList<EqRegion> out;
    for (const Named &region : named)
        out.append({region.label, region.hint, xOfHz(region.from), xOfHz(region.to) - xOfHz(region.from)});
    return out;
}

QString EqCurveModel::bandName() const
{
    const EqBandSpec &spec = kEqBands[static_cast<std::size_t>(m_selected)];
    // As on the band's own sliders, whose labels come from the manifest untranslated.
    return QLatin1String(spec.gainLabel ? spec.gainLabel : spec.freqLabel);
}

QString EqCurveModel::bandValues() const
{
    const EqBandSpec &spec = kEqBands[static_cast<std::size_t>(m_selected)];
    const EqBandSettings &band = m_settings.bands[static_cast<std::size_t>(m_selected)];
    const QLocale locale;
    if (!spec.gainKey && std::abs(band.freq - spec.defaultFreq) < 0.5)
        return tr("Off");
    const QString hz = band.freq < 1000.0 ? tr("%1 Hz").arg(locale.toString(band.freq, 'f', 0))
                                          : tr("%1 kHz").arg(locale.toString(band.freq / 1000.0, 'f', 2));
    const QString focus = tr("focus %1").arg(locale.toString(band.q, 'f', 2));
    if (!spec.gainKey)
        return tr("%1, %2").arg(hz, focus);
    const QString sign = band.gainDb > 0.04 ? QStringLiteral("+") : QString();
    return tr("%1, %2 dB, %3").arg(hz, sign + locale.toString(band.gainDb, 'f', 1), focus);
}

bool EqCurveModel::locked() const
{
    return app() && app()->playing()
           && (app()->recordKeyframes() || m_keyed[static_cast<std::size_t>(m_selected)]);
}

QString EqCurveModel::message() const
{
    return m_equalizer ? m_equalizer->messageFor(m_track, m_clip, m_effectIndex) : QString();
}

int EqCurveModel::dotAt(const QPointF &px, double reach) const
{
    if (!m_valid)
        return -1;
    int best = -1;
    double bestDistance = reach;
    for (int i = 0; i < static_cast<int>(kEqBandCount); ++i) {
        const QPointF dot(xOfHz(m_settings.bands[static_cast<std::size_t>(i)].freq), yOfDb(dotDb(i)));
        double distance = std::hypot(px.x() - dot.x(), px.y() - dot.y());
        if (distance > reach)
            continue;
        // Where two dots meet, the one picked last stays in hand.
        if (i == m_selected)
            distance -= reach / 2.0;
        if (distance <= bestDistance) {
            best = i;
            bestDistance = distance;
        }
    }
    return best;
}

bool EqCurveModel::press(const QPointF &px, int device)
{
    const bool mouse = device == static_cast<int>(manip::DragSession::Device::Mouse);
    const int band = dotAt(px, mouse ? kMouseReachPx : kTouchReachPx);
    if (band < 0)
        return false;
    m_selected = band;
    m_pressed = true;
    m_device = device;
    m_pressPx = px;
    m_pressBand = m_settings.bands[static_cast<std::size_t>(band)];
    emit changed();
    return true;
}

bool EqCurveModel::begin()
{
    if (!m_valid || locked())
        return false;
    app()->drag()->begin(QStringLiteral("equalizer"), static_cast<manip::DragSession::Device>(m_device),
                         tr("Adjust equalizer"));
    return true;
}

void EqCurveModel::move(const QPointF &px, int modifiers)
{
    if (!m_pressed)
        return;
    QPointF by = px - m_pressPx;
    if (!m_dragging) {
        const bool mouse = m_device == static_cast<int>(manip::DragSession::Device::Mouse);
        if (std::hypot(by.x(), by.y()) < (mouse ? kMouseSlackPx : kTouchSlackPx) || !begin())
            return;
        m_dragging = true;
    }
    if ((modifiers & Qt::ShiftModifier) != 0) {
        if (std::abs(by.x()) > std::abs(by.y()))
            by.setY(0.0);
        else
            by.setX(0.0);
    }
    const double hz = hzOfX(xOfHz(m_pressBand.freq) + by.x());
    const EqBandSettings before = m_settings.bands[static_cast<std::size_t>(m_selected)];
    write(m_selected, Value::Frequency, hz);
    if (kEqBands[static_cast<std::size_t>(m_selected)].gainKey)
        write(m_selected, Value::Gain, dbOfY(yOfDb(m_pressBand.gainDb) + by.y()));
    const EqBandSettings &after = m_settings.bands[static_cast<std::size_t>(m_selected)];
    if (before.freq != after.freq || before.gainDb != after.gainDb)
        app()->drag()->update(bandValues());
}

void EqCurveModel::write(int band, Value what, double value)
{
    const EqBandSpec &spec = kEqBands[static_cast<std::size_t>(band)];
    EqBandSettings &now = m_settings.bands[static_cast<std::size_t>(band)];
    const char *key = spec.freqKey;
    double *held = &now.freq;
    if (what == Value::Frequency) {
        value = std::clamp(std::round(value), spec.minFreq, spec.maxFreq);
    } else if (what == Value::Gain) {
        key = spec.gainKey;
        held = &now.gainDb;
        value = std::clamp(std::round(value * 10.0) / 10.0, -kEqGainRangeDb, kEqGainRangeDb);
    } else {
        key = spec.qKey;
        held = &now.q;
        value = std::clamp(std::round(value * 100.0) / 100.0, spec.minQ, spec.maxQ);
    }
    if (*held == value)
        return;
    // The announcement that follows reloads the settings.
    app()->previewSetClipKeyframe(m_track, m_clip,
                                  QStringLiteral("afx.%1.%2").arg(m_effectIndex).arg(QLatin1String(key)),
                                  app()->playheadSeconds(), value);
}

void EqCurveModel::release()
{
    const bool edited = m_dragging;
    dropDrag();
    if (edited)
        app()->drag()->commit();
    emit changed();
}

void EqCurveModel::cancel()
{
    const bool edited = m_dragging;
    dropDrag();
    if (edited)
        app()->drag()->cancel();
    emit changed();
}

void EqCurveModel::dropDrag()
{
    m_pressed = false;
    m_dragging = false;
    m_pinching = false;
}

void EqCurveModel::hover(const QPointF &px)
{
    const int hot = dotAt(px, kMouseReachPx);
    if (hot == m_hot)
        return;
    m_hot = hot;
    emit changed();
}

void EqCurveModel::clearHover()
{
    if (m_hot < 0)
        return;
    m_hot = -1;
    emit changed();
}

void EqCurveModel::resetAt(const QPointF &px, int device)
{
    const bool mouse = device == static_cast<int>(manip::DragSession::Device::Mouse);
    const int band = dotAt(px, mouse ? kMouseReachPx : kTouchReachPx);
    if (band < 0)
        return;
    m_selected = band;
    resetSelected();
}

void EqCurveModel::resetSelected()
{
    if (!begin())
        return;
    const EqBandSpec &spec = kEqBands[static_cast<std::size_t>(m_selected)];
    write(m_selected, Value::Frequency, spec.defaultFreq);
    if (spec.gainKey)
        write(m_selected, Value::Gain, 0.0);
    write(m_selected, Value::Q, spec.defaultQ);
    app()->drag()->commit();
}

void EqCurveModel::nudge(int stepsX, int stepsY, bool coarse)
{
    if (!m_valid || locked())
        return;
    app()->drag()->nudge(tr("Adjust equalizer"));
    const EqBandSettings band = m_settings.bands[static_cast<std::size_t>(m_selected)];
    const int by = coarse ? 4 : 1;
    if (stepsX != 0) {
        const double hz = band.freq * std::exp2(stepsX * by / 12.0);
        // Down among the bass a twelfth of an octave is not much over the 1 Hz the value is kept to.
        write(m_selected, Value::Frequency, stepsX > 0 ? std::max(hz, band.freq + 1.0) : std::min(hz, band.freq - 1.0));
    }
    if (stepsY != 0 && kEqBands[static_cast<std::size_t>(m_selected)].gainKey)
        write(m_selected, Value::Gain, band.gainDb + stepsY * by * 0.5);
}

void EqCurveModel::nudgeFocus(int steps)
{
    if (!m_valid || locked())
        return;
    app()->drag()->nudge(tr("Adjust equalizer"));
    write(m_selected, Value::Q, m_settings.bands[static_cast<std::size_t>(m_selected)].q * std::pow(1.15, steps));
}

bool EqCurveModel::wheel(const QPointF &px, double angleDelta)
{
    const int band = dotAt(px, kMouseReachPx);
    if (band < 0 || angleDelta == 0.0)
        return false;
    if (m_dragging) {
        write(m_selected, Value::Q, m_settings.bands[static_cast<std::size_t>(m_selected)].q * std::pow(1.15, angleDelta / 120.0));
        return true;
    }
    m_selected = band;
    if (m_valid && !locked()) {
        app()->drag()->nudge(tr("Adjust equalizer"));
        write(band, Value::Q, m_settings.bands[static_cast<std::size_t>(band)].q * std::pow(1.15, angleDelta / 120.0));
    }
    emit changed();
    return true;
}

void EqCurveModel::pinchBegin()
{
    // The first finger may have picked up a dot on the way.
    if (m_pressed)
        cancel();
    m_device = static_cast<int>(manip::DragSession::Device::Touch);
    m_pinching = begin();
    m_pressBand = m_settings.bands[static_cast<std::size_t>(m_selected)];
}

void EqCurveModel::pinch(double scale)
{
    if (m_pinching && scale > 0.0) // fingers apart = a wider band = less focus
        write(m_selected, Value::Q, m_pressBand.q / scale);
}

void EqCurveModel::pinchEnd()
{
    if (!m_pinching)
        return;
    dropDrag();
    app()->drag()->commit();
}

void EqCurveModel::selectNext(int step)
{
    constexpr int count = static_cast<int>(kEqBandCount);
    m_selected = (m_selected + step + count) % count;
    emit changed();
}

void EqCurveModel::setListening(bool on)
{
    if (m_listening == on)
        return;
    m_listening = on;
    if (on) {
        m_listenTimer.start();
        listen();
    } else {
        m_listenTimer.stop();
        if (m_equalizer)
            m_equalizer->stopSpectrum();
        m_spectrum.clear();
        emit spectrumChanged();
    }
    emit listeningChanged();
}

void EqCurveModel::listen()
{
    if (!m_valid)
        return;
    // Every time round: which clip an equaliser on a lane works on changes as it plays, and
    // another equaliser on the same clip may just have let go.
    m_equalizer->followSpectrum(m_track, m_clip);

    std::array<float, kWindow> mono;
    int rate = 0;
    std::array<float, 512> heard{};
    if (app()->playback()->spectrumTap().read(app()->playback()->playheadUs(), kWindow, mono.data(), &rate))
        heard = smoothed(analyzeWindow(mono.data(), rate).spectrum);
    else if (m_spectrum.empty())
        return;

    m_spectrum.resize(heard.size(), 0.0f);
    for (std::size_t i = 0; i < heard.size(); ++i) {
        // Up at once, down slowly, so it can be read.
        const float pull = heard[i] > m_spectrum[i] ? 0.6f : 0.12f;
        m_spectrum[i] += (heard[i] - m_spectrum[i]) * pull;
    }
    emit spectrumChanged();
}
