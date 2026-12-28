#pragma once

#include "core/base/Expected.h"

#include <QString>

#include <memory>

namespace drift {

// Writes interleaved float PCM to a lossless FLAC file, consumed afterwards as ordinary media by
// ClipReaderPool (and, for denoise previews, by PreviewMediaPlayer).
//
// FLAC rather than WAV because these files are clip-length audio renders that live in the app's
// cache directory: lossless either way, and roughly half the bytes. 16-bit is the encoder's input
// format — the whole playback path already lands on s16, so the extra depth would never survive to
// a speaker.
class AudioFileWriter
{
public:
    AudioFileWriter();
    ~AudioFileWriter();

    [[nodiscard]] Expected<> open(const QString &path, int sampleRate, int channels);

    // Frames must be appended in order. `interleaved` holds `frames * channels` samples.
    [[nodiscard]] Expected<> writeFrames(const float *interleaved, int frames);

    // Flushes and moves the temp file into place. Without this the file stays a ".part".
    [[nodiscard]] Expected<> finish();

    // Closes and removes the partial file. Safe to call after finish().
    void abort();

    AudioFileWriter(const AudioFileWriter &) = delete;
    AudioFileWriter &operator=(const AudioFileWriter &) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

// A fresh, unused absolute path in Location::GeneratedAudio for voiceover recordings (that folder
// also holds the voiceovers and sound effects the cloud providers make). Referenced by projects
// like any imported media, so nothing sweeps it but the leftovers of an interrupted recording.
QString newVoiceoverPath();
void sweepStaleVoiceovers();

// Deletes leftover A/B preview snippets. Committed renders are referenced by clips in saved
// projects and are never touched — only the "-preview"/"-original" pairs, which are scratch and
// are orphaned by a crash or a closed window. Called once at startup.
void sweepDenoisePreviews();

// Deletes leftover A/B preview snippets. Committed renders are referenced by clips in saved
// projects and are never touched — only the "-preview-" snippets, which are scratch and are
// orphaned by a crash or a closed window. Called once at startup.
void sweepStemPreviews();

} // namespace drift
