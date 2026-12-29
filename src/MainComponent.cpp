#include "MainComponent.h"
#include "RigWifi.h"
#include "Health.h"

namespace gigrig
{

MainComponent::MainComponent()
{
    // The carry lock (docs/carry-lock.md): a rig that was locked when the app closed or crashed wakes up locked.
    engine.rigLock().loadFrom (RigLock::stateFile());
    engine.gigMode().loadFrom (GigMode::stateFile());
    engine.driveBusyFile().file = drive::BusyFile::defaultFile();    // the Drive upload's "not now" word (docs/drive-upload.md)

    title.setText ("Gig Rig", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (24.0f, juce::Font::bold)));
    title.setColour (juce::Label::textColourId, style::textMain);

    subtitle.setText ("The looper, effects and mixer.   Build " + juce::String (GIGRIG_BUILD_LABEL),
                      juce::dontSendNotification);
    subtitle.setFont (juce::Font (juce::FontOptions (14.0f)));
    subtitle.setColour (juce::Label::textColourId, style::textDim);

    copyButton.setTooltip ("Copies the whole report (every tab's part: devices, audio, pedal, looper, songs, effects, mixer and kick pad), ready to paste to Claude");
    copyButton.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (devicePanel.reportText() + "\n" + engine.reportText());
        copyButton.setButtonText ("Copied");
        startTimer (2000);
    };

    tabs.setColour (juce::TabbedComponent::backgroundColourId, style::background);
    tabs.setColour (juce::TabbedComponent::outlineColourId, juce::Colours::transparentBlack);
    tabs.setOutline (0);
    tabs.addTab ("Latency and audio test", style::background, &audioPanel, false);
    tabs.addTab ("Pedal", style::background, &pedalPanel, false);    // was "Pedal (RC-600)": the RC-600 is hidden unless plugged in (14 Dec 2026)
    tabs.addTab ("Looper", style::background, &looperPanel, false);
    tabs.addTab ("Songs", style::background, &songsPanel, false);
    tabs.addTab ("Effects", style::background, &effectsPanel, false);
    tabs.addTab ("Amp capture", style::background, &ampPanel, false);
    tabs.addTab ("Device check", style::background, &devicePanel, false);
    tabs.addTab ("Mixer", style::background, &mixerPanel, false);       // added last, so the tab numbers before it stay as they were

    // The pedal: MIDI from the RC-600 (and clicks on the on-screen switches) become
    // presses, holds and double-presses, and those go straight to the looper.
    // A switch the Effects tab has taken goes to the effects instead.
    pedal.onEvent = [this] (const PedalEvent& event)
    {
        // The carry lock: a foot on a switch while the two encoders are held spoils that count, and a locked rig turns the press away.
        if (event.kind == PedalEvent::Kind::down)
            engine.rigLock().otherControl (juce::Time::getMillisecondCounterHiRes());

        if (! engine.rigLock().admitSwitch (event.sw, event.kind == PedalEvent::Kind::down, event.kind == PedalEvent::Kind::hold))
            return;

        // The board's PAGE switch (SW 18): a page turner, and held, FX D and FX E change song (Pedal.h, PageModifier).
        // Turning a page or picking the next song is not playing, so these never fade the break music.
        const auto paged = pedal.page().event (event);

        // A foot on any other switch is Tom starting to play: the break music fades down (if that is ticked on its tab).
        if (event.kind == PedalEvent::Kind::down && paged == PageModifier::Does::pass)
            engine.breakMusic().startedPlaying (BreakMusic::Started::footswitch);

        switch (paged)
        {
            case PageModifier::Does::pass:      break;
            case PageModifier::Does::swallow:   return;
            case PageModifier::Does::pageDown:
            case PageModifier::Does::pageUp:
            case PageModifier::Does::previousSong:
            case PageModifier::Does::nextSong:
            {
                // The page turner (PageTurner.h) sends it to the tablet, or steps the rig's own song list when
                // no tablet is there to change the song. On the window's thread: a page can wait a moment.
                const int action = paged == PageModifier::Does::pageDown ? pagemsg::pageDown
                                 : paged == PageModifier::Does::pageUp ? pagemsg::pageUp
                                 : paged == PageModifier::Does::nextSong ? pagemsg::nextSong : pagemsg::previousSong;

                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), action]
                {
                    if (safe == nullptr)
                        return;

                    // The songbook inside the rig takes the PAGE switch once it holds songs, unless the page turner for
                    // Songbook Pro on a tablet is switched on (docs/songbook.md, "The PAGE switch").
                    if (safe->bookInCharge())
                        safe->remoteApi.boardKnob (safe->chordBook.foot (action));
                    else
                        safe->pageTurner.turn (action);
                });
                return;
            }
        }

        if (engine.effects().takePedal (event.sw, event.kind == PedalEvent::Kind::down, event.kind == PedalEvent::Kind::hold))
        {
            engine.loopReplay().noteSwitch (event);     // while recording, so a soundcheck can press it again

            // A combo (linked looper actions) on this switch still fires: Tom put one on CTL3, which also
            // switched an effect, and nothing happened (1 Dec 2026). The switch's own looper action stays away.
            if (event.kind == PedalEvent::Kind::down)
            {
                auto links = event;
                links.linksOnly = true;
                engine.looper().pedal (links);
            }
            return;
        }

        // The board's SW 8 and SW 9 (Pedal.h) have a job of their own when the song's effects have not
        // taken them: the tuner on and off, and tap tempo. A combo the builder put on them still fires.
        if (event.kind == PedalEvent::Kind::down && event.sw == tapSwitch)
            engine.effects().tap (juce::Time::getMillisecondCounterHiRes());

        if (event.kind == PedalEvent::Kind::down && event.sw == tunerSwitch)
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (safe != nullptr)
                    safe->engine.tuner().setOn (! safe->engine.tuner().isOn());
            });

        engine.looper().pedal (event);
    };
    // A program change from any MIDI device (Songbook Pro through its Bluetooth receiver)
    // loads the song with that number. MIDI arrives on the driver's thread; songs load on this one.
    devicePanel.midi().onMessage = [this] (const juce::String& deviceName, const juce::MidiMessage& message)
    {
        pedal.handleMidi (deviceName, message);
        board.handleMidi (deviceName, message);     // the board's own switches and knobs (the test board's controller)
        boardCheck.handleMidi (deviceName, message);    // the board check: counts only while its page is open

        // The controller saying what the rig runs from (PowerSense.h): for Saver by itself. Every two seconds at most.
        if (message.isController() && power::isSourceMessage (message.getChannel(), message.getControllerNumber()) && looksLikeController (deviceName))
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), value = message.getControllerValue()]
            {
                if (safe != nullptr)
                    safe->brightness.powerHeard (value);
            });
        // The battery's voltage from the same controller (PowerSense.h, CC 104): every five seconds at most.
        if (message.isController() && power::isBatteryMessage (message.getChannel(), message.getControllerNumber()) && looksLikeController (deviceName))
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), value = message.getControllerValue()]
            {
                if (safe != nullptr)
                    safe->brightness.batteryHeard (value);
            });
        // A real expression pedal, once one has been learned on the Pedal tab. What the board's
        // controller says about its kick pad, switches and knobs is never a pedal, so a Learn cannot pick it up.
        if (! isBoardPadMessage (deviceName, message) && ! isBoardControlMessage (deviceName, message)
              && ! PageTurner::isBoardMessage (deviceName, message)
              && ! engine.rigLock().isLocked())     // locked: a pedal being knocked changes nothing
            expression.handleMidi (deviceName, message);

        engine.kick().handleMidi (deviceName, message);     // the kick pad test: a note from the SPD::ONE plays the kick
        switchScreens.handleMidi (deviceName, message);     // the footswitch screens: the board's controller answering
        pageTurner.handleMidi (deviceName, message);        // the page turner saying how it stands

        if (message.isProgramChange() && engine.rigLock().admit())
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), deviceName, program = message.getProgramChangeNumber() + 1]
            {
                if (safe != nullptr)
                    safe->songBook.programChange (program, deviceName);
            });
    };

    // The board's own footswitches and knobs (the plywood test board first, then the enclosure). Each switch is a
    // pedal switch (Pedal.h: the RC-600's numbers, plus the board's own six); its knobs do what BoardKnobs says.
    board.heldForCheck = [this] { return boardCheck.isOn(); };     // the board check's page is open: nothing below gets a press or a turn
    board.onPedalSwitch = [this] (int sw, bool isDown) { pedal.screenSwitch (sw, isDown); };
    board.onOtherSwitch = [this] (int) { boardKnobs.otherSwitch (juce::Time::getMillisecondCounterHiRes()); };
    board.onKnob = [this] (const KnobEvent& event)
    {
        const auto line = boardKnobs.knob (event, juce::Time::getMillisecondCounterHiRes());

        if (line.isNotEmpty())
        {
            if (! engine.rigLock().isLocked())
                brightness.wake (juce::Time::currentTimeMillis());     // a knob that did something lights a dimmed main screen up for a while

            board.noteKnobLine (event.enc, line);

            // The board's screen shows what the knob did. Not the Adjust knob's: the control it moves shows that itself.
            if (event.enc != RigLock::comboSecond)
                remoteApi.boardKnob (boardEncoderName (event.enc) + ": " + line);
        }
    };
    boardKnobs.setSongs (&songBook);
    boardKnobs.setBook (&chordBook, [this] { return bookInCharge(); });
    boardKnobs.onAdjust = [this] (int clicks, bool push) { remoteApi.boardAdjust (clicks, push); };

    // The drive-stepping switches (3 Dec 2026): the rack does not know the presets, so the song book swaps the drive preset.
    engine.effects().onStepDrive = [this] (int c, int step) { songBook.stepDrive (c, step); };

    mixerPanel.onKeepEffect = [this] (int fx, bool asDefault) { return songBook.keepMixerEffect (fx, asDefault); };
    mixerPanel.onDropEffect = [this] (int fx) { return songBook.dropMixerEffect (fx); };
    songBook.onChanged = [this]
    {
        looperPanel.songChanged();
        effectsPanel.refresh();
        songsPanel.refresh();
        // A song (or the move to the mixer) may have changed sends and effects: the Mixer tab must show
        // it, or a button that still reads "Off" gets pressed and switches the effect off (Tom, 27 Nov 2026).
        // A moment later, because this can be called from one of that tab's own buttons.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->mixerPanel.refresh(); });
    };
    // The stomp's sound (docs/kick-pad.md, "The Stomp page"): a song's "stomp =" line loads its preset; the Kick pad tab follows any change.
    songBook.onStomp = [this] (const juce::String& name) { return stompSound.forSong (name); };
    stompSound.onChange = [this] { kickPanel.stompChanged(); };
    // Crash recovery (docs/crash-recovery.md): the song that was loaded last comes back at every start, and after
    // a start that follows a crash the finished loops are put back, stopped, once the audio device is open.
    recovery.begin();
    remoteApi.setRecovery (&recovery);
    healthWatch.begin (recovery.cameBack());
    remoteApi.setHealthLog (&healthWatch.log);
    remoteApi.screensSend = [this] (bool on)
    {
        auto st = switchScreens.settings();
        st.send = on;
        switchScreens.setSettings (st);
        switchScreens.saveState();      // the tab's tick follows by itself (SwitchScreensPanel::timerCallback)
        return juce::String (on ? "Sending to the board's screens is on" : "Sending to the board's screens is off")
             + (on ? (switchScreens.controllerAnswering() ? ", and the controller is answering." : "; the controller has not answered yet.") : ": nothing is open, nothing is sent.");
    };

    devicePanel.onMidiOpened = [this] (const juce::StringArray& names)
    {
        pedal.setOpenDevices (names);
        kickPanel.midiOpened();     // the board's controller, if one is plugged in, can now be sent its pad levels
    };

    // The kick pad test gets its own tab and its own part of the report.
    tabs.addTab ("Kick pad", style::background, &kickPanel, false);

    // The pedal and the looper add their parts to the report, and a glitch check
    // starts a fresh count of what the RC-600 sent while it ran.
    engine.extraReport = [this] { return pedal.reportText() + "\n" + looperPanel.reportText() + "\n" + songBook.reportText() + "\n" + engine.effects().reportText() + "\n" + ampPanel.reportText() + "\n" + mixerPanel.reportText(); };
    engine.onGlitchCheckStarted = [this] { pedal.resetCounts(); };

    // ASIO drivers allow one user at a time, so the engine lets go of its
    // device while the device check looks at every driver, then picks it up again.
    devicePanel.onBeforeScan = [this]
    {
        reopenChoice = engine.isOpen() ? engine.currentChoice() : audioPanel.lostDevice();
        reopenBufferSize = engine.isOpen() ? engine.bufferSize() : 0;
        audioPanel.pauseReconnect();
        engine.close();
    };

    devicePanel.onScanned = [this] (const DeviceReport&)
    {
        audioPanel.refreshDevices (firstScan);

        if (reopenChoice.deviceName.isNotEmpty())
            audioPanel.openDevice (reopenChoice, reopenBufferSize);

        firstScan = false;
    };

    for (auto* c : std::initializer_list<juce::Component*> { &title, &subtitle, &copyButton, &tabs })
        addAndMakeVisible (c);

    // The same for a program change: GIGRIG_PROGRAM=11 does what Songbook Pro's program 11 does, a moment after the start.
    if (const auto program = juce::SystemStats::getEnvironmentVariable ("GIGRIG_PROGRAM", {}).getIntValue(); program > 0)
        juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<MainComponent> (this), program]
        {
            if (safe != nullptr)
                safe->songBook.programChange (program, "GIGRIG_PROGRAM");
        });

    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + kickPanel.reportText() + "\n" + board.reportText(); };

    // The remote screen: a phone or tablet on the same network. Its tab goes last so the tab numbers before it stay as they were.
    tabs.addTab ("Remote screen", style::background, &remotePanel, false);
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + remoteServer.reportText(); };
    remoteApi.switchTile = [this] (int sw) { return &switchScreens.face (sw).tile; };
    remoteApi.wholeReport = [this] { return devicePanel.reportText() + "\n" + engine.reportText(); };
    remoteServer.onRigChanged = [this]
    {
        effectsPanel.refresh();
        songsPanel.refresh();
        mixerPanel.refresh();
        recordingPanel.refresh();
        recordingsPanel.refresh();
    };

    // The expression pedal: each move goes where the on-screen Pedal sliders already go (the blend, or the wah or whammy under the toe switch).
    if (ExpressionInput::memoryOnDisk.load() && ExpressionInput::stateFile().existsAsFile())
        expression.loadStateText (ExpressionInput::stateFile().loadFileAsString());

    expression.onMove = [this] (float position)
    {
        engine.effects().moveExpressionPedal (position);
    };
    // The pedal's own toe switch (18 Dec 2026): a press of the switch the song gives the toe switch job (CTL4), through
    // the same door as a foot on it, so the carry lock, the soundcheck's notes and the screens all see it.
    expression.onToe = [this] (bool down)
    {
        const int sw = engine.effects().toeSwitchSwitch();

        if (sw < 0)
        {
            if (down)
                expression.setToeNote ("nothing: no switch in this song has the toe switch job");
            return;
        }

        PedalEvent event;
        event.kind = down ? PedalEvent::Kind::down : PedalEvent::Kind::up;
        event.sw = sw;
        event.seconds = juce::Time::getMillisecondCounterHiRes() / 1000.0;

        if (pedal.onEvent != nullptr)
            pedal.onEvent (event);

        if (down)
            expression.setToeNote ("pressed " + pedalSwitchName (sw) + ", the switch with the toe switch job");
    };
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + expression.reportText(); };

    // Break music: its tab goes after the remote screen's, so the tab numbers before it stay as they were.
    tabs.addTab ("Break music", style::background, &breakPanel, false);
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + breakPanel.reportText() + "\n" + engine.bluetooth().reportText()
                                                                           + "\n" + engine.preamps().reportText (engine.mixer().setup()); };
    // A soundcheck that reaches a song change loads the song as a program change would.
    engine.loopReplay().loadSong = [this] (const juce::String& name)
    {
        // The recording keeps the looper's name for the song (cut to 23 letters, 22 before 18 Dec 2026).
        const int i = songBook.entryForLooperName (name);

        if (i < 0)
            return false;

        songBook.load (i, "the soundcheck");
        return true;
    };
    // The soundcheck panel shows a song as the Songs list does ("General set-up", not its layout's name "Dirty Slap").
    engine.soundcheckDeck().shownName = [this] (const juce::String& name)
    {
        const int i = songBook.entryForLooperName (name);
        return i >= 0 ? songBook.entry (i).shown() : juce::String();
    };

    songBook.onLoaded = [this] { engine.breakMusic().startedPlaying (BreakMusic::Started::song); };

    // Recording: its tab goes last, so the tab numbers before it stay as they were. Its part of the report is inside the mixer's.
    tabs.addTab ("Recording", style::background, &recordingPanel, false);
    tabs.addTab ("Recordings", style::background, &recordingsPanel, false);
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + recordingsPanel.reportText() + "\n" + engine.loopBlocks().reportText(); };

    // The tuner: in the header, so it is there whichever tab is showing.
    if (Tuner::memoryOnDisk.load() && Tuner::stateFile().existsAsFile())
        engine.tuner().loadStateText (Tuner::stateFile().loadFileAsString());

    addAndMakeVisible (tunerStrip);
    addChildComponent (strobeTuner);        // shows itself while the tuner is on
    strobeTuner.onOptions = [this] (juce::Component& beside) { TunerStrip::showOptions (engine, beside); };

    // For pictures in the cloud (no guitar there): GIGRIG_TUNER=demo shows the full-screen tuner on a pretend A string.
    if (juce::SystemStats::getEnvironmentVariable ("GIGRIG_TUNER", {}) == "demo")
        strobeTuner.pretend (true);
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + engine.tuner().reportText()
                                                                      + "  Mixer channels that go silent: " + (engine.tunerChannels (true).isEmpty() ? juce::String ("none") : engine.tunerChannels (true).joinIntoString (", "))
                                                                      + ". Stay live: " + (engine.tunerChannels (false).isEmpty() ? juce::String ("none") : engine.tunerChannels (false).joinIntoString (", ")) + ".\n"; };

    // The footswitch screens: their tab goes last, so the tab numbers before it stay as they were. Sending is off until its box is ticked.
    if (SwitchScreens::memoryOnDisk.load() && SwitchScreens::stateFile().existsAsFile())
        switchScreens.loadStateText (SwitchScreens::stateFile().loadFileAsString());

    switchScreens.songsAround = [this]
    {
        // the songbook in charge: PAGE with FX D and FX E steps its open list, so their screens name its songs
        if (bookInCharge())
            return std::pair<juce::String, juce::String> { chordBook.titleOf (chordBook.neighbour (-1)), chordBook.titleOf (chordBook.neighbour (1)) };

        const int at = songBook.currentIndex(), n = songBook.numEntries();
        return std::pair<juce::String, juce::String> { at > 0 && at - 1 < n ? songBook.entry (at - 1).shown() : juce::String(),
                                                       at + 1 < n ? songBook.entry (at + 1).shown() : juce::String() };
    };
    switchScreens.setGearNamesFolder (songBook.presetsFolder().getParentDirectory());      // Documents/GigRig: Tom's "Gear names.txt"
    switchScreens.follow (engine, pedal);

    // The page turner: Songbook Pro's pages and songs from the PAGE switch. Off until switched on (the remote page's Tools screen).
    pageTurner.onStepSong = [this] (int step, const juce::String& from)
    {
        if (songBook.numEntries() == 0)
            return;

        // A second press while a song waits for the loops to end steps on from that one.
        const int at = songBook.waitingIndex() >= 0 ? songBook.waitingIndex() : songBook.currentIndex();
        const int to = juce::jlimit (0, songBook.numEntries() - 1, at + step);

        if (to != at)
            songBook.choose (to, from);
    };
    pageTurner.onBoardNotHeard = [this] { devicePanel.listenAgain(); };

    // The songbook inside the rig (docs/songbook.md): a song picked there loads its sounds and looper layout, as a program
    // change from Songbook Pro did; a song with neither a rig song nor a program number uses the general set-up.
    chordBook.onPick = [this] (const Chart& c, const juce::String& why) { engine.loopReplay().noteBook (c.title); songBook.chooseFromBook (c.song, c.program, "the songbook: " + c.title + " (" + why + ")"); };
    remoteApi.setChordBook (&chordBook);
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + chordBook.reportText(); };
    remoteApi.setPageTurner (&pageTurner);
    remoteApi.setExpression (&expression);

    if (PageTurner::memoryOnDisk.load() && PageTurner::stateFile().existsAsFile())
        pageTurner.loadStateText (PageTurner::stateFile().loadFileAsString());

    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + pageTurner.reportText(); };
    tabs.addTab ("Switch screens", style::background, &switchScreensPanel, false);
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + switchScreens.reportText(); };

    // How bright the board's screens are (docs/brightness.md). The levels for the controller ride on the lead the
    // switch screens use, so with their sending off nothing more is opened or sent.
    brightness.onOutput = [this] (const Brightness::Output& o) { switchScreens.setDimLevels ({ o.backlightLevel, o.mainWireLevel, o.pictureLevel }); };
    brightness.controllerOpen = [this] { return switchScreens.outputIsOpen(); };

    if (Brightness::memoryOnDisk.load() && Brightness::stateFile().existsAsFile())
        brightness.loadStateText (Brightness::stateFile().loadFileAsString());
    else
        brightness.setSettings (brightness.settings());

    remoteApi.setBrightness (&brightness);
    remoteApi.setStomp (&stompSound);

    // The spare drive (docs/spare-drive.md): nothing until linux/spare-drive.sh has set one up on this computer.
    remoteApi.setSpareDrive (&spareDrive);
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + spareDrive.reportText (juce::Time::currentTimeMillis()); };
    // The rig's own Wi-Fi (docs/rig-wifi.md): one line, read from linux/rig-wifi.sh's two small files.
    engine.extraReport = [this, rest = engine.extraReport]
        { return rest() + "\n" + rigwifi::reportText (rigwifi::readHere (remoteServer.isRunning() ? remoteServer.port() : 0, juce::Time::currentTimeMillis())); };
    // Internet from the phone over USB (docs/rig-wifi.md, "Internet from the phone"): one line, read from /sys and /proc.
    engine.extraReport = [rest = engine.extraReport] { return rest() + "\n" + rigwifi::phoneReportText (rigwifi::readPhoneHere()); };
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + brightness.reportText(); };

    // The board check (the Rig screen's Board check): borrows the small screens and the lead to the controller while
    // its page is open, and hands them back when the page stops asking. Off, it opens and sends nothing.
    if (BoardCheck::memoryOnDisk.load() && BoardCheck::stateFile().existsAsFile())
        boardCheck.loadStateText (BoardCheck::stateFile().loadFileAsString());

    boardCheck.showTiles = [this] (const std::array<tile::Tile, tile::maxScreens>& tiles) { switchScreens.takeOver (tiles); };
    boardCheck.giveScreensBack = [this] { switchScreens.giveBack(); };
    boardCheck.sendToController = [this] (const juce::MidiMessage& m) { switchScreens.sendToController (m); };
    boardCheck.controllerFound = [this] { return switchScreens.outputIsOpen(); };
    boardCheck.onNotHeard = [this] { devicePanel.listenAgain(); };
    boardCheck.follow();
    remoteApi.setBoardCheck (&boardCheck);
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + boardCheck.reportText(); };

    // The carry lock's screen, over everything (so it is added after the strobe tuner and every tab). The Songs window, if lifted out, is switched off while it shows.
    addChildComponent (lockOverlay);
    lockOverlay.onChanged = [this] (bool locked)
    {
        if (songsWindow != nullptr)
            songsWindow->setEnabled (! locked);

        if (locked)
            lockOverlay.setBounds (getLocalBounds());
    };
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + engine.rigLock().reportText() + engine.gigMode().reportText(); };
    engine.extraReport = [this, rest = engine.extraReport] { return rest() + "\n" + recovery.reportText(); };
    engine.extraReport = [this, rest = engine.extraReport]
    {
        const auto notes = rignotes::load().trim();
        return rest() + "\n" + health::reportText (health::lines (remoteApi.healthInputs())) + "\n" + healthWatch.log.reportText (juce::Time::currentTimeMillis())
             + "  The clock on the screens: " + rigclock::text (rigclock::minutesNow (juce::Time::currentTimeMillis()))
             + (rigclock::shiftMinutes() != 0 ? " (shifted " + juce::String (rigclock::shiftMinutes()) + " minutes from the computer's own time)" : juce::String (" (the computer's own time)")) + "\n"
             + "\n" + engine.backup().reportText()
             + "\nNOTES FOR CLAUDE (the Rig screen's Notes box)\n" + (notes.isNotEmpty() ? notes : juce::String ("  (none)")) + "\n";
    };

    songsPanel.onWindowButton = [this] { moveSongsPanel (songsWindow == nullptr); };
    songsPanel.refresh();       // the effects panel has read the rack's memory by now
    if (juce::SystemStats::getEnvironmentVariable ("GIGRIG_SONGS_WINDOW", {}).isNotEmpty())
        juce::Timer::callAfterDelay (800, [safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->moveSongsPanel (true); });

    // For screenshots in the cloud (no mouse there): GIGRIG_TAB=4 opens on the fifth tab (0 audio, 1 pedal, 2 looper, 3 songs, 4 effects, 5 amp capture, 6 device check, 7 mixer, 8 kick pad, 9 remote screen, 10 break music, 11 recording, 12 recordings, 13 switch screens).
    if (const auto tab = juce::SystemStats::getEnvironmentVariable ("GIGRIG_TAB", {}); tab.isNotEmpty())
        tabs.setCurrentTabIndex (tab.getIntValue());

    setSize (980, 790);
    devicePanel.requestScan();
}

MainComponent::~MainComponent()
{
    spareDrive.saveMemory();
    recovery.endCleanly();      // closed the ordinary way: the next start is a fresh one, with no loops put back
    stopTimer();
    remoteServer.stop();
    engine.effects().onStepDrive = nullptr;
    engine.close();
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (style::background);
}

namespace
{
    constexpr int songsTabIndex = 3;

    /** Gives the Songs panel the same margin in its own window as it has under the tabs. */
    struct Padded final : juce::Component
    {
        explicit Padded (juce::Component& c) : inner (c)   { addAndMakeVisible (inner); setSize (980, 720); }
        void paint (juce::Graphics& g) override            { g.fillAll (style::background); }
        void resized() override                            { inner.setBounds (getLocalBounds().reduced (16, 6)); }
        juce::Component& inner;
    };

    struct SongsWindow final : juce::DocumentWindow
    {
        SongsWindow (juce::Component& panel, std::function<void()> whenClosed)
            : juce::DocumentWindow ("Gig Rig: Songs", style::background, juce::DocumentWindow::allButtons), onClose (std::move (whenClosed))
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new Padded (panel), true);
            setResizable (true, false);
            setResizeLimits (860, 560, 4000, 3000);
        }

        void closeButtonPressed() override      { juce::MessageManager::callAsync (onClose); }
        std::function<void()> onClose;
    };
}

void MainComponent::moveSongsPanel (bool toOwnWindow)
{
    if (toOwnWindow == (songsWindow != nullptr))
        return;

    if (toOwnWindow)
    {
        tabs.removeTab (songsTabIndex);
        songsWindow = std::make_unique<SongsWindow> (songsPanel, [safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            if (safe != nullptr)
                safe->moveSongsPanel (false);
        });

        if (auto* top = getTopLevelComponent())
            songsWindow->setTopLeftPosition (top->getX() + 60, top->getY() + 60);

        songsWindow->setVisible (true);
        tabs.setCurrentTabIndex (songsTabIndex);        // the Effects tab has moved up into this place: the two are used together
    }
    else
    {
        songsWindow.reset();
        tabs.addTab ("Songs", style::background, &songsPanel, false, songsTabIndex);
        tabs.setCurrentTabIndex (songsTabIndex);
    }

    songsPanel.setInOwnWindow (songsWindow != nullptr);
    songsPanel.refresh();
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (16, 12);

    auto header = area.removeFromTop (52);
    copyButton.setBounds (header.removeFromRight (120).reduced (0, 9));
    header.removeFromRight (10);
    tunerStrip.setBounds (header.removeFromRight (juce::jmin (540, header.getWidth() - 330)));
    title.setBounds (header.removeFromTop (30));
    subtitle.setBounds (header);

    area.removeFromTop (6);
    tabs.setBounds (area);
    strobeTuner.setBounds (getLocalBounds());
    lockOverlay.setBounds (getLocalBounds());
}

void MainComponent::timerCallback()
{
    stopTimer();
    copyButton.setButtonText ("Copy report");
}

} // namespace gigrig
