#include "RtWatch.h"
#include "AudioEngine.h"
#include "DeviceReport.h"
#include "InputPatch.h"
#include "ScarlettPreamps.h"

#if JUCE_LINUX
 #include <cerrno>
 #include <cstring>
 #include <pthread.h>
 #include <sched.h>
 #include <sys/mman.h>
 #include <sys/resource.h>
 #include <time.h>
#endif

namespace gigrig
{

namespace
{
    constexpr int pingsPerRow = 6;
    constexpr int settleTicks = 10;        // half a second for a freshly opened device to steady
    constexpr int gapTicks = 2;
    constexpr int giveUpTicks = 40;
    constexpr int scratchSize = 16384;
    constexpr float wildLevel = 8.0f;       // 18 dB over full level: no socket really carries more
    constexpr int cqAnalogueInputs = 10;   // CQ12T: USB channels 1 to 10 are the input sockets
    constexpr float toneLevel = 0.125f;    // -18 dBFS
    constexpr double toneHz = 440.0;
    constexpr double loopSecondsReal = 120.0;       // the longest loop a track can hold on a real device
    constexpr double loopSecondsSimulated = 20.0;
    constexpr double cqThroughMs = 0.7;             // the CQ's own delay from an input socket to its outputs
    constexpr double cqMixMs = 0.3;                 // the part of that which is its mixing, not its converters
    constexpr double cableSlackMs = 1.5;            // a cable is at most this much later than the copy inside the mixer (measured: 0.35 ms)

    int usbPairFirstReturn (bool cq) noexcept    { return cq ? 4 : 0; }

    void raisePeak (std::atomic<float>& slot, float peak) noexcept
    {
        if (peak > slot.load (std::memory_order_relaxed))
            slot.store (peak, std::memory_order_relaxed);
    }

    float peakOf (const float* data, int numSamples) noexcept
    {
        const auto range = juce::FloatVectorOperations::findMinAndMax (data, numSamples);
        return juce::jmax (std::abs (range.getStart()), std::abs (range.getEnd()));
    }

    juce::String ms (double value)      { return juce::String (value, 2) + " ms"; }
}

int returnToOutput (int returnIndex, int numOutputs, bool cq) noexcept
{
    if (returnIndex < 0 || returnIndex >= numReturns)
        return -1;

    // Only the CQ sends its returns on USB channels 9 to 16 (11 Dec 2026: the Scarlett 18i16 has 18 outputs at 48 kHz, and taking
    // that count for a CQ sent everything to its digital outputs). Any other interface: return N on output N.
    if (cq && numOutputs >= 16)
        return 8 + returnIndex;

    return returnIndex < numOutputs ? returnIndex : -1;
}

juce::String returnName (int returnIndex)
{
    static const char* const lands[numReturns] = { "CQ channel 9", "CQ channel 10", "ST1 left", "ST1 right",
                                                   "USB left", "USB right", "Bluetooth left", "Bluetooth right" };

    if (returnIndex < 0 || returnIndex >= numReturns)
        return {};

    return "Return " + juce::String (returnIndex + 1) + " (" + lands[returnIndex] + ")";
}

juce::String returnName (int returnIndex, bool isCQ)
{
    if (isCQ || returnIndex < 0 || returnIndex >= numReturns)
        return returnName (returnIndex);

    return "Return " + juce::String (returnIndex + 1) + " (" + outputSocketName (returnIndex) + ")";
}

juce::String inputName (int inputIndex, bool isCQ)
{
    if (! isCQ)
        return inputs::isLoopbackUnit (inputIndex) ? "the unit's Loopback (input " + juce::String (inputIndex + 1) + ", inside the unit)"
                                                   : "input " + juce::String (inputIndex + 1);

    return inputIndex < cqAnalogueInputs ? "input socket " + juce::String (inputIndex + 1)
                                         : "inside the mixer (USB channel " + juce::String (inputIndex + 1) + ")";
}

LatencyRow summarisePings (const std::vector<std::vector<PingHit>>& pings, int numInputs, bool isCQ, double sampleRate)
{
    LatencyRow row;
    row.pingsSent = (int) pings.size();

    for (int input = 0; input < numInputs; ++input)
    {
        std::vector<int> delays;
        float level = -100.0f;

        for (const auto& ping : pings)
            for (const auto& hit : ping)
                if (hit.input == input)
                {
                    delays.push_back (hit.delaySamples);
                    level = juce::jmax (level, hit.levelDb);
                }

        // Heard on most of the pings, so one stray noise doesn't count.
        if (delays.empty() || (int) delays.size() * 2 < row.pingsSent)
            continue;

        std::sort (delays.begin(), delays.end());

        InputTiming timing;
        timing.input = input;
        timing.pingsHeard = (int) delays.size();
        timing.medianSamples = delays[delays.size() / 2];
        timing.minSamples = delays.front();
        timing.maxSamples = delays.back();
        timing.levelDb = level;
        row.heard.push_back (timing);
    }

    // The answer is the loudest input socket: that is the loopback cable.
    // (A microphone picking the ping up from a speaker is later and quieter.)
    // If no socket heard it, fall back to the copy that came back inside the mixer.
    // The Scarlett's Loopback (its inputs 9 and 10 on the 18i16) is a copy of OUT 1 and 2 made inside the unit, the CQ's USB
    // channels' kind: louder than a lead and about 24 samples short of the true round trip at 96 kHz (the W1, 14 Dec 2026, took
    // it over the lead into In 5 and set the looper 24 samples short). So it counts as inside, never as a socket.
    const auto loudest = [&row] (bool wantAnalogue, bool cq)
    {
        int found = -1;

        for (int i = 0; i < (int) row.heard.size(); ++i)
        {
            const auto in = row.heard[(size_t) i].input;
            const bool analogue = cq ? in < cqAnalogueInputs : ! inputs::isLoopbackUnit (in);

            if (analogue == wantAnalogue && (found < 0 || row.heard[(size_t) i].levelDb > row.heard[(size_t) found].levelDb))
                found = i;
        }

        return found;
    };

    row.best = loudest (true, isCQ);
    row.bestIsAnalogue = row.best >= 0;

    const auto insideMixer = loudest (false, isCQ);

    if (row.best >= 0 && insideMixer >= 0)
    {
        // A real cable comes back well under a millisecond after the copy inside the mixer.
        // Anything much later went through the air: a microphone or pickup hearing a speaker.
        // That is not the round trip, so it is set aside and the mixer's own copy is used.
        const auto later = row.heard[(size_t) row.best].medianSamples - row.heard[(size_t) insideMixer].medianSamples;

        if (later > juce::roundToInt (cableSlackMs * sampleRate / 1000.0))
        {
            row.acousticInput = row.heard[(size_t) row.best].input;
            row.acousticSamples = row.heard[(size_t) row.best].medianSamples;
            row.best = -1;
            row.bestIsAnalogue = false;
        }
    }

    if (row.best < 0)
        row.best = insideMixer >= 0 ? insideMixer : loudest (false, isCQ);

    return row;
}

//==============================================================================
namespace
{
    // The two speed switches, one computer's own file (Backup::machineSettings). Its words are on Tom's disk: never rename.
    juce::File tuningFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("GigRig").getChildFile ("audio-tuning.txt");
    }
}

bool AudioEngine::speedSwitchesHere() noexcept
{
   #if JUCE_LINUX
    return true;
   #else
    return false;
   #endif
}

void AudioEngine::setKeepAwake (bool on)
{
    awakeWanted = on;
    CpuAwake::hold (on);
    tuningFile().getParentDirectory().createDirectory();
    tuningFile().replaceWithText ("keepawake=" + juce::String (awakeWanted ? 1 : 0) + "\nonecore=" + juce::String (oneCoreWanted ? 1 : 0) + "\n");
    resetDropoutStats();
}

void AudioEngine::setOneCore (bool on)
{
    oneCoreWanted = on;
    slowWatch.setOneCore (on);
    tuningFile().getParentDirectory().createDirectory();
    tuningFile().replaceWithText ("keepawake=" + juce::String (awakeWanted ? 1 : 0) + "\nonecore=" + juce::String (oneCoreWanted ? 1 : 0) + "\n");
    resetDropoutStats();
}

juce::String AudioEngine::keepAwakeTrouble() const
{
    const int state = CpuAwake::state();
    return awakeWanted && state < 0 ? juce::String (std::strerror (-state)) : juce::String();
}

AudioEngine::AudioEngine()
    : inputPatchFile (inputs::settingsFile())
{
    scarlettWanted = inputs::loadScarlettWanted (inputPatchFile);

    // Where each block's time goes (effects/BlockLaps.h): only Linux has the slow-block list that reads it, so only Linux pays for it.
   #if JUCE_LINUX
    laps.on = true;
   #endif
    fxRack.setLaps (&laps);
    mixCore.setLaps (&laps);

   #if JUCE_LINUX
    // Keep the app's memory in place (9 Dec 2026): a realtime thread that has to wait for a page of memory is a click.
    // Every audio program on Linux does this; linux/install.sh gives the audio group the right. Refused, nothing changes.
    // Not in the windowless modes (the self-test and the device report), which never play a note.
    if (juce::JUCEApplicationBase::isStandaloneApp() && ! juce::JUCEApplicationBase::getCommandLineParameters().contains ("--self-test")
          && ! juce::JUCEApplicationBase::getCommandLineParameters().contains ("--report"))
    {
        memoryLockState = mlockall (MCL_CURRENT | MCL_FUTURE | MCL_ONFAULT) == 0 ? 1 : -1;     // ONFAULT: only what is in use, so a big reserved loop buffer costs nothing until it is filled
        memoryLockError = memoryLockState == -1 ? errno : 0;

        // Tom's two switches against slow blocks, as he left them (both off until he turns one on).
        juce::StringArray lines;
        lines.addLines (tuningFile().loadFileAsString());

        for (const auto& line : lines)
        {
            const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim();
            const bool on = line.fromFirstOccurrenceOf ("=", false, false).trim().getIntValue() != 0;

            if (key == "keepawake" && on)     { awakeWanted = true; CpuAwake::hold (true); }
            else if (key == "onecore" && on)  { oneCoreWanted = true; slowWatch.setOneCore (true); }
        }
    }
   #endif

    kickCore.setLock (&lockCore);
    // Nothing can end a loop that is being recorded once the controls are locked, so locking waits.
    lockCore.whyNotNow = [this]() -> juce::String
    {
        for (const auto& t : loopCore.snapshot().track)
            if (t.state == TrackState::armed || t.state == TrackState::recording || t.state == TrackState::closing || t.state == TrackState::overdubbing)
                return "A loop is being recorded. Finish it first, then lock: nothing could end it while the controls are locked.";

        return {};
    };

    tunerCore.beforeTick = [this] { tellTunerTheGuitars(); };

    mixCore.setMasterPlayer (&masterCore);
    replay.recordingFolder = [this] { return mixCore.recorder().folder(); };
    replay.recordedSamples = [this] { return mixCore.recorder().isRecording() ? mixCore.recorder().samplesNow() : (juce::int64) -1; };
    replay.soundcheckPlayed = [this] { return blocksCore.isPlaying() ? blocksCore.placeNow() : checkCore.playedNow(); };
    deck.folderFor = [] (const juce::String& n) { return Mixer::recordingFolder().getChildFile (n); };
    deck.listener = [this] (const juce::String& n, double from) { return listenToSoundcheck (n, from); };
    movesCore.apply = [this] (const juce::String& control, float value) { makeMove (control, value); };
    movesCore.now = [this]
    {
        MixMoves::Now n;
        n.folder = deck.recordingFolder();
        n.playing = n.folder != juce::File() && checkCore.isPlaying() && ! deck.isPaused();
        n.writing = n.playing && checkRecOf.isNotEmpty() && mixCore.recorder().isRecording();
        n.seconds = checkCore.positionSeconds();
        n.start = deck.startCount();
        return n;
    };
    library.root = [] { return Mixer::recordingFolder(); };
    library.busy = [this] (const juce::String& name) -> juce::String
    {
        if (mixCore.recorder().isRecording() && mixCore.recorder().folder().getFileName() == name)
            return "It is being recorded now.";

        if ((checkCore.isPlaying() && checkCore.name() == name) || (blocksCore.isPlaying() && blocksCore.name() == name))
            return "It is playing as a soundcheck. Stop the soundcheck first.";

        if (masterCore.isOpen() && masterCore.name() == name)
            return "It is open in the master player. Close the player first.";

        if (clientCore.isWorkingOn (name))
            return "Its client copy is being made. Wait for it to finish.";

        return {};
    };
    library.copyBlocked = [this] () -> juce::String
    {
        // A USB drive at work can make the sound click (found on the laptop, 20 Nov 2026), so never while it matters.
        if (mixCore.recorder().isRecording())   return "Stop the recording first: a USB drive at work can make the sound click.";
        if (checkCore.isPlaying() || blocksCore.isPlaying())    return "Stop the soundcheck first: a USB drive at work can make the sound click.";
        if (masterCore.isOpen())                return "Close the master player first: a USB drive at work can make the sound click.";
        return {};
    };
    backupCore.drives = [this] { return library.drives(); };
    backupCore.copyBlocked = library.copyBlocked;

    juce::AudioDeviceManager manager;
    manager.createAudioDeviceTypes (types);
}

static const juce::String& startingChannelName (int c)
{
    static const MixerSetup starting = defaultMixerSetup();
    return starting.channel[(size_t) juce::jlimit (0, numMixChannels - 1, c)].name;
}

bool AudioEngine::tunerChannelSilent (int c) const
{
    if (c < 0 || c >= numMixChannels)
        return false;

    return tunerCore.goesSilent (startingChannelName (c), mixCore.setup().channel[(size_t) c].name);
}

void AudioEngine::setTunerChannelSilent (const juce::String& nameShown, bool silent)
{
    const auto& setup = mixCore.setup();

    for (int c = 0; c < numMixChannels; ++c)
        if (setup.channel[(size_t) c].name.trim().equalsIgnoreCase (nameShown.trim()))
        {
            tunerCore.setGoesSilent (startingChannelName (c), setup.channel[(size_t) c].name, silent);
            return;
        }

    tunerCore.setGoesSilent (nameShown, silent);     // no such channel in this act: kept under the name, as before
}

juce::StringArray AudioEngine::tunerChannels (bool silent) const
{
    juce::StringArray names;
    const auto& setup = mixCore.setup();

    for (int c = 0; c < numMixChannels; ++c)
    {
        const auto& ch = setup.channel[(size_t) c];
        const int left = stereoLeftOf (setup, c);
        const bool goes = tunerChannelSilent (left >= 0 ? left : c);

        // An in-ear channel on a night of wedges is not heard at all, so it is not listed (29 Nov 2026).
        if (ch.on && goes == silent && (ch.iem == 0 || mixCore.inEarLive (c)))
            names.add (ch.name);
    }

    return names;
}

void AudioEngine::tellTunerTheGuitars()
{
    const auto& setup = mixCore.setup();
    juce::uint32 channels = 0, sockets = 0;

    for (int c = 0; c < numMixChannels; ++c)
    {
        const auto& ch = setup.channel[(size_t) c];
        const int left = stereoLeftOf (setup, c);
        const bool goes = tunerChannelSilent (left >= 0 ? left : c);

        if (! ch.on || ! goes)
            continue;

        channels |= 1u << c;

        // The tuner listens to a socket as it arrives; the channel listens to it after its effects
        // chain, which may have come from another socket.
        bool fromChain = false;

        for (int k = 0; k < EffectsRack::numChains; ++k)
        {
            const auto r = fxRack.routing (k);

            if (r.on && (r.looperHears == -2 ? r.source : r.looperHears) == ch.socket && r.source >= 0 && r.source < 32)
            {
                sockets |= 1u << r.source;
                fromChain = true;
            }
        }

        if (! fromChain && ch.socket >= 0 && ch.socket < 32)
            sockets |= 1u << ch.socket;
    }

    mixCore.setTunerChannels (channels);

    // With the guitars silent and the microphone live, talking must not take the tuner off the guitar.
    tunerCore.setCandidates (mixCore.isOn() && tunerCore.silence() == Tuner::Silence::guitars ? sockets : 0u);
}

AudioEngine::~AudioEngine()
{
    close();
}

juce::Array<DeviceChoice> AudioEngine::listDevices()
{
    juce::Array<DeviceChoice> choices;

   #if JUCE_LINUX
    // On Linux a driver type looks at the sound cards once in its life, so a list asked for later was the list of the
    // app's start: an interface plugged in afterwards was never seen (found on the W1, 18 Dec 2026). With nothing open
    // the types are made afresh, the way the device check's scan does; never while a device is open.
    if (device == nullptr)
    {
        types.clear();
        juce::AudioDeviceManager manager;
        manager.createAudioDeviceTypes (types);
    }
   #endif

    for (auto* type : types)
    {
        type->scanForDevices();

        const auto inputs  = type->getDeviceNames (true);
        const auto outputs = type->getDeviceNames (false);

        for (const auto& name : outputs)
            if (! type->hasSeparateInputsAndOutputs() || inputs.contains (name))
                choices.add ({ type->getTypeName(), name });
    }

    return choices;
}

juce::String AudioEngine::open (const DeviceChoice& newChoice, int bufferSize, double sampleRate)
{
    startNudge = channelNote = {};
    auto error = openOnce (newChoice, bufferSize, sampleRate);

    // The CQ's ASIO driver can come up with its output side sized for a much bigger buffer
    // (19.33 ms instead of 5.33 ms at 96 kHz / 64) when it is opened at the size it already
    // had. Opening at another size and coming back clears it (found with Tom, 22 Nov 2026).
    if (error.isEmpty() && device != nullptr && deviceIsCQ && newChoice.typeName == "ASIO")
    {
        const auto wanted = currentBufferSize;
        const auto before = device->getOutputLatencyInSamples();
        const auto other  = nudgeBufferSize (wanted, device->getAvailableBufferSizes());

        if (other > 0)
        {
            openOnce (newChoice, other, sampleRate);
            error = openOnce (newChoice, wanted, sampleRate);

            if (error.isEmpty() && device != nullptr)
            {
                const auto ms = [this] (int samples) { return juce::String (samples * 1000.0 / currentSampleRate, 2) + " ms"; };
                const auto after = device->getOutputLatencyInSamples();

                startNudge = "Start-up nudge: opened at " + juce::String (other) + " and back to " + juce::String (currentBufferSize)
                           + "; driver's output delay " + (after < before ? "came down from " + ms (before) + " to " + ms (after)
                                                                           : "was " + ms (before) + " before and " + ms (after) + " after");
            }
        }
    }

    // The Scarlett on firmware 3.0 (the W1, 12 Dec 2026): the first stream this app opens comes up unclean (the glitch check heard
    // 600% background through a real lead from OUT 1, or bursts every 4.4 s), with no dropout or late block to show it, and every
    // open after it was clean. So the first open of a Scarlett in each run of the app is followed, once it has run for a moment,
    // by one more (`tick`), before anybody plays.
    if (error.isEmpty() && device != nullptr && ! simulated && ! scarlettReopened && inputs::isScarlett (newChoice.deviceName))
        scarlettReopenAt = juce::Time::getMillisecondCounter() + (juce::uint32) scarlettReopenAfterMs;

    // What it last really ran at: for opening it again after an open that failed (ReconnectWatch::settingToOpenAt).
    if (error.isEmpty() && device != nullptr && currentBufferSize > 0 && currentSampleRate > 0.0)
    {
        goodBuffer = currentBufferSize;
        goodRate = currentSampleRate;
    }

    return error;
}

void AudioEngine::reopenScarlettIfDue()
{
    if (scarlettReopenAt == 0 || (juce::int32) (juce::Time::getMillisecondCounter() - scarlettReopenAt) < 0)
        return;

    scarlettReopenAt = 0;

    if (scarlettReopened || device == nullptr || simulated || ! inputs::isScarlett (choice.deviceName))
        return;

    // Never while anything is under way: a recording, a soundcheck or a test. Then the rig carries on as it is and says so.
    if (const auto refusal = rateSwitchRefusal(); refusal.isNotEmpty())
    {
        scarlettReopenNote = "Start-up reopen: NOT done (" + refusal + ") The first stream after a start may be unclean on firmware 3.0.";
        scarlettReopened = true;
        return;
    }

    scarlettReopened = true;
    const auto rateNow = currentSampleRate;
    const auto sizeNow = currentBufferSize;
    auto error = open (choice, sizeNow, rateNow);

    // An interface that was closed a moment ago can refuse the very next open (still busy letting go). The rig must never
    // be left with nothing open by its own start-up step: twice more, a fifth of a second apart (18 Dec 2026). If it still
    // refuses, the Latency and audio test tab's watch sees nothing open and keeps trying, at this same rate and buffer.
    for (int again = 0; again < 2 && error.isNotEmpty(); ++again)
    {
        juce::Thread::sleep (200);
        error = open (choice, sizeNow, rateNow);
    }

    scarlettReopenNote = error.isEmpty() ? "Start-up reopen: done (" + juce::String (rateNow / 1000.0, 1) + " kHz / " + juce::String (sizeNow)
                                           + "; the Scarlett's first stream after a start can be unclean on firmware 3.0)."
                                         : "Start-up reopen: FAILED: " + error;
}

int AudioEngine::nudgeBufferSize (int wanted, const juce::Array<int>& available)
{
    if (wanted <= 0)
        return 0;

    for (auto candidate : { wanted * 2, wanted / 2 })
        if (candidate > 0 && candidate != wanted && available.contains (candidate))
            return candidate;

    for (auto candidate : available)
        if (candidate != wanted)
            return candidate;

    return 0;
}

std::vector<std::pair<int, int>> AudioEngine::fewerChannels (int ins, int outs)
{
    std::vector<std::pair<int, int>> steps;

    for (int k = 2; ins - k + 2 > 2 || outs - k + 2 > 2; k += 2)
    {
        const std::pair<int, int> next { juce::jmax (2, juce::jmin (ins, ins - k)), juce::jmax (2, juce::jmin (outs, outs - k)) };

        if (next.first >= ins && next.second >= outs)
            break;

        if (steps.empty() || steps.back() != next)
            steps.push_back (next);
    }

    return steps;
}

juce::String AudioEngine::openOnce (const DeviceChoice& newChoice, int bufferSize, double sampleRate)
{
    if (sampleRate > 0.0)
        wantedRate = sampleRate;

    if (device != nullptr)
    {
        device->stop();
        device->close();
        device.reset();
    }

    simulated = false;
    choice = newChoice;
    errorText = {};
    currentSampleRate = 0.0;
    currentBufferSize = currentInputs = currentOutputs = 0;

    juce::AudioIODeviceType* type = nullptr;

    for (auto* t : types)
        if (t->getTypeName() == choice.typeName)
            type = t;

    if (type == nullptr)
        return errorText = "This computer has no \"" + choice.typeName + "\" audio driver type.";

    std::unique_ptr<juce::AudioIODevice> opened (type->createDevice (choice.deviceName, choice.deviceName));

    if (opened == nullptr)
        return errorText = "\"" + choice.deviceName + "\" would not open. It may be unplugged, switched off "
                           "or in use by another program (close Reaper or any other audio program first).";

    const auto inputNames  = opened->getInputChannelNames();
    const auto outputNames = opened->getOutputChannelNames();

    if (inputNames.isEmpty() || outputNames.isEmpty())
        return errorText = "\"" + choice.deviceName + "\" reported no channels. It may be unplugged or switched off.";

    juce::BigInteger inputs, outputs;
    inputs.setRange (0, juce::jmin (32, inputNames.size()), true);
    outputs.setRange (0, juce::jmin (32, outputNames.size()), true);

    const auto rates = opened->getAvailableSampleRates();
    const auto rate = wantedRate > 0.0 && rates.contains (wantedRate) ? wantedRate
                    : rates.contains (48000.0) || rates.isEmpty() ? 48000.0 : rates[0];
    const auto size = bufferSize > 0 ? bufferSize : opened->getDefaultBufferSize();

    auto error = opened->open (inputs, outputs, rate, size);

    // An interface can have fewer channels at a high sample rate than it names (the names are its most, at any rate).
    // Only on ALSA: open again with fewer, two at a time, and say so in the report. Every socket the rig uses is among
    // the first eight, so they all still land (Scarlett 18i16 at 96 kHz: 16 in, 14 out).
    if (error.isNotEmpty() && choice.typeName == "ALSA")
    {
        for (const auto& [ins, outs] : fewerChannels (inputs.countNumberOfSetBits(), outputs.countNumberOfSetBits()))
        {
            opened->close();
            juce::BigInteger fewerIns, fewerOuts;
            fewerIns.setRange (0, ins, true);
            fewerOuts.setRange (0, outs, true);

            if (opened->open (fewerIns, fewerOuts, rate, size).isEmpty())
            {
                channelNote = "Channels: at " + juce::String (rate / 1000.0, 1) + " kHz the interface took " + juce::String (ins) + " in / "
                            + juce::String (outs) + " out, fewer than the " + juce::String (inputs.countNumberOfSetBits()) + " / "
                            + juce::String (outputs.countNumberOfSetBits()) + " it names (it refused those: " + error + ")";
                error = {};
                break;
            }
        }
    }

    if (error.isNotEmpty())
        return errorText = "\"" + choice.deviceName + "\" would not start: " + error;

    device = std::move (opened);
    rtState.store (0);
    deviceIsCQ = looksLikeCQ (choice.deviceName) && inputNames.size() >= 16 && outputNames.size() >= 16;
    // Out 1 and Out 2 belong to the main mix (Tom, 6 Dec 2026). The CQ is the exception: its first two returns are
    // two of its own mono channels, and the test wiring sends the main mix to its USB pair.
    mixCore.setMainLocked (! deviceIsCQ);
    // The phone feed (14 Dec 2026): the interface's outputs 9 and 10 (PCM 9 and 10, past the rig's eight returns), which the 18i16
    // plays out of its S/PDIF output (ScarlettPreamps::routeOutputs).
    mixCore.setPhoneOutput (simulated ? -1 : ScarlettPreamps::phoneOutputFor (choice.deviceName, device->getActiveOutputChannels().countNumberOfSetBits()));
    applyInputLayout();                             // the Scarlett's sockets onto the rig's numbers (src/InputPatch.h), before the preamps are asked
    preampCore.deviceChanged (choice.deviceName);   // the interface's preamp Gain, 48 V and Inst: the Scarlett 4th gen on Linux, else none
    device->start (this);   // calls audioDeviceAboutToStart, then audio begins
    return {};
}

juce::StringArray AudioEngine::loopbackWarnings() const
{
    juce::StringArray w;
    if (inputs::liveLoopback() < 0)
        return w;

    const auto& setup = mixCore.setup();
    const int kickSocket = kickCore.isOn() ? kickCore.getSocket() : -1;

    for (int c = 0; c < numMixChannels; ++c)
    {
        const auto& ch = setup.channel[(size_t) c];
        if (! ch.on || ch.iem != 0 || ch.socket < 0 || ! inputs::isLoopback (ch.socket) || ch.socket == kickSocket)
            continue;           // the kick's own socket hears the kick: that one is right

        // An effects chain that hands its sound to the looper and the mixer on this socket is what the channel hears (Tom's
        // Bass chain on socket 9, CQ era): the Loopback was silenced before the chains, so that is right too (W1, 18 Dec 2026).
        if (fxRack.feedsSocket (ch.socket))
            continue;

        w.add ("Channel " + juce::String (c + 1) + " (" + ch.name + ") is on " + inputs::label (ch.socket)
               + ", the Scarlett's Loopback (a copy of what the rig sends to OUT 1 and 2). The rig keeps it silent so the mix cannot feed back "
                 "into itself, so this channel hears nothing. Choose another input (From), or switch the channel off and save the act.");
    }

    return w;
}

juce::String AudioEngine::bassChannelWarning() const
{
    // The BASS switch with the mixer on: the bass is heard live only through the mixer channel on the socket its chain plays
    // into. With that channel off it is heard only in loops, and nothing said so (W1, 18 Dec 2026: an act with the Bass
    // channel off, the bass silent live).
    if (! mixCore.isOn() || ! fxRack.bassSetup().on)
        return {};

    const int b = fxRack.bassRoles().bass;
    if (b < 0)
        return {};

    const auto r = fxRack.routing (b);
    const int socket = r.looperHears == -2 ? r.source : r.looperHears;
    if (socket < 0)
        return {};

    const auto& setup = mixCore.setup();
    for (int c = 0; c < numMixChannels; ++c)
        if (setup.channel[(size_t) c].on && setup.channel[(size_t) c].iem == 0 && setup.channel[(size_t) c].socket == socket)
            return {};

    const juce::String name = r.name.isNotEmpty() ? "'" + r.name + "'" : "chain " + juce::String (b + 1);
    return "BASS switch: the " + name + " chain plays into " + inputs::label (socket) + ", but no mixer channel on that socket is switched on, "
           "so the bass is heard only in loops. Switch that channel on in the Mixer and save the act.";
}

void AudioEngine::applyInputLayout()
{
    inputs::setLive (simulated ? inputs::Layout::straight : inputs::layoutFor (choice.deviceName, scarlettWanted));
    inputs::setLiveLoopback (simulated ? -1 : inputs::loopbackFirst (choice.deviceName));
}

bool AudioEngine::layoutApplies() const
{
    return device != nullptr && ! simulated && inputs::isScarlett (choice.deviceName);
}

void AudioEngine::setScarlettLayout (bool wanted)
{
    scarlettWanted = wanted;
    inputs::saveScarlettWanted (wanted, inputPatchFile);

    if (device == nullptr)
        return;

    const auto before = inputs::live();
    applyInputLayout();

    // The preamps belong to the unit's sockets: what was sent was sent to the old ones, so the backend starts afresh.
    if (inputs::live() != before)
        preampCore.deviceChanged (choice.deviceName);
}

juce::String AudioEngine::rateSwitchRefusal()
{
    if (device == nullptr)
        return simulated ? "The self-test's pretend device has no rate to switch." : "No interface is open.";
    if (job.active)
        return "Stop the latency test first.";
    if (glitch.isOn())
        return "Stop the glitch check first.";
    if (mixCore.recorder().isRecording())
        return "Stop the recording first: a recording is at one rate from start to end.";
    if (checkCore.isPlaying() || blocksCore.isPlaying())
        return "Stop the soundcheck first.";
    if (masterCore.isOpen())
        return "Close the master player first.";
    return {};
}

juce::String AudioEngine::slowBufferWarning() const
{
    if (! isOpen() || currentBufferSize <= 256 || currentSampleRate <= 0.0 || job.active)
        return {};

    return "The buffer is " + juce::String (currentBufferSize) + " samples, so everything you play comes out about "
         + juce::String (juce::roundToInt (2.0 * currentBufferSize * 1000.0 / currentSampleRate)) + " ms late (it sounds like a room echo). "
           "Choose 64 in the Buffer box on the first tab.";
}

void AudioEngine::stopMeasuring()
{
    if (job.active)
    {
        probe.cancel();
        endJob();       // back to the buffer it started on
    }
}

void AudioEngine::close()
{
    if (job.active)
    {
        probe.cancel();
        job.active = false;
        measuring.store (false);
    }

    if (device != nullptr)
    {
        device->stop();
        device->close();
        device.reset();
        preampCore.setBackend (nullptr);    // the interface has gone, and its preamps with it
    }

    simulated = false;
    currentSampleRate = 0.0;
    currentBufferSize = currentInputs = currentOutputs = 0;
}

void AudioEngine::openSimulated (double rate, int block, int ins, int outs)
{
    close();
    simulated = true;
    deviceIsCQ = ins >= 16 && outs >= 16;
    inputs::setLive (inputs::Layout::straight);     // a check that wants the Scarlett layout sets it after opening
    inputs::setLiveLoopback (-1);                   // ... and one that wants a Loopback, the same
    choice = { "Simulated", "Simulated device" };
    mixCore.setPhoneOutput (-1);                    // no phone feed; a check that wants one sets it after opening
    prepare (rate, block, ins, outs);
}

void AudioEngine::prepare (double rate, int block, int ins, int outs)
{
    currentSampleRate = rate;
    currentBufferSize = block;
    currentInputs = ins;
    currentOutputs = outs;

    scratch.assign ((size_t) scratchSize, 0.0f);
    tame.assign (32, std::vector<float> ((size_t) scratchSize, 0.0f));
    tamePtrs.assign (32, nullptr);
    patchPtrs.assign ((size_t) inputs::maxSockets, nullptr);
    silentInput.assign ((size_t) scratchSize, 0.0f);
    mix.assign ((size_t) scratchSize, 0.0f);
    kickBuf.assign ((size_t) scratchSize, 0.0f);
    kickSock.assign ((size_t) scratchSize, 0.0f);
    probe.prepare (rate, ins);
    // Which inputs are real sockets: on the CQ its first sixteen, on a Scarlett everything before its Loopback (its own copy of
    // OUT 1 and 2, 12 Dec 2026), so a cable into a socket wins over that copy when both carry the tone cleanly.
    {
        const int loopback = simulated ? -1 : inputs::loopbackFirst (choice.deviceName);
        glitch.prepare (rate, ins, deviceIsCQ ? cqAnalogueInputs : loopback >= 0 ? juce::jmin (ins, loopback) : ins);
    }
    loopCore.prepare (rate, simulated ? loopSecondsSimulated : loopSecondsReal);
    fxRack.prepare (rate, scratchSize, ins);
    mixCore.prepare (rate, scratchSize);
    updateLoopTiming();
    tonePhase = 0.0;
    hotSamples = 0;
    kickCore.prepare (rate);
    breakCore.prepare (rate, scratchSize);
    btCore.prepare (rate, scratchSize);
    musicL.assign ((size_t) scratchSize, 0.0f);
    musicR.assign ((size_t) scratchSize, 0.0f);
    tunerCore.prepare (rate);
    checkCore.prepare (rate, scratchSize);
    blocksCore.prepare (rate, scratchSize);
    tuneCore.prepare (rate);
    masterCore.prepare (rate, scratchSize);
    resetDropoutStats();
}

void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    prepare (d->getCurrentSampleRate(),
             d->getCurrentBufferSizeSamples(),
             d->getActiveInputChannels().countNumberOfSetBits(),
             d->getActiveOutputChannels().countNumberOfSetBits());
}

void AudioEngine::makeAudioThreadRealtime() noexcept
{
   #if JUCE_LINUX
    // Priority 70 sits under the sound and USB interrupt threads (rtirq puts those
    // at 80 to 90), the usual place for an audio thread on a tuned Linux machine.
    // Allowed only once linux/install.sh has given the audio group realtime rights.
    int policy = 0;
    sched_param param {};

    if (pthread_getschedparam (pthread_self(), &policy, &param) == 0 && (policy == SCHED_FIFO || policy == SCHED_RR))
    {
        rtPriority.store (param.sched_priority);
        rtState.store (1);
        return;
    }

    param.sched_priority = 70;
    const auto result = pthread_setschedparam (pthread_self(), SCHED_FIFO, &param);
    rtError.store (result);
    rtPriority.store (result == 0 ? 70 : 0);
    rtState.store (result == 0 ? 1 : -1);
   #else
    // Windows: the ASIO driver runs its own high-priority thread, but on a hybrid processor
    // Windows may still move it to a slow core or slow it to save power (30 Nov 2026, Tom's
    // crackles at light load). Ask for Pro Audio scheduling and no power saving, once.
    winTuning = AudioThreadOs::tuneThisThread();
    rtState.store (1);
   #endif
}

void AudioEngine::audioDeviceError (const juce::String& message)
{
    errorText = message;
    deviceError.store (true);
}

int AudioEngine::driverLatencySamples() const
{
    return device != nullptr ? device->getInputLatencyInSamples() + device->getOutputLatencyInSamples() : 0;
}

juce::Array<int> AudioEngine::availableBufferSizes() const
{
    if (device != nullptr)
        return device->getAvailableBufferSizes();

    return simulated ? juce::Array<int> { 8, 16, 32, 64, 128, 256 } : juce::Array<int>();
}

juce::Array<double> AudioEngine::availableSampleRates() const
{
    if (device != nullptr)
        return device->getAvailableSampleRates();

    return simulated ? juce::Array<double> { currentSampleRate } : juce::Array<double>();
}

bool AudioEngine::hasControlPanel() const
{
    return device != nullptr && device->hasControlPanel();
}

void AudioEngine::showControlPanel()
{
    if (hasControlPanel())
        device->showControlPanel();
}

juce::String AudioEngine::reopen (int newBufferSize)
{
    if (simulated)
    {
        prepare (currentSampleRate, newBufferSize, currentInputs, currentOutputs);
        return {};
    }

    const auto sameDevice = choice;
    return open (sameDevice, newBufferSize);
}

//==============================================================================
void AudioEngine::setPlayThrough (PlayThrough mode) noexcept
{
    guardTripped.store (false);
    playMode.store ((int) mode);
}

void AudioEngine::setGlitchCheck (bool shouldBeOn) noexcept
{
    const bool starting = shouldBeOn && ! glitch.isOn();

    if (shouldBeOn)
        toneReturn.store (-1);

    glitch.setOn (shouldBeOn);

    if (starting && onGlitchCheckStarted != nullptr)
        onGlitchCheckStarted();
}

void AudioEngine::setGlitchInput (int input) noexcept
{
    glitch.setOnlyInput (input);
}

void AudioEngine::resetDropoutStats() noexcept
{
    glitch.resetCount();
    statsSince = juce::Time::getCurrentTime();
    driverDropoutsAtReset = device != nullptr ? juce::jmax (0, device->getXRunCount()) : 0;
    statsResetRequested.store (true);
    slowWatch.reset();
}

DropoutStats AudioEngine::dropoutStats() const
{
    DropoutStats stats;
    stats.seconds = (juce::Time::getCurrentTime() - statsSince).inSeconds();
    stats.driverDropouts = device == nullptr || device->getXRunCount() < 0
                             ? -1
                             : juce::jmax (0, device->getXRunCount() - driverDropoutsAtReset);

    if (! statsResetRequested.load())
    {
        stats.lateCallbacks = lateCallbacks.load();
        stats.worstGapMs = worstGapSeconds.load() * 1000.0;
        stats.peakLoad = peakLoad.load();
        stats.overTimeBlocks = overTimeBlocks.load();
        stats.peakAtSeconds = peakAtSeconds.load();
        stats.blocks = blocksCounted.load();
        stats.blocksOnSlowCores = blocksOnSlowCores.load();
        stats.overTimeOnSlowCores = overTimeOnSlowCores.load();
    }

    stats.expectedGapMs = currentSampleRate > 0.0 ? currentBufferSize * 1000.0 / currentSampleRate : 0.0;
    return stats;
}

int AudioEngine::dropoutTotal() const
{
    const auto stats = dropoutStats();
    return juce::jmax (0, stats.driverDropouts) + stats.lateCallbacks;
}

//==============================================================================
void AudioEngine::measure (std::vector<int> bufferSizes)
{
    if (! isOpen() || job.active)
        return;

    const auto available = availableBufferSizes();
    std::vector<int> sizes;

    for (auto size : bufferSizes)
        if (available.contains (size))
            sizes.push_back (size);

    if (sizes.empty())
        sizes.push_back (currentBufferSize);

    rows.clear();
    job = {};
    job.active = true;
    job.sizes = std::move (sizes);
    job.originalSize = currentBufferSize;

    toneReturn.store (-1);
    glitch.setOn (false);
    measuring.store (true);
    startRow();
}

void AudioEngine::startRow()
{
    const auto size = job.sizes[job.index];
    job.rowProblem = {};
    job.pings.clear();
    job.phase = Job::Phase::settle;
    job.ticks = 0;

    if (size != currentBufferSize)
    {
        job.rowProblem = reopen (size);

        if (job.rowProblem.isEmpty() && currentBufferSize != size)
            job.rowProblem = "Asked the driver for " + juce::String (size) + " samples but it chose "
                               + juce::String (currentBufferSize) + ".";
    }
}

void AudioEngine::finishRow()
{
    auto row = summarisePings (job.pings, currentInputs, deviceIsCQ, currentSampleRate);
    row.bufferSize = isOpen() ? currentBufferSize : job.sizes[job.index];
    row.sampleRate = currentSampleRate;
    row.driverSamples = driverLatencySamples();
    row.dropouts = dropoutTotal();
    row.problem = job.rowProblem;
    rows.push_back (std::move (row));

    if (++job.index < job.sizes.size())
        startRow();
    else
        endJob();
}

void AudioEngine::endJob()
{
    job.active = false;

    if (job.originalSize > 0 && currentBufferSize != job.originalSize)
        reopen (job.originalSize);

    measuring.store (false);
    resetDropoutStats();
    updateLoopTiming();
}

juce::String AudioEngine::whyTuneCannotPlay()
{
    if (deviceIsCQ)
        return "The Tune vocal page plays only through the rig's own interface, not the CQ.";
    if (mixCore.recorder().isRecording())
        return "Recording: the Tune vocal page cannot play until the recording stops.";
    if (checkCore.isPlaying() || blocksCore.isPlaying())
        return "A soundcheck is playing: stop it first.";
    if (fxRack.isCapturing())
        return "The amp capture is using the outputs.";
    if (masterCore.isMastering())
        return "A master is being written: the Tune vocal page cannot play until it is done.";
    return {};
}

void AudioEngine::tick()
{
    reopenScarlettIfDue();
    deck.tick();            // the soundcheck controls' Repeat
    noteLoopSpans();        // loop blocks: where each loop and overdub was played
    tuneCore.tick (whyTuneCannotPlay().isNotEmpty());     // the Tune vocal page stops when a recording, a soundcheck or a capture wants the outputs
    masterCore.tick();      // a finished master is closed

    // The Drive upload (linux/drive-upload.sh) reads this word: it uploads nothing unless the rig says "none".
    {
        drive::Doing d;
        d.recording  = mixCore.recorder().isRecording();
        d.soundcheck = checkCore.isPlaying() || deck.isPaused();
        d.master     = masterCore.isOpen();
        d.tune       = tuneCore.isPlaying();
        d.clientCopy = clientCore.progress().running;
        d.gig        = gigCore.isOn();
        driveBusy.update (drive::busyWord (d), juce::Time::currentTimeMillis() / 1000);
    }

    // Studio (the recording mix on OUT 1 and 2) is for remixing and mastering a recording: a minute after the last
    // soundcheck or player has gone it switches itself off, so it can never be left on into a gig.
    if (mixCore.studio())
    {
        const auto nowMs = juce::Time::getMillisecondCounter();

        if (masterCore.isOpen() || tuneCore.isPlaying() || checkCore.isPlaying() || deck.isPaused() || checkRecMade.isNotEmpty() || studioIdleSince == 0)
            studioIdleSince = nowMs;
        else if (nowMs - studioIdleSince > 60000)
            mixCore.setStudio (false);
    }
    else
        studioIdleSince = 0;

    // A soundcheck's Rec: the new recording stops when the soundcheck has played to its end (or was stopped).
    // Stopped by another road (the Record screen's Stop, a full drive): the screens still ask.
    if (checkRecOf.isNotEmpty() && ! mixCore.recorder().isRecording())
    {
        checkRecMade = mixCore.recorder().folder().getFileName();
        checkRecOf.clear();
    }

    if (checkRecOf.isNotEmpty() && (! checkCore.isPlaying() || checkCore.reachedStop()))     // at its end (or its song's), a Stop or a Pause
    {
        if (mixCore.recorder().isRecording())
        {
            mixCore.stopRecording();
            checkRecMade = mixCore.recorder().folder().getFileName();      // the screens ask: keep or discard?
        }

        if (checkCore.reachedStop())
        {
            deck.stop();
            checkCore.stop();
        }

        checkRecOf.clear();
    }
    preampCore.follow (mixCore);   // with no interface the rig can set, this does nothing at all

    if (! job.active)
        return;

    ++job.ticks;

    if (! isOpen())
    {
        finishRow();   // the device would not reopen at this size; the row carries the reason
        return;
    }

    switch (job.phase)
    {
        case Job::Phase::settle:
            if (job.ticks >= settleTicks)
            {
                resetDropoutStats();
                probe.fire();
                job.phase = Job::Phase::listening;
                job.ticks = 0;
            }
            break;

        case Job::Phase::gap:
            if (job.ticks >= gapTicks)
            {
                probe.fire();
                job.phase = Job::Phase::listening;
                job.ticks = 0;
            }
            break;

        case Job::Phase::listening:
            if (probe.captureReady())
            {
                job.pings.push_back (probe.analyse());

                if ((int) job.pings.size() >= pingsPerRow)
                {
                    finishRow();
                }
                else
                {
                    job.phase = Job::Phase::gap;
                    job.ticks = 0;
                }
            }
            else if (job.ticks > giveUpTicks)
            {
                probe.cancel();
                job.rowProblem = "No audio arrived from the device.";
                finishRow();
            }
            break;
    }
}

juce::String AudioEngine::measuringStatus() const
{
    if (! job.active)
        return {};

    return "Measuring at " + juce::String (job.sizes[job.index]) + " samples ("
             + juce::String (job.index + 1) + " of " + juce::String (job.sizes.size()) + "): ping "
             + juce::String (juce::jmin (pingsPerRow, (int) job.pings.size() + 1)) + " of " + juce::String (pingsPerRow);
}

juce::String AudioEngine::openMaster (const juce::String& name, bool ownThreads)
{
    if (job.active || measuring.load())
        return "A latency test is running. Wait for it to finish.";

    if (mixCore.recorder().isRecording())
        return "Stop the recording first: the player stands in for the recording mix.";

    if (checkCore.isPlaying() || deck.isPaused())
        return "Stop the soundcheck first.";

    if (! mixCore.isOn())
        return "Switch the mixer on first: the player plays through the recording mix's mastering chain.";

    if (name.isEmpty() || name.containsAnyOf ("/\\:"))
        return "There is no recording called \"" + name + "\".";

    const auto folder = Mixer::recordingFolder().getChildFile (name);

    if (! folder.isDirectory())
        return "There is no recording called \"" + name + "\".";

    if (const auto error = masterCore.open (folder, ownThreads); error.isNotEmpty())
    {
        mixCore.setStudio (false);
        return error;
    }

    mixCore.setStudio (true);       // heard on OUT 1 and 2 at the Studio level while it is open
    return {};
}

void AudioEngine::closeMaster()
{
    if (! masterCore.isOpen())
        return;

    masterCore.close();
    mixCore.setStudio (false);
}

juce::String AudioEngine::makeClientCopy (const juce::String& recordingName, const juce::String& masterFile)
{
    // Making the MP3 works the computer hard for a minute or two: never while anything is being recorded.
    if (mixCore.recorder().isRecording())
        return "Stop the recording first: the client copy is made when nothing is being recorded.";

    if (masterCore.isMastering())
        return "Wait for the master to finish first.";

    if (recordingName.isEmpty() || recordingName.containsAnyOf ("/\\:") || recordingName == "." || recordingName == "..")
        return "No such recording.";

    const auto folder = Mixer::recordingFolder().getChildFile (recordingName);
    const auto masters = MasterPlayer::mastersIn (folder);

    if (masters.isEmpty())
        return "This recording has no master yet: Remaster it first.";

    const auto which = masterFile.isNotEmpty() ? masterFile : masters.getLast().getFileName();
    return clientCore.start (folder, which, deck.shownName);
}

juce::String AudioEngine::startMastering()
{
    if (! masterCore.isOpen())
        return "No recording is open in the player.";

    return masterCore.startMaster (mixCore.recordingChainDelay());
}

juce::String AudioEngine::answerSoundcheckRecording (bool keep)
{
    const auto name = checkRecMade;

    if (name.isEmpty())
        return "No new recording is waiting for an answer.";

    checkRecMade.clear();

    if (keep)
        return {};

    return library.remove (name);
}

juce::String AudioEngine::stopSoundcheckRecording()
{
    if (checkRecOf.isEmpty() || ! mixCore.recorder().isRecording())
        return "No soundcheck is being recorded.";

    mixCore.stopRecording();
    checkRecMade = mixCore.recorder().folder().getFileName();
    checkRecOf.clear();

    if (! deck.isRepeating())
        checkCore.setStopAt (-1);       // it plays on past the song's end
    return {};
}

juce::String AudioEngine::recordSoundcheck (const juce::String& name, int stems, int song, bool fromNow)
{
    if (mixCore.recorder().isRecording())
        return "A recording is running already.";

    if (masterCore.isOpen())
        return "Close the master player first.";

    // From where it is playing now (Tom, 28 Dec 2026: "hit play and then wait until about 5 seconds before the song actually
    // starts and then hit record"): nothing is started again, the recording begins at once and stops at the end of this
    // song (the next song opened on the night) or when Rec is pressed again.
    if (fromNow)
    {
        if (! checkCore.isPlaying() || deck.name() != name)
            return "Play the soundcheck first, then press Rec where the recording should begin.";

        if (deck.isListening())
            return "The loops are left out while listening. Go back to the song's start, then press Rec.";

        if (const auto error = mixCore.startRecording (Mixer::recordingFolder(), stems); error.isNotEmpty())
            return error;

        if (! deck.isRepeating())
            deck.stopAtSongEnd();

        checkRecMade.clear();
        checkRecOf = name;
        return {};
    }

    // From the very start, once, with the footwork: the new recording is the whole night again, through the mix as it is now.
    deck.stop();
    checkCore.stop();

    if (const auto error = deck.play (name, Mixer::recordingFolder().getChildFile (name), false, true); error.isNotEmpty())
        return error;

    // One song of a long set (Tom, 28 Dec 2026): from that song's start (a clean place: a song load clears every loop)
    // to the start of the next one, where the soundcheck goes silent and the recording stops.
    if (song >= 0)
    {
        const auto marks = deck.markers();

        if (song >= (int) marks.size())
        {
            deck.stop();
            checkCore.stop();
            return "There is no song " + juce::String (song + 1) + " in this recording.";
        }

        if (song > 0)
            if (const auto error = deck.jumpTo (song); error.isNotEmpty())
            {
                deck.stop();
                checkCore.stop();
                return error;
            }

        if (song + 1 < (int) marks.size())
            checkCore.setStopAt ((juce::int64) std::llround (marks[(size_t) (song + 1)].seconds * currentSampleRate));
    }

    if (const auto error = mixCore.startRecording (Mixer::recordingFolder(), stems); error.isNotEmpty())
    {
        deck.stop();
        checkCore.stop();
        return error;
    }

    checkRecMade.clear();
    checkRecOf = name;
    return {};
}

namespace
{
    struct MoveWords { bool channel = false; int index = -1; juce::String key; int send = -1; };

    MoveWords moveWords (const juce::String& control)
    {
        MoveWords w;
        const auto parts = juce::StringArray::fromTokens (control, " ", "");

        if (parts.size() != 3 || ! parts[1].containsOnly ("0123456789"))
            return w;

        w.channel = parts[0] == "ch";
        w.index = (parts[0] == "ch" || parts[0] == "fx") ? parts[1].getIntValue() : -1;
        w.key = parts[2];

        if (w.channel && w.key.startsWith ("fx") && w.key.length() == 3)
            w.send = w.key.getLastCharacter() - '0';

        if (w.index >= (w.channel ? numMixChannels : numMixFx) || (w.send >= numMixFx))
            w.index = -1;

        return w;
    }
}

bool AudioEngine::moveValue (const juce::String& control, float& value) const
{
    const auto w = moveWords (control);

    if (w.index < 0)
        return false;

    const auto now = mixCore.setup();

    if (w.channel)
    {
        const auto& ch = now.channel[(size_t) w.index];

        if (w.send >= 0)
        {
            value = ch.fxDb[(size_t) w.send];

            if (mixCore.hasSongSend (w.index, w.send))
                for (const auto& s : mixCore.songSends())
                    if (s.channel == w.index && s.fx == w.send)
                        value = s.db;
        }
        else if (w.key == "fader")      value = ch.faderDb;
        else if (w.key == "mute")       value = ch.mute ? 1.0f : 0.0f;
        else if (w.key == "pan")        value = ch.pan;
        else if (w.key == "recLevel")   value = ch.recDb;
        else if (w.key == "recPan")     value = ch.recPan;
        else                            return false;

        return true;
    }

    const auto& e = now.fx[(size_t) w.index];

    if (w.key == "ret")                 value = e.returnDb;
    else if (w.key == "recLevel")       value = e.recDb;
    else                                return false;

    return true;
}

void AudioEngine::makeMove (const juce::String& control, float value)
{
    float was = 0.0f;

    if (! moveValue (control, was) || was == value)
        return;

    const auto w = moveWords (control);
    const auto now = mixCore.setup();

    if (w.channel)
    {
        auto ch = now.channel[(size_t) w.index];

        if (w.send >= 0)
        {
            if (mixCore.hasSongSend (w.index, w.send))
            {
                mixCore.setSongSend (w.index, w.send, juce::jlimit (mixOffDb, 10.0f, value));
                return;
            }

            ch.fxDb[(size_t) w.send] = juce::jlimit (mixOffDb, 10.0f, value);
        }
        else if (w.key == "fader")      ch.faderDb = juce::jlimit (mixOffDb, 10.0f, value);
        else if (w.key == "mute")       ch.mute = value >= 0.5f;
        else if (w.key == "pan")        ch.pan = juce::jlimit (-1.0f, 1.0f, value);
        else if (w.key == "recLevel")   ch.recDb = juce::jlimit (mixOffDb, 12.0f, value);
        else if (w.key == "recPan")     ch.recPan = juce::jlimit (-1.0f, 1.0f, value);

        mixCore.setChannel (w.index, ch);
        return;
    }

    auto e = now.fx[(size_t) w.index];

    if (w.key == "ret")                 e.returnDb = juce::jlimit (mixOffDb, 10.0f, value);
    else if (w.key == "recLevel")       e.recDb = juce::jlimit (mixOffDb, 12.0f, value);

    mixCore.setFx (w.index, e);
}

//==============================================================================
// Loop blocks (src/LoopBlocks.h).

void AudioEngine::noteLoopSpans()
{
    std::array<Looper::SpanNote, 16> notes;
    const int n = loopCore.takeSpans (notes.data(), (int) notes.size());

    if (n <= 0 || currentSampleRate <= 0.0)
        return;

    // A recording that is playing back as a soundcheck learns its loops as they are built again; one being made learns
    // them as Tom plays. (Loop blocks going round build no loops: the looper is left out.)
    juce::File folder;

    if (checkCore.isPlaying() && deck.recordingFolder() != juce::File())    folder = deck.recordingFolder();
    else if (checkCore.isPlaying())                                         folder = Mixer::recordingFolder().getChildFile (checkCore.name());
    else if (mixCore.recorder().isRecording())                              folder = mixCore.recorder().folder();

    if (folder == juce::File() || blocksCore.isPlaying())
        return;

    for (int i = 0; i < n; ++i)
        LoopBlocks::note (folder, currentSampleRate, notes[(size_t) i], fxRack.bassTakesSwitch() && fxRack.bassPlaying());
}

std::vector<LoopBlocks::Block> AudioEngine::loopBlockList()
{
    const auto folder = deck.recordingFolder();

    if (folder == juce::File())
        return {};

    // Asked for several times a second by the screens: the file is read again only when it has been written.
    const auto file = folder.getChildFile (LoopBlocks::fileName);
    const auto stamp = file.existsAsFile() ? file.getLastModificationTime().toMilliseconds() + file.getSize() : (juce::int64) -1;

    if (folder != blockCacheOf || stamp != blockCacheStamp)
    {
        if (folder != blockCacheOf)
            blockHeard.clear();

        blockCache = LoopBlocks::read (folder);
        blockCacheOf = folder;
        blockCacheStamp = stamp;
    }

    auto list = blockCache;
    for (auto& b : list)
        b = LoopBlocks::atRate (b, currentSampleRate);      // noted at another rate, it is the same moment of the recording
    return list;
}

juce::uint32 AudioEngine::loopBlockSockets (const LoopBlocks::Block& b)
{
    const auto key = ((juce::int64) b.track << 48) ^ b.from;

    if (const auto it = blockHeard.find (key); it != blockHeard.end())
        return it->second != 0 ? it->second : b.sockets;

    const auto heard = LoopBlocks::heardIn (deck.recordingFolder(), b);
    blockHeard[key] = heard;
    return heard != 0 ? heard : b.sockets;
}

juce::String AudioEngine::startLoopBlocks (juce::int64 from, juce::int64 length)
{
    const auto folder = deck.recordingFolder();

    if (folder == juce::File())
        return "Start the recording's soundcheck first: its loops are listed once it is in the player.";
    if (checkRecOf.isNotEmpty() || checkRecMade.isNotEmpty())
        return "A soundcheck is being recorded again. Finish that first.";
    if (mixCore.recorder().isRecording())
        return "Stop the recording first.";
    if (masterCore.isOpen())
        return "Close the master player first.";
    if (job.active || measuring.load())
        return "A latency test is running. Wait for it to finish.";

    if (blocksOf != deck.name())
    {
        blocksOf = deck.name();
        blocksUnder.clear();
    }

    // The soundcheck is held, as Pause holds it, so Play goes straight back to the song.
    if (checkCore.isPlaying())
        if (const auto error = deck.pause(); error.isNotEmpty())
            return error;

    const auto all = loopBlockList();
    std::vector<LoopBlocks::Block> under;

    for (const auto& b : all)
        if (b.id != blockTapped && std::find (blocksUnder.begin(), blocksUnder.end(), b.id) != blocksUnder.end())
            under.push_back (b);

    LoopBlocks::Plan plan;
    const auto roles = fxRack.bassRoles();

    if (fxRack.bassTakesSwitch() && roles.bass >= 0)
    {
        const auto route = fxRack.routing (roles.bass);
        plan.bassChain = roles.bass;
        plan.bassSocket = route.source;
        plan.bassHeard = route.looperHears == -2 ? route.source : route.looperHears;

        for (int c = 0; c < EffectsRack::numChains; ++c)
            if (roles.guitar[(size_t) c])
                if (const int s = fxRack.routing (c).source; s >= 0 && s < 32)
                    plan.guitarSockets |= 1u << s;
    }

    const bool same = blocksCore.isPlaying() && blocksCore.name() == folder.getFileName()
                        && blocksCore.sectionFrom() == from && blocksCore.sectionLength() == length;

    // The paused soundcheck's steps let go first: once the blocks play, the sound thread asks the replay for this
    // stretch's presses, and the old steps (looper presses among them) must not answer (bug check, 30 Dec 2026).
    if (! same)
        replay.disarm();

    if (const auto error = blocksCore.start (folder, from, length, under, plan); error.isNotEmpty())
    {
        // The section that was looping goes on: its own steps come back with it.
        if (! same && blocksCore.isPlaying() && blocksCore.name() == folder.getFileName())
        {
            replay.arm (folder, currentSampleRate, blocksCore.passFrames(), false, blocksCore.sectionFrom(), true);
            replay.setRegion (blocksCore.sectionFrom(), blocksCore.sectionLength());
        }

        return error;
    }

    if (! same)
    {
        // The switches, the pedal and the kicks of that stretch, made again each time round; the looper left out.
        replay.arm (folder, currentSampleRate, blocksCore.passFrames(), false, from, true);
        replay.setRegion (from, length);
    }

    return {};
}

juce::String AudioEngine::playLoopBlock (int id)
{
    for (const auto& b : loopBlockList())
        if (b.id == id)
        {
            juce::int64 from = 0, length = 0;
            LoopBlocks::sectionOf (b, from, length);
            const int before = blockTapped;
            blockTapped = id;
            sectionTurns = 0;

            if (const auto error = startLoopBlocks (from, length); error.isNotEmpty())
            {
                blockTapped = before;
                return error;
            }

            blockWords = "Looping track " + juce::String (b.track + 1) + (b.overdub ? "'s overdub " + juce::String (b.layer - 1) : juce::String ("'s loop"))
                           + " from the raw recording, through the sound as it is now.";
            return {};
        }

    return "That loop is not in this recording's list.";
}

juce::String AudioEngine::playLoopSection (double fromSeconds, int turns, double secondsIfNoLoop)
{
    if (currentSampleRate <= 0.0)
        return "No audio device is open.";

    // As long as so many whole turns of the SHORTEST loop ticked to play under it (Tom, 29 Dec 2026: "multiples of the
    // shortest loop. That way it will actually loop around in time with the song"), starting where that loop starts, so
    // the turn is in time. Nothing ticked (a song with no loops): any length, in seconds.
    juce::int64 shortest = 0, grid = 0, bar = 0;
    LoopBlocks::Block gridBlock;
    bool gridMoved = false;

    if (blocksOf == deck.name())
        for (const auto& b : loopBlockList())
            if (std::find (blocksUnder.begin(), blocksUnder.end(), b.id) != blocksUnder.end()
                  && (shortest == 0 || b.length < shortest))
            {
                shortest = b.length;
                grid = b.anchor;
                gridBlock = b;
                gridMoved = true;
                bar = b.bar > 0 && b.bar <= b.length ? b.bar : 0;
            }

    turns = juce::jlimit (1, 64, turns);
    auto length = shortest > 0 ? shortest * turns : (juce::int64) std::llround (juce::jlimit (1.0, LoopBlocks::longestSection, secondsIfNoLoop) * currentSampleRate);

    while (shortest > 0 && turns > 1 && (double) length > LoopBlocks::longestSection * currentSampleRate)
        length = shortest * --turns;

    auto from = (juce::int64) std::llround (juce::jmax (0.0, fromSeconds) * currentSampleRate);

    // Loops stopped and started again on the night: the bars are counted from where the looper had that loop by then.
    if (gridMoved)
        grid = LoopBlocks::anchorAt (deck.recordingFolder(), gridBlock, from);

    // The nearest bar line (Tom, 29 Dec 2026: "work in beats and not seconds ... just make it measure in bars"), counted
    // from where that loop starts; a recording that does not say how long a bar is: the nearest start of that loop.
    if (const auto step = bar > 0 ? bar : shortest; step > 0)
        from = juce::jmax<juce::int64> (0, grid + (juce::int64) std::floor ((double) (from - grid) / (double) step + 0.5) * step);

    const int before = blockTapped;
    blockTapped = -1;

    if (const auto error = startLoopBlocks (from, length); error.isNotEmpty())
    {
        blockTapped = before;
        return error;
    }

    sectionTurns = shortest > 0 ? turns : 0;
    blockWords = "Looping " + juce::String ((double) length / currentSampleRate, 1) + " seconds of the song"
                   + (shortest > 0 && bar > 0 ? ": " + juce::String ((int) std::llround ((double) length / (double) bar)) + " bars."
                        : shortest > 0 ? ": " + juce::String (turns) + (turns == 1 ? " loop" : " loops") + " of the shortest loop under it." : ".");
    return {};
}

juce::String AudioEngine::setLoopBlockUnder (int id, bool on)
{
    if (deck.recordingFolder() == juce::File())
        return "Start the recording's soundcheck first.";

    if (blocksOf != deck.name())
    {
        blocksOf = deck.name();
        blocksUnder.clear();
    }

    const auto at = std::find (blocksUnder.begin(), blocksUnder.end(), id);

    if (on && at == blocksUnder.end())          blocksUnder.push_back (id);
    else if (! on && at != blocksUnder.end())   blocksUnder.erase (at);

    // Going round already: it joins, or leaves, without the rest missing a beat.
    if (blocksCore.isPlaying() && blocksCore.name() == deck.name())
        return startLoopBlocks (blocksCore.sectionFrom(), blocksCore.sectionLength());

    return {};
}

void AudioEngine::stopLoopBlocks()
{
    if (! blocksCore.isPlaying())
        return;

    blocksCore.stop();
    replay.poll();          // nothing is going round now: the switches and the pedal go back
    blockWords = "Stopped. Play goes back to the song.";
}

juce::String AudioEngine::listenToSoundcheck (const juce::String& name, double fromSeconds)
{
    looperOut = true;
    const auto error = startSoundcheck (name, false, true, deckOwnThread, fromSeconds);
    looperOut = false;
    return error;
}

juce::String AudioEngine::startSoundcheck (const juce::String& name, bool roundAndRound, bool withLoops, bool ownThread, double fromSeconds)
{
    if (masterCore.isOpen())
        return "Close the master player first.";

    if (job.active || measuring.load())
        return "A latency test is running. Wait for it to finish.";

    stopLoopBlocks();       // loop blocks going round give way to the song

    if (mixCore.recorder().isRecording() && mixCore.recorder().folder().getFileName() == name)
        return "This recording is still being recorded. Stop it first.";

    if (name.isEmpty() || name.containsAnyOf ("/\\:"))
        return "There is no recording called \"" + name + "\".";

    const auto folder = Mixer::recordingFolder().getChildFile (name);

    if (! folder.isDirectory())
        return "There is no recording called \"" + name + "\".";

    const auto error = checkCore.start (folder, roundAndRound, ownThread, [&]
    {
        if (withLoops)
            replay.arm (folder, currentSampleRate, checkCore.passFrames(), roundAndRound, checkCore.startFrames(), looperOut);
        else
            replay.disarm();
    }, fromSeconds);

    if (error.isNotEmpty())
        replay.disarm();

    return error;
}

//==============================================================================
void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* inputs, int numIns,
                                                    float* const* outputs, int numOuts, int numSamples,
                                                    const juce::AudioIODeviceCallbackContext&)
{
    if (rtState.load (std::memory_order_relaxed) == 0)
        makeAudioThreadRealtime();

    blockCount.fetch_add (1, std::memory_order_relaxed);
    sampleCount.fetch_add (numSamples, std::memory_order_relaxed);

    const auto startTicks = juce::Time::getHighResolutionTicks();
    const auto period = currentSampleRate > 0.0 ? numSamples / currentSampleRate : 0.0;

    if (statsResetRequested.exchange (false))
    {
        samplesSinceReset = 0;
        lateCallbacks.store (0);
        worstGapSeconds.store (0.0);
        peakLoad.store (0.0);
        peakAtSeconds.store (0.0);
        overTimeBlocks.store (0);
        blocksCounted.store (0);
        blocksOnSlowCores.store (0);
        overTimeOnSlowCores.store (0);
        overTimeWorking.store (0);
        overTimeHeld.store (0);
        threadFaults.store (0);
        threadBigFaults.store (0);
        threadPushedAside.store (0);
        threadCountsStarted = false;
        samplesCounted = 0;
    }

    // The first half second after a start or a reset is left out: a device
    // that has only just opened takes a moment to find its rhythm.
    samplesSinceReset = juce::jmin (samplesSinceReset + numSamples, 1 << 30);
    const bool counting = samplesSinceReset > currentSampleRate * 0.5;

    if (counting && lastCallbackTicks != 0 && period > 0.0)
    {
        const auto gap = juce::Time::highResolutionTicksToSeconds (startTicks - lastCallbackTicks);

        if (gap > worstGapSeconds.load (std::memory_order_relaxed))
            worstGapSeconds.store (gap, std::memory_order_relaxed);

        // A whole extra block late (or 2 ms, for very small blocks that
        // normally arrive in bunches): the sound very likely clicked.
        if (gap > period + juce::jmax (period, 0.002))
            lateCallbacks.fetch_add (1, std::memory_order_relaxed);
    }

    lastCallbackTicks = startTicks;

   #if JUCE_LINUX
    // The thread's own processor time, beside the clock on the wall: a block that took long by the clock but not by this
    // was held up by the system, not busy (9 Dec 2026, the W1's spikes with a light average load).
    timespec cpuBefore {};
    clock_gettime (CLOCK_THREAD_CPUTIME_ID, &cpuBefore);
   #endif

    slowWatch.begin();
    laps.start();
    processBlock (inputs, numIns, outputs, numOuts, numSamples);

    if (counting && period > 0.0)
    {
        const auto load = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - startTicks) / period;
        slowWatch.end (period, load * period, (double) samplesCounted / currentSampleRate, &laps);

        samplesCounted += numSamples;
        blocksCounted.fetch_add (1, std::memory_order_relaxed);

        // Asked after the work, so it is the core the block finished on.
        const bool slowCore = AudioThreadOs::coreKind() == AudioThreadOs::Core::efficiency;

        if (slowCore)
            blocksOnSlowCores.fetch_add (1, std::memory_order_relaxed);

        if (load > 1.0)
        {
            overTimeBlocks.fetch_add (1, std::memory_order_relaxed);

            if (slowCore)
                overTimeOnSlowCores.fetch_add (1, std::memory_order_relaxed);

           #if JUCE_LINUX
            timespec cpuAfter {};
            clock_gettime (CLOCK_THREAD_CPUTIME_ID, &cpuAfter);
            const double worked = (double) (cpuAfter.tv_sec - cpuBefore.tv_sec) + (double) (cpuAfter.tv_nsec - cpuBefore.tv_nsec) * 1.0e-9;
            (worked >= period * 0.9 ? overTimeWorking : overTimeHeld).fetch_add (1, std::memory_order_relaxed);
           #endif
        }

       #if JUCE_LINUX
        // What the system did to this thread: page faults (memory it had to fetch) and times it was pushed aside.
        // Asked on a slow block and every 256th block; it is one short call into the system.
        if (load > 1.0 || ! threadCountsStarted || (blocksCounted.load (std::memory_order_relaxed) & 255) == 0)
        {
            rusage use {};

            if (getrusage (RUSAGE_THREAD, &use) == 0)
            {
                if (! threadCountsStarted)
                {
                    threadCountsStarted = true;
                    faultsAtReset = use.ru_minflt;
                    bigFaultsAtReset = use.ru_majflt;
                    pushedAtReset = use.ru_nivcsw;
                }

                threadFaults.store ((juce::int64) use.ru_minflt - faultsAtReset, std::memory_order_relaxed);
                threadBigFaults.store ((juce::int64) use.ru_majflt - bigFaultsAtReset, std::memory_order_relaxed);
                threadPushedAside.store ((juce::int64) use.ru_nivcsw - pushedAtReset, std::memory_order_relaxed);
            }
        }
       #endif

        if (load > recentLoad.load (std::memory_order_relaxed))
            recentLoad.store (load, std::memory_order_relaxed);

        // Slow blocks back to back add up (19 Dec 2026): what a block ran over puts the thread behind, a quicker one makes it back.
        behindNow = juce::jmax (0.0, behindNow + load - 1.0);
        runNow = load > 1.0 ? runNow + 1 : 0;

        if (behindNow > recentBehind.load (std::memory_order_relaxed))
            recentBehind.store (behindNow, std::memory_order_relaxed);

        if (runNow > recentRun.load (std::memory_order_relaxed))
            recentRun.store (runNow, std::memory_order_relaxed);

        if (load > peakLoad.load (std::memory_order_relaxed))
        {
            peakLoad.store (load, std::memory_order_relaxed);
            peakAtSeconds.store ((double) samplesCounted / currentSampleRate, std::memory_order_relaxed);
        }
    }
}

void AudioEngine::processBlock (const float* const* inputs, int numIns,
                                float* const* outputs, int numOuts, int numSamples) noexcept
{
    const rtwatch::Scope soundThreadWatch;

    // Dead silence must cost no more than sound (8 Dec 2026, Tom's 124% block with nothing plugged in): a filter or a
    // reverb tail fading towards nothing ends in numbers so small ("denormal") that the processor works on them about
    // ten times slower. For the length of this block such numbers count as zero, 300 dB and more below anything heard.
    const juce::ScopedNoDenormals tinyNumbersAreZero;

    // A runaway input must never leave the rig stuck (8 Dec 2026, Tom's feedback loop through the CQ: the mixer's own
    // sound came back in on a socket, went round until the numbers were beyond anything a filter can hold, and every
    // return stayed silent until the app was restarted). Nothing real is louder than a few times full level, so anything
    // wilder, or not a number at all, is held to that before the rig sees it. An ordinary input is not copied or touched.
    if (numSamples > 0 && numSamples <= scratchSize && ! tame.empty())
    {
        bool wild = false;
        const int n = juce::jmin (numIns, (int) tame.size());

        for (int ch = 0; ch < n; ++ch)
        {
            tamePtrs[(size_t) ch] = inputs[ch];

            if (inputs[ch] == nullptr)
                continue;

            bool bad = false;
            for (int k = 0; k < numSamples; ++k)
                bad = bad || ! (std::abs (inputs[ch][k]) <= wildLevel);      // written so that "not a number" is bad too

            if (bad)
            {
                auto* safe = tame[(size_t) ch].data();
                for (int k = 0; k < numSamples; ++k)
                {
                    const float v = inputs[ch][k];
                    safe[k] = std::isfinite (v) ? juce::jlimit (-wildLevel, wildLevel, v) : 0.0f;
                }
                tamePtrs[(size_t) ch] = safe;
                wild = true;
            }
        }

        if (wild)
        {
            wildBlocks.fetch_add (1, std::memory_order_relaxed);
            inputs = tamePtrs.data();
            numIns = n;
        }
    }

    processInner (inputs, numIns, outputs, numOuts, numSamples);

    // And whatever happens inside, a return never carries "not a number" to a loudspeaker.
    bool scrubbed = false;
    for (int ch = 0; ch < numOuts; ++ch)
        if (outputs[ch] != nullptr)
            for (int k = 0; k < numSamples; ++k)
                if (! std::isfinite (outputs[ch][k]))
                {
                    outputs[ch][k] = 0.0f;
                    scrubbed = true;
                }

    if (scrubbed)
        scrubbedBlocks.fetch_add (1, std::memory_order_relaxed);
}

void AudioEngine::processInner (const float* const* inputs, int numIns,
                                float* const* outputs, int numOuts, int numSamples) noexcept
{
    for (int ch = 0; ch < numOuts; ++ch)
        if (outputs[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputs[ch], numSamples);

    if (numSamples <= 0 || numSamples > scratchSize || (int) scratch.size() < scratchSize)
        return;

    // The interface's own sockets, as it sends them: the latency ping, the glitch check and play-through are tests of the
    // interface's sockets and work on these. Everything else works on the rig's sockets (just below).
    const float* const* unitIns = inputs;

    // The input layout (src/InputPatch.h, 12 Dec 2026): on the Scarlett its sockets are moved onto the rig's numbers (the
    // CQ12T's wiring, which every saved act, song and chain names), so In 1, the electric, is the rig's socket 8. Only
    // pointers are moved: no sample is copied or changed. Straight (the CQ, every other interface), this is skipped.
    // The Scarlett's Loopback (12 Dec 2026, src/InputPatch.h): its two inputs that carry the rig's own OUT 1 and 2 back are heard
    // as silence by everything below, so the main mix can never come back into itself through them, whatever an act says.
    if ((inputs::live() != inputs::Layout::straight || inputs::liveLoopback() >= 0) && (int) patchPtrs.size() >= numIns && (int) silentInput.size() >= numSamples)
    {
        for (int r = 0; r < numIns; ++r)
        {
            const int u = inputs::unitOf (r);
            patchPtrs[(size_t) r] = u >= 0 && u < numIns && unitIns[u] != nullptr && ! inputs::isLoopbackUnit (u) ? unitIns[u] : silentInput.data();
        }

        inputs = patchPtrs.data();
    }

    // Virtual soundcheck: a recording stands in for the sockets it was recorded from, so everything
    // below works on it as it would on Tom playing. Not playing, this reads one flag and changes nothing.
    const bool checkWasPlaying = checkCore.isPlaying();
    inputs = checkCore.feed (inputs, numIns, numSamples);

    // Loop blocks (LoopBlocks.h): a stretch of a recording going round, with its loops under it, stands in for the
    // sockets in the same way. Nothing going round, this reads one flag and changes nothing.
    const bool blocksWerePlaying = blocksCore.isPlaying();
    inputs = blocksCore.feed (inputs, numIns, numSamples);
    fxRack.lendBass (blocksWerePlaying ? blocksCore.bassFeed() : nullptr);

    // The looper presses of the recording that is playing, to be made again at their own samples.
    // Its kicks go straight to the kick pad, which is why this is before the kick pad's turn.
    const int numReplayed = ! replay.isArmed() ? 0
                              : blocksWerePlaying ? replay.pressesFor (blocksCore.blockStart(), blocksCore.blockTaken(), replayPresses.data(), (int) replayPresses.size())
                              : checkWasPlaying ? replay.pressesFor (checkCore.blockStart(), checkCore.blockTaken(), replayPresses.data(), (int) replayPresses.size()) : 0;

    for (int ch = 0; ch < juce::jmin (numIns, numMeteredInputs); ++ch)
        if (inputs[ch] != nullptr)
        {
            const auto peak = peakOf (inputs[ch], numSamples);
            raisePeak (inputPeaks[(size_t) ch], peak);
            raisePeak (remoteInputPeaks[(size_t) ch], peak);
            raisePeak (inputHeldPeaks[(size_t) ch], peak);

            if (peak >= inputClipLevel)
                inputClipCounts[(size_t) ch].fetch_add (1, std::memory_order_relaxed);
        }

    const auto output = [&] (int returnIndex) -> float*
    {
        const auto index = returnToOutput (returnIndex, numOuts, deviceIsCQ);
        return index >= 0 ? outputs[index] : nullptr;
    };

    // ---- the latency ping -------------------------------------------------
    const bool pinging = probe.isSounding();
    probe.process (unitIns, numIns, scratch.data(), numSamples);

    if (pinging)
    {
        // Any interface but the CQ has no USB stereo channel: every output it has, unless an order chose the returns (`audio.latency`, 11 Dec 2026).
        const auto mask = deviceIsCQ || pingChosen.load() ? pingMask.load() : 0xff;

        for (int r = 0; r < numReturns; ++r)
            if ((mask & (1 << r)) != 0)
                if (auto* out = output (r))
                    juce::FloatVectorOperations::copy (out, scratch.data(), numSamples);
    }

    // ---- the glitch check: its tone goes where the ping goes ------------------
    const bool checking = glitch.isOn() && ! pinging && ! measuring.load();

    if (checking)
    {
        glitch.process (unitIns, numIns, scratch.data(), numSamples);
        const auto mask = deviceIsCQ || pingChosen.load() ? pingMask.load() : 0xff;

        for (int r = 0; r < numReturns; ++r)
            if ((mask & (1 << r)) != 0)
                if (auto* out = output (r))
                    juce::FloatVectorOperations::copy (out, scratch.data(), numSamples);
    }

    // ---- play-through (silent while measuring or checking, so nothing can loop round) ----
    const auto mode = (PlayThrough) playMode.load();
    // The mixer listens to the sockets itself, so play-through stays quiet while it is on (it would double everything).
    const bool playing = mode != PlayThrough::off && ! pinging && ! checking && ! measuring.load() && ! mixCore.isOn();

    if (playing && mode == PlayThrough::straight)
    {
        for (int r = 0; r < juce::jmin (numReturns, numIns); ++r)
            if (auto* out = output (r); out != nullptr && unitIns[r] != nullptr)
                juce::FloatVectorOperations::copy (out, unitIns[r], numSamples);
    }
    else if (playing && mode == PlayThrough::mixToUsb)
    {
        juce::FloatVectorOperations::clear (mix.data(), numSamples);

        // Every input socket, but never the CQ's USB channels 11 to 16: those
        // carry copies of the mixer's own outputs, and would loop straight round.
        // On a Scarlett its Loopback is a copy of OUT 1 and 2, where this mix goes: never mix it in (17 Dec 2026).
        for (int ch = 0; ch < juce::jmin (cqAnalogueInputs, numIns); ++ch)
            if (unitIns[ch] != nullptr && (deviceIsCQ || ! inputs::isLoopbackUnit (ch)))
                juce::FloatVectorOperations::add (mix.data(), unitIns[ch], numSamples);

        const auto first = usbPairFirstReturn (deviceIsCQ);

        for (int r = first; r < first + 2; ++r)
            if (auto* out = output (r))
                juce::FloatVectorOperations::copy (out, mix.data(), numSamples);
    }

    // ---- the return check tone ----------------------------------------------
    if (const auto r = toneReturn.load(); r >= 0 && ! pinging && ! checking && ! measuring.load())
    {
        if (auto* out = output (r))
        {
            const auto step = juce::MathConstants<double>::twoPi * toneHz / juce::jmax (1.0, currentSampleRate);

            for (int i = 0; i < numSamples; ++i)
            {
                out[i] += toneLevel * (float) std::sin (tonePhase);
                tonePhase += step;
            }

            tonePhase = std::fmod (tonePhase, juce::MathConstants<double>::twoPi);
        }
    }

    // ---- the kick pad test: its kick goes straight onto a pair of returns ------------------
    {
        // A device with no USB stereo channel (anything smaller than the CQ) plays it on its first pair.
        // Its sound is made here and placed further down: on a socket (looper and mixer) or straight on the returns.
        juce::FloatVectorOperations::clear (kickBuf.data(), numSamples);
        const int piezo = kickCore.getPiezoSocket();
        kickCore.listen (piezo >= 0 && piezo < numIns ? inputs[piezo] : nullptr, numSamples, pinging || checking || measuring.load());
        kickCore.process (kickBuf.data(), nullptr, numSamples, pinging || checking || measuring.load());
    }

    const auto kickToReturns = [&]
    {
        const auto first = deviceIsCQ ? kickCore.getReturnPair() * 2 : 0;

        for (int side = 0; side < 2; ++side)
            if (auto* out = output (first + side))
                juce::FloatVectorOperations::add (out, kickBuf.data(), numSamples);
    };

    // ---- the effects: before the looper, so loops record them ------------------
    const bool quiet = pinging || checking || measuring.load();

    fxRack.setTempo (loopCore.tempoNow());

    // Where the block's time goes (effects/BlockLaps.h): each part presses its own laps, this presses the ones between.
    laps.mark (BlockLaps::rest);

    if (quiet)
        fxRack.bypassBlock (inputs, numIns, numSamples);
    else
        fxRack.process (inputs, numIns, numSamples);

    laps.mark (BlockLaps::rackRest);

    // ---- the looper: its loops come back on the returns ---------------------------
    if (! quiet)
    {
        float* loopOutputs[numLoopOutputs];

        for (int r = 0; r < numLoopOutputs; ++r)
            loopOutputs[r] = output (r);

        // A device with no USB stereo channel (anything smaller than the CQ) plays the loops on its first pair.
        if (numOuts < 16 && loopOutputs[4] == nullptr)
        {
            loopOutputs[4] = output (0);
            loopOutputs[5] = output (1);
        }

        // The mixer, when it is on, takes the chains and the loops in place of the returns. It stands
        // aside while the amp capture plays its test sound, which must reach its return untouched.
        const bool mixing = ! fxRack.captureSounding() && mixCore.startBlock (numSamples);

        // The break music (between sets): with the mixer on it joins the main output, after the
        // main mix is recorded; with it off it goes straight to a pair of returns. Silent, it adds nothing.
        // While Mute inputs is on nobody hears the playing, so it must not fade the music (Tom, 8 Dec 2026).
        // The same with the FOH mute on: he is playing to himself in a set break, and the music, silent with the room, should be there when he unmutes (Tom, 10 Dec 2026).
        breakCore.hear (inputs, mixing && (mixCore.inputsMuted() || mixCore.fohMuted()) ? 0 : numIns, numSamples);
        tunerCore.hear (inputs, numIns, numSamples);       // off, this reads one flag and returns
        const bool breakSounds = ! fxRack.captureSounding() && breakCore.render (numSamples);
        // Bluetooth on its own fader takes the break music's road. Off, it renders nothing and nothing here changes.
        const bool btSounds = ! fxRack.captureSounding() && btCore.render (numSamples);
        const bool music = breakSounds || btSounds;
        const float* musicLeft = breakSounds ? breakCore.left() : btCore.left();
        const float* musicRight = breakSounds ? breakCore.right() : btCore.right();

        if (breakSounds && btSounds)
        {
            juce::FloatVectorOperations::copy (musicL.data(), breakCore.left(), numSamples);
            juce::FloatVectorOperations::copy (musicR.data(), breakCore.right(), numSamples);
            juce::FloatVectorOperations::add (musicL.data(), btCore.left(), numSamples);
            juce::FloatVectorOperations::add (musicR.data(), btCore.right(), numSamples);
            musicLeft = musicL.data();
            musicRight = musicR.data();
        }
        const auto* afterEffects = fxRack.looperInputs (inputs, numIns);

        // The kick pad's kick joins its socket here, as a stomp box plugged in there would: after
        // the effects (the stomp has no chain), before the mixer channel and the looper.
        const int kickSocket = kickCore.getSocket();
        // A socket the interface does not have (Tom, 4 Dec 2026: the board's own pad needs no input of the
        // interface, so all eight of an eight-input interface are free for leads): the kick's socket is then
        // one inside the rig. The sockets are counted up to it, the ones between are empty, and the mixer
        // channel and the looper find the kick there as they would on a real socket.
        const bool inside = kickCore.isOn() && kickSocket >= numIns && kickSocket < numMixSockets && kickSocket < (int) withKick.size();
        const int numSockets = inside ? kickSocket + 1 : numIns;
        const float* const* rawSockets = inputs;

        if (inside)
        {
            for (int s = 0; s < numSockets; ++s)
            {
                withKick[(size_t) s] = s < numIns ? afterEffects[s] : nullptr;
                rawWide[(size_t) s] = s < numIns ? inputs[s] : nullptr;
            }

            afterEffects = withKick.data();
            rawSockets = rawWide.data();
        }

        const bool kickJoins = kickSocket >= 0 && kickSocket < numSockets && numSockets <= (int) withKick.size() && peakOf (kickBuf.data(), numSamples) > 0.0f;

        if (kickJoins)
        {
            if (! inside)
                for (int s = 0; s < numIns; ++s)
                    withKick[(size_t) s] = afterEffects[s];

            juce::FloatVectorOperations::copy (kickSock.data(), kickBuf.data(), numSamples);

            if (afterEffects[kickSocket] != nullptr)
                juce::FloatVectorOperations::add (kickSock.data(), afterEffects[kickSocket], numSamples);

            withKick[(size_t) kickSocket] = kickSock.data();
            afterEffects = withKick.data();
        }
        // The tuner's silence has to be known before the channels are worked on.
        if (mixing)
        {
            const auto quiet = tunerCore.silenceNow();
            mixCore.setTuning (quiet == Tuner::Silence::mainMix, quiet == Tuner::Silence::guitars, tunerCore.monitorsKeepGuitars());
        }

        // With the mixer on, the looper hears each channel after that channel's own processing.
        laps.mark (BlockLaps::rest);
        // Stereo from a chain (28 Dec 2026): the side signal of each socket's chain, for the mixer's stereo outputs only.
        // The looper and everything that is one signal get the chain's own sound, which this never touches.
        mixCore.setChainSides (fxRack.looperSides(), juce::jmin (numIns, fxRack.numLooperSides()));
        const auto* heard = mixing ? mixCore.stripChannels (afterEffects, numSockets, numSamples) : afterEffects;
        laps.mark (BlockLaps::mixRest);

        // Loops in stereo (28 Dec 2026): with the mixer on a loop also keeps the stereo part of what it was recorded from,
        // and plays it back beside the loop to the mixer's stereo outputs only. The loop itself is the one signal it was.
        if (mixing)
        {
            loopCore.setLaneBuses (mixCore.laneBuses(), numMixSockets, mixCore.strayBus());
            loopCore.setSides (mixCore.loopSides(), juce::jmin (numSockets, 64), mixCore.laneSideBuses(), numMixSockets);
            loopCore.setLayerStems (&mixCore.layerStems());     // a stem for every loop layer: does nothing until a recording asks

            // Raw layers (29 Dec 2026): the sockets as they came in. The kick on a socket inside the rig has no input
            // of the interface, so there the kick itself is the raw sound.
            const float* const* rawForLoops = rawSockets;

            if (inside && kickJoins && numSockets <= (int) rawLoop.size())
            {
                for (int s = 0; s < numSockets; ++s)
                    rawLoop[(size_t) s] = rawSockets[s];

                rawLoop[(size_t) kickSocket] = kickBuf.data();
                rawForLoops = rawLoop.data();
            }

            loopCore.setRawInputs (rawForLoops, numSockets);
        }
        else
        {
            loopCore.setLaneBuses (nullptr, 0, nullptr);
            loopCore.setSides (nullptr, 0, nullptr, 0);
            loopCore.setLayerStems (nullptr);
            loopCore.setRawInputs (nullptr, 0);
        }

        // Loop blocks: the looper says where each loop was played, in the time of the recording that is playing or being made.
        {
            const auto pass = checkCore.passFrames();
            loopCore.setSpanClock (checkWasPlaying && checkCore.blockTaken() > 0 && pass > 0 ? checkCore.blockStart() % pass
                                     : ! checkWasPlaying && mixCore.recorder().isRecording() ? mixCore.recorder().samplesNow()
                                     : Looper::noSpanClock);
        }

        loopCore.setTimedPresses (replayPresses.data(), numReplayed);
        loopCore.process (heard, numSockets, loopOutputs, numSamples);
        if (mixing)
            mixCore.setLoopSidesPlayed (loopCore.sideBusesPlayed());
        fxRack.setLoopBank (loopCore.bankNow());     // FX switches by bank (27 Dec 2026): one number for the next press
        laps.mark (BlockLaps::looper);

        if (mixing)
        {
            mixCore.setTempo (fxRack.effectsTempo());
            mixCore.setBreakFeed (music ? musicLeft : nullptr, music ? musicRight : nullptr);
            mixCore.process (rawSockets, afterEffects, numSockets, numSamples);
            mixCore.addOutputs (output, numSamples);
            if (! deviceIsCQ)       // Studio: the recording mix on OUT 1 and 2 (off: touches nothing)
                mixCore.studioOut (output (0), output (1), numSamples);

            // The phone feed (14 Dec 2026): on two outputs past the rig's eight returns, never on a CQ.
            if (const int ph = mixCore.phoneOutput(); ph >= 0 && ! deviceIsCQ)
                mixCore.addPhone (ph < numOuts ? outputs[ph] : nullptr, ph + 1 < numOuts ? outputs[ph + 1] : nullptr, numSamples);

            laps.mark (BlockLaps::mixRest);
        }
        else
        {
            mixCore.recordWithoutMixing (rawSockets, afterEffects, numSockets, numSamples);     // not recording, this reads one flag and returns
            fxRack.addOutputs (output, numSamples);

            // Nothing plays a bare socket while the mixer is off, so the kick goes to its returns as before.
            if (kickJoins)
                kickToReturns();

            if (music)
            {
                const auto first = deviceIsCQ ? breakCore.returnPair() * 2 : 0;

                if (auto* out = output (first))
                    juce::FloatVectorOperations::add (out, musicLeft, numSamples);
                if (auto* out = output (first + 1))
                    juce::FloatVectorOperations::add (out, musicRight, numSamples);
            }
        }

        // While recording, every looper press is noted with its sample, so a soundcheck can make it again.
        replay.noteBlock (loopCore, kickCore, mixCore.recorder().isRecording(), mixCore.recorder().samplesNow(), numSamples, currentSampleRate);

        if (! kickJoins)
            kickToReturns();
    }
    else
        kickToReturns();

    // ---- the amp capture (13 Dec 2026): while its test sound or the level match's tone plays, that is ALL the rig plays.
    // A capture wants a quiet room (a microphone on a cabinet hears everything), and nothing else may reach the amp's input.
    // Never at a gig; off, this reads one flag and changes no sample.
    if (fxRack.capturedThisBlock())
    {
        for (int ch = 0; ch < numOuts; ++ch)
            if (outputs[ch] != nullptr)
                juce::FloatVectorOperations::clear (outputs[ch], numSamples);

        fxRack.writeCaptureOutputs (output, numSamples);
    }

    // ---- the Tune vocal page (28 Dec 2026, docs/vocal-tune.md): while it plays, the vocal alone is all the rig plays, on
    // OUT 1 and 2, so Tom hears every turn of a knob on the voice by itself. It is never started while recording, soundchecking,
    // capturing or on a CQ, and it stops when one of those begins. Not playing, this reads one flag and changes no sample.
    else if (tuneCore.sounding())
    {
        for (int ch = 0; ch < numOuts; ++ch)
            if (outputs[ch] != nullptr)
                juce::FloatVectorOperations::clear (outputs[ch], numSamples);

        tuneCore.addTo (output (0), output (1), numSamples);
    }

    // ---- meters, clipping and the feedback guard ----------------------------
    float loudest = 0.0f;

    for (int r = 0; r < numReturns; ++r)
    {
        if (auto* out = output (r))
        {
            const auto peak = peakOf (out, numSamples);
            juce::FloatVectorOperations::clip (out, out, -1.0f, 1.0f, numSamples);
            raisePeak (returnPeaks[(size_t) r], juce::jmin (1.0f, peak));
            loudest = juce::jmax (loudest, peak);
        }
    }

    // Play-through stuck at full level for a quarter of a second is a feedback
    // howl, not music: switch it off before it gets any louder.
    hotSamples = playing && loudest >= 0.99f ? hotSamples + numSamples : 0;

    if (hotSamples > currentSampleRate * 0.25)
    {
        playMode.store ((int) PlayThrough::off);
        guardTripped.store (true);
        hotSamples = 0;
    }
}

//==============================================================================
namespace
{
    juce::File rememberedTimingFile()
    {
        // "-2": figures saved by earlier builds could include a microphone hearing a speaker, so they are left behind.
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig").getChildFile ("loop-timing-2.txt");
    }

    juce::File driverDelayFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig").getChildFile ("driver-delay.txt");
    }

    constexpr double driverDelaySlackMs = 6.0;
}

void AudioEngine::loadRemembered()
{
    if (rememberedLoaded || simulated)
        return;

    rememberedLoaded = true;

    for (const auto& line : juce::StringArray::fromLines (rememberedTimingFile().loadFileAsString()))
    {
        const auto parts = juce::StringArray::fromTokens (line, " ", {});

        if (parts.size() == 4 && parts[0].getIntValue() > 0 && parts[1].getIntValue() > 0 && parts[3].getIntValue() > 0)
            remembered.push_back ({ parts[0].getIntValue(), parts[1].getIntValue(), parts[2].getIntValue(), parts[3].getIntValue() });
    }
}

void AudioEngine::remember (int samples)
{
    if (simulated || device == nullptr || samples <= 0)
        return;

    loadRemembered();
    const RememberedTiming entry { juce::roundToInt (currentSampleRate), currentBufferSize, driverLatencySamples(), samples };

    bool found = false;

    for (auto& r : remembered)
    {
        if (r.rate == entry.rate && r.buffer == entry.buffer && r.driver == entry.driver)
        {
            if (r.samples == entry.samples)
                return;     // nothing new: this is called twice a second

            r.samples = entry.samples;
            found = true;
        }
    }

    if (! found)
        remembered.push_back (entry);

    juce::StringArray lines;

    for (const auto& r : remembered)
        lines.add (juce::String (r.rate) + " " + juce::String (r.buffer) + " " + juce::String (r.driver) + " " + juce::String (r.samples));

    const auto file = rememberedTimingFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithText (lines.joinIntoString ("\n") + "\n");
}

const DriverDelayNote* driverDelayGrown (const std::vector<DriverDelayNote>& history, int rate, int buffer, int totalNow)
{
    const DriverDelayNote* lowest = nullptr;

    for (const auto& n : history)
        if (n.rate == rate && n.buffer == buffer && n.total() > 0 && (lowest == nullptr || n.total() < lowest->total()))
            lowest = &n;

    // Safe mode adds about 3 ms on the CQ, which is expected. Twice that is not.
    if (lowest == nullptr || rate <= 0 || (totalNow - lowest->total()) * 1000.0 / rate <= driverDelaySlackMs)
        return nullptr;

    return lowest;
}

void AudioEngine::noteDriverDelay()
{
    if (simulated || device == nullptr || currentSampleRate <= 0.0)
        return;

    const auto file = driverDelayFile();

    if (! driverHistoryLoaded)
    {
        driverHistoryLoaded = true;

        for (const auto& line : juce::StringArray::fromLines (file.loadFileAsString()))
        {
            const auto parts = juce::StringArray::fromTokens (line, " ", {});

            if (parts.size() == 5 && parts[0].getIntValue() > 0 && parts[1].getIntValue() > 0)
                driverHistory.push_back ({ parts[0].getIntValue(), parts[1].getIntValue(), parts[2].getIntValue(),
                                           parts[3].getIntValue(), parts[4].getLargeIntValue() });
        }
    }

    DriverDelayNote now { juce::roundToInt (currentSampleRate), currentBufferSize, device->getInputLatencyInSamples(),
                          device->getOutputLatencyInSamples(), juce::Time::currentTimeMillis() };

    if (now.total() <= 0)
        return;

    for (const auto& n : driverHistory)
        if (n.rate == now.rate && n.buffer == now.buffer && n.inSamples == now.inSamples && n.outSamples == now.outSamples)
            return;

    driverHistory.push_back (now);

    while (driverHistory.size() > 60)
        driverHistory.erase (driverHistory.begin());

    juce::StringArray lines;

    for (const auto& n : driverHistory)
        lines.add (juce::String (n.rate) + " " + juce::String (n.buffer) + " " + juce::String (n.inSamples) + " "
                     + juce::String (n.outSamples) + " " + juce::String (n.firstSeenMs));

    file.getParentDirectory().createDirectory();
    file.replaceWithText (lines.joinIntoString ("\n") + "\n");
}

juce::String AudioEngine::driverDelayWarning()
{
    if (simulated || device == nullptr || currentSampleRate <= 0.0)
        return {};

    noteDriverDelay();
    const auto* before = driverDelayGrown (driverHistory, juce::roundToInt (currentSampleRate), currentBufferSize, driverLatencySamples());

    if (before == nullptr)
        return {};

    const auto oneDp = [] (double v) { return juce::String (v, 1); };
    return "DELAY HIGHER THAN BEFORE: the interface's driver says " + oneDp (driverLatencySamples() * 1000.0 / currentSampleRate)
             + " ms now. At this same setting it said " + oneDp (before->ms()) + " ms on "
             + juce::Time (before->firstSeenMs).toString (true, false) + ". Loops still line up, but play-through will feel late. "
               "Restarting the computer is the first thing to try.";
}

AudioEngine::LoopTiming AudioEngine::updateLoopTiming()
{
    LoopTiming timing;

    if (currentSampleRate <= 0.0)
        return timing;

    noteDriverDelay();

    // A loop has to come back out exactly one loop after it was played. A sound takes the
    // round trip to get into the computer and back out again, so each recording is shifted
    // earlier by that much, less the short delay the live sound itself has through the mixer.
    const LatencyRow* measured = nullptr;

    for (const auto& row : rows)
        if (row.best >= 0 && row.bufferSize == currentBufferSize && juce::approximatelyEqual (row.sampleRate, currentSampleRate))
            measured = &row;

    const auto msToSamples = [this] (double ms) { return juce::roundToInt (ms * currentSampleRate / 1000.0); };

    if (measured != nullptr)
    {
        const auto roundTrip = measured->heard[(size_t) measured->best].medianSamples;
        timing.baseSamples = roundTrip - (deviceIsCQ ? msToSamples (measured->bestIsAnalogue ? cqThroughMs : cqMixMs) : 0);
        timing.source = measured->bestIsAnalogue ? "the latency test at this buffer size"
                                                 : "the latency test at this buffer size (no cable, so the copy inside the mixer)";
        timing.measured = true;
        remember (timing.baseSamples);
    }
    else if (const auto* kept = [this]() -> const RememberedTiming*
             {
                 loadRemembered();

                 for (const auto& r : remembered)
                     if (r.rate == juce::roundToInt (currentSampleRate) && r.buffer == currentBufferSize && r.driver == driverLatencySamples())
                         return &r;

                 return nullptr;
             }())
    {
        timing.baseSamples = kept->samples;
        timing.source = "the latency test at this setting, remembered from before";
        timing.measured = true;
    }
    else if (const auto driver = driverLatencySamples(); driver > 0)
    {
        timing.baseSamples = driver - (deviceIsCQ ? msToSamples (cqThroughMs) : 0);
        timing.source = "the driver's own figure (press Measure latency on the first tab for a measured one)";
    }
    else
    {
        timing.source = "nothing: no figure from the driver and no latency test yet";
    }

    timing.baseSamples = juce::jmax (0, timing.baseSamples);
    timing.samples = juce::jmax (0, timing.baseSamples + msToSamples (loopTrimMs));
    loopCore.setCompensation (timing.samples);
    return timing;
}

juce::String AudioEngine::latencyText() const
{
    juce::StringArray lines;
    const auto add = [&lines] (const juce::String& line = {}) { lines.add (line); };

    add ("STAGE 1: AUDIO AND LATENCY");
    add ("--------------------------");

    if (! isOpen())
    {
        add ("Audio device: none running."
               + (errorText.isNotEmpty() ? " Last problem: " + errorText : juce::String()));
    }
    else
    {
        add ("Audio device: " + choice.label() + ", " + juce::String (currentSampleRate, 0) + " Hz, "
               + juce::String (currentBufferSize) + "-sample buffer, "
               + juce::String (currentInputs) + " in / " + juce::String (currentOutputs) + " out");

        if (const auto slow = slowBufferWarning(); slow.isNotEmpty())
            add ("  WARNING: " + slow);

       #if JUCE_LINUX
        if (device != nullptr)
        {
            const auto state = rtState.load();

            if (state == 1)
                add ("Audio thread: realtime, priority " + juce::String (rtPriority.load()) + ".");
            else if (state == -1)
                add ("Audio thread: NOT realtime (the system said: " + juce::String (std::strerror (rtError.load()))
                       + "). Run linux/install.sh, then log out and back in. See docs/linux-setup.md.");
            else
                add ("Audio thread: not started yet.");
        }
       #elif JUCE_WINDOWS
        if (device != nullptr)
        {
            if (rtState.load() != 1)
            {
                add ("Audio thread: not started yet.");
            }
            else
            {
                const auto& t = winTuning;
                add ("Audio thread: Pro Audio scheduling "
                       + (t.proAudio ? juce::String ("on")
                          // 1552: the thread is already in a multimedia task, so the driver asked first. Nothing is wrong.
                          : t.proAudioError == 1552 ? juce::String ("already on (the driver set it itself)")
                          : "REFUSED (Windows error " + juce::String ((juce::int64) t.proAudioError) + ")")
                       + ", power saving " + juce::String (t.threadPowerSavingOff ? "off" : "NOT turned off") + " for it"
                       + " and " + juce::String (t.appPowerSavingOff ? "off" : "NOT turned off") + " for the app"
                       + ([] { int f = 0, s = 0; AudioThreadOs::coreCounts (f, s); return f > 0 && s > 0; }() ? juce::String (t.fastCoresAsked ? ", kept on the fast cores" : ", NOT kept on the fast cores (Windows said no)") : juce::String())
                       + ", priority " + juce::String (t.priorityBefore) + " -> " + juce::String (t.priorityAfter) + ".");
            }
        }
       #endif

        {
            int fast = 0, slow = 0;
            AudioThreadOs::coreCounts (fast, slow);

            if (fast > 0 && slow > 0)
                add ("Processor: hybrid, " + juce::String (fast) + " fast (performance) and " + juce::String (slow)
                       + " slow (efficiency) threads.");
        }

        if (device != nullptr)
            add ("Driver's own latency figure: in " + ms (device->getInputLatencyInSamples() * 1000.0 / currentSampleRate)
                   + " + out " + ms (device->getOutputLatencyInSamples() * 1000.0 / currentSampleRate)
                   + " = " + ms (driverLatencySamples() * 1000.0 / currentSampleRate));

        if (startNudge.isNotEmpty())
            add ("  " + startNudge);

        if (scarlettReopenNote.isNotEmpty())
            add ("  " + scarlettReopenNote);

        if (channelNote.isNotEmpty())
            add ("  " + channelNote);

        // Which of the interface's sockets is which of the rig's (src/InputPatch.h, 12 Dec 2026).
        if (device != nullptr)
            add (inputs::reportLine() + (inputs::isScarlett (choice.deviceName) && ! scarlettWanted ? " (Scarlett layout switched off by hand.)" : juce::String()));
            if (const int lb = inputs::liveLoopback(); lb >= 0)
                add ("Loopback: the interface's inputs " + juce::String (lb + 1) + " and " + juce::String (lb + 2) + " are its Loopback (a copy of OUT 1 and 2); "
                     "the rig hears them as silence, so the mix can never come back into itself through them."
                     + (loopbackWarnings().isEmpty() ? juce::String() : " IN USE: " + loopbackWarnings().joinIntoString (" ")));
        if (const auto bassWarn = bassChannelWarning(); bassWarn.isNotEmpty())
            add (bassWarn);

        if (! simulated)
        {
            if (const auto* before = driverDelayGrown (driverHistory, juce::roundToInt (currentSampleRate), currentBufferSize, driverLatencySamples()))
                add ("  DELAY HIGHER THAN BEFORE: at this same sample rate and buffer the driver said "
                       + ms (before->ms()) + " on " + juce::Time (before->firstSeenMs).toString (true, true, false, true) + ".");

            if (! driverHistory.empty())
            {
                add ("Driver's delay figures seen so far (each with when it was first seen):");

                for (const auto& n : driverHistory)
                    add ("  " + juce::Time (n.firstSeenMs).toString (true, true, false, true) + ": " + juce::String (n.rate) + " Hz, buffer "
                           + juce::String (n.buffer) + ": in " + ms (n.inSamples * 1000.0 / n.rate) + " + out " + ms (n.outSamples * 1000.0 / n.rate)
                           + " = " + ms (n.ms()));
            }
        }
    }

    add();

    if (rows.empty())
    {
        add ("Latency test: not run yet.");
    }
    else
    {
        juce::StringArray pingOn;

        for (int r = 0; r < numReturns; ++r)
            if ((pingMask.load() & (1 << r)) != 0)
                pingOn.add (juce::String (r + 1));

        add ("Latency test (ping sent on return " + pingOn.joinIntoString ("+") + ", "
               + juce::String (pingsPerRow) + " pings per buffer size):");

        for (const auto& row : rows)
        {
            const auto head = "  Buffer " + juce::String (row.bufferSize).paddedRight (' ', 5);

            if (row.best < 0)
            {
                add (head + "ping not heard on any input."
                       + (row.problem.isNotEmpty() ? " " + row.problem : juce::String()));
                continue;
            }

            const auto& best = row.heard[(size_t) row.best];

            add (head + "round trip " + ms (row.ms (best.medianSamples)) + " (" + juce::String (best.medianSamples)
                   + " samples), heard on " + inputName (best.input, deviceIsCQ)
                   + " at " + juce::String (juce::roundToInt (best.levelDb)) + " dB");
            add ("               " + juce::String (best.pingsHeard) + " of " + juce::String (row.pingsSent)
                   + " pings, fastest " + juce::String (best.minSamples) + " and slowest " + juce::String (best.maxSamples)
                   + " samples; driver's own figure " + ms (row.ms (row.driverSamples))
                   + "; dropouts during the test: " + juce::String (row.dropouts));

            if (row.acousticInput >= 0)
                add ("               NOTE: " + inputName (row.acousticInput, deviceIsCQ) + " heard the ping " + ms (row.ms (row.acousticSamples))
                     + " after it was sent, too late to be a cable: a microphone or pickup hearing a speaker. "
                     "It was set aside and the copy inside the mixer used instead.");
            else if (! row.bestIsAnalogue)
                add ("               NOTE: no input socket heard the ping, so this is the copy that came back inside "
                     "the mixer. It leaves out the mixer's converters. Check the loopback cable.");

            juce::StringArray others;

            for (int i = 0; i < (int) row.heard.size(); ++i)
                if (i != row.best)
                    others.add (inputName (row.heard[(size_t) i].input, deviceIsCQ) + " "
                                  + ms (row.ms (row.heard[(size_t) i].medianSamples)) + " at "
                                  + juce::String (juce::roundToInt (row.heard[(size_t) i].levelDb)) + " dB");

            if (! others.isEmpty())
                add ("               also heard on: " + others.joinIntoString ("; "));

            if (row.problem.isNotEmpty())
                add ("               " + row.problem);
        }
    }

    return lines.joinIntoString ("\n") + "\n";
}

juce::String AudioEngine::dropoutText() const
{
    juce::StringArray lines;
    const auto add = [&lines] (const juce::String& line = {}) { lines.add (line); };

    const auto mode = playThrough();
    const auto stats = dropoutStats();
    const auto seconds = (int) stats.seconds;

    add ("Play-through: " + juce::String (mode == PlayThrough::off ? "off"
                                           : mode == PlayThrough::straight ? "each input to its own return"
                                                                           : "inputs 1 to 10 mixed to the USB stereo channel")
           + (guardTripped.load() ? "  (SWITCHED OFF BY THE FEEDBACK GUARD)" : ""));
    add (device == nullptr && ! simulated
           ? juce::String ("Dropout watch, not running (no audio device is open):")        // was "running for 29959255 min": the watch's clock starts at an open
           : "Dropout watch, running for " + juce::String (seconds / 60) + " min " + juce::String (seconds % 60) + " s:");
    add ("  Dropouts counted by the driver: "
           + (stats.driverDropouts < 0 ? juce::String ("not reported") : juce::String (stats.driverDropouts)));
    add ("  Late blocks of audio: " + juce::String (stats.lateCallbacks)
           + " (longest wait " + ms (stats.worstGapMs) + ", normal is " + ms (stats.expectedGapMs) + ")");
    add ("  Runaway input held back: " + juce::String (wildBlocks.load()) + " blocks (an input far louder than full level, as a feedback loop makes)"
           + (scrubbedBlocks.load() > 0 ? "; returns cleaned of bad numbers: " + juce::String (scrubbedBlocks.load()) + " blocks" : juce::String()));
    add ("  Busiest moment: " + juce::String (stats.peakLoad * 100.0, 1) + "% of the time available");

    // One block, the worst since the watch began. Over 100% means that one block took longer than its own time; the driver's
    // own buffer covers one now and then (a late block or a driver dropout is what a click looks like). How many says which it is.
    const auto at = (int) stats.peakAtSeconds;
    add ("  That was " + juce::String (at / 60) + " min " + juce::String (at % 60) + " s into the watch. Blocks that took longer than their own time: "
           + juce::String (stats.overTimeBlocks) + " of " + juce::String (stats.blocks));

    {
        int fast = 0, slow = 0;
        AudioThreadOs::coreCounts (fast, slow);

       #if JUCE_LINUX
        // Was a slow block the app's own work, or the system holding the thread up? (9 Dec 2026)
        add ("  Of those, the thread's own work ran long in " + juce::String (overTimeWorking.load()) + " and the thread was held up by the system in "
               + juce::String (overTimeHeld.load()) + ".");
        add ("  The audio thread since the watch began: pushed aside " + juce::String (threadPushedAside.load()) + " times, "
               + juce::String (threadFaults.load()) + " page faults, " + juce::String (threadBigFaults.load()) + " from the drive.");
        {
            // What the computer has been told about CPU speed, read when the report is made (Tom's W1, 9 Dec 2026:
            // the desktop's Power Mode was still Balanced although the install had asked for full speed).
            auto readAll = [] (const char* leaf)
            {
                juce::StringArray seen;
                for (int c = 0; c < 256; ++c)
                {
                    const juce::File f ("/sys/devices/system/cpu/cpu" + juce::String (c) + "/cpufreq/" + leaf);
                    if (! f.existsAsFile()) break;
                    seen.addIfNotAlreadyThere (f.loadFileAsString().trim());
                }
                return seen.isEmpty() ? juce::String ("not readable") : seen.joinIntoString (" and ");
            };
            add ("  CPU speed setting: " + readAll ("scaling_governor") + "; power preference: " + readAll ("energy_performance_preference")
                 + " (the rig wants performance for both).");
        }
        {
            // What the slow blocks had in common, and what the processor is set up to do (9 Dec 2026, `SlowBlockWatch.h`).
            const auto w = slowWatch.summary();
            const auto n = [] (std::int64_t v) { return juce::String ((juce::int64) v); };
            const auto pc = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
            const auto pieceName = [this] (int piece) -> juce::String
            {
                if (piece < BlockLaps::rackRest)        return fxRack.slotName (piece / BlockLaps::slotsTimed, piece % BlockLaps::slotsTimed);
                if (piece == BlockLaps::rackRest)       return "the effects rack's own work";
                if (piece < BlockLaps::looper)          return "channel " + mixCore.channelName (piece - BlockLaps::strip) + " (its own processing)";
                if (piece == BlockLaps::looper)         return "the looper";
                if (piece < BlockLaps::mixFx)           return "channel " + mixCore.channelName (piece - BlockLaps::mixChannel) + " (loops, fader, sends)";
                if (piece < BlockLaps::mixOutput)       return "mixer effect " + juce::String (piece - BlockLaps::mixFx + 1);
                if (piece < BlockLaps::mixRest)         return "output " + mixOutputName (piece - BlockLaps::mixOutput);
                if (piece == BlockLaps::mixRest)        return "the mixer's other work";
                return "everything else";
            };

            add ("  Speed switches: keep the processor awake " + juce::String (awakeWanted ? (CpuAwake::state() == 1 ? "ON" : "asked, REFUSED") : "off")
                   + "; sound work on one core " + (oneCoreWanted ? (w.oneCore >= 0 ? "ON (core " + juce::String (w.oneCore) + ")"
                                                                                    : w.oneCoreError != 0 ? "asked, REFUSED (" + juce::String (std::strerror (w.oneCoreError)) + ")"
                                                                                                          : juce::String ("asked"))
                                                                  : juce::String ("off")) + ".");

            if (w.supported)
            {
                add ("  Looked at " + n (w.blocks) + " blocks: " + n (w.slow) + " slow. The thread changed core " + n (w.moves) + " times.");
                add ("  Processor speed at the start of a block: " + pc (w.meanSpeed) + " of its best on average, " + pc (w.lowestSpeed)
                       + " at the lowest (test sum's best time " + juce::String (w.bestSumNs, 0) + " ns).");
                add ("  Of the slow blocks: processor running slowly in " + n (w.slowCpu) + ", just moved to another core in " + n (w.slowMoved)
                       + ", pushed aside in " + n (w.slowPushed) + ", waited for something in " + n (w.slowWaited) + ", fetched memory in " + n (w.slowFetched)
                       + ", clock ran on while the thread did not in " + n (w.slowHeld) + ", none of these in " + n (w.slowPlain) + ".");

                for (int i = 0; i < w.worstCount; ++i)
                {
                    const auto& r = w.worst[i];
                    add ("    " + juce::String (i + 1) + ". " + juce::String (r.wallMs, 2) + " ms (" + juce::String (juce::roundToInt (r.loadPercent)) + "%) at "
                           + juce::String ((int) r.atSeconds / 60) + ":" + juce::String ((int) r.atSeconds % 60).paddedLeft ('0', 2)
                           + ": worked " + juce::String (r.workedMs, 2) + " ms, core " + juce::String (r.core)
                           + (r.coreBefore >= 0 && r.coreBefore != r.core ? " (from " + juce::String (r.coreBefore) + ")" : juce::String())
                           + ", speed " + pc (r.speedStart) + " then " + pc (r.speedEnd)
                           + ", pushed aside " + juce::String (r.pushed) + ", waited " + juce::String (r.waited) + ", memory fetched " + juce::String (r.faults));

                    // Where its time went (17 Dec 2026): the pieces furthest over their usual time.
                    juce::StringArray hot;
                    for (const auto& h : r.hot)
                        if (h.piece >= 0)
                            hot.add (pieceName (h.piece) + " " + juce::String (h.ms, 2) + " ms (usually " + juce::String (h.usualMs, 2) + ")");

                    if (! hot.isEmpty())
                        add ("       the block usually takes " + juce::String (r.usualTotalMs, 2) + " ms; longest over their usual: " + hot.joinIntoString ("; "));
                }

                if (w.lapped)
                {
                    // The same piece every time is that piece's own work coming in bursts; a different piece each time is the
                    // processor standing still for a moment under whatever happened to be running.
                    juce::StringArray where;
                    for (int i = 0; i < BlockLaps::count; ++i)
                        if (w.slowIn[i] > 0)
                            where.add (pieceName (i) + " " + juce::String (w.slowIn[i]));

                    if (w.slow > 0)
                        add ("  Where the slow blocks lost their time (one piece took half or more of the extra): "
                               + (where.isEmpty() ? juce::String ("no one piece") : where.joinIntoString (", "))
                               + "; spread over several pieces " + n (w.slowSpread) + ".");

                    double chainsMs = 0.0, stripMs = 0.0, mixMs = 0.0, all = 0.0;
                    for (int i = 0; i < BlockLaps::count; ++i)
                    {
                        all += w.usualMs[i];
                        if (i < BlockLaps::strip)                                         chainsMs += w.usualMs[i];
                        else if (i < BlockLaps::looper)                                   stripMs += w.usualMs[i];
                        else if (i >= BlockLaps::mixChannel && i < BlockLaps::rest)       mixMs += w.usualMs[i];
                    }
                    add ("  A usual block: " + juce::String (all, 3) + " ms (the effects " + juce::String (chainsMs, 3) + ", the mixer's channels before the looper "
                           + juce::String (stripMs, 3) + ", the looper " + juce::String (w.usualMs[BlockLaps::looper], 3) + ", the rest of the mixer " + juce::String (mixMs, 3)
                           + ", everything else " + juce::String (w.usualMs[BlockLaps::rest], 3) + ").");
                }
            }

            for (const auto& line : processorFacts())
                add ("  " + juce::String (line));
        }
        add (juce::String ("  Memory: ") + (memoryLockState == 1 ? juce::String ("locked in place (never fetched from the drive mid-song).")
                                          : memoryLockState == -1 ? "NOT locked (the system said: " + juce::String (std::strerror (memoryLockError)) + ")."
                                          : juce::String ("not asked.")));
       #endif

        // Says whether Windows put the audio on its slow cores, and whether that is where blocks ran over.
        if (fast > 0 && slow > 0)
            add ("  On slow (efficiency) cores: " + juce::String (stats.blocksOnSlowCores) + " of " + juce::String (stats.blocks)
                   + " blocks, and " + juce::String (stats.overTimeOnSlowCores) + " of the " + juce::String (stats.overTimeBlocks)
                   + " that took longer than their own time.");
    }

    const auto found = glitchStats();
    const auto clock = [] (double s) { const auto whole = (int) s; return juce::String (whole / 60) + ":" + juce::String (whole % 60).paddedLeft ('0', 2); };

    const bool stopped = found.state == GlitchStats::State::off;

    if (stopped && found.seconds <= 0.0)
    {
        add ("Glitch check: off.");
    }
    else if (found.state == GlitchStats::State::notHeard)
    {
        add (found.onlyInput >= 0 ? "Glitch check: on, watching only " + inputName (found.onlyInput, deviceIsCQ) + ", but the tone is not coming back cleanly there."
                                  : juce::String ("Glitch check: on, but the tone is not coming back cleanly on any input."));
        // What each input had at the last look (12 Dec 2026, the W1 after the Scarlett's firmware 3.0): an input is trusted only
        // above -50 dB with everything that is not the tone under 2% of it.
        juce::String looked;
        for (size_t i = 0; i < found.lookedDb.size(); ++i)
            if (found.lookedDb[i] > -60.0f)
                looked << (looked.isEmpty() ? "" : "; ") << inputName ((int) i, deviceIsCQ) << " " << juce::String (found.lookedDb[i], 1) << " dB, background "
                       << juce::String (found.lookedBackground[i], 1) << "%";
        add ("  Last look (trusted only above -50 dB with background under 2%): " + (looked.isNotEmpty() ? looked : juce::String ("every input under -60 dB")) + ".");
    }
    else if (found.state == GlitchStats::State::listening && found.seconds <= 0.0)
    {
        add ("Glitch check: on, listening for the tone.");
    }
    else
    {
        add (juce::String (stopped ? "Glitch check (stopped now; this is the last run), tone watched for "
                                   : "Glitch check, tone watched for ") + clock (found.seconds) + ", heard on " + inputName (found.input, deviceIsCQ)
               + " at " + juce::String (juce::roundToInt (found.levelDb)) + " dB (background "
               + juce::String (found.backgroundPercent, 2) + "% of the tone" + (found.onlyInput >= 0 ? juce::String ("; that input was asked for") : juce::String()) + "):");
        add ("  Glitches heard: " + juce::String (found.glitches)
               + (found.breaks > found.glitches ? " (" + juce::String (found.breaks) + " separate breaks; breaks less than a second apart count as one glitch)" : juce::String())
               + (found.lostSeconds >= 0.05 ? "; tone missing altogether for " + juce::String (found.lostSeconds, 1) + " s" : juce::String()));

        for (size_t i = 0; i < found.times.size(); ++i)
        {
            const auto breaks = found.breaksEach[i];

            add ("    at " + clock (found.times[i]) + ": "
                   + (breaks <= 1 ? juce::String ("a single break")
                      : breaks < 5 ? juce::String (breaks) + " breaks close together"
                                   : "a burst of " + juce::String (breaks) + " breaks (a long glitch, or another sound getting into "
                                     "what the check hears, such as a lead being plugged or unplugged)"));
        }

        if (found.glitches > (int) found.times.size())
            add ("    and " + juce::String (found.glitches - (int) found.times.size()) + " more after that");

        if (! found.analogue && deviceIsCQ)
            add ("  NOTE: heard on the copy inside the mixer, not through a cable. That still covers the USB link both ways.");
        else if (! found.analogue && found.input >= 0)
            add ("  NOTE: heard on the interface's Loopback (its own copy of what it is sent), not through a cable. A break there may not be heard at the sockets: "
                 "a lead from an output into a line input, and the order audio.glitch with \"input\", tells which.");

        if (found.state == GlitchStats::State::listening)
            add ("  The tone has gone missing: listening for it again.");
    }

    return lines.joinIntoString ("\n") + "\n";
}

} // namespace gigrig
