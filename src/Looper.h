#pragma once

#include <limits>
#include <juce_core/juce_core.h>

#include "Pedal.h"
#include "LayerStems.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace gigrig
{

constexpr int numLoopTracks = 6;
constexpr int numLoopOutputs = 8;       // the rig's returns
constexpr int numLoopSources = 5;
constexpr int maxLoopLanes = 3;         // separate recordings inside one track, one per input socket it listens to (3 since 26 Nov 2026:
                                        // vocal, a guitar and the stomp in one press; each lane costs memory for two full-length loops per track)
constexpr int maxLoopAssigns = 16;
constexpr int numLoopBanks = 2;

/** What Tom plugs in. The RC-600's input jacks map onto these one for one. */
enum class LoopSource { vocal, acoustic, stomp, bass, electric };

juce::String loopSourceName (int source);

/** RC-600 input bits, as stored in its memory files. */
enum RcInputBits { rcMic1 = 1, rcMic2 = 2, rcInst1L = 4, rcInst1R = 8, rcInst2L = 16, rcInst2R = 32, rcRhythm = 64 };

/** Any other socket of the rig (Tom, 14 Dec 2026: the duo partner's vocal and instrument in the Build page). Past the
    RC-600's own bits, a track's input mask has one bit per rig socket (0-based, the CQ's numbering that acts and songs
    use): socket s is bit 1 << (rcSocketFirstBit + s). Saved in song files as "socket N" (counted from 1). Kept by its
    number, never by a channel's name, so renaming a channel or loading another act never changes a saved layout; a socket
    with nothing plugged in simply records silence. */
constexpr int rcSocketFirstBit = 8;
constexpr int numLoopSocketBits = 16;      // = numMixSockets
constexpr int rcSocketBit (int socket) noexcept      { return 1 << (rcSocketFirstBit + socket); }
constexpr int rcAllSocketBits = ((1 << numLoopSocketBits) - 1) << rcSocketFirstBit;

/** "acoustic + stomp" for an RC-600 input mask. */
juce::String describeRcInputs (int rcMask);

//==============================================================================
/** One thing a switch (or an RC-600 "assign") can do to the looper. */
enum class LoopAction : juce::uint8
{
    none,
    recPlay,        // record, then play, then overdub (or record, overdub, play)
    playStop,
    stop,
    clear,
    undoRedo,       // undo or redo, while the track is running
    undoOrClear,    // undo or redo while running; clear when the track was stopped
    allStartStop,
    allClear,
    bankToggle,
    unsupported     // an RC-600 function this stage does not copy yet
};

/** A switch's three actions, as the RC-600 defines them: press, 2-second hold, double-press. */
struct SwitchFunction
{
    LoopAction push = LoopAction::none, hold = LoopAction::none, click = LoopAction::none;
    int track = -2;     // 0 to 5, -1 = the current track, -2 = no track
    int rcCode = 0;     // the number in the RC-600 memory file
};

/** Decodes a pedal function number from an RC-600 memory file. */
SwitchFunction decodeRcFunction (int rcCode) noexcept;

/** "T1 rec/play", "Undo/redo", "Bank": short enough for a switch label. */
juce::String describeFunction (const SwitchFunction&);

/** The longer version with hold and double-press: "T1 rec/play. Hold: undo, or clear when stopped. Double-press: stop". */
juce::String describeFunctionFully (const SwitchFunction&);

/** An RC-600 assign: when the source happens, do the action to the target track. */
struct LoopAssign
{
    enum class Source : juce::uint8 { off, pedal, trackRecDub, trackPlayStop };

    Source source = Source::off;
    int bank = 0;           // pedal: which bank the switch must be in
    int sw = 0;             // pedal: 0 to 8 = switches 1 to 9, 9 = CTL3, 10 = CTL4 (any bank)
    int sourceTrack = 0;    // trackRecDub / trackPlayStop
    LoopAction action = LoopAction::none;
    int targetTrack = 0;    // 0 to 5, -1 = the current track
    int rcSource = 0, rcTarget = 0;
};

/** The source number the app gives a link from one of the board's own switches (Pedal.h, 11 to 16):
    200 to 205. The RC-600 has no such switches, so these numbers never come from its files. */
constexpr int firstBoardOnlySource = 200;

/** The source number for a press of a pedal switch in a bank (the RC-600's numbering, plus the board's own). */
constexpr int linkSourceForSwitch (int bank, int sw) noexcept
{
    return sw < 9 ? 13 + bank * 9 + sw : sw < numRc600Switches ? 42 + (sw - 9) : firstBoardOnlySource + (sw - numRc600Switches);
}

/** Decodes an assign's source and target numbers from an RC-600 memory file. */
LoopAssign decodeRcAssign (int rcSource, int rcTarget) noexcept;
juce::String describeAssign (const LoopAssign&);

enum class StopMode { immediate, fade, loopEnd };

/** How a stopped track comes back in while other loops are playing (the RC-600's LOOP SYNC MODE):
    inPlace     = wherever it would be by now in the song's count (LOOP LENGTH),
    fromBarLine = from its own first bar, lined up on the nearest bar line (MEASURE),
    atOnce      = from its own first note, the instant of the press (IMMEDIATE).
    With nothing else playing every track starts from its first note at once. */
enum class ReturnMode { inPlace, fromBarLine, atOnce };

struct TrackSetup
{
    int rcInputs = 0;       // RcInputBits
    int bars = 0;           // 0 = free (the length you play), otherwise a preset number of bars
    StopMode stopMode = StopMode::immediate;
    int level = 100;        // 0 to 200, as on the RC-600
    ReturnMode returnMode = ReturnMode::inPlace;
};

/** One song's looper set-up: what an RC-600 memory holds, cut down to what this stage copies. */
struct SongSetup
{
    char name[24] = {};
    int rcMemory = 0;                       // which RC-600 memory it came from, 0 = none
    double savedBpm = 120.0;
    bool tempoGuide = false;                // savedBpm guides the first loop's bar count even without an RC-600 memory
    int beatsPerBar = 4;
    bool recThenPlay = true;                // REC ACTION: record, play, overdub (false = record, overdub, play)
    bool quantise = true;                   // QUANTIZE = MEASURE: a new track waits for the next bar
    std::array<TrackSetup, numLoopTracks> track {};
    int bank[numLoopBanks][9] = {};         // RC-600 function numbers
    std::array<LoopAssign, maxLoopAssigns> assign {};

    juce::String title() const              { return juce::String (name).trim(); }
};

/** The songs built in for the stage 3 side-by-side test, decoded from Tom's RC-600 backup. */
int numBuiltInSongs() noexcept;
const SongSetup& builtInSong (int index) noexcept;

/** For the self-test: a Song box song by name, or one of the two self-test-only songs. */
SongSetup selfTestSong (const char* name);

/** Everything that tells you how a song is set up, in words, for the screen and the report. */
juce::String describeSong (const SongSetup&);

/** Settings that belong to the rig, not the song. */
struct LooperOptions
{
    /** false: the first loop sets the tempo (its length divided by its bars).
        true: the song's saved tempo is used, and a track with preset bars closes itself. */
    bool fixedTempo = false;

    /** With no preset bar count, the first loop is taken as 1, 2, 4, 8... bars: whichever puts the tempo in this range. */
    double tempoLow = 80.0, tempoHigh = 160.0;

    /** Which device input each source arrives on (0-based), or -1. Tom's CQ: vocal 6, acoustic and stomp 7, bass 9, electric 8. */
    std::array<int, numLoopSources> inputFor { 5, 6, 6, 8, 7 };

    /** 0: every track to returns 5+6 (the CQ's USB stereo channel).
        1: tracks that hold the vocal to returns 3+4 (ST1), the rest to 5+6.
        2: track N to return N.
        3: a track that listens to two sockets plays its first lane on 3+4 and its second on 5+6; other tracks on 5+6. */
    int outputMode = 0;

    int doubleWindowMs = 400;

    /** A press for a new track that lands up to this many beats after a bar line counts as being
        on that bar line. The looper is always listening, so what was played since the bar line is
        in the loop too. Half a beat: nobody arms the next bar that early, so a press there can only
        have been meant for the bar just begun. 0 = off. */
    double lateStartBeats = 0.5;

    /** The first loop (and any recording started with everything stopped) begins this long before
        the press, out of the same always-listening memory, so a note or stomp struck together with
        the switch keeps its attack. The loop's length is still press to press. 0 = off. */
    int firstLoopLeadMs = 30;
};

//==============================================================================
enum class TrackState : juce::uint8 { empty, armed, recording, closing, playing, overdubbing, stopping, stopped };

juce::String trackStateName (TrackState);

struct TrackView
{
    TrackState state = TrackState::empty;
    bool hasAudio = false, hasOverdub = false, undone = false, overdubUndone = false, tentative = false;
    int lanes = 1;              // 2 or 3 when the track keeps its sources apart
    int wide = 0;               // loops in stereo (28 Dec 2026): bit l is set when lane l's loop holds a stereo part
    double seconds = 0.0;       // loop length
    double bars = 0.0;
    float position = 0.0f;      // 0..1 through the loop (or through the recording so far, in seconds)
    float peak = 0.0f;
};

struct LooperSnapshot
{
    std::array<TrackView, numLoopTracks> track {};
    bool running = false, tempoKnown = false;
    double bpm = 0.0, barSeconds = 0.0;
    int bank = 0, currentTrack = 0;
    int beatInBar = 0;          // 0-based
    juce::int64 bar = 0;
    double msSinceBeat = 1.0e9;
    int compensationSamples = 0;
    double sampleRate = 0.0;
    juce::int64 now = 0;
};

/** Something that happened, for the on-screen log and the automatic tests. */
struct LoopLogEntry
{
    enum class Kind : juce::uint8
    {
        songLoaded, armed, recording, loopClosed, tempoSet, playing, stopped, stopPending, overdub, overdubEnd,
        overdubCancelled, undo, redo, cleared, allStart, allStop, bank, recordingCancelled, recordingTooLong,
        unsupported, closePending, recordingLate,
        putBack         // a loop put back after a crash (docs/crash-recovery.md)
    };

    Kind kind = Kind::songLoaded;
    int track = -1;
    juce::int64 when = 0;       // sample time
    juce::int64 a = 0;          // length in samples, bank, RC code...
    double b = 0.0;             // bars, bpm...
};

juce::String describeLogEntry (const LoopLogEntry&, double sampleRate);

//==============================================================================
/** The looper core. It copies how Tom's RC-600 behaves with LOOP SYNC on:

    - the first loop sets the length of a bar (and so the tempo);
    - every later track is a whole number of bars and stays lined up with the bar;
    - a new track waits for the next bar to start, and its end snaps to the nearest bar;
    - each recording is shifted earlier by the round-trip delay, so it plays back
      exactly where it was played.

    process() runs on the audio thread and never waits, allocates or locks. */
class Looper
{
public:
    Looper();

    /** Call with audio stopped. Allocates the loop memory (two buffers for each lane of each track). */
    void prepare (double sampleRate, double maxLoopSeconds);

    /** Any thread but the audio thread. A new song clears every loop. */
    void setSong (const SongSetup&);
    void setOptions (const LooperOptions&);
    SongSetup song() const;
    LooperOptions options() const;

    /** How many samples later a sound comes back out than it went in (the round trip). */
    void setCompensation (int samples) noexcept     { compensation.store (juce::jmax (0, samples)); }
    int getCompensation() const noexcept            { return compensation.load(); }

    /** A foot on a switch. Any thread but the audio thread. Ignored while the looper is switched off. */
    void pedal (const PedalEvent&);

    /** "Looper off" (Tom, 3 Dec 2026: a song for band gigs, docs/songs.md "Looper off"). While off, every
        press is turned away before it reaches the looper, so no switch, combo or screen button can start a loop;
        SongBook also hands it an empty layout, which clears every loop. Nothing on the audio thread reads
        this: with no loops the looper adds nothing to the sound, as it always has. Any thread. */
    void setSwitchedOff (bool off) noexcept         { switchedOff.store (off); }
    bool isSwitchedOff() const noexcept             { return switchedOff.load(); }

    /** Clear every track, from the screen. */
    void clearAll();

    /** The next song was picked while loops play (Tom, 18 Dec 2026, the RC-600 way; docs/songs.md, "The next song while loops
        play"): every loop plays on in step until the end of the longest one, and all of them stop there, to the sample, with
        the same short fade as a stop at a loop's end. SongBook then loads the song. Asking again is harmless (a track already
        stopping keeps its own stop). Any thread but the audio thread; never noted for a soundcheck (it is no press). */
    void endAtLongestLoop() noexcept                { endAsked.store (true); }

    /** The audio thread. `outputs` holds numLoopOutputs pointers (null where a return does not exist); loops are added to them. */
    void process (const float* const* inputs, int numInputs, float* const* outputs, int numSamples) noexcept;

    /** The mixer's way to hear loops (docs/mixer.md): while buses are set, every lane is added to
        the bus of the input socket it was recorded from, instead of the returns, so each loop comes
        back on the mixer channel it was recorded on. buses[socket] may be null (no channel listens
        to that socket): such a lane, and one with no socket at all, goes to 'stray'.
        Audio thread, before process(); null buses puts the loops back on the returns. */
    void setLaneBuses (float* const* buses, int numBuses, float* stray) noexcept
    {
        laneBuses = buses;
        numLaneBuses = buses != nullptr ? numBuses : 0;
        strayBus = stray;
    }

    /** Loops in stereo (28 Dec 2026, step two of "stereo from a chain"; docs/mixer.md). A stereo effect in a chain
        hands the mixer a side signal beside the chain's own sound (left is the sound plus it, right the sound less it).
        `sides[socket]` is that side signal as it stands where the looper hears the socket, or null when there is none
        in this block; `buses[socket]` is where a loop's own side signal is played back to. Every lane keeps a second,
        hidden lane for it, recorded, overdubbed, undone and played by the very code that does the lane itself, so the
        two can never drift apart. **The loop itself, the one signal, is the samples it always was** (a check); a loop
        with no stereo part costs nothing more to play. A bus is only touched when a loop plays into it: it is cleared
        then, and `sideBusesPlayed()` has that socket's bit set after process(). Audio thread, before process(); null
        for both (the mixer off) records and plays no stereo part. */
    void setSides (const float* const* sides, int numSides, float* const* buses, int numBuses) noexcept
    {
        inputSides = sides;
        numInputSides = sides != nullptr ? numSides : 0;
        laneSideBuses = buses;
        numLaneSideBuses = buses != nullptr ? numBuses : 0;
        sideBusUsed = 0;
    }
    juce::uint32 sideBusesPlayed() const noexcept   { return sideBusUsed; }

    /** A stem for every loop and overdub (29 Dec 2026; src/LayerStems.h, docs/recording.md "A stem for every loop").
        While a store is lent there, every overdub that is folded into its loop is also kept by itself, and every
        layer of a loop that plays is added to an output of its own beside the loop. **The loop itself, and every
        sample that is heard, is untouched; the layers of a lane add up to the lane** (checks, part `looper`). A loop
        that already held overdubs when the store came is one layer. Mono: a loop's stereo part is in no layer.
        Audio thread, before process(); null (the mixer off) keeps nothing apart. */
    void setLayerStems (LayerStems* s) noexcept     { layerStems = s; }

    /** Raw layers (29 Dec 2026): `raw[socket]` is the socket as it came in, before every effect and the channel's
        processing (null: nothing there). Only used while the layer store says the pass is raw (LayerStems::raw):
        then each lane's hidden side lane records these in place of the stereo part, by the very code that records
        the lane, so a raw layer is the loop's own length, place, fades and undo. Meanwhile no loop plays a stereo
        part. **The loop itself is the samples it always was** (a check). Audio thread, before process(). */
    void setRawInputs (const float* const* raw, int numRaw) noexcept
    {
        rawInputs = raw;
        numRawInputs = raw != nullptr ? numRaw : 0;
    }

    //==============================================================================
    // For the virtual soundcheck (docs/recording.md, "Loops, kicks and switches in a soundcheck"). Audio thread only.

    /** A press (or a clear, or the name of a song that has just been loaded) with the sample of
        this block it happened on. */
    struct Timed
    {
        enum class Kind : juce::uint8 { pedal, clearAll, song };

        int offset = 0;             // samples into the block
        Kind kind = Kind::pedal;
        PedalEvent event;
        char name[24] = {};         // song only
    };

    /** Presses for the next process() to act on at their own samples, as if a foot had landed
        there. The array must outlive that call; it is used once. */
    void setTimedPresses (const Timed* list, int count) noexcept     { timedList = list; numTimed = list != nullptr ? juce::jmax (0, count) : 0; }

    /** Every press, clear and new song the last process() acted on, in order. */
    int numTapped() const noexcept                                    { return tapCount; }
    const Timed& tapped (int index) const noexcept                    { return taps[(size_t) index]; }

    /** True while any track holds a loop or is doing anything. */
    bool holdsAnything() const noexcept
    {
        for (const auto& tr : tracks)
            if (tr.hasBase || tr.state != TrackState::empty)
                return true;

        return false;
    }

    /** The name of the song the looper is set up for. */
    const char* songNameNow() const noexcept                          { return activeSong.name; }

    //==============================================================================
    // For crash recovery (docs/crash-recovery.md, src/Recovery.*): a background thread copies each finished loop
    // out to a file, and after a crash the loops are handed back, stopped. The audio thread's only part is to say,
    // at the end of each block, what each track holds (a few numbers, no waiting, no disk), and once after a
    // crash to swap in buffers that were filled elsewhere. With nothing asking, no sample changes (a check).

    /** One track's loop outside the looper. In copyTrack's result each buffer is 'length' samples long. */
    struct KeptTrack
    {
        juce::int64 length = 0, phase = 0;      // length 0: nothing kept for this track
        int lanes = 1;
        bool hasDub = false, dubUndone = false, undone = false;
        std::array<std::vector<float>, maxLoopLanes> base, dub;
    };

    /** What a track holds, as the audio thread last said it. Any thread. */
    struct KeptView
    {
        juce::uint32 audio = 0;                 // changes whenever the loop's sound may have changed
        juce::uint32 meta = 0;                  // changes whenever anything here changed
        juce::int64 length = 0, phase = 0;
        int lanes = 1;
        bool hasBase = false, undone = false, hasDub = false, dubUndone = false, stopped = false;
        bool quiet = false;                     // a finished loop that nothing is being written into
    };

    KeptView keptView (int track) const noexcept;

    /** The bar length in samples (0 = no tempo yet), the bank, the current track and the track Undo acts on,
        packed by the audio thread at the end of each block. Any thread. */
    struct KeptTransport { juce::int64 bar = 0; int bank = 0, currentTrack = 0, lastRecTrack = -1; };
    KeptTransport keptTransport() const noexcept;

    /** Copies a quiet track's loop out. False when the track is busy or changed while it was being copied:
        try again later. 'audio' is the KeptView::audio the copy belongs to. Never the audio thread; may take
        a few milliseconds per second of loop. */
    bool copyTrack (int track, KeptTrack& into, juce::uint32& audio);

    /** Loops to put back after a crash. */
    struct RestoreSet
    {
        char song[24] = {};
        double rate = 0.0;
        juce::int64 bar = 0;
        int bank = 0, currentTrack = 0, lastRecTrack = -1;
        std::array<KeptTrack, numLoopTracks> track;
    };

    /** Hands the looper loops to put back. The audio thread takes them at its next block, after any song that is
        waiting, and only if the looper is set up for the same song at the same sample rate and holds nothing:
        each loop comes back stopped, in step with the others as it was. Never the audio thread (it allocates). */
    void restore (const RestoreSet&);

    /** -1 while the audio thread has not answered yet; otherwise one bit per track put back (0 = none).
        Frees the memory the swap left over. Never the audio thread. */
    int restoreResult();

    double sampleRateNow() const noexcept           { return rate; }

    /** How many songs the looper has been handed, and whether the audio thread has taken the last one (until it
        has, the tracks still hold the song before). Any thread. */
    juce::uint32 songsAsked() const noexcept        { return asked.load(); }
    bool songSettled() const noexcept               { return taken.load() == asked.load(); }

    LooperSnapshot snapshot() const;
    /** Audio thread only (the thread that changes it): the bank in use, 0 or 1. */
    int bankNow() const noexcept    { return bank; }
    /** The tempo now, for the effects (0 = no loop has set it yet). Audio thread only. */
    double tempoNow() const noexcept    { return bar > 0 && rate > 0.0 ? activeSong.beatsPerBar * 60.0 * rate / (double) bar : 0.0; }

    /** Log entries since the last call. */
    int takeLog (LoopLogEntry* entries, int maxEntries);

    /** Loop blocks (Tom, 29 Dec 2026; src/LoopBlocks.h): where each loop and each overdub was played, on the clock of the
        recording being made or played back, so the same stretch of its raw files can be played round later.
        'from' to 'to' is the stretch of input that went into it; an input sample at time t sits in the loop at
        (t - anchor) mod length. Noted only in blocks handed a place with setSpanClock: with none, nothing is noted
        and nothing here costs anything. It only reads what the looper does: no sample changes. */
    struct SpanNote
    {
        int track = 0;
        bool overdub = false;
        juce::int64 from = 0, to = 0, anchor = 0, length = 0;
        juce::int64 bar = 0;            // the looper's bar as it stood, in samples (0: none yet)
        juce::uint32 sockets = 0;       // the sockets the track listens to, a bit each
        // A move (bug check, 30 Dec 2026): the track's loop was put to play from another place (loops stopped and
        // started again, a return mode): from = to = when, anchor = the new place, before = the old one. Every loop
        // and overdub of that track noted before it then plays at (t - (its anchor + anchor - before)) mod length.
        bool moved = false;
        juce::int64 before = 0;
    };

    static constexpr juce::int64 noSpanClock = std::numeric_limits<juce::int64>::min();
    /** Audio thread, before process(): where this block's first sample is in the recording, or noSpanClock. */
    void setSpanClock (juce::int64 placeOfBlock) noexcept       { spanPlace = placeOfBlock; }
    /** Message thread: the spans noted since the last call. */
    int takeSpans (SpanNote* notes, int maxNotes);

    double maxLoopSeconds() const noexcept          { return rate > 0.0 ? (double) capacity / rate : 0.0; }

private:
    /** One source's recording inside a track. A track that listens to two input sockets keeps
        a lane for each, so each can come back out on its own return and be mixed on its own.
        The lanes share everything else (length, state, switch presses), so they cannot drift apart. */
    struct Lane
    {
        std::vector<float> base, dub, ring, pre;
        juce::uint32 inputMask = 0, outputMask = 0;

        // Loops in stereo (setSides): lanes maxLoopLanes and up are the side lanes, lane maxLoopLanes + l the stereo part
        // of lane l. A side lane listens to the same sockets' side signals. sideUntil is the end of the last block in
        // which one was there; ringZeros counts the silence written to its ring since, so a ring that is all silence
        // is left alone.
        bool side = false;
        juce::int64 sideUntil = std::numeric_limits<juce::int64>::min(), ringZeros = 0;

        // The last few milliseconds of a loop that was thrown away while it was sounding (fadeAway)
        std::vector<float> tail;
        std::array<std::vector<float>, maxLoopLayers> layerTail;    // the same of each layer (setLayerStems); not on a side lane
        juce::uint32 tailInputMask = 0, tailOutputMask = 0;
    };

    struct Track
    {
        std::array<Lane, maxLoopLanes * 2> lanes;       // the lanes, then each one's side lane (Lane::side)
        int numLanes = 1;
        juce::uint32 wide = 0, tailWide = 0;            // bit l: lane l's side lane holds something (of the loop, of its fading tail)

        TrackState state = TrackState::empty;
        juce::int64 length = 0, phase = 0;
        bool hasBase = false, baseUndone = false, hasDub = false, dubUndone = false, dubDirty = false;

        float gain = 0.0f, gainTarget = 0.0f, gainUp = 1.0f, gainDown = 1.0f;
        float peak = 0.0f;

        // How much of the overdub layer is heard: 1 with it, 0 without, gliding between the two over a few
        // milliseconds so that an undo or a redo never cuts the overdub off (or in) in the middle of a wave.
        float dubGain = 0.0f;

        // A loop thrown away while it was sounding (clear, undo of a first loop, a new song) fades out over
        // these last few samples in place of stopping dead: tailLeft of them are still to be played.
        int tailLeft = 0, tailLanes = 0;

        // recording
        bool recActive = false, preCaptured = false, recForcedEnd = false;
        juce::int64 recStart = 0, recLength = 0, recWrittenTo = 0, recEndAt = -1, recPressedAt = 0, recLead = 0;
        int recComp = 0;
        TrackState afterClose = TrackState::playing;
        int recStartedBySwitch = -1;

        // overdubbing
        bool dubActive = false;
        juce::int64 gateOn = 0, gateOff = 0, dubWrittenTo = 0;
        int dubComp = 0;

        // an overdub that a press has started but a hold or double-press may still take back
        bool tentative = false, tentativeReleased = false;
        int tentativeSwitch = -1;
        juce::int64 tentativeAt = 0;

        // folding an old overdub into the base a piece at a time
        bool folding = false, foldDiscard = false;
        juce::int64 foldNext = 0, foldRemaining = 0;

        // A stem for every layer (setLayerStems). layers: how many layers the loop itself holds (1 once recorded, one
        // more for every overdub folded in); the overdub layer is the next one. keptSlots: how many of them are kept
        // apart in kept[lane][slot] (0: none, the loop is one piece; never 1). Slot 0 is the first recording alone,
        // copied out of the loop the first time an overdub was folded into it; a layer past the last slot shares it.
        // foldSlot, foldCopy and foldKeepBase say what the fold in hand also writes there.
        int layers = 0, keptSlots = 0, foldSlot = -1;
        bool rawOk = false;             // raw layers: the loop was recorded inside the raw pass, so its side lanes hold the raw sockets
        bool sideStale = false;         // a raw pass began or ended over this loop: its side lanes hold the other kind of sound until it is recorded afresh
        bool foldCopy = false, foldKeepBase = false;
        std::array<std::array<float*, maxLoopLayers>, maxLoopLanes> kept {};
        std::array<std::array<signed char, maxLoopLayers>, maxLoopLanes> layerOut {};     // the output of each (-1 not asked yet, -2 none)
        std::array<std::array<signed char, maxLoopLayers>, maxLoopLanes> tailOut {};      // the outputs a fading tail plays into

        juce::int64 stopAt = -1, playStartedAt = -1;
        bool fadingOut = false;

        float level = 1.0f;

        // crash recovery: what was last said about this track (publishKept)
        bool touched = false;                   // a loop buffer was written during this block
        int saidFlags = -1;
        juce::int64 saidLength = -1, saidPhase = -1;
    };

    /** What publishKept says about a track: written by the audio thread only, read by any thread. 'meta' is odd
        while the numbers are being written. */
    struct KeptSaid
    {
        std::atomic<juce::uint32> audio { 0 }, meta { 0 };
        std::atomic<juce::int64> length { 0 }, phase { 0 };
        std::atomic<int> flags { 0 };
    };

    struct RestoreBox
    {
        RestoreSet set;         // each buffer as long as the looper's own (capacity)
    };

    struct Press
    {
        SwitchFunction fn;
        int track = -2;
        TrackState stateBefore = TrackState::empty;
        bool down = false;
    };

    struct Message
    {
        enum class Type { pedal, clearAll } type = Type::pedal;
        PedalEvent event;
    };

    // ---- audio thread ----
    void applyPending() noexcept;
    void resetAll (bool logIt) noexcept;
    void rebuildRouting() noexcept;
    void handle (const Message&) noexcept;
    void handleDown (int sw, bool isDouble) noexcept;
    void handleHold (int sw) noexcept;
    void handleUp (int sw) noexcept;
    void perform (LoopAction, int track, int sw, bool allowTentative) noexcept;
    void fireAssigns (LoopAssign::Source, int bankOrZero, int swOrTrack, int edge = 0) noexcept;
    void finishOtherRecordings (int track) noexcept;
    void drainAssigns() noexcept;

    void recPlay (int track, int sw, bool allowTentative) noexcept;
    void startRecording (int track, int sw) noexcept;
    void pressToClose (int track, TrackState next) noexcept;
    void closeRecording (int track, juce::int64 length) noexcept;
    void cancelRecording (int track, bool logIt) noexcept;
    void startPlaying (int track) noexcept;
    void placeReturningTracks() noexcept;
    void stopTrack (int track, bool immediately) noexcept;
    void finishStop (int track) noexcept;
    void beginOverdub (int track, juce::int64 pressedAt) noexcept;
    void endOverdub (int track) noexcept;
    void confirmTentative (int track) noexcept;
    void cancelTentative (int track, bool logIt) noexcept;
    void undo (int track) noexcept;
    void clearTrack (int track, bool logIt) noexcept;
    void fadeAway (Track&) noexcept;
    void writeDub (Track&, juce::int64 upTo) noexcept;
    void clearEverything() noexcept;
    void allStartStop() noexcept;
    void stopAllAtLongestEnd() noexcept;

    void fireTimed() noexcept;
    juce::int64 nextTimed (juce::int64 after, juce::int64 limit) const noexcept;
    void render (juce::int64 from, juce::int64 to, float* const* outputs, int offset) noexcept;
    void runWriters (juce::int64 blockEnd) noexcept;
    void fold (Track&, juce::int64 count) noexcept;
    void finishFold (Track&) noexcept;
    void updateGain (Track&) noexcept;
    void updateTransport() noexcept;
    void setBar (juce::int64 samples) noexcept;
    juce::int64 nextBar (juce::int64 atOrAfter) const noexcept;
    juce::int64 positionOf (const Track&, juce::int64 time) const noexcept;
    bool isActive (const Track&) const noexcept;
    void log (LoopLogEntry::Kind, int track, juce::int64 a = 0, double b = 0.0) noexcept;
    void publish() noexcept;
    void publishKept() noexcept;
    void applyRestore() noexcept;

    void tap (Timed::Kind, int offset, const PedalEvent*, const char* name) noexcept;

    const Timed* timedList = nullptr;
    int numTimed = 0;
    std::array<Timed, 64> taps {};
    int tapCount = 0;

    float* const* laneBuses = nullptr;
    int numLaneBuses = 0;
    float* strayBus = nullptr;

    LayerStems* layerStems = nullptr;               // a stem for every layer (setLayerStems)
    bool hadLayerStems = false;
    bool rawPass = false;                           // raw layers (setRawInputs): the side lanes are fed the raw sockets
    const float* const* rawInputs = nullptr;
    int numRawInputs = 0;

    /** Which lane a layer of lane `l` is read from: the lane itself, its side lane in a raw pass (there it holds the
        raw sockets), or none when the loop was not recorded wholly inside the raw pass. */
    const Lane* layerSource (const Track& tr, int l) const noexcept
    {
        if (! rawPass)
            return &tr.lanes[(size_t) l];

        return tr.rawOk ? &tr.lanes[(size_t) (maxLoopLanes + l)] : nullptr;
    }
    void forgetLayers() noexcept;
    void forgetLayers (Track&) noexcept;
    float* layerOutput (Track&, int track, int lane, int slot) noexcept;
    void renderLayers (Track&, int track, int lane, juce::int64 startIndex, float startGain, float startDub, float dubTarget,
                       bool dubGliding, bool withDub, float dubStep, int count, int offset) noexcept;

    const float* const* inputSides = nullptr;       // loops in stereo (setSides)
    float* const* laneSideBuses = nullptr;
    int numInputSides = 0, numLaneSideBuses = 0;
    juce::uint32 sideBusUsed = 0;

    double rate = 0.0;
    juce::int64 capacity = 0, ringSize = 0, ringMask = 0;
    int fadeSamples = 0, crossfade = 0, startRamp = 0, stopRamp = 0;

    std::array<Track, numLoopTracks> tracks;
    std::array<Press, numPedalSwitches> presses {};
    SwitchFunction functions[numLoopBanks][9];

    SongSetup activeSong;
    LooperOptions activeOptions;

    juce::int64 now = 0, origin = 0, bar = 0;   // bar = samples in one bar, 0 = not known yet
    bool running = false;
    int bank = 0, currentTrack = 0, currentBlock = 0;
    int lastRecTrack = -1, recTrackBefore = -1;     // the track of the last recording or overdub: what Undo/redo acts on
    bool runningBefore = false;                     // was anything going just before this press

    struct PendingAssign { LoopAction action; int track; int edge; };     // edge: 0 = a switch, 1 = the source track began to play, 2 = it stopped
    std::array<PendingAssign, 64> assignQueue {};
    int assignCount = 0;
    bool drainingAssigns = false;

    // ---- shared ----
    std::atomic<int> compensation { 0 };
    std::atomic<bool> switchedOff { false };
    std::atomic<bool> endAsked { false };

    juce::SpinLock producerLock;
    juce::AbstractFifo messageFifo { 256 };
    std::array<Message, 256> messages {};

    mutable juce::SpinLock configLock;
    SongSetup pendingSong, shownSong;
    LooperOptions pendingOptions, shownOptions;
    bool songPending = false, optionsPending = false;
    std::atomic<bool> anyPending { false };

    mutable juce::SpinLock snapshotLock;
    LooperSnapshot shared;

    // ---- crash recovery ----
    std::array<KeptSaid, numLoopTracks> said;
    std::atomic<juce::int64> saidBar { 0 };
    std::atomic<int> saidTransport { 0 };
    std::atomic<juce::uint32> blocksDone { 0 }, asked { 0 }, taken { 0 };
    std::atomic<bool> inProcess { false };
    juce::CriticalSection bufferGuard;          // prepare, copyTrack and freeing a restore: never the audio thread
    juce::SpinLock restoreLock;
    std::unique_ptr<RestoreBox> restoreBox;
    std::atomic<bool> restoreWaiting { false };
    std::atomic<int> restoredMask { -1 };

    juce::AbstractFifo logFifo { 512 };
    juce::AbstractFifo spanFifo { 64 };            // loop blocks (setSpanClock)
    std::array<SpanNote, 64> spanNotes {};
    juce::int64 spanPlace = noSpanClock, spanShift = noSpanClock;
    std::array<juce::int64, numLoopTracks> playRef {}, playRefLength {};     // loop blocks: where each track played from at the last block
    void noteMoves() noexcept;
    void noteSpan (const Track&, int track, bool overdub, juce::int64 from, juce::int64 to, juce::int64 anchor) noexcept;
    std::array<LoopLogEntry, 512> logEntries {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Looper)
};

} // namespace gigrig
