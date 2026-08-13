#include "I18n.h"
#include "AppDirectory.h"

namespace I18n
{
    namespace
    {
        // Display name -> translation file. English is implicit (the source
        // language). Extend this table when a new language file ships.
        // NOTE: displayName is a raw UTF-8 C literal — convert it with
        // juce::String::fromUTF8 before use (JUCE 9's String(const char*)
        // copies bytes without decoding, which garbles any non-ASCII name).
        struct LanguageInfo
        {
            const char* fileName;
            const char* displayName;
        };

        constexpr LanguageInfo knownLanguages[] = {
            { "zh-CN.juce", "简体中文" },
        };

        juce::File langDir()
        {
            return AppDirectory::get().getChildFile("lang");
        }

        const LanguageInfo* findLanguage(const juce::String& displayName)
        {
            for (const auto& info : knownLanguages)
                // displayName is a decoded juce::String; the table holds raw
                // UTF-8 literals, so decode them before comparing (JUCE 9's
                // String(const char*) copies bytes verbatim instead — an
                // undecoded name would never match).
                if (displayName == juce::String::fromUTF8(info.displayName))
                    return &info;
            return nullptr;
        }
    }

    juce::StringArray availableLanguages()
    {
        juce::StringArray result;
        result.add("English");
        for (const auto& info : knownLanguages)
            if (langDir().getChildFile(info.fileName).existsAsFile())
                // fromUTF8: the table holds raw UTF-8 literals (see findLanguage).
                result.add(juce::String::fromUTF8(info.displayName));
        return result;
    }

    juce::String systemDefaultLanguage()
    {
        // SystemStats::getUserLanguage() reports the OS locale ("zh",
        // "zh-CN", "en", ...); any Chinese locale defaults to the Chinese
        // table, everything else stays English. fromUTF8: see findLanguage.
        if (juce::SystemStats::getUserLanguage().startsWith("zh"))
            return juce::String::fromUTF8("简体中文");
        return "English";
    }

    void applyLanguage(const juce::String& languageName)
    {
        // setCurrentMappings takes ownership (a leaked mapping would be a
        // static-lifetime problem JUCE already handles: the pointer is reset
        // on every switch and the currentMappings holder is destroyed first
        // at exit). Passing nullptr clears the mappings — translate() then
        // returns the source text, i.e. English.
        const auto* info = findLanguage(languageName);
        if (info == nullptr || !langDir().getChildFile(info->fileName).existsAsFile())
        {
            juce::LocalisedStrings::setCurrentMappings(nullptr);
            return;
        }
        juce::LocalisedStrings::setCurrentMappings(
            new juce::LocalisedStrings(langDir().getChildFile(info->fileName), false));
    }
}
