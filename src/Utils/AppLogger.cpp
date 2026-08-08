#include "AppLogger.h"
#include "AppDirectory.h"
#include <vector>
#include <algorithm>

namespace
{
    constexpr int maxLogFiles = 5;
}

AppLogger& AppLogger::instance()
{
    static AppLogger logger;
    return logger;
}

AppLogger::AppLogger()
{
    const auto dir = getLogDirectory();
    dir.createDirectory();

    currentLogFile = dir.getChildFile(
        "mixotype-" + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + ".log");

    currentLogFile.appendText(
        "========================================\n"
        "Mixotype session started: " + juce::Time::getCurrentTime().toString(true, true) + "\n");

    rotateLogs();
}

AppLogger::~AppLogger() = default;

juce::File AppLogger::getLogDirectory()
{
    return AppDirectory::get().getChildFile("logs");
}

void AppLogger::rotateLogs()
{
    const auto dir = getLogDirectory();
    std::vector<juce::File> logs;
    for (const auto& entry : juce::RangedDirectoryIterator(dir, false, "mixotype-*.log"))
        logs.push_back(entry.getFile());

    std::sort(logs.begin(), logs.end(), [](const juce::File& a, const juce::File& b)
    {
        return b.getLastModificationTime() < a.getLastModificationTime();
    });

    // Keep maxLogFiles - 1 old files plus the current one (the running file is
    // not listed here, so >= would delete one too many).
    while (logs.size() > maxLogFiles - 1)
    {
        logs.back().deleteFile();
        logs.pop_back();
    }
}

void AppLogger::log(const juce::String& message)
{
    const juce::ScopedLock lock(this->lock);

    const auto line = juce::Time::getCurrentTime().formatted("%H:%M:%S")
                      + "  " + message + "\n";
    currentLogFile.appendText(line);
}
