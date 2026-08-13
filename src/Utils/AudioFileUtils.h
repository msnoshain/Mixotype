#pragma once
#include <JuceHeader.h>
#include "ClipPeaks.h"
#include <memory>

// Audio file helpers shared by the ProjectManager, the Control API and the UI.
namespace AudioFileUtils
{
    // Loads an audio file fully into memory. When targetSampleRate is > 0 and
    // differs from the source rate, the samples are resampled to it (4-point
    // Lagrange with oversampling) so clip time coordinates stay in project
    // time. Returns nullptr on failure.
    std::shared_ptr<juce::AudioBuffer<float>> loadAudioFile(
        const juce::File& file, double targetSampleRate = 0.0);

    // Estimated sample count of a file converted to targetSampleRate (reads
    // only the header, no sample data); 0 on failure. Used for skeleton clips
    // shown while the real import runs in the background.
    juce::int64 getLengthInSamplesOf(const juce::File& file, double targetSampleRate);

    // Channel count of a file (reads only the header, no sample data); 0 on
    // failure. Used to pick a drag-dropped track's working mode from the
    // audio it receives (mono file -> mono track, anything else -> stereo).
    int getChannelCountOf(const juce::File& file);

    // Loads audio resampled to targetSampleRate using an on-disk SRC cache:
    // after the first conversion the result is written to
    // <cacheDir>/<hash>@<rate>.wav (float32) and later loads read it directly,
    // avoiding the conversion cost on every project open. The hash covers the
    // source path/size/mtime, so a changed source file invalidates the entry
    // automatically; a missing/corrupt cache falls back to converting the
    // source again. targetSampleRate must be > 0. Returns nullptr on failure.
    std::shared_ptr<juce::AudioBuffer<float>> loadAudioFileWithCache(
        const juce::File& file, double targetSampleRate, const juce::File& cacheDir);

    // Cache-key fingerprint for a source file (FNV-1a over path + size +
    // mtime), shared by the SRC cache (Cache/) and the waveform peak cache
    // (Peak/): editing the source produces a different key, so stale entries
    // are orphaned instead of served.
    juce::String cacheKeyFor(const juce::File& file);

    // Loads (or computes and writes) the waveform peak pyramid for a clip
    // whose buffer `samples` was just loaded from `sourceFile` at
    // targetSampleRate. Cache file: <peakDir>/<hash>@<rate>.pk, keyed exactly
    // like the SRC cache; a missing/corrupt entry is recomputed from the
    // buffer and written in place, so the first open pays the scan and every
    // later one reads the small min/max file. Returns nullptr only for an
    // empty buffer (the drawing code then falls back to scanning the
    // samples). targetSampleRate must be > 0.
    std::shared_ptr<ClipPeaks> loadClipPeaks(const juce::File& sourceFile,
                                             double targetSampleRate,
                                             const juce::File& peakDir,
                                             const juce::AudioBuffer<float>& samples);
}
