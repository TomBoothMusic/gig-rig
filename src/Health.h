#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace gigrig
{

/** The health list on the Rig screen (built 3 Dec 2026, docs/remote.md, "Rig"): one line per thing that has to be right
    before a gig, each green, amber or red, worked out from what the rig already knows. No screen and no disk in here:
    RemoteApi fills Inputs and the page draws the lines. Checked by src/BackupSelfTest.cpp (part "backup"). The ids are
    read by the page: never rename them, only add. */
namespace health
{
    enum Level { good = 0, check = 1, bad = 2, info = 3 };

    struct Line
    {
        juce::String id;        // "audio", "dsp", "late", "pedal", "disk", "backup", "restore", "lock", "notes"
        Level level = good;
        juce::String label;     // a short label: Audio, DSP, Late, Pedal, Disk, Backup, Restore, Lock
        juce::String text;      // in words
    };

    struct Inputs
    {
        bool audioOpen = false;
        juce::String device;
        double rate = 0.0;
        int buffer = 0;
        double dspPeak = 0.0;               // 0..1, the busiest block so far
        int lateBlocks = 0;                 // since the app started
        bool rc600 = false, board = false;
        double freeGb = -1.0;               // where recordings go; below 0: unknown
        juce::int64 newestBackupMs = 0;     // 0: none found
        juce::int64 nowMs = 0;
        juce::String restoreAtStart;        // what Backup::applyPending said at this start
        juce::String restorePending;        // a backup waiting for the next start
        bool locked = false;
    };

    std::vector<Line> lines (const Inputs&);
    Level worst (const std::vector<Line>&);
    juce::String reportText (const std::vector<Line>&);
}

/** Tom's notes for a later Claude (Tom, 2 Dec 2026): a box on the Rig screen whose words are kept in
    Documents/GigRig/Notes for Claude.txt (on Tom's disk: never rename it), backed up with the songs, and put at the top of
    the report so they arrive with it. */
namespace rignotes
{
    juce::File file();
    /** Set, the notes are kept here instead (the self-test does). */
    inline juce::File fileOverride;
    juce::String load();
    bool save (const juce::String& text);
    constexpr int maxLength = 20000;
}

} // namespace gigrig
