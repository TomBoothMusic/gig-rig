#include "KickPadPanel.h"
#include "ComboNames.h"
#include "InputPatch.h"
#include "Launch.h"

namespace gigrig
{

namespace
{
    constexpr int builtInId = 1, firstFileId = 1 + KickPad::numVoices;     // the built-in sounds, then the recordings
    constexpr int softStrength = 25, mediumStrength = 75, hardStrength = 127;

    void setUpSlider (juce::Slider& s, double low, double high, double value, const juce::String& tip)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 22);
        s.setRange (low, high, 0.01);
        s.setValue (value, juce::dontSendNotification);
        s.setTooltip (tip);
        s.setColour (juce::Slider::textBoxTextColourId, style::textMain);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }
}

//==============================================================================
void HitGraph::setHits (std::vector<KickPad::Hit> newHits)
{
    hits = std::move (newHits);
    repaint();
}

void HitGraph::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.setColour (style::panel);
    g.fillRoundedRectangle (area, 6.0f);
    area = area.reduced (10.0f, 8.0f);

    // The newest strength, large, on the right.
    auto numberArea = area.removeFromRight (150.0f);
    g.setColour (style::textDim);
    g.setFont (juce::Font (juce::FontOptions (13.0f)));
    g.drawText ("Last hit (1 to 127)", numberArea.removeFromTop (18.0f), juce::Justification::centred);
    g.setColour (style::textMain);
    g.setFont (juce::Font (juce::FontOptions (64.0f, juce::Font::bold)));
    g.drawText (hits.empty() ? juce::String ("-") : juce::String (hits.back().strength), numberArea, juce::Justification::centred);

    area.removeFromRight (10.0f);

    // Guide lines at a quarter, a half and three quarters of full strength.
    g.setColour (style::textDim.withAlpha (0.25f));

    for (int i = 1; i < 4; ++i)
        g.fillRect (area.getX(), area.getBottom() - area.getHeight() * (float) i / 4.0f, area.getWidth(), 1.0f);

    if (hits.empty())
    {
        g.setColour (style::textDim);
        g.setFont (juce::Font (juce::FontOptions (14.0f)));
        g.drawText ("Each hit shows here as a bar: the harder the hit, the taller the bar.", area, juce::Justification::centred);
        return;
    }

    const auto slot = area.getWidth() / (float) KickPad::maxRecent;

    for (size_t i = 0; i < hits.size(); ++i)
    {
        const auto& h = hits[i];
        const auto height = juce::jmax (2.0f, area.getHeight() * (float) h.strength / 127.0f);
        const juce::Rectangle<float> bar (area.getX() + slot * (float) i + 2.0f, area.getBottom() - height, slot - 4.0f, height);

        g.setColour (h.fromScreen ? style::textDim : i + 1 == hits.size() ? style::green : style::green.withAlpha (0.55f));
        g.fillRoundedRectangle (bar, 2.0f);

        if (slot >= 22.0f)
        {
            g.setColour (style::textMain);
            g.setFont (juce::Font (juce::FontOptions (11.0f)));
            g.drawText (juce::String (h.strength), bar.withY (bar.getY() - 14.0f).withHeight (13.0f).expanded (6.0f, 0.0f), juce::Justification::centred);
        }
    }
}

//==============================================================================
juce::File KickPadPanel::soundFolder()
{
    return StompSound::defaultRecordingsFolder();
}

KickPadPanel::KickPadPanel (AudioEngine& engineToUse, StompSound& stompToUse)
    : engine (engineToUse), stomp (stompToUse)
{
    style::body (help, "A test (26 Nov 2026): plug the SPD::ONE Kick into the computer with a micro-USB cable, with its own power adaptor or batteries in "
                       "and its power switch on, then press Scan again on the Device check tab. Stomp from very soft to very hard. Each hit shows below "
                       "with its strength, and the app plays its own kick to match. The three hit buttons try the sound with no pad.");
    help.setColour (juce::Label::textColourId, style::textDim);
    help.setJustificationType (juce::Justification::topLeft);
    help.setMinimumHorizontalScale (1.0f);

    auto& kick = engine.kick();

    onBox.setColour (juce::ToggleButton::textColourId, style::textMain);
    onBox.setTooltip ("Off: hits are still counted and shown, but no kick is played");
    onBox.onClick = [this] { engine.kick().setOn (onBox.getToggleState()); saveSettings(); };

    style::body (levelLabel, "Level");
    style::body (touchLabel, "Touch");
    style::body (clickLabel, "Click");
    setUpSlider (levelSlider, 0.0, 1.0, kick.getLevel(), "How loud the hardest hit is");
    setUpSlider (touchSlider, 0.5, 3.0, kick.getTouch(), "How much quieter a soft hit is than a hard one. 1 is even steps; higher makes soft hits softer still.");
    setUpSlider (clickSlider, 0.0, 2.0, kick.getClick(), "How much beater click the kick has. A soft hit always has less click than a hard one.");
    levelSlider.onValueChange = [this] { if (! loading) stomp.set ("level", (float) levelSlider.getValue()); };
    touchSlider.onValueChange = [this] { if (! loading) stomp.set ("touch", (float) touchSlider.getValue()); };
    clickSlider.onValueChange = [this] { if (! loading) stomp.set ("click", (float) clickSlider.getValue()); };

    style::body (pitchLabel, "Pitch");
    style::body (lengthLabel, "Length");
    setUpSlider (pitchSlider, 40.0, 90.0, kick.getPitch(), "The built-in kick only: the note the drum settles on, in Hz. 55 sits under the bass guitar.");
    setUpSlider (lengthSlider, 0.03, 0.2, kick.getLength(), "The built-in kick only: how long the drum rings, in seconds. Shorter is tighter.");
    pitchSlider.setRange (40.0, 90.0, 1.0);
    pitchSlider.onValueChange = [this] { if (! loading) stomp.set ("pitch", (float) pitchSlider.getValue()); };
    lengthSlider.setRange (0.03, 0.2, 0.005);
    lengthSlider.onValueChange = [this] { if (! loading) stomp.set ("length", (float) lengthSlider.getValue()); };
    style::body (widthLabel, "Width");
    setUpSlider (widthSlider, 0.0, 0.5, kick.getWidth(), {});
    widthSlider.setRange (0.0, 0.5, 0.01);      // the useful part: Tom's sound sits at 0.20, and 0.30 is already hollow
    widthSlider.onValueChange = [this] { if (! loading) stomp.set ("width", (float) widthSlider.getValue()); };

    style::body (soundLabel, "Sound");
    style::combo (soundBox);
    soundBox.setTooltip ("The built-in kick, or a WAV recording of your own from the kick sounds folder");
    soundBox.onChange = [this]
    {
        if (loading)
            return;

        const auto id = soundBox.getSelectedId();
        soundNote = id >= firstFileId ? stomp.chooseRecording (soundFiles[id - firstFileId]) : stomp.pickVoice (id - builtInId);
    };

    folderButton.setTooltip ("Put a WAV of one kick in this folder and it appears in the Sound box");
    folderButton.onClick = [] { soundFolder().createDirectory(); launch::open (soundFolder()); };

    style::body (returnLabel, "Plays on");
    style::combo (returnBox);

    for (int pair = 0; pair < 4; ++pair)
        returnBox.addItem (returnName (pair * 2) + " and " + returnName (pair * 2 + 1).fromFirstOccurrenceOf ("Return ", false, false), pair + 1);

    returnBox.setTooltip ("Where the kick goes. A socket: it joins that socket like a stomp box plugged in there, so the looper can record it and the mixer channel on that socket plays it (Stomp is on socket 10). A pair of returns: straight out, never looped.");
    for (int s = 0; s < 16; ++s)
        returnBox.addItem ("Socket " + juce::String (s + 1) + ": through its mixer channel, and into loops", 101 + s);

    returnBox.onChange = [this]
    {
        const int id = returnBox.getSelectedId();

        if (id > 100)
            engine.kick().setSocket (id - 101);
        else
        {
            engine.kick().setSocket (-1);
            engine.kick().setReturnPair (id - 1);
        }

        saveSettings();
    };

    softButton.onClick = [this] { engine.kick().screenHit (softStrength); };
    mediumButton.onClick = [this] { engine.kick().screenHit (mediumStrength); };
    hardButton.onClick = [this] { engine.kick().screenHit (hardStrength); };
    softButton.setTooltip ("Plays the kick as a soft hit (strength " + juce::String (softStrength) + ")");
    mediumButton.setTooltip ("Plays the kick as a medium hit (strength " + juce::String (mediumStrength) + ")");
    hardButton.setTooltip ("Plays the kick as the hardest hit (strength " + juce::String (hardStrength) + ")");

    // The piezo pad test: a bare piezo disc under a plate, plugged into a spare socket.
    style::body (piezoLabel, "Piezo pad");
    style::combo (piezoBox);
    piezoBox.addItem ("Off", 1);

    for (int s = 0; s < 16; ++s)
        piezoBox.addItem ("Socket " + juce::String (s + 1), 2 + s);

    piezoBox.setTooltip ("The piezo pad test: the socket a bare piezo disc is plugged into. Each knock on that socket plays the kick, by how hard it was. Pick a socket nothing else uses, with no mixer channel on it.");
    piezoBox.onChange = [this] { engine.kick().setPiezoSocket (piezoBox.getSelectedId() - 2); saveSettings(); };

    style::body (piezoFromLabel, "Counts from");
    setUpSlider (piezoFromSlider, -60.0, -10.0, kick.getPiezoThresholdDb(), "Piezo pad: how tall a spike must be to count as a hit, in dB. Raise it if a knock beside the pad plays the kick; lower it if soft taps are missed.");
    piezoFromSlider.setRange (-60.0, -10.0, 1.0);
    piezoFromSlider.onValueChange = [this] { engine.kick().setPiezoThresholdDb ((float) piezoFromSlider.getValue()); saveSettings(); };

    style::body (piezoFullLabel, "Hardest at");
    setUpSlider (piezoFullSlider, -30.0, 0.0, kick.getPiezoFullDb(), "Piezo pad: a spike this tall is the hardest hit, in dB. Set it near the tallest spike your hardest stomp makes (the results list it).");
    piezoFullSlider.setRange (-30.0, 0.0, 1.0);
    piezoFullSlider.onValueChange = [this] { engine.kick().setPiezoFullDb ((float) piezoFullSlider.getValue()); saveSettings(); };

    // The board's own pad: the piezo wired to the board's controller, which is how the finished board has it.
    boardBox.setColour (juce::ToggleButton::textColourId, style::textMain);
    boardBox.setTooltip ("The pad built into the board, read by the board's controller (the Teensy). Off: its hits are counted and shown, but no kick is played.");
    boardBox.onClick = [this] { engine.kick().setBoardPadOn (boardBox.getToggleState()); saveSettings(); };

    style::body (boardFromLabel, "Counts from");
    setUpSlider (boardFromSlider, 20.0, 2000.0, kick.getBoardThreshold(), "Board's pad: how tall a spike must be to count as a hit, of 4095. Raise it if a knock beside the pad or a footswitch plays the kick; lower it if soft taps are missed. The controller is told straight away and remembers it.");
    boardFromSlider.setRange (20.0, 2000.0, 1.0);
    boardFromSlider.setSkewFactorFromMidPoint (200.0);
    boardFromSlider.onValueChange = [this] { engine.kick().setBoardThreshold ((int) boardFromSlider.getValue()); saveSettings(); };

    style::body (boardFullLabel, "Hardest at");
    setUpSlider (boardFullSlider, 200.0, 4095.0, kick.getBoardFull(), "Board's pad: a spike this tall is the hardest hit, of 4095. Set it near the tallest spike your hardest stomp makes (the results list it). The controller is told straight away and remembers it.");
    boardFullSlider.setRange (200.0, 4095.0, 1.0);
    boardFullSlider.onValueChange = [this] { engine.kick().setBoardFull ((int) boardFullSlider.getValue()); saveSettings(); };

    style::body (boardNote, "");
    boardNote.setColour (juce::Label::textColourId, style::textDim);

    learnButton.setTooltip ("For a pad the app does not know by name: press this, then hit the pad once");
    learnButton.onClick = [this] { engine.kick().learnNextNote(); };
    forgetButton.setTooltip ("Forgets the pad, so the app looks for an SPD::ONE by name again");
    forgetButton.onClick = [this] { engine.kick().setPad ({}, -1); saveSettings(); };

    resetButton.setTooltip ("Clears the hits and the counts so the test can be done again");
    resetButton.onClick = [this] { engine.kick().resetCounts(); };

    copyButton.setTooltip ("Copies what the pad sent, ready to paste to Claude (Copy report at the top includes it too)");
    copyButton.onClick = [this]
    {
        engine.kick().collect();
        juce::SystemClipboard::copyTextToClipboard (engine.kick().reportText());
        copyButton.setButtonText ("Copied");
        copiedTicks = 20;
    };

    style::heading (graphHeading, "The last hits");
    style::heading (logHeading, "What the pad sent");
    style::readOnlyEditor (logView);

    for (auto* c : std::initializer_list<juce::Component*> { &status, &help, &onBox, &levelLabel, &levelSlider, &touchLabel, &touchSlider, &clickLabel, &clickSlider, &pitchLabel, &pitchSlider, &lengthLabel, &lengthSlider, &widthLabel, &widthSlider,
                                                             &soundLabel, &soundBox, &folderButton, &returnLabel, &returnBox, &piezoLabel, &piezoBox, &piezoFromLabel, &piezoFromSlider, &piezoFullLabel, &piezoFullSlider,
                                                             &boardBox, &boardFromLabel, &boardFromSlider, &boardFullLabel, &boardFullSlider, &boardNote, &softButton, &mediumButton, &hardButton,
                                                             &learnButton, &forgetButton, &resetButton, &copyButton, &graphHeading, &graph, &logHeading, &logView })
        addAndMakeVisible (c);

    loadSettings();
    startTimerHz (10);
}

KickPadPanel::~KickPadPanel()
{
    stopTimer();
}

void KickPadPanel::resized()
{
    auto area = getLocalBounds().reduced (0, 10);

    status.setBounds (area.removeFromTop (68));
    area.removeFromTop (6);
    help.setBounds (area.removeFromTop (58));
    area.removeFromTop (4);

    auto row = area.removeFromTop (28);
    onBox.setBounds (row.removeFromLeft (120));
    const auto third = (row.getWidth() - 16) / 3;

    using Pair = std::pair<juce::Label*, juce::Slider*>;

    for (auto pair : { Pair { &levelLabel, &levelSlider }, Pair { &touchLabel, &touchSlider }, Pair { &clickLabel, &clickSlider } })
    {
        auto cell = row.removeFromLeft (third);
        pair.first->setBounds (cell.removeFromLeft (46));
        pair.second->setBounds (cell);
        row.removeFromLeft (8);
    }

    area.removeFromTop (8);
    row = area.removeFromTop (28);
    row.removeFromLeft (120);

    for (auto pair : { Pair { &pitchLabel, &pitchSlider }, Pair { &lengthLabel, &lengthSlider }, Pair { &widthLabel, &widthSlider } })
    {
        auto cell = row.removeFromLeft (third);
        pair.first->setBounds (cell.removeFromLeft (46));
        pair.second->setBounds (cell);
        row.removeFromLeft (8);
    }

    area.removeFromTop (8);
    row = area.removeFromTop (28);
    soundLabel.setBounds (row.removeFromLeft (50));
    soundBox.setBounds (row.removeFromLeft (230));
    row.removeFromLeft (8);
    folderButton.setBounds (row.removeFromLeft (180));
    row.removeFromLeft (20);
    returnLabel.setBounds (row.removeFromLeft (62));
    returnBox.setBounds (row.removeFromLeft (juce::jmin (330, row.getWidth())));

    area.removeFromTop (8);
    row = area.removeFromTop (28);
    piezoLabel.setBounds (row.removeFromLeft (70));
    piezoBox.setBounds (row.removeFromLeft (110));
    row.removeFromLeft (16);
    piezoFromLabel.setBounds (row.removeFromLeft (84));
    piezoFromSlider.setBounds (row.removeFromLeft (juce::jmin (220, row.getWidth() / 2 - 90)));
    row.removeFromLeft (16);
    piezoFullLabel.setBounds (row.removeFromLeft (78));
    piezoFullSlider.setBounds (row.removeFromLeft (juce::jmin (220, row.getWidth())));

    // The board's own pad, laid out under the piezo row so the two "Counts from" and "Hardest at" line up.
    area.removeFromTop (8);
    row = area.removeFromTop (28);
    boardBox.setBounds (row.removeFromLeft (180));
    row.removeFromLeft (16);
    boardFromLabel.setBounds (row.removeFromLeft (84));
    boardFromSlider.setBounds (row.removeFromLeft (juce::jmin (220, row.getWidth() / 2 - 90)));
    row.removeFromLeft (16);
    boardFullLabel.setBounds (row.removeFromLeft (78));
    boardFullSlider.setBounds (row.removeFromLeft (juce::jmin (220, row.getWidth())));
    row.removeFromLeft (12);
    boardNote.setBounds (row);

    area.removeFromTop (8);
    row = area.removeFromTop (30);

    for (auto* b : { &softButton, &mediumButton, &hardButton })
    {
        b->setBounds (row.removeFromLeft (110));
        row.removeFromLeft (8);
    }

    copyButton.setBounds (row.removeFromRight (170));
    row.removeFromRight (8);
    resetButton.setBounds (row.removeFromRight (100));
    row.removeFromRight (8);
    forgetButton.setBounds (row.removeFromRight (100));
    row.removeFromRight (8);
    learnButton.setBounds (row.removeFromRight (100));

    area.removeFromTop (10);
    graphHeading.setBounds (area.removeFromTop (22));
    graph.setBounds (area.removeFromTop (140));
    area.removeFromTop (8);
    logHeading.setBounds (area.removeFromTop (22));
    logView.setBounds (area);
}

//==============================================================================
void KickPadPanel::refreshSounds()
{
    const auto found = stomp.recordings();
    const auto current = engine.kick().sampleName();
    const auto selected = current.isNotEmpty() ? firstFileId + found.indexOf (current) : builtInId + engine.kick().getVoice();

    if (found == soundFiles && soundBox.getNumItems() > 0)
    {
        if (soundBox.getSelectedId() != selected && selected >= builtInId)
            soundBox.setSelectedId (selected, juce::dontSendNotification);
        return;
    }

    soundFiles = found;

    loading = true;
    soundBox.clear (juce::dontSendNotification);

    for (int v = 0; v < KickPad::numVoices; ++v)
        soundBox.addItem ("Built-in: " + juce::String (KickPad::voiceName (v)), builtInId + v);

    for (int i = 0; i < soundFiles.size(); ++i)
        soundBox.addItem (soundFiles[i], firstFileId + i);

    soundBox.setSelectedId (selected >= builtInId ? selected : builtInId, juce::dontSendNotification);
    loading = false;
}

void KickPadPanel::loadSettings()
{
    stomp.loadSettings();
    showSettings();
}

/** Puts every control where the kick is now (after a load, or a change from the page's Stomp screen or a song). */
void KickPadPanel::showSettings()
{
    auto& kick = engine.kick();
    loading = true;
    onBox.setToggleState (kick.isOn(), juce::dontSendNotification);
    levelSlider.setValue (kick.getLevel(), juce::dontSendNotification);
    touchSlider.setValue (kick.getTouch(), juce::dontSendNotification);
    clickSlider.setValue (kick.getClick(), juce::dontSendNotification);
    pitchSlider.setValue (kick.getPitch(), juce::dontSendNotification);
    lengthSlider.setValue (kick.getLength(), juce::dontSendNotification);
    widthSlider.setValue (kick.getWidth(), juce::dontSendNotification);
    returnBox.setSelectedId (kick.getSocket() >= 0 ? 101 + kick.getSocket() : kick.getReturnPair() + 1, juce::dontSendNotification);
    piezoBox.setSelectedId (kick.getPiezoSocket() + 2, juce::dontSendNotification);
    piezoFromSlider.setValue (kick.getPiezoThresholdDb(), juce::dontSendNotification);
    piezoFullSlider.setValue (kick.getPiezoFullDb(), juce::dontSendNotification);
    boardBox.setToggleState (kick.isBoardPadOn(), juce::dontSendNotification);
    boardFromSlider.setValue (kick.getBoardThreshold(), juce::dontSendNotification);
    boardFullSlider.setValue (kick.getBoardFull(), juce::dontSendNotification);
    loading = false;
    refreshSounds();
}

void KickPadPanel::saveSettings()
{
    if (! loading)
        stomp.saveSettings();
}

void KickPadPanel::midiOpened()
{
    controllerOutput.reset();

    for (const auto& info : juce::MidiOutput::getAvailableDevices())
        if (looksLikeController (info.name))
        {
            controllerOutput = juce::MidiOutput::openDevice (info.identifier);

            if (controllerOutput != nullptr)
            {
                engine.kick().controllerOutputOpened (info.name);
                return;
            }
        }

    engine.kick().controllerOutputOpened ({});
}

void KickPadPanel::timerCallback()
{
    auto& kick = engine.kick();
    kick.collect();

    if (stompMoved && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        stompMoved = false;
        showSettings();
    }

    // The sockets are named by the interface's own (src/InputPatch.h), which can change once a Scarlett opens.
    if (const int l = (int) inputs::live(); l != shownLayout)
    {
        shownLayout = l;
        for (int s = 0; s < 16; ++s)
        {
            renameItemKeepingChoice (returnBox, 101 + s, inputs::label (s, "Socket") + ": through its mixer channel, and into loops");
            renameItemKeepingChoice (piezoBox, 2 + s, inputs::label (s, "Socket"));
        }
    }

    // The board's pad: a level that changed goes to the controller now (nearly always there is nothing to send).
    if (controllerOutput != nullptr)
        for (const auto& message : kick.takeControllerMessages())
            controllerOutput->sendMessageNow (message);

    // "Hardest at" can never sit under one and a half times "Counts from": the slider follows what is used.
    if (! boardFullSlider.isMouseButtonDown() && (int) boardFullSlider.getValue() != kick.getBoardFull())
        boardFullSlider.setValue (kick.getBoardFull(), juce::dontSendNotification);

    if (engine.isOpen() && engine.sampleRate() > 0.0)
        kick.setBlockInfo (engine.bufferSize() * 1000.0 / engine.sampleRate(), engine.driverLatencySamples() * 1000.0 / engine.sampleRate());

    const auto controller = kick.controllerHeard();
    const auto boardHits = kick.boardHitCount();
    const auto pad = kick.padDevice().isNotEmpty() || controller.isEmpty() ? kick.padDevice() : controller;     // with no SPD::ONE, the board's pad is "the pad"
    const auto hits = kick.hitCount();

    if (const auto note = controllerOutput != nullptr ? juce::String (controller.isNotEmpty() ? "Controller connected" : "Controller found")
                                                      : controller.isNotEmpty() ? juce::String ("Controller heard: press Scan again") : juce::String ("No controller seen");
        note != boardNote.getText())
        boardNote.setText (note, juce::dontSendNotification);

    const bool learning = kick.isLearning();
    const auto key = pad + "/" + juce::String (hits) + "/" + juce::String ((int) learning) + "/" + juce::String ((int) engine.isOpen()) + "/" + juce::String ((int) kick.isOn()) + soundNote
                       + "/" + controller + "/" + juce::String (boardHits) + "/" + juce::String ((int) (controllerOutput != nullptr));

    if (key != shownStatus)
    {
        // A pad learned a moment ago is written down straight away.
        if (shownStatus.isNotEmpty() && ! shownStatus.startsWith (pad + "/"))
            saveSettings();

        shownStatus = key;
        const auto audioNote = ! engine.isOpen() ? juce::String (" No sound yet: start the audio on the first tab.")
                                                 : ! kick.isOn() ? juce::String (" The kick pad is switched off, so hits are counted but not played.") : juce::String();

        if (learning)
            status.set (StatusRow::Tone::caution, "LEARNING", "Hit the pad once", "The next note from any MIDI device becomes the pad.");
        else if (pad.isEmpty())
            status.set (StatusRow::Tone::caution, "NO PAD", controllerOutput != nullptr ? "The board's controller is connected. Now stomp on its pad." : "No SPD::ONE or board controller is showing as a MIDI device",
                        "Plug in its USB cable (one that carries data, not a charge-only cable), switch it on, then press Scan again on the Device check tab. "
                        "The hit buttons still play the kick." + audioNote);
        else if (hits == 0)
            status.set (StatusRow::Tone::good, "PAD FOUND", "\"" + pad + "\" is connected. Now stomp on it.",
                        "Try twenty or so hits from the lightest touch to a full stomp." + audioNote);
        else
            status.set (StatusRow::Tone::good, "HITS SEEN", juce::String (hits) + (hits == 1 ? " hit" : " hits") + " from \"" + pad + "\"",
                        "When you have tried soft, medium and hard, press Copy kick pad results and paste them to Claude." + audioNote
                          + (soundNote.isEmpty() ? juce::String() : " " + soundNote));
    }

    graph.setHits (kick.recentHits());

    if (const auto text = kick.reportText(); text != shownReport)
    {
        shownReport = text;
        logView.setText (text, false);
    }

    if (++soundScanTicks >= 20)     // a file dropped into the folder shows up within two seconds
    {
        soundScanTicks = 0;
        refreshSounds();
    }

    if (copiedTicks > 0 && --copiedTicks == 0)
        copyButton.setButtonText ("Copy kick pad results");
}

} // namespace gigrig
