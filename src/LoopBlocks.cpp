#include "LoopBlocks.h"
#include "RtWatch.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace gigrig
{

namespace
{
    juce::int64 wrapTo (juce::int64 v, juce::int64 length) noexcept
    {
        if (length <= 0)
            return 0;

        v %= length;
        return v < 0 ? v + length : v;
    }

    juce::int64 numberAfter (const juce::String& line, const char* word)
    {
        const auto at = line.indexOf (juce::String (word) + " ");
        return at < 0 ? 0 : line.substring (at + (int) std::strlen (word) + 1).trimStart().upToFirstOccurrenceOf (",", false, false).trim().getLargeIntValue();
    }

    juce::String lineFor (const LoopBlocks::Block& b)
    {
        juce::StringArray s;

        for (int k = 0; k < 32; ++k)
            if ((b.sockets & (1u << k)) != 0)
                s.add (juce::String (k + 1));

        // "loop = track 1, overdub, from 123456, to 234567, anchor 120000, length 96000, bass 0, bar 24000, sockets 7 8"
        return "loop = track " + juce::String (b.track + 1) + ", " + (b.overdub ? "overdub" : "first") + ", from " + juce::String (b.from)
                 + ", to " + juce::String (b.to) + ", anchor " + juce::String (b.anchor) + ", length " + juce::String (b.length)
                 + ", bass " + juce::String (b.bass ? 1 : 0) + ", bar " + juce::String (b.bar) + ", sockets " + s.joinIntoString (" ") + "\n";
    }

    constexpr const char* header = "# Where each loop and each overdub of this recording was played, so it can be played round again from the raw files.\n"
                                   "# Written by the rig. Times are samples from the start of the recording.\n";
}

//==============================================================================
std::vector<LoopBlocks::Block> LoopBlocks::read (const juce::File& recordingFolder)
{
    std::vector<Block> found;
    double rate = 0.0;
    std::array<int, 64> layers {};

    for (const auto& raw : juce::StringArray::fromLines (recordingFolder.getChildFile (fileName).loadFileAsString()))
    {
        const auto line = raw.trim();

        if (line.startsWith ("rate ="))
        {
            rate = line.fromFirstOccurrenceOf ("=", false, false).trim().getDoubleValue();
            continue;
        }

        if (! line.startsWith ("loop =") || rate <= 0.0)
            continue;

        Block b;
        b.id = (int) found.size();
        b.track = (int) numberAfter (line, "track") - 1;
        b.overdub = line.contains (", overdub,");
        b.from = numberAfter (line, "from");
        b.to = numberAfter (line, "to");
        b.anchor = numberAfter (line, "anchor");
        b.length = numberAfter (line, "length");
        b.bass = numberAfter (line, "bass") != 0;
        b.bar = numberAfter (line, "bar");
        b.rate = rate;

        juce::StringArray s;
        s.addTokens (line.fromLastOccurrenceOf ("sockets", false, false), " ", "");

        for (const auto& word : s)
            if (const int k = word.getIntValue(); k >= 1 && k <= 32)
                b.sockets |= 1u << (k - 1);

        if (b.track < 0 || b.track >= (int) layers.size() || b.length <= 0 || b.to <= b.from)
            continue;

        b.layer = b.overdub ? ++layers[(size_t) b.track] : (layers[(size_t) b.track] = 1);
        b.layer = juce::jmax (b.overdub ? 2 : 1, b.layer);
        found.push_back (b);
    }

    return found;
}

LoopBlocks::Block LoopBlocks::atRate (Block b, double newRate)
{
    if (b.rate <= 0.0 || newRate <= 0.0 || std::abs (b.rate - newRate) < 0.5)
        return b;

    const double k = newRate / b.rate;
    const auto moved = [k] (juce::int64 v) { return (juce::int64) std::llround ((double) v * k); };
    b.from = moved (b.from);
    b.to = moved (b.to);
    b.anchor = moved (b.anchor);
    b.length = moved (b.length);
    b.bar = moved (b.bar);
    b.rate = newRate;
    return b;
}

bool LoopBlocks::note (const juce::File& recordingFolder, double rate, const Looper::SpanNote& n, bool bass)
{
    if (n.moved)
        return noteMove (recordingFolder, rate, n);

    if (! recordingFolder.isDirectory() || rate <= 0.0 || n.length <= 0 || n.to <= n.from || n.from < 0)
        return false;

    // A touch of an overdub (a press and at once another) is no loop to mix to.
    if ((double) (n.to - n.from) < 0.25 * rate)
        return false;

    const auto file = recordingFolder.getChildFile (fileName);
    const auto have = read (recordingFolder);
    const double theirRate = have.empty() ? rate : have.front().rate;
    const double k = theirRate / rate;

    Block b;
    b.track = n.track;
    b.overdub = n.overdub;
    b.bass = bass;
    b.sockets = n.sockets;
    b.from = (juce::int64) std::llround ((double) n.from * k);
    b.to = (juce::int64) std::llround ((double) n.to * k);
    b.anchor = (juce::int64) std::llround ((double) n.anchor * k);
    b.length = (juce::int64) std::llround ((double) n.length * k);
    b.bar = (juce::int64) std::llround ((double) n.bar * k);
    b.rate = theirRate;

    for (const auto& h : have)
        if (h.track == b.track && h.overdub == b.overdub && std::abs ((double) (h.from - b.from)) < 0.05 * theirRate)
            return false;

    if (! file.existsAsFile())
        file.replaceWithText (juce::String (header) + "rate = " + juce::String (theirRate, 1) + "\n");

    return file.appendText (lineFor (b));
}

bool LoopBlocks::noteMove (const juce::File& recordingFolder, double rate, const Looper::SpanNote& n)
{
    if (! recordingFolder.isDirectory() || rate <= 0.0 || n.length <= 0 || n.from < 0)
        return false;

    const auto file = recordingFolder.getChildFile (fileName);
    const auto have = read (recordingFolder);

    if (have.empty())
        return false;           // no loop of this recording to move

    const double theirRate = have.front().rate;
    const double k = theirRate / rate;
    const auto at = [k] (juce::int64 v) { return juce::String ((juce::int64) std::llround ((double) v * k)); };

    // A recording played back as a soundcheck makes the same moves again: noted once only, or a loop would be moved twice.
    const auto when = (juce::int64) std::llround ((double) n.from * k), length = (juce::int64) std::llround ((double) n.length * k);

    for (const auto& raw : juce::StringArray::fromLines (file.loadFileAsString()))
        if (const auto line = raw.trim(); line.startsWith ("moved =") && (int) numberAfter (line, "track") - 1 == n.track
              && std::abs (numberAfter (line, "length") - length) <= 1 && std::abs ((double) (numberAfter (line, "at") - when)) < 0.05 * theirRate)
            return false;

    // "moved = track 1, at 345678, before 120000, after 130000, length 96000"
    return file.appendText ("moved = track " + juce::String (n.track + 1) + ", at " + at (n.from) + ", before " + at (n.before)
                              + ", after " + at (n.anchor) + ", length " + at (n.length) + "\n");
}

juce::int64 LoopBlocks::anchorAt (const juce::File& recordingFolder, const Block& b, juce::int64 when)
{
    double rate = 0.0;
    auto anchor = b.anchor;

    for (const auto& raw : juce::StringArray::fromLines (recordingFolder.getChildFile (fileName).loadFileAsString()))
    {
        const auto line = raw.trim();

        if (line.startsWith ("rate ="))
            rate = line.fromFirstOccurrenceOf ("=", false, false).trim().getDoubleValue();

        if (! line.startsWith ("moved =") || rate <= 0.0 || b.rate <= 0.0 || b.length <= 0)
            continue;

        const double k = b.rate / rate;
        const auto scaled = [k, &line] (const char* word) { return (juce::int64) std::llround ((double) numberAfter (line, word) * k); };
        const auto moveAt = scaled ("at");

        if ((int) numberAfter (line, "track") - 1 != b.track || std::abs (scaled ("length") - b.length) > 1 || moveAt <= b.from || moveAt > when)
            continue;

        anchor += scaled ("after") - scaled ("before");
    }

    return anchor;
}

juce::uint32 LoopBlocks::heardIn (const juce::File& recordingFolder, const Block& b)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::array<float, 32> peaks {};
    float loudest = 0.0f;

    for (const auto& s : Soundcheck::sourcesIn (recordingFolder))
    {
        if (s.socket < 0 || s.socket >= 32 || (b.sockets & (1u << s.socket)) == 0)
            continue;

        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (s.file));

        if (r == nullptr)
            continue;

        const auto from = juce::jlimit<juce::int64> (0, r->lengthInSamples, (juce::int64) std::llround ((double) b.from * r->sampleRate / b.rate));
        const auto to = juce::jlimit<juce::int64> (from, r->lengthInSamples, (juce::int64) std::llround ((double) b.to * r->sampleRate / b.rate));
        juce::AudioBuffer<float> buf (1, 1 << 16);

        // Every fourth stretch is enough to say whether anything was played.
        for (auto at = from; at < to; at += buf.getNumSamples() * 4)
        {
            const int n = (int) juce::jmin<juce::int64> (to - at, buf.getNumSamples());
            r->read (&buf, 0, n, at, true, false);
            peaks[(size_t) s.socket] = juce::jmax (peaks[(size_t) s.socket], buf.getMagnitude (0, 0, n));
        }

        loudest = juce::jmax (loudest, peaks[(size_t) s.socket]);
    }

    juce::uint32 mask = 0;

    for (int k = 0; k < 32; ++k)
        if (peaks[(size_t) k] > 0.003f && peaks[(size_t) k] > loudest * 0.03f)       // over -50 dB, and within 30 dB of the loudest
            mask |= 1u << k;

    return mask;
}

void LoopBlocks::sectionOf (const Block& b, juce::int64& from, juce::int64& length)
{
    if (! b.overdub || b.length <= 0)
    {
        from = b.anchor;
        length = b.length;
        return;
    }

    const auto first = (juce::int64) std::floor ((double) (b.from - b.anchor) / (double) b.length);
    const auto last = (juce::int64) std::ceil ((double) (b.to - b.anchor) / (double) b.length);
    from = b.anchor + first * b.length;
    length = juce::jmax<juce::int64> (1, last - first) * b.length;
}

//==============================================================================
void LoopBlocks::prepare (double sampleRate, int maxBlock)
{
    stop();
    rate = sampleRate;
    block = maxBlock;

    // The sound thread's buffers are made once here and never swapped while a set plays: a block that took its
    // pointers just before a new section came in may still be reading them (bug check, 30 Dec 2026).
    out.assign ((size_t) Soundcheck::maxInputs, std::vector<float> ((size_t) juce::jmax (1, block), 0.0f));
    bassBuf.assign ((size_t) juce::jmax (1, block), 0.0f);

    if (formats.getNumKnownFormats() == 0)
        formats.registerBasicFormats();
}

double LoopBlocks::positionSeconds() const noexcept
{
    if (rate <= 0.0 || length <= 0)
        return 0.0;

    return (double) (from + played.load (std::memory_order_relaxed) % length) / rate;
}

namespace
{
    /** Windowed sinc at 256 places between two samples (a straight line between the places), 24 samples to each side.
        Half way between two samples, all a 48 kHz file needs on a 96 kHz rig, is one of the places. */
    struct SincTable
    {
        static constexpr int half = 24, taps = half * 2, places = 256;
        std::vector<float> t;

        explicit SincTable (double cutoff) : t ((size_t) (taps * (places + 1)))
        {
            constexpr double pi = 3.14159265358979323846;

            for (int p = 0; p <= places; ++p)
            {
                double sum = 0.0;
                std::array<double, (size_t) taps> w {};

                for (int k = 0; k < taps; ++k)
                {
                    const double x = (double) (k - half + 1) - (double) p / places, u = x / (double) half;
                    const double window = std::abs (u) >= 1.0 ? 0.0 : 0.42 + 0.5 * std::cos (pi * u) + 0.08 * std::cos (2.0 * pi * u);
                    w[(size_t) k] = window * (std::abs (x) < 1.0e-9 ? cutoff : std::sin (pi * cutoff * x) / (pi * x));
                    sum += w[(size_t) k];
                }

                for (int k = 0; k < taps; ++k)
                    t[(size_t) (p * taps + k)] = (float) (w[(size_t) k] / sum);
            }
        }
    };
}

std::vector<float> LoopBlocks::stretchOf (juce::AudioFormatReader& reader, double wantedRate, juce::int64 start, juce::int64 count)
{
    // At the file's own rate, with silence where it runs off either end.
    const auto plain = [&reader] (juce::int64 at0, juce::int64 n)
    {
        std::vector<float> v ((size_t) juce::jmax<juce::int64> (0, n), 0.0f);
        const auto a = juce::jlimit<juce::int64> (0, reader.lengthInSamples, at0), z = juce::jlimit<juce::int64> (0, reader.lengthInSamples, at0 + n);

        if (z > a)
        {
            juce::AudioBuffer<float> buf (1, (int) juce::jmin<juce::int64> (z - a, 1 << 20));

            for (auto at = a; at < z;)
            {
                const int now = (int) juce::jmin<juce::int64> (z - at, buf.getNumSamples());
                reader.read (&buf, 0, now, at, true, false);
                std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + now, v.begin() + (at - at0));
                at += now;
            }
        }

        return v;
    };

    if (count <= 0 || std::abs (reader.sampleRate - wantedRate) < 0.5)
        return plain (start, count);

    const double step = reader.sampleRate / wantedRate;
    const auto first = (juce::int64) std::floor ((double) start * step) - SincTable::half;
    const auto raw = plain (first, (juce::int64) std::ceil ((double) count * step) + SincTable::taps + 4);
    std::vector<float> v ((size_t) count, 0.0f);

    if (std::all_of (raw.begin(), raw.end(), [] (float s) { return s == 0.0f; }))
        return v;

    const SincTable table (juce::jmin (1.0, 1.0 / step));
    const bool up = step <= 1.0;

    for (juce::int64 i = 0; i < count; ++i)
    {
        const double at = (double) (start + i) * step - (double) first;
        const auto whole = (juce::int64) std::floor (at + 1.0e-7);
        const double part = juce::jmax (0.0, at - (double) whole) * SincTable::places;
        const int place = juce::jmin (SincTable::places - 1, (int) (part + 1.0e-4));

        if (up && part < 1.0e-3)        // on a sample of the file: that sample
        {
            v[(size_t) i] = raw[(size_t) whole];
            continue;
        }

        const float between = (float) juce::jmax (0.0, part - place);
        const float* x = raw.data() + whole - SincTable::half + 1;
        const float* a = table.t.data() + place * SincTable::taps;
        const float* b = a + SincTable::taps;
        std::array<float, 4> sum {};

        for (int k = 0; k < SincTable::taps; k += 4)
            for (int l = 0; l < 4; ++l)
                sum[(size_t) l] += x[k + l] * (a[k + l] + (b[k + l] - a[k + l]) * between);

        v[(size_t) i] = sum[0] + sum[1] + sum[2] + sum[3];
    }

    return v;
}

LoopBlocks::Data LoopBlocks::pieceFor (juce::AudioFormatReader& reader, const Block* b, int socket, juce::int64 sectionFrom, juce::int64 sectionLength)
{
    const auto key = ((juce::int64) (b != nullptr ? b->id + 1 : 0) << 8) | (juce::int64) socket;

    if (const auto it = cache.find (key); it != cache.end())
        return used[key] = it->second;

    const auto fade = (juce::int64) (0.005 * rate);
    const auto stretch = [&] (juce::int64 start, juce::int64 count) { return stretchOf (reader, rate, start, count); };

    auto made = std::make_shared<std::vector<float>>();

    if (b == nullptr || ! b->overdub)
    {
        // A stretch played straight: the section itself, or a loop's first recording. Its last few milliseconds are
        // blended into what came just before it began, as the looper does, so the turn is seamless.
        const auto start = b != nullptr ? b->anchor : sectionFrom;
        const auto count = b != nullptr ? b->length : sectionLength;
        *made = stretch (start, count);

        if (count > fade * 4)
        {
            const auto pre = stretch (start - fade, fade);

            for (juce::int64 i = 0; i < fade; ++i)
            {
                const float a = ((float) i + 0.5f) / (float) fade;
                auto& s = (*made)[(size_t) (count - fade + i)];
                s = s * (1.0f - a) + pre[(size_t) i] * a;
            }
        }
    }
    else
    {
        // An overdub: what was played while it was open, laid round the loop, with a short fade at each end.
        made->assign ((size_t) b->length, 0.0f);
        const auto dubbed = stretch (b->from, b->to - b->from + fade);
        auto index = wrapTo (b->from - b->anchor, b->length);

        for (juce::int64 i = 0; i < (juce::int64) dubbed.size(); ++i)
        {
            float gate = juce::jmin (1.0f, (float) i / (float) juce::jmax<juce::int64> (1, fade));

            if (i >= b->to - b->from)
                gate *= juce::jmax (0.0f, 1.0f - (float) (i - (b->to - b->from)) / (float) juce::jmax<juce::int64> (1, fade));

            (*made)[(size_t) index] += dubbed[(size_t) i] * gate;

            if (++index >= b->length)
                index = 0;
        }
    }

    cache[key] = used[key] = made;
    return made;
}

juce::String LoopBlocks::start (const juce::File& recordingFolder, juce::int64 sectionFrom, juce::int64 sectionLength,
                                const std::vector<Block>& under, const Plan& plan)
{
    if (rate <= 0.0 || block <= 0)
        return "No audio device is open, so there is nothing to play the loop through.";

    const auto sources = Soundcheck::sourcesIn (recordingFolder);

    if (sources.empty())
        return "This recording has no raw files, so its loops cannot be looped here.";

    if (sectionLength <= 0 || sectionFrom < 0)
        return "There is nothing to loop there.";

    if ((double) sectionLength > longestSection * rate)
        return "That is longer than " + juce::String ((int) (longestSection / 60.0)) + " minutes. Pick a shorter stretch.";

    const bool same = playing.load() && recordingFolder == folder && sectionFrom == from && sectionLength == length;

    // Another section of the same recording keeps the loops under it as they were read; nothing else is kept.
    if (recordingFolder != folder)
        cache.clear();
    else if (! same)
        for (auto it = cache.begin(); it != cache.end();)
            it = (it->first >> 8) == 0 ? cache.erase (it) : std::next (it);

    used.clear();
    std::vector<std::unique_ptr<juce::AudioFormatReader>> readers;
    juce::int64 shortest = 0;

    for (const auto& s : sources)
    {
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (s.file));

        if (r == nullptr || r->lengthInSamples <= 0)
            return "The file \"" + s.file.getFileName() + "\" cannot be read.";

        const auto frames = (juce::int64) std::floor ((double) r->lengthInSamples * rate / juce::jmax (1.0, r->sampleRate));      // at the rig's rate
        shortest = readers.empty() ? frames : juce::jmin (shortest, frames);
        readers.push_back (std::move (r));
    }

    if (sectionFrom >= shortest)
        return "That is past the end of the recording.";

    auto next = std::make_unique<Set>();
    int basses = 0;

    // The section: every raw file, into its own socket.
    for (size_t i = 0; i < sources.size(); ++i)
    {
        Piece p;
        p.data = pieceFor (*readers[i], nullptr, sources[i].socket, sectionFrom, sectionLength);
        p.length = sectionLength;
        p.anchor = sectionFrom;
        p.target = sources[i].socket;
        p.section = true;
        p.key = sources[i].socket;
        next->pieces.push_back (std::move (p));
    }

    // The loops under it. While a loop was being played on the night it is in the raw files already, so a loop played
    // inside the section, even in part, is heard only from where it was finished on (Tom, 30 Dec 2026: no longer left
    // out); one finished only after the section is all in it already.
    for (const auto& b : under)
    {
        if (b.length <= 0 || std::abs (b.rate - rate) > 0.5 || b.to >= sectionFrom + sectionLength)
            continue;

        const auto soundsFrom = juce::jlimit<juce::int64> (0, sectionLength, b.to - sectionFrom);

        // Played while the BASS switch was on, on a track that listens to the bass chain: it goes to that chain's input.
        const bool toBass = b.bass && plan.bassChain >= 0 && plan.bassSocket >= 0
                              && (plan.bassHeard < 0 || plan.bassHeard >= 32 || (b.sockets & (1u << plan.bassHeard)) != 0);

        for (size_t i = 0; i < sources.size(); ++i)
        {
            const int socket = sources[i].socket;
            const auto bit = socket < 32 ? 1u << socket : 0u;
            int target = -2;

            if (toBass && socket == plan.bassSocket)                                target = -1;
            else if ((b.sockets & bit) != 0 && ! (toBass && (plan.guitarSockets & bit) != 0)) target = socket;

            if (target == -2)
                continue;

            Piece p;
            p.data = pieceFor (*readers[i], &b, socket, sectionFrom, sectionLength);

            // A socket nothing was played into during the loop adds nothing: left out.
            float peak = 0.0f;
            for (const float v : *p.data)
                peak = juce::jmax (peak, std::abs (v));

            if (peak < 1.0e-5f)
                continue;

            p.length = b.length;
            p.anchor = anchorAt (recordingFolder, b, sectionFrom);      // where the looper had it by then (loops stopped and started)
            p.target = target;
            p.soundsFrom = soundsFrom;
            p.key = ((juce::int64) (b.id + 1) << 16) | ((juce::int64) (target + 1) << 8) | (juce::int64) socket;
            basses += target < 0 ? 1 : 0;
            next->pieces.push_back (std::move (p));
        }
    }

    cache.swap (used);      // what this set does not use is let go
    used.clear();

    if (! same)
        halt();             // what was looping stops only now, when the new section is ready

    std::array<int, Soundcheck::maxInputs> slots;
    slots.fill (-1);

    for (const auto& s : sources)
        if (s.socket >= 0 && s.socket < Soundcheck::maxInputs && (size_t) s.socket < out.size())
            slots[(size_t) s.socket] = s.socket;        // each socket has its own buffer, made in prepare()
    const int count = (int) next->pieces.size();
    next->pieces.reserve (next->pieces.size() + (live != nullptr ? live->pieces.size() : 0));      // nothing is asked for while the lock is held

    {
        const juce::SpinLock::ScopedLockType guard (lock);

        if (same && live != nullptr)
        {
            // Only the loops under it change: what is sounding carries on where it is, what is new comes in, and what
            // was taken away fades out.
            for (auto& p : next->pieces)
                for (const auto& old : live->pieces)
                    if (old.key == p.key && ! old.leaving)
                        p.gain = old.gain;

            for (const auto& old : live->pieces)
            {
                bool kept = old.leaving || old.gain <= 0.0f;

                for (const auto& p : next->pieces)
                    kept = kept || p.key == old.key;

                if (! kept)
                {
                    auto going = old;
                    going.leaving = true;
                    next->pieces.push_back (std::move (going));
                }
            }
        }
        else
        {
            slotOf = slots;
            played.store (0);
            blockAt = -1;
            taken = 0;
            bassUsed = false;
            wantStop.store (false);
            faded.store (false);
        }

        live.swap (next);
        folder = recordingFolder;
        from = sectionFrom;
        length = sectionLength;
        pass = shortest;
        pieceCount = count;
        bassCount = basses;
        playing.store (true);
    }

    return {};      // 'next' now holds the set that was playing, and lets it go here, on the message thread
}

void LoopBlocks::stop()
{
    halt();
    cache.clear();
}

void LoopBlocks::halt()
{
    if (playing.load())
    {
        wantStop.store (true);

        for (int i = 0; i < 40 && ! faded.load() && playing.load(); ++i)
            juce::Thread::sleep (5);
    }

    std::unique_ptr<Set> gone;

    {
        const juce::SpinLock::ScopedLockType guard (lock);
        playing.store (false);
        gone.swap (live);
        bassUsed = false;
        blockAt = -1;
        taken = 0;
    }

    pieceCount = bassCount = 0;
}

juce::String LoopBlocks::reportText() const
{
    juce::String t = "Loop blocks: ";

    if (! playing.load())
        return t + "nothing looping." + (folder != juce::File() ? " Last: " + folder.getFileName() + "." : juce::String()) + "\n";

    t << "a section of " << folder.getFileName() << " looping, " << juce::String ((double) from / rate, 1) << " s to "
      << juce::String ((double) (from + length) / rate, 1) << " s, " << pieceCount << " pieces playing";

    if (bassCount > 0)
        t << " (" << bassCount << " into the bass chain)";

    return t + ".\n";
}

//==============================================================================
const float* const* LoopBlocks::feed (const float* const* inputs, int numIns, int n) noexcept
{
    const rtwatch::Scope soundThreadWatch;

    if (! playing.load (std::memory_order_relaxed))
        return inputs;

    const juce::SpinLock::ScopedTryLockType guard (lock);

    blockAt = -1;
    taken = 0;
    bassUsed = false;

    if (! guard.isLocked() || ! playing.load (std::memory_order_relaxed) || live == nullptr || numIns > Soundcheck::maxInputs || n <= 0 || n > block || length <= 0)
        return inputs;

    for (int i = 0; i < numIns; ++i)
        swapped[(size_t) i] = inputs[i];

    // Every socket the recording has a file for is the recording's now, sounding or not.
    for (int s = 0; s < numIns; ++s)
        if (const int slot = slotOf[(size_t) s]; slot >= 0)
        {
            juce::FloatVectorOperations::clear (out[(size_t) slot].data(), n);
            swapped[(size_t) s] = out[(size_t) slot].data();
        }

    const bool stopping = wantStop.load (std::memory_order_relaxed);
    const float step = 1.0f / (float) juce::jmax (1.0, rate * 0.01);       // 10 ms in and out
    const auto turnFade = juce::jmax<juce::int64> (1, juce::jmin ((juce::int64) (0.005 * rate), length / 4));
    const auto at = played.load (std::memory_order_relaxed);
    bool sounding = false;

    for (auto& p : live->pieces)
    {
        const float target = stopping || p.leaving ? 0.0f : 1.0f;

        if (p.gain <= 0.0f && target <= 0.0f)
            continue;

        float* to = nullptr;

        if (p.target < 0)
        {
            if (! bassUsed)
            {
                juce::FloatVectorOperations::clear (bassBuf.data(), n);
                bassUsed = true;
            }

            to = bassBuf.data();
        }
        else if (p.target < numIns && slotOf[(size_t) p.target] >= 0)
        {
            to = out[(size_t) slotOf[(size_t) p.target]].data();
        }

        const auto* data = p.data->data();
        // Each turn of the section starts every loop under it where it stood at the section's start, so a loop longer
        // than the section plays its first part and starts again with it (Tom, 29 Dec 2026). A section that is whole
        // turns of a loop takes that loop round without a join.
        auto index = p.section ? at % p.length : wrapTo (from + at % length - p.anchor, p.length);
        float g = p.gain;

        // Where that starts a loop again in the middle of itself, its last 5 ms are blended into what came just before
        // the place it starts from, as everywhere else: no click at the turn.
        const bool cuts = ! p.section && length % p.length != 0;

        for (int i = 0; i < n; ++i)
        {
            g = target > g ? juce::jmin (target, g + step) : juce::jmax (target, g - step);
            float v = data[index];

            if (cuts)
                if (const auto toTurn = length - (at + i) % length; toTurn <= turnFade)
                {
                    const float a = 1.0f - ((float) toTurn - 0.5f) / (float) turnFade;
                    v = v * (1.0f - a) + data[wrapTo (from - toTurn - p.anchor, p.length)] * a;
                }

            // A loop finished inside the section: silent each turn until the place it was finished, in and out over 5 ms.
            if (p.soundsFrom > 0)
            {
                const auto pos = (at + i) % length;
                v *= pos < p.soundsFrom ? 0.0f
                                        : (float) juce::jmin<juce::int64> (juce::jmin (pos - p.soundsFrom, length - 1 - pos), turnFade) / (float) turnFade;
            }

            if (to != nullptr)
                to[i] += v * g;

            if (++index >= p.length)
                index = 0;

            if (! p.section && (at + i + 1) % length == 0)      // the section turns inside this block
                index = wrapTo (from - p.anchor, p.length);
        }

        p.gain = g;
        sounding = sounding || g > 0.0f;
    }

    blockAt = from + at;
    taken = n;
    played.fetch_add (n, std::memory_order_relaxed);

    if (stopping && ! sounding)
        faded.store (true, std::memory_order_relaxed);

    return swapped.data();
}

} // namespace gigrig
