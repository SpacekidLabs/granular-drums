#pragma once

#include <JuceHeader.h>

// Dragging it out drops files into the host or the Finder
class FileDragButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;

    // Makes the files when a drag starts
    std::function<juce::StringArray()> makeFiles;

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 6 || ! makeFiles)
            return;
        dragging = true;
        const auto files = makeFiles();
        if (! files.isEmpty())
            juce::DragAndDropContainer::performExternalDragDropOfFiles (files, false, this);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        dragging = false;
        juce::TextButton::mouseUp (e);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = false;
        juce::TextButton::mouseDown (e);
    }

private:
    bool dragging = false;
};
