#include "PadGridComponent.h"
#include "Theme.h"

class PadGridComponent::PadComponent : public juce::Component, public juce::SettableTooltipClient
{
public:
    PadComponent (PadGridComponent& g, GranularDrumsProcessor& p, int i) : grid (g), processor (p), index (i)
    {
        showKind();
        setRepaintsOnMouseActivity (true);
        setTooltip ("Drag onto another pad to swap them, or out of the window for this pad's one-shot as a WAV");
    }

    void showKind()
    {
        setTitle ("Pad " + juce::String (index + 1) + " " + processor.padName (index));
        repaint();
    }

    // As it looks at rest in a place, for the hand that carries it there
    juce::Image picture (int place, float scale)
    {
        const juce::ScopedValueSetter<bool> rest (atRest, true);
        const juce::ScopedValueSetter<int> number (shownPlace, place);
        return createComponentSnapshot (getLocalBounds(), true, scale);
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        const bool lit = ! atRest && ((playing && ! unlit) || isMouseButtonDown()), own = ownName.isNotEmpty();
        {
            // Without its corner, really: carried over another pad, that one shows there
            juce::Graphics::ScopedSaveState saved (g);
            if (own)
                g.reduceClipRegion (withoutCorner (area));
            theme::drawBox (g, area, lit ? theme::ink : processor.padColour (index), 10.0f);
        }
        if (own)
            drawFileCorner (g, area);
        const auto colour = lit ? theme::panel : theme::ink;
        if (selected)
        {
            g.setColour (colour);
            // In ink it is one with the outline, so it is drawn a little further out as well:
            // the colour shone through where the two meet in the corners
            for (float inset : { 3.5f, 2.5f })
            {
                const auto ring = area.reduced (inset);
                if (own)
                    g.strokePath (ringAroundCorner (ring), juce::PathStrokeType (3.0f));
                else
                    g.drawRoundedRectangle (ring, 10.5f - inset, 3.0f);
                if (lit)
                    break;
            }
        }

        auto inside = getLocalBounds().reduced (10, 6).withTrimmedBottom (3); // clear of the chosen pad's ring
        auto title = inside.removeFromTop (18);
        if (own)
            title.removeFromRight (16);
        g.setColour (colour);
        g.setFont (theme::font (13.0f, theme::Weight::bold));
        g.drawText (juce::String ((shownPlace >= 0 ? shownPlace : index) + 1) + " " + (own ? ownName : processor.padName (index)), title, juce::Justification::centredLeft, own);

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
        dragging = wentOut = unlit = false;
        if (grid.onPadClicked)
            grid.onPadClicked (index);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (wentOut || (! dragging && e.getDistanceFromDragStart() < 6))
            return;
        dragging = true;
        if (grid.onPadDragged)
            grid.onPadDragged (index, e, false);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        repaint();
        if (std::exchange (dragging, false) && ! wentOut && grid.onPadDragged)
            grid.onPadDragged (index, e, true);
    }

    // Out of the window it is its one-shot as a WAV, as it sounds
    juce::File dragOut (std::function<void()> whenOver)
    {
        wentOut = true;
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Granular Drums export")
                                .getNonexistentChildFile (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S"), {});
        const auto file = processor.exportOneShot (index, folder);
        if (file != juce::File())
            juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this, std::move (whenOver));
        return file;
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

    void setOwnName (const juce::String& name)
    {
        if (std::exchange (ownName, name) != name)
            repaint();
    }

    void playUnlit() { unlit = true; }

    void setSelected (bool s)
    {
        if (std::exchange (selected, s) != s)
            repaint();
    }

    void update()
    {
        bool changed = std::exchange (playing, processor.isPadPlaying (index)) != playing;
        if (changed && ! playing)
            unlit = false;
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
    static constexpr float fold = 19.0f;

    static juce::Path withoutCorner (juce::Rectangle<float> area)
    {
        juce::Path p;
        p.startNewSubPath (area.getTopLeft());
        p.lineTo (area.getRight() - fold, area.getY());
        p.lineTo (area.getRight(), area.getY() + fold);
        p.lineTo (area.getBottomRight());
        p.lineTo (area.getBottomLeft());
        p.closeSubPath();
        return p;
    }

    // A pad with a file of its own has the folded corner of a sheet
    void drawFileCorner (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        const float x = area.getRight(), y = area.getY();
        juce::Path flap;
        flap.startNewSubPath (x - fold, y + 1.0f);
        flap.lineTo (x - fold, y + fold - 4.0f);
        flap.quadraticTo (x - fold, y + fold, x - fold + 4.0f, y + fold);
        flap.lineTo (x - 1.0f, y + fold);
        flap.closeSubPath();
        g.setColour (processor.padColour (index).withMultipliedSaturation (1.15f).withMultipliedBrightness (0.78f));
        g.fillPath (flap);
        g.setColour (theme::ink);
        g.strokePath (flap, juce::PathStrokeType (theme::outline, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Inside the fold, with the same line between the two as at the pad's edges. It stopped there and
    // left a hole (2026-12-25)
    static juce::Path ringAroundCorner (juce::Rectangle<float> ring)
    {
        constexpr float r = 7.0f, inner = 5.0f, toFold = fold - 1.0f; // from the ring's own edges to its place at the fold
        const float x = ring.getX(), y = ring.getY(), right = ring.getRight(), bottom = ring.getBottom();
        const float foldX = right - toFold, foldY = y + toFold;
        juce::Path p;
        p.startNewSubPath (x + r, y);
        p.lineTo (foldX, y);
        p.lineTo (foldX, foldY - inner);
        p.quadraticTo (foldX, foldY, foldX + inner, foldY);
        p.lineTo (right, foldY);
        p.lineTo (right, bottom - r);
        p.quadraticTo (right, bottom, right - r, bottom);
        p.lineTo (x + r, bottom);
        p.quadraticTo (x, bottom, x, bottom - r);
        p.lineTo (x, y + r);
        p.quadraticTo (x, y, x + r, y);
        p.closeSubPath();
        return p;
    }

    PadGridComponent& grid;
    GranularDrumsProcessor& processor;
    const int index;
    WavePeaks peaks;
    juce::String ownName;
    std::array<Step, numSteps> row;
    bool selected = false, playing = false, dragging = false, wentOut = false, atRest = false, unlit = false;
    int shownPlace = -1;
};

PadGridComponent::PadGridComponent (GranularDrumsProcessor& processor)
{
    for (int i = 0; i < numPads; ++i)
        addAndMakeVisible (pads.add (new PadComponent (*this, processor, i)));
}

PadGridComponent::~PadGridComponent() = default;

void PadGridComponent::setPadWaveformData (int pad, SampleData::Ptr sample, int start, int length) { pads[pad]->setSound (sample, start, length); }
void PadGridComponent::setPadPeaks (int pad, const WavePeaks& p) { pads[pad]->setPeaks (p); }
void PadGridComponent::setOwnName (int pad, const juce::String& name) { pads[pad]->setOwnName (name); }
juce::Image PadGridComponent::padPicture (int pad, int place, float scale) { return pads[pad]->picture (place, scale); }
void PadGridComponent::playUnlit (int pad) { pads[pad]->playUnlit(); }
juce::File PadGridComponent::dragOut (int pad, std::function<void()> whenOver) { return pads[pad]->dragOut (std::move (whenOver)); }
void PadGridComponent::showKinds()
{
    for (auto* pad : pads)
        pad->showKind();
}

juce::Rectangle<int> PadGridComponent::padBounds (int pad) const { return pads[pad]->getBounds(); }

int PadGridComponent::nearestPad (juce::Point<int> p) const
{
    int nearest = 0, least = std::numeric_limits<int>::max();
    for (int i = 0; i < numPads; ++i)
        if (const int away = pads[i]->getBounds().getConstrainedPoint (p).getDistanceSquaredFrom (p); away < least)
        {
            nearest = i;
            least = away;
        }
    return nearest;
}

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
