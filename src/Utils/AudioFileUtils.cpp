#include "AudioFileUtils.h"
#include "AppLogger.h"

namespace AudioFileUtils
{
    namespace
    {
        juce::AudioFormatManager& getFormatManager()
        {
            // Function-local statics initialise thread-safely (C++11 magic
            // statics), so the four parallel import workers cannot race the
            // first call and double-register the formats. A raw `static bool
            // initialised` guard let every worker that saw `false` run
            // registerBasicFormats() concurrently — parallel push_back into
            // the manager's format list corrupted it in Debug builds (clip
            // loads failed or the debug heap aborted at a random allocation).
            static juce::AudioFormatManager manager;
            static const bool formatsRegistered = []()
            {
                manager.registerBasicFormats();
                return true;
            }();
            (void) formatsRegistered;
            return manager;
        }

        // Resamples a fully-loaded buffer from its (unknown) source rate to
        // targetSampleRate. The source rate must be derivable from the reader.
        std::shared_ptr<juce::AudioBuffer<float>> resampleBuffer(
            const juce::AudioBuffer<float>& source, double sourceRate, double targetRate)
        {
            if (sourceRate <= 0.0 || targetRate <= 0.0
                || juce::approximatelyEqual(sourceRate, targetRate))
                return nullptr;

            // JUCE's speedRatio = input samples consumed per output sample
            // (pos advances by speedRatio for every output), i.e. the inverse
            // of the naive target/source ratio. Passing it reversed downsampled
            // 2x audio at half speed (e.g. 96k -> 48k played low).
            const double speedRatio = sourceRate / targetRate;
            const int outLength = juce::roundToInt(source.getNumSamples() / speedRatio);
            if (outLength <= 0)
                return nullptr;

            auto out = std::make_shared<juce::AudioBuffer<float>>(source.getNumChannels(), outLength);
            for (int ch = 0; ch < source.getNumChannels(); ++ch)
            {
                // 4-point Lagrange: a good trade-off between quality and speed
                // for a control-thread conversion. The windowed-sinc
                // interpolator would sound better but takes tens of seconds in
                // a Debug build, freezing the UI on import.
                //
                // JUCE 9's process(speedRatio, in, out, N) produces exactly N
                // output samples and returns how many input samples were
                // consumed; the 5-arg overload takes the available input count
                // and feeds zeroes once it runs out (never reads past it).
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

        // FNV-1a 64-bit hash: cheap cache-key fingerprint for the SRC cache
        // (path + size + mtime). JUCE 9 dropped juce::MD5, and hash collisions
        // here only mean an extra conversion, never wrong audio.
        juce::String fnvHash(const juce::String& text)
        {
            uint64_t h = 14695981039346656037ULL;
            for (const char* p = text.toRawUTF8(); *p != 0; ++p)
            {
                h ^= static_cast<uint8_t>(*p);
                h *= 1099511628211ULL;
            }
            return juce::String::toHexString(h);
        }

        // Reads the whole file into a buffer from an already-opened reader,
        // resampling to targetSampleRate when needed (<= 0 keeps the source
        // rate). Shared by loadAudioFile and loadAudioFileWithCache so the
        // cache path can read the same-rate source without opening it twice.
        std::shared_ptr<juce::AudioBuffer<float>> readFromReader(
            juce::AudioFormatReader& reader, double targetSampleRate,
            const juce::String& sourceName)
        {
            const int numChannels = juce::jmax(1, (int) reader.numChannels);
            const int numSamples = (int) reader.lengthInSamples;
            if (numSamples <= 0)
                return nullptr;

            auto buffer = std::make_shared<juce::AudioBuffer<float>>(numChannels, numSamples);
            if (!reader.read(buffer.get(), 0, numSamples, 0, true, true))
                return nullptr;

            if (targetSampleRate > 0.0
                && !juce::approximatelyEqual(targetSampleRate, reader.sampleRate))
            {
                if (auto resampled = resampleBuffer(*buffer, reader.sampleRate, targetSampleRate))
                    return resampled;
                // SRC failure: fall back to the raw buffer (plays at the wrong
                // speed rather than failing the whole import).
                MIXO_LOG("audio: SRC failed for " << sourceName
                         << " (" << reader.sampleRate << " -> " << targetSampleRate << " Hz)");
            }

            return buffer;
        }
    }

    juce::String cacheKeyFor(const juce::File& file)
    {
        // Cache key: hash over the path + size + mtime, so editing the source
        // file produces a different key and the stale entry is simply orphaned.
        const juce::String sourceInfo = file.getFullPathName()
                                        + juce::String(file.getSize())
                                        + juce::String(file.getLastModificationTime().toMilliseconds());
        return fnvHash(sourceInfo);
    }

    juce::int64 getLengthInSamplesOf(const juce::File& file, double targetSampleRate)
    {
        std::unique_ptr<juce::AudioFormatReader> reader(getFormatManager().createReaderFor(file));
        if (reader == nullptr || reader->sampleRate <= 0.0)
            return 0;
        const double rateRatio = targetSampleRate > 0.0 ? targetSampleRate / reader->sampleRate : 1.0;
        return (juce::int64) std::round((double) reader->lengthInSamples * rateRatio);
    }

    int getChannelCountOf(const juce::File& file)
    {
        std::unique_ptr<juce::AudioFormatReader> reader(getFormatManager().createReaderFor(file));
        return reader != nullptr ? (int) reader->numChannels : 0;
    }

    std::shared_ptr<juce::AudioBuffer<float>> loadAudioFile(const juce::File& file,
                                                            double targetSampleRate)
    {
        std::unique_ptr<juce::AudioFormatReader> reader(getFormatManager().createReaderFor(file));
        if (reader == nullptr)
            return nullptr;
        return readFromReader(*reader, targetSampleRate, file.getFullPathName());
    }

    std::shared_ptr<juce::AudioBuffer<float>> loadAudioFileWithCache(
        const juce::File& file, double targetSampleRate, const juce::File& cacheDir)
    {
        jassert(targetSampleRate > 0.0);

        // Open the source once: the same-rate path reads through this reader
        // instead of re-opening the file via loadAudioFile (previously two
        // createReaderFor calls per clip on project open).
        std::unique_ptr<juce::AudioFormatReader> reader(getFormatManager().createReaderFor(file));
        if (reader == nullptr)
            return nullptr;
        const double sourceRate = reader->sampleRate;
        if (sourceRate <= 0.0)
            return nullptr;
        if (juce::approximatelyEqual(sourceRate, targetSampleRate))
            return readFromReader(*reader, 0.0, file.getFullPathName()); // no conversion, no cache needed

        const juce::String cacheName = cacheKeyFor(file)
                                       + "@" + juce::String((int) juce::roundToInt(targetSampleRate)) + ".wav";
        const juce::File cacheFile = cacheDir.getChildFile(cacheName);

        if (cacheFile.existsAsFile())
        {
            if (auto cached = loadAudioFile(cacheFile, 0.0))
                return cached; // cache hit
            MIXO_LOG("audio: SRC cache corrupt, converting " << file.getFileName() << " again");
        }

        auto converted = readFromReader(*reader, targetSampleRate, file.getFullPathName());
        if (converted == nullptr)
            return nullptr;

        // Write the cache in place; a crash can leave a partial file, but the
        // cache-hit path re-checks by loading (which fails) and reconverts.
        // A stale file must be removed first: JUCE 9's createOutputStream
        // opens in append mode, which would concatenate the regenerated WAV
        // onto the corrupt one (see Agents.md §6.5).
        if (cacheDir.createDirectory().wasOk())
        {
            // Serialise cache writes across the parallel import workers: two
            // clips referencing the same source file would otherwise
            // interleave their writes and corrupt the cache entry.
            static juce::CriticalSection cacheWriteLock;
            const juce::ScopedLock writeLock(cacheWriteLock);
            cacheFile.deleteFile();
            std::unique_ptr<juce::OutputStream> stream(cacheFile.createOutputStream());
            if (stream != nullptr)
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(
                    stream.release(), targetSampleRate,
                    converted->getNumChannels(), 32, {}, 0));
                if (writer == nullptr
                    || !writer->writeFromAudioSampleBuffer(*converted, 0, converted->getNumSamples()))
                {
                    cacheFile.deleteFile();
                }
            }
        }

        return converted;
    }

    std::shared_ptr<ClipPeaks> loadClipPeaks(const juce::File& sourceFile, double targetSampleRate,
                                             const juce::File& peakDir,
                                             const juce::AudioBuffer<float>& samples)
    {
        jassert(targetSampleRate > 0.0);
        if (samples.getNumSamples() <= 0 || samples.getNumChannels() <= 0)
            return nullptr;

        // Same key as the SRC cache: the peak pyramid is derived from the
        // playback-rate buffer, so a rate change produces a different entry.
        const juce::File peakFile = peakDir.getChildFile(
            cacheKeyFor(sourceFile) + "@"
            + juce::String((int) juce::roundToInt(targetSampleRate)) + ".pk");

        if (peakFile.existsAsFile())
        {
            if (auto cached = ClipPeaks::readFile(peakFile))
                return cached; // cache hit
            MIXO_LOG("audio: peak cache corrupt, recomputing " << sourceFile.getFileName());
        }

        auto peaks = ClipPeaks::fromBuffer(samples);
        if (peakDir.createDirectory().wasOk())
        {
            // Serialise peak-cache writes across the parallel import workers
            // (two clips referencing the same source file must not
            // interleave); a partial write must not shadow later loads.
            static juce::CriticalSection peakWriteLock;
            const juce::ScopedLock writeLock(peakWriteLock);
            if (!peaks->writeFile(peakFile))
                peakFile.deleteFile();
        }
        return peaks;
    }
}
