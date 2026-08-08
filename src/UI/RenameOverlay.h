#pragma once
#include <JuceHeader.h>
#include <functional>

// Double-click-to-rename overlay shared by the track list rows and the mixer
// strips: a TextEditor placed over the name label that commits on Enter or
// focus loss. The owner shows it with show(), keeps it as a member, and
// updates its bounds whenever the label moves (see resized()).
class RenameOverlay : public juce::Component
{
public:
    RenameOverlay() = default;

    // Shows the editor over `bounds` (in this component's parent's space).
    // `onCommit` is called once with the final trimmed text when the edit
    // ends (Enter or focus loss); it must not block.
    void show(juce::Component& parent, const juce::Rectangle<int>& bounds,
              const juce::String& initialText, const juce::Font& font,
              std::function<void(const juce::String&)> onCommit);

    bool isEditing() const { return editor != nullptr; }

private:
    // Ends the edit and delivers the final text exactly once. Callbacks are
    // detached before the editor dies so focus loss cannot re-enter.
    void finish();

    std::unique_ptr<juce::TextEditor> editor;
    std::function<void(const juce::String&)> commitCb;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RenameOverlay)
};
