#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include "Looper.h"

#include <array>
#include <atomic>

namespace gigrig
{

class AudioEngine;
class SongBook;

/** Crash recovery (built 3 Dec 2026, Tom's go-ahead; docs/crash-recovery.md is the guide).

    If the app dies in the middle of a set (a crash, a power cut, a pulled plug) and starts again, it comes back on
    the song that was loaded, and the loops that were finished come back too, stopped, ready for All start. The
    effects and the mixer already came back from their own memory files (effects-rack.txt, mixer.txt).

    How, in three parts, all in the app's settings folder under "Recovery" (never in a backup: Backup only copies the
    settings folder's own files):

      - "Running.txt" is written when the app starts, touched every few seconds and removed when the app is closed
        the ordinary way. Finding it at a start means the last run did not end the ordinary way; its last touch says
        when. A come-back only happens when that was a short while ago (recentMinutes): a rig switched off at the wall
        after a gig starts the next gig as a fresh start, with nothing put back.
      - "Last song.txt" names the loaded song. Every start loads it again (its looper layout only: the effects come
        back from the rack's own memory, as they always have).
      - "Loops.txt" and one "Track N - <number>.loop" file per finished loop. A background thread (never the audio
        thread) copies a loop out a moment after it was closed or an overdub finished, writes it to a new file, then
        writes Loops.txt again and removes the files it no longer names. So Loops.txt only ever names whole files.

    What does not come back: a recording or overdub that was still being made at that moment (the loop comes back as it
    was before that overdub), which loops were playing (all come back stopped), a looper layout that was being tried and
    not saved, a recording to disk (it stops, as after any restart), and break music that was playing.

    Tom's rules it keeps: the audio thread does no more than say what each track holds; keeping loops changes no sample
    (a check); switched off, nothing is written and the files are removed. The words in the three files are on Tom's
    disk: never rename them, only add. Checked by src/RecoverySelfTest.cpp (part "recover"). */
namespace recovery
{
    /** The default folder: <settings>/Recovery. */
    juce::File defaultFolder();
    /** The on/off memory: <settings>/recovery.txt ("keep loops = yes"). */
    juce::File defaultSettingsFile();

    constexpr const char* runningFile = "Running.txt";
    constexpr const char* songFile = "Last song.txt";
    constexpr const char* indexFile = "Loops.txt";
    /** Written by linux/update.sh just before it asks the app to close for a new build: the next start is an
        ordinary one, whatever Running.txt says. Removed when read. */
    constexpr const char* onPurposeFile = "Closed on purpose.txt";
    constexpr int recentMinutes = 15;

    /** What Running.txt said at a start. */
    struct LastRun
    {
        bool endedBadly = false;        // the file was there: the last run did not close the ordinary way
        juce::int64 aliveMs = 0;        // when it was last touched
        juce::String build;
    };

    LastRun readRunning (const juce::File& folder);
    bool writeRunning (const juce::File& folder, juce::int64 nowMs, const juce::String& build);
    /** True when the last run ended badly a short while ago: this start is a come-back in the middle of a set. */
    bool isComeBack (const LastRun&, juce::int64 nowMs) noexcept;

    /** A mark of everything in a looper layout that decides where a loop is recorded from and played to. Loops are
        only put back into the layout they were made in. */
    juce::String layoutMark (const SongSetup&, const LooperOptions&);

    /** Loops.txt, read. */
    struct Index
    {
        juce::String song, layout;
        double rate = 0.0;
        juce::int64 bar = 0, savedMs = 0;
        int bank = 0, currentTrack = 0, lastRecTrack = -1;

        struct Track
        {
            juce::String file;          // empty: no loop
            juce::int64 length = 0, phase = 0;
            int lanes = 1;
            bool hasDub = false, dubUndone = false, undone = false, stopped = false;
            juce::uint64 sum = 0;
        };

        std::array<Track, numLoopTracks> track;

        int numLoops() const noexcept;
        juce::String toText() const;
        static bool fromText (const juce::String&, Index&);
    };

    /** Writes one loop to a file (to a temporary file first, then moved into place). 'sum' is its check number. */
    bool writeLoop (const juce::File&, const Looper::KeptTrack&, double rate, juce::uint64& sum);
    /** Reads it back; false when the file is missing, cut short, or not the loop the index describes. */
    bool readLoop (const juce::File&, const Index::Track&, double rate, Looper::KeptTrack& into);

    /** Reads Loops.txt and its files for a looper that is set up for 'song' with 'layout' at 'rate'. Returns the
        number of loops read (0: 'why' says why not). */
    int readSet (const juce::File& folder, const juce::String& song, const juce::String& layout, double rate,
                 Looper::RestoreSet& into, juce::String& why);

    /** Removes Loops.txt and every loop file. */
    void removeLoops (const juce::File& folder);
}

//==============================================================================
/** Keeps the looper's finished loops on disk. step() does one round; the app calls it from a background thread
    four times a second, the self-test calls it directly. Never the audio thread. */
class LoopKeeper
{
public:
    LoopKeeper (Looper&, const juce::File& folder);

    /** One round: copies out what has changed and settled, writes the index, removes old files. */
    void step (juce::int64 nowMs);

    /** A loop is copied once nothing has been written into it for this long. */
    int settleMs = 400;

    int loopsOnDisk() const noexcept                { return onDisk.load(); }
    int filesWritten() const noexcept               { return written.load(); }
    juce::String trouble() const;                   // empty, or why the last write failed
    /** The files were removed from outside (keeping was switched off): start again from nothing. */
    void forget();

private:
    struct Mine
    {
        juce::String file;
        juce::uint32 savedAudio = 0, seenAudio = 0, savedMeta = 0;
        juce::int64 seenAt = 0;
        recovery::Index::Track saved;       // as it was when the file was written
        bool everSeen = false;
    };

    bool writeIndex (const juce::String& song, const juce::String& layout, juce::int64 nowMs);

    Looper& looper;
    juce::File folder;
    std::array<Mine, numLoopTracks> mine;
    Looper::KeptTransport lastTransport;
    juce::String lastSong;
    int serial = 0;
    bool indexDirty = false, indexWritten = false;
    std::atomic<int> onDisk { 0 }, written { 0 };
    mutable juce::CriticalSection troubleLock;
    juce::String troubleText;
};

//==============================================================================
/** The app's crash recovery: decides at the start whether this is a come-back, loads the last song, puts the loops
    back once the audio device is open, and keeps the files up to date while the app runs. Message thread, with one
    background thread for the files. */
class Recovery final : private juce::Timer,
                       private juce::Thread
{
public:
    Recovery (AudioEngine&, SongBook&, const juce::File& folder = recovery::defaultFolder(),
              const juce::File& settingsFile = recovery::defaultSettingsFile());
    ~Recovery() override;

    /** Call once, after the song book has loaded its first song. Reads Running.txt, loads the last song, and (with
        'withThread') starts the timer and the background thread. The self-test passes false and calls tick() and
        work() itself. */
    void begin (bool withThread = true, juce::int64 nowMs = juce::Time::currentTimeMillis());

    /** The app is closing the ordinary way: Running.txt and the loops go, the last song stays. */
    void endCleanly();

    void tick (juce::int64 nowMs);      // message thread: the last song, the touch, the come-back's progress
    void work (juce::int64 nowMs);      // background thread: reading loops back, keeping them

    bool keepsLoops() const noexcept                { return keep.load(); }
    void setKeepLoops (bool);

    /** True when this start followed a run that ended badly a short while ago. */
    bool cameBack() const noexcept                  { return comeBack; }
    /** True once the come-back has finished (or there was none): the loops are back, or it is known why not. */
    bool settled() const noexcept                   { return stage.load() == Stage::done || stage.load() == Stage::none; }
    /** One sentence about the come-back for the screens ("Back after a crash at 9:42 PM: ..."), or empty. */
    juce::String comeBackText() const;
    /** Empty, or why loops are not being kept. */
    juce::String trouble() const                    { return keeper.trouble(); }
    int loopsOnDisk() const noexcept                { return keeper.loopsOnDisk(); }

    juce::String reportText() const;

private:
    void timerCallback() override;
    void run() override;
    void saveSettings() const;

    enum class Stage { none, waitingForAudio, reading, handing, done };

    AudioEngine& engine;
    SongBook& book;
    juce::File folder, settings;
    LoopKeeper keeper;

    std::atomic<bool> keep { true };
    bool begun = false, comeBack = false, lastEndedBadly = false, songCameBack = false;
    juce::int64 lastAliveMs = 0, startedMs = 0, touchedMs = 0;
    juce::String lastBuild, songWritten, songWanted, songShown, loopsNote;
    std::atomic<int> loopsBack { -1 };  // -1: not known yet

    std::atomic<Stage> stage { Stage::none };
    std::atomic<bool> keeping { false };        // the keeper may write (never before the come-back is settled)
    juce::String wantSong, wantLayout;          // set on the message thread before stage = reading
    SongSetup wantSetup;
    double wantRate = 0.0;
    int readCount = 0;
    juce::String readWhy;                       // written by the background thread while stage == reading
    mutable juce::CriticalSection noteLock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Recovery)
};

} // namespace gigrig
