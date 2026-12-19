#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <vector>

namespace gigrig
{

class AudioEngine;

/** The health warning and its history (built 4 Dec 2026, Tom's ask; docs/health-warning.md is the guide).

    Two jobs, both from figures the audio engine already counts:

      - **The warning.** When a block of audio came late or the driver counted a dropout (the sound very likely
        clicked), or a block used 175% or more of its time, or slow blocks in a row added up to as much (19 Dec 2026, Tom: was one
        block at 85%; see hotLoad), every screen shows a small chip for half a minute: red DROPOUT, amber DSP 180% or DSP x3. Tom's hope is never to see it.
      - **The history.** One line per day the rig ran, in the settings folder's "health-log.txt": how long it ran, how
        many dropouts, how many seconds close to overload, the busiest block, how many starts and how many came back
        after a crash. The Rig screen's History card and the report show the last days, and one sentence compares the
        last 7 days with the 30 before, so a set-up that is slowly getting worse is seen early (Tom: "before it gets
        to a point where I can't use it").

    Nothing here is on the audio thread and nothing here changes a sample: feed() is called once a second on the
    message thread with a copy of the counters. The words in health-log.txt are on Tom's disk: never rename them, only
    add. The file belongs to one computer (Backup::machineSettings). Checked by src/BackupSelfTest.cpp (part "backup"). */
class HealthLog
{
public:
    struct Day
    {
        juce::String date;      // "2026-12-04", the computer's own date
        int seconds = 0;        // with an audio device open
        int starts = 0;         // times the app started
        int crashes = 0;        // starts that came back after a crash (Recovery::cameBack)
        int late = 0;           // late blocks of audio
        int dropouts = 0;       // dropouts the driver itself counted
        int over = 0;           // blocks that took longer than their own time
        int hot = 0;            // seconds in which a block used hotLoad or more of its time
        int peak = 0;           // the busiest block, percent
        bool test = false;      // marked a test day by hand (18 Dec 2026): left out of the Trend, still listed

        int trouble() const noexcept    { return late + dropouts; }
    };

    /** A copy of the engine's counters (AudioEngine::dropoutStats), and the busiest block since the last copy. */
    struct Now
    {
        bool open = false;
        int late = 0, dropouts = -1, over = 0;      // dropouts -1: the driver does not count
        double load = 0.0;                          // 0..1 and beyond
        double behind = 0.0;                        // how far behind the sound thread fell, in blocks (AudioEngine::takeRecentBehind)
        int run = 0;                                // the most blocks over time in a row
        juce::int64 samples = -1;                   // samples the device has asked for since the app started (-1: not known)
        double rate = 0.0;                          // the sample rate it is open at
    };

    struct Warning
    {
        int level = 0;          // 0 none, 1 amber (close to overload), 2 red (the sound very likely clicked)
        juce::String label;     // the chip: "DROPOUT", "DSP 91%"
        juce::String text;      // in words
    };

    struct Trend
    {
        bool rising = false;
        juce::String text;      // empty: nothing to say yet
    };

    /** The amber chip's line and the health list's red line for DSP. 0.85 until 19 Dec 2026: the W1's 93-minute soak on
        build 611 (64 samples, every chain and the new effects on) raised it about 330 times, peaks to 146%, with not one
        late block. A block is counted late (red DROPOUT) when the next starts more than two blocks' time after it, so one
        block over about 200%; Tom asked for a warning before that, and that late blocks are what matter. */
    static constexpr double hotLoad = 1.75;
    /** ... or blocks over time back to back that leave the sound thread this far behind, in blocks (19 Dec 2026, Tom: a run of
        slow blocks can add up to a late one). The same line as hotLoad for one block alone. */
    static constexpr double hotBehind = 0.75;
    /** The short-changed link (11 Dec 2026: the CQ at 32 samples delivered two thirds of the sound and nothing said so):
        over shortWindowMs the device must ask for at least shortShare of the samples its rate calls for, and two
        windows running must fall short before it is trouble (a device that is just opening is not). */
    static constexpr double shortShare = 0.95;
    static constexpr int shortWindowMs = 4000;
    static constexpr int warnSeconds = 30;          // how long the chip stays after the last trouble
    static constexpr int keepDays = 400;
    static constexpr int startSeconds = 30;         // the start of a run, counted apart in the report (14 Dec 2026)
    static constexpr const char* fileName = "health-log.txt";

    /** Once a second, message thread. Counters that went down (a reset, a device opened again) start a new count
        and are never taken as trouble. */
    void feed (juce::int64 nowMs, const Now&);
    /** The app started; cameBack when it came back after a crash. */
    void noteStart (juce::int64 nowMs, bool cameBack);

    Warning warning (juce::int64 nowMs) const;
    /** Shows the chip for ten seconds with the word TEST, so its look can be seen without any trouble. Nothing is counted. */
    void showSample (juce::int64 nowMs) noexcept    { sampleMs = nowMs; }
    /** The last 7 days against the 30 before them. */
    Trend trend (juce::int64 nowMs) const;
    /** Marks a day ("2026-12-18"; empty = today) as a test day or takes the mark off (Tom's rig was crashed and
        restarted on purpose for a day of tests, and the Trend then read as trouble for a week). A test day is left
        out of both sides of the Trend and nothing else changes: its counts are kept and listed. False when the rig
        did not run that day. */
    bool markTest (juce::int64 nowMs, const juce::String& date, bool on);
    /** Days the rig ran, newest first. */
    std::vector<Day> days (int most) const;
    /** Since the app started. */
    int troubleThisRun() const noexcept             { return runTrouble; }
    int hotThisRun() const noexcept                 { return runHot; }
    int shortThisRun() const noexcept               { return runShort; }        // windows in which the link delivered too little sound
    int secondsThisRun() const noexcept             { return runSeconds; }      // seconds with a device open, counted as the days are
    /** The first startSeconds of sound this run (14 Dec 2026): dropouts, blocks over time, seconds close to overload. */
    int troubleAtStart() const noexcept             { return startTrouble + startOver + startHot; }
    /** While the red SOUND LOST chip is up (whether or not a DROPOUT is shown over it): the share of the sound the interface
        took, in percent. -1 when it is not up. The Rig screen's Audio line goes red on it (14 Dec 2026). */
    int soundLostPercent (juce::int64 nowMs) const noexcept  { return shortMs > 0 && nowMs - shortMs < warnSeconds * 1000LL ? lastShortPercent : -1; }

    juce::String toText() const;
    void fromText (const juce::String&);
    bool load (const juce::File&);
    bool save (const juce::File&);
    /** True when there is something a save would add; soon: trouble was noted, so it should not wait. */
    bool unsaved() const noexcept                   { return dirty; }
    bool unsavedTrouble() const noexcept            { return dirtyTrouble; }

    juce::String reportText (juce::int64 nowMs) const;

    static juce::String dateOf (juce::int64 ms);

private:
    Day& today (juce::int64 nowMs);

    std::vector<Day> all;       // oldest first
    bool haveLast = false;
    Now last;
    juce::int64 lastMs = 0, troubleMs = 0, hotMs = 0, sampleMs = 0;
    double partSeconds = 0.0;
    int runTrouble = 0, runHot = 0, lastHotPercent = 0, lastHotRun = 0, runSeconds = 0;
    juce::String lastTroubleWord;
    juce::int64 shortMs = 0, windowMs = 0, windowSamples = 0;
    int shortRunning = 0, runShort = 0, lastShortPercent = 100;
    int startTrouble = 0, startOver = 0, startHot = 0;
    bool dirty = false, dirtyTrouble = false;
};

/** Feeds the log from the engine once a second and saves it (a few seconds after trouble, otherwise every five
    minutes and when the app closes). Owned by the window. Message thread. */
class HealthWatch final : private juce::Timer
{
public:
    explicit HealthWatch (AudioEngine&);
    ~HealthWatch() override;

    /** After crash recovery has looked at the last run. */
    void begin (bool cameBack);

    HealthLog log;

private:
    void timerCallback() override;

    AudioEngine& engine;
    juce::File file;
    juce::int64 savedMs = 0, troubleSeenMs = 0;
};

/** The clock on every screen (4 Dec 2026, Tom's ask). The time is the computer's own, which keeps going when the rig is
    switched off (a small battery on its main board), follows daylight saving by itself and is set from the internet
    whenever the rig is online. For the day it is wrong anyway, Tom can shift what the screens show by hours and minutes:
    the shift is kept in the settings folder's "clock.txt" (on Tom's disk: never rename its key) and the computer's own
    clock is never touched, so nothing needs a password and the history's dates stay the computer's. */
namespace rigclock
{
    juce::File file();
    /** Set, the shift is kept here instead (the self-test does). */
    inline juce::File fileOverride;
    constexpr int maxShift = 14 * 60;               // minutes either way

    int shiftMinutes();
    bool setShift (int minutes);
    /** Minutes since midnight to show now, the shift included. */
    int minutesNow (juce::int64 nowMs);
    /** "7:42 pm" */
    juce::String text (int minutesSinceMidnight);
}

} // namespace gigrig
