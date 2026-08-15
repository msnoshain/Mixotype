#include "MixoKnob.h"

namespace
{
// 旋钮配色（极客风：扁平纯色本体，仅保留底部投影；主题色仅作用于指针与气泡描边）
const auto bodyColour         = juce::Colour (0xE09292A0); // 旋钮本体（微蓝灰、88% 不透明——蓝色通道略强，避免在深色背景上显黄）
const auto rimColour          = juce::Colour (0xFF3A3A3A); // 外缘描边
const auto dropShadowColour   = juce::Colour (0x59000000); // 底部投影
const auto pointerColour      = juce::Colour (0xFF5342D7); // 指针（品牌紫 #6C5CE7 压暗、略降饱和的变体：旋钮本体为浅灰，压暗保证对比）
const auto bubbleBgColour     = juce::Colour (0xF2262626); // 气泡底色
const auto bubbleTextColour   = juce::Colour (0xFFF2F2F2);

constexpr float deadZoneRadiusSq = 25.0f; // 中心死区半径 5px（与 JUCE 一致）
constexpr float valueBoxReserve  = 22.0f; // 底部数值框占位（TextBoxBelow 20px + 边距）
constexpr float valueBoxGap      = 12.0f; // 旋钮与数值框之间的额外间距（几何底部预留）
constexpr float bubbleLingerMs   = 600.0f; // 松手后气泡停留时长
} // namespace

MixoKnob::MixoKnob (float radius)
    : knobRadius (radius), accentColour (0xFF6C5CE7) // Mixotype 品牌紫（src/UI/UiDesign.md §2.2 同源）
{
    // RotaryVerticalDrag 仅用于渲染约定（数值框布局等）；拖拽由 mouse* 重写为圆形拖拽
    setSliderStyle (juce::Slider::RotaryVerticalDrag);
    setPopupMenuEnabled (false); // 右键菜单可切换拖拽模式，与自定义圆形拖拽无关，禁用
}

void MixoKnob::setAccentColour (juce::Colour c) noexcept
{
    accentColour = c;
    repaint();
}

juce::Colour MixoKnob::getAccentColour() const noexcept
{
    return accentColour;
}

MixoKnob::KnobGeometry MixoKnob::getKnobGeometry()
{
    auto bounds = getLocalBounds().toFloat();

    // 顶部预留气泡区、底部预留数值框区（TextBoxBelow 时）与旋钮-数值框间距，
    // 保证气泡出现时几何不跳变
    auto circleBox = bounds.reduced (knobInset);
    circleBox.removeFromTop (bubbleHeight + bubbleGap);
    if (getTextBoxPosition() != juce::Slider::NoTextBox)
        circleBox.removeFromBottom (valueBoxReserve + valueBoxGap);

    KnobGeometry geometry;
    // 固定半径（实例化时传入）优先；0 或超出可用空间时按控件尺寸自适应
    auto maxRadius = jmax (0.0f, jmin (circleBox.getWidth(), circleBox.getHeight()) * 0.5f);
    geometry.radius = knobRadius > 0.0f ? jmin (knobRadius, maxRadius) : maxRadius;
    geometry.centre = { circleBox.getCentreX(), circleBox.getY() + geometry.radius };

    // 指针角度：与绘制弧同约定（0 = 12 点，顺时针增大），行程中点 → 12 点方向
    auto rotary = getRotaryParameters();
    auto sweep = rotary.endAngleRadians - rotary.startAngleRadians;
    geometry.angle = rotary.startAngleRadians
                     + (float) valueToProportionOfLength (getValue()) * sweep;
    return geometry;
}

double MixoKnob::getAngleFromPoint (juce::Point<float> centre, juce::Point<float> point)
{
    // 与 JUCE Slider 内部 handleRotaryDrag 同款约定：0 = 12 点方向，顺时针增大
    auto angle = std::atan2 ((double) (point.x - centre.x), (double) (centre.y - point.y));
    while (angle < 0.0)
        angle += juce::MathConstants<double>::twoPi;
    return angle;
}

void MixoKnob::paint (juce::Graphics& g)
{
    auto geometry = getKnobGeometry();
    auto centre = geometry.centre;
    auto radius = geometry.radius;

    // 底部投影（扁平本体唯一的"3D"元素）
    g.setColour (dropShadowColour);
    g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f)
                       .withCentre (centre + juce::Point<float> (0.0f, 4.0f)));

    // 本体：扁平纯色圆
    auto body = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre);
    g.setColour (bodyColour);
    g.fillEllipse (body);

    // 外缘描边
    g.setColour (rimColour);
    g.drawEllipse (body, 1.5f);

    // 指针：品牌紫提亮变体竖线，随值绕中心旋转（12 点方向为 0）
    auto direction = juce::Point<float> (std::cos (geometry.angle - juce::MathConstants<float>::halfPi),
                                         std::sin (geometry.angle - juce::MathConstants<float>::halfPi));
    g.setColour (pointerColour);
    g.drawLine (juce::Line<float> (centre + direction * (radius * 0.35f),
                                   centre + direction * (radius * 0.88f)),
                3.0f);

    // 拖拽中的数值气泡
    if (bubbleVisible)
        drawValueBubble (g, geometry);
}

void MixoKnob::drawValueBubble (juce::Graphics& g, const KnobGeometry& geometry)
{
    auto text = getTextFromValue (getValue());
    auto font = juce::Font (13.0f, juce::Font::bold);
    auto bubbleWidth = jmax (56.0f, juce::GlyphArrangement::getStringWidth (font, text) + 24.0f);

    auto bubble = juce::Rectangle<float> (bubbleWidth, bubbleHeight)
                      .withCentre (juce::Point<float> (getWidth() * 0.5f,
                                                       geometry.centre.y - geometry.radius
                                                           - bubbleGap - bubbleHeight * 0.5f));

    // 圆角矩形 + 底部小三角指向旋钮
    auto apex = juce::Point<float> (bubble.getCentreX(), bubble.getBottom() + 6.0f);
    juce::Path shape;
    shape.addRoundedRectangle (bubble, 5.0f);
    shape.addTriangle (juce::Point<float> (bubble.getX() + 8.0f, bubble.getBottom()),
                       juce::Point<float> (bubble.getRight() - 8.0f, bubble.getBottom()),
                       apex);

    g.setColour (bubbleBgColour);
    g.fillPath (shape);
    g.setColour (accentColour.withAlpha (0.7f));
    g.strokePath (shape, juce::PathStrokeType (1.0f));

    g.setColour (bubbleTextColour);
    g.setFont (font);
    g.drawText (text, bubble, juce::Justification::centred);
}

void MixoKnob::mouseDown (const juce::MouseEvent& e)
{
    auto centre = getLocalBounds().toFloat().getCentre();
    // 中心死区：圆心附近角度对位置极度敏感，避免按下即跳变
    dragging = e.position.getDistanceSquaredFrom (centre) > deadZoneRadiusSq;
    if (! dragging)
        return;

    lastDragAngle = getAngleFromPoint (centre, e.position);
    valueOnMouseDown = getValue();
    accumulatedAngle = 0.0;
    bubbleVisible = true;
    stopTimer();
    repaint();

    // 基类处理数值框编辑器关闭等簿记（其内部触发的首次拖拽逻辑位移为 0，无副作用）
    juce::Slider::mouseDown (e);
}

void MixoKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;

    auto centre = getLocalBounds().toFloat().getCentre();
    if (e.position.getDistanceSquaredFrom (centre) <= deadZoneRadiusSq)
        return; // 指针进入中心死区时保持上一角度，避免角度翻转

    auto angle = getAngleFromPoint (centre, e.position);

    // 增量归一到 (-π, π]，跨越 12 点方向时角度不会跳变
    auto delta = angle - lastDragAngle;
    while (delta > juce::MathConstants<double>::pi)
        delta -= juce::MathConstants<double>::twoPi;
    while (delta < -juce::MathConstants<double>::pi)
        delta += juce::MathConstants<double>::twoPi;

    lastDragAngle = angle;
    accumulatedAngle += delta;

    // 一个完整拖拽弧（约 288°）对应整个参数行程
    auto rotary = getRotaryParameters();
    auto sweep = rotary.endAngleRadians - rotary.startAngleRadians;
    auto newValue = valueOnMouseDown + accumulatedAngle / sweep * getRange().getLength();
    setValue (jlimit (getMinimum(), getMaximum(), newValue), sendNotificationAsync);
}

void MixoKnob::mouseUp (const juce::MouseEvent& e)
{
    juce::Slider::mouseUp (e); // 基类收尾（拖拽通知等）；未开始拖拽时基类为空操作
    dragging = false;
    startTimer ((int) bubbleLingerMs); // 气泡松手后短暂停留再消失
}

void MixoKnob::timerCallback()
{
    stopTimer();
    bubbleVisible = false;
    repaint();
}
