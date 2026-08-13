#include "AppSettings.h"
#include "AppDirectory.h"
#include "I18n.h"

namespace AppSettings
{
    namespace
    {
        Values cached;
        bool loaded = false;
    }

    juce::File getFile()
    {
        return AppDirectory::get().getChildFile("preferences.xml");
    }

    const Values& get()
    {
        if (loaded)
            return cached;
        loaded = true;

        const auto xml = juce::XmlDocument::parse(getFile());
        if (xml == nullptr)
        {
            // First launch (no preferences.xml): follow the system language
            // instead of the hardcoded English default. Not persisted here —
            // the next update() writes whatever the user settles on.
            cached.language = I18n::systemDefaultLanguage();
            return cached;
        }

        if (const auto* general = xml->getChildByName("General"))
        {
            if (!general->hasAttribute("language"))
                cached.language = I18n::systemDefaultLanguage(); // pre-i18n file: no choice recorded yet
            else
                cached.language = general->getStringAttribute("language", cached.language);
            cached.themeColour = general->getStringAttribute("themeColour", cached.themeColour);
            cached.darkMode = general->getBoolAttribute("darkMode", cached.darkMode);
        }
        if (const auto* plugins = xml->getChildByName("Plugins"))
        {
            for (const auto* path : plugins->getChildIterator())
                if (path->hasTagName("Path"))
                    cached.pluginScanPaths.add(path->getStringAttribute("value"));
        }
        // Self-heal: a stored language that is no longer available — e.g.
        // written as mojibake by an older build's UTF-8 handling bug — must
        // not strand the app in a wrong language; follow the system default.
        if (!I18n::availableLanguages().contains(cached.language))
            cached.language = I18n::systemDefaultLanguage();
        return cached;
    }

    void update(const std::function<void(Values&)>& mutate)
    {
        if (mutate)
            mutate(cached);
        loaded = true;

        juce::XmlElement xml("MixotypePreferences");
        auto* general = xml.createNewChildElement("General");
        general->setAttribute("language", cached.language);
        general->setAttribute("themeColour", cached.themeColour);
        general->setAttribute("darkMode", cached.darkMode ? 1 : 0);

        auto* plugins = xml.createNewChildElement("Plugins");
        for (const auto& path : cached.pluginScanPaths)
            plugins->createNewChildElement("Path")->setAttribute("value", path);

        xml.writeTo(getFile());
    }
}
