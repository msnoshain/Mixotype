#include "RenameOverlay.h"

void RenameOverlay::show(juce::Component& parent, const juce::Rectangle<int>& bounds,
                         const juce::String& initialText, const juce::Font& font,
                         std::function<void(const juce::String&)> onCommit)
{
    if (editor != nullptr)
        finish(); // defensive: a stale edit must end before a new one starts

    editor = std::make_unique<juce::TextEditor>();
    editor->setText(initialText, false);
    editor->setSelectAllWhenFocused(true);
    editor->setFont(font);
    editor->onReturnKey = [this] { finish(); };
    editor->onFocusLost = [this] { finish(); };
    commitCb = std::move(onCommit);

    parent.addAndMakeVisible(editor.get());
    editor->setBounds(bounds);
    editor->grabKeyboardFocus();
}

void RenameOverlay::finish()
{
    if (editor == nullptr)
        return;

    // Detach the callbacks before destroying the editor so the focus-loss
    // handler cannot re-enter finish().
    editor->onReturnKey = nullptr;
    editor->onFocusLost = nullptr;
    const auto text = editor->getText().trim();
    editor.reset();

    if (commitCb != nullptr)
    {
        const auto cb = commitCb;
        commitCb = nullptr;
        cb(text);
    }
}
