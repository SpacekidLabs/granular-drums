#include "MainWaveformDisplay.h"
#include "../DSP/PadRole.h"
#include "Theme.h"

namespace
{
    // Mockup W3 "Coloured wave" (2026-12-11): the wave takes each pad's colour where
    // it plays, with a numbered dot for each pad on a rail underneath
    constexpr float railHeight = 20.0f, dotSize = 15.0f;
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

        const auto rail = area.withTop (area.getBottom() - railHeight);
        const auto waveArea = area.withBottom (rail.getY()).reduced (0.0f, 6.0f);
        g.setColour (theme::well);
        g.fillRect (rail);

        // The whole sound in grey, then each pad's slice in its colour
        g.setColour (theme::mute.withAlpha (0.5f));
        peaks.draw (g, waveArea);
        for (int pad = 0; pad < numPads; ++pad)
        {
            const auto slice = sliceOf (pad);
            if (slice.isEmpty())
                continue;
            juce::Graphics::ScopedSaveState inSlice (g);
            g.reduceClipRegion (slice.withY (0.0f).withHeight ((float) getHeight()).getSmallestIntegerContainer());
            g.setColour (roleColour (pad));
            peaks.draw (g, waveArea);
        }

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
            g.fillRect (x - 1.5f, 0.0f, 3.0f, rail.getY());
            theme::drawBox (g, juce::Rectangle<float> (12.0f, 26.0f).withCentre ({ x, waveArea.getCentreY() }), theme::panel, 4.0f);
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
    const float x = (float) region.sampleIndex / total * w;
    return { x, 0.0f, juce::jmax (2.0f, (float) region.lengthInSamples / total * w), (float) getHeight() - railHeight };
}

// The pad's dot on the rail, under the middle of its slice
juce::Rectangle<float> MainWaveformDisplay::flag (int pad) const
{
    const auto slice = sliceOf (pad);
    if (slice.isEmpty())
        return {};
    return juce::Rectangle<float> (dotSize, dotSize).withCentre ({ dotCentres()[(size_t) pad], (float) getHeight() - railHeight * 0.5f });
}

// Each dot sits under the middle of its slice; dots that would touch are pushed apart
std::array<float, numPads> MainWaveformDisplay::dotCentres() const
{
    std::array<float, numPads> x {};
    std::array<int, numPads> order {};
    for (int pad = 0; pad < numPads; ++pad)
    {
        x[(size_t) pad] = sliceOf (pad).getCentreX();
        order[(size_t) pad] = pad;
    }
    std::sort (order.begin(), order.end(), [&] (int a, int b) { return x[(size_t) a] < x[(size_t) b]; });
    const float gap = dotSize + 1.0f, left = dotSize * 0.5f + 3.0f, right = (float) getWidth() - left;
    float last = left - gap;
    for (int pad : order)
        last = x[(size_t) pad] = juce::jmax (x[(size_t) pad], last + gap);
    // Back from the right edge if they ran off it
    float next = right + gap;
    for (auto it = order.rbegin(); it != order.rend(); ++it)
        next = x[(size_t) *it] = juce::jmin (x[(size_t) *it], next - gap);
    return x;
}

void MainWaveformDisplay::drawFlag (juce::Graphics& g, int pad)
{
    const auto dot = flag (pad);
    if (dot.isEmpty())
        return;
    const bool chosen = pad == selectedPad;
    const auto d = chosen ? dot.expanded (1.0f) : dot;
    g.setColour (roleColour (pad));
    g.fillEllipse (d);
    g.setColour (theme::ink);
    g.drawEllipse (d.reduced (chosen ? 1.5f : 0.8f), chosen ? 3.0f : 1.6f);
    if (chosen)
    {
        // The chosen pad's slice gets an ink outline
        const auto slice = sliceOf (pad);
        g.drawRect (slice.withTrimmedTop (2.0f), 1.5f);
    }
    g.setFont (theme::font (pad >= 9 ? 9.0f : 10.0f, theme::Weight::bold));
    g.drawText (juce::String (pad + 1), d.translated (0.0f, 0.5f), juce::Justification::centred, false);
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
    if (! hasSound() || p.y > (float) getHeight() - railHeight)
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
