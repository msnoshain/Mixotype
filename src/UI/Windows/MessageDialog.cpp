#include "MessageDialog.h"
#include "../MixotypeLookAndFeel.h"

namespace
{
    // Dialog layout (UiDesign.md §8.5 消息对话框): 20px panel padding
    // (--space-5), 22px per message line (15px font, 1.5× line spacing),
    // 34px button row at the bottom.
    constexpr int buttonHeight = 28;
    constexpr int buttonWidth = 84;
    constexpr int messageLineHeight = 22;
    constexpr int messageMaxLines = 12; // cap the window height for very long messages

    // Wraps the message at word boundaries to fit the given width, preserving
    // embedded newlines as hard line breaks (message texts can carry a path
    // or an error detail on its own line).
    juce::StringArray wrapMessage(const juce::String& text, int width)
    {
        juce::StringArray lines;
        const auto font = MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase);

        for (auto& line : juce::StringArray::fromTokens(text, "\n", ""))
        {
            if (line.isEmpty())
            {
                lines.add({});
                continue;
            }
            juce::String current;
            for (auto& word : juce::StringArray::fromTokens(line, " ", ""))
            {
                const juce::String candidate = current.isEmpty() ? word : current + " " + word;
                if (! current.isEmpty() && juce::GlyphArrangement::getStringWidth(font, candidate) > width)
                {
                    lines.add(current);
                    current = word;
                }
                else
                {
                    current = candidate;
                }
            }
            lines.add(current);
        }
        return lines;
    }

    // Accent-styled affirmative button (the same trick as the welcome-page
    // New Project button, UiDesign.md §8.7): permanently in the "on" state so
    // drawButtonBackground paints it with the accent colour.
    void styleAffirmative(juce::TextButton& button)
    {
        button.setToggleState(true, juce::dontSendNotification);
        button.setClickingTogglesState(false);
    }
}

//==============================================================================
// Content (sits below the title bar): the wrapped message on top, the buttons
// bottom-right ([No] [Cancel] [Yes] — affirmative rightmost, like the other
// dialogs' Cancel-then-primary layout).

MessageDialog::Content::Content(MessageDialog& ownerRef, Buttons buttons,
                                const juce::String& message)
    : owner(ownerRef)
{
    messageLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    messageLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textColour);
    messageLabel.setJustificationType(juce::Justification::centredLeft);
    messageLabel.setText(message, juce::dontSendNotification);
    addAndMakeVisible(messageLabel);

    if (buttons == Buttons::ok)
    {
        okButton.setButtonText(juce::translate("OK"));
        okButton.onClick = [this] { owner.finish(Result::yes); };
        styleAffirmative(okButton);
        addAndMakeVisible(okButton);
    }
    else
    {
        noButton.setButtonText(juce::translate("No"));
        noButton.onClick = [this] { owner.finish(Result::no); };
        addAndMakeVisible(noButton);

        cancelButton.setButtonText(juce::translate("Cancel"));
        cancelButton.onClick = [this] { owner.finish(Result::cancel); };
        addAndMakeVisible(cancelButton);

        okButton.setButtonText(juce::translate("Yes"));
        okButton.onClick = [this] { owner.finish(Result::yes); };
        styleAffirmative(okButton);
        addAndMakeVisible(okButton);
    }
}

void MessageDialog::Content::paint(juce::Graphics& g)
{
    // Dialog content on the elevated background (UiDesign.md §2.1 --bg-elevated:
    // popups / dialogs)
    g.fillAll(MixotypeLookAndFeel::elevatedColour);
}

void MessageDialog::Content::resized()
{
    const auto area = getLocalBounds().reduced(MixotypeLookAndFeel::space5);
    messageLabel.setBounds(area.getX(), area.getY(), area.getWidth(),
                           area.getBottom() - buttonHeight - MixotypeLookAndFeel::space2 - area.getY());
    const int buttonY = area.getBottom() - buttonHeight;

    if (cancelButton.isVisible()) // Yes / No / Cancel layout
    {
        noButton.setBounds(area.getRight() - 3 * buttonWidth - 2 * MixotypeLookAndFeel::space2,
                           buttonY, buttonWidth, buttonHeight);
        cancelButton.setBounds(area.getRight() - 2 * buttonWidth - MixotypeLookAndFeel::space2,
                               buttonY, buttonWidth, buttonHeight);
    }
    okButton.setBounds(area.getRight() - buttonWidth, buttonY, buttonWidth, buttonHeight);
}

//==============================================================================
// Dialog

void MessageDialog::showWarning(const juce::String& title, const juce::String& message)
{
    new MessageDialog(title, message, Buttons::ok, nullptr);
}

void MessageDialog::showInfo(const juce::String& title, const juce::String& message)
{
    new MessageDialog(title, message, Buttons::ok, nullptr);
}

void MessageDialog::showYesNoCancel(const juce::String& title, const juce::String& message,
                                    std::function<void(Result)> callback)
{
    new MessageDialog(title, message, Buttons::yesNoCancel, std::move(callback));
}

MessageDialog::MessageDialog(const juce::String& title, const juce::String& message,
                             Buttons buttons, std::function<void(Result)> cb)
    : ChromeWindow(title, false),
      callback(std::move(cb)),
      content(*this, buttons, message)
{
    setContentNonOwned(&content, true);
    setResizable(false, false);

    // Size from the wrapped message: fixed width, height grows with the text
    // (capped so very long messages clip instead of towering over the screen).
    const int width = (buttons == Buttons::yesNoCancel) ? 440 : 400;
    const auto lines = wrapMessage(message, width - 2 * MixotypeLookAndFeel::space5);
    const int lineCount = juce::jmin((int) lines.size(), messageMaxLines);
    const int height = 26 + 2 * MixotypeLookAndFeel::space5
                       + lineCount * messageLineHeight + MixotypeLookAndFeel::space2 + buttonHeight;

    setSize(width, height);
    centreWithSize(width, height);
    addKeyListener(this);
    setVisible(true);

    // Modal: blocks the other windows like the native boxes did; the window
    // deletes itself when the modal state ends (the JUCE DialogWindow idiom).
    enterModalState(true, juce::ModalCallbackFunction::create(
        [this](int result)
        {
            if (callback != nullptr)
                callback(static_cast<Result>(result));
            delete this;
        }));
}

MessageDialog::~MessageDialog()
{
    removeKeyListener(this);
}

void MessageDialog::closeButtonPressed()
{
    finish(Result::cancel);
}

bool MessageDialog::keyPressed(const juce::KeyPress& key, juce::Component*)
{
    if (key == juce::KeyPress::escapeKey)
    {
        finish(Result::cancel);
        return true;
    }
    if (key == juce::KeyPress::returnKey)
    {
        finish(Result::yes); // affirmative (OK / Yes)
        return true;
    }
    return false;
}

void MessageDialog::finish(Result result)
{
    // exitModalState runs the modal callback (user callback + self-delete);
    // guard against double dismissal (e.g. Enter + click in the same frame).
    if (isCurrentlyModal())
        exitModalState(static_cast<int>(result));
}
