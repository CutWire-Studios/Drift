#include "engine/ml/audio/StemSeparator.h"

#include "engine/addons/PackageSearchPaths.h"
#include "engine/audio/analysis/Stft.h"
#include "engine/ml/runtime/OrtSupport.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>

#include <onnxruntime_cxx_api.h>

#include <algorithm>

namespace drift {

namespace {

constexpr const char *kModelFile = "stem-vocals.onnx";
constexpr const char *kConfigFile = "config.json";

// Reported before the model is loaded, so a caller can resample ahead of asking. 44.1 kHz is what
// every stem separator of this family is trained at.
constexpr int kDefaultSampleRate = 44100;

QString resolveModelDir()
{
    const QStringList roots = PackageSearchPaths::defaultSearchPaths(
        QStringLiteral("DRIFT_STEM_MODEL_DIR"), QStringLiteral("models/kim-vocal-2"),
        QStringLiteral("stem-model"));

    // A directory only counts as a model when both pieces are there — a half-downloaded folder
    // must not look installed.
    for (const QString &root : roots) {
        const QDir dir(root);
        if (QFile::exists(dir.filePath(QLatin1String(kModelFile)))
            && QFile::exists(dir.filePath(QLatin1String(kConfigFile)))) {
            return root;
        }
    }
    return {};
}

} // namespace

struct StemSeparator::Impl
{
    // Voice isolation and rhythm analysis each run the separator from their own worker thread.
    QMutex mutex;
    bool loaded = false;
    bool loadAttempted = false;
    QString error;
    QString modelDir;

    // Declared by config.json; see StemSeparator.h for what each one means.
    QStringList stemNames;
    int sampleRate = kDefaultSampleRate;
    int fftSize = 0;
    int hop = 0;
    int modelBins = 0;
    int frames = 0;
    int channels = 0;
    int zeroBins = 0;
    float compensate = 1.0f;
    std::string inputName;
    std::string outputName;

    std::unique_ptr<Ort::Session> session;
    std::unique_ptr<Stft> stft;

    bool ensureLoaded();
    bool loadConfig(const QString &dir);
};

bool StemSeparator::Impl::loadConfig(const QString &dir)
{
    QFile file(QDir(dir).filePath(QLatin1String(kConfigFile)));
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Cannot read %1.").arg(QLatin1String(kConfigFile));
        return false;
    }
    const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();

    const auto readInt = [&](const char *key, int fallback) {
        return obj.value(QLatin1String(key)).toInt(fallback);
    };
    const QJsonArray stemArray = obj.value(QStringLiteral("stems")).toArray();
    stemNames.clear();
    for (const QJsonValue &value : stemArray) {
        if (const QString name = value.toString(); !name.isEmpty())
            stemNames.append(name);
    }
    sampleRate = readInt("sampleRate", 0);
    fftSize = readInt("fftSize", 0);
    hop = readInt("hop", 0);
    modelBins = readInt("modelBins", 0);
    frames = readInt("frames", 0);
    channels = readInt("channels", 0);
    zeroBins = readInt("zeroBins", 0);
    compensate = float(obj.value(QStringLiteral("compensate")).toDouble(1.0));
    inputName = obj.value(QStringLiteral("input")).toString().toStdString();
    const QJsonArray outputs = obj.value(QStringLiteral("outputs")).toArray();
    outputName = outputs.isEmpty() ? std::string() : outputs.at(0).toString().toStdString();

    const auto reject = [&](const QString &why) {
        error = QStringLiteral("%1 in %2 is not a model this build can run: %3.")
                    .arg(QLatin1String(kConfigFile), dir, why);
        return false;
    };
    if (stemNames.size() != 2)
        return reject(QStringLiteral("it declares %1 stems, not 2").arg(stemNames.size()));
    if (outputs.size() != 1)
        return reject(QStringLiteral("it declares %1 outputs, not 1").arg(outputs.size()));
    if (inputName.empty() || outputName.empty())
        return reject(QStringLiteral("the input or output tensor is unnamed"));
    // Two channels packed as (re, im) each is the only layout this arithmetic knows; a mono graph
    // would have to be run per channel, which is a different loop, not a different constant.
    if (channels != 2)
        return reject(QStringLiteral("it takes %1 channels, not 2").arg(channels));
    if (sampleRate <= 0 || hop <= 0 || frames <= 1)
        return reject(QStringLiteral("the rate, hop or frame count is not positive"));
    if (fftSize <= 0 || fftSize % 2 != 0 || hop > fftSize)
        return reject(QStringLiteral("fftSize %1 with hop %2 is not a usable transform")
                          .arg(fftSize)
                          .arg(hop));
    if (modelBins <= 0 || modelBins > fftSize / 2 + 1)
        return reject(QStringLiteral("modelBins %1 does not fit a %2-point transform")
                          .arg(modelBins)
                          .arg(fftSize));
    if (zeroBins < 0 || zeroBins > modelBins)
        return reject(QStringLiteral("zeroBins %1 does not fit %2 bins").arg(zeroBins).arg(modelBins));
    // The window has to be longer than twice the trim it loses at each edge, or a chunk yields no
    // usable audio at all.
    if (hop * (frames - 1) <= fftSize)
        return reject(QStringLiteral("a %1-frame window is shorter than the %2-sample transform")
                          .arg(frames)
                          .arg(fftSize));
    return true;
}

bool StemSeparator::Impl::ensureLoaded()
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

    modelDir = resolveModelDir();
    if (modelDir.isEmpty()) {
        error = QStringLiteral("Voice isolation model not found. Install it from the Addon "
                               "Manager, place it in models/kim-vocal-2, or set "
                               "DRIFT_STEM_MODEL_DIR.");
        return false;
    }

    if (!loadConfig(modelDir))
        return false;

    stft = std::make_unique<Stft>(fftSize, hop);
    if (!stft->ok()) {
        error = QStringLiteral("Failed to build a %1-point transform with a hop of %2.")
                    .arg(fftSize)
                    .arg(hop);
        return false;
    }

    Ort::Env &ortEnv = ort::env();
    const std::basic_string<ORTCHAR_T> path =
        ort::ortPath(QDir(modelDir).filePath(QLatin1String(kModelFile)));
    if (const auto built = ort::buildSessions(ortEnv, "stems", false, [&](Ort::SessionOptions &opts) {
            session = std::make_unique<Ort::Session>(ortEnv, path.c_str(), opts);
        });
        !built) {
        error = built.error();
        return false;
    }

    const std::vector<std::string> inNames = ort::sessionNames(*session, true);
    const std::vector<std::string> outNames = ort::sessionNames(*session, false);
    if (inNames.size() != 1 || outNames.size() != 1) {
        error = QStringLiteral("%1 has %2 inputs and %3 outputs; expected 1 and 1.")
                    .arg(QLatin1String(kModelFile))
                    .arg(inNames.size())
                    .arg(outNames.size());
        return false;
    }
    if (inNames.front() != inputName || outNames.front() != outputName) {
        error = QStringLiteral("%1 names its tensors %2 and %3, but %4 declares %5 and %6.")
                    .arg(QLatin1String(kModelFile),
                         QString::fromStdString(inNames.front()),
                         QString::fromStdString(outNames.front()),
                         QLatin1String(kConfigFile),
                         QString::fromStdString(inputName),
                         QString::fromStdString(outputName));
        return false;
    }

    loaded = true;
    return true;
}

StemSeparator::StemSeparator() : d(std::make_unique<Impl>()) {}
StemSeparator::~StemSeparator() = default;

StemSeparator &StemSeparator::instance()
{
    // Deliberately leaked, for the same reason as Sam2Segmenter: freeing the sessions during exit
    // runs after the CUDA driver's teardown and aborts the process.
    static StemSeparator *inst = new StemSeparator;
    return *inst;
}

bool StemSeparator::modelPresent()
{
    return !resolveModelDir().isEmpty();
}

bool StemSeparator::available()
{
    QMutexLocker lock(&d->mutex);
    return d->ensureLoaded();
}

QString StemSeparator::lastError() const
{
    return d->error;
}

int StemSeparator::sampleRate() const
{
    return d->sampleRate;
}

QStringList StemSeparator::stems() const
{
    return d->stemNames;
}

std::vector<std::vector<std::vector<float>>>
StemSeparator::separate(const std::vector<std::vector<float>> &channels,
                        const std::function<bool(double)> &progress)
{
    QMutexLocker lock(&d->mutex);
    if (!d->ensureLoaded() || channels.size() != size_t(d->channels))
        return {};
    const int64_t length = int64_t(channels.front().size());
    if (length <= 0)
        return {};
    for (const std::vector<float> &channel : channels) {
        if (int64_t(channel.size()) != length)
            return {};
    }

    const auto report = [&progress](double fraction) { return !progress || progress(fraction); };

    // The window the graph takes, and how much of it is usable. Every frame within half a
    // transform of either edge has seen silence that is not in the signal, so that much is
    // discarded at both ends and the windows step by what is left. The windows therefore tile the
    // output exactly, with no crossfade to get wrong.
    const int trim = d->fftSize / 2;
    const int64_t window = int64_t(d->hop) * (d->frames - 1);
    const int64_t usable = window - 2 * trim;
    const int64_t pad = usable - length % usable;
    const int64_t padded = trim + length + pad + trim;
    const int bins = d->stft->bins();

    std::vector<std::vector<float>> source(channels.size(), std::vector<float>(size_t(padded), 0.0f));
    for (size_t ch = 0; ch < channels.size(); ++ch)
        std::copy(channels[ch].begin(), channels[ch].end(), source[ch].begin() + trim);

    // Everything the chunk loop needs, allocated once: it runs per window and this is the render
    // path.
    const std::vector<int64_t> shape{1, int64_t(d->channels) * 2, int64_t(d->modelBins),
                                     int64_t(d->frames)};
    const size_t tensorSize = size_t(ort::elementCount(shape));
    std::vector<float> inputTensor(tensorSize, 0.0f);
    std::vector<float> outputTensor(tensorSize, 0.0f);
    std::vector<float> mono(size_t(window), 0.0f);
    std::vector<float> spectra;
    std::vector<float> masked(size_t(d->frames) * size_t(bins) * 2, 0.0f);
    std::vector<float> synthesized;
    std::vector<std::vector<float>> prediction(channels.size(),
                                               std::vector<float>(size_t(length + pad), 0.0f));

    const char *inNames[] = {d->inputName.c_str()};
    const char *outNames[] = {d->outputName.c_str()};
    const int64_t steps = (length + pad + usable - 1) / usable;

    for (int64_t step = 0; step < steps; ++step) {
        const int64_t at = step * usable;
        if (!report(double(step) / double(steps)))
            return {};

        for (size_t ch = 0; ch < channels.size(); ++ch) {
            std::copy(source[ch].begin() + at, source[ch].begin() + at + window, mono.begin());
            d->stft->analyze(mono, &spectra);
            if (int64_t(spectra.size()) < int64_t(d->frames) * bins * 2)
                return {};
            for (int bin = 0; bin < d->modelBins; ++bin) {
                const bool silence = bin < d->zeroBins;
                for (int frame = 0; frame < d->frames; ++frame) {
                    const size_t src = (size_t(frame) * size_t(bins) + size_t(bin)) * 2;
                    const size_t re = ((ch * 2) * size_t(d->modelBins) + size_t(bin))
                                          * size_t(d->frames)
                                      + size_t(frame);
                    const size_t im = re + size_t(d->modelBins) * size_t(d->frames);
                    inputTensor[re] = silence ? 0.0f : spectra[src];
                    inputTensor[im] = silence ? 0.0f : spectra[src + 1];
                }
            }
        }

        Ort::Value in = Ort::Value::CreateTensor<float>(ort::cpuMemory(), inputTensor.data(),
                                                        inputTensor.size(), shape.data(),
                                                        shape.size());
        Ort::Value out = Ort::Value::CreateTensor<float>(ort::cpuMemory(), outputTensor.data(),
                                                         outputTensor.size(), shape.data(),
                                                         shape.size());
        try {
            d->session->Run(Ort::RunOptions{nullptr}, inNames, &in, 1, outNames, &out, 1);
        } catch (const Ort::Exception &e) {
            d->error = QString::fromUtf8(e.what());
            return {};
        }

        for (size_t ch = 0; ch < channels.size(); ++ch) {
            // Bins the graph does not predict stay zero: they are absent from this stem rather
            // than guessed at, and the other stem keeps them through the subtraction below.
            std::fill(masked.begin(), masked.end(), 0.0f);
            for (int bin = 0; bin < d->modelBins; ++bin) {
                for (int frame = 0; frame < d->frames; ++frame) {
                    const size_t re = ((ch * 2) * size_t(d->modelBins) + size_t(bin))
                                          * size_t(d->frames)
                                      + size_t(frame);
                    const size_t im = re + size_t(d->modelBins) * size_t(d->frames);
                    const size_t dst = (size_t(frame) * size_t(bins) + size_t(bin)) * 2;
                    masked[dst] = outputTensor[re];
                    masked[dst + 1] = outputTensor[im];
                }
            }
            d->stft->synthesize(masked, window, &synthesized);
            const int64_t keep = std::min(usable, int64_t(length + pad) - at);
            if (keep <= 0 || int64_t(synthesized.size()) < trim + keep)
                continue;
            std::copy(synthesized.begin() + trim, synthesized.begin() + trim + keep,
                      prediction[ch].begin() + at);
        }
    }

    if (!report(1.0))
        return {};

    std::vector<std::vector<std::vector<float>>> stems(
        2, std::vector<std::vector<float>>(channels.size(), std::vector<float>(size_t(length), 0.0f)));
    for (size_t ch = 0; ch < channels.size(); ++ch) {
        for (int64_t i = 0; i < length; ++i) {
            const float voice = prediction[ch][size_t(i)];
            stems[0][ch][size_t(i)] = voice;
            stems[1][ch][size_t(i)] = channels[ch][size_t(i)] - voice * d->compensate;
        }
    }
    return stems;
}

} // namespace drift
