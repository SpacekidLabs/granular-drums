#pragma once

#include <JuceHeader.h>

// "Update available" banner (SpaceKidLabs website#110), the JUCE twin of update_check.rs in BIRD, GENDY and PV Synth.
//
// When the editor opens, a background thread asks https://spacekidlabs.com/api/update/<slug>?v=<installed>&os=<os>
// for the latest version for this OS (website#239), at most once a day (the answer is kept in updates.json in the
// plugin's settings folder, with the OS it is for). If it is newer than this build, the banner shows and links to
// what the site answered: on the Mac the GitHub release page, on Windows and Linux the windows-test / linux-test
// archive. No answer for this OS means no banner. Nothing runs on the audio thread, and when the site can't be
// reached nothing is shown.
//
// SPACEKIDLABS_UPDATE_TEST=1 counts the installed version as 0.0.0 and ignores the once-a-day limit and "Not now";
// SPACEKIDLABS_UPDATE_OFF=1 turns the check off (the tests and the showcase recorder set it).
class UpdateBanner : public juce::Component
{
public:
    UpdateBanner (juce::String slug, juce::String name, juce::String currentVersion);

    void paint (juce::Graphics&) override;
    void resized() override;

    // Called on the message thread when the banner appears, so the editor can place it
    std::function<void()> onShow;

    static bool isNewer (const juce::String& latest, const juce::String& current);
    static juce::File settingsFile (const juce::String& name);

private:
    void found (const juce::String& version, const juce::String& link);
    void save (std::function<void (juce::DynamicObject&)> change);

    juce::String slug, name, current, latest, url;
    juce::TextButton getButton { "Get the update" }, notNowButton { "Not now" }, stopButton { "Stop checking" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UpdateBanner)
};
