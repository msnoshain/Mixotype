#include "ToolBarFactory.h"
#include "TimeAxisModule.h"
#include "ClipToolbarModule.h"

ToolBarFactory::ToolBarFactory(Engine& e, ProjectManager& pm)
    : engine(e), projectManager(pm)
{
}

void ToolBarFactory::getAllToolbarItemIds(juce::Array<int>& ids)
{
    // Module list for the palette / customisation dialog (order = display order)
    ids.add(timeAxisModule);
    ids.add(toolModule);
    ids.add(clipEditModule);
    ids.add(clipProcessModule);
}

void ToolBarFactory::getDefaultItemSet(juce::Array<int>& ids)
{
    // Default module set for a new toolbar (order = layout order)
    ids.add(timeAxisModule);
    ids.add(toolModule);
    ids.add(clipEditModule);
    ids.add(clipProcessModule);
}

juce::ToolbarItemComponent* ToolBarFactory::createItem(int itemId)
{
    switch (itemId)
    {
        case timeAxisModule:
            return new TimeAxisModule(itemId, engine, projectManager,
                                      onSnapChanged, onFollowChanged, queryFollowPlayhead,
                                      onTimebaseChanged, queryTimebase);
        case toolModule:
            return new ToolModule(itemId, onToolChanged, queryTool);
        case clipEditModule:
            return new ClipEditModule(itemId,
                                      queryClipSelectionCount, queryClipPrimaryMuted,
                                      onClipSplit, onClipToggleMuted);
        case clipProcessModule:
            return new ClipProcessModule(itemId,
                                         queryClipSelectionCount, queryClipPrimaryReversed,
                                         queryClipCanCrossfade,
                                         onClipNormalize, onClipToggleReverse,
                                         onClipStretch, onClipPitchShift, onClipCrossfade);
        default:
            jassertfalse; // unregistered module ID (should never get here)
            return nullptr;
    }
}
