#pragma once

#include <JuceHeader.h>

// Mixotype 系列标准旋钮控件（插件侧通用，样式独立于 DAW 的 MixotypeLookAndFeel，
// 见 plugins/AGENTS.md §4）：
// - 微蓝灰半透明圆形旋钮 + 3D 球体渐变与底部投影
// - 指针（竖线，随值绕中心旋转；品牌紫 #6C5CE7 压暗、略降饱和变体 #5342D7——旋钮
//   本体为浅灰，压暗保证对比度）
// - 圆形拖拽：值跟随鼠标绕旋钮中心的角位移（增量式），指针在任意半区时
//   旋转方向都与鼠标移动方向一致（JUCE 默认 RotaryVerticalDrag 只响应垂直位移，
//   指针在右半区时沿弧线顺时针拖动会被映射为减小，旋钮转向与鼠标相反）
// - 拖拽时旋钮上方悬浮数值气泡，松手后短暂停留
// - 旋钮半径实例化时可传入（0 = 按控件尺寸自适应；>0 = 固定半径），
//   每个实例可用不同半径
// 基于 juce::Slider：数值框、键盘、SliderAttachment 等全部 Slider 能力保留。
class MixoKnob final : public juce::Slider, private juce::Timer
{
public:
    // radius：旋钮半径（像素）。0 = 按控件可用空间自适应（默认）；
    // >0 = 固定半径，超出可用空间时收缩到能容纳的最大值
    explicit MixoKnob (float radius = 0.0f);

    // 主题色：数值气泡描边使用；默认 Mixotype 品牌紫（#6C5CE7）。
    // 指针为品牌紫的固定提亮变体（pointerColour，见 MixoKnob.cpp），不随主题色变化
    void setAccentColour (juce::Colour c) noexcept;
    juce::Colour getAccentColour() const noexcept;

    void paint (juce::Graphics&) override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    void timerCallback() override;

private:
    struct KnobGeometry
    {
        juce::Point<float> centre;
        float radius;
        float angle; // 指针角度（0 = 12 点方向，顺时针增大）
    };

    // 从控件 bounds 计算旋钮几何：顶部预留气泡区、底部预留数值框区，几何恒定不跳变
    // （非 const：内部调用 Slider 的非 const 取值接口，见 JUCE 9 签名）
    KnobGeometry getKnobGeometry();
    // 鼠标相对旋钮中心的角度（与 JUCE 内部约定一致）
    static double getAngleFromPoint (juce::Point<float> centre, juce::Point<float> point);
    void drawValueBubble (juce::Graphics&, const KnobGeometry&);

    juce::Colour accentColour;

    double lastDragAngle = 0.0;    // 最近一次拖拽事件的角度，用于计算增量
    double valueOnMouseDown = 0.0; // 按下时的值，拖拽角位移叠加在其上
    double accumulatedAngle = 0.0; // 自按下以来的累计角位移（弧度）
    bool dragging = false;
    bool bubbleVisible = false;

    // 布局常量（插件 UI 样式自成体系，见 plugins/AGENTS.md §4）
    static constexpr float bubbleHeight = 24.0f;
    static constexpr float bubbleGap    = 8.0f;
    static constexpr float knobInset    = 6.0f;

    float knobRadius = 0.0f; // 固定半径；0 = 按控件尺寸自适应

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixoKnob)
};
