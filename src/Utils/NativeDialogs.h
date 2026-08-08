#pragma once
#include <functional>
#include <JuceHeader.h>

// Native (OS) message boxes backed by JUCE's NativeMessageBox, so each
// platform shows its own native dialog (Windows: native task dialog,
// macOS: NSAlert, Linux: JUCE's own dialog).
//
// JUCE 9 disables modal loops (JUCE_MODAL_LOOPS_PERMITTED = 0), so all
// dialogs are asynchronous: results are delivered via callbacks on the
// message thread. Callbacks must not block; they run on the message thread.
namespace NativeDialogs
{
    enum class Choice { yes, no, cancel };

    // "Yes / No / Cancel" question (e.g. the unsaved-changes prompt).
    // The callback is invoked on the message thread when the dialog closes.
    void showYesNoCancel(const juce::String& title, const juce::String& message,
                         std::function<void(Choice)> callback);

    // Plain warning / info boxes with a single OK button (fire-and-forget).
    void showWarning(const juce::String& title, const juce::String& message);
    void showInfo(const juce::String& title, const juce::String& message);
}
