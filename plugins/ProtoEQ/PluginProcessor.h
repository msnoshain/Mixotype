#pragma once

#include <JuceHeader.h>
#include "EqMath.h"

// ProtoEQ：10 频段参数均衡器（FabFilter Pro-Q 风格）。
// - 频段类型：bell / low-shelf / high-shelf / low-cut / high-cut，
//   斜率 6/12/24/48 dB/oct（shelf/cut 展开为对应数量的一阶级）
// - 每频段 5 个参数（type/freq/gain/q/slope）经 APVTS 管理，可被宿主自动化；
//   编辑器与音频线程共用 EqMath.h 的同一组系数函数
// - 实时安全：频段与 biquad 级在构造期固定分配（10 × 8 级），系数经
//   SmoothedValue 逐样本线性斜坡（~25ms），processBlock 零分配、零锁、零 I/O
// - 频谱分析：FFT(4096) + Hann 窗，按平滑峰值归一化，幅度 dB 以原子数组发布，
//   编辑器消息线程免锁读取绘制实时频谱
class ProtoEQAudioProcessor final : public juce::AudioProcessor
{
public:
    static constexpr int maxNumBands = 10;

    // 频谱分析常量（编辑器用同一组常量做频率→bin 映射）
    static constexpr int fftOrder = 12; // 4096 点：频率分辨率 ~12 Hz @48k，满足精细显示
    static constexpr int fftSize = 1 << fftOrder;
    static constexpr int numSpectrumBins = fftSize / 2;

    ProtoEQAudioProcessor();
    ~ProtoEQAudioProcessor() override;

    // AudioProcessor 纯虚接口
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;
    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    double getTailLengthSeconds() const override;
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // 频段类型选项（APVTS 与编辑器 ComboBox 的唯一事实来源）
    static const juce::StringArray& getBandTypeChoices();

    // 频谱分析结果（音频线程写原子，消息线程免锁读）
    float getSpectrumMagnitudeDb (int bin) const noexcept;
    double getSampleRate() const noexcept { return lastSampleRate.load(); }

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    struct BandParams
    {
        std::atomic<float>* type = nullptr;
        std::atomic<float>* freq = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* q = nullptr;
        std::atomic<float>* slope = nullptr;
    };
    std::array<BandParams, maxNumBands> bandParams;

    // 单个 biquad 级：5 个系数逐样本线性斜坡 + 双声道滤波器状态
    // （系数斜坡避免参数拖动产生 zipper 噪声；系数在两声道间共享，仅状态分声道）
    struct SmoothedBiquad
    {
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> b0, b1, b2, a1, a2;

        struct ChannelState { float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f; };
        std::array<ChannelState, 2> states;

        void prepare (double sampleRate, double rampSeconds);
        void snapTo (const proto_eq::BiquadCoeffs& c); // 立即置位（首次/复位用，避免启动斜坡）
        void rampTo (const proto_eq::BiquadCoeffs& c); // 斜坡到目标
        float process (int channel, float x);         // 推进系数斜坡并处理一个样本
    };

    struct EqBand
    {
        int numStages = 0;
        std::array<SmoothedBiquad, proto_eq::maxBandStages> stages;
    };
    std::array<EqBand, maxNumBands> bands;

    // 最近一次写入 DSP 的参数快照；type = -1 表示从未更新（首次需 snap 而非斜坡）
    struct BandSnapshot { int type = -1; float freq = 0.0f, gain = 0.0f, q = 0.0f, slope = 0.0f; };
    std::array<BandSnapshot, maxNumBands> lastBandState;

    // 参数与快照比对，变化时重算目标系数（音频线程调用，免锁）
    void updateBandIfChanged (int bandIndex);

    // 频谱分析器（实现见 PluginProcessor.cpp）
    class SpectrumAnalyzer;
    std::unique_ptr<SpectrumAnalyzer> analyzer;

    std::atomic<double> lastSampleRate { 48000.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ProtoEQAudioProcessor)
};
