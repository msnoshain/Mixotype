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
        bandParams[i].type  = apvts.getRawParameterValue ("band" + suffix + "_type");
        bandParams[i].freq  = apvts.getRawParameterValue ("band" + suffix + "_freq");
        bandParams[i].gain  = apvts.getRawParameterValue ("band" + suffix + "_gain");
        bandParams[i].q     = apvts.getRawParameterValue ("band" + suffix + "_q");
        bandParams[i].slope = apvts.getRawParameterValue ("band" + suffix + "_slope");
    }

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
    }
    return layout;
}

void ProtoEQAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::ignoreUnused (samplesPerBlock);
    lastSampleRate.store (sampleRate);

    // 斜坡时长 ~25ms：参数变化平滑过渡，避免 zipper 噪声
    for (auto& band : bands)
        for (auto& stage : band.stages)
            stage.prepare (sampleRate, 0.025);

    analyzer->prepare (sampleRate);

    // 以当前参数直接置位初始系数（首次更新 snap，之后参数变化走斜坡）
    for (int i = 0; i < maxNumBands; ++i)
        updateBandIfChanged (i);
}

void ProtoEQAudioProcessor::releaseResources()
{
    for (auto& band : bands)
        for (auto& stage : band.stages)
            stage.prepare (lastSampleRate.load(), 0.0);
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

    auto& last = lastBandState[bandIndex];
    if (type == last.type && freq == last.freq && gain == last.gain
        && q == last.q && slope == last.slope)
        return;
    const auto firstUpdate = (last.type == -1); // 从未更新过 → 直接置位
    last = { type, freq, gain, q, slope };

    auto& band = bands[bandIndex];

    proto_eq::BiquadCoeffs coeffs[proto_eq::maxBandStages];
    band.numStages = proto_eq::makeBandCoefficients (
        lastSampleRate.load(), (proto_eq::BandType) type, freq, gain, q, slope, coeffs);

    for (int i = 0; i < band.numStages; ++i)
    {
        if (firstUpdate)
            band.stages[i].snapTo (coeffs[i]);
        else
            band.stages[i].rampTo (coeffs[i]);
    }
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

        // 逐样本遍历全部频段（每个 biquad 级共享系数斜坡，仅状态分声道）
        for (int s = 0; s < numSamples; ++s)
        {
            auto x0 = ch0[s];
            auto x1 = ch1 != nullptr ? ch1[s] : x0;

            for (auto& band : bands)
            {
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

    // 频谱分析取处理后的输出（编辑器显示的频谱即 EQ 结果）
    if (buffer.getNumChannels() > 0)
        analyzer->process (buffer.getReadPointer (0), numSamples);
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
