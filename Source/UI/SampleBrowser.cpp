#include "SampleBrowser.h"

// Reads the waves in the background, the ones asked for last first
class SampleBrowser::Reader : public juce::Thread
{
public:
    explicit Reader (SampleBrowser& b) : Thread ("Granular Drums sample list"), browser (b) { formats.registerBasicFormats(); }
    ~Reader() override { stopThread (5000); }

    void read (const juce::Array<juce::File>& files)
    {
        {
            const juce::ScopedLock sl (lock);
            wanted = files;
        }
        if (! isThreadRunning())
            startThread (juce::Thread::Priority::low);
        notify();
    }

private:
    void run() override
    {
        while (! threadShouldExit())
        {
            juce::File file;
            {
                const juce::ScopedLock sl (lock);
                if (! wanted.isEmpty())
                    file = wanted.removeAndReturn (0);
            }
            if (file == juce::File())
            {
                wait (-1);
                continue;
            }
            {
                const juce::ScopedLock sl (browser.looksLock);
                if (browser.looks.count (file.getFullPathName()) > 0)
                    continue;
            }

            Look look;
            if (const std::unique_ptr<juce::AudioFormatReader> audio (formats.createReaderFor (file));
                audio != nullptr && audio->sampleRate > 0.0 && audio->lengthInSamples > 1)
            {
                look.seconds = (double) audio->lengthInSamples / audio->sampleRate;
                const int length = (int) juce::jmin (audio->lengthInSamples, (juce::int64) (GranularDrumsProcessor::maxOwnSeconds * audio->sampleRate));
                juce::AudioBuffer<float> buffer (1, length);
                // In parts, so that a slow disk doesn't hold up a window that is closing
                constexpr int part = 65536;
                bool whole = true;
                for (int at = 0; at < length && whole; at += part)
                    whole = ! threadShouldExit() && audio->read (&buffer, at, juce::jmin (part, length - at), at, true, false);
                if (whole)
                    look.peaks.find (buffer, 0, length, 95);
            }
            if (threadShouldExit())
                return;
            {
                const juce::ScopedLock sl (browser.looksLock);
                browser.looks[file.getFullPathName()] = std::move (look);
            }
            browser.triggerAsyncUpdate();
        }
    }

    SampleBrowser& browser;
    juce::AudioFormatManager formats;
    juce::CriticalSection lock;
    juce::Array<juce::File> wanted;
};

class SampleBrowser::FolderList : public juce::ListBoxModel
{
public:
    explicit FolderList (SampleBrowser& b) : browser (b) {}
    int getNumRows() override { return browser.folders.size(); }
    juce::String getNameForRow (int row) override { return browser.folders[row].file.getFileName(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
    {
        if (! juce::isPositiveAndBelow (row, browser.folders.size()))
            return;
        const auto& folder = browser.folders.getReference (row);
        const bool open = folder.file == browser.current;
        if (open)
        {
            g.setColour (theme::ink);
            g.fillRoundedRectangle (juce::Rectangle<int> (0, 1, width, height - 2).toFloat(), 6.0f);
        }
        g.setColour (open ? theme::panel : theme::ink);
        g.setFont (theme::font (13.5f, theme::Weight::demi));
        g.drawFittedText (folder.file.getFileName(), juce::Rectangle<int> (width, height).withTrimmedLeft (10 + 14 * juce::jmin (3, folder.depth)).withTrimmedRight (6),
                          juce::Justification::centredLeft, 1, 0.85f);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (! juce::isPositiveAndBelow (row, browser.folders.size()))
            return;
        const auto folder = browser.folders[row];
        if (! e.mods.isPopupMenu())
        {
            browser.openFolder (folder.file);
            return;
        }
        juce::PopupMenu menu;
        menu.addItem (1, "Show in the file browser");
        if (folder.added)
            menu.addItem (2, "Take it off this list");
        menu.setLookAndFeel (&browser.getLookAndFeel());
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe = juce::Component::SafePointer<SampleBrowser> (&browser), folder] (int id)
        {
            if (safe == nullptr)
                return;
            if (id == 1)
                folder.file.revealToUser();
            if (id == 2)
                safe->removeFolder (folder.file);
        });
    }

private:
    SampleBrowser& browser;
};

class SampleBrowser::SoundList : public juce::ListBoxModel
{
public:
    explicit SoundList (SampleBrowser& b) : browser (b) {}
    int getNumRows() override { return browser.sounds.size(); }
    juce::String getNameForRow (int row) override { return browser.sounds[row].getFileName(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
    {
        if (! juce::isPositiveAndBelow (row, browser.sounds.size()))
            return;
        const auto& file = browser.sounds.getReference (row);
        const auto own = browser.processor.getOwnSound (browser.pad);
        const bool on = own != nullptr && own->path == file.getFullPathName();
        const auto area = juce::Rectangle<int> (width, height);
        if (on)
        {
            theme::drawBox (g, area.toFloat(), browser.processor.padColour (browser.pad), 6.0f);
        }
        else
        {
            g.setColour (theme::well);
            g.fillRect (area.withTop (height - 1).reduced (2, 0));
        }

        Look look;
        bool known = false;
        {
            const juce::ScopedLock sl (browser.looksLock);
            if (const auto found = browser.looks.find (file.getFullPathName()); found != browser.looks.end())
            {
                look = found->second;
                known = true;
            }
        }
        g.setColour (theme::ink.withAlpha (known && look.seconds <= 0.0 ? 0.4f : 1.0f));
        g.setFont (theme::font (13.5f, on ? theme::Weight::bold : theme::Weight::demi));
        const int waveX = width * 41 / 100, waveW = width * 41 / 100;
        g.drawFittedText (file.getFileName(), area.withTrimmedLeft (12).withRight (waveX - 8), juce::Justification::centredLeft, 1, 0.85f);
        if (! known)
            return;
        g.setFont (theme::font (13.0f));
        g.drawText (look.seconds <= 0.0 ? juce::String ("Can't read it") : look.seconds >= 59.5 ? juce::String (juce::roundToInt (look.seconds / 60.0)) + " min" : juce::String (look.seconds, 2) + " s",
                    area.withTrimmedRight (12), juce::Justification::centredRight, false);
        g.setColour (on ? theme::ink : theme::mute);
        look.peaks.draw (g, juce::Rectangle<int> (waveX, 4, waveW, height - 8).toFloat());
    }

    void returnKeyPressed (int row) override { browser.choose (row); }
    void selectedRowsChanged (int row) override
    {
        // With the arrow keys; a click is SampleBrowser::mouseUp, when it's sure not to be a drag
        if (! browser.held)
            browser.choose (row);
    }
    juce::String getTooltipForRow (int row) override { return juce::isPositiveAndBelow (row, browser.sounds.size()) ? browser.sounds[row].getFileName() : juce::String(); }

private:
    SampleBrowser& browser;
};

juce::File SampleBrowser::foldersFile()
{
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    return base.getChildFile ("Application Support/SpaceKidLabs/Granular Drums/sample folders.txt");
   #else
    return base.getChildFile ("SpaceKidLabs/Granular Drums/sample folders.txt");
   #endif
}

void SampleBrowser::readFolders()
{
    added.clear();
    juce::StringArray lines;
    foldersFile().readLines (lines);
    for (const auto& line : lines)
        if (juce::File::isAbsolutePath (line.trim()))
            added.addIfNotAlreadyThere (juce::File (line.trim()));
}

// From the list as it is now: another window may have changed it meanwhile
void SampleBrowser::changeFolders (const std::function<void (juce::Array<juce::File>&)>& change)
{
    if (foldersFile().existsAsFile())
        readFolders();
    change (added);
    juce::StringArray lines;
    for (const auto& f : added)
        lines.add (f.getFullPathName());
    if (foldersFile().getParentDirectory().createDirectory())
        foldersFile().replaceWithText (lines.joinIntoString ("\n"));
}

SampleBrowser::SampleBrowser (GranularDrumsProcessor& p)
    : processor (p), folderModel (std::make_unique<FolderList> (*this)), soundModel (std::make_unique<SoundList> (*this)),
      level (p, "level", "Volume", " dB", ValueSlider::Style::row), reader (std::make_unique<Reader> (*this))
{
    readFolders();

    folderList.setModel (folderModel.get());
    folderList.setTitle ("Sample folders");
    folderList.setRowHeight (28);
    soundList.setModel (soundModel.get());
    soundList.setTitle ("Sounds");
    soundList.setRowHeight (27);
    soundList.setRowSelectedOnMouseDown (false); // on release, while `held` is known
    soundList.addMouseListener (this, true);
    for (auto* list : { &folderList, &soundList })
    {
        list->setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list->getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, theme::mute);
        list->getViewport()->setScrollBarThickness (8);
        addAndMakeVisible (list);
    }

    addButton.setTooltip ("Add a folder of samples to this list");
    addButton.onClick = [this] { chooseFolder(); };
    addAndMakeVisible (addButton);
    aloneButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    beatButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    aloneButton.setTooltip ("Play each sound you click");
    beatButton.setTooltip ("Only put it on the pad, to hear it when the pattern plays it");
    auto setAlone = [this] (bool on)
    {
        alone = on;
        aloneButton.setToggleState (on, juce::dontSendNotification);
        beatButton.setToggleState (! on, juce::dontSendNotification);
    };
    aloneButton.onClick = [setAlone] { setAlone (true); };
    beatButton.onClick = [setAlone] { setAlone (false); };
    setAlone (true);
    addAndMakeVisible (aloneButton);
    addAndMakeVisible (beatButton);
    level.showParameter (0);
    addAndMakeVisible (level);
}

SampleBrowser::~SampleBrowser()
{
    soundList.removeMouseListener (this);
    reader.reset();
    cancelPendingUpdate();
}

void SampleBrowser::showPad (int newPad)
{
    const bool other = pad != newPad;
    pad = newPad;
    if (other)
        level.showParameter (pad);
    if (! isVisible())
        return;
    // To the folder of the pad's sound, if it has one: when that sound is new here, not when you looked
    // into another folder meanwhile
    const auto own = processor.getOwnSound (pad);
    const auto path = own != nullptr ? own->path : juce::String();
    if (std::exchange (followed, path) != path && juce::File::isAbsolutePath (path))
        if (const auto folder = juce::File (path).getParentDirectory(); folder != current && folder.isDirectory())
            openFolder (folder);
    soundList.repaint();
}

void SampleBrowser::visibilityChanged()
{
    if (! isVisible())
    {
        reader->read ({}); // nobody is looking
        return;
    }
    followed = {};
    if (current == juce::File() && ! added.isEmpty())
        openFolder (added[0]);
    else
        reader->read (sounds); // what it hadn't got to
    showPad (pad);
    buildFolders();
}

void SampleBrowser::openFolder (const juce::File& folder)
{
    current = folder;
    buildFolders();
    readFolder();
}

// Your folders, open along the way to the current one
void SampleBrowser::buildFolders()
{
    juce::Array<Folder> now;
    bool shown = current == juce::File();
    for (const auto& folder : added)
    {
        addToFolders (now, folder, 0, true);
        shown = shown || folder == current || current.isAChildOf (folder);
    }
    if (! shown)
        addToFolders (now, current, 0, false);
    folders = std::move (now);
    folderList.updateContent();
    folderList.repaint();
    for (int i = 0; i < folders.size(); ++i)
        if (folders.getReference (i).file == current)
            folderList.scrollToEnsureRowIsOnscreen (i);
}

void SampleBrowser::addToFolders (juce::Array<Folder>& list, const juce::File& folder, int depth, bool isAdded) const
{
    list.add ({ folder, depth, isAdded });
    if (folder != current && ! current.isAChildOf (folder))
        return;
    auto inside = folder.findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false);
    std::sort (inside.begin(), inside.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    for (const auto& child : inside)
        addToFolders (list, child, depth + 1, false);
}

void SampleBrowser::readFolder()
{
    sounds = GranularDrumsProcessor::getSoundsIn (current);
    soundList.deselectAllRows();
    soundList.updateContent();
    soundList.getViewport()->setViewPosition (0, 0);
    if (const auto own = processor.getOwnSound (pad); own != nullptr)
        if (const int row = sounds.indexOf (juce::File::isAbsolutePath (own->path) ? juce::File (own->path) : juce::File()); row >= 0)
            soundList.scrollToEnsureRowIsOnscreen (row);
    soundList.repaint();
    reader->read (sounds);
    repaint();
}

void SampleBrowser::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Add a folder of samples", current.isDirectory() ? current : juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<SampleBrowser> (this)] (const juce::FileChooser& c)
    {
        const auto folder = c.getResult();
        if (safe == nullptr || ! folder.isDirectory())
            return;
        safe->changeFolders ([&folder] (juce::Array<juce::File>& list) { list.addIfNotAlreadyThere (folder); });
        safe->openFolder (folder);
    });
}

void SampleBrowser::removeFolder (const juce::File& folder)
{
    changeFolders ([&folder] (juce::Array<juce::File>& list) { list.removeAllInstancesOf (folder); });
    if (current == folder || current.isAChildOf (folder))
    {
        current = added.isEmpty() ? juce::File() : added[0];
        readFolder();
    }
    buildFolders();
}

void SampleBrowser::choose (int row)
{
    if (! juce::isPositiveAndBelow (row, sounds.size()))
        return;
    const auto file = sounds[row];
    const auto own = processor.getOwnSound (pad);
    if (own == nullptr || own->path != file.getFullPathName())
        if (const auto error = processor.loadPadSound (pad, file); error.isNotEmpty())
        {
            processor.showError (error);
            return;
        }
    if (alone)
        processor.triggerPad (pad);
    soundList.repaint();
}

void SampleBrowser::mouseDown (const juce::MouseEvent& e)
{
    held = true;
    dragging = false;
    pressed = juce::File();
    if (e.mods.isPopupMenu() || (e.eventComponent != &soundList && ! soundList.isParentOf (e.eventComponent)) || dynamic_cast<juce::ScrollBar*> (e.eventComponent) != nullptr)
        return;
    const auto at = e.getEventRelativeTo (&soundList).getPosition();
    if (const int row = soundList.getRowContainingPosition (at.x, at.y); juce::isPositiveAndBelow (row, sounds.size()))
        pressed = sounds[row];
}

void SampleBrowser::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed == juce::File() || (! dragging && e.getDistanceFromDragStart() < 6))
        return;
    dragging = true;
    if (onDragged)
        onDragged (pressed, e, false);
}

void SampleBrowser::mouseUp (const juce::MouseEvent& e)
{
    held = false; // the row has had it already
    const auto file = std::exchange (pressed, juce::File());
    if (file == juce::File())
        return;
    if (! std::exchange (dragging, false))
        choose (sounds.indexOf (file));
    else if (onDragged)
        onDragged (file, e, true);
}

void SampleBrowser::handleAsyncUpdate() { soundList.repaint(); }

void SampleBrowser::paint (juce::Graphics& g)
{
    g.setColour (theme::well);
    g.fillRect (divider, 0, 2, getHeight());
    g.setColour (theme::ink);
    g.setFont (theme::font (13.0f));
    g.drawText ("Hear it", hearIt, juce::Justification::centredLeft, false);
    if (sounds.isEmpty())
    {
        g.setColour (theme::mute);
        g.setFont (theme::font (14.0f, theme::Weight::demi));
        g.drawFittedText (current == juce::File() ? "Add a folder of samples, or drop a file on a pad" : "No sounds in this folder",
                          soundList.getBounds(), juce::Justification::centred, 2);
    }
}

void SampleBrowser::resized()
{
    auto area = getLocalBounds();
    auto left = area.removeFromLeft (150);
    addButton.setBounds (left.removeFromBottom (28));
    left.removeFromBottom (6);
    folderList.setBounds (left);
    area.removeFromLeft (11);
    divider = area.getX();
    area.removeFromLeft (13);
    auto foot = area.removeFromBottom (28);
    area.removeFromBottom (8);
    soundList.setBounds (area);
    foot.removeFromLeft (12);
    hearIt = foot.removeFromLeft (44);
    aloneButton.setBounds (foot.removeFromLeft (64));
    foot.removeFromLeft (-2);
    beatButton.setBounds (foot.removeFromLeft (82));
    level.setBounds (foot.removeFromRight (230));
}
