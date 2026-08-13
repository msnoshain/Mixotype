// The multi-select automation-curve deletion dialog (see the header).
// Shared by the track list rows and the mixer strips, so it lives in its
// own files instead of inside TrackPanel.cpp; every entry point creates it
// through UiHelpers::showTrackContextMenu.
#include "AutomationDeleteWindow.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"

namespace
{
    // Content background of the delete window: elevated colour (UiDesign.md
    // §2.1 --bg-elevated is the dialog/popup layer).
    class DeleteWindowPanel : public juce::Component
    {
    public:
        void paint(juce::Graphics& g) override
        {
            g.fillAll(MixotypeLookAndFeel::elevatedColour);
        }
    };
}

std::vector<AutomationDeleteWindow::ParamRow> AutomationDeleteWindow::buildParamRows(
    int trackId, Engine& engine, const std::vector<juce::String>& paramIds)
{
    std::vector<ParamRow> rows;
    rows.reserve(paramIds.size());
    auto* track = engine.getTrack(trackId);
    for (const auto& id : paramIds)
    {
        juce::String name = id;
        if (track != nullptr)
            name = UiHelpers::translateAutomationParamName(engine, *track, id);
        rows.push_back({id, name});
    }
    return rows;
}

void AutomationDeleteWindow::ParamsModel::paintListBoxItem(int row, juce::Graphics& g,
                                                           int width, int height,
                                                           bool rowIsSelected)
{
    if (rowIsSelected)
    {
        g.setColour(MixotypeLookAndFeel::accentColour.withAlpha(0.3f));
        g.fillRect(0, 0, width, height);
    }
    g.setColour(MixotypeLookAndFeel::textColour);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    g.drawText(rows[row].displayName, 6, 0, width - 12, height,
               juce::Justification::centredLeft);
}

AutomationDeleteWindow::AutomationDeleteWindow(int trackId_, Engine& engine_, ProjectManager& pm,
                                               const std::vector<juce::String>& paramIds,
                                               std::function<void()> onClose)
    : ChromeWindow(juce::translate("Delete Automation Curves"), false),
      trackId(trackId_), engine(engine_), projectManager(pm),
      onCloseCb(std::move(onClose)),
      model(buildParamRows(trackId_, engine_, paramIds))
{
    // Content area is 492px tall: the window is 320x520 total (UiDesign.md
    // §8.5) minus the 26px title bar and 1px borders, so the list must
    // leave room for the button row below it.
    // NOTE: setContentOwned(..., true) resizes the window to the content
    // component's CURRENT size, so the panel must be sized BEFORE it is
    // set (a 0x0 panel would collapse the window); the setSize after
    // setContentOwned is a belt-and-braces override.
    auto* panel = new DeleteWindowPanel();
    panel->setSize(320, 492);

    hint = new juce::Label({}, juce::translate("Select the automation curves to delete:"));
    hint->setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    hint->setJustificationType(juce::Justification::centredLeft);
    hint->setBounds(8, 8, 304, 20);
    panel->addAndMakeVisible(hint);

    listBox.setModel(&model);
    listBox.setMultipleSelectionEnabled(true);
    listBox.setClickingTogglesRowSelection(true);
    listBox.setRowHeight(24);
    listBox.setColour(juce::ListBox::backgroundColourId, MixotypeLookAndFeel::panelColour);
    listBox.setColour(juce::ListBox::textColourId, MixotypeLookAndFeel::textColour);
    listBox.setBounds(8, 32, 304, 410);
    panel->addAndMakeVisible(listBox);

    deleteBtn.setBounds(8, 452, 140, 26);
    deleteBtn.onClick = [this] { deleteSelected(); };
    panel->addAndMakeVisible(deleteBtn);

    closeBtn.setBounds(156, 452, 70, 26);
    closeBtn.onClick = [this] { dismiss(); };
    panel->addAndMakeVisible(closeBtn);

    setContentOwned(panel, true);
    // Re-assert the size after the content is attached (see the note
    // above: resize-to-fit may have adjusted it against the content).
    setSize(320, 520);
    centreWithSize(320, 520);
    setVisible(true);
}

void AutomationDeleteWindow::refreshTexts()
{
    setName(juce::translate("Delete Automation Curves"));
    if (hint != nullptr)
        hint->setText(juce::translate("Select the automation curves to delete:"),
                      juce::dontSendNotification);
    deleteBtn.setButtonText(juce::translate("Delete Selected"));
    closeBtn.setButtonText(juce::translate("Close"));
}

void AutomationDeleteWindow::closeButtonPressed() { dismiss(); }

void AutomationDeleteWindow::deleteSelected()
{
    const auto selected = listBox.getSelectedRows();
    if (selected.isEmpty())
        return;

    // The track may have been deleted while this window was open; its
    // curves are already gone with it, so there is nothing to clear.
    auto* track = engine.getTrack(trackId);
    if (track == nullptr)
    {
        dismiss();
        return;
    }

    ProjectManager::UndoScope scope(projectManager);
    const auto& rows = model.getRows();
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        if (!selected.contains(i))
            continue;
        // Curve data via the audio-thread queue (playback-safe); the
        // enabled/selected state follows on the control side.
        UiHelpers::clearAutomationCurve(engine, trackId, rows[i].paramId);
    }
    dismiss();
}

void AutomationDeleteWindow::dismiss()
{
    if (onCloseCb != nullptr)
    {
        const auto cb = onCloseCb;
        onCloseCb = nullptr;
        // Defer the owner's cleanup (which deletes this window) so this
        // callback can return first.
        juce::MessageManager::callAsync(cb);
    }
    setVisible(false);
}
