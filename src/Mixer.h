#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "FaderBanks.h"
#include "MasterPlayer.h"
#include "Loudness.h"
#include "MasterChain.h"
#include "LayerStems.h"
#include "MixRecorder.h"
#include "Spectrum.h"
#include "effects/Chain.h"
#include "effects/mixer/MixerBlocks.h"

#include <array>
#include <atomic>
#include <functional>
#include <vector>

namespace gigrig
{

/** The mixer stage inside the audio engine (built 26 Nov 2026, see docs/mixer.md and the
    design doc's "Signal flow" and "Mixer, presets and IEMs").

    Switched off (the default) it does nothing at all: effect chains and loops go to the
    returns exactly as before, and the CQ12T does the mixing. Switched on, the app is the mixer:

        socket, after its effects chain (the same point the looper hears)
          + every loop that was recorded from that socket          <- each loop returns to its own channel
          -> record point "after looper"
          -> channel gate, source enhancer, warmth, EQ, then compressor, 1176-style and LA-2A style compressors
          -> fader, pan, mute -> main mix
          -> sends: monitor 1, monitor 2, and the four mixer effects (reverbs and delays)
        mixer effects -> wet low cut and high cut -> main mix and monitors
        main mix / each monitor -> compressor, bus compressor, EQ, tape, limiter, line delay, level -> a return (or a pair)

    So the mixer's reverbs and delays come after the looper and are never baked into a loop,
    and a monitor send carries its channel live and looped together with no extra rule.

    Four kinds of preset, loaded independently:
      act       the mix (Tom, 4 Dec 2026): everything before the main fader. Every channel (what is plugged in,
                names, levels, EQ, compressors, every send) and the main output's compressors and tape, which
                are hit harder or softer by more or fewer players.
      venue/PA  what the room changes: the main output's EQ, notches, limiter, line delay and level, the fills,
                and the mixer effects (each one's level is "how much reverb in this room").
                Never the main output's compressors or tape, never anything on a channel.
      monitors  the two monitor outputs
      output    one output's processing, loadable into any output
    Changing songs never touches any of them.

    Nothing here adds delay (except the line delay, when it is set). */

constexpr int numMixChannels = 12;      // channel 9 (the duo partner's in-ear vocal) added 29 Nov 2026; 10 to 12 added 4 Dec 2026
/** Channels 10, 11 and 12 (Tom, 4 Dec 2026): with the board's own kick pad the stomp needs no input of the
    interface, so an eight-input interface has eight sockets for leads and the mixer needs a channel for each.
    They are named Channel 8, 9 and 10 (Tom: carry on counting the ordinary channels, not the in-ear ones),
    start switched off, on no socket, and an act saved before them switches them off again when it loads
    (an act is every channel). Channels 1 to 9 keep their numbers: they are in act files on Tom's disk. */
constexpr int firstSpareChannel = 9;
constexpr int numMixFx = 8;
/** The mixer's effect slots 5 to 8 (Tom, 28 Dec 2026: "the option of 8 ... makes sense"): spare slots. They start off, are left
    off every screen until one is switched on (+ FX, as + Ch for a spare channel), an off slot does no work at all, and an act
    saved before them switches them off again. Slots 1 to 4 keep their numbers (act, venue and song files). */
constexpr int firstSpareFx = 4;
constexpr int numMixMonitors = 2;
/** Fill 1 and Fill 2 are the delay speakers, or aux / sub sends (Tom, 29 Nov 2026).
    Outputs 5 and 6 are In-ears 1 and In-ears 2 (Tom, 7 Dec 2026, with the six-socket interface: the two headphone sockets
    are two stereo in-ear mixes that are always live). Each is the in-ear side of one monitor: it takes that monitor's
    sends, with the in-ear channel of that monitor in it (and the ordinary send that channel stands in for left out), and
    has its own EQ, limiter and level. The monitor itself then stays the wedge's mix, so wedge and in-ears run side by
    side. For one day (build 331) these two were "Spare 1" and "Spare 2", aux mixes for an eight-socket interface: their
    places in the files ("fill 3", "fill 4") are kept, their own sends (fill3=, fill4=) are no longer used. */
constexpr int numMixFills = 4;
constexpr int firstSpareFill = 2;
constexpr int numMixOutputs = 1 + numMixMonitors + numMixFills;    // 0 = main, 1 = monitor 1 (Tom), 2 = monitor 2 (the duo partner), 3 and 4 = fill 1 and fill 2, 5 and 6 = in-ears 1 and in-ears 2
constexpr int firstFillOutput = 1 + numMixMonitors;
constexpr int firstEarsOutput = 1 + numMixMonitors + firstSpareFill;
static_assert (numMixChannels == BlockLaps::channelsTimed && numMixFx == BlockLaps::mixFxTimed && numMixOutputs == BlockLaps::outputsTimed, "effects/BlockLaps.h counts the mixer's parts: keep it in step");
constexpr bool isEarsOutput (int o) noexcept    { return o >= firstEarsOutput && o < numMixOutputs; }
constexpr bool isFillOutput (int o) noexcept    { return o >= firstFillOutput && o < numMixOutputs; }
constexpr bool isMonitorOutput (int o) noexcept { return o >= 1 && o < firstFillOutput; }
/** Sound in air at about 20 degrees: metres in one millisecond. A fill speaker's delay is shown in metres with it. */
constexpr float metresPerMs = 0.343f;
/** A fill speaker set by distance is held back this much more than the sound takes to reach it, so the
    sound still seems to come from the stage (Tom, 30 Nov 2026: "less than you might think"). */
constexpr float fillLeadMs = 2.0f;
/** The speaker delay for a distance in metres, and back. A fill adds fillLeadMs; the main output does not. */
inline float speakerDelayMs (float metres, bool fill) noexcept   { return metres <= 0.0f ? 0.0f : metres / metresPerMs + (fill ? fillLeadMs : 0.0f); }
inline float speakerDistanceM (float ms, bool fill) noexcept     { const float m = (ms - (fill ? fillLeadMs : 0.0f)) * metresPerMs; return m > 0.0f ? m : 0.0f; }
constexpr int numMixSockets = 16;
constexpr float gainNotSet = -1.0f;     // MixChannelSetup::gainDb: this channel's preamp Gain has never been set from the rig
constexpr int instNotSet = -1;          // MixChannelSetup::inst: this channel's socket has never been set to Line or Inst from the rig
constexpr float mixOffDb = -90.0f;      // a fader or send at or below this is off
inline std::array<float, numMixFills> fillSendsOff() noexcept   { std::array<float, numMixFills> a; a.fill (mixOffDb); return a; }
/** The rig's eight output signals a festival direct out can take (MixerSetup::directOut): Out 1 to Out 4, then IEM 1 L, IEM 1 R,
    IEM 2 L, IEM 2 R. */
constexpr int numDirectSockets = 8;

/** The colours a channel strip can be given by hand (Tom, 23 Dec 2026: Nikayla's channel in green), the colours the page already
    uses for the sounds and its screens, nothing more. The words are saved in act files (key colour=) on Tom's disk: never rename
    or reorder, only add at the end, and keep GR.stripColours in remote/screens.js in step (a check). */
inline constexpr const char* channelColourWords[] = { "red", "orange", "amber", "yellow", "lime", "green", "teal", "blue", "sky", "purple", "pink", "coral", "grey" };
constexpr int numChannelColours = (int) (sizeof (channelColourWords) / sizeof (channelColourWords[0]));
/** The place of a colour word in channelColourWords, or -1 (the colour of the channel's sound) for any other word. */
inline int channelColourIndex (const juce::String& word)
{
    for (int k = 0; k < numChannelColours; ++k)
        if (word.equalsIgnoreCase (channelColourWords[k]))
            return k;
    return -1;
}
inline std::array<int, numDirectSockets> noDirectOuts() noexcept  { std::array<int, numDirectSockets> a; a.fill (-1); return a; }

/** Where each block sits in a channel's processing (MixChannelSetup::strip). */
/** `stripWarmth` is the saturator's place since 28 Dec 2026 (effect `sat`; until then `warmth`, whose word an older act's `order=` line still says). */
constexpr int stripGate = 0, stripEnhancer = 1, stripWarmth = 2, stripEq = 3, stripComp = 4, stripInsert = 5, stripOpto = 6, numStripBlocks = 7;
/** The EQ's place can hold one of three equalisers (Tom, 28 Dec 2026: "having these options is a great idea", with the
    curve EQ "most often"; docs/mixer.md, "Three kinds of channel EQ"). The strip keeps a slot for each, so each keeps its
    own settings while another is in use: the curve EQ (`mixeq`) stays at stripEq, as in every older act, and the two
    studio equalisers sit AFTER the seven blocks, where an older build skips them and so still finds the curve EQ as it
    was left. MixChannelSetup::eqKind says which of the three the sound goes through; it runs at the EQ's place in the
    order and obeys the EQ place's own on/off switch (strip.slots[stripEq].on). The two extra slots' own switches mean
    nothing. */
constexpr int stripEqConsole = 7, stripEqProgram = 8;
/** The de-esser (Tom, 30 Dec 2026: a bright vocal on a condenser with less essing; docs/mixer.md, "The de-esser"): a slot
    after the two studio equalisers, never in the order. It always runs LAST in the strip, after every block in whatever
    order they are, so the compressors, the reverbs, the delays, the monitors and the loops all get the voice de-essed.
    Off to start; an act saved before it has it off. Its own switch is obeyed. */
constexpr int stripDeEsser = 9, numStripSlots = 10;
constexpr int eqCurve = 0, eqConsole = 1, eqProgram = 2, numEqKinds = 3;
/** The words an act file and the page use for the three. On Tom's disk: never rename, only add. */
constexpr const char* eqKindWords[numEqKinds] { "curve", "console", "program" };
/** The strip slot that holds an EQ kind's settings. */
constexpr int eqSlotFor (int kind) noexcept       { return kind == eqConsole ? stripEqConsole : kind == eqProgram ? stripEqProgram : stripEq; }
inline int eqKindIndex (const juce::String& word) noexcept
{
    for (int k = 0; k < numEqKinds; ++k)
        if (word.equalsIgnoreCase (eqKindWords[k]))
            return k;
    return -1;
}
/** The first blocks (gate, source enhancer, warmth, EQ) are the channel's tone; from here on it is the compressors. A monitor can take its sends between the two. */
constexpr int stripSplit = 4;
/** The order a channel's blocks run in (Tom's Rearrange, 3 Dec 2026, docs/mixer.md "Rearranging a channel"):
    each entry is a block's place in MixChannelSetup::strip (stripGate, stripEq ...), first to last. The
    blocks keep their places in the strip whatever the order, so presets and the screens find them as
    before. Input (Trim) is always first and is not in it; the sends, the fader and the loops come after it. */
using StripOrder = std::array<int, numStripBlocks>;
constexpr StripOrder standardStripOrder { stripGate, stripEnhancer, stripWarmth, stripEq, stripComp, stripInsert, stripOpto };
/** Whether an order holds every block exactly once. */
bool validStripOrder (const StripOrder&) noexcept;
/** An order as act files keep it, the blocks' ids with commas ("gate,enhancer,warmth,mixeq,mixcomp,comp,la2a": `warmth` is the file word of the saturator's place, never renamed).
    THE IDS ARE SAVED ON TOM'S DISK: never rename one. */
juce::String stripOrderText (const StripOrder&);
/** And back. An id not known or listed twice is passed over, and a block left out goes after the
    ones listed, in the standard order, so any text gives a whole order. */
StripOrder stripOrderFromText (const juce::String&);
/** Where each block sits in an output's processing (MixOutputSetup::chain). */
constexpr int outEq = 0, outNotches = 1, outComp = 2, outBus = 3, outTape = 4 /* the saturator (sat) since 28 Dec 2026 */, outLimiter = 5, outDelay = 6,
              outInflate = 7 /* added 28 Dec 2026, Tom: the inflator on the main bus; off to start */, numOutBlocks = 8;

/** The order an output's blocks RUN in (Tom, 7 Dec 2026): compressor, bus compressor, EQ, tape, limiter, line delay,
    then its level. The blocks keep their places in MixOutputSetup::chain (above), so every venue, monitor and
    output file on Tom's disk reads as it always did; only the order the sound meets them changed. The notch
    filters are no longer on the screens (the EQ does their job, and has two more bands for it): they start
    switched off, and a venue saved with cuts in them still plays them, right after the EQ, until it is saved without. */
constexpr std::array<int, numOutBlocks> outputRunOrder { outComp, outBus, outEq, outNotches, outTape, outInflate, outLimiter, outDelay };
/** The main output's blocks that belong to the act, the mix's own (Tom, 4 Dec 2026; the inflator 28 Dec 2026): the rest is the venue's. */
constexpr std::array<int, 4> mainActBlocks { outComp, outBus, outTape, outInflate };
/** Where block k (outEq ...) runs in that order. */
constexpr int outputRunPlace (int k) noexcept
{
    for (int i = 0; i < numOutBlocks; ++i)
        if (outputRunOrder[(size_t) i] == k)
            return i;
    return k;
}
/** An output's chain as it runs: the same blocks, in outputRunOrder. */
fx::ChainModel outputRunModel (const fx::ChainModel& chain);
/** The main output's blocks that the break music (and Bluetooth) also go through (Tom, 10 Dec 2026): the room's own, which
    are the venue's EQ, notches, limiter and line delay, as they are set for the main mix. Never its compressors or tape:
    those shape the live mix and belong to the act. */
constexpr std::array<int, 4> musicRunOrder { outEq, outNotches, outLimiter, outDelay };
fx::ChainModel musicRunModel (const fx::ChainModel& chain);

/** Where a monitor takes its sends from in each channel. */
enum class TapPoint { beforeProcessing, afterEq, afterCompressors };

/** One send's own choice of where it is taken (MixChannelSetup::monTap, fillTap). The numbers go to the page: only add. */
constexpr int sendAsOutput = -1, sendPost = 0, sendPre = 1;
/** A channel's sends to the mixer's effect slots all start off. */
constexpr std::array<float, numMixFx> fxSendsOff() { std::array<float, numMixFx> a {}; for (auto& x : a) x = mixOffDb; return a; }
template <size_t n> constexpr std::array<int, n> sendTapsAsOutput() { std::array<int, n> a {}; for (auto& x : a) x = sendAsOutput; return a; }

/** What a channel records when Record is pressed (the Recording tab, docs/recording.md).
    afterLooper is the channel's live sound before its own gate, EQ and compressors, with its loops;
    afterProcessing is the same point after them (the sound its fader gets). */
enum class RecordPoint { none, raw, afterEffects, afterLooper, afterProcessing };
constexpr int numRecordPoints = 5;

/** The recorder's slots: one for each channel, then the main mix, the recording mix and the mixer's effects. */
constexpr int recSlotMain = numMixChannels, recSlotMix = numMixChannels + 1, recSlotFx = numMixChannels + 2;
/** Then one for each channel's socket, raw: the copy a virtual soundcheck plays back (docs/recording.md). */
constexpr int recSlotRaw = recSlotFx + numMixFx;
/** Then the recording mix from just before its mastering chain (28 Dec 2026, Tom: master a recording again;
    MasterPlayer, docs/recording.md, "Mastering a recording again"): written whenever the recording mix is. */
constexpr int recSlotPreMaster = recSlotRaw + numMixChannels;
/** Then the loop layers (29 Dec 2026, Tom: a stem for every loop and overdub; src/LayerStems.h): one for each of the
    looper's layer outputs, written only by a recording made with layer stems. */
constexpr int recSlotLayer = recSlotPreMaster + 1;

/** What a recording made again from a soundcheck writes beside its mixes (startRecording): nothing more, a stem for
    every channel with its loops in it, or the channel's live sound and every loop layer as files of their own. */
constexpr int stemsOff = 0, stemsChannels = 1, stemsLayers = 2, stemsRaw = 3;

struct MixChannelSetup
{
    juce::String name;
    bool on = false;
    int socket = -1;                    // 0-based input socket, as the looper hears it (after that socket's effects chain); -1 = none
    float trimDb = 0.0f;
    /** The interface's own preamp Gain for this channel's socket, in dB (Tom, 7 Dec 2026; src/PreampControl.h). gainNotSet
        (how every channel starts, and all an act saved before this holds) = never set: the preamp is left as it is.
        It changes no sample in the rig: it is only ever handed to the interface, when the rig can set that interface. */
    float gainDb = gainNotSet;
    /** The interface's Line / Inst switch for this channel's socket (11 Dec 2026, src/PreampControl.h): 0 Line, 1 Inst,
        instNotSet (how every channel starts, and all an act saved before this holds) = never set, the socket is left as it is.
        Like Gain it is only handed to the interface. */
    int inst = instNotSet;
    /** 48 V on this channel's socket, saved with the act (Tom, 12 Dec 2026: "I'd prefer 48v be saved with the act and have a popup
        that says 48v will be active on input 1. Continue"): 0 off, 1 on, instNotSet never set (left as the unit has it). An act
        that says 1 NEVER switches it on by itself: the rig asks once ("48V will be active on In 1", Continue) and only Continue
        switches it on (src/PreampControl.h). 0 switches it off at once. */
    int phantom = instNotSet;
    /** The Scarlett's Air on this channel's socket (Tom, 12 Dec 2026, the Scarlett tidy-up): 0 Off, 1 Presence, 2 Presence + Drive,
        instNotSet never set (left as the unit has it). Saved with the act like Inst, only ever handed to the interface. Act key `air=`,
        written only once set: on Tom's disk, never rename. */
    int air = instNotSet;
    /** The Scarlett's Safe (Clip Safe: the unit pulls its own Gain down before the converter clips) on this channel's socket,
        the same day: 0 off, 1 on, instNotSet never set. Act key `safe=`, written only once set; never rename. */
    int safe = instNotSet;
    /** Which input layout (src/InputPatch.h) the Gain, Inst and 48 V above were set under (12 Dec 2026, the move to the Scarlett's
        layout; the W1 found an act from build 426 moving In 4 to 0 dB): -1 = not said, which is every act saved before that day, all
        set with no layout (straight); else (int) inputs::Layout. Under another layout the channel's socket is another of the unit's
        sockets, so the rig hands that preamp nothing and takes nothing from it until Tom sets Gain, Inst, 48 V, Air or Safe again, which says
        they belong to the layout in use (src/PreampControl.h). A channel moved to another socket (From) still takes its Gain with it,
        the desk's way. Act key `preamplayout=`, words `straight` / `scarlett` (inputs::word), written only when known: on Tom's
        disk, never rename. */
    int preampLayout = -1;
    bool mute = false;
    float faderDb = 0.0f;               // into the main mix
    float pan = 0.0f;                   // -1 left .. 1 right
    std::array<float, numMixMonitors> monDb { mixOffDb, mixOffDb };
    std::array<float, numMixFills> fillDb = fillSendsOff();     // to a fill output that takes its own sends (not one that follows the main mix)
    /** Pre or Post, one choice per send (Tom, 7 Dec 2026, the way his Wing does it, so one monitor can hear the vocal
        before its fader and the guitar after it). sendAsOutput (how every send starts, and all an act saved before this
        holds) = as that output's own preFader and tap say, so nothing saved changes. sendPost = after the whole channel
        and its fader and mute. sendPre = before the fader and the mute, taken at the channel's own preTap. */
    std::array<int, numMixMonitors> monTap = sendTapsAsOutput<numMixMonitors>();
    std::array<int, numMixFills> fillTap = sendTapsAsOutput<numMixFills>();
    /** Where this channel's Pre sends to the monitors are taken (one choice for the channel; it does nothing while every
        send is Post). A fill's send is always the whole channel. */
    TapPoint preTap = TapPoint::afterCompressors;
    std::array<float, numMixFx> fxDb = fxSendsOff();
    /** 0: an ordinary channel. 1 or 2: an in-ear channel for monitor 1 or 2 (Tom, 29 Nov 2026). Its fader is
        its send into that monitor alone, taken after its own processing: it is never in the main mix, a
        reverb, a fill or the recording mix. It sounds only while that monitor is set to in-ears, and then a
        channel on the same socket sends nothing to that monitor (the in-ear channel takes its place). */
    int iem = 0;
    /** An in-ear channel's own reverb (Tom, 30 Nov 2026): one plate, off until switched on, after the
        channel's own processing. It is heard only in that singer's in-ears, never in the main mix. */
    fx::ChainModel iemVerb;
    RecordPoint record = RecordPoint::afterLooper;
    int directReturn = -1;              // sound-crew direct out: this channel alone (live and looped, before its EQ) on a return; -1 = none
    bool link = false;                  // stereo: another channel is this one's right side and follows every setting (this one pans left, that one right)
    int linkTo = -1;                    // which channel carries the right side while link is set: -1 = the next one along (as always), else its index (7 Dec 2026: any channel can go stereo)
    fx::ChainModel strip;               // gate, enhancer, warmth, mixeq | mixcomp, the 1176-style compressor (comp), the LA-2A style one (la2a)
    StripOrder order = standardStripOrder;      // the order the sound meets those blocks (3 Dec 2026); the strip itself stays in the order above
    /** The key of this channel's own compressor (the mixcomp at stripComp), Tom, 4 Dec 2026: another channel
        (0-based) whose sound the compressor listens to in place of this one's, so a stomp can duck the bass.
        -1 = none: the compressor is an ordinary one, in its place in the strip, as it always was. With a key
        (and the compressor switched on) it works AFTER the looper, on the channel's live sound and its loops
        together, so a loop already playing is ducked too and no loop is recorded with the ducking in it. */
    int compKey = -1;
    /** Which equaliser the EQ's place holds (28 Dec 2026): eqCurve (the curve EQ, as every channel starts and all an older
        act holds), eqConsole or eqProgram. Act key `eq=`, written only when it is not the curve EQ. Each kind keeps its own
        settings in its own strip slot (eqSlotFor), so going back finds the curve as it was left. */
    int eqKind = eqCurve;
    /** The colour the screens draw this channel in (Tom, 23 Dec 2026): -1 = the colour of its sound (the effects chain on its
        socket, the duo partner green), as every channel starts and all an older act holds; else an index into channelColourWords.
        Looks only: it changes nothing that is heard. Saved with the act. */
    int colour = -1;
    // The recording mix (Tom, 28 Nov 2026): a second balance of the same channels, only ever written to a file.
    float recDb = 0.0f;                 // this much louder or quieter than in the main mix (it follows the fader and the mute); mixOffDb = not in it
    float recPan = 0.0f;                // its own pan, -1 left .. 1 right
};

/** MixFxSetup::earDb: this effect's level in a monitor's in-ears was never set, so it is the monitor's own send there, as before 1 Jan 2027. */
constexpr float earsAsMonitor = 1000.0f;

struct MixFxSetup
{
    juce::String name;                  // Tom's own name for the slot ("FX 1" until he gives one); saved with the act
    bool on = true;
    fx::ChainModel effect;              // one reverb or delay from the effects list (any of mixerFxChoices)
    float lowCutHz = 20.0f, highCutHz = 20000.0f;   // on the wet sound only
    float returnDb = 0.0f;              // into the main mix
    std::array<float, numMixMonitors> monDb { mixOffDb, mixOffDb };
    std::array<float, numMixFills> fillDb = fillSendsOff();     // to a fill output that takes its own sends
    fx::ChainModel eq;                  // one mixeq, on what goes INTO the effect (Tom, 27 Nov 2026)
    // In the recording mix: its own level there, whatever its return into the main mix is (Tom, 27 Dec 2026: "it should probably just
    // stand on its own"; the page marks it Pre). Until that day it was this much louder or quieter than the return: a file with only
    // the old "reclevel=" line reads as that line plus the return (act key "recfx=", never rename).
    float recDb = 0.0f;
    /** The colour the screens draw this slot in (Tom, 28 Dec 2026, as a channel's): -1 = none of its own (the colour its name
        gives it, as before, or the screens' plain one); else an index into channelColourWords. Looks only: it changes nothing
        that is heard. Saved with the act, key colour= in [fx N], written only once picked. */
    int colour = -1;
    /** Removed (Tom, 1 Jan 2027: "couldn't find a way to delete them"): the slot is off, nothing is sent to it and it is on
        no screen until + FX adds it again, the way FX 5 to FX 8 start. Only ever true while the slot is off; switching it on
        by any road clears it (Mixer::pushFx). Saved with the act, key removed= in [fx N], written only when set, so every older act has none removed. */
    bool removed = false;
    /** Duck (Tom, 1 Jan 2027: "the reverb or delay dips while you sing and comes up in the gaps"): the channel whose sound
        turns this effect down, or -1 for none. It is heard after that channel's own processing and before its fader, loops
        with it. The whole wet sound dips, everywhere it goes (main mix, monitors, in-ears, fills, the recording mix).
        duckDb is how far it dips at most, duckThreshDb the level the key must reach, duckReleaseMs how long it takes to
        come back. No key = not there at all, sample for sample. Saved with the act in [fx N], keys duckkey= (a channel
        number), duck=, duckthresh=, duckrelease=, written only while there is a key: never rename. */
    /** The effect's own level in each monitor's in-ears (Tom, 1 Jan 2027: "separate IEM send levels for FX"; more reverb in
        the ears than in the wedge). earsAsMonitor = never set = the monitor's send feeds its in-ears too, as every build
        before and every older act. Heard only while that monitor's In-ears output is live. Saved with the act in [fx N], keys
        ears1=, ears2=, written only once set: never rename. */
    std::array<float, numMixMonitors> earDb { earsAsMonitor, earsAsMonitor };
    int duckKey = -1;
    float duckDb = 6.0f, duckThreshDb = -40.0f, duckReleaseMs = 300.0f;
};

constexpr float duckMaxDb = 24.0f, duckKneeDb = 6.0f;

/** MixOutputSetup::rigSocket: this output's socket on the rig was never chosen, so it is where it was before 9 Dec 2026
    (the main mix on Out 1 and Out 2, a monitor on its Aux socket, a fill on no socket). */
constexpr int rigSocketUsual = -2;

struct MixOutputSetup
{
    juce::String name;
    float levelDb = 0.0f;
    bool mute = false;
    bool mono = true;                   // left and right summed and sent as one signal
    bool preFader = false;              // sends taken before the channel faders and mutes; off = after them (Tom, 7 Dec 2026: everything post-fader unless he says so)
    TapPoint tap = TapPoint::afterCompressors;   // monitors: where in each channel the sends are taken
    int firstReturn = -1;               // 0-based return, -1 = not connected
    bool pair = true;                   // also on the next return (the right side, or the same mono signal again)
    /** Which of the rig's own four XLR sockets it leaves on (Tom, 9 Dec 2026; Mixer::setRigSocket): 0 to 3 = Out 1, Out 2,
        Out 3, Out 4; -1 = none; rigSocketUsual = never chosen. The main mix on one socket is mono there; never chosen it is on
        Out 1 and Out 2. Only used on the rig's own sockets (Mixer::mainLocked), SAVED WITH THE VENUE for the main mix, the
        monitors and the fills alike, and apart from firstReturn and pair, which stay the test interface's wiring. */
    int rigSocket = rigSocketUsual;
    bool inEars = false;                // monitors: in-ears, not a wedge (the in-ear channels sound only then)
    /** Monitors: the board's MON knob turns this monitor's in-ears output (In-ears 1 or 2) and not the wedge, while that output
        is live (Tom, 11 Dec 2026: wired in-ears straight off the interface's headphone sockets have no belt pack to set them).
        Only which output a knob turns: it changes nothing that is heard. Saved with the monitors set-up, key knob= (on Tom's disk). */
    bool knobEars = false;
    bool follow = true;                 // fills: a copy of the main mix as the PA gets it; off = its own sends from each channel (an aux, a sub). Monitors (14 Dec 2026, one wedge for a duo): the same, but start off (defaultMixerSetup)
    fx::ChainModel chain;               // mixeq, notches, mixcomp, buscomp, tape, limiter, linedelay
};

/** What the Recording tab sets apart from each channel's own record point: which mixes are
    written, and the recording mix's own level, EQ and limiter. */
struct MixRecordSetup
{
    bool mainMix = true;                // "Main mix": a stereo file of the main output, as the PA gets it
    bool mix = true;                    // "Recording mix": a stereo file of the recording mix
    bool fxTracks = false;              // each of the mixer's reverbs and delays (its wet sound alone) as a file of its own
    bool checkCopy = true;              // every socket in use also raw, so the recording can be played back as a virtual soundcheck
    float levelDb = 0.0f;               // the recording mix's level
    /** The master chain (28 Dec 2026, docs/recording.md "The master chain"), held in this order in files, which only ever grows
        at its end: mixeq, buscomp, masterlimit (a "limiter" before that day: conform carries its Ceiling and Release over),
        mseq, consoleeq, programeq, la2a, sat, inflate, cleancomp, cleancomp, air, clipper. It RUNS in recRunOrder. */
    fx::ChainModel chain;
    /** Tom's own order for the master chain (28 Dec 2026: "the order that you have set up is pretty bang on for 90% of
        applications, but there might be a certain circumstance where I'd like to change it"): slot numbers in working order.
        Empty = the standard order, recRunOrder. Saved with the act (key order= under [recording], only when not standard). */
    std::vector<int> order;
};

constexpr int recEq = 0, recBus = 1, recLimiter = 2, recMs = 3, recConsole = 4, recProgram = 5, recLevelComp = 6, recSat = 7, recInflate = 8,
              recComp1 = 9, recComp2 = 10, recAir = 11, recClip = 12, numRecBlocks = 13;
/** The order the master chain works in (Tom, 28 Dec 2026; change it here, nowhere else): the clean EQs for cleanup first (the curve
    EQ, whose dynamic bands are also the multiband compressor Tom reaches for now and then, and the mid-side EQ), then the two clean
    compressors in series (quick, then slower), the two studio equalisers for colour and tone, the extras (glue, the optical
    compressor, saturation, Air), the inflator, the clipper and the limiter last. */
constexpr std::array<int, numRecBlocks> recRunOrder { recEq, recMs, recComp1, recComp2, recConsole, recProgram, recBus, recLevelComp,
                                                      recSat, recAir, recInflate, recClip, recLimiter };
/** The order the recording mix's chain works in now: its own order if it holds every slot once, else the standard order. */
std::vector<int> recordRunOrder (const MixRecordSetup& s);
/** Whether an order holds every slot of the master chain exactly once. */
bool isRecordOrder (const std::vector<int>& order);

struct MixerSetup
{
    MixRecordSetup rec;
    std::array<MixChannelSetup, numMixChannels> channel;
    std::array<MixFxSetup, numMixFx> fx;
    std::array<MixOutputSetup, numMixOutputs> output;
    /** The FOH fader (Tom, 10 Dec 2026): one level over everything that goes to the audience, which is the main mix
        and both fills, never a monitor or the in-ears. It has no processing: it is each of those outputs' own level
        moved by this much, so their balance stays. Saved with the venue. */
    float fohDb = 0.0f;
    /** Festival direct outs (Tom, 18 Dec 2026; docs/mixer.md, "Festival direct outs"): for each of the rig's eight output
        signals (numDirectSockets: Out 1 to Out 4, IEM 1 L to IEM 2 R), the channel (0-based) whose sound alone leaves there
        for a sound crew, or -1. A channel is on one socket at most. Its sound is the channel's source after its effects and
        Trim, with its loops, and none of the mixer's own processing, fader, reverbs or delays (the same tap as the old
        per-channel direct out). Only used on the rig's own sockets (Mixer::mainLocked); SAVED WITH THE VENUE, and a venue
        without them (every venue saved before that day) has none, so they are off until a festival venue is loaded.
        Never on a socket the main mix is on; a monitor or fill on a direct's socket is on none; a direct on either side of
        an in-ear socket takes that In-ears output off its pair until the direct is taken off again. */
    std::array<int, numDirectSockets> directOut = noDirectOuts();
};

/** Stereo channels (7 Dec 2026, Tom: any channel goes stereo by choosing its two sockets, whatever sits beside it). The channel
    that carries c's right side, or -1 when c is not the left side of a stereo channel. */
inline int stereoRightOf (const MixerSetup& s, int c) noexcept
{
    if (c < 0 || c >= numMixChannels || ! s.channel[(size_t) c].link)
        return -1;

    const int r = s.channel[(size_t) c].linkTo >= 0 ? s.channel[(size_t) c].linkTo : c + 1;
    return r < numMixChannels && r != c ? r : -1;
}

/** Whether channel c's send to monitor m is Pre or Post, worked out: its own choice, or the monitor's. */
inline int monSendTapOf (const MixerSetup& s, int c, int m) noexcept
{
    const int own = s.channel[(size_t) c].monTap[(size_t) m];
    return own >= 0 ? own : s.output[(size_t) (m + 1)].preFader ? sendPre : sendPost;
}

/** The channel c carries the right side of, or -1 when c is a channel of its own. */
inline int stereoLeftOf (const MixerSetup& s, int c) noexcept
{
    for (int l = 0; l < numMixChannels; ++l)
        if (l != c && stereoRightOf (s, l) == c)
            return l;

    return -1;
}

/** The filters block of a mixer effect went on 7 Dec 2026 (Tom: its EQ has an HPF and an LPF already, so two more
    cuts are "null and void"). A set-up saved with wet cuts keeps its sound: they move into the HPF and LPF of the
    effect's EQ (the tighter of the two where both were set; the same filter, now in front of the effect and not
    behind it), and the wet cuts go to their ends, where they do nothing. Every file that is read goes through this.
    The lowcut= and highcut= lines are still written (at their ends), so an older build reads a newer file. */
void foldWetCuts (MixFxSetup&);
/** Tom's front, middle, back and room reverbs (28 Dec 2026, his way of placing instruments in one room for a mix; docs/mixer.md,
    "Front, back and room reverbs"): the same classic digital reverb in each slot, with E/L on and its Early share, Width,
    Pre-Dly and Depth set as he described them, decays alike, and an HPF and LPF on the EQ in front. Only somewhere to start: he
    tunes them by ear. The words "front", "mid", "back" and "room" are the page's (order mix.fx key spatial); -1 for any other. */
int spatialRoleOf (const juce::String& word);
/** Sets the slot up as that role: its reverb (the classic digital reverb with the role's settings), the HPF and LPF of the EQ in
    front, and its name if it still has the one it started with ("FX N"). Its sends, return, on switch and colour are left alone. */
void startSpatialReverb (MixFxSetup&, int slot, int role);

/** The mixer as it starts: Tom's sources in the design doc's order, three ready effects with
    every send off, everything flat. */
MixerSetup defaultMixerSetup();
fx::ChainModel defaultStripModel();
/** An in-ear channel's own reverb: one plate, switched off. */
fx::ChainModel defaultIemVerbModel();
/** An in-ear channel's reverb as the rig keeps it: one steel plate. A model that still holds the first, simple plate (an
    act saved before 28 Dec 2026) has its settings carried over (steelPlateFromSimple). */
fx::ChainModel conformIemVerb (const fx::ChainModel& from);
/** A monitor set to in-ears goes stereo on its pair of sockets; set back to a wedge it is mono on its first socket
    (the board's in-ear jacks are wired across each pair of XLRs, so one click swaps them, Tom 30 Nov 2026). */
void setMonitorInEars (MixOutputSetup&, bool inEars);
fx::ChainModel defaultOutputModel();
fx::ChainModel defaultRecordModel();
/** "after the looper" and so on: a record point as a file name and the screens show it. */
juce::String recordPointName (RecordPoint);
/** "none", "raw", "effects", "looper", "processed": a record point as preset files and the remote screen say it. Never rename one. */
const char* recordWord (RecordPoint);
/** The effects a mixer effect slot may hold (ids from the effects list): every studio reverb, then every delay, then those
    no longer offered that an older act or song may still hold there (the spring reverb). Made from the effects list itself
    (fx::EffectType::mixerSlot), so a new reverb or delay is on it with nothing changed here. */
const std::vector<std::string>& mixerFxChoices();
/** "Reverb" or "Delay" for an effect a slot may hold (the heading it is picked under), "Kept" for one a slot may hold
    but the page does not offer, empty for any other. */
juce::String mixerFxGroup (const std::string& type);
/** The first, simple plate has left the mixer (Tom, 28 Dec 2026: "New plate absolutely. The old plate can be removed"): what
    a mixer effect slot saved with it ("plate") opens with, the steel plate with its settings carried over:
      Decay (0.4 to 8 s on its knob)  ->  plate B's Reverberation Time, as far as the gauge goes (0.5 to 5.5 s)
      Pre Delay                       ->  Pre Delay, the same
      HPF                             ->  the nearest place of the Input Filter (Off below 60 Hz)
      Tone                            ->  the Equalizer's high shelf at 4 kHz, 2 dB for each step off 6 (In only when Tone was off 6)
      Width                           ->  Width; a plate that was never widened plays as wide as the steel plate starts (100)
      Reverb                          ->  Mix, at the level the reverb had (measured on Tom's own takes: within about 2 dB,
                                          except a very short plate turned right up, which Mix at 100 cannot reach)
    The file it was read from is not changed until it is saved again. */
fx::SlotModel steelPlateFromSimple (const fx::SlotModel& simple);
/** The simple room and hall reverbs have left the mixer too (Tom, 28 Dec 2026: "These older reverbs can be removed now"):
    a mixer effect slot saved with one opens with the classic digital reverb, its settings carried over:
      Room: Size Small room or Room -> Room A, Hall -> Sm Hall A; Decay -> Mid (in seconds, at least 0.6), Bass 1.2 x Mid;
            the room's own pre-delay for its size; HPF and Width the same; Tone -> Treble (Tone 5 = 6.5 kHz, an octave
            every 2 steps)
      Hall: Space Hall -> Sm Hall B (Lg Hall B from Size 6), Chamber -> Chamber, Church -> Lg Hall B; Decay -> Mid,
            Low x -> Bass as Mid x Low x; Pre-delay (to 200 ms), Diff, Mod, HPF, Width the same; Tone -> Treble (Tone 6 =
            6.5 kHz); Early is left out (the classic unit has no such control)
      Reverb -> Mix, at the level the reverb had, from a table measured on a made-up strum (Mix stops at 10)
    Decay Opt and Vintage start on, as the classic reverb starts. The file is not changed until it is saved again. */
fx::SlotModel classicFromRoom (const fx::SlotModel& room);
fx::SlotModel classicFromHall (const fx::SlotModel& hall);
juce::String mixOutputName (int output);
/** The six output sockets as the finished rig has them (Tom, 7 Dec 2026, the Scarlett 18i16): Out 1, Out 2, Out 3, Out 4,
    and the two stereo in-ear sockets, which are the interface's two headphone outputs: IEM 1 L, IEM 1 R, IEM 2 L, IEM 2 R.
    Eight signals on six sockets. returnIndex is 0-based, as everywhere. (The CQ12T, the test interface, lands them on its
    own channels: there the screens keep its names, returnName.) */
juce::String outputSocketName (int returnIndex);
constexpr int firstAuxReturn = 2;       // returns 1 and 2 are Out 1 and Out 2
constexpr int numAuxReturns = 2;        // Out 3 and Out 4: two wedges, a wedge and a delay speaker, or two delay speakers
constexpr int firstEarsReturn = firstAuxReturn + numAuxReturns;     // then IEM 1 L + R and IEM 2 L + R
constexpr int numRigSockets = firstEarsReturn;                      // the four XLR sockets any output but the in-ears can leave on
constexpr bool isAuxReturn (int r) noexcept                       { return r >= firstAuxReturn && r < firstEarsReturn; }
/** Where things sit on the rig (a starting point for the monitors, fixed for the in-ears): Monitor 1 on Out 3 and Monitor 2 on
    Out 4, each a mono wedge; In-ears 1 on IEM 1 L + R and In-ears 2 on IEM 2 L + R. 0-based return. */
constexpr int usualMonitorReturn (int o) noexcept                 { return firstAuxReturn + (o - 1); }
constexpr int earsReturn (int o) noexcept                         { return firstEarsReturn + 2 * (o - firstEarsOutput); }

//==============================================================================
class Mixer
{
public:
    Mixer();
    ~Mixer();

    //==============================================================================
    // Message thread.

    void setOn (bool shouldBeOn) noexcept               { wanted.store (shouldBeOn); markChanged(); }
    bool isOn() const noexcept                          { return wanted.load(); }

    const MixerSetup& setup() const noexcept            { return now; }
    void setChannel (int c, const MixChannelSetup&);
    void setFx (int f, const MixFxSetup&);
    void setOutput (int o, const MixOutputSetup&);
    /** The rig's own sockets (Tom, 6, 7 and 9 Dec 2026). Locked, the outputs leave where the finished rig has them: In-ears 1
        and 2 on the two in-ear sockets in stereo, always live; the main mix, the monitors and the fills each on the one of
        Out 1 to Out 4 chosen for it with setRigSocket (below), or, never chosen, the main mix on Out 1 + 2, a monitor a mono
        wedge on Out 3 or Out 4, a fill on no socket. The engine locks on every interface but the CQ12T, whose first two
        returns are two of its mono channels. The lock itself is never saved, and what is saved for the test interface
        (firstReturn, pair) is left alone, so plugging the CQ back in finds every output where it was. */
    void setMainLocked (bool shouldBeLocked);
    bool mainLocked() const noexcept                    { return mainLock; }
    /** Where an output really goes out: 0-based first return (-1 = no socket), whether it also uses the next one, whether it
        is sent as one signal, and (a monitor) whether it is the in-ears itself, which it never is on the rig's own sockets. */
    int outputSocket (int o) const noexcept;
    bool outputPair (int o) const noexcept;
    bool outputMono (int o) const noexcept;
    bool outputInEars (int o) const noexcept            { return isMonitorOutput (o) && ! mainLock && now.output[(size_t) o].inEars; }
    /** In-ears m (0 or 1) is on a socket, so it is the in-ear side of monitor m + 1 and that monitor is its wedge. */
    bool earsLive (int m) const noexcept                { return m >= 0 && m < numMixMonitors && outputSocket (firstEarsOutput + m) >= 0; }
    /** The output monitor m's board knob (MON 1 = 1, MON 2 = 2) turns and mutes: its in-ears output when the monitor is set so
        (knobEars) and that output is live, otherwise the monitor itself (on the CQ a monitor of Type IEM is the in-ears itself). */
    int knobOutput (int m) const noexcept
    {
        return isMonitorOutput (m) && now.output[(size_t) m].knobEars && earsLive (m - 1) ? firstEarsOutput + m - 1 : m;
    }
    /** Locked, an output just put on an Aux socket has it to itself: any other monitor or fill there goes to no socket. */
    void takeSocket (int o);
    /** The rig's four XLR sockets (Tom, 9 Dec 2026: "now that we only have 4 xlr outputs, the main channel should have a mono
        option, and outputs should be assignable to output sockets ... saved with a venue"). Puts the main mix, a monitor or a
        fill on one of Out 1, Out 2, Out 3, Out 4 (socket 0 to 3) or on none (-1). The main mix on one socket is mono there and
        leaves the others free; any other value puts it back on Out 1 and Out 2. One socket, one mix: what was on a socket just
        taken goes to none, except that nothing takes a socket the main mix is on (an error text comes back, and nothing moves).
        The in-ears keep their own sockets. It changes the venue (venueChanged) and nothing that is saved for the test interface. */
    juce::String setRigSocket (int o, int socket);
    /** The main mix on NO socket (Tom, 18 Dec 2026, festival direct outs: "I would never ever need a main output if I was
        doing direct outs"): all four XLR sockets are then free for directs. Saved with the venue (`main=none`). The mix
        still runs inside. setRigSocket (0, ...) puts it back on a socket. It is never taken off its socket by anything else. */
    juce::String setMainNoSocket();
    /** Whether the main mix is on that one of the rig's sockets (0 to 3), so no other output can be put there. */
    bool mainHoldsRigSocket (int socket) const noexcept;
    /** Festival direct outs (Tom, 18 Dec 2026; MixerSetup::directOut): puts channel c's direct out on socket 0 to 7 (Out 1 to
        Out 4, IEM 1 L to IEM 2 R), or takes it off every socket with socket -1. A socket the main mix is on is refused (an error
        text comes back, nothing moves); a monitor or fill on the socket goes to none; another channel's direct there is taken
        off; this channel leaves any other socket. It changes the venue. Kept whatever the interface, heard only on the rig's
        own sockets. */
    juce::String setDirectOut (int c, int socket);
    /** The socket (0 to 7) channel c's festival direct out is on as saved, or -1. */
    int directSocketOf (int c) const noexcept;
    /** The channel whose festival direct out is heard on socket s right now (on the rig's sockets, not under the main mix), or -1. */
    int directHeardOn (int s) const noexcept;
    /** Where channel c's direct out leaves now, 0-based return or -1: the festival direct out on the rig's own sockets, the
        old per-channel directReturn on the test interface. */
    int directReturnNow (int c) const noexcept;
    void setAll (const MixerSetup&);
    /** A new order for a channel's blocks (Rearrange) is never heard at once: it runs silently beside the
        old one for reorderWarmSeconds, so its compressors and gates have settled, then takes over in a
        fade of reorderFadeSeconds. No click, no swell. */
    static constexpr double reorderWarmSeconds = 0.1, reorderFadeSeconds = 0.02;
    /** The Recording tab's own settings. They are saved with the act. */
    void setRecord (const MixRecordSetup&);

    // ---- a song's own sends ----
    // A song may set how much of a channel goes to a reverb or a delay (its file's "send" lines).
    // These sit on top of the act: they are not saved in it, they go when another song loads,
    // and they never touch the venue (the reverbs and delays themselves, the main output).
    struct SongSend { int channel = 0, fx = 0; float db = mixOffDb; };
    void setSongSends (const std::vector<SongSend>&);
    std::vector<SongSend> songSends() const;
    bool hasSongSend (int c, int f) const noexcept      { return songHas[(size_t) c][(size_t) f]; }
    void setSongSend (int c, int f, float db);
    void clearSongSend (int c, int f);
    // ---- a song's own reverb and delay settings (Tom's decision, 27 Nov 2026) ----
    // A song may also say which reverb or delay one of the mixer's four effects is, and how it
    // is set (its file's "mixer effect" lines). Like the sends this sits on top: the venue's own
    // effect comes back when another song loads. The EQ, the cuts and the levels stay the venue's.
    struct SongFx { int fx = 0; fx::ChainModel effect; };
    void setSongFx (const std::vector<SongFx>&);
    std::vector<SongFx> songFx() const;
    bool hasSongFx (int f) const noexcept               { return f >= 0 && f < numMixFx && songFxHas[(size_t) f]; }
    void setSongFx (int f, const fx::ChainModel&);
    void clearSongFx (int f);
    /** The reverb or delay an effect is right now: the song's where it has one, else the venue's. */
    const fx::ChainModel& effectNow (int f) const noexcept  { return songFxHas[(size_t) f] ? songFxModel[(size_t) f] : now.fx[(size_t) f].effect; }

    // ---- a song's own channel names (Tom, 4 Dec 2026: band gigs) ----
    // A song may call a channel something else while it is loaded (its file's "channel name" lines). Only what
    // the screens show: the act's own name is untouched and comes back with the next song.
    struct SongName { int channel = 0; juce::String name; };
    void setSongNames (const std::vector<SongName>&);
    std::vector<SongName> songNames() const;
    bool hasSongName (int c) const noexcept             { return c >= 0 && c < numMixChannels && songName[(size_t) c].isNotEmpty(); }
    /** The name a channel shows right now: the song's where it has one, else the act's. */
    juce::String channelName (int c) const;

    /** What a channel sends to an effect right now: the song's value where it has one, else the act's. */
    float sendDb (int c, int f) const noexcept;

    // ---- in-ear channels and fills (29 Nov 2026) ----
    /** An in-ear channel that sounds now, because its monitor is set to in-ears (the screens show it then). False for any other channel. */
    bool inEarLive (int c) const noexcept;
    /** An ordinary channel whose send to monitor m is taken over by an in-ear channel on the same socket. */
    /** inTheEars = false asks about the monitor itself (what its send fader on the screens does): with that monitor's own in-ears
        output live the monitor is the wedge and keeps every send, so nothing is taken there; true asks about the in-ear side. */
    bool sendTakenByInEars (int c, int m, bool inTheEars = false) const noexcept;

    // ---- presets: small text files anyone can read ----
    enum class Preset { act, venue, monitors, output };
    static juce::File presetRoot();
    static juce::File presetFolder (Preset kind, const juce::File& root = presetRoot());
    juce::StringArray presetNames (Preset kind) const;
    /** Uses another folder for presets (the self-test does, so it never touches Tom's files). */
    void setPresetRoot (const juce::File& folder)       { root = folder; }
    juce::File presetRootInUse() const                  { return root; }
    /** Writes the starter presets, each only if no file of that name is there. Returns how many it wrote. */
    int writeStarterPresets();

    juce::String actText() const;
    juce::String venueText() const;
    juce::String monitorsText() const;
    juce::String outputText (int output) const;
    /** Each returns an error, or an empty string. */
    juce::String saveAct (const juce::String& name);
    juce::String loadAct (const juce::String& name);
    juce::String saveVenue (const juce::String& name);
    juce::String saveMonitors (const juce::String& name);
    juce::String loadMonitors (const juce::String& name);
    juce::String saveOutput (int output, const juce::String& name);
    juce::String loadOutput (int output, const juce::String& name);

    /** Takes a saved act, venue or monitor set-up off the lists (Tom, 8 Dec 2026). Nothing is destroyed: the file is moved into
        the folder "Deleted" beside it with the day and time in its name (a venue's last-time copy goes with it), so it can be
        put back by hand. It changes nothing that is heard and nothing that is loaded: the set-up in use stays as it is, marked
        as changed, and Save writes it again. A starter set-up that was deleted is not written again. Returns an error, or nothing. */
    juce::String removePreset (Preset kind, const juce::String& name);
    static constexpr const char* deletedFolderName = "Deleted";

    /** Loads a venue (PA) preset the safe way: the new main chain fades in beside the old one
        over about a second, and the level never jumps up (a preset saved louder keeps the
        level as it is and says by how much it differs). Returns a line for the screen. */
    juce::String loadVenue (const juce::String& name);
    static constexpr double venueFadeSeconds = 1.0;

    // ---- what a venue recalls, and "last time" (Tom, 4 Dec 2026; docs/mixer.md "What an act and a venue recall") ----
    // Tom's rule: the mix is dialled in once and stays; only what the room changes is recalled. So a venue
    // load takes the main output's EQ, notches, limiter and line delay (the level by the never-louder rule),
    // the fills and the four mixer effects, and LEAVES the main output's compressors and tape and every
    // channel exactly as they are (checks). An act is the other half: every channel, and those compressors.
    // A venue file still holds the whole main chain, so an older build reads it as it always did.
    /** "Last time": while the venue in use has changes that are not saved, a copy of how it stands is kept
        beside the saved one (Venues/Last time/<name>.txt), so a return visit can start from where the night
        ended even if Save was never pressed. Saving the venue removes the copy (the saved one is then the
        newest). Called by the mixer's own memory a moment after each change, and before another venue loads. */
    void keepVenueLastTime();
    bool hasVenueLastTime (const juce::String& name) const;
    /** Loads a venue as it was left last time, the same safe way. It counts as changed, not saved. */
    juce::String loadVenueLastTime (const juce::String& name);
    static juce::File venueLastTimeFolder (const juce::File& root = presetRoot());
    /** One line of the venue list: its name, the day it was saved and, if there is a last-time copy, its day ("4 Dec 2026"; empty = none or not known). */
    struct VenueInfo { juce::String name, saved, lastTime; bool hasLastTime = false; };
    std::vector<VenueInfo> venueInfos() const;

    juce::String actName() const                        { return act; }
    juce::String venueName() const                      { return venue; }
    juce::String monitorsName() const                   { return monitors; }
    bool actChanged() const noexcept                    { return actDirty; }

    /** Tom's own fader banks (5 Dec 2026, FaderBanks.h): which faders a page draws together. They change no sound.
        Saved with the act; an act saved before them has none. Setting them marks the act as changed. */
    const std::vector<faderbanks::Bank>& faderBanks() const noexcept    { return banks; }
    void setFaderBanks (const std::vector<faderbanks::Bank>&);
    static faderbanks::Limits faderLimits() noexcept    { return { numMixChannels, numMixFx, numMixMonitors, numMixFills }; }
    bool venueChanged() const noexcept                  { return venueDirty; }
    bool monitorsChanged() const noexcept               { return monitorsDirty; }

    // ---- the venue encoder (ENC 5 on the board; three buttons on the Mixer tab for now) ----
    // Turning only browses: nothing changes until a push, and browsing gives up after 5 seconds.
    // A push loads the name shown. If tonight's changes to the venue in use are not saved, the
    // first push only warns and a second push (within 5 seconds) loads.
    // 'nowMs' is a running clock (Time::getMillisecondCounterHiRes); the self-test passes its own.
    juce::String turnVenue (int steps, double nowMs);
    juce::String pushVenue (double nowMs);
    /** What the main screen shows: the venue in use, or the one being browsed. */
    juce::String venueScreen (double nowMs) const;
    static constexpr double browseTimeoutMs = 5000.0;

    // ---- recording: each channel at its record point, and the main mix ----
    static juce::File recordingFolder();
    /** Set, recordings go here instead (the self-test does, so it never writes into Tom's recordings). */
    static inline juce::File recordingFolderOverride;
    /** Where a recording goes when the self-test is running and no check said where: never Tom's own folder.
        The self-test fails if it finds anything here at its end. */
    static juce::File strayRecordingFolder();
    /** Starts a new folder of WAV files. Returns an error, or an empty string. */
    /** stems (28 Dec 2026, Tom: "full stems would be a very clean way of getting the correct files into reaper"): this recording
        also writes every channel in use after its own processing, before its fader (its loops in it), and each mixer effect
        on its own, whatever the act's record points say; the act is not changed. */
    /** Layer stems (stemsLayers, 29 Dec 2026; docs/recording.md, "A stem for every loop"): a channel's stem is then its
        live sound alone, and every loop and every overdub the looper builds during the recording is a file of its own
        ("<channel> loop T1 layer 2 (stem)"), each as long as every other file. They are written as "Loop stem NN" and
        given their names when the recording stops; the ones no loop played into are deleted then. */
    /** Raw stems (stemsRaw, 29 Dec 2026; docs/recording.md, "Raw stems that still play the loops"): the act's own record
        points as ever, every socket in use raw whatever the act says, and every loop and overdub as a file of the RAW
        sound it was recorded from ("<channel> raw loop T1 layer 2 (stem)"): no effect, no channel processing, on the
        raw files' own timeline. While it runs no loop plays a stereo part (the looper's side lanes hold the raw sockets). */
    juce::String startRecording (const juce::File& parentFolder, int stems = stemsOff);
    void stopRecording();
    /** The go-between of the looper and the layer files (src/LayerStems.h). The engine hands it to the looper. */
    LayerStems& layerStems() noexcept                   { return layerCore; }
    /** The files a recording started now would hold, in order (what the Recording tab lists). */
    struct RecordTrack { int slot = 0; juce::String name; int channels = 1; int socket = -1; };     // socket: set for a raw file, which a virtual soundcheck can play back into it
    std::vector<RecordTrack> recordTracks (int stems = stemsOff) const;
    /** Room left on the recordings drive, and how long that lasts with the tracks chosen now. Message thread. */
    struct RecordRoom { double freeGb = 0.0, gbPerHour = 0.0, hours = 0.0; };
    RecordRoom recordRoom (const juce::File& parentFolder) const;
    /** A recording stops by itself when the drive has less than this left. */
    static constexpr double recordStopGb = 1.0;
    /** Why the last recording stopped by itself, or empty. */
    juce::String recordNote() const                     { return recNote; }
    float takeRecordPeak (int side) noexcept            { return recOut.peak[(size_t) side].exchange (0.0f); }
    /** The recording mix's loudness (docs/recording.md, "The loudness meter"): Momentary, Short-term and Integrated LUFS of
        what goes into its file, measured whenever the recording mix is worked on. Message thread. */
    LoudnessMeter::Reading recordLoudness() const noexcept  { return recOut.loudness.reading(); }
    /** Starts the Integrated figure afresh (also done at the start of every recording and whenever Hear is switched on). */
    void resetRecordLoudness() noexcept                 { recOut.loudness.reset(); }
    /** The recording mix's VU reading of each side, in dB against full scale (an average of the sound's size over about 300 ms,
        set so a steady sine reads its RMS level, as a VU meter does). The page shows 0 VU at -18 dB. Message thread. */
    float recordVu (int side) const noexcept            { return recOut.vu[(size_t) (side & 1)].load (std::memory_order_relaxed); }
    /** A screen has the Rec mix page open (order rec.watch, once a second): for three seconds after the last ask the recording mix
        is worked on even when nothing records it, so its meters move (28 Dec 2026). It is heard nowhere it was not before.
        Message thread. */
    void watchRecordMix (juce::uint32 nowMs) noexcept   { recWatchedAt = nowMs; recWatched.store (true, std::memory_order_relaxed); }
    bool recordMixWatched() const noexcept              { return recWatched.load (std::memory_order_relaxed); }
    /** The effect at a place of the recording mix's master chain (the model's numbering), for its meter; null if none. */
    fx::Effect* recordEffect (int slot) const           { return recOut.chain.effect (slot); }

    // ---- the phone feed (Tom, 14 Dec 2026; docs/recording.md, "The phone feed") ----
    /** A copy of the recording mix, at its own level, on two outputs of the interface that reach a phone (on the 18i16: PCM 9 and 10, which
        the unit plays out of its S/PDIF output into a small USB board behind the USB OUT socket; ScarlettPreamps::routeOutputs).
        The phone films with it. It is the recording mix after its own EQ, compressor, limiter and level, then the phone's level:
        the one knob for gain staging into the phone (its input clips well below the rig's full scale). It never changes a sample
        on any of the rig's returns, a recording or a loop (checks), and with no return for it (any interface but the 18i16), with the
        mixer off, or switched off, it does no work at all. On, it keeps the recording mix worked on while nothing is recorded.
        Saved in the rig's own mixer.txt (keys phone=, phonedb=: never rename), not with an act or a venue: the level suits the
        phone's input, the same at every gig. Message thread for the setters. */
    void setPhone (bool on, float db);
    bool phoneOn() const noexcept                       { return phoneWanted.load (std::memory_order_relaxed); }
    float phoneDb() const noexcept                      { return phoneLevelDb; }
    static constexpr float phoneMinDb = -40.0f, phoneMaxDb = 12.0f, phoneStartDb = -12.0f;
    /** The first of the interface's two OUTPUT channels (0-based, not one of the rig's eight returns) the phone feed goes to,
        or -1 for none (AudioEngine::open sets it from the interface: 8, the 18i16's PCM 9 and 10). */
    void setPhoneOutput (int firstOutput) noexcept      { phoneFirst.store (firstOutput, std::memory_order_relaxed); }
    int phoneOutput() const noexcept                    { return phoneFirst.load (std::memory_order_relaxed); }
    /** Audio thread, after process(): adds this block's phone feed to the interface's two outputs (either may be null).
        Adds nothing in a block whose recording mix was not made for it, so off it touches no sample. */
    void addPhone (float* left, float* right, int numSamples) noexcept
    {
        if (! phoneMade)
            return;
        if (left != nullptr)    juce::FloatVectorOperations::add (left, phoneBuf[0].data(), numSamples);
        if (right != nullptr)   juce::FloatVectorOperations::add (right, phoneBuf[1].data(), numSamples);
    }
    /** Studio (28 Dec 2026, Tom: remixing at home, "automatically just send that signal to output 1 and 2, because I'd be
        doing this on studio monitors", with "a master volume knob just to control the level I'm sending to the speakers"):
        while on, the rig's returns 1 and 2 (OUT 1 and OUT 2) play the finished recording mix, left and right, at the Studio
        level, IN PLACE of whatever the venue puts there; nothing of the venue, the act or the main output is changed, and
        every other output plays on as it was. Never saved: the rig always starts with it off. Off, it touches no sample. */
    void setStudio (bool on) noexcept                   { studioOn.store (on, std::memory_order_relaxed); }
    bool studio() const noexcept                        { return studioOn.load (std::memory_order_relaxed); }
    void setStudioDb (float db) noexcept                { studioLevelDb = juce::jlimit (studioMinDb, studioMaxDb, db); studioGain.store (juce::Decibels::decibelsToGain (studioLevelDb), std::memory_order_relaxed); }
    float studioDb() const noexcept                     { return studioLevelDb; }
    static constexpr float studioMinDb = -60.0f, studioMaxDb = 6.0f, studioStartDb = -20.0f;
    /** Audio thread, after addOutputs(): the first two returns (either may be null) cross over to the Studio feed. */
    void studioOut (float* left, float* right, int numSamples) noexcept
    {
        if (! studioMade)
            return;

        float* to[2] { left, right };

        for (int s = 0; s < 2; ++s)
            if (to[s] != nullptr)
                for (int i = 0; i < numSamples; ++i)
                    to[s][i] = to[s][i] * (1.0f - studioFade[(size_t) i]) + studioBuf[(size_t) s][(size_t) i];
    }

    /** Switched on and with somewhere to go (the mixer still has to be on for sound). */
    bool phoneLive() const noexcept                     { return phoneOn() && phoneOutput() >= 0; }

    /** The master player (28 Dec 2026; MasterPlayer.h): while it has a recording open, it stands in for the recording mix
        just before the mastering chain, and a master being written takes what leaves the chain. Set once, before the sound starts. */
    void setMasterPlayer (MasterPlayer* p) noexcept     { player = p; }
    /** The recording mix's mastering chain's own delay, in samples (a master leaves it out). Message thread. */
    int recordingChainDelay() const                     { return recOut.chain.latencySamples(); }
    float takePhonePeak (int side) noexcept             { return phonePeak[(size_t) side].exchange (0.0f); }
    /** The report's line, "Phone feed: ...". */
    juce::String phoneReportLine() const;

    /** Hear the recording mix on the main speakers (Tom, 27 Dec 2026: "reroute the recording mix ... straight to the output of the
        mains", for tuning the recording mix at home on a soundcheck): the main output plays the finished recording mix in place of
        the main mix, after the main's own chain (none of it on the recording mix), at the main output's level and under the FOH
        fader, so it is never louder than the room was set. A fill that follows the main mix, the monitors, the in-ears, the files
        and the phone feed are untouched. Fades across in about 20 ms. Never saved: every start is off. Off, it touches no sample. */
    void setRecordingHeard (bool on) noexcept           { if (on && ! hearRec.load() && ! rec.isRecording()) recOut.loudness.reset(); hearRec.store (on, std::memory_order_relaxed); }
    bool recordingHeard() const noexcept                { return hearRec.load (std::memory_order_relaxed); }
    /** The Recording tab's part of the report. */
    juce::String recordingReportText() const;
    MixRecorder& recorder() noexcept                    { return rec; }

    // ---- meters and figures ----
    float takeChannelPeak (int c) noexcept              { return chans[(size_t) c].peak.exchange (0.0f); }
    float takeOutputPeak (int o, int side) noexcept     { return outs[(size_t) o].peak[(size_t) side].exchange (0.0f); }
    float takeFxPeak (int f) noexcept                   { return fxs[(size_t) f].peak.exchange (0.0f); }
    /** How far a channel's compressor (or an output's compressor or limiter) is turning down now, in dB (0 = not at all). */
    float channelCompDb (int c) const;
    /** One compressor's own figure (k = stripComp, stripInsert or stripOpto; outComp or outBus), in dB down, 0 or more. */
    float channelBlockDb (int c, int k) const;
    /** How far a channel's de-esser is turning down now, in dB (0 or more; 0 while it is off). */
    float channelDeEssDb (int c) const;
    /** A strip block's lamp that the sound lights (the source enhancer's Active), false while the block is off. */
    bool channelBlockLamp (int c, int k) const;
    float outputBlockDb (int o, int k) const;
    /** Dynamic EQ on the screens (second round, 18 Dec 2026, Tom: "a visual line to show what it's doing"): how far each of
        the six bells of one EQ has been moved from its Gain by its dynamics just now, in dB. `at`: 0 a channel's EQ, 1 an
        output's, 2 the EQ of a mixer effect. False (db untouched) when that EQ is off or no bell of it has a Range, so a
        rig with no dynamic band sends the screens nothing. Message thread; it only reads figures the EQ already keeps. */
    bool eqDynamicDb (int at, int index, std::array<float, 6>& db) const;
    float outputCompDb (int o) const;
    float outputLimiterDb (int o) const;
    /** A mixer effect's own meter (28 Dec 2026: the steel plate's VU, a studio delay's overload lamp), in dB against the
        mark the unit calls 0. False when the effect in that slot has no meter. A slot switched off reads far down.
        Message thread; it only reads the figure the effect already keeps. */
    bool fxMeterDb (int f, float& db) const;
    /** How far effect slot f is ducked right now, in dB (0 or less); 0 with no key. Reads one number the sound thread keeps. */
    float fxDuckDb (int f) const noexcept
    {
        if (f < 0 || f >= numMixFx || now.fx[(size_t) f].duckKey < 0)
            return 0.0f;
        return 20.0f * std::log10 (juce::jmax (1.0e-3f, fxs[(size_t) f].duckShown.load (std::memory_order_relaxed)));
    }
    /** Loudest the loops with no channel of their own got since the last call. */
    float takeStrayPeak() noexcept                      { return strayPeak.exchange (0.0f); }
    bool guardTripped() const noexcept                  { return guard.load(); }
    void clearGuard() noexcept                          { guard.store (false); }
    void tripGuardForChecks() noexcept                  { guard.store (true); }     // the self-test only: no screen calls this
    struct Load { double average = 0.0, busiest = 0.0; };
    Load load() const noexcept                          { return { (double) loadAverage.load(), (double) loadBusiest.load() }; }

    // ---- the live frequency picture behind the EQ curve (Spectrum.h) ----
    // The screen with an EQ curve on it asks to look at one channel or one output, before or
    // after its processing. The audio thread then copies that sound into a ring of samples and
    // does nothing else for it: it never writes to the sound, so looking changes no sample (a
    // check). Asking again keeps it going; five seconds with no ask and it stops by itself, so a
    // phone that walks away leaves nothing running.
    //   a channel, before: its live sound after Trim, before its gate and EQ
    //   a channel, after:  its live sound after its gate, enhancer, warmth and EQ, before its compressors
    //   an output, before: what its channels and effects add up to, before its own EQ
    //   an output, after:  what it sends to its sockets
    // A channel's loops are not in its picture: they were recorded after the EQ, so the EQ no longer moves them.
    enum class Look { nothing, channel, output };
    void lookAt (Look what, int index, bool beforeEq)     { lookAt (what, index, beforeEq, juce::Time::getMillisecondCounter()); }
    /** The same with the clock handed in (the self-test passes its own), and what tick() calls to stop looking when nobody has asked. */
    void lookAt (Look what, int index, bool beforeEq, juce::uint32 nowMs);
    void stopLookingIfUnasked (juce::uint32 nowMs);
    Look lookingAt() const noexcept                     { return look; }
    int lookingAtIndex() const noexcept                 { return lookIndex; }
    bool lookingBefore() const noexcept                 { return lookBefore; }
    /** The live picture's speed (8 Dec 2026): fast follows the sound more closely from about 300 Hz up. Only what the screen draws.
        Since 16 Dec 2026 the screens draw both together (picture() the filled shape, pictureQuick() the line over it), so this
        only says which of the two an older page gets as its one picture; nothing else reads it. */
    void setPictureFast (bool fast) noexcept            { pictureFast = fast; }
    bool pictureIsFast() const noexcept                 { return pictureFast; }
    /** The picture now: spectrumBandCount levels in dB (Spectrum.h), or empty when nothing is being
        looked at. Worked out at most about fifteen times a second however often it is asked for. */
    const std::vector<float>& picture();
    /** The quick picture of the same moment (16 Dec 2026): the same bands, following the sound more closely from about
        300 Hz up. Worked out with picture(), so call that first; empty when nothing is being looked at. */
    const std::vector<float>& pictureQuick() const noexcept     { return pictures.fast; }
    /** How many times a screen has asked to look, for the report. */
    int looksAsked() const noexcept                     { return lookCount; }
    static constexpr int lookTimeoutMs = 5000;

    /** Frees old effect sets and saves the mixer's state if it changed. Call about 10 times a second. */
    void tick();

    /** The whole mixer as text, for the app's own memory (it comes back as it was left). */
    juce::String stateText() const;
    void loadStateText (const juce::String& text);
    static juce::File stateFile();
    void saveState();

    /** False while the self-test runs, so its pretend rigs never write over the real memory file
        (found 27 Nov 2026: a self-test run on a real machine left the test's settings behind). */
    static inline std::atomic<bool> memoryOnDisk { true };
    void markChanged() noexcept                         { dirty = true; }

    /** The mixer's part of the report. */
    juce::String reportText() const;
    /** Lines the report and the screen both show: anything that looks wrong in the set-up. */
    juce::StringArray warnings (const std::function<juce::String (int socket)>& socketNote = nullptr) const;

    //==============================================================================
    // Audio thread.

    void prepare (double sampleRate, int maxBlock);

    /** Call first in every block. True if the mixer is mixing this block (it is on, or fading out). */
    bool startBlock (int numSamples) noexcept;

    /** Where the looper adds each loop: one bus per socket (null where no channel listens to that socket). */
    /** Stereo from a chain (Tom, 28 Dec 2026: "pedal in the chain, hidden stereo"; docs/mixer.md, "Stereo from a chain").
        Audio thread, before stripChannels: for each socket the side signal of the effects chain that feeds it
        (EffectsRack::looperSides), or null. A channel on such a socket carries it beside its own sound: through its
        Trim, its blocks (each by its own rule, fx::Effect::SideRule), its keyed compressor, its fader and its pans,
        and adds it, left plus and right minus, ONLY to what is heard in stereo: a main mix that is left and right, the
        recording mix, a stereo monitor and the in-ears outputs. The channel's own sound is never touched by it, so the
        looper, a mono main mix, a wedge, a fill, the mixer's reverbs and delays and a direct out get exactly what they
        got. Null, or no side on any socket (every block of a rig with no stereo effect on in a chain): nothing more is
        worked on and no sample changes (checks, part `mixer`). An in-ear channel never carries one. */
    void setChainSides (const float* const* sides, int numSockets) noexcept
    {
        chainSides = sides;
        numChainSides = sides != nullptr ? numSockets : 0;
    }
    float* const* laneBuses() noexcept                  { return busPtrs.data(); }
    /** Loops in stereo (28 Dec 2026, step two of "stereo from a chain"; Looper::setSides). loopSides(): after
        stripChannels(), for each socket the side signal that goes with what the looper hears there, or null.
        laneSideBuses(): where the looper plays a loop's own side signal back, per socket. setLoopSidesPlayed():
        after the looper's block and before process(), the sockets whose bus it played into; only those are read.
        Audio thread. With no loop holding a stereo part none of it costs anything. */
    const float* const* loopSides() const noexcept      { return loopSideFeed.data(); }
    float* const* laneSideBuses() noexcept              { return sideBusPtrs.data(); }
    void setLoopSidesPlayed (juce::uint32 sockets) noexcept { loopSidesPlayed = sockets; }
    float* strayBus() noexcept                          { return stray.data(); }
    /** Before audio starts: time each channel, each reverb or delay and each output into 'laps' (`effects/BlockLaps.h`, 17 Dec 2026). It only reads the clock. */
    void setLaps (BlockLaps* l) noexcept                { laps = l; }

    /** raw = the sockets themselves; feed = the sockets as the looper hears them (after the effects). */
    /** Call after startBlock and before the looper. Runs every channel's own processing on its
        live sound and returns what the looper should hear: for a socket a channel listens to, that
        channel's sound after its gate, EQ and compressors; for any other socket, feed as it is.
        So a loop is processed once, as it was played, and layers never pile into a compressor. */
    const float* const* stripChannels (const float* const* feed, int numIns, int numSamples) noexcept;

    void process (const float* const* raw, const float* const* feed, int numIns, int numSamples) noexcept;

    /** Call in a block the mixer is not mixing (it is off): a recording carries on with what it
        can still hear, each channel's socket plain or after its effects, and silence in the mixes,
        so every file stays the same length. Not recording, it reads one flag and returns. It
        changes no sample anywhere. */
    void recordWithoutMixing (const float* const* raw, const float* const* feed, int numIns, int numSamples) noexcept;

    /** Adds the mixer's outputs to the returns. outputFor(r) gives return r's buffer or null. */
    template <typename OutputFor>
    void addOutputs (OutputFor&& outputFor, int numSamples) noexcept
    {
        for (int o = 0; o < numMixOutputs; ++o)
        {
            auto& out = outs[(size_t) o];
            const int first = out.firstReturn.load (std::memory_order_relaxed);

            if (first < 0)
                continue;

            if (auto* left = outputFor (first))
                juce::FloatVectorOperations::add (left, out.buf[0].data(), numSamples);

            if (out.pair.load (std::memory_order_relaxed))
                if (auto* right = outputFor (first + 1))
                    juce::FloatVectorOperations::add (right, out.buf[1].data(), numSamples);
        }

        for (int r = 0; r < 8; ++r)
            if (directUsed[(size_t) r])
                if (auto* to = outputFor (r))
                    juce::FloatVectorOperations::add (to, directData.data() + (size_t) r * (size_t) capacity, numSamples);
    }

    void setTempo (double bpm) noexcept;

    /** The break music for this block (BreakMusic.h), or nulls when there is none. Call before
        process(). It joins the main output only, after the main mix has been recorded, so it is
        never in a recording, a loop or a monitor. It follows the main output's level and mute. */
    void setBreakFeed (const float* left, const float* right) noexcept  { breakL = left; breakR = right; }
    /** Audio thread, before stripChannels() and process(): what the tuner wants silent in this block.
        `mainMix`: the whole main mix fades out over a few milliseconds; the monitors, the recordings
        and the break music are not touched. `guitars`: the live sound of the channels named by
        setTunerChannels fades out of the main mix and of the sends to the reverbs and delays,
        while loops already playing, the other channels and reverb tails carry on. With
        `monitorsKeep` the monitors still carry the guitar (Tom, 19 Nov 2026: the in-ears stay
        live so he can hear it); without it the guitar fades out where it enters the channel, as
        a tuner pedal in front of everything would do it, so it is in no monitor and no new loop either. */
    void setTuning (bool wholeMain, bool guitars, bool monitorsKeep) noexcept
    {
        tuningNow = wholeMain;
        tuningGuitars = guitars && ! monitorsKeep;
        tuningGuitarsMain = guitars && monitorsKeep;
    }
    /** Mute inputs (Tom, 5 Dec 2026): for a set break. Every channel's live sound fades out where it enters the channel
        (20 ms, no click), so no microphone, instrument or stomp is in the main mix, a monitor, a reverb or a new loop.
        Loops that are playing, tails, the break music and Bluetooth carry on. No channel's own mute is touched, so
        switching it off puts every channel back exactly as it was. It is never saved: the rig always starts with it off. */
    /** The FOH fader and its mute (Tom, 10 Dec 2026; docs/mixer.md, "The FOH fader"). The fader is over the main mix and
        both fills with everything in them, the break music and the Bluetooth fader too, so the balance Tom set at home
        between his playing and the break music holds. The MUTE is the fader at nothing: the room goes fully quiet, break
        music and Bluetooth included (Tom's pick the same day), and the monitors and in-ears are untouched, so he can play
        to himself in a set break. While it is on, playing does not fade the break music. Like Mute inputs the mute is
        never saved: the rig always starts with it off. The level is saved with the venue and a venue load never raises it. */
    void setFoh (float db);
    float fohDb() const noexcept                                        { return now.fohDb; }
    void setFohMute (bool shouldMute) noexcept                          { fohMute.store (shouldMute); }
    bool fohMuted() const noexcept                                      { return fohMute.load(); }
    void setInputsMuted (bool shouldMute) noexcept                      { inputsOff.store (shouldMute); }
    bool inputsMuted() const noexcept                                   { return inputsOff.load(); }
    /** The 48V mute (Tom, 13 Dec 2026: "just have it mute the channel for a few seconds while 48 turns on"): every channel
        whose socket's bit is set has its live sound faded out where it enters, the tuner's and Mute inputs' way (20 ms, no
        click), so the thump of 48 V switching is never heard. Sockets are the rig's (the numbers in the act). PreampControl
        sets it around each 48 V switch and lets go a few seconds later; never saved. Nothing set = not a sample changed (a check). */
    void setSocketsHushed (juce::uint32 sockets) noexcept               { hushedSockets.store (sockets); }
    juce::uint32 socketsHushed() const noexcept                         { return hushedSockets.load(); }
    /** Message thread: the channels that go silent under `guitars`, one bit each. */
    void setTunerChannels (juce::uint32 mask) noexcept                  { tunerChannels.store (mask); }
    juce::uint32 tunerChannelMask() const noexcept                      { return tunerChannels.load(); }

    /** For the self-test: what an output carried in the last block. */
    const float* outputBuffer (int o, int side) const noexcept  { return outs[(size_t) o].buf[(size_t) side].data(); }

private:
    BlockLaps* laps = nullptr;                          // audio thread (setLaps)
    /** A gain that moves towards its target at a steady pace, so nothing clicks. */
    struct Glide
    {
        float now = 0.0f;
        /** Works out this block's start value and per-sample step, and moves on. */
        void advance (float target, float mostPerSample, int n, float& start, float& step) noexcept
        {
            start = now;
            const float gap = target - now, most = mostPerSample * (float) n;
            const float end = std::abs (gap) <= most ? target : now + (gap > 0.0f ? most : -most);
            step = (end - now) / (float) n;
            now = end;
        }
    };

    struct Chan
    {
        // The blocks run as two chains: up to and including the EQ, then the rest (in the standard order: the
        // tone blocks, then the compressors). A monitor taking its sends "after the EQ" and the EQ's live
        // picture take the sound between the two. There are two pairs (3 Dec 2026): a new order is built on
        // the pair not in use, which warms up beside the one playing and then takes over in a short fade, so
        // its compressors and gates are already working when it is heard. In the standard order with no
        // rearranging only pair 0 ever runs, exactly as before there were two.
        std::array<fx::Chain, 2> strip, strip2;
        std::atomic<int> pair { 0 };    // the pair the message thread has set up to play
        std::atomic<int> livePair { 0 };    // the pair the audio thread plays now (told back for the message thread)
        StripOrder runOrder = standardStripOrder;   // message thread: the order the set-up pair runs
        std::array<int, numStripBlocks> place {};   // message thread: where each block runs, chain * 100 + index (for its meter)
        fx::Chain verb;                 // an in-ear channel's own reverb (worked on only while it feeds its monitor)
        std::atomic<bool> on { false }, mute { false };
        std::atomic<int> socket { -1 }, record { 0 }, direct { -1 };
        std::atomic<float> trim { 1.0f }, fader { 1.0f }, pan { 0.0f };
        std::array<std::atomic<float>, numMixMonitors> mon {};
        std::array<std::atomic<float>, numMixFills> fill {};
        struct SendTap { std::atomic<int> v { sendAsOutput }; };   // each send's own Pre or Post (sendAsOutput, sendPost, sendPre), set in applyChannel
        std::atomic<int> preTap { 2 };                              // where its Pre sends are taken (a TapPoint)
        std::array<SendTap, numMixMonitors> monTap {};
        std::array<SendTap, numMixFills> fillTap {};
        std::array<std::atomic<float>, numMixFx> fx {};
        std::atomic<float> peak { 0.0f };
        std::atomic<float> recGain { 1.0f }, recPan { 0.0f };
        std::atomic<int> iemTo { -1 };          // an in-ear channel: the monitor it feeds (0 or 1), or -2 while that monitor is not in-ears; -1 = an ordinary channel
        std::atomic<int> monTaken { 0 };        // an ordinary channel: the monitors (one bit each) whose send an in-ear channel on its socket has taken
        // The keyed compressor (MixChannelSetup::compKey): the channel whose sound it listens to, or -1 while
        // there is no key or the compressor is switched off. It is the strip's mixcomp settings on a compressor
        // of its own that only ever works out a gain, after the looper (Mixer::process).
        std::atomic<int> key { -1 };
        fx::MixComp ducker;

        // audio thread
        Glide trimG, mainL, mainR, directG, recL, recR;
        std::array<Glide, numMixMonitors> monL, monR, earL, earR;     // ear: the same sends into that monitor's in-ears output
        std::array<Glide, numMixFills> fillL, fillR;
        std::array<Glide, numMixFx> fxG;
        bool wasOn = false;
        int changeTo = -1, changePos = 0;   // a change of pair under way: the pair coming in, and how far it has got
        bool tunedOut = false;          // silent for the tuner, or on the way back from it
        float tuneMain = 1.0f;          // how much of the live sound the main mix gets: 0 while tuning with the monitors kept
        Glide duckG;                    // the keyed compressor fading in and out (0 = not working, 1 = all there)
        bool ducking = false;           // it worked on the last block
    };

    struct Fx
    {
        fx::Chain chain, pre;           // the effect, and the EQ on what goes into it
        fx::WetFilter filter;
        std::atomic<bool> on { true };
        std::atomic<float> ret { 1.0f };
        std::array<std::atomic<float>, numMixMonitors> mon {};
        std::array<std::atomic<float>, numMixMonitors> ear { -1.0f, -1.0f };     // its own level in that monitor's in-ears; below 0 = the monitor's send
        std::array<std::atomic<float>, numMixFills> fill {};
        std::atomic<float> peak { 0.0f };

        std::atomic<float> recGain { 1.0f };

        // Duck (MixFxSetup::duckKey): the key channel or -1, the gain at full dip, the key's threshold and the release, and
        // what the sound thread keeps between blocks: how loud the key has been, and the gain the wet sound is at now.
        std::atomic<int> duckKey { -1 };
        std::atomic<float> duckFloor { 1.0f }, duckThresh { 0.01f }, duckRelease { 0.3f };
        float duckHeard = 0.0f, duckNow = 1.0f;
        std::atomic<float> duckShown { 1.0f };      // for the screens: the gain now

        Glide retG, recG;
        std::array<Glide, numMixMonitors> monG, earG;
        std::array<Glide, numMixFills> fillG;
        std::vector<float> in, wet;
        std::vector<float> side;        // a stereo effect's side signal (fx::Effect::side): left is wet + side, right wet - side
        bool live = false;
    };

    struct Out
    {
        // [set][side]. Only the main output uses the second set: a venue load builds the new
        // chain there and the audio thread fades across.
        std::array<std::array<fx::Chain, 2>, 2> chain;
        std::atomic<float> level { 1.0f };
        std::atomic<bool> mute { false }, mono { true }, preFader { true }, pair { true }, inEars { false }, follow { true };
        std::atomic<bool> twin { false };       // a monitor whose in-ears output is live: it is the wedge, the in-ear channel goes to the in-ears output
        std::atomic<int> firstReturn { -1 }, tap { 2 };
        std::array<std::atomic<float>, 2> peak {};

        Glide levelG;
        std::array<std::vector<float>, 2> bus, buf, other;
        bool idle = false;      // audio thread: muted and faded out, or on no return, so not worked on
    };

    /** The recording mix: a stereo bus that is only worked on while it is being recorded. */
    struct RecOut
    {
        MasterChain chain;              // both sides at once (28 Dec 2026: before, a mono chain a side, unlinked)
        LoudnessMeter loudness;         // of the finished recording mix (its sound thread half)
        std::atomic<float> level { 1.0f };
        std::array<std::atomic<float>, 2> peak {};
        std::array<std::atomic<float>, 2> vu { -120.0f, -120.0f };
        std::array<float, 2> vuNow {};  // sound thread: the averaged size of each side
        Glide levelG;
        std::array<std::vector<float>, 2> bus;
    };

    void pushRecord (bool first = false);
    void pushChannel (int c, bool first = false);
    void pushFx (int f, bool first = false);
    void pushOutput (int o, bool first = false);
    void pushInEars() noexcept;         // which in-ear channels sound, and which sends they take over
    void rebuildBuses() noexcept;
    void followLinks();
    juce::String applyVenue (const MixerSetup& from, const juce::String& name, bool withRigSockets = false);
    int rigSocketOf (int o) const noexcept;         // where it leaves on the rig's own sockets, whether or not they are in use now
    bool rigPairOf (int o) const noexcept;
    int settledRigSocket (int o) const noexcept;    // the same with "one socket, one mix" held: -1 where another mix has the socket first
    void pushOffRigSockets (int o);                 // one socket, one mix
    void pushRouting();                             // only where each output leaves: no chain is touched
    juce::String loadVenueText (const juce::String& text, const juce::String& name, bool lastTime);
    juce::StringArray venueList() const;

    MixerSetup now;                                     // message thread's copy
    std::array<std::array<float, numMixFx>, numMixChannels> songDb {};
    std::array<std::array<bool, numMixFx>, numMixChannels> songHas {};
    std::array<bool, numMixFx> songFxHas {};
    std::array<juce::String, numMixChannels> songName;
    std::array<fx::ChainModel, numMixFx> songFxModel;
    juce::String act, venue, monitors;
    std::vector<faderbanks::Bank> banks;                // which faders a page draws together: never read by the audio thread
    bool actDirty = false, venueDirty = false, monitorsDirty = false;
    bool fillsPlaced = false;           // only kept for the "fillsplaced" line of the memory file (build 331 put the delay speakers on Aux 5 and 6 once)
    bool mainLock = false;
    bool dirty = false;
    int ticksSinceChange = 0;
    juce::File root;

    // the venue encoder
    int browseIndex = -1;
    double browseAtMs = -1.0e12, armedAtMs = -1.0e12;
    juce::String armedFor, lastVenueNote;

    std::array<Chan, numMixChannels> chans;
    std::array<Fx, numMixFx> fxs;
    std::array<Out, numMixOutputs> outs;

    std::atomic<bool> wanted { false };
    std::atomic<int> mainSet { 0 };                     // which of the main output's two chain sets is in use
    std::atomic<bool> slowLevel { false };              // the main level is fading to a venue's level
    std::atomic<bool> guard { false };
    std::atomic<float> strayPeak { 0.0f };
    std::atomic<float> loadAverage { 0.0f }, loadBusiest { 0.0f };
    std::atomic<int> socketMask { 0 };                  // sockets a channel that is on listens to

    // audio thread
    double rate = 48000.0;
    int capacity = 0;
    float master = 0.0f;                                // 0..1: the fade when the mixer is switched on or off
    std::atomic<float> foh { 1.0f };                    // the FOH fader as a gain
    std::atomic<bool> fohMute { false };
    Glide fohG;                                         // audio thread: the FOH fader on its way
    std::array<std::vector<float>, 2> fohTap, fohTapOther;  // the main mix between its compressors and its EQ: what a fill follows
    std::vector<float> gate;                            // the tuner's silence, sample by sample
    float mainMix = 0.0f;                               // 0 = set 0 .. 1 = set 1
    float fastStep = 0.0f, slowStep = 0.0f, masterStep = 0.0f;
    std::vector<float> laneData, stray, silence, directData;
    std::vector<float> chanPre, chanMid, chanPost;      // each channel's live sound before, between and after its two strips
    // Stereo from a chain (setChainSides): the side signal of each channel's live sound at the same three places, and
    // which of them hold one in this block (bit 0 before, bit 1 between, bit 2 after; 0 = none, as for every channel
    // whose chain has no stereo effect sounding).
    std::vector<float> chanSidePre, chanSideMid, chanSidePost, altSide, altSideMid, tuneSide;
    std::array<int, numMixChannels> chanWide {};
    const float* const* chainSides = nullptr;           // audio thread, this block's (setChainSides)
    int numChainSides = 0;
    std::vector<float> altMid, altPost;                 // a channel's new order warming up (one channel at a time)
    std::array<const float*, 64> loopFeed {};
    std::array<const float*, 64> loopSideFeed {};       // loops in stereo (loopSides)
    std::array<float*, numMixSockets> sideBusPtrs {};
    std::vector<float> laneSideData;
    juce::uint32 loopSidesPlayed = 0;
    std::array<bool, numMixChannels> stripped {};
    std::array<bool, 8> directUsed {};
    std::array<float*, numMixSockets> busPtrs {};
    float guardWindowPeak = 0.0f;
    int guardWindowLeft = 0, guardHotWindows = 0;
    float loadPeakHold = 0.0f;
    int loadHoldLeft = 0;
    const float* breakL = nullptr;
    const float* breakR = nullptr;
    // The break music's own copy of the main output's EQ, notches, limiter and line delay (musicRunModel), kept to the main
    // output's settings by pushOutput and a venue load. It runs only while music is fed, and starts afresh after a gap.
    std::array<fx::Chain, 2> musicChain;
    std::array<std::vector<float>, 2> musicBuf;
    std::atomic<bool> musicRan { false };     // read by the limiter's meter too
    bool tuningNow = false, tuningGuitars = false, tuningGuitarsMain = false;
    std::atomic<bool> inputsOff { false };              // Mute inputs: read once a block by the audio thread
    std::atomic<juce::uint32> hushedSockets { 0 };      // the 48V mute: one bit per rig socket, read once a block
    std::vector<float> duckGain, duckKey;       // the keyed compressor's gain for this block, and the key it listens to
    std::vector<float> tuneFeed;        // a guitar channel as the main mix hears it while tuning: its loops without its live sound
    std::vector<float> tuneDirect;      // the same for the sound crew's direct out (before the channel's processing)
    std::atomic<juce::uint32> tunerChannels { 0 };
    float tuneGain = 1.0f;              // 1 = heard, 0 = silent for the tuner

    // the live frequency picture
    SpectrumTap lookTap;
    std::atomic<int> lookCode { -1 };                   // audio thread reads: -1 nothing, else index | 32 (before) | 64 (an output)
    Look look = Look::nothing;
    int lookIndex = 0, lookCount = 0;
    bool lookBefore = false;
    juce::uint32 lookAskedAt = 0, pictureAt = 0;
    uint32_t pictureWritten = 0;
    int pictureIdle = 0;
    bool pictureFast = false;
    std::vector<float> pictureDb, pictureSamples;
    SpectrumPictures pictures;

    MixRecorder rec;
    RecOut recOut;
    std::vector<float> recScratch;
    bool recMixWas = false;
    std::atomic<bool> phoneWanted { true };
    MasterPlayer* player = nullptr;                         // the master player (set once by the engine)
    std::atomic<bool> stemTaps { false };                   // this recording takes every channel after its processing (stems)
    std::atomic<bool> layerTaps { false };                  // ... and then without its loops, which are files of their own (layer stems)
    std::atomic<bool> rawLayerTaps { false };               // ... or the layers are raw, and the channels' files are the act's own (raw stems)
    LayerStems layerCore;
    juce::File layerFolder;                                 // the recording whose "Loop stem NN" files are to be named when it stops
    juce::StringArray layerFiles;                           // their names, by layer output
    void finishLayerFiles();
    std::atomic<bool> recWatched { false };                 // a screen has the Rec mix page open (watchRecordMix)
    juce::uint32 recWatchedAt = 0;                          // message thread
    std::atomic<bool> hearRec { false };                    // the recording mix on the main speakers (never saved)
    Glide hearG;                                            // audio thread: how far across to the recording mix
    std::atomic<int> phoneFirst { -1 };
    std::atomic<float> phoneGain { 0.25118864f };          // phoneStartDb
    float phoneLevelDb = phoneStartDb;
    std::array<std::atomic<float>, 2> phonePeak {};
    Glide phoneG;
    std::array<std::vector<float>, 2> phoneBuf;
    std::atomic<bool> studioOn { false };                   // Studio: the recording mix on returns 1 and 2 (never saved)
    std::atomic<float> studioGain { 0.1f };
    float studioLevelDb = studioStartDb;
    Glide studioG;                                          // 0 to 1: how far returns 1 and 2 have crossed over
    std::array<std::vector<float>, 2> studioBuf;
    std::vector<float> studioFade;
    bool studioMade = false;                                // audio thread: studioBuf holds this block's Studio feed
    bool phoneMade = false;                                 // audio thread: phoneBuf holds this block's phone feed
    juce::String recNote;
    juce::String layerNote;                                 // what the last recording with layer stems came to (the report)
    juce::File recParent;
    int recTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Mixer)
};

} // namespace gigrig
