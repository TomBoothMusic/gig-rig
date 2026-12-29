#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "LoopReplay.h"

#include <atomic>
#include <functional>
#include <vector>

namespace gigrig
{

/** The client copy (29 Dec 2026, Tom's yes to "one button that takes a finished master, names it by song and date, and makes
    a small file to send"; docs/recording.md, "The client copy").

    A master ("Master <date> <time>.wav", written by the master player) is a 24-bit file at the recordings' rate: right for
    Tom, too big to send. The client copy is the same sound as an MP3 at 320 kbps, named "<song> - <date>.mp3", put in the
    same recording's folder (so Copy to USB and the Drive upload take it with the rest).

      - The song is the songbook song (or looper song) the master's section covers most of, from the recording's own
        "Looper presses.txt" (LoopReplay::markers). A master of the whole recording is "Whole recording" unless one song
        covers nearly all of it. The date is the recording's (its folder's name), never today's.
      - The sound is the master, 16 bits with TPDF dither, then handed to the `lame` program (or `ffmpeg` where lame is
        not there), started through launch::run at the lowest priority on this class's own thread. Neither there (the
        laptop, a rig not set up again), it keeps a 16-bit WAV of the master ("... (CD quality).wav") and says why.
      - **The master and every other file of the recording are never written to.** A copy that fails leaves nothing
        behind but its words. "Client copies.txt" in the recording's folder notes which master each copy came from
        (lines "<copy> = <master>"): on Tom's disk, never rename it or its layout.

    Message thread for everything public; the work is on this class's own thread. No sound thread comes near it. */
class ClientCopy final : private juce::Thread
{
public:
    static constexpr const char* listFile = "Client copies.txt";
    static constexpr const char* wholeName = "Whole recording";
    static constexpr int kbps = 320;

    ClientCopy();
    ~ClientCopy() override;

    // ---- names (no files touched; the self-test calls them) ----

    /** The section of a master, read from its file name ("Master 2026-12-29 10-00-00 (12 to 250 s).wav"); false = the whole. */
    static bool sectionOf (const juce::String& masterFileName, double& from, double& to);
    /** The song a stretch of a recording belongs to: the marker whose span covers most of it. Empty = no named song covers
        most of a whole recording. 'shown' names a looper song as the screens do (may be empty). */
    static juce::String songFor (const std::vector<LoopReplay::Marker>& marks, double from, double to, double length,
                                 const std::function<juce::String (const juce::String&)>& shown = {});
    /** "2026-12-29" from a recording's name, or empty. */
    static juce::String dateOf (const juce::String& recordingName);
    /** A name a file can have on any computer and a phone: no / \ : * ? " < > |, no dots or spaces at the ends. */
    static juce::String safeName (const juce::String& words);
    /** "<song> - <date>" for a master of a recording (no extension). */
    static juce::String nameFor (const juce::File& recordingFolder, const juce::File& master, double lengthSeconds,
                                 const std::function<juce::String (const juce::String&)>& shown = {});

    /** The client copy already made from this master (its file name), or empty. */
    static juce::String madeFrom (const juce::File& recordingFolder, const juce::String& masterFileName);

    // ---- making one ----

    /** Starts making the client copy of a master in a recording's folder. Returns an error, or empty. */
    juce::String start (const juce::File& recordingFolder, const juce::String& masterFileName,
                        const std::function<juce::String (const juce::String&)>& shown = {});

    struct Progress
    {
        bool running = false;
        double done = 0.0;          // 0..1
        juce::String now;           // "Making Made-up tune - 2026-12-29.mp3"
        juce::String result;        // what the last one came to
        juce::String file;          // the last client copy made (its name)
        bool failed = false;
    };
    Progress progress() const;

    /** Is a copy being made from this recording (so it must not be deleted)? */
    bool isWorkingOn (const juce::String& recordingName) const;
    /** For the self-test: waits for one to finish. */
    bool waitForIt (int milliseconds);

    /** The self-test: never look for lame or ffmpeg, always keep the WAV (so the check is the same on every computer). */
    static inline bool wavOnly = false;

    juce::String reportText() const;

private:
    void run() override;
    void finish (const juce::String& words, const juce::String& made, bool failed);

    juce::File folder, master, target;
    juce::String title, year;
    std::atomic<bool> running { false };
    std::atomic<double> done { 0.0 };

    mutable juce::CriticalSection textLock;
    juce::String nowText, resultText, lastFile, working, maker;
    bool lastFailed = false;
    int made = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClientCopy)
};

} // namespace gigrig
