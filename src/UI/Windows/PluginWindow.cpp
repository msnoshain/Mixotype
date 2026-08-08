#include "PluginWindow.h"

PluginWindow::PluginWindow(juce::AudioProcessor& proc, std::function<void()> onClose)
    : ChromeWindow(proc.getName(), true, std::move(onClose)),
      processor(proc)
{
    // resizeToFit=true makes the window keep its size around the editor:
    // it snaps to the editor's size at creation and follows later size
    // changes - many VST3 plugins only announce their UI size
    // asynchronously after creation, so without this the window would stay
    // at its default size instead of matching the plugin UI.
    if (auto* editor = processor.getActiveEditor())
        setContentOwned(editor, true);
    else if (auto* editor = processor.createEditorAndMakeActive())
        setContentOwned(editor, true);

    if (getContentComponent() == nullptr)
    {
        // No editor available; show a placeholder
        auto* placeholder = new juce::Label({}, processor.getName());
        placeholder->setJustificationType(juce::Justification::centred);
        setContentOwned(placeholder, true);
    }

    // Editors that have not reported a size yet (0x0) would shrink the
    // window to nothing; give it a usable fallback until the plugin
    // announces its real size.
    if (auto* content = getContentComponent())
        if (content->getWidth() < 50 || content->getHeight() < 50)
            setSize(400, 300);

    if (auto* focused = juce::Component::getCurrentlyFocusedComponent())
        centreAroundComponent(focused, getWidth(), getHeight());
    else
        centreWithSize(getWidth(), getHeight());

    setVisible(true);
}

PluginWindow::~PluginWindow()
{
    // The editor is owned content, so it is deleted right after this
    // destructor; notify the processor first so its active-editor pointer is
    // cleared (the editor's destructor asserts on this).
    if (auto* editor = processor.getActiveEditor())
        processor.editorBeingDeleted(editor);
}
