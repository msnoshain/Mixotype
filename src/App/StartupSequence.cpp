#include "StartupSequence.h"
#include "../Audio/Engine.h"
#include "../PluginHost/PluginScanner.h"
#include "../Utils/AppLogger.h"

StartupSequence::StartupSequence(juce::AudioDeviceManager& dm, Engine& e,
                                 PluginScanner& scanner,
                                 std::function<void(const juce::String&)> logCb,
                                 std::function<void()> completeCb)
    : deviceManager(dm), engine(e), pluginScanner(scanner),
      onLog(std::move(logCb)), onComplete(std::move(completeCb))
{
}

StartupSequence::~StartupSequence()
{
    stopTimer();
    // Never fire into a destroyed sequence: the scan may still be running.
    pluginScanner.onScanFinished = nullptr;
}

void StartupSequence::start()
{
    if (started)
        return;
    started = true;
    onLog("Mixotype startup");
    startTimerHz(4); // one step per tick; the console repaints between steps
}

void StartupSequence::timerCallback()
{
    switch (phase)
    {
        case Phase::AudioDevices:
        {
            // Enumerate what is available; this is quick (the device types
            // are already loaded) and feeds the next step's choice.
            juce::StringArray names;
            for (auto* type : deviceManager.getAvailableDeviceTypes())
                for (const auto& name : type->getDeviceNames(false))
                    names.add(type->getTypeName() + ": " + name);
            if (names.isEmpty())
                onLog("Audio devices: none found");
            else
                for (const auto& n : names)
                    onLog("  Found audio device: " + n);
            phase = Phase::InitDevice;
            break;
        }
        case Phase::InitDevice:
        {
            onLog("Initialising audio device...");
            deviceManager.initialiseWithDefaultDevices(2, 2);
            if (auto* device = deviceManager.getCurrentAudioDevice())
                onLog("  Started: " + device->getName()
                      + " @ " + juce::String(device->getCurrentSampleRate())
                      + " Hz, " + juce::String(device->getCurrentBufferSizeSamples())
                      + " samples");
            else
                onLog("  WARNING: no audio device started (silent engine)");
            phase = Phase::InitEngine;
            break;
        }
        case Phase::InitEngine:
        {
            onLog("Initialising audio engine...");
            engine.initialise(deviceManager);
            onLog("  OK");
            phase = Phase::Plugins;
            break;
        }
        case Phase::Plugins:
        {
            onLog("Loading plugin cache...");
            const bool haveCache = pluginScanner.loadCachedList();
            if (haveCache)
            {
                onLog("  " + juce::String(pluginScanner.getPluginList().getNumTypes())
                      + " plugins loaded from cache");
                onLog("  Checking for new plugins (incremental scan)...");
            }
            else
            {
                onLog("  No cache found");
                onLog("Scanning plugins in a separate process (this can take a minute)...");
            }

            // Always scan before entering the main window. With a cache the
            // scan is incremental: the subprocess loads the cache and JUCE's
            // directory scanner skips files whose modification time is
            // unchanged, so plugins that appeared since the last launch (e.g.
            // first-party plugins copied into <exe>/plugins) are found in
            // seconds, not via a full re-scan. Without a cache this is the
            // initial full scan. The app waits for the scan to finish (see
            // WaitingScan); a timeout lets it continue without the plugins.
            pluginScanner.onScanFinished = [this] { handleScanFinished(); };
            pluginScanner.startBackgroundScan();
            if (!pluginScanner.isScanning())
            {
                onLog("  WARNING: scan subprocess failed to start");
                phase = Phase::Done;
                finish();
                return;
            }
            scanStartMillis = juce::Time::getMillisecondCounter();
            phase = Phase::WaitingScan;
            break;
        }
        case Phase::WaitingScan:
        {
            // The scan completion arrives via onScanFinished; this tick only
            // enforces the timeout so a wedged subprocess cannot hang startup.
            if (juce::Time::getMillisecondCounter() - scanStartMillis > scanTimeoutMillis)
            {
                MIXO_LOG("startup: plugin scan timed out, continuing without it");
                onLog("  WARNING: scan timed out, continuing (plugins will appear when it finishes)");
                phase = Phase::Done;
                finish();
            }
            break;
        }
        case Phase::Done:
            stopTimer();
            break;
    }
}

void StartupSequence::handleScanFinished()
{
    // Runs on the message thread via PluginScanner's callAsync, so the
    // sequence object is alive (the scanner's callback is cleared in our
    // destructor). Guard anyway against a timeout that already completed us.
    if (phase != Phase::WaitingScan || completed)
        return;

    onLog("Plugin scan finished - "
          + juce::String(pluginScanner.getPluginList().getNumTypes()) + " plugins loaded");
    phase = Phase::Done;
    finish();
}

void StartupSequence::finish()
{
    if (completed)
        return;
    completed = true;
    stopTimer();
    onLog("Startup complete");
    MIXO_LOG("startup: sequence complete");
    if (onComplete != nullptr)
        onComplete();
}
