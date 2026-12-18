#include "AudioPanel.h"
#include "InputPatch.h"
#include "DeviceReport.h"

namespace gigrig
{

namespace
{
    constexpr int timerHz = 20;
    constexpr int startLooks = timerHz * 20;        // twenty seconds of looking for the interface after a start (Linux)
    constexpr int laterLooks = timerHz * 2;         // after those: one look every two seconds for as long as nothing is open
    constexpr int noDeviceId = 1;          // ComboBox ids start at 1; the first entry is "audio off"
    constexpr int usbStereoMask = 0b00110000;
    constexpr double targetMs = 10.0;

    const std::vector<int> sweepSizes { 8, 16, 32, 64, 128, 256 };

    void styleBox (juce::ComboBox& box)
    {
        box.setColour (juce::ComboBox::backgroundColourId, style::panel);
        box.setColour (juce::ComboBox::textColourId, style::textMain);
        box.setColour (juce::ComboBox::outlineColourId, style::textDim.withAlpha (0.4f));
    }

    juce::String oneDecimal (double value)     { return juce::String (value, 1); }

    // The last device, rate and buffer chosen, so that a start-up (on the rig, after every
    // boot) opens audio the same way. Plain text, one "key=value" per line.
    struct SavedAudio
    {
        DeviceChoice choice;
        double rate = 0.0;
        int buffer = 0;
    };

    juce::File savedAudioFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("GigRig").getChildFile ("audio-settings.txt");
    }

    SavedAudio loadSavedAudio()
    {
        SavedAudio saved;
        juce::StringArray lines;
        lines.addLines (savedAudioFile().loadFileAsString());

        for (const auto& line : lines)
        {
            const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim();
            const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();

            if (key == "type")        saved.choice.typeName = value;
            else if (key == "device") saved.choice.deviceName = value;
            else if (key == "rate")   saved.rate = value.getDoubleValue();
            else if (key == "buffer") saved.buffer = value.getIntValue();
        }

        return saved;
    }

    void saveAudio (const DeviceChoice& choice, double rate, int buffer)
    {
        const auto file = savedAudioFile();
        file.getParentDirectory().createDirectory();
        file.replaceWithText ("type=" + choice.typeName + "\ndevice=" + choice.deviceName
                                + "\nrate=" + juce::String (rate, 0) + "\nbuffer=" + juce::String (buffer) + "\n");
    }

    /** The buffer a device opens at when none was asked for by hand: the one remembered, and on the rig (Linux), with
        nothing remembered, 128 rather than the driver's own 512 (Tom, 9 Dec 2026: the W1 came up at 512 by itself). */
    int rememberedBuffer()
    {
        const auto saved = loadSavedAudio().buffer;
       #if JUCE_LINUX
        return saved > 0 ? saved : 128;
       #else
        return saved;
       #endif
    }

    juce::String rateText (double rate)
    {
        return juce::roundToInt (rate) % 1000 == 0 ? juce::String (rate / 1000.0, 0) + " kHz" : juce::String (rate / 1000.0, 1) + " kHz";
    }
}

AudioPanel::AudioPanel (AudioEngine& e)
    : engine (e)
{
    style::body (deviceLabel, "Audio device");
    style::body (rateLabel, "Rate");
    style::body (bufferLabel, "Buffer");
    style::body (pingLabel, "Send the ping to");
    style::body (playLabel, "Play-through");
    style::body (toneLabel, "Test tone on return");
    style::body (dropoutLabel, {});
    style::body (glitchLabel, {});
    style::body (inputsLabel, "Inputs");
    style::body (returnsLabel, "Returns");
    inputsLabel.setColour (juce::Label::textColourId, style::textDim);
    returnsLabel.setColour (juce::Label::textColourId, style::textDim);

    for (auto* box : { &deviceBox, &rateBox, &bufferBox, &pingBox, &playBox })
        styleBox (*box);

    pingBox.addItem ("The CQ's USB stereo channel (returns 5 and 6)", 1);

    for (int r = 0; r < numReturns; ++r)
        pingBox.addItem (returnName (r), 2 + r);

    pingBox.addItem ("All eight returns", 2 + numReturns);
    pingBox.setSelectedId (1, juce::dontSendNotification);

    pingBox.onChange = [this]
    {
        const auto id = pingBox.getSelectedId();
        // The first entry is the CQ's USB stereo channel on the CQ, and every output on any other interface (the engine's own choice there).
        engine.setPingReturns (id == 1 ? usbStereoMask : id == 2 + numReturns ? 0xff : 1 << (id - 2));
        engine.setPingReturnsOnAnyDevice (id != 1);
    };

    playBox.addItem ("Off", 1);
    playBox.addItem ("Each input to its own return (input 1 to return 1, and so on)", 2);
    playBox.addItem ("Inputs 1 to 10 mixed to the CQ's USB stereo channel", 3);
    playBox.setSelectedId (1, juce::dontSendNotification);

    playBox.onChange = [this]
    {
        engine.setPlayThrough ((PlayThrough) (playBox.getSelectedId() - 1));
        engine.resetDropoutStats();
    };

    deviceBox.onChange = [this]
    {
        const auto index = deviceBox.getSelectedId() - noDeviceId - 1;

        if (index >= 0 && index < choices.size())
        {
            // Picked by hand: at the buffer remembered, not the driver's own (512 on Linux), and its own only if it will not take that.
            startLooksLeft = 0;
            keepLooking = false;
            const auto picked = choices[index];
            const int buffer = rememberedBuffer();
            openDevice (picked, buffer);

            if (! engine.isOpen() && buffer > 0)
                openDevice (picked, 0);
        }
        else
        {
            startLooksLeft = 0;
            keepLooking = false;        // "None (audio off)" picked by hand stays off
            reconnect.arm (false);
            engine.close();
            syncToEngine();
        }
    };

    engine.reconnectReport = [this] { return reconnect.text(); };

    // The emergency rate switch (Tom's idea, 12 Dec 2026; docs/linux-setup.md, "Switching the sample rate"): his standard
    // 96 kHz / 64 or the fallback 48 kHz / 32, remembered like a choice in the Rate box. If the interface will not take the
    // new rate it goes back to the one it had.
    engine.switchRate = [this] (double rate) -> juce::String
    {
        if (const auto why = engine.rateSwitchRefusal(); why.isNotEmpty())
            return why;

        const auto choice = engine.currentChoice();
        const auto oldRate = engine.sampleRate();
        const auto oldBuffer = engine.bufferSize();
        startLooksLeft = 0;
        openDevice (choice, AudioEngine::standardBufferFor (rate), rate);

        if (engine.isOpen() && juce::approximatelyEqual (engine.sampleRate(), rate))
            return {};

        const auto why = engine.lastError();
        openDevice (choice, oldBuffer, oldRate);
        return "The interface would not open at " + rateText (rate) + (why.isNotEmpty() ? " (" + why + ")" : juce::String())
             + (engine.isOpen() ? ", so it is back at " + rateText (engine.sampleRate()) + "." : ", and did not open again. Choose it in Audio device.");
    };

    rateButton.setTooltip ("Switches between 96 kHz / 64 (the standard) and 48 kHz / 32 (the fallback). Loops are cleared.");
    rateButton.onClick = [this]
    {
        const auto error = engine.switchRate (engine.sampleRate() > 60000.0 ? 48000.0 : 96000.0);
        syncToEngine();
        if (error.isNotEmpty())
            verdict.set (StatusRow::Tone::bad, "RATE", "The rate was not switched.", error);
    };

    layoutButton.setTooltip ("On: the Scarlett's sockets land where songs and acts expect them (In 1 electric, In 2 vocal ...). "
                             "Off: socket N is socket N, as before 12 December 2026.");
    layoutButton.setToggleState (engine.scarlettLayoutWanted(), juce::dontSendNotification);
    layoutButton.onClick = [this] { engine.setScarlettLayout (layoutButton.getToggleState()); syncToEngine(); };

    rateBox.setTooltip ("Sample rate. On Windows the interface's rate is set in its driver settings, so only that one shows here.");
    rateBox.onChange = [this]
    {
        const auto rate = (double) rateBox.getSelectedId();

        if (engine.isOpen() && rate > 0.0 && ! juce::approximatelyEqual (rate, engine.sampleRate()))
            openDevice (engine.currentChoice(), engine.bufferSize(), rate);
    };

    bufferBox.onChange = [this]
    {
        if (engine.isOpen() && bufferBox.getSelectedId() > 0 && bufferBox.getSelectedId() != engine.bufferSize())
            openDevice (engine.currentChoice(), bufferBox.getSelectedId());
    };

    panelButton.onClick   = [this] { engine.showControlPanel(); };
    measureButton.onClick = [this] { engine.measure ({}); };
    sweepButton.onClick   = [this] { engine.measure (sweepSizes); };
    resetButton.onClick   = [this] { engine.resetDropoutStats(); updateDropoutLine(); };

    // Two things to try against slow blocks on the rig computer (Linux only; docs/health-warning.md, "The speed switches").
    if (AudioEngine::speedSwitchesHere())
    {
        speedLabel.setText ("Try against DSP spikes:", juce::dontSendNotification);
        awakeButton.setToggleState (engine.keepAwakeOn(), juce::dontSendNotification);
        oneCoreButton.setToggleState (engine.oneCoreOn(), juce::dontSendNotification);
        awakeButton.setTooltip ("Keeps the processor's cores out of their deep sleep while the app runs. Uses a little more power. The count starts afresh.");
        oneCoreButton.setTooltip ("Keeps the sound work on one core, so it is never moved to a core that is asleep or busy. The count starts afresh.");

        awakeButton.onClick = [this]
        {
            engine.setKeepAwake (awakeButton.getToggleState());
            const auto trouble = engine.keepAwakeTrouble();
            speedLabel.setText (trouble.isEmpty() ? juce::String ("Try against DSP spikes:")
                                                  : "Keep awake was refused (" + trouble + "): run the install line again.", juce::dontSendNotification);
            updateDropoutLine();
        };

        oneCoreButton.onClick = [this] { engine.setOneCore (oneCoreButton.getToggleState()); updateDropoutLine(); };

        addAndMakeVisible (speedLabel);
        addAndMakeVisible (awakeButton);
        addAndMakeVisible (oneCoreButton);
    }

    glitchButton.setTooltip ("Sends a steady tone out to the mixer and counts every break in it as it comes back. "
                             "Play-through is silent while this is on.");
    glitchButton.setColour (juce::TextButton::buttonOnColourId, style::green.darker (0.3f));
    glitchButton.onClick  = [this] { engine.setGlitchCheck (! engine.glitchCheckOn()); updateGlitchLine(); };

    for (int r = 0; r < numReturns; ++r)
    {
        auto* button = toneButtons.add (new juce::TextButton (juce::String (r + 1)));
        button->setTooltip (returnName (r));
        button->setColour (juce::TextButton::buttonOnColourId, style::green.darker (0.3f));

        button->onClick = [this, r]
        {
            engine.setToneReturn (engine.toneReturnIndex() == r ? -1 : r);
        };

        addAndMakeVisible (button);
    }

    style::readOnlyEditor (resultsView);

    for (auto* c : std::initializer_list<juce::Component*> { &deviceLabel, &deviceBox, &rateLabel, &rateBox,
                                                             &bufferLabel, &bufferBox, &panelButton,
                                                             &verdict, &measureButton, &sweepButton, &pingLabel, &pingBox,
                                                             &playLabel, &playBox, &resetButton, &dropoutLabel,
                                                             &glitchButton, &glitchLabel, &rateButton, &layoutButton,
                                                             &toneLabel, &inputsLabel, &inputMeters, &returnsLabel,
                                                             &returnMeters, &resultsView })
        addAndMakeVisible (c);

    syncToEngine();
    startTimerHz (timerHz);
}

AudioPanel::~AudioPanel()
{
    stopTimer();
    engine.reconnectReport = nullptr;
    engine.switchRate = nullptr;
}

void AudioPanel::resized()
{
    auto area = getLocalBounds().reduced (0, 10);
    const auto row = [&area] { auto r = area.removeFromTop (30); area.removeFromTop (6); return r; };

    auto r = row();
    deviceLabel.setBounds (r.removeFromLeft (92));
    panelButton.setBounds (r.removeFromRight (120));
    r.removeFromRight (10);
    bufferBox.setBounds (r.removeFromRight (190));
    bufferLabel.setBounds (r.removeFromRight (52));
    r.removeFromRight (10);
    rateBox.setBounds (r.removeFromRight (100));
    rateLabel.setBounds (r.removeFromRight (42));
    r.removeFromRight (10);
    deviceBox.setBounds (r);

    verdict.setBounds (area.removeFromTop (68));
    area.removeFromTop (6);

    r = row();
    measureButton.setBounds (r.removeFromLeft (150));
    r.removeFromLeft (8);
    sweepButton.setBounds (r.removeFromLeft (240));
    r.removeFromLeft (14);
    pingLabel.setBounds (r.removeFromLeft (112));
    pingBox.setBounds (r);

    r = row();
    playLabel.setBounds (r.removeFromLeft (92));
    playBox.setBounds (r.removeFromLeft (juce::jmax (160, r.getWidth() - 92 - 14 - 128 - numReturns * 38)));
    r.removeFromLeft (14);
    toneLabel.setBounds (r.removeFromLeft (128));

    for (auto* button : toneButtons)
    {
        button->setBounds (r.removeFromLeft (34));
        r.removeFromLeft (4);
    }

    r = row();
    resetButton.setBounds (r.removeFromRight (120));
    r.removeFromRight (10);
    dropoutLabel.setBounds (r);

    if (awakeButton.isVisible() || AudioEngine::speedSwitchesHere())
    {
        r = row();
        awakeButton.setBounds (r.removeFromRight (220));
        r.removeFromRight (10);
        oneCoreButton.setBounds (r.removeFromRight (200));
        r.removeFromRight (10);
        speedLabel.setBounds (r);
    }

    r = row();
    glitchButton.setBounds (r.removeFromLeft (150));
    r.removeFromLeft (10);
    layoutButton.setBounds (r.removeFromRight (150));
    r.removeFromRight (10);
    rateButton.setBounds (r.removeFromRight (130));
    r.removeFromRight (10);
    glitchLabel.setBounds (r);

    auto meters = area.removeFromTop (64);
    area.removeFromTop (8);
    inputsLabel.setBounds (meters.removeFromLeft (52));
    auto returnsArea = meters.removeFromRight (meters.getWidth() / 3);
    returnsLabel.setBounds (returnsArea.removeFromLeft (64).translated (8, 0));
    returnMeters.setBounds (returnsArea);
    inputMeters.setBounds (meters);

    resultsView.setBounds (area);
}

void AudioPanel::refreshDevices (bool openCQ)
{
    choices = engine.listDevices();

    deviceBox.clear (juce::dontSendNotification);
    deviceBox.addItem ("None (audio off)", noDeviceId);

    for (int i = 0; i < choices.size(); ++i)
        deviceBox.addItem (choices[i].label(), noDeviceId + 1 + i);

    if (! engine.isOpen() && openCQ)
    {
        // The device chosen last time if it is here; otherwise the CQ, ASIO first
        // (the low-latency route on Windows).
        const auto saved = loadSavedAudio();
        const DeviceChoice* found = choices.contains (saved.choice) ? &choices.getReference (choices.indexOf (saved.choice)) : nullptr;

        if (found == nullptr)
            for (const auto& c : choices)
                if (looksLikeInterface (c.deviceName) && (found == nullptr || (c.typeName == "ASIO" && found->typeName != "ASIO")))
                    found = &c;

       #if JUCE_LINUX
        // On the rig the interface always wins over the computer's own sound (Tom, 9 Dec 2026: after a restart the W1 opened
        // its own headphone socket although the CQ was plugged in). A remembered device that is itself an interface stays.
        if (found != nullptr && ! looksLikeInterface (found->deviceName))
            for (const auto& c : choices)
                if (looksLikeInterface (c.deviceName))
                {
                    found = &c;
                    break;
                }

        // The interface can take a few seconds to show after a restart (the app that just closed still held it): keep looking.
        startLooksLeft = found != nullptr && looksLikeInterface (found->deviceName) ? 0 : startLooks;

        // And if it never shows in those seconds, the rig keeps looking while nothing is open (18 Dec 2026: the
        // W1 started without the Scarlett, Tom plugged its lead in again, and the app found it but left it closed until a restart).
        keepLooking = startLooksLeft > 0 && found == nullptr;
       #endif

        if (found != nullptr)
        {
            // Every driver type is asked for the remembered buffer. An ASIO driver left to its own
            // setting can come up at 1024 (a fresh USB port gives the CQ's driver fresh settings):
            // Tom played a night about 30 ms late that way on 26 Nov 2026 without the app saying so.
            // A Scarlett with nothing remembered for it opens at Tom's standard 96 kHz / 64 (12 Dec 2026, startSettingFor).
            const auto start = startSettingFor (found->deviceName, saved.choice.deviceName, saved.rate, rememberedBuffer());
            openDevice (*found, start.buffer, start.rate);

            if (! engine.isOpen() && start.buffer > 0)
                openDevice (*found, 0, start.rate);     // the driver would not take that size: its own, then

            if (! engine.isOpen() && ! juce::approximatelyEqual (start.rate, saved.rate))
                openDevice (*found, rememberedBuffer(), saved.rate);    // the standard rate refused (a Scarlett in Easy Start): as before

            return;
        }
    }

    syncToEngine();
}

void AudioPanel::openDevice (const DeviceChoice& choice, int bufferSize, double sampleRate)
{
    engine.open (choice, bufferSize, sampleRate);

    // What is remembered is the buffer that was asked for: if the driver opened at some other
    // size of its own, the next start asks for the wanted one again.
    if (engine.isOpen())
        saveAudio (choice, engine.sampleRate(), bufferSize > 0 ? bufferSize : engine.bufferSize());

    // Watch a device that opened; a device that would not open is left alone (no endless retries
    // for something chosen by mistake). The watch keeps going through its own tries.
    // A try by hand (or by the device check) at the device that went away counts like one of the watch's own.
    if (reconnect.isLost() && choice == lostChoice)
        reconnect.result (engine.isOpen());
    else
        reconnect.arm (engine.isOpen());

    syncToEngine();
}

void AudioPanel::syncToEngine()
{
    const auto index = engine.isOpen() ? choices.indexOf (engine.currentChoice()) : -1;
    deviceBox.setSelectedId (index >= 0 ? noDeviceId + 1 + index : noDeviceId, juce::dontSendNotification);

    bufferBox.clear (juce::dontSendNotification);
    rateBox.clear (juce::dontSendNotification);

    if (engine.isOpen())
    {
        auto rates = engine.availableSampleRates();
        rates.addIfNotAlreadyThere (engine.sampleRate());
        rates.sort();

        for (auto rate : rates)
            if (rate >= 1.0)
                rateBox.addItem (rateText (rate), juce::roundToInt (rate));

        rateBox.setSelectedId (juce::roundToInt (engine.sampleRate()), juce::dontSendNotification);

        auto sizes = engine.availableBufferSizes();
        sizes.addIfNotAlreadyThere (engine.bufferSize());
        sizes.sort();

        for (auto size : sizes)
            bufferBox.addItem (juce::String (size) + " samples (" + oneDecimal (size * 1000.0 / engine.sampleRate()) + " ms)", size);

        bufferBox.setSelectedId (engine.bufferSize(), juce::dontSendNotification);
    }

    // The emergency rate switch names where it goes; the layout switch is there only for a Scarlett.
    rateButton.setButtonText (engine.isOpen() && engine.sampleRate() > 60000.0 ? "To 48k / 32" : "To 96k / 64");
    layoutButton.setToggleState (engine.scarlettLayoutWanted(), juce::dontSendNotification);
    layoutButton.setVisible (engine.layoutApplies());

    relabelForDevice();
    setControlsEnabled();
    updateVerdict();
    updateDropoutLine();
    updateGlitchLine();
}

void AudioPanel::relabelForDevice()
{
    // Nothing open: keep the last names (a CQ start names the CQ, as before).
    const int kind = engine.isOpen() ? (engine.isCQ() ? 1 : 0) : (labelledFor < 0 ? 1 : labelledFor);

    if (kind == labelledFor)
        return;

    labelledFor = kind;
    const bool cq = kind == 1;

    pingBox.changeItemText (1, cq ? "The CQ's USB stereo channel (returns 5 and 6)" : "Every output");
    for (int r = 0; r < numReturns; ++r)
    {
        pingBox.changeItemText (2 + r, returnName (r, cq));
        toneButtons[r]->setTooltip (returnName (r, cq));
    }
    pingBox.changeItemText (2 + numReturns, cq ? "All eight returns" : "All eight (Out 1 to 4, both headphone pairs)");

    playBox.changeItemText (2, cq ? "Each input to its own return (input 1 to return 1, and so on)"
                                  : "Each input to its own output (In 1 to Out 1, In 5 to IEM 1 L, and so on)");
    playBox.changeItemText (3, cq ? "Inputs 1 to 10 mixed to the CQ's USB stereo channel"
                                  : "Inputs 1 to 10 mixed to Out 1 and Out 2 (never the Loopback)");

    // The box shows what is chosen; on a new interface the ping starts where that interface's own default sends it.
    pingBox.setSelectedId (1, juce::dontSendNotification);
    engine.setPingReturns (usbStereoMask);
    engine.setPingReturnsOnAnyDevice (false);
}

void AudioPanel::setControlsEnabled()
{
    const bool open = engine.isOpen();
    const bool free = ! engine.isMeasuring();

    deviceBox.setEnabled (free);
    bufferBox.setEnabled (open && free);
    rateBox.setEnabled (open && free && rateBox.getNumItems() > 1);
    panelButton.setEnabled (open && free && engine.hasControlPanel());
    measureButton.setEnabled (open && free);
    sweepButton.setEnabled (open && free);
    pingBox.setEnabled (free);
    playBox.setEnabled (open && free);
    resetButton.setEnabled (open);
    glitchButton.setEnabled (open && free);
    rateButton.setEnabled (open && free && engine.currentChoice().typeName != "Simulated");

    for (auto* button : toneButtons)
        button->setEnabled (open && free);
}

void AudioPanel::updateVerdict()
{
    using Tone = StatusRow::Tone;

    if (! engine.isOpen())
    {
        verdict.set (engine.lastError().isNotEmpty() ? Tone::bad : Tone::neutral, "NO AUDIO",
                     "No audio device is running",
                     engine.lastError().isNotEmpty() ? engine.lastError()
                                                     : juce::String ("Choose the interface (the Scarlett) in the Audio device list. If it is not listed, "
                                                                     "look at the Device check tab."));
        return;
    }

    if (engine.isMeasuring())
    {
        verdict.set (Tone::neutral, "MEASURING", engine.measuringStatus(),
                     "You will hear a short chirp for each ping. Leave everything as it is until this finishes.");
        return;
    }

    const auto& rows = engine.latencyRows();

    if (rows.empty())
    {
        verdict.set (Tone::neutral, "READY",
                     "Running: " + juce::String (engine.sampleRate() / 1000.0, 0) + " kHz, "
                         + juce::String (engine.bufferSize()) + "-sample buffer. Ready to measure.",
                     engine.isCQ() ? "Run a microphone cable from MAIN OUT L to a spare input, pull that input's fader right down on the CQ, "
                                     "then press a Measure button."
                                   : "Run a lead from Out 1 to a spare input with its Gain low, keep the speakers and headphones down "
                                     "(the ping goes out of every output), then press a Measure button.");
        return;
    }

    juce::StringArray parts;
    const LatencyRow* judged = nullptr;
    const LatencyRow* anyHeard = nullptr;
    int dropouts = 0;

    for (const auto& row : rows)
    {
        dropouts += row.dropouts;

        if (row.best < 0)
        {
            parts.add ("at " + juce::String (row.bufferSize) + ": not heard");
            continue;
        }

        const auto time = row.ms (row.heard[(size_t) row.best].medianSamples);
        parts.add ("at " + juce::String (row.bufferSize) + ": " + oneDecimal (time));
        anyHeard = &row;

        // Judge on the 64-sample row when there is one, otherwise the first that was heard.
        if (judged == nullptr || row.bufferSize == 64)
            judged = &row;
    }

    if (anyHeard == nullptr)
    {
        verdict.set (Tone::bad, "NOT HEARD", "The ping went out but did not come back",
                     engine.isCQ() ? "On the CQ, check the USB stereo channel's fader is up and it is not muted. "
                                     "Then check the cable runs from MAIN OUT L to an input."
                                   : "Check the lead runs from Out 1 to an input, and that input's Gain is not right down.");
        return;
    }

    const auto& best = judged->heard[(size_t) judged->best];
    const auto time = judged->ms (best.medianSamples);
    const auto headline = "Round trip in ms    " + parts.joinIntoString (",   ");

    if (judged->acousticInput >= 0)
    {
        verdict.set (Tone::good, "MEASURED", headline,
                     (engine.isCQ() ? "Measured on the copy inside the mixer. " : "Measured on the copy inside the unit (its Loopback). ")
                     + inputName (judged->acousticInput, engine.isCQ())
                     + " also heard the chirp, but through the air from a speaker, so it was set aside. This is the right figure for the looper.");
        return;
    }

    if (! judged->bestIsAnalogue)
    {
        verdict.set (Tone::caution, "NO CABLE", headline,
                     engine.isCQ() ? "No input socket heard the ping, only the copy inside the mixer, so the true figure is a little "
                                     "higher. Check the cable from MAIN OUT L to an input, and that input's Source Point is Post Preamp."
                                   : "No input socket heard the ping, only the unit's Loopback, so the true figure is a little "
                                     "higher. Check the lead from Out 1 to an input.");
        return;
    }

    const auto heardOn = "Heard on " + inputName (best.input, engine.isCQ()) + ". ";
    const auto dropoutNote = dropouts > 0 ? juce::String (dropouts) + " dropouts during the test (see below). " : juce::String();

    if (time <= targetMs)
        verdict.set (Tone::good, time <= 5.0 ? "GREAT" : "GOOD", headline,
                     heardOn + dropoutNote + "The target is 10 ms or better, and 3 to 5 ms is the aim. "
                     "Press Copy report and paste it to Claude.");
    else
        verdict.set (Tone::caution, "SLOW", headline,
                     heardOn + dropoutNote + "That is over the 10 ms target. Try a smaller buffer, "
                     "then press Copy report and paste it to Claude.");
}

void AudioPanel::updateDropoutLine()
{
    if (reconnect.isLost())
    {
        dropoutLabel.setColour (juce::Label::textColourId, style::red);
        dropoutLabel.setText ("\"" + lostChoice.deviceName + "\" has gone away (switched off or unplugged?). Nothing to do: the app tries to open it again every 3 seconds. "
                              "Loops recorded before it went are lost.", juce::dontSendNotification);
        return;
    }

    if (! engine.isOpen())
    {
        dropoutLabel.setText ({}, juce::dontSendNotification);
        return;
    }

    if (engine.feedbackGuardTripped())
    {
        dropoutLabel.setColour (juce::Label::textColourId, style::red);
        dropoutLabel.setText ("Play-through was switched off: the sound was feeding back. Unplug the loopback cable "
                              "or turn the speakers down before switching it on again.", juce::dontSendNotification);
        return;
    }

    if (const auto slow = engine.slowBufferWarning(); slow.isNotEmpty())
    {
        dropoutLabel.setColour (juce::Label::textColourId, style::red);
        dropoutLabel.setText (slow, juce::dontSendNotification);
        return;
    }

    const auto stats = engine.dropoutStats();
    const auto seconds = (int) stats.seconds;
    const bool clean = stats.lateCallbacks == 0 && stats.driverDropouts <= 0;

    dropoutLabel.setColour (juce::Label::textColourId, clean ? style::textMain : style::amber);
    dropoutLabel.setText ("Dropout watch  " + juce::String (seconds / 60) + ":" + juce::String (seconds % 60).paddedLeft ('0', 2)
                            + "     Driver dropouts: " + (stats.driverDropouts < 0 ? juce::String ("n/a") : juce::String (stats.driverDropouts))
                            + "     Late blocks: " + juce::String (stats.lateCallbacks)
                            + "     Longest wait: " + oneDecimal (stats.worstGapMs) + " ms"
                            + "     Busiest: " + oneDecimal (stats.peakLoad * 100.0) + "%",
                          juce::dontSendNotification);
}

void AudioPanel::updateGlitchLine()
{
    using State = GlitchStats::State;
    const auto found = engine.glitchStats();
    const bool on = engine.isOpen() && found.state != State::off;

    glitchButton.setToggleState (on, juce::dontSendNotification);
    glitchButton.setButtonText (on ? "Stop glitch check" : "Glitch check");

    auto colour = style::textDim;
    juce::String text;

    if (! engine.isOpen())
    {
    }
    else if (! on)
    {
        const auto seconds = (int) found.seconds;
        text = seconds > 0 ? "Off. Last run: tone watched " + juce::String (seconds / 60) + ":" + juce::String (seconds % 60).paddedLeft ('0', 2)
                               + ", glitches: " + juce::String (found.glitches) + ". This stays in Copy report."
                           : juce::String ("Off. Sends a steady tone round the mixer and counts every break in it. Play-through is silent while it runs.");
    }
    else if (found.state == State::notHeard)
    {
        colour = style::amber;
        text = engine.isCQ() ? "The tone is not coming back cleanly. On the CQ, check the USB stereo channel's fader is up and not muted."
                             : "The tone is not coming back cleanly. Check the lead from Out 1 to an input, and that input's Gain.";
    }
    else if (found.state == State::listening)
    {
        colour = found.seconds > 0.0 ? style::amber : style::textMain;
        text = found.seconds > 0.0 ? "The tone has gone missing: listening for it again.     Glitches so far: " + juce::String (found.glitches)
                                   : juce::String ("Listening for the tone...");
    }
    else
    {
        const auto seconds = (int) found.seconds;
        colour = found.glitches == 0 ? style::textMain : style::amber;
        text = "Tone watched  " + juce::String (seconds / 60) + ":" + juce::String (seconds % 60).paddedLeft ('0', 2)
                 + "     Glitches: " + juce::String (found.glitches)
                 + (found.breaks > found.glitches ? " (" + juce::String (found.breaks) + " breaks)" : juce::String())
                 + "     Heard on " + inputName (found.input, engine.isCQ())
                 + " at " + juce::String (juce::roundToInt (found.levelDb)) + " dB";
    }

    glitchLabel.setColour (juce::Label::textColourId, colour);
    glitchLabel.setText (text, juce::dontSendNotification);
}

void AudioPanel::timerCallback()
{
    engine.tick();

    // The first seconds after a start on the rig: if the interface was not there yet, look again every two seconds and move to it.
    if (startLooksLeft > 0 && --startLooksLeft % (timerHz * 2) == 0 && ! engine.isMeasuring())
    {
        if (engine.isOpen() && looksLikeInterface (engine.currentChoice().deviceName))
        {
            startLooksLeft = 0;
        }
        else
        {
            for (const auto& c : engine.listDevices())
                if (looksLikeInterface (c.deviceName))
                {
                    startLooksLeft = 0;
                    choices = engine.listDevices();
                    const auto saved = loadSavedAudio();
                    const auto start = startSettingFor (c.deviceName, saved.choice.deviceName, saved.rate, rememberedBuffer());
                    openDevice (c, start.buffer, start.rate);

                    if (! engine.isOpen())
                        openDevice (c, 0, start.rate);

                    if (! engine.isOpen() && ! juce::approximatelyEqual (start.rate, saved.rate))
                        openDevice (c, rememberedBuffer(), saved.rate);
                    break;
                }
        }

        // Still nothing open: look again later, for as long as it takes (never over a device that is open, and never after
        // "None (audio off)" or a device was picked by hand).
        if (startLooksLeft == 0 && keepLooking)
        {
            if (engine.isOpen())
                keepLooking = false;
            else
                startLooksLeft = laterLooks;
        }
    }

    // The mixer switched off or unplugged: let go of it, then keep trying to open it again.
    switch (reconnect.tick (engine.isOpen(), engine.blocksRun(), engine.takeDeviceError(), engine.isMeasuring()))
    {
        case ReconnectWatch::Action::lost:
            lostChoice = engine.currentChoice();
            {
                // Never "whatever the driver likes": see ReconnectWatch::settingToOpenAt.
                const auto at = ReconnectWatch::settingToOpenAt (engine.bufferSize(), engine.sampleRate(), engine.lastGoodBuffer(), engine.lastGoodRate(),
                                                                 rememberedBuffer(), loadSavedAudio().rate);
                lostBuffer = at.buffer;
                lostRate = at.rate;
            }
            engine.close();
            syncToEngine();
            break;

        case ReconnectWatch::Action::tryOpen:
            engine.listDevices();       // look again: the device list changes when the mixer comes back
            openDevice (lostChoice, lostBuffer, lostRate);
            break;

        case ReconnectWatch::Action::none:
            break;
    }

    // The meters are the interface's own sockets in its order: with the Scarlett layout meter 1 is In 1, whichever of the rig's sockets that feeds.
    for (int i = 0; i < numMeteredInputs; ++i)
        inputMeters.setLevel (i, engine.takeInputPeak (inputs::rigOf (i)));

    for (int i = 0; i < numReturns; ++i)
        returnMeters.setLevel (i, engine.takeReturnPeak (i));

    for (int r = 0; r < toneButtons.size(); ++r)
        toneButtons[r]->setToggleState (engine.toneReturnIndex() == r, juce::dontSendNotification);

    if (engine.feedbackGuardTripped() && playBox.getSelectedId() != 1)
        playBox.setSelectedId (1, juce::dontSendNotification);

    const bool measuring = engine.isMeasuring();

    if (measuring || wasMeasuring)
    {
        if (! measuring)
            syncToEngine();     // the buffer size is back where it started
        else
            updateVerdict();

        setControlsEnabled();
        wasMeasuring = measuring;
    }

    // Twice a second is plenty for the words.
    if (++ticks % 10 == 0)
    {
        updateDropoutLine();
        updateGlitchLine();

        if (! measuring && engine.isOpen() && engine.bufferSize() != bufferBox.getSelectedId())
            syncToEngine();     // the driver changed its own buffer size (from its settings window)

        const auto text = engine.latencyText();

        if (text != shownResults)
        {
            shownResults = text;
            resultsView.setText (text, false);
        }
    }
}

} // namespace gigrig
