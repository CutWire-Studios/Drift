#include "engine/audio/analysis/Stft.h"

#include "engine/media/FfmpegPtr.h"

#include <algorithm>
#include <cmath>

// MSVC does not define M_PI in <cmath>, and this is the guard the audio analysis beside it uses.
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

extern "C" {
#include <libavutil/mem.h>
#include <libavutil/tx.h>
}

namespace drift {


struct Stft::Impl
{
    AvTxContextPtr fwdTx;
    av_tx_fn fwdFn = nullptr;
    AvTxContextPtr invTx;
    av_tx_fn invFn = nullptr;
    AvMallocPtr<float[]> timeBuf; // fftSize reals
    AvMallocPtr<float[]> specBuf; // interleaved complex, bins + 1 slots of slack for av_tx
    std::vector<float> window;
};

Stft::Stft(int fftSize, int hop)
    : d(std::make_unique<Impl>())
{
    // Any even length av_tx can factor, not just a power of two: the stem separators are trained
    // at sizes like 7680 (2^9 * 15). An odd length has no real spectrum of fftSize / 2 + 1 bins,
    // and whatever else av_tx cannot build fails below.
    if (fftSize <= 0 || fftSize % 2 != 0 || hop <= 0 || hop > fftSize)
        return;

    const int bins = fftSize / 2 + 1;
    d->timeBuf.reset(static_cast<float *>(av_malloc(sizeof(float) * size_t(fftSize))));
    d->specBuf.reset(static_cast<float *>(av_malloc(sizeof(float) * 2 * size_t(bins + 1))));
    if (!d->timeBuf || !d->specBuf)
        return;

    float scale = 1.0f;
    AVTXContext *rawFwd = nullptr;
    const int fwdRc = av_tx_init(&rawFwd, &d->fwdFn, AV_TX_FLOAT_RDFT, 0, fftSize, &scale, 0);
    d->fwdTx.reset(rawFwd);
    if (fwdRc < 0)
        return;
    scale = 1.0f;
    AVTXContext *rawInv = nullptr;
    const int invRc = av_tx_init(&rawInv, &d->invFn, AV_TX_FLOAT_RDFT, 1, fftSize, &scale, 0);
    d->invTx.reset(rawInv);
    if (invRc < 0)
        return;

    // Periodic Hann, the window these models are trained with. Periodic rather than symmetric
    // (denominator fftSize, not fftSize - 1) is what makes the squared-window sum flat under
    // overlap-add, so the normalization below has nothing to correct in the steady state.
    d->window.resize(size_t(fftSize));
    for (int i = 0; i < fftSize; ++i)
        d->window[size_t(i)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * M_PI * i / double(fftSize)));

    m_fftSize = fftSize;
    m_hop = hop;
}

Stft::~Stft() = default;

bool Stft::ok() const
{
    return m_fftSize > 0 && d && d->fwdFn && d->invFn && !d->window.empty();
}

int Stft::frameCount(int64_t samples) const
{
    if (!ok() || samples <= 0)
        return 0;
    // Frame i starts at i * hop in the padded signal, which runs half a window ahead of sample 0.
    // Rounding up rather than down is what guarantees the final frame's window still reaches the
    // last sample when the length is not a multiple of the hop.
    return int((samples + m_hop - 1) / m_hop) + 1;
}

void Stft::analyze(const std::vector<float> &pcm, std::vector<float> *out)
{
    if (!out)
        return;
    out->clear();
    if (!ok() || pcm.empty())
        return;

    const int frames = frameCount(int64_t(pcm.size()));
    const int binCount = bins();
    const int half = m_fftSize / 2;
    out->assign(size_t(frames) * size_t(binCount) * 2, 0.0f);

    const int64_t length = int64_t(pcm.size());
    for (int frame = 0; frame < frames; ++frame) {
        const int64_t start = int64_t(frame) * m_hop - half;
        for (std::size_t k = 0; k < static_cast<std::size_t>(m_fftSize); ++k) {
            const int64_t index = start + static_cast<int64_t>(k);
            // Zero outside the signal: the pad is silence, not a reflection, matching what the
            // reference pipelines feed a model at the edges.
            const float sample = (index >= 0 && index < length) ? pcm[size_t(index)] : 0.0f;
            d->timeBuf[k] = sample * d->window[k];
        }
        d->fwdFn(d->fwdTx.get(), d->specBuf.get(), d->timeBuf.get(), sizeof(float));
        std::copy(d->specBuf.get(), d->specBuf.get() + size_t(binCount) * 2,
                  out->begin() + int64_t(frame) * binCount * 2);
    }
}

void Stft::synthesize(const std::vector<float> &spectra, int64_t samples, std::vector<float> *out)
{
    if (!out)
        return;
    out->clear();
    if (!ok() || samples <= 0)
        return;

    const int binCount = bins();
    const int half = m_fftSize / 2;
    const int64_t stride = int64_t(binCount) * 2;
    const int frames = int(std::min<int64_t>(frameCount(samples), int64_t(spectra.size()) / stride));

    // Accumulated over the padded span, so a frame overhanging either end has somewhere to land
    // and is simply dropped when the result is cropped back.
    const size_t paddedLength = size_t(samples) + size_t(m_fftSize);
    std::vector<float> acc(paddedLength, 0.0f);
    std::vector<float> windowSum(paddedLength, 0.0f);

    const float inverseScale = 1.0f / float(m_fftSize);
    for (int frame = 0; frame < frames; ++frame) {
        std::copy(spectra.begin() + int64_t(frame) * stride,
                  spectra.begin() + int64_t(frame + 1) * stride, d->specBuf.get());
        d->invFn(d->invTx.get(), d->timeBuf.get(), d->specBuf.get(), sizeof(float) * 2);

        const int64_t start = int64_t(frame) * m_hop - half;
        for (std::size_t k = 0; k < static_cast<std::size_t>(m_fftSize); ++k) {
            const int64_t index = start + static_cast<int64_t>(k) + half; // into the padded accumulator
            if (index < 0 || index >= int64_t(paddedLength))
                continue;
            const float w = d->window[size_t(k)];
            // The transform pair multiplies by fftSize, and the signal was already windowed once
            // on the way in; windowing again here is what makes the overlap-add weight w^2, which
            // the division below then removes exactly.
            acc[size_t(index)] += d->timeBuf[k] * inverseScale * w;
            windowSum[size_t(index)] += w * w;
        }
    }

    out->assign(size_t(samples), 0.0f);
    for (int64_t n = 0; n < samples; ++n) {
        const size_t index = size_t(n) + size_t(half);
        const float sum = windowSum[index];
        // Dividing by the measured sum rather than a COLA constant keeps the first and last half
        // window correct, where fewer frames overlap and the sum has not reached its plateau.
        (*out)[size_t(n)] = sum > 1e-8f ? acc[index] / sum : 0.0f;
    }
}

} // namespace drift
