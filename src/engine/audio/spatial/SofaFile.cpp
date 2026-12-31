#include "engine/audio/spatial/SofaFile.h"

#include "SofaLimits.h"

#include <mysofa.h>

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace drift {

namespace {

// Published sets go up to about 12,000 positions and 8192 taps, never both.
constexpr size_t kMaxPositions = 65536;
constexpr size_t kMaxReceivers = 64;
constexpr size_t kMinTaps = 32;
constexpr size_t kMaxTaps = 8192;
constexpr size_t kMaxSamples = size_t(1) << 26;
constexpr float kMaxDelaySeconds = 0.1f;

QString damaged()
{
    return QCoreApplication::translate("EarLibrary", "The file is damaged or is not a SOFA file.");
}

std::span<const float> valuesOf(const MYSOFA_ARRAY &array)
{
    return array.values ? std::span<const float>(array.values, array.elements) : std::span<const float>();
}

QByteArray attribute(const MYSOFA_ATTRIBUTE *list, const char *name)
{
    for (; list; list = list->next) {
        if (list->name && qstrcmp(list->name, name) == 0)
            return QByteArray(list->value ? list->value : "");
    }
    return {};
}

bool finite(std::span<const float> values)
{
    return std::all_of(values.begin(), values.end(), [](float x) { return std::isfinite(x); });
}

// SOFA looks along +x with y to the left and z up; its azimuth runs to the left. Coordinates are
// spherical, in degrees, unless the file says otherwise.
Vec3 positionOf(const float *c, bool cartesian)
{
    if (cartesian)
        return {-c[1], c[2], c[0]};
    return toCartesian({-c[0], c[1], c[2]});
}

} // namespace

Expected<HrirMeasurement> readSofa(const QByteArray &bytes)
{
    const SofaLimits limits(static_cast<size_t>(bytes.size()));
    int error = MYSOFA_OK;
    const MYSOFA_HRTF *file = mysofa_load_data(bytes.constData(), static_cast<size_t>(bytes.size()), &error);
    if (!file || error != MYSOFA_OK || limits.exceeded())
        return std::unexpected(damaged());

    const QByteArray convention = attribute(file->attributes, "SOFAConventions");
    if (convention != "SimpleFreeFieldHRIR") {
        return std::unexpected(
            convention.isEmpty()
                ? damaged()
                : QCoreApplication::translate("EarLibrary",
                                              "This SOFA file holds %1 data. Drift needs SimpleFreeFieldHRIR.")
                      .arg(QString::fromUtf8(convention.left(64)).simplified()));
    }
    const QByteArray dataType = attribute(file->attributes, "DataType");
    if (!dataType.isEmpty() && dataType != "FIR")
        return std::unexpected(QCoreApplication::translate("EarLibrary", "This SOFA file does not hold impulse responses."));

    const size_t positions = file->M;
    const size_t receivers = file->R;
    const size_t taps = file->N;
    if (receivers < 2)
        return std::unexpected(QCoreApplication::translate("EarLibrary", "This SOFA file was not recorded at two ears."));
    if (taps > kMaxTaps)
        return std::unexpected(QCoreApplication::translate("EarLibrary", "This SOFA file is a recording of a room, not of ears alone."));
    if (positions == 0 || positions > kMaxPositions || receivers > kMaxReceivers || taps < kMinTaps
        || positions * receivers * taps > kMaxSamples)
        return std::unexpected(damaged());

    const std::span<const float> responses = valuesOf(file->DataIR);
    const std::span<const float> sources = valuesOf(file->SourcePosition);
    const std::span<const float> ears = valuesOf(file->ReceiverPosition);
    const std::span<const float> rates = valuesOf(file->DataSamplingRate);
    const std::span<const float> delays = valuesOf(file->DataDelay);
    if (responses.size() != positions * receivers * taps || sources.size() != positions * 3 || rates.empty()
        || (delays.size() != 0 && delays.size() != receivers && delays.size() != positions * receivers)
        || ears.size() < receivers * 3 || ears.size() % (receivers * 3) != 0)
        return std::unexpected(damaged());
    const float rate = rates[0];
    if (!(rate >= 8000.0f && rate <= 192000.0f)
        || std::any_of(rates.begin(), rates.end(), [rate](float x) { return x != rate; }))
        return std::unexpected(QCoreApplication::translate("EarLibrary", "The sample rate of this SOFA file is not supported."));
    if (!finite(responses) || !finite(sources) || !finite(ears) || !finite(delays)
        || std::any_of(responses.begin(), responses.end(), [](float x) { return std::abs(x) > 1.0e4f; })
        || std::any_of(delays.begin(), delays.end(), [rate](float x) { return std::abs(x) > kMaxDelaySeconds * rate; }))
        return std::unexpected(damaged());

    // The ears are the receivers furthest out to either side; some sets have more microphones.
    const bool earsCartesian = attribute(file->ReceiverPosition.attributes, "Type") != "spherical";
    const size_t earStride = ears.size() / (receivers * 3); // one position, or one for each measurement
    const auto side = [&](size_t receiver) {
        const float *c = &ears[receiver * 3 * earStride];
        const float triple[3] = {c[0], c[earStride], c[2 * earStride]};
        return positionOf(triple, earsCartesian).x;
    };
    size_t left = 0;
    size_t right = 1;
    if (side(1) < side(0))
        std::swap(left, right);
    for (size_t r = 2; r < receivers; ++r) {
        if (side(r) < side(left))
            left = r;
        else if (side(r) > side(right))
            right = r;
    }

    HrirMeasurement out;
    out.sampleRate = double(rate);
    out.taps = taps;
    const bool cartesian = attribute(file->SourcePosition.attributes, "Type") == "cartesian";
    out.positions.reserve(positions);
    out.delays.reserve(positions);
    out.responses.reserve(positions * 2 * taps);
    for (size_t m = 0; m < positions; ++m) {
        const float *c = &sources[m * 3];
        if (std::any_of(c, c + 3, [](float x) { return std::abs(x) > 1.0e4f; }))
            return std::unexpected(damaged());
        out.positions.push_back(positionOf(c, cartesian));
        std::array<double, 2> delay{};
        for (size_t e = 0; e < 2; ++e) {
            const size_t receiver = e == 0 ? left : right;
            const float *response = &responses[(m * receivers + receiver) * taps];
            out.responses.insert(out.responses.end(), response, response + taps);
            if (!delays.empty())
                delay[e] = double(delays[(delays.size() == receivers ? 0 : m * receivers) + receiver]) / double(rate);
        }
        out.delays.push_back(delay);
    }
    return out;
}

} // namespace drift
