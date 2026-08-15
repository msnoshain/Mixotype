#include "Track.h"
#include "../Utils/TimeStretch.h"
#include "../Utils/PitchShift.h"
#include <algorithm>

juce::String Track::typeToString(Type type)
{
    switch (type)
    {
        case Type::MIDI:  return "midi";
        case Type::Group: return "group";
        case Type::FX:    return "fx";
        default:          return "audio";
    }
}

Track::Type Track::typeFromString(const juce::String& name)
{
    const auto n = name.toLowerCase();
    if (n == "midi")  return Type::MIDI;
    if (n == "group") return Type::Group;
    if (n == "fx")    return Type::FX;
    return Type::Audio;
}

juce::String Track::modeToString(WorkingMode mode)
{
    return mode == WorkingMode::Mono ? "mono" : "stereo";
}

Track::WorkingMode Track::modeFromString(const juce::String& name)
{
    return name.toLowerCase() == "mono" ? WorkingMode::Mono : WorkingMode::Stereo;
}

void Track::setWorkingMode(WorkingMode mode)
{
    // Group / FX / MIDI tracks are always stereo: they are buses fed by other
    // tracks' stereo output (summing or sends), so a mono mode would be a lie
    // about their signal. The UI hides the toggle for them; RPC calls are
    // rejected (track.setMode), and the setter itself enforces it defensively.
    if (type != Type::Audio)
        mode = WorkingMode::Stereo;
    workingMode.store(mode, std::memory_order_relaxed);
}

Track::Track(int trackId, Type t)
    : id(trackId), type(t), name("Track " + juce::String(trackId))
{
    colors = TrackColor::deriveFromBase(juce::Colour(0xFF4FC3F7));
}

Track::~Track()
{
    delete controlClips;
    for (auto* list : retiredClipLists)
        delete list;
    if (audioClips.load() != nullptr && audioClips.load() != controlClips)
        delete audioClips.load();
}

void Track::setVolume(float newVolume)
{
    // Up to 2.0 (+6 dB) so the fader can boost, not just attenuate (F14);
    // must match the mixer fader range and Engine::setMasterVolume, otherwise
    // the 30 Hz UI sync snaps the fader back from the boost zone.
    volume.store(juce::jlimit(0.0f, 2.0f, newVolume));
}

void Track::setPan(float newPan)
{
    pan.store(juce::jlimit(-1.0f, 1.0f, newPan));
}

void Track::setMute(bool shouldMute) { muted.store(shouldMute); }
void Track::setSolo(bool shouldSolo)
{
    // FX tracks are never soloed (see canBeSoloed): their input comes from
    // other tracks' sends, so soloing one would mute its sources and silence
    // it. The engine's per-block propagation makes an FX track follow its
    // soloed sources instead. UI disables the button, RPC calls are ignored,
    // and the audio-thread solo computation skips this flag defensively.
    if (!canBeSoloed())
        return;
    soloed.store(shouldSolo);
}

void Track::setOutputTarget(int trackId)
{
    outputTargetId.store(trackId);
}

void Track::setName(const juce::String& newName)
{
    const juce::ScopedLock lock(controlLock);
    name = newName;
}

juce::String Track::getName() const
{
    const juce::ScopedLock lock(controlLock);
    return name;
}

void Track::setColor(juce::Colour baseColor)
{
    const juce::ScopedLock lock(controlLock);
    colors = TrackColor::deriveFromBase(baseColor);
}

TrackColorSet Track::getColors() const
{
    const juce::ScopedLock lock(controlLock);
    return colors;
}

//==============================================================================
// Automation UI state

void Track::addEnabledAutomationParam(const juce::String& paramId)
{
    const juce::ScopedLock lock(controlLock);

    if (paramId.isEmpty())
        return;
    if (std::find(enabledAutomationParams.begin(), enabledAutomationParams.end(), paramId)
        != enabledAutomationParams.end())
        return; // already enabled

    enabledAutomationParams.push_back(paramId);
    if (selectedAutomationParam.isEmpty())
        selectedAutomationParam = paramId; // first enabled param becomes selected
}

void Track::removeEnabledAutomationParam(const juce::String& paramId)
{
    const juce::ScopedLock lock(controlLock);

    auto it = std::find(enabledAutomationParams.begin(), enabledAutomationParams.end(), paramId);
    if (it == enabledAutomationParams.end())
        return;

    enabledAutomationParams.erase(it);
    // If the deleted param was the one shown in the arrangement view, the
    // display drops back to <None> (the curve is gone - switching to another
    // param would surprise the user). The track header combo and the
    // arrangement view both read this state at 30 Hz, so no direct
    // notification is needed.
    if (selectedAutomationParam == paramId)
        selectedAutomationParam = juce::String();
}

std::vector<juce::String> Track::getEnabledAutomationParams() const
{
    const juce::ScopedLock lock(controlLock);
    return enabledAutomationParams;
}

void Track::setSelectedAutomationParam(const juce::String& paramId)
{
    const juce::ScopedLock lock(controlLock);

    // Allow only <None> (empty) or an enabled parameter.
    if (!paramId.isEmpty()
        && std::find(enabledAutomationParams.begin(), enabledAutomationParams.end(), paramId)
           == enabledAutomationParams.end())
        return;

    selectedAutomationParam = paramId;
}

void Track::pruneAutomationParams(const juce::String& prefix, int removedIndex)
{
    const juce::ScopedLock lock(controlLock);

    const auto prefixWithColon = prefix + ":";
    const auto isIndexed = [&prefixWithColon](const juce::String& id, int& indexOut)
    {
        if (!id.startsWith(prefixWithColon))
            return false;
        const int dot = id.indexOfChar(prefixWithColon.length(), ':');
        if (dot < 0)
            return false;
        indexOut = id.substring(prefixWithColon.length(), dot).getIntValue();
        return true;
    };

    std::vector<juce::String> pruned;
    pruned.reserve(enabledAutomationParams.size());
    for (const auto& id : enabledAutomationParams)
    {
        int index = -1;
        if (!isIndexed(id, index))
        {
            pruned.push_back(id);
            continue;
        }
        if (index == removedIndex)
            continue; // the removed chain slot's params die with it
        pruned.push_back(prefixWithColon + juce::String(index > removedIndex ? index - 1 : index)
                         + id.substring(id.indexOfChar(prefixWithColon.length(), ':')));
    }
    enabledAutomationParams = std::move(pruned);

    // Fix the selection: point at the first remaining param (or <None>).
    selectedAutomationParam = enabledAutomationParams.empty()
                              ? juce::String()
                              : enabledAutomationParams.front();
}

void Track::swapAutomationParamIndexes(const juce::String& prefix, int a, int b)
{
    const juce::ScopedLock lock(controlLock);

    const auto prefixWithColon = prefix + ":";
    const juce::String pA = prefixWithColon + juce::String(a) + ":";
    const juce::String pB = prefixWithColon + juce::String(b) + ":";
    for (auto& id : enabledAutomationParams)
    {
        if (id.startsWith(pA))
            id = pB + id.substring(pA.length());
        else if (id.startsWith(pB))
            id = pA + id.substring(pB.length());
    }

    if (selectedAutomationParam.startsWith(pA))
        selectedAutomationParam = pB + selectedAutomationParam.substring(pA.length());
    else if (selectedAutomationParam.startsWith(pB))
        selectedAutomationParam = pA + selectedAutomationParam.substring(pB.length());
}

juce::String Track::getSelectedAutomationParam() const
{
    const juce::ScopedLock lock(controlLock);
    return selectedAutomationParam;
}

//==============================================================================
// Clips

bool Track::addClip(const Clip& clip, juce::int64 currentBlockCount)
{
    if (type == Type::Group || type == Type::FX)
        return false; // Group/FX tracks are fed by other tracks' routing/sends, never clips

    const juce::ScopedLock lock(controlLock);

    auto* newList = new ClipList(*controlClips);
    newList->clips.push_back(clip);
    swapClipList(newList, currentBlockCount);
    return true;
}

bool Track::removeClip(int index, juce::int64 currentBlockCount)
{
    const juce::ScopedLock lock(controlLock);

    if (!isValidIndex(index, controlClips->clips.size()))
        return false;

    auto* newList = new ClipList(*controlClips);
    newList->clips.erase(newList->clips.begin() + index);
    swapClipList(newList, currentBlockCount);
    return true;
}

bool Track::applyToClip(int index, const std::function<bool(Clip&)>& mutate,
                        juce::int64 currentBlockCount)
{
    const juce::ScopedLock lock(controlLock);

    if (!isValidIndex(index, controlClips->clips.size()))
        return false;

    auto* newList = new ClipList(*controlClips);
    if (!mutate(newList->clips[index]))
    {
        delete newList;
        return false;
    }
    swapClipList(newList, currentBlockCount);
    return true;
}

bool Track::updateClip(int index, juce::int64 newStart, juce::int64 newLength,
                       juce::int64 currentBlockCount)
{
    return applyToClip(index, [newStart, newLength](Clip& clip) -> bool
    {
        // A left-trim keeps the clip's END anchored while the start moves
        // right; the audio stays glued to the timeline, so the content
        // window advances with the left edge (sourceOffset += delta). The
        // reverse gesture (start back left, end still anchored) rolls the
        // window back the same way — the previously hidden content is
        // revealed again, clamped at the source's own start. Any other
        // resize (a move or a right-trim) leaves the window start in
        // place — the clip's content does not follow its position.
        if (newStart > clip.startTime
            && newStart + newLength == clip.startTime + clip.length)
            clip.sourceOffset += newStart - clip.startTime;
        else if (newStart < clip.startTime
                 && newStart + newLength == clip.startTime + clip.length)
            clip.sourceOffset = juce::jmax<juce::int64>(
                0, clip.sourceOffset - (clip.startTime - newStart));
        // Clips may sit anywhere on the timeline; extending past the source
        // file is fine (renderClips plays the source once, then silence).
        clip.startTime = juce::jmax<juce::int64>(0, newStart);
        clip.length = juce::jmax<juce::int64>(1, newLength);
        return true;
    }, currentBlockCount);
}

bool Track::setClipLevel(int index, float level, juce::int64 currentBlockCount)
{
    return applyToClip(index, [level](Clip& clip) -> bool
    {
        clip.level = juce::jlimit(0.0f, 2.0f, level);
        return true;
    }, currentBlockCount);
}

bool Track::setClipFades(int index, int fadeInSamples, int fadeOutSamples,
                         juce::int64 currentBlockCount)
{
    return applyToClip(index, [fadeInSamples, fadeOutSamples](Clip& clip) -> bool
    {
        const int halfLen = static_cast<int>(clip.length / 2);
        clip.fadeInSamples = juce::jlimit(0, halfLen, fadeInSamples);
        clip.fadeOutSamples = juce::jlimit(0, halfLen, fadeOutSamples);
        return true;
    }, currentBlockCount);
}

bool Track::setClipMuted(int index, bool muted, juce::int64 currentBlockCount)
{
    return applyToClip(index, [muted](Clip& clip) -> bool
    {
        clip.muted = muted;
        return true;
    }, currentBlockCount);
}

bool Track::setClipReversed(int index, bool reversed, juce::int64 currentBlockCount)
{
    return applyToClip(index, [reversed](Clip& clip) -> bool
    {
        clip.reversed = reversed;
        return true;
    }, currentBlockCount);
}

bool Track::setClipFadeCurve(int index, int curve, juce::int64 currentBlockCount)
{
    return applyToClip(index, [curve](Clip& clip) -> bool
    {
        clip.fadeCurve = juce::jlimit(0, 3, curve);
        return true;
    }, currentBlockCount);
}

bool Track::normalizeClip(int index, float targetDb, juce::int64 currentBlockCount)
{
    return applyToClip(index, [targetDb](Clip& clip) -> bool
    {
        if (clip.samples == nullptr)
            return false; // skeleton: no audio to normalize yet

        // Peak scan across every channel of the clip's own buffer.
        float peak = 0.0f;
        for (int ch = 0; ch < clip.samples->getNumChannels(); ++ch)
            peak = juce::jmax(peak, clip.samples->getMagnitude(ch, 0,
                                                               clip.samples->getNumSamples()));
        if (peak <= 0.0f)
            return false; // digital silence: nothing to scale

        const float gain = juce::Decibels::decibelsToGain(targetDb) / peak;
        if (std::abs(gain - 1.0f) < 1e-4f)
            return true; // already at the target

        // Copy + scale: the source buffer may be shared with other clips
        // (duplicate / split / paste), so it must never be modified in
        // place. The peak cache reflects the OLD amplitude: recompute it
        // from the scaled buffer so the waveform shows the new level.
        auto scaled = std::make_shared<juce::AudioBuffer<float>>(
            clip.samples->getNumChannels(), clip.samples->getNumSamples());
        for (int ch = 0; ch < clip.samples->getNumChannels(); ++ch)
            scaled->copyFrom(ch, 0, *clip.samples, ch, 0, clip.samples->getNumSamples());
        scaled->applyGain(gain);
        clip.samples = scaled;
        clip.peaks = ClipPeaks::fromBuffer(*scaled);
        return true;
    }, currentBlockCount);
}

bool Track::createCrossfade(int indexA, int indexB, juce::int64 currentBlockCount)
{
    const juce::ScopedLock lock(controlLock);

    if (!isValidIndex(indexA, controlClips->clips.size())
        || !isValidIndex(indexB, controlClips->clips.size()) || indexA == indexB)
        return false;

    auto* newList = new ClipList(*controlClips);
    auto& a = newList->clips[indexA];
    auto& b = newList->clips[indexB];
    const auto overlapStart = juce::jmax(a.startTime, b.startTime);
    const auto overlapEnd = juce::jmin(a.startTime + a.length, b.startTime + b.length);
    const auto overlap = overlapEnd - overlapStart;
    if (overlap <= 0)
    {
        delete newList;
        return false; // the clips must overlap
    }

    // The earlier clip fades out across the whole overlap, the later fades
    // in (each clamped to half its length, matching setClipFades).
    auto& first = a.startTime <= b.startTime ? a : b;
    auto& second = a.startTime <= b.startTime ? b : a;
    first.fadeOutSamples = juce::jmin((int) overlap, static_cast<int>(first.length / 2));
    second.fadeInSamples = juce::jmin((int) overlap, static_cast<int>(second.length / 2));
    swapClipList(newList, currentBlockCount);
    return true;
}

bool Track::setClipEnvelopePoint(int index, juce::int64 time, float gain,
                                 juce::int64 currentBlockCount)
{
    return applyToClip(index, [time, gain](Clip& clip) -> bool
    {
        if (time < 0 || time > clip.length)
            return false;
        // Setting a point is an explicit gain-shaping intent: it enables
        // gain adjustment even if the user had switched it off (the curve
        // becomes visible and audible again).
        clip.gainEnvelopeEnabled = true;
        // Upsert by time: replace an existing point at the same position,
        // otherwise insert keeping the sort order.
        auto& env = clip.gainEnvelope;
        for (auto& pt : env)
        {
            if (pt.time == time)
            {
                pt.gain = juce::jlimit(0.0f, 2.0f, gain);
                return true;
            }
        }
        auto it = std::lower_bound(env.begin(), env.end(), time,
                                   [](const Clip::EnvelopePoint& p, juce::int64 t)
                                   { return p.time < t; });
        env.insert(it, Clip::EnvelopePoint{ time, juce::jlimit(0.0f, 2.0f, gain) });
        return true;
    }, currentBlockCount);
}

bool Track::removeClipEnvelopePoint(int index, juce::int64 time, juce::int64 currentBlockCount)
{
    return applyToClip(index, [time](Clip& clip) -> bool
    {
        auto& env = clip.gainEnvelope;
        const auto it = std::find_if(env.begin(), env.end(),
                                     [time](const Clip::EnvelopePoint& p)
                                     { return p.time == time; });
        if (it == env.end())
            return false;
        env.erase(it);
        // The last point gone = no curve left: switch gain adjustment off
        // (the menu toggle unchecks, nothing stays enabled-but-invisible).
        if (env.empty())
            clip.gainEnvelopeEnabled = false;
        return true;
    }, currentBlockCount);
}

bool Track::clearClipEnvelope(int index, juce::int64 currentBlockCount)
{
    return applyToClip(index, [](Clip& clip) -> bool
    {
        clip.gainEnvelope.clear();
        clip.gainEnvelopeEnabled = false; // clear = wipe the curve entirely
        return true;
    }, currentBlockCount);
}

bool Track::setClipEnvelopeEnabled(int index, bool enabled, juce::int64 currentBlockCount)
{
    return applyToClip(index, [enabled](Clip& clip) -> bool
    {
        clip.gainEnvelopeEnabled = enabled;
        // Enabling a clip without points seeds a flat unity curve so the
        // gain adjustment has something to grab immediately and the volume
        // stays unchanged until the user moves it (the envelope multiplies
        // clip.level, so 1.0 is the no-change line).
        if (enabled && clip.gainEnvelope.empty())
        {
            clip.gainEnvelope.push_back({ 0, 1.0f });
            if (clip.length > 0)
                clip.gainEnvelope.push_back({ clip.length, 1.0f });
        }
        return true;
    }, currentBlockCount);
}

bool Track::stretchClip(int index, double factor, juce::int64 currentBlockCount)
{
    return applyToClip(index, [factor](Clip& clip) -> bool
    {
        if (clip.samples == nullptr)
            return false; // skeleton: no audio to stretch yet

        auto stretched = TimeStretch::stretch(*clip.samples, factor);
        if (stretched == nullptr)
            return false;
        clip.samples = stretched;
        clip.peaks = ClipPeaks::fromBuffer(*stretched);
        // The clip's timeline length follows the stretched content (a
        // baked result: nothing in the source file corresponds to the old
        // length any more).
        clip.length = stretched->getNumSamples();
        return true;
    }, currentBlockCount);
}

bool Track::pitchShiftClip(int index, double semitones, juce::int64 currentBlockCount)
{
    return applyToClip(index, [semitones](Clip& clip) -> bool
    {
        if (clip.samples == nullptr)
            return false; // skeleton: no audio to shift yet

        auto shifted = PitchShift::shift(*clip.samples, semitones);
        if (shifted == nullptr)
            return false;
        clip.samples = shifted;
        clip.peaks = ClipPeaks::fromBuffer(*shifted);
        return true; // length unchanged (the shift preserves duration)
    }, currentBlockCount);
}

int Track::splitClip(int index, juce::int64 splitTime, juce::int64 currentBlockCount)
{
    const juce::ScopedLock lock(controlLock);

    if (!isValidIndex(index, controlClips->clips.size()))
        return -1;

    const Clip& src = controlClips->clips[index];
    if (splitTime <= src.startTime || splitTime >= src.startTime + src.length)
        return -1;

    // One snapshot swap: both halves derive from the source clip (they share
    // its samples/peaks shared_ptr - the audio data is never copied) and keep
    // every property; only the fades are clamped to each half so they stay
    // within its bounds (fade > half the clip reads past the other fade).
    const juce::int64 firstLen = splitTime - src.startTime;
    Clip first = src;
    Clip second = src;
    first.length = firstLen;
    first.fadeInSamples = juce::jmin(first.fadeInSamples, static_cast<int>(firstLen / 2));
    first.fadeOutSamples = juce::jmin(first.fadeOutSamples, static_cast<int>(firstLen / 2));
    // The second half's content window starts at the cut (sourceOffset
    // advances by firstLen): without it the half would replay the source's
    // beginning from its own startTime.
    second.sourceOffset = src.sourceOffset + firstLen;
    second.startTime = splitTime;
    second.length = src.length - firstLen;
    second.fadeInSamples = juce::jmin(second.fadeInSamples, static_cast<int>(second.length / 2));
    second.fadeOutSamples = juce::jmin(second.fadeOutSamples, static_cast<int>(second.length / 2));

    // Gain envelope: each half keeps the points on its side of the cut (the
    // second half's times shift by -firstLen, they are clip-relative), plus
    // a boundary point AT the cut carrying the envelope's value there — so
    // the ramp continues seamlessly across the split instead of restarting
    // or flattening on the other side. A clip without an envelope stays
    // without one (no phantom points).
    first.gainEnvelope.clear();
    second.gainEnvelope.clear();
    if (!src.gainEnvelope.empty())
    {
        for (const auto& pt : src.gainEnvelope)
        {
            if (pt.time < firstLen)
                first.gainEnvelope.push_back(pt);
            else if (pt.time > firstLen)
                second.gainEnvelope.push_back({ pt.time - firstLen, pt.gain });
            else
                second.gainEnvelope.push_back({ 0, pt.gain }); // the cut point: the second half's head
        }
        const float cutGain = clipEnvelopeGainAt(src.gainEnvelope, firstLen);
        if (first.gainEnvelope.empty() || first.gainEnvelope.back().time != firstLen)
            first.gainEnvelope.push_back({ firstLen, cutGain });
        if (second.gainEnvelope.empty() || second.gainEnvelope.front().time != 0)
            second.gainEnvelope.insert(second.gainEnvelope.begin(), { 0, cutGain });
    }

    auto* newList = new ClipList(*controlClips);
    newList->clips.erase(newList->clips.begin() + index);
    newList->clips.insert(newList->clips.begin() + index, second);
    newList->clips.insert(newList->clips.begin() + index, first);
    swapClipList(newList, currentBlockCount);
    return index + 1; // the second half's new index
}

bool Track::setClipData(int index, std::shared_ptr<juce::AudioBuffer<float>> samples,
                        std::shared_ptr<ClipPeaks> peaks, const juce::String& filePath,
                        juce::int64 length, juce::int64 currentBlockCount)
{
    return applyToClip(index, [samples, peaks, filePath, length](Clip& clip) -> bool
    {
        // Only fill a clip that still awaits its load: an undo/redo or an
        // edit may have replaced the skeleton in the meantime.
        if (!clip.loading || clip.samples != nullptr)
            return false;
        clip.loading = false;
        clip.samples = samples;
        clip.peaks = peaks;
        clip.filePath = filePath;
        // Project-file skeletons keep their authoritative length (clips may
        // be trimmed or extend past the source end); only drag-drop
        // skeletons (header estimates) are replaced by the exact buffer
        // length.
        if (!clip.lengthFromProject)
            clip.length = juce::jmax<juce::int64>(1, length);
        return true;
    }, currentBlockCount);
}

std::vector<Clip> Track::getClips() const
{
    const juce::ScopedLock lock(controlLock);
    return controlClips->clips;
}

void Track::forEachClip(const std::function<void(int, const Clip&)>& fn) const
{
    const juce::ScopedLock lock(controlLock);
    const auto& clips = controlClips->clips;
    for (int i = 0; i < static_cast<int>(clips.size()); ++i)
        fn(i, clips[i]);
}

int Track::getClipCount() const
{
    const juce::ScopedLock lock(controlLock);
    return static_cast<int>(controlClips->clips.size());
}

void Track::swapClipList(ClipList* newList, juce::int64 currentBlockCount)
{
    // Retire the snapshot the audio thread may still be reading. It is only
    // destroyed once the audio thread has rendered a few blocks with the new
    // list in place (see flushRetired).
    //
    // IMPORTANT: the exchanged-out pointer is ALWAYS deferred, never deleted
    // immediately - even when it is the current control copy. The audio
    // thread loads the list once per block and keeps rendering from it for
    // the whole block; deleting it right after the exchange is a use-after-
    // free. The old code deleted the control copy in place (safe for rare
    // imports, but clip dragging swaps the list on every mouse-move event,
    // which reliably hit the mid-block window and crashed the audio thread).
    ClipList* oldAudio = audioClips.exchange(newList, std::memory_order_acq_rel);
    if (oldAudio != nullptr)
    {
        retiredClipLists.push_back(oldAudio);
        clipRetireAfterBlock = currentBlockCount + 2;
    }

    controlClips = newList;
}

//==============================================================================
// Plugin chain

int Track::addPlugin(std::unique_ptr<juce::AudioProcessor> plugin, const juce::String& pluginId)
{
    const juce::ScopedLock lock(controlLock);

    if (plugin == nullptr)
        return -1;

    PluginEntry entry;
    entry.pluginId = pluginId;
    entry.instance = std::move(plugin);
    entry.bypassed = std::make_unique<std::atomic<bool>>(false);
    plugins.push_back(std::move(entry));
    return static_cast<int>(plugins.size()) - 1;
}

int Track::addPluginSkeleton(const juce::String& pluginId,
                             const std::vector<std::pair<int, float>>& savedParams,
                             const juce::MemoryBlock& savedState)
{
    const juce::ScopedLock lock(controlLock);

    PluginEntry entry;
    entry.pluginId = pluginId;
    // The bypass flag exists from the start (the serialiser/UI read it), the
    // instance only after fillPluginSkeleton.
    entry.bypassed = std::make_unique<std::atomic<bool>>(false);
    entry.loading = true;
    entry.savedParams = savedParams;
    entry.savedState = savedState;
    plugins.push_back(std::move(entry));
    return static_cast<int>(plugins.size()) - 1;
}

void Track::takeLivePluginInstances(std::vector<PooledPluginInstance>& out)
{
    const juce::ScopedLock lock(controlLock);

    const auto take = [&out, this](std::vector<PluginEntry>& chain, bool postFader)
    {
        for (auto& entry : chain)
        {
            if (entry.instance == nullptr)
                continue; // skeleton entry: nothing to pool
            out.push_back({id, postFader, entry.pluginId, std::move(entry.instance)});
        }
    };
    take(plugins, false);
    take(postFaderPlugins, true);
}

bool Track::fillPluginSkeleton(const juce::String& pluginId,
                               std::unique_ptr<juce::AudioProcessor> plugin)
{
    const juce::ScopedLock lock(controlLock);

    // Fill the first UNFILLED skeleton for pluginId (loading + no instance):
    // the chain may have been reordered while the plugin was loading, so
    // position is located by id, not by index. An undo/redo or an edit may
    // have removed the skeleton - the plugin is then destroyed here (it was
    // never published to the audio thread).
    for (auto& entry : plugins)
    {
        if (!entry.loading || entry.instance != nullptr || entry.pluginId != pluginId)
            continue;

        entry.instance = std::move(plugin);
        // Restore the saved params/state before the first prepareToPlay (the
        // graph rebuild that follows will prepare the instance). The loading
        // flag stays set until the engine clears it after the rebuild.
        if (entry.savedState.getSize() > 0)
            entry.instance->setStateInformation(entry.savedState.getData(),
                                                static_cast<int>(entry.savedState.getSize()));
        const auto& parameters = entry.instance->getParameters();
        for (const auto& pv : entry.savedParams)
            if (pv.first >= 0 && pv.first < parameters.size())
                parameters[pv.first]->setValue(pv.second);
        return true;
    }
    return false;
}

void Track::setPluginReady(const juce::String& pluginId)
{
    const juce::ScopedLock lock(controlLock);
    // The first FILLED-but-not-ready entry (loading + instance present).
    for (auto& entry : plugins)
    {
        if (entry.loading && entry.instance != nullptr && entry.pluginId == pluginId)
        {
            entry.loading = false;
            entry.savedParams.clear();
            entry.savedState.reset();
            return;
        }
    }
}

bool Track::removePluginSkeleton(const juce::String& pluginId, juce::int64 currentBlockCount)
{
    const juce::ScopedLock lock(controlLock);

    for (int i = 0; i < (int) plugins.size(); ++i)
    {
        auto& entry = plugins[i];
        if (!entry.loading || entry.instance != nullptr || entry.pluginId != pluginId)
            continue;

        // Deferred instantiation failed: retire the entry like removePlugin
        // (the graph never referenced it, but the bypass flag follows the
        // same graveyard discipline).
        pluginGraveyard.push_back(std::move(plugins[i].instance));
        bypassGraveyard.push_back(std::move(plugins[i].bypassed));
        pluginGraveyardClearAfterBlock = currentBlockCount + 2;
        plugins.erase(plugins.begin() + i);
        return true;
    }
    return false;
}

int Track::getPendingPluginCount() const
{
    const juce::ScopedLock lock(controlLock);
    int pending = 0;
    for (const auto& e : plugins)
        if (e.loading)
            ++pending;
    for (const auto& e : postFaderPlugins)
        if (e.loading)
            ++pending;
    return pending;
}

bool Track::isPluginLoading(int index) const
{
    const juce::ScopedLock lock(controlLock);
    return isValidIndex(index, plugins.size()) && plugins[index].loading;
}

void Track::removePlugin(int index, juce::int64 currentBlockCount)
{
    const juce::ScopedLock lock(controlLock);

    if (!isValidIndex(index, plugins.size()))
        return;

    // The graph's old render sequence may still hold a node that references
    // this instance and its bypass flag, so destroy both lazily after the
    // audio thread has switched.
    pluginGraveyard.push_back(std::move(plugins[index].instance));
    bypassGraveyard.push_back(std::move(plugins[index].bypassed));
    pluginGraveyardClearAfterBlock = currentBlockCount + 2;
    plugins.erase(plugins.begin() + index);
}

bool Track::movePlugin(int index, int delta)
{
    const juce::ScopedLock lock(controlLock);

    const int newIndex = index + delta;
    if (!isValidIndex(index, plugins.size()) || !isValidIndex(newIndex, plugins.size()))
        return false;

    std::swap(plugins[index], plugins[newIndex]);
    return true;
}

void Track::setPluginBypassFlag(int index, bool bypass)
{
    const juce::ScopedLock lock(controlLock);
    if (isValidIndex(index, plugins.size()))
        plugins[index].bypassed->store(bypass, std::memory_order_relaxed);
}

bool Track::isPluginBypassed(int index) const
{
    const juce::ScopedLock lock(controlLock);
    if (isValidIndex(index, plugins.size()))
        return plugins[index].bypassed->load(std::memory_order_relaxed);
    return false;
}

int Track::getNumPlugins() const
{
    const juce::ScopedLock lock(controlLock);
    return static_cast<int>(plugins.size());
}

juce::AudioProcessor* Track::getPlugin(int index)
{
    const juce::ScopedLock lock(controlLock);
    if (isValidIndex(index, plugins.size()))
        return plugins[index].instance.get();
    return nullptr;
}

juce::String Track::getPluginId(int index) const
{
    const juce::ScopedLock lock(controlLock);
    if (isValidIndex(index, plugins.size()))
        return plugins[index].pluginId;
    return {};
}

//==============================================================================
// Post-fader plugin chain

int Track::addPostFaderPlugin(std::unique_ptr<juce::AudioProcessor> plugin, const juce::String& pluginId)
{
    const juce::ScopedLock lock(controlLock);

    if (plugin == nullptr)
        return -1;

    PluginEntry entry;
    entry.pluginId = pluginId;
    entry.instance = std::move(plugin);
    entry.bypassed = std::make_unique<std::atomic<bool>>(false);
    postFaderPlugins.push_back(std::move(entry));
    return static_cast<int>(postFaderPlugins.size()) - 1;
}

int Track::addPostFaderPluginSkeleton(const juce::String& pluginId,
                                      const std::vector<std::pair<int, float>>& savedParams,
                                      const juce::MemoryBlock& savedState)
{
    const juce::ScopedLock lock(controlLock);

    PluginEntry entry;
    entry.pluginId = pluginId;
    entry.bypassed = std::make_unique<std::atomic<bool>>(false);
    entry.loading = true;
    entry.savedParams = savedParams;
    entry.savedState = savedState;
    postFaderPlugins.push_back(std::move(entry));
    return static_cast<int>(postFaderPlugins.size()) - 1;
}

bool Track::fillPostFaderPluginSkeleton(const juce::String& pluginId,
                                        std::unique_ptr<juce::AudioProcessor> plugin)
{
    const juce::ScopedLock lock(controlLock);

    for (auto& entry : postFaderPlugins)
    {
        if (!entry.loading || entry.instance != nullptr || entry.pluginId != pluginId)
            continue;

        entry.instance = std::move(plugin);
        if (entry.savedState.getSize() > 0)
            entry.instance->setStateInformation(entry.savedState.getData(),
                                                static_cast<int>(entry.savedState.getSize()));
        const auto& parameters = entry.instance->getParameters();
        for (const auto& pv : entry.savedParams)
            if (pv.first >= 0 && pv.first < parameters.size())
                parameters[pv.first]->setValue(pv.second);
        return true;
    }
    return false;
}

void Track::setPostFaderPluginReady(const juce::String& pluginId)
{
    const juce::ScopedLock lock(controlLock);
    for (auto& entry : postFaderPlugins)
    {
        if (entry.loading && entry.instance != nullptr && entry.pluginId == pluginId)
        {
            entry.loading = false;
            entry.savedParams.clear();
            entry.savedState.reset();
            return;
        }
    }
}

bool Track::removePostFaderPluginSkeleton(const juce::String& pluginId, juce::int64 currentBlockCount)
{
    const juce::ScopedLock lock(controlLock);

    for (int i = 0; i < (int) postFaderPlugins.size(); ++i)
    {
        auto& entry = postFaderPlugins[i];
        if (!entry.loading || entry.instance != nullptr || entry.pluginId != pluginId)
            continue;

        postFaderPluginGraveyard.push_back(std::move(postFaderPlugins[i].instance));
        postFaderBypassGraveyard.push_back(std::move(postFaderPlugins[i].bypassed));
        postFaderPluginGraveyardClearAfterBlock = currentBlockCount + 2;
        postFaderPlugins.erase(postFaderPlugins.begin() + i);
        return true;
    }
    return false;
}

bool Track::isPostFaderPluginLoading(int index) const
{
    const juce::ScopedLock lock(controlLock);
    return isValidIndex(index, postFaderPlugins.size()) && postFaderPlugins[index].loading;
}

void Track::removePostFaderPlugin(int index, juce::int64 currentBlockCount)
{
    const juce::ScopedLock lock(controlLock);

    if (!isValidIndex(index, postFaderPlugins.size()))
        return;

    // Same deferred-destruction rule as the pre-fader chain: the graph's old
    // render sequence may still reference the instance and its bypass flag.
    postFaderPluginGraveyard.push_back(std::move(postFaderPlugins[index].instance));
    postFaderBypassGraveyard.push_back(std::move(postFaderPlugins[index].bypassed));
    postFaderPluginGraveyardClearAfterBlock = currentBlockCount + 2;
    postFaderPlugins.erase(postFaderPlugins.begin() + index);
}

bool Track::movePostFaderPlugin(int index, int delta)
{
    const juce::ScopedLock lock(controlLock);

    const int newIndex = index + delta;
    if (!isValidIndex(index, postFaderPlugins.size()) || !isValidIndex(newIndex, postFaderPlugins.size()))
        return false;

    std::swap(postFaderPlugins[index], postFaderPlugins[newIndex]);
    return true;
}

void Track::setPostFaderPluginBypassFlag(int index, bool bypass)
{
    const juce::ScopedLock lock(controlLock);
    if (isValidIndex(index, postFaderPlugins.size()))
        postFaderPlugins[index].bypassed->store(bypass, std::memory_order_relaxed);
}

bool Track::isPostFaderPluginBypassed(int index) const
{
    const juce::ScopedLock lock(controlLock);
    if (isValidIndex(index, postFaderPlugins.size()))
        return postFaderPlugins[index].bypassed->load(std::memory_order_relaxed);
    return false;
}

int Track::getNumPostFaderPlugins() const
{
    const juce::ScopedLock lock(controlLock);
    return static_cast<int>(postFaderPlugins.size());
}

juce::AudioProcessor* Track::getPostFaderPlugin(int index)
{
    const juce::ScopedLock lock(controlLock);
    if (isValidIndex(index, postFaderPlugins.size()))
        return postFaderPlugins[index].instance.get();
    return nullptr;
}

juce::String Track::getPostFaderPluginId(int index) const
{
    const juce::ScopedLock lock(controlLock);
    if (isValidIndex(index, postFaderPlugins.size()))
        return postFaderPlugins[index].pluginId;
    return {};
}

//==============================================================================
// Sends

int Track::addSend(int targetId)
{
    const juce::ScopedLock lock(controlLock);

    SendEntry entry;
    entry.targetId = targetId;
    entry.volume = std::make_unique<std::atomic<float>>(1.0f);
    entry.pan = std::make_unique<std::atomic<float>>(0.0f);
    entry.muted = std::make_unique<std::atomic<bool>>(false);
    sends.push_back(std::move(entry));
    return static_cast<int>(sends.size()) - 1;
}

bool Track::removeSend(int index, juce::int64 currentBlockCount)
{
    const juce::ScopedLock lock(controlLock);
    if (!isValidIndex(index, sends.size()))
        return false;

    // The graph's old render sequence may still hold a SendBaseNode
    // referencing these atomics, so retire them lazily (graveyard).
    sendVolumeGraveyard.push_back(std::move(sends[index].volume));
    sendPanGraveyard.push_back(std::move(sends[index].pan));
    sendMuteGraveyard.push_back(std::move(sends[index].muted));
    sendGraveyardClearAfterBlock = currentBlockCount + 2;
    sends.erase(sends.begin() + index);
    return true;
}

bool Track::setSendVolume(int index, float volume)
{
    const juce::ScopedLock lock(controlLock);
    if (!isValidIndex(index, sends.size()))
        return false;
    sends[index].volume->store(juce::jlimit(0.0f, 2.0f, volume), std::memory_order_relaxed);
    return true;
}

float Track::getSendVolume(int index) const
{
    const juce::ScopedLock lock(controlLock);
    if (isValidIndex(index, sends.size()))
        return sends[index].volume->load(std::memory_order_relaxed);
    return 1.0f;
}

bool Track::setSendPan(int index, float pan)
{
    const juce::ScopedLock lock(controlLock);
    if (!isValidIndex(index, sends.size()))
        return false;
    sends[index].pan->store(juce::jlimit(-1.0f, 1.0f, pan), std::memory_order_relaxed);
    return true;
}

float Track::getSendPan(int index) const
{
    const juce::ScopedLock lock(controlLock);
    if (isValidIndex(index, sends.size()))
        return sends[index].pan->load(std::memory_order_relaxed);
    return 0.0f;
}

bool Track::setSendMute(int index, bool muted)
{
    const juce::ScopedLock lock(controlLock);
    if (!isValidIndex(index, sends.size()))
        return false;
    sends[index].muted->store(muted, std::memory_order_relaxed);
    return true;
}

bool Track::isSendMuted(int index) const
{
    const juce::ScopedLock lock(controlLock);
    if (isValidIndex(index, sends.size()))
        return sends[index].muted->load(std::memory_order_relaxed);
    return false;
}

bool Track::removeSendsTo(int targetId, juce::int64 currentBlockCount)
{
    const juce::ScopedLock lock(controlLock);
    auto it = std::remove_if(sends.begin(), sends.end(),
                             [targetId](const SendEntry& s) { return s.targetId == targetId; });
    const bool removed = it != sends.end();
    for (auto e = it; e != sends.end(); ++e)
    {
        sendVolumeGraveyard.push_back(std::move(e->volume));
        sendPanGraveyard.push_back(std::move(e->pan));
        sendMuteGraveyard.push_back(std::move(e->muted));
    }
    if (removed)
        sendGraveyardClearAfterBlock = currentBlockCount + 2;
    sends.erase(it, sends.end());
    return removed;
}

bool Track::setSendTarget(int index, int targetId)
{
    const juce::ScopedLock lock(controlLock);
    if (!isValidIndex(index, sends.size()))
        return false;
    sends[index].targetId = targetId;
    return true;
}

std::vector<int> Track::getSendTargets() const
{
    const juce::ScopedLock lock(controlLock);
    std::vector<int> targets;
    targets.reserve(sends.size());
    for (const auto& s : sends)
        targets.push_back(s.targetId);
    return targets;
}

std::vector<Track::SendEntryView> Track::getSendEntryViews() const
{
    const juce::ScopedLock lock(controlLock);
    std::vector<SendEntryView> views;
    views.reserve(sends.size());
    for (const auto& s : sends)
        views.push_back({ s.targetId, s.volume.get(), s.pan.get(), s.muted.get() });
    return views;
}

int Track::getNumSends() const
{
    const juce::ScopedLock lock(controlLock);
    return static_cast<int>(sends.size());
}

//==============================================================================
// Audio processing

void Track::prepareToPlay(double sampleRate_, int samplesPerBlock)
{
    sampleRate = sampleRate_;
    blockSize = samplesPerBlock;
}

void Track::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    processBlock(buffer, midiMessages, 0, true);
}

void Track::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages,
                         juce::int64 transportPosition, bool transportRunning)
{
    // Group tracks are transparent to solo: solo enforcement happens at the
    // child tracks, whose engine-published effective solo state keeps every
    // group on the routing chain audible (a soloed child's output chain, and
    // a manually soloed group's whole sub-tree). The group's own mute still
    // silences its whole sub-tree.
    //
    // FX tracks follow the regular solo regime (like audio tracks): an FX
    // track is muted while any solo is active unless it is itself
    // effective-soloed, and the engine's propagation makes it effective-
    // soloed whenever a track sending into it is soloed (so the FX chain
    // stays audible exactly while its sources are).
    if (type == Type::Group)
    {
        if (muted.load())
        {
            buffer.clear();
            return;
        }
    }
    else
    {
        // Effective mute: the track's own mute, or a global solo elsewhere in
        // the mix. The engine computes "any track soloed" once per block
        // (audio thread, no locks) and publishes it before the graph runs;
        // the per-track effective solo (own flag + routing propagation) is
        // published the same way, so soloing a track keeps its output chain
        // audible instead of silencing it.
        const bool anySolo = soloFlagRef != nullptr
                             && soloFlagRef->load(std::memory_order_relaxed);
        if (muted.load() || (anySolo && !effectiveSolo.load()))
        {
            buffer.clear();
            return;
        }
    }

    // Mix the clips at the current transport position into the buffer.
    // NOTE: the fader (volume/pan) and the output meter are NOT applied here
    // anymore - they live in TrackBaseNode, the graph node that follows this
    // track's plugin chain. Sends tap the signal in between (post-plugins,
    // pre-fader), which is why the fader must stay out of this node.
    //
    // Clips only play while the transport is running: the engine keeps
    // processing the graph while paused (so plugin self-noise stays live on
    // the meters), but the frozen playhead must not emit a constant tone
    // from the paused position.
    if (transportRunning)
        renderClips(buffer, transportPosition);
}

void Track::renderClips(juce::AudioBuffer<float>& buffer, juce::int64 transportPosition)
{
    ClipList* list = audioClips.load(std::memory_order_acquire);
    if (list == nullptr || list->clips.empty())
        return;

    for (const auto& clip : list->clips)
    {
        if (clip.samples == nullptr || clip.length <= 0 || clip.muted)
            continue;
        if (transportPosition < clip.startTime
            || transportPosition >= clip.startTime + clip.length)
            continue;

        const auto srcOffset = transportPosition - clip.startTime + clip.sourceOffset;
        // Reversed clips play the source backwards: clip offset 0 reads the
        // source's last sample, the clip tail reads its first.
        const int srcLen = clip.samples->getNumSamples();
        const bool reversed = clip.reversed;
        const int srcStart = reversed ? srcLen - 1 - static_cast<int>(srcOffset)
                                      : static_cast<int>(srcOffset);
        const int frames = static_cast<int>(juce::jmin(
            clip.length - srcOffset,
            static_cast<juce::int64>(buffer.getNumSamples()),
            reversed ? static_cast<juce::int64>(srcStart + 1)
                     : static_cast<juce::int64>(srcLen - srcStart)));

        if (frames <= 0)
            continue;

        // Working-mode conversion: the clip's output is adapted to the
        // track's mode HERE, before the plugin chain and the sends see it
        // (the graph processes the converted signal only). The original
        // samples are never modified.
        //   - Stereo track: a mono clip is duplicated to both channels.
        //   - Mono track: a stereo clip is downmixed (L+R)/2 and written to
        //     both channels (the mono signal the rest of the track works on).
        // A clip with more than 2 channels keeps its first two (the graph is
        // stereo; renderClips already dropped the surplus).
        const bool downmixToMono = workingMode.load(std::memory_order_relaxed)
                                       == WorkingMode::Mono
                                   && clip.samples->getNumChannels() >= 2;

        // Linear fade-in / fade-out ramps at the clip edges.
        const int fadeIn = juce::jmin(clip.fadeInSamples, frames);
        const int fadeOut = juce::jmin(clip.fadeOutSamples, frames);
        const int midStart = fadeIn;
        const int midLen = frames - fadeIn - fadeOut;

        // Envelope gain at clip-relative position p (linear interpolation
        // between points, flat outside; clipEnvelopeGainAt). The envelope
        // applies only while gain adjustment is enabled — the points may
        // survive a disable (hidden, inert), so every envelope read must
        // check the flag, not just emptiness. Audio thread: read-only over
        // the immutable snapshot, no allocation.
        const auto* env = clip.gainEnvelopeEnabled ? &clip.gainEnvelope : nullptr;
        const auto envGainAt = [env](juce::int64 t) -> float
        {
            return env != nullptr ? clipEnvelopeGainAt(*env, t) : 1.0f;
        };

        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            // -1 = the mono downmix of the clip's first two channels.
            const int srcCh = downmixToMono ? -1 : juce::jmin(ch, clip.samples->getNumChannels() - 1);
            const auto* mix0 = clip.samples->getReadPointer(0) + srcStart;
            const auto* mix1 = clip.samples->getReadPointer(1) + srcStart;

            // Adds `n` samples starting at `srcPos` (into the clip's window),
            // scaled by `gain`: either one source channel, or the mono
            // downmix of both (the fades fall back to this for ramps).
            const auto addRange = [&](int outPos, int srcPos, int n, float gain)
            {
                auto* dst = buffer.getWritePointer(ch) + outPos;
                if (reversed)
                {
                    // Walk backwards: clip offset 0 sits at srcStart (the
                    // source's last sample), later offsets go toward 0.
                    if (srcCh >= 0)
                    {
                        const auto* s = clip.samples->getReadPointer(srcCh) + (srcStart - srcPos);
                        for (int i = 0; i < n; ++i)
                            dst[i] += s[-i] * gain;
                    }
                    else
                    {
                        const auto* a = mix0 - srcPos;
                        const auto* b = mix1 - srcPos;
                        for (int i = 0; i < n; ++i)
                            dst[i] += (a[-i] + b[-i]) * 0.5f * gain;
                    }
                    return;
                }
                if (srcCh >= 0)
                {
                    buffer.addFrom(ch, outPos, *clip.samples, srcCh,
                                   srcStart + srcPos, n, gain);
                    return;
                }
                const auto* a = mix0 + srcPos;
                const auto* b = mix1 + srcPos;
                for (int i = 0; i < n; ++i)
                    dst[i] += (a[i] + b[i]) * 0.5f * gain;
            };

            // Ramp variant: the gain interpolates linearly from g0 to g1
            // across the range (the envelope applies piecewise-linear ramps
            // between its points).
            const auto addRangeRamp = [&](int outPos, int srcPos, int n, float g0, float g1)
            {
                if (n <= 0)
                    return;
                auto* dst = buffer.getWritePointer(ch) + outPos;
                if (reversed)
                {
                    const float step = (g1 - g0) / (float) n;
                    if (srcCh >= 0)
                    {
                        const auto* s = clip.samples->getReadPointer(srcCh) + (srcStart - srcPos);
                        for (int i = 0; i < n; ++i)
                            dst[i] += s[-i] * (g0 + step * (float) i);
                    }
                    else
                    {
                        const auto* a = mix0 - srcPos;
                        const auto* b = mix1 - srcPos;
                        for (int i = 0; i < n; ++i)
                            dst[i] += (a[-i] + b[-i]) * 0.5f * (g0 + step * (float) i);
                    }
                    return;
                }
                if (srcCh >= 0)
                {
                    // JUCE 9's addFromWithRamp takes a raw source pointer
                    // (no AudioBuffer overload).
                    buffer.addFromWithRamp(ch, outPos,
                                           clip.samples->getReadPointer(srcCh)
                                               + srcStart + srcPos,
                                           n, g0, g1);
                    return;
                }
                const auto* a = mix0 + srcPos;
                const auto* b = mix1 + srcPos;
                const float step = (g1 - g0) / (float) n;
                for (int i = 0; i < n; ++i)
                    dst[i] += (a[i] + b[i]) * 0.5f * (g0 + step * (float) i);
            };

            // Middle section (the common case: no fades). With an envelope
            // it splits at every envelope point into linear gain ramps
            // (clip.level × envelope); without one it stays a constant
            // bulk add. Segments are emitted on the fly while walking the
            // point list — no allocation on the audio thread.
            if (midLen > 0)
            {
                if (env == nullptr || env->empty())
                {
                    addRange(0, midStart, midLen, clip.level);
                }
                else
                {
                    const juce::int64 winStart = srcOffset + midStart;
                    const juce::int64 winEnd = srcOffset + midStart + midLen;
                    juce::int64 segStart = winStart;
                    float segGain = clip.level * clipEnvelopeGainAt(*env, winStart);
                    for (const auto& pt : *env)
                    {
                        if (pt.time <= winStart || pt.time >= winEnd)
                            continue;
                        const juce::int64 segLen = pt.time - segStart;
                        if (segLen > 0)
                            addRangeRamp((int) (segStart - srcOffset),
                                         (int) (segStart - srcOffset),
                                         (int) segLen, segGain, clip.level * pt.gain);
                        segStart = pt.time;
                        segGain = clip.level * pt.gain;
                    }
                    if (winEnd > segStart)
                        addRangeRamp((int) (segStart - srcOffset),
                                     (int) (segStart - srcOffset),
                                     (int) (winEnd - segStart), segGain,
                                     clip.level * clipEnvelopeGainAt(*env, winEnd - 1));
                }
            }

            // Fade curve shape: linear / logarithmic (fast start) /
            // exponential (slow start) / cosine (equal-power). Both fades
            // share the clip's shape; the curve maps t∈[0,1] to the fade
            // gain at that position (allocation-free, audio thread safe).
            const auto fadeGain = [curve = clip.fadeCurve](float t) -> float
            {
                switch (curve)
                {
                    case 1:  return t * t; // log: rises fast, tails off
                    case 2:  return t * (2.0f - t); // exp: rises slowly
                    case 3:  return 0.5f - 0.5f * std::cos(juce::MathConstants<float>::pi * t);
                    default: return t; // linear
                }
            };

            // The fades multiply the envelope (per-sample, so the envelope
            // stays exact through the ramps).
            if (fadeIn > 0)
            {
                for (int i = 0; i < fadeIn; ++i)
                    addRange(i, i, 1, clip.level * fadeGain((float) (i + 1) / (float) fadeIn)
                                       * envGainAt(srcOffset + i));
            }

            if (fadeOut > 0)
            {
                const int fadeStart = frames - fadeOut;
                for (int i = 0; i < fadeOut; ++i)
                    addRange(fadeStart + i, fadeStart + i, 1,
                             clip.level * fadeGain((float) (fadeOut - i) / (float) fadeOut)
                                 * envGainAt(srcOffset + fadeStart + i));
            }
        }
    }
}

//==============================================================================
// Retirement

void Track::flushRetired(juce::int64 currentBlockCount)
{
    const juce::ScopedLock lock(controlLock);

    if (!retiredClipLists.empty() && currentBlockCount >= clipRetireAfterBlock)
    {
        for (auto* list : retiredClipLists)
            delete list;
        retiredClipLists.clear();
    }

    if (!pluginGraveyard.empty() && currentBlockCount >= pluginGraveyardClearAfterBlock)
    {
        pluginGraveyard.clear();
        bypassGraveyard.clear();
    }

    if (!postFaderPluginGraveyard.empty()
        && currentBlockCount >= postFaderPluginGraveyardClearAfterBlock)
    {
        postFaderPluginGraveyard.clear();
        postFaderBypassGraveyard.clear();
    }

    if (!sendVolumeGraveyard.empty() && currentBlockCount >= sendGraveyardClearAfterBlock)
    {
        sendVolumeGraveyard.clear();
        sendPanGraveyard.clear();
        sendMuteGraveyard.clear();
    }
}
