#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace
{

// ---------------------------------------------------------------------------
// 配色（插件样式自成体系，不引用 DAW 的 MixotypeLookAndFeel，见 plugins/AGENTS.md §4；
// 品牌紫 #6C5CE7 与 MixoKnob 指针同源，背景与 MixoGain 编辑器一致）
// ---------------------------------------------------------------------------
const auto editorBg       = juce::Colour (0xFF1A1A24); // 编辑器背景（调音台面板色同源）
const auto plotBg         = juce::Colour (0xFF12121A); // 绘图区背景（更深，衬托频谱）
const auto gridColour     = juce::Colour (0xFF23232E); // 网格线
const auto gridStrong     = juce::Colour (0xFF33333F); // 0 dB 线
const auto axisText       = juce::Colour (0xFF70707E); // 刻度文字
const auto curveColour    = juce::Colour (0xFFE8E8F2); // 频响曲线
const auto spectrumFillTop    = juce::Colour (0x666C5CE7); // 频谱填充顶部（主题色 40%）
const auto spectrumFillBottom = juce::Colour (0x0F6C5CE7); // 频谱填充底部（主题色 6%）
const auto spectrumLine   = juce::Colour (0xD96C5CE7); // 频谱描边（主题色 85%）
const auto handleFill     = juce::Colour (0xFF6C5CE7); // 频点填充
const auto handleBorder   = juce::Colour (0xFF14141C); // 频点描边
const auto selectedRing   = juce::Colour (0xFFFFFFFF); // 选中频点的外环
const auto selectionLine  = juce::Colour (0x406C5CE7); // 选中频点的竖直参考线
const auto hintColour     = juce::Colour (0xFF5A5A70); // 空态提示
const auto popupBg        = juce::Colour (0xE623232E); // 弹窗背景（半透明，透出绘图区）
const auto popupBorder    = juce::Colour (0xFF3A3A48); // 弹窗描边
const auto labelText      = juce::Colour (0xFF9A9AAC); // 次级文字
const auto titleText      = juce::Colour (0xFFE8E8F2); // 标题文字

constexpr float handleHitRadius = 8.0f; // 频点命中半径
constexpr float handleRadius    = 5.5f; // 频点半径
constexpr float selectedRadius  = 7.0f; // 选中频点半径

// 频谱显示偏移：归一化频谱（峰值 ≈ 0 dB）上移 24 dB 后峰值落在绘图区上部，
// 峰值以下 54 dB 的动态范围铺满绘图区（自动范围，与 EQ 曲线绝对刻度解耦）
constexpr float spectrumShiftDb = 24.0f;

// ---------------------------------------------------------------------------
// 参数访问辅助（消息线程调用；APVTS 的 raw 指针是原子，跨线程安全）
// ---------------------------------------------------------------------------
juce::String bandParamId (int slot, const char* suffix)
{
    return "band" + juce::String (slot) + "_" + suffix;
}

float readParam (juce::AudioProcessorValueTreeState& apvts, const juce::String& id)
{
    return apvts.getRawParameterValue (id)->load();
}

// 以原始值（非归一化）写参数并通知宿主（拖动/新增/删除频段用）
void setRawParam (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float value)
{
    if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (value));
        p->endChangeGesture();
    }
}

// 频率刻度文字：<1000 显示 Hz，否则显示 k
juce::String freqLabelText (float freq)
{
    if (freq < 1000.0f)
        return juce::String ((int) freq);
    return juce::String (freq / 1000.0f, 0) + "k";
}

} // namespace

// ---------------------------------------------------------------------------
// ProtoEQBandPopup
// ---------------------------------------------------------------------------

ProtoEQBandPopup::ProtoEQBandPopup (ProtoEQAudioProcessor& p, int slot)
    : audioProcessor (p), bandSlot (slot)
{
    bandLabel.setText ("Band " + juce::String (slot), juce::dontSendNotification);
    bandLabel.setFont (juce::Font (13.0f, juce::Font::bold));
    bandLabel.setColour (juce::Label::textColourId, titleText);
    addAndMakeVisible (bandLabel);

    typeBox.addItemList (ProtoEQAudioProcessor::getBandTypeChoices(), 1);
    typeBox.setSelectedId ((int) readParam (audioProcessor.apvts, bandParamId (slot, "type")) + 1,
                           juce::dontSendNotification);
    typeBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xFF14141C));
    typeBox.setColour (juce::ComboBox::outlineColourId, popupBorder);
    typeBox.setColour (juce::ComboBox::textColourId, titleText);
    typeBox.setColour (juce::ComboBox::arrowColourId, handleFill);
    typeBox.onChange = [this] { refreshEnabledState(); };
    addAndMakeVisible (typeBox);

    deleteButton.setButtonText ("Delete");
    deleteButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xFF2A2A36));
    deleteButton.setColour (juce::TextButton::textColourOffId, labelText);
    deleteButton.onClick = [this]
    {
        // 类型置 Off 即删除频点；弹窗由绘图区 30Hz 刷新检测到后关闭
        setRawParam (audioProcessor.apvts, bandParamId (bandSlot, "type"), 0.0f);
    };
    addAndMakeVisible (deleteButton);

    // 四个旋钮：频率 / 增益 / Q / 斜率（均与 APVTS 双向同步）
    freqKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    freqKnob.setNumDecimalPlacesToDisplay (0);
    freqKnob.setTextValueSuffix (" Hz");
    freqAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        audioProcessor.apvts, bandParamId (slot, "freq"), freqKnob);
    addAndMakeVisible (freqKnob);
    freqLabel.setText ("FREQ", juce::dontSendNotification);
    freqLabel.setFont (juce::Font (10.0f));
    freqLabel.setColour (juce::Label::textColourId, labelText);
    freqLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (freqLabel);

    gainKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    gainKnob.setNumDecimalPlacesToDisplay (1);
    gainKnob.setTextValueSuffix (" dB");
    gainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        audioProcessor.apvts, bandParamId (slot, "gain"), gainKnob);
    addAndMakeVisible (gainKnob);
    gainLabel.setText ("GAIN", juce::dontSendNotification);
    gainLabel.setFont (juce::Font (10.0f));
    gainLabel.setColour (juce::Label::textColourId, labelText);
    gainLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (gainLabel);

    qKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    qKnob.setNumDecimalPlacesToDisplay (2);
    qAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        audioProcessor.apvts, bandParamId (slot, "q"), qKnob);
    addAndMakeVisible (qKnob);
    qLabel.setText ("Q", juce::dontSendNotification);
    qLabel.setFont (juce::Font (10.0f));
    qLabel.setColour (juce::Label::textColourId, labelText);
    qLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (qLabel);

    slopeKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slopeKnob.setNumDecimalPlacesToDisplay (0);
    slopeKnob.setTextValueSuffix (" dB/oct");
    slopeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        audioProcessor.apvts, bandParamId (slot, "slope"), slopeKnob);
    addAndMakeVisible (slopeKnob);
    slopeLabel.setText ("SLOPE", juce::dontSendNotification);
    slopeLabel.setFont (juce::Font (10.0f));
    slopeLabel.setColour (juce::Label::textColourId, labelText);
    slopeLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (slopeLabel);

    typeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        audioProcessor.apvts, bandParamId (slot, "type"), typeBox);

    refreshEnabledState();
}

ProtoEQBandPopup::~ProtoEQBandPopup() = default;

void ProtoEQBandPopup::refreshEnabledState()
{
    const auto type = (int) readParam (audioProcessor.apvts, bandParamId (bandSlot, "type"));
    const auto qEnabled     = (type == (int) proto_eq::BandType::bell);
    const auto slopeEnabled = (type == (int) proto_eq::BandType::lowShelf
                               || type == (int) proto_eq::BandType::highShelf
                               || type == (int) proto_eq::BandType::lowCut
                               || type == (int) proto_eq::BandType::highCut);

    qKnob.setEnabled (qEnabled);
    qKnob.setAlpha (qEnabled ? 1.0f : 0.35f);
    slopeKnob.setEnabled (slopeEnabled);
    slopeKnob.setAlpha (slopeEnabled ? 1.0f : 0.35f);
}

void ProtoEQBandPopup::paint (juce::Graphics& g)
{
    g.setColour (popupBg);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    g.setColour (popupBorder);
    g.drawRoundedRectangle (getLocalBounds().toFloat(), 8.0f, 1.0f);
}

void ProtoEQBandPopup::resized()
{
    auto area = getLocalBounds().reduced (10);

    // 头部：频段名 + 类型选择 + 删除
    auto header = area.removeFromTop (24);
    bandLabel.setBounds (header.removeFromLeft (72));
    typeBox.setBounds (header.removeFromLeft (130));
    deleteButton.setBounds (header.removeFromRight (68));

    // 旋钮行：四列，每列上方旋钮（高 90）、下方标签
    const auto colWidth = area.getWidth() / 4;
    auto col = area.removeFromLeft (colWidth);
    freqKnob.setBounds (col.removeFromTop (90));
    freqLabel.setBounds (col);

    col = area.removeFromLeft (colWidth);
    gainKnob.setBounds (col.removeFromTop (90));
    gainLabel.setBounds (col);

    col = area.removeFromLeft (colWidth);
    qKnob.setBounds (col.removeFromTop (90));
    qLabel.setBounds (col);

    col = area.removeFromLeft (colWidth);
    slopeKnob.setBounds (col.removeFromTop (90));
    slopeLabel.setBounds (col);
}

// ---------------------------------------------------------------------------
// ProtoEQPlot
// ---------------------------------------------------------------------------

ProtoEQPlot::ProtoEQPlot (ProtoEQAudioProcessor& p)
    : audioProcessor (p)
{
    setOpaque (true);
    startTimerHz (30); // 频谱与参数变化以 30Hz 刷新
}

ProtoEQPlot::~ProtoEQPlot() = default;

float ProtoEQPlot::maxFreq() const
{
    return jmin (20000.0f, float (audioProcessor.getSampleRate() * 0.45));
}

float ProtoEQPlot::freqToX (float freq) const
{
    const auto t = std::log (freq / minFreq) / std::log (maxFreq() / minFreq);
    return t * (float) (area.getWidth() - 1);
}

float ProtoEQPlot::xToFreq (float x) const
{
    const auto t = jlimit (0.0f, 1.0f, x / (float) jmax (1, area.getWidth() - 1));
    return minFreq * std::pow (maxFreq() / minFreq, t);
}

float ProtoEQPlot::dbToY (float db) const
{
    const auto t = (db - maxDb) / (minDb - maxDb);
    return t * (float) (area.getHeight() - 1);
}

float ProtoEQPlot::yToDb (float y) const
{
    const auto t = jlimit (0.0f, 1.0f, y / (float) jmax (1, area.getHeight() - 1));
    return maxDb + t * (minDb - maxDb);
}

void ProtoEQPlot::resized()
{
    area = getLocalBounds().withTrimmedLeft (leftInset).withTrimmedBottom (bottomInset);
    rebuildCurve(); // 宽度变化 → 曲线按列缓存重建
    if (popup != nullptr)
        positionPopup(); // 窗口缩放后弹窗重新钳制在频点下方
}

bool ProtoEQPlot::paramsChanged()
{
    bool changed = false;
    for (int slot = 1; slot <= ProtoEQAudioProcessor::maxNumBands; ++slot)
    {
        const float values[5] =
        {
            readParam (audioProcessor.apvts, bandParamId (slot, "type")),
            readParam (audioProcessor.apvts, bandParamId (slot, "freq")),
            readParam (audioProcessor.apvts, bandParamId (slot, "gain")),
            readParam (audioProcessor.apvts, bandParamId (slot, "q")),
            readParam (audioProcessor.apvts, bandParamId (slot, "slope"))
        };

        auto& last = lastParams[slot - 1];
        for (int i = 0; i < 5; ++i)
        {
            if (values[i] != last[i])
            {
                changed = true;
                last[i] = values[i];
            }
        }
    }
    return changed;
}

void ProtoEQPlot::rebuildCurve()
{
    curveDb.assign ((size_t) jmax (0, area.getWidth()), 0.0f);
    bandScreens.clear();

    const auto fs = audioProcessor.getSampleRate();
    const auto fMax = maxFreq();

    // 各活动频段展开为系数级（与音频路径同函数，见 EqMath.h）
    struct BandCurve
    {
        int slot = 0;
        float freq = 1000.0f;
        int numStages = 0;
        proto_eq::BiquadCoeffs stages[proto_eq::maxBandStages];
    };
    std::array<BandCurve, ProtoEQAudioProcessor::maxNumBands> bands;
    int numActive = 0;

    for (int slot = 1; slot <= ProtoEQAudioProcessor::maxNumBands; ++slot)
    {
        if ((int) readParam (audioProcessor.apvts, bandParamId (slot, "type"))
            == (int) proto_eq::BandType::off)
            continue;

        auto& b = bands[numActive++];
        b.slot = slot;
        b.freq = readParam (audioProcessor.apvts, bandParamId (slot, "freq"));
        b.numStages = proto_eq::makeBandCoefficients (
            fs, (proto_eq::BandType) readParam (audioProcessor.apvts, bandParamId (slot, "type")),
            b.freq,
            readParam (audioProcessor.apvts, bandParamId (slot, "gain")),
            readParam (audioProcessor.apvts, bandParamId (slot, "q")),
            readParam (audioProcessor.apvts, bandParamId (slot, "slope")),
            b.stages);
    }

    // 逐列求 |H(f)|（dB）
    for (int col = 0; col < area.getWidth(); ++col)
    {
        const auto t = (float) col / (float) jmax (1, area.getWidth() - 1);
        const auto freq = minFreq * std::pow (fMax / minFreq, t);
        const auto w = juce::MathConstants<float>::twoPi * freq / (float) fs;

        float mag = 1.0f;
        for (int b = 0; b < numActive; ++b)
            for (int s = 0; s < bands[b].numStages; ++s)
                mag *= proto_eq::evalMagnitude (bands[b].stages[s], w);

        curveDb[(size_t) col] = 20.0f * std::log10 (jmax (mag, 1.0e-6f));
    }

    // 频点屏幕位置：y 取曲线在频点处的值（频点落在曲线上）
    for (int b = 0; b < numActive; ++b)
    {
        const auto x = freqToX (bands[b].freq);
        const auto col = jlimit (0, jmax (0, area.getWidth() - 1), (int) std::lround (x));
        bandScreens.push_back ({ bands[b].slot, x, dbToY (jlimit (minDb, maxDb, curveDb[(size_t) col])) });
    }
}

int ProtoEQPlot::bandAt (juce::Point<float> pos) const
{
    // 后添加的频点在上层，倒序遍历
    for (auto it = bandScreens.rbegin(); it != bandScreens.rend(); ++it)
    {
        const auto dx = it->x - (pos.x - area.getX());
        const auto dy = it->y - (pos.y - area.getY());
        if (dx * dx + dy * dy < handleHitRadius * handleHitRadius)
            return it->slot;
    }
    return -1;
}

void ProtoEQPlot::selectBand (int slot)
{
    selectedSlot = slot;

    if (popup == nullptr)
        popup = std::make_unique<ProtoEQBandPopup> (audioProcessor, slot);
    else if (popup->getBandSlot() != slot)
        popup = std::make_unique<ProtoEQBandPopup> (audioProcessor, slot);

    addChildComponent (*popup);
    popup->setVisible (true);
    positionPopup();
}

void ProtoEQPlot::deselectBand()
{
    selectedSlot = -1;
    popup.reset();
}

void ProtoEQPlot::addBandAt (float freq)
{
    // 找一个 Off 频段槽位启用为 bell（默认参数）
    for (int slot = 1; slot <= ProtoEQAudioProcessor::maxNumBands; ++slot)
    {
        if ((int) readParam (audioProcessor.apvts, bandParamId (slot, "type"))
            == (int) proto_eq::BandType::off)
        {
            setRawParam (audioProcessor.apvts, bandParamId (slot, "type"),
                         (float) proto_eq::BandType::bell);
            setRawParam (audioProcessor.apvts, bandParamId (slot, "freq"), freq);
            setRawParam (audioProcessor.apvts, bandParamId (slot, "gain"), 0.0f);
            setRawParam (audioProcessor.apvts, bandParamId (slot, "q"), 1.0f);
            setRawParam (audioProcessor.apvts, bandParamId (slot, "slope"), 12.0f);
            selectBand (slot);
            refresh();
            return;
        }
    }
    // 已满 10 个频段：忽略
}

void ProtoEQPlot::deleteBand (int slot)
{
    setRawParam (audioProcessor.apvts, bandParamId (slot, "type"), 0.0f);
    if (selectedSlot == slot)
        deselectBand();
    refresh();
}

void ProtoEQPlot::positionPopup()
{
    if (popup == nullptr)
        return;

    // 弹窗水平居中于频点、永远出现在频点下方（钳制在绘图区内）。
    // 仅在打开/拖动频点/窗口缩放时调用——弹窗内修改频率等参数时
    // 不重新定位，避免弹窗跟随频点移动干扰操作。
    const auto px = area.getX() + freqToX (readParam (audioProcessor.apvts,
                                                      bandParamId (selectedSlot, "freq")));

    float py = area.getY() + dbToY (0.0f);
    for (const auto& b : bandScreens)
    {
        if (b.slot == selectedSlot)
        {
            py = area.getY() + b.y;
            break;
        }
    }

    auto x = px - ProtoEQBandPopup::popupWidth * 0.5f;
    x = jlimit (0.0f, (float) jmax (0, getWidth() - ProtoEQBandPopup::popupWidth), x);

    auto y = py + 18.0f;
    y = jlimit (0.0f, (float) jmax (0, getHeight() - ProtoEQBandPopup::popupHeight), y);

    popup->setBounds ((int) x, (int) y, ProtoEQBandPopup::popupWidth, ProtoEQBandPopup::popupHeight);
}

void ProtoEQPlot::refresh()
{
    if (paramsChanged())
        rebuildCurve();

    // 选中频段被删除（type = Off）→ 关闭弹窗
    if (selectedSlot > 0 && popup != nullptr)
    {
        if ((int) readParam (audioProcessor.apvts, bandParamId (selectedSlot, "type"))
            == (int) proto_eq::BandType::off)
        {
            deselectBand();
        }
        else
        {
            popup->refreshEnabledState();
            // 注意：不在此处重新定位弹窗——弹窗内改频率时频点会移动，
            // 弹窗保持原位不动，避免干扰旋钮操作
        }
    }

    repaint();
}

void ProtoEQPlot::mouseDown (const juce::MouseEvent& e)
{
    const auto slot = bandAt (e.position);
    if (slot < 0)
    {
        deselectBand(); // 点空白：取消选中
        return;
    }

    selectBand (slot);
    dragSlot = slot; // 单击频点后即可拖动
}

void ProtoEQPlot::mouseDrag (const juce::MouseEvent& e)
{
    if (dragSlot < 0)
        return;

    // 水平拖动改频率，垂直拖动改增益（cut 频段增益不适用）
    const auto freq = jlimit (minFreq, maxFreq(), xToFreq (e.position.x - area.getX()));
    setRawParam (audioProcessor.apvts, bandParamId (dragSlot, "freq"), freq);

    const auto type = (int) readParam (audioProcessor.apvts, bandParamId (dragSlot, "type"));
    if (type != (int) proto_eq::BandType::lowCut && type != (int) proto_eq::BandType::highCut)
    {
        const auto gain = jlimit (-24.0f, 24.0f, yToDb (e.position.y - area.getY()));
        setRawParam (audioProcessor.apvts, bandParamId (dragSlot, "gain"), gain);
    }

    rebuildCurve(); // 拖拽中即时重算曲线与频点位置
    positionPopup(); // 拖动频点时弹窗跟随（保持在频点下方）
    repaint();
}

void ProtoEQPlot::mouseUp (const juce::MouseEvent&)
{
    dragSlot = -1;
}

void ProtoEQPlot::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto slot = bandAt (e.position);
    if (slot >= 0)
    {
        deleteBand (slot); // 双击频点删除（Pro-Q 习惯）
        return;
    }

    addBandAt (xToFreq (e.position.x - area.getX())); // 双击空白新增
}

void ProtoEQPlot::timerCallback()
{
    refresh();
}

void ProtoEQPlot::paint (juce::Graphics& g)
{
    g.fillAll (plotBg);
    drawGrid (g);
    drawSpectrum (g);
    drawCurve (g);
    drawBands (g);

    // 空态提示
    if (bandScreens.empty())
    {
        g.setColour (hintColour);
        g.setFont (juce::Font (13.0f));
        g.drawText ("Double-click to add a band (up to 10)",
                    area, juce::Justification::centred);
    }
}

void ProtoEQPlot::drawGrid (juce::Graphics& g)
{
    const auto fMax = maxFreq();

    // 水平 dB 线（每 6 dB 一条，0 dB 加粗——0 dB 位于绘图区垂直中心）
    for (float db = minDb; db <= maxDb + 0.01f; db += 6.0f)
    {
        const auto y = area.getY() + (int) std::lround (dbToY (db));
        g.setColour (std::abs (db) < 0.01f ? gridStrong : gridColour);
        g.drawHorizontalLine (y, (float) area.getX(), (float) area.getRight());
    }

    // 左侧 dB 刻度（每 12 dB 一个标注，从最接近底部的 12 的倍数开始）
    g.setFont (juce::Font (9.0f));
    g.setColour (axisText);
    for (float db = std::ceil (minDb / 12.0f) * 12.0f; db <= maxDb + 0.01f; db += 12.0f)
    {
        const auto y = area.getY() + (int) std::lround (dbToY (db)) - 6;
        g.drawText (juce::String ((int) db), 0, y, leftInset - 4, 12,
                    juce::Justification::centredRight);
    }

    // 垂直频率线（标准倍频程刻度）
    const float gridFreqs[] = { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f,
                                2000.0f, 5000.0f, 10000.0f, 20000.0f };
    for (auto freq : gridFreqs)
    {
        if (freq < minFreq || freq > fMax)
            continue;
        const auto x = area.getX() + (int) std::lround (freqToX (freq));
        g.setColour (gridColour);
        g.drawVerticalLine (x, (float) area.getY(), (float) area.getBottom());
    }

    // 底部频率刻度
    g.setColour (axisText);
    for (auto freq : gridFreqs)
    {
        if (freq < minFreq || freq > fMax)
            continue;
        const auto x = area.getX() + (int) std::lround (freqToX (freq));
        g.drawText (freqLabelText (freq), x - 18, area.getBottom() + 3, 36, 12,
                    juce::Justification::centred);
    }
}

void ProtoEQPlot::drawSpectrum (juce::Graphics& g)
{
    const auto fs = audioProcessor.getSampleRate();
    const auto binsPerHz = (float) ProtoEQAudioProcessor::numSpectrumBins / (float) (fs * 0.5);
    const auto width = area.getWidth();
    if (width <= 0)
        return;

    // 逐列聚合（FabFilter 同款思路）：该列覆盖的 bin 区间取峰值——
    // 高频端每列覆盖多个 bin，取峰值把谷底填平，顶边连成一片；
    // 亚 bin 列（低频端）用相邻 bin 线性插值
    std::vector<float> colDb ((size_t) width);
    for (int x = 0; x < width; ++x)
    {
        const auto binPos0 = xToFreq ((float) x) * binsPerHz;
        const auto binPos1 = xToFreq ((float) (x + 1)) * binsPerHz;
        const auto bin0 = (int) std::floor (binPos0);
        const auto bin1 = (int) std::floor (binPos1);

        if (bin1 <= bin0)
        {
            const auto frac = binPos0 - (float) bin0;
            const auto db0 = audioProcessor.getSpectrumMagnitudeDb (bin0);
            const auto db1 = audioProcessor.getSpectrumMagnitudeDb (bin0 + 1);
            colDb[(size_t) x] = db0 + frac * (db1 - db0);
        }
        else
        {
            float peak = -120.0f;
            for (int b = bin0; b <= bin1; ++b)
                peak = jmax (peak, audioProcessor.getSpectrumMagnitudeDb (b));
            colDb[(size_t) x] = peak;
        }
    }

    // 水平平滑（5 列加权平均）：圆滑逐列取峰产生的锯齿顶边
    std::vector<float> smooth ((size_t) width);
    for (int x = 0; x < width; ++x)
    {
        float sum = 0.0f;
        float weightSum = 0.0f;
        for (int k = -2; k <= 2; ++k)
        {
            const auto w = 3.0f - std::abs ((float) k); // 权重 3/2/1
            sum += w * colDb[(size_t) jlimit (0, width - 1, x + k)];
            weightSum += w;
        }
        smooth[(size_t) x] = sum / weightSum;
    }

    // 显示映射：归一化频谱（峰值 ≈ 0 dB）整体上移 spectrumShiftDb——
    // 峰值落在绘图区上部，峰值以下约 54 dB 的动态范围铺满整个绘图区高度
    // （自动范围，与 EQ 曲线的绝对 dB 刻度解耦；频谱经逐列聚合已"连成一片"）
    juce::Path topEdge, filled;
    bool first = true;
    for (int x = 0; x < width; ++x)
    {
        const auto db = jlimit (minDb, maxDb, smooth[(size_t) x] + spectrumShiftDb);
        const auto px = (float) (area.getX() + x);
        const auto py = (float) (area.getY() + dbToY (db));

        if (first)
        {
            topEdge.startNewSubPath (px, py);
            first = false;
        }
        else
        {
            topEdge.lineTo (px, py);
        }
    }

    // x 轴（绘图区底边）与频谱曲线之间的区域：主题色（品牌紫）派生、半透明渐变填充
    filled = topEdge;
    filled.lineTo ((float) area.getRight(), (float) area.getBottom());
    filled.lineTo ((float) area.getX(), (float) area.getBottom());
    filled.closeSubPath();

    g.setGradientFill (juce::ColourGradient (spectrumFillTop, 0.0f, (float) area.getY(),
                                             spectrumFillBottom, 0.0f,
                                             (float) area.getBottom(), false));
    g.fillPath (filled);
    g.setColour (spectrumLine);
    g.strokePath (topEdge, juce::PathStrokeType (1.0f));
}

void ProtoEQPlot::drawCurve (juce::Graphics& g)
{
    juce::Path curve;
    bool first = true;
    for (int col = 0; col < area.getWidth(); ++col)
    {
        // 浮点坐标 + 不钳制：低于可视范围的曲线段自然被裁剪消失，
        // 不会沿底边拉成一条横线（曲线为逐列解析值，本身光滑）
        const auto y = (float) (area.getY() + dbToY (curveDb[(size_t) col]));
        if (first)
        {
            curve.startNewSubPath ((float) (area.getX() + col), y);
            first = false;
        }
        else
        {
            curve.lineTo ((float) (area.getX() + col), y);
        }
    }

    g.setColour (curveColour);
    g.strokePath (curve, juce::PathStrokeType (2.0f));
}

void ProtoEQPlot::drawBands (juce::Graphics& g)
{
    const auto font = juce::Font (10.0f);

    for (const auto& b : bandScreens)
    {
        const auto selected = (b.slot == selectedSlot);
        const auto px = area.getX() + b.x;
        const auto py = area.getY() + b.y;

        // 选中频段的竖直参考线
        if (selected)
        {
            g.setColour (selectionLine);
            g.drawVerticalLine ((int) std::lround (px), (float) area.getY(),
                                (float) area.getBottom());
        }

        // 频段编号（圆点上方）
        g.setColour (axisText);
        g.setFont (font);
        g.drawText (juce::String (b.slot),
                    (int) px - 20, (int) py - 22, 40, 12,
                    juce::Justification::centred);

        // 频点：描边 + 品牌紫填充；选中时放大并加白环
        const auto radius = selected ? selectedRadius : handleRadius;
        const auto circle = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f)
                                .withCentre ({ px, py });
        g.setColour (handleBorder);
        g.fillEllipse (circle.expanded (selected ? 2.0f : 1.5f));
        g.setColour (handleFill);
        g.fillEllipse (circle);
        if (selected)
        {
            g.setColour (selectedRing);
            g.drawEllipse (circle.expanded (2.0f), 1.5f);
        }
    }
}

// ---------------------------------------------------------------------------
// ProtoEQAudioProcessorEditor
// ---------------------------------------------------------------------------

ProtoEQAudioProcessorEditor::ProtoEQAudioProcessorEditor (ProtoEQAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), plot (p)
{
    setOpaque (true);

    titleLabel.setText ("ProtoEQ", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (16.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, titleText);
    addAndMakeVisible (titleLabel);

    hintLabel.setText ("Double-click to add a band (up to 10)  ·  Click a band to edit  ·  Drag to move",
                       juce::dontSendNotification);
    hintLabel.setFont (juce::Font (11.0f));
    hintLabel.setColour (juce::Label::textColourId, labelText);
    hintLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (hintLabel);

    addAndMakeVisible (plot);
    setSize (980, 540);
}

ProtoEQAudioProcessorEditor::~ProtoEQAudioProcessorEditor() = default;

void ProtoEQAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (editorBg);
}

void ProtoEQAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop (34);

    titleLabel.setBounds (header.removeFromLeft (90));
    hintLabel.setBounds (header);

    plot.setBounds (area.reduced (8, 4));
}
