#include "Recovery.h"

#include "AudioEngine.h"
#include "SongBook.h"

#include <cstring>

namespace gigrig
{

namespace
{
    constexpr char loopMagic[8] = { 'G', 'R', 'L', 'O', 'O', 'P', '1', '\n' };
    constexpr int touchEveryMs = 5000;
    constexpr int giveUpAudioMs = 60000, giveUpHandMs = 20000;

    juce::File settingsFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig");
    }

    juce::String valueOf (const juce::StringArray& lines, const juce::String& key)
    {
        for (const auto& line : lines)
            if (! line.startsWithChar ('#') && line.upToFirstOccurrenceOf ("=", false, false).trim() == key)
                return line.fromFirstOccurrenceOf ("=", false, false).trim();

        return {};
    }

    /** A check number over the samples' bits: the same loop always gives the same number, a damaged file another. */
    void addToSum (juce::uint64& sum, const float* data, juce::int64 count) noexcept
    {
        for (juce::int64 i = 0; i < count; ++i)
        {
            juce::uint32 bits;
            std::memcpy (&bits, data + i, sizeof (bits));
            sum = (sum ^ bits) * 0x100000001b3ull;
        }
    }

    juce::String songNameOf (const SongSetup& song)
    {
        char name[sizeof (song.name) + 1] = {};
        std::memcpy (name, song.name, sizeof (song.name));
        return juce::String::fromUTF8 (name);
    }

    juce::String clock (juce::int64 ms)
    {
        return juce::Time (ms).toString (false, true, false, false);
    }

    bool writeTextSafely (const juce::File& file, const juce::String& text)
    {
        return file.getParentDirectory().createDirectory() && file.replaceWithText (text);
    }
}

//==============================================================================
namespace recovery
{
    juce::File defaultFolder()          { return settingsFolder().getChildFile ("Recovery"); }
    juce::File defaultSettingsFile()    { return settingsFolder().getChildFile ("recovery.txt"); }

    LastRun readRunning (const juce::File& folder)
    {
        LastRun last;
        const auto file = folder.getChildFile (runningFile);

        // linux/update.sh closed the app for a new build: not a crash, so an ordinary start.
        if (const auto onPurpose = folder.getChildFile (onPurposeFile); onPurpose.existsAsFile())
        {
            onPurpose.deleteFile();
            return last;
        }

        if (! file.existsAsFile())
            return last;

        const auto lines = juce::StringArray::fromLines (file.loadFileAsString());
        last.endedBadly = true;
        last.aliveMs = valueOf (lines, "alive").getLargeIntValue();
        last.build = valueOf (lines, "build");

        if (last.aliveMs <= 0)
            last.aliveMs = file.getLastModificationTime().toMilliseconds();     // a file cut short still says when

        return last;
    }

    bool writeRunning (const juce::File& folder, juce::int64 nowMs, const juce::String& build)
    {
        return writeTextSafely (folder.getChildFile (runningFile),
                                "# GigRig is running (docs/crash-recovery.md). This file goes when the app is closed the ordinary way.\n"
                                "alive = " + juce::String (nowMs) + "\nbuild = " + build + "\n");
    }

    bool isComeBack (const LastRun& last, juce::int64 nowMs) noexcept
    {
        const auto ago = nowMs - last.aliveMs;
        return last.endedBadly && ago >= 0 && ago <= (juce::int64) recentMinutes * 60 * 1000;
    }

    juce::String layoutMark (const SongSetup& song, const LooperOptions& options)
    {
        juce::String mark ("in");

        for (const auto& t : song.track)
            mark << " " << t.rcInputs;

        mark << "; sockets";

        for (const auto input : options.inputFor)
            mark << " " << input;

        mark << "; out " << options.outputMode;
        return mark;
    }

    //==============================================================================
    int Index::numLoops() const noexcept
    {
        int n = 0;

        for (const auto& t : track)
            n += t.file.isNotEmpty() ? 1 : 0;

        return n;
    }

    juce::String Index::toText() const
    {
        juce::String t ("# GigRig crash recovery: the loops that were finished when this was written (docs/crash-recovery.md).\n"
                        "# The app writes and removes this by itself. Safe to delete.\n");
        t << "song = " << song << "\n";
        t << "layout = " << layout << "\n";
        t << "rate = " << juce::String (rate, 3) << "\n";
        t << "bar = " << bar << "\n";
        t << "bank = " << bank << "\n";
        t << "current track = " << currentTrack << "\n";
        t << "undo track = " << lastRecTrack << "\n";
        t << "saved = " << savedMs << "\n";

        for (int i = 0; i < numLoopTracks; ++i)
        {
            const auto& k = track[(size_t) i];

            if (k.file.isEmpty())
                continue;

            t << "track " << (i + 1) << " = " << k.file << " | length=" << k.length << " | phase=" << k.phase << " | lanes=" << k.lanes
              << " | overdub=" << (k.hasDub ? 1 : 0) << " | overdub hidden=" << (k.dubUndone ? 1 : 0) << " | hidden=" << (k.undone ? 1 : 0)
              << " | stopped=" << (k.stopped ? 1 : 0) << " | sum=" << juce::String::toHexString ((juce::int64) k.sum) << "\n";
        }

        return t;
    }

    bool Index::fromText (const juce::String& text, Index& into)
    {
        const auto lines = juce::StringArray::fromLines (text);
        into = {};
        into.song = valueOf (lines, "song");
        into.layout = valueOf (lines, "layout");
        into.rate = valueOf (lines, "rate").getDoubleValue();
        into.bar = valueOf (lines, "bar").getLargeIntValue();
        into.bank = valueOf (lines, "bank").getIntValue();
        into.currentTrack = valueOf (lines, "current track").getIntValue();
        into.lastRecTrack = valueOf (lines, "undo track").isEmpty() ? -1 : valueOf (lines, "undo track").getIntValue();
        into.savedMs = valueOf (lines, "saved").getLargeIntValue();

        for (int i = 0; i < numLoopTracks; ++i)
        {
            const auto value = valueOf (lines, "track " + juce::String (i + 1));

            if (value.isEmpty())
                continue;

            auto parts = juce::StringArray::fromTokens (value, "|", {});
            parts.trim();

            if (parts.isEmpty())
                continue;

            auto& k = into.track[(size_t) i];
            k.file = parts[0];
            parts.remove (0);

            // A loop file is only ever one of this folder's own: a name with a folder in it is not used.
            if (k.file.containsAnyOf ("/\\") || ! k.file.endsWithIgnoreCase (".loop"))
            {
                k = {};
                continue;
            }

            k.length = valueOf (parts, "length").getLargeIntValue();
            k.phase = valueOf (parts, "phase").getLargeIntValue();
            k.lanes = valueOf (parts, "lanes").getIntValue();
            k.hasDub = valueOf (parts, "overdub").getIntValue() != 0;
            k.dubUndone = valueOf (parts, "overdub hidden").getIntValue() != 0;
            k.undone = valueOf (parts, "hidden").getIntValue() != 0;
            k.stopped = valueOf (parts, "stopped").getIntValue() != 0;
            k.sum = (juce::uint64) valueOf (parts, "sum").getHexValue64();

            if (k.length <= 0 || k.lanes < 1 || k.lanes > maxLoopLanes)
                k = {};
        }

        return into.rate > 0.0;
    }

    //==============================================================================
    bool writeLoop (const juce::File& file, const Looper::KeptTrack& k, double rate, juce::uint64& sum)
    {
        if (k.length <= 0 || k.lanes < 1 || k.lanes > maxLoopLanes)
            return false;

        const auto part = file.getSiblingFile (file.getFileName() + ".part");
        part.deleteFile();
        sum = 0xcbf29ce484222325ull;

        {
            juce::FileOutputStream out (part);

            if (! out.openedOk())
                return false;

            out.write (loopMagic, sizeof (loopMagic));
            out.writeInt64 (juce::roundToInt (rate * 1000.0));
            out.writeInt64 (k.length);
            out.writeInt64 (k.lanes);
            out.writeInt64 (k.hasDub ? 1 : 0);

            const auto writeBuffer = [&] (const std::vector<float>& buffer)
            {
                if ((juce::int64) buffer.size() != k.length)
                    return false;

                // A piece at a time, with a breath between: the drive is never asked for one enormous write.
                constexpr juce::int64 piece = 1 << 18;

                for (juce::int64 at = 0; at < k.length; at += piece)
                {
                    const auto count = juce::jmin (piece, k.length - at);
                    addToSum (sum, buffer.data() + at, count);

                    if (! out.write (buffer.data() + at, (size_t) count * sizeof (float)))
                        return false;

                    juce::Thread::yield();
                }

                return true;
            };

            for (int l = 0; l < k.lanes; ++l)
                if (! writeBuffer (k.base[(size_t) l]))
                    return false;

            if (k.hasDub)
                for (int l = 0; l < k.lanes; ++l)
                    if (! writeBuffer (k.dub[(size_t) l]))
                        return false;

            out.writeInt64 ((juce::int64) sum);
            out.flush();

            if (out.getStatus().failed())
                return false;
        }

        if (! part.moveFileTo (file))
        {
            part.deleteFile();
            return false;
        }

        return true;
    }

    bool readLoop (const juce::File& file, const Index::Track& want, double rate, Looper::KeptTrack& into)
    {
        into = {};
        const auto buffers = (juce::int64) want.lanes * (want.hasDub ? 2 : 1);
        const auto expected = (juce::int64) sizeof (loopMagic) + 4 * 8 + buffers * want.length * (juce::int64) sizeof (float) + 8;

        if (want.length <= 0 || want.lanes < 1 || want.lanes > maxLoopLanes || ! file.existsAsFile() || file.getSize() != expected)
            return false;

        juce::FileInputStream in (file);

        if (! in.openedOk())
            return false;

        char magic[sizeof (loopMagic)] = {};

        if (in.read (magic, sizeof (magic)) != (int) sizeof (magic) || std::memcmp (magic, loopMagic, sizeof (magic)) != 0)
            return false;

        if (in.readInt64() != juce::roundToInt (rate * 1000.0) || in.readInt64() != want.length
              || in.readInt64() != want.lanes || in.readInt64() != (want.hasDub ? 1 : 0))
            return false;

        auto sum = 0xcbf29ce484222325ull;

        const auto readBuffer = [&] (std::vector<float>& buffer)
        {
            buffer.resize ((size_t) want.length);
            constexpr juce::int64 piece = 1 << 18;

            for (juce::int64 at = 0; at < want.length; at += piece)
            {
                const auto count = juce::jmin (piece, want.length - at);

                if (in.read (buffer.data() + at, (int) (count * (juce::int64) sizeof (float))) != (int) (count * (juce::int64) sizeof (float)))
                    return false;

                addToSum (sum, buffer.data() + at, count);
            }

            return true;
        };

        for (int l = 0; l < want.lanes; ++l)
            if (! readBuffer (into.base[(size_t) l]))
                return false;

        if (want.hasDub)
            for (int l = 0; l < want.lanes; ++l)
                if (! readBuffer (into.dub[(size_t) l]))
                    return false;

        if ((juce::uint64) in.readInt64() != sum || sum != want.sum)
            return false;

        // A sample that is not a number would be a damaged file that still added up: never played.
        for (int l = 0; l < want.lanes; ++l)
        {
            for (const auto x : into.base[(size_t) l])
                if (! std::isfinite (x))
                    return false;

            for (const auto x : into.dub[(size_t) l])
                if (! std::isfinite (x))
                    return false;
        }

        into.length = want.length;
        into.phase = want.phase;
        into.lanes = want.lanes;
        into.hasDub = want.hasDub;
        into.dubUndone = want.dubUndone;
        into.undone = want.undone;
        return true;
    }

    int readSet (const juce::File& folder, const juce::String& song, const juce::String& layout, double rate,
                 Looper::RestoreSet& into, juce::String& why)
    {
        into = {};
        const auto file = folder.getChildFile (indexFile);
        Index index;

        if (! file.existsAsFile())
        {
            why = "No loop had been finished and kept.";
            return 0;
        }

        if (! Index::fromText (file.loadFileAsString(), index) || index.numLoops() == 0)
        {
            why = "No loop had been finished and kept.";
            return 0;
        }

        if (index.song.trim() != song.trim())
        {
            why = "The loops were made in \"" + index.song.trim() + "\", which is not the song loaded now.";
            return 0;
        }

        if (index.layout != layout)
        {
            why = "The song's looper layout is not the one the loops were made in.";
            return 0;
        }

        if (std::abs (index.rate - rate) > 0.5)
        {
            why = "The loops were made at " + juce::String (index.rate / 1000.0, 1) + " kHz and the interface now runs at " + juce::String (rate / 1000.0, 1) + " kHz.";
            return 0;
        }

        int count = 0, damaged = 0;

        for (int t = 0; t < numLoopTracks; ++t)
        {
            const auto& k = index.track[(size_t) t];

            if (k.file.isEmpty())
                continue;

            if (readLoop (folder.getChildFile (k.file), k, rate, into.track[(size_t) t]))
                ++count;
            else
            {
                into.track[(size_t) t] = {};
                ++damaged;
            }
        }

        song.copyToUTF8 (into.song, sizeof (into.song));
        into.rate = rate;
        into.bar = index.bar;
        into.bank = index.bank;
        into.currentTrack = index.currentTrack;
        into.lastRecTrack = index.lastRecTrack;

        why = damaged > 0 ? juce::String (damaged) + (damaged == 1 ? " loop's file was damaged and was left out." : " loops' files were damaged and were left out.") : juce::String();
        return count;
    }

    void removeLoops (const juce::File& folder)
    {
        folder.getChildFile (indexFile).deleteFile();

        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.loop"))
            f.deleteFile();

        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.part"))
            f.deleteFile();
    }
}

//==============================================================================
LoopKeeper::LoopKeeper (Looper& l, const juce::File& f) : looper (l), folder (f)
{
}

juce::String LoopKeeper::trouble() const
{
    const juce::ScopedLock sl (troubleLock);
    return troubleText;
}

void LoopKeeper::forget()
{
    for (auto& m : mine)
        m = {};

    indexDirty = indexWritten = false;
    onDisk.store (0);
}

void LoopKeeper::step (juce::int64 nowMs)
{
    // While a new song is on its way to the audio thread the tracks still hold the song before: wait for it.
    const auto asked = looper.songsAsked();

    if (! looper.songSettled())
        return;

    const auto song = looper.song();
    const auto name = songNameOf (song);
    const auto layout = recovery::layoutMark (song, looper.options());

    for (int t = 0; t < numLoopTracks; ++t)
    {
        auto& m = mine[(size_t) t];
        const auto v = looper.keptView (t);

        if (! v.hasBase)
        {
            // Cleared, or a new first recording is being made: the old loop is gone for good.
            if (m.file.isNotEmpty())
            {
                m.file.clear();
                indexDirty = true;
            }

            m.seenAudio = v.audio;
            m.everSeen = true;
            continue;
        }

        if (m.file.isEmpty() || v.audio != m.savedAudio)
        {
            if (! m.everSeen || v.audio != m.seenAudio)
            {
                m.everSeen = true;
                m.seenAudio = v.audio;
                m.seenAt = nowMs;
            }
            else if (v.quiet && nowMs - m.seenAt >= settleMs)
            {
                Looper::KeptTrack kept;
                juce::uint32 audio = 0;

                if (looper.copyTrack (t, kept, audio) && looper.songsAsked() == asked)
                {
                    const auto fileName = "Track " + juce::String (t + 1) + " - " + juce::String (++serial) + ".loop";
                    juce::uint64 sum = 0;

                    if (folder.createDirectory() && recovery::writeLoop (folder.getChildFile (fileName), kept, looper.sampleRateNow(), sum))
                    {
                        m.file = fileName;
                        m.savedAudio = audio;
                        m.saved = {};
                        m.saved.file = fileName;
                        m.saved.length = kept.length;
                        m.saved.phase = kept.phase;
                        m.saved.lanes = kept.lanes;
                        m.saved.hasDub = kept.hasDub;
                        m.saved.dubUndone = kept.dubUndone;
                        m.saved.undone = kept.undone;
                        m.saved.stopped = v.stopped;
                        m.saved.sum = sum;
                        indexDirty = true;
                        written.fetch_add (1);

                        const juce::ScopedLock sl (troubleLock);
                        troubleText.clear();
                    }
                    else
                    {
                        const juce::ScopedLock sl (troubleLock);
                        troubleText = "The drive would not take a loop's file, so loops are not being kept.";
                        m.seenAt = nowMs + 5000;        // not again for a few seconds
                    }
                }
            }
        }

        if (v.meta != m.savedMeta)
        {
            m.savedMeta = v.meta;
            indexDirty = indexDirty || m.file.isNotEmpty();
        }
    }

    bool any = false;

    for (const auto& m : mine)
        any = any || m.file.isNotEmpty();

    const auto transport = looper.keptTransport();

    if (any && (transport.bar != lastTransport.bar || transport.bank != lastTransport.bank
                  || transport.currentTrack != lastTransport.currentTrack || transport.lastRecTrack != lastTransport.lastRecTrack))
        indexDirty = true;

    lastTransport = transport;

    if (indexDirty && looper.songsAsked() == asked && looper.songSettled())
        if (writeIndex (name, layout, nowMs))
            indexDirty = false;
}

bool LoopKeeper::writeIndex (const juce::String& song, const juce::String& layout, juce::int64 nowMs)
{
    recovery::Index index;
    index.song = song;
    index.layout = layout;
    index.rate = looper.sampleRateNow();
    index.bar = lastTransport.bar;
    index.bank = lastTransport.bank;
    index.currentTrack = lastTransport.currentTrack;
    index.lastRecTrack = lastTransport.lastRecTrack;
    index.savedMs = nowMs;

    for (int t = 0; t < numLoopTracks; ++t)
    {
        const auto& m = mine[(size_t) t];

        if (m.file.isEmpty())
            continue;

        auto& k = index.track[(size_t) t];
        k = m.saved;

        // The file is still the loop as it stands: where it sits against the others and what is hidden are as now.
        // (Otherwise an overdub is being made on top of it, and the file is the loop as it was before that.)
        if (const auto v = looper.keptView (t); v.hasBase && v.audio == m.savedAudio)
        {
            k.phase = v.phase;
            k.undone = v.undone;
            k.dubUndone = v.dubUndone;
            k.stopped = v.stopped;
        }
    }

    const auto file = folder.getChildFile (recovery::indexFile);
    const int loops = index.numLoops();

    if (loops == 0)
    {
        if (indexWritten || file.existsAsFile())
            recovery::removeLoops (folder);

        indexWritten = false;
        onDisk.store (0);
        return true;
    }

    if (! writeTextSafely (file, index.toText()))
    {
        const juce::ScopedLock sl (troubleLock);
        troubleText = "The drive would not take the list of loops, so loops are not being kept.";
        return false;
    }

    indexWritten = true;
    onDisk.store (loops);

    // Only now, with the new list in place, do the files it no longer names go.
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.loop"))
    {
        bool named = false;

        for (const auto& k : index.track)
            named = named || k.file == f.getFileName();

        if (! named)
            f.deleteFile();
    }

    return true;
}

//==============================================================================
Recovery::Recovery (AudioEngine& e, SongBook& b, const juce::File& f, const juce::File& s)
    : juce::Thread ("GigRig crash recovery"), engine (e), book (b), folder (f), settings (s), keeper (e.looper(), f)
{
}

Recovery::~Recovery()
{
    stopTimer();
    stopThread (15000);
}

void Recovery::begin (bool withThread, juce::int64 nowMs)
{
    if (begun)
        return;

    begun = true;
    startedMs = nowMs;

    if (settings.existsAsFile())
    {
        const auto lines = juce::StringArray::fromLines (settings.loadFileAsString());

        if (const auto v = valueOf (lines, "keep loops"); v.isNotEmpty())
            keep.store (v == "yes");
    }

    const auto last = recovery::readRunning (folder);
    lastEndedBadly = last.endedBadly;
    lastAliveMs = last.aliveMs;
    lastBuild = last.build;
    comeBack = recovery::isComeBack (last, nowMs);

    folder.createDirectory();
    recovery::writeRunning (folder, nowMs, GIGRIG_BUILD_LABEL);
    touchedMs = nowMs;

    // The song that was loaded comes back at every start: its looper layout only, because the effects and the
    // mixer come back from their own memory, as they were (with whatever had been turned since the song loaded).
    if (const auto file = folder.getChildFile (recovery::songFile); file.existsAsFile())
    {
        songWanted = valueOf (juce::StringArray::fromLines (file.loadFileAsString()), "song");

        if (const int index = book.entryNamed (songWanted); songWanted.isNotEmpty() && index >= 0)
        {
            songCameBack = true;
            songShown = book.entry (index).shown();     // the screens' name ("General set-up"), not the layout's

            if (index != book.currentIndex())
                book.load (index, comeBack ? "back after the app stopped unexpectedly" : "the app started", false);
        }
    }

    if (book.numEntries() > 0)
        songWritten = book.currentEntry().name;

    if (comeBack && keep.load() && folder.getChildFile (recovery::indexFile).existsAsFile())
    {
        stage.store (Stage::waitingForAudio);
    }
    else
    {
        // Not a come-back: loops left from another night are never played.
        recovery::removeLoops (folder);
        loopsBack.store (comeBack ? 0 : -1);

        if (comeBack)
            loopsNote = keep.load() ? "No loop had been finished and kept." : "Keeping loops was switched off.";

        stage.store (Stage::done);
        keeping.store (true);
    }

    if (withThread)
    {
        startTimer (250);
        startThread (juce::Thread::Priority::low);
    }
}

void Recovery::endCleanly()
{
    stopTimer();
    stopThread (15000);

    if (! begun)
        return;

    folder.getChildFile (recovery::runningFile).deleteFile();
    recovery::removeLoops (folder);
    begun = false;
}

void Recovery::setKeepLoops (bool on)
{
    keep.store (on);
    saveSettings();
}

void Recovery::saveSettings() const
{
    writeTextSafely (settings, "# GigRig crash recovery (docs/crash-recovery.md)\nkeep loops = " + juce::String (keep.load() ? "yes" : "no") + "\n");
}

void Recovery::timerCallback()
{
    tick (juce::Time::currentTimeMillis());
}

void Recovery::run()
{
    while (! threadShouldExit())
    {
        work (juce::Time::currentTimeMillis());
        wait (250);
    }
}

void Recovery::tick (juce::int64 nowMs)
{
    if (! begun)
        return;

    if (nowMs - touchedMs >= touchEveryMs || nowMs < touchedMs)
    {
        touchedMs = nowMs;
        recovery::writeRunning (folder, nowMs, GIGRIG_BUILD_LABEL);
    }

    if (book.numEntries() > 0 && book.currentEntry().name != songWritten)
    {
        songWritten = book.currentEntry().name;
        writeTextSafely (folder.getChildFile (recovery::songFile),
                         "# GigRig: the song that was loaded last, loaded again at the next start (docs/crash-recovery.md)\nsong = " + songWritten + "\n");
    }

    switch (stage.load())
    {
        case Stage::waitingForAudio:
        {
            auto& looper = engine.looper();

            // Not before the Scarlett's start-up reopen: it prepares the looper again and would empty the tracks just filled.
            if (engine.isOpen() && ! engine.startUpReopenDue() && looper.sampleRateNow() > 0.0 && looper.songSettled())
            {
                const auto song = looper.song();
                wantSetup = song;
                wantSong = songNameOf (song);
                wantLayout = recovery::layoutMark (song, looper.options());
                wantRate = looper.sampleRateNow();
                stage.store (Stage::reading);       // the background thread reads the files
            }
            else if (nowMs - startedMs > giveUpAudioMs)
            {
                {
                    const juce::ScopedLock sl (noteLock);
                    loopsNote = "No audio device opened in the first minute, so the loops were not put back.";
                }

                loopsBack = 0;
                stage.store (Stage::done);
                keeping.store (true);
            }

            break;
        }

        case Stage::handing:
        {
            const int mask = engine.looper().restoreResult();

            if (mask >= 0)
            {
                int count = 0;

                for (int t = 0; t < numLoopTracks; ++t)
                    count += (mask >> t) & 1;

                loopsBack = count;

                if (count < readCount)
                {
                    const juce::ScopedLock sl (noteLock);
                    loopsNote = (count == 0 ? juce::String ("The looper was already in use or on another song, so nothing was put back.")
                                            : juce::String (readCount - count) + " did not fit the song's layout and stayed out.")
                                  + (loopsNote.isNotEmpty() ? " " + loopsNote : juce::String());
                }

                stage.store (Stage::done);
                keeping.store (true);
            }
            else if (nowMs - startedMs > giveUpAudioMs + giveUpHandMs)
            {
                {
                    const juce::ScopedLock sl (noteLock);
                    loopsNote = "The audio stopped before the loops could be put back.";
                }

                loopsBack = 0;
                stage.store (Stage::done);
                keeping.store (true);
            }

            break;
        }

        case Stage::none:
        case Stage::reading:
        case Stage::done:
            break;
    }
}

void Recovery::work (juce::int64 nowMs)
{
    if (stage.load() == Stage::reading)
    {
        Looper::RestoreSet set;
        juce::String why;
        const int count = recovery::readSet (folder, wantSong, wantLayout, wantRate, set, why);

        {
            const juce::ScopedLock sl (noteLock);
            loopsNote = why;
        }

        readCount = count;

        if (count > 0)
        {
            std::memcpy (set.song, wantSetup.name, sizeof (set.song));      // byte for byte the name the looper holds
            engine.looper().restore (set);
            stage.store (Stage::handing);
        }
        else
        {
            loopsBack = 0;
            stage.store (Stage::done);
            keeping.store (true);
        }

        return;
    }

    if (! keeping.load())
        return;

    if (keep.load())
        keeper.step (nowMs);
    else if (folder.getChildFile (recovery::indexFile).existsAsFile() || keeper.loopsOnDisk() > 0)
    {
        recovery::removeLoops (folder);     // switched off: nothing of a loop stays on the drive
        keeper.forget();
    }
}

juce::String Recovery::comeBackText() const
{
    if (! comeBack)
        return {};

    juce::String t ("Back after the app stopped unexpectedly at " + clock (lastAliveMs) + ".");
    t << (songCameBack ? " Song: \"" + (songShown.isNotEmpty() ? songShown : songWanted) + "\"." : songWanted.isNotEmpty() ? " The song \"" + songWanted + "\" is not in the list any more." : juce::String());

    juce::String note;

    {
        const juce::ScopedLock sl (noteLock);
        note = loopsNote;
    }

    switch (stage.load())
    {
        case Stage::waitingForAudio:    t << " Loops: waiting for the audio device."; break;
        case Stage::reading:
        case Stage::handing:            t << " Loops: being put back."; break;
        case Stage::none:
        case Stage::done:
            if (const int back = loopsBack.load(); back > 0)
                t << " " << back << (back == 1 ? " loop is back, stopped: All start plays it." : " loops are back, stopped: All start plays them.");
            else if (note.isEmpty())
                t << " No loops were put back.";

            if (note.isNotEmpty())
                t << " " << note;
            break;
    }

    return t;
}

juce::String Recovery::reportText() const
{
    juce::String t ("CRASH RECOVERY (docs/crash-recovery.md)\n");
    t << "  Keep loops: " << (keep.load() ? "on" : "off") << ". Loops on the drive now: " << keeper.loopsOnDisk()
      << ". Loop files written since the start: " << keeper.filesWritten() << ".\n";

    if (const auto why = keeper.trouble(); why.isNotEmpty())
        t << "  PROBLEM: " << why << "\n";

    if (comeBack)
        t << "  This start: " << comeBackText() << "\n";
    else if (lastEndedBadly)
        t << "  This start: the last run (build " << lastBuild << ") did not close the ordinary way, at " << juce::Time (lastAliveMs).toString (true, true, false, false)
          << ". That is more than " << recovery::recentMinutes << " minutes before this start, so it started fresh: nothing was put back.\n";
    else
        t << "  This start: an ordinary start (the last run was closed the ordinary way).\n";

    t << "  Song loaded at the start: " << (songCameBack ? "\"" + songWanted + "\" (the song loaded last)"
                                              : songWanted.isNotEmpty() ? "the first in the list (\"" + songWanted + "\" was loaded last and is not in the list any more)"
                                                                        : juce::String ("the first in the list (no song remembered yet)")) << "\n";
    return t;
}

} // namespace gigrig
