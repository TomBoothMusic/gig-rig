#pragma once

// The one interface every effect in the rig follows. Read CLAUDE.md, "Adding an effect",
// and docs/effects.md before changing anything here: songs and presets refer to effects
// and their settings by their ids, so ids must never change once released.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace gigrig::fx
{

/** Chains carry at most this many channels (1 today; 2 once stereo effects arrive). */
constexpr int maxChannels = 2;

/** One knob or switch of an effect. */
struct ParamInfo
{
    enum class Kind { continuous, toggle, choice };

    std::string id;         // stable name used in presets and songs: never rename, add a new one instead
    std::string label;      // what the screen shows
    std::string unit;       // "dB", "ms", "%", "" ...
    float min = 0.0f, max = 1.0f, def = 0.5f;
    Kind kind = Kind::continuous;
    std::vector<std::string> choices;   // for Kind::choice: value 0 = choices[0] and so on
    float smoothingMs = 80.0f;          // a knob swept end to end glides there over this long (0 = at once)
    std::string minText;                // if not empty, what the screen shows with the knob fully down ("Off")
    std::string (*say) (float) = nullptr;       // if set, how it words its own value (a ratio knob that ends on "∞ :1")
    bool kept = false;                  // kept by the effect itself (the amp's tone knobs: per capture, 30 Dec 2026), never taken from
                                        // a preset or song: a chain takes the effect's own value instead (Chain::build, setModelGently)

    /** "3.5 dB", "On", "Built-in": the value as the screen should show it. */
    std::string format (float value) const;
};

/** An effect: a sound processor with named settings.

    Threads:
      - Message thread: construction, setParam / getParam, setText, prepare().
      - Audio thread: process() and reset() only. process() must not allocate memory,
        take locks, touch files or the network, or log.

    Settings are handed over lock-free: setParam() stores the new target, and process()
    glides each value there at a steady pace (smoothingMs for the whole range) in steps of at most 16 samples, so moving a
    knob never clicks. Effects read the gliding value with value(). */
class Effect
{
public:
    virtual ~Effect() = default;

    /** The effect's stable type id ("ts", "speaker"...), as in the registry. */
    virtual std::string typeId() const = 0;

    const std::vector<ParamInfo>& params() const noexcept   { return infos; }
    int paramIndex (const std::string& id) const noexcept;

    // ---- message thread ----
    void setParam (int index, float value) noexcept;
    float getParam (int index) const noexcept;
    bool setParam (const std::string& id, float value) noexcept;

    /** Settings that are text, such as a file to load. Keys are stable like param ids. */
    virtual std::vector<std::string> textKeys() const       { return {}; }
    virtual void setText (const std::string& /*key*/, const std::string& /*value*/) {}
    virtual std::string getText (const std::string& /*key*/) const { return {}; }
    /** A short line on how the text settings went ("loaded cab.wav, 1.2 s"), for the screen and report. */
    virtual std::string status() const                      { return {}; }
    /** Message thread: a kept setting (ParamInfo::kept) was just set by hand through a chain (Chain::setParam): the effect keeps it. */
    virtual void keepSetting (int /*index*/) {}

    /** Before audio starts, and again whenever the rate or block size changes. May allocate. */
    void prepare (double sampleRate, int maxBlockSize);

    // ---- audio thread ----
    /** Clears delay lines and filter memory (the knobs keep their values). */
    void reset() noexcept;

    /** Processes numChannels (1 or 2) channels in place. */
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    /** Delay the effect adds, in samples at the prepared rate. Must be the truth: the self-test checks it. */
    virtual int latencySamples() const noexcept             { return 0; }

    /** False for an effect that makes its sound only from a played note and so gives nothing for a
        bare click (the chord bass: a click is no note). The self-test's delay check, which sends a
        click, is then left out for it; its own checks time how soon a note is followed. */
    virtual bool answersAClick() const noexcept             { return true; }

    /** The note the standard checks play through it (220 Hz). An effect that follows only low notes plays a lower one. */
    virtual double checkToneHz() const noexcept             { return 220.0; }

    /** Most of one audio block this effect may use, in percent, at 96 kHz / 64 samples on the
        build machine. The self-test fails the build above it. */
    virtual double cpuBudgetPercent() const noexcept        { return 5.0; }

    /** A meter for the effect's screen, such as a gate's or compressor's gain reduction in dB
        (0 = none, negative = turned down). Written by the audio thread, read by the screen. */
    virtual bool hasMeter() const noexcept                  { return false; }
    float meterValue() const noexcept                       { return meter.load (std::memory_order_relaxed); }
    /** A lamp the sound lights (the source enhancer's Active: lit while the sound is over its Threshold). False for an
        effect with none. Written by the audio thread, read by the screen. */
    virtual bool hasLamp() const noexcept                   { return false; }
    bool lampLit() const noexcept                           { return lamp.load (std::memory_order_relaxed); }

    /** True for effects meant to make sound on their own (a tail, a tone). */
    virtual bool makesSoundFromSilence() const noexcept     { return false; }

    /** True for an effect that is meant to keep sounding for ever at the top of one of its settings, held in hand by
        its own ceiling (the three-head tape echo's Intensity). Only the self-test's "jumping a setting does not
        click" check asks: it then starts its jumping run from a fresh effect. */
    virtual bool singsByItself() const noexcept             { return false; }
    /** True for an effect whose sound carries on after the playing stops: a delay's repeats, a
        reverb's tail. When the chain is changed (another song, another preset) the chain lets
        such an effect ring out instead of cutting it off. See Chain::process. */
    virtual bool hasTail() const noexcept                   { return false; }
    /** Audio thread: start only the tail afresh (Chain::resetEach with `tails`: a chain coming back after it was held
        silent must not play out what it rang with before). For a delay or a reverb that is the whole effect, so this
        is reset(); the amp, whose Reverb is one part of it, clears its springs and nothing else (30 Dec 2026). */
    virtual void restartTail() noexcept                     { reset(); }
    /** Audio thread: the chain tells an effect the moment its slot is switched on (the start of its fade in; never at a
        fresh build of the chain). Only an effect whose sound grows in after a press needs it: the vibrato's Rise Time
        (30 Dec 2026). Does nothing by itself, so no other effect hears a difference. */
    virtual void switchedOn() noexcept {}

    /** Split and Join (27 Dec 2026, Tom's DI and amp blend; docs/effects.md, "Split and Join"). Three blocks mark two
        sides inside a chain: `split` starts the DI side, `splitamp` starts the amp side (fed what reached the split),
        `join` blends them. The chain does the splitting (Chain::runBuilt); these say which block is which. Every other
        effect is `none`, and a chain with no split runs exactly as before. */
    enum class Lane { none, split, ampSide, join };
    virtual Lane lane() const noexcept                      { return Lane::none; }
    /** Join only, audio thread, straight before its process call: the DI side's sound for that call (null = none: the
        join then passes the amp side through untouched) and each side's delay through its effects, in samples. */
    virtual void joinWith (const float* /*di*/, int /*diDelay*/, int /*ampDelay*/) noexcept {}

    /** A stereo effect's second signal (18 Dec 2026, the hall reverb and the studio delay; docs/effects.md, "Width").
        Chains are mono, and stay so: a stereo effect puts the SUM of its left and right (halved) into the chain, as it
        always did, and keeps half their DIFFERENCE here, one sample for each sample of the last process call. Left is
        the chain's sound plus this, right the chain's sound minus it, so anything that is one signal (a wedge, a fill,
        a mono main mix) plays exactly what it played before the effect could be stereo. Null when the effect made
        none in that call (every other effect, and these two with Width at 0): nothing then is to be added anywhere.
        Audio thread, straight after process. */
    const float* side() const noexcept                      { return sideMade ? sideBuf.data() : nullptr; }

    /** What this effect does with a side signal that a stereo effect EARLIER in the same chain made (28 Dec 2026, Tom's
        "pedal in the chain, hidden stereo": a chorus in a guitar chain heard wide in the recording mix, the in-ears and
        a stereo main mix; docs/effects.md, "Stereo from a chain"). The chain's own sound never depends on the answer:
        it is worked on exactly as it always was, and only the side signal beside it is treated one of four ways.
          ends    = the side signal stops here: the effect bends the sound (an amp, a drive, a pitch effect), so two
                    sides through it would not be the two sides of anything. How every effect without a tail starts.
          passes  = it goes round untouched: the effect leaves what it is given whole and adds to it (a delay's
                    repeats, a reverb's tail), so the stereo part of the dry sound stays as it was. How every effect
                    with a tail starts (hasTail).
          rides   = it goes through as a second channel: the effect does the same work on each channel by itself and
                    that work is a filter or a level (an EQ, a volume pedal), so left and right come out as if each
                    had gone through alone.
          follows = it goes through as a second channel and is given the level the chain's own sound sets: a
                    compressor or a gate, which then listens to the first channel only (listened(), below), so the
                    chain's sound is squeezed exactly as it is with no side signal there.
        An effect that says rides or follows must give the first channel the same samples whether or not a second is
        there: the standard checks hold every one of them to it (EffectChecks.cpp). */
    enum class SideRule { ends, passes, rides, follows };
    virtual SideRule sideRule() const noexcept              { return hasTail() ? SideRule::passes : SideRule::ends; }
    /** Audio thread, for an effect whose rule is rides or follows: the chain's sound with the side signal carried
        beside it, both worked on in place. An effect with side twins (makeSideTwin, below) has the sound worked on
        alone, as ever, and the side signal made by its twins. */
    void processCarrying (float* sound, float* carried, int numSamples) noexcept;

    double sampleRate() const noexcept                      { return rate; }

    /** The song's tempo in beats per minute (0 = not known yet), for effects that follow it,
        such as a delay set in note values. The chain passes it in before each block (from the
        looper once a loop has set the tempo). Audio thread. */
    void setTempo (double bpm) noexcept                     { tempoBpm.store (bpm, std::memory_order_relaxed); }

protected:
    double tempo() const noexcept                           { return tempoBpm.load (std::memory_order_relaxed); }

    /** Call from the constructor, once per setting, in the order they show on screen. */
    int addParam (ParamInfo info);
    int addParam (std::string id, std::string label, std::string unit, float min, float max, float def, float smoothingMs = 80.0f);
    int addToggle (std::string id, std::string label, bool def);
    int addChoice (std::string id, std::string label, std::vector<std::string> choices, int def);
    /** The "SC HPF" knob every compressor has (id "listencut"): see ListenCut below. Fully down is off. */
    int addListenCut (float def = 20.0f);

    /** For an effect that listens to its sound to set a level (rule `follows`): how many of the channels it was handed
        it should listen to. All of them, as ever, unless the second is a side signal carried beside a chain's sound. */
    int listened (int numChannels) const noexcept           { return carrying ? 1 : numChannels; }
    /** True while the second channel is a carried side signal (see processCarrying). */
    bool carryingSide() const noexcept                      { return carrying; }

    /** Side twins (28 Dec 2026, Tom: a channel on a studio equaliser must carry a chain's stereo part as the curve EQ
        does, "otherwise I'll just get confused"). For an effect whose rule is rides but whose work bends the sound a
        little (a circuit with iron in it), so that a side signal cannot simply go through it as a second channel:
        left and right must each go through a whole copy of it. Such an effect hands out two more of itself here
        (called from prepare, never on the audio thread) and copies everything it remembers between blocks in
        copyStateTo. The base class then does the rest in processCarrying: the sound goes through this effect alone,
        the very samples it gives with no side signal there; left (the sound plus the side) and right (the sound
        minus it) go through the two twins, with this effect's settings as they glide; and half of their difference
        is the side signal that goes on. The twins are worked only while a side signal is carried. When one starts
        after a gap they are first given this effect's own state (copyStateTo), so they start exactly where the
        sound is and nothing jumps. Null (how every effect starts) = no twins. */
    virtual std::unique_ptr<Effect> makeSideTwin() const    { return nullptr; }
    /** Audio thread: copy to a twin (always this effect's own class) everything onReset would clear and everything
        worked out from the settings, so that the twin carries on exactly as this effect would. No memory asked for. */
    virtual void copyStateTo (Effect& /*twin*/) const noexcept {}

    /** The current (gliding) value. Audio thread. */
    float value (int index) const noexcept                  { return smooth[(size_t) index].current; }
    /** True if any setting moved since the last processChunk. */
    bool anyChanged() const noexcept                        { return changedFlag; }

    virtual void onPrepare (double sampleRate, int maxBlockSize) = 0;
    virtual void onReset() noexcept = 0;
    /** At most pieceSize() samples at a time: 16 unless the effect asks for more. */
    virtual void processChunk (float* const* channels, int numChannels, int numSamples) noexcept = 0;

    static constexpr int chunk = 16;

    /** For an effect that can be stereo. From onPrepare: makes room for the side signal. */
    void useSide (int maxBlockSize)                         { sideBuf.assign ((size_t) std::max (1, maxBlockSize), 0.0f); }
    /** From processChunk, only in a chunk that has a side signal: where to write it, one sample per sample of the chunk
        (null when there is no room). A chunk that does not ask is silent on the side. */
    float* sideChunk() noexcept;

    /** The most samples processChunk is handed at once: 16 unless an effect asks for more. An effect whose work
        costs far less in one long piece than in many short ones (the amp model) raises it; its settings then
        move once per piece, so it must glide them itself where a step could be heard. */
    virtual int pieceSize() const noexcept                  { return chunk; }

    /** Audio thread: sets what meterValue() reads. */
    void setMeter (float v) noexcept                        { meter.store (v, std::memory_order_relaxed); }
    /** Audio thread: sets what lampLit() reads. */
    void setLamp (bool lit) noexcept                        { lamp.store (lit, std::memory_order_relaxed); }

private:
    struct Smooth
    {
        float current = 0.0f;
        float coeff = 1.0f;     // most it moves per chunk
    };

    std::atomic<float> meter { 0.0f };
    std::atomic<bool> lamp { false };
    std::atomic<double> tempoBpm { 0.0 };
    std::vector<ParamInfo> infos;
    std::unique_ptr<std::atomic<float>[]> targets;
    std::vector<Smooth> smooth;
    double rate = 48000.0;
    bool changedFlag = true;
    std::vector<float> sideBuf;         // empty unless the effect called useSide
    bool carrying = false;              // audio thread, inside processCarrying
    std::unique_ptr<Effect> twinLeft, twinRight;        // makeSideTwin: null unless the effect rides on twins
    std::vector<float> twinL, twinR;                    // left and right for them, one block's worth
    bool isTwin = false;                // a twin has no twins of its own
    bool twinsWarm = false;             // audio thread: the twins ran in the last call, so they hold where they were
    bool onTwins = false;               // audio thread, inside processCarrying with twins
    int sideAt = 0, sideLeft = 0;       // where this chunk starts in it, and how long the chunk is
    bool sideMade = false, sideAsked = false;
    bool prepared = false;
};

//==============================================================================
// Small tools for effects. Inline so they cost nothing.

inline float dbToGain (float db) noexcept   { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) noexcept    { return g > 1.0e-9f ? 20.0f * std::log10 (g) : -180.0f; }

/** A biquad (RBJ cookbook), transposed direct form II, in double for low-frequency accuracy. */
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    std::array<double, maxChannels> z1 {}, z2 {};

    float run (float x, int ch) noexcept
    {
        const double y = b0 * x + z1[(size_t) ch];
        z1[(size_t) ch] = b1 * x - a1 * y + z2[(size_t) ch];
        z2[(size_t) ch] = b2 * x - a2 * y;
        return (float) y;
    }

    void clear() noexcept   { z1 = {}; z2 = {}; }

    void lowPass   (double rate, double hz, double q = 0.7071);
    void highPass  (double rate, double hz, double q = 0.7071);
    void bandPass  (double rate, double hz, double q);          // 0 dB peak
    void peak      (double rate, double hz, double q, double db);
    void lowShelf  (double rate, double hz, double db, double slope = 1.0);
    void highShelf (double rate, double hz, double db, double slope = 1.0);
    void flat()    { b0 = 1; b1 = b2 = a1 = a2 = 0; }

    /** Gain in dB at a frequency, for checks. */
    double responseDb (double rate, double hz) const;
};

/** First-order filters (6 dB per octave), as in most pedal circuits. */
struct OnePole
{
    double b0 = 1, b1 = 0, a1 = 0;
    std::array<double, maxChannels> x1 {}, y1 {};

    float run (float x, int ch) noexcept
    {
        const double y = b0 * x + b1 * x1[(size_t) ch] - a1 * y1[(size_t) ch];
        x1[(size_t) ch] = x;
        y1[(size_t) ch] = y;
        return (float) y;
    }

    void clear() noexcept   { x1 = {}; y1 = {}; }
    void lowPass  (double rate, double hz);
    void highPass (double rate, double hz);
};

/** A compressor's side-chain high-pass ("SC HPF", setting id "listencut"): a low cut on what
    the compressor LISTENS to, so a kick, a stomp box or a boomy low string does not make it
    duck. It is never in the path of the sound itself: the lows come out as they went in.
    With the knob fully down (offHz) it is out of the way altogether and the compressor
    listens to exactly what it always did. 12 dB per octave. */
struct ListenCut
{
    static constexpr float offHz = 20.0f, maxHz = 500.0f;

    /** True when a knob value means "off". */
    static bool isOff (double hz) noexcept      { return hz <= offHz + 0.5; }

    /** Call when the knob has moved (and once after prepare). */
    void set (double rate, double hz)
    {
        const bool now = ! isOff (hz);
        if (now)            filter.highPass (rate, hz);
        if (now != on)      filter.clear();
        on = now;
    }

    /** What the compressor should listen to, given one sample of the sound. */
    float run (float x, int ch) noexcept        { return on ? filter.run (x, ch) : x; }

    void clear() noexcept                       { filter.clear(); }

private:
    Biquad filter;
    bool on = false;
};

} // namespace gigrig::fx
