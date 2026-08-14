#include "PitchShift.h"
#include "TimeStretch.h"

namespace
{
    constexpr double minSemitones = -12.0;
    constexpr double maxSemitones = 12.0;

    // Resamples `source` to `outLength` samples (4-point Lagrange, the same
    // interpolator the file SRC uses). Control-thread conversion.
    std::shared_ptr<juce::AudioBuffer<float>> resampleToLength(
        const juce::AudioBuffer<float>& source, int outLength)
    {
        if (outLength <= 0 || source.getNumSamples() <= 0)
            return nullptr;
        if (outLength == source.getNumSamples())
            return std::make_shared<juce::AudioBuffer<float>>(source);

        // speedRatio = input samples consumed per output sample (the inverse
        // of outLength/srcLength), see AudioFileUtils::resampleBuffer.
        const double speedRatio = (double) source.getNumSamples() / (double) outLength;
        auto out = std::make_shared<juce::AudioBuffer<float>>(source.getNumChannels(), outLength);
        for (int ch = 0; ch < source.getNumChannels(); ++ch)
        {
            juce::LagrangeInterpolator interp;
            const auto* in = source.getReadPointer(ch);
            auto* dst = out->getWritePointer(ch);
            int srcPos = 0, dstPos = 0;
            while (dstPos < outLength)
            {
                const int outChunk = juce::jmin(1024, outLength - dstPos);
                const int available = source.getNumSamples() - srcPos;
                if (available <= 0)
                    break; // input exhausted: the tail stays silence
                srcPos += interp.process(speedRatio, in + srcPos, dst + dstPos,
                                         outChunk, available, 0);
                dstPos += outChunk;
            }
        }
        return out;
    }
}

std::shared_ptr<juce::AudioBuffer<float>> PitchShift::shift(
    const juce::AudioBuffer<float>& source, double semitones)
{
    if (semitones < minSemitones || semitones > maxSemitones
        || source.getNumSamples() <= 0)
        return nullptr;
    if (std::abs(semitones) < 1.0e-3)
        return nullptr; // no-op: the caller keeps the original buffer

    // Stretch by 2^(semitones/12) (an octave up = half the duration), then
    // resample back to the original length — the duration change cancels
    // and only the pitch remains shifted.
    const double stretchFactor = std::pow(2.0, semitones / 12.0);
    auto stretched = TimeStretch::stretch(source, stretchFactor);
    if (stretched == nullptr)
        return nullptr;
    return resampleToLength(*stretched, source.getNumSamples());
}
