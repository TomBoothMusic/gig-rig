#pragma once

#include <juce_core/juce_core.h>

namespace gigrig::launch
{

/** Starting another program without disturbing the sound.

    Why this file exists (10 Dec 2026, a late block on the rig computer at the moment a folder button was pressed):
    the ordinary way to start a program on Linux, fork(), makes the system write-protect ALL of this app's memory for a
    moment so the new program can share it. The sound thread then has to fetch every page it writes to afresh, and waits
    while the system does the protecting: with the app's 2 to 3 GB that is one block of 20 to 30 ms. JUCE's
    File::startAsProcess, URL::launchInDefaultBrowser, File::revealToUser, ChildProcess and the native file chooser all
    use fork(). posix_spawn() starts a program without sharing the memory that way, so nothing is fetched and nothing waits.

    RULE: on Linux nothing in the app may call those JUCE functions. Use these instead. A check in the self-test
    ("no fork") reads the sources and fails if one comes back.

    All of these are for the message thread or a background thread, never the sound thread. */

/** True where starting a program the ordinary way disturbs the sound (Linux): there the app's own file chooser is used
    in place of the desktop's, which JUCE opens by starting a program. */
#if JUCE_LINUX
inline constexpr bool forkShy = true;
#else
inline constexpr bool forkShy = false;
#endif

/** Opens a folder, a file or a web address in whatever the desktop uses for it. Does not wait. */
bool open (const juce::String& fileOrAddress);
inline bool open (const juce::File& f)   { return open (f.getFullPathName()); }

/** What a program that was run to its end said and how it ended. */
struct Result
{
    bool started = false;       // false: the program is not there or could not be started
    bool finished = false;      // false with started true: it was still going at the time limit and was stopped
    int exitCode = -1;
    juce::String said;          // what it wrote (both its ordinary output and its complaints)
};

/** Runs a program with its words, waits for it up to the limit, and gives back what it said. The first word is looked
    for along the PATH. Nothing is passed through a shell unless the caller names one. `input` (a few lines at most) is
    what the program reads; empty, it reads nothing (on Windows it always reads nothing). Give a secret there, never as
    one of the words: words are visible to every program on the computer while it runs.
    `keepBytes` is how much of what it wrote is kept (the rest is read and dropped, so the program never waits on a
    full pipe). The usual 64 KB is plenty for a script's few lines; a web page is far bigger (19 Dec 2026: the rig
    computer's first real song search came back cut off at 64 KB and could not be read), so a caller that fetches one
    asks for more. */
Result run (const juce::StringArray& words, int limitMs, const juce::String& input = {}, int keepBytes = 65536);

} // namespace gigrig::launch
