#include "TuneSession.h"

#include "../LoopReplay.h"
#include "../Soundcheck.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace gigrig
{

namespace
{
    const char* const listName = "Tuned vocals.txt";

    /** Where a WAV file keeps its samples, so a song can be written into the tuned copy in place, byte for byte. */
    struct WavLayout
    {
        juce::int64 dataStart = -1, dataBytes = 0;
        int channels = 0, bits = 0, blockAlign = 0;
        bool isFloat = false;

        bool ok() const noexcept
        {
            return dataStart > 0 && channels == 1 && blockAlign == bits / 8
                && ((! isFloat && (bits == 16 || bits == 24 || bits == 32)) || (isFloat && bits == 32));
        }
        bool sameAs (const WavLayout& o) const noexcept
        {
            return dataStart == o.dataStart && dataBytes == o.dataBytes && channels == o.channels && bits == o.bits && isFloat == o.isFloat;
        }
    };

    WavLayout layoutOf (const juce::File& f)
    {
        WavLayout w;
        juce::FileInputStream in (f);

        if (! in.openedOk())
            return w;

        char id[4];
        if (in.read (id, 4) != 4)
            return w;

        const bool rf64 = std::memcmp (id, "RF64", 4) == 0;
        if (! rf64 && std::memcmp (id, "RIFF", 4) != 0)
            return w;

        in.readInt();
        if (in.read (id, 4) != 4 || std::memcmp (id, "WAVE", 4) != 0)
            return w;

        juce::int64 bigData = -1;
        int tag = 0;

        while (! in.isExhausted())
        {
            if (in.read (id, 4) != 4)
                break;

            const auto size = (juce::uint32) in.readInt();
            const auto start = in.getPosition();

            if (std::memcmp (id, "ds64", 4) == 0)
            {
                in.readInt64();
                bigData = in.readInt64();
            }
            else if (std::memcmp (id, "fmt ", 4) == 0)
            {
                tag = (juce::uint16) in.readShort();
                w.channels = in.readShort();
                in.readInt();
                in.readInt();
                w.blockAlign = in.readShort();
                w.bits = in.readShort();

                if (tag == 0xfffe && size >= 40)
                {
                    in.readShort();
                    in.readShort();
                    in.readInt();
                    tag = (juce::uint16) in.readShort();    // the first two bytes of the sub-format: 1 PCM, 3 float
                }
            }
            else if (std::memcmp (id, "data", 4) == 0)
            {
                w.dataStart = start;
                w.dataBytes = (rf64 && size == 0xffffffffu && bigData >= 0) ? bigData : (juce::int64) size;
                break;
            }

            in.setPosition (start + (juce::int64) size + (size & 1));
        }

        w.isFloat = tag == 3;
        if (tag != 1 && tag != 3)
            w.dataStart = -1;
        return w;
    }

    /** One sample as the file holds it (little-endian), rounded the way JUCE reads it back exactly. */
    void encode (float x, const WavLayout& w, char* out) noexcept
    {
        if (w.isFloat)
        {
            juce::uint32 v;
            std::memcpy (&v, &x, 4);
            v = juce::ByteOrder::swapIfBigEndian (v);
            std::memcpy (out, &v, 4);
            return;
        }

        const double scale = w.bits == 16 ? 32768.0 : w.bits == 24 ? 8388608.0 : 2147483648.0;
        const double v = std::round ((double) x * scale);
        const auto i = (juce::int64) juce::jlimit (-scale, scale - 1.0, v);

        for (int b = 0; b < w.bits / 8; ++b)
            out[b] = (char) ((i >> (8 * b)) & 0xff);
    }

    struct ListEntry
    {
        bool useTuned = false;
        juce::String tuned;
        struct Kept { double from = 0.0; juce::String name; bool kept = false; std::string settings; };
        std::vector<Kept> songs;
    };

    /** "Tuned vocals.txt", by raw file name. */
    std::map<juce::String, ListEntry> readList (const juce::File& folder)
    {
        std::map<juce::String, ListEntry> list;
        juce::StringArray lines;
        lines.addLines (folder.getChildFile (listName).loadFileAsString());
        ListEntry* entry = nullptr;
        ListEntry::Kept* song = nullptr;

        for (auto line : lines)
        {
            line = line.trim();

            if (line.isEmpty() || line.startsWithChar ('#'))
                continue;

            if (line.startsWith ("[file ") && line.endsWithChar (']'))
            {
                entry = &list[line.substring (6, line.length() - 1).trim()];
                song = nullptr;
            }
            else if (line.startsWith ("[song ") && line.endsWithChar (']') && line.contains (" @ "))
            {
                const auto inner = line.substring (6, line.length() - 1);
                entry = &list[inner.upToLastOccurrenceOf (" @ ", false, false).trim()];
                entry->songs.push_back ({});
                song = &entry->songs.back();
                song->from = inner.fromLastOccurrenceOf (" @ ", false, false).trim().getDoubleValue();
            }
            else if (entry != nullptr && line.containsChar ('='))
            {
                const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim();
                const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();

                if (song != nullptr)
                {
                    if (key == "name")          song->name = value;
                    else if (key == "kept")     song->kept = value == "yes";
                    else                        song->settings += (line + "\n").toStdString();
                }
                else if (key == "use")          entry->useTuned = value == "tuned";
                else if (key == "tuned")        entry->tuned = value;
            }
        }

        return list;
    }

    juce::String secondsWord (double s)    { return juce::String (s, 3); }
}

//==============================================================================
juce::File VocalTuning::listFile (const juce::File& f)       { return f.getChildFile (listName); }

juce::String VocalTuning::tunedNameFor (const juce::String& raw)
{
    const auto dot = raw.lastIndexOfChar ('.');
    return dot > 0 ? raw.substring (0, dot) + " tuned" + raw.substring (dot) : raw + " tuned.wav";
}

juce::File VocalTuning::fileToPlay (const juce::File& folder, const juce::File& raw)
{
    if (! listFile (folder).existsAsFile())
        return raw;

    const auto list = readList (folder);
    const auto it = list.find (raw.getFileName());

    if (it == list.end() || ! it->second.useTuned)
        return raw;

    const auto name = it->second.tuned.isNotEmpty() ? it->second.tuned : tunedNameFor (raw.getFileName());
    const auto tuned = folder.getChildFile (name);

    // Only a file of this folder, never the raw one itself, and only while it is exactly as long as the raw file.
    if (name.containsAnyOf ("/\\") || name == raw.getFileName() || ! tuned.existsAsFile() || tuned.getSize() != raw.getSize())
        return raw;

    return tuned;
}

std::vector<VocalTuning::Vocal> VocalTuning::vocalsIn (const juce::File& folder)
{
    std::vector<Vocal> list;
    for (const auto& s : Soundcheck::rawSourcesIn (folder))
        list.push_back ({ s.file.getFileName(), s.socket });
    return list;
}

//==============================================================================
VocalTuning::VocalTuning() : juce::Thread ("Vocal tuning")
{
    formats.registerBasicFormats();
}

VocalTuning::~VocalTuning()
{
    playing.store (false);
    stopThread (4000);
}

void VocalTuning::prepare (double rate)
{
    playing.store (false);
    wantStop.store (false);
    deviceRate.store (rate);
}

std::vector<VocalTuning::Song> VocalTuning::songsOf (const juce::File& f, double fileSeconds) const
{
    const auto marks = LoopReplay::markers (LoopReplay::read (f));
    std::vector<Song> list;

    for (size_t i = 0; i < marks.size(); ++i)
    {
        const double from = juce::jlimit (0.0, fileSeconds, marks[i].seconds);
        const double to = i + 1 < marks.size() ? juce::jlimit (from, fileSeconds, marks[i + 1].seconds) : fileSeconds;

        if (to - from < 2.0)
            continue;

        const auto name = marks[i].song.isNotEmpty() ? marks[i].song : juce::String (marks.size() > 1 ? "Before the first song" : "The recording");
        const int pieces = (int) std::ceil ((to - from) / maxPieceSeconds - 1.0e-9);

        for (int p = 0; p < pieces; ++p)
        {
            Song s;
            s.from = from + (to - from) * p / pieces;
            s.to = from + (to - from) * (p + 1) / pieces;
            s.name = pieces > 1 ? name + " (part " + juce::String (p + 1) + " of " + juce::String (pieces) + ")" : name;
            list.push_back (s);
        }
    }

    return list;
}

juce::String VocalTuning::open (const juce::File& recordingFolder, const juce::String& name)
{
    // a file that cannot be opened leaves the one open as it was
    if (! recordingFolder.isDirectory())
        return "That recording is not there.";

    const auto vocals = vocalsIn (recordingFolder);
    const auto it = std::find_if (vocals.begin(), vocals.end(), [&] (const Vocal& v) { return v.file == name; });

    if (it == vocals.end())
        return "\"" + name + "\" is not one of this recording's raw files.";

    const auto file = recordingFolder.getChildFile (name);
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return "\"" + name + "\" cannot be read.";
    if (reader->numChannels != 1)
        return "\"" + name + "\" has more than one channel: only a single socket's raw file can be tuned.";
    if (! layoutOf (file).ok())
        return "\"" + name + "\" is not a WAV file of the kind the rig records.";

    reader.reset();
    close();
    reader.reset (formats.createReaderFor (file));
    if (reader == nullptr)
        return "\"" + name + "\" cannot be read.";

    folder = recordingFolder;
    rawFile = file;
    socketNo = it->socket;
    fileRate = reader->sampleRate;
    fileLength = reader->lengthInSamples;
    songs = songsOf (folder, (double) fileLength / fileRate);
    reader.reset();

    if (songs.empty())
    {
        Song s;
        s.to = (double) fileLength / fileRate;
        s.name = "The recording";
        songs.push_back (s);
    }

    loadList();
    opened = true;
    lease();

    if (ownThread && ! isThreadRunning())
        startThread (juce::Thread::Priority::low);

    return pickSong (0);
}

void VocalTuning::close()
{
    playing.store (false);
    wantStop.store (false);

    {
        const std::lock_guard<std::mutex> g (lock);
        ++generation;
        wantRead = wantSing = false;
        wantWrite = 0;
        songRaw.reset();
        analysis.reset();
        shift.reset();
        line.reset();
        pendingTake.reset();
        busyWord.clear();
        error.clear();
        sung = false;
    }

    if (liveTake != nullptr)
    {
        forSound.store (nullptr);
        retired.push_back ({ std::move (liveTake), passes.load() });
        liveTake.reset();
    }

    opened = false;
    const std::lock_guard<std::mutex> g (lock);
    songs.clear();
    songNow = -1;
    sungTuned.reset();
}

void VocalTuning::loadList()
{
    const auto list = readList (folder);
    const auto it = list.find (rawFile.getFileName());
    useTuned = false;

    if (it == list.end())
        return;

    useTuned = it->second.useTuned;

    for (const auto& k : it->second.songs)
        for (auto& s : songs)
            if (std::abs (s.from - k.from) < 0.01)
            {
                s.kept = k.kept;
                s.hasSettings = ! k.settings.empty();
                if (s.hasSettings)
                    s.settings = tune::Settings::fromText (k.settings);
            }
}

void VocalTuning::saveList()
{
    // Every other raw file's lines, and songs no longer in this recording's list, are kept as they were.
    auto list = readList (folder);
    auto& mine = list[rawFile.getFileName()];
    mine.useTuned = useTuned;
    mine.tuned = tunedNameFor (rawFile.getFileName());

    for (const auto& s : songs)
    {
        if (! s.hasSettings && ! s.kept)
            continue;

        auto at = std::find_if (mine.songs.begin(), mine.songs.end(), [&] (const ListEntry::Kept& k) { return std::abs (k.from - s.from) < 0.01; });
        if (at == mine.songs.end())
        {
            mine.songs.push_back ({});
            at = mine.songs.end() - 1;
        }

        at->from = s.from;
        at->name = s.name;
        at->kept = s.kept;
        at->settings = s.settings.toText();
    }

    juce::String text;
    text << "# Tuned vocals: what the Tune vocal page did to this recording's raw files (docs/vocal-tune.md).\n"
         << "# The raw files are never changed; each tuned copy is as long as its raw file. Never rename these words.\n";

    for (auto& [file, e] : list)
    {
        text << "\n[file " << file << "]\n"
             << "tuned = " << (e.tuned.isNotEmpty() ? e.tuned : tunedNameFor (file)) << "\n"
             << "use = " << (e.useTuned ? "tuned" : "raw") << "\n";

        std::sort (e.songs.begin(), e.songs.end(), [] (const ListEntry::Kept& a, const ListEntry::Kept& b) { return a.from < b.from; });

        for (const auto& s : e.songs)
        {
            text << "\n[song " << file << " @ " << secondsWord (s.from) << "]\n";
            if (s.name.isNotEmpty())
                text << "name = " << s.name << "\n";
            text << "kept = " << (s.kept ? "yes" : "no") << "\n" << juce::String (s.settings);
        }
    }

    listFile (folder).replaceWithText (text);
}

juce::String VocalTuning::pickSong (int index)
{
    if (! opened)
        return "No vocal is open.";
    if (index < 0 || index >= (int) songs.size())
        return "There is no such song.";

    // A new song: the player stops and lets the old one go.
    playing.store (false);
    wantStop.store (false);

    if (liveTake != nullptr)
    {
        forSound.store (nullptr);
        retired.push_back ({ std::move (liveTake), passes.load() });
        liveTake.reset();
    }

    loopA.store (0.0);
    loopB.store (0.0);
    posSecs.store (0.0);

    {
        const std::lock_guard<std::mutex> g (lock);
        ++generation;
        songNow = index;
        jobRaw = rawFile;
        jobFrom = songs[(size_t) index].from;
        jobTo = songs[(size_t) index].to;
        jobAutoKey = ! songs[(size_t) index].hasSettings;
        wantRead = true;
        wantSing = false;
        wantWrite = 0;
        songRaw.reset();
        analysis.reset();
        shift.reset();
        line.reset();
        pendingTake.reset();
        sung = false;
        sungTuned.reset();
        error.clear();
        busyWord = "reading";
        settings = songs[(size_t) index].hasSettings ? songs[(size_t) index].settings : tune::Settings();
    }

    progressNow.store (0.0f);
    working.store (true);
    notify();
    return {};
}

juce::String VocalTuning::setSettings (const tune::Settings& s)
{
    if (! opened || songNow < 0)
        return "No vocal is open.";

    const auto tidy = tune::Settings::fromText (s.toText());     // every value held to its range
    auto& song = songs[(size_t) songNow];
    song.settings = tidy;
    song.hasSettings = true;

    {
        const std::lock_guard<std::mutex> g (lock);
        settings = tidy;
        if (analysis != nullptr)
            wantSing = true;
    }

    working.store (true);
    notify();
    saveList();
    return {};
}

juce::String VocalTuning::findKey()
{
    tune::Settings s;
    {
        const std::lock_guard<std::mutex> g (lock);
        if (analysis == nullptr)
            return "The song's pitch is still being worked out.";
        if (guess.confidence <= 0.0)
            return "Too few sung notes in this song to find its key.";
        s = settings;
        s.key = guess.key;
        s.scale = guess.scale;
        s.refCents = guess.refCents;
    }
    return setSettings (s);
}

juce::String VocalTuning::keep()
{
    if (! opened || songNow < 0)
        return "No vocal is open.";

    const std::lock_guard<std::mutex> g (lock);

    if (wantRead || wantSing || ! sung || sungWith.toText() != settings.toText())
        return "Still tuning: Keep again in a moment.";
    if (wantWrite != 0)
        return "Already writing.";

    wantWrite = 1;
    jobRaw = rawFile;
    jobOut = folder.getChildFile (tunedNameFor (rawFile.getFileName()));
    jobFrom = songs[(size_t) songNow].from;
    jobRate = fileRate;
    writeDone = false;
    working.store (true);
    notify();
    return {};
}

juce::String VocalTuning::putBack()
{
    if (! opened || songNow < 0)
        return "No vocal is open.";

    const std::lock_guard<std::mutex> g (lock);

    if (wantRead || songRaw == nullptr)
        return "Still reading the song.";
    if (wantWrite != 0)
        return "Already writing.";

    wantWrite = 2;
    jobRaw = rawFile;
    jobOut = folder.getChildFile (tunedNameFor (rawFile.getFileName()));
    jobFrom = songs[(size_t) songNow].from;
    jobRate = fileRate;
    writeDone = false;
    working.store (true);
    notify();
    return {};
}

juce::String VocalTuning::setUse (bool tuned)
{
    if (! opened)
        return "No vocal is open.";

    const auto tunedFile = folder.getChildFile (tunedNameFor (rawFile.getFileName()));

    if (tuned && ! (tunedFile.existsAsFile() && tunedFile.getSize() == rawFile.getSize()))
        return "Nothing has been kept yet, so there is no tuned file to play.";

    useTuned = tuned;
    saveList();
    return {};
}

//==============================================================================
juce::String VocalTuning::play (double from)
{
    if (! opened || liveTake == nullptr)
        return "The song is still being read.";
    if (deviceRate.load() <= 0.0)
        return "No audio device is open.";

    const double length = (double) liveTake->raw->size() / liveTake->rate;
    seekTo.store (juce::jlimit (0.0, juce::jmax (0.0, length - 0.01), from));
    seekCount.fetch_add (1);
    wantStop.store (false);
    lease();
    playing.store (true);
    return {};
}

void VocalTuning::setLoop (double from, double to) noexcept
{
    if (to <= from + 0.05)
        from = to = 0.0;
    loopA.store (juce::jmax (0.0, from));
    loopB.store (juce::jmax (0.0, to));
}

void VocalTuning::tick (bool mustStop)
{
    // A freshly sung take goes to the player; the one it replaces waits until the sound thread is done with it.
    {
        std::shared_ptr<Take> fresh;
        {
            const std::lock_guard<std::mutex> g (lock);
            fresh = std::move (pendingTake);
            pendingTake.reset();
        }

        if (fresh != nullptr && opened)
        {
            // The new take goes in first, and only then is the pass count noted (bug check, 28 Dec 2026): noted first, a pass
            // that began between the two could still hold the old take after the count had moved on, and it was freed under it.
            auto old = std::move (liveTake);
            liveTake = std::move (fresh);
            forSound.store (liveTake.get());
            if (old != nullptr)
                retired.push_back ({ std::move (old), passes.load() });
        }
    }

    retired.erase (std::remove_if (retired.begin(), retired.end(), [this] (const Retired& r)
                   { return ! inside.load() || passes.load() != r.passes; }), retired.end());

    // A write finished: note it in the list.
    {
        juce::String answer;
        int what = 0;
        {
            const std::lock_guard<std::mutex> g (lock);
            if (writeDone)
            {
                writeDone = false;
                answer = writeAnswer;
                what = wantWrite;
                wantWrite = 0;
            }
        }

        if (what != 0 && opened && songNow >= 0)
        {
            if (answer.isEmpty())
            {
                auto& s = songs[(size_t) songNow];
                s.kept = what == 1;
                if (what == 1)
                {
                    const bool first = std::none_of (songs.begin(), songs.end(), [&] (const Song& o) { return &o != &s && o.kept; });
                    if (first)
                        useTuned = true;      // the first song kept: the soundcheck plays the tuned file from now on
                }
                saveList();
            }
            else
            {
                const std::lock_guard<std::mutex> g (lock);
                error = answer;
            }
        }
    }

    const double now = juce::Time::getMillisecondCounterHiRes();

    if (playing.load() && (mustStop || now - leasedAt > leaseSeconds * 1000.0))
        wantStop.store (true);

    if (opened && now - leasedAt > closeAfterSeconds * 1000.0 && ! working.load())
        close();
}

//==============================================================================
// The worker.

void VocalTuning::run()
{
    while (! threadShouldExit())
        if (! doJobs())
            wait (250);
}

void VocalTuning::runJobs()
{
    while (doJobs()) {}
}

bool VocalTuning::waitIdle (int ms)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) ms;

    while (juce::Time::getMillisecondCounter() < until)
    {
        {
            const std::lock_guard<std::mutex> g (lock);
            if (! wantRead && ! wantSing && (wantWrite == 0 || writeDone) && ! working.load())
                return true;
        }
        juce::Thread::sleep (10);
    }

    return false;
}

bool VocalTuning::doJobs()
{
    int gen = 0;
    bool read = false, singNow = false;
    int write = 0;

    {
        const std::lock_guard<std::mutex> g (lock);
        gen = generation;
        read = wantRead;
        singNow = ! read && wantSing;
        write = (! read && ! singNow && ! writeDone) ? wantWrite : 0;
        if (read)    wantRead = false;
        if (singNow) wantSing = false;
    }

    if (read)
    {
        readSong (gen);
        return true;
    }

    if (singNow)
    {
        sing (gen);
        return true;
    }

    if (write != 0)
    {
        const auto answer = writeSong (write == 1);
        const std::lock_guard<std::mutex> g (lock);
        writeAnswer = answer;
        writeDone = true;
        busyWord.clear();
        return true;
    }

    working.store (false);
    return false;
}

void VocalTuning::readSong (int gen)
{
    juce::File file;
    double from = 0.0, to = 0.0;
    bool autoKey = false;
    {
        const std::lock_guard<std::mutex> g (lock);
        if (gen != generation)
            return;
        file = jobRaw;
        from = jobFrom;
        to = jobTo;
        autoKey = jobAutoKey;
        busyWord = "reading";
    }

    const auto stale = [&] { const std::lock_guard<std::mutex> g (lock); return gen != generation || threadShouldExit(); };
    const auto fail = [&] (const juce::String& why) { const std::lock_guard<std::mutex> g (lock); if (gen == generation) { error = why; busyWord.clear(); } };

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
        return fail ("The raw file can no longer be read.");

    const auto start = (juce::int64) std::llround (from * reader->sampleRate);
    const auto end = juce::jmin (reader->lengthInSamples, (juce::int64) std::llround (to * reader->sampleRate));
    auto raw = std::make_shared<std::vector<float>> ((size_t) juce::jmax ((juce::int64) 0, end - start), 0.0f);
    constexpr int chunk = 1 << 16;

    for (juce::int64 at = 0; at < (juce::int64) raw->size(); at += chunk)
    {
        if (stale())
            return;
        const int n = (int) juce::jmin ((juce::int64) chunk, (juce::int64) raw->size() - at);
        float* dest[1] { raw->data() + at };
        if (! reader->read (dest, 1, start + at, n))
            return fail ("The raw file could not be read to its end.");
        progressNow.store (0.15f * (float) (at + n) / (float) juce::jmax ((size_t) 1, raw->size()));
    }

    {
        const std::lock_guard<std::mutex> g (lock);
        if (gen != generation) return;
        busyWord = "finding the pitch";
    }

    auto a = std::make_shared<tune::Analysis> (tune::analyse (raw->data(), raw->size(), reader->sampleRate, [&] (float p)
    {
        progressNow.store (0.15f + 0.85f * p);
        return ! stale();
    }));

    if (stale())
        return;

    const auto found = tune::findKey (*a);

    const std::lock_guard<std::mutex> g (lock);
    if (gen != generation)
        return;

    songRaw = raw;
    analysis = a;
    guess = found;

    if (autoKey && found.confidence > 0.0)
    {
        settings.key = found.key;
        settings.scale = found.scale;
        settings.refCents = found.refCents;
    }

    wantSing = true;
    busyWord = "tuning";
}

void VocalTuning::sing (int gen)
{
    std::shared_ptr<const std::vector<float>> raw;
    std::shared_ptr<const tune::Analysis> a;
    tune::Settings s;
    {
        const std::lock_guard<std::mutex> g (lock);
        if (gen != generation || analysis == nullptr)
            return;
        raw = songRaw;
        a = analysis;
        s = settings;
        busyWord = "tuning";
    }

    progressNow.store (0.0f);
    auto sh = std::make_shared<std::vector<float>> (tune::shiftCurve (*a, s));
    auto ln = std::make_shared<std::vector<float>> (tune::tunedLine (*a, *sh));
    auto out = std::make_shared<std::vector<float>> (*raw);
    tune::render ({ raw->data() }, { out->data() }, *a, *sh, 0, raw->size());
    progressNow.store (1.0f);

    auto take = std::make_shared<Take>();
    take->raw = raw;
    take->tuned = out;
    take->rate = a->rate;

    const double off0 = offFromKey (*a, a->midi, s), off1 = offFromKey (*a, *ln, s);

    const std::lock_guard<std::mutex> g (lock);
    if (gen != generation)
        return;

    shift = sh;
    line = ln;
    pendingTake = take;
    sungWith = s;
    sung = true;
    sungTuned = out;
    before = off0;
    after = off1;
    if (! wantSing)
        busyWord.clear();
}

double VocalTuning::offFromKey (const tune::Analysis& a, const std::vector<float>& ln, const tune::Settings& s)
{
    const auto inKey = tune::scaleNotes (s.key, s.scale);
    const double gate = tune::gateFor (a, s);
    double sum = 0.0;
    int count = 0;

    for (const auto& n : a.notes)
    {
        if (! n.voice || n.levelDb < gate || n.end <= n.start)
            continue;

        std::vector<float> v;
        for (int f = n.start; f < n.end && f < (int) ln.size(); ++f)
            if (ln[(size_t) f] > 0.0f)
                v.push_back (ln[(size_t) f]);
        if (v.empty())
            continue;

        std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
        const double m = v[v.size() / 2] - s.refCents / 100.0;
        double best = 1.0e9;

        for (int k = (int) std::floor (m) - 1; k <= (int) std::ceil (m) + 1; ++k)
            if (inKey[(size_t) (((k % 12) + 12) % 12)])
                best = std::min (best, std::abs (m - k) * 100.0);

        if (best < 1.0e8)
        {
            sum += best;
            ++count;
        }
    }

    return count > 0 ? sum / count : 0.0;
}

juce::String VocalTuning::writeSong (bool tuned)
{
    juce::File raw, out;
    double from = 0.0, rate = 0.0;
    std::shared_ptr<const std::vector<float>> rawSong, tunedSong;
    {
        const std::lock_guard<std::mutex> g (lock);
        if (songRaw == nullptr)
            return "Nothing to write.";
        raw = jobRaw;
        out = jobOut;
        from = jobFrom;
        rate = jobRate;
        rawSong = songRaw;
        tunedSong = tuned ? sungTuned : nullptr;
        busyWord = "writing";
    }

    if (tuned && tunedSong == nullptr)
        return "The song has not been tuned yet.";
    if (out == raw)
        return "The tuned file would be the raw file.";

    const auto layout = layoutOf (raw);
    if (! layout.ok())
        return "The raw file is not a WAV file of the kind the rig records.";

    // The tuned copy starts as a byte-for-byte copy of the raw file, so everywhere no song was kept it IS the raw file.
    if (! out.existsAsFile() || out.getSize() != raw.getSize() || ! layoutOf (out).sameAs (layout))
    {
        const auto part = out.getSiblingFile (out.getFileNameWithoutExtension() + " (being made).wav");
        part.deleteFile();
        if (! raw.copyFileTo (part) || ! part.moveFileTo (out))
        {
            part.deleteFile();
            return "Could not make the tuned file (is the drive full?).";
        }
    }

    const int bytes = layout.bits / 8;
    const auto first = (juce::int64) std::llround (from * rate);
    const auto count = (juce::int64) rawSong->size();

    if (first < 0 || (first + count) * bytes > layout.dataBytes)
        return "The song does not fit the file.";

    juce::FileInputStream in (raw);
    std::unique_ptr<juce::FileOutputStream> os (out.createOutputStream());
    if (! in.openedOk() || os == nullptr)
        return "Could not open the tuned file to write it.";

    constexpr juce::int64 chunk = 1 << 18;
    juce::HeapBlock<char> buffer ((size_t) (chunk * bytes)), check ((size_t) (chunk * bytes));

    for (juce::int64 at = 0; at < count; at += chunk)
    {
        const auto n = juce::jmin (chunk, count - at);
        const auto place = layout.dataStart + (first + at) * bytes;

        // The raw file's own bytes, with only the samples the tuning moved written over them.
        if (! in.setPosition (place) || in.read (buffer.get(), (int) (n * bytes)) != (int) (n * bytes))
            return "The raw file could not be read to its end.";

        if (tuned)
            for (juce::int64 k = 0; k < n; ++k)
            {
                const auto i = (size_t) (at + k);
                if ((*tunedSong)[i] != (*rawSong)[i])
                    encode ((*tunedSong)[i], layout, buffer.get() + k * bytes);
            }

        if (! os->setPosition (place) || ! os->write (buffer.get(), (size_t) (n * bytes)))
            return "Could not write the tuned file (is the drive full?).";

        progressNow.store (0.9f * (float) (at + n) / (float) juce::jmax ((juce::int64) 1, count));
    }

    os->flush();
    if (os->getStatus().failed())
        return "Could not write the tuned file: " + os->getStatus().getErrorMessage();
    os.reset();

    // Read back and compared, as a copy to USB is.
    juce::FileInputStream back (out);
    for (juce::int64 at = 0; at < count; at += chunk)
    {
        const auto n = juce::jmin (chunk, count - at);
        const auto place = layout.dataStart + (first + at) * bytes;

        if (! in.setPosition (place) || in.read (buffer.get(), (int) (n * bytes)) != (int) (n * bytes))
            return "The raw file could not be read to its end.";
        if (tuned)
            for (juce::int64 k = 0; k < n; ++k)
            {
                const auto i = (size_t) (at + k);
                if ((*tunedSong)[i] != (*rawSong)[i])
                    encode ((*tunedSong)[i], layout, buffer.get() + k * bytes);
            }
        if (! back.setPosition (place) || back.read (check.get(), (int) (n * bytes)) != (int) (n * bytes)
            || std::memcmp (buffer.get(), check.get(), (size_t) (n * bytes)) != 0)
            return "The tuned file did not read back as written.";
    }

    progressNow.store (1.0f);
    return {};
}

//==============================================================================
VocalTuning::Status VocalTuning::status() const
{
    Status s;
    s.open = opened;

    if (! opened)
        return s;

    s.recording = folder.getFileName();
    s.file = rawFile.getFileName();
    s.tuned = tunedNameFor (s.file);
    s.socket = socketNo;
    s.songs = songs;
    s.song = songNow;
    s.useTuned = useTuned;
    const auto t = folder.getChildFile (s.tuned);
    s.hasTuned = t.existsAsFile() && t.getSize() == rawFile.getSize();
    s.progress = progressNow.load();

    const std::lock_guard<std::mutex> g (lock);
    s.settings = settings;
    s.busy = busyWord;
    s.ready = analysis != nullptr;
    s.error = error;
    s.found = guess;
    s.offBefore = before;
    s.offAfter = after;
    s.songSeconds = songNow >= 0 ? songs[(size_t) songNow].to - songs[(size_t) songNow].from : 0.0;
    s.keptNow = songNow >= 0 && songs[(size_t) songNow].kept && sung && sungWith.toText() == settings.toText();

    if (analysis != nullptr)
    {
        s.gateUsed = tune::gateFor (*analysis, settings);
        for (const auto& n : analysis->notes)
        {
            ++s.notes;
            if (! n.voice || n.levelDb < s.gateUsed)
                ++s.held;
        }
    }

    return s;
}

bool VocalTuning::lines (double from, double to, int points, std::vector<float>& sungOut, std::vector<float>& tunedOut, std::vector<bool>& heldOut) const
{
    std::shared_ptr<const tune::Analysis> a;
    std::shared_ptr<const std::vector<float>> ln;
    double gate = 0.0;
    {
        const std::lock_guard<std::mutex> g (lock);
        a = analysis;
        ln = line;
        if (a != nullptr)
            gate = tune::gateFor (*a, settings);
    }

    if (a == nullptr || points <= 0 || to <= from)
        return false;

    points = juce::jmin (points, 4000);
    sungOut.assign ((size_t) points, 0.0f);
    tunedOut.assign ((size_t) points, 0.0f);
    heldOut.assign ((size_t) points, false);
    const int frames = (int) a->midi.size();
    size_t note = 0;

    for (int p = 0; p < points; ++p)
    {
        const int f0 = juce::jlimit (0, frames, a->frameAt ((from + (to - from) * p / points) * a->rate));
        const int f1 = juce::jlimit (f0 + 1, juce::jmax (f0 + 1, frames), a->frameAt ((from + (to - from) * (p + 1) / points) * a->rate));
        double s0 = 0.0, s1 = 0.0;
        int n = 0, h = 0;

        for (int f = f0; f < f1 && f < frames; ++f)
        {
            if (! a->voiced[(size_t) f] || a->midi[(size_t) f] <= 0.0f)
                continue;

            while (note < a->notes.size() && a->notes[note].end <= f)
                ++note;
            const bool inNote = note < a->notes.size() && a->notes[note].start <= f;
            if (inNote && (! a->notes[note].voice || a->notes[note].levelDb < gate))
                ++h;

            s0 += a->midi[(size_t) f];
            s1 += ln != nullptr && (size_t) f < ln->size() && (*ln)[(size_t) f] > 0.0f ? (*ln)[(size_t) f] : a->midi[(size_t) f];
            ++n;
        }

        if (n > 0 && n * 2 >= (f1 - f0))      // drawn only where the voice holds most of the step
        {
            sungOut[(size_t) p] = (float) (s0 / n);
            tunedOut[(size_t) p] = (float) (s1 / n);
            heldOut[(size_t) p] = h * 2 > n;
        }
    }

    return true;
}

juce::String VocalTuning::reportText() const
{
    if (! opened)
        return "Tune vocal: nothing open.\n";

    const auto s = status();
    int kept = 0;
    for (const auto& song : s.songs)
        kept += song.kept ? 1 : 0;

    juce::String t;
    t << "Tune vocal: " << s.recording << ", " << s.file << " (socket " << (s.socket + 1) << "), song " << (s.song + 1) << " of " << (int) s.songs.size();
    if (s.song >= 0)
        t << " (" << s.songs[(size_t) s.song].name << ")";
    t << "; key " << juce::String (tune::keyNames()[(size_t) s.settings.key]) << " " << juce::String (tune::scaleNames()[(size_t) s.settings.scale])
      << ", Ref " << juce::roundToInt (s.settings.refCents) << " c, Amount " << juce::roundToInt (s.settings.amount) << "%, Speed "
      << juce::roundToInt (s.settings.speed) << "%, Tol " << juce::roundToInt (s.settings.tolCents) << " c, Reach " << juce::roundToInt (s.settings.reachCents) << " c, stages";
    for (const auto& st : s.settings.stages)
        t << " " << (st.on ? juce::String (juce::roundToInt (st.speedMs)) + " ms " + juce::String (juce::roundToInt (st.amount)) + "%" : juce::String ("off"));
    if (s.ready)
        t << "; " << s.notes << " notes, " << s.held << " left alone, Gate " << juce::roundToInt (s.gateUsed) << " dB; off the key "
          << juce::String (s.offBefore, 1) << " c sung, " << juce::String (s.offAfter, 1) << " c tuned";
    t << "; " << kept << " song" << (kept == 1 ? "" : "s") << " kept; soundcheck plays the " << (s.useTuned ? "tuned" : "raw") << " file";
    if (s.busy.isNotEmpty())
        t << "; busy " << s.busy;
    if (s.error.isNotEmpty())
        t << "; trouble: " << s.error;
    return t + ".\n";
}

//==============================================================================
// The sound thread.

void VocalTuning::addTo (float* left, float* right, int numSamples) noexcept
{
    inside.store (true);
    const Take* t = forSound.load();
    const double rate = deviceRate.load();

    if (t == nullptr || rate <= 0.0 || t->raw == nullptr || t->tuned == nullptr || t->raw->empty())
    {
        if (wantStop.exchange (false) || t == nullptr)
            playing.store (false);
        passes.fetch_add (1);
        inside.store (false);
        return;
    }

    const auto& rawV = *t->raw;
    const auto& tunedV = *t->tuned;
    const double size = (double) rawV.size();
    const double step = t->rate / rate;

    if (const int seek = seekCount.load(); seek != seekSeen)
    {
        seekSeen = seek;
        pos = seekTo.load() * t->rate;
        gainNow = 0.0f;
        fadeIn = 1.0f;
    }

    double a = loopA.load() * t->rate, b = loopB.load() * t->rate;
    const bool looping = b > a + 1.0;
    if (looping)
        b = std::min (b, size);

    const float level = juce::Decibels::decibelsToGain (levelDb.load(), -60.0f);
    const float wantRaw = original.load() ? 1.0f : 0.0f;
    const bool stopping = wantStop.load();
    const float gainStep = (float) (1.0 / (0.01 * rate));
    const float mixStep = (float) (1.0 / (0.02 * rate));
    const double fadeLen = 0.005 * t->rate;

    const auto at = [] (const std::vector<float>& v, double p) noexcept -> float
    {
        const auto n = (long) v.size();
        const long i = (long) p;
        const float f = (float) (p - (double) i);
        const auto get = [&] (long k) { return k >= 0 && k < n ? v[(size_t) k] : 0.0f; };

        if (f == 0.0f)
            return get (i);

        // Four-point Hermite, for a file at another rate than the interface's.
        const float y0 = get (i - 1), y1 = get (i), y2 = get (i + 1), y3 = get (i + 2);
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    };

    if (looping && (pos >= b || pos < a - 1.0))
    {
        pos = a;
        fadeIn = 0.0f;
    }

    bool ended = false;

    for (int k = 0; k < numSamples; ++k)
    {
        if (pos >= size)
        {
            ended = true;
            break;
        }

        gainNow = stopping ? std::max (0.0f, gainNow - gainStep) : std::min (1.0f, gainNow + gainStep);
        rawMix += juce::jlimit (-mixStep, mixStep, wantRaw - rawMix);
        fadeIn = std::min (1.0f, fadeIn + (float) (1.0 / fadeLen));

        float edge = fadeIn;
        if (looping && b - pos < fadeLen)
            edge = std::min (edge, (float) ((b - pos) / fadeLen));

        const float tunedS = at (tunedV, pos), rawS = at (rawV, pos);
        const float v = (tunedS + (rawS - tunedS) * rawMix) * gainNow * edge * level;

        if (left != nullptr)  left[k] += v;
        if (right != nullptr) right[k] += v;

        pos += step;

        if (looping && pos >= b)
        {
            pos = a + (pos - b);
            fadeIn = 0.0f;
        }

        if (stopping && gainNow <= 0.0f)
            break;
    }

    posSecs.store (std::min (pos, size) / t->rate);

    if (ended || (stopping && gainNow <= 0.0f))
    {
        playing.store (false);
        wantStop.store (false);
    }

    passes.fetch_add (1);
    inside.store (false);
}

} // namespace gigrig
