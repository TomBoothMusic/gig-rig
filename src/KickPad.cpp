#include "RtWatch.h"
#include "KickPad.h"
#include "DeviceReport.h"
#include "MidiMonitor.h"
#include "PadMessages.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace gigrig
{

namespace
{
    constexpr double twoPi = 6.283185307179586;

    // The built-in kick, to Tom's description of the one he uses (26 Nov 2026): a real-drum
    // kind of kick, strongest around 55 Hz to stay under the bass guitar, very little in the
    // middle, and a beater sound up high that still tells on speakers with no bass.
    //
    // Reworked the same night after Tom played it from the SPD::ONE: the first one had a beater
    // that rang at one note ("a wooden block") and a body that was one pure falling note ("an
    // 808"). A real drum's beater is a soft slap with no note of its own, and its head makes
    // more than one note: two short-lived higher ones that are not in tune with the main one,
    // and a main one that sits a little sharp while the head is still stretched by the hit.
    constexpr double sweepSeconds = 0.009;      // the thump of the hit itself: the pitch drops this quickly...
    constexpr double sweepSoftHz = 22.0;        // ...from this far above the body for a soft hit
    constexpr double sweepHardHz = 70.0;        // and this far for a hard one
    constexpr double bendSeconds = 0.05;        // the stretched head relaxing: slower and much smaller
    constexpr double bendSoft = 0.02, bendHard = 0.11;      // as a part of the body's pitch
    constexpr double punchSeconds = 0.012;      // the first moment is louder than the ring that follows, as on a damped drum
    constexpr float punchAmount = 0.45f;
    constexpr double overtone1 = 1.59, overtone2 = 2.30;    // where a drum head's next notes lie (not in tune, which is the point)
    constexpr double overtone1Seconds = 0.032, overtone2Seconds = 0.02;
    constexpr float overtone1Level = 0.26f, overtone2Level = 0.13f;
    constexpr float squash = 0.14f;             // a hard hit flattens the top of the wave a little, as a head pushed to its limit does
    constexpr double slapSeconds = 0.0045;      // the beater: a soft slap of hiss with no note in it
    constexpr double slapRiseSeconds = 0.0004;
    constexpr double slapFloorHz = 900.0;       // nothing of the slap below this: the middle stays empty
    constexpr double lengthsPlayed = 5.3;       // the whole sound lasts this many times the Length setting; the last 20 ms fade to nothing
    constexpr double tailSeconds = 0.02;
    constexpr double fadeSeconds = 0.005;       // a kick still sounding when the next one lands fades out this fast
    constexpr double splitHz = 400.0;           // a recording: what lies above this is "the click"
    constexpr float bodyLevel = 0.64f, slapLevel = 0.48f;
    constexpr float ringQ = 2.5f;               // Width: the body's tuned noise is this narrow (about 20 Hz wide round 50 Hz)
    constexpr double ringTopHz = 250.0;        // and has its top rounded off twice here first, so it adds no hiss
    constexpr float ringShare = 0.5f;           // at Width 1, half the body is the tuned noise and half the pure note

    // The Stomp page's sounds (Tom, 21 Dec 2026: "give me 2 separate sounds"). Classic is exactly the kick above, every
    // build before; Tight and Deep change how the head and beater are voiced, and where Pitch, Length, Click and Width start.
    struct Voicing
    {
        const char* name;
        float punch, overtone1, overtone2;
        double sweepSoft, sweepHard;
        float slap;
        double slapFloor;
        float body;
        float pitch, length, click, width;      // where the page's knobs start when the sound is picked
    };

    constexpr Voicing voicings[] =
    {
        { "Classic", punchAmount, overtone1Level, overtone2Level, sweepSoftHz, sweepHardHz, slapLevel, slapFloorHz, bodyLevel, 49.0f, 0.155f, 0.86f, 0.20f },
        { "Tight",   0.80f, 0.18f, 0.07f, 30.0, 95.0, 0.62f, 1500.0, 0.60f, 58.0f, 0.095f, 1.15f, 0.10f },   // short, knocky, more beater: cuts through a busy mix
        { "Deep",    0.25f, 0.14f, 0.05f, 14.0, 42.0, 0.30f,  700.0, 0.72f, 44.0f, 0.170f, 0.55f, 0.30f },   // long, round, soft beater: a big room's kick
    };
    static_assert (std::size (voicings) == (size_t) KickPad::numVoices);

    float decayFor (double seconds, double rate) noexcept    { return (float) std::exp (-1.0 / (seconds * rate)); }
    float onePole (double hz, double rate) noexcept          { return (float) (1.0 - std::exp (-twoPi * hz / rate)); }

    juce::String noteName (int note)
    {
        return juce::MidiMessage::getMidiNoteName (note, true, true, 4) + " (number " + juce::String (note) + ")";
    }
}

bool looksLikeSpdOne (const juce::String& deviceName)
{
    const auto lower = deviceName.toLowerCase();
    return lower.contains ("spd-1") || lower.contains ("spd1") || lower.contains ("spd::one") || lower.contains ("spd-one");
}

bool looksLikeController (const juce::String& deviceName)
{
    const auto lower = deviceName.toLowerCase();
    return lower.contains ("gig rig controller") || lower.contains ("teensy");
}

bool isBoardPadMessage (const juce::String& deviceName, const juce::MidiMessage& m)
{
    return m.getChannel() == padmsg::channel && (m.isController() || m.isNoteOnOrOff()) && looksLikeController (deviceName);
}

float kickGainForStrength (int strength, float touch) noexcept
{
    const auto s = (float) juce::jlimit (1, 127, strength) / 127.0f;
    return std::pow (s, juce::jlimit (0.5f, 3.0f, touch));
}

float kickClickForStrength (int strength) noexcept
{
    const auto s = (float) (juce::jlimit (1, 127, strength) - 1) / 126.0f;
    return 0.15f + 0.85f * s;
}

const char* KickPad::voiceName (int v) noexcept
{
    return voicings[(size_t) juce::jlimit (0, numVoices - 1, v)].name;
}

void KickPad::voiceStart (int v, float& pitchHz, float& lengthSeconds, float& clickAmount, float& widthAmount) noexcept
{
    const auto& x = voicings[(size_t) juce::jlimit (0, numVoices - 1, v)];
    pitchHz = x.pitch; lengthSeconds = x.length; clickAmount = x.click; widthAmount = x.width;
}

void KickPad::setShape (const stomp::Shaper::Settings& s) noexcept
{
    shapeLow.store (juce::jlimit (-stomp::Shaper::maxDb, stomp::Shaper::maxDb, s.lowDb));
    shapeMid.store (juce::jlimit (-stomp::Shaper::maxDb, stomp::Shaper::maxDb, s.midDb));
    shapeMidHz.store (juce::jlimit (stomp::Shaper::minMidHz, stomp::Shaper::maxMidHz, s.midHz));
    shapeHigh.store (juce::jlimit (-stomp::Shaper::maxDb, stomp::Shaper::maxDb, s.highDb));
    shapePunch.store (juce::jlimit (0.0f, 1.0f, s.punch));
}

stomp::Shaper::Settings KickPad::getShape() const noexcept
{
    return { shapeLow.load(), shapeMid.load(), shapeMidHz.load(), shapeHigh.load(), shapePunch.load() };
}

KickPad::KickPad()
{
    prepare (48000.0);
}

//==============================================================================
void KickPad::prepare (double sampleRate)
{
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    fadeSamples = juce::jmax (1, (int) std::lround (fadeSeconds * rate));
    tailSamples = juce::jmax (1, (int) std::lround (tailSeconds * rate));
    sweepDecay = decayFor (sweepSeconds, rate);
    bendDecay = decayFor (bendSeconds, rate);
    punchDecay = decayFor (punchSeconds, rate);
    overtone1Decay = decayFor (overtone1Seconds, rate);
    overtone2Decay = decayFor (overtone2Seconds, rate);
    slapDecay = decayFor (slapSeconds, rate);
    slapRise = decayFor (slapRiseSeconds, rate);
    noiseSplit = onePole (slapFloorHz, rate);
    sampleSplit = onePole (splitHz, rate);
    ringTop = onePole (ringTopHz, rate);

    for (auto& v : voices)
        v = {};

    shaper.reset();
    shaperRate = 0.0;
    shaperTail = 0;

    piezoScanSamples = juce::jmax (1, (int) std::lround (piezoScanMs * 0.001 * rate));
    piezoHoldSamples = juce::jmax (1, (int) std::lround (piezoHoldMs * 0.001 * rate));
    piezoCut = onePole (20.0, rate);        // takes any steady offset off the socket, leaves the spike
    piezoLow = piezoPeak = 0.0f;
    piezoScanLeft = piezoHoldLeft = 0;
    piezoClock = 0;
    piezoBaseMs = juce::Time::currentTimeMillis();
}

int KickPad::piezoStrength (float peak, float thresholdDb, float fullDb) noexcept
{
    const auto low = juce::Decibels::decibelsToGain (thresholdDb);
    const auto high = juce::jmax (low * 1.5f, juce::Decibels::decibelsToGain (fullDb));

    if (peak < low)
        return 0;

    // Between the threshold and the hardest-hit level the strength follows the square root of
    // the spike's height: a spike's height grows faster than a stomp feels harder. A first guess
    // (27 Nov 2026), to be refitted from the spike heights the report lists once Tom has a pad.
    const auto part = juce::jlimit (0.0f, 1.0f, (peak - low) / (high - low));
    return juce::jlimit (1, 127, 1 + (int) std::lround (126.0f * std::sqrt (part)));
}

void KickPad::listen (const float* input, int numSamples, bool quiet) noexcept
{
    const rtwatch::Scope soundThreadWatch;

    const auto clockAtStart = piezoClock;
    piezoClock += numSamples;

    if (input == nullptr || piezoSocket.load (std::memory_order_relaxed) < 0)
    {
        piezoScanLeft = piezoHoldLeft = 0;
        return;
    }

    const auto thresholdDb = piezoThresholdDb.load (std::memory_order_relaxed), fullDb = piezoFullDb.load (std::memory_order_relaxed);
    const auto threshold = juce::Decibels::decibelsToGain (thresholdDb);
    auto ignored = piezoIgnoredPeak.load (std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        piezoLow += piezoCut * (input[i] - piezoLow);
        const auto a = std::abs (input[i] - piezoLow);

        if (piezoHoldLeft > 0)
        {
            --piezoHoldLeft;        // the plate is still ringing from the hit just counted
        }
        else if (piezoScanLeft > 0)
        {
            piezoPeak = juce::jmax (piezoPeak, a);

            if (--piezoScanLeft == 0)
            {
                piezoHoldLeft = piezoHoldSamples;
                const auto strength = piezoStrength (piezoPeak, thresholdDb, fullDb);

                if (strength > 0 && ! quiet)
                {
                    // The kick starts with this block: the block's sound has not been made yet.
                    if (on.load (std::memory_order_relaxed))
                        startVoice (strength);

                    int start1, size1, start2, size2;
                    piezoFifo.prepareToWrite (1, start1, size1, start2, size2);

                    if (size1 + size2 > 0)
                    {
                        piezoQueue[(size_t) (size1 > 0 ? start1 : start2)] = { strength, piezoPeak, piezoBaseMs + (juce::int64) ((double) (clockAtStart + i) * 1000.0 / rate) };
                        piezoFifo.finishedWrite (1);
                    }
                }
            }
        }
        else if (a >= threshold)
        {
            piezoPeak = a;
            piezoScanLeft = piezoScanSamples;
        }
        else
        {
            ignored = juce::jmax (ignored, a);
        }
    }

    piezoIgnoredPeak.store (ignored, std::memory_order_relaxed);
}

void KickPad::collect()
{
    const juce::ScopedLock sl (lock);
    const auto ready = piezoFifo.getNumReady();

    if (ready <= 0)
        return;

    int start1, size1, start2, size2;
    piezoFifo.prepareToRead (ready, start1, size1, start2, size2);

    for (int i = 0; i < size1 + size2; ++i)
    {
        const auto& q = piezoQueue[(size_t) (i < size1 ? start1 + i : start2 + i - size1)];

        Hit hit;
        hit.timeMs = q.timeMs;
        hit.strength = q.strength;
        hit.fromPiezo = true;
        hit.peakDb = juce::Decibels::gainToDecibels (q.peak, -100.0f);

        if (hits > 0)
        {
            hit.gapMs = (int) juce::jlimit ((juce::int64) 0, (juce::int64) 999999, hit.timeMs - lastHitMs);
            closestGapMs = closestGapMs < 0 ? hit.gapMs : juce::jmin (closestGapMs, hit.gapMs);
        }

        softest = hits == 0 ? q.strength : juce::jmin (softest, q.strength);
        hardest = juce::jmax (hardest, q.strength);
        piezoSoftestDb = piezoHits == 0 ? hit.peakDb : juce::jmin (piezoSoftestDb, hit.peakDb);
        piezoHardestDb = piezoHits == 0 ? hit.peakDb : juce::jmax (piezoHardestDb, hit.peakDb);
        ++strengthCounts[(size_t) q.strength];
        ++hits;
        ++piezoHits;
        lastHitMs = hit.timeMs;
        lastHitStrength = q.strength;
        recent.push_back (hit);

        if ((int) recent.size() > maxRecent)
            recent.erase (recent.begin());
    }

    piezoFifo.finishedRead (size1 + size2);
}

void KickPad::startVoice (int strength) noexcept
{
    // Each kick still sounding fades out underneath this one, unless it was struck at least twice
    // as hard: then it rings on as it would have, and the soft one sounds with it. A soft knock
    // must never cut a stomp short.
    for (auto& old : voices)
        if (old.active && old.fadeLeft < 0 && ! (strength * 2 < old.strength))
            old.fadeLeft = fadeSamples;

    // A free place, else one already fading (the one nearest its end), else the oldest.
    Voice* place = nullptr;

    for (auto& old : voices)
        if (! old.active)
            { place = &old; break; }

    if (place == nullptr)
        for (auto& old : voices)
            if (old.fadeLeft >= 0 && (place == nullptr || old.fadeLeft < place->fadeLeft))
                place = &old;

    if (place == nullptr)
        for (auto& old : voices)
            if (place == nullptr || old.age < place->age)
                place = &old;

    const auto hard = (float) (juce::jlimit (1, 127, strength) - 1) / 126.0f;

    Voice v;
    v.active = true;
    v.gain = kickGainForStrength (strength, touch.load (std::memory_order_relaxed)) * level.load (std::memory_order_relaxed);
    v.clickAmount = juce::jmin (2.0f, kickClickForStrength (strength) * click.load (std::memory_order_relaxed));
    v.clickTone = onePole (2200.0 + 5300.0 * (double) hard, rate);
    v.bodyHz = pitch.load (std::memory_order_relaxed);
    v.bodyDecay = decayFor ((double) length.load (std::memory_order_relaxed), rate);
    v.lengthSamples = (int) std::lround (lengthsPlayed * (double) length.load (std::memory_order_relaxed) * rate);
    const auto& voicing = voicings[(size_t) juce::jlimit (0, numVoices - 1, voice.load (std::memory_order_relaxed))];
    v.punchAmount = voicing.punch;
    v.overtone1Level = voicing.overtone1;
    v.overtone2Level = voicing.overtone2;
    v.slapLevel = voicing.slap;
    v.bodyLevel = voicing.body;
    v.noiseSplit = voicing.slapFloor == slapFloorHz ? noiseSplit : onePole (voicing.slapFloor, rate);
    v.sweepHz = (float) (voicing.sweepSoft + (voicing.sweepHard - voicing.sweepSoft) * (double) hard);
    v.bend = (float) (bendSoft + (bendHard - bendSoft) * (double) hard);
    v.overtones = 0.35f + 0.65f * hard;     // a soft hit wakes the higher notes of the head less
    v.squash = squash * hard;
    v.sweepEnv = v.bendEnv = v.bodyEnv = v.punchEnv = v.overtone1Env = v.overtone2Env = v.slapEnv = v.slapGate = 1.0f;
    v.noiseSeed = 0x9e3779b9u;          // the same slap every time: a kick should not change from hit to hit
    v.ringSeed = 0x85ebca6bu;           // and the same body ring
    v.width = width.load (std::memory_order_relaxed);
    v.usesSample = playing != nullptr && ! playing->data.empty();
    v.strength = juce::jlimit (1, 127, strength);
    v.age = ++voicesStarted;
    *place = v;
}

float KickPad::nextSample (Voice& v) noexcept
{
    float out = 0.0f;

    if (v.usesSample)
    {
        const auto index = (size_t) v.position;

        if (playing == nullptr || index + 1 >= playing->data.size())
        {
            v.active = false;
            return 0.0f;
        }

        const auto& data = playing->data;

        const auto frac = (float) (v.position - (double) index);
        const auto x = data[index] + frac * (data[index + 1] - data[index]);
        v.position += playing->rate / rate;

        // What lies above the split is the click: a softer hit keeps less of it.
        v.splitLow += sampleSplit * (x - v.splitLow);
        out = v.splitLow + (x - v.splitLow) * v.clickAmount;
    }
    else
    {
        const auto n = (int) v.position;

        if (n >= v.lengthSamples)
        {
            v.active = false;
            return 0.0f;
        }

        // The drum head. Its main note starts sharp and settles: quickly from the thump of the
        // hit, then slowly as the stretched head relaxes. Two higher notes of the head ring
        // briefly with it, and the first moment is louder than what follows.
        const auto hz = (double) (v.bodyHz * (1.0f + v.bend * v.bendEnv) + v.sweepHz * v.sweepEnv);
        auto drum = (float) std::sin (v.bodyPhase) * v.bodyEnv * (1.0f + v.punchAmount * v.punchEnv)
                      + v.overtones * (v.overtone1Level * (float) std::sin (v.overtone1Phase) * v.overtone1Env
                                         + v.overtone2Level * (float) std::sin (v.overtone2Phase) * v.overtone2Env);
        const auto step = twoPi * hz / rate;

        // Width: noise run through a filter tuned to the body's own note as it moves, under the
        // body's own envelope. It fills in round the note, so the peak is broader at the same top.
        if (v.width > 0.0f)
        {
            v.ringSeed = v.ringSeed * 1664525u + 1013904223u;
            const auto white = (float) (int) (v.ringSeed >> 8) * (1.0f / 8388608.0f) - 1.0f;
            v.ringPre1 += ringTop * (white - v.ringPre1);
            v.ringPre2 += ringTop * (v.ringPre1 - v.ringPre2);
            const auto f = (float) (2.0 * std::sin (0.5 * step));
            v.ringLow += f * v.ringBand;
            const auto high = v.ringPre2 - v.ringLow - v.ringBand / ringQ;
            v.ringBand += f * high;

            // White noise of this level through a band this wide comes out at about the sine's own level.
            const auto bandHz = (float) hz / ringQ;
            const auto evenUp = 0.707f / (0.577f * ringQ * std::sqrt (1.5708f * bandHz / (0.5f * (float) rate)));
            const auto ring = v.ringBand * evenUp * v.bodyEnv;
            const auto share = ringShare * v.width;
            drum = drum * (1.0f - share) + ring * share;
        }

        drum -= v.squash * drum * drum * drum;

        v.bodyPhase += step;
        v.overtone1Phase += step * overtone1;
        v.overtone2Phase += step * overtone2;

        if (v.bodyPhase > twoPi)        v.bodyPhase -= twoPi;
        if (v.overtone1Phase > twoPi)   v.overtone1Phase -= twoPi;
        if (v.overtone2Phase > twoPi)   v.overtone2Phase -= twoPi;

        // The beater: a few milliseconds of hiss with the bottom taken off and the top rounded
        // (twice over, and further for a soft hit). It swells in over a fraction of a millisecond
        // instead of starting at full, which is the difference between a slap and a tick.
        v.noiseSeed = v.noiseSeed * 1664525u + 1013904223u;
        const auto white = (float) (int) (v.noiseSeed >> 8) * (1.0f / 8388608.0f) - 1.0f;
        v.noiseLow += v.noiseSplit * (white - v.noiseLow);
        const auto raw = v.slapLevel * (white - v.noiseLow) * v.slapEnv * (1.0f - v.slapGate);
        v.clickLow += v.clickTone * (raw - v.clickLow);
        v.clickLow2 += v.clickTone * (v.clickLow - v.clickLow2);

        v.sweepEnv *= sweepDecay;
        v.bendEnv *= bendDecay;
        v.bodyEnv *= v.bodyDecay;
        v.punchEnv *= punchDecay;
        v.overtone1Env *= overtone1Decay;
        v.overtone2Env *= overtone2Decay;
        v.slapEnv *= slapDecay;
        v.slapGate *= slapRise;
        v.position += 1.0;

        out = v.bodyLevel * drum + v.clickLow2 * v.clickAmount;

        if (const auto left = v.lengthSamples - n; left < tailSamples)
            out *= (float) left / (float) tailSamples;
    }

    out *= v.gain;

    if (v.fadeLeft >= 0)
    {
        out *= (float) v.fadeLeft / (float) fadeSamples;

        if (--v.fadeLeft < 0)
            v.active = false;
    }

    return out;
}

void KickPad::process (float* left, float* right, int numSamples, bool quiet) noexcept
{
    const rtwatch::Scope soundThreadWatch;

    // A different recording was chosen: take it, and leave the old one for the other thread to free.
    if (sampleChanged.load (std::memory_order_relaxed))
    {
        const juce::SpinLock::ScopedTryLockType tl (sampleLock);

        if (tl.isLocked())
        {
            std::swap (playing, waiting);
            sampleChanged.store (false, std::memory_order_relaxed);

            // Only a kick playing the old recording has to stop (it reads the recording sample by sample). A built-in
            // kick rings on: a song load that changes the stomp's sound must not cut off the kick Tom just stomped (22 Dec 2026).
            for (auto& v : voices)
                if (v.usesSample)
                    v.active = false;
        }
    }

    startedCount = 0;

    // The carry lock turns hits away (a kick already sounding rings on, so nothing clicks).
    const bool turnedAway = lockCore != nullptr && lockCore->isLocked();

    // A soundcheck's hits, made again.
    for (int i = 0; i < numNow; ++i)
        if (turnedAway && ! quiet && on.load (std::memory_order_relaxed))
            lockCore->noteTurnedAway();
        else if (! quiet && on.load (std::memory_order_relaxed))
        {
            startVoice (hitsNow[(size_t) i]);

            if (startedCount < (int) startedList.size())
                startedList[(size_t) startedCount++] = hitsNow[(size_t) i];
        }

    numNow = 0;

    // Hits that arrived since the last block start at its first sample.
    if (const auto ready = fifo.getNumReady(); ready > 0)
    {
        int start1, size1, start2, size2;
        fifo.prepareToRead (ready, start1, size1, start2, size2);
        const auto now = juce::Time::getHighResolutionTicks();

        for (int i = 0; i < size1 + size2; ++i)
        {
            const auto& q = queue[(size_t) (i < size1 ? start1 + i : start2 + i - size1)];

            if (quiet || ! on.load (std::memory_order_relaxed))
                continue;

            if (turnedAway)
            {
                lockCore->noteTurnedAway();
                continue;
            }

            if (q.ticks > 0)
            {
                const auto waited = juce::Time::highResolutionTicksToSeconds (now - q.ticks) * 1000.0;
                waitSumMs.store (waitSumMs.load (std::memory_order_relaxed) + waited, std::memory_order_relaxed);

                if (waited > waitWorstMs.load (std::memory_order_relaxed))
                    waitWorstMs.store (waited, std::memory_order_relaxed);

                startedHits.fetch_add (1, std::memory_order_relaxed);
            }

            startVoice (q.strength);

            if (startedCount < (int) startedList.size())
                startedList[(size_t) startedCount++] = q.strength;
        }

        fifo.finishedRead (size1 + size2);
    }

    if (quiet)
    {
        for (auto& v : voices)
            v.active = false;

        shaperTail = 0;
        shaper.reset();
        return;
    }

    // The Stomp page's EQ and Punch: none at all while every one is flat, so the kick is what it always was.
    const auto shape = getShape();
    const bool shaping = ! shape.flat();

    if (shaping && (! (shape == shaper.now) || shaperRate != rate))
    {
        shaper.setUp (shape, rate);
        shaperRate = rate;
    }

    if (! shaping && shaperTail > 0)
    {
        shaperTail = 0;
        shaper.reset();
    }

    const bool sounding = std::any_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.active; });

    if (! sounding && shaperTail <= 0)
        return;     // nothing sounding: the outputs are left exactly as they were

    for (int i = 0; i < numSamples; ++i)
    {
        float s = 0.0f;

        for (auto& v : voices)
            if (v.active)
                s += nextSample (v);

        if (shaping)
            s = shaper.run (s);

        if (left != nullptr)    left[i] += s;
        if (right != nullptr)   right[i] += s;
    }

    if (shaping)
    {
        if (sounding)
            shaperTail = (int) (0.15 * rate);       // the filters and Punch ring out for 150 ms after the last kick
        else if ((shaperTail -= numSamples) <= 0)
        {
            shaperTail = 0;
            shaper.reset();
        }
    }
}

//==============================================================================
void KickPad::setSample (std::vector<float> samples, double sampleRate, const juce::String& name)
{
    auto fresh = std::make_shared<Sample>();
    fresh->data = std::move (samples);
    fresh->rate = sampleRate > 0.0 ? sampleRate : 48000.0;

    std::shared_ptr<const Sample> old;

    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        old = std::move (waiting);
        waiting = fresh->data.empty() ? nullptr : std::move (fresh);
        sampleChanged.store (true);
    }

    const juce::ScopedLock sl (lock);
    sampleLabel = name;
}

juce::String KickPad::sampleName() const
{
    const juce::ScopedLock sl (lock);
    return sampleLabel;
}

void KickPad::setPad (const juce::String& deviceName, int padNoteNumber)
{
    const juce::ScopedLock sl (lock);
    device = deviceName;
    note = padNoteNumber;
    learned = deviceName.isNotEmpty();
    foundByName = false;
}

juce::String KickPad::padDevice() const
{
    const juce::ScopedLock sl (lock);
    return device;
}

int KickPad::padNote() const
{
    const juce::ScopedLock sl (lock);
    return note;
}

//==============================================================================
// The board's own pad, by way of the controller.

void KickPad::setBoardThreshold (int height) noexcept
{
    if (const auto v = padmsg::padThreshold (height); boardThreshold.exchange (v) != v)
        boardLevelsToSend.store (true);
}

void KickPad::setBoardFull (int height) noexcept
{
    // Kept as asked for; getBoardFull gives what is used, which a low "Counts from" can push up.
    if (const auto v = juce::jlimit (padmsg::fullMin, padmsg::heightMax, height); boardFull.exchange (v) != v)
        boardLevelsToSend.store (true);
}

int KickPad::getBoardFull() const noexcept
{
    return padmsg::padFull (boardFull.load(), boardThreshold.load());
}

void KickPad::controllerOutputOpened (const juce::String& outputName)
{
    const juce::ScopedLock sl (lock);
    controllerOut = outputName;

    if (outputName.isNotEmpty())
        boardLevelsToSend.store (true);
}

std::vector<juce::MidiMessage> KickPad::takeControllerMessages()
{
    {
        const juce::ScopedLock sl (lock);

        if (controllerOut.isEmpty())
            return {};      // nowhere to send them: they wait for the output to open
    }

    if (! boardLevelsToSend.exchange (false))
        return {};

    const auto threshold = getBoardThreshold(), full = getBoardFull();
    const auto cc = [] (int number, int value) { return juce::MidiMessage::controllerEvent (padmsg::channel, number, value); };

    return { cc (padmsg::ccThresholdHigh, padmsg::padHigh (threshold)), cc (padmsg::ccThresholdLow, padmsg::padLow (threshold)),
             cc (padmsg::ccFullHigh, padmsg::padHigh (full)),           cc (padmsg::ccFullLow, padmsg::padLow (full)),
             cc (padmsg::ccAsk, 1) };
}

juce::String KickPad::controllerHeard() const
{
    const juce::ScopedLock sl (lock);
    return controllerIn;
}

int KickPad::boardHitCount() const
{
    const juce::ScopedLock sl (lock);
    return boardHits;
}

void KickPad::controllerMessage (const juce::String& deviceName, const juce::MidiMessage& m)
{
    // Called with the lock held.
    controllerIn = deviceName;

    if (m.getChannel() != padmsg::channel)
        return;     // the finished board's controller will say much more than this; none of it is the pad's

    if (m.isController())
    {
        const auto value = m.getControllerValue();

        // A height comes as two CCs, the upper part first; it is whole when the lower part lands.
        const auto pair = [&] (int ccHigh, int ccLow, int& part, auto&& whole)
        {
            if (m.getControllerNumber() == ccHigh)
            {
                part = value;
            }
            else if (m.getControllerNumber() == ccLow && part >= 0)
            {
                whole (padmsg::padJoin (part, value));
                part = -1;
            }
        };

        pair (padmsg::ccPeakHigh, padmsg::ccPeakLow, partPeak,                         [this] (int h) { nextPeak = h; });
        pair (padmsg::ccIgnoredHigh, padmsg::ccIgnoredLow, partIgnored,                [this] (int h) { boardIgnored = juce::jmax (boardIgnored, h); });
        pair (padmsg::ccThresholdHigh, padmsg::ccThresholdLow, partHeldThreshold,      [this] (int h) { heldThreshold = h; });
        pair (padmsg::ccFullHigh, padmsg::ccFullLow, partHeldFull,                     [this] (int h) { heldFull = h; });

        if (m.getControllerNumber() == padmsg::ccProgram)
            controllerProgram = value;

        return;
    }

    if (! m.isNoteOn())
        return;

    const auto height = std::exchange (nextPeak, -1);

    if (m.getNoteNumber() != padmsg::note)
    {
        ++otherNotes;
        return;
    }

    learning.store (false);     // the board's pad needs no teaching: a Learn left waiting would only take the next device's note

    if (! boardOn.load())
    {
        ++boardNotPlayed;
        return;
    }

    queueHit (m.getVelocity(), false, deviceName, m.getNoteNumber(), m.getChannel(), height);
}

void KickPad::handleMidi (const juce::String& deviceName, const juce::MidiMessage& m)
{
    if (m.isMidiClock() || m.isActiveSense())
        return;

    const juce::ScopedLock sl (lock);

    if (looksLikeController (deviceName))
    {
        controllerMessage (deviceName, m);
        return;
    }

    if (! m.isNoteOn())
    {
        // Anything else the pad sends is worth knowing about: counted, and each kind named once.
        if (device.isNotEmpty() && deviceName == device)
        {
            if (m.isNoteOff())
            {
                ++noteOffs;
            }
            else
            {
                ++otherMessages;
                const auto kind = MidiMonitor::describe (m);

                if (otherKinds.size() < 8 && ! otherKinds.contains (kind))
                    otherKinds.add (kind);
            }
        }

        return;
    }

    if (learning.exchange (false))
    {
        device = deviceName;
        note = m.getNoteNumber();
        learned = true;
        foundByName = false;
    }
    else if (device.isEmpty() && looksLikeSpdOne (deviceName))
    {
        // Tom's pad, known by its name. Every note it sends counts, so a change of sound on the
        // pad that changes the note shows up in the report instead of going quiet.
        device = deviceName;
        note = -1;
        foundByName = true;
    }

    if (device.isEmpty() || deviceName != device || (note >= 0 && m.getNoteNumber() != note))
    {
        ++otherNotes;
        return;
    }

    queueHit (m.getVelocity(), false, deviceName, m.getNoteNumber(), m.getChannel());
}

void KickPad::screenHit (int strength)
{
    const juce::ScopedLock sl (lock);
    queueHit (strength, true, {}, -1, 0);
}

void KickPad::queueHit (int strength, bool fromScreen, const juce::String&, int noteNumber, int channelNumber, int boardHeight)
{
    const bool fromBoard = boardHeight != notFromBoard;

    // Called with the lock held, so two threads never write to the queue at once.
    strength = juce::jlimit (1, 127, strength);

    const auto nowMs = juce::Time::currentTimeMillis();

    // One stomp can reach the pad twice a few milliseconds apart (Tom's SPD::ONE did it 9 times
    // in 370 hits, 26 Nov 2026). No foot is that fast, so the weaker of such a pair is the
    // bounce: it is counted for the report and not played. A stronger second one is played,
    // and the first fades out under it.
    const auto bounce = ! fromScreen && hits > 0 && nowMs - lastHitMs < doubleHitMs && strength <= lastHitStrength;

    // A much softer hit in the ring of a stomp is the pad ringing or the foot lifting off.
    const auto inRing = ! fromScreen && ! bounce && lastPlayedStrength > 0 && nowMs - lastPlayedMs < ringGuardMs
                          && strength * ringGuardShare < lastPlayedStrength;

    if (bounce)
    {
        ++bounces;
    }
    else if (inRing)
    {
        ++ringSkipped;
    }
    else
    {
        lastPlayedMs = nowMs;
        lastPlayedStrength = strength;

        int start1, size1, start2, size2;
        fifo.prepareToWrite (1, start1, size1, start2, size2);

        if (size1 + size2 > 0)
        {
            queue[(size_t) (size1 > 0 ? start1 : start2)] = { strength, juce::Time::getHighResolutionTicks() };
            fifo.finishedWrite (1);
        }
    }

    Hit hit;
    hit.timeMs = nowMs;
    hit.strength = strength;
    hit.fromScreen = fromScreen;
    hit.fromBoard = fromBoard;
    hit.height = fromBoard ? boardHeight : -1;
    hit.inRing = inRing;

    if (fromBoard)
    {
        ++boardHits;

        if (boardHeight >= 0)
        {
            boardSoftest = boardWithHeight == 0 ? boardHeight : juce::jmin (boardSoftest, boardHeight);
            boardHardest = juce::jmax (boardHardest, boardHeight);
            ++boardWithHeight;
        }
    }

    if (fromScreen)
    {
        ++screenHits;
    }
    else
    {
        if (! fromBoard)        // these two lines of the report are about the SPD::ONE (or a learned pad)
        {
            channel = channelNumber;

            if (const auto name = noteName (noteNumber); notesSeen.size() < 8 && ! notesSeen.contains (name))
                notesSeen.add (name);
        }

        if (hits > 0)
        {
            hit.gapMs = (int) juce::jmin ((juce::int64) 999999, hit.timeMs - lastHitMs);
            closestGapMs = closestGapMs < 0 ? hit.gapMs : juce::jmin (closestGapMs, hit.gapMs);

            if (hit.gapMs < doubleHitMs)
                ++doubles;
        }

        softest = hits == 0 ? strength : juce::jmin (softest, strength);
        hardest = juce::jmax (hardest, strength);
        ++strengthCounts[(size_t) strength];
        ++hits;
        lastHitMs = hit.timeMs;
        lastHitStrength = strength;
    }

    recent.push_back (hit);

    if ((int) recent.size() > maxRecent)
        recent.erase (recent.begin());
}

std::vector<KickPad::Hit> KickPad::recentHits() const
{
    const juce::ScopedLock sl (lock);
    return recent;
}

int KickPad::hitCount() const
{
    const juce::ScopedLock sl (lock);
    return hits;
}

void KickPad::resetCounts()
{
    const juce::ScopedLock sl (lock);
    recent.clear();
    piezoHits = 0;
    piezoSoftestDb = piezoHardestDb = 0.0f;
    boardHits = boardWithHeight = boardSoftest = boardHardest = boardIgnored = boardNotPlayed = 0;
    piezoIgnoredPeak.store (0.0f);

    // Piezo hits already counted on the audio thread but not yet brought over belong to the test before this one.
    if (const auto waiting = piezoFifo.getNumReady(); waiting > 0)
        piezoFifo.finishedRead (waiting);

    hits = screenHits = softest = hardest = doubles = bounces = lastHitStrength = noteOffs = otherMessages = otherNotes = 0;
    ringSkipped = lastPlayedStrength = 0;
    closestGapMs = -1;
    strengthCounts.fill (0);
    otherKinds.clear();
    notesSeen.clear();
    startedHits.store (0);
    waitSumMs.store (0.0);
    waitWorstMs.store (0.0);
}

void KickPad::setBlockInfo (double newBlockMs, double newOutputDelayMs)
{
    const juce::ScopedLock sl (lock);
    blockMs = newBlockMs;
    outputDelayMs = newOutputDelayMs;
}

juce::String KickPad::reportText() const
{
    const juce::ScopedLock sl (lock);
    juce::StringArray lines;

    lines.add ("Kick pad test");
    lines.add ("  Kick pad: " + juce::String (on.load() ? "on" : "OFF")
                 + ". Sound: " + (sampleLabel.isEmpty() ? juce::String ("built-in kick") : "recording \"" + sampleLabel + "\"")
                 + ". Level " + juce::String (level.load(), 2) + ", touch " + juce::String (touch.load(), 2) + ", click " + juce::String (click.load(), 2)
                 + ", pitch " + juce::String (pitch.load(), 0) + " Hz, length " + juce::String (length.load(), 3) + " s, width " + juce::String (width.load(), 2)
                 + (socket.load() >= 0 ? ". Joins socket " + juce::String (socket.load() + 1) + ": the looper hears it there, and with the mixer on the channel on that socket plays it (mixer off: returns "
                                         : juce::String (". Plays straight on returns "))
                 + juce::String (returnPair.load() * 2 + 1) + " and " + juce::String (returnPair.load() * 2 + 2) + (socket.load() >= 0 ? ")." : ", never looped."));

    {
        // The Stomp page (docs/kick-pad.md, "The Stomp page").
        const auto sh = getShape();
        lines.add ("  Stomp page: sound " + juce::String (sampleLabel.isEmpty() ? voiceName (voice.load()) : "(a recording)")
                     + ", preset " + (stompLabel.isEmpty() ? juce::String ("none") : "\"" + stompLabel + "\"")
                     + (sh.flat() ? juce::String (". EQ and Punch flat (no shaping).")
                                  : ". Low " + juce::String (sh.lowDb, 1) + " dB, Mid " + juce::String (sh.midDb, 1) + " dB at " + juce::String (sh.midHz, 0)
                                      + " Hz, High " + juce::String (sh.highDb, 1) + " dB, Punch " + juce::String (sh.punch, 2) + "."));
    }

    if (device.isEmpty())
        lines.add ("  Pad: none seen yet. (The app looks for a MIDI device with SPD-1 in its name; Learn pad takes any other.)");
    else
        lines.add ("  Pad: \"" + device + "\" " + (foundByName ? "(found by its name)" : "(learned)")
                     + (note >= 0 ? ", note " + noteName (note) + " only" : juce::String (", any note"))
                     + (channel > 0 ? ", MIDI channel " + juce::String (channel) : juce::String()) + ".");

    if (const auto ps = piezoSocket.load(); ps >= 0)
    {
        const auto ignoredDb = juce::Decibels::gainToDecibels (piezoIgnoredPeak.load(), -100.0f);
        lines.add ("  Piezo pad: listening on socket " + juce::String (ps + 1) + ". A spike counts as a hit from " + juce::String (piezoThresholdDb.load(), 0)
                     + " dB, and " + juce::String (piezoFullDb.load(), 0) + " dB or more is the hardest hit. The app watches each spike for "
                     + juce::String (piezoScanMs, 0) + " ms before the kick starts, then looks away for " + juce::String (piezoHoldMs, 0) + " ms.");
        lines.add ("  Piezo hits: " + juce::String (piezoHits)
                     + (piezoHits > 0 ? ". Smallest spike counted " + juce::String (piezoSoftestDb, 1) + " dB, tallest " + juce::String (piezoHardestDb, 1) + " dB" : juce::String())
                     + ". Tallest thing ignored (a knock beside the pad, a footswitch, hum): "
                     + (ignoredDb <= -99.0f ? juce::String ("nothing yet") : juce::String (ignoredDb, 1) + " dB") + ".");
    }
    else
    {
        lines.add ("  Piezo pad: off (no socket chosen).");
    }

    {
        const auto asked = "counts from " + juce::String (getBoardThreshold()) + ", hardest at " + juce::String (getBoardFull());
        lines.add ("  Board's pad (a piezo wired to the board's controller): " + juce::String (boardOn.load() ? "on" : "OFF, its hits are counted and not played")
                     + ". The app asks for: " + asked + " (of 4095, what the controller's pin reads).");

        if (controllerIn.isEmpty() && controllerOut.isEmpty())
        {
            lines.add ("  Controller: none seen yet. (The app looks for a MIDI device called Gig Rig Controller.)");
        }
        else
        {
            juce::String line = "  Controller: \"" + (controllerIn.isNotEmpty() ? controllerIn : controllerOut) + "\"";
            line << (controllerIn.isNotEmpty() ? " heard" : " found, nothing heard from it yet");

            if (controllerProgram > 0)
                line << ", program " << controllerProgram;

            if (heldThreshold >= 0 && heldFull >= 0)
                line << ", holds: counts from " << heldThreshold << ", hardest at " << heldFull;

            line << (controllerOut.isNotEmpty() ? ". The app can set its levels." : ". THE APP CANNOT SET ITS LEVELS YET: press Scan again on the Device check tab.");
            lines.add (line);

            if (heldThreshold >= 0 && heldFull >= 0 && (heldThreshold != getBoardThreshold() || heldFull != getBoardFull()))
                lines.add ("  THE CONTROLLER'S LEVELS ARE NOT THE APP'S: press Scan again on the Device check tab, which sends them again.");

            if (controllerProgram == 0 && boardHits > 0 && boardWithHeight == 0)
                lines.add ("  This controller carries the first bench program: its hits play, but it cannot take levels from the app or say how tall a spike was. Load the newest GigRig-Controller-Test.hex.");

            if (controllerProgram > 0 && controllerProgram < padmsg::program)
                lines.add ("  This controller carries an older program (" + juce::String (controllerProgram) + "): a crackle on the wire can count as a stomp. Load the newest test program (teensy-load.sh test).");

            lines.add ("  Board's pad hits: " + juce::String (boardHits)
                         + (boardWithHeight > 0 ? ". Smallest spike counted " + juce::String (boardSoftest) + ", tallest " + juce::String (boardHardest) + " (of 4095)" : juce::String())
                         + ". Tallest knock that did not count (a tap beside the pad, a footswitch): " + (boardIgnored > 0 ? juce::String (boardIgnored) : juce::String ("none told yet"))
                         + (boardNotPlayed > 0 ? ". Not played because the board's pad is off: " + juce::String (boardNotPlayed) : juce::String()) + ".");
        }
    }

    if (hits == 0)
    {
        lines.add ("  Hits from the pad: none yet.");
    }
    else
    {
        int different = 0;

        for (auto c : strengthCounts)
            different += c > 0 ? 1 : 0;

        lines.add ("  Hits from the pad: " + juce::String (hits) + ". Softest strength " + juce::String (softest) + ", hardest " + juce::String (hardest)
                     + " (the scale is 1 to 127). " + juce::String (different) + " different strengths seen.");

        if (softest == hardest && hits >= 5)
            lines.add ("  EVERY HIT HAD THE SAME STRENGTH: the pad is not sending how hard it was hit.");

        juce::String bands = "  How many hits at each strength:";

        for (int band = 0; band < 8; ++band)
        {
            int count = 0;

            for (int s = band * 16; s < band * 16 + 16; ++s)
                count += strengthCounts[(size_t) s];

            bands << "  " << juce::jmax (1, band * 16) << "-" << (band * 16 + 15) << ": " << count;
        }

        lines.add (bands);
        if (! notesSeen.isEmpty())
            lines.add ("  Notes the pad sent: " + notesSeen.joinIntoString (", ") + ".");

        if (closestGapMs >= 0)
            lines.add ("  Closest two hits: " + juce::String (closestGapMs) + " ms apart. Hits under " + juce::String (doubleHitMs)
                         + " ms apart (one stomp counted twice?): " + juce::String (doubles)
                         + ". Of those, not played because they were the weaker of the pair: " + juce::String (bounces) + ".");

        lines.add ("  Not played because they came under " + juce::String (ringGuardMs) + " ms after a stomp more than "
                     + juce::String (ringGuardShare) + " times harder (the pad ringing, the foot lifting off): " + juce::String (ringSkipped)
                     + ". Marked \"ring\" below.");
    }

    if (const auto started = startedHits.load(); started > 0)
        lines.add ("  From a hit arriving to the kick starting: typical " + juce::String (waitSumMs.load() / started, 2) + " ms, longest "
                     + juce::String (waitWorstMs.load(), 2) + " ms"
                     + (blockMs > 0.0 ? " (one block of audio is " + juce::String (blockMs, 2) + " ms; the driver's own delay, in and out together, is "
                                          + juce::String (outputDelayMs, 2) + " ms)" : juce::String()) + ".");

    lines.add ("  Other things the pad sent: " + juce::String (noteOffs) + " note-off, " + juce::String (otherMessages) + " other"
                 + (otherKinds.isEmpty() ? juce::String() : " (" + otherKinds.joinIntoString ("; ") + ")")
                 + ". Notes ignored (another device or another note): " + juce::String (otherNotes) + ".");
    lines.add ("  Hits from the on-screen buttons: " + juce::String (screenHits) + ".");

    if (! recent.empty())
    {
        lines.add ("  The last hits, oldest first (strength, then the time since the hit before):");
        juce::String row = "   ";
        int inRow = 0;

        for (const auto& h : recent)
        {
            row << " " << juce::String (h.strength).paddedLeft (' ', 3)
                << (h.fromPiezo ? " (piezo " + juce::String (h.peakDb, 1) + " dB)" : juce::String())
                << (h.fromBoard ? (h.height >= 0 ? " (board " + juce::String (h.height) + ")" : juce::String (" (board)")) : juce::String())
                << (h.inRing ? " ring" : "")
                << (h.fromScreen ? " (screen)" : h.gapMs >= 0 ? " +" + juce::String (h.gapMs) + "ms" : juce::String (" first")) << "  |";

            if (++inRow == 6)
            {
                lines.add (row);
                row = "   ";
                inRow = 0;
            }
        }

        if (inRow > 0)
            lines.add (row);
    }

    return lines.joinIntoString ("\n") + "\n";
}

} // namespace gigrig
