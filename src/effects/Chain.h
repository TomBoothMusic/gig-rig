#pragma once

#include "Effect.h"
#include "LevelMatch.h"
#include "BlockLaps.h"

#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace gigrig::fx
{

/** What a chain holds, as plain data: the message thread's copy, and what presets save. */
struct SlotModel
{
    std::string type;                                           // registry id
    bool on = true;
    std::vector<std::pair<std::string, float>> params;          // id -> value (missing ones keep defaults)
    std::vector<std::pair<std::string, std::string>> texts;     // text settings

    float param (const std::string& id, float fallback) const;
    void setParam (const std::string& id, float value);
    std::string text (const std::string& key) const;
    void setText (const std::string& key, const std::string& value);

    /** An effect newly put into a chain by hand (the page's Add, the laptop's Add button), switched on. Nearly
        always its own starting settings and nothing more. The exception is a switch that was added to an effect
        later and must read as OFF in every preset and song saved before it, yet should be ON for a new one: the
        FET limiter's Circuit (30 Dec 2026). Such a switch starts off in the effect and is written on here, in so
        many words, so the choice is saved with the chain. A drive, boost or fuzz also gets its bypass level (31 Dec
        2026, Tom: swap drives and have it sound good straight away): as loud switched on as off, from the one
        table in LevelMatch.cpp. The effect's own start is left alone, so a saved sound reads as before. */
    static SlotModel fresh (const std::string& type);
};

struct ChainModel
{
    std::vector<SlotModel> slots;

    /** A small text file anyone can read:  slot=ts / on=1 / drive=5 ... one line each.
        Lines starting with # are notes. */
    std::string toText() const;
    /** Unknown effect types are left out (listed in skipped); unknown settings are ignored. */
    static ChainModel fromText (const std::string& text, std::vector<std::string>* skipped = nullptr);

    /** Adds another preset's effects to this row, keeping what is already there: in front of
        the amp model if there is one (so drives land before the amp), otherwise at the end.
        Stops at the most slots a chain holds. Returns how many were added. */
    int addFrom (const ChainModel& other, int maxSlots);
    size_t stackPoint() const;      // where addFrom puts a stacked preset: in front of the amp (and of a volume pedal right before it)
};

/** A row of effects, one after another, running on the audio thread.

    Turning a slot on or off fades it in or out over 10 ms. Any change to the row itself
    (adding, removing, reordering, changing a type) builds a fresh set of effects on the
    message thread and the audio thread fades from the old set to the new one over 10 ms,
    so nothing ever clicks and the audio thread never waits or allocates. */
class Chain
{
public:
    static constexpr int maxSlots = 18;     // 12 at first, 16 from 26 Nov 2026, 18 from 27 Nov (room for the volume pedal in a full electric chain)

    Chain();
    ~Chain();

    // ---- message thread ----
    /** Only while audio is stopped (or in the self-test between blocks). Builds the effects at once. */
    void prepare (double sampleRate, int maxBlockSize);
    void setModel (const ChainModel& m);
    const ChainModel& model() const noexcept        { return current; }
    /** Brings the row to m as gently as it can. When m has the same effects in the same order,
        only the settings move (they glide, nothing restarts, and delays and reverbs carry on);
        otherwise it is setModel. Returns true if only settings moved. What a song change uses. */
    bool setModelGently (const ChainModel& m);
    /** Whether a changed row lets its delays and reverbs ring out (the default) or cuts them in 10 ms. */
    void setTailsRingOut (bool shouldRing) noexcept { tailsOn.store (shouldRing); }
    /** True while an old row is still ringing out. Any thread. */
    bool tailRinging() const noexcept               { return ringing.load (std::memory_order_relaxed); }
    /** The longest an old row may ring before it is faded away. */
    static constexpr double maxTailSeconds = 10.0;
    void setSlotOn (int slot, bool on);
    void setParam (int slot, int index, float value);
    void setText (int slot, const std::string& key, const std::string& value);
    /** The effect in a slot as it will run (null if none). Message thread: for reading its settings. */
    Effect* effect (int slot) const;
    /** The Match button (31 Dec 2026, LevelMatch.h): from now on add up how loud the sound going into this slot and the
        sound leaving it are, afresh (-1 = stop, which is how every chain starts). It only listens: the chain's sound
        is the same samples with or without it, and while nothing is watched nothing more is worked on. */
    void watchSlot (int slot) noexcept              { probe->watch (slot); }
    int watchedSlot() const noexcept                { return probe->watched(); }
    /** What has been heard at the watched slot since watchSlot: only while it is fully on and sound is going in. */
    LevelProbe::Heard slotHeard() const noexcept    { return probe->heard(); }
    /** Frees effect sets the audio thread has finished with. Call often (a timer). */
    void collectGarbage();
    /** Delay through the slots that are on. */
    int latencySamples() const;

    // ---- audio thread ----
    void process (float* buffer, int numSamples) noexcept;
    /** Audio thread, before process: also copy the sound as it stands just in front of slot 'beforeSlot' of the
        row in use (after the last slot when there is none there) into 'to'. Null = no copy, which is how every
        chain starts. It only ever copies: the sound through the chain is the same with or without it (9 Dec 2026,
        the mixer's fills, which take the main mix between its compressors and its EQ). */
    void setTap (int beforeSlot, float* to) noexcept { tapAt = beforeSlot; tapTo = to; }
    /** Audio thread (or before audio starts): where to put the side signal of the stereo effects in this chain
        (Effect::side; 18 Dec 2026), one sample per sample of each process call, faded with every fade the chain
        makes. Null, which is how every chain starts, collects none, and the chain's own sound is the same either way. */
    void setSide (float* to) noexcept               { sideTo = to; sideIn = false; }
    /** Audio thread, before each process call: the same, but `to` ALREADY holds a side signal for this call when
        `sounding` is true (one made earlier, in another chain: a guitar chain's stereo chorus reaching the mixer's
        channel strip; 28 Dec 2026). It is then carried through this chain's effects, each by its own rule
        (Effect::SideRule), with whatever side signal this chain's own stereo effects add. Not sounding, this is setSide. */
    void carrySide (float* to, bool sounding) noexcept  { sideTo = to; sideIn = to != nullptr && sounding; }
    /** Audio thread, after process: whether the side signal holds anything after that call (made here or carried in,
        and not ended by an effect that bends the sound). */
    bool sideSounding() const noexcept              { return sideHeard; }
    void reset() noexcept;
    /** Audio thread: start every effect of one type afresh in the row in use (its settings at where they were last set, no
        glide). The BASS switch's let-go jumps the volume pedals with it (18 Dec 2026). `tails` = every effect with a tail
        (Effect::hasTail: the delays and reverbs). */
    void resetEach (const char* typeId) noexcept;
    static constexpr const char* tails = "@tails";
    /** Audio thread (or before audio starts): time each effect of the row in use into 'laps', effect k as piece
        firstPiece + k, and anything else this chain does (an old row ringing out, a change-over) as restPiece.
        Null, which is how every chain starts, times nothing. It only reads the clock (`BlockLaps.h`, 17 Dec 2026). */
    void setLaps (BlockLaps* laps, int firstPiece, int restPiece) noexcept   { lapsTo = laps; lapFirst = firstPiece; lapRest = restPiece; }
    /** The song's tempo for effects that follow it (0 = not known). Audio thread. */
    void setTempo (double bpm) noexcept             { tempo = bpm; }

private:
    struct Slot
    {
        std::unique_ptr<Effect> fx;
        std::atomic<bool> on { true };
        float mix = 1.0f;
    };

    struct Built
    {
        std::vector<std::unique_ptr<Slot>> slots;
    };

    Built* build (const ChainModel& m) const;
    void mirrorKeptSettings (const Built& b);      // the model mirrors each effect's kept settings (ParamInfo::kept)
    void submit (Built* b);
    void runBuilt (Built& b, float* buffer, int numSamples, int from = 0, float* side = nullptr) noexcept;
    void processInner (float* buffer, int numSamples) noexcept;
    void retireFading() noexcept;
    void freeAll();

    ChainModel current;
    double rate = 48000.0;
    int maxBlock = 512;

    // Handed between threads. Message thread owns pending until the audio thread takes it,
    // and retired once the audio thread lets go of it.
    std::atomic<Built*> pending { nullptr }, retired { nullptr };
    Built* latest = nullptr;        // newest set handed over (message thread's view)
    Built* live = nullptr;          // audio thread
    Built* fading = nullptr;        // audio thread: the old set during a change-over
    int fadePos = 0, fadeLength = 480;
    double tempo = 0.0;             // audio thread

    // Ringing out (audio thread). When the old set has a delay or reverb that is on, the
    // change-over fades the sound going INTO the first such effect instead of the old set's
    // output, then keeps running the old set from that effect on, fed with silence, until it
    // has died away. tailFrom is that effect's slot, or -1 for a plain 10 ms cross-fade.
    int tailFrom = -1;
    long long tailPos = 0;
    int tailQuiet = 0;
    float tailGain = 1.0f, tailStep = 0.0f;
    std::atomic<bool> tailsOn { true }, ringing { false };

    std::vector<float> wet, old, sideOld, wetSide;
    std::vector<float> splitBase, splitDi;  // audio thread: a split's sound as it reached the split, and its DI side's
    int tapAt = 0;                  // audio thread (setTap)
    float* tapTo = nullptr;
    float* sideTo = nullptr;        // audio thread (setSide)
    bool sideHeard = false;
    bool sideIn = false;            // audio thread (carrySide): the side buffer came in holding sound
    // After a side signal stops, the effects it rode through (an EQ's second channel) go on being run on silence for
    // this many samples more, so what they still held of it has died away before they rest: started again later they
    // start clean.
    int sideWarm = 0;
    // The Match button's listening (watchSlot). On the heap: a probe is about 3 KB and the mixer holds over a hundred chains, which
    // doubled an AudioEngine and overflowed the 1 MB stack of a Windows self-test that keeps one as a local (31 Dec 2026).
    std::unique_ptr<LevelProbe> probe { std::make_unique<LevelProbe>() };
    BlockLaps* lapsTo = nullptr;    // audio thread (setLaps)
    int lapFirst = 0, lapRest = 0;
};

} // namespace gigrig::fx
