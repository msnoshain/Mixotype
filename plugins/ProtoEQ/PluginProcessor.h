#pragma once

#include <JuceHeader.h>
#include "EqMath.h"

// ProtoEQ：10 频段参数均衡器（FabFilter Pro-Q 风格）。
// - 频段类型：bell / low-shelf / high-shelf / low-cut / high-cut，
//   斜率 6/12/24/48 dB/oct（shelf 展开为标准二阶架式、cut 展开为 Butterworth）
// - 每频段 10 个参数（type/freq/gain/q/slope + dyn/threshold/range/attack/release）
//   经 APVTS 管理，可被宿主/RPC/自动化驱动；编辑器与音频线程共用 EqMath.h 的同一组
//   系数函数
// - 动态 EQ：bell/shelf 频段启用 dyn 后，检测带通 + attack/release 包络跟随按
//   threshold/range 调制频段增益（boost 压、cut 放），朝向 0 dB 拉动
// - 全局输出段：output gain / 等功率声像 / 极性反转，作用于 EQ 与频谱分析之后
// - 实时安全：频段与 biquad 级在构造期固定分配（10 × 8 级），系数经 SmoothedValue
//   逐样本线性斜坡（~25ms），processBlock 零分配、零锁、零 I/O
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

    // Band solo（UI 监听辅助，非 APVTS 参数）：solo 某频段时输出 = 隔离滤波器作用于输入
    // （bell→带通、low/high shelf→低/高通、low/high cut→高/低通），其余频段全部旁通。
    void setSoloBand (int slot) noexcept { soloBandSlot.store (slot); }
    int getSoloBand() const noexcept { return soloBandSlot.load(); }

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    struct BandParams
    {
        std::atomic<float>* type = nullptr;
        std::atomic<float>* freq = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* q = nullptr;
        std::atomic<float>* slope = nullptr;
        std::atomic<float>* dyn = nullptr;       // 0/1：动态 EQ 开关
        std::atomic<float>* threshold = nullptr; // dB：动态触发电平
        std::atomic<float>* range = nullptr;     // dB：动态增益行程（朝向 0 dB 拉动量）
        std::atomic<float>* attack = nullptr;    // ms：包络上升时间
        std::atomic<float>* release = nullptr;   // ms：包络下降时间
        std::atomic<float>* bypass = nullptr;    // 0/1：频段旁通
    };
    std::array<BandParams, maxNumBands> bandParams;

    // 全局输出段参数
    std::atomic<float>* outputGain = nullptr;     // dB
    std::atomic<float>* outputPan = nullptr;      // -1..+1（等功率声像）
    std::atomic<float>* polarityInvert = nullptr; // 0/1

    // 单个 biquad 级：5 个系数逐样本线性斜坡 + 双声道滤波器状态
    // （系数斜坡避免参数拖动产生 zipper 噪声；系数在两声道间共享，仅状态分声道）
    struct SmoothedBiquad
    {
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> b0, b1, b2, a1, a2;

        struct ChannelState { float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f; };
        std::array<ChannelState, 2> states;

        void prepare (double sampleRate, double rampSeconds);
        void snapTo (const proto_eq::BiquadCoeffs& c); // 立即置位（首次/复位/动态小步进用）
        void rampTo (const proto_eq::BiquadCoeffs& c); // 斜坡到目标
        float process (int channel, float x);         // 推进系数斜坡并处理一个样本
    };

    struct EqBand
    {
        int numStages = 0;
        std::array<SmoothedBiquad, proto_eq::maxBandStages> stages;

        // 动态 EQ 状态（仅 bell/shelf 且 dyn=1 时启用；音频线程私有）
        SmoothedBiquad detector;   // 检测带通（单声道包络输入，ch0 状态）
        bool dynActive = false;
        float env = 0.0f;          // 包络状态（线性幅度）
        float attackCoeff = 0.0f;  // 一阶包络平滑系数
        float releaseCoeff = 0.0f;
        float staticGainDb = 0.0f; // 静态增益（参数值）
        float lastEffGainDb = 0.0f;// 最近一次写入系数的有效增益
    };
    std::array<EqBand, maxNumBands> bands;

    // 最近一次写入 DSP 的参数快照；type = -1 表示从未更新（首次需 snap 而非斜坡）
    struct BandSnapshot
    {
        int type = -1;
        float freq = 0.0f, gain = 0.0f, q = 0.0f, slope = 0.0f;
        float dyn = 0.0f, threshold = 0.0f, range = 0.0f, attack = 0.0f, release = 0.0f;
    };
    std::array<BandSnapshot, maxNumBands> lastBandState;

    // 参数与快照比对，变化时重算检测带通与目标系数（音频线程调用，免锁）
    void updateBandIfChanged (int bandIndex);
    // 动态 EQ：按当前包络调制频段增益，增益变化超阈值时重算系数（音频线程调用）
    void updateDynamicGain (int bandIndex, float detectorIn);
    // solo 隔离滤波器：按 solo 频段的类型/频率/Q 重算（音频线程调用，免锁）
    void updateSoloFilter (int slot);

    // 频谱分析器（实现见 PluginProcessor.cpp）
    class SpectrumAnalyzer;
    std::unique_ptr<SpectrumAnalyzer> analyzer;

    std::atomic<double> lastSampleRate { 48000.0 };
    std::atomic<int> soloBandSlot { -1 }; // -1 = 无 solo，否则为 solo 的频段槽位

    // solo 隔离滤波器（2 声道）与最近一次系数快照（-1 表示未初始化）
    SmoothedBiquad soloFilter;
    int lastSoloSlot = -1;
    int lastSoloType = -1;
    float lastSoloFreq = 0.0f, lastSoloQ = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ProtoEQAudioProcessor)
};
