#pragma once
#include <JuceHeader.h>
#include <functional>
#include "../Audio/Engine.h"
#include "../Utils/AudioCommandQueue.h"
#include "MixotypeLookAndFeel.h"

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

    // ---- Form-page standard (UiDesign.md §8.8) ----
    // Pages showing a series of information + controls (new-project / export
    // dialogs, audio settings) share one row layout: a fixed-width left label
    // column + an 8px gap + the control column; rows are 28px pitch with 24px
    // controls vertically centred. The label column fits 16px text (--text-md)
    // at full width.
    constexpr int formLabelWidth = 124; // label column width
    constexpr int formRowHeight = 28;   // row pitch

    // Styles a form-row label: monospace 16px (--text-md) in the primary
    // colour, left-aligned (spec §8.8 — every form page uses this).
    inline void styleFormLabel(juce::Label& label)
    {
        label.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontMd));
        label.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textColour);
        label.setJustificationType(juce::Justification::centredLeft);
    }

    // Places one form row (label left, control right) and returns the y for
    // the next row. Special rows (button sharing the control column, lists)
    // lay out manually against the same constants.
    inline int layoutFormRow(const juce::Rectangle<int>& area, int y,
                             juce::Component& label, juce::Component& control)
    {
        label.setBounds(area.getX(), y, formLabelWidth, formRowHeight);
        control.setBounds(area.getX() + formLabelWidth + MixotypeLookAndFeel::space2,
                          y + 2, area.getWidth() - formLabelWidth - MixotypeLookAndFeel::space2,
                          formRowHeight - 4);
        return y + formRowHeight + MixotypeLookAndFeel::space2;
    }
}
