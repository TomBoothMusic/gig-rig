#include "TuneSession.h"
#include "../LoopReplay.h"
#include "../Soundcheck.h"

#include <cmath>
#include <functional>
#include <numeric>

// Checks for vocal tuning (28 Dec 2026, docs/vocal-tune.md), part `tune`: that the tuning lands a sung note on the key and
// keeps its vibrato, that wherever nothing is moved the file is the raw file to the last sample, that a steady instrument in
// the mic is left alone, that it is the same in one go or piece by piece, that Find key finds a made-up song's key and the
// band's tuning, and, through the page's engine, that Keep never writes the raw file, makes a tuned copy exactly as long
// and in time, that the soundcheck plays the copy only when told to, that Put back gives the raw bytes back, and that the
// player plays the tuned take sample for sample with Tuned / Original and a loop.

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;
    constexpr double twoPi = 6.283185307179586;

    struct SungNote
    {
        double midi = 60.0, seconds = 0.5, centsOff = 0.0, vibratoCents = 0.0;
        double gapAfter = 0.12;
    };

    /** A made-up voice: a pulse-rich tone (harmonics falling 6 dB an octave, a vowel's bump near 700 Hz), its pitch glided
        between notes, each note held off its own pitch and with vibrato. Under it, if asked, a steady quiet tone, as a
        guitar string in the vocal mic. */
    std::vector<float> sing (const std::vector<SungNote>& notes, double rate, double spillMidi = 0.0, double spillDb = -120.0)
    {
        double total = 0.3;
        for (const auto& n : notes) total += n.seconds + n.gapAfter;

        std::vector<float> out ((size_t) (total * rate), 0.0f);
        juce::Random random (11);
        double phase = 0.0, t0 = 0.15;
        const double spill = std::pow (10.0, spillDb / 20.0), spillHz = 440.0 * std::pow (2.0, (spillMidi - 69.0) / 12.0);

        for (const auto& n : notes)
        {
            const auto a = (size_t) (t0 * rate), len = (size_t) (n.seconds * rate);

            for (size_t k = 0; k < len && a + k < out.size(); ++k)
            {
                const double t = (double) k / rate;
                const double cents = n.centsOff + n.vibratoCents * std::sin (twoPi * 5.5 * t) * std::min (1.0, t / 0.15);
                const double hz = 440.0 * std::pow (2.0, (n.midi - 69.0 + cents / 100.0) / 12.0);
                phase += twoPi * hz / rate;
                double v = 0.0;

                for (int h = 1; h * hz < 5000.0; ++h)
                {
                    const double f = h * hz, vowel = 1.0 + 2.0 * std::exp (-std::pow ((f - 700.0) / 250.0, 2.0));
                    v += vowel / h * std::sin (h * phase);
                }

                const double env = std::min ({ 1.0, t / 0.03, (n.seconds - t) / 0.04 });
                out[a + k] = (float) (0.12 * env * v + 0.0005 * (random.nextFloat() * 2.0f - 1.0f));
            }

            t0 += n.seconds + n.gapAfter;
        }

        if (spill > 0.0)
            for (size_t k = 0; k < out.size(); ++k)
                out[k] += (float) (spill * std::sin (twoPi * spillHz * (double) k / rate));

        return out;
    }

    /** The median pitch of each found note, in order, of a take. */
    std::vector<double> centres (const std::vector<float>& take, double rate)
    {
        const auto a = tune::analyse (take.data(), take.size(), rate);
        std::vector<double> c;
        for (const auto& n : a.notes)
            if (n.voice && n.end - n.start > 30)
                c.push_back (n.centre);
        return c;
    }

    /** How far the pitch swings round its note centre inside the middle of each note (cents, RMS). */
    double swing (const std::vector<float>& take, double rate)
    {
        const auto a = tune::analyse (take.data(), take.size(), rate);
        double sum = 0.0;
        int count = 0;
        for (const auto& n : a.notes)
        {
            const int len = n.end - n.start;
            if (! n.voice || len < 60)
                continue;
            for (int f = n.start + len / 4; f < n.end - len / 4; ++f)
                if (a.midi[(size_t) f] > 0.0f)
                {
                    const double d = (a.midi[(size_t) f] - n.centre) * 100.0;
                    sum += d * d;
                    ++count;
                }
        }
        return count > 0 ? std::sqrt (sum / count) : 0.0;
    }

    std::vector<float> tuneWhole (const std::vector<float>& in, double rate, const tune::Settings& s, tune::Analysis* keepAnalysis = nullptr)
    {
        const auto a = tune::analyse (in.data(), in.size(), rate);
        const auto shift = tune::shiftCurve (a, s);
        auto out = in;
        tune::render ({ in.data() }, { out.data() }, a, shift, 0, in.size());
        if (keepAnalysis != nullptr)
            *keepAnalysis = a;
        return out;
    }

    bool writeWav (const juce::File& f, const std::vector<float>& x, double rate)
    {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = f.createOutputStream();
        if (stream == nullptr)
            return false;
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        if (writer == nullptr)
            return false;
        const float* chans[1] { x.data() };
        return writer->writeFromFloatArrays (chans, 1, (int) x.size());
    }

    std::vector<float> readWav (const juce::File& f)
    {
        juce::AudioFormatManager m;
        m.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (m.createReaderFor (f));
        if (r == nullptr)
            return {};
        std::vector<float> x ((size_t) r->lengthInSamples);
        float* d[1] { x.data() };
        r->read (d, 1, 0, (int) x.size());
        return x;
    }

    juce::MemoryBlock bytesOf (const juce::File& f)
    {
        juce::MemoryBlock m;
        f.loadFileAsData (m);
        return m;
    }

    void settle (VocalTuning& vt)
    {
        for (int i = 0; i < 8; ++i)
        {
            vt.runJobs();
            vt.tick (false);
        }
    }
}

void runTuneSelfTest (const Check& check)
{
    const double rate = 48000.0;
    const auto note = [] (double midi, double off, double vib = 0.0, double secs = 0.6) { SungNote n; n.midi = midi; n.centsOff = off; n.vibratoCents = vib; n.seconds = secs; return n; };

    // ---- 1. A flat-and-sharp melody in C major comes out on the notes, its vibrato kept --------------------------------
    {
        const std::vector<SungNote> melody { note (60, 30, 18), note (64, -28, 18), note (67, 32, 18), note (65, -30, 18), note (62, 27, 18), note (60, -31, 18) };
        const auto sung = sing (melody, rate);
        tune::Settings s;       // C major, the three starting stages
        const auto out = tuneWhole (sung, rate, s);

        check (out.size() == sung.size(), "tune: the tuned take is exactly as long as the sung one");

        const auto before = centres (sung, rate), after = centres (out, rate);
        double worstBefore = 0.0, worstAfter = 0.0;
        for (auto c : before) worstBefore = std::max (worstBefore, std::abs (c - std::round (c)) * 100.0);
        for (auto c : after)  worstAfter = std::max (worstAfter, std::abs (c - std::round (c)) * 100.0);
        check (before.size() == melody.size() && after.size() == melody.size(),
               "tune: all six sung notes are found before and after tuning (" + juce::String ((int) before.size()) + ", " + juce::String ((int) after.size()) + ")");
        check (worstBefore > 20.0 && worstAfter < 10.0,
               "tune: notes sung up to 32 cents off land within 10 cents of the key's notes (worst " + juce::String (worstBefore, 1) + " c before, " + juce::String (worstAfter, 1) + " c after)");

        bool sameNotes = before.size() == after.size();
        for (size_t i = 0; sameNotes && i < before.size(); ++i)
            sameNotes = std::round (before[i]) == std::round (after[i]);
        check (sameNotes, "tune: every note is pulled to its OWN nearest note of the key, never a neighbour");

        const double v0 = swing (sung, rate), v1 = swing (out, rate);
        check (v0 > 8.0 && v1 > 0.6 * v0, "tune: the vibrato is kept (" + juce::String (v0, 1) + " c swing sung, " + juce::String (v1, 1) + " c tuned)");

        // The level of the voice is unchanged: PSOLA moves pulses, never the loudness.
        double e0 = 0.0, e1 = 0.0;
        for (size_t k = 0; k < sung.size(); ++k) { e0 += (double) sung[k] * sung[k]; e1 += (double) out[k] * out[k]; }
        check (std::abs (10.0 * std::log10 (e1 / e0)) < 0.5, "tune: the voice's level is the same after tuning (" + juce::String (10.0 * std::log10 (e1 / e0), 2) + " dB)");

        // ---- one piece at a time is the same as all at once ----
        tune::Analysis a;
        tuneWhole (sung, rate, s, &a);
        const auto shift = tune::shiftCurve (a, s);
        auto pieces = sung;
        for (size_t at = 0; at < sung.size(); at += 37000)
            tune::render ({ sung.data() }, { pieces.data() }, a, shift, at, std::min (sung.size(), at + 37000));
        check (pieces == out, "tune: tuned piece by piece, the take is the same to the last sample as tuned in one go");

        // ---- in-key notes, sung in tune, are not moved: the output IS the input ----
        const auto inTune = sing ({ note (60, 0), note (64, 0), note (67, 0) }, rate);
        tune::Settings tight;
        tight.tolCents = 8.0;
        check (tuneWhole (inTune, rate, tight) == inTune, "tune: notes sung in tune within Tol are left exactly as they were, to the last sample");
    }

    // ---- 2. Amount 0 or every stage off changes nothing ------------------------------------------------------------------
    {
        const auto sung = sing ({ note (62, 35, 15), note (66, -25, 15) }, rate);
        tune::Settings zero;
        zero.amount = 0.0;
        check (tuneWhole (sung, rate, zero) == sung, "tune: Amount 0 gives back the raw take, sample for sample");
        tune::Settings off;
        for (auto& st : off.stages) st.on = false;
        check (tuneWhole (sung, rate, off) == sung, "tune: all three stages off gives back the raw take, sample for sample");
    }

    // ---- 3. A note sung near an out-of-key note was meant: it goes to that note, not to the key ---------------------------
    {
        const auto sung = sing ({ note (66, 20, 10, 0.8) }, rate);      // F# (not in C major), 20 cents sharp
        tune::Settings s;
        const auto c = centres (tuneWhole (sung, rate, s), rate);
        check (c.size() == 1 && std::abs (c[0] - 66.0) < 0.1,
               "tune: an F# sung 20 cents sharp in C major is tuned to F#, not pulled a semitone (" + (c.empty() ? juce::String ("none") : juce::String (c[0], 2)) + ")");
    }

    // ---- 3b. A note sung far from any note of the key is left alone (Reach; Tom, 28 Dec 2026) -----------------------------
    {
        const auto sung = sing ({ note (61, 38, 10, 0.8) }, rate);      // 38 cents over C#: 62 cents under D in C major
        tune::Settings s;
        const auto asSung = centres (sung, rate);
        const auto held = centres (tuneWhole (sung, rate, s), rate);
        check (held.size() == 1 && asSung.size() == 1 && std::abs (held[0] - asSung[0]) < 0.03,
               "tune: a note 62 cents from the key's nearest note is left where it was at Reach 60 (" + (held.empty() || asSung.empty() ? juce::String ("none") : juce::String (asSung[0], 2) + " sung, " + juce::String (held[0], 2) + " tuned") + ")");
        s.reachCents = 100.0;
        const auto pulled = centres (tuneWhole (sung, rate, s), rate);
        check (pulled.size() == 1 && pulled[0] > 61.75,
               "tune: with Reach at 100 the same note is pulled toward D (" + (pulled.empty() ? juce::String ("none") : juce::String (pulled[0], 2)) + ")");
        check (tune::Settings::fromText ("tol = 0\n").reachCents == 60.0, "tune: settings saved before Reach read as Reach 60");
    }

    // ---- 4. A steady instrument in the vocal mic is left alone -----------------------------------------------------------
    {
        // Voice notes with long gaps; in the gaps only a steady string, 25 dB under the voice, is heard.
        std::vector<SungNote> m { note (64, 30, 15), note (67, -30, 15) };
        for (auto& n : m) n.gapAfter = 1.2;
        const auto sung = sing (m, rate, 57.3, -38.0);     // a string 30 cents off A3
        tune::Analysis a;
        const auto out = tuneWhole (sung, rate, tune::Settings(), &a);
        size_t changed = 0, inGaps = 0;
        double t0 = 0.15;
        for (const auto& n : m)
        {
            const auto gapFrom = (size_t) ((t0 + n.seconds + 0.25) * rate), gapTo = (size_t) ((t0 + n.seconds + n.gapAfter - 0.25) * rate);
            for (size_t k = gapFrom; k < gapTo && k < out.size(); ++k, ++inGaps)
                changed += out[k] != sung[k] ? 1 : 0;
            t0 += n.seconds + n.gapAfter;
        }
        check (inGaps > 0 && changed == 0, "tune: a steady string under the voice is never tuned: not one sample changed between the sung notes ("
                                            + juce::String ((int) changed) + " of " + juce::String ((int) inGaps) + ")");
    }

    // ---- 5. Find key: a made-up tune in G major, the band 15 cents sharp ----------------------------------------------
    {
        std::vector<SungNote> m;
        for (double n : { 67.0, 71.0, 74.0, 72.0, 71.0, 69.0, 67.0, 66.0, 67.0, 69.0, 71.0, 67.0, 62.0, 67.0 })
            m.push_back (note (n, 15.0, 10.0, 0.45));
        const auto sung = sing (m, rate);
        const auto a = tune::analyse (sung.data(), sung.size(), rate);
        const auto k = tune::findKey (a);
        check (k.key == 7 && k.scale == 0 && std::abs (k.refCents - 15.0) < 6.0,
               "tune: Find key names a G major tune sung 15 cents sharp: " + juce::String (tune::keyNames()[(size_t) k.key]) + " "
                   + juce::String (tune::scaleNames()[(size_t) k.scale]) + ", Ref " + juce::String (k.refCents, 1) + " c");

        // ...and with that Ref nothing sung in tune with the band is moved.
        tune::Settings s;
        s.key = k.key; s.scale = k.scale; s.refCents = 15.0; s.tolCents = 6.0;
        check (tuneWhole (sung, rate, s) == sung, "tune: with the band's own Ref, a singer in tune with the band is left exactly as sung");
    }

    // ---- 6. The settings' words round trip ---------------------------------------------------------------------------------
    {
        tune::Settings s;
        s.key = 10; s.scale = 1; s.refCents = -12.5; s.amount = 70.0; s.speed = 150.0; s.tolCents = 4.0; s.gateDb = -48.0;
        s.stages[1].on = false; s.stages[2].speedMs = 90.0; s.stages[2].amount = 60.0;
        const auto back = tune::Settings::fromText (s.toText());
        check (back.toText() == s.toText() && back.key == 10 && back.scale == 1 && ! back.stages[1].on && back.gateDb == -48.0,
               "tune: the settings read back exactly as saved");
        check (tune::Settings::fromText ("amount = 900\nspeed = -3\nkey = H\n").amount == 100.0, "tune: a value out of range in the file is held to its range");
    }

    // ---- 7. The page's engine: a recording folder, Keep, the soundcheck, Put back, the player ---------------------------
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("gigrig-tune-test-" + juce::String (juce::Random::getSystemRandom().nextInt (1000000)));
        const auto rec = root.getChildFile ("2026-12-28 Test night");
        rec.createDirectory();

        // two short songs, each with the notes that tell its key, sung as a singer does: most notes near, a few well off
        std::vector<SungNote> first { note (60, 30, 15), note (64, -5, 15), note (67, 8, 15), note (65, -30, 15), note (62, 3, 15), note (71, 28, 15), note (60, -6, 15), note (67, 0, 15) },
                              second { note (62, 30, 15), note (66, -5, 15), note (69, 8, 15), note (67, -30, 15), note (64, 3, 15), note (61, 28, 15), note (62, -6, 15), note (69, 0, 15) };
        auto take = sing (first, rate);
        const auto songTwoAt = take.size();
        const auto more = sing (second, rate);
        take.insert (take.end(), more.begin(), more.end());

        const juce::String rawName = "01 Vocal (raw for soundcheck).wav", otherName = "02 Acoustic (raw for soundcheck).wav";
        check (writeWav (rec.getChildFile (rawName), take, rate) && writeWav (rec.getChildFile (otherName), std::vector<float> (take.size(), 0.01f), rate),
               "tune: the test recording's files were written");
        rec.getChildFile ("About this recording.txt").replaceWithText ("soundcheck: " + rawName + " = socket 6\nsoundcheck: " + otherName + " = socket 7\n");
        rec.getChildFile (LoopReplay::fileName).replaceWithText (LoopReplay::headerText (rate, "Song A", false, {}, -1.0f)
                                                                + juce::String ((juce::int64) songTwoAt) + ": song = Song B\n");

        const auto rawBefore = bytesOf (rec.getChildFile (rawName));   // never to change

        VocalTuning vt;
        vt.withoutThread();
        vt.prepare (rate);

        check (vt.open (rec, "../" + rawName).isNotEmpty() && vt.open (rec, "Not there.wav").isNotEmpty(), "tune: only a raw file the recording names can be opened");
        check (vt.open (rec, rawName).isEmpty(), "tune: the vocal's raw file opens");
        settle (vt);
        check (vt.open (rec, "Not there.wav").isNotEmpty() && vt.isOpen() && vt.status().ready, "tune: a file that cannot be opened leaves the open vocal as it was");
        auto st = vt.status();
        check (st.songs.size() == 2 && st.songs[0].name == "Song A" && st.songs[1].name == "Song B"
                   && std::abs (st.songs[1].from - (double) songTwoAt / rate) < 0.001,
               "tune: the recording's two songs are found where they were loaded");
        check (st.ready && st.notes >= 3 && st.settings.key == 0 && st.settings.scale == 0,
               "tune: the first song's pitch is known and Find key set C major by itself (" + juce::String (st.notes) + " notes, key " + juce::String (st.settings.key) + ")");
        check (st.offBefore > 10.0 && st.offAfter < st.offBefore * 0.5,
               "tune: the page's figures say how far off the notes were and are (" + juce::String (st.offBefore, 1) + " c sung, " + juce::String (st.offAfter, 1) + " c tuned)");

        std::vector<float> sungLine, tunedLine;
        std::vector<bool> held;
        check (vt.lines (0.0, st.songSeconds, 200, sungLine, tunedLine, held)
                   && std::count_if (sungLine.begin(), sungLine.end(), [] (float v) { return v > 0.0f; }) > 50,
               "tune: the picture has the sung and the tuned pitch");

        // ---- the player plays the tuned take, alone ----
        check (! vt.sounding(), "tune: nothing plays until Play is pressed");
        check (vt.play (0.0).isEmpty() && vt.sounding(), "tune: Play starts the vocal");
        std::vector<float> l (480), r (480), heard;
        for (int b = 0; b < 40; ++b)
        {
            std::fill (l.begin(), l.end(), 0.0f);
            std::fill (r.begin(), r.end(), 0.0f);
            vt.addTo (l.data(), r.data(), 480);
            heard.insert (heard.end(), l.begin(), l.end());
        }
        const auto rawAll = readWav (rec.getChildFile (rawName));      // the take as the file holds it, to the 24-bit step
        const auto tunedFirst = tuneWhole (std::vector<float> (rawAll.begin(), rawAll.begin() + (long) songTwoAt), rate, vt.status().settings);
        bool same = l == r;
        for (size_t k = 600; same && k < heard.size(); ++k)       // after the 10 ms fade in
            same = std::abs (heard[k] - tunedFirst[k]) < 1.0e-6f;
        check (same, "tune: the player plays the tuned song sample for sample, the same on OUT 1 and OUT 2");

        vt.setOriginal (true);
        heard.clear();
        for (int b = 0; b < 10; ++b)
        {
            std::fill (l.begin(), l.end(), 0.0f);
            vt.addTo (l.data(), nullptr, 480);
            heard.insert (heard.end(), l.begin(), l.end());
        }
        const auto at0 = (size_t) (40 * 480);
        same = true;
        for (size_t k = 1000; same && k < heard.size(); ++k)     // after the 20 ms crossfade
            same = std::abs (heard[k] - rawAll[at0 + k]) < 1.0e-6f;
        check (same, "tune: Original plays the raw song, after a 20 ms crossfade");
        vt.setOriginal (false);

        vt.setLoop (1.0, 1.5);
        double lowest = 9.0, highest = 0.0;
        for (int b = 0; b < 200; ++b)
        {
            std::fill (l.begin(), l.end(), 0.0f);
            vt.addTo (l.data(), nullptr, 480);
            lowest = std::min (lowest, vt.positionSeconds());
            highest = std::max (highest, vt.positionSeconds());
        }
        check (lowest >= 1.0 && highest <= 1.5 + 0.011, "tune: a loop plays round and round inside its phrase (" + juce::String (lowest, 3) + " to " + juce::String (highest, 3) + " s)");
        vt.setLoop (0.0, 0.0);

        vt.stop();
        for (int b = 0; b < 4; ++b)
            vt.addTo (l.data(), nullptr, 480);
        check (! vt.sounding(), "tune: Stop fades out and stops");

        vt.play (0.0);
        vt.tick (true);
        for (int b = 0; b < 4; ++b)
            vt.addTo (l.data(), nullptr, 480);
        check (! vt.sounding(), "tune: a recording or a soundcheck starting stops the player");

        // ---- Keep: a tuned copy, the raw file untouched ----
        check (vt.keep().isEmpty(), "tune: Keep is taken");
        settle (vt);
        const auto rawFile = rec.getChildFile (rawName), tunedFile = rec.getChildFile (VocalTuning::tunedNameFor (rawName));
        check (bytesOf (rawFile) == rawBefore, "tune: Keep never writes the raw file: it is byte for byte as recorded");
        check (tunedFile.existsAsFile() && tunedFile.getSize() == rawFile.getSize(), "tune: the tuned copy is there and exactly as long as the raw file");

        const auto tunedAll = readWav (tunedFile);
        size_t movedFirst = 0, movedSecond = 0;
        for (size_t k = 0; k < tunedAll.size() && k < rawAll.size(); ++k)
            (k < songTwoAt ? movedFirst : movedSecond) += tunedAll[k] != rawAll[k] ? 1 : 0;
        check (movedFirst > 0 && movedSecond == 0, "tune: only the kept song is tuned in the copy; the next song is the raw file to the last sample");

        bool matches = true;
        for (size_t k = 0; matches && k < songTwoAt; ++k)
            matches = std::abs (tunedAll[k] - tunedFirst[k]) <= 1.0f / 8388608.0f;
        check (matches, "tune: the kept song in the file is what was heard, to the 24-bit step, in time with every other file");

        const auto c = centres (std::vector<float> (tunedAll.begin(), tunedAll.begin() + (long) songTwoAt), rate);
        double worst = 0.0;
        const double band = vt.status().settings.refCents / 100.0;         // the band's tuning Find key set
        for (auto x : c) worst = std::max (worst, std::abs (x - band - std::round (x - band)) * 100.0);
        check (c.size() == 8 && worst < 10.0, "tune: the eight notes in the tuned file are on the key (" + juce::String ((int) c.size()) + " found, worst " + juce::String (worst, 1) + " c)");

        // ---- the soundcheck plays the copy, and only when told to ----
        auto playsTuned = [&]
        {
            for (const auto& s : Soundcheck::sourcesIn (rec))
                if (s.socket == 5)
                    return s.file == tunedFile;
            return false;
        };
        const auto sources = Soundcheck::sourcesIn (rec);
        check (sources.size() == 2 && playsTuned() && sources[1].file.getFileName() == otherName,
               "tune: after the first Keep the soundcheck plays the tuned vocal in socket 6 and the acoustic's raw file as before");
        check (vt.status().useTuned && vt.status().songs[0].kept, "tune: the list says the song is kept and the tuned file is in use");
        check (vt.setUse (false).isEmpty() && ! playsTuned(), "tune: Use raw puts the raw vocal back in the soundcheck");
        check (vt.setUse (true).isEmpty() && playsTuned(), "tune: Use tuned plays the copy again");
        check (VocalTuning::vocalsIn (rec).size() == 2 && VocalTuning::vocalsIn (rec)[0].file == rawName, "tune: the page lists the raw files, never the copy");

        // The list survives the page closing: opened again, the song is kept with its settings.
        auto changed = vt.status().settings;
        changed.amount = 80.0;
        vt.setSettings (changed);
        settle (vt);
        vt.close();
        check (! vt.isOpen() && ! vt.sounding(), "tune: closed, nothing is open or playing");
        vt.open (rec, rawName);
        settle (vt);
        st = vt.status();
        check (st.songs[0].kept && st.settings.amount == 80.0 && st.useTuned, "tune: opened again, the song is kept, with its own settings, and the copy in use");

        // A file one byte different from the raw file in length is never played.
        {
            const auto saved = bytesOf (tunedFile);
            tunedFile.appendData ("x", 1);
            check (! playsTuned(), "tune: a tuned copy not exactly as long as the raw file is never played");
            tunedFile.replaceWithData (saved.getData(), saved.getSize());
        }

        // ---- Put back: the copy's song is the raw bytes again ----
        check (vt.putBack().isEmpty(), "tune: Put back is taken");
        settle (vt);
        check (bytesOf (tunedFile) == rawBefore, "tune: Put back makes the copy byte for byte the raw file again");
        check (! vt.status().songs[0].kept, "tune: the list says the song is no longer kept");
        check (bytesOf (rawFile) == rawBefore, "tune: the raw file is still byte for byte as recorded");

        // ---- the second song has its own key ----
        check (vt.pickSong (1).isEmpty(), "tune: the second song is picked");
        settle (vt);
        st = vt.status();
        check (st.ready && st.song == 1 && (st.settings.key == 2 || st.settings.key == 7) && st.settings.scale == 0,
               "tune: the second song finds its own key (" + juce::String (tune::keyNames()[(size_t) st.settings.key]) + " " + juce::String (tune::scaleNames()[(size_t) st.settings.scale]) + ")");

        // ---- the report ----
        check (vt.reportText().startsWith ("Tune vocal: 2026-12-28 Test night, " + rawName), "tune: the report names the recording and the file: " + vt.reportText());

        vt.close();
        root.deleteRecursively();
    }
}

} // namespace gigrig
