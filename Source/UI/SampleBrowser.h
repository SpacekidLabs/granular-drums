#pragma once

#include "ValueSlider.h"
#include "WavePeaks.h"

// Your sample folders, and the sounds of the open one with their waves (mockup 4, 2026-12-24).
// A click puts a sound on the chosen pad, and it can be dragged to any other
class SampleBrowser : public juce::Component, private juce::AsyncUpdater
{
public:
    explicit SampleBrowser (GranularDrumsProcessor&);
    ~SampleBrowser() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    void showPad (int pad);
    void openFolder (const juce::File&);
    bool isAlone() const { return alone; } // a sound put on a pad is played at once
    std::function<void (const juce::File&, const juce::MouseEvent&, bool dropped)> onDragged;
    static juce::File foldersFile(); // the folders you added, for every Granular Drums

private:
    struct Folder { juce::File file; int depth = 0; bool added = false; };
    struct Look { WavePeaks peaks; double seconds = 0.0; }; // seconds 0: can't be read
    class Reader;
    class FolderList;
    class SoundList;

    void buildFolders();
    void addToFolders (juce::Array<Folder>&, const juce::File&, int depth, bool added) const;
    void readFolder();
    void chooseFolder();
    void removeFolder (const juce::File&);
    void choose (int row);
    void mouseDown (const juce::MouseEvent&) override; // of the sounds' list
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void handleAsyncUpdate() override;

    GranularDrumsProcessor& processor;
    int pad = 0;
    juce::Array<juce::File> added;
    juce::String followed; // the file whose folder the list last went to
    void readFolders();
    void changeFolders (const std::function<void (juce::Array<juce::File>&)>&);
    juce::Array<Folder> folders;
    juce::File current;
    juce::Array<juce::File> sounds;
    bool alone = true;
    juce::File pressed; // the sound under the mouse button
    bool held = false, dragging = false;

    std::unique_ptr<FolderList> folderModel;
    std::unique_ptr<SoundList> soundModel;
    juce::ListBox folderList, soundList;
    juce::TextButton addButton { "+  Add folder" }, aloneButton { "Alone" }, beatButton { "In the beat" };
    ValueSlider level;
    juce::Rectangle<int> hearIt, levelName;
    int divider = 0;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::CriticalSection looksLock;
    std::map<juce::String, Look> looks;
    std::unique_ptr<Reader> reader; // last, so that it stops first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleBrowser)
};
