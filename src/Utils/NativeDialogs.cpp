#include "NativeDialogs.h"
#include "../Utils/AppLogger.h"

namespace NativeDialogs
{
void showYesNoCancel(const juce::String& title, const juce::String& message,
                     std::function<void(Choice)> callback)
{
    // NativeMessageBox delivers 0 = cancel, 1 = yes, 2 = no.
    juce::NativeMessageBox::showYesNoCancelBox(
        juce::MessageBoxIconType::WarningIcon, title, message, nullptr,
        juce::ModalCallbackFunction::create(
            [cb = std::move(callback)](int r)
            {
                cb(r == 1 ? Choice::yes
                   : r == 2 ? Choice::no
                   : Choice::cancel);
            }));
}

void showWarning(const juce::String& title, const juce::String& message)
{
    juce::NativeMessageBox::showMessageBoxAsync(
        juce::MessageBoxIconType::WarningIcon, title, message);
}

void showInfo(const juce::String& title, const juce::String& message)
{
    juce::NativeMessageBox::showMessageBoxAsync(
        juce::MessageBoxIconType::InfoIcon, title, message);
}
}
