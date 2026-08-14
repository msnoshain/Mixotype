#include "TimeAxisModule.h"
#include "../Windows/ChromeWindow.h"
#include "../MixotypeLookAndFeel.h"

namespace
{
    // Fixed control widths (UiDesign.md §6.8 sizes; JUCE Toolbar lays items out adjacent
    // without gaps, so the total module width is what getToolbarItemSizes returns)
    constexpr int comboTimebaseW = 64; // Bars/Time drop-down
    constexpr int comboSmallW = 40;  // numerator/denominator drop-downs
    constexpr int comboSnapW = 84;   // Snap precision drop-down
    constexpr int controlH = 24;     // controls uniformly 24px tall, vertically centred (6px padding top and bottom)
    constexpr int followW = 24;      // Follow square button 1:1
    constexpr int barsItemId = 1;    // timebase combo: bars mode
    constexpr int timeItemId = 2;    // timebase combo: time mode

    // Natural label width: the text at the label's own font plus the label's left/right
    // border. Labels are sized by their content instead of fixed widths — translated texts
    // have different lengths per language, and sizing the box to the text keeps every
    // control packed and left-aligned with no dead gap or truncation (UiDesign.md §6.8).
    int labelWidth(const juce::Label& label)
    {
        return juce::GlyphArrangement::getStringWidthInt(label.getFont(), label.getText())
               + label.getBorderSize().getLeftAndRight();
    }
}

TimeAxisModule::TimeAxisModule(int itemId, Engine& e, ProjectManager& pm,
                               std::function<void(int)> onSnap,
                               std::function<void(bool, bool)> onSnapModes,
                               std::function<void(bool)> onFollow,
                               std::function<bool()> queryFollow,
                               std::function<void(ArrangementView::Timebase)> onTimebase,
                               std::function<ArrangementView::Timebase()> queryTimebase)
    : juce::ToolbarItemComponent(itemId, juce::translate("Time Axis"), false),
      engine(e), projectManager(pm),
      onSnapChanged(std::move(onSnap)),
      onSnapModesChanged(std::move(onSnapModes)),
      onFollowChanged(std::move(onFollow)),
      queryFollowPlayhead(std::move(queryFollow)),
      onTimebaseChanged(std::move(onTimebase)),
      queryTimebase(std::move(queryTimebase))
{
    // Ruler timebase: bars (bar numbers) or time (mm:ss) — the arrangement
    // view's ruler mode, projected back on the timer (§2.4).
    timebaseCombo.addItem(juce::translate("Bars"), barsItemId);
    timebaseCombo.addItem(juce::translate("Time"), timeItemId);
    timebaseCombo.setSelectedId(barsItemId, juce::dontSendNotification);
    timebaseCombo.onChange = [this]
    {
        if (onTimebaseChanged)
            onTimebaseChanged(timebaseCombo.getSelectedId() == timeItemId
                                  ? ArrangementView::Timebase::Time
                                  : ArrangementView::Timebase::Bars);
    };
    addAndMakeVisible(timebaseCombo);
    timebaseLabel.setText(juce::translate("Timebase"), juce::dontSendNotification);
    timebaseLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm, juce::Font::bold)); // prototype .sig-label
    timebaseLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    timebaseLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(timebaseLabel);

    // Time signature - both combos share one handler
    const auto applyTimeSignature = [this]
    {
        ProjectManager::UndoScope scope(projectManager);
        engine.setTimeSignature(sigNumCombo.getSelectedId(), sigDenCombo.getSelectedId());
    };

    for (int num = 1; num <= 16; ++num)
        sigNumCombo.addItem(juce::String(num), num);
    sigNumCombo.setSelectedId(engine.getTimeSignatureNum(), juce::dontSendNotification);
    sigNumCombo.onChange = applyTimeSignature;
    addAndMakeVisible(sigNumCombo);

    const int denIds[] = { 1, 2, 4, 8, 16 };
    for (int den : denIds)
        sigDenCombo.addItem(juce::String(den), den);
    sigDenCombo.setSelectedId(engine.getTimeSignatureDen(), juce::dontSendNotification);
    sigDenCombo.onChange = applyTimeSignature;
    addAndMakeVisible(sigDenCombo);

    sigNumLabel.setText(juce::translate("Time Sig"), juce::dontSendNotification);
    sigNumLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm, juce::Font::bold)); // prototype .sig-label
    sigNumLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    sigNumLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(sigNumLabel);
    sigDenLabel.setText("/", juce::dontSendNotification);
    sigDenLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
    sigDenLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    sigDenLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(sigDenLabel);

    // Snap precision: 1/16 / 1/8 / 1/4 / 1/2 / bar. There is no "<None>"
    // item — turning snapping off is the snap-mode dropdown's job (uncheck
    // every mode). JUCE ComboBox silently drops items with id 0, so ids are
    // the divisors themselves (16/8/4/2/1).
    snapCombo.addItem("1/16", 16);
    snapCombo.addItem("1/8", 8);
    snapCombo.addItem("1/4", 4);
    snapCombo.addItem("1/2", 2);
    snapCombo.addItem(juce::translate("Bar"), 1);
    snapCombo.setSelectedId(4, juce::dontSendNotification); // default: 1/4 (matches the arrangement view)
    snapCombo.onChange = [this]
    {
        if (onSnapChanged)
            onSnapChanged(snapCombo.getSelectedId());
    };
    addAndMakeVisible(snapCombo);
    snapPrecisionLabel.setText(juce::translate("Snap Precision"), juce::dontSendNotification);
    snapPrecisionLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm, juce::Font::bold)); // prototype .snap-label
    snapPrecisionLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    snapPrecisionLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(snapPrecisionLabel);

    // Snap modes (multi-select): which snap targets participate — grid lines
    // (bar/beat at the precision above) and/or audio-clip start/end edges.
    snapModeLabel.setText(juce::translate("Snap Mode"), juce::dontSendNotification);
    snapModeLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm, juce::Font::bold)); // same style as the other group labels
    snapModeLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    snapModeLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(snapModeLabel);
    snapModeCombo.refreshSummary();
    snapModeCombo.onModesChanged = [this](bool grid, bool clips)
    {
        if (onSnapModesChanged)
            onSnapModesChanged(grid, clips);
    };
    addAndMakeVisible(snapModeCombo);

    // Auto-follow toggle: while on, the arrangement view pans to keep the
    // playhead in view during playback.
    followBtn.setClickingTogglesState(true);
    followBtn.setTooltip(juce::translate("Follow Playhead")); // tooltip for the glyph button
    followBtn.onClick = [this]
    {
        if (onFollowChanged) onFollowChanged(followBtn.getToggleState());
    };
    addAndMakeVisible(followBtn);

    startTimerHz(30);
}

TimeAxisModule::~TimeAxisModule() { stopTimer(); }

void TimeAxisModule::FollowButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    // Same state colours as LAF drawToggleButton (surface off / accent on); a glyph
    // instead of text
    auto bounds = getLocalBounds().reduced(2);
    auto base = getToggleState() ? MixotypeLookAndFeel::accentColour
               : down ? MixotypeLookAndFeel::activeColour
               : highlighted ? MixotypeLookAndFeel::hoverColour
                            : MixotypeLookAndFeel::surfaceColour;
    g.setColour(base);
    g.fillRoundedRectangle(bounds.toFloat(), MixotypeLookAndFeel::cornerRadius);
    g.setColour(getToggleState() ? MixotypeLookAndFeel::accentColour
                                 : MixotypeLookAndFeel::borderColour);
    g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), MixotypeLookAndFeel::cornerRadius, 1.0f);

    // "→|" glyph (follow playhead): right-pointing arrow + vertical bar on the right, on
    // an 11×12 canvas; scaled proportionally to 50% of the button height and centred
    juce::Path icon;
    icon.addTriangle(0.0f, 0.0f, 7.0f, 6.0f, 0.0f, 12.0f);
    icon.addRectangle(9.0f, 1.0f, 2.0f, 10.0f);
    const float scale = getHeight() * 0.5f / 12.0f;
    const float iconW = 11.0f * scale;
    const float iconH = 12.0f * scale;
    const float x = (getWidth() - iconW) * 0.5f;
    const float y = (getHeight() - iconH) * 0.5f;

    g.setColour(getToggleState() ? MixotypeLookAndFeel::textOnAccent()
                                 : MixotypeLookAndFeel::textSecondary);
    g.fillPath(icon, juce::AffineTransform::translation(x, y));
}

TimeAxisModule::SnapModeCombo::SnapModeCombo()
{
    // The box text is built from the enabled modes (both on by default).
    refreshSummary();
}

void TimeAxisModule::SnapModeCombo::refreshSummary()
{
    juce::StringArray parts;
    if (gridEnabled)
        parts.add(juce::translate("Grid Lines"));
    if (clipsEnabled)
        parts.add(juce::translate("Audio Clips"));
    setText(parts.isEmpty() ? juce::translate("Off") : parts.joinIntoString(", "),
            juce::dontSendNotification);
}

void TimeAxisModule::SnapModeCombo::showPopup()
{
    if (! isEnabled())
        return;

    // Multi-select popup: ticked items mirror the enabled modes; picking one
    // toggles it and re-opens the popup, so several modes can be switched in
    // a single interaction (outside click / Esc dismisses).
    juce::PopupMenu menu;
    menu.addItem(juce::PopupMenu::Item(juce::translate("Grid Lines")).setID(gridItemId)
                     .setTicked(gridEnabled));
    menu.addItem(juce::PopupMenu::Item(juce::translate("Audio Clips")).setID(clipsItemId)
                     .setTicked(clipsEnabled));
    menu.setLookAndFeel(&getLookAndFeel());
    menu.showMenuAsync(juce::PopupMenu::Options()
                           .withTargetComponent(this)
                           .withMinimumWidth(getWidth()),
                       [safeThis = juce::Component::SafePointer<SnapModeCombo>(this)](int result)
    {
        if (safeThis == nullptr)
            return;
        auto& combo = *safeThis;
        // Clears the internal popup-active flag (the stock callback does the
        // same) — without it the combo would stop opening on later clicks.
        combo.hidePopup();

        if (result == gridItemId)
            combo.gridEnabled = !combo.gridEnabled;
        else if (result == clipsItemId)
            combo.clipsEnabled = !combo.clipsEnabled;
        else
            return; // dismissed (outside click / Esc)

        combo.refreshSummary();
        if (combo.onModesChanged)
            combo.onModesChanged(combo.gridEnabled, combo.clipsEnabled);
        if (auto* parent = combo.getParentComponent())
            parent->resized(); // the summary text changed width — re-lay out the toolbar

        // Re-open the popup (asynchronously — the previous menu's modal state
        // is still unwinding inside this callback) for the next toggle.
        juce::MessageManager::callAsync([safeThis]
        {
            if (safeThis != nullptr)
                safeThis->showPopup();
        });
    });
}

void TimeAxisModule::refreshTexts()
{
    timebaseLabel.setText(juce::translate("Timebase"), juce::dontSendNotification);
    sigNumLabel.setText(juce::translate("Time Sig"), juce::dontSendNotification);
    snapPrecisionLabel.setText(juce::translate("Snap Precision"), juce::dontSendNotification);
    snapModeLabel.setText(juce::translate("Snap Mode"), juce::dontSendNotification);
    followBtn.setTooltip(juce::translate("Follow Playhead"));

    // Combo items are added once in the constructor, so a language switch
    // must rebuild them. clear() drops the selection, so the snap choice is
    // restored explicitly (the timebase/time-sig combos are re-asserted by
    // the 30 Hz sync anyway).
    const int snapId = snapCombo.getSelectedId();
    timebaseCombo.clear(juce::dontSendNotification);
    timebaseCombo.addItem(juce::translate("Bars"), barsItemId);
    timebaseCombo.addItem(juce::translate("Time"), timeItemId);
    snapCombo.clear(juce::dontSendNotification);
    snapCombo.addItem("1/16", 16);
    snapCombo.addItem("1/8", 8);
    snapCombo.addItem("1/4", 4);
    snapCombo.addItem("1/2", 2);
    snapCombo.addItem(juce::translate("Bar"), 1);
    snapCombo.setSelectedId(snapId, juce::dontSendNotification);
    snapModeCombo.refreshSummary(); // translated mode names — width changes too

    // The label widths follow the translated texts, so the module's total
    // width (and the toolbar layout) changed — ask the toolbar to re-query
    // the item sizes (Toolbar::resized re-runs the layout).
    if (auto* parent = getParentComponent())
        parent->resized();
}

bool TimeAxisModule::getToolbarItemSizes(int, bool, int& preferredSize, int& minSize, int& maxSize)
{
    // Not compressible or stretchable: the module takes exactly the width its
    // contents need. The width is re-computed from the current label texts,
    // so a language switch changes it — the toolbar re-queries on resized().
    preferredSize = currentModuleWidth();
    minSize = currentModuleWidth();
    maxSize = currentModuleWidth();
    return true;
}

void TimeAxisModule::paintButtonArea(juce::Graphics&, int, int, bool, bool)
{
    // All module visuals come from the inner child controls; nothing is drawn here (the
    // Graphics is already clipped/translated to the content area, so it can simply be
    // skipped).
}

void TimeAxisModule::contentAreaChanged(const juce::Rectangle<int>&)
{
    // Layout is based on the full module area (pixel-consistent with the old ToolBar); the
    // content area's 8% inset only affects paintButtonArea's clipping, and this module
    // draws nothing there.
    auto r2 = getLocalBounds();
    const auto ctrlRect = [&](int width)
    {
        auto rect = r2.removeFromLeft(width);
        rect.setY((getHeight() - controlH) / 2);
        rect.setHeight(controlH);
        return rect;
    };

    // Timebase | Time Sig | Snap Precision | Snap Mode | Follow — labels
    // take their natural width (text + border), so every group hugs the left
    // with no dead gap; groups are separated by --space-6 (UiDesign.md §6.8).
    timebaseLabel.setBounds(r2.removeFromLeft(labelWidth(timebaseLabel))); // "Timebase" (scales with the enlarged font sizes)
    timebaseCombo.setBounds(ctrlRect(comboTimebaseW));
    r2.removeFromLeft(MixotypeLookAndFeel::space6);
    sigNumLabel.setBounds(r2.removeFromLeft(labelWidth(sigNumLabel))); // "Time Sig" (scales with the enlarged font sizes)
    sigNumCombo.setBounds(ctrlRect(comboSmallW));                      // prototype .sig-select 36px
    sigDenLabel.setBounds(r2.removeFromLeft(labelWidth(sigDenLabel)));
    sigDenCombo.setBounds(ctrlRect(comboSmallW));
    r2.removeFromLeft(MixotypeLookAndFeel::space6);
    snapPrecisionLabel.setBounds(r2.removeFromLeft(labelWidth(snapPrecisionLabel))); // "Snap Precision" (scales with the enlarged font sizes)
    snapCombo.setBounds(ctrlRect(comboSnapW));
    r2.removeFromLeft(MixotypeLookAndFeel::space6);
    snapModeLabel.setBounds(r2.removeFromLeft(labelWidth(snapModeLabel))); // "Snap Mode" (scales with the enlarged font sizes)
    snapModeCombo.setBounds(ctrlRect(snapModeComboWidth()));
    r2.removeFromLeft(MixotypeLookAndFeel::space6);
    followBtn.setBounds(ctrlRect(followW)); // square (1:1)
}

int TimeAxisModule::snapModeComboWidth() const
{
    // The snap-mode box width follows its summary text (the translated mode
    // names, joined) — the same natural-width rule as the labels — plus the
    // arrow zone and a small padding, so the chevron never overlaps the text.
    return juce::GlyphArrangement::getStringWidthInt(
               MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase),
               snapModeCombo.getText())
           + 22;
}

int TimeAxisModule::currentModuleWidth() const
{
    return labelWidth(timebaseLabel) + comboTimebaseW
           + MixotypeLookAndFeel::space6
           + labelWidth(sigNumLabel) + comboSmallW + labelWidth(sigDenLabel) + comboSmallW
           + MixotypeLookAndFeel::space6
           + labelWidth(snapPrecisionLabel) + comboSnapW
           + MixotypeLookAndFeel::space6
           + labelWidth(snapModeLabel) + snapModeComboWidth()
           + MixotypeLookAndFeel::space6
           + followW;
}

void TimeAxisModule::timerCallback()
{
    // Skip the per-tick sync while a window drag runs in the message loop:
    // this tick work is what made OS-driven window drags stutter.
    if (ChromeWindow::isAnyWindowBeingDragged())
        return;

    sigNumCombo.setSelectedId(engine.getTimeSignatureNum(), juce::dontSendNotification);
    sigDenCombo.setSelectedId(engine.getTimeSignatureDen(), juce::dontSendNotification);

    if (queryFollowPlayhead)
        followBtn.setToggleState(queryFollowPlayhead(), juce::dontSendNotification);

    if (queryTimebase)
        timebaseCombo.setSelectedId(queryTimebase() == ArrangementView::Timebase::Time
                                        ? timeItemId : barsItemId, juce::dontSendNotification);
}
