#pragma once
#include <JuceHeader.h>

// Language-switch text refresh (i18n): long-lived components that cache
// user-visible text (labels, titles, tooltips...) implement TextRefreshable
// and re-apply their strings in refreshTexts(); transient dialogs are
// constructed fresh on demand and only wrap their strings in
// juce::translate(). After a language switch (I18n::applyLanguage) the whole
// UI is refreshed with refreshAllTexts().
//
// Lives in its own header (not in UiHelpers.h) so windows that implement it
// can include it without dragging in the whole helper module — UiHelpers.h
// includes this header itself, so its includers get both.
class TextRefreshable
{
public:
    virtual ~TextRefreshable() = default;
    virtual void refreshTexts() = 0;
};

// Refreshes one component subtree, children first: a parent's refreshTexts
// may replace its child sub-trees (e.g. the main menu bar), so the children
// must be refreshed while they are still attached. refreshTexts
// implementations must only re-apply text — never rebuild the component tree
// (a rebuild belongs in the owning parent's refreshTexts, which runs after
// its children).
inline void refreshTextsIn(juce::Component& root)
{
    for (auto* child : root.getChildren())
        refreshTextsIn(*child);
    if (auto* refreshable = dynamic_cast<TextRefreshable*>(&root))
        refreshable->refreshTexts();
}

// Refreshes every open window (the main window, floating mixer/plugin
// windows, open dialogs) after a language switch.
inline void refreshAllTexts()
{
    for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
        refreshTextsIn(*juce::TopLevelWindow::getTopLevelWindow(i));
}
