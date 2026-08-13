#include "StartupWindow.h"
#include "../MixotypeLookAndFeel.h"

StartupWindow::StartupWindow()
    : DocumentWindow(juce::translate("Mixotype - Starting..."),
                     MixotypeLookAndFeel::panelColour,
                     juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar(true);
    setResizable(false, false);

    console.setReadOnly(true);
    console.setMultiLine(true);
    console.setScrollbarsShown(true);
    console.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase)); // embedded monospace font
    console.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xFF101018));
    console.setColour(juce::TextEditor::textColourId, MixotypeLookAndFeel::textColour);
    console.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    console.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    setContentNonOwned(&console, false);

    setSize(560, 340);
    centreWithSize(560, 340);
    setVisible(true);
    console.grabKeyboardFocus();
}

StartupWindow::~StartupWindow() = default;

void StartupWindow::log(const juce::String& line)
{
    console.moveCaretToEnd();
    console.insertTextAtCaret(line + "\n");
    console.moveCaretToEnd();
}

void StartupWindow::closeButtonPressed()
{
    if (onAborted != nullptr)
        onAborted();
}
