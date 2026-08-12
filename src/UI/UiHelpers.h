#pragma once
#include <JuceHeader.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>
#include "../Audio/Engine.h"
#include "../Audio/AutomationSystem.h"
#include "../App/ProjectManager.h"
#include "../Utils/AudioCommandQueue.h"
#include "MixotypeLookAndFeel.h"
#include "Windows/AutomationDeleteWindow.h"
#include "Windows/MessageDialog.h"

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

    // The add-track items shared by every context menu that creates tracks
    // (the track list / mixer blank-area menus and the track row menu,
    // UiDesign.md §6.4/§6.6): the item texts and their menu ids live here so
    // no entry point can drift apart, and the ids are turned into a real
    // track by createTrackFromMenuResult.
    static constexpr int addAudioTrackItemId = 1;
    static constexpr int addGroupTrackItemId = 2;
    static constexpr int addFxTrackItemId = 3;

    // Appends the add-track items to an existing menu (the caller adds a
    // separator first when they follow other items).
    inline void addTrackMenuItems(juce::PopupMenu& menu)
    {
        menu.addItem(juce::PopupMenu::Item("Add Audio Track").setID(addAudioTrackItemId));
        menu.addItem(juce::PopupMenu::Item("Add Group Track").setID(addGroupTrackItemId));
        menu.addItem(juce::PopupMenu::Item("Add FX Track").setID(addFxTrackItemId));
    }

    // Turns an add-track menu result into a track, in one undo gesture;
    // nullptr unless the result is one of the add-track ids above. Only the
    // explicit ids may create a track: menus that also carry action-only
    // items report their auto-assigned item id (-1 for lambda items) through
    // the same result callback, and those must never be read as an add-track
    // request (their actions run separately). `insertAfterId` is the track
    // the menu was invoked on (the row menu, UiDesign.md §6.4): the new
    // track is placed directly below it; -1 (blank-area menus) appends at
    // the end.
    inline Track* createTrackFromMenuResult(Engine& engine, ProjectManager& projectManager,
                                            int result, int insertAfterId = -1)
    {
        if (result != addAudioTrackItemId && result != addGroupTrackItemId
            && result != addFxTrackItemId)
            return nullptr;

        const auto type = result == addGroupTrackItemId ? Track::Type::Group
                          : result == addFxTrackItemId  ? Track::Type::FX
                                                        : Track::Type::Audio;
        ProjectManager::UndoScope scope(projectManager);
        return engine.addTrack(type, insertAfterId);
    }

    // The blank-area context menu shared by the track list and mixer panels
    // (UiDesign.md §6.4/§6.6): "Add Audio Track / Add Group Track", creating
    // the chosen track in one undo gesture. The menu content lives here so
    // the two entry points can never drift apart; `onTrackCreated` receives
    // the new track (nullptr when the menu was dismissed or creation failed)
    // so each caller can do its own follow-up (selecting the row / rebuilding
    // the strips).
    inline void showAddTrackMenu(Engine& engine, ProjectManager& projectManager,
                                 const juce::MouseEvent& e,
                                 std::function<void(Track*)> onTrackCreated = {})
    {
        juce::PopupMenu menu;
        addTrackMenuItems(menu);
        showMenuAtMouse(menu, e, [&engine, &projectManager, onTrackCreated](int result)
        {
            if (onTrackCreated)
                onTrackCreated(createTrackFromMenuResult(engine, projectManager, result));
        });
    }

    // Opens the multi-select automation-curve deletion dialog for a track
    // into `slot` (the caller owns the window — it must outlive the menu
    // gesture; UiDesign.md §8.5). Shows an info dialog instead when the
    // track has no enabled curves.
    inline void openAutomationDeleteWindow(Engine& engine, ProjectManager& projectManager,
                                           int trackId,
                                           std::unique_ptr<AutomationDeleteWindow>& slot)
    {
        auto* track = engine.getTrack(trackId);
        if (track == nullptr)
            return;

        const auto params = track->getEnabledAutomationParams();
        if (params.empty())
        {
            MessageDialog::showInfo("Delete Automation Curves",
                                    "This track has no enabled automation parameters.");
            return;
        }

        slot = std::make_unique<AutomationDeleteWindow>(trackId, engine, projectManager,
                                                        params, [&slot] { slot.reset(); });
    }

    // The full per-track context menu shared by the track list rows and the
    // mixer strips (UiDesign.md §6.4/§6.6): Delete Track / Delete Automation
    // Curves... plus the shared add-track items below a divider. The
    // add-track items create the new track directly below `trackId` (the
    // menu is anchored on an existing track; the blank-area menus use
    // showAddTrackMenu instead). `curvesWindowSlot` is the caller's owned
    // slot for the automation-curve deletion dialog. `onTrackCreated`
    // receives the new track after an add (nullptr otherwise) so the caller
    // can rebuild its rows/strips and select the track.
    // `selectedTracks` is the caller's current multi-selection: when
    // `trackId` is part of a multi-selection the delete item reads
    // "Delete N Tracks" and removes every selected track in one undo step
    // (the other items stay anchored on the right-clicked track).
    inline void showTrackContextMenu(Engine& engine, ProjectManager& projectManager,
                                     int trackId, const juce::MouseEvent& e,
                                     std::unique_ptr<AutomationDeleteWindow>& curvesWindowSlot,
                                     std::function<void(Track*)> onTrackCreated = {},
                                     const std::vector<int>& selectedTracks = {})
    {
        const bool deleteSelection = selectedTracks.size() > 1
            && std::find(selectedTracks.begin(), selectedTracks.end(), trackId)
                   != selectedTracks.end();

        juce::PopupMenu menu;
        menu.addItem(juce::PopupMenu::Item(
                         deleteSelection
                             ? "Delete " + juce::String((int) selectedTracks.size()) + " Tracks"
                             : "Delete Track")
                         .setAction([&engine, &projectManager, trackId, deleteSelection,
                                     selectedTracks]
                         {
                             ProjectManager::UndoScope scope(projectManager);
                             if (deleteSelection)
                                 for (const int tid : selectedTracks)
                                     engine.removeTrack(tid);
                             else
                                 engine.removeTrack(trackId);
                         }));
        menu.addItem(juce::PopupMenu::Item("Delete Automation Curves...")
                         .setAction([&engine, &projectManager, trackId, &curvesWindowSlot]
                         {
                             openAutomationDeleteWindow(engine, projectManager, trackId,
                                                        curvesWindowSlot);
                         }));
        menu.addSeparator();
        addTrackMenuItems(menu);
        showMenuAtMouse(menu, e,
                        [&engine, &projectManager, trackId, onTrackCreated](int result)
        {
            auto* track = createTrackFromMenuResult(engine, projectManager, result, trackId);
            if (track == nullptr)
                return;
            if (onTrackCreated)
                onTrackCreated(track);
        });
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

    // ---- Value readout formatting & parsing (UiDesign.md §8.2) ----
    // Shared by the mixer pan/fader readouts and the automation envelope
    // editor's drag tip / point value box, so both show identical text and
    // accept identical input.

    // Pan readout text (UiDesign.md §8.2): "C" at centre, otherwise the side
    // letter plus the rounded percent ("L34", "R84").
    inline juce::String formatPanValue(float pan)
    {
        const int pct = (int) std::lround(std::fabs(pan) * 100.0f);
        if (pct == 0)
            return "C";
        return (pan < 0.0f ? "L" : "R") + juce::String(pct);
    }

    // Fader readout text: dB value with an explicit sign, one decimal only
    // when needed ("0dB", "-5dB", "-5.3dB", "+6dB"); "-inf" at full silence.
    // The display floor is -70 dB, the fader's bottom segment floor.
    inline juce::String formatFaderValue(float gain)
    {
        if (gain <= 1e-6f)
            return "-inf";
        const float db = juce::jmax(-70.0f, juce::jmin(6.0f, 20.0f * std::log10(gain)));
        juce::String text;
        const float whole = std::round(db);
        if (db > 0.0f)
            text = "+";
        if (std::fabs(db - whole) < 0.05f)
            text += juce::String((int) whole);
        else
            text += juce::String(db, 1);
        return text + "dB";
    }

    // Parse a fader readout edit: a bare number or a number with an optional
    // "dB" suffix, case-insensitive and space-insensitive ("-5", "5dB",
    // "3.5 db"); values clamp to the fader range [+6 dB .. -70 dB], and
    // "-inf" / "+inf" map to silence / full boost. Returns false (no change)
    // on malformed input.
    inline bool parseFaderInput(const juce::String& raw, float& gain)
    {
        auto text = raw.trim().toUpperCase();
        text = text.removeCharacters(" \t");
        if (text.endsWith("DB"))
            text = text.dropLastCharacters(2);
        if (text == "-INF")
        {
            gain = 0.0f;
            return true;
        }
        if (text == "INF" || text == "+INF")
        {
            gain = 2.0f;
            return true;
        }
        if (text.isEmpty() || !text.containsAnyOf("0123456789")
            || !text.containsOnly("+-0123456789.eE"))
            return false;
        const float db = juce::jlimit(-70.0f, 6.0f, text.getFloatValue());
        gain = db <= -70.0f ? 0.0f : std::pow(10.0f, db / 20.0f);
        return true;
    }

    // Parse a pan readout edit: "C" for centre, or the side letter plus a
    // percent ("L34", "r 84"), case-insensitive, spaces ignored, clamped to
    // ±100%. Returns false (no change) on malformed input.
    inline bool parsePanInput(const juce::String& raw, float& pan)
    {
        auto text = raw.trim().toUpperCase();
        text = text.removeCharacters(" \t");
        if (text == "C" || text == "0")
        {
            pan = 0.0f;
            return true;
        }
        float sign;
        if (text.startsWith("L"))
        {
            sign = -1.0f;
            text = text.substring(1);
        }
        else if (text.startsWith("R"))
        {
            sign = 1.0f;
            text = text.substring(1);
        }
        else
        {
            return false;
        }
        if (text.isEmpty() || !text.containsAnyOf("0123456789")
            || !text.containsOnly("+-0123456789.eE"))
            return false;
        pan = sign * juce::jlimit(0.0f, 100.0f, text.getFloatValue()) / 100.0f;
        return true;
    }

    // True for the pan-like automation params ("pan" and "send:<i>:pan"):
    // the same L/R/C readout and input rules as the track pan.
    inline bool isPanAutomationParam(const juce::String& paramId)
    {
        return paramId == "pan" || (paramId.startsWith("send:") && paramId.endsWith(":pan"));
    }

    // True for the mute-like automation params ("mute" and "send:<i>:mute"):
    // a two-state curve (value >= 0.5 = on).
    inline bool isMuteAutomationParam(const juce::String& paramId)
    {
        return paramId == "mute" || (paramId.startsWith("send:") && paramId.endsWith(":mute"));
    }

    // Readout text for one automation curve value (UiDesign.md §8.1). Volume
    // params reuse the fader dB format (curve value 0.5 = 0 dB, 1.0 = +6 dB),
    // pan the L/R/C format (curve value 0.5 = centre); mute shows On/Off and
    // every other param (plugin / post-fader / send-mute) a rounded percent.
    inline juce::String formatAutomationValue(const juce::String& paramId, float value)
    {
        if (isVolumeAutomationParam(paramId))
            return formatFaderValue(value * 2.0f);
        if (isPanAutomationParam(paramId))
            return formatPanValue(value * 2.0f - 1.0f);
        if (isMuteAutomationParam(paramId))
            return value >= 0.5f ? "On" : "Off";
        return juce::String(juce::jlimit(0, 100, (int) std::lround(value * 100.0f))) + "%";
    }

    // Parses a typed automation readout back into the curve value (0..1),
    // the inverse of formatAutomationValue with the same input rules as the
    // mixer readouts (UiDesign.md §8.2): volume takes dB ("-5.3", "5dB",
    // "-inf"), pan takes L/R/C ("L34", "C"), mute On/Off/0/1, other params a
    // percent (0-100, "%" optional). Returns false (no change) on malformed
    // input.
    inline bool parseAutomationValue(const juce::String& paramId, const juce::String& raw,
                                     float& value)
    {
        if (isVolumeAutomationParam(paramId))
        {
            float gain;
            if (!parseFaderInput(raw, gain))
                return false;
            value = gain / 2.0f;
            return true;
        }
        if (isPanAutomationParam(paramId))
        {
            float pan;
            if (!parsePanInput(raw, pan))
                return false;
            value = (pan + 1.0f) / 2.0f;
            return true;
        }
        if (isMuteAutomationParam(paramId))
        {
            const auto text = raw.trim().toLowerCase();
            if (text == "on" || text == "1")
            {
                value = 1.0f;
                return true;
            }
            if (text == "off" || text == "0")
            {
                value = 0.0f;
                return true;
            }
            return false;
        }
        auto text = raw.trim().toUpperCase();
        text = text.removeCharacters(" \t");
        if (text.endsWith("%"))
            text = text.dropLastCharacters(1);
        if (text.isEmpty() || !text.containsAnyOf("0123456789")
            || !text.containsOnly("+-0123456789.eE"))
            return false;
        value = juce::jlimit(0.0f, 100.0f, text.getFloatValue()) / 100.0f;
        return true;
    }
}
