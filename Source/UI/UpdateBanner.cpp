#include "UpdateBanner.h"
#include "Theme.h"

namespace
{
    constexpr juce::int64 day = 24 * 60 * 60;

    bool envSet (const char* key) { return juce::SystemStats::getEnvironmentVariable (key, {}).isNotEmpty(); }

    juce::var load (const juce::File& file)
    {
        auto v = juce::JSON::parse (file.loadFileAsString());
        return v.isObject() ? v : juce::var (new juce::DynamicObject());
    }

    void store (const juce::File& file, const juce::var& v)
    {
        file.getParentDirectory().createDirectory();
        file.replaceWithText (juce::JSON::toString (v, true));
    }

    // Which build this is, so the site answers with this OS's download (website#239)
    constexpr const char* thisOs =
       #if JUCE_MAC
        "macos";
       #elif JUCE_WINDOWS
        "windows";
       #else
        "linux";
       #endif

    struct Answer
    {
        bool answered = false;        // false when the site couldn't be reached
        juce::String version, link;   // both empty when the site has nothing for this OS
    };

    // The latest version for this OS and where to get it: on the Mac the release page, on Windows and Linux the
    // test build's archive. The site picks it from os=
    Answer fetch (const juce::String& slug, const juce::String& installed)
    {
        int status = 0;
        auto stream = juce::URL ("https://spacekidlabs.com/api/update/" + slug)
                          .withParameter ("v", installed)
                          .withParameter ("os", thisOs)
                          .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                  .withConnectionTimeoutMs (10000)
                                                  .withStatusCode (&status));
        if (stream == nullptr || status != 200)
            return {};
        const auto v = juce::JSON::parse (stream->readEntireStreamAsString());
        if (! v.isObject())
            return {};
        // null (no build for this OS) reads as empty
        const auto version = v["latest"].isString() ? v["latest"].toString() : juce::String();
        const auto link = v["url"].isString() ? v["url"].toString() : juce::String();
        // Only ever open a GitHub page or download of ours
        if (version.isEmpty() || ! link.startsWith ("https://github.com/SpacekidLabs/"))
            return { true, {}, {} };
        return { true, version, link };
    }
}

UpdateBanner::UpdateBanner (juce::String slugIn, juce::String nameIn, juce::String versionIn)
    : slug (std::move (slugIn)), name (std::move (nameIn)), current (std::move (versionIn))
{
    setVisible (false);
    for (auto* b : { &getButton, &notNowButton, &stopButton })
        addAndMakeVisible (b);
    getButton.setToggleState (true, juce::dontSendNotification); // drawn filled, like the chosen buttons
    getButton.onClick = [this] { juce::URL (url).launchInDefaultBrowser(); };
    notNowButton.setTooltip ("Hide until the next version");
    notNowButton.onClick = [this]
    {
        setVisible (false);
        save ([v = latest] (juce::DynamicObject& o) { o.setProperty ("skipped", v); });
    };
    stopButton.setTooltip ("Don't look for updates again");
    stopButton.onClick = [this]
    {
        setVisible (false);
        save ([] (juce::DynamicObject& o) { o.setProperty ("off", true); });
    };

    if (envSet ("SPACEKIDLABS_UPDATE_OFF"))
        return;

    const bool testing = envSet ("SPACEKIDLABS_UPDATE_TEST");
    const auto installed = testing ? juce::String ("0.0.0") : current;
    const auto file = settingsFile (name);
    // Off the message thread; the banner is only touched back on it, if it still exists
    juce::Thread::launch ([safe = juce::Component::SafePointer<UpdateBanner> (this), site = slug, installed, file, testing]
    {
        auto settings = load (file);
        auto* o = settings.getDynamicObject();
        if ((bool) o->getProperty ("off") && ! testing)
            return;
        const auto now = juce::Time::currentTimeMillis() / 1000;
        const auto last = (juce::int64) o->getProperty ("last_check");
        // A cache without this OS came from an older build, whose answer may be the Mac release
        if (o->getProperty ("os").toString() != thisOs)
        {
            o->removeProperty ("latest");
            o->removeProperty ("url");
            o->removeProperty ("last_check");
        }
        if (testing || now - last >= day || ! o->hasProperty ("latest"))
        {
            if (const auto answer = fetch (site, installed); answer.answered)
            {
                // "Nothing for this OS" is kept too, so it isn't asked again until tomorrow
                o->setProperty ("latest", answer.version);
                o->setProperty ("url", answer.link);
                o->setProperty ("os", juce::String (thisOs));
                o->setProperty ("last_check", now);
                store (file, settings);
            }
        }
        const auto version = o->getProperty ("latest").toString();
        const auto link = o->getProperty ("url").toString();
        const bool skipped = ! testing && o->getProperty ("skipped").toString() == version;
        if (link.startsWith ("https://") && isNewer (version, installed) && ! skipped)
            juce::MessageManager::callAsync ([safe, version, link]
            {
                if (safe != nullptr)
                    safe->found (version, link);
            });
    });
}

void UpdateBanner::found (const juce::String& version, const juce::String& link)
{
    latest = version;
    url = link;
    getButton.setTooltip (url);
    setVisible (true);
    toFront (false);
    if (onShow)
        onShow();
    repaint();
}

void UpdateBanner::save (std::function<void (juce::DynamicObject&)> change)
{
    const auto file = settingsFile (name);
    auto settings = load (file);
    change (*settings.getDynamicObject());
    store (file, settings);
}

void UpdateBanner::paint (juce::Graphics& g)
{
    theme::drawBox (g, getLocalBounds().toFloat(), theme::panel, 8.0f);
    g.setColour (theme::ink);
    g.setFont (theme::font (15.0f, theme::Weight::demi));
    g.drawText (name + " " + latest + " is out", getLocalBounds().reduced (16, 0).removeFromLeft (200), juce::Justification::centredLeft);
}

void UpdateBanner::resized()
{
    auto area = getLocalBounds().reduced (10, 8);
    area.removeFromLeft (206);
    getButton.setBounds (area.removeFromLeft (124));
    area.removeFromLeft (8);
    notNowButton.setBounds (area.removeFromLeft (80));
    area.removeFromLeft (8);
    stopButton.setBounds (area.removeFromLeft (110));
}

bool UpdateBanner::isNewer (const juce::String& latest, const juce::String& current)
{
    auto parts = [] (juce::String v)
    {
        v = v.trim().trimCharactersAtStart ("vV").upToFirstOccurrenceOf ("-", false, false).upToFirstOccurrenceOf ("+", false, false);
        juce::StringArray tokens;
        tokens.addTokens (v, ".", {});
        return tokens;
    };
    const auto a = parts (latest), b = parts (current);
    for (int i = 0; i < juce::jmax (a.size(), b.size()); ++i)
    {
        const auto x = a[i].getLargeIntValue(), y = b[i].getLargeIntValue();
        if (x != y)
            return x > y;
    }
    return false;
}

juce::File UpdateBanner::settingsFile (const juce::String& name)
{
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    return base.getChildFile ("Application Support/SpaceKidLabs").getChildFile (name).getChildFile ("updates.json");
   #else
    return base.getChildFile ("SpaceKidLabs").getChildFile (name).getChildFile ("updates.json");
   #endif
}
