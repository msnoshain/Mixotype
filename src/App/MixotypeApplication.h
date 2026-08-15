#pragma once
#include <JuceHeader.h>
#include "../UI/MainContent.h"
#include "../UI/MixotypeLookAndFeel.h"
#include "../UI/Windows/StartupWindow.h"
#include "../Audio/Engine.h"
#include "../PluginHost/PluginScanner.h"
#include "../PluginHost/PluginFactory.h"
#include "../ControlAPI/CommandDispatcher.h"
#include "../ControlAPI/JsonRpcServer.h"
#include "../ControlAPI/AudioMonitor.h"
#include "ProjectManager.h"
#include "StartupSequence.h"
#include "../Utils/AppLogger.h"
#include "../Utils/AppSettings.h"
#include "../Utils/I18n.h"

class MixotypeApplication : public juce::JUCEApplication
{
public:
    MixotypeApplication() = default;

    const juce::String getApplicationName() override { return ProjectInfo::projectName; }
    // Command-line flag that runs the app as a headless plugin-scan subprocess.
    static inline const juce::String scanPluginsFlag = "--scan-plugins";

    const juce::String getApplicationVersion() override { return ProjectInfo::versionString; }
    bool moreThanOneInstanceAllowed() override
    {
        // The plugin-scan subprocess must be able to run alongside the main
        // instance; every other second instance should be rejected.
        return juce::JUCEApplication::getCommandLineParameters().contains(scanPluginsFlag);
    }

    void initialise(const juce::String& commandLine) override
    {
        // Headless scan mode: scan plugins in a subprocess and quit. The scan
        // is SEH-protected so a crashing plugin cannot take down the process.
        if (commandLine.contains(scanPluginsFlag))
        {
            PluginScanner scanner;
            // Incremental scan: load the existing cache first. JUCE's
            // PluginDirectoryScanner then skips every cached plugin whose file
            // modification time is unchanged (isListingUpToDate), instantiating
            // only new or modified plugin files — a rescan after installing a
            // plugin is seconds, not a full re-scan of every installed plugin.
            // Without this, the empty list would force a full re-scan every time.
            scanner.loadCachedList();
            const int result = MixotypeScanWithCrashProtection(scanner);
            scanner.scanCompleted();
            scanner.saveListToXml(PluginScanner::getCacheFile());
            MIXO_LOG("plugins: scan subprocess finished (" << (result != 0 ? "crashed plugin skipped" : "ok")
                << "), " << scanner.getPluginList().getNumTypes() << " plugins cached");
            quit();
            return;
        }

        // Install the UI language before anything draws: the translation
        // table comes from <exe>/lang/ (I18n); English is the source
        // language and needs no table.
        I18n::applyLanguage(AppSettings::get().language);

        juce::LookAndFeel::setDefaultLookAndFeel(&lookAndFeel);
        MIXO_LOG("init: look and feel");

        // Splash + ordered startup: audio devices -> engine -> plugin cache /
        // scan, with every step logged into the splash console. The main
        // window is created only when the sequence completes (the plugin scan
        // can take a minute; a timeout lets the app start without it).
        startupWindow = std::make_unique<StartupWindow>();
        startupSequence = std::make_unique<StartupSequence>(
            deviceManager, engine, pluginScanner,
            [this](const juce::String& line)
            {
                if (startupWindow != nullptr)
                    startupWindow->log(line);
                MIXO_LOG("startup: " << line);
            },
            [this] { finishStartup(); });
        startupWindow->onAborted = [this] { quit(); }; // closing the splash aborts
        startupSequence->start();
    }

    // Creates everything that was deferred until startup completed. Runs on
    // the message thread (from the StartupSequence's completion callback).
    void finishStartup()
    {
        if (startupDone)
            return; // idempotent: scan timeout + late completion
        startupDone = true;

        pluginFactory = std::make_unique<PluginFactory>(pluginScanner);
        projectManager = std::make_unique<ProjectManager>(engine, *pluginFactory, deviceManager);
        dispatcher = std::make_unique<CommandDispatcher>(engine, *pluginFactory, *projectManager);
        dispatcher->setDeviceManager(&deviceManager);
        dispatcher->setAudioMonitor(&audioMonitor);
        engine.setAudioMonitor(&audioMonitor);

        rpcServer = std::make_unique<JsonRpcServer>(JsonRpcServer::defaultPort);
        rpcServer->start(*dispatcher);
        MIXO_LOG("init: RPC server on port " << JsonRpcServer::defaultPort);

        mainWindow = std::make_unique<MainWindow>(getApplicationName(), deviceManager, engine,
                                                  *pluginFactory, *projectManager);
        MIXO_LOG("init: main window created");

        startupSequence = nullptr; // stops the timer, drops the scan callback
        startupWindow = nullptr;

        // If a scan is still running (startup continued via the timeout), keep
        // a completion hook so the docked plugin browser shows the plugins
        // when the cache arrives.
        if (pluginScanner.isScanning())
        {
            pluginScanner.onScanFinished = [this]
            {
                if (mainWindow != nullptr)
                    mainWindow->refreshPluginBrowser();
            };
        }
    }

    void shutdown() override
    {
        if (shutdownDone)
            return; // idempotent: quit paths may call shutdown more than once
        shutdownDone = true;

        MIXO_LOG("app: shutdown");
        // Never fire into a half-destroyed app: drop the scan callback and
        // tear the splash/sequence down before the components they log into.
        pluginScanner.onScanFinished = nullptr;
        startupSequence = nullptr;
        startupWindow = nullptr;
        mainWindow = nullptr;
        if (rpcServer != nullptr)
            rpcServer->stop();
        rpcServer = nullptr;
        dispatcher = nullptr;
        projectManager = nullptr;
        pluginFactory = nullptr;
        engine.shutdown();
        deviceManager.closeAudioDevice();
        MIXO_LOG("app: shutdown complete");
    }

    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted(const juce::String&) override
    {
        // Single-instance app: a second launch (e.g. double-clicking the exe)
        // delivers its command line here instead of starting a new window, so
        // bring the existing window to the front so the launch looks alive.
        if (mainWindow != nullptr)
        {
            mainWindow->setVisible(true);
            mainWindow->toFront(true);
        }
    }

private:
    class MainWindow : public juce::DocumentWindow
    {
    public:
        MainWindow(const juce::String& name, juce::AudioDeviceManager& dm, Engine& engine,
                   PluginFactory& pluginFactory, ProjectManager& projectManager)
            // Starts in the no-project state: bare app name; MainContent's
            // updateWindowTitle() appends " - <project>" once one is open.
            : DocumentWindow(name,
                             juce::Desktop::getInstance().getDefaultLookAndFeel()
                                 .findColour(ResizableWindow::backgroundColourId),
                             DocumentWindow::allButtons),
              mainContent(dm, engine, pluginFactory, projectManager)
        {
            setUsingNativeTitleBar(true);
            // JUCE 9's ResizableWindow defaults to non-resizable and the peer's
            // windowIsResizable flag (which adds the native resize frame) is
            // computed at creation — so this must come before setVisible().
            // UiDesign.md §6.1: freely resizable, no corner handle (the native
            // frame already provides edge and corner resizing).
            setResizable(true, false);
            setContentNonOwned(&mainContent, true);
            // UiDesign.md §6.1: min 960×600, default 1280×800, freely resizable
            setResizeLimits(960, 600, 4000, 3000);
            centreWithSize(1280, 800);
            setVisible(true);
            // No setIcon call here: the native title-bar / taskbar icon comes from the
            // platform icon embedded in the exe (CMakeLists.txt ICON_BIG ← logo.png).
        }

        void closeButtonPressed() override
        {
            // Ask about unsaved changes (the "Save / Don't Save / Cancel"
            // prompt) before actually quitting.
            mainContent.confirmQuit();
        }

        // See PluginWindow::keyPressed: this override runs last in the focus
        // chain, so no control inside the window accepted the key. Re-focusing
        // the window by clicking the native title bar leaves the keyboard
        // focus on this root component (no child has it), so without this
        // forward the global shortcuts (Space, Ctrl+S/O/N/Z/Y, Home/End)
        // would only work after clicking an actual control.
        bool keyPressed(const juce::KeyPress& key) override
        {
            return mainContent.keyPressed(key, this);
        }

        void refreshPluginBrowser() { mainContent.refreshPluginBrowser(); }

    private:
        MainContent mainContent;
    };

    // ---- Component graph (declaration order = construction order) ----
    MixotypeLookAndFeel lookAndFeel;        // global dark theme
    juce::AudioDeviceManager deviceManager; // owns the audio device
    Engine engine;                          // audio engine, registered as device callback
    PluginScanner pluginScanner;            // plugin cache + subprocess scan
    AudioMonitor audioMonitor;              // master-bus ring buffer for AI listeners
    std::unique_ptr<PluginFactory> pluginFactory;   // plugin instantiation
    std::unique_ptr<ProjectManager> projectManager; // .mxp save/load/export
    std::unique_ptr<CommandDispatcher> dispatcher;  // JSON-RPC command execution
    std::unique_ptr<JsonRpcServer> rpcServer;       // TCP server on port 9832
    std::unique_ptr<MainWindow> mainWindow;         // hosts MainContent (menu + panels)
    // Startup splash and its sequence; alive from initialise until startup
    // completes (or the app quits from the splash).
    std::unique_ptr<StartupWindow> startupWindow;
    std::unique_ptr<StartupSequence> startupSequence;
    bool startupDone = false;               // finishStartup() ran
    bool shutdownDone = false;              // shutdown() is idempotent
};
