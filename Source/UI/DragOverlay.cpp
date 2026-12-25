#include "DragOverlay.h"
#include "ModStrip.h"

namespace
{
    // How far a thing comes in this time if it does two thirds of the way in `pace` seconds
    float share (double seconds, double pace) { return 1.0f - (float) std::exp (-seconds / pace); }

    constexpr double ringPace = 0.035, glidePace = 0.045, fadePace = 0.045, meltSeconds = 0.16, restSeconds = 0.1;
    const juce::Point<float> besideMouse { 12.0f, 10.0f };

    void glide (juce::Point<float>& now, juce::Point<float> to, float s)
    {
        now += (to - now) * s;
        if (now.getDistanceFrom (to) < 0.4f)
            now = to;
    }

    void glide (juce::Rectangle<float>& now, juce::Rectangle<float> to, float s)
    {
        auto a = now.getTopLeft(), b = now.getBottomRight();
        glide (a, to.getTopLeft(), s);
        glide (b, to.getBottomRight(), s);
        now = { a, b };
    }

    void fade (float& now, float to, float s)
    {
        now += (to - now) * s;
        if (std::abs (now - to) < 0.02f)
            now = to;
    }

    juce::Font labelFont() { return theme::font (13.0f, theme::Weight::bold); }
}

DragOverlay::DragOverlay()
    : vblank (this, [this] (double now)
      {
          if (! byHand && isMoving())
              advance (juce::jlimit (0.0, 0.05, now - lastTime));
          lastTime = now;
      })
{
    setInterceptsMouseClicks (false, false);
}

bool DragOverlay::isMoving() const
{
    if (! melting.empty() || carried.landing || ! juce::exactlyEqual (ringAlpha, ringAlphaTo) || (ringAlpha > 0.0f && ring != ringTo)
        || (file.isNotEmpty() && (! juce::exactlyEqual (fileAlpha, fileAlphaTo) || fileOffset != fileOffsetTo)))
        return true;
    for (const auto& m : marks)
        if (! juce::exactlyEqual (m.alpha, m.to))
            return true;
    for (const auto& guest : guests)
        if (! guest.visiting || guest.now != carried.home)
            return true;
    return false;
}

void DragOverlay::advance (double seconds)
{
    repaintAll();
    const float faded = share (seconds, fadePace), glided = share (seconds, glidePace);

    glide (ring, ringTo, share (seconds, ringPace));
    fade (ringAlpha, ringAlphaTo, faded);
    for (auto& m : marks)
        fade (m.alpha, m.to, faded);
    std::erase_if (marks, [] (const Mark& m) { return m.alpha <= 0.0f && m.to <= 0.0f; });

    if (file.isNotEmpty())
    {
        glide (fileOffset, fileOffsetTo, glided);
        fade (fileAlpha, fileAlphaTo, faded);
        if (fileAlphaTo <= 0.0f && fileAlpha <= 0.0f)
            file = {};
    }

    for (auto& m : melting)
        m.alpha -= (float) (seconds / meltSeconds);
    std::erase_if (melting, [] (const Melting& m) { return m.alpha <= 0.0f; });

    bool settled = true;
    for (auto& guest : guests)
    {
        guest.wait = guest.visiting && ! carried.landing ? guest.wait - seconds : 0.0;
        if (guest.wait > 0.0)
            continue;
        glide (guest.now, guest.visiting ? carried.home : guest.place, glided);
        settled = settled && guest.now == (guest.visiting ? carried.home : guest.place);
    }
    std::erase_if (guests, [] (const Guest& guest) { return ! guest.visiting && guest.now == guest.place; });
    if (carried.landing)
    {
        const auto to = carried.onto >= 0 ? ringTo : carried.home;
        glide (carried.now, to, glided);
        if (settled && carried.now == to) // from here on it is the pads themselves
        {
            carried = {};
            guests.clear();
        }
    }
    repaintAll();
}

// In a window it moves with the screen; elsewhere there is nobody to see it on its way
void DragOverlay::changed()
{
    repaintAll();
    if (! byHand && getPeer() == nullptr)
        while (isMoving())
            advance (1.0);
}

void DragOverlay::mark (const Place& place)
{
    repaintAll();
    const bool any = ! place.box.isEmpty();
    ringAlphaTo = any ? 1.0f : 0.0f;
    if (any)
    {
        ringTo = place.box;
        if (ringAlpha <= 0.0f)
            ring = ringTo;
    }

    auto isIt = [&] (const Mark& m) { return m.place.box == place.box && m.place.pad == place.pad && m.place.text == place.text; };
    bool there = false;
    for (auto& m : marks)
    {
        m.to = any && isIt (m) ? 1.0f : 0.0f;
        there = there || m.to > 0.0f;
    }
    if (any && ! there && place.text.isNotEmpty())
        marks.push_back ({ place });
    changed();
}

void DragOverlay::holdFile (const juce::String& name, juce::Point<float> mouse, juce::Point<float> row)
{
    repaintAll();
    if (file != name || fileAlphaTo <= 0.0f)
    {
        file = name;
        fileRow = row;
        fileOffset = row - mouse;
        fileAlpha = 0.4f;
    }
    fileOffsetTo = besideMouse;
    fileAlphaTo = 1.0f;
    fileAt = mouse;
    changed();
}

void DragOverlay::letGoOfFile (juce::Rectangle<float> pad)
{
    repaintAll();
    const auto label = labelBounds();
    fileOffsetTo = (pad.isEmpty() ? fileRow : pad.getCentre() - label.withZeroOrigin().getCentre()) - fileAt;
    fileAlphaTo = 0.0f;
    changed();
}

void DragOverlay::melt (const juce::Image& before, juce::Rectangle<float> area)
{
    melting.push_back ({ before, area, 1.0f });
    changed();
}

void DragOverlay::liftPad (int pad, juce::Colour ground, PlaceOf places, PictureOf pictures)
{
    repaintAll();
    placeOf = std::move (places);
    pictureOf = std::move (pictures);
    guests.clear();
    carried = {};
    carried.pad = pad;
    carried.home = carried.now = placeOf (pad);
    carried.picture = pictureOf (pad, pad);
    carried.ground = ground;
    changed();
}

void DragOverlay::carryPad (juce::Point<float> topLeft, int onto)
{
    if (! isCarryingPad())
        return;
    repaintAll();
    carried.now = carried.home.withPosition (topLeft);
    if (std::exchange (carried.onto, onto) != onto)
    {
        carried.picture = pictureOf (carried.pad, onto >= 0 ? onto : carried.pad);
        bool known = false;
        for (auto& guest : guests)
        {
            if (std::exchange (guest.visiting, guest.pad == onto) != guest.visiting && guest.visiting)
                guest.wait = restSeconds;
            known = known || guest.visiting;
        }
        if (onto >= 0 && ! known)
            guests.push_back ({ onto, pictureOf (onto, carried.pad), pictureOf (onto, onto), placeOf (onto), placeOf (onto), true, restSeconds });
        mark ({ onto >= 0 ? placeOf (onto) : juce::Rectangle<float>(), {}, {} });
    }
    changed();
}

void DragOverlay::letGoOfPad()
{
    if (! isCarryingPad())
        return;
    repaintAll();
    carried.landing = true;
    placeOf = nullptr;
    pictureOf = nullptr;
    mark ({}); // ringTo stays where it was: that is where the pad lands
}

void DragOverlay::dragSource (int newSource, juce::Point<float> from, juce::Point<float> to)
{
    repaintAll();
    source = newSource;
    sourceFrom = from;
    sourceTo = to;
    repaintAll();
}

juce::Rectangle<float> DragOverlay::labelBounds() const
{
    const float w = juce::jmin (180.0f, juce::GlyphArrangement::getStringWidth (labelFont(), file) + 22.0f);
    return juce::Rectangle<float> (w, 24.0f).withPosition (fileAt + fileOffset).constrainedWithin (getLocalBounds().toFloat());
}

juce::Rectangle<float> DragOverlay::sourceBounds() const
{
    const float rise = juce::jmax (30.0f, std::abs (sourceTo.y - sourceFrom.y) * 0.6f);
    return juce::Rectangle<float> (sourceFrom, sourceTo).expanded (12.0f, rise + 12.0f)
        .getUnion (juce::Rectangle<float> ((float) ModStrip::pillWidth (source), 22.0f).withPosition (sourceTo.translated (8.0f, -34.0f)));
}

// The rest of the window isn't drawn again for every move of the mouse
void DragOverlay::repaintAll()
{
    auto dirty = [this] (juce::Rectangle<float> area)
    {
        if (! area.isEmpty())
            repaint (area.expanded (5.0f).getSmallestIntegerContainer());
    };
    if (ringAlpha > 0.0f)
        dirty (ring);
    for (const auto& m : marks)
    {
        dirty (m.place.box);
        dirty (m.place.pad);
    }
    if (file.isNotEmpty())
        dirty (labelBounds());
    for (const auto& m : melting)
        dirty (m.area);
    if (carried.pad >= 0)
    {
        dirty (carried.home);
        dirty (carried.now);
        if (carried.landing && carried.onto >= 0)
            dirty (ringTo);
    }
    for (const auto& guest : guests)
    {
        dirty (guest.place);
        dirty (guest.now);
    }
    if (source >= 0)
        dirty (sourceBounds());
}

void DragOverlay::paint (juce::Graphics& g)
{
    for (const auto& m : melting)
    {
        const float a = juce::jlimit (0.0f, 1.0f, m.alpha);
        g.setOpacity (a * a * (3.0f - 2.0f * a)); // the two are both there only for a moment
        g.drawImage (m.before, m.area);
    }

    if (carried.pad >= 0)
    {
        auto empty = [&] (juce::Rectangle<float> box)
        {
            g.setColour (carried.ground);
            g.fillRect (box);
            theme::drawBox (g, box, theme::well, 8.0f, 1.0f, theme::mute);
        };
        empty (carried.home);
        for (const auto& guest : guests)
            if (guest.now != guest.place)
                empty (guest.place);
        for (const auto& guest : guests)
            if (guest.now != guest.place)
            {
                g.setOpacity (1.0f);
                g.drawImage (guest.visiting ? guest.there : guest.home, guest.now);
            }
    }

    for (const auto& m : marks)
    {
        const auto& place = m.place;
        const auto box = place.pad.isEmpty() ? place.box : place.pad;
        const auto font = theme::font (15.0f, theme::Weight::bold);
        g.setFont (font);
        if (place.boxed)
        {
            const auto label = box.withSizeKeepingCentre (juce::GlyphArrangement::getStringWidth (font, place.text) + 28.0f, 30.0f);
            theme::drawBox (g, label, theme::panel.withAlpha (m.alpha), 7.0f, theme::outline, theme::ink.withAlpha (m.alpha));
        }
        else
        {
            g.setColour (theme::panel.withAlpha (0.55f * m.alpha));
            g.fillRoundedRectangle (box.reduced (1.0f), 9.0f);
        }
        g.setColour (theme::ink.withAlpha (m.alpha));
        g.drawText (place.text, box, juce::Justification::centred, false);
    }

    if (ringAlpha > 0.0f)
    {
        g.setColour (theme::chosen.withAlpha (ringAlpha));
        g.drawRoundedRectangle (ring.reduced (1.0f), 10.0f, 4.0f);
    }

    if (carried.pad >= 0)
    {
        g.setOpacity (carried.landing ? 1.0f : 0.9f);
        g.drawImage (carried.picture, carried.now);
    }

    if (file.isNotEmpty())
    {
        const auto label = labelBounds();
        theme::drawBox (g, label, theme::panel.withAlpha (fileAlpha), 7.0f, theme::outline, theme::ink.withAlpha (fileAlpha));
        g.setColour (theme::ink.withAlpha (fileAlpha));
        g.setFont (labelFont());
        g.drawText (file, label.reduced (9.0f, 0.0f), juce::Justification::centredLeft, true);
    }

    if (source >= 0)
    {
        juce::Path line, dashed;
        line.startNewSubPath (sourceFrom);
        const float rise = juce::jmax (30.0f, std::abs (sourceTo.y - sourceFrom.y) * 0.6f);
        line.cubicTo (sourceFrom.translated (0.0f, -rise), sourceTo.translated (0.0f, rise * 0.6f), sourceTo);
        const float dashes[] = { 5.0f, 5.0f };
        juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createDashedStroke (dashed, line, dashes, 2);
        g.setColour (theme::modSource (source).withAlpha (0.8f));
        g.fillPath (dashed);
        ModStrip::drawPill (g, juce::Rectangle<float> ((float) ModStrip::pillWidth (source), 22.0f).withPosition (sourceTo.translated (8.0f, -34.0f)), source, true);
    }
}
