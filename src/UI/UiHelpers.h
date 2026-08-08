#pragma once
#include <JuceHeader.h>
#include <functional>
#include "../Audio/Engine.h"
#include "../Utils/AudioCommandQueue.h"

// Small shared helpers for UI code (header-only: they are trivial wrappers
// around engine/UI primitives used identically by several panels).
namespace UiHelpers
{
    // Anchors a popup menu at the mouse position. The default popup placement
    // centres the menu on the target component, which looks wrong for context
    // menus; every context menu in the app should go through this. `onResult`
    // is forwarded to showMenuAsync when non-empty (menu item id callback).
    inline void showMenuAtMouse(juce::PopupMenu& menu, const juce::MouseEvent& e,
                                std::function<void(int)> onResult = {})
    {
        const auto options = juce::PopupMenu::Options().withTargetScreenArea(
            juce::Rectangle<int>().withPosition(e.getScreenPosition().toInt()));
        if (onResult)
            menu.showMenuAsync(options, std::move(onResult));
        else
            menu.showMenuAsync(options);
    }

    // Clears one automation curve end-to-end: the curve data goes through the
    // audio-thread command queue (playback-safe), the enabled/selected state
    // is dropped on the control side. Callers wrap this in an UndoScope.
    inline void clearAutomationCurve(Engine& engine, int trackId, const juce::String& paramId)
    {
        AudioCommand cmd;
        cmd.type = AudioCommand::Type::automationClear;
        cmd.trackId = trackId;
        cmd.paramId = paramId;
        engine.enqueueCommand(std::move(cmd));
        if (auto* track = engine.getTrack(trackId))
            track->removeEnabledAutomationParam(paramId);
    }
}
