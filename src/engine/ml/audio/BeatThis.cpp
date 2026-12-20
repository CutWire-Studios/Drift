#include "engine/ml/audio/BeatThis.h"

#include "engine/addons/PackageSearchPaths.h"
#include "engine/audio/analysis/RealFft.h"
#include "engine/ml/runtime/OrtSupport.h"

#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace drift {

namespace {

constexpr const char *kModelFile = "beat_this.onnx";
constexpr int kBins = BeatThis::kFftSize / 2 + 1;
constexpr double kMinHz = 30.0;
constexpr double kMaxHz = 11000.0;
// What split_predict_aggregate fills frames no window covered with: probability 0.
constexpr float kUncoveredLogit = -1000.0f;

QString resolveModelDir()
{
    const QStringList roots = PackageSearchPaths::defaultSearchPaths(
        QStringLiteral("DRIFT_BEAT_THIS_MODEL_DIR"), QStringLiteral("models/beat-this"),
        QStringLiteral("beat-this-model"));
    for (const QString &root : roots) {
        if (QFile::exists(QDir(root).filePath(QLatin1String(kModelFile))))
            return root;
    }
    return {};
}

// torchaudio's slaney scale: linear below 1 kHz, logarithmic above.
double hzToMel(double hz)
{
    constexpr double fSp = 200.0 / 3.0;
    constexpr double minLogMel = 1000.0 / fSp;
    const double logStep = std::log(6.4) / 27.0;
    return hz >= 1000.0 ? minLogMel + std::log(hz / 1000.0) / logStep : hz / fSp;
}

double melToHz(double mel)
{
    constexpr double fSp = 200.0 / 3.0;
    constexpr double minLogMel = 1000.0 / fSp;
    const double logStep = std::log(6.4) / 27.0;
    return mel >= minLogMel ? 1000.0 * std::exp(logStep * (mel - minLogMel)) : mel * fSp;
}

// The non-zero span of each band of the filterbank, so the projection skips the zeros.
struct MelBand
{
    int first = 0;
    int last = -1; // inclusive
};

const std::array<MelBand, BeatThis::kMels> &melBands()
{
    static const std::array<MelBand, BeatThis::kMels> bands = [] {
        std::array<MelBand, BeatThis::kMels> out{};
        const std::vector<float> &fb = BeatThis::melFilterbank();
        for (int m = 0; m < BeatThis::kMels; ++m) {
            MelBand &band = out[static_cast<size_t>(m)];
            band.first = kBins;
            for (int k = 0; k < kBins; ++k) {
                if (fb[static_cast<size_t>(k) * BeatThis::kMels + static_cast<size_t>(m)] > 0.0f) {
                    band.first = std::min(band.first, k);
                    band.last = k;
                }
            }
        }
        return out;
    }();
    return bands;
}

float sigmoid(float logit)
{
    return 1.0f / (1.0f + std::exp(-logit));
}

} // namespace

struct BeatThis::Impl
{
    QMutex mutex;
    bool loaded = false;
    bool loadAttempted = false;
    QString error;
    std::unique_ptr<Ort::Session> session;

    bool ensureLoaded();
};

bool BeatThis::Impl::ensureLoaded()
{
    if (loaded)
        return true;
    if (loadAttempted)
        return false;
    loadAttempted = true;
    if (const auto rt = ort::ensureLoaded(); !rt) {
        error = rt.error();
        return false;
    }
    const QString dir = resolveModelDir();
    if (dir.isEmpty()) {
        error = QStringLiteral("Beat tracking model not found. Install it from the Addon Manager, place "
                               "it in models/beat-this, or set DRIFT_BEAT_THIS_MODEL_DIR.");
        return false;
    }
    Ort::Env &env = ort::env();
    const auto built = ort::buildSessions(env, "beat-this", false, [&](Ort::SessionOptions &opts) {
        session = std::make_unique<Ort::Session>(env, ort::ortPath(QDir(dir).filePath(QLatin1String(kModelFile))).c_str(),
                                                 opts);
    });
    if (!built) {
        error = QStringLiteral("Failed to load the beat tracking model: ") + built.error();
        session.reset();
        return false;
    }
    const std::vector<std::string> inputs = ort::sessionNames(*session, true);
    const std::vector<std::string> outputs = ort::sessionNames(*session, false);
    const auto hasOutput = [&outputs](const char *name) {
        return std::find(outputs.begin(), outputs.end(), name) != outputs.end();
    };
    if (inputs != std::vector<std::string>{"spect"} || !hasOutput("beat") || !hasOutput("downbeat")) {
        error = QStringLiteral("%1 is not the Beat This! export Drift expects").arg(QLatin1String(kModelFile));
        session.reset();
        return false;
    }
    loaded = true;
    return true;
}

BeatThis::BeatThis() : d(std::make_unique<Impl>()) {}
BeatThis::~BeatThis() = default;

BeatThis &BeatThis::instance()
{
    // Deliberately leaked, for the same reason as Sam2Segmenter: freeing the sessions during exit
    // runs after the CUDA driver's teardown and aborts the process.
    static BeatThis *inst = new BeatThis;
    return *inst;
}

bool BeatThis::modelPresent()
{
    return !resolveModelDir().isEmpty();
}

bool BeatThis::available()
{
    QMutexLocker lock(&d->mutex);
    return d->ensureLoaded();
}

QString BeatThis::lastError() const
{
    return d->error;
}

const std::vector<float> &BeatThis::melFilterbank()
{
    // melscale_fbanks(n_freqs=513, f_min=30, f_max=11000, n_mels=128, sample_rate=22050, norm=None,
    // mel_scale="slaney"). The bin frequencies are linspace(0, sample_rate // 2): 11025, an integer.
    static const std::vector<float> fb = [] {
        std::array<double, kMels + 2> edges{};
        const double lo = hzToMel(kMinHz), hi = hzToMel(kMaxHz);
        for (int i = 0; i < kMels + 2; ++i)
            edges[static_cast<size_t>(i)] = melToHz(lo + (hi - lo) * i / (kMels + 1));
        std::vector<float> out(static_cast<size_t>(kBins) * kMels, 0.0f);
        for (int k = 0; k < kBins; ++k) {
            const double hz = (kSampleRate / 2) * static_cast<double>(k) / (kBins - 1);
            for (int m = 0; m < kMels; ++m) {
                const double a = edges[static_cast<size_t>(m)], b = edges[static_cast<size_t>(m) + 1],
                             c = edges[static_cast<size_t>(m) + 2];
                const double w = std::min((hz - a) / (b - a), (c - hz) / (c - b));
                out[static_cast<size_t>(k) * kMels + static_cast<size_t>(m)] = static_cast<float>(std::max(0.0, w));
            }
        }
        return out;
    }();
    return fb;
}

std::vector<float> BeatThis::logMel(const float *pcm, qint64 samples)
{
    constexpr int half = kFftSize / 2;
    if (!pcm || samples <= half)
        return {};
    RealFft fft(kFftSize);
    if (!fft.ok())
        return {};
    static const std::vector<float> window = [] {
        std::vector<float> w(kFftSize);
        for (int i = 0; i < kFftSize; ++i)
            w[static_cast<size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * M_PI * i / kFftSize));
        return w;
    }();
    const std::vector<float> &fb = melFilterbank();
    const std::array<MelBand, kMels> &bands = melBands();
    // torch.stft(normalized=True), which is what normalized="frame_length" asks for.
    const float scale = 1.0f / std::sqrt(static_cast<float>(kFftSize));

    const int frames = frameCount(samples);
    std::vector<float> out(static_cast<size_t>(frames) * kMels);
    std::array<float, kBins> magnitude{};
    for (int t = 0; t < frames; ++t) {
        const qint64 begin = static_cast<qint64>(t) * kHop - half;
        float *in = fft.in();
        for (int k = 0; k < kFftSize; ++k) {
            qint64 i = begin + k;
            // Reflect without repeating the edge sample, as torch's "reflect" pad does.
            if (i < 0)
                i = -i;
            else if (i >= samples)
                i = 2 * (samples - 1) - i;
            in[k] = pcm[i] * window[static_cast<size_t>(k)];
        }
        fft.run();
        const float *spec = fft.out();
        for (int k = 0; k < kBins; ++k)
            magnitude[static_cast<size_t>(k)] = std::sqrt(spec[2 * k] * spec[2 * k] + spec[2 * k + 1] * spec[2 * k + 1]) * scale;
        float *row = out.data() + static_cast<size_t>(t) * kMels;
        for (int m = 0; m < kMels; ++m) {
            const MelBand &band = bands[static_cast<size_t>(m)];
            float acc = 0.0f;
            for (int k = band.first; k <= band.last; ++k)
                acc += magnitude[static_cast<size_t>(k)] * fb[static_cast<size_t>(k) * kMels + static_cast<size_t>(m)];
            row[m] = std::log1p(1000.0f * acc);
        }
    }
    return out;
}

std::vector<int> BeatThis::chunkStarts(int frames)
{
    std::vector<int> starts;
    for (int s = -kBorderFrames; s < frames - kBorderFrames; s += kChunkFrames - 2 * kBorderFrames)
        starts.push_back(s);
    if (frames > kChunkFrames - 2 * kBorderFrames)
        starts.back() = frames - (kChunkFrames - kBorderFrames);
    return starts;
}

BeatThisActivation BeatThis::activations(const float *pcm, qint64 frames, const std::function<bool(double)> &progress)
{
    const std::vector<float> spect = logMel(pcm, frames);
    if (spect.empty())
        return {};
    const int count = static_cast<int>(spect.size() / kMels);
    const std::vector<int> starts = chunkStarts(count);

    QMutexLocker lock(&d->mutex);
    if (!d->ensureLoaded())
        return {};

    std::vector<float> beat(static_cast<size_t>(count), kUncoveredLogit);
    std::vector<float> downbeat(static_cast<size_t>(count), kUncoveredLogit);
    // The export is static at [1, 1500, 128]: a piece shorter than a window is zero-padded to it,
    // where the reference would feed a shorter window. Zero is the log-mel of silence.
    std::vector<float> window(static_cast<size_t>(kChunkFrames) * kMels);
    const std::array<int64_t, 3> shape{1, kChunkFrames, kMels};
    const char *inNames[] = {"spect"};
    const char *outNames[] = {"beat", "downbeat"};
    try {
        // Last window first, so earlier windows overwrite the overlap: keep_first.
        for (size_t n = starts.size(); n-- > 0;) {
            const int start = starts[n];
            std::fill(window.begin(), window.end(), 0.0f);
            const int from = std::max(0, start), to = std::min(count, start + kChunkFrames);
            std::copy(spect.begin() + static_cast<qint64>(from) * kMels, spect.begin() + static_cast<qint64>(to) * kMels,
                      window.begin() + static_cast<qint64>(from - start) * kMels);
            Ort::Value input = Ort::Value::CreateTensor<float>(ort::cpuMemory(), window.data(), window.size(),
                                                               shape.data(), shape.size());
            const std::vector<Ort::Value> result =
                d->session->Run(Ort::RunOptions{nullptr}, inNames, &input, 1, outNames, 2);
            const float *b = result[0].GetTensorData<float>();
            const float *db = result[1].GetTensorData<float>();
            for (int j = kBorderFrames; j < kChunkFrames - kBorderFrames; ++j) {
                const int f = start + j;
                if (f < 0 || f >= count)
                    continue;
                beat[static_cast<size_t>(f)] = b[j];
                downbeat[static_cast<size_t>(f)] = db[j];
            }
            const double done = static_cast<double>(starts.size() - n) / static_cast<double>(starts.size());
            if (progress && !progress(done))
                return {};
        }
    } catch (const Ort::Exception &e) {
        d->error = QString::fromUtf8(e.what());
        return {};
    }
    for (float &v : beat)
        v = sigmoid(v);
    for (float &v : downbeat)
        v = sigmoid(v);
    return {std::move(beat), std::move(downbeat)};
}

} // namespace drift
