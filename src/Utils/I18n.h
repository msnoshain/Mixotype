#pragma once
#include <JuceHeader.h>

// App language support (i18n): translation tables are loaded from
// <exe>/lang/*.juce and installed as the current mappings used by
// juce::translate(). English is the built-in source language — the strings
// in the code — and needs no table; any other language is a table of
// "source text" -> "translated text" lines (the JUCE .juce text format,
// see docs/I18n.md). UI code wraps every user-visible string in
// juce::translate(); RPC error messages and logs intentionally stay
// English. All access happens on the message thread.
namespace I18n
{
    // "English" plus the display name of every language table found in
    // <exe>/lang/. The available set is derived from the directory, so
    // adding a language is dropping a file into it.
    juce::StringArray availableLanguages();

    // The language a first launch should default to: a Chinese system
    // locale -> "简体中文", anything else -> "English".
    juce::String systemDefaultLanguage();

    // Installs the table for the given display name as the current
    // mappings (English removes the mappings, falling back to the source
    // text; a missing table file behaves the same). Call on the message
    // thread; long-lived components holding text refresh themselves via
    // UiHelpers::refreshAllTexts afterwards.
    void applyLanguage(const juce::String& languageName);
}
