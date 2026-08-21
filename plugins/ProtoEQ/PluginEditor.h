#pragma once

#include <JuceHeader.h>
#include "EqMath.h"
#include "PluginProcessor.h" // maxNumBands 等常量
#include "../common/ui/MixoKnob.h"

class ProtoEQAudioProcessor;

// 频段编辑弹窗：单击频点后出现在其附近，含 频率/增益/Q/斜率 四个旋钮
// + 类型选择 + Solo/Bypass/删除按钮。旋钮经 SliderAttachment 与 APVTS 双向同步
// （宿主/RPC/自动化改参数时控件自动更新，见 docs/Agents.md §2 约定 4）。
// Q 仅 bell 生效、斜率仅 shelf/cut 生效：不适用时旋钮置灰禁用。
class ProtoEQBandPopup final : public juce::Component
{
public:
    ProtoEQBandPopup (ProtoEQAudioProcessor&, int bandSlot);
    ~ProtoEQBandPopup() override;

    static constexpr int popupWidth  = 380;
    static constexpr int popupHeight = 278;

    int getBandSlot() const noexcept { return bandSlot; }

    // 按当前类型刷新 Q/斜率旋钮的启用状态（类型可能经宿主/自动化改变）
    void refreshEnabledState();
    // 按处理器 solo 状态刷新 Solo 按钮（solo 非 APVTS 参数，需轮询回读）
    void refreshSoloState();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    ProtoEQAudioProcessor& audioProcessor;
    int bandSlot;

    MixoKnob freqKnob { 20.0f };
    MixoKnob gainKnob { 20.0f };
    MixoKnob qKnob    { 20.0f };
    MixoKnob slopeKnob { 20.0f };
    MixoKnob thresholdKnob { 20.0f };
    MixoKnob rangeKnob     { 20.0f };
    MixoKnob attackKnob    { 20.0f };
    MixoKnob releaseKnob   { 20.0f };
    juce::Label freqLabel, gainLabel, qLabel, slopeLabel;
    juce::Label thresholdLabel, rangeLabel, attackLabel, releaseLabel;
    juce::Label bandLabel;
    juce::ComboBox typeBox;
    juce::TextButton soloButton, bypassButton, dynButton, deleteButton;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        freqAttachment, gainAttachment, qAttachment, slopeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        thresholdAttachment, rangeAttachment, attackAttachment, releaseAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> typeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment, dynAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ProtoEQBandPopup)
};

// 主绘图区：实时频谱（随时间变化的频域图）+ 理论频响曲线叠加，
// 频点（最多 10 个）以圆点显示：
// - 双击空白处：按点击频率新增一个 bell 频点
// - 单击频点：选中并弹出编辑弹窗
// - 拖动频点：水平改频率、垂直改增益；Alt+垂直拖动改 Q；Shift 微调（cut 仅频率）
// - 滚轮悬停频点：改 Q
// - 双击频点：复位（gain=0、Q=1、斜率=12）
// - Delete/Backspace：删除选中频点
// - 悬停/拖动：显示 freq/gain/Q 读数气泡
// 曲线在参数变化时用 EqMath.h 的同一组系数函数重算（缓存），
// 频谱由处理器 FFT 分析结果（原子数组）绘制，30Hz 定时刷新。
class ProtoEQPlot final : public juce::Component, private juce::Timer
{
public:
    explicit ProtoEQPlot (ProtoEQAudioProcessor&);
    ~ProtoEQPlot() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    // 绘图区 dB 与频率范围（坐标映射基准）。
    // ±30 dB 对称：0 dB 位于绘图区垂直中心；增益行程 -24..+24 dB 落在 80% 高度内，
    // 深度切/削曲线（低于 -24 dB）超出可视范围后自然消失，不会贴底成横线
    static constexpr float minDb = -30.0f;
    static constexpr float maxDb = 30.0f;
    static constexpr float minFreq = 20.0f;
    static constexpr int leftInset   = 30; // 左侧 dB 刻度带
    static constexpr int bottomInset = 18; // 底部频率刻度带

    ProtoEQAudioProcessor& audioProcessor;
    juce::Rectangle<int> area; // 扣除刻度带后的绘图区

    // 坐标映射（x 为绘图区内的像素列，y 为绘图区内像素行）
    float maxFreq() const;
    float freqToX (float freq) const;
    float xToFreq (float x) const;
    float dbToY (float db) const;
    float yToDb (float y) const;

    struct BandScreen { int slot; float x, y; }; // 频点屏幕位置（refresh 时计算）
    std::vector<BandScreen> bandScreens;
    std::vector<float> curveDb; // 每像素列一个响应曲线 dB 值（缓存）
    std::array<std::array<float, 5>, ProtoEQAudioProcessor::maxNumBands> lastParams {};

    int selectedSlot = -1; // 选中频段（弹窗打开中）
    int dragSlot = -1;     // 正在拖动的频段（-1 = 无）
    int hoverSlot = -1;    // 悬停频段（读数气泡显示目标）
    std::unique_ptr<ProtoEQBandPopup> popup;

    // 拖拽锚点（相对拖拽：从按下点起算增量，支持 Shift 微调与 Alt 改 Q/斜率）
    float dragStartFreq = 0.0f, dragStartGain = 0.0f, dragStartQ = 0.0f, dragStartSlope = 0.0f;
    juce::Point<float> dragStartPos;

    bool paramsChanged();        // 参数快照比对 → 曲线缓存是否失效
    void rebuildCurve();         // 用 APVTS 当前值重算曲线与频点位置
    int bandAt (juce::Point<float> pos) const; // 频点命中测试（后画的在上层）
    void selectBand (int slot);
    void deselectBand();
    void addBandAt (float freq);
    void resetBand (int slot);   // 双击复位：gain=0、Q=1、斜率=12
    void deleteBand (int slot);
    void setBandQ (int slot, float q); // 滚轮/Alt 拖拽改 Q（写入 APVTS）
    void positionPopup();
    void refresh();              // 30Hz：参数比对 → 曲线/频点刷新 → 弹窗跟随

    void drawGrid (juce::Graphics&);
    void drawSpectrum (juce::Graphics&);
    void drawCurve (juce::Graphics&);
    void drawBands (juce::Graphics&);
    void drawBandReadout (juce::Graphics&); // 悬停/拖动读数气泡

    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ProtoEQPlot)
};

// ProtoEQ 编辑器：顶部标题栏 + 主绘图区（ProtoEQPlot）
class ProtoEQAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ProtoEQAudioProcessorEditor (ProtoEQAudioProcessor&);
    ~ProtoEQAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    ProtoEQAudioProcessor& audioProcessor;
    juce::Label titleLabel;
    juce::Label hintLabel;
    ProtoEQPlot plot;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ProtoEQAudioProcessorEditor)
};
