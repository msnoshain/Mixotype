#pragma once
#include <JuceHeader.h>
#include "../Audio/Engine.h"
#include "../PluginHost/PluginFactory.h"
#include "../App/ProjectManager.h"
#include "TrackList/TrackPanel.h"
#include "Arrangement/ArrangementView.h"
#include "Arrangement/ArrangementBottomBar.h"
#include "Mixer/MixerPanel.h"
#include "Browser/PluginBrowser.h"
#include "Transport/TransportBar.h"
#include "Common/ToolBarFactory.h"
#include "Windows/NewProjectDialog.h"
#include "Windows/ExportDialog.h"
#include "Windows/MixerWindow.h"
#include "Windows/ProgressDialog.h"
#include "Windows/PreferencesWindow.h"
#include "Windows/WelcomePage.h"
#include "UiHelpers.h"

// The main window content: menu bar, tool bar, track panel, arrangement view,
// mixer and transport bar. Owns the file/project actions (new/open/save/
// import/export), the undo/redo plumbing, global keyboard shortcuts, the
// dirty-project title and the unsaved-changes prompt.
class MainContent : public juce::Component,
                    public juce::MenuBarModel,
                    public juce::KeyListener,
                    public juce::Timer,
                    public juce::DragAndDropContainer,
                    public TextRefreshable
{
public:
    MainContent(juce::AudioDeviceManager& deviceManager,
                Engine& engine,
                PluginFactory& pluginFactory,
                ProjectManager& projectManager);
    ~MainContent() override;

    // MenuBarModel
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex(int topLevelMenuIndex, const juce::String& menuName) override;
    void menuItemSelected(int menuItemID, int topLevelMenuIndex) override;

    // KeyListener (global: Space, Ctrl+S/O/N/Z/Y, Home/End)
    bool keyPressed(const juce::KeyPress& key, juce::Component* originatingComponent) override;

    void resized() override;
    void timerCallback() override;

    // TextRefreshable: the menu items are translated at query time, but the
    // menu bar caches the top-level names — notify it to rebuild, then
    // re-apply the window title (the "Untitled" fallback is translated).
    void refreshTexts() override;

    // Asks the user to save/discard/cancel when the project is dirty, then
    // runs `action` (used for New/Open/Quit). Returns immediately (the
    // confirmation is asynchronous).
    void withUnsavedCheck(const std::function<void()>& action);
    // Refreshes the docked plugin browser after a background scan finished.
    void refreshPluginBrowser() { pluginBrowser.refresh(); }
    // Asks about unsaved changes before quitting (window close button).
    void confirmQuit();

private:
    enum MenuIds
    {
        newProject = 1, openProject, closeProject, saveProject, saveProjectAs,
        importAudio, exportAudio, preferences, projectSettings, cleanCache,
        zoomToFit, zoomIn, zoomOut, undoAction, redoAction, quitApp
    };

    // Top toolbar (standard juce::Toolbar system, see ToolBarFactory): module
    // drag-reordering / per-module show-hide / reset-to-default are provided by JUCE's
    // built-in customisation dialog (triggered with a right-click).
    class ToolbarWithCustomisation : public juce::Toolbar
    {
    public:
        void setFactory(juce::ToolbarItemFactory& factoryToUse) { factory = &factoryToUse; }

        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && factory != nullptr)
                showCustomisationDialog(*factory,
                                        juce::Toolbar::allowIconsOnlyChoice
                                            | juce::Toolbar::showResetToDefaultsButton);
        }

    private:
        juce::ToolbarItemFactory* factory = nullptr;
    };

    juce::AudioDeviceManager& deviceManager;
    Engine& engine;
    PluginFactory& pluginFactory;
    ProjectManager& projectManager;

    juce::MenuBarComponent menuBar;
    ToolbarWithCustomisation toolbar;
    ToolBarFactory toolBarFactory;
    TrackPanel trackPanel;
    ArrangementView arrangementView;
    // The full-width bottom strip of the arrangement band (M/S buttons,
    // height-preset dropdown, timeline zoom slider, h-scrollbar): reaches
    // the window's left edge under the track panel. Declared after
    // arrangementView — its constructor attaches itself to the view.
    ArrangementBottomBar bottomBar{engine, projectManager, arrangementView};
    MixerPanel mixerPanel;
    PluginBrowser pluginBrowser;
    TransportBar transportBar;
    WelcomePage welcomePage; // shown while no project is open

    std::unique_ptr<PreferencesWindow> preferencesWindow;
    std::unique_ptr<NewProjectDialog> newProjectDialog; // non-null while open
    std::unique_ptr<ExportDialog> exportDialog;         // non-null while open
    // Runs an offline export off the message thread (the modal progress
    // window needs the message loop to animate). Joined in the destructor
    // before this object's dependencies (engine / projectManager) die.
    std::unique_ptr<juce::Thread> exportThread;         // non-null while an export runs
    // The floating mixer window (UiDesign.md §5.13c). Declared after
    // mixerPanel so it is destroyed before the panel it hosts.
    std::unique_ptr<MixerWindow> mixerWindow; // non-null while the mixer floats

    // Drag handle between two panels: dragging it resizes the adjacent panel
    // (see resized()). One instance per side panel, configured via setTarget
    // with the panel's width getter/setter (the setter clamps to the panel's
    // own min/max range) and the drag direction: `growsWhenDraggedRight`
    // selects the panel on the bar's LEFT (drag right = widen) vs on its
    // RIGHT (drag right = shrink). Invisible (nothing is painted; the cursor
    // alone signals the drag zone, UiDesign.md §6.3).
    class PanelResizeBar : public juce::Component
    {
    public:
        explicit PanelResizeBar(MainContent& owner)
            : ownerPanel(owner)
        {
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        }

        void setTarget(std::function<int()> getWidth, std::function<void(int)> setWidth,
                       bool growsWhenDraggedRight)
        {
            getPanelWidth = std::move(getWidth);
            setPanelWidth = std::move(setWidth);
            growsRightward = growsWhenDraggedRight;
        }

        void mouseDown(const juce::MouseEvent& e) override
        {
            if (getPanelWidth == nullptr)
                return;
            dragging = true;
            dragStartX = e.getScreenPosition().x;
            dragStartWidth = getPanelWidth();
        }

        void mouseDrag(const juce::MouseEvent& e) override
        {
            if (!dragging || setPanelWidth == nullptr)
                return;
            const int delta = e.getScreenPosition().x - dragStartX;
            setPanelWidth(dragStartWidth + (growsRightward ? delta : -delta));
            ownerPanel.resized();
        }

        void mouseUp(const juce::MouseEvent&) override { dragging = false; }

    private:
        MainContent& ownerPanel;
        std::function<int()> getPanelWidth;
        std::function<void(int)> setPanelWidth;
        bool growsRightward = false;
        bool dragging = false;
        int dragStartX = 0;
        int dragStartWidth = 0;
    };

    PanelResizeBar panelResizeBar;         // right edge: plugin browser
    PanelResizeBar trackPanelResizeBar;    // right edge: track panel

    // Width of the invisible side-panel drag handles (UiDesign.md §6.3).
    static constexpr int resizeBarWidth = 3;

    // Docked track-panel width (drag-resized by trackPanelResizeBar; clamped
    // to [minTrackPanelWidth, maxTrackPanelWidth]). UiDesign.md §6.3.
    int trackPanelWidth = MixotypeLookAndFeel::trackPanelWidth;
    static constexpr int minTrackPanelWidth = 160;
    static constexpr int maxTrackPanelWidth = 400;

    // Panel visibility flags (toggled from the transport-bar panel buttons;
    // UiDesign.md §6.9): a hidden panel gives its area to the arrangement
    // view. Kept across project open/close — a UI preference, not project
    // state.
    bool mixerVisible = true;
    bool browserVisible = true;

    // While set, the mixer panel lives in its own always-on-top window
    // (mixerWindow) instead of the docked bottom bar; the docked area
    // collapses into the arrangement view. The transport-bar mixer toggle
    // then reads "visible" (the mixer IS visible, floating); toggling it off
    // closes the window and hides the mixer. The float state is transient —
    // a project close (welcome state) closes the window first.
    bool mixerFloating = false;
    void floatMixerWindow();

    // Total restored-plugin skeletons at the moment the plugin-load progress
    // window opened (see timerCallback): the denominator of the load progress.
    // 0 = no load in progress. Reset when the last skeleton is ready.
    int pluginLoadTotal = 0;
    // Closes the floating mixer window (reparents the panel back into this
    // layout). `hidePanel` also hides the mixer — the window's close button
    // and the transport-bar toggle take this path (true); the dock button
    // (down-left arrow) and project close pass false, keeping the mixer
    // visible (docked).
    void closeMixerWindow(bool hidePanel);
    // Shows/hides the mixer panel (docked flag + re-layout, or closing the
    // floating window when hiding while floating). Shared by the
    // transport-bar mixer toggle and the mixer header's close button — one
    // path, so both stay in sync (UiDesign.md §5.13c/§6.6).
    void setMixerVisible(bool visible);

    void newProjectAction();
    void openProjectAction();
    void closeProjectAction();
    void saveProjectAction(bool saveAs);
    void importAudioAction();
    void exportAudioAction();
    // Opens the Preferences window; `projectPage` starts it on the Projects
    // page (the Project menu's "Project Settings...") instead of Audio.
    void openPreferences(bool projectPage);
    // Project menu "Clean Cache...": previews the unreferenced files in
    // Audio/, Cache/ and Peak/, asks for confirmation, then deletes them
    // (ProjectManager::previewUnusedFiles / cleanUnusedFiles).
    void cleanCacheAction();
    // Launches the standard "Save Project" file chooser (Untitled.mxp, *.mxp);
    // `onSave` runs on the message thread with the final target when the user
    // picked one (the extension defaults to .mxp). Cancelling runs nothing.
    // Shared by saveProjectAction and the unsaved-changes prompt.
    void launchSaveChooser(const std::function<void(const juce::File&)>& onSave);
    void importFileIntoSelectedTrack(const juce::File& file);
    void showError(const juce::Result& error);
    void updateWindowTitle();
    // Shows the welcome page while no project is open and the DAW panels
    // otherwise (both directions), then re-lays out.
    void updateLayoutForProjectState();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainContent)
};
