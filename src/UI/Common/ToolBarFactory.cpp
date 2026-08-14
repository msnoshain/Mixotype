#include "ToolBarFactory.h"
#include "TimeAxisModule.h"
#include "ClipToolbarModule.h"

namespace
{
    // Toolbar module separator (UiDesign.md §6.8): a 1px vertical divider line between
    // modules, drawn by a toolbar item so it joins the standard layout and the
    // customisation dialog. A custom item replaces JUCE's built-in separatorBarId —
    // that one renders a sub-pixel-width line in --divider that is nearly invisible on
    // the panel background, and its width is not adjustable.
    class ToolbarModuleSeparator : public juce::ToolbarItemComponent
    {
    public:
        explicit ToolbarModuleSeparator(int itemId)
            : juce::ToolbarItemComponent(itemId, "", false)
        {
        }

        bool getToolbarItemSizes(int, bool, int& preferredSize, int& minSize, int& maxSize) override
        {
            preferredSize = minSize = maxSize = itemWidth;
            return true;
        }

        void paintButton(juce::Graphics& g, bool, bool) override
        {
            // 1px line in --border-default (the toolbar's widget-border colour, clearly
            // readable on the panel background), drawn in whole-pixel component
            // coordinates; vertically centred on the controls' 24px height (6px
            // top/bottom margins). paintButton is used instead of paintButtonArea so
            // the line is not shifted by the content-area's fractional inset.
            const auto bounds = getLocalBounds();
            g.setColour(MixotypeLookAndFeel::borderColour);
            g.fillRect((bounds.getWidth() - 1) / 2, controlInset, 1,
                       bounds.getHeight() - 2 * controlInset);
        }

        void paintButtonArea(juce::Graphics&, int, int, bool, bool) override {}
        void contentAreaChanged(const juce::Rectangle<int>&) override {}

    private:
        static constexpr int itemWidth = 8;    // 8px item: ~4px margin each side of the line
        static constexpr int controlInset = 6; // controls are 24px tall, vertically centred
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ToolbarModuleSeparator)
    };
}

ToolBarFactory::ToolBarFactory(Engine& e, ProjectManager& pm)
    : engine(e), projectManager(pm)
{
}

void ToolBarFactory::getAllToolbarItemIds(juce::Array<int>& ids)
{
    // Module list for the palette / customisation dialog (order = display order)
    ids.add(timeAxisModule);
    ids.add(moduleSeparator);
    ids.add(toolModule);
    ids.add(moduleSeparator);
    ids.add(clipProcessModule);
}

void ToolBarFactory::getDefaultItemSet(juce::Array<int>& ids)
{
    // Default module set for a new toolbar (order = layout order); modules are
    // separated by 1px vertical divider lines (moduleSeparator, UiDesign.md §6.8)
    ids.add(timeAxisModule);
    ids.add(moduleSeparator);
    ids.add(toolModule);
    ids.add(moduleSeparator);
    ids.add(clipProcessModule);
}

juce::ToolbarItemComponent* ToolBarFactory::createItem(int itemId)
{
    switch (itemId)
    {
        case timeAxisModule:
            return new TimeAxisModule(itemId, engine, projectManager,
                                      onSnapChanged, onSnapModesChanged,
                                      onFollowChanged, queryFollowPlayhead,
                                      onTimebaseChanged, queryTimebase);
        case toolModule:
            return new ToolModule(itemId, onToolChanged, queryTool);
        case clipProcessModule:
            return new ClipProcessModule(itemId,
                                         queryClipSelectionCount, queryClipPrimaryReversed,
                                         queryClipCanCrossfade,
                                         onClipNormalize, onClipToggleReverse,
                                         onClipStretch, onClipPitchShift, onClipCrossfade);
        case moduleSeparator:
            return new ToolbarModuleSeparator(itemId);
        default:
            jassertfalse; // unregistered module ID (should never get here)
            return nullptr;
    }
}
