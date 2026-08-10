#include "ToolBarFactory.h"
#include "TimeAxisModule.h"

ToolBarFactory::ToolBarFactory(Engine& e, ProjectManager& pm)
    : engine(e), projectManager(pm)
{
}

void ToolBarFactory::getAllToolbarItemIds(juce::Array<int>& ids)
{
    // Module list for the palette / customisation dialog (order = display order)
    ids.add(timeAxisModule);
}

void ToolBarFactory::getDefaultItemSet(juce::Array<int>& ids)
{
    // Default module set for a new toolbar (order = layout order)
    ids.add(timeAxisModule);
}

juce::ToolbarItemComponent* ToolBarFactory::createItem(int itemId)
{
    switch (itemId)
    {
        case timeAxisModule:
            return new TimeAxisModule(itemId, engine, projectManager,
                                      onSnapChanged, onFollowChanged, queryFollowPlayhead,
                                      onTimebaseChanged, queryTimebase);
        default:
            jassertfalse; // unregistered module ID (should never get here)
            return nullptr;
    }
}
