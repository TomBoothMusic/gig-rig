#include "MixerPanel.h"
#include "InputPatch.h"
#include "Launch.h"

#include "effects/Registry.h"

namespace gigrig
{

namespace
{
    constexpr double faderLowDb = -60.0;        // the bottom of a fader or send: off
    const juce::Colour iemColour { 0xff2bb5c8 };  // in-ear sends: teal, unlike any chain colour

    float fromFader (double v)      { return v <= faderLowDb + 0.05 ? mixOffDb : (float) v; }
    double toFader (float db)       { return juce::jmax (faderLowDb, (double) db); }

    juce::String levelWords (double v)
    {
        if (v <= faderLowDb + 0.05)
            return "off";

        return (v > 0.04 ? "+" : "") + juce::String (v, 1) + " dB";
    }

    void styleBar (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::LinearBar);
        s.setColour (juce::Slider::trackColourId, style::green.withAlpha (0.35f));
        s.setColour (juce::Slider::backgroundColourId, style::panel);
        s.setColour (juce::Slider::textBoxTextColourId, style::textMain);
        s.setColour (juce::Slider::textBoxOutlineColourId, style::textDim.withAlpha (0.3f));
    }

    void styleButton (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, style::panel);
        b.setColour (juce::TextButton::buttonOnColourId, style::green.withAlpha (0.55f));
        b.setColour (juce::TextButton::textColourOffId, style::textMain);
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }

    void small (juce::Label& l, const juce::String& text, juce::Colour colour = style::textDim)
    {
        l.setText (text, juce::dontSendNotification);
        l.setFont (juce::Font (juce::FontOptions (12.5f)));
        l.setColour (juce::Label::textColourId, colour);
        l.setMinimumHorizontalScale (0.7f);
    }

    juce::String blockName (const std::string& type)
    {
        if (type == "gate")         return "Gate";
        if (type == "comp")         return "1176";
        if (type == "la2a")         return "LA-2A";
        if (type == "warmth")       return "Warmth";
        if (type == "enhancer")     return "Enhancer";
        if (type == "buscomp")      return "Bus comp";
        if (type == "tape")         return "Tape";
        if (type == "sat")          return "SAT";
        if (type == "inflate")      return "Inflator";
        if (type == "mixeq")        return "EQ";
        if (type == "mixcomp")      return "Comp";
        if (type == "notches")      return "Notches";
        if (type == "limiter")      return "Limiter";
        if (type == "linedelay")    return "Delay";

        if (const auto* t = fx::findEffectType (type))
            return t->name;

        return type;
    }

    /** The line under a block's name. Tom knows the gear (28 Nov 2026), so only what is particular to this rig is said. */
    juce::String blockWords (const std::string& type)
    {
        if (type == "linedelay")    return "3 ms per metre";

        return {};
    }

    constexpr int noneId = 100;

    /** A channel's colour from its name, as on the phone and the footswitch screens (Tom, 28 Nov 2026):
        red vocal, yellow acoustic, blue electric, orange bass, purple stomp, green duo. */
    juce::Colour nameColour (const juce::String& name)
    {
        const auto n = name.toLowerCase();
        return n.startsWith ("duo") ? juce::Colour (0xff34d27b)
             : n.contains ("vocal") || n.contains ("vox") ? juce::Colour (0xffff5a52)
             : n.contains ("acoustic") ? juce::Colour (0xffffd23f)
             : n.contains ("electric") ? juce::Colour (0xff4c8dff)
             : n.contains ("bass") ? juce::Colour (0xffff9330)
             : n.contains ("stomp") || n.contains ("kick") ? juce::Colour (0xffc08cff)
             : style::green;
    }

    const char* const bankWords[3] { "Inputs", "FX", "Outputs" };
}

//==============================================================================
MixerPanel::MixerPanel (AudioEngine& e) : engine (e), mixer (e.mixer())
{
    // The mixer comes back as it was left, and the starter presets are written once.
    // (Not in the self-test, where the mixer's memory is off: there the tab is built on the test's own mixer. On the
    // W1, 10 Dec 2026, it read Tom's real set-up instead and a check about the pages failed on a good build.)
    if (Mixer::memoryOnDisk.load() && Mixer::stateFile().existsAsFile())
        mixer.loadStateText (Mixer::stateFile().loadFileAsString());

    mixer.writeStarterPresets();

    onButton.setColour (juce::ToggleButton::textColourId, style::textMain);
    onButton.setTooltip ("Off: effect chains and loops go straight to their returns, exactly as before (the CQ mixed them). On: everything goes through this mixer first.");
    onButton.onClick = [this]
    {
        mixer.setOn (onButton.getToggleState());
        note = onButton.getToggleState() ? (engine.isCQ() ? "The mixer is on. On the CQ, turn down every channel that used to carry the app's sound except the one the main mix arrives on."
                                                                 : "The mixer is on: the main mix leaves on Out 1 and 2.")
                                         : "The mixer is off: chains and loops go straight to their returns again.";
        noteTicks = 0;
    };
    addAndMakeVisible (onButton);

    for (auto* b : { &recordButton, &recordFolderButton, &resetButton, &copyButton, &folderButton, &turnLeft, &turnRight, &push, &hold, &lockButton })
    {
        styleButton (*b);
        addAndMakeVisible (b);
    }

    recordButton.setTooltip ("The same Record button as on the Recording tab, where what is recorded is chosen");
    recordButton.onClick = [this]
    {
        if (mixer.recorder().isRecording())
        {
            mixer.stopRecording();
            note = "Recording stopped: " + juce::String (mixer.recorder().fileNames().size()) + " files in " + mixer.recorder().folder().getFullPathName();
        }
        else if (const auto error = mixer.startRecording (Mixer::recordingFolder()); error.isNotEmpty())
            note = error;
        else
            note = "Recording " + juce::String (mixer.recorder().fileNames().size()) + " files into " + mixer.recorder().folder().getFullPathName();

        noteTicks = 0;
    };
    recordFolderButton.onClick = [] { Mixer::recordingFolder().createDirectory(); launch::open (Mixer::recordingFolder()); };
    folderButton.onClick = [] { Mixer::presetRoot().createDirectory(); launch::open (Mixer::presetRoot()); };
    resetButton.onClick = [this] { mixer.clearGuard(); };
    resetButton.setColour (juce::TextButton::buttonColourId, style::red.withAlpha (0.6f));
    copyButton.setTooltip ("Copies the mixer's part of the report, ready to paste to Claude");
    copyButton.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (reportText());
        copyButton.setButtonText ("Copied");
        copiedTicks = 30;
    };

    small (noteLabel, {}, style::textMain);
    small (warningLabel, {}, style::amber);
    warningLabel.setJustificationType (juce::Justification::topLeft);
    for (auto* l : { &noteLabel, &warningLabel, &venueKnobLabel, &venueScreen, &detailTitle, &blockHint })
        addAndMakeVisible (l);

    // ---- presets ----
    static const char* const presetWords[3] { "Act", "Venue / PA", "Monitors" };
    static const Mixer::Preset presetKinds[3] { Mixer::Preset::act, Mixer::Preset::venue, Mixer::Preset::monitors };
    static const char* const presetTips[3] {
        "An act is the mix, everything before the main fader: every channel (what is plugged in where, names, levels, EQ, compressors, sends), the main output's compressors and tape, and the sound of the mixer's reverbs and delays (not their levels). Loading one leaves the venue and the monitors alone.",
        "A venue is what the room changes: the main output's EQ, notches, limiter, delay and level, the fills, and the level of each of the mixer's reverbs and delays. It fades in over a second, never jumps louder, and leaves the main compressors, the sound of each reverb and delay and every channel alone.",
        "A monitor set-up is both monitor outputs: where they go, mono or stereo, their EQ, notches and limiter." };

    for (int i = 0; i < 3; ++i)
    {
        auto& p = presets[(size_t) i];
        p.kind = presetKinds[i];
        style::body (p.label, presetWords[i]);
        p.label.setTooltip (presetTips[i]);
        style::combo (p.box);
        p.box.setEditableText (true);
        p.box.setTooltip (juce::String (presetTips[i]) + "  Type a new name here and press Save to keep tonight's settings under it.");
        styleButton (p.load);
        styleButton (p.save);

        p.load.onClick = [this, i]
        {
            auto& row = presets[(size_t) i];
            const auto name = row.box.getText().trim();

            if (name.isEmpty())
                note = "Choose a preset in the list first.";
            else if (row.kind == Mixer::Preset::venue)
                note = mixer.loadVenue (name);
            else
            {
                const auto error = row.kind == Mixer::Preset::act ? mixer.loadAct (name) : mixer.loadMonitors (name);
                note = error.isNotEmpty() ? error : juce::String (row.kind == Mixer::Preset::act ? "Act" : "Monitor set-up") + " '" + name + "' loaded.";
            }

            noteTicks = 0;
            refresh();
        };

        p.save.onClick = [this, i]
        {
            auto& row = presets[(size_t) i];
            const auto name = row.box.getText().trim();

            if (name.isEmpty())
                note = "Type a name in the box first.";
            else
            {
                const auto error = row.kind == Mixer::Preset::act ? mixer.saveAct (name) : row.kind == Mixer::Preset::venue ? mixer.saveVenue (name) : mixer.saveMonitors (name);
                note = error.isNotEmpty() ? error : "Saved as '" + name + "'.";
            }

            noteTicks = 0;
            refreshPresetBoxes();
        };

        for (auto* c : std::initializer_list<juce::Component*> { &p.label, &p.box, &p.load, &p.save })
            addAndMakeVisible (c);
    }

    // ---- the venue knob ----
    style::body (venueKnobLabel, "ENC 5");
    venueKnobLabel.setTooltip ("These buttons stand in for the fifth knob on the board. Turning only shows names; nothing changes until Push. Hold hands the knob to the break music (Turn is then its level, Push fades it up or down); Hold again, or starting to play, hands it back.");
    venueScreen.setFont (style::monoFont (13.0f));
    venueScreen.setColour (juce::Label::textColourId, style::textMain);
    venueScreen.setColour (juce::Label::backgroundColourId, style::panel);
    const auto knob = [this] (juce::String line)
    {
        lastKnobLine = std::move (line);
        lastKnobMs = juce::Time::getMillisecondCounterHiRes();
        refresh();
    };
    turnLeft.onClick = [this, knob]   { knob (engine.venueKnob().turn (-1, juce::Time::getMillisecondCounterHiRes())); };
    turnRight.onClick = [this, knob]  { knob (engine.venueKnob().turn (1, juce::Time::getMillisecondCounterHiRes())); };
    push.onClick = [this, knob]       { knob (engine.venueKnob().push (juce::Time::getMillisecondCounterHiRes())); };
    hold.onClick = [this, knob]       { knob (engine.venueKnob().hold (juce::Time::getMillisecondCounterHiRes())); };
    // Stands in for pushing ENC 1 and the Adjust encoder together (the carry lock). The screen that follows says how to unlock.
    lockButton.onClick = [this, knob] { if (const auto why = engine.rigLock().lock ("the Lock button"); why.isNotEmpty()) knob (why); };

    // ---- the strips ----
    for (int i = 0; i < numStrips; ++i)
    {
        auto& s = strips[(size_t) i];
        s.kind = i < numMixChannels ? Kind::channel : i < numMixChannels + numMixFx ? Kind::fx : Kind::output;
        s.index = s.kind == Kind::channel ? i : s.kind == Kind::fx ? i - numMixChannels : i - numMixChannels - numMixFx;

        styleButton (s.select);
        s.select.setClickingTogglesState (false);
        s.select.onClick = [this, i] { pick (i); };
        styleButton (s.open);
        s.open.onClick = [this, i] { openPage (i); };

        s.fader.setSliderStyle (juce::Slider::LinearVertical);
        s.fader.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 16);
        s.fader.setRange (faderLowDb, 10.0, 0.1);
        s.fader.setSkewFactorFromMidPoint (-12.0);
        s.fader.setDoubleClickReturnValue (true, 0.0);
        s.fader.textFromValueFunction = [] (double v) { return levelWords (v); };
        s.fader.setColour (juce::Slider::trackColourId, style::green.withAlpha (0.6f));
        s.fader.setColour (juce::Slider::backgroundColourId, style::background);
        s.fader.setColour (juce::Slider::textBoxTextColourId, style::textMain);
        s.fader.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.fader.onValueChange = [this, i]
        {
            auto& strip = strips[(size_t) i];
            const float db = fromFader (strip.fader.getValue());

            if (strip.kind == Kind::channel)        { auto c = mixer.setup().channel[(size_t) strip.index]; c.faderDb = db; mixer.setChannel (strip.index, c); }
            else if (strip.kind == Kind::fx)        { auto f = mixer.setup().fx[(size_t) strip.index]; f.returnDb = db; mixer.setFx (strip.index, f); }
            else                                    { auto o = mixer.setup().output[(size_t) strip.index]; o.levelDb = db; mixer.setOutput (strip.index, o); }
        };

        styleButton (s.mute);
        s.mute.onClick = [this, i]
        {
            auto& strip = strips[(size_t) i];

            if (strip.kind == Kind::channel)        { auto c = mixer.setup().channel[(size_t) strip.index]; c.mute = ! c.mute; mixer.setChannel (strip.index, c); }
            else if (strip.kind == Kind::fx)        { auto f = mixer.setup().fx[(size_t) strip.index]; f.on = ! f.on; mixer.setFx (strip.index, f); }
            else                                    { auto o = mixer.setup().output[(size_t) strip.index]; o.mute = ! o.mute; mixer.setOutput (strip.index, o); }

            refreshStrips();
        };

        for (auto* c : std::initializer_list<juce::Component*> { &s.select, &s.fader, &s.mute, &s.open })
            addAndMakeVisible (c);
    }

    // ---- the faders page: bank tabs and the nudges that stand in for ENC 6 ----
    for (int b = 0; b < 3; ++b)
    {
        auto& tab = bankButtons[(size_t) b];
        tab.setButtonText (bankWords[b]);
        styleButton (tab);
        tab.onClick = [this, b] { showBank (b); };
        addAndMakeVisible (tab);
    }

    static const double nudgeDb[4] { -1.0, -0.1, 0.1, 1.0 };
    static const char* const nudgeWords[4] { "-1", "-0.1", "+0.1", "+1" };
    for (int n = 0; n < 4; ++n)
    {
        auto& b = nudgeButtons[(size_t) n];
        b.setButtonText (nudgeWords[n]);
        styleButton (b);
        b.setTooltip ("Moves the picked fader, as ENC 6 will. Arrow keys: up and down 1 dB (with Shift 0.1 dB), left and right pick a strip, Enter opens it.");
        b.onClick = [this, n] { nudge (nudgeDb[n]); };
        addAndMakeVisible (b);
    }

    // ---- the channel page's top row ----
    for (auto* b : { &backButton, &prevButton, &nextButton })
    {
        styleButton (*b);
        addChildComponent (b);
    }
    backButton.onClick = [this] { showFaders(); };
    const auto step = [this] (int by)
    {
        // The next strip that is drawn, round the end and on into the next bank.
        for (int k = 1; k <= numStrips; ++k)
        {
            const int next = ((chosen + by * k) % numStrips + numStrips) % numStrips;
            if (stripShown (strips[(size_t) next]))
                return openPage (next);
        }
    };
    prevButton.onClick = [step] { step (-1); };
    nextButton.onClick = [step] { step (1); };
    setWantsKeyboardFocus (true);

    detailTitle.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
    detailTitle.setColour (juce::Label::textColourId, style::textMain);
    small (blockHint, {});

    blockOn.setColour (juce::ToggleButton::textColourId, style::textMain);
    blockOn.onClick = [this]
    {
        auto m = currentChain();

        if (block < (int) m.slots.size())
        {
            m.slots[(size_t) block].on = blockOn.getToggleState();
            setCurrentChain (m);

            if (eqView != nullptr)
                eqView->setDimmed (! blockOn.getToggleState());

            for (int r = 0; r < railButtons.size() && r < (int) rail.size(); ++r)
                if (const int b = rail[(size_t) r].blockIndex; b >= 0 && b < (int) m.slots.size())
                {
                    railButtons[r]->setButtonText (rail[(size_t) r].name + (m.slots[(size_t) b].on ? "" : " (off)"));
                    railButtons[r]->setColour (juce::TextButton::textColourOffId, m.slots[(size_t) b].on ? style::textMain : style::textDim);
                }
        }
    };
    addAndMakeVisible (blockOn);

    refresh();

    // For screenshots in the cloud (no mouse there): GIGRIG_MIXER_STRIP=13 opens the main output's page
    // (after nine channels and four effects), =13.3 with its fourth block shown; GIGRIG_MIXER_BANK=2 shows the Outputs faders.
    if (const auto strip = juce::SystemStats::getEnvironmentVariable ("GIGRIG_MIXER_STRIP", {}); strip.isNotEmpty())
    {
        if (strip.contains ("."))
            wantBlock = strip.fromFirstOccurrenceOf (".", false, false).getIntValue();
        openPage (strip.getIntValue());
        pagesOpened = 0;
    }
    else if (const auto b = juce::SystemStats::getEnvironmentVariable ("GIGRIG_MIXER_BANK", {}); b.isNotEmpty())
        showBank (b.getIntValue());

    startTimerHz (15);
}

MixerPanel::~MixerPanel()
{
    stopTimer();
    mixer.stopRecording();
    mixer.saveState();
}

//==============================================================================
juce::String MixerPanel::socketName (int socket) const
{
    const bool cq = engine.isCQ();
    // Named by the interface's own socket (src/InputPatch.h): on the Scarlett the rig's socket 8 is its In 1.
    auto name = cq ? (socket < 10 ? "Socket " + juce::String (socket + 1) : inputName (socket, cq).substring (0, 1).toUpperCase() + inputName (socket, cq).substring (1))
                   : inputs::label (socket, "Input");
    auto& rack = engine.effects();

    for (int c = 0; c < EffectsRack::numChains; ++c)
    {
        const auto r = rack.routing (c);
        const int heard = r.looperHears == -2 ? r.source : r.looperHears;

        if (r.on && heard == socket)
            name << ", after the " << (r.name.isNotEmpty() ? "'" + r.name + "'" : "chain " + juce::String (c + 1)) << " effects";
    }

    return name;
}

juce::String MixerPanel::socketNote (int socket) const
{
    if (engine.isOpen() && socket >= engine.numInputs())
        return inputs::label (socket, "socket") + " does not exist on this interface, so the channel is silent.";
    if (inputs::isLoopback (socket) && ! (engine.kick().isOn() && engine.kick().getSocket() == socket) && ! engine.effects().feedsSocket (socket))
        return inputs::label (socket) + " is the Scarlett's Loopback (a copy of OUT 1 and 2): the rig keeps it silent so the mix cannot feed back into itself.";

    auto& rack = engine.effects();

    for (int c = 0; c < EffectsRack::numChains; ++c)
    {
        const auto r = rack.routing (c);

        if (r.on && r.source == socket && r.looperHears == -1)
            return "the " + (r.name.isNotEmpty() ? "'" + r.name + "'" : "chain " + juce::String (c + 1)) + " effects chain on socket " + juce::String (socket + 1)
                   + " is set to 'Not recorded' on the Effects tab, so the mixer gets the plain socket without its effects. Set 'Looper in' to its own socket there.";
    }

    return {};
}

juce::String MixerPanel::reportText() const
{
    auto t = mixer.reportText();

    for (int c = 0; c < numMixChannels; ++c)
    {
        const auto& ch = mixer.setup().channel[(size_t) c];

        if (ch.on && ch.socket >= 0)
        {
            t << "Channel " << (c + 1) << " hears: " << socketName (ch.socket) << "\n";

            if (const auto n = socketNote (ch.socket); n.isNotEmpty())
                t << "MIXER WARNING: Channel " << (c + 1) << " (" << ch.name << "): " << n << "\n";
        }
    }

    t << "Mixer tab: on the " << (page == Page::faders ? "faders page (" + juce::String (bankWords[bank]) + ")" : "page of strip " + juce::String (chosen + 1))
      << "; channel pages opened " << pagesOpened << ", fader nudges " << nudgesMade << " since the app started.\n";
    t << "EQ curve on the Mixer tab: " << (eqMoves + (eqView != nullptr ? eqView->changesMade() : 0)) << " changes made on it since the app started; its RTA is set to "
      << (eqRta == 0 ? "Off" : eqRta == 1 ? "Pre" : "Post") << ".\n";
    return t;
}

const std::vector<fx::ParamInfo>& MixerPanel::paramsOf (const std::string& type)
{
    auto& example = examples[type];

    if (example == nullptr)
        example = fx::makeEffect (type);

    static const std::vector<fx::ParamInfo> none;
    return example != nullptr ? example->params() : none;
}

fx::ChainModel MixerPanel::currentChain() const
{
    const auto& s = strips[(size_t) chosen];
    const auto& now = mixer.setup();
    return s.kind == Kind::channel ? now.channel[(size_t) s.index].strip : s.kind == Kind::fx ? mixer.effectNow (s.index) : now.output[(size_t) s.index].chain;
}

void MixerPanel::setCurrentChain (const fx::ChainModel& m)
{
    const auto& s = strips[(size_t) chosen];

    if (s.kind == Kind::channel)        { auto c = mixer.setup().channel[(size_t) s.index]; c.strip = m; mixer.setChannel (s.index, c); }
    else if (s.kind == Kind::fx)
    {
        // A song's own reverb or delay is edited in the song's copy; the venue's is left alone.
        if (mixer.hasSongFx (s.index))     mixer.setSongFx (s.index, m);
        else                               { auto f = mixer.setup().fx[(size_t) s.index]; f.effect = m; mixer.setFx (s.index, f); }
    }
    else                                { auto o = mixer.setup().output[(size_t) s.index]; o.chain = m; mixer.setOutput (s.index, o); }
}

//==============================================================================
bool MixerPanel::stripShown (const Strip& s) const
{
    if (s.kind != Kind::channel)
        return true;

    const auto& c = mixer.setup().channel[(size_t) s.index];
    return c.iem == 0 || (c.on && mixer.inEarLive (s.index));
}

void MixerPanel::showBank (int b)
{
    bank = juce::jlimit (0, 2, b);

    // The picked strip follows to the bank on show, so the nudges never move a fader out of sight.
    if (bankOf (strips[(size_t) chosen]) != bank || ! stripShown (strips[(size_t) chosen]))
        for (int i = 0; i < numStrips; ++i)
            if (bankOf (strips[(size_t) i]) == bank && stripShown (strips[(size_t) i]))
            {
                chosen = i;
                break;
            }

    page = Page::faders;
    refreshStrips();
    resized();
    repaint();
}

void MixerPanel::pick (int strip)
{
    if (strip < 0 || strip >= numStrips || ! stripShown (strips[(size_t) strip]))
        return;

    const bool changed = strip != chosen;
    chosen = strip;
    bank = bankOf (strips[(size_t) chosen]);
    refreshStrips();
    grabKeyboardFocus();

    if (page == Page::channel && changed)
        openPage (strip);
    else
        repaint();
}

void MixerPanel::openPage (int strip)
{
    if (strip < 0 || strip >= numStrips || ! stripShown (strips[(size_t) strip]))
        return;

    const bool same = page == Page::channel && strip == chosen;
    chosen = strip;
    bank = bankOf (strips[(size_t) chosen]);
    page = Page::channel;
    ++pagesOpened;

    if (! same)
    {
        // The first page opened is a channel's EQ, as the one-page tab was; after that a strip opens on the
        // part last chosen down the left (Tom, 1 Dec 2026: the 1176 on the vocal goes to the 1176 on the acoustic).
        railPick = 0;
        followRail = wantBlock < 0 && lastRail.isNotEmpty();
        if (wantBlock < 0 && ! followRail)
            wantBlock = strips[(size_t) chosen].kind == Kind::channel ? stripEq : -1;
    }

    refreshStrips();
    rebuildDetail();
    resized();
    repaint();
}

void MixerPanel::showFaders()
{
    page = Page::faders;
    clearGrid();
    resized();
    repaint();
    grabKeyboardFocus();
}

void MixerPanel::nudge (double db)
{
    auto& s = strips[(size_t) chosen];

    if (! s.fader.isEnabled() || ! s.fader.isVisible())
        return;

    // From off, the first nudge up lands on the bottom of the fader's travel.
    const double now = s.fader.getValue();
    const double next = juce::jlimit (faderLowDb, s.fader.getMaximum(), std::round ((now + db) * 10.0) / 10.0);
    s.fader.setValue (next, juce::sendNotificationSync);
    ++nudgesMade;
}

bool MixerPanel::keyPressed (const juce::KeyPress& key)
{
    const int code = key.getKeyCode();
    const double size = key.getModifiers().isShiftDown() ? 0.1 : 1.0;

    if (code == juce::KeyPress::upKey)      { nudge (size); return true; }
    if (code == juce::KeyPress::downKey)    { nudge (-size); return true; }

    if (code == juce::KeyPress::escapeKey && page == Page::channel)
    {
        showFaders();
        return true;
    }

    if (page != Page::faders)
        return false;

    if (code == juce::KeyPress::returnKey)
    {
        openPage (chosen);
        return true;
    }

    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        const int by = code == juce::KeyPress::leftKey ? -1 : 1;

        for (int i = chosen + by; i >= 0 && i < numStrips; i += by)
            if (bankOf (strips[(size_t) i]) == bank && stripShown (strips[(size_t) i]))
            {
                pick (i);
                break;
            }

        return true;
    }

    return false;
}

void MixerPanel::showRail (int item)
{
    if (item < 0 || item >= (int) rail.size())
        return;

    railPick = item;
    lastRail = rail[(size_t) item].name;

    for (int k = 0; k < railButtons.size(); ++k)
        railButtons[k]->setToggleState (k == railPick, juce::dontSendNotification);

    if (rail[(size_t) item].blockIndex >= 0)
    {
        block = rail[(size_t) item].blockIndex;
        rebuildGrid();
    }
    else
    {
        clearGrid();
        resized();
    }
}

int MixerPanel::railFor (const juce::String& name) const
{
    const auto find = [this] (std::initializer_list<const char*> names)
    {
        for (const auto* n : names)
            for (size_t r = 0; r < rail.size(); ++r)
                if (rail[r].name == n)
                    return (int) r;
        return -1;
    };

    // The same part, by name: a block (1176, EQ, Gate...) or Input, Sends and the like.
    for (size_t r = 0; r < rail.size(); ++r)
        if (rail[r].name == name)
            return (int) r;

    // Not on this strip: the nearest kind of thing it has.
    const bool setUp = name == "Input" || name == "Levels" || name == "Output";
    const bool sends = name == "Sends" || name == "Send EQ";
    int r = setUp ? find ({ "Input", "Levels", "Output" }) : sends ? find ({ "Sends", "Send EQ", "Input", "Levels", "Output" }) : -1;

    if (r < 0)      // a block this strip does not have: its EQ, or else its first block
    {
        r = find ({ "EQ" });
        for (size_t k = 0; r < 0 && k < rail.size(); ++k)
            if (rail[k].blockIndex >= 0)
                r = (int) k;
    }

    return juce::jmax (0, r);
}

juce::StringArray MixerPanel::railNames() const
{
    juce::StringArray names;
    for (const auto& r : rail)
        names.add (r.name);
    return names;
}

void MixerPanel::refresh()
{
    onButton.setToggleState (mixer.isOn(), juce::dontSendNotification);
    refreshPresetBoxes();
    refreshStrips();
    rebuildDetail();
}

void MixerPanel::refreshPresetBoxes()
{
    for (auto& p : presets)
    {
        const auto names = mixer.presetNames (p.kind);
        const auto current = p.kind == Mixer::Preset::act ? mixer.actName() : p.kind == Mixer::Preset::venue ? mixer.venueName() : mixer.monitorsName();
        p.box.clear (juce::dontSendNotification);

        for (int i = 0; i < names.size(); ++i)
            p.box.addItem (names[i], i + 1);

        p.box.setText (current, juce::dontSendNotification);
    }
}

void MixerPanel::refreshStrips()
{
    const auto& now = mixer.setup();

    for (int i = 0; i < numStrips; ++i)
    {
        auto& s = strips[(size_t) i];
        s.select.setToggleState (i == chosen, juce::dontSendNotification);

        if (s.kind == Kind::channel)
        {
            const auto& c = now.channel[(size_t) s.index];
            s.select.setButtonText ((c.name.isNotEmpty() ? c.name : "Ch " + juce::String (s.index + 1)) + (c.iem > 0 ? " IEM " + juce::String (c.iem) : juce::String()));
            // An in-ear channel's fader is its send to that singer's in-ears: teal, not a main fader.
            s.fader.setColour (juce::Slider::trackColourId, c.iem > 0 ? iemColour.withAlpha (0.75f) : style::green.withAlpha (0.6f));
            s.select.setColour (juce::TextButton::textColourOffId, c.on ? style::textMain : style::textDim.withAlpha (0.6f));
            if (c.iem == 0)
                s.fader.setColour (juce::Slider::trackColourId, nameColour (c.name).withAlpha (0.6f));
            s.fader.setValue (toFader (c.faderDb), juce::dontSendNotification);
            s.fader.setEnabled (c.on);
            s.mute.setEnabled (c.on);
            s.mute.setButtonText (! c.on ? "Off" : c.mute ? "MUTED" : "Mute");
            s.mute.setColour (juce::TextButton::buttonColourId, c.on && c.mute ? style::red.withAlpha (0.7f) : style::panel);
        }
        else if (s.kind == Kind::fx)
        {
            const auto& f = now.fx[(size_t) s.index];
            s.select.setButtonText (f.name.isNotEmpty() ? f.name : "Effect " + juce::String (s.index + 1));
            s.fader.setValue (toFader (f.returnDb), juce::dontSendNotification);
            s.mute.setButtonText (f.on ? "On" : "Off");
            s.mute.setColour (juce::TextButton::buttonColourId, f.on ? style::green.withAlpha (0.45f) : style::panel);
        }
        else
        {
            const auto& o = now.output[(size_t) s.index];
            s.select.setButtonText (s.index == 0 ? juce::String ("Main")
                                    : isFillOutput (s.index) ? (o.name.isNotEmpty() ? o.name : mixOutputName (s.index))
                                    : "Mon " + juce::String (s.index) + (o.name.isNotEmpty() ? " " + o.name : juce::String()));
            s.fader.setValue (toFader (o.levelDb), juce::dontSendNotification);
            s.mute.setButtonText (o.mute ? "MUTED" : "Mute");
            s.mute.setColour (juce::TextButton::buttonColourId, o.mute ? style::red.withAlpha (0.7f) : style::panel);
        }
    }

    // In-ear channels show only for a gig on in-ears, and only while they are on (Mon page: IEM ch).
    juce::uint32 mask = 0;
    for (int i = 0; i < numStrips; ++i)
        mask |= stripShown (strips[(size_t) i]) ? (1u << i) : 0u;

    if (! stripShown (strips[(size_t) chosen]))
    {
        chosen = 0;
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MixerPanel> (this)]
        {
            if (safe != nullptr && safe->page == Page::channel)
                safe->openPage (safe->chosen);
        });
    }

    if (mask != shownMask)
    {
        shownMask = mask;
        resized();
    }

    static const char* const words[3] { "Act", "Venue / PA", "Monitors" };
    const bool changed[3] { mixer.actChanged(), mixer.venueChanged(), mixer.monitorsChanged() };

    for (int i = 0; i < 3; ++i)
    {
        presets[(size_t) i].label.setText (juce::String (words[i]) + (changed[i] ? " *" : ""), juce::dontSendNotification);
        presets[(size_t) i].label.setColour (juce::Label::textColourId, changed[i] ? style::amber : style::textMain);
    }
}

//==============================================================================
juce::Slider* MixerPanel::addSlider (int row, int width, const juce::String& label, double min, double max, double step, const juce::String& suffix,
                                     double value, double def, std::function<void (float)> onChange)
{
    auto s = std::make_unique<juce::Slider>();
    styleBar (*s);
    s->setRange (min, max, step);
    s->setTextValueSuffix (suffix);
    s->setDoubleClickReturnValue (true, def);
    s->setValue (value, juce::dontSendNotification);
    auto* raw = s.get();
    s->onValueChange = [raw, change = std::move (onChange)] { change ((float) raw->getValue()); };

    Field f;
    f.label = std::make_unique<juce::Label>();
    small (*f.label, label);
    f.control = std::move (s);
    f.width = width;
    f.row = row;
    addAndMakeVisible (*f.label);
    addAndMakeVisible (*f.control);
    fields.push_back (std::move (f));
    return raw;
}

juce::Slider* MixerPanel::addSend (int row, int width, const juce::String& label, float valueDb, std::function<void (float)> onChange)
{
    auto* s = addSlider (row, width, label, faderLowDb, 10.0, 0.1, {}, toFader (valueDb), faderLowDb, [change = std::move (onChange)] (float v) { change (fromFader (v)); });
    s->setSkewFactorFromMidPoint (-12.0);
    s->textFromValueFunction = [] (double v) { return levelWords (v); };
    s->updateText();
    return s;
}

juce::ComboBox* MixerPanel::addCombo (int row, int width, const juce::String& label, const std::vector<std::pair<int, juce::String>>& items, int selectedId, std::function<void (int)> onChange)
{
    auto b = std::make_unique<juce::ComboBox>();
    style::combo (*b);

    for (const auto& item : items)
        b->addItem (item.second, item.first);

    b->setSelectedId (selectedId, juce::dontSendNotification);
    auto* raw = b.get();
    if (onChange != nullptr)
        b->onChange = [raw, change = std::move (onChange)] { change (raw->getSelectedId()); };

    Field f;
    f.label = std::make_unique<juce::Label>();
    small (*f.label, label);
    f.control = std::move (b);
    f.width = width;
    f.row = row;
    addAndMakeVisible (*f.label);
    addAndMakeVisible (*f.control);
    fields.push_back (std::move (f));
    return raw;
}

void MixerPanel::addToggle (int row, int width, const juce::String& label, const juce::String& text, bool state, std::function<void (bool)> onChange)
{
    auto t = std::make_unique<juce::ToggleButton> (text);
    t->setColour (juce::ToggleButton::textColourId, style::textMain);
    t->setToggleState (state, juce::dontSendNotification);
    auto* raw = t.get();
    t->onClick = [raw, change = std::move (onChange)] { change (raw->getToggleState()); };

    Field f;
    f.label = std::make_unique<juce::Label>();
    small (*f.label, label);
    f.control = std::move (t);
    f.width = width;
    f.row = row;
    addAndMakeVisible (*f.label);
    addAndMakeVisible (*f.control);
    fields.push_back (std::move (f));
}

void MixerPanel::addText (int row, int width, const juce::String& label, const juce::String& text, std::function<void (juce::String)> onChange)
{
    auto e = std::make_unique<juce::TextEditor>();
    e->setColour (juce::TextEditor::backgroundColourId, style::panel);
    e->setColour (juce::TextEditor::textColourId, style::textMain);
    e->setColour (juce::TextEditor::outlineColourId, style::textDim.withAlpha (0.4f));
    e->setText (text, false);
    e->setInputRestrictions (24);
    auto* raw = e.get();
    const auto done = [raw, change = std::move (onChange)] { change (raw->getText().trim()); };
    e->onReturnKey = done;
    e->onFocusLost = done;

    Field f;
    f.label = std::make_unique<juce::Label>();
    small (*f.label, label);
    f.control = std::move (e);
    f.width = width;
    f.row = row;
    addAndMakeVisible (*f.label);
    addAndMakeVisible (*f.control);
    fields.push_back (std::move (f));
}

void MixerPanel::addButton (int row, int width, const juce::String& text, std::function<void()> onClick)
{
    auto b = std::make_unique<juce::TextButton> (text);
    styleButton (*b);
    b->onClick = std::move (onClick);

    Field f;
    f.label = std::make_unique<juce::Label>();
    f.control = std::move (b);
    f.width = width;
    f.row = row;
    addAndMakeVisible (*f.label);
    addAndMakeVisible (*f.control);
    fields.push_back (std::move (f));
}

//==============================================================================
void MixerPanel::rebuildDetail()
{
    fields.clear();
    outputPresetBox = nullptr;

    const auto& now = mixer.setup();
    const auto& s = strips[(size_t) chosen];
    const int index = s.index;

    // A control that changes what is on screen rebuilds it a moment later, never from inside its own click.
    const auto later = [safe = juce::Component::SafePointer<MixerPanel> (this)]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->refresh(); });
    };

    // Off the CQ the sockets carry the rig's own names: Out 1, Out 2, Out 3, Out 4, IEM 1 L to IEM 2 R (Tom, 7 Dec 2026).
    std::vector<std::pair<int, juce::String>> returns { { noneId, "None" } };
    for (int r = 0; r < numReturns; ++r)
        returns.push_back ({ r + 1, mixer.mainLocked() ? outputSocketName (r) : returnName (r) });

    if (s.kind == Kind::channel)
    {
        const auto& c = now.channel[(size_t) index];
        const bool rightSide = stereoLeftOf (now, index) >= 0;
        const int lead = rightSide ? index - 1 : index;
        detailTitle.setText ("Ch " + juce::String (index + 1) + ": " + c.name + (c.on ? "" : "  (off)")
                             + (rightSide ? "   (R of ch " + juce::String (index) + ")"
                                : c.link ? "   (L, linked with ch " + juce::String (stereoRightOf (now, index) + 1) + ")" : juce::String())
                             + (c.iem > 0 ? "   IEM send to Mon " + juce::String (c.iem) + " " + now.output[(size_t) c.iem].name + " (pre-fader, not in main)" : juce::String()),
                             juce::dontSendNotification);

        const auto change = [this, index] (std::function<void (MixChannelSetup&)> edit)
        {
            auto next = mixer.setup().channel[(size_t) index];
            edit (next);
            mixer.setChannel (index, next);
            refreshStrips();
        };

        addText (0, 120, "Name", c.name, [change] (juce::String t) { change ([&t] (MixChannelSetup& n) { n.name = t; }); });
        addToggle (0, 64, "Ch", "On", c.on, [change, later] (bool on) { change ([on] (MixChannelSetup& n) { n.on = on; }); later(); });

        std::vector<std::pair<int, juce::String>> sockets { { noneId, "None" } };
        const int count = engine.isCQ() ? 10 : engine.isOpen() ? juce::jmin (numMixSockets, engine.numInputs()) : numMixSockets;
        for (const int i : inputs::inUnitOrder (juce::jmax (count, c.socket + 1)))
            sockets.push_back ({ i + 1, socketName (i) });

        addCombo (0, 250, "Source", sockets, c.socket >= 0 ? c.socket + 1 : noneId,
                  [change] (int id) { change ([id] (MixChannelSetup& n) { n.socket = id == noneId ? -1 : id - 1; }); });
        addSlider (0, 100, "Trim", -24.0, 24.0, 0.1, " dB", c.trimDb, 0.0, [change] (float v) { change ([v] (MixChannelSetup& n) { n.trimDb = v; }); });

        // The interface's own preamp Gain, beside Trim (Tom, 7 Dec 2026; src/PreampControl.h). While the rig cannot set this
        // channel's Gain (every interface but a Scarlett 4th gen on Linux) the slider is dimmed, cannot be moved and says "No control".
        // "Gain (unset)": never set from the rig, so the preamp is as the interface has it until this is moved.
        if (auto& preamps = engine.preamps(); c.iem == 0 && (preamps.hasControl() || PreampControl::showWithoutControl))
        {
            const auto can = preamps.forChannel (now, index);
            auto* gain = addSlider (0, 100, can.gain && c.gainDb < 0.0f ? "Gain (unset)" : "Gain", can.gain ? can.minDb : 0.0, can.gain ? can.maxDb : 1.0, can.gain ? 0.5 : 1.0, " dB",
                                    can.gain ? juce::jlimit (can.minDb, can.maxDb, c.gainDb) : 0.0f, can.gain ? can.minDb : 0.0,
                                    [this, change] (float v) { change ([v] (MixChannelSetup& n) { n.gainDb = v; n.preampLayout = (int) inputs::live(); }); engine.preamps().follow (mixer); });
            if (! can.gain)
            {
                gain->setEnabled (false);
                gain->setAlpha (0.45f);
                gain->textFromValueFunction = [] (double) { return juce::String ("No control"); };
                gain->updateText();
            }
        }
        auto* pan = addSlider (0, 100, "Pan", -1.0, 1.0, 0.01, {}, c.pan, 0.0, [change] (float v) { change ([v] (MixChannelSetup& n) { n.pan = v; }); });
        pan->textFromValueFunction = [] (double v) { return std::abs (v) < 0.005 ? juce::String ("C") : (v < 0.0 ? "L" : "R") + juce::String (juce::roundToInt (std::abs (v) * 100.0)); };
        pan->updateText();
        addCombo (0, 150, "Rec point", { { 1, "Off" }, { 2, "Raw input" }, { 3, "Post FX" }, { 4, "Post looper" }, { 5, "Post EQ/comp" } }, (int) c.record + 1,
                  [change] (int id) { change ([id] (MixChannelSetup& n) { n.record = (RecordPoint) juce::jlimit (0, numRecordPoints - 1, id - 1); }); });
        addCombo (0, 150, "Direct out", returns, c.directReturn >= 0 ? c.directReturn + 1 : noneId,
                  [change] (int id) { change ([id] (MixChannelSetup& n) { n.directReturn = id == noneId ? -1 : id - 1; }); });

        // In-ear channel (29 Nov 2026): its fader is the send to one monitor, and it has no other sends.
        std::vector<std::pair<int, juce::String>> iems { { 1, "Off" } };
        for (int m = 0; m < numMixMonitors; ++m)
            iems.push_back ({ m + 2, "Mon " + juce::String (m + 1) + " " + now.output[(size_t) m + 1].name });

        addCombo (2, 160, "IEM", iems, c.iem + 1, [this, change, later, index] (int id)
        {
            const int iem = juce::jlimit (0, numMixMonitors, id - 1);
            int already = -1;   // another channel that is already the in-ear send for that monitor
            for (int d = 0; d < numMixChannels; ++d)
                if (d != index && iem > 0 && mixer.setup().channel[(size_t) d].iem == iem)
                    already = d;
            change ([iem] (MixChannelSetup& n) { n.iem = iem; });

            if (already >= 0)
                note = "Ch " + juce::String (already + 1) + " (" + mixer.setup().channel[(size_t) already].name + ") is already the in-ear send for Mon " + juce::String (iem)
                       + ". This channel is now one too, so it has left the main mix. Set IEM back to Off to make it an ordinary channel again.";
            else if (iem > 0 && ! mixer.inEarLive (index))
                note = "Ch " + juce::String (index + 1) + " is now an in-ear channel for Mon " + juce::String (iem)
                       + ". It is heard and shown only when Mon " + juce::String (iem) + " is set to in-ears (press Mon " + juce::String (iem) + ", IEM).";
            else
                note = {};
            noteTicks = 0;
            later();
        });

        if (c.iem > 0)
        {
            // Its own reverb, heard only in these in-ears (Tom, 30 Nov 2026).
            const auto verb = c.iemVerb.slots.empty() ? defaultIemVerbModel().slots[0] : c.iemVerb.slots[0];
            const auto setVerb = [change] (std::function<void (fx::SlotModel&)> edit)
            {
                change ([edit] (MixChannelSetup& n)
                {
                    if (n.iemVerb.slots.empty())
                        n.iemVerb = defaultIemVerbModel();
                    edit (n.iemVerb.slots[0]);
                });
            };
            addToggle (2, 80, "Rev", "On", verb.on, [setVerb] (bool on) { setVerb ([on] (fx::SlotModel& v) { v.on = on; }); });
            addSlider (2, 110, "Rev", 0.0, 100.0, 1.0, {}, verb.param ("reverb", 50.0f), 50.0, [setVerb] (float v) { setVerb ([v] (fx::SlotModel& m) { m.setParam ("reverb", v); }); });
            addSlider (2, 110, "Decay", 0.5, 5.5, 0.1, " s", verb.param ("timeb", 1.0f), 1.0, [setVerb] (float v) { setVerb ([v] (fx::SlotModel& m) { m.setParam ("plate", 1.0f); m.setParam ("timeb", v); }); });
            finishDetail();
            return;
        }

        for (int m = 0; m < numMixMonitors; ++m)
        {
            const auto& out = now.output[(size_t) m + 1];
            const bool taken = mixer.sendTakenByInEars (index, m);
            auto* send = addSend (1, 150, "Mon " + juce::String (m + 1) + (out.name.isNotEmpty() ? " " + out.name : juce::String()) + (taken ? " (IEM ch)" : ""), c.monDb[(size_t) m],
                                  [change, m] (float v) { change ([v, m] (MixChannelSetup& n) { n.monDb[(size_t) m] = v; }); });
            send->setEnabled (! taken);     // its in-ear channel sends this voice there instead
        }

        for (int m = 0; m < firstSpareFill; ++m)
            if (! now.output[(size_t) (firstFillOutput + m)].follow)
                addSend (1, 150, now.output[(size_t) (firstFillOutput + m)].name, c.fillDb[(size_t) m],
                         [change, m] (float v) { change ([v, m] (MixChannelSetup& n) { n.fillDb[(size_t) m] = v; }); });

        bool songs = false;
        for (int f = 0; f < numMixFx; ++f)
            songs = songs || mixer.hasSongSend (lead, f);

        for (int f = 0; f < numMixFx; ++f)
            addSend (1, 150, now.fx[(size_t) f].name + (mixer.hasSongSend (lead, f) ? " (song)" : ""), mixer.sendDb (index, f),
                     [this, change, f, lead] (float v)
                     {
                         if (mixer.hasSongSend (lead, f))   mixer.setSongSend (lead, f, v);
                         else                               change ([v, f] (MixChannelSetup& n) { n.fxDb[(size_t) f] = v; });
                     });

        if (! rightSide && index + 1 < numMixChannels)
            addToggle (2, 150, "Stereo link", "Link ch " + juce::String (index + 2), c.link,
                       [change, later] (bool on) { change ([on] (MixChannelSetup& n) { n.link = on; }); later(); });

        addToggle (2, 190, "FX sends", "Per song (not act)", songs, [this, lead, later] (bool on)
        {
            for (int f = 0; f < numMixFx; ++f)
            {
                if (on)     mixer.setSongSend (lead, f, mixer.sendDb (lead, f));
                else        mixer.clearSongSend (lead, f);
            }

            note = on ? "These sends now belong to the song that is loaded. Set them, then press 'Keep these sounds for this song' on the Songs tab. Another song puts them back to the act's."
                      : "These sends are back to the act's own. Press 'Keep these sounds for this song' on the Songs tab if the song's file should forget them too.";
            noteTicks = 0;
            later();
        });
    }
    else if (s.kind == Kind::fx)
    {
        const auto& f = now.fx[(size_t) index];
        detailTitle.setText ("FX " + juce::String (index + 1) + ": " + f.name + "   (post looper)", juce::dontSendNotification);

        const auto change = [this, index] (std::function<void (MixFxSetup&)> edit)
        {
            auto next = mixer.setup().fx[(size_t) index];
            edit (next);
            mixer.setFx (index, next);
            refreshStrips();
        };

        addText (0, 140, "Name", f.name, [change, later] (juce::String t) { change ([&t] (MixFxSetup& n) { n.name = t; }); });

        std::vector<std::pair<int, juce::String>> kinds;
        int selected = 0;
        for (size_t k = 0; k < mixerFxChoices().size(); ++k)
        {
            kinds.push_back ({ (int) k + 1, blockName (mixerFxChoices()[k]) });
            if (! mixer.effectNow (index).slots.empty() && mixer.effectNow (index).slots[0].type == mixerFxChoices()[k])
                selected = (int) k + 1;
        }

        addCombo (0, 200, mixer.hasSongFx (index) ? "Type (song)" : "Type", kinds, selected, [this, index, change, later] (int id)
        {
            if (id >= 1 && id <= (int) mixerFxChoices().size())
            {
                fx::SlotModel slot;
                slot.type = mixerFxChoices()[(size_t) id - 1];

                if (mixer.hasSongFx (index))
                {
                    fx::ChainModel m;
                    m.slots = { slot };
                    mixer.setSongFx (index, m);
                    refreshStrips();
                }
                else
                    change ([slot] (MixFxSetup& n) { n.effect.slots = { slot }; });

                later();
            }
        });

        addToggle (2, 190, "Type + settings", "Per song (not act)", mixer.hasSongFx (index), [this, index, later] (bool on)
        {
            if (on)     mixer.setSongFx (index, mixer.effectNow (index));
            else        mixer.clearSongFx (index);

            note = on ? "This effect's own settings now belong to the song that is loaded. Set them, then press 'Keep these sounds for this song' on the Songs tab. Another song puts the act's back."
                      : "This effect is back to the act's own. Press 'Keep these sounds for this song' on the Songs tab if the song's file should forget its own too.";
            noteTicks = 0;
            later();
        });

        for (const bool asDefault : { false, true })
            addButton (2, asDefault ? 130 : 140, asDefault ? "Save as default" : "Save to this song", [this, index, asDefault, later]
            {
                note = onKeepEffect != nullptr ? onKeepEffect (index, asDefault) : juce::String();
                noteTicks = 0;
                later();
            });

        addButton (2, 200, "Back to default for this song", [this, index, later]
        {
            note = onDropEffect != nullptr ? onDropEffect (index) : juce::String();
            noteTicks = 0;
            later();
        });

        for (int m = 0; m < numMixMonitors; ++m)
            addSend (0, 140, "To mon " + juce::String (m + 1), f.monDb[(size_t) m], [change, m] (float v) { change ([v, m] (MixFxSetup& n) { n.monDb[(size_t) m] = v; }); });

        for (int m = 0; m < firstSpareFill; ++m)
            if (! now.output[(size_t) (firstFillOutput + m)].follow)
                addSend (0, 140, "To fill " + juce::String (m + 1), f.fillDb[(size_t) m], [change, m] (float v) { change ([v, m] (MixFxSetup& n) { n.fillDb[(size_t) m] = v; }); });

        // The EQ on what goes into the effect (Tom, 27 Nov 2026): the low and high cuts above do the
        // filtering, these shape what the reverb or delay is fed.
        const auto eqNow = [&f] (const char* id, float fallback) { return f.eq.slots.empty() ? fallback : f.eq.slots[0].param (id, fallback); };
        const auto eqSet = [change] (const char* id)
        {
            return [change, id] (float v)
            {
                change ([v, id] (MixFxSetup& n)
                {
                    if (n.eq.slots.empty())
                    {
                        fx::SlotModel slot;
                        slot.type = "mixeq";
                        slot.on = true;
                        n.eq.slots = { slot };
                    }

                    n.eq.slots[0].setParam (id, v);
                });
            };
        };

        addSlider (1, 130, "Send EQ: LS", -15.0, 15.0, 0.1, " dB", eqNow ("lsg", 0.0f), 0.0, eqSet ("lsg"));
        addSlider (1, 130, "A Freq", 150.0, 3000.0, 1.0, " Hz", eqNow ("b2f", 800.0f), 800.0, eqSet ("b2f"))->setSkewFactorFromMidPoint (700.0);
        addSlider (1, 130, "A Gain", -15.0, 15.0, 0.1, " dB", eqNow ("b2g", 0.0f), 0.0, eqSet ("b2g"));
        addSlider (1, 130, "B Freq", 500.0, 8000.0, 1.0, " Hz", eqNow ("b3f", 2500.0f), 2500.0, eqSet ("b3f"))->setSkewFactorFromMidPoint (2500.0);
        addSlider (1, 130, "B Gain", -15.0, 15.0, 0.1, " dB", eqNow ("b3g", 0.0f), 0.0, eqSet ("b3g"));
        addSlider (1, 130, "HS", -15.0, 15.0, 0.1, " dB", eqNow ("hsg", 0.0f), 0.0, eqSet ("hsg"));
    }
    else
    {
        const auto& o = now.output[(size_t) index];
        detailTitle.setText (mixOutputName (index) + " output" + (index == 0 || (isFillOutput (index) && ! isEarsOutput (index)) ? "   (venue preset)" : "   (monitor preset)"),
                             juce::dontSendNotification);

        const auto change = [this, index] (std::function<void (MixOutputSetup&)> edit)
        {
            auto next = mixer.setup().output[(size_t) index];
            edit (next);
            mixer.setOutput (index, next);
            refreshStrips();
        };

        if (index > 0)
            addText (0, 110, "Name", o.name, [change] (juce::String t) { change ([&t] (MixOutputSetup& n) { n.name = t; }); });

        returns[0].second = "None";
        if (isEarsOutput (index) && mixer.mainLocked())
        {
            // Each in-ears output is locked to its own in-ear socket: nothing to choose.
            addCombo (0, 200, "Output", { { 1, "IEM " + juce::String (index - firstEarsOutput + 1) + " L + R (always on)" } }, 1, [] (int) {});
        }
        else if (mixer.mainLocked())
        {
            // The rig's four XLR sockets (Tom, 9 Dec 2026), kept with the venue: the main mix on Out 1 + 2 or on one socket (mono there);
            // a monitor or a fill on any socket the main mix is not on, or on none. Ids: 1 to 4 the sockets, 5 = Out 1 + 2 or None.
            const int otherId = numRigSockets + 1;
            std::vector<std::pair<int, juce::String>> choices { { otherId, index == 0 ? juce::String ("Out 1 + 2") : juce::String ("None") } };
            for (int r = 0; r < numRigSockets; ++r)
                if (index == 0 || ! mixer.mainHoldsRigSocket (r))
                    choices.push_back ({ r + 1, outputSocketName (r) });
            const int socket = mixer.outputSocket (index);
            const int noneId = otherId + 1;         // the main mix on no socket (Tom, 18 Dec 2026: direct outs only)
            if (index == 0)
                choices.push_back ({ noneId, "None (direct outs only)" });
            addCombo (0, 200, "Output", choices, index == 0 && socket < 0 ? noneId : socket < 0 || (index == 0 && mixer.outputPair (0)) ? otherId : socket + 1,
                      [this, index, later, otherId, noneId] (int id)
                      {
                          if (id == noneId) mixer.setMainNoSocket(); else mixer.setRigSocket (index, id == otherId ? -1 : id - 1);
                          refreshStrips(); later();
                      });
        }
        else
        {
            const int socket = mixer.outputSocket (index);
            addCombo (0, 200, "Output", returns, socket >= 0 ? socket + 1 : noneId,
                      [change] (int id) { change ([id] (MixOutputSetup& n) { n.firstReturn = id == noneId ? -1 : id - 1; }); });
            if (! isEarsOutput (index))
                addToggle (0, 90, "Pair", "Stereo", o.pair, [change] (bool on) { change ([on] (MixOutputSetup& n) { n.pair = on; }); });
        }
        if (index == 0 ? mixer.outputPair (0) : (! mixer.mainLocked() && ! isEarsOutput (index)))       // on one socket of the rig the main mix is one signal anyway
            addToggle (0, 80, "Width", "Mono", o.mono, [change] (bool on) { change ([on] (MixOutputSetup& n) { n.mono = on; }); });

        if (isMonitorOutput (index))
        {
            // Feed (Tom, 14 Dec 2026: one wedge for a duo): its own sends, or the main mix's balance with this monitor's own EQ and level.
            addCombo (0, 130, "Feed", { { 2, "Own sends" }, { 1, "Main mix" } }, o.follow ? 1 : 2,
                      [change, later] (int id) { change ([id] (MixOutputSetup& n) { n.follow = id == 1; }); later(); });
            addToggle (0, 90, "Sends", "Pre-fader", o.preFader, [change] (bool on) { change ([on] (MixOutputSetup& n) { n.preFader = on; }); });
            addCombo (0, 120, "Tap", { { 1, "Pre all" }, { 2, "Post EQ" }, { 3, "Post comp" } }, (int) o.tap + 1,
                      [change] (int id) { change ([id] (MixOutputSetup& n) { n.tap = (TapPoint) juce::jlimit (0, 2, id - 1); }); });
            // The old switch, for an interface without in-ear sockets of its own (the CQ); with this monitor's in-ears output live it is a wedge.
            if (! mixer.mainLocked() && ! mixer.earsLive (index - 1))
                addToggle (2, 90, "Type", "IEM", o.inEars, [change, later] (bool on) { change ([on] (MixOutputSetup& n) { setMonitorInEars (n, on); }); later(); });
            // The board's MON knob (Tom, 11 Dec 2026): with this monitor's in-ears live, the knob can turn them in place of the wedge.
            else if (mixer.earsLive (index - 1))
                addToggle (2, 90, "Knob", "IEM", o.knobEars, [change] (bool on) { change ([on] (MixOutputSetup& n) { n.knobEars = on; }); });

            // Its in-ear channel(s): on and off from here, because an in-ear channel that is off is not drawn.
            for (int c = 0; c < numMixChannels; ++c)
                if (now.channel[(size_t) c].iem == index && (mixer.outputInEars (index) || mixer.earsLive (index - 1)))
                    addToggle (2, 170, "IEM ch " + juce::String (c + 1), now.channel[(size_t) c].name, now.channel[(size_t) c].on, [this, c, later] (bool on)
                    {
                        auto ch = mixer.setup().channel[(size_t) c];
                        ch.on = on;
                        mixer.setChannel (c, ch);
                        later();
                    });
        }

        if (isFillOutput (index) && ! isEarsOutput (index))
        {
            addCombo (0, 130, "Feed", { { 1, "Main mix" }, { 2, "Own sends" } }, o.follow ? 1 : 2,
                      [change, later] (int id) { change ([id] (MixOutputSetup& n) { n.follow = id == 1; }); later(); });
            if (! o.follow)
                addToggle (0, 90, "Sends", "Pre-fader", o.preFader, [change] (bool on) { change ([on] (MixOutputSetup& n) { n.preFader = on; }); });
        }

        std::vector<std::pair<int, juce::String>> names;
        const auto list = mixer.presetNames (Mixer::Preset::output);
        for (int i = 0; i < list.size(); ++i)
            names.push_back ({ i + 1, list[i] });

        outputPresetBox = addCombo (1, 220, "Output preset", names, 0, nullptr);
        outputPresetBox->setEditableText (true);
        addButton (1, 60, "Load", [this, index, later]
        {
            const auto name = outputPresetBox != nullptr ? outputPresetBox->getText().trim() : juce::String();
            const auto error = name.isEmpty() ? juce::String ("Choose an output preset in the list first.") : mixer.loadOutput (index, name);
            note = error.isNotEmpty() ? error : "Output preset '" + name + "' loaded into the " + mixOutputName (index).toLowerCase() + " output.";
            noteTicks = 0;
            later();
        });
        addButton (1, 60, "Save", [this, index, later]
        {
            const auto name = outputPresetBox != nullptr ? outputPresetBox->getText().trim() : juce::String();
            const auto error = name.isEmpty() ? juce::String ("Type a name in the box first.") : mixer.saveOutput (index, name);
            note = error.isNotEmpty() ? error : "This output's processing is saved as '" + name + "'.";
            noteTicks = 0;
            later();
        });
    }

    finishDetail();
}

void MixerPanel::finishDetail()
{
    const auto& s = strips[(size_t) chosen];
    const auto chain = currentChain();

    // ---- the chain down the left of the page, in the order the sound meets it ----
    rail.clear();
    const auto blocks = [&]
    {
        for (int b = 0; b < (int) chain.slots.size(); ++b)
            rail.push_back ({ blockName (chain.slots[(size_t) b].type), 0, b });
    };

    if (s.kind == Kind::channel)
    {
        const bool iem = mixer.setup().channel[(size_t) s.index].iem > 0;
        rail.push_back ({ "Input", 0b101, -1 });
        // The blocks in the order the sound meets them (a channel can be rearranged on the board screen, 3 Dec 2026).
        for (const int k : mixer.setup().channel[(size_t) s.index].order)
            if (k >= 0 && k < (int) chain.slots.size())
                rail.push_back ({ blockName (chain.slots[(size_t) k].type), 0, k });
        if (! iem)                  // an in-ear channel's only send is its fader
            rail.push_back ({ "Sends", 0b010, -1 });
    }
    else if (s.kind == Kind::fx)
    {
        // In the order the sound meets them (Tom, 7 Dec 2026): the EQ on what goes in, the effect, then its levels.
        rail.push_back ({ "Send EQ", 0b010, -1 });
        if (! chain.slots.empty())
            rail.push_back ({ blockName (chain.slots[0].type), 0, 0 });
        rail.push_back ({ "Levels", 0b101, -1 });
    }
    else
    {
        // The order an output's blocks run in (Mixer.h, outputRunOrder). The notch filters are shown only while a
        // venue saved with them still has them switched on: the EQ does their job now.
        if ((int) chain.slots.size() == numOutBlocks)
        {
            for (const int k : outputRunOrder)
                if ((k != outNotches || chain.slots[(size_t) k].on) && (k != outInflate || s.index == 0 || chain.slots[(size_t) k].on))
                    rail.push_back ({ blockName (chain.slots[(size_t) k].type), 0, k });
        }
        else
            blocks();
        rail.push_back ({ "Output", 0b111, -1 });
    }

    if (wantBlock >= 0)
        for (size_t r = 0; r < rail.size(); ++r)
            if (rail[r].blockIndex == wantBlock)
                railPick = (int) r;

    if (followRail)
        railPick = railFor (lastRail);

    wantBlock = -1;
    followRail = false;
    railPick = juce::jlimit (0, (int) rail.size() - 1, railPick);

    railButtons.clear();
    for (int r = 0; r < (int) rail.size(); ++r)
    {
        const auto& item = rail[(size_t) r];
        const bool off = item.blockIndex >= 0 && s.kind != Kind::fx && ! chain.slots[(size_t) item.blockIndex].on;
        auto* button = railButtons.add (new juce::TextButton (item.name + (off ? " (off)" : "")));
        styleButton (*button);
        button->setToggleState (r == railPick, juce::dontSendNotification);
        button->setColour (juce::TextButton::textColourOffId, off ? style::textDim : style::textMain);
        button->onClick = [this, r] { showRail (r); };
        addChildComponent (button);
    }

    if (rail[(size_t) railPick].blockIndex >= 0)
    {
        block = rail[(size_t) railPick].blockIndex;
        rebuildGrid();
    }
    else
    {
        clearGrid();
        resized();
    }
}

void MixerPanel::clearGrid()
{
    if (eqView != nullptr)
        eqMoves += eqView->changesMade();

    eqView.reset();
    eqPointBox = nullptr;
    eqFreq = eqGain = eqQ = nullptr;
    eqDyn = {};
    eqFlat = nullptr;
    eqFlatArmed = 0;
    gridLabels.clear();
    gridControls.clear();
    blockOn.setVisible (false);
    blockHint.setText ({}, juce::dontSendNotification);
}

void MixerPanel::rebuildGrid()
{
    clearGrid();

    const auto chain = currentChain();
    const bool isFx = strips[(size_t) chosen].kind == Kind::fx;
    blockOn.setVisible (page == Page::channel && ! isFx && ! chain.slots.empty());

    if (block >= (int) chain.slots.size())
    {
        blockHint.setText ({}, juce::dontSendNotification);
        resized();
        return;
    }

    const auto& slot = chain.slots[(size_t) block];
    blockOn.setToggleState (slot.on, juce::dontSendNotification);
    blockHint.setText (blockWords (slot.type), juce::dontSendNotification);
    gridColumns = slot.type == "notches" ? 4 : 3;
    const int b = block;

    if (slot.type == "mixeq" && ! isFx)
    {
        buildEqCurve (slot, b);
        resized();          // the faders give the curve some of their height
        return;
    }

    for (const auto& info : paramsOf (slot.type))
    {
        auto* label = gridLabels.add (new juce::Label());
        small (*label, info.label, style::textMain);
        addAndMakeVisible (label);

        const auto id = info.id;
        const auto set = [this, b, id] (float v)
        {
            auto m = currentChain();

            if (b < (int) m.slots.size())
            {
                m.slots[(size_t) b].setParam (id, v);
                setCurrentChain (m);
            }
        };

        const float value = slot.param (info.id, info.def);

        if (info.kind == fx::ParamInfo::Kind::continuous)
        {
            auto* slider = new juce::Slider();
            gridControls.add (slider);
            styleBar (*slider);
            const auto range = info.max - info.min;
            slider->setRange (info.min, info.max, range > 2000.0f ? 1.0 : range > 20.0f ? 0.1 : range > 2.0f ? 0.05 : 0.005);
            if (info.unit == "Hz" && info.min > 0.0f)
                slider->setSkewFactorFromMidPoint (std::sqrt ((double) info.min * (double) info.max));
            slider->setTextValueSuffix (info.unit.empty() ? "" : " " + juce::String (info.unit));
            if (! info.minText.empty())     // a compressor's SC HPF reads "Off" fully down
                slider->textFromValueFunction = [info] (double v) { return v <= info.min + 0.5 ? juce::String (info.minText) : juce::String (v, 0) + " " + juce::String (info.unit); };
            slider->setDoubleClickReturnValue (true, info.def);
            slider->setValue (value, juce::dontSendNotification);
            slider->onValueChange = [slider, set] { set ((float) slider->getValue()); };
            addAndMakeVisible (slider);
        }
        else if (info.kind == fx::ParamInfo::Kind::choice)
        {
            auto* box = new juce::ComboBox();
            gridControls.add (box);
            style::combo (*box);
            for (size_t k = 0; k < info.choices.size(); ++k)
                box->addItem (info.choices[k], (int) k + 1);
            box->setSelectedId (juce::roundToInt (value) + 1, juce::dontSendNotification);
            box->onChange = [box, set] { set ((float) (box->getSelectedId() - 1)); };
            addAndMakeVisible (box);
        }
        else
        {
            auto* t = new juce::ToggleButton ("On");
            gridControls.add (t);
            t->setColour (juce::ToggleButton::textColourId, style::textMain);
            t->setToggleState (value >= 0.5f, juce::dontSendNotification);
            t->onClick = [t, set] { set (t->getToggleState() ? 1.0f : 0.0f); };
            addAndMakeVisible (t);
        }
    }

    // A channel's own compressor can take another channel as its key (Tom, 4 Dec 2026; docs/mixer.md, "The compressor's key").
    if (slot.type == "mixcomp" && strips[(size_t) chosen].kind == Kind::channel)
    {
        const int c = strips[(size_t) chosen].index;
        auto* label = gridLabels.add (new juce::Label());
        small (*label, "Key", style::textMain);
        addAndMakeVisible (label);

        auto* box = new juce::ComboBox();
        gridControls.add (box);
        style::combo (*box);
        box->addItem ("Off", 1);
        for (int k = 0; k < numMixChannels; ++k)
            if (k != c)
                box->addItem (juce::String (k + 1) + " " + mixer.setup().channel[(size_t) k].name, k + 2);
        box->setSelectedId (mixer.setup().channel[(size_t) c].compKey + 2, juce::dontSendNotification);
        box->onChange = [this, box, c]
        {
            auto ch = mixer.setup().channel[(size_t) c];
            ch.compKey = box->getSelectedId() - 2;
            mixer.setChannel (c, ch);
        };
        addAndMakeVisible (box);
    }

    // A speaker delay is set by distance too (Tom, 29 Nov 2026): Dist in metres moves the ms, and the ms moves Dist.
    if (slot.type == "linedelay" && gridControls.size() == 1)
        if (auto* ms = dynamic_cast<juce::Slider*> (gridControls[0]))
        {
            auto* label = gridLabels.add (new juce::Label());
            small (*label, "Dist", style::textMain);
            addAndMakeVisible (label);

            auto* dist = new juce::Slider();
            gridControls.add (dist);
            styleBar (*dist);
            // A fill is held back a little more than the distance (fillLeadMs), so the band still leads.
            const bool fill = strips[(size_t) chosen].kind == Kind::output && isFillOutput (strips[(size_t) chosen].index);
            dist->setRange (0.0, speakerDistanceM ((float) ms->getMaximum(), fill), 0.1);
            dist->setTextValueSuffix (" m");
            dist->setDoubleClickReturnValue (true, 0.0);
            dist->setValue (speakerDistanceM ((float) ms->getValue(), fill), juce::dontSendNotification);
            dist->onValueChange = [ms, dist, fill] { ms->setValue (speakerDelayMs ((float) dist->getValue(), fill), juce::sendNotificationSync); };
            const auto oldChange = ms->onValueChange;
            ms->onValueChange = [ms, dist, oldChange, fill]
            {
                dist->setValue (speakerDistanceM ((float) ms->getValue(), fill), juce::dontSendNotification);
                if (oldChange != nullptr)
                    oldChange();
            };
            addAndMakeVisible (dist);
        }

    resized();
}

//==============================================================================
void MixerPanel::buildEqCurve (const fx::SlotModel& slot, int b)
{
    const auto& infos = paramsOf (slot.type);
    eqView = std::make_unique<EqCurveView>();
    eqView->setRate (engine.sampleRate());
    eqView->setDimmed (! slot.on);

    for (const auto& info : infos)
    {
        eqView->setRange (info.id, info.min, info.max);
        eqView->setValue (info.id, slot.param (info.id, info.def));
    }

    const auto write = [this, b] (const std::string& id, float v)
    {
        auto m = currentChain();

        if (b < (int) m.slots.size())
        {
            m.slots[(size_t) b].setParam (id, v);
            setCurrentChain (m);
        }
    };

    eqView->onChange = write;
    eqView->onPicked = [this] { syncEqSide(); };
    addAndMakeVisible (*eqView);

    const auto addRow = [this] (const juce::String& text, juce::Component* control)
    {
        auto* label = gridLabels.add (new juce::Label());
        small (*label, text, style::textMain);
        addAndMakeVisible (label);
        gridControls.add (control);
        addAndMakeVisible (control);
    };

    eqPointBox = new juce::ComboBox();
    style::combo (*eqPointBox);
    for (int i = 0; i < EqCurveView::numPoints; ++i)
        eqPointBox->addItem (EqCurveView::points()[(size_t) i].name, i + 1);
    eqPointBox->onChange = [this]
    {
        if (eqView != nullptr && eqPointBox != nullptr)
        {
            eqView->pick (eqPointBox->getSelectedId() - 1);
            syncEqSide();
        }
    };
    addRow ("Point", eqPointBox);

    // The picked point's own three settings. Which setting each slider writes changes with the point.
    const auto makeSlider = [this, write, addRow] (const juce::String& text, int which)
    {
        auto* slider = new juce::Slider();
        styleBar (*slider);
        slider->onValueChange = [this, slider, write, which]
        {
            if (eqView == nullptr)
                return;

            const auto& p = EqCurveView::points()[(size_t) eqView->picked()];
            const char* id = which == 0 ? p.f : which == 1 ? p.g : p.q;

            if (id != nullptr)
            {
                eqView->setValue (id, (float) slider->getValue());
                write (id, (float) slider->getValue());
                ++eqMoves;
            }
        };
        addRow (text, slider);
        return slider;
    };

    eqFreq = makeSlider ("Freq", 0);
    eqGain = makeSlider ("Gain", 1);
    eqQ = makeSlider ("Q", 2);

    // A bell's dynamics (second round, 18 Dec 2026, as on the phone and tablet page): Thresh and Range, and its own Att, Rel
    // and Ratio. Range at 0 is a plain band. Dimmed on the shelves and cuts, which have none.
    static const char* const dynWords[5] { "Thresh", "Range", "Att", "Rel", "Ratio" };
    for (int k = 0; k < 5; ++k)
    {
        auto* slider = new juce::Slider();
        styleBar (*slider);
        slider->onValueChange = [this, slider, write, k]
        {
            if (eqView == nullptr)
                return;

            const auto id = eqDynId (eqView->picked(), k);

            if (id.empty())
                return;

            eqView->setValue (id, (float) slider->getValue());
            eqView->repaint();
            write (id, (float) slider->getValue());
            ++eqMoves;

            if (k == 1)
                syncEqSide();       // Range on or off 0 brings Att, Rel and Ratio in or out
        };
        addRow (dynWords[k], slider);
        eqDyn[(size_t) k] = slider;
    }

    auto* rta = new juce::ComboBox();
    style::combo (*rta);
    rta->addItem ("Off", 1);
    rta->addItem ("Pre", 2);
    rta->addItem ("Post", 3);
    rta->setSelectedId (eqRta + 1, juce::dontSendNotification);
    rta->onChange = [this, rta] { eqRta = juce::jlimit (0, 2, rta->getSelectedId() - 1); };
    addRow ("RTA", rta);

    eqFlat = new juce::TextButton ("Flat");
    styleButton (*eqFlat);
    eqFlat->onClick = [this]
    {
        if (eqView == nullptr || eqFlat == nullptr)
            return;

        if (eqFlatArmed <= 0)
        {
            // A whole EQ is a lot to lose to one stray click: the second press does it.
            eqFlatArmed = 45;
            eqFlat->setButtonText ("Press again to flatten the EQ");
            return;
        }

        for (int i = 0; i < EqCurveView::numPoints; ++i)
            eqView->resetPoint (i);

        eqFlatArmed = 0;
        eqFlat->setButtonText ("Flat");
        syncEqSide();
    };
    addRow ({}, eqFlat);

    syncEqSide();
}

void MixerPanel::syncEqSide()
{
    if (eqView == nullptr || eqFreq == nullptr || eqGain == nullptr || eqQ == nullptr || eqPointBox == nullptr)
        return;

    const auto& p = EqCurveView::points()[(size_t) eqView->picked()];
    eqPointBox->setSelectedId (eqView->picked() + 1, juce::dontSendNotification);

    const auto setUp = [this] (juce::Slider& slider, const char* id, const juce::String& suffix)
    {
        slider.setEnabled (id != nullptr);
        slider.setAlpha (id != nullptr ? 1.0f : 0.35f);

        if (id == nullptr)
            return;

        for (const auto& info : paramsOf ("mixeq"))
            if (info.id == id)
            {
                const auto range = info.max - info.min;
                slider.setNormalisableRange (juce::NormalisableRange<double> (info.min, info.max, range > 2000.0f ? 1.0 : range > 20.0f ? 0.1 : 0.01));
                if (info.unit == "Hz" && info.min > 0.0f)
                    slider.setSkewFactorFromMidPoint (std::sqrt ((double) info.min * (double) info.max));
                slider.setTextValueSuffix (suffix);
                slider.setDoubleClickReturnValue (true, info.def);
            }

        slider.setValue (eqView->value (id), juce::dontSendNotification);
    };

    setUp (*eqFreq, p.f, " Hz");
    setUp (*eqGain, p.g, " dB");
    setUp (*eqQ, p.q, {});

    static const char* const dynSuffix[5] { " dB", " dB", " ms", " ms", " : 1" };
    const bool hasRange = eqView->value (eqDynId (eqView->picked(), 1)) != 0.0f;

    for (int k = 0; k < 5; ++k)
        if (auto* slider = eqDyn[(size_t) k])
        {
            const auto id = eqDynId (eqView->picked(), k);
            setUp (*slider, id.empty() ? nullptr : id.c_str(), dynSuffix[k]);

            if (k >= 2 && ! id.empty())         // a band's own Att, Rel and Ratio matter only once it has a Range
                slider->setAlpha (hasRange ? 1.0f : 0.45f);
        }
}

std::string MixerPanel::eqDynId (int point, int which)
{
    // Only the six bells have dynamics: their settings are b1thr, b1rng, b1atk, b1rel, b1rat ... (never renamed).
    static const char* const ends[5] { "thr", "rng", "atk", "rel", "rat" };
    const auto& p = EqCurveView::points()[(size_t) juce::jlimit (0, EqCurveView::numPoints - 1, point)];

    if (p.g == nullptr || p.q == nullptr || which < 0 || which > 4)
        return {};

    return std::string (p.g, 2) + ends[which];
}

//==============================================================================
void MixerPanel::timerCallback()
{
    mixer.tick();
    ++ticks;

    // A set-up saved from the phone, or a file put in the folder by hand, joins its list by
    // itself: looked for about once a second, never while a list is open under the mouse.
    if (ticks % 15 == 0)
    {
        bool stale = false, open = false;

        for (auto& p : presets)
        {
            const auto names = mixer.presetNames (p.kind);
            open = open || p.box.isPopupActive();
            stale = stale || names.size() != p.box.getNumItems();

            for (int i = 0; ! stale && i < names.size(); ++i)
                stale = p.box.getItemText (i) != names[i];
        }

        if (stale && ! open)
            refreshPresetBoxes();
    }

    const auto db = [] (float peak) { return peak > 1.0e-5f ? juce::Decibels::gainToDecibels (peak) : -100.0f; };

    for (auto& s : strips)
    {
        std::array<float, 2> peak { 0.0f, 0.0f };
        float down = 0.0f;

        if (s.kind == Kind::channel)        { peak[0] = peak[1] = mixer.takeChannelPeak (s.index); down = mixer.channelCompDb (s.index); }
        else if (s.kind == Kind::fx)        { peak[0] = peak[1] = mixer.takeFxPeak (s.index); }
        else
        {
            peak[0] = mixer.takeOutputPeak (s.index, 0);
            peak[1] = mixer.takeOutputPeak (s.index, 1);
            down = mixer.outputCompDb (s.index) + mixer.outputLimiterDb (s.index);
        }

        for (size_t side = 0; side < 2; ++side)
            s.shownDb[side] = juce::jmax (db (peak[side]), s.shownDb[side] - 2.0f);

        s.turnDownDb = std::abs (down);
    }

    repaint (stripsArea);

    // The live picture behind the EQ curve: asked for only while the curve is on screen, and the
    // mixer only ever copies the sound for it (Mixer::lookAt). It stops by itself when this stops asking.
    if (eqView != nullptr)
    {
        const auto& s = strips[(size_t) chosen];
        const auto what = s.kind == Kind::channel ? Mixer::Look::channel : Mixer::Look::output;

        if (eqRta != 0 && mixer.isOn() && isShowing() && eqView->isVisible() && page == Page::channel && s.kind != Kind::fx)
        {
            mixer.lookAt (what, s.index, eqRta == 1);
            const auto& slow = mixer.picture();                 // works both out; the quick one is read after it
            eqView->setPicture (slow, mixer.pictureQuick());
        }
        else
            eqView->setPicture ({});

        // The dynamic bands' moving line: how far each has moved just now (figures the EQ already keeps).
        std::array<float, 6> moved {};
        if (mixer.isOn() && isShowing() && eqView->isVisible() && page == Page::channel)
            mixer.eqDynamicDb (s.kind == Kind::channel ? 0 : s.kind == Kind::fx ? 2 : 1, s.index, moved);
        eqView->setMoved (moved);

        if (eqFlatArmed > 0 && --eqFlatArmed == 0 && eqFlat != nullptr)
            eqFlat->setButtonText ("Flat");
    }

    if (ticks % 3 == 0)
    {
        const auto l = mixer.load();
        juce::String status = mixer.isOn() ? "Mixing. " : "Off. ";
        status << "DSP " << juce::String (l.average * 100.0, 1) << "% (peak " << juce::String (l.busiest * 100.0, 1) << "%).  " << mixer.recorder().statusText();

        recordButton.setButtonText (mixer.recorder().isRecording() ? "Stop recording" : "Record");
        recordButton.setColour (juce::TextButton::buttonColourId, mixer.recorder().isRecording() ? style::red.withAlpha (0.7f) : style::panel);
        resetButton.setVisible (mixer.guardTripped());

        const auto warnings = mixer.warnings ([this] (int socket) { return socketNote (socket); });
        const float stray = mixer.takeStrayPeak();
        auto text = warnings.joinIntoString ("  ");
        if (stray > 0.001f)
            text << (text.isNotEmpty() ? "  " : "") << "A loop is playing that was recorded from a socket no channel listens to now: it is in the main mix at its own level, with no fader.";
        warningLabel.setText (text, juce::dontSendNotification);

        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        venueScreen.setText (nowMs - lastKnobMs < Mixer::browseTimeoutMs && lastKnobLine.isNotEmpty() ? lastKnobLine : engine.venueKnob().screen (nowMs), juce::dontSendNotification);

        if (++noteTicks > 60)
            note.clear();

        noteLabel.setText (note.isNotEmpty() ? note : status, juce::dontSendNotification);
        noteLabel.setColour (juce::Label::textColourId, note.isNotEmpty() ? style::textMain : style::textDim);

        if (onButton.getToggleState() != mixer.isOn())
            onButton.setToggleState (mixer.isOn(), juce::dontSendNotification);

        // The stars beside the preset names follow every change.
        static const char* const words[3] { "Act", "Venue / PA", "Monitors" };
        const bool changed[3] { mixer.actChanged(), mixer.venueChanged(), mixer.monitorsChanged() };
        for (int i = 0; i < 3; ++i)
        {
            presets[(size_t) i].label.setText (juce::String (words[i]) + (changed[i] ? " *" : ""), juce::dontSendNotification);
            presets[(size_t) i].label.setColour (juce::Label::textColourId, changed[i] ? style::amber : style::textMain);
        }
    }

    if (copiedTicks > 0 && --copiedTicks == 0)
        copyButton.setButtonText ("Copy mixer results");
}

//==============================================================================
void MixerPanel::paint (juce::Graphics& g)
{
    g.fillAll (style::background);

    for (int i = 0; i < numStrips; ++i)
    {
        const auto& s = strips[(size_t) i];

        if (s.area.isEmpty())
            continue;

        g.setColour (style::panel.brighter (0.05f));
        g.fillRoundedRectangle (s.area.toFloat(), 5.0f);

        // An in-ear channel: a teal frame, so it never reads as a main fader.
        if (s.kind == Kind::channel && mixer.setup().channel[(size_t) s.index].iem > 0)
        {
            g.setColour (iemColour.withAlpha (0.18f));
            g.fillRoundedRectangle (s.area.toFloat(), 5.0f);
            g.setColour (iemColour);
            g.drawRoundedRectangle (s.area.toFloat().reduced (0.5f), 5.0f, 1.0f);
        }

        // The picked strip, the one the nudges and arrow keys move.
        if (i == chosen && page == Page::faders)
        {
            g.setColour (style::green.withAlpha (0.9f));
            g.drawRoundedRectangle (s.area.toFloat().expanded (1.0f, 1.0f), 5.0f, 2.0f);
        }

        // The meter: one bar (two for an output), green to -12, amber to -3, red above; the amber bar from the top is how far the compressor and limiter turn down.
        const int bars = s.kind == Kind::output ? 2 : 1;
        const float barWidth = (float) (s.meter.getWidth() - 4) / (float) bars;

        for (int b = 0; b < bars; ++b)
        {
            const auto bar = juce::Rectangle<float> ((float) s.meter.getX() + (float) b * barWidth, (float) s.meter.getY(), barWidth - 1.0f, (float) s.meter.getHeight());
            g.setColour (style::background);
            g.fillRect (bar);
            const float dbNow = s.shownDb[(size_t) b];
            const float frac = juce::jlimit (0.0f, 1.0f, (dbNow + 60.0f) / 66.0f);
            g.setColour (dbNow > -3.0f ? style::red : dbNow > -12.0f ? style::amber : style::green);
            g.fillRect (bar.withTop (bar.getBottom() - bar.getHeight() * frac));
        }

        if (s.kind == Kind::channel)
        {
            // The level guide: with Trim right, loud playing peaks between the two marks
            // (-18 and -9 dB), which is where the compressors, tape and limiter are made to work.
            const auto y = [&s] (float dbAt) { return (float) s.meter.getBottom() - (float) s.meter.getHeight() * (dbAt + 60.0f) / 66.0f; };
            g.setColour (juce::Colours::white.withAlpha (0.22f));
            g.fillRect (juce::Rectangle<float> ((float) s.meter.getX(), y (-9.0f), (float) s.meter.getWidth() - 4.0f, y (-18.0f) - y (-9.0f)));
            g.setColour (juce::Colours::white.withAlpha (0.7f));
            g.fillRect ((float) s.meter.getX(), y (-9.0f), (float) s.meter.getWidth() - 4.0f, 1.0f);
            g.fillRect ((float) s.meter.getX(), y (-18.0f), (float) s.meter.getWidth() - 4.0f, 1.0f);
        }

        if (s.kind != Kind::fx)
        {
            const auto bar = juce::Rectangle<float> ((float) s.meter.getRight() - 3.0f, (float) s.meter.getY(), 3.0f, (float) s.meter.getHeight());
            g.setColour (style::background);
            g.fillRect (bar);
            g.setColour (style::amber);
            g.fillRect (bar.withHeight (bar.getHeight() * juce::jlimit (0.0f, 1.0f, s.turnDownDb / 20.0f)));
        }
    }
}

void MixerPanel::resized()
{
    auto area = getLocalBounds().reduced (0, 4);

    auto top = area.removeFromTop (26);
    onButton.setBounds (top.removeFromLeft (280));
    copyButton.setBounds (top.removeFromRight (140));
    top.removeFromRight (6);
    folderButton.setBounds (top.removeFromRight (140));
    top.removeFromRight (6);
    recordFolderButton.setBounds (top.removeFromRight (120));
    top.removeFromRight (6);
    recordButton.setBounds (top.removeFromRight (110));

    area.removeFromTop (4);
    auto row = area.removeFromTop (26);
    const int each = (row.getWidth() - 16) / 3;

    for (auto& p : presets)
    {
        auto r = row.removeFromLeft (each);
        row.removeFromLeft (8);
        p.label.setBounds (r.removeFromLeft (86));
        p.save.setBounds (r.removeFromRight (48));
        r.removeFromRight (4);
        p.load.setBounds (r.removeFromRight (48));
        r.removeFromRight (4);
        p.box.setBounds (r);
    }

    area.removeFromTop (4);
    row = area.removeFromTop (26);
    venueKnobLabel.setBounds (row.removeFromLeft (140));
    turnLeft.setBounds (row.removeFromLeft (78));
    row.removeFromLeft (4);
    turnRight.setBounds (row.removeFromLeft (84));
    row.removeFromLeft (4);
    push.setBounds (row.removeFromLeft (56));
    row.removeFromLeft (4);
    hold.setBounds (row.removeFromLeft (56));
    row.removeFromLeft (8);
    lockButton.setBounds (row.removeFromLeft (56));
    row.removeFromLeft (8);
    venueScreen.setBounds (row);

    area.removeFromTop (2);
    noteLabel.setBounds (area.removeFromTop (18));
    auto warn = area.removeFromTop (30);
    resetButton.setBounds (warn.removeFromRight (70).reduced (0, 3));
    warningLabel.setBounds (warn);
    area.removeFromTop (4);

    // ---- what each page shows ----
    const bool faders = page == Page::faders;
    const bool hasRail = ! rail.empty() && railPick < (int) rail.size();
    const int rows = faders || ! hasRail ? 0 : rail[(size_t) railPick].rows;

    for (auto& b : bankButtons)     b.setVisible (faders);
    for (auto& b : nudgeButtons)    b.setVisible (faders);
    for (auto* b : { &backButton, &prevButton, &nextButton })
        b->setVisible (! faders);
    detailTitle.setVisible (! faders);
    blockHint.setVisible (! faders);

    for (auto& f : fields)
    {
        const bool show = (rows & (1 << f.row)) != 0;
        f.label->setVisible (show);
        f.control->setVisible (show);
    }

    for (auto* b : railButtons)     b->setVisible (! faders);
    for (auto* c : gridLabels)      c->setVisible (! faders);
    for (auto* c : gridControls)    c->setVisible (! faders);
    if (eqView != nullptr)          eqView->setVisible (! faders);
    if (faders)                     blockOn.setVisible (false);

    for (int i = 0; i < numStrips; ++i)
    {
        auto& s = strips[(size_t) i];
        const bool show = stripShown (s) && (faders ? bankOf (s) == bank : i == chosen);
        for (auto* c : std::initializer_list<juce::Component*> { &s.select, &s.fader, &s.mute })
            c->setVisible (show);
        s.open.setVisible (show && faders);
        s.area = {};
    }

    if (faders)
        layoutFaders (area);
    else
        layoutPage (area);
}

void MixerPanel::layoutStrip (Strip& s, juce::Rectangle<int> a, bool withOpen)
{
    s.area = a;
    auto r = a.reduced (4, 4);
    s.select.setBounds (r.removeFromTop (30));

    if (withOpen)
    {
        s.open.setBounds (r.removeFromBottom (30));
        r.removeFromBottom (4);
    }

    s.mute.setBounds (r.removeFromBottom (28));
    r.removeFromTop (4);
    r.removeFromBottom (4);
    s.meter = r.removeFromRight (16).withTrimmedBottom (18);
    s.fader.setBounds (r);
}

void MixerPanel::layoutFaders (juce::Rectangle<int> area)
{
    auto tabs = area.removeFromTop (34);

    for (int b = 0; b < 3; ++b)
    {
        bankButtons[(size_t) b].setBounds (tabs.removeFromLeft (140).reduced (0, 1));
        bankButtons[(size_t) b].setToggleState (b == bank, juce::dontSendNotification);
        tabs.removeFromLeft (6);
    }

    tabs.removeFromLeft (30);
    for (auto& n : nudgeButtons)
    {
        n.setBounds (tabs.removeFromLeft (60).reduced (0, 1));
        tabs.removeFromLeft (4);
    }

    area.removeFromTop (8);
    stripsArea = area;

    // The fullest bank sets the width, so a fader is the same size on every tab (Tom, 28 Nov 2026).
    std::array<int, 3> counts {};
    for (const auto& s : strips)
        if (stripShown (s))
            ++counts[(size_t) bankOf (s)];

    const int most = juce::jmax (1, counts[0], counts[1], counts[2]);
    const int width = juce::jmin (150, area.getWidth() / most);

    for (auto& s : strips)
        if (s.select.isVisible())
            layoutStrip (s, area.removeFromLeft (width).reduced (3, 0), true);
}

void MixerPanel::layoutPage (juce::Rectangle<int> area)
{
    auto top = area.removeFromTop (34);
    backButton.setBounds (top.removeFromLeft (110).reduced (0, 1));
    top.removeFromLeft (8);
    prevButton.setBounds (top.removeFromLeft (44).reduced (0, 1));
    top.removeFromLeft (4);
    nextButton.setBounds (top.removeFromLeft (44).reduced (0, 1));
    top.removeFromLeft (12);
    detailTitle.setBounds (top);
    area.removeFromTop (8);
    stripsArea = area;

    // Down the left: the chain, top to bottom.
    auto railColumn = area.removeFromLeft (170);
    area.removeFromLeft (12);
    const int buttonHeight = juce::jlimit (28, 46, railColumn.getHeight() / juce::jmax (1, railButtons.size()));
    for (auto* b : railButtons)
        b->setBounds (railColumn.removeFromTop (buttonHeight).withTrimmedBottom (5));

    // On the right: this strip's own fader, mute and meter.
    auto stripColumn = area.removeFromRight (130);
    area.removeFromRight (12);
    layoutStrip (strips[(size_t) chosen], stripColumn, false);

    detailArea = area;
    layoutDetail();
}

void MixerPanel::layoutDetail()
{
    auto area = detailArea;

    if (area.isEmpty() || rail.empty())
        return;

    const auto& item = rail[(size_t) juce::jlimit (0, (int) rail.size() - 1, railPick)];

    if (item.blockIndex < 0)
    {
        // A group of the strip's own settings, a size bigger than the one-page tab had them, wrapping as they fill a line.
        constexpr int lineHeight = 62;
        int x = area.getX(), y = area.getY();

        for (int r = 0; r < 3; ++r)
        {
            if ((item.rows & (1 << r)) == 0)
                continue;

            bool any = false;
            for (auto& f : fields)
                if (f.row == r)
                {
                    const int w = juce::jmin (area.getWidth(), f.width * 5 / 4);
                    if (x > area.getX() && x + w > area.getRight())
                    {
                        x = area.getX();
                        y += lineHeight;
                    }

                    juce::Rectangle<int> cell (x, y, w, lineHeight - 10);
                    f.label->setBounds (cell.removeFromTop (18));
                    f.control->setBounds (cell.reduced (0, 2));
                    x += w + 12;
                    any = true;
                }

            if (any)
            {
                x = area.getX();
                y += lineHeight + 6;
            }
        }

        return;
    }

    auto onRow = area.removeFromTop (30);
    if (blockOn.isVisible())
        blockOn.setBounds (onRow.removeFromLeft (130));
    blockHint.setBounds (onRow);
    area.removeFromTop (6);

    if (eqView != nullptr)
    {
        // The curve takes the room, the picked point's settings go in one column on its right.
        auto side = area.removeFromRight (juce::jmin (280, area.getWidth() / 3));
        area.removeFromRight (10);
        eqView->setBounds (area);
        const int rowHeight = juce::jlimit (24, 38, side.getHeight() / juce::jmax (1, gridControls.size()));

        for (int i = 0; i < gridControls.size(); ++i)
        {
            auto cell = side.removeFromTop (rowHeight).withTrimmedBottom (4);
            gridLabels[i]->setBounds (cell.removeFromLeft (46));
            gridControls[i]->setBounds (cell);
        }

        return;
    }

    // A block's own settings: two columns of big sliders (three for the notches' many).
    const int columns = gridColumns == 4 ? 3 : 2;
    const int cellWidth = area.getWidth() / columns;
    const int rowsNeeded = (gridControls.size() + columns - 1) / columns;
    const int rowHeight = juce::jlimit (24, 40, area.getHeight() / juce::jmax (1, rowsNeeded));
    const int labelWidth = columns == 3 ? 110 : 140;

    for (int i = 0; i < gridControls.size(); ++i)
    {
        juce::Rectangle<int> cell (area.getX() + (i % columns) * cellWidth, area.getY() + (i / columns) * rowHeight, cellWidth - 14, rowHeight - 6);
        gridLabels[i]->setBounds (cell.removeFromLeft (labelWidth));
        gridControls[i]->setBounds (cell);
    }
}

} // namespace gigrig
