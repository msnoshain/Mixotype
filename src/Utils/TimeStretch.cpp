#include "TimeStretch.h"
#include <vector>

// Window / hop parameters, tuned for a control-thread conversion: 2048
// samples at 44.1 kHz is ~46 ms, the 75% overlap keeps the seams inaudible
// and the similarity search stays bounded (window/16 both sides, compared
// over the window's tail).
namespace
{
    constexpr int windowSize = 2048;
    constexpr int inputHop = windowSize / 4;
    constexpr int searchRange = windowSize / 16;
    constexpr int tailOverlap = windowSize / 8; // similarity compare length
    constexpr double minFactor = 0.25;
    constexpr double maxFactor = 4.0;
}

std::shared_ptr<juce::AudioBuffer<float>> TimeStretch::stretch(
    const juce::AudioBuffer<float>& source, double factor)
{
    if (factor < minFactor || factor > maxFactor || source.getNumSamples() <= 0)
        return nullptr;

    const int numChannels = source.getNumChannels();
    const int srcLen = source.getNumSamples();
    const int outLen = juce::jmax(1, juce::roundToInt(srcLen * factor));
    const int outputHop = juce::jmax(1, juce::roundToInt(inputHop * factor));

    auto out = std::make_shared<juce::AudioBuffer<float>>(numChannels, outLen);

    // Hann window: fade each frame in/out so the overlap-add sums to a flat
    // gain (the per-sample normalization below absorbs the edge effects).
    std::vector<float> win((size_t) windowSize);
    for (int i = 0; i < windowSize; ++i)
        win[(size_t) i] = 0.5f * (1.0f - std::cos(
            juce::MathConstants<float>::twoPi * i / (windowSize - 1)));

    // Per-channel scratch: the overlap-add accumulator and its normalization
    // (sum of window weights per output sample).
    std::vector<float> norm((size_t) outLen, 0.0f);

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const float* in = source.getReadPointer(ch);
        float* dst = out->getWritePointer(ch);
        std::fill(dst, dst + outLen, 0.0f);
        std::fill(norm.begin(), norm.end(), 0.0f);

        int srcPos = 0;  // next window's nominal source position
        int dstPos = 0;  // next window's output position
        while (dstPos < outLen)
        {
            // Similarity search (channel 0 only; the others reuse the same
            // placement — they share the source's timing): the candidate
            // whose tail best correlates with the source at the nominal
            // position wins, so consecutive windows splice phase-coherently.
            int best = srcPos;
            if (ch == 0 && dstPos > 0)
            {
                float bestCorr = -1.0e30f;
                for (int d = -searchRange; d <= searchRange; ++d)
                {
                    const int cand = srcPos + d;
                    if (cand < 0 || cand + tailOverlap > srcLen)
                        continue;
                    float dot = 0.0f, n1 = 0.0f, n2 = 0.0f;
                    for (int i = 0; i < tailOverlap; ++i)
                    {
                        const float a = in[(size_t) (cand + i)];
                        const float b = in[(size_t) (srcPos + i)];
                        dot += a * b;
                        n1 += a * a;
                        n2 += b * b;
                    }
                    const float corr = dot / std::sqrt(n1 * n2 + 1.0e-12f);
                    if (corr > bestCorr)
                    {
                        bestCorr = corr;
                        best = cand;
                    }
                }
            }

            // Overlap-add the window at the best placement.
            const int n = juce::jmin(windowSize, srcLen - best, outLen - dstPos);
            for (int i = 0; i < n; ++i)
            {
                dst[(size_t) (dstPos + i)] += in[(size_t) (best + i)] * win[(size_t) i];
                norm[(size_t) (dstPos + i)] += win[(size_t) i];
            }

            srcPos += inputHop;
            dstPos += outputHop;
        }

        // Normalize by the accumulated window weight (the output gain is
        // unity where the windows overlap fully).
        for (int i = 0; i < outLen; ++i)
            if (norm[(size_t) i] > 1.0e-6f)
                dst[i] /= norm[(size_t) i];
    }

    return out;
}
