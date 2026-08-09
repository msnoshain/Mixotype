#include "TransportBar.h"
#include "../Windows/ChromeWindow.h"
#include "../MixotypeLookAndFeel.h"

//==============================================================================
// TransportButton: self-drawn Path icons (design language §7.1 icons and vector elements)

juce::Path TransportBar::TransportButton::makeIcon(Icon type)
{
    juce::Path p;
    switch (type)
    {
        case Icon::Play:   // right-pointing triangle (viewBox 10×12)
            p.addTriangle(0.0f, 0.0f, 10.0f, 6.0f, 0.0f, 12.0f);
            break;
        case Icon::Pause:  // two vertical bars (viewBox 10×12)
            p.addRectangle(0.0f, 0.0f, 3.0f, 12.0f);
            p.addRectangle(7.0f, 0.0f, 3.0f, 12.0f);
            break;
        case Icon::Stop:   // square (viewBox 10×10)
            p.addRectangle(0.0f, 0.0f, 10.0f, 10.0f);
            break;
        case Icon::Loop:   // circular arrow: clockwise 270° arc from the top + arrowhead at the gap
            p.addArc(1.0f, 1.0f, 10.0f, 10.0f,
                     -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::pi, true);
            p.addTriangle(1.0f, 4.0f, 1.0f, 8.0f, 4.0f, 6.0f);
            break;
    }
    return p;
}

void TransportBar::TransportButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto& lf = getLookAndFeel();
    lf.drawButtonBackground(g, *this,
                            findColour(getToggleState() ? TextButton::buttonOnColourId
                                                        : TextButton::buttonColourId),
                            highlighted, down);

    // Icon-only button: the icon canvas is 10×12 (10×10 for Stop/Loop), scaled
    // proportionally to 50% of the button height and centred; the Loop arc stroke
    // width scales with it (1.5 base)
    const auto icon = makeIcon(iconType);
    const float scale = getHeight() * 0.5f / 12.0f;
    const float iconW = 10.0f * scale;
    const float iconH = 12.0f * scale;
    const float x = (getWidth() - iconW) * 0.5f;
    const float y = (getHeight() - iconH) * 0.5f;

    g.setColour(findColour(getToggleState() ? TextButton::textColourOnId
                                            : TextButton::textColourOffId));
    if (iconType == Icon::Loop)
    {
        // the circular arrow is drawn as a stroke (stroke-width 1.5, per the prototype svg)
        g.strokePath(icon, juce::PathStrokeType(1.5f * scale), juce::AffineTransform::translation(x, y));
    }
    else
    {
        g.fillPath(icon, juce::AffineTransform::translation(x, y));
    }
}

TransportBar::TransportBar(Engine& e, ProjectManager& pm)
    : engine(e), projectManager(pm), bpmSpinBox(e, pm)
{
    // Icon-only buttons: the tooltip explains the function on hover
    playBtn.setTooltip("Play");
    addAndMakeVisible(playBtn);
    playBtn.onClick = [this] { engine.play(); };

    stopBtn.setTooltip("Stop");
    addAndMakeVisible(stopBtn);
    stopBtn.onClick = [this] { engine.stop(); };

    pauseBtn.setTooltip("Pause");
    addAndMakeVisible(pauseBtn);
    pauseBtn.onClick = [this] { engine.pause(); };

    loopBtn.setTooltip("Loop");
    loopBtn.setClickingTogglesState(true);
    loopBtn.onClick = [this]
    {
        ProjectManager::UndoScope scope(projectManager);
        engine.setLoopEnabled(loopBtn.getToggleState());
    };
    addAndMakeVisible(loopBtn);

    addAndMakeVisible(bpmSpinBox);

    bpmLabel.setText("BPM", juce::dontSendNotification);
    bpmLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm, juce::Font::bold)); // prototype .bpm-label
    bpmLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    bpmLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(bpmLabel);

    positionLabel.setText("00:00.000", juce::dontSendNotification);
    positionLabel.setJustificationType(juce::Justification::centredRight);
    positionLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::headerFontSize, juce::Font::bold)); // prototype .position-value 16px 700
    // Double-click the position to jump to a typed time; the Label owns its
    // editor, and onTextChange fires when the user commits the edit.
    positionLabel.setEditable(false, true, false);
    positionLabel.onTextChange = [this]
    {
        applyPositionText(positionLabel.getText());
    };
    addAndMakeVisible(positionLabel);

    startTimerHz(30);
}

TransportBar::~TransportBar() { stopTimer(); }

void TransportBar::paint(juce::Graphics& g)
{
    // Transport bar (prototype .transport-bar): slightly brightened panel colour
    // (transportBarColour token) with 1px --border-default borders at top and bottom,
    // visually separating it from the mixer area above (UiDesign.md §6.9)
    g.fillAll(MixotypeLookAndFeel::transportBarColour);
    g.setColour(MixotypeLookAndFeel::borderColour);
    g.fillRect(0, 0, getWidth(), 1);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);
}

void TransportBar::resized()
{
    // Transport controls on a single row, horizontally centred; the timeline
    // settings live in the ToolBar (UiDesign.md §6.8).
    // Group gap 24px (--space-6), control gap 8px (--space-2).
    // Play buttons are square (bar height 52 minus 10px margins top and bottom);
    // the BPM composite control and the position display fill the full bar height
    // (the step arrows grow with the height; the 58×20 text box stays vertically centred).
    constexpr int groupGap = MixotypeLookAndFeel::space6;
    constexpr int controlGap = MixotypeLookAndFeel::space2;
    constexpr int transportBtnSize = 32;    // square button (enlarged prototype .transport-btn)
    constexpr int bpmLabelW = 40;           // full width of 14px Bold "BPM" (34px truncated with an ellipsis)
    constexpr int bpmSpinBoxW = BpmSpinBox::textWidth + BpmSpinBox::arrowWidth;
    constexpr int positionW = 160;

    // total width = play buttons + BPM group + position display
    const int totalW =
        transportBtnSize * 4 + controlGap * 3 + groupGap
        + bpmLabelW + bpmSpinBoxW + groupGap + positionW;

    auto r1 = getLocalBounds().withSizeKeepingCentre(totalW, getHeight());

    const auto controlRect = [&](int width)
    {
        auto rect = r1.removeFromLeft(width);
        rect.setY((getHeight() - transportBtnSize) / 2);
        rect.setHeight(transportBtnSize);
        r1.removeFromLeft(controlGap);
        return rect;
    };
    playBtn.setBounds(controlRect(transportBtnSize));
    pauseBtn.setBounds(controlRect(transportBtnSize));
    stopBtn.setBounds(controlRect(transportBtnSize));
    loopBtn.setBounds(controlRect(transportBtnSize));
    r1.removeFromLeft(groupGap);

    // BPM group: label + combined value/arrow control (BpmSpinBox is a compact box, vertically centred)
    bpmLabel.setBounds(r1.removeFromLeft(bpmLabelW));
    const auto spinBoxRect = r1.removeFromLeft(bpmSpinBoxW);
    bpmSpinBox.setBounds(spinBoxRect.withY((getHeight() - BpmSpinBox::preferredHeight) / 2)
                                      .withHeight(BpmSpinBox::preferredHeight));

    positionLabel.setBounds(r1.removeFromRight(positionW));
}

void TransportBar::timerCallback()
{
    // Skip the per-tick sync while a window drag runs in the message loop:
    // this tick work is what made OS-driven window drags stutter.
    if (ChromeWindow::isAnyWindowBeingDragged())
        return;

    const auto pos = engine.getPosition();
    const double sampleRate = engine.getEffectiveSampleRate();
    const double seconds = pos / sampleRate;
    const int mins = static_cast<int>(seconds / 60.0);
    const int secs = static_cast<int>(seconds) % 60;
    const int ms = static_cast<int>((seconds - static_cast<int>(seconds)) * 1000.0);
    // Don't fight the user while they are editing the position manually
    if (!positionLabel.isBeingEdited())
        positionLabel.setText(juce::String::formatted("%02d:%02d.%03d", mins, secs, ms),
                              juce::dontSendNotification);

    bpmSpinBox.setValue(engine.getBPM(), juce::dontSendNotification);
    loopBtn.setToggleState(engine.isLoopEnabled(), juce::dontSendNotification);
    // Only Pause reflects the playing state (Play is a command button, not a
    // toggle - showing both pressed would read as a broken pair).
    pauseBtn.setToggleState(engine.isPlaying(), juce::dontSendNotification);
}

//==============================================================================
// BpmSpinBox: numeric text editor + up/down arrows on the right (merged from the
// former IncDecButtons slider)

TransportBar::BpmSpinBox::BpmSpinBox(Engine& e, ProjectManager& pm) : engine(e), projectManager(pm)
{
    addAndMakeVisible(textEditor);
    // Bare text look: transparent background, no border or focus ring (the
    // self-drawn arrow column gives the control its visual identity)
    textEditor.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontLg, juce::Font::bold));
    textEditor.setColour(juce::TextEditor::textColourId, MixotypeLookAndFeel::textColour);
    textEditor.setColour(juce::CaretComponent::caretColourId, MixotypeLookAndFeel::textColour);
    textEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    textEditor.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    textEditor.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    textEditor.setJustification(juce::Justification::centred);
    textEditor.setText(juce::String(engine.getBPM(), 1), juce::dontSendNotification);
    // Enter commits; Esc discards the edit (blur does not commit - the 30 Hz
    // timer sync will revert to the engine's current value)
    textEditor.onReturnKey = [this] { commitText(); };
    textEditor.onEscapeKey = [this]
    {
        textEditor.setText(juce::String(engine.getBPM(), 1), juce::dontSendNotification);
    };
}

void TransportBar::BpmSpinBox::paint(juce::Graphics& g)
{
    // One unified control: surface background + border (same structure as ComboBox);
    // the 14px arrow column on the right holds the up/down chevrons (hover half
    // highlighted + thin divider line)
    const auto bounds = getLocalBounds();

    g.setColour(MixotypeLookAndFeel::surfaceColour);
    g.fillRoundedRectangle(bounds.toFloat(), MixotypeLookAndFeel::cornerRadius);
    // hover highlight covers only the upper/lower half of the arrow column
    if (hoverUp)   { g.setColour(MixotypeLookAndFeel::hoverColour); g.fillRect(textWidth, 0, arrowWidth, getHeight() / 2); }
    if (hoverDown) { g.setColour(MixotypeLookAndFeel::hoverColour); g.fillRect(textWidth, getHeight() / 2, arrowWidth, getHeight() / 2); }
    g.setColour(MixotypeLookAndFeel::borderColour);
    g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f, 0.5f), MixotypeLookAndFeel::cornerRadius, 1.0f);

    // text/arrow divider + up/down arrow divider (the latter stays inside the
    // arrow column, not crossing the text)
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(textWidth, 0, 1, getHeight());
    g.fillRect(textWidth, getHeight() / 2, arrowWidth, 1);

    // up/down chevrons (6×4, same structure as the ComboBox arrow), each centred in its half
    g.setColour(MixotypeLookAndFeel::textSecondary);
    const auto upZone = juce::Rectangle<int>(textWidth, 0, arrowWidth, getHeight() / 2);
    juce::Path upChevron;
    upChevron.startNewSubPath((float) upZone.getX() + 3.0f, (float) upZone.getCentreY() + 1.0f);
    upChevron.lineTo((float) upZone.getCentreX(), (float) upZone.getCentreY() - 2.0f);
    upChevron.lineTo((float) upZone.getRight() - 3.0f, (float) upZone.getCentreY() + 1.0f);
    g.strokePath(upChevron, juce::PathStrokeType(1.5f));

    const auto downZone = juce::Rectangle<int>(textWidth, getHeight() / 2, arrowWidth, getHeight() / 2);
    juce::Path downChevron;
    downChevron.startNewSubPath((float) downZone.getX() + 3.0f, (float) downZone.getCentreY() - 1.0f);
    downChevron.lineTo((float) downZone.getCentreX(), (float) downZone.getCentreY() + 2.0f);
    downChevron.lineTo((float) downZone.getRight() - 3.0f, (float) downZone.getCentreY() - 1.0f);
    g.strokePath(downChevron, juce::PathStrokeType(1.5f));
}

void TransportBar::BpmSpinBox::resized()
{
    // text editor fills the control, inset by the 1px border (transparent and
    // borderless itself; the frame is drawn in paint)
    textEditor.setBounds(1, 1, textWidth - 2, getHeight() - 2);
}

void TransportBar::BpmSpinBox::mouseMove(const juce::MouseEvent& e)
{
    const bool overArrows = e.x >= textWidth;
    const bool up = overArrows && e.y < getHeight() / 2;
    const bool down = overArrows && e.y >= getHeight() / 2;
    if (up != hoverUp || down != hoverDown)
    {
        hoverUp = up;
        hoverDown = down;
        repaint();
    }
}

void TransportBar::BpmSpinBox::mouseExit(const juce::MouseEvent&)
{
    if (hoverUp || hoverDown)
    {
        hoverUp = hoverDown = false;
        repaint();
    }
}

void TransportBar::BpmSpinBox::mouseDown(const juce::MouseEvent& e)
{
    if (e.x < textWidth)
        return; // the text area is handled by the TextEditor
    stepBpm(e.y < getHeight() / 2 ? 1.0 : -1.0);
}

void TransportBar::BpmSpinBox::setValue(double bpm, juce::NotificationType notify)
{
    // don't overwrite user input while editing (the timer sync takes over once focus is lost)
    if (! textEditor.hasKeyboardFocus(false))
        textEditor.setText(juce::String(bpm, 1), notify);
}

void TransportBar::BpmSpinBox::commitText()
{
    const auto text = textEditor.getText().trim();
    if (text.isEmpty() || ! text.containsOnly("0123456789."))
    {
        // invalid input reverts to the current value
        textEditor.setText(juce::String(engine.getBPM(), 1), juce::dontSendNotification);
        return;
    }
    const double value = juce::jlimit(20.0, 999.0, text.getDoubleValue());
    if (value == engine.getBPM())
    {
        textEditor.setText(juce::String(value, 1), juce::dontSendNotification);
        return;
    }
    ProjectManager::UndoScope scope(projectManager);
    engine.setBPM(value);
    textEditor.setText(juce::String(value, 1), juce::dontSendNotification);
}

void TransportBar::BpmSpinBox::stepBpm(double delta)
{
    ProjectManager::UndoScope scope(projectManager);
    const double value = juce::jlimit(20.0, 999.0, engine.getBPM() + delta);
    engine.setBPM(value);
    textEditor.setText(juce::String(value, 1), juce::dontSendNotification);
}

//==============================================================================
// Position editing

void TransportBar::applyPositionText(const juce::String& text)
{
    const auto trimmed = text.trim();
    if (trimmed.isEmpty())
        return;

    double seconds = 0.0;
    if (trimmed.contains(":"))
    {
        // hh:mm:ss(.mmm) or mm:ss(.mmm): every field must be numeric, or the
        // whole entry is rejected (a failed parse would otherwise jump to 0).
        const auto parts = juce::StringArray::fromTokens(trimmed, ":", "");
        bool numeric = parts.size() == 2 || parts.size() == 3;
        for (const auto& part : parts)
            numeric = numeric && part.containsOnly("0123456789.");
        if (!numeric)
            return;

        if (parts.size() == 2)
            seconds = parts[0].getDoubleValue() * 60.0 + parts[1].getDoubleValue();
        else
            seconds = parts[0].getDoubleValue() * 3600.0 + parts[1].getDoubleValue() * 60.0
                      + parts[2].getDoubleValue();
    }
    else
    {
        if (!trimmed.containsOnly("0123456789."))
            return;
        seconds = trimmed.getDoubleValue();
    }

    if (seconds < 0.0)
        return;

    const double sampleRate = engine.getEffectiveSampleRate();
    engine.setPosition((juce::int64) (seconds * sampleRate));
}
