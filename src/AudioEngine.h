#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include "AudioThreadOs.h"
#include "SlowBlockWatch.h"
#include "BreakMusic.h"
#include "BluetoothChannel.h"
#include "PreampControl.h"
#include "Tuner.h"
#include "GigMode.h"
#include "Soundcheck.h"
#include "tune/TuneSession.h"
#include "ClientCopy.h"
#include "DriveUpload.h"
#include "MasterPlayer.h"
#include "MixMoves.h"
#include "SoundcheckDeck.h"
#include "LoopBlocks.h"
#include "LoopReplay.h"
#include "Backup.h"
#include "RecordingLibrary.h"
#include "EffectsRack.h"
#include "GlitchWatch.h"
#include "KickPad.h"
#include "LatencyProbe.h"
#include "Looper.h"
#include "Mixer.h"

#include <array>
#include <atomic>
#include <vector>

namespace gigrig
{

/** The rig sends 8 signals back to the mixer ("returns"). On the CQ12T they
    travel on USB channels 9 to 16, which arrive on mixer channels 9 and 10,
    ST1, the USB stereo channel and the Bluetooth stereo channel. */
constexpr int numReturns = 8;
constexpr int numMeteredInputs = 16;

/** Which device output carries a return, or -1 if the device has too few. */
int returnToOutput (int returnIndex, int numOutputs, bool cq = true) noexcept;     // cq false: return N on output N, whatever the count

/** "Return 3 (ST1 left)": the return and the CQ channel it lands on. */
juce::String returnName (int returnIndex);
/** The same on the interface in use: the CQ's channel, or on any other "Return 3 (Out 3)" / "Return 5 (IEM 1 L)", the board's sockets. */
juce::String returnName (int returnIndex, bool isCQ);

/** "input socket 10" or "inside the mixer (USB channel 15)" on the CQ;
    plain "input 3" on anything else. */
juce::String inputName (int inputIndex, bool isCQ);

/** What happens to the inputs while nothing is being measured. */
enum class PlayThrough
{
    off,        // inputs are only metered
    straight,   // input N goes back out on return N
    mixToUsb    // inputs 1 to 10 (every input socket on the CQ12T) are mixed to the CQ's USB stereo channel (returns 5 and 6)
};

struct DeviceChoice
{
    juce::String typeName, deviceName;

    bool operator== (const DeviceChoice& other) const   { return typeName == other.typeName && deviceName == other.deviceName; }
    juce::String label() const                          { return deviceName + "  (" + typeName + ")"; }
};

/** One input's timings over a run of pings. */
struct InputTiming
{
    int input = 0;
    int pingsHeard = 0;
    int medianSamples = 0, minSamples = 0, maxSamples = 0;
    float levelDb = -100.0f;
};

/** One line of the latency table: a run of pings at one buffer size. */
struct LatencyRow
{
    int bufferSize = 0;
    double sampleRate = 0.0;
    int pingsSent = 0;
    int driverSamples = 0;              // input + output latency the driver itself reports
    std::vector<InputTiming> heard;     // every input the ping came back on
    int best = -1;                      // index into heard: the answer, or -1 if not heard
    bool bestIsAnalogue = false;        // came back through a socket, not inside the mixer
    int acousticInput = -1;             // a socket that heard the ping through the air (a microphone near a speaker), set aside
    int acousticSamples = 0;            // and how long that took
    int dropouts = 0;                   // driver-reported dropouts plus late callbacks during the run
    juce::String problem;

    double ms (int samples) const       { return sampleRate > 0.0 ? samples * 1000.0 / sampleRate : 0.0; }
};

/** Boils a run of pings down to one row. Split out so it can be checked without hardware. */
LatencyRow summarisePings (const std::vector<std::vector<PingHit>>& pings, int numInputs, bool isCQ, double sampleRate = 48000.0);

/** One line of the driver's delay history: what the driver said its delay was, and when that was first seen. */
struct DriverDelayNote
{
    int rate = 0, buffer = 0, inSamples = 0, outSamples = 0;
    juce::int64 firstSeenMs = 0;

    int total() const noexcept          { return inSamples + outSamples; }
    double ms() const noexcept          { return rate > 0 ? total() * 1000.0 / rate : 0.0; }
};

/** The lowest delay the driver has reported before at this sample rate and buffer size, when the
    figure now is well above it (more than safe mode alone adds). Null when there is nothing to warn about. */
const DriverDelayNote* driverDelayGrown (const std::vector<DriverDelayNote>& history, int rate, int buffer, int totalNow);

struct DropoutStats
{
    double seconds = 0.0;       // how long the counters have been running
    int driverDropouts = 0;     // what the driver itself counted; -1 if it does not count
    int lateCallbacks = 0;      // times the computer kept the audio waiting
    double worstGapMs = 0.0;    // longest wait between two blocks of audio
    double expectedGapMs = 0.0;
    double peakLoad = 0.0;      // busiest block: share of the available time used (over 1 = that one block took longer than its own time)
    int overTimeBlocks = 0;     // blocks that took longer than their own time. One now and then is the computer looking away
                                // for a moment and is covered by the driver's own buffer; many means the load is too high.
    double peakAtSeconds = 0.0; // when the busiest block was, in seconds since the counters started
    juce::int64 blocks = 0;     // blocks counted
    juce::int64 blocksOnSlowCores = 0;  // hybrid processors only: blocks worked on an efficiency core
    int overTimeOnSlowCores = 0;        // blocks over their own time that were on an efficiency core
};

/** The stage 1 audio engine: opens one audio device with every channel,
    passes audio through, measures round-trip latency and watches for dropouts. */
class AudioEngine final : private juce::AudioIODeviceCallback
{
public:
    AudioEngine();
    ~AudioEngine() override;

    //==============================================================================
    // Everything in this block is for the message thread.

    /** Devices that have both inputs and outputs. Rescans the drivers. */
    juce::Array<DeviceChoice> listDevices();

    /** Opens a device with all its channels (bufferSize 0 = the driver's own choice).
        sampleRate 0 keeps the rate asked for last time; the first time, and whenever the
        device does not offer the rate asked for, it opens at 48 kHz if the device offers it.
        Returns an error message, or an empty string if audio is running. */
    juce::String open (const DeviceChoice& choice, int bufferSize = 0, double sampleRate = 0.0);

    /** The other buffer size to open at first, so the CQ's driver sets its output side up afresh. 0 = none. */
    static int nudgeBufferSize (int wanted, const juce::Array<int>& available);
    /** The channel counts to try, in order, when an ALSA device will not open with every channel it names (11 Dec 2026: the
        Scarlett 18i16 4th gen names 20 in / 18 out, the most it has at 48 kHz, but at 96 kHz has only 16 / 14, and ALSA then
        refuses with "Invalid argument"). Both sides come down two at a time, never under two; the first pair is the next smaller. */
    static std::vector<std::pair<int, int>> fewerChannels (int ins, int outs);
    void close();

    /** A pretend device for the self-test: the test calls processBlock itself. */
    void openSimulated (double sampleRate, int bufferSize, int numInputs, int numOutputs);

    bool isOpen() const noexcept                { return device != nullptr || simulated; }
    DeviceChoice currentChoice() const          { return choice; }
    bool isCQ() const noexcept                  { return deviceIsCQ; }
    /** True while the Scarlett's start-up reopen (see `open`) has still to come. It prepares the looper again, which empties every
        track, so crash recovery waits for it before it puts loops back (the W1, 14 Dec 2026: the loops came back at 0.03 s and
        were wiped at 1.5 s while every screen said "1 loop is back"). */
    bool startUpReopenDue() const noexcept      { return scarlettReopenAt != 0 || reopenHeldForTest; }
    /** The self-test's stand-in for a Scarlett's reopen still to come (a simulated device never has one). */
    void holdStartUpReopenForTest (bool held) noexcept  { reopenHeldForTest = held; }
    /** Words for the screen and the report when the buffer is big enough to hear as lateness
        (over 256 samples). Empty when it is fine. */
    juce::String slowBufferWarning() const;
    double sampleRate() const noexcept          { return currentSampleRate; }
    int bufferSize() const noexcept             { return currentBufferSize; }
    /** The buffer and rate the interface last really ran at (0 before the first open that worked). They outlive an open
        that failed, which leaves bufferSize() and sampleRate() at 0. */
    int lastGoodBuffer() const noexcept         { return goodBuffer; }
    double lastGoodRate() const noexcept        { return goodRate; }
    int numInputs() const noexcept              { return currentInputs; }
    int numOutputs() const noexcept             { return currentOutputs; }
    int driverLatencySamples() const;
    juce::Array<int> availableBufferSizes() const;
    juce::Array<double> availableSampleRates() const;
    juce::String lastError() const              { return errorText; }

    /** Blocks of audio the device has asked for since the app started: a pulse for the
        reconnect watch (ReconnectWatch.h). Any thread. */
    juce::int64 blocksRun() const noexcept      { return blockCount.load (std::memory_order_relaxed); }
    /** Samples of audio the device has asked for since the app started: the health watch holds it against the clock
        (a link that delivers fewer than the sample rate calls for is losing sound, HealthLog). Any thread. */
    juce::int64 samplesRun() const noexcept     { return sampleCount.load (std::memory_order_relaxed); }
    /** True once after the driver reported an error (the device was unplugged, say). */
    bool takeDeviceError() noexcept             { return deviceError.exchange (false); }
    /** The reconnect watch's line, shown in the report (the audio tab owns the watch). */
    std::function<juce::String()> reconnectReport;

    /** The emergency rate switch (Tom's idea, 12 Dec 2026; docs/linux-setup.md, "Switching the sample rate"): opens the
        interface again at 96 kHz / 64 (Tom's standard) or 48 kHz / 32 (the fallback), and remembers it for the next start.
        The Audio tab sets it (it owns what is remembered); the remote order `audio.rate` and the tab's own button call it.
        Empty answer = done; else the sentence to show. Refused while recording, soundchecking or measuring. */
    std::function<juce::String (double rate)> switchRate;
    /** Why the rate cannot be switched now (empty = it can): nothing open, a recording, a soundcheck or a test running. */
    juce::String rateSwitchRefusal();
    /** The buffer that goes with a rate on the emergency switch: 64 at 96 kHz, 32 at 48 kHz. */
    static int standardBufferFor (double rate) noexcept     { return rate > 60000.0 ? 64 : 32; }

    /** The input layout (src/InputPatch.h): whether a Scarlett gets the Scarlett layout (Tom's choice, kept in input-patch.txt).
        Applied at once to the interface that is open. Message thread. */
    void setScarlettLayout (bool wanted);
    bool scarlettLayoutWanted() const noexcept      { return scarlettWanted; }
    /** Where Tom's choice is kept (the self-test points it at a file of its own before it calls setScarlettLayout). */
    juce::File inputPatchFile;
    /** True when the open interface is one the input layout can move (a Scarlett). */
    bool layoutApplies() const;
    bool hasControlPanel() const;
    void showControlPanel();

    /** Sends a run of pings at each buffer size in turn (an empty list means the
        current size only), then goes back to the size it started on. */
    void measure (std::vector<int> bufferSizes);
    bool isMeasuring() const noexcept           { return job.active; }
    /** Stops a measurement part way, keeping the rows already finished (the remote order audio.latency with stop). */
    void stopMeasuring();
    juce::String measuringStatus() const;
    const std::vector<LatencyRow>& latencyRows() const noexcept  { return rows; }

    /** Call about 20 times a second: moves a measurement along. */
    void tick();

    void setPingReturns (int returnMask) noexcept   { pingMask.store (returnMask); }
    /** On an interface that is not the CQ the ping and the glitch tone go to every output unless this is on (then pingReturns() is obeyed
        there too). Set by the remote order `audio.latency` / `audio.glitch` when it names returns; never saved. */
    void setPingReturnsOnAnyDevice (bool on) noexcept   { pingChosen.store (on); }
    int pingReturns() const noexcept                { return pingMask.load(); }

    void setPlayThrough (PlayThrough mode) noexcept;
    PlayThrough playThrough() const noexcept        { return (PlayThrough) playMode.load(); }
    bool feedbackGuardTripped() const noexcept      { return guardTripped.load(); }

    /** Steady test tone on one return (0 to 7), or -1 for none. */
    void setToneReturn (int returnIndex) noexcept   { toneReturn.store (returnIndex); }
    int toneReturnIndex() const noexcept            { return toneReturn.load(); }

    /** The glitch check: a steady tone on the ping returns, and a count of every
        break in it as it comes back. Play-through and the return tone are silent while it runs. */
    void setGlitchCheck (bool shouldBeOn) noexcept;
    bool glitchCheckOn() const noexcept             { return glitch.isOn(); }
    /** Watch only this input (0-based, the interface's own socket) for the tone, or -1 for the best one found (12 Dec 2026: a cable
        into a socket instead of the Scarlett's Loopback). A running check listens afresh; never saved. */
    void setGlitchInput (int input) noexcept;

    /** Called (message thread) each time a glitch check starts. */
    std::function<void()> onGlitchCheckStarted;
    GlitchStats glitchStats() const                 { return glitch.stats(); }

    DropoutStats dropoutStats() const;

    /** Two things to try against slow blocks on the rig computer (Linux; 9 Dec 2026; `SlowBlockWatch.h`). Both start off,
        are remembered in the settings folder's `audio-tuning.txt`, and start the dropout watch afresh when changed. */
    void setKeepAwake (bool on);
    void setOneCore (bool on);
    bool keepAwakeOn() const noexcept               { return awakeWanted; }
    bool oneCoreOn() const noexcept                 { return oneCoreWanted; }
    /** Why the last "keep awake" was refused, empty when it was not. */
    juce::String keepAwakeTrouble() const;
    static bool speedSwitchesHere() noexcept;

    void resetDropoutStats() noexcept;

    /** Highest level since the last call, 0..1. Inputs first, then the returns. */
    float takeInputPeak (int input) noexcept        { return inputPeaks[(size_t) input].exchange (0.0f); }
    float takeReturnPeak (int ret) noexcept         { return returnPeaks[(size_t) ret].exchange (0.0f); }
    /** The same input levels for the remote page's own meters, so the laptop's Audio tab and the page never take
        each other's readings (the start-up check, 3 Dec 2026). */
    /** The busiest block since this was last asked, as a share of its time (the health warning, src/HealthLog.h). One asker. */
    int runawayBlocks() const noexcept              { return wildBlocks.load(); }
    int scrubbedOutputs() const noexcept            { return scrubbedBlocks.load(); }   // blocks in which the last guard took "not a number" off an output      // blocks in which an input was held back
    double takeRecentLoad() noexcept                { return recentLoad.exchange (0.0); }
    /** How far behind the sound thread fell since this was last asked, in blocks (19 Dec 2026, Tom: several slow blocks
        back to back add up): each block over its time puts it behind by what it ran over, each quicker one makes some of
        that back. One block at 175% is 0.75 behind; so are three at 125% in a row. One asker, the health warning. */
    double takeRecentBehind() noexcept              { return recentBehind.exchange (0.0); }
    /** The most blocks over their time in a row since this was last asked. One asker, the health warning. */
    int takeRecentRun() noexcept                    { return recentRun.exchange (0); }
    float takeRemoteInputPeak (int input) noexcept  { return remoteInputPeaks[(size_t) input].exchange (0.0f); }
    /** The loudest each input has been since the app started or since resetInputHeld (the start-up check's "heard"):
        reading it changes nothing. */
    float inputHeld (int input) const noexcept      { return inputHeldPeaks[(size_t) input].load(); }
    /** How many blocks since the app started had this input at the interface's full scale (inputClipLevel or over): the
        clip lamp of the meter beside Gain (10 Dec 2026). Only counts up, so any number of screens can each hold their own
        lamp against it; reading it changes nothing. */
    int inputClips (int input) const noexcept       { return inputClipCounts[(size_t) input].load (std::memory_order_relaxed); }
    /** Within a hundredth of a dB of the most the interface can send: a sample here has almost certainly been cut off. */
    static constexpr float inputClipLevel = 0.999f;
    void resetInputHeld() noexcept                  { for (auto& p : inputHeldPeaks) p.store (0.0f); }

    /** The stage 1 part of the report Tom pastes back: the device and the
        latency table, then the play-through and dropout counts. */
    juce::String latencyText() const;
    juce::String dropoutText() const;
    juce::String reportText() const                 { return latencyText() + "\n" + dropoutText() + (reconnectReport != nullptr ? reconnectReport() + "\n" : juce::String()) + (extraReport != nullptr ? "\n" + extraReport() : juce::String()); }

    /** Later stages (the pedal, the looper) add their own part to the report through this. */
    std::function<juce::String()> extraReport;

    //==============================================================================
    /** The looper. It runs whenever a device is open, except during a latency
        measurement or a glitch check. Its loops come back on the returns. */
    Looper& looper() noexcept                       { return loopCore; }

    /** The effects (stage 6 onwards). They run before the looper, so loops record them. */
    EffectsRack& effects() noexcept                 { return fxRack; }

    /** The mixer (docs/mixer.md). Off, the chains and loops go straight to the returns as before.
        On, they go through its channels instead, and its outputs go to the returns. */
    Mixer& mixer() noexcept                         { return mixCore; }

    /** Where the looper's timing correction comes from. */
    struct LoopTiming
    {
        int samples = 0;            // what the looper is told
        int baseSamples = 0;        // before the trim
        juce::String source;        // "the latency test at this buffer size", "the driver's own figure"...
        bool measured = false;      // false: only the driver's own figure, not checked by a latency test
    };

    /** Works the correction out again and hands it to the looper. Message thread. */
    LoopTiming updateLoopTiming();

    /** Empty, or a sentence saying the driver's delay is well above what it was before at this
        same setting. Message thread. */
    juce::String driverDelayWarning();
    void setLoopTrimMs (double ms)                  { loopTrimMs = ms; updateLoopTiming(); }
    double getLoopTrimMs() const noexcept           { return loopTrimMs; }

    /** The kick pad test (docs/kick-pad.md): a pad's hits play a kick made in here, straight onto a pair of returns. */
    KickPad& kick() noexcept                        { return kickCore; }
    /** Sentences for every channel that is on and listens to the Scarlett's Loopback (heard as silence; src/InputPatch.h), 12 Dec 2026. */
    juce::StringArray loopbackWarnings() const;
    /** The BASS switch on and the mixer on, but no mixer channel switched on where the bass chain plays: the bass would be
        heard only in loops (18 Dec 2026). Empty when all is well. */
    juce::String bassChannelWarning() const;

    /** The carry lock (docs/carry-lock.md): every control locked while the sound carries on. */
    RigLock& rigLock() noexcept                     { return lockCore; }
    /** Gig mode (docs/gig-mode.md): set-ups cannot be changed from the screens while it is on. */
    GigMode& gigMode() noexcept                     { return gigCore; }

    /** The break music between sets (docs/break-music.md), and the knob that works it and the venue presets (ENC 5). */
    BreakMusic& breakMusic() noexcept               { return breakCore; }
    BluetoothChannel& bluetooth() noexcept          { return btCore; }
    /** The interface's own preamp Gain, set from the rig where the interface allows it (src/PreampControl.h). Message thread. */
    PreampControl& preamps() noexcept               { return preampCore; }
    Tuner& tuner() noexcept                         { return tunerCore; }
    /** Virtual soundcheck: a recording's raw files played back into the sockets they came from. */
    Soundcheck& soundcheck() noexcept               { return checkCore; }
    /** The recordings on the drive: keeping, copying to USB, clearing. */
    RecordingLibrary& recordings() noexcept         { return library; }
    /** The Tune vocal page (docs/vocal-tune.md): a recording's raw vocal tuned, heard alone on OUT 1 and 2. */
    VocalTuning& vocalTune() noexcept               { return tuneCore; }
    drive::BusyFile& driveBusyFile() noexcept       { return driveBusy; }
    /** Why the Tune vocal page may not play now (it takes OUT 1 and 2 for itself), or empty. Message thread. */
    juce::String whyTuneCannotPlay();
    /** The safety net: songs, presets, mixer set-ups and settings to a USB drive and back (docs/backup.md). */
    Backup& backup() noexcept                       { return backupCore; }
    /** Starts a recording (by its folder's name) playing as a virtual soundcheck. Returns an error, or empty. */
    juce::String startSoundcheck (const juce::String& recordingName, bool roundAndRound = true, bool withLoops = true, bool ownThread = true, double fromSeconds = 0.0);
    /** The soundcheck controls (play, pause, previous and next song, Repeat; src/SoundcheckDeck.h). Message thread. */
    SoundcheckDeck& soundcheckDeck() noexcept       { return deck; }
    /** For the self-test: the soundcheck controls start the soundcheck without its reading thread (the test fills it). */
    void soundcheckDeckWithoutThread() noexcept     { deckOwnThread = false; }
    /** Loop blocks (src/LoopBlocks.h, 29 Dec 2026; docs/recording.md, "Loop blocks"): a stretch of the recording in the
        soundcheck controls' hands goes round and round from its raw files, through the sound as it is now, with other
        loops of that recording under it. Message thread. Starting one holds the soundcheck (as Pause does), so Play
        goes straight back to the song. */
    LoopBlocks& loopBlocks() noexcept               { return blocksCore; }
    /** The loops and overdubs noted for the recording in hand (none: an older recording not played through yet). */
    std::vector<LoopBlocks::Block> loopBlockList();
    /** The sockets a block was played on (found once, from the raw files), or the sockets its track listens to. */
    juce::uint32 loopBlockSockets (const LoopBlocks::Block&);
    /** A tap on a block: its own stretch goes round. */
    juce::String playLoopBlock (int id);
    /** A live section: from the start of the shortest loop ticked under it nearest this point, for so many of that loop (none ticked: from this point, for so many seconds). */
    juce::String playLoopSection (double fromSeconds, int turns, double secondsIfNoLoop = 8.0);
    /** Ticks a block to play under whatever goes round (or unticks it). Going round already, it joins or leaves at once. */
    juce::String setLoopBlockUnder (int id, bool on);
    void stopLoopBlocks();
    /** -1: a section goes round (or nothing does), else the block that was tapped. */
    int loopBlockTapped() const noexcept            { return blocksCore.isPlaying() ? blockTapped : -1; }
    const std::vector<int>& loopBlocksUnder() const noexcept { return blocksUnder; }
    int loopSectionTurns() const noexcept           { return sectionTurns; }
    juce::String loopBlockWords() const             { return blockWords; }

    /** The listening cursor (SoundcheckDeck::listenAt): the recording from a point, once, with the looper left out. */
    juce::String listenToSoundcheck (const juce::String& name, double fromSeconds);
    /** The master player (28 Dec 2026; src/MasterPlayer.h, docs/recording.md, "Mastering a recording again"). Message thread. */
    MasterPlayer& masterPlayer() noexcept           { return masterCore; }
    /** The client copy of a master (29 Dec 2026; src/ClientCopy.h, docs/recording.md, "The client copy"). Message thread. */
    ClientCopy& clientCopy() noexcept               { return clientCore; }
    /** Makes the client copy of a master of a recording (the newest when 'masterFile' is empty). Refused while anything records. */
    juce::String makeClientCopy (const juce::String& recordingName, const juce::String& masterFile);
    /** Fader and send moves remembered between passes of a remix (docs/recording.md). */
    MixMoves& mixMoves() noexcept                   { return movesCore; }
    /** A control a remix pass may remember, by its words ("ch 3 fader", "ch 3 fx1", "ch 3 mute", "ch 3 pan", "ch 3 recLevel",
        "ch 3 recPan", "fx 1 ret", "fx 1 recLevel"; channels and effects counted from 0): its value now (false = no such control). */
    bool moveValue (const juce::String& control, float& value) const;
    /** Puts it there, as a screen's order would (a send that belongs to the loaded song is changed in the song's copy). */
    void makeMove (const juce::String& control, float value);
    /** Opens a recording (by its folder's name) in the master player, and puts the recording mix on OUT 1 and 2
        (Mixer::setStudio) while it is open. Returns an error, or empty. */
    juce::String openMaster (const juce::String& recordingName, bool ownThreads = true);
    /** Closes the master player, and switches Studio off. */
    void closeMaster();
    /** Starts writing a new master from the open recording. Returns an error, or empty. */
    juce::String startMastering();
    /** The soundcheck controls' Rec (28 Dec 2026, Tom: play the soundcheck, set the mix, "record that ... as its own
        file"): plays the recording from its start once, as a soundcheck with its footwork, and records a new recording
        of it (with its own file before mastering), stopping both at its end (song 0 or more: only that song, from
        its start to the next song's); with stems, every channel after its
        processing and each mixer effect as files of their own too (Mixer::startRecording). Returns an error, or empty. */
    juce::String recordSoundcheck (const juce::String& recordingName, int stems = stemsOff, int song = -1, bool fromNow = false);
    /** Rec pressed again: the new recording ends here (the screens ask Keep or Discard); the soundcheck plays on. */
    juce::String stopSoundcheckRecording();
    /** The recording a soundcheck's Rec has just made, waiting for Tom's Keep or Discard (empty: none). */
    juce::String soundcheckRecordingMade() const    { return checkRecMade; }
    /** Keep (nothing is touched) or Discard (the new recording is deleted). Returns an error, or empty. */
    juce::String answerSoundcheckRecording (bool keep);
    /** The recording a soundcheck's Rec is making (empty when none). */
    juce::String soundcheckRecordingOf() const      { return checkRecOf; }
    /** The looper presses noted in recordings and made again in a soundcheck. */
    LoopReplay& loopReplay() noexcept               { return replay; }
    /** The mixer channels (switched on) that go silent while the tuner is on, or with false the ones that stay live. Message thread. */
    juce::StringArray tunerChannels (bool silent) const;
    /** Whether mixer channel `c` (0-based) counts as a guitar for the tuner. It goes by the channel,
        not by what tonight's act calls it (4 Dec 2026): see Tuner::goesSilent. Message thread. */
    bool tunerChannelSilent (int c) const;
    /** A tick by hand for the channel the screens show under this name. */
    void setTunerChannelSilent (const juce::String& nameShown, bool silent);
    VenueKnob& venueKnob() noexcept                 { return knob; }

    //==============================================================================
    /** The audio thread's work. Public so the self-test can drive it. */
    void processBlock (const float* const* inputs, int numIns, float* const* outputs, int numOuts, int numSamples) noexcept;

private:
    void tellTunerTheGuitars();
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}
    void audioDeviceError (const juce::String& message) override;

    void prepare (double rate, int block, int ins, int outs);
    juce::String reopen (int newBufferSize);
    juce::String openOnce (const DeviceChoice& choice, int bufferSize, double sampleRate);
    juce::String startNudge, channelNote;
    // The Scarlett's first stream in a run of the app is opened once more (firmware 3.0, 12 Dec 2026): see `open`.
    void reopenScarlettIfDue();
    static constexpr int scarlettReopenAfterMs = 1500;
    juce::uint32 scarlettReopenAt = 0;
    bool scarlettReopened = false;
    bool reopenHeldForTest = false;
    juce::String scarlettReopenNote;
    int goodBuffer = 0;
    double goodRate = 0.0;
    int dropoutTotal() const;
    void startRow();
    void finishRow();
    void endJob();

    juce::OwnedArray<juce::AudioIODeviceType> types;
    std::unique_ptr<juce::AudioIODevice> device;
    DeviceChoice choice;
    bool simulated = false;
    bool deviceIsCQ = false;
    double currentSampleRate = 0.0;
    int currentBufferSize = 0, currentInputs = 0, currentOutputs = 0;
    juce::String errorText;
    double wantedRate = 0.0;

    // ---- shared with the audio thread ----
    // Linux: JUCE's ALSA thread is not a realtime thread, so the first callback asks the
    // system to make it one. 0 = not tried yet, 1 = done, -1 = refused (errno in rtError).
    // Windows: the first callback asks for "Pro Audio" scheduling and no power saving
    // (AudioThreadOs.h); winTuning is written before rtState becomes 1 and only read after.
    std::atomic<int> rtState { 0 }, rtError { 0 }, rtPriority { 0 };
    AudioThreadOs::Tuning winTuning;
    void makeAudioThreadRealtime() noexcept;
    LatencyProbe probe;
    EffectsRack fxRack;
    Mixer mixCore;
    GlitchWatch glitch;
    std::atomic<bool> pingChosen { false };
    std::atomic<int> pingMask { 0b00110000 };   // returns 5 and 6: the CQ's USB stereo channel
    std::atomic<int> playMode { (int) PlayThrough::off };
    std::atomic<int> toneReturn { -1 };
    std::atomic<bool> measuring { false };
    std::atomic<juce::int64> blockCount { 0 }, sampleCount { 0 };
    std::atomic<bool> deviceError { false };
    std::atomic<bool> guardTripped { false };
    std::array<std::atomic<float>, numMeteredInputs> inputPeaks {}, remoteInputPeaks {}, inputHeldPeaks {};
    std::array<std::atomic<int>, numMeteredInputs> inputClipCounts {};
    std::array<std::atomic<float>, numReturns> returnPeaks {};
    std::atomic<int> lateCallbacks { 0 };
    std::atomic<double> worstGapSeconds { 0.0 }, peakLoad { 0.0 }, peakAtSeconds { 0.0 };
    std::atomic<double> recentLoad { 0.0 };     // the busiest block since takeRecentLoad()
    std::atomic<double> recentBehind { 0.0 };   // the furthest behind since takeRecentBehind()
    std::atomic<int> recentRun { 0 };           // the longest run of blocks over time since takeRecentRun()
    double behindNow = 0.0;                     // sound thread only: blocks behind, now
    int runNow = 0;                             // sound thread only: blocks over time in a row, now
    std::atomic<int> overTimeBlocks { 0 };
    std::atomic<juce::int64> blocksCounted { 0 };
    std::atomic<juce::int64> blocksOnSlowCores { 0 };     // hybrid processors: blocks that ran on an efficiency core
    std::atomic<int> overTimeOnSlowCores { 0 };           // ... and of the blocks over time, how many were there
    // Linux (9 Dec 2026, the W1's spikes): of the blocks over time, how many were the thread's own work running long and how
    // many were the thread being held up; and what the system did to the thread since the counters started.
    std::atomic<int> overTimeWorking { 0 }, overTimeHeld { 0 };
    std::atomic<juce::int64> threadFaults { 0 }, threadBigFaults { 0 }, threadPushedAside { 0 };
    juce::int64 faultsAtReset = 0, bigFaultsAtReset = 0, pushedAtReset = 0;      // audio thread only
    bool threadCountsStarted = false;                                             // audio thread only
    BlockLaps laps;                                         // audio thread: where each block's time went (17 Dec 2026, effects/BlockLaps.h)
    SlowBlockWatch slowWatch;                               // what the slow blocks had in common (9 Dec 2026)
    bool awakeWanted = false, oneCoreWanted = false;        // Tom's two switches (message thread), kept in audio-tuning.txt
    int memoryLockState = 0, memoryLockError = 0;           // 1 locked, -1 refused (message thread, set once in the constructor)
    std::atomic<bool> statsResetRequested { true };

    // ---- audio thread only ----
    std::vector<float> scratch, mix, kickBuf, kickSock;
    std::vector<std::vector<float>> tame;       // an input that ran away, held to a sane level (processBlock)
    std::vector<const float*> tamePtrs;
    std::vector<const float*> patchPtrs;        // the interface's sockets moved onto the rig's (src/InputPatch.h)
    std::vector<float> silentInput;             // what a rig socket hears when the layout sends it no socket at all
    bool scarlettWanted = true;                 // message thread: Tom's choice, input-patch.txt
    void applyInputLayout();
    std::atomic<int> wildBlocks { 0 }, scrubbedBlocks { 0 };
    void processInner (const float* const* inputs, int numIns, float* const* outputs, int numOuts, int numSamples) noexcept;
    std::array<const float*, 64> withKick {}, rawWide {}, rawLoop {};
    juce::int64 lastCallbackTicks = 0;
    int samplesSinceReset = 0;
    juce::int64 samplesCounted = 0;
    double tonePhase = 0.0;
    int hotSamples = 0;

    // ---- a measurement in progress (message thread) ----
    struct Job
    {
        enum class Phase { settle, listening, gap };

        bool active = false;
        std::vector<int> sizes;
        size_t index = 0;
        Phase phase = Phase::settle;
        int ticks = 0;
        int originalSize = 0;
        std::vector<std::vector<PingHit>> pings;
        int dropoutsAtStart = 0;
        juce::String rowProblem;
    };

    Job job;
    std::vector<LatencyRow> rows;
    Looper loopCore;
    double loopTrimMs = 0.0;
    RigLock lockCore;       // before the kick pad, which keeps a pointer to it
    GigMode gigCore;
    KickPad kickCore;
    BreakMusic breakCore;
    PreampControl preampCore;       // the interface's preamp Gain, 48 V and Inst (7 and 11 Dec 2026): the Scarlett 4th gen on Linux, else none
    BluetoothChannel btCore;        // Bluetooth on its own fader (5 Dec 2026)
    std::vector<float> musicL, musicR;      // the break music and the Bluetooth fader together, when both sound
    Tuner tunerCore;
    Soundcheck checkCore;
    MasterPlayer masterCore;
    ClientCopy clientCore;
    drive::BusyFile driveBusy;       // tells linux/drive-upload.sh when not to upload (docs/drive-upload.md)
    juce::uint32 studioIdleSince = 0;   // when Studio was last in use (it switches itself off a minute later)
    LoopBlocks blocksCore;
    std::vector<int> blocksUnder;       // message thread: the blocks ticked to play under
    int blockTapped = -1, sectionTurns = 0;
    juce::String blocksOf, blockWords;  // the recording the ticks belong to
    juce::String startLoopBlocks (juce::int64 from, juce::int64 length);
    std::vector<LoopBlocks::Block> blockCache;      // the file as last read, and when it was written
    juce::File blockCacheOf;
    juce::int64 blockCacheStamp = -1;
    std::map<juce::int64, juce::uint32> blockHeard;
    void noteLoopSpans();
    juce::String checkRecMade;          // the recording a soundcheck's Rec made, until Keep or Discard
    juce::String checkRecOf;            // the recording a soundcheck's Rec plays (its new recording stops with it)
    LoopReplay replay { loopCore, fxRack, kickCore };
    bool deckOwnThread = true;          // the self-test drives the soundcheck without its reading thread
    bool looperOut = false;             // message thread: the soundcheck being started leaves the looper out (the listening cursor)
    MixMoves movesCore;
    SoundcheckDeck deck { checkCore, [this] (const juce::String& n, bool round, bool loops, double from) { return startSoundcheck (n, round, loops, deckOwnThread, from); } };
    std::array<Looper::Timed, 64> replayPresses {};
    RecordingLibrary library;
    VocalTuning tuneCore;
    Backup backupCore;
    VenueKnob knob { mixCore, breakCore };

    // Measured corrections from this and earlier runs, kept in a small file so the latency
    // test need not be repeated every time the app is opened. One line per setting:
    // sample rate, buffer size, the driver's own latency figure (it changes with safe mode), samples.
    struct RememberedTiming { int rate, buffer, driver, samples; };
    std::vector<RememberedTiming> remembered;
    bool rememberedLoaded = false;
    void loadRemembered();
    void remember (int samples);

    // Every different delay figure the driver has given, with the date it was first seen,
    // so a delay that has crept up since an earlier day shows up without anyone reading numbers out.
    std::vector<DriverDelayNote> driverHistory;
    bool driverHistoryLoaded = false;
    void noteDriverDelay();
    juce::Time statsSince;
    int driverDropoutsAtReset = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};

} // namespace gigrig
