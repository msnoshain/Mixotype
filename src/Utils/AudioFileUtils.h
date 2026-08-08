#pragma once
#include <JuceHeader.h>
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

    // Reads the source's sample rate without loading the samples; 0 on failure.
    double getSampleRateOf(const juce::File& file);

    // Estimated sample count of a file converted to targetSampleRate (reads
    // only the header, no sample data); 0 on failure. Used for skeleton clips
    // shown while the real import runs in the background.
    juce::int64 getLengthInSamplesOf(const juce::File& file, double targetSampleRate);

    // Loads audio resampled to targetSampleRate using an on-disk SRC cache:
    // after the first conversion the result is written to
    // <cacheDir>/<hash>@<rate>.wav (float32) and later loads read it directly,
    // avoiding the conversion cost on every project open. The hash covers the
    // source path/size/mtime, so a changed source file invalidates the entry
    // automatically; a missing/corrupt cache falls back to converting the
    // source again. targetSampleRate must be > 0. Returns nullptr on failure.
    std::shared_ptr<juce::AudioBuffer<float>> loadAudioFileWithCache(
        const juce::File& file, double targetSampleRate, const juce::File& cacheDir);
}
