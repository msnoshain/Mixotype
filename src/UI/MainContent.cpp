#include "MainContent.h"
#include "Windows/PreferencesWindow.h"
#include "Windows/MessageDialog.h"
#include "Windows/ProgressDialog.h"
#include "MixotypeLookAndFeel.h"
#include "../Utils/AppLogger.h"

namespace
{
    // Compact human-readable byte size for the cache-clean messages
    // ("12.3 MB"), never reaching zero-padded precision.
    juce::String formatBytes(juce::int64 bytes)
    {
        constexpr double kb = 1024.0, mb = kb * 1024, gb = mb * 1024;
        if (bytes >= (juce::int64) gb)
            return juce::String(bytes / gb, 1) + " GB";
        if (bytes >= (juce::int64) mb)
            return juce::String(bytes / mb, 1) + " MB";
        if (bytes >= (juce::int64) kb)
            return juce::String(bytes / kb, 1) + " KB";
        return juce::String(bytes) + " B";
    }

    // Runs an offline export on a worker thread: the render dominates the
    // export time and would freeze the message thread for seconds, which
    // would also freeze the modal progress window (no repaints, no timer
    // callbacks). The progress window is updated through callAsync
    // (throttled — the render reports once per block, 12 updates/second is
    // plenty); the completion callback runs on the message thread the same
    // way. Owned by MainContent, which joins the thread in its destructor
    // before engine / projectManager are destroyed.
    class ExportThread : public juce::Thread
    {
    public:
        ExportThread(ProjectManager& manager, const juce::File& targetFile,
                     const ProjectManager::ExportOptions& options,
                     std::function<void(juce::Result)> onFinished)
            : juce::Thread("Audio Export"),
              manager(manager),
              targetFile(targetFile),
              options(options),
              statusText(juce::translate(options.realTime ? "Exporting audio (real time)..."
                                                          : "Exporting audio...")),
              finished(std::move(onFinished))
        {
        }

        void run() override
        {
            const auto result = manager.exportAudio(targetFile, options,
                [this](double progress)
                {
                    // Called on this thread once per rendered block. The
                    // throttle state lives here, so the queued lambdas capture
                    // only the progress value — never this object (a callback
                    // still queued when the app quits must not dangle).
                    // Returning false aborts the render; the dialog's status
                    // line already says "Cancelling...".
                    if (ProgressDialog::isCancelRequested())
                        return false;
                    const auto now = juce::Time::getMillisecondCounter();
                    if (now - lastProgressUpdate.load() < 80)
                        return true;
                    lastProgressUpdate.store(now);
                    juce::MessageManager::callAsync([progress, status = statusText]
                    {
                        // An update queued before the cancel click must not
                        // overwrite the "Cancelling..." status line. The title
                        // must match the show() call — translated both times,
                        // since the dialog is matched by its title.
                        if (!ProgressDialog::isCancelRequested())
                            ProgressDialog::update(juce::translate("Export"), status, progress);
                    });
                    return true;
                });

            // Completion on the message thread; the callback carries its own
            // SafePointer to the owner, so it is a no-op after a quit that
            // happened mid-export (see the lambda passed from MainContent).
            juce::MessageManager::callAsync([finished = std::move(finished), result]() mutable
            {
                finished(result);
            });
        }

    private:
        ProjectManager& manager;
        juce::File targetFile;
        ProjectManager::ExportOptions options;
        juce::String statusText; // differs between offline and real-time exports
        std::function<void(juce::Result)> finished;
        std::atomic<juce::uint32> lastProgressUpdate{0};
    };
}

MainContent::MainContent(juce::AudioDeviceManager& dm,
                         Engine& e,
                         PluginFactory& pf,
                         ProjectManager& pm)
    : deviceManager(dm), engine(e), pluginFactory(pf), projectManager(pm),
      menuBar(this),
      toolBarFactory(e, pm),
      trackPanel(e, pm),
      arrangementView(e, pm),
      mixerPanel(e, pf, pm),
      pluginBrowser(pf),
      transportBar(e, pm),
      panelResizeBar(*this),
      trackPanelResizeBar(*this)
{
    addAndMakeVisible(menuBar);
    addAndMakeVisible(toolbar);
    addAndMakeVisible(trackPanel);
    addAndMakeVisible(arrangementView);
    addAndMakeVisible(bottomBar);
    addAndMakeVisible(mixerPanel);
    addAndMakeVisible(pluginBrowser);
    addAndMakeVisible(panelResizeBar);
    addAndMakeVisible(trackPanelResizeBar);
    addAndMakeVisible(transportBar);
    addAndMakeVisible(welcomePage);

    // Side-panel resize bars. The browser bar sits to the LEFT of the browser
    // (drag right = squeeze the browser = narrower), so it shrinks on a right
    // drag; the track-panel bar sits to the RIGHT of the track panel (drag
    // right = widen the panel), so it grows on a right drag.
    panelResizeBar.setTarget([this] { return pluginBrowser.getPanelWidth(); },
                             [this](int w) { pluginBrowser.setPanelWidth(w); },
                             false);
    trackPanelResizeBar.setTarget([this] { return trackPanelWidth; },
                                  [this](int w)
                                  {
                                      trackPanelWidth = juce::jlimit(
                                          minTrackPanelWidth, maxTrackPanelWidth, w);
                                  },
                                  true);

    // Side panel: double-clicking a plugin adds it to the selected track
    // (falling back to the first track); dragging it onto a mixer strip adds
    // it there instead.
    pluginBrowser.onPluginSelected = [this](const juce::PluginDescription& desc)
    {
        int trackId = arrangementView.getSelectedTrackId();
        if (engine.getTrack(trackId) == nullptr)
        {
            const auto tracks = engine.getAllTracks();
            if (tracks.empty())
                return;
            trackId = tracks[0]->getId();
        }

        ProjectManager::UndoScope scope(projectManager);
        const auto id = desc.createIdentifierString();
        auto plugin = pluginFactory.createPlugin(id);
        if (plugin == nullptr)
            return;
        engine.addPluginInstanceToTrack(trackId, std::move(plugin), id);
    };

    // Wire cross-panel state: selection sync, the snap grid and the
    // arrangement-view auto-follow toggle. The track panel also reads the
    // arrangement view's lane height / scroll so its rows stay glued to the
    // lanes (frozen-column look). Selection is bidirectional: a click in any
    // panel (track list row / mixer strip blank area) drives the arrangement
    // view, the source of truth, which propagates to the others at 30 Hz
    // (UiDesign.md §8.2). Multi-track selection: Ctrl+click toggles the
    // clicked track in the selection (the panels report the raw click with
    // the modifier; the arrangement view computes the new selection).
    trackPanel.setArrangementView(&arrangementView);
    trackPanel.onTrackClicked = [this](int trackId, bool add)
    {
        arrangementView.clickTrack(trackId, add);
        const auto& sel = arrangementView.getSelectedTracks();
        trackPanel.setSelectedTracks(sel);
        mixerPanel.setSelectedTracks(sel);
    };
    mixerPanel.onTrackClicked = [this](int trackId, bool add)
    {
        arrangementView.clickTrack(trackId, add);
        const auto& sel = arrangementView.getSelectedTracks();
        trackPanel.setSelectedTracks(sel);
        mixerPanel.setSelectedTracks(sel);
    };

    // Project view state (.mxp): the arrangement view's timeline zoom and
    // lane heights ride along in the project file so a saved project reopens
    // with the same view (ProjectFileFormat.md §2/§4). The builder may run on
    // an RPC thread (project.save) — the view serves it from a locked
    // snapshot; the applier runs on the message thread and is skipped when
    // the loaded file is no longer the current project (a newer load or new
    // project took over meanwhile).
    projectManager.viewStateBuilder = [this](juce::ValueTree& root)
    {
        arrangementView.writeViewState(root);
    };
    projectManager.viewStateApplier =
        [this](const juce::ValueTree& root, const juce::File& loadedFile)
    {
        juce::MessageManager::callAsync([this, root, loadedFile]
        {
            if (projectManager.getCurrentFile() == loadedFile)
                arrangementView.applyViewState(root);
        });
    };
    toolBarFactory.onSnapChanged = [this](int snap)
    {
        arrangementView.setSnap(snap);
    };
    toolBarFactory.onFollowChanged = [this](bool follow)
    {
        arrangementView.setFollowPlayhead(follow);
    };
    toolBarFactory.queryFollowPlayhead = [this] { return arrangementView.isFollowingPlayhead(); };
    toolBarFactory.onTimebaseChanged = [this](ArrangementView::Timebase timebase)
    {
        arrangementView.setTimebase(timebase);
    };
    toolBarFactory.queryTimebase = [this] { return arrangementView.getTimebase(); };

    // Mouse tool module: the arrangement view's tool state, projected at
    // 30 Hz by the module.
    toolBarFactory.onToolChanged = [this](ArrangementView::Tool t)
    {
        arrangementView.setTool(t);
    };
    toolBarFactory.queryTool = [this] { return arrangementView.getTool(); };

    // Clip toolbar modules (UiDesign.md §6.8): queries feed the modules'
    // 30 Hz enable/state projection; the actions forward to the arrangement
    // view's batch operations (one undo step per invocation, value editor
    // for the parameter-carrying ones).
    toolBarFactory.queryClipSelectionCount =
        [this] { return arrangementView.getSelectedClipCount(); };
    toolBarFactory.queryClipPrimaryMuted =
        [this] { return arrangementView.isPrimaryClipMuted(); };
    toolBarFactory.queryClipPrimaryReversed =
        [this] { return arrangementView.isPrimaryClipReversed(); };
    toolBarFactory.queryClipCanCrossfade =
        [this] { return arrangementView.hasCrossfadeCandidate(); };
    toolBarFactory.onClipSplit = [this] { arrangementView.toolbarSplitAtPlayhead(); };
    toolBarFactory.onClipToggleMuted = [this] { arrangementView.toolbarToggleMuted(); };
    toolBarFactory.onClipNormalize = [this] { arrangementView.toolbarNormalize(); };
    toolBarFactory.onClipToggleReverse = [this] { arrangementView.toolbarToggleReversed(); };
    toolBarFactory.onClipStretch = [this] { arrangementView.toolbarStretch(); };
    toolBarFactory.onClipPitchShift = [this] { arrangementView.toolbarPitchShift(); };
    toolBarFactory.onClipCrossfade = [this] { arrangementView.toolbarCrossfade(); };

    // Toolbar: modules registered via the factory (layout persistence can later be saved
    // through toolbar.toString()).
    // Right-click the toolbar → JUCE customisation dialog (module drag-reorder /
    // show-hide individually / reset to default).
    toolbar.setFactory(toolBarFactory);
    toolbar.addDefaultItems(toolBarFactory);

    // Transport-bar panel toggles: MainContent owns the visibility flags and
    // re-lays out when they flip; the buttons project the flags back at 30 Hz.
    // The mixer toggle and the mixer header's close button share one path
    // (setMixerVisible), so hiding via either stays in sync.
    transportBar.onMixerVisibleChanged = [this](bool visible) { setMixerVisible(visible); };
    transportBar.queryMixerVisible = [this] { return mixerVisible || mixerFloating; };
    transportBar.onBrowserVisibleChanged = [this](bool visible)
    {
        browserVisible = visible;
        resized();
    };
    transportBar.queryBrowserVisible = [this] { return browserVisible; };

    // Mixer header undock button: pops the mixer out of the bottom bar into a
    // floating always-on-top window (UiDesign.md §5.13c).
    mixerPanel.onUndockRequested = [this] { floatMixerWindow(); };
    // Mixer header close button: hides the mixer — the same path as the
    // transport-bar mixer toggle (UiDesign.md §6.6).
    mixerPanel.onCloseRequested = [this] { setMixerVisible(false); };

    // Welcome page: the New/Open buttons run the same file actions as the menu.
    welcomePage.onNewProject = [this] { newProjectAction(); };
    welcomePage.onOpenProject = [this] { openProjectAction(); };

    // Global keyboard shortcuts arrive via the parent-chain key dispatch:
    // keys not consumed by a focused child bubble up to this component.
    addKeyListener(this);

    startTimerHz(4); // title / selection sync

    // Initial state: without a project the app shows the welcome page (the
    // DAW panels stay hidden until one is created or loaded).
    updateLayoutForProjectState();
}

MainContent::~MainContent()
{
    removeKeyListener(this);
    stopTimer();

    // Drop the view-state callbacks before this object dies: ProjectManager
    // outlives MainContent (owned by the app), so an RPC project.save still
    // in flight during shutdown must not fire into a half-destroyed UI (the
    // same "never fire into a half-destroyed app" rule as shutdown()).
    projectManager.viewStateBuilder = nullptr;
    projectManager.viewStateApplier = nullptr;

    // Join a still-running export before this object's dependencies (engine /
    // projectManager) are destroyed: quitting while exporting waits for the
    // export to finish — the same behaviour as when the render used to run
    // synchronously on the message thread.
    if (exportThread != nullptr)
        exportThread->stopThread(-1);
}

juce::StringArray MainContent::getMenuBarNames()
{
    // Menu names and items are translated at query time (the menu bar and the
    // popup menus re-query on every open), so a language switch needs no
    // rebuild beyond repainting the open menu bar.
    return { juce::translate("File"), juce::translate("Edit"),
             juce::translate("View"), juce::translate("Project") };
}

juce::PopupMenu MainContent::getMenuForIndex(int topLevelMenuIndex, const juce::String&)
{
    juce::PopupMenu menu;
    const bool hasProject = projectManager.isProjectOpen();

    if (topLevelMenuIndex == 0) // File
    {
        menu.addItem(juce::PopupMenu::Item(juce::translate("New Project")).setID(newProject));
        menu.addItem(juce::PopupMenu::Item(juce::translate("Open Project...")).setID(openProject));
        menu.addItem(juce::PopupMenu::Item(juce::translate("Close Project")).setID(closeProject)
                         .setEnabled(hasProject));
        menu.addSeparator();
        menu.addItem(juce::PopupMenu::Item(juce::translate("Save Project")).setID(saveProject)
                         .setEnabled(hasProject));
        menu.addItem(juce::PopupMenu::Item(juce::translate("Save Project As..."))
                         .setID(saveProjectAs)
                         .setEnabled(hasProject));
        menu.addSeparator();
        menu.addItem(juce::PopupMenu::Item(juce::translate("Import Audio...")).setID(importAudio)
                         .setEnabled(hasProject));
        menu.addItem(juce::PopupMenu::Item(juce::translate("Export / Bounce..."))
                         .setID(exportAudio)
                         .setEnabled(hasProject));
        menu.addSeparator();
        menu.addItem(juce::PopupMenu::Item(juce::translate("Preferences..."))
                         .setID(preferences));
        menu.addSeparator();
        menu.addItem(juce::PopupMenu::Item(juce::translate("Quit")).setID(quitApp));
    }
    else if (topLevelMenuIndex == 1) // Edit
    {
        menu.addItem(juce::PopupMenu::Item(juce::translate("Undo")).setID(undoAction)
                         .setEnabled(hasProject && projectManager.canUndo()));
        menu.addItem(juce::PopupMenu::Item(juce::translate("Redo")).setID(redoAction)
                         .setEnabled(hasProject && projectManager.canRedo()));
    }
    else if (topLevelMenuIndex == 2) // View
    {
        menu.addItem(juce::PopupMenu::Item(juce::translate("Zoom In")).setID(zoomIn)
                         .setEnabled(hasProject));
        menu.addItem(juce::PopupMenu::Item(juce::translate("Zoom Out")).setID(zoomOut)
                         .setEnabled(hasProject));
        menu.addItem(juce::PopupMenu::Item(juce::translate("Zoom to Fit")).setID(zoomToFit)
                         .setEnabled(hasProject));
    }
    else if (topLevelMenuIndex == 3) // Project
    {
        // Project-scoped actions: the settings page edits the CURRENT project
        // (disabled without one, like Save), the cache clean needs a saved
        // project directory (Audio//Cache//Peak/ live next to the .mxp).
        menu.addItem(juce::PopupMenu::Item(juce::translate("Project Settings..."))
                         .setID(projectSettings)
                         .setEnabled(hasProject));
        menu.addItem(juce::PopupMenu::Item(juce::translate("Clean Cache...")).setID(cleanCache)
                         .setEnabled(hasProject
                                     && projectManager.getCurrentFile().existsAsFile()));
    }

    return menu;
}

void MainContent::menuItemSelected(int menuItemID, int)
{
    switch (menuItemID)
    {
        case newProject:    newProjectAction(); break;
        case openProject:   openProjectAction(); break;
        case closeProject:  closeProjectAction(); break;
        case saveProject:   saveProjectAction(false); break;
        case saveProjectAs: saveProjectAction(true); break;
        case importAudio:   importAudioAction(); break;
        case exportAudio:   exportAudioAction(); break;
        case preferences:  openPreferences(false); break;
        case projectSettings: openPreferences(true); break;
        case cleanCache:    cleanCacheAction(); break;
        case zoomIn:        arrangementView.zoomHorizontal(1.0 / 1.25); break;
        case zoomOut:       arrangementView.zoomHorizontal(1.25); break;
        case zoomToFit:     arrangementView.zoomToFit(); break;
        case undoAction:    projectManager.undo(); break;
        case redoAction:    projectManager.redo(); break;
        case quitApp:       confirmQuit(); break;
        default: break;
    }
}

bool MainContent::keyPressed(const juce::KeyPress& key, juce::Component*)
{
    const auto mods = key.getModifiers();
    const bool ctrl = mods.isCommandDown(); // Ctrl on Windows
    const auto code = key.getKeyCode();

    // New / Open work in both states (they are the way in from the welcome page).
    if (ctrl && code == 'O') { openProjectAction(); return true; }
    if (ctrl && code == 'N') { newProjectAction(); return true; }

    if (!projectManager.isProjectOpen())
        return false; // all other shortcuts require a project

    if (code == juce::KeyPress::spaceKey)
    {
        if (engine.isPlaying())
            engine.pause();
        else
            engine.play();
        return true;
    }
    if (ctrl && code == 'S') { saveProjectAction(mods.isShiftDown()); return true; }
    if (ctrl && code == 'W') { closeProjectAction(); return true; }
    if (ctrl && code == 'Z')
    {
        if (mods.isShiftDown())
            projectManager.redo();
        else
            projectManager.undo();
        return true;
    }
    if (ctrl && code == 'Y') { projectManager.redo(); return true; }
    if (code == juce::KeyPress::homeKey) { engine.setPosition(0); return true; }
    if (code == juce::KeyPress::endKey)
    {
        engine.setPosition(arrangementView.projectEnd());
        return true;
    }
    return false;
}

void MainContent::refreshTexts()
{
    // The menu items are translated at query time; notifying the model makes
    // the menu bar re-query the (translated) top-level names. The toolbar's
    // items refresh themselves via their own TextRefreshable implementations.
    menuItemsChanged();
    updateWindowTitle();
}

void MainContent::resized()
{
    auto area = getLocalBounds();
    menuBar.setBounds(area.removeFromTop(MixotypeLookAndFeel::menuBarHeight));

    if (!projectManager.isProjectOpen())
    {
        // Welcome state: the welcome page fills everything below the menu bar.
        welcomePage.setBounds(area);
        return;
    }

    // Main layout (UiDesign.md §6.2):
    //   Menu Bar fixed 28px → Tool Bar fixed 36px → Track Panel 220px default
    //   (draggable 160-400) | Arrangement stretches | Plugin Browser 300px
    //   default (draggable 180-500) → Mixer height draggable (300-800) →
    //   Transport fixed 52px
    toolbar.setBounds(area.removeFromTop(MixotypeLookAndFeel::toolBarHeight));
    transportBar.setBounds(area.removeFromBottom(MixotypeLookAndFeel::transportBarHeight));
    // Hidden panels (transport-bar toggles) give their area to the
    // arrangement view; the mixer/browser sizes are remembered for the next
    // time they are shown. Visibility follows the same flags here (not just
    // bounds): a hidden panel must not stay painted on top of the enlarged
    // arrangement view.
    // While floating, the panel lives in its own window — neither its bounds
    // nor its visibility are touched here (a setBounds would fight the
    // window's layout, since the bounds are relative to the actual parent);
    // its docked area goes to the arrangement view.
    if (! mixerFloating)
    {
        mixerPanel.setVisible(mixerVisible);
        if (mixerVisible)
            mixerPanel.setBounds(area.removeFromBottom(mixerPanel.getMixerHeight()));
    }
    // The arrangement band's bottom strip spans the full window width (under
    // the track panel, the arrangement view and the plugin browser — the
    // global M/S buttons sit over the track-header area).
    bottomBar.setBounds(area.removeFromBottom(MixotypeLookAndFeel::zoomStripHeight));
    trackPanel.setBounds(area.removeFromLeft(trackPanelWidth));
    trackPanelResizeBar.setBounds(area.removeFromLeft(resizeBarWidth)); // invisible drag handle
    // Docked plugin browser on the right, with a drag handle on its left
    // edge; the arrangement view takes whatever is left in the middle.
    pluginBrowser.setVisible(browserVisible);
    panelResizeBar.setVisible(browserVisible);
    if (browserVisible)
    {
        pluginBrowser.setBounds(area.removeFromRight(pluginBrowser.getPanelWidth()));
        panelResizeBar.setBounds(area.removeFromRight(resizeBarWidth)); // invisible drag handle
    }
    arrangementView.setBounds(area);
}

void MainContent::timerCallback()
{
    // Restored plugin skeletons are instantiated one per 30 Hz arrangement
    // scan tick (ProjectManager::processNextPendingPlugin); keep the modal
    // progress window visible while any remain and close it when the last one
    // is ready (or the project is gone). The total is captured on first sight
    // — every restored plugin is still a skeleton right after a load.
    // Translated every tick: the window title doubles as the dialog's
    // identity, so it must stay the same string across the whole load.
    const auto title = juce::translate("Loading Plugins");
    const int pending = projectManager.isProjectOpen()
                            ? projectManager.getPendingPluginCount() : 0;
    if (pending > 0)
    {
        if (pluginLoadTotal == 0)
            pluginLoadTotal = pending; // first sight: every restored plugin is still a skeleton
        // Idempotent (same title keeps the open window) and re-opens the
        // window if another operation replaced or closed it meanwhile.
        ProgressDialog::show(title, juce::translate("Loading plugins..."));
        const double progress = juce::jlimit(
            0.0, 1.0, (double) (pluginLoadTotal - pending) / juce::jmax(1, pluginLoadTotal));
        ProgressDialog::update(title,
                               juce::translate("Loading plugins ({1}/{2})")
                                   .replace("{1}", juce::String(pluginLoadTotal - pending))
                                   .replace("{2}", juce::String(pluginLoadTotal)),
                               progress);
    }
    else
    {
        pluginLoadTotal = 0;
        // Title-scoped: never dismiss a window this controller did not open
        // (e.g. the export progress window, which is open at the same time).
        ProgressDialog::dismiss(title);
    }

    if (projectManager.isProjectOpen())
    {
        // Keep the track panel and mixer selection in sync with the
        // arrangement view (the source of truth for the selection: clicks
        // anywhere — arrangement lanes, track list rows, mixer strips — are
        // reflected into it, and this loop propagates the result). The mixer
        // strips draw the accent highlight of the selected channel(s)
        // (UiDesign.md §8.2); the per-panel compare makes this a no-op when
        // nothing changed.
        if (trackPanel.getSelectedTracks() != arrangementView.getSelectedTracks())
            trackPanel.setSelectedTracks(arrangementView.getSelectedTracks());
        if (mixerPanel.getSelectedTracks() != arrangementView.getSelectedTracks())
            mixerPanel.setSelectedTracks(arrangementView.getSelectedTracks());
    }

    updateWindowTitle();
}

void MainContent::updateWindowTitle()
{
    juce::String title;
    if (!projectManager.isProjectOpen())
    {
        title = ProjectInfo::projectName; // no project: bare app name
    }
    else
    {
        const auto name = projectManager.getCurrentFile().existsAsFile()
                          ? projectManager.getCurrentFile().getFileNameWithoutExtension()
                          : juce::translate("Untitled");
        title = juce::String(ProjectInfo::projectName) + " - " + name
                + (projectManager.isDirty() ? " *" : "");
    }
    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        if (window->getName() != title)
            window->setName(title);
}

void MainContent::updateLayoutForProjectState()
{
    // The menu bar stays in both states; everything else is swapped as a
    // whole: DAW panels while a project is open, the welcome page otherwise.
    const bool projectOpen = projectManager.isProjectOpen();

    // A floating mixer belongs to the DAW state: leaving it (project closed)
    // closes the window first, so the welcome state is always window-less.
    // The mixer's visibility choice is preserved for the next project.
    if (! projectOpen && mixerFloating)
        closeMixerWindow(false);
    toolbar.setVisible(projectOpen);
    trackPanel.setVisible(projectOpen);
    arrangementView.setVisible(projectOpen);
    mixerPanel.setVisible(projectOpen && mixerVisible);
    pluginBrowser.setVisible(projectOpen && browserVisible);
    transportBar.setVisible(projectOpen);
    panelResizeBar.setVisible(projectOpen && browserVisible);
    trackPanelResizeBar.setVisible(projectOpen);
    welcomePage.setVisible(!projectOpen);

    resized();
}

//==============================================================================
// Floating mixer window (UiDesign.md §5.13c)

// Shows/hides the mixer panel — the single path shared by the transport-bar
// mixer toggle and the mixer header's close button. Floating: the toggle
// reads "visible" (the mixer IS visible, in its own window); hiding closes
// the window (same path as the window's close button). Showing while
// floating is a no-op — there is nothing to re-show.
void MainContent::setMixerVisible(bool visible)
{
    if (mixerFloating)
    {
        if (! visible)
            closeMixerWindow(true);
        return;
    }
    mixerVisible = visible;
    resized();
}

void MainContent::floatMixerWindow()
{
    if (mixerWindow != nullptr || ! projectManager.isProjectOpen())
        return; // already floating, or no DAW state to float from

    mixerFloating = true;
    // The header undock/close buttons are dead affordances while floating;
    // the window's own title bar carries the dock / hide buttons.
    mixerPanel.setHeaderButtonsVisible(false);
    // The window reparents the panel into its content (setContentNonOwned).
    // Down-left arrow: dock back to the bottom bar; close: hide the mixer.
    mixerWindow = std::make_unique<MixerWindow>(
        mixerPanel, *this,
        [this] { closeMixerWindow(false); },
        [this] { closeMixerWindow(true); });
    resized(); // the docked bottom area collapses into the arrangement view
}

void MainContent::closeMixerWindow(bool hidePanel)
{
    if (mixerWindow == nullptr)
        return;

    // Remember the floating height (clamped to the mixer's range) for the
    // next time the docked bar is shown via the transport-bar toggle.
    if (auto* content = mixerWindow->getContentComponent())
        mixerPanel.setMixerHeight(content->getHeight());

    mixerFloating = false;
    mixerPanel.setHeaderButtonsVisible(true);
    addAndMakeVisible(mixerPanel); // reparent the panel back into this layout
    mixerWindow.reset();           // the window does not own the panel
    if (hidePanel)
        mixerVisible = false;
    resized();
}

//==============================================================================
// Unsaved-changes confirmation

void MainContent::withUnsavedCheck(const std::function<void()>& action)
{
    if (!projectManager.isDirty())
    {
        action();
        return;
    }

    // Custom confirmation dialog (ChromeWindow); the choice arrives
    // asynchronously via the callback on the message thread.
    MessageDialog::showYesNoCancel(
        juce::translate("Unsaved Changes"),
        juce::translate("The project has unsaved changes. Save them before continuing?"),
        [this, action](MessageDialog::Result choice)
        {
            if (choice == MessageDialog::Result::yes)
            {
                const auto current = projectManager.getCurrentFile();
                if (current.existsAsFile())
                {
                    const auto error = projectManager.save(current);
                    if (error.failed())
                    {
                        showError(error);
                        return; // save failed: do not run the action
                    }
                    action();
                    return;
                }

                // No file yet: ask where to save, then run the action.
                launchSaveChooser([this, action](const juce::File& target)
                {
                    const auto error = projectManager.save(target);
                    if (error.failed())
                        showError(error);
                    else
                        action();
                });
            }
            else if (choice == MessageDialog::Result::no)
            {
                action();
            }
        });
}

void MainContent::confirmQuit()
{
    withUnsavedCheck([this] { JUCEApplication::getInstance()->systemRequestedQuit(); });
}

//==============================================================================
// File actions

void MainContent::newProjectAction()
{
    withUnsavedCheck([this]
    {
        // Ask for the project settings first (name / location / sample rate /
        // bit depth); the project directory is created only on confirmation.
        newProjectDialog = std::make_unique<NewProjectDialog>(
            engine.getEffectiveSampleRate(),
            [this](const juce::String& name, const juce::File& location,
                   double rate, int bits, bool copyAudio)
            {
                // 1. Switch the device to the requested rate and reset the
                // engine; failure aborts before anything is created.
                engine.stop();
                auto error = projectManager.newProject(rate, bits);
                if (error.failed())
                {
                    showError(error);
                    return;
                }
                projectManager.setCopyAudioOnImport(copyAudio);

                // 2. Create the project directory (Name/Name.mxp + Audio/ +
                // Cache/ is implied by the saved .mxp) and save the fresh
                // project so the file reference is established immediately.
                const auto legalName = juce::File::createLegalFileName(name);
                const auto projectDir = location.getChildFile(legalName);
                if (!projectDir.createDirectory().wasOk())
                {
                    showError(juce::Result::fail(
                        juce::translate("Cannot create the project folder:\n{1}")
                            .replace("{1}", projectDir.getFullPathName())));
                    return;
                }

                projectManager.setProjectName(name);
                error = projectManager.save(projectDir.getChildFile(legalName + ".mxp"));
                if (error.failed())
                    showError(error);
                else
                    MIXO_LOG("project: created " << projectDir.getFullPathName());

                // Switch to the DAW layout FIRST, then fit: zoomToFit divides
                // by the view's width, and until updateLayoutForProjectState
                // sizes the panels the arrangement view is still 0x0 (the
                // welcome state only lays out the welcome page). Zooming a
                // zero-width view produced samplesPerPixel=inf, and the
                // ruler's bar-label step looped forever on it.
                updateLayoutForProjectState(); // welcome page -> DAW panels
                arrangementView.zoomToFit();
                juce::MessageManager::callAsync([this] { newProjectDialog.reset(); });
            });
    });
}

void MainContent::openProjectAction()
{
    withUnsavedCheck([this]
    {
        engine.stop(); // load requires a stopped transport

        // The chooser must outlive the async dialog: destroying it cancels the
        // selection, so keep it alive by capturing it in the callback lambda.
        auto chooser = std::make_shared<juce::FileChooser>(
            juce::translate("Open Project"),
            juce::File::getSpecialLocation(juce::File::userHomeDirectory),
            "*.mxp");
        auto* raw = chooser.get();
        raw->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this, chooser](const juce::FileChooser& fc)
        {
            if (fc.getResult().existsAsFile())
            {
                const auto error = projectManager.load(fc.getResult());
                if (error.failed())
                    showError(error);
                else
                {
                    MIXO_LOG("project: loaded " << fc.getResult().getFullPathName());
                    updateLayoutForProjectState(); // welcome page -> DAW panels
                }
                arrangementView.zoomToFit();
            }
        });
    });
}

void MainContent::saveProjectAction(bool saveAs)
{
    const auto current = projectManager.getCurrentFile();
    if (!saveAs && current.existsAsFile())
    {
        const auto error = projectManager.save(current);
        if (error.failed())
            showError(error);
        return;
    }

    launchSaveChooser([this](const juce::File& target)
    {
        const auto error = projectManager.save(target);
        if (error.failed())
            showError(error);
        else
            MIXO_LOG("project: saved " << target.getFullPathName());
    });
}

void MainContent::launchSaveChooser(const std::function<void(const juce::File&)>& onSave)
{
    // The chooser must outlive the async dialog (destroying it cancels the
    // selection), so it is captured by the callback lambda.
    auto chooser = std::make_shared<juce::FileChooser>(
        juce::translate("Save Project"),
        juce::File::getSpecialLocation(juce::File::userHomeDirectory)
            .getChildFile("Untitled.mxp"),
        "*.mxp");
    auto* raw = chooser.get();
    raw->launchAsync(juce::FileBrowserComponent::saveMode
                         | juce::FileBrowserComponent::canSelectFiles,
                     [chooser, onSave](const juce::FileChooser& fc)
    {
        auto target = fc.getResult();
        if (target == juce::File{})
            return; // cancelled
        if (target.getFileExtension().isEmpty())
            target = target.withFileExtension("mxp");
        onSave(target);
    });
}

void MainContent::importAudioAction()
{
    // The chooser must outlive the async dialog (destroying it cancels the
    // selection), so it is captured by the callback lambda.
    auto chooser = std::make_shared<juce::FileChooser>(
        juce::translate("Import Audio"),
        juce::File::getSpecialLocation(juce::File::userHomeDirectory),
        "*.wav;*.flac;*.ogg;*.mp3;*.aiff");
    auto* raw = chooser.get();
    raw->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                     [this, chooser](const juce::FileChooser& fc)
    {
        if (fc.getResult().existsAsFile())
            importFileIntoSelectedTrack(fc.getResult());
    });
}

void MainContent::exportAudioAction()
{
    const bool loopAvailable = engine.isLoopEnabled()
                               && engine.getLoopEnd() > engine.getLoopStart();

    // Default output: <project dir>/Export/<project name>.wav when the project
    // is saved, the user's home otherwise.
    const auto current = projectManager.getCurrentFile();
    const juce::File defaultPath = current.existsAsFile()
        ? current.getParentDirectory().getChildFile("Export").getChildFile(
              current.getFileNameWithoutExtension() + ".wav")
        : juce::File::getSpecialLocation(juce::File::userHomeDirectory)
              .getChildFile("Mixotype_Export.wav");

    exportDialog = std::make_unique<ExportDialog>(
        projectManager.getBitDepth(),
        projectManager.getProjectSampleRate(),
        loopAvailable,
        defaultPath,
        [this](const juce::File& target, const ProjectManager::ExportOptions& options)
        {
            engine.stop(); // the offline render must start from a stopped transport

            // The render runs on a worker thread so the message thread keeps
            // dispatching: the modal progress window animates and the app
            // stays responsive to RPC. Progress updates and the completion
            // come back via callAsync; the SafePointer in the completion
            // callback guards a quit that happens mid-export (the destructor
            // joins the worker, see above).
            ProgressDialog::show(juce::translate("Export"),
                                 juce::translate(options.realTime
                                                     ? "Exporting audio (real time)..."
                                                     : "Exporting audio..."),
                                 true); // cancellable
            // Hoisted to a local: `this` inside the nested lambda's capture
            // initialiser resolves to the enclosing lambda's closure, not to
            // MainContent (MSVC C2440), so the SafePointer is built here.
            const auto ownerPtr = juce::Component::SafePointer<MainContent>(this);
            exportThread = std::make_unique<ExportThread>(
                projectManager, target, options,
                [owner = ownerPtr, target](juce::Result error)
                {
                    if (owner == nullptr)
                        return; // the app quit while the export was running
                    if (error.failed())
                    {
                        // A user-initiated cancel is not an error: the export
                        // already removed its temporary files, so just close
                        // the window without alarming the user.
                        if (!ProgressDialog::isCancelRequested())
                            owner->showError(error);
                    }
                    else
                    {
                        MIXO_LOG("project: exported " << target.getFullPathName());
                    }
                    ProgressDialog::dismiss();
                    owner->exportDialog.reset();
                });
            exportThread->startThread();
        });
}

void MainContent::closeProjectAction()
{
    if (!projectManager.isProjectOpen())
        return; // nothing to close in the welcome state

    // Close = discard the current project (after the unsaved prompt) and
    // return to the no-project welcome page.
    withUnsavedCheck([this]
    {
        projectManager.closeProject();
        updateLayoutForProjectState(); // DAW panels -> welcome page
    });
}

void MainContent::openPreferences(bool projectPage)
{
    if (preferencesWindow == nullptr)
    {
        preferencesWindow = std::make_unique<PreferencesWindow>(deviceManager,
                                                                pluginFactory.getScanner(),
                                                                projectManager);
        if (projectPage)
            preferencesWindow->showProjectSettingsPage();
        return; // the constructor shows the window
    }

    if (projectPage)
        preferencesWindow->showProjectSettingsPage();
    preferencesWindow->setVisible(true);
    preferencesWindow->toFront(true);
}

void MainContent::cleanCacheAction()
{
    // Unsaved projects have no project directory (Audio//Cache//Peak/ live
    // next to the .mxp); the menu item is disabled then, but guard anyway.
    if (!projectManager.isProjectOpen() || !projectManager.getCurrentFile().existsAsFile())
        return;

    // Preview first, so the confirmation can state what would be removed.
    ProjectManager::CleanSummary preview;
    const auto previewError = projectManager.previewUnusedFiles(preview);
    if (previewError.failed())
    {
        showError(previewError);
        return;
    }
    if (preview.totalFiles() == 0)
    {
        MessageDialog::showInfo(juce::translate("Clean Cache"),
                                juce::translate("All audio, cache and peak files are still "
                                                "referenced - nothing to clean."));
        return;
    }

    MessageDialog::showYesNoCancel(
        juce::translate("Clean Cache"),
        juce::translate("Remove {1} unreferenced file(s) ({2}) from the Audio/, Cache/ "
                        "and Peak/ folders?\n\nFiles referenced by the project or by "
                        "any undo/redo step are kept.")
            .replace("{1}", juce::String(preview.totalFiles()))
            .replace("{2}", formatBytes(preview.freedBytes)),
        [this](MessageDialog::Result choice)
        {
            if (choice != MessageDialog::Result::yes)
                return; // No / Cancel keep everything

            // Deletion re-scans, so a snapshot created while the dialog was up
            // (e.g. an RPC edit) protects its files too.
            ProjectManager::CleanSummary summary;
            const auto error = projectManager.cleanUnusedFiles(summary);
            if (error.failed())
            {
                showError(error);
                return;
            }
            MIXO_LOG("project: cleaned " << summary.totalFiles() << " unreferenced file(s)");
            MessageDialog::showInfo(juce::translate("Clean Cache"),
                                    juce::translate("Removed {1} unreferenced file(s) ({2}).")
                                        .replace("{1}", juce::String(summary.totalFiles()))
                                        .replace("{2}", formatBytes(summary.freedBytes)));
        });
}

void MainContent::importFileIntoSelectedTrack(const juce::File& file)
{
    // Target: the selected track, or the first track
    int trackId = arrangementView.getSelectedTrackId();
    auto* track = engine.getTrack(trackId);
    if (track == nullptr)
    {
        const auto tracks = engine.getAllTracks();
        if (tracks.empty())
        {
            MessageDialog::showWarning(juce::translate("Import failed"),
                                       juce::translate("Create a track first, then import "
                                                       "audio."));
            return;
        }
        track = tracks[0];
        trackId = track->getId();
    }

    // Group/FX tracks carry only routed audio, never clips.
    if (track->getType() == Track::Type::Group || track->getType() == Track::Type::FX)
    {
        MessageDialog::showWarning(juce::translate("Import failed"),
                                   juce::translate("Group and FX tracks cannot hold audio "
                                                   "clips."));
        return;
    }

    const juce::int64 time = arrangementView.snapTime(engine.getPosition());

    ProjectManager::UndoScope scope(projectManager);
    const int clipIndex = arrangementView.importFileAt(file, trackId, time);

    if (clipIndex < 0)
    {
        MessageDialog::showWarning(juce::translate("Import failed"),
                                   juce::translate("Cannot load audio file:\n{1}")
                                       .replace("{1}", file.getFullPathName()));
    }
}

void MainContent::showError(const juce::Result& error)
{
    MessageDialog::showWarning("Mixotype", error.getErrorMessage());
}
