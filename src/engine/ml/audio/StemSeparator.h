#pragma once

#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <vector>

namespace drift {

// Splitting a mixture into stems — vocals and accompaniment at a minimum, which is what "isolate
// the voice" and "remove the vocals" both come down to — on ONNX Runtime.
//
// The network is not baked in. Stem separators of this family all have the same shape: a window of
// the mixture's complex spectrogram goes in and the predicted stem's complex spectrogram comes
// out, at the same geometry. So the model directory declares its own geometry in config.json and
// this class reads it:
//
//   {
//     "stems":      ["vocals", "accompaniment"],   // output order; [0] is the predicted stem
//     "sampleRate": 44100,
//     "fftSize":    7680,
//     "hop":        1024,
//     "modelBins":  3072,       // leading bins the graph sees; the rest are not predicted
//     "frames":     256,        // time frames per inference window
//     "channels":   2,          // channels the graph takes, packed as (re, im) per channel
//     "input":      "input",    // input tensor name, as the graph names it
//     "outputs":    ["output"], // the predicted stem's tensor, likewise by graph name
//     "compensate": 1.009,      // gain on the prediction before the remainder is derived
//     "zeroBins":   3           // leading bins zeroed on the way in
//   }
//
// That keeps the choice of network a packaging decision rather than a code change, the way the
// ONNX Runtime itself and every other model here already are.
//
// How the second stem arises: these networks predict one side of the split, so the other is the
// mixture minus the prediction. `compensate` is the model author's measured gain for that
// subtraction — the prediction is systematically quiet, and subtracting it unscaled leaves an
// audible ghost of the voice in the backing track. Deriving the remainder in the time domain this
// way, rather than masking, is also what keeps the bins above `modelBins` — above about 17.6 kHz
// for a 7680-point transform at 44.1 kHz, which the graph never sees — intact in it. They are
// simply absent from the predicted stem, which is what every reference implementation does and is
// audible only as an isolated voice having no air above 17 kHz.
//
// All work is synchronous on the calling thread; callers run it off the GUI thread. The FFT
// scratch is held per instance, so the singleton serialises: one separation at a time.
class StemSeparator
{
public:
    static StemSeparator &instance();

    // Cheap file-existence check that constructs no ONNX session. UI gating must use this.
    static bool modelPresent();

    // Resolves the model directory and loads the session on first use. False when the model is
    // missing or malformed (see lastError()). Blocks; never call it from the GUI thread.
    bool available();
    QString lastError() const;

    // Valid once available() has returned true. Before that they report the defaults, which is
    // enough for a caller to resample ahead of asking.
    int sampleRate() const;
    // Declared stem names, in output order. A caller showing these to a user should translate
    // them; they are identifiers, not copy.
    QStringList stems() const;

    // Separates interleaved-by-channel audio: `channels` buffers of equal length, at
    // sampleRate(). Returns one entry per stem, each with the same channel count and length as
    // the input, or an empty vector when the model is unavailable or the caller cancelled.
    //
    // progress(fraction in [0,1]) returns false to request cancel.
    std::vector<std::vector<std::vector<float>>>
    separate(const std::vector<std::vector<float>> &channels,
             const std::function<bool(double)> &progress);

    StemSeparator(const StemSeparator &) = delete;
    StemSeparator &operator=(const StemSeparator &) = delete;

private:
    StemSeparator();
    ~StemSeparator();

    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace drift
