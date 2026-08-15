#pragma once
#include <JuceHeader.h>
#include <functional>

class Engine;
class PluginScanner;

// Drives the startup sequence shown on the splash window: audio device
// enumeration + initialisation, engine setup, plugin cache / background scan.
// Each step runs on the message thread (one per timer tick, so the splash
// console repaints between steps) and logs progress via onLog. onComplete()
// fires when everything is ready for the main window - the plugin scan may
// take a minute (first launch), so the sequence always waits for it, with a
// timeout that lets the app start anyway (the scan keeps running and reloads
// the cache later).
class StartupSequence : public juce::Timer
{
public:
    StartupSequence(juce::AudioDeviceManager& deviceManager, Engine& engine,
                    PluginScanner& pluginScanner,
                    std::function<void(const juce::String&)> onLog,
                    std::function<void()> onComplete);
    ~StartupSequence() override;

    // Begins the sequence (logs the header; step 1 runs on the next tick so
    // the splash has painted once).
    void start();

    void timerCallback() override;

private:
    enum class Phase
    {
        AudioDevices, // enumerate available devices
        InitDevice,   // initialiseWithDefaultDevices
        InitEngine,   // engine.initialise
        Plugins,      // load cache, then kick off the (incremental) scan
        WaitingScan,  // subprocess scanning; wait (with timeout)
        Done
    };

    // Called on the message thread when the scan subprocess finished (and the
    // cache was reloaded).
    void handleScanFinished();
    void finish();

    juce::AudioDeviceManager& deviceManager;
    Engine& engine;
    PluginScanner& pluginScanner;
    std::function<void(const juce::String&)> onLog;
    std::function<void()> onComplete;
    Phase phase = Phase::AudioDevices;
    bool started = false;
    bool completed = false;
    juce::uint32 scanStartMillis = 0;
    // Measured scan time on the dev machine is ~220 s for ~470 plugins, so
    // the timeout is generous; a wedged subprocess still cannot hang startup.
    static constexpr juce::uint32 scanTimeoutMillis = 300000;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StartupSequence)
};
