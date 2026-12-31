#pragma once

#include "AudioEngine.h"

#include <array>
#include <functional>
#include <vector>

namespace gigrig
{

/** What one song asks of the effects (built 25 Nov 2026, the song-linking batch; the guide is
    docs/songs.md). It is a small text file in Documents/GigRig/Songs, one per entry in the
    Song box, that Tom or Claude can write by hand:

        program = 11
        title = Wicked Game
        looper = Wicked Game
        chain 1 = Comp & GE7 for Electric
        chain 1 = Clean amp standard Verb & Modulations
        set = chain 1 / spring / reverb = 3.5
        set = chain 1 / tremolo / off
        switch CTL4 = chain 1 / next amp
        switch CTL3 = chain 3 / delay throw
        amps = chain 1 / Dream 65 - Clean / Dream 65 - Break Up
        drives = chain 1 / TubeScreamer + Klon Boost / Marshall + Klon Boost
        use looper = no
        send = Vocal / Vocal plate = -6
        mixer effect = Vocal delay / tapedelay / time = 121 / feedback = 20 / mix = 20
        channel name = 6 / Keys

    A song NAMES presets (the files in Documents/GigRig/Effect presets); it does not copy them.
    So editing a preset changes every song that names it. 'set' lines are the song's own
    changes on top. Chains are "chain 1" to "chain 4", or the chain's own name on the Effects tab. */
struct SongSounds
{
    struct ChainLine    { juce::String chain; juce::StringArray presets; };
    struct Setting      { juce::String chain, effect, setting, value; };     // setting "on": value "1" or "0"
    struct Switch       { int sw = -1; juce::String chain, action; int bank = 0; };   // bank 2 = "bank 2 switch": looper Bank 2's own row (27 Dec 2026)
    struct AmpList      { juce::String chain; juce::StringArray models; };
    struct Send         { juce::String channel, effect; float db = 0.0f; };      // a mixer channel's send to a mixer reverb or delay
    struct ChannelName  { int channel = 0; juce::String name; };                // what a mixer channel (0-based here, counted from 1 in the file) is called while this song is loaded
    struct MixerEffect  { juce::String effect, type; std::vector<std::pair<juce::String, float>> values; };   // which reverb or delay a mixer effect is for this song, and its settings

    int program = 0;                    // 1 to 128 as Songbook Pro and the RC-600 count them, 0 = none
    juce::String title;                 // "title = ...": the full title shown on the screens (3 Dec 2026). Empty = the
                                        // known full title of an imported RC-600 name, else the file's name (SongBook::fullTitleFor)
    juce::String looper;                // the looper layout to use (a built-in song's name); empty = its own, or the general one
    double tempo = 0.0;                 // about how fast the song is played (beats a minute): the looper's guide for how many
                                        // bars the first loop is. 0 = the layout's own (the tempo saved in the RC-600 memory)
    std::vector<ChainLine> chains;      // in file order; a chain named twice stacks its presets, as "Add to chain" does
    std::vector<Setting> settings;
    bool hasSwitches = false;           // true when the file says anything about switches (even "switches = none")
    std::vector<Switch> switches;
    std::vector<AmpList> amps;
    std::vector<Send> sends;            // on top of the act while this song is loaded; never changes the venue
    std::vector<MixerEffect> mixerEffects;  // on top of the venue while this song is loaded (Tom, 27 Nov 2026); the venue keeps its EQ, cuts and levels
    std::vector<ChannelName> channelNames;  // "channel name = 6 / Keys" (Tom, 4 Dec 2026, band gigs): only what the screens show; the act keeps its own names
    std::vector<AmpList> drives;        // the drive presets the drive-stepping switches go through, chain by chain (3 Dec 2026)
    bool looperOff = false;             // "use looper = no" (Tom, 3 Dec 2026, band gigs): the looper is off and every switch
                                        // is free for the effects. The song's own line only; the Default sounds cannot set it.
    juce::StringArray layoutLines;      // the song's own looper layout: every "looper <something> = ..." line as written (LooperLayout.h).
                                        // Empty = the layout comes from 'looper' above or the general one.
    juce::String stomp;                 // "stomp = preset name" (Tom, 21 Dec 2026): the stomp's sound for this song (Stomp presets folder).
                                        // Empty = Default sounds' line, else the stomp stays as it is (docs/kick-pad.md, "The Stomp page")
    juce::StringArray notUnderstood;    // lines the reader could not use, for the report

    bool saysAnything() const noexcept  { return ! chains.empty() || ! settings.empty() || hasSwitches || ! amps.empty() || ! drives.empty() || looperOff || ! sends.empty() || ! mixerEffects.empty() || stomp.isNotEmpty(); }

    juce::String toText (const juce::String& title, const juce::StringArray& chainNames = {}) const;
    static SongSounds fromText (const juce::String& text);
};

/** A song's sounds worked out against the presets and the chains as they are now. */
struct ResolvedSounds
{
    std::array<bool, EffectsRack::numChains> has {};                    // false: leave that chain as it is
    std::array<bool, EffectsRack::numChains> named {};                  // true: built from presets (recipe says which)
    std::array<int, EffectsRack::numChains> from {};                    // 0 = nobody named it, 1 = the song, 2 = the default
    std::array<fx::ChainModel, EffectsRack::numChains> model;
    std::array<juce::StringArray, EffectsRack::numChains> recipe;
    std::array<juce::StringArray, EffectsRack::numChains> amps;
    std::array<juce::StringArray, EffectsRack::numChains> drives;       // the drive-stepping lists ("drives =" lines)
    bool hasSwitches = false;
    std::vector<EffectsRack::PedalAssign> switches;
    juce::StringArray problems;                                         // a preset that is missing, a setting no effect has...
};

/** The mixer sends a song asks for, worked out against the mixer as it is: "Vocal" or "channel 2"
    for the channel, "Vocal plate" or "fx 1" for the reverb or delay. The song's lines win; the
    fallback's (the default sounds) fill in the pairs the song does not name. Pure. */
std::vector<Mixer::SongSend> resolveSends (const SongSounds& song, const SongSounds* fallback, const MixerSetup&, juce::StringArray& problems);

/** The mixer reverbs and delays a song sets for itself ("mixer effect" lines), worked out the same
    way: "Vocal delay" or "fx 2" for which, then the effect's id and its settings. Settings a line
    does not name take that effect's own starting values. The song's lines win; the fallback's fill
    in the effects the song does not name. Pure. */
std::vector<Mixer::SongFx> resolveMixerEffects (const SongSounds& song, const SongSounds* fallback, const MixerSetup&, juce::StringArray& problems);

using PresetLoader = std::function<bool (const juce::String& name, fx::ChainModel&)>;

/** Which of the mixer's reverbs and delays a file means by "Vocal delay" or "fx 2". -1 = none. */
int mixerEffectFromWords (const juce::String& words, const MixerSetup&);

/** A mixer reverb or delay as a song file's line: its name (or "fx 2" when the name will not do), what it is, every setting. */
SongSounds::MixerEffect mixerEffectLine (int fx, const fx::ChainModel& effect, const MixerSetup&);

/** Puts a mixer effect line into a song's sounds in place of any line for the same reverb or delay. */
void putMixerEffect (SongSounds&, const SongSounds::MixerEffect&, const MixerSetup&);
/** Takes a song's own line for one mixer effect out again, so the song follows the default. True when there was one. */
bool dropMixerEffect (SongSounds&, int fx, const MixerSetup&);

/** Moves one song's vocal reverb, vocal delay and acoustic room out of its effects chains and into
    the mixer (Tom, 27 Nov 2026): for each chain the song names itself that feeds a mixer channel,
    the reverb that is on (and, on a vocal channel, the delay that is on and is not a delay throw)
    becomes a 'mixer effect' line with the same settings, and the copy in the chain is switched
    off with a 'set' line. A song with none switched on gets the line with its level at nothing.
    The send level is the venue's choice, so no 'send' line is written: 'sends' lists the channel
    and effect pairs whose send must be open for the moved sounds to be heard. A chain with an amp or the bass in it is left
    alone (electric delays stay where they are), so are delay throws, presets, and anything the
    song already has mixer lines for (so a second go changes nothing). chainChannel: the mixer channel each chain feeds, -1 = none. Pure. */
struct MovedToMixer
{
    SongSounds song;
    bool changed = false;
    juce::StringArray notes;
    std::vector<std::pair<int, int>> sends;     // mixer channel, mixer effect
};
MovedToMixer moveToMixer (const SongSounds& song, const juce::StringArray& chainNames,
                          const std::array<int, EffectsRack::numChains>& chainChannel, const MixerSetup&, const PresetLoader& loadPreset);

/** Which chain a file means by "chain 2", "2" or a chain's own name. -1 = none. */
int chainFromWords (const juce::String& words, const juce::StringArray& chainNames);

/** The slot a file means by "tapedelay", "Tape delay" or "Channel EQ #2". -1 = none. */
int slotFromWords (const fx::ChainModel&, const juce::String& words);

/** "eq" for the first Graphic EQ in a chain, "eq #2" for the second. */
juce::String slotWords (const fx::ChainModel&, int slot);

/** Works a song out. For each chain the song's own lines win; a chain the song does not name
    takes the fallback's (the default sounds); a chain neither names is left alone ('now' is what
    the chains hold, used for switches that point into such a chain). Switches and amp lists the
    same way. Pure: reads presets only through the loader, so the automatic builds can check it. */
ResolvedSounds resolveSounds (const SongSounds& song, const SongSounds* fallback, const juce::StringArray& chainNames,
                              const std::array<fx::ChainModel, EffectsRack::numChains>& now, const PresetLoader& loadPreset);

/** Turns a chain as it stands into "these presets, plus these changes". When the chain no
    longer has the presets' effects in the presets' order, there is nothing to name: 'matches'
    comes back false and the caller saves the chain as a preset of the song's own. */
struct ChainAsPresets
{
    bool matches = false;
    std::vector<SongSounds::Setting> changes;
};
ChainAsPresets describeChain (const fx::ChainModel& now, const juce::StringArray& recipe, const juce::String& chainWords, const PresetLoader& loadPreset);

/** Which preset (its place in the recipe) each slot of a chain built from the recipe came from,
    slot by slot. Empty when a preset is missing or would not all fit. */
std::vector<int> slotOwners (const juce::StringArray& recipe, const PresetLoader& loadPreset);

/** Writes a chain's settings as they stand back into the presets it was built from, each preset
    getting its own effects. This is how a preset is edited once for every song that names it.
    Refuses (and says why) when the chain no longer has its presets' effects in their order.
    Returns a line for the screen. */
juce::String saveBackToPresets (EffectsRack&, int chain, const juce::File& presetFolder);

/** "Save" on the Effects tab and on the remote screen: writes a chain as it is now as one preset
    file, and makes that preset what the chain is built from. Refuses (and says why) to save a
    chain stacked from several presets under the name of one of them: the others' effects would
    end up inside it, and every song would get them twice. Sets 'saved' and returns a line for the screen. */
juce::String saveChainAsPreset (EffectsRack&, int chain, const juce::File& presetFolder, const juce::String& typedName, bool& saved);

/** A chain made from stacked presets after one more preset is stacked on it, or one of its presets
    is swapped for another (the remote screen's Drive page, Tom 1 Dec 2026: swapping drives should be
    one tap). 'ok' false: nothing changes, 'note' says why. */
struct ChainEdit
{
    bool ok = false;
    bool rebuilt = false;               // swap only: the chain no longer matched its presets, so it was built afresh from them
    fx::ChainModel model, baseline;     // the chain, and its "as loaded" copy (what Update its presets compares with)
    juce::StringArray recipe;
    juce::String note;
};

/** True when the chain holds exactly the effects its presets, stacked, would give it (in that order),
    so each slot can be traced back to the preset it came from. */
bool chainMatchesRecipe (const fx::ChainModel& now, const juce::StringArray& recipe, const PresetLoader&);

/** Stacks one more preset on a chain, as "Add to chain" on the Effects tab does: in front of the amp,
    knobs turned before this kept. The recipe gains the name when every effect of it fits. */
ChainEdit stackPreset (const fx::ChainModel& now, const fx::ChainModel& baseline, const juce::StringArray& recipe,
                       const juce::String& name, const PresetLoader&);

/** Swaps the preset at place 'part' of the recipe for another. When the chain still matches its
    presets, only that preset's effects are replaced (fresh from the new preset) and every other
    effect keeps its knobs as they are now; otherwise the chain is built afresh from the new
    recipe ('rebuilt'). A volume pedal keeps where the pedal stands. */
ChainEdit swapPreset (const fx::ChainModel& now, const fx::ChainModel& baseline, const juce::StringArray& recipe,
                      int part, const juce::String& name, const PresetLoader&, bool keepBoost = false);

/** Tom's rule (30 Nov 2026): in a drive preset the Klon is the boost; in a preset with the Marshall the
    Tube Screamer is. The boost's slot in a list of slots, or -1. */
int boostSlot (const std::vector<fx::SlotModel>&);

/** True when every effect in a preset is a drive (the "Drive" group: the presets the Drive page swaps), or a graphic EQ
    that comes after a drive in it (the drive's own EQ, 31 Dec 2026; tools/drive_eq_into_presets.py adds one, flat). */
bool isDrivePreset (const fx::ChainModel&);

/** Reads presets from a folder by name. */
PresetLoader presetLoaderFor (const juce::File& presetFolder);

/** "next amp", "delay throw"...: the words a song file uses for what a switch does. */
juce::String switchActionWords (int action, const fx::ChainModel& chain);

//==============================================================================
/** The song list: the built-in looper layouts plus every file in the songs folder, and the one
    place a song is loaded from (the Song box, a Songbook Pro program change, a file changed on
    disk). Loading sets the looper's layout and the effects together. Message thread. */
class SongBook
{
public:
    struct Entry
    {
        juce::String name;          // the entry's own name: its file's name and the word 'looper =' lines use. Never shown changed.
        juce::String title;         // the full title for the screens (3 Dec 2026); empty = the name. Use shown().
        int program = 0;            // 1 to 128, 0 = none
        int layout = 0;             // index into the built-in songs: the looper layout it uses
        bool builtIn = false;       // has a looper layout of its own
        bool hasFile = false;
        SongSounds sounds;

        const juce::String& shown() const noexcept   { return title.isNotEmpty() ? title : name; }
    };

    /** The full title for one of the short RC-600 memory names the song list was imported with
        ("Never Tear U": "Never Tear Us Apart"; Tom, 3 Dec 2026), or empty when the name is not one of them. */
    static juce::String fullTitleFor (const juce::String& name);

    SongBook (AudioEngine&, const juce::File& songFolder, const juce::File& presetFolder);

    static juce::File defaultSongFolder();      // Documents/GigRig/Songs
    static constexpr const char* defaultFileName = "Default sounds";
    static constexpr const char* generalLayout = "Dirty Slap";      // RC-600 memory 1: Tom's general set-up

    /** Reads the folder again. Keeps the loaded song loaded (by name). */
    void rescan();
    /** Rescans when a file in the folder was added, removed or changed. Call about once a second.
        Returns true if it did. A changed file for the loaded song applies its sounds again. */
    bool rescanIfChanged();

    int numEntries() const noexcept                 { return (int) entries.size(); }
    const Entry& entry (int index) const            { return entries[(size_t) index]; }
    int currentIndex() const noexcept               { return current; }
    const Entry& currentEntry() const               { return entries[(size_t) current]; }
    const SongSetup& song() const noexcept          { return loadedSong; }
    bool hasDefault() const noexcept                { return defaultSounds.saysAnything(); }
    int entryNamed (const juce::String& name) const;
    /** The entry a looper layout's name stands for (the name a recording's "Looper presses.txt" and the crash
        come-back keep): the whole name, or one cut to fit the looper's 23 letters (22 before 18 Dec 2026). -1 = none. */
    int entryForLooperName (const juce::String& noted) const;
    /** A song's name cut as the looper keeps it (at most 23 bytes of UTF-8). */
    static juce::String looperNameOf (const juce::String& name);
    /** The entry a program number loads: the one that carries it, else -1. */
    int entryForProgram (int program) const;

    /** Loads an entry: the looper's layout (every loop is cleared, as on the RC-600) and the sounds.
        withSounds false sets only the looper's layout (the app's start: the effects come back
        from the rack's own memory instead). */
    void load (int index, const juce::String& why, bool withSounds = true);
    /** A song picked to play next (the song list on any screen, the SONG knob, the page turner, a program change). While loops
        play it waits (Tom, 18 Dec 2026, the RC-600 way; docs/songs.md, "The next song while loops play"): the screens name it at
        once, every loop plays on in step to the end of the longest one, all stop there, and then the song loads fresh. With no
        loop going it loads at once, as load() does. Picking the loaded song while another waits takes the wait back. */
    void choose (int index, const juce::String& why);
    /** The song waiting for the loops to end, or -1. */
    int waitingIndex() const noexcept               { return waitIndex; }
    /** Loads the waiting song now, loops or not (the screen's Now), or forgets it (Cancel: the loops play on). */
    void loadWaitingNow();
    void cancelWaiting();
    /** Call a few times a second: loads the waiting song once no loop is going. */
    void tickWaiting();
    /** True while a loop plays, overdubs or is on its way to stopping: what makes a picked song wait. */
    bool loopsGoing() const;

    /** Applies the loaded song's sounds again without touching the loops. */
    void applySounds (const juce::String& why);
    /** A program change (1 to 128). The entry that carries the number loads; a number no entry
        carries loads the general set-up (memory 1's looper layout with the default sounds), as
        Tom's shared memories do. The entry already loaded only has its sounds set afresh. */
    void programChange (int program, const juce::String& from);

    /** A song picked in the songbook inside the rig (ChordBook.h, 19 Dec 2026): the entry it names, else the one that
        carries its program number, else the general set-up, exactly as a program change from Songbook Pro did. The entry
        already loaded keeps its loops and has its sounds set afresh; another waits for the loops as choose() does. */
    void chooseFromBook (const juce::String& entryName, int program, const juce::String& from);

    /** Writes the loaded song's file from the chains as they stand: for each chain that is on,
        the presets it was built from plus what was changed since, and the switches. */
    juce::String keepForCurrent();
    /** The same into the default sounds: what every song without lines of its own uses. */
    juce::String keepAsDefault();
    /** Removes the loaded song's sound lines (its program number and looper layout stay). */
    juce::String forgetCurrent();
    /** A new entry: the loaded song's looper layout and the sounds as they stand, under a new
        name and program number (0 = none). Returns an error, or an empty string. */
    juce::String addEntry (const juce::String& name, int program);

    // ---- a song's own looper layout (27 Nov 2026: the arrangement builder on the remote screen) ----
    /** Hands the looper a layout to try without saving anything. Every loop is cleared, as when a
        song loads. The song keeps its name; loading the song again brings its saved layout back. */
    void tryLayout (const SongSetup&);
    /** True while the looper holds a layout that was tried and not saved. */
    bool layoutIsTried() const noexcept             { return tried; }
    /** Writes a layout into the loaded song's file as "looper ..." lines (LooperLayout.h); every
        other line in the file stays. 'withTempo' also writes the layout's tempo as the song's
        "tempo =" line. Loops are left alone when the looper already holds this layout (it was
        tried first); otherwise the song loads afresh. Returns an error, or an empty string. */
    juce::String saveLayout (const SongSetup&, bool withTempo);
    /** A new entry with this layout and the sounds as they stand. Returns an error, or an empty string. */
    juce::String addEntryWithLayout (const juce::String& name, int program, const SongSetup&, bool withTempo);
    /** Takes the loaded song's own layout lines out of its file, so it goes back to the layout it had before. */
    juce::String forgetLayout();
    /** The layout a song would load, without loading it (for the builder's "start from a copy of"). */
    SongSetup layoutOf (int index) const;

    /** Writes the effects' switch rows as they are now into the loaded song's file (or the default
        sounds) as "switch" lines, and nothing else: the chains are not touched (the remote screen's
        Switches page). Returns a line for the screen. */
    juce::String keepSwitches (bool asDefault);
    /** Takes the loaded song's own switch lines out of its file, so it follows the default's switches
        again, and puts those on the rack now. Returns a line for the screen. */
    juce::String forgetSwitches();
    /** Where the switch rows of the loaded song come from: "song", "default", or "" (neither says). */
    juce::String switchesFrom() const;

    // ---- looper off (Tom, 3 Dec 2026: a song for band gigs; docs/songs.md "Looper off") ----
    /** True while the loaded song has the looper off: the looper holds an empty layout (no loops, no switch
        jobs, no combos) and turns every press away (Looper::setSwitchedOff), so every switch is free for the effects. */
    bool looperIsOff() const noexcept               { return looperOffNow; }
    /** Turns the looper off or on for the loaded song and writes it in the song's file ("use looper = no"; on
        takes the line out). Off clears every loop. Turning it back on hands the looper the song's own layout again
        and gives back the switches the effects have no row for. Returns a line for the screen. */
    juce::String setLooperOff (bool off);

    /** The stomp's sound for the loaded song ("stomp = preset name"; empty takes the line out, so the Default sounds'
        line or the sound as it is plays), or with asDefault for every song without its own line. Writes the file and
        loads the preset at once. Empty answer = done (the line for the screen is in lastNote()), else why not. */
    juce::String setStomp (const juce::String& presetName, bool asDefault);
    /** The stomp preset the loaded song names, its own or the Default sounds'; empty = neither. */
    juce::String stompForSong() const;
    juce::String stompForSongDefault() const        { return defaultSounds.stomp; }
    /** Loads a stomp preset by name and answers a problem, or nothing (StompSound::forSong, set by the window). */
    std::function<juce::String (const juce::String&)> onStomp;

    // ---- the drive-stepping switches (Tom, 3 Dec 2026) ----
    /** Swaps the chain's drive preset (the last preset in its recipe that is all drives) for the next (step +1) or
        previous (-1) one in the chain's "drives =" list, or else every drive preset in name order, going round.
        The boost stays on or off as it was, as on the Drive page. Message thread; the rack's onStepDrive calls it.
        Returns a line for the screen (also kept in the rack's driveNote for the report). */
    juce::String stepDrive (int chain, int step);

    /** Writes one mixer reverb or delay as it is now (which it is, every setting) into the loaded
        song's file, or into the default sounds, and nothing else: the chains are not touched. */
    juce::String keepMixerEffect (int fx, bool asDefault);
    /** Writes what a mixer channel is called for the loaded song into its file ("channel name" line), and nothing
        else. An empty name takes the song's line out again, so the channel shows the act's name. */
    juce::String keepChannelName (int channel, const juce::String& name);
    /** "Back to default for this song": takes the loaded song's own line for one mixer reverb or
        delay out of its file, and nothing else, so the song follows the default sounds again. */
    juce::String dropMixerEffect (int fx);
    /** Moves every song's vocal reverb, vocal delay and acoustic room into the mixer (moveToMixer),
        after copying the whole songs folder to a backup folder beside it. */
    juce::String moveSoundsToMixer();
    /** Puts the song files back from the newest backup moveSoundsToMixer made. */
    juce::String restoreSongsBackup();
    juce::File newestBackup() const;

    /** The presets in the Effect presets folder that no song, not the default sounds and no chain
        on screen names, in name order. */
    juce::StringArray unusedPresets() const;
    /** "Tidy unused presets". The first press only lists them; a second press within a minute
        moves them into a "Not used ..." folder inside the presets folder. Nothing is deleted. */
    juce::String tidyPresets();
    /** Moves the presets of the newest "Not used ..." folder back (never over a preset that is there now). */
    juce::String restoreTidiedPresets();

    /** One line for the screen: "Wicked Game (program 11): its own sounds on chains 1 and 3, default on chain 2." */
    juce::String statusLine() const;
    juce::String lastNote() const                   { return note; }
    juce::StringArray lastProblems() const          { return problems; }
    /** The last few program changes heard, oldest first: "14:02:11  program 11 from WIDI Jack: Wicked Game". */
    juce::StringArray programLines() const          { return programLog; }
    juce::String reportText() const;

    /** After anything changed (a song loaded, the list rescanned), so the screens can follow. */
    std::function<void()> onChanged;
    /** After a song was loaded by a program change or from a list (not after a rescan): the break music can take it as "started playing". */
    std::function<void()> onLoaded;

    /** Loads every entry in turn and lists what each one says is wrong ("PROBLEM" lines), for
        checking a whole folder of songs in one go: GigRig --check-songs <songs> <presets> <result>.
        Leaves the first entry loaded. */
    juce::String checkEverySong (bool everySetting = false);
    /** With everySetting, each song is followed by every chain's effects and every setting's value,
        so two folders can be compared sound for sound. */

    juce::File folder() const                       { return songFolder; }
    juce::File presetsFolder() const                { return presetFolder; }
    PresetLoader loader() const;

private:
    SongSounds capture (const juce::String& songName, juce::StringArray& notes);
    juce::StringArray chainNames() const;
    juce::String stamp() const;
    bool writeSong (const juce::String& name, const SongSounds&);
    void changed();

    AudioEngine& engine;
    juce::File songFolder, presetFolder;
    std::vector<Entry> entries;
    SongSounds defaultSounds;
    int current = 0;
    int waitIndex = -1;
    juce::String waitWhy;
    SongSetup loadedSong;
    bool tried = false;
    bool looperOffNow = false;          // what the looper was last handed: off (an empty layout) or the song's layout
    bool rowsWithoutLooper = false;     // the effects' switch rows on the rack came from a song with the looper off
    void handLooper();                  // hands the looper the loaded song's layout, or an empty one when the song has it off
    juce::String note, soundsFrom, folderStamp;
    juce::StringArray problems, programLog, moveLog, tidyOffered;
    juce::int64 tidyOfferedAt = 0;
    std::array<int, EffectsRack::numChains> chainFrom {};   // 0 = left alone, 1 = the song's own lines, 2 = the default sounds

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SongBook)
};

} // namespace gigrig
