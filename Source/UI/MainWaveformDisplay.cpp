#include "MainWaveformDisplay.h"
#include "../DSP/PadRole.h"
#include "Theme.h"

namespace
{
    // Mockup W2 "Slices" (2026-12-11): each pad's slice of the sound shaded in its
    // colour behind the wave, a line and a small number where it starts, the
    // chosen pad's slice outlined
    constexpr float flagHeight = 18.0f, labelWidth = 18.0f;
}

void MainWaveformDisplay::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    theme::drawPanel (g, getLocalBounds());
    g.setColour (theme::ink);

    if (analyzing)
    {
        g.setFont (theme::font (18.0f, theme::Weight::demi));
        g.drawText ("Analysing the sound, " + juce::String (juce::roundToInt (progress * 100.0f)) + "%",
                    getLocalBounds().translated (0, -14), juce::Justification::centred, false);
        auto bar = area.withSizeKeepingCentre (area.getWidth() * 0.5f, 12.0f).translated (0.0f, 18.0f);
        theme::drawBox (g, bar, theme::well, 6.0f);
        g.setColour (theme::ink);
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (12.0f, bar.getWidth() * progress)), 6.0f);
        return;
    }

    if (hasSound())
    {
        juce::Graphics::ScopedSaveState saved (g);
        juce::Path clip;
        clip.addRoundedRectangle (area.reduced (theme::outline), 9.0f);
        g.reduceClipRegion (clip);

        // A light tint up to where the next pad starts, so tints never mix
        for (int pad = 0; pad < numPads; ++pad)
        {
            auto slice = sliceOf (pad);
            if (slice.isEmpty() || pad == selectedPad)
                continue;
            for (int other = 0; other < numPads; ++other)
                if (const auto o = sliceOf (other); ! o.isEmpty() && o.getX() > slice.getX() && o.getX() < slice.getRight())
                    slice.setRight (o.getX());
            g.setColour (roleColour (pad).interpolatedWith (theme::panel, 0.45f));
            g.fillRect (slice);
        }
        if (const auto chosen = sliceOf (selectedPad); ! chosen.isEmpty())
        {
            g.setColour (roleColour (selectedPad));
            g.fillRect (chosen);
        }

        g.setColour (theme::ink);
        peaks.draw (g, area.withTrimmedTop (flagHeight + 2.0f).withTrimmedBottom (4.0f));

        const float x1 = selectionStart * area.getWidth(), x2 = selectionEnd * area.getWidth();
        g.setColour (theme::ground.withAlpha (0.78f));
        g.fillRect (0.0f, 0.0f, x1, area.getHeight());
        g.fillRect (x2, 0.0f, area.getWidth() - x2, area.getHeight());

        for (int pad = 0; pad < numPads; ++pad)
            if (pad != selectedPad)
                drawFlag (g, pad);
        drawFlag (g, selectedPad);

        g.setColour (theme::ink);
        for (float x : { juce::jmax (x1, 3.0f), juce::jmin (x2, area.getWidth() - 3.0f) })
        {
            g.fillRect (x - 1.5f, 0.0f, 3.0f, area.getHeight());
            theme::drawBox (g, juce::Rectangle<float> (12.0f, 26.0f).withCentre ({ x, area.getCentreY() + flagHeight * 0.5f }), theme::panel, 4.0f);
            g.setColour (theme::ink);
        }
    }

    if (dropHint.isNotEmpty())
    {
        theme::drawBox (g, area, theme::panel.withAlpha (0.92f), 10.0f, 4.0f, theme::chosen);
        g.setColour (theme::ink);
        g.setFont (theme::font (22.0f, theme::Weight::demi));
        g.drawText (dropHint, getLocalBounds(), juce::Justification::centred, true);
    }
    else if (! hasSound())
    {
        juce::Path line, dashed;
        line.addRoundedRectangle (area.reduced (9.0f), 6.0f);
        const float dashes[] = { 7.0f, 5.0f };
        juce::PathStrokeType (2.0f).createDashedStroke (dashed, line, dashes, 2);
        g.setColour (theme::mute);
        g.fillPath (dashed);
        g.setColour (theme::ink);
        g.setFont (theme::font (22.0f, theme::Weight::demi));
        g.drawText (message.isEmpty() ? "Drop any sound here" : message, getLocalBounds().reduced (20, 0), juce::Justification::centred, true);
    }
    else if (message.isNotEmpty())
    {
        auto bar = getLocalBounds().removeFromBottom (26).reduced (2);
        g.setColour (theme::ink);
        juce::Path shape;
        shape.addRoundedRectangle ((float) bar.getX(), (float) bar.getY(), (float) bar.getWidth(), (float) bar.getHeight(), 8.0f, 8.0f, false, false, true, true);
        g.fillPath (shape);
        g.setColour (theme::panel);
        g.setFont (theme::font (13.0f, theme::Weight::demi));
        g.drawText (message, bar.reduced (8, 0), juce::Justification::centred, true);
    }
}

// Where a pad's slice of the sound is, across the view
juce::Rectangle<float> MainWaveformDisplay::sliceOf (int pad) const
{
    const auto& region = regions[(size_t) pad];
    if (! hasSound() || region.lengthInSamples <= 0)
        return {};
    const float total = (float) sample->buffer.getNumSamples(), w = (float) getWidth();
    return { (float) region.sampleIndex / total * w, 0.0f, juce::jmax (2.0f, (float) region.lengthInSamples / total * w), (float) getHeight() };
}

// Each pad's number sits just after its slice starts; numbers that would touch are pushed apart
std::array<float, numPads> MainWaveformDisplay::labelPositions() const
{
    std::array<float, numPads> x {};
    std::array<int, numPads> order {};
    for (int pad = 0; pad < numPads; ++pad)
    {
        x[(size_t) pad] = sliceOf (pad).getX() + 2.0f;
        order[(size_t) pad] = pad;
    }
    std::sort (order.begin(), order.end(), [&] (int a, int b) { return x[(size_t) a] < x[(size_t) b]; });
    float last = -labelWidth;
    for (int pad : order)
        if (! sliceOf (pad).isEmpty())
            last = x[(size_t) pad] = juce::jmax (x[(size_t) pad], last + labelWidth);
    float next = (float) getWidth() - 2.0f;
    for (auto it = order.rbegin(); it != order.rend(); ++it)
        if (! sliceOf (*it).isEmpty())
            next = x[(size_t) *it] = juce::jmin (x[(size_t) *it], next - labelWidth);
    return x;
}

// The pad's number, the place to click to pick it
juce::Rectangle<float> MainWaveformDisplay::flag (int pad) const
{
    if (sliceOf (pad).isEmpty())
        return {};
    return { labelPositions()[(size_t) pad], 1.0f, labelWidth, flagHeight };
}

void MainWaveformDisplay::drawFlag (juce::Graphics& g, int pad)
{
    const auto label = flag (pad);
    if (label.isEmpty())
        return;
    const auto slice = sliceOf (pad);
    const bool chosen = pad == selectedPad;
    g.setColour (theme::ink);
    g.fillRect (slice.getX() - 1.0f, 0.0f, 2.0f, (float) getHeight());
    if (chosen)
        g.drawRect (slice.withTrimmedTop (1.0f).withTrimmedBottom (1.0f), 2.5f);
    g.setFont (theme::font (11.0f, theme::Weight::bold));
    g.drawText (juce::String (pad + 1), label.withTrimmedLeft (2.0f), juce::Justification::centredLeft, false);
}

int MainWaveformDisplay::flagAt (juce::Point<float> p) const
{
    if (flag (selectedPad).contains (p))
        return selectedPad;
    for (int pad = numPads; --pad >= 0;)
        if (flag (pad).contains (p))
            return pad;
    return -1;
}

MainWaveformDisplay::Edge MainWaveformDisplay::edgeAt (juce::Point<float> p) const
{
    if (! hasSound() || p.y < flagHeight)
        return Edge::none;
    const float toStart = std::abs (p.x - selectionStart * (float) getWidth());
    const float toEnd = std::abs (p.x - selectionEnd * (float) getWidth());
    if (juce::jmin (toStart, toEnd) > 9.0f)
        return Edge::none;
    return toStart <= toEnd ? Edge::start : Edge::end;
}

bool MainWaveformDisplay::canLoad (const juce::StringArray& files)
{
    for (const auto& file : files)
        for (auto* extension : { ".wav", ".aif", ".aiff", ".mp3", ".flac" })
            if (file.endsWithIgnoreCase (extension))
                return true;
    return false;
}

void MainWaveformDisplay::setSample (SampleData::Ptr newSample)
{
    if (sample != newSample)
    {
        sample = std::move (newSample);
        peaks.columns.clear();
        if (hasSound())
            peaks.find (sample->buffer, 0, sample->buffer.getNumSamples(), theme::width);
    }
    repaint();
}

void MainWaveformDisplay::setPadRegion (int pad, const RegionMarker& region)
{
    regions[(size_t) pad] = region;
    repaint();
}

void MainWaveformDisplay::setSelectedPad (int pad)
{
    selectedPad = pad;
    repaint();
}

void MainWaveformDisplay::setMessage (const juce::String& text)
{
    message = text;
    repaint();
}

void MainWaveformDisplay::setDropHint (const juce::String& text)
{
    dropHint = text;
    repaint();
}

void MainWaveformDisplay::setAnalysisState (bool isAnalyzing, float newProgress)
{
    if (analyzing != isAnalyzing || std::abs (progress - newProgress) > 0.005f)
    {
        analyzing = isAnalyzing;
        progress = newProgress;
        repaint();
    }
}

void MainWaveformDisplay::setSelectionRatios (float start, float end)
{
    if (dragging != Edge::none)
        return;
    selectionStart = start;
    selectionEnd = end;
    repaint();
}

void MainWaveformDisplay::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (edgeAt (e.position) != Edge::none ? juce::MouseCursor::LeftRightResizeCursor
                    : flagAt (e.position) >= 0       ? juce::MouseCursor::PointingHandCursor
                                                     : juce::MouseCursor::NormalCursor);
}

void MainWaveformDisplay::mouseDown (const juce::MouseEvent& e)
{
    dragging = edgeAt (e.position);
    if (const int pad = flagAt (e.position); dragging == Edge::none && pad >= 0 && onPadFlagClicked)
        onPadFlagClicked (pad);
}

void MainWaveformDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == Edge::none)
        return;
    const float ratio = e.position.x / (float) getWidth();
    if (dragging == Edge::start)
        selectionStart = juce::jlimit (0.0f, juce::jmax (0.0f, selectionEnd - 0.02f), ratio);
    else
        selectionEnd = juce::jlimit (juce::jmin (1.0f, selectionStart + 0.02f), 1.0f, ratio);
    repaint();
}

void MainWaveformDisplay::mouseUp (const juce::MouseEvent&)
{
    if (std::exchange (dragging, Edge::none) != Edge::none && onSelectionFinished)
        onSelectionFinished (selectionStart, selectionEnd);
}
