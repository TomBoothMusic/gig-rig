#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "VocalTune.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace gigrig
{

/** The Tune vocal page's engine (28 Dec 2026, Tom: subtle automatic pitch correction on a recording's raw vocal,
    before a remix; docs/vocal-tune.md).

    One raw file of one recording is open at a time, and one song of it: the songs are the song loads noted while it
    was recorded (LoopReplay::markers), so each song has its own key. A song is read into memory, its pitch worked out
    once (tune::analyse) on a background thread, and every turn of a knob re-sings it there (tune::shiftCurve,
    tune::render: about a second for a five-minute song at 96 kHz). The page plays it SOLO on OUT 1 and 2 while Tom
    listens (Tom: "play back the vocal on its own, and I could adjust the settings"), with a Tuned / Original switch
    and a phrase played round and round.

    **The raw file is never written.** Keep writes the song into "<raw name> tuned.wav" beside it (a byte-for-byte copy
    of the raw file the first time), sample for sample in place, so the tuned file is always exactly as long as the raw
    one and in time with every other file of the recording; everywhere the song was not moved its bytes are the raw
    file's own. "Tuned vocals.txt" in the recording's folder says which songs were kept with which settings, and
    whether the soundcheck plays the tuned file in that socket (use = tuned) or the raw one (use = raw): fileToPlay(),
    asked by Soundcheck::sourcesIn. Its words are on Tom's disk: never rename them, only add.

    Threads: everything here is for the message thread except addTo() and sounding() (the sound thread) and the
    worker (its own thread). The sound thread only reads a buffer handed to it whole; a buffer it may still be reading
    is freed only once it has finished a block since (retired in tick()). */
class VocalTuning final : private juce::Thread
{
public:
    static constexpr double maxPieceSeconds = 480.0;    // a song longer than this (or a recording with no songs) is cut into pieces
    static constexpr double leaseSeconds = 3.0;         // the page says it is still open once a second; without it playing stops
    static constexpr double closeAfterSeconds = 600.0;  // and after this long the song's memory is let go

    //==============================================================================
    // The recording's own list, "Tuned vocals.txt". Any thread but the sound thread.

    static juce::File listFile (const juce::File& recordingFolder);
    /** "05 Vocal (raw for soundcheck).wav" -> "05 Vocal (raw for soundcheck) tuned.wav". */
    static juce::String tunedNameFor (const juce::String& rawName);
    /** The file the soundcheck plays for a raw file: its tuned copy when the list says use = tuned and the copy is there
        and as long as the raw file, else the raw file itself. */
    static juce::File fileToPlay (const juce::File& recordingFolder, const juce::File& rawFile);

    struct Vocal
    {
        juce::String file;      // the raw file's name
        int socket = -1;        // 0-based
    };
    /** The raw files of a recording, from its "soundcheck:" lines (the raw names, never a tuned copy). */
    static std::vector<Vocal> vocalsIn (const juce::File& recordingFolder);

    struct Song
    {
        double from = 0.0, to = 0.0;    // seconds of the file
        juce::String name;
        bool kept = false;              // written into the tuned file
        bool hasSettings = false;
        tune::Settings settings;
    };

    VocalTuning();
    ~VocalTuning() override;

    //==============================================================================
    // Message thread.

    /** The interface (re)opened: stops playing. */
    void prepare (double deviceRate);

    /** Opens a raw file of a recording (by the recording folder and the raw file's name) on its first song. */
    juce::String open (const juce::File& recordingFolder, const juce::String& rawFile);
    void close();
    bool isOpen() const noexcept                { return opened; }

    /** Reads song 'index' and works out its pitch (on the worker). A song never tuned starts with Find key's answer. */
    juce::String pickSong (int index);
    /** Turns the knobs: the song is sung again on the worker (the last of several quick turns wins). */
    juce::String setSettings (const tune::Settings&);
    /** Sets Key, Scale and Ref from the song's own notes. */
    juce::String findKey();
    /** Writes this song, as now tuned, into the tuned file (made first as a copy of the raw file). */
    juce::String keep();
    /** Puts this song's raw sound back into the tuned file. */
    juce::String putBack();
    /** Which file the soundcheck plays in this socket from now on. */
    juce::String setUse (bool tuned);

    // The player: the vocal alone, on OUT 1 and 2.
    juce::String play (double fromSeconds);     // seconds of the SONG (0 = its start)
    void stop() noexcept                        { wantStop.store (true); }
    void setOriginal (bool raw) noexcept        { original.store (raw); }
    /** Plays [from, to) round and round (seconds of the song); to <= from: no loop. */
    void setLoop (double from, double to) noexcept;
    void setLevel (float db) noexcept           { levelDb.store (juce::jlimit (-40.0f, 12.0f, db)); }
    /** The page is still open (once a second). */
    void lease() noexcept                       { leasedAt = juce::Time::getMillisecondCounterHiRes(); }

    /** From AudioEngine::tick: hands a fresh take to the player, frees ones it has finished with, stops playing when the
        page went away or 'mustStop' (a recording or a soundcheck wants the outputs). */
    void tick (bool mustStop);

    struct Status
    {
        bool open = false;
        juce::String recording, file, tuned;
        int socket = -1;
        std::vector<Song> songs;
        int song = -1;
        tune::Settings settings;
        bool useTuned = false, hasTuned = false;
        juce::String busy;              // "", "reading", "finding the pitch", "tuning", "writing"
        float progress = 0.0f;          // 0 to 1, of what is busy
        bool ready = false;             // the song is read and its pitch known
        juce::String error;             // the worker's last trouble
        tune::KeyGuess found;           // the song's own key, as Find key would set it
        int notes = 0, held = 0;        // the song's sung notes, and those left alone (an instrument in the mic, or under the Gate)
        double gateUsed = 0.0;          // dBFS
        double offBefore = 0.0, offAfter = 0.0;     // cents: the notes' average distance from the key, sung and tuned
        double songSeconds = 0.0;
        bool keptNow = false;           // this song as now set is what the tuned file holds
    };
    Status status() const;

    /** Live: playing, position (seconds of the song), the original switch, the loop, the level. */
    bool isPlaying() const noexcept             { return playing.load(); }
    double positionSeconds() const noexcept     { return posSecs.load(); }
    bool isOriginal() const noexcept            { return original.load(); }
    double loopFrom() const noexcept            { return loopA.load(); }
    double loopTo() const noexcept              { return loopB.load(); }
    float level() const noexcept                { return levelDb.load(); }
    float progress() const noexcept             { return progressNow.load(); }

    /** The picture: 'points' steps of [from, to) seconds of the song, each the sung and the tuned pitch (MIDI, 0 = no
        note), and whether that step is held (left alone). False before the pitch is known. */
    bool lines (double from, double to, int points, std::vector<float>& sungOut, std::vector<float>& tunedOut, std::vector<bool>& heldOut) const;

    juce::String reportText() const;

    /** For the self-test: no worker thread; runJobs() does what it would have done. */
    void withoutThread() noexcept               { ownThread = false; }
    void runJobs();
    /** Waits (up to ms) until the worker has nothing left to do. */
    bool waitIdle (int ms);

    //==============================================================================
    // Sound thread.

    bool sounding() const noexcept              { return playing.load (std::memory_order_relaxed); }
    /** Adds the vocal into the two outputs (either may be null). Never touches the heap or a lock. */
    void addTo (float* left, float* right, int numSamples) noexcept;

private:
    struct Take
    {
        std::shared_ptr<const std::vector<float>> raw, tuned;
        double rate = 48000.0;
    };
    struct Retired
    {
        std::shared_ptr<Take> take;
        juce::uint64 passes = 0;
    };

    void run() override;
    bool doJobs();                          // worker: one round of whatever is asked; false when nothing was
    void readSong (int generation);
    void sing (int generation);
    juce::String writeSong (bool tuned);
    void saveList();
    void loadList();
    std::vector<Song> songsOf (const juce::File& folder, double fileSeconds) const;
    static double offFromKey (const tune::Analysis&, const std::vector<float>& line, const tune::Settings&);

    // ---- message thread ----
    bool opened = false, ownThread = true;
    juce::File folder, rawFile;
    int socketNo = -1;
    double fileRate = 0.0;
    std::atomic<double> deviceRate { 0.0 };
    juce::int64 fileLength = 0;
    bool useTuned = false;
    std::vector<Song> songs;
    int songNow = -1;
    std::shared_ptr<Take> liveTake;
    std::vector<Retired> retired;
    double leasedAt = 0.0;

    // ---- shared with the worker, under 'lock' ----
    mutable std::mutex lock;
    int generation = 0;                     // which song the worker should have
    bool wantRead = false, wantSing = false;
    int wantWrite = 0;                      // 1 keep, 2 put back
    juce::String writeAnswer;
    bool writeDone = false;
    tune::Settings settings;
    std::shared_ptr<const std::vector<float>> songRaw;
    std::shared_ptr<const tune::Analysis> analysis;
    std::shared_ptr<const std::vector<float>> shift, line;
    std::shared_ptr<Take> pendingTake;
    tune::KeyGuess guess;
    double before = 0.0, after = 0.0;
    juce::String busyWord, error;
    tune::Settings sungWith;                // what the take in hand was sung with
    bool sung = false;
    std::shared_ptr<const std::vector<float>> sungTuned;
    // what the worker is to read or write, set by the message thread under the lock
    juce::File jobRaw, jobOut;
    double jobFrom = 0.0, jobTo = 0.0, jobRate = 0.0;
    bool jobAutoKey = false;

    std::atomic<float> progressNow { 0.0f };
    std::atomic<bool> working { false };
    juce::AudioFormatManager formats;

    // ---- the player ----
    std::atomic<Take*> forSound { nullptr };
    std::atomic<bool> inside { false };
    std::atomic<juce::uint64> passes { 0 };
    std::atomic<bool> playing { false }, wantStop { false }, original { false };
    std::atomic<double> posSecs { 0.0 }, loopA { 0.0 }, loopB { 0.0 }, seekTo { 0.0 };
    std::atomic<int> seekCount { 0 };
    std::atomic<float> levelDb { 0.0f };
    // sound thread only
    double pos = 0.0;
    int seekSeen = 0;
    float rawMix = 0.0f, gainNow = 0.0f, fadeIn = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalTuning)
};

} // namespace gigrig
