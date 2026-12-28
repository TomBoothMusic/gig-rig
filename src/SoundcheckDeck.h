#pragma once

#include "LoopReplay.h"
#include "Soundcheck.h"

#include <functional>
#include <vector>

namespace gigrig
{

/** The soundcheck controls (18 Dec 2026, Tom's ask; docs/recording.md, "The soundcheck controls"): play, pause, the
    previous and next song, a tap on a song to go there, and Repeat (this song again and again), for a virtual soundcheck
    while Tom walks the room with the EQ open. Its little floating panel is drawn by the remote page (remote/core.js,
    "the soundcheck controls"); everything it decides is decided here.

    The songs come from the recording's own "Looper presses.txt": every song load noted while it was recorded is a
    marker (LoopReplay::markers). Nothing new is written while recording.

    **Why a song's start and not any point:** the loops of a soundcheck are built afresh by making Tom's presses again
    (LoopReplay). A song load clears every track, so the start of a song is a clean place to begin: nothing that came
    before it is needed. Picked up in the middle of a song, the loops recorded earlier in that song would be missing.
    So:
    - Pause holds the place. Play picks up there if no loop was started in that song before it (or the soundcheck plays
      without its loops); otherwise it starts that song again, and says so.
    - Previous goes to the start of this song, or to the song before if this one began less than three seconds ago.
      Next goes to the start of the next song (round to the first if the recording plays round and round).
    - Repeat plays this song to its end and starts it again, for as long as Repeat is on. Each start is a fresh start
      (about a fifth of a second of quiet), never a loop of sound with Tom's presses out of step.

    No screen, no audio thread: message thread only. The audio side is Soundcheck's (start part way in, stop at a
    point) and LoopReplay's (arm part way in). */
class SoundcheckDeck
{
public:
    /** Starts the named recording from a point (seconds). Empty answer = playing. */
    using Starter = std::function<juce::String (const juce::String& name, bool roundAndRound, bool withLoops, double fromSeconds)>;

    SoundcheckDeck (Soundcheck&, Starter);

    /** Where a recording of this name is kept (for one started some other way, which the controls take over). */
    std::function<juce::File (const juce::String&)> folderFor;
    /** The name Tom sees for a song noted in a recording (the file holds the song's own name: a built-in layout's
        song reads "Dirty Slap" there but is shown as "General set-up"). Words only: the file and the loading keep the noted name. */
    std::function<juce::String (const juce::String&)> shownName;
    /** Starts the named recording from a point with the looper left out (its kicks, switches and pedal still made). Not set:
        the starter without its footwork. */
    std::function<juce::String (const juce::String& name, double fromSeconds)> listener;

    /** Starts a recording from its start (the old Virtual soundcheck button). Forgets any pause. */
    juce::String play (const juce::String& name, const juce::File& folder, bool roundAndRound, bool withLoops);
    /** Stops, and forgets the place: the sockets hear what is plugged in. */
    void stop();

    juce::String pause();
    /** Play after Pause. Returns an error, or empty; what it did is in lastWords(). */
    juce::String resume();
    juce::String next();
    juce::String previous();
    /** Goes to the start of the n-th song (from 0). */
    juce::String jumpTo (int marker);
    void setRepeat (bool on);
    /** A song's start, moved (Tom, 28 Dec 2026: "scrub the timestamp along and place it right before the song starts ...
        put up barriers so that it can't be scrubbed past the first looper press"). A song opened in the songbook a minute
        before it was played starts, in every jump, Repeat and Rec, at the moved start: never before where the song was
        opened and never after its first looper press (startLimits). Kept in the recording's folder in "Song starts.txt"
        (lines "<opened at, seconds> = <start, seconds>": on Tom's disk, never rename), so the original time is never lost
        and "Looper presses.txt" is never touched. */
    static constexpr const char* startsFile = "Song starts.txt";
    juce::String setStart (int marker, double seconds);
    juce::String resetStart (int marker);
    /** Where song n starts (its moved start, or where it was opened). */
    double startOf (int marker) const;
    /** The earliest and latest a song's start may be. */
    void startLimits (int marker, double& earliest, double& latest) const;

    /** The listening cursor (Tom, 28 Dec 2026: "scrub to the start of each instrument and tweak each instrument
        individually"): plays from any point with the looper left out (the live inputs, kicks, switches and pedal only),
        so nothing has to be built again. Any jump to a song's start brings the loops back. Rec is refused meanwhile. */
    juce::String listenAt (double seconds);
    bool isListening() const noexcept       { return listening; }

    /** The soundcheck goes silent at the end of the song it is in (a soundcheck's Rec from where it is playing). */
    void stopAtSongEnd()                    { armRepeat(); }

    /** A few times a second: Repeat's next start, and noticing that the soundcheck was stopped some other way. */
    void tick();

    bool isPaused() const noexcept          { return paused; }
    bool isRepeating() const noexcept       { return repeat; }
    /** The recording in the controls' hands (playing or paused), or empty. */
    juce::String name() const               { return current; }
    /** That recording's folder (none when nothing is in hand). */
    juce::File recordingFolder() const      { return current.isEmpty() ? juce::File() : folder; }
    /** Counts every start and jump (a pass of the remembered moves begins at each). */
    int startCount() const noexcept         { return jumps; }
    /** Where it is (paused: where it was held), in seconds. */
    double positionSeconds() const;
    double lengthSeconds() const noexcept   { return length; }
    const std::vector<LoopReplay::Marker>& markers() const noexcept { return marks; }
    /** The song the position is in (an index into markers()). */
    int markerAt (double seconds) const;
    int currentMarker() const               { return markerAt (positionSeconds()); }
    /** The last thing the controls did, in words for the screens. */
    juce::String lastWords() const          { return words; }
    juce::String reportText() const;

private:
    void showNames();
    juce::String startAt (double seconds, bool listen = false);
    void readStarts();
    void writeStarts() const;
    double endOf (int marker) const;
    void armRepeat();

    Soundcheck& check;
    Starter starter;

    juce::String current, words;
    juce::File folder;
    LoopReplay::Tape tape;
    std::vector<LoopReplay::Marker> marks;
    std::vector<double> begins;             // one a marker: its moved start, or under 0 = where it was opened
    bool round = true, withLoops = true, paused = false, repeat = false, listening = false;
    double pausedAt = 0.0, length = 0.0;
    int repeatMarker = -1, repeats = 0, jumps = 0;
};

} // namespace gigrig
