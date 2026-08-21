#include "PluginProcessor.h"
#include "PluginEditor.h"

// ---------------------------------------------------------------------------
// SmoothedBiquad：系数逐样本斜坡 + 直接 I 型 biquad 处理
// ---------------------------------------------------------------------------

void ProtoEQAudioProcessor::SmoothedBiquad::prepare (double sampleRate, double rampSeconds)
{
    for (auto* c : { &b0, &b1, &b2, &a1, &a2 })
        c->reset (sampleRate, rampSeconds);
    for (auto& s : states)
        s = ChannelState {};
}

void ProtoEQAudioProcessor::SmoothedBiquad::snapTo (const proto_eq::BiquadCoeffs& c)
{
    b0.setCurrentAndTargetValue (c.b0);
    b1.setCurrentAndTargetValue (c.b1);
    b2.setCurrentAndTargetValue (c.b2);
    a1.setCurrentAndTargetValue (c.a1);
    a2.setCurrentAndTargetValue (c.a2);
}

void ProtoEQAudioProcessor::SmoothedBiquad::rampTo (const proto_eq::BiquadCoeffs& c)
{
    b0.setTargetValue (c.b0);
    b1.setTargetValue (c.b1);
    b2.setTargetValue (c.b2);
    a1.setTargetValue (c.a1);
    a2.setTargetValue (c.a2);
}

float ProtoEQAudioProcessor::SmoothedBiquad::process (int channel, float x)
{
    auto& s = states[channel];

    // y[n] = b0·x[n] + b1·x[n-1] + b2·x[n-2] - a1·y[n-1] - a2·y[n-2]
    // 系数逐样本推进（未在斜坡中时 getNextValue 直接返回目标，开销可忽略）
    const auto y = b0.getNextValue() * x
                 + b1.getNextValue() * s.x1
                 + b2.getNextValue() * s.x2
                 - a1.getNextValue() * s.y1
                 - a2.getNextValue() * s.y2;

    s.x2 = s.x1;
    s.x1 = x;
    s.y2 = s.y1;
    s.y1 = y;
    return y;
}

// ---------------------------------------------------------------------------
// SpectrumAnalyzer：FFT 频谱分析（音频线程写原子，编辑器免锁读）
// ---------------------------------------------------------------------------

class ProtoEQAudioProcessor::SpectrumAnalyzer
{
public:
    void prepare (double sampleRate)
    {
        this->sampleRate = sampleRate;

        fifo.assign (fftSize, 0.0f);
        fftData.assign (fftSize * 2, 0.0f);
        scratch.assign (numBins, 0.0f);
        window.resize (fftSize);
        juce::dsp::WindowingFunction<float>::fillWindowingTables (
            window.data(), (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann, true);

        // 幅度缩放：归一化 Hann 窗（和 = N）下正弦幅度 A 的 bin 幅值为 A·N/2，
        // 除以 N/2 后 0 dBFS 正弦显示为 0 dB
        scale = 2.0f / (float) fftSize;

        fifoPos = 0;
        peakSmooth = -120.0f;
        smoothDb.assign (numBins, -120.0f); // 平滑状态初始为静音，避免启动时从 0 dB 回落
        for (auto& m : magnitudes)
            m.store (-120.0f);
    }

    // 音频线程：压入输入样本，FIFO 满时做一帧 FFT（零分配）
    void process (const float* data, int numSamples)
    {
        while (numSamples > 0)
        {
            const auto room = fftSize - fifoPos;
            const auto n = jmin (room, numSamples);
            juce::FloatVectorOperations::copy (fifo.data() + fifoPos, data, n);
            data += n;
            numSamples -= n;
            fifoPos += n;

            if (fifoPos == fftSize)
            {
                processFrame();
                fifoPos = 0;
            }
        }
    }

    float getMagnitudeDb (int bin) const noexcept
    {
        return magnitudes[jlimit (0, numBins - 1, bin)].load();
    }

private:
    void processFrame()
    {
        // 加窗后做实数 FFT
        juce::FloatVectorOperations::multiply (fftData.data(), fifo.data(), window.data(), fftSize);
        juce::FloatVectorOperations::clear (fftData.data() + fftSize, fftSize);
        fft.performRealOnlyForwardTransform (fftData.data(), true);

        // 各 bin 线性幅度（暂存，供频域平滑）
        for (int bin = 0; bin < numBins; ++bin)
        {
            const auto re = fftData[bin * 2];
            const auto im = fftData[bin * 2 + 1];
            scratch[(size_t) bin] = std::sqrt (re * re + im * im);
        }

        // 3 bin 频域加权平均（抑制单 bin 毛刺）→ dB → 指数时间平滑（~100ms）。
        // 平滑状态保存在 smoothDb（原始 dB，音频线程私有）——归一化偏移不得进入
        // 平滑状态，否则显示电平会随峰值历史漂移（稳态偏移 −0.7·peakSmooth）
        float framePeak = -120.0f;
        for (int bin = 0; bin < numBins; ++bin)
        {
            const auto i0 = jmax (0, bin - 1);
            const auto i1 = jmin (numBins - 1, bin + 1);
            const auto mag = (scratch[(size_t) i0] + 2.0f * scratch[(size_t) bin]
                              + scratch[(size_t) i1]) * 0.25f * scale;
            const auto db = juce::Decibels::gainToDecibels (jmax (mag, 1.0e-6f));
            smoothDb[(size_t) bin] += 0.3f * (db - smoothDb[(size_t) bin]);
            framePeak = jmax (framePeak, smoothDb[(size_t) bin]);
        }

        // 音量归一化：峰值快攻（0.5）慢放（0.05）平滑后整体平移，峰值映射到 0 dB——
        // 分轨音量很小时频谱同样铺满显示范围；接近静音（峰值 < -70 dB）不归一化
        if (framePeak > peakSmooth)
            peakSmooth += (framePeak - peakSmooth) * 0.5f;
        else
            peakSmooth += (framePeak - peakSmooth) * 0.05f;

        const auto normalise = peakSmooth > -70.0f;
        for (int bin = 0; bin < numBins; ++bin)
            magnitudes[bin].store (normalise ? smoothDb[(size_t) bin] - peakSmooth
                                             : smoothDb[(size_t) bin]);
    }

    static constexpr int fftSize = ProtoEQAudioProcessor::fftSize;
    static constexpr int numBins = ProtoEQAudioProcessor::numSpectrumBins;

    juce::dsp::FFT fft { ProtoEQAudioProcessor::fftOrder };
    std::vector<float> fifo;     // fftSize 输入 FIFO
    std::vector<float> window;   // Hann 窗表
    std::vector<float> fftData;  // FFT 工作区（2 × fftSize）
    std::vector<float> scratch;  // numBins 帧内临时（频域平滑中转）
    std::vector<float> smoothDb; // numBins 时间平滑状态（原始 dB，与归一化输出分离）
    std::array<std::atomic<float>, numBins> magnitudes {};
    int fifoPos = 0;
    double sampleRate = 48000.0;
    float scale = 1.0f;
    float peakSmooth = -120.0f; // 归一化基准（平滑峰值）
};

// ---------------------------------------------------------------------------
// ProtoEQAudioProcessor
// ---------------------------------------------------------------------------

ProtoEQAudioProcessor::ProtoEQAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createParameterLayout())
{
    for (int i = 0; i < maxNumBands; ++i)
    {
        const auto suffix = juce::String (i + 1);
        bandParams[i].type      = apvts.getRawParameterValue ("band" + suffix + "_type");
        bandParams[i].freq      = apvts.getRawParameterValue ("band" + suffix + "_freq");
        bandParams[i].gain      = apvts.getRawParameterValue ("band" + suffix + "_gain");
        bandParams[i].q         = apvts.getRawParameterValue ("band" + suffix + "_q");
        bandParams[i].slope     = apvts.getRawParameterValue ("band" + suffix + "_slope");
        bandParams[i].dyn       = apvts.getRawParameterValue ("band" + suffix + "_dyn");
        bandParams[i].threshold = apvts.getRawParameterValue ("band" + suffix + "_threshold");
        bandParams[i].range     = apvts.getRawParameterValue ("band" + suffix + "_range");
        bandParams[i].attack    = apvts.getRawParameterValue ("band" + suffix + "_attack");
        bandParams[i].release   = apvts.getRawParameterValue ("band" + suffix + "_release");
        bandParams[i].bypass    = apvts.getRawParameterValue ("band" + suffix + "_bypass");
    }

    outputGain     = apvts.getRawParameterValue ("output_gain");
    outputPan      = apvts.getRawParameterValue ("output_pan");
    polarityInvert = apvts.getRawParameterValue ("polarity_invert");

    analyzer = std::make_unique<SpectrumAnalyzer>();
}

ProtoEQAudioProcessor::~ProtoEQAudioProcessor() = default;

const juce::StringArray& ProtoEQAudioProcessor::getBandTypeChoices()
{
    // 与 EqMath.h 的 BandType 枚举顺序一致
    static const juce::StringArray choices { "Off", "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut" };
    return choices;
}

juce::AudioProcessorValueTreeState::ParameterLayout ProtoEQAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    for (int i = 0; i < maxNumBands; ++i)
    {
        const auto suffix = juce::String (i + 1);
        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "band" + suffix + "_type", 1 }, "Band " + suffix + " Type",
            getBandTypeChoices(), 0));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "band" + suffix + "_freq", 1 }, "Band " + suffix + " Frequency",
            juce::NormalisableRange<float> (20.0f, 20000.0f, 0.1f, 0.2f), 1000.0f, // 对数映射（skew）
            juce::AudioParameterFloatAttributes().withLabel ("Hz")));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "band" + suffix + "_gain", 1 }, "Band " + suffix + " Gain",
            juce::NormalisableRange<float> (-24.0f, 24.0f, 0.05f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB")));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "band" + suffix + "_q", 1 }, "Band " + suffix + " Q",
            juce::NormalisableRange<float> (0.1f, 10.0f, 0.01f), 1.0f));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "band" + suffix + "_slope", 1 }, "Band " + suffix + " Slope",
            juce::NormalisableRange<float> (6.0f, 48.0f, 6.0f), 12.0f, // 离散步进 6 dB/oct
            juce::AudioParameterFloatAttributes().withLabel ("dB/oct")));

        // 动态 EQ 参数（仅 bell/shelf 且 dyn=1 时生效，cut 保持静态）
        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { "band" + suffix + "_dyn", 1 }, "Band " + suffix + " Dynamic", false));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "band" + suffix + "_threshold", 1 }, "Band " + suffix + " Threshold",
            juce::NormalisableRange<float> (-60.0f, 0.0f, 0.1f), -24.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB")));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "band" + suffix + "_range", 1 }, "Band " + suffix + " Range",
            juce::NormalisableRange<float> (0.0f, 24.0f, 0.1f), 12.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB")));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "band" + suffix + "_attack", 1 }, "Band " + suffix + " Attack",
            juce::NormalisableRange<float> (0.1f, 1000.0f, 0.01f, 0.3f), 10.0f, // 对数映射
            juce::AudioParameterFloatAttributes().withLabel ("ms")));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "band" + suffix + "_release", 1 }, "Band " + suffix + " Release",
            juce::NormalisableRange<float> (5.0f, 3000.0f, 0.1f, 0.3f), 100.0f, // 对数映射
            juce::AudioParameterFloatAttributes().withLabel ("ms")));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { "band" + suffix + "_bypass", 1 }, "Band " + suffix + " Bypass", false));
    }

    // 全局输出段
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "output_gain", 1 }, "Output Gain",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.05f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "output_pan", 1 }, "Output Pan",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "polarity_invert", 1 }, "Polarity Invert", false));

    return layout;
}

void ProtoEQAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::ignoreUnused (samplesPerBlock);
    lastSampleRate.store (sampleRate);

    // 斜坡时长 ~25ms：参数变化平滑过渡，避免 zipper 噪声（检测带通、solo 隔离滤波器同用）
    for (auto& band : bands)
    {
        for (auto& stage : band.stages)
            stage.prepare (sampleRate, 0.025);
        band.detector.prepare (sampleRate, 0.025);
        band.env = 0.0f; // 重置动态包络状态
    }
    soloFilter.prepare (sampleRate, 0.025);
    lastSoloSlot = -1; // 下次 solo 更新时 snap 而非斜坡

    analyzer->prepare (sampleRate);

    // 以当前参数直接置位初始系数（首次更新 snap，之后参数变化走斜坡）
    for (int i = 0; i < maxNumBands; ++i)
        updateBandIfChanged (i);
}

void ProtoEQAudioProcessor::releaseResources()
{
    for (auto& band : bands)
    {
        for (auto& stage : band.stages)
            stage.prepare (lastSampleRate.load(), 0.0);
        band.detector.prepare (lastSampleRate.load(), 0.0);
    }
    soloFilter.prepare (lastSampleRate.load(), 0.0);
    lastSoloSlot = -1;
    for (auto& m : lastBandState)
        m.type = -1; // 下次 update 重新 snap，避免从旧采样率的系数斜坡
}

void ProtoEQAudioProcessor::updateBandIfChanged (int bandIndex)
{
    const auto& p = bandParams[bandIndex];
    const auto type = (int) p.type->load();
    const auto freq = p.freq->load();
    const auto gain = p.gain->load();
    const auto q = p.q->load();
    const auto slope = p.slope->load();
    const auto dyn = p.dyn->load();
    const auto threshold = p.threshold->load();
    const auto range = p.range->load();
    const auto attack = p.attack->load();
    const auto release = p.release->load();

    auto& last = lastBandState[bandIndex];
    if (type == last.type && freq == last.freq && gain == last.gain
        && q == last.q && slope == last.slope && dyn == last.dyn
        && threshold == last.threshold && range == last.range
        && attack == last.attack && release == last.release)
        return;
    const auto firstUpdate = (last.type == -1); // 从未更新过 → 直接置位
    last = { type, freq, gain, q, slope, dyn, threshold, range, attack, release };

    auto& band = bands[bandIndex];
    const auto sr = lastSampleRate.load();

    // 动态 EQ 仅对 bell/shelf 生效，cut 保持静态
    const auto isBellOrShelf = (type == (int) proto_eq::BandType::bell
                                || type == (int) proto_eq::BandType::lowShelf
                                || type == (int) proto_eq::BandType::highShelf);
    band.dynActive = (dyn > 0.5f) && isBellOrShelf;
    band.staticGainDb = gain;

    // 检测带通：以频段频率为中心；bell 用频段 Q（钳制保稳定），shelf 用 1.0
    const auto detQ = (type == (int) proto_eq::BandType::bell)
                        ? jlimit (0.3f, 10.0f, q) : 1.0f;
    const auto det = juce::dsp::IIR::ArrayCoefficients<float>::makeBandPass (sr, freq, detQ);
    const auto detCoeffs = proto_eq::detail::fromJuce6 (det);
    if (firstUpdate)
        band.detector.snapTo (detCoeffs);
    else
        band.detector.rampTo (detCoeffs);

    // attack/release 一阶包络平滑系数（ms → 秒，钳制最小避免除零）
    const auto attackSec = jmax (0.0001f, attack) * 0.001f;
    const auto releaseSec = jmax (0.0001f, release) * 0.001f;
    band.attackCoeff = 1.0f - std::exp (-1.0f / (attackSec * (float) sr));
    band.releaseCoeff = 1.0f - std::exp (-1.0f / (releaseSec * (float) sr));

    // 目标系数。动态频段参数变化时沿用当前有效增益（而非静态增益），
    // 避免形状变化瞬间增益"闪回"静态值；静态频段/首次更新用静态增益。
    const auto initGainDb = (band.dynActive && !firstUpdate) ? band.lastEffGainDb : gain;
    proto_eq::BiquadCoeffs coeffs[proto_eq::maxBandStages];
    band.numStages = proto_eq::makeBandCoefficients (
        sr, (proto_eq::BandType) type, freq, initGainDb, q, slope, coeffs);

    for (int i = 0; i < band.numStages; ++i)
    {
        if (firstUpdate)
            band.stages[i].snapTo (coeffs[i]);
        else
            band.stages[i].rampTo (coeffs[i]);
    }
    band.lastEffGainDb = initGainDb;

    // 动态关闭时清包络，避免重新开启后沿用陈旧状态
    if (! band.dynActive)
        band.env = 0.0f;
}

void ProtoEQAudioProcessor::updateDynamicGain (int bandIndex, float detectorIn)
{
    auto& band = bands[bandIndex];
    const auto& p = bandParams[bandIndex];

    // 带通检测（单声道输入）→ 线性幅度 → attack/release 一阶包络平滑
    const auto det = band.detector.process (0, detectorIn);
    const auto mag = std::abs (det);
    band.env += (mag > band.env ? band.attackCoeff : band.releaseCoeff) * (mag - band.env);

    // 电平 dB → 压缩量（0..1）→ 有效增益。方向由静态增益符号决定：boost 压、cut 放。
    const auto levelDb = juce::Decibels::gainToDecibels (jmax (band.env, 1.0e-8f));
    const auto threshold = p.threshold->load();
    const auto rangeDb = jmax (0.1f, p.range->load());

    float amount;
    if (band.staticGainDb >= 0.0f)
        amount = jlimit (0.0f, 1.0f, (levelDb - threshold) / rangeDb);
    else
        amount = jlimit (0.0f, 1.0f, (threshold - levelDb) / rangeDb);

    const auto effGainDb = band.staticGainDb * (1.0f - amount);

    // 增益变化足够小则跳过重算（包络已平滑，0.02 dB 步进 snap 无 zipper 噪声）
    if (std::abs (effGainDb - band.lastEffGainDb) < 0.02f)
        return;

    band.lastEffGainDb = effGainDb;
    proto_eq::BiquadCoeffs coeffs[proto_eq::maxBandStages];
    band.numStages = proto_eq::makeBandCoefficients (
        lastSampleRate.load(), (proto_eq::BandType) (int) p.type->load(),
        p.freq->load(), effGainDb, p.q->load(), p.slope->load(), coeffs);
    for (int i = 0; i < band.numStages; ++i)
        band.stages[i].snapTo (coeffs[i]);
}

void ProtoEQAudioProcessor::updateSoloFilter (int slot)
{
    const auto idx = slot - 1;
    const auto type = (int) bandParams[idx].type->load();
    const auto freq = bandParams[idx].freq->load();
    const auto q = bandParams[idx].q->load();

    if (slot == lastSoloSlot && type == lastSoloType
        && freq == lastSoloFreq && q == lastSoloQ)
        return;
    const auto first = (lastSoloSlot == -1);
    lastSoloSlot = slot;
    lastSoloType = type;
    lastSoloFreq = freq;
    lastSoloQ = q;

    // 隔离滤波器：bell→带通（频段 Q 决定宽度）、shelf→对应侧低/高通、
    // cut→对应侧高/低通（即切频后保留下来的那一侧）。统一二阶，作监听辅助用。
    const auto sr = lastSampleRate.load();
    proto_eq::BiquadCoeffs c;
    switch ((proto_eq::BandType) type)
    {
        case proto_eq::BandType::bell:
            c = proto_eq::detail::fromJuce6 (
                juce::dsp::IIR::ArrayCoefficients<float>::makeBandPass (sr, freq, jlimit (0.3f, 10.0f, q)));
            break;
        case proto_eq::BandType::lowShelf:
            c = proto_eq::detail::fromJuce6 (
                juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass (sr, freq, 0.70710678f));
            break;
        case proto_eq::BandType::highShelf:
            c = proto_eq::detail::fromJuce6 (
                juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass (sr, freq, 0.70710678f));
            break;
        case proto_eq::BandType::lowCut: // 低切 = 高通：听切除后的高频侧
            c = proto_eq::detail::fromJuce6 (
                juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass (sr, freq, 0.70710678f));
            break;
        case proto_eq::BandType::highCut: // 高切 = 低通：听切除后的低频侧
            c = proto_eq::detail::fromJuce6 (
                juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass (sr, freq, 0.70710678f));
            break;
        default:
            return;
    }

    if (first)
        soloFilter.snapTo (c);
    else
        soloFilter.rampTo (c);
}

void ProtoEQAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    for (int i = 0; i < maxNumBands; ++i)
        updateBandIfChanged (i);

    const auto numSamples = buffer.getNumSamples();
    const auto numChannels = jmin (2, buffer.getNumChannels()); // 立体声插件

    if (numChannels > 0)
    {
        auto* ch0 = buffer.getWritePointer (0);
        auto* ch1 = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

        const auto soloSlot = soloBandSlot.load();
        const auto soloActive = soloSlot >= 1 && soloSlot <= maxNumBands
                                && (int) bandParams[soloSlot - 1].type->load()
                                    != (int) proto_eq::BandType::off;

        if (soloActive)
        {
            // solo 隔离监听：仅隔离滤波器作用于输入（其余频段全部旁通），
            // 输出该频段的频谱区域（bell→带通、shelf/cut→对应侧高/低通）
            updateSoloFilter (soloSlot);
            for (int s = 0; s < numSamples; ++s)
            {
                ch0[s] = soloFilter.process (0, ch0[s]);
                if (ch1 != nullptr)
                    ch1[s] = soloFilter.process (1, ch1[s]);
            }
        }
        else
        {
            // 每 block 计算一次各频段是否参与处理（旁通）
            std::array<bool, maxNumBands> active;
            for (int i = 0; i < maxNumBands; ++i)
                active[i] = (bands[i].numStages > 0) && !(bandParams[i].bypass->load() > 0.5f);

            // 逐样本遍历全部频段（每个 biquad 级共享系数斜坡，仅状态分声道）
            for (int s = 0; s < numSamples; ++s)
            {
                auto x0 = ch0[s];
                auto x1 = ch1 != nullptr ? ch1[s] : x0;

                for (int bandIndex = 0; bandIndex < maxNumBands; ++bandIndex)
                {
                    if (! active[bandIndex])
                        continue;

                    auto& band = bands[bandIndex];

                    // 动态频段：按当前包络调制增益（检测输入取 L/R 平均）
                    if (band.dynActive)
                        updateDynamicGain (bandIndex, ch1 != nullptr ? (x0 + x1) * 0.5f : x0);

                    for (int stageIndex = 0; stageIndex < band.numStages; ++stageIndex)
                    {
                        x0 = band.stages[stageIndex].process (0, x0);
                        if (ch1 != nullptr)
                            x1 = band.stages[stageIndex].process (1, x1);
                    }
                }

                ch0[s] = x0;
                if (ch1 != nullptr)
                    ch1[s] = x1;
            }
        }
    }

    // 频谱分析取 EQ 后的输出（编辑器显示的频谱即 EQ 结果，不含输出段电平/声像）
    if (buffer.getNumChannels() > 0)
        analyzer->process (buffer.getReadPointer (0), numSamples);

    // 全局输出段：增益 + 等功率声像 + 极性反转（作用于 EQ 与频谱分析之后）
    if (numChannels > 0)
    {
        const auto gainLin = juce::Decibels::decibelsToGain (outputGain->load());
        const auto pan = jlimit (-1.0f, 1.0f, outputPan->load());
        const auto invert = polarityInvert->load() > 0.5f ? -1.0f : 1.0f;

        // 等功率声像：pan ∈ [-1,1] → 角度 ∈ [0, π/2]
        const auto panAngle = (pan + 1.0f) * juce::MathConstants<float>::halfPi * 0.5f;
        const auto panL = gainLin * std::cos (panAngle) * invert;
        const auto panR = gainLin * std::sin (panAngle) * invert;

        juce::FloatVectorOperations::multiply (buffer.getWritePointer (0), panL, numSamples);
        if (numChannels > 1)
            juce::FloatVectorOperations::multiply (buffer.getWritePointer (1), panR, numSamples);
    }
}

float ProtoEQAudioProcessor::getSpectrumMagnitudeDb (int bin) const noexcept
{
    return analyzer->getMagnitudeDb (bin);
}

juce::AudioProcessorEditor* ProtoEQAudioProcessor::createEditor()
{
    return new ProtoEQAudioProcessorEditor (*this);
}

bool ProtoEQAudioProcessor::hasEditor() const { return true; }

const juce::String ProtoEQAudioProcessor::getName() const { return "ProtoEQ"; }

bool ProtoEQAudioProcessor::acceptsMidi() const   { return false; }
bool ProtoEQAudioProcessor::producesMidi() const  { return false; }
double ProtoEQAudioProcessor::getTailLengthSeconds() const { return 0.0; }

int ProtoEQAudioProcessor::getNumPrograms() { return 1; }
int ProtoEQAudioProcessor::getCurrentProgram() { return 0; }
void ProtoEQAudioProcessor::setCurrentProgram (int) {}
const juce::String ProtoEQAudioProcessor::getProgramName (int) { return {}; }
void ProtoEQAudioProcessor::changeProgramName (int, const juce::String&) {}

void ProtoEQAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::MemoryOutputStream stream (destData, false);
    apvts.state.writeToStream (stream);
}

void ProtoEQAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto tree = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (tree.isValid())
        apvts.replaceState (tree);
}

// 入口（JUCE 插件客户端要求，签名与官方模板一致）
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ProtoEQAudioProcessor();
}
