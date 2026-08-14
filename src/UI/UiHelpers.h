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
// TextRefreshable and the language-switch refresh walk live in their own
// header (TextRefreshable.h) — included here so every UiHelpers includer
// gets them; windows that implement the interface include it directly to
// avoid the include cycle through UiHelpers (which includes window headers).
#include "TextRefreshable.h"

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
        menu.addItem(juce::PopupMenu::Item(juce::translate("Add Audio Track"))
                         .setID(addAudioTrackItemId));
        menu.addItem(juce::PopupMenu::Item(juce::translate("Add Group Track"))
                         .setID(addGroupTrackItemId));
        menu.addItem(juce::PopupMenu::Item(juce::translate("Add FX Track"))
                         .setID(addFxTrackItemId));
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
            MessageDialog::showInfo(juce::translate("Delete Automation Curves"),
                                    juce::translate("This track has no enabled automation "
                                                    "parameters."));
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
                             ? juce::translate("Delete {1} Tracks")
                                   .replace("{1}", juce::String((int) selectedTracks.size()))
                             : juce::translate("Delete Track"))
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
        menu.addItem(juce::PopupMenu::Item(juce::translate("Delete Automation Curves..."))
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

    // The single-item "Delete Curve" context menu, shared by the track list
    // rows and the arrangement lane (business-loop closure: a curve needs a
    // delete path, not just point-wise removal). One undo step per deletion.
    inline void showDeleteCurveMenu(Engine& engine, ProjectManager& projectManager,
                                    int trackId, const juce::String& paramId,
                                    const juce::MouseEvent& e)
    {
        juce::PopupMenu menu;
        menu.addItem(juce::PopupMenu::Item(juce::translate("Delete Curve"))
                         .setAction([&engine, &projectManager, trackId, paramId]
                         {
                             ProjectManager::UndoScope scope(projectManager);
                             clearAutomationCurve(engine, trackId, paramId);
                         }));
        showMenuAtMouse(menu, e);
    }

    // ---- Plugin drag payload (UiDesign.md §7.6) ----
    // Every plugin drop zone (the mixer strips and the send section) takes
    // the browser's "PLUGIN:<id>" drag: the interest check and the payload
    // parsing are shared so no zone can drift.
    inline bool isPluginDrag(const juce::DragAndDropTarget::SourceDetails& details)
    {
        return details.description.toString().startsWith("PLUGIN:");
    }

    // The plugin id from a "PLUGIN:<id>" drag, empty when the payload is not
    // a plugin drag.
    inline juce::String pluginIdFromDrag(const juce::DragAndDropTarget::SourceDetails& details)
    {
        return details.description.toString().fromFirstOccurrenceOf("PLUGIN:", false, false)
            .trim();
    }

    // ---- Track-type icon (UiDesign.md §7.5) ----
    // One stroked Path glyph per track type, translated from the SVGs in
    // src/Assets/svg_icon/ (§7 delivery convention: flat geometry, colour
    // applied by the caller at draw time). The paths live in the source
    // 24×24 canvas with the SVG's 2px stroke, so the stroke scales with the
    // icon; round caps/joins keep the joins smooth at any size. Shared by
    // the track list rows and the mixer strips — the two places that show a
    // track's type.
    inline const juce::Path& trackTypePath(Track::Type type)
    {
        if (type == Track::Type::FX)
        {
            // fx.svg — sparkles: one large concave 4-point star between two
            // small ones (four quarter-circle petals each).
            static const juce::Path fx = []
            {
                juce::Path p;
                p.startNewSubPath (16.0f, 18.0f);
                p.addCentredArc (16.0f, 20.0f, 2.0f, 2.0f, 0.0f, 0.0f, 1.571f, true);
                p.addCentredArc (20.0f, 20.0f, 2.0f, 2.0f, 0.0f, -1.571f, 0.0f, false);
                p.addCentredArc (20.0f, 16.0f, 2.0f, 2.0f, 0.0f, 3.142f, 4.712f, false);
                p.addCentredArc (16.0f, 16.0f, 2.0f, 2.0f, 0.0f, 1.571f, 3.142f, false);
                p.startNewSubPath (16.0f, 6.0f);
                p.addCentredArc (16.0f, 8.0f, 2.0f, 2.0f, 0.0f, 0.0f, 1.571f, true);
                p.addCentredArc (20.0f, 8.0f, 2.0f, 2.0f, 0.0f, -1.571f, 0.0f, false);
                p.addCentredArc (20.0f, 4.0f, 2.0f, 2.0f, 0.0f, 3.142f, 4.712f, false);
                p.addCentredArc (16.0f, 4.0f, 2.0f, 2.0f, 0.0f, 1.571f, 3.142f, false);
                p.startNewSubPath (9.0f, 18.0f);
                p.addCentredArc (15.0f, 18.0f, 6.0f, 6.0f, 0.0f, -1.571f, 0.0f, true);
                p.addCentredArc (15.0f, 6.0f, 6.0f, 6.0f, 0.0f, 3.142f, 4.712f, false);
                p.addCentredArc (3.0f, 6.0f, 6.0f, 6.0f, 0.0f, 1.571f, 3.142f, false);
                p.addCentredArc (3.0f, 18.0f, 6.0f, 6.0f, 0.0f, 0.0f, 1.571f, false);
                return p;
            }();
            return fx;
        }
        if (type == Track::Type::Group)
        {
            // group.svg — sitemap: two rounded boxes joined by a connector.
            static const juce::Path group = []
            {
                juce::Path p;
                p.startNewSubPath (3.0f, 17.0f);
                p.addCentredArc (5.0f, 17.0f, 2.0f, 2.0f, 0.0f, -1.571f, 0.0f, true);
                p.lineTo (7.0f, 15.0f);
                p.addCentredArc (7.0f, 17.0f, 2.0f, 2.0f, 0.0f, 0.0f, 1.571f, false);
                p.lineTo (9.0f, 19.0f);
                p.addCentredArc (7.0f, 19.0f, 2.0f, 2.0f, 0.0f, 1.571f, 3.142f, false);
                p.lineTo (5.0f, 21.0f);
                p.addCentredArc (5.0f, 19.0f, 2.0f, 2.0f, 0.0f, 3.142f, 4.712f, false);
                p.lineTo (3.0f, 17.0f);
                p.startNewSubPath (15.0f, 17.0f);
                p.addCentredArc (17.0f, 17.0f, 2.0f, 2.0f, 0.0f, -1.571f, 0.0f, true);
                p.lineTo (19.0f, 15.0f);
                p.addCentredArc (19.0f, 17.0f, 2.0f, 2.0f, 0.0f, 0.0f, 1.571f, false);
                p.lineTo (21.0f, 19.0f);
                p.addCentredArc (19.0f, 19.0f, 2.0f, 2.0f, 0.0f, 1.571f, 3.142f, false);
                p.lineTo (17.0f, 21.0f);
                p.addCentredArc (17.0f, 19.0f, 2.0f, 2.0f, 0.0f, 3.142f, 4.712f, false);
                p.lineTo (15.0f, 17.0f);
                p.startNewSubPath (9.0f, 5.0f);
                p.addCentredArc (11.0f, 5.0f, 2.0f, 2.0f, 0.0f, -1.571f, 0.0f, true);
                p.lineTo (13.0f, 3.0f);
                p.addCentredArc (13.0f, 5.0f, 2.0f, 2.0f, 0.0f, 0.0f, 1.571f, false);
                p.lineTo (15.0f, 7.0f);
                p.addCentredArc (13.0f, 7.0f, 2.0f, 2.0f, 0.0f, 1.571f, 3.142f, false);
                p.lineTo (11.0f, 9.0f);
                p.addCentredArc (11.0f, 7.0f, 2.0f, 2.0f, 0.0f, 3.142f, 4.712f, false);
                p.lineTo (9.0f, 5.0f);
                p.startNewSubPath (6.0f, 15.0f);
                p.lineTo (6.0f, 14.0f);
                p.addCentredArc (8.0f, 14.0f, 2.0f, 2.0f, 0.0f, -1.571f, 0.0f, false);
                p.lineTo (16.0f, 12.0f);
                p.addCentredArc (16.0f, 14.0f, 2.0f, 2.0f, 0.0f, 0.0f, 1.571f, false);
                p.lineTo (18.0f, 15.0f);
                p.startNewSubPath (12.0f, 9.0f);
                p.lineTo (12.0f, 12.0f);
                return p;
            }();
            return group;
        }
        // Audio (and the fallback for MIDI, which draws nothing - see below).
        // audio.svg — a horizontal sine wave.
        static const juce::Path audio = []
        {
            juce::Path p;
            p.startNewSubPath (21.0f, 12.0f);
            p.lineTo (19.0f, 12.0f);
            p.cubicTo (18.106f, 12.0f, 17.338f, 11.143f, 17.239f, 10.0f);
            p.cubicTo (16.943f, 6.55f, 16.49f, 4.0f, 14.49f, 4.0f);
            p.cubicTo (12.49f, 4.0f, 11.99f, 7.582f, 11.99f, 12.0f);
            p.cubicTo (11.99f, 16.418f, 11.49f, 20.0f, 9.49f, 20.0f);
            p.cubicTo (7.49f, 20.0f, 7.038f, 17.453f, 6.741f, 14.0f);
            p.cubicTo (6.641f, 12.853f, 5.874f, 12.0f, 4.978f, 12.0f);
            p.lineTo (2.978f, 12.0f);
            return p;
        }();
        return audio;
    }

    // Strokes the track-type icon into `area` (a square) with the given
    // colour. MIDI has no asset (no MIDI track is creatable in the UI,
    // UiDesign.md §7.5) and draws nothing. Callers pick the colour from the
    // theme tokens: textSecondary in the track list (accent when the row is
    // selected — a plain highlight, no gradient), the track colour above the
    // mixer strips' name bars.
    inline void drawTrackTypeIcon(juce::Graphics& g, juce::Rectangle<float> area,
                                  Track::Type type, juce::Colour colour)
    {
        if (type == Track::Type::MIDI)
            return;
        const float scale = area.getWidth() / 24.0f;
        juce::Path path = trackTypePath(type);
        path.applyTransform(juce::AffineTransform::scale(scale)
                                .translated(area.getX(), area.getY()));
        g.setColour(colour);
        g.strokePath(path, juce::PathStrokeType(2.0f * scale,
                                                juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));
    }

    // ---- Clip toolbar icons (UiDesign.md §6.8) ----
    // One stroked Path glyph per clip operation, translated from the SVGs in
    // src/Assets/svg_icon/ (same 24×24 canvas / 2px stroke / round joins as
    // the track-type icons). Rendered by the clip edit / process toolbar
    // modules; the icon set is small enough to keep in one switch.
    enum class ClipToolIcon
    {
        Split,      // rectangle split by a centre line
        Copy,       // two stacked rectangles
        Cut,        // scissors
        Paste,      // clipboard
        Delete,     // trash can
        Mute,       // speaker crossed out
        Normalize,  // level bars with rising arrows
        Reverse,    // arrow bending back
        Stretch,    // horizontal double arrow
        PitchShift, // tuning fork
        Crossfade,  // two overlapping fade curves
        Select,     // mouse cursor arrow (Normal tool)
        Pan         // four-way arrows (Roam tool)
    };

    inline const juce::Path& clipToolIconPath(ClipToolIcon icon)
    {
        static const juce::Path split = []
        {
            juce::Path p;
            p.startNewSubPath (6.0f, 5.0f);
            p.lineTo (18.0f, 5.0f);
            p.addCentredArc (18.0f, 7.0f, 2.0f, 2.0f, 0.0f, 0.0f, 1.571f, false);
            p.lineTo (20.0f, 17.0f);
            p.addCentredArc (18.0f, 17.0f, 2.0f, 2.0f, 0.0f, 1.571f, 3.142f, false);
            p.lineTo (6.0f, 19.0f);
            p.addCentredArc (6.0f, 17.0f, 2.0f, 2.0f, 0.0f, 3.142f, 4.712f, false);
            p.lineTo (4.0f, 7.0f);
            p.addCentredArc (6.0f, 7.0f, 2.0f, 2.0f, 0.0f, -1.571f, 0.0f, false);
            p.closeSubPath ();
            p.startNewSubPath (12.0f, 7.0f);
            p.lineTo (12.0f, 17.0f);
            return p;
        }();
        static const juce::Path copy = []
        {
            juce::Path p;
            p.startNewSubPath (11.0f, 9.0f);
            p.lineTo (21.0f, 9.0f);
            p.addCentredArc (21.0f, 11.0f, 2.0f, 2.0f, 0.0f, 0.0f, 1.571f, false);
            p.lineTo (23.0f, 21.0f);
            p.addCentredArc (21.0f, 21.0f, 2.0f, 2.0f, 0.0f, 1.571f, 3.142f, false);
            p.lineTo (11.0f, 23.0f);
            p.addCentredArc (11.0f, 21.0f, 2.0f, 2.0f, 0.0f, 3.142f, 4.712f, false);
            p.lineTo (9.0f, 11.0f);
            p.addCentredArc (11.0f, 11.0f, 2.0f, 2.0f, 0.0f, -1.571f, 0.0f, false);
            p.closeSubPath ();
            p.startNewSubPath (5.0f, 15.0f);
            p.lineTo (5.0f, 9.0f);
            p.addCentredArc (9.0f, 9.0f, 4.0f, 4.0f, 0.0f, -1.571f, 0.0f, false);
            p.lineTo (15.0f, 5.0f);
            return p;
        }();
        static const juce::Path cut = []
        {
            juce::Path p;
            p.startNewSubPath (3.0f, 6.0f);
            p.addCentredArc (6.0f, 6.0f, 3.0f, 3.0f, 0.0f, -1.571f, -4.712f, true);
            p.addCentredArc (6.0f, 6.0f, 3.0f, 3.0f, 0.0f, 1.571f, -1.571f, false);
            p.closeSubPath ();
            p.startNewSubPath (3.0f, 18.0f);
            p.addCentredArc (6.0f, 18.0f, 3.0f, 3.0f, 0.0f, -1.571f, -4.712f, true);
            p.addCentredArc (6.0f, 18.0f, 3.0f, 3.0f, 0.0f, 1.571f, -1.571f, false);
            p.closeSubPath ();
            p.startNewSubPath (8.12f, 8.12f);
            p.lineTo (12.0f, 12.0f);
            p.startNewSubPath (20.9f, 4.1f);
            p.lineTo (12.0f, 13.0f);
            p.startNewSubPath (12.0f, 13.0f);
            p.lineTo (20.9f, 21.9f);
            return p;
        }();
        static const juce::Path paste = []
        {
            juce::Path p;
            p.startNewSubPath (9.0f, 5.0f);
            p.lineTo (7.0f, 5.0f);
            p.addCentredArc (7.0f, 7.0f, 2.0f, 2.0f, 0.0f, 0.0f, -1.571f, false);
            p.lineTo (5.0f, 19.0f);
            p.addCentredArc (7.0f, 19.0f, 2.0f, 2.0f, 0.0f, -1.571f, -3.142f, false);
            p.lineTo (17.0f, 21.0f);
            p.addCentredArc (17.0f, 19.0f, 2.0f, 2.0f, 0.0f, 3.142f, 1.571f, false);
            p.lineTo (19.0f, 7.0f);
            p.addCentredArc (17.0f, 7.0f, 2.0f, 2.0f, 0.0f, 1.571f, 0.0f, false);
            p.lineTo (15.0f, 5.0f);
            p.startNewSubPath (9.0f, 5.0f);
            p.addCentredArc (11.0f, 5.0f, 2.0f, 2.0f, 0.0f, -1.571f, 0.0f, true);
            p.lineTo (13.0f, 3.0f);
            p.addCentredArc (13.0f, 5.0f, 2.0f, 2.0f, 0.0f, 0.0f, 1.571f, false);
            p.lineTo (15.0f, 5.0f);
            p.addCentredArc (13.0f, 5.0f, 2.0f, 2.0f, 0.0f, 1.571f, 3.142f, false);
            p.lineTo (11.0f, 7.0f);
            p.addCentredArc (11.0f, 5.0f, 2.0f, 2.0f, 0.0f, 3.142f, 4.712f, false);
            p.closeSubPath ();
            return p;
        }();
        static const juce::Path deleteIcon = []
        {
            juce::Path p;
            p.startNewSubPath (4.0f, 7.0f);
            p.lineTo (20.0f, 7.0f);
            p.startNewSubPath (10.0f, 11.0f);
            p.lineTo (10.0f, 17.0f);
            p.startNewSubPath (14.0f, 11.0f);
            p.lineTo (14.0f, 17.0f);
            p.startNewSubPath (5.0f, 7.0f);
            p.lineTo (6.0f, 19.0f);
            p.addCentredArc (8.0f, 19.0f, 2.0f, 2.0f, 0.0f, -1.571f, -3.142f, false);
            p.lineTo (16.0f, 21.0f);
            p.addCentredArc (16.0f, 19.0f, 2.0f, 2.0f, 0.0f, 3.142f, 1.571f, false);
            p.lineTo (19.0f, 7.0f);
            p.startNewSubPath (9.0f, 7.0f);
            p.lineTo (9.0f, 4.0f);
            p.addCentredArc (10.0f, 4.0f, 1.0f, 1.0f, 0.0f, -1.571f, 0.0f, false);
            p.lineTo (14.0f, 3.0f);
            p.addCentredArc (14.0f, 4.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.571f, false);
            p.lineTo (15.0f, 7.0f);
            return p;
        }();
        static const juce::Path mute = []
        {
            juce::Path p;
            p.startNewSubPath (11.0f, 5.0f);
            p.lineTo (6.0f, 9.0f);
            p.lineTo (3.0f, 9.0f);
            p.lineTo (3.0f, 15.0f);
            p.lineTo (6.0f, 15.0f);
            p.lineTo (11.0f, 19.0f);
            p.closeSubPath ();
            p.startNewSubPath (22.0f, 9.0f);
            p.lineTo (16.0f, 15.0f);
            p.startNewSubPath (16.0f, 9.0f);
            p.lineTo (22.0f, 15.0f);
            return p;
        }();
        static const juce::Path normalize = []
        {
            juce::Path p;
            p.startNewSubPath (6.0f, 20.0f);
            p.lineTo (6.0f, 11.0f);
            p.startNewSubPath (12.0f, 20.0f);
            p.lineTo (12.0f, 7.0f);
            p.startNewSubPath (18.0f, 20.0f);
            p.lineTo (18.0f, 11.0f);
            p.startNewSubPath (4.0f, 7.0f);
            p.lineTo (6.0f, 5.0f);
            p.lineTo (8.0f, 7.0f);
            p.startNewSubPath (10.0f, 3.0f);
            p.lineTo (12.0f, 1.0f);
            p.lineTo (14.0f, 3.0f);
            p.startNewSubPath (16.0f, 7.0f);
            p.lineTo (18.0f, 5.0f);
            p.lineTo (20.0f, 7.0f);
            return p;
        }();
        static const juce::Path reverse = []
        {
            juce::Path p;
            p.startNewSubPath (9.0f, 14.0f);
            p.lineTo (4.0f, 9.0f);
            p.lineTo (9.0f, 4.0f);
            p.startNewSubPath (4.0f, 9.0f);
            p.lineTo (14.0f, 9.0f);
            p.addCentredArc (14.0f, 15.0f, 6.0f, 6.0f, 0.0f, 0.0f, 3.142f, false);
            p.lineTo (11.0f, 21.0f);
            return p;
        }();
        static const juce::Path stretch = []
        {
            juce::Path p;
            p.startNewSubPath (7.0f, 8.0f);
            p.lineTo (3.0f, 12.0f);
            p.lineTo (7.0f, 16.0f);
            p.startNewSubPath (17.0f, 8.0f);
            p.lineTo (21.0f, 12.0f);
            p.lineTo (17.0f, 16.0f);
            p.startNewSubPath (3.0f, 12.0f);
            p.lineTo (21.0f, 12.0f);
            return p;
        }();
        static const juce::Path pitch = []
        {
            juce::Path p;
            p.startNewSubPath (6.0f, 3.0f);
            p.lineTo (6.0f, 9.0f);
            p.startNewSubPath (10.0f, 3.0f);
            p.lineTo (10.0f, 9.0f);
            p.startNewSubPath (4.0f, 3.0f);
            p.addCentredArc (8.0f, 3.0f, 4.0f, 4.0f, 0.0f, -1.571f, -3.142f, true);
            p.addCentredArc (8.0f, 3.0f, 4.0f, 4.0f, 0.0f, 3.142f, 1.571f, false);
            p.startNewSubPath (8.0f, 7.0f);
            p.lineTo (8.0f, 21.0f);
            return p;
        }();
        static const juce::Path crossfade = []
        {
            juce::Path p;
            p.startNewSubPath (3.0f, 18.0f);
            p.cubicTo (6.0f, 8.0f, 11.0f, 8.0f, 12.0f, 18.0f);
            p.startNewSubPath (12.0f, 18.0f);
            p.cubicTo (13.0f, 8.0f, 18.0f, 8.0f, 21.0f, 18.0f);
            return p;
        }();
        static const juce::Path select = []
        {
            juce::Path p;
            p.startNewSubPath (4.0f, 4.0f);
            p.lineTo (11.07f, 21.0f);
            p.lineTo (13.58f, 13.61f);
            p.lineTo (21.0f, 11.07f);
            p.closeSubPath ();
            return p;
        }();
        static const juce::Path pan = []
        {
            juce::Path p;
            p.startNewSubPath (12.0f, 3.0f);
            p.lineTo (12.0f, 21.0f);
            p.startNewSubPath (3.0f, 12.0f);
            p.lineTo (21.0f, 12.0f);
            p.startNewSubPath (8.0f, 7.0f);
            p.lineTo (12.0f, 3.0f);
            p.lineTo (16.0f, 7.0f);
            p.startNewSubPath (8.0f, 17.0f);
            p.lineTo (12.0f, 21.0f);
            p.lineTo (16.0f, 17.0f);
            p.startNewSubPath (7.0f, 8.0f);
            p.lineTo (3.0f, 12.0f);
            p.lineTo (7.0f, 16.0f);
            p.startNewSubPath (17.0f, 8.0f);
            p.lineTo (21.0f, 12.0f);
            p.lineTo (17.0f, 16.0f);
            return p;
        }();

        switch (icon)
        {
            case ClipToolIcon::Copy:       return copy;
            case ClipToolIcon::Cut:        return cut;
            case ClipToolIcon::Paste:      return paste;
            case ClipToolIcon::Delete:     return deleteIcon;
            case ClipToolIcon::Mute:       return mute;
            case ClipToolIcon::Normalize:  return normalize;
            case ClipToolIcon::Reverse:    return reverse;
            case ClipToolIcon::Stretch:    return stretch;
            case ClipToolIcon::PitchShift: return pitch;
            case ClipToolIcon::Crossfade:  return crossfade;
            case ClipToolIcon::Select:     return select;
            case ClipToolIcon::Pan:        return pan;
            case ClipToolIcon::Split:
            default:                       return split;
        }
    }

    // Strokes a clip toolbar icon into `area` (a square), same transform /
    // stroke treatment as drawTrackTypeIcon.
    inline void drawClipToolIcon(juce::Graphics& g, juce::Rectangle<float> area,
                                 ClipToolIcon icon, juce::Colour colour)
    {
        const float scale = area.getWidth() / 24.0f;
        juce::Path path = clipToolIconPath(icon);
        path.applyTransform(juce::AffineTransform::scale(scale)
                                .translated(area.getX(), area.getY()));
        g.setColour(colour);
        g.strokePath(path, juce::PathStrokeType(2.0f * scale,
                                                juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));
    }

    // Track working-mode toggle (mono / stereo), shared by the track list
    // rows and the mixer strips (UiDesign.md §6.4/§6.6) - the M/S row's third
    // button, next to the mute and solo toggles. Custom-drawn hollow rings:
    // ON (stereo) = two rings, OFF (mono) = one ring, textSecondary at rest
    // and accent on hover/press. The toggle state is a 30 Hz projection of
    // the track's working mode (like the M/S buttons), so RPC / undo /
    // project load changes show up here too; clicking writes the engine
    // through setWorkingMode (one undo step per click, wired by the caller).
    class TrackModeButton : public juce::ToggleButton, public TextRefreshable
    {
    public:
        TrackModeButton()
        {
            setClickingTogglesState(true);
            setTooltip(juce::translate("Track working mode: stereo (two rings) / mono (one ring)"));
        }

        void refreshTexts() override
        {
            setTooltip(juce::translate("Track working mode: stereo (two rings) / mono (one ring)"));
        }

        void paintButton(juce::Graphics& g, bool isOver, bool isDown) override
        {
            const bool stereo = getToggleState();
            g.setColour((isOver || isDown) ? MixotypeLookAndFeel::accentColour
                                           : MixotypeLookAndFeel::textSecondary);
            // Hollow rings: a 9px-diameter stroke circle per channel state.
            const float r = 4.5f;
            const float stroke = 2.0f;
            const float cy = getHeight() * 0.5f;
            if (stereo)
            {
                const float cx = getWidth() * 0.5f;
                g.drawEllipse(cx - 5.0f - r, cy - r, r * 2.0f, r * 2.0f, stroke);
                g.drawEllipse(cx + 5.0f - r, cy - r, r * 2.0f, r * 2.0f, stroke);
            }
            else
            {
                g.drawEllipse(getWidth() * 0.5f - r, cy - r, r * 2.0f, r * 2.0f, stroke);
            }
        }

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackModeButton)
    };

    // Slanted thumbtack glyph (pin.svg, same delivery convention as the
    // track-type icons above): the plugin editor window's pin button
    // (PluginWindow::PinButton, UiDesign.md §5.13b) draws it to mark a window
    // that stays open when another editor is opened. Same 24×24 canvas /
    // 2px stroke as the track-type paths.
    inline const juce::Path& pinPath()
    {
        static const juce::Path pin = []
        {
            juce::Path p;
            p.startNewSubPath (15.0f, 4.5f);
            p.lineTo (11.0f, 8.5f);
            p.lineTo (7.0f, 10.0f);
            p.lineTo (5.5f, 11.5f);
            p.lineTo (12.5f, 18.5f);
            p.lineTo (14.0f, 17.0f);
            p.lineTo (15.5f, 13.0f);
            p.lineTo (19.5f, 9.0f);
            p.startNewSubPath (9.0f, 15.0f);
            p.lineTo (4.5f, 19.5f);
            p.startNewSubPath (14.5f, 4.0f);
            p.lineTo (20.0f, 9.5f);
            return p;
        }();
        return pin;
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

    // The UI display name for an automation parameter, translated at display
    // time. The engine's automationParamDisplayName (Engine.h) also feeds the
    // RPC layer — which intentionally stays English (docs/I18n.md) — so the
    // translation happens on the UI side only. Composed names (plugin / send
    // params) fall back to the English source, which is fine: only the
    // built-in "Volume" / "Pan" / "Mute" tokens have translations.
    inline juce::String translateAutomationParamName(Engine& engine, Track& track,
                                                     const juce::String& paramId)
    {
        return juce::translate(automationParamDisplayName(engine, track, paramId));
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
            return value >= 0.5f ? juce::translate("On") : juce::translate("Off");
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
