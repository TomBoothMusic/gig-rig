#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace gigrig
{

/** The songbook inside the rig (built 19 Dec 2026, Tom's ask; the guide is docs/songbook.md).

    Words and chords for every song, shown by the page's Book screen full screen, with auto scroll, transpose,
    capo, zoom, folders (a song list for each act) and setlists (the songs of one gig, in order). It takes the
    place of Songbook Pro on the tablet, so no MIDI is needed: picking a song here loads its sounds and looper
    layout directly (onPick), and the board's PAGE switch turns the page and steps the list (foot()).

    Not to be mixed up with SongBook (SongBook.h), which is the rig's list of sounds and looper layouts. A chart
    here names one of those entries (or a program number, as Songbook Pro did), or neither, which is the general
    set-up.

    WHAT IS ON TOM'S DISK (never rename, only add):

      Documents/GigRig/Songbook/Songs/<Title> - <Artist>.txt   one song each, in ChordPro (below)
      Documents/GigRig/Songbook/Setlists/<name>.txt            "date = ..." then one "song = <file's name>" line each
                                                               (under a song, "transpose = 5" and "capo = 2": its key for that gig only)
      Documents/GigRig/Songbook/Folders.txt                    the folders' names, one a line, in order
      Documents/GigRig/Songbook/Deleted/                       where a deleted song or setlist goes: nothing is destroyed
      <settings>/songbook.txt                                  the screen's own choices (pause, start, sounds, the song and list last open)

    A SONG FILE is ChordPro, which other chord apps read too: chords in [square brackets] inside the words,
    {comment: Chorus} for a heading, {start_of_tab} ... {end_of_tab} for tab. A chord line over a line of words
    (the way most web sites write songs) is read as well, so pasted text needs no rewriting. The song's details
    are directives at the top:

      {title: ...} {artist: ...} {key: G} {capo: 2} {duration: 3:45} {tempo: 96}
      {x_rig_transpose: 2}      semitones up from the written key, 0 to 11
      {x_rig_zoom: 120}         text size, per cent
      {x_rig_pause: 10}         seconds before auto scroll moves (none = the book's own setting)
      {x_rig_folders: Solo; Duo}
      {x_rig_song: Wicked Game} the rig song (sounds and looper layout) it loads
      {x_rig_program: 11}       or the program number Songbook Pro sent for it

    What is shown is the written chords moved by transpose less capo: transpose is the key the song sounds
    in, the capo lowers the shapes played, as in Songbook Pro.

    No screen and no sound in here; everything is on the message thread but the web fetch, which runs on its own
    thread and comes back to the message thread. Checked by src/ChordBookSelfTest.cpp (part `book`). */
namespace chords
{
    /** "G", "F#m7", "Bb/D", "Cmaj7", "N.C.": what a chord chart writes above a word. */
    bool looksLikeChord (const juce::String& token);
    /** A line that holds nothing but chords (and bars, dots and repeat marks). */
    bool isChordLine (const juce::String& line);
    /** A string of tablature ("e|--3--5--|"): drawn in its columns, never as words. */
    bool isTabLine (const juce::String& line);
    /** A chord and its fingering ("Em7   022030"): drawn in its columns too. */
    bool isShapeLine (const juce::String& line);
    /** One chord moved by semitones (its bass note too). Not a chord, or no move: handed back as written. */
    juce::String transposeChord (const juce::String& chord, int semitones, bool flats);
    /** 0 (C) to 11 (B) for "G", "Bb", "F#m"; -1 when it is no key. */
    int keyNumber (const juce::String& key);
    bool keyIsMinor (const juce::String& key);
    juce::String keyName (int number, bool minor, bool flats);
    /** A key moved by semitones, spelled the usual way for where it lands ("Bb", not "A#"). Empty stays empty. */
    juce::String transposeKey (const juce::String& key, int semitones);
    /** True when chords in this key are better written with flats. */
    bool keyUsesFlats (const juce::String& key);
    /** "3:45" for 225; "" for none. And back ("3:45", "225", "3.45"). */
    juce::String clockText (int seconds);
    int clockSeconds (const juce::String& text);
}

struct Chart
{
    juce::String id;                // the file's name without ".txt"; empty for one not saved yet
    juce::String title, artist;
    juce::String key;               // as written: "G", "Em", or empty
    int transpose = 0;              // 0 to 11 semitones up
    int capo = 0;                   // 0 to 11
    int seconds = 0;                // how long the song lasts: what the auto scroll takes. 0 = the book's usual time
    int zoom = 100;                 // per cent, 50 to 300
    int pause = -1;                 // seconds before the scroll moves; -1 = the book's own
    int tempo = 0;
    int program = 0;                // 1 to 128, 0 = none
    juce::String song;              // a rig song's name (SongBook entry), or empty
    juce::StringArray folders;
    juce::String body;              // the words and chords, without the directives above

    juce::String toText() const;
    static Chart fromText (const juce::String& text);
    /** "Title - Artist", made safe for a file's name. */
    juce::String wantedId() const;
    /** The chords shown are the written ones moved by this many semitones (0 to 11). */
    int shift() const noexcept                  { return ((transpose - capo) % 12 + 12) % 12; }

    /** The chart as the screen draws it: { lines: [ { k, parts | text } ] } with every chord already moved.
        k: "l" words with chords (parts: [[chord, words], ...]; c true inside a chorus), "h" a heading,
        "t" a tab or grid line (text, to be shown in a fixed-width face), "b" a blank line. */
    juce::var lines() const;
};

class ChordBook
{
public:
    struct Setlist
    {
        juce::String name, date;        // date as "2026-12-20", or empty
        juce::StringArray ids;
        /** A song's own key for this gig (Tom, 19 Dec 2026): beside each of `ids`, -1 = as the song itself says.
            Either may be shorter than `ids` (a list from the page has none): the rest read as -1. */
        juce::Array<int> transposes, capos;

        int transposeAt (int i) const       { return juce::isPositiveAndBelow (i, transposes.size()) ? transposes[i] : -1; }
        int capoAt (int i) const            { return juce::isPositiveAndBelow (i, capos.size()) ? capos[i] : -1; }
        void setKeyAt (int i, int transpose, int capo);
        void removeSong (const juce::String& id);
        /** Gives each song the key it had in `old` (the first of that song not yet taken), where this list names none. */
        void keepKeysOf (const Setlist& old);
    };

    struct Options
    {
        int pause = 10;                 // seconds before the auto scroll moves (Tom: covers most intros and first loops)
        int usual = 210;                // the scroll's time for a song with none of its own
        bool startOnPick = true;        // true (Tom, 19 Dec 2026): the scroll starts by itself when a song is picked. false: by its button
        bool loadSounds = true;         // picking a song loads its rig song (sounds and looper layout)
    };

    struct Imported
    {
        int added = 0, replaced = 0, same = 0, skipped = 0, sets = 0, folders = 0;
        juce::StringArray notes;
        juce::String error;             // not empty: nothing was imported
        juce::String summary() const;
    };

    ChordBook (const juce::File& bookFolder, const juce::File& settingsFile);
    ~ChordBook();

    static juce::File defaultFolder();
    static juce::File defaultSettingsFile();

    /** Reads the folder again when a file in it changed (a song edited in Notepad, a restore). Cheap when nothing did. */
    void refresh();

    int numCharts() const noexcept                      { return (int) all.size(); }
    /** Every song, by title: details only (no body). */
    const std::vector<Chart>& charts() const noexcept   { return all; }
    /** A song's title as the lists show it, or empty when it is not in the book. */
    juce::String titleOf (const juce::String& id) const;
    /** One song whole, read from its file. False when it is not there. */
    bool read (const juce::String& id, Chart&) const;
    /** Writes a song. With `was` (the id it had) a changed title renames the file and every setlist follows.
        A new song whose name is taken gets "(2)". Returns an error or empty; `c.id` is then where it is. */
    juce::String save (Chart& c, const juce::String& was = {});
    /** Moves a song's file into Deleted and takes it out of every setlist. Nothing is destroyed. */
    juce::String remove (const juce::String& id);

    juce::StringArray folders() const                   { return folderNames; }
    juce::String addFolder (const juce::String& name);
    juce::String renameFolder (const juce::String& name, const juce::String& to);
    /** Takes the folder off the list and out of every song. The songs stay. */
    juce::String removeFolder (const juce::String& name);
    juce::String putInFolder (const juce::String& id, const juce::String& folder, bool in);

    const std::vector<Setlist>& setlists() const noexcept   { return sets; }
    /** Writes a setlist; `was` renames one. */
    juce::String saveSetlist (const Setlist&, const juce::String& was = {});
    juce::String removeSetlist (const juce::String& name);
    /** The setlist that is open and holds this song, or nullptr. */
    const Setlist* openSetWith (const juce::String& id) const;
    /** Puts the open setlist's own key and capo for this song, where it has them, into the chart. True when it had either. */
    bool applySetKey (Chart&) const;
    /** This song's key in the open setlist: each 0 to 11, -1 = back to the song's own, -2 = leave as it is. */
    juce::String setSetKey (const juce::String& id, int transpose, int capo);

    // ---- what is open ----
    /** The list on the left: "all", "folder" or "set", and which. */
    void openList (const juce::String& kind, const juce::String& name);
    juce::String listKind() const                       { return kind; }
    juce::String listName() const                       { return kindName; }
    /** The songs of the open list, in its order (a setlist's own; else by title). */
    juce::StringArray listIds() const;
    juce::String current() const                        { return now; }
    /** Opens a song: every screen shows it, the scroll goes back to the top (and, if it was running, stays on and waits
        the new song's pause; Tom, 19 Dec 2026), and its sounds load (onPick). */
    juce::String pick (const juce::String& id, const juce::String& why);
    /** The next (1) or previous (-1) song of the open list. False at either end. */
    bool step (int by, const juce::String& why);
    /** The song a step would open, or empty. */
    juce::String neighbour (int by) const;
    /** One of the PAGE switch's four jobs (pagemsg's numbers: 1 page down, 2 page up, 3 next song, 4 previous song). */
    juce::String foot (int action);

    // ---- auto scroll: the rig keeps the clock, so every screen scrolls together ----
    void startScroll();
    void stopScroll();
    bool scrolling() const noexcept                     { return scrollOn; }
    /** Seconds since the scroll was started, less the pause: below 0 while it waits. 0 when stopped. */
    double scrollSeconds() const;
    int pauseFor (const Chart&) const;
    int pagesDown() const noexcept                      { return pagesDownCount; }
    int pagesUp() const noexcept                        { return pagesUpCount; }
    void turnPage (int by)                              { (by > 0 ? pagesDownCount : pagesUpCount) += 1; }
    /** Counts up whenever the open song, or its text, changed: the screens fetch it again. */
    int version() const noexcept                        { return changes; }
    /** Counts up whenever the lists (songs, folders, setlists) changed. */
    int listVersion() const noexcept                    { return listChanges; }

    Options options() const                             { return opts; }
    void setOptions (const Options&);

    // ---- bringing songs in ----
    /** A Songbook Pro backup (.sbpbackup): its songs, folders and setlists. A song already here (same title and
        artist) is left alone, or replaced when `replace` is set. Songs deleted in Songbook Pro are skipped. */
    Imported importBackup (const void* data, size_t size, bool replace);
    /** Reads a Songbook Pro backup's songs without touching the disk (the check uses it). */
    static Imported readBackup (const void* data, size_t size, std::vector<Chart>& songs, std::vector<Setlist>& lists, juce::StringArray& folderNames);
    /** The backup arrives from the page in pieces: part 0 starts afresh, the last piece imports it. */
    juce::String takeUpload (int part, int of, const juce::String& base64, bool replace, Imported& result, bool& finished);
    /** A song's page from ultimate-guitar.com as fetched: title, artist, key, capo and the chart. Pure. */
    static bool chartFromWebPage (const juce::String& html, Chart&, juce::String& error);
    /** The site's own text of a song (its [ch] and [tab] marks) as the words and chords of a chart: riffs written as
        tablature kept in their columns ({sot}), and a note among the chords written the ChordPro way ([*Riff 1]). */
    static juce::String bodyFromSiteText (const juce::String& content);
    /** True for an address this build will fetch: https, ultimate-guitar.com. */
    static bool webAddressAllowed (const juce::String& address);
    /** Fetches a song's page on its own thread and holds the song unsaved for a look first (Tom, 24 Dec 2026:
        some versions on the site are poor, and a second press must not add it twice); fetchNote() says how it went.
        keepWaiting() saves and opens it, dropWaiting() forgets it. A new fetch replaces one still waiting. */
    juce::String fetchFromWeb (const juce::String& address);
    bool hasWaiting() const noexcept                    { return waitingSet; }
    bool waitingChart (Chart& c) const                  { if (waitingSet) c = waiting; return waitingSet; }
    juce::String keepWaiting();
    void dropWaiting();
    /** One version of a song in the site's search list (Tom: the version number, stars and votes are his quality control). */
    struct WebResult
    {
        juce::String title, artist, address;
        int version = 0, votes = 0;
        double rating = 0.0;
    };
    /** The chord versions in a search page from ultimate-guitar.com, best rated first. Pure. */
    /** How much of a fetched web page is kept. The site's pages were about 160 KB on 19 Dec 2026, and the first real
        try on the rig computer failed because the launcher kept only its usual 64 KB. */
    static constexpr int webPageLimit = 4 * 1024 * 1024;

    static bool resultsFromSearchPage (const juce::String& html, std::vector<WebResult>&, juce::String& error);
    /** Searches the site for a title on its own thread; webResults() then holds what came back and fetchNote() says. */
    juce::String searchWeb (const juce::String& words);
    const std::vector<WebResult>& webResults() const noexcept   { return found; }
    juce::String webSearchWords() const                 { return foundFor; }
    bool fetching() const noexcept                      { return fetchBusy.load(); }
    juce::String fetchNote() const                      { return fetchLine; }
    /** The self-test's stand-in for the web: given an address, the page's text. */
    std::function<juce::String (const juce::String& address, juce::String& error)> webFetch;

    /** A song was opened (not by a refresh): load its sounds. */
    std::function<void (const Chart&, const juce::String& why)> onPick;
    /** Something the screens show changed. */
    std::function<void()> onChanged;

    juce::String reportText() const;
    juce::File folder() const                           { return root; }
    /** The clock, in milliseconds. The self-test sets its own. */
    std::function<juce::int64()> clockMs;

private:
    juce::File songFile (const juce::String& id) const  { return root.getChildFile ("Songs").getChildFile (id + ".txt"); }
    juce::File setFile (const juce::String& name) const;
    void scan();
    void readSets();
    void readFolders();
    void writeFolders() const;
    juce::String stampNow() const;
    void loadOptions();
    void saveOptions() const;
    void changed (bool lists);
    juce::String moveToDeleted (const juce::File&) const;
    juce::String freeId (const juce::String& wanted, const juce::String& besides) const;
    bool writeChart (const Chart&) const;
    void writeSet (const Setlist&) const;
    void finishFetch (const juce::String& page, const juce::String& error);
    void finishSearch (const juce::String& words, const juce::String& page, const juce::String& error);
    void fetchPage (const juce::String& address, std::function<void (const juce::String& page, const juce::String& error)> done);
    static juce::var storeOf (const juce::String& html);
    juce::int64 clock() const                           { return clockMs != nullptr ? clockMs() : juce::Time::currentTimeMillis(); }

    juce::File root, settings;
    std::vector<Chart> all;                 // details only
    juce::StringArray folderNames;
    std::vector<Setlist> sets;
    juce::String stamp;
    juce::String kind { "all" }, kindName, now;
    Options opts;
    bool scrollOn = false;
    juce::int64 scrollFrom = 0;
    int scrollPause = 0;
    int pagesDownCount = 0, pagesUpCount = 0, changes = 0, listChanges = 0;
    juce::MemoryBlock upload;
    int uploadNext = 0;
    std::atomic<bool> fetchBusy { false };
    juce::String fetchLine, lastImport, foundFor;
    std::vector<WebResult> found;
    Chart waiting;
    bool waitingSet = false;
    std::shared_ptr<std::atomic<bool>> alive { std::make_shared<std::atomic<bool>> (true) };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChordBook)
};

} // namespace gigrig
