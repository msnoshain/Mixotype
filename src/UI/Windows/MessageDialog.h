#pragma once
#include <JuceHeader.h>
#include "ChromeWindow.h"

// Custom message dialog (UiDesign.md §8.5 "消息对话框"): a ChromeWindow with a
// wrapped message and OK / Yes-No-Cancel buttons, replacing the OS-native
// message boxes (NativeDialogs) so every popup in the app shares the custom
// chrome.
//
// Fire-and-forget: the dialog owns itself (modal, blocking the other windows
// like the native boxes did) and deletes itself when dismissed; callbacks run
// on the message thread. X / Escape dismiss as Cancel; Enter confirms the
// affirmative button.
class MessageDialog : public ChromeWindow, public juce::KeyListener
{
public:
    enum class Result { cancel = 0, yes = 1, no = 2 };
    enum class Buttons { ok, yesNoCancel };

    // Warning / info with a single OK button (fire-and-forget).
    static void showWarning(const juce::String& title, const juce::String& message);
    static void showInfo(const juce::String& title, const juce::String& message);

    // "Yes / No / Cancel" question; the callback runs on the message thread
    // when the dialog closes (yes / no / cancel — cancel also on X or Escape).
    static void showYesNoCancel(const juce::String& title, const juce::String& message,
                                std::function<void(Result)> callback);

private:
    MessageDialog(const juce::String& title, const juce::String& message,
                  Buttons buttons, std::function<void(Result)> callback);
    ~MessageDialog() override;

    void closeButtonPressed() override;
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override;

    void finish(Result result);

    class Content : public juce::Component
    {
    public:
        Content(MessageDialog& owner, Buttons buttons, const juce::String& message);
        void paint(juce::Graphics& g) override;
        void resized() override;

    private:
        MessageDialog& owner;
        juce::Label messageLabel;
        juce::TextButton okButton;    // "OK" / "Yes" (affirmative, accent-styled)
        juce::TextButton noButton;    // "No"
        juce::TextButton cancelButton; // "Cancel"
    };

    std::function<void(Result)> callback;
    Content content; // declared last: its constructor uses the members above

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MessageDialog)
};
