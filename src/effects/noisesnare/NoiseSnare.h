#pragma once

#include "../Effect.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace gigrig::fx
{

namespace noisesnare
{
    /** Finds the muted hits in a guitar's raw sound: the "chick" of a hand slapped onto damped
        strings, which percussive players use as a snare. It must not be fooled by a strum, a
        picked note or a chord left ringing.

        What tells them apart is how the sound DIES, so the finder cannot know at the first
        sample: a muted hit and a hard strum start alike. It measures the strength of the part of
        the sound between about 400 Hz and 5 kHz (the body's thump is below that and rings on
        after a slap; the strings' own sound is in it), and after every sudden rise it watches
        that strength for up to 40 ms past its highest. A hit whose sound has fallen away by
        "drop" dB inside that time was muted; a strum or a note is still ringing then and is let
        go.

        The strength is the average over the last 13 ms, and it has to be that long: a low
        string's sound between 400 Hz and 5 kHz is a row of pulses, one per swing of the string
        (every 13 ms on Tom's low string, tuned a semitone down), and anything quicker takes the
        gap between two pulses for the sound dying. So the answer comes some 15 to 30 ms after
        the hit, sooner the harder the strings were damped. That wait is the price of never
        adding noise to a strum.

        One thing more, learned from Tom's own takes (17 Dec 2026): a low note played hard has a
        bright start that dies as fast as a muted hit while the note itself rings on underneath.
        So the whole sound from 70 Hz up (under that is hum) must have fallen too, by half as
        many dB.

        Memory is taken in prepare() only; a handful of sums per sample. */
    class MutedHits
    {
    public:
        struct Settings
        {
            double threshDb = -36.0;    // a hit quieter than this (its loudest sample, whole sound) is ignored
            double dropDb = 8.2;        // how far the hit's sound must have died within the watch to count as muted
        };

        void prepare (double sampleRate);

        /** For the take bench only (tools/take_bench), read by prepare(): the averaging window and the rest after a hit. */
        static inline double benchWindowSeconds = 0.013, benchRestSeconds = 0.030;
        void clear() noexcept;
        void set (const Settings& s) noexcept;

        /** One sample in. Returns 0, or on the one sample a muted hit is known, how hard it was
            hit: the loudest sample of the whole sound since the hit began (linear, 1 = full scale). */
        float run (float x) noexcept;

        /** Hits at or over the threshold since prepare(), and how many of them were taken as muted. */
        std::uint32_t heard() const noexcept    { return heardCount.load (std::memory_order_relaxed); }
        std::uint32_t taken() const noexcept    { return takenCount.load (std::memory_order_relaxed); }

    private:
        /** The average of the last 'size' values, kept as a running sum that is added up afresh
            every time round so that rounding can never creep into it. */
        struct Average
        {
            std::vector<float> ring;
            double sum = 0.0;
            size_t place = 0;

            void clear() noexcept;
            double run (float v) noexcept;
        };

        Biquad lowCut, highCut, bodyCut;
        Average strings, body;                  // strength (power) of the strings' part and of the whole note
        double before = 0.0, wide = 0.0;
        double peak = 0.0, bodyPeak = 0.0, widePeak = 0.0;
        double beforeStep = 0.0, wideDown = 0.0;
        double thresh = 0.0, dropTo = 0.1, bodyDropTo = 0.3;
        int sinceOnset = 0, sincePeak = 0, restLeft = 0;
        int watchSamples = 0, longestSamples = 0, restSamples = 0;
        bool watching = false;
        std::atomic<std::uint32_t> heardCount { 0 }, takenCount { 0 };
    };

    /** Fast mode's finder (Tom, 26 Dec 2026: "an effect I turn on and off while I play the guitar as a snare drum
        while looping"). It does not wait to hear how a hit dies, so it also fires on strums and picked notes: Tom
        switches it on only for those bars. It fires the moment the strings' part of the sound (400 Hz to 5 kHz)
        jumps well over where it lately sat and the hit has reached the threshold, then for the next few
        milliseconds keeps reporting the hit's loudest sample so far for 20 ms (the first strings of a hand landing tell how
        hard it landed), and after that hears nothing for 'gap' seconds, so a slower hand rolling across the
        strings, or a hit's own rattle, makes one burst and not several (the kick pad's bounce guard, longer).

        Memory is taken in prepare() only; a handful of sums per sample. */
    class FastHits
    {
    public:
        void prepare (double sampleRate);
        void clear() noexcept;
        void set (double threshDb, double gapSeconds) noexcept;

        /** One sample in. Returns 0, or how hard the hit is so far (linear) on the sample it fires and on each
            sample of its first moments where it has grown louder. */
        float run (float x) noexcept;

        std::uint32_t heard() const noexcept    { return heardCount.load (std::memory_order_relaxed); }

    private:
        Biquad lowCut, highCut;
        double env = 0.0, before = 0.0, wide = 0.0, best = 0.0;
        double envDown = 0.0, wideDown = 0.0, beforeUp = 0.0, beforeDown = 0.0, thresh = 0.0, rate = 48000.0;
        int growLeft = 0, quietLeft = 0, growSamples = 0, gapSamples = 0;
        std::atomic<std::uint32_t> heardCount { 0 };
    };

    /** The early start (Tom, 26 Dec 2026: start the burst at once, then taper it once it is known to be a strum;
        the old wait of about 48 ms sounded "like two distinct sounds, almost a flam"). With Fast off and Early on
        the burst no longer waits for MutedHits: it starts the moment the hand lands, as FastHits would, but
        softer, and MutedHits, running beside it as before, decides what happens next. A muted hit takes the
        burst up to its full level; anything MutedHits has not called muted 58 ms after the start (a strum, a
        picked note) is pulled down quickly, so a strum keeps only a faint touch of noise (Tom: fine, even good
        with the kick, "as long as it's not loud").

        The rule is the one Tom heard and picked on his own take (the listening file "7 Leave-on, starts at once,
        softer", made on the W1 26 Dec 2026; he heard "a single hit" with "much better latency"):
          - fire: the strings' part (400 Hz to 5 kHz, a peak follower falling over 4 ms) jumps to 3 times where it
            lately sat (up over 12 ms, down over 40 ms), over -70 dB, and the whole sound has reached Thresh;
            then nothing new for 60 ms.
          - for 20 ms the aim is the hit's loudest sample so far, already decayed along the Decay curve, cut by
            up to 12 dB when the strings' part rose little over where it sat (all 12 dB at a 14 dB rise or less,
            none at 24 dB or more): strings already ringing rise less than a slap onto quiet strings.
          - the burst fades up to its aim over 15 ms (one hit, not a flam, and no click).
          - MutedHits' answer takes over (decayed by the time since the start, if that was under 120 ms).
          - not called muted 58 ms after the start: the burst falls with an extra 10 ms time constant until it
            is 60 dB under the hit.
        On Tom's take: the noise is 20 dB under full after a median 6 ms (was 48), at half height after 14 ms;
        ringing strokes louder than -15 dB 36 of 110.

        Memory is taken in prepare() only; a handful of sums per sample. */
    class EarlyStart
    {
    public:
        void prepare (double sampleRate);
        void clear() noexcept;
        void set (double threshDb, double decaySeconds) noexcept;

        /** One sample of the guitar, and what MutedHits returned for that same sample. Returns the burst's
            gain against the hit (1 = as loud as the hit's loudest sample), before Level. */
        double run (float x, float muted) noexcept;

        /** Takes over a burst already sounding (gain against the hit), so switching Early never jumps. */
        void carryOn (double g) noexcept        { gain = g; aim = 0.0; }
        double now() const noexcept             { return gain; }

        std::uint32_t heard() const noexcept    { return heardCount.load (std::memory_order_relaxed); }

    private:
        Biquad lowCut, highCut;
        double env = 0.0, before = 0.0, wide = 0.0, best = 0.0, was = 0.0, highest = 0.0, decaySince = 0.0;
        double gain = 0.0, aim = 0.0;
        double envDown = 0.0, wideDown = 0.0, beforeUp = 0.0, beforeDown = 0.0, thresh = 0.0, decay = 0.0, pull = 0.0;
        double rate = 48000.0;
        int since = never, quietSamples = 0, growSamples = 0, waitSamples = 0, confirmSamples = 0;
        double rampSamples = 1.0;
        bool called = true;
        std::atomic<std::uint32_t> heardCount { 0 };
        static constexpr int never = 1 << 30;
    };
}

/** "noisesnare": a short, quiet burst of white noise under muted-string hits (Tom's idea,
    11 Dec 2026, built 17 Dec 2026), for percussive playing and loops on the acoustic: the muted
    slap gets a little of a snare's rattle without a snare sample. Subtle on purpose.

    The guitar itself passes through untouched, to the last sample, and with no delay; the noise
    is only ever added on top. With Early off a strum, a picked note or a ringing chord adds nothing (see
    MutedHits above for how they are told apart); with Early on they get only a faint, short touch. A harder
    hit gives a louder burst.

    Settings (ids are saved in presets and songs: never rename, only add at the end):
      thresh  how hard a hit must be to count at all (dB)
      sens    how readily a hit is taken as muted (0 = only the deadest slaps, 10 = nearly anything that dies quickly)
      level   the burst against the hit it sits under (dB)
      decay   how long the burst takes to die away (ms, to 30 dB down)
      tone    dark to bright
      fast    a switch: off, only muted hits (the burst comes 15 to 30 ms after the slap); on, every hit at once,
              strums too (FastHits, for bars played as a snare drum)
      gap     with Fast on, the shortest time between two bursts (ms)
      early   a switch, on to start (Tom, 26 Dec 2026): with Fast off, the burst starts at once, softer, and is
              taken up for a muted hit or faded for a strum (EarlyStart); off, the burst waits for MutedHits and
              a strum gets nothing, to the last sample, as every build before it

    Its line on the Effects tab and in the report counts the hits it heard and how many it took
    as muted, so Sens can be set from numbers and not only by ear. */
class NoiseSnare final : public Effect
{
public:
    NoiseSnare();
    std::string typeId() const override                 { return "noisesnare"; }
    double cpuBudgetPercent() const noexcept override   { return 2.0; }
    std::string status() const override;

    /** How Sens (0 to 10) becomes the finder's "drop" in dB. */
    static double dropDbFor (double sens) noexcept      { return 13.0 - 0.8 * sens; }

private:
    void onPrepare (double sampleRate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void setFilters();
    void addNoise (float* const* ch, int numCh, int i, double g) noexcept;

    int pThresh, pSens, pLevel, pDecay, pTone, pFast, pGap, pEarly;
    noisesnare::MutedHits hits;
    noisesnare::FastHits fastHits;
    noisesnare::EarlyStart earlyStart;
    bool fast = false, early = false, noiseRunning = false;
    Biquad noiseLow, noiseHigh;
    std::uint32_t seed = 0x2545f491u;
    double gain = 0.0, aim = 0.0, riseStep = 0.0, bandScale = 1.0;
    int riseSamples = 1;
    bool rising = false;
};

} // namespace gigrig::fx
