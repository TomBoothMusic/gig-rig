#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "effects/Oversampler.h"
#include "QueuedWriter.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace gigrig
{

/** The master player (28 Dec 2026, Tom: "a little player ... I could literally use it like a DAW. I could scroll through
    and play through sections and watch it hit the limiters and the compressors ... and when I'm happy with the mix, hit
    record and play it through"; docs/recording.md, "Mastering a recording again").

    Every recording that writes the recording mix also writes the same mix from just BEFORE the recording mix's mastering
    chain ("Recording mix before mastering", a stereo file). This player plays that file back into the recording mix at
    that same place, so the chain, its level, its meters, the phone feed and Hear all work on it as they work on the live
    mix. Nothing has to be built again first (the loops are in the file), so it can start anywhere: a tap on the timeline
    is a jump, a section can go round and round, and the master can be written again as often as Tom likes. To change the
    mix itself (a channel's EQ, a send) the full virtual soundcheck is still the way (Soundcheck, SoundcheckDeck).

    **Rec** writes what leaves the chain to a new file "Master <date> <time>.wav" in the same recording's folder: the
    section if one is marked, otherwise the whole recording. It starts two seconds early where it can (so the
    compressors are already working at the first sample kept), leaves out the chain's own delay, and is the same length
    as what it masters. Nothing of the recording is ever changed or written over.

    Threads: a background thread reads the file, brings it to the interface's rate and fills a queue; the sound thread
    only empties it (replace) and queues the master (take); a QueuedWriter writes the master. Message thread for the rest.
    **Not open, replace() reads one flag and changes nothing** (a check). */
class MasterPlayer final : private juce::Thread
{
public:
    /** The name of the file the player plays (the track name in a recording; the file is "NN <this>.wav"). Never rename:
        recordings on Tom's drive are found by it. */
    static constexpr const char* preMasterTrack = "Recording mix before mastering";
    /** The start of every master's file name. Never rename. */
    static constexpr const char* masterPrefix = "Master ";
    static constexpr const char* beingWritten = " (being written)";     // a master not yet finished: never rename (Drive upload skips it)

    MasterPlayer();
    ~MasterPlayer() override;

    /** The file before mastering in a recording's folder, or a file that does not exist. */
    static juce::File preMasterIn (const juce::File& recordingFolder);
    /** The masters written into a recording's folder, oldest first. */
    static juce::Array<juce::File> mastersIn (const juce::File& recordingFolder);

    //==============================================================================
    // Message thread.

    /** The interface (re)opened. Closes anything open. */
    void prepare (double sampleRate, int maxBlock);

    /** Opens a recording, paused at its start. Returns an error, or an empty string. */
    juce::String open (const juce::File& recordingFolder, bool ownThreads = true);
    /** Stops, closes the file and hands the recording mix back to the live mix. A master being written is kept, cut short. */
    void close();

    bool isOpen() const noexcept                { return opened.load(); }
    /** The recording open (its folder's name), or empty. */
    juce::String name() const                   { return opened.load() ? current : juce::String(); }
    juce::File folder() const                   { return opened.load() ? where : juce::File(); }
    double lengthSeconds() const noexcept       { return lengthSecs; }
    double positionSeconds() const noexcept     { return posNow.load (std::memory_order_relaxed); }
    bool isPlaying() const noexcept             { return opened.load() && running.load(); }

    void play();
    void pause();
    /** Jumps to a point (seconds), playing on if it was playing. */
    void seek (double seconds);

    /** Marks a section (seconds); an end at or before the start clears it. */
    void setSection (double fromSeconds, double toSeconds);
    double sectionStart() const noexcept        { return secA; }
    double sectionEnd() const noexcept          { return secB; }
    bool hasSection() const noexcept            { return secB > secA; }
    /** The section goes round and round (only while one is marked). */
    void setLoop (bool on);
    bool isLooping() const noexcept             { return loop; }

    /** Writes a new master: the section if one is marked, else the whole recording. 'chainDelay' is the mastering
        chain's own delay in samples at the interface's rate (left out of the file). Returns an error, or empty. */
    juce::String startMaster (int chainDelay);
    /** Stops writing; what was written is kept, and its name says it was cut short. */
    void stopMaster();
    bool isMastering() const noexcept           { return mastering.load(); }
    /** How much of the master is written, 0 to 1. */
    double masterDone() const noexcept;
    /** The last master written (or being written). */
    juce::File lastMaster() const               { return lastFile; }

    /** Deletes the last master written (Tom, 28 Dec 2026: Keep or Discard). Never while one is being written. */
    juce::String discardLast();

    /** A few times a second: closes a finished master, and notices the end of the recording. */
    void tick();

    /** The picture on the timeline: the loudest point of each of 'peakBins' stretches, 0 to 1 (empty until read). */
    static constexpr int peakBins = 600;
    std::vector<float> peaks() const;
    bool peaksReady() const noexcept            { return peaksDone.load(); }
    /** For the self-test (opened with ownThreads false): reads the picture now. */
    void scanPeaksNow()                         { scanPeaks(); }
    /** For the self-test: fills the queue now, as the background thread does. */
    void fillNow();

    /** The last thing the player did, in words for the screens. */
    juce::String lastWords() const              { return words; }
    int missedBlocks() const noexcept           { return missed.load(); }
    juce::String reportText() const;

    //==============================================================================
    // Sound thread.

    /** While open: puts the recording (or silence, paused) into the recording mix's two buffers and returns true.
        Not open: returns false and touches nothing. */
    bool replace (float* left, float* right, int numSamples) noexcept;
    /** After the mastering chain and its level: the finished sound, kept while a master is being written. */
    void take (const float* left, const float* right, int numSamples) noexcept;

private:
    class PeakScan;

    void run() override;
    bool pump();
    void scanPeaks();
    /** Holds the sound (fading it out), empties the queue and reads on from 'seconds'. */
    void restartAt (double seconds);
    void fadeAndHold();
    void closeMaster (bool cutShort);

    double rate = 0.0, fileRate = 48000.0, lengthSecs = 0.0;
    int block = 0;
    juce::String current, words;
    juce::File where, lastFile, finalFile;
    bool threads = true;

    juce::AudioFormatManager formats;
    std::unique_ptr<juce::AudioFormatReader> reader;            // the reading thread, under readLock
    std::array<juce::WindowedSincInterpolator, 2> resamplers;
    std::array<std::vector<float>, 2> stage, resampled;
    std::vector<double> stagePos, resampledPos;
    juce::AudioBuffer<float> readBuf;
    int staged = 0;
    juce::int64 readPos = 0, fileLength = 0, readEnd = 0, loopFrom = 0;
    bool readerDone = false, readLoops = false;
    juce::CriticalSection readLock;                             // message thread and reading thread, never the sound thread

    double secA = 0.0, secB = 0.0;
    bool loop = false;

    // ---- the queue (sound frames at the interface's rate, with where in the file each came from) ----
    juce::SpinLock lock;                                        // the message thread holds it only to empty or swap things
    juce::AbstractFifo fifo { 16 };
    std::array<std::vector<float>, 2> ring;
    std::vector<double> ringPos;
    int primeFrames = 0;
    bool primed = false;                                        // sound thread (and the message thread under lock)
    float gain = 0.0f;                                          // sound thread

    std::atomic<bool> opened { false }, running { false }, fadeOut { false }, faded { false }, ended { false }, atEnd { false };
    std::atomic<int> missed { 0 };
    std::atomic<double> posNow { 0.0 };

    // ---- the master being written ----
    std::unique_ptr<QueuedWriter> writer;                       // swapped under lock
    juce::TimeSliceThread writeThread { "Master writer" };
    std::array<fx::HalfBand, 2> down;
    std::array<std::vector<float>, 2> half;
    std::array<float, 2> carry {};
    bool haveCarry = false;
    bool masterFed = false;                                     // sound thread (and startMaster under lock): the player has fed the chain since Rec
    int factor = 1;
    std::atomic<bool> mastering { false }, masterFull { false };
    std::atomic<juce::int64> masterWritten { 0 };
    juce::int64 masterSkip = 0, masterTarget = 0, skipped = 0;  // sound frames
    std::atomic<juce::int64> masterLost { 0 };

    // ---- the picture ----
    std::unique_ptr<PeakScan> scanner;
    mutable juce::SpinLock peakLock;
    std::vector<float> peakList;
    std::atomic<bool> peaksDone { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterPlayer)
};

} // namespace gigrig
