#pragma once
#include <JuceHeader.h>

// Runtime file logger. Writes timestamped lines to
//   <app directory>\logs\mixotype-<timestamp>.log
// keeping the most recent log files (older ones are deleted at startup).
// Thread-safe (mutex protected). Do NOT call from the audio thread.
class AppLogger
{
public:
    static AppLogger& instance();
    ~AppLogger();

    void log(const juce::String& message);

    static juce::File getLogDirectory();
    const juce::File& getCurrentLogFile() const { return currentLogFile; }

private:
    AppLogger();
    void rotateLogs();

    juce::File currentLogFile;
    juce::CriticalSection lock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AppLogger)
};

// Convenience macro: MIXO_LOG("message " << value)
#define MIXO_LOG(msg) do { juce::String mixoLogMsg_; mixoLogMsg_ << msg; AppLogger::instance().log(mixoLogMsg_); } while (0)
