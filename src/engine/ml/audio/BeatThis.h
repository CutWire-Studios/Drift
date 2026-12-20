#pragma once

#include <QString>

#include <functional>
#include <memory>
#include <vector>

namespace drift {

// Frame-wise beat and downbeat probabilities, frame i at i / BeatThis::kFps seconds from the start
// of the audio. Empty when the model could not run or the caller cancelled.
struct BeatThisActivation
{
    std::vector<float> beat;
    std::vector<float> downbeat;
};

// Beat This! (Foscarin, Schlüter and Widmer, ISMIR 2024; CPJKU/beat_this, checkpoint final0) on ONNX
// Runtime. The graph is the network only, so the log-mel front end is computed here and has to
// match the reference exactly: features are log1p(1000 * mel), so a gain or window difference is
// not a constant offset and moves beats. The reference is torchaudio's MelSpectrogram as
// beat_this.preprocessing.LogMelSpect configures it: 22.05 kHz mono (the mean of the channels, not
// ffmpeg's -ac 1, which comes out 3 dB louder), n_fft 1024, hop 441 (50 fps), periodic Hann,
// centred with reflect padding, magnitude / sqrt(1024), 128 slaney mel bands from 30 Hz to 11 kHz
// with no area normalisation. Long audio goes through in 1500-frame windows that overlap by the
// 6-frame border the model was not trained on, earlier windows winning, as split_predict_aggregate
// does with keep_first.
// Synchronous; call it off the GUI thread. One inference at a time.
class BeatThis
{
public:
    static constexpr int kSampleRate = 22050;
    static constexpr int kFftSize = 1024;
    static constexpr int kHop = 441;
    static constexpr double kFps = 50.0;
    static constexpr int kMels = 128;
    static constexpr int kChunkFrames = 1500;
    static constexpr int kBorderFrames = 6;

    static BeatThis &instance();
    // Cheap file-existence check that constructs no ONNX session; checked per call, so a model
    // installed while the app runs is found by the next analysis.
    static bool modelPresent();

    // Loads the session on first use. Blocks; never call it from the GUI thread.
    bool available();
    QString lastError() const;

    // `pcm` is mono at kSampleRate. progress(fraction) returns false to cancel.
    BeatThisActivation activations(const float *pcm, qint64 frames, const std::function<bool(double)> &progress = {});

    // The front end, frame-major: frameCount(samples) rows of kMels. Empty below kFftSize / 2 + 1
    // samples, where reflect padding is undefined (torch refuses it too).
    static std::vector<float> logMel(const float *pcm, qint64 samples);
    static int frameCount(qint64 samples) { return static_cast<int>(samples / kHop) + 1; }
    // torchaudio's MelScale.fb: (kFftSize / 2 + 1) rows of kMels.
    static const std::vector<float> &melFilterbank();
    // Where each window starts, in frames (the first is negative: it is zero-padded by the border).
    // split_piece with avoid_short_end: the last window is pulled back to end at the last frame.
    static std::vector<int> chunkStarts(int frames);

    BeatThis(const BeatThis &) = delete;
    BeatThis &operator=(const BeatThis &) = delete;

private:
    BeatThis();
    ~BeatThis();
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace drift
