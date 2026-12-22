#include "PadGridComponent.h"
#include "Theme.h"

class PadGridComponent::PadComponent : public juce::Component, public juce::SettableTooltipClient
{
public:
    PadComponent (PadGridComponent& g, GranularDrumsProcessor& p, int i) : grid (g), processor (p), index (i)
    {
        setTitle ("Pad " + juce::String (index + 1) + " " + roleName (index));
        setRepaintsOnMouseActivity (true);
        setTooltip ("Drag out for this pad's one-shot as a WAV");
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        const bool lit = playing || isMouseButtonDown();
        theme::drawBox (g, area, lit ? theme::ink : roleColour (index), 10.0f);
        const auto colour = lit ? theme::panel : theme::ink;
        if (selected)
        {
            g.setColour (colour);
            g.drawRoundedRectangle (area.reduced (3.5f), 7.0f, 3.0f);
        }

        auto inside = getLocalBounds().reduced (10, 6).withTrimmedBottom (3); // clear of the chosen pad's ring
        g.setColour (colour);
        g.setFont (theme::font (13.0f, theme::Weight::bold));
        g.drawText (juce::String (index + 1) + " " + roleName (index), inside.removeFromTop (18), juce::Justification::centredLeft, false);

        auto steps = inside.removeFromBottom (12).toFloat();
        const float w = (steps.getWidth() - 15.0f * 2.0f) / 16.0f;
        for (int s = 0; s < numSteps; ++s)
        {
            const auto& step = row[(size_t) s];
            const float h = step.on ? 3.0f + 9.0f * (float) step.velocity / 127.0f : 1.0f;
            g.fillRect (steps.getX() + (float) s * (w + 2.0f), steps.getBottom() - h, w, h);
        }

        g.setColour (colour.withAlpha (0.82f));
        peaks.draw (g, inside.reduced (0, 3).toFloat());
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        dragging = false;
        if (grid.onPadClicked)
            grid.onPadClicked (index);
    }

    // Dragged out, a pad drops its one-shot as a WAV, as it sounds
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 6)
            return;
        dragging = true;
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Granular Drums export")
                                .getNonexistentChildFile (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S"), {});
        if (const auto file = processor.exportOneShot (index, folder); file != juce::File())
            juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
    }

    void setSound (const SampleData::Ptr& sample, int start, int length)
    {
        peaks.columns.clear();
        if (sample != nullptr)
            peaks.find (sample->buffer, start, length, 90);
        repaint();
    }

    void setPeaks (const WavePeaks& p)
    {
        peaks = p;
        repaint();
    }

    void setSelected (bool s)
    {
        if (std::exchange (selected, s) != s)
            repaint();
    }

    void update()
    {
        bool changed = std::exchange (playing, processor.isPadPlaying (index)) != playing;
        for (int s = 0; s < numSteps; ++s)
        {
            const auto step = processor.getSequencerStep (index, s);
            auto& shown = row[(size_t) s];
            if (step.on != shown.on || step.velocity != shown.velocity)
                changed = true;
            shown = step;
        }
        if (changed)
            repaint();
    }

private:
    PadGridComponent& grid;
    GranularDrumsProcessor& processor;
    const int index;
    WavePeaks peaks;
    std::array<Step, numSteps> row;
    bool selected = false, playing = false, dragging = false;
};

PadGridComponent::PadGridComponent (GranularDrumsProcessor& processor)
{
    for (int i = 0; i < numPads; ++i)
        addAndMakeVisible (pads.add (new PadComponent (*this, processor, i)));
}

PadGridComponent::~PadGridComponent() = default;

void PadGridComponent::setPadWaveformData (int pad, SampleData::Ptr sample, int start, int length) { pads[pad]->setSound (sample, start, length); }
void PadGridComponent::setPadPeaks (int pad, const WavePeaks& p) { pads[pad]->setPeaks (p); }

void PadGridComponent::setSelectedPad (int pad)
{
    for (int i = 0; i < numPads; ++i)
        pads[i]->setSelected (i == pad);
}

void PadGridComponent::update()
{
    for (auto* pad : pads)
        pad->update();
}

void PadGridComponent::resized()
{
    constexpr int gap = 8;
    const int w = (getWidth() - 3 * gap) / 4, h = (getHeight() - 3 * gap) / 4;
    for (int i = 0; i < numPads; ++i)
        pads[i]->setBounds ((i % 4) * (w + gap), (i / 4) * (h + gap), w, h);
}
