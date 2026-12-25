#include "MainWaveformDisplay.h"
#include "../DSP/PadRole.h"
#include "Theme.h"
#include <algorithm>
#include <tuple>

namespace
{
    constexpr float flagWidth = 24.0f, flagHeight = 18.0f;
}

void MainWaveformDisplay::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    theme::drawPanel (g, getLocalBounds());
    g.setColour (theme::ink);

    if (showsProgress)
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

        peaks.draw (g, area.withTrimmedTop (flagHeight + 3.0f).withTrimmedBottom (4.0f));

        const float x1 = selectionStart * area.getWidth(), x2 = selectionEnd * area.getWidth();
        g.setColour (theme::ground.withAlpha (0.78f));
        g.fillRect (0.0f, 0.0f, x1, area.getHeight());
        g.fillRect (x2, 0.0f, area.getWidth() - x2, area.getHeight());

        // The lines first, so that none crosses a flag that moved aside; the chosen pad's on top
        for (const bool line : { true, false })
        {
            for (int pad = 0; pad < numPads; ++pad)
                if (pad != selectedPad)
                    drawFlag (g, pad, line);
            drawFlag (g, selectedPad, line);
        }

        g.setColour (theme::ink);
        for (float x : { juce::jmax (x1, 3.0f), juce::jmin (x2, area.getWidth() - 3.0f) })
        {
            g.fillRect (x - 1.5f, 0.0f, 3.0f, area.getHeight());
            // At an end the handle stays whole, inside the box
            const float handleX = juce::jlimit (9.0f, area.getWidth() - 9.0f, x);
            theme::drawBox (g, juce::Rectangle<float> (12.0f, 26.0f).withCentre ({ handleX, area.getCentreY() + flagHeight * 0.5f }), theme::panel, 4.0f);
            g.setColour (theme::ink);
        }
    }

    if (dropHint.isNotEmpty())
    {
        // A ring and a label; the recording stays in view
        g.setColour (theme::chosen);
        g.drawRoundedRectangle (area.reduced (2.0f), 9.0f, 4.0f);
        const auto font = theme::font (15.0f, theme::Weight::bold);
        const auto label = area.withSizeKeepingCentre (juce::GlyphArrangement::getStringWidth (font, dropHint) + 28.0f, 30.0f);
        theme::drawBox (g, label, theme::panel, 7.0f);
        g.setColour (theme::ink);
        g.setFont (font);
        g.drawText (dropHint, label, juce::Justification::centred, false);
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
        if (message.isEmpty())
        {
            g.setFont (theme::font (22.0f, theme::Weight::demi));
            g.drawText ("Drop any sound here", getLocalBounds().reduced (20, 0).translated (0, -12), juce::Justification::centred, true);
            g.setColour (theme::mute);
            g.setFont (theme::font (14.0f, theme::Weight::demi));
            g.drawText ("A loop, a recording, a whole song: it is cut into 16 pads. Or pick one from Sound, or a kit",
                        getLocalBounds().reduced (20, 0).translated (0, 16), juce::Justification::centred, true);
        }
        else
        {
            // Up to three lines: some messages name a folder
            g.setFont (theme::font (22.0f, theme::Weight::demi));
            g.drawFittedText (message, getLocalBounds().reduced (20, 0), juce::Justification::centred, 3, 0.8f);
        }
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

// Each at its pad's start; where several come close they move apart, just enough to read them all
juce::Rectangle<float> MainWaveformDisplay::flag (int pad) const
{
    if (! hasSound() || regions[(size_t) pad].lengthInSamples <= 0)
        return {};
    std::array<std::pair<float, int>, numPads> places;
    int count = 0;
    for (int i = 0; i < numPads; ++i)
        if (regions[(size_t) i].lengthInSamples > 0)
            places[(size_t) count++] = { (float) regions[(size_t) i].sampleIndex / (float) sample->buffer.getNumSamples() * (float) getWidth(), i };
    // Of pads with the same slice the chosen one stays at the line
    std::sort (places.begin(), places.begin() + count, [this] (const auto& a, const auto& b)
    {
        return std::tuple (a.first, a.second != selectedPad, a.second) < std::tuple (b.first, b.second != selectedPad, b.second);
    });
    constexpr float step = flagWidth + 1.0f;
    float from = 4.0f;
    for (int i = 0; i < count; ++i)
    {
        auto& x = places[(size_t) i].first;
        x = juce::jmax (x, from);
        from = x + step;
    }
    float upTo = (float) getWidth() - 4.0f - flagWidth;
    for (int i = count; --i >= 0;)
    {
        auto& x = places[(size_t) i].first;
        x = juce::jmin (x, upTo);
        upTo = x - step;
        if (places[(size_t) i].second == pad)
            return { x, 0.0f, flagWidth, flagHeight };
    }
    return {};
}

void MainWaveformDisplay::drawFlag (juce::Graphics& g, int pad, bool line)
{
    const auto f = flag (pad);
    if (f.isEmpty())
        return;
    const bool chosen = pad == selectedPad;
    const float x = (float) regions[(size_t) pad].sampleIndex / (float) sample->buffer.getNumSamples() * (float) getWidth();
    if (line)
    {
        g.setColour (chosen ? roleColour (pad) : theme::mute.withAlpha (0.6f));
        g.fillRect (x - 1.0f, 0.0f, chosen ? 3.0f : 2.0f, (float) getHeight());
        return;
    }
    theme::drawBox (g, f, roleColour (pad), 4.0f, chosen ? 3.0f : 2.0f);
    g.setColour (theme::ink);
    g.setFont (theme::font (11.0f, theme::Weight::bold));
    g.drawText (juce::String (pad + 1), f, juce::Justification::centred, false);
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
    if (std::exchange (dropHint, text) != text)
        repaint();
}

void MainWaveformDisplay::setAnalysisState (bool isAnalyzing, float newProgress)
{
    // The bar only for a sound that takes a while: for a short one it would flash by
    constexpr juce::uint32 patience = 300;
    const auto now = juce::Time::getMillisecondCounter();
    if (isAnalyzing && ! analyzing)
        analysisStart = now;
    analyzing = isAnalyzing;
    const bool shows = analyzing && (showsProgress || now - analysisStart >= patience);
    if (std::exchange (showsProgress, shows) != shows || (shows && std::abs (progress - newProgress) > 0.005f))
    {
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
