#pragma once

#include "Looper.h"

namespace gigrig::layout
{

/** A song's own looper layout as lines in its song file (built 27 Nov 2026 for the remote screen's
    arrangement builder; the guide is docs/remote.md and docs/songs.md).

    Until this, a looper layout was one of the built-in songs (TestSongs.cpp, copied from the
    RC-600 backup) and a song file could only borrow one by name ("looper = Wicked Game"). Now a
    song file may carry the whole layout itself, written by the builder on the tablet or phone:

        looper beats = 4
        looper order = record play overdub
        looper new track = waits for the bar
        looper track 1 = acoustic + stomp / free / in place / stops at once / level 100
        looper track 2 = bass / 4 bars / from its first bar / stops at the end of its loop / level 96
        looper switch 1.1 = track 1 / record play, hold undo
        looper switch 1.9 = all start stop
        looper link = switch 1.3 / track 1 / play stop
        looper link = track 1 plays / track 3 / record play

    "looper switch 1.3" is bank 1, switch 3. A link is something extra that happens: when a switch
    is pressed, or when a track starts to record or to play.

    THE WORDS ARE SAVED ON TOM'S DISK: never rename one, only add. Anything the words cannot say
    (an RC-600 function the looper does not copy) is kept as its RC-600 number: "rc 201".

    Inside the engine a layout is still a SongSetup holding RC-600 function numbers, exactly as
    before, so the looper itself did not change for this. All of this is pure text work, checked
    by src/RemoteSelfTest.cpp. */

/** One thing a switch can be given, for the builder's list. */
struct FunctionChoice
{
    const char* words;      // as saved in a song file: "record play, hold undo"
    const char* label;      // as shown: "Record, play, overdub. Hold: undo"
    int index;              // the RC-600's per-track function (0 = REC/PLAY1 ...), or -1 for one that is not about a track
    int code;               // not about a track: the RC-600 function number itself
};

const std::vector<FunctionChoice>& functionChoices();

/** The RC-600 function number for a per-track choice on a track (0 to 5, or -1 = the current track). */
int codeFor (const FunctionChoice&, int track) noexcept;

/** "track 3 / record play, hold undo", "all start stop", "nothing", "rc 201". */
juce::String functionWords (int rcCode);
/** False when the words are not understood. */
bool functionFromWords (const juce::String& words, int& rcCode);

/** "switch 1.3 / track 1 / play stop". Empty for an assign that is off. */
juce::String linkWords (const LoopAssign&);
bool linkFromWords (const juce::String& words, LoopAssign&);

/** "acoustic + stomp", "nothing". */
juce::String sourceWords (int rcInputs);
bool sourcesFromWords (const juce::String& words, int& rcInputs);

/** The whole layout as song-file lines (each starts "looper "). */
juce::StringArray toLines (const SongSetup&);

/** Puts a file's layout lines onto a layout. Lines it cannot use are added to problems and the
    layout keeps what it had there. Returns true if any line was used. */
bool fromLines (const juce::StringArray& lines, SongSetup& onto, juce::StringArray& problems);

/** The same layout for the remote screen, as numbers (the screen has the list of choices):
    { name, beats, recThenPlay, quantise, tempo,
      tracks: [ { inputs, bars, stop, ret, level } x6 ], banks: [ [9 codes], [9 codes] ],
      links: [ { src, tgt } ... ] }   (src and tgt are the RC-600's assign numbers) */
juce::var toJson (const SongSetup&);
/** Returns an error for the screen, or an empty string. */
juce::String fromJson (const juce::var&, SongSetup& onto);

/** The looper's safety check (Tom, 18 Dec 2026: "block any switch assignment that would cause issues for the software";
    docs/remote.md, "The looper's safety check"). On his RC-600 some songs lock up if switches are pressed in the wrong order and
    only pulling the power gets out. A layout here is checked for the ways a set of switch jobs can leave the looper with no
    way out at a gig:
      - "bank":  a switch goes to Bank 2 and nothing in Bank 2 comes back to Bank 1;
      - "links": combos that set each other off round a circle (track 2 starting starts track 3, which starts track 2 again),
                 or a combo on a track's own start that acts on that same track;
      - "stop N": track N can be recorded but no switch or combo can stop it (no Stop, Play/Stop, Clear or All start/stop).
    'taken' has a bit for each pedal switch (Pedal.h) whose own looper job never happens because the effects or the BASS
    switch have it (its combos still fire), for each bank (Taken, below). The screens refuse any change that ADDS one of these; a song that already has one
    still loads and plays (a song is never refused at a gig), and the report and the Switches screen say what is wrong.
    Pure, checked by src/RemoteSelfTest.cpp. */
struct Danger
{
    juce::String key;       // "bank", "links", "stop 3": the same problem has the same key
    juce::String words;     // a full sentence for the pop-up and the report
};

/** The switches the effects hold, bank by bank (28 Dec 2026). Since FX switches go by the looper's bank (27 Dec 2026) a
    switch can be the looper's in Bank 1 and an effect's in Bank 2: with one list for both banks the check took the bank
    switch itself, given an effect job in Bank 2 only, for a switch that never goes to Bank 2 at all, and let through the
    very thing it is there to stop (into Bank 2, and no way back). One number means the same in both banks. */
struct Taken
{
    juce::uint32 bank1 = 0, bank2 = 0;

    Taken() = default;
    Taken (juce::uint32 both) : bank1 (both), bank2 (both) {}
    Taken (juce::uint32 inBank1, juce::uint32 inBank2) : bank1 (inBank1), bank2 (inBank2) {}
};

std::vector<Danger> dangers (const SongSetup&, Taken taken = {});

/** What 'after' has wrong that 'before' did not. */
std::vector<Danger> newDangers (const SongSetup& before, Taken takenBefore, const SongSetup& after, Taken takenAfter);

/** The pop-up's text: "Not allowed: ..." with every danger's sentence. The page shows any refusal that starts with
    "Not allowed:" as a pop-up, not a passing message. */
juce::String refusal (const std::vector<Danger>&);

} // namespace gigrig::layout
