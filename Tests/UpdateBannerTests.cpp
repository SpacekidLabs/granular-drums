#include "TestHelpers.h"
#include "../Source/UI/UpdateBanner.h"

class UpdateBannerTests : public juce::UnitTest
{
public:
    UpdateBannerTests() : UnitTest ("Update banner") {}

    void runTest() override
    {
        beginTest ("Versions compare as numbers");
        expect (UpdateBanner::isNewer ("0.10.0", "0.9.0"));
        expect (UpdateBanner::isNewer ("v1.2.0", "1.1.9"));
        expect (UpdateBanner::isNewer ("1.1.1", "1.1"));
        expect (! UpdateBanner::isNewer ("1.1.0", "1.1.0"));
        expect (! UpdateBanner::isNewer ("1.0.0", "1.1.0"));
        expect (! UpdateBanner::isNewer ("0.6.0-beta", "0.6.0"));

        beginTest ("The tests never check for updates");
        GranularDrumsProcessor proc;
        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
        gdtest::pumpMessages (300);
        bool shown = false;
        for (auto* c : editor->getChildren())
            for (auto* child : c->getChildren())
                shown = shown || (dynamic_cast<UpdateBanner*> (child) != nullptr && child->isVisible());
        expect (! shown);
    }
};

static UpdateBannerTests updateBannerTests;
