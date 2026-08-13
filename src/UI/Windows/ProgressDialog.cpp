#include "ProgressDialog.h"
#include "../MixotypeLookAndFeel.h"

//==============================================================================
// Content (sits below the title bar): the status line on top, the progress
// bar underneath (elevated dialog background, UiDesign.md §8.5).

ProgressDialog::Content::Content(bool cancellable)
    : progressBar(progressValue)
{
    statusLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    statusLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textColour);
    statusLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(statusLabel);

    progressBar.setTextToDisplay({}); // the status label carries the text
    progressBar.setStyle(juce::ProgressBar::Style::linear);
    addAndMakeVisible(progressBar);

    if (cancellable)
    {
        // Cancel: latch the flag polled by the worker thread (requestCancel),
        // then disable the button — one click is enough, the operation aborts
        // within a block. The status line switches to "Cancelling..." so the
        // user sees the request was registered.
        cancelButton.onClick = [this]
        {
            requestCancel();
            cancelButton.setEnabled(false);
            setStatusText(juce::translate("Cancelling..."));
        };
        addAndMakeVisible(cancelButton);
    }
}

void ProgressDialog::Content::setStatusText(const juce::String& text)
{
    if (statusLabel.getText() != text)
        statusLabel.setText(text, juce::dontSendNotification);
}

void ProgressDialog::Content::setProgress(double value)
{
    progressValue = juce::jlimit(0.0, 1.0, value);
    // No repaint here: the ProgressBar watches progressValue on its own
    // 30 ms timer and redraws itself when it changes.
}

void ProgressDialog::Content::paint(juce::Graphics& g)
{
    // Dialog content on the elevated background (same as the message dialog)
    g.fillAll(MixotypeLookAndFeel::elevatedColour);
}

void ProgressDialog::Content::resized()
{
    const auto area = getLocalBounds().reduced(MixotypeLookAndFeel::space5);
    statusLabel.setBounds(area.getX(), area.getY(), area.getWidth(), statusLabelHeight);
    progressBar.setBounds(area.getX(), area.getY() + statusLabelHeight + MixotypeLookAndFeel::space2,
                          area.getWidth(), progressBarHeight);
    if (cancelButton.isVisible())
        cancelButton.setBounds(area.getRight() - cancelButtonWidth,
                               progressBar.getBottom() + MixotypeLookAndFeel::space2,
                               cancelButtonWidth, cancelButtonHeight);
}

//==============================================================================
// Dialog

juce::Component::SafePointer<ProgressDialog> ProgressDialog::current;
std::atomic<bool> ProgressDialog::cancelRequested{false};

void ProgressDialog::show(const juce::String& title, const juce::String& text, bool cancellable)
{
    // Message thread only. The dialog is a singleton: re-showing the same
    // title keeps the open window, a different title replaces it. A fresh
    // window starts with a clean cancel flag — a stale cancellation from a
    // previous operation must never kill the next one.
    if (current != nullptr)
    {
        if (current->getName() == title)
            return;
        dismiss();
    }
    cancelRequested = false;
    current = new ProgressDialog(title, text, cancellable);
}

void ProgressDialog::update(const juce::String& title, const juce::String& text, double progress)
{
    if (current != nullptr && current->getName() == title)
    {
        current->content.setStatusText(text);
        current->content.setProgress(progress);
    }
}

void ProgressDialog::dismiss(const juce::String& title)
{
    if (current == nullptr)
        return;
    // With a title, only close the matching window: the plugin-load controller
    // must never dismiss the export window (it polls every 250 ms).
    if (title.isNotEmpty() && current->getName() != title)
        return;

    // The window is gone, so no operation is polling the flag any more.
    cancelRequested = false;
    // Clear the pointer first: exitModalState runs the modal callback, which
    // deletes the window; the guard keeps dismiss() re-entrant.
    auto* dialog = current.getComponent();
    current = nullptr;
    if (dialog->isCurrentlyModal())
        dialog->exitModalState(0);
    else
        delete dialog;
}

void ProgressDialog::requestCancel()
{
    cancelRequested = true;
}

bool ProgressDialog::isCancelRequested()
{
    return cancelRequested.load();
}

ProgressDialog::ProgressDialog(const juce::String& title, const juce::String& text, bool cancellable)
    : ChromeWindowBase(title, MixotypeLookAndFeel::backgroundColour, 0), // no close button: the operation owns the lifetime
      content(cancellable)
{
    setTitleBarHeight(titleBarHeight);
    setResizable(false, false);
    setContentNonOwned(&content, true);
    content.setStatusText(text);
    // The cancellable variant (export) adds a Cancel button row below the bar.
    const int height = cancellable ? 136 : 104;
    setSize(360, height);
    centreWithSize(360, height);
    setVisible(true);

    // Modal: blocks the other windows (the operation must not be interrupted);
    // the window deletes itself when dismiss() ends the modal state.
    enterModalState(true, juce::ModalCallbackFunction::create([this](int) { delete this; }));
}

ProgressDialog::~ProgressDialog() = default;
