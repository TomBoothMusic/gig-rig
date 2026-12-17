#include "SongsPanel.h"
#include "Launch.h"
#include "EffectsPanel.h"

namespace gigrig
{

namespace
{
    void field (juce::TextEditor& e, const juce::String& hint)
    {
        e.setTextToShowWhenEmpty (hint, style::textDim);
        e.setColour (juce::TextEditor::backgroundColourId, style::panel);
        e.setColour (juce::TextEditor::textColourId, style::textMain);
        e.setColour (juce::TextEditor::outlineColourId, style::textDim.withAlpha (0.4f));
    }
}

SongsPanel::SongsPanel (AudioEngine& e, SongBook& b)
    : engine (e), book (b), rack (e.effects())
{
    style::body (songLabel, "Song");
    style::body (statusLabel, {});
    style::body (programLabel, "Try a program number");
    style::body (newLabel, "New entry");
    style::heading (switchHeading, "FX SWITCHES (THIS SONG, FIRST 12 ROWS; ALL 24 ON THE TABLET)");
    style::heading (fileHeading, "THIS SONG'S FILE");
    style::heading (notesHeading, "WHAT HAPPENED");
    style::body (helpLabel, {});
    helpLabel.setColour (juce::Label::textColourId, style::textDim);
    helpLabel.setFont (juce::Font (juce::FontOptions (12.5f)));
    statusLabel.setColour (juce::Label::textColourId, style::green);

    style::combo (songBox);
    songBox.setTooltip ("The same list as the Looper tab's Song box. Loading a song clears every loop and sets its sounds.");
    songBox.onChange = [this] { book.choose (songBox.getSelectedId() - 1, "chosen on the Songs tab"); };

    field (programEditor, "e.g. 11");
    field (newName, "Name, e.g. Under The Bridge");
    field (newProgram, "Program");
    programEditor.setInputRestrictions (3, "0123456789");
    newProgram.setInputRestrictions (3, "0123456789");
    programEditor.onReturnKey = [this] { programButton.triggerClick(); };
    programButton.setTooltip ("Does exactly what a program change from Songbook Pro does. Programs count from 1.");

    programButton.onClick = [this]
    {
        if (const int n = programEditor.getText().getIntValue(); n >= 1 && n <= 128)
            book.programChange (n, "the Songs tab");
        else
            say ("Type a program number from 1 to 128 first.");
    };

    keepButton.setTooltip ("Writes this song's file: for each chain that is on, the presets it was built from and anything changed since, plus the switches below.");
    defaultButton.setTooltip ("Every song with no lines of its own for a chain uses the default sounds.");
    forgetButton.setTooltip ("Takes this song's own sounds away, so it follows the default sounds again.");
    againButton.setTooltip ("Puts the chains and switches back the way this song's file (and the default sounds) say.");
    keepButton.onClick    = [this] { say (book.keepForCurrent()); };
    defaultButton.onClick = [this] { say (book.keepAsDefault()); };
    forgetButton.onClick  = [this] { say (book.forgetCurrent()); };
    againButton.onClick   = [this] { book.applySounds ("asked for on the Songs tab"); };
    windowButton.onClick  = [this] { if (onWindowButton != nullptr) onWindowButton(); };
    moveButton.setTooltip ("For every song: the vocal's reverb and delay and the acoustic's room move out of the effects chains and into the mixer, after the looper, with the same settings. "
                           "Delay throws, electric guitar delays and your presets are left alone. The songs folder is copied to a backup first.");
    backButton.setTooltip ("Copies the song files back from the newest backup that 'Move reverbs and delays to the mixer' made.");
    moveButton.onClick    = [this] { say (book.moveSoundsToMixer()); };
    backButton.onClick    = [this] { say (book.restoreSongsBackup()); };
    tidyButton.setTooltip ("Lists the effect presets that no song, not the default sounds and no chain on screen uses. Press it a second time to move them into a 'Not used' folder inside the presets folder. Nothing is deleted.");
    untidyButton.setTooltip ("Moves the presets from the newest 'Not used' folder back into the presets folder.");
    tidyButton.onClick    = [this] { say (book.tidyPresets()); };
    untidyButton.onClick  = [this] { say (book.restoreTidiedPresets()); };
    windowButton.setTooltip ("Lifts the Songs tab out into a window of its own, so it can sit on a second screen while the Effects tab stays open. Closing that window puts it back.");
    folderButton.onClick  = [this] { book.folder().createDirectory(); launch::open (book.folder()); };

    addButton.onClick = [this]
    {
        const auto error = book.addEntry (newName.getText(), newProgram.getText().getIntValue());

        if (error.isNotEmpty())
        {
            say (error);
            return;
        }

        newName.clear();
        newProgram.clear();
    };

    copyButton.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard ("Gig Rig build " + juce::String (GIGRIG_BUILD_LABEL) + "\n" + book.reportText() + "\n" + rack.reportText());
        copyButton.setButtonText ("Copied");
        copiedTicks = 8;
    };

    tailsBox.setColour (juce::ToggleButton::textColourId, style::textMain);
    tailsBox.setTooltip ("On: when a song or preset changes a chain's effects, the old delay repeats and reverb fade away by themselves (up to 10 seconds). Off: they stop at once.");
    tailsBox.onClick = [this] { rack.setTailsRingOut (tailsBox.getToggleState()); };

    // Looper off (docs/songs.md): saved in the song's file at once; off clears every loop.
    looperOffBox.setColour (juce::ToggleButton::textColourId, style::textMain);
    looperOffBox.onClick = [this] { say (book.setLooperOff (looperOffBox.getToggleState())); };

    for (int i = 0; i < shownRows; ++i)
        for (auto* box : { &switchBoxes[(size_t) i], &actionBoxes[(size_t) i] })
        {
            style::combo (*box);
            box->onChange = [this, i] { EffectsPanel::pushPedalRow (rack, i, switchBoxes[(size_t) i], actionBoxes[(size_t) i]); };
            addAndMakeVisible (box);
        }

    style::readOnlyEditor (fileView);
    style::readOnlyEditor (notesView);
    fileView.setMultiLine (true, true);         // wrap: these are sentences, not tables
    notesView.setMultiLine (true, true);

    for (auto* c : std::initializer_list<juce::Component*> { &songLabel, &statusLabel, &programLabel, &newLabel, &switchHeading, &fileHeading, &notesHeading, &helpLabel,
                                                             &songBox, &programEditor, &newName, &newProgram, &fileView, &notesView, &programButton, &copyButton,
                                                             &keepButton, &defaultButton, &forgetButton, &folderButton, &addButton, &againButton, &windowButton, &moveButton, &backButton, &tidyButton, &untidyButton, &tailsBox, &looperOffBox })
        addAndMakeVisible (c);

    refresh();
    startTimerHz (4);
}

SongsPanel::~SongsPanel()
{
    stopTimer();
}

void SongsPanel::say (const juce::String& text)
{
    said = text;
    refresh();
}

void SongsPanel::refresh()
{
    songBox.clear (juce::dontSendNotification);

    for (int i = 0; i < book.numEntries(); ++i)
    {
        const auto& e = book.entry (i);
        songBox.addItem (e.shown() + (e.program > 0 ? "   (program " + juce::String (e.program) + ")" : juce::String())
                                + (e.hasFile && e.sounds.saysAnything() ? "   *" : ""), i + 1);
    }

    songBox.setSelectedId (book.currentIndex() + 1, juce::dontSendNotification);
    statusLabel.setText (book.statusLine(), juce::dontSendNotification);
    tailsBox.setToggleState (rack.tailsRingOut(), juce::dontSendNotification);
    looperOffBox.setToggleState (book.looperIsOff(), juce::dontSendNotification);
    forgetButton.setEnabled (book.currentEntry().hasFile);

    for (int i = 0; i < shownRows; ++i)
        EffectsPanel::fillPedalRow (rack, i, switchBoxes[(size_t) i], actionBoxes[(size_t) i]);

    refreshNotes();
}

void SongsPanel::refreshNotes()
{
    statusLabel.setText (book.statusLine(), juce::dontSendNotification);

    const auto& e = book.currentEntry();
    const auto file = e.hasFile ? e.sounds.toText (e.name)
                                : "\"" + e.shown() + "\" has no file of its own yet.\n\n"
                                  + (book.hasDefault() ? "It uses the default sounds." : "There are no default sounds either, so loading it leaves the effects as they are.")
                                  + "\n\nPress \"Keep these sounds for this song\" to give it one.";

    if (file != shownFile)
    {
        shownFile = file;
        fileView.setText (file, false);
    }

    juce::String notes;

    if (said.isNotEmpty())
        notes << said << "\n\n";

    notes << book.lastNote() << "\n";

    for (const auto& p : book.lastProblems())
        notes << "PROBLEM: " << p << "\n";

    if (rack.ampNote.isNotEmpty())
        notes << "\n" << rack.ampNote << "\n";

    if (const auto heard = book.programLines(); ! heard.isEmpty())
        notes << "\nProgram changes heard:\n" << heard.joinIntoString ("\n") << "\n";

    if (rack.tailsRinging() > 0)
        notes << "\nRinging out now: " << rack.tailsRinging() << " chain(s).\n";

    if (notes != shownNotes)
    {
        shownNotes = notes;
        notesView.setText (notes, false);
    }
}

void SongsPanel::timerCallback()
{
    if (copiedTicks > 0 && --copiedTicks == 0)
        copyButton.setButtonText ("Copy song results");

    // Once a second: a song file written by hand (or sent by Claude) is picked up by itself.
    // The words only: filling the boxes again would close one Tom has open.
    book.tickWaiting();     // a song picked while loops played loads once they have stopped

    if (++ticks % 4 == 0 && ! book.rescanIfChanged() && isShowing())
        refreshNotes();
}

void SongsPanel::setInOwnWindow (bool own)
{
    windowButton.setButtonText (own ? "Put back as a tab" : "Open in its own window");
}

void SongsPanel::visibilityChanged()
{
    if (isShowing())
        refresh();      // the effect lists in the switch boxes follow what the Effects tab did meanwhile
}

void SongsPanel::paint (juce::Graphics& g)
{
    g.fillAll (style::background);
}

void SongsPanel::resized()
{
    auto area = getLocalBounds().reduced (0, 10);

    auto top = area.removeFromTop (28);
    songLabel.setBounds (top.removeFromLeft (44));
    songBox.setBounds (top.removeFromLeft (330));
    copyButton.setBounds (top.removeFromRight (160));
    top.removeFromRight (8);
    programButton.setBounds (top.removeFromRight (150));
    top.removeFromRight (6);
    programEditor.setBounds (top.removeFromRight (64));
    programLabel.setBounds (top.removeFromRight (150));

    area.removeFromTop (6);
    auto statusRow = area.removeFromTop (24);
    windowButton.setBounds (statusRow.removeFromRight (190));
    statusRow.removeFromRight (8);
    statusLabel.setBounds (statusRow);
    area.removeFromTop (6);

    auto buttons = area.removeFromTop (30);
    keepButton.setBounds (buttons.removeFromLeft (250));
    buttons.removeFromLeft (6);
    defaultButton.setBounds (buttons.removeFromLeft (240));
    buttons.removeFromLeft (6);
    forgetButton.setBounds (buttons.removeFromLeft (220));
    buttons.removeFromLeft (6);
    againButton.setBounds (buttons.removeFromLeft (juce::jmin (220, buttons.getWidth())));

    area.removeFromTop (4);
    auto moving = area.removeFromTop (26);
    moveButton.setBounds (moving.removeFromLeft (290));
    moving.removeFromLeft (6);
    backButton.setBounds (moving.removeFromLeft (170));
    moving.removeFromLeft (18);
    tidyButton.setBounds (moving.removeFromLeft (170));
    moving.removeFromLeft (6);
    untidyButton.setBounds (moving.removeFromLeft (juce::jmin (170, moving.getWidth())));

    area.removeFromTop (4);
    // The help line went on 28 Nov 2026 (Tom: short labels, no tips); docs/songs.md says it all.

    auto fresh = area.removeFromTop (28);
    newLabel.setBounds (fresh.removeFromLeft (290));
    newName.setBounds (fresh.removeFromLeft (250));
    fresh.removeFromLeft (6);
    newProgram.setBounds (fresh.removeFromLeft (80));
    fresh.removeFromLeft (6);
    addButton.setBounds (fresh.removeFromLeft (150));
    folderButton.setBounds (fresh.removeFromRight (150));

    area.removeFromTop (12);
    switchHeading.setBounds (area.removeFromTop (20));
    area.removeFromTop (2);

    const int half = (area.getWidth() - 14) / 2;

    constexpr int rows = (shownRows + 1) / 2;

    for (int row = 0; row < rows; ++row)
    {
        auto line = area.removeFromTop (28);

        for (int column = 0; column < 2; ++column)
        {
            const int i = row + column * rows;

            if (i >= shownRows)
                continue;

            auto cell = column == 0 ? line.removeFromLeft (half) : line.removeFromRight (half);
            switchBoxes[(size_t) i].setBounds (cell.removeFromLeft (110).reduced (0, 2));
            actionBoxes[(size_t) i].setBounds (cell.reduced (4, 2));
        }
    }

    area.removeFromTop (6);
    {
        auto line = area.removeFromTop (24);
        tailsBox.setBounds (line.removeFromLeft (half));
        looperOffBox.setBounds (line.removeFromLeft (half));
    }
    area.removeFromTop (8);

    auto left = area.removeFromLeft (half);
    area.removeFromLeft (14);
    fileHeading.setBounds (left.removeFromTop (20));
    fileView.setBounds (left);
    notesHeading.setBounds (area.removeFromTop (20));
    notesView.setBounds (area);
}

} // namespace gigrig
