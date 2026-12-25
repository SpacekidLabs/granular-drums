#pragma once

#include <JuceHeader.h>
#include "Theme.h"

// Over everything while something is dragged: a sound, a pad on its way to another one's place, or
// a modulation source. Nothing here appears or leaves from one picture to the next: one ring glides
// from place to place, and what is let go of flies to where it belongs (2026-12-25)
class DragOverlay : public juce::Component
{
public:
    DragOverlay();

    // Where it goes if you let go now. On a pad the text lies on a veil; elsewhere it has a box
    struct Place
    {
        juce::Rectangle<float> box; // empty: nowhere
        juce::Rectangle<float> pad; // of a pad that is meant too
        juce::String text;
        bool boxed = false;
    };
    void mark (const Place&);

    // A sound of the Files list: its name lifts off the row and stays by the mouse
    void holdFile (const juce::String& name, juce::Point<float> mouse, juce::Point<float> row);
    void letGoOfFile (juce::Rectangle<float> pad); // into that pad; empty: back to its row
    // What was in this place gives way to what is there now
    void melt (const juce::Image& before, juce::Rectangle<float> area);

    // A pad: placeOf and pictureOf (pad, the place whose number it has) are asked until it is let go
    using PlaceOf = std::function<juce::Rectangle<float> (int pad)>;
    using PictureOf = std::function<juce::Image (int pad, int place)>;
    void liftPad (int pad, juce::Colour ground, PlaceOf, PictureOf);
    void carryPad (juce::Point<float> topLeft, int onto); // onto: the pad under it, which already moves over; or -1
    void letGoOfPad(); // onto the one it is over, or back home. To call before the pads are really swapped
    bool isCarryingPad() const { return carried.pad >= 0 && ! carried.landing; }
    int getOnto() const { return carried.onto; }

    void dragSource (int source, juce::Point<float> from, juce::Point<float> to); // source -1: let go

    void paint (juce::Graphics&) override;

    bool isMoving() const;
    void advance (double seconds);
    void setSteppedByHand() { byHand = true; } // tests: only advance() moves it. Without a window it is always there already

private:
    struct Mark { Place place; float alpha = 0.0f, to = 1.0f; };
    struct Guest { int pad; juce::Image there, home; juce::Rectangle<float> place, now; bool visiting; double wait; }; // wait: a pad passed over on the way stays where it is
    struct Melting { juce::Image before; juce::Rectangle<float> area; float alpha; };

    juce::Rectangle<float> labelBounds() const;
    juce::Rectangle<float> sourceBounds() const;
    void repaintAll(); // where there is anything now
    void changed();

    std::vector<Mark> marks;
    juce::Rectangle<float> ring, ringTo;
    float ringAlpha = 0.0f, ringAlphaTo = 0.0f;

    juce::String file;
    juce::Point<float> fileAt, fileOffset, fileOffsetTo, fileRow;
    float fileAlpha = 0.0f, fileAlphaTo = 0.0f;
    std::vector<Melting> melting;

    struct Carried
    {
        int pad = -1, onto = -1;
        bool landing = false;
        juce::Image picture;
        juce::Rectangle<float> home, now;
        juce::Colour ground;
    } carried;
    std::vector<Guest> guests; // the pads that move over for it, or go back
    PlaceOf placeOf;
    PictureOf pictureOf;

    int source = -1;
    juce::Point<float> sourceFrom, sourceTo;

    bool byHand = false;
    double lastTime = 0.0;
    juce::VBlankAttachment vblank;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DragOverlay)
};
