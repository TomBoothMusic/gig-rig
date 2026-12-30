#pragma once

#include "ChordBook.h"
#include "PageTurner.h"
#include "Recovery.h"
#include "BoardCheck.h"
#include "Brightness.h"
#include "SpareDrive.h"
#include "RigWifi.h"
#include "AudioEngine.h"
#include "Health.h"
#include "HealthLog.h"
#include "GearNames.h"
#include "Pedal.h"
#include "SongBook.h"
#include "ExpressionPedal.h"
#include "StompSound.h"
#include "../firmware/shared/SwitchTile.h"

#include <array>
#include <atomic>
#include <mutex>
#include <functional>
#include <memory>
#include <map>

namespace gigrig
{

/** What the remote screen (the page in remote/, shown on a phone or tablet) can see and do
    (built 27 Nov 2026; the guide is docs/remote.md).

    This is the one place that turns the rig into JSON and JSON back into actions. It has no
    network in it (RemoteServer does that), so the automatic builds check it directly
    (src/RemoteSelfTest.cpp) and the page's demo mode can copy it.

    Everything here is for the message thread, except pedal(). */
class RemoteApi
{
public:
    RemoteApi (AudioEngine&, PedalInput&, SongBook&);

    /** Everything that changes only when somebody changes it: songs, the looper layout, the
        effects chains, the mixer. RemoteServer hands it out with a version number and the
        page fetches it again when that number moves on. */
    juce::var state();

    /** What moves by itself: the looper's tracks, the beat, the meters. About ten times a second. */
    juce::var live();

    /** Does one thing the page asked for: { "op": "mix.ch", "c": 0, "key": "fader", "value": -6 }.
        Returns { "ok": true, "note": "..." } or { "ok": false, "error": "..." }; some ops add
        their own answer (layout.of returns "layout"). The ops are listed in docs/remote.md. */
    juce::var command (const juce::var&);

    /** A touch on one of the page's switches: the same as a foot on the real one. Any thread but the audio thread. */
    void pedal (int sw, bool isDown);

    /** The board's Adjust knob (ENC 6): its clicks (clockwise above 0) and pushes are counted here, and the board's
        screen (the page opened with ?board) follows the counts in live() ("adj"). Message thread. */
    void boardAdjust (int clicks, bool push) noexcept   { adjustClicks += clicks; adjustPushes += push ? 1 : 0; }

    /** What one of the board's other knobs just did, in words ("ENC 5 (PA/VENUE): Venue: Town hall"). The board's
        screen shows it for a moment, so a turn, push or hold can be seen to land (Tom, 2 Dec 2026). Message thread. */
    void boardKnob (const juce::String& text)           { ++knobCount; knobText = text; }

    /** The page turner (Songbook Pro's pages and songs), owned by the window. Unset, the page shows it as off. */
    void setPageTurner (PageTurner* p) noexcept          { pages = p; }

    /** The songbook inside the rig (words and chords; docs/songbook.md), owned by the window. Unset, the page shows none. */
    void setChordBook (ChordBook* b) noexcept            { chordBook = b; }

    /** The expression pedal (Learn, Swap, Forget from the Tools screen; 18 Dec 2026), owned by the window. Unset, the page shows none. */
    void setExpression (ExpressionInput* e) noexcept     { expPedal = e; }

    /** Crash recovery (docs/crash-recovery.md), owned by the window. Unset, the page shows none. */
    void setRecovery (Recovery* r) noexcept              { recover = r; }

    /** The health warning and its history (docs/health-warning.md), owned by the window. Unset, the page shows none. */
    void setHealthLog (HealthLog* h) noexcept            { healthLog = h; }

    /** The board check (docs/bench-test.md, "The board check"), owned by the window. Unset, the page shows none. */
    void setBoardCheck (BoardCheck* b) noexcept          { bring = b; }

    /** The spare drive (docs/spare-drive.md), owned by the window. Unset, or not set up on this computer, the page shows no card. */
    void setSpareDrive (SpareDrive* s) noexcept          { spare = s; }

    /** How bright the board's screens are (docs/brightness.md), owned by the window. Unset, the page shows no control. */
    void setBrightness (Brightness* b) noexcept          { bright = b; }

    /** The stomp's sound (the Effects screen's Stomp page; docs/kick-pad.md, "The Stomp page"), owned by the window. Unset, the page shows none. */
    void setStomp (StompSound* s) noexcept               { stompSound = s; }

    /** Shutting the rig computer down from the Rig screen (Tom, 18 Dec 2026; docs/remote.md, "Shut down"). The order
        `rig.off` with "sure": true starts it a moment after it answers, so every screen first hears live `bye` and shows the
        "switch off at the wall once this screen goes dark" page. The system then closes the app the ordinary way (CloseWatch
        in Main.cpp), so nothing is half written. A stand-in for the self-test; unset, `systemctl poweroff` on Linux, and
        refused elsewhere. It returns empty, or why the computer would not shut down. */
    std::function<juce::String()> powerOff;
    /** Order screens.send (18 Dec 2026): switches "Send to the board's screens" on or off as the Switch screens tab's tick
        does, keeps it, and answers in words. Not set: the order is refused. */
    std::function<juce::String (bool)> screensSend;
    /** How long after the order the computer is asked to shut down, so the screens hear it first. */
    static constexpr int byeDelayMs = 1500;

    /** The footswitch screens on the page (Tom, 26 Dec 2026; docs/remote.md, "The board look"): the Looper and Switches
        screens draw each switch as the board's own small screen, showing the very tile the controller is sent. The window
        hands over a switch's tile (SwitchScreens::face); unset (the self-test, mostly), live has no `tiles` and no picture
        is given out. Message thread. */
    std::function<const tile::Tile* (int sw)> switchTile;
    /** A switch's tile as a PNG (240 x 240), the first or second half of its flash, as last seen by live(). Any thread
        (the server's): false for a switch with no picture yet. */
    bool tilePicture (int sw, bool flashHalf, juce::MemoryBlock& png) const;

    /** The whole report (the Copy report button's text), supplied by the window. */
    std::function<juce::String()> wholeReport;

    /** Called after a command changed the rig, so the window's own tabs can follow. */
    std::function<void()> onRigChanged;

    /** Stand-ins for the self-test (a pretend Wi-Fi helper); unset, the real one (rigwifi::showHere / setHere) is asked. */
    std::function<rigwifi::Secret()> wifiShow;
    /** Where gig mode is kept when a screen switches it (the self-test points it elsewhere). */
    juce::File gigModeFile = GigMode::stateFile();
    std::function<juce::String (const juce::String&, bool&)> wifiSet;
    std::function<juce::String (bool)> wifiSwitch;

    /** One line for the report: how many of the gear faces carry a name from Tom's own file. Message thread. */
    juce::String gearNamesReport();

    /** How many commands have been carried out, for the report. */
    int commandsDone() const noexcept           { return done; }

private:
    /** live's `tiles`: one word per pedal switch that changes whenever its tile does ("" with no tile), "~N" on the end
        while it flashes (N hundredths a half). The pictures are made here, on the message thread, only when a tile changes. */
    juce::var liveTiles();
    mutable std::mutex tileLock;
    std::array<tile::Tile, numPedalSwitches> tileSeen {};
    std::array<int, numPedalSwitches> tileCount {};
    std::array<std::array<juce::MemoryBlock, 2>, numPedalSwitches> tilePngs;
    const juce::String tileRun = juce::String::toHexString (juce::Random::getSystemRandom().nextInt (0x7fffffff)).substring (0, 5);
    juce::var ask48() const;      // the one 48 V question (12 Dec 2026), or null
    juce::var chainJson (const fx::ChainModel&);
    juce::var typesJson();
    juce::var mixerJson();
    juce::var breakJson();
    juce::String doBreak (const juce::String& op, const juce::var& c, juce::var& answer);
    juce::var pagesJson();
    juce::var stompJson();
    juce::var tuneJson();
    juce::String doTune (const juce::String& op, const juce::var& c, juce::var& answer);
    juce::String doStomp (const juce::String& op, const juce::var& c, juce::var& answer);
    StompSound* stompSound = nullptr;
    juce::var expressionJson (bool live);
    juce::String doExpression (const juce::String& op, const juce::var& c, juce::var& answer);
    juce::String doPages (const juce::String& op, const juce::var& c, juce::var& answer);
    juce::String doAudio (const juce::String& op, const juce::var& c, juce::var& answer);    // the latency test and glitch check, run from afar (11 Dec 2026)
    juce::String doBoardCheck (const juce::String& op, const juce::var& c, juce::var& answer);
    juce::var boardCheckJson();
    PageTurner* pages = nullptr;
    ChordBook* chordBook = nullptr;
    juce::var bookJson();
    juce::var bookLive();
    juce::String doBook (const juce::String& op, const juce::var& c, juce::var& answer);
    ExpressionInput* expPedal = nullptr;
    struct Bye { std::atomic<bool> on { false }; juce::CriticalSection lock; juce::String failed; };
    std::shared_ptr<Bye> bye = std::make_shared<Bye>();     // shared with the thread that asks the system, which may outlive the page's answer
    juce::String doShutDown (const juce::var& c, juce::var& answer);
    Recovery* recover = nullptr;
    BoardCheck* bring = nullptr;
    HealthLog* healthLog = nullptr;
    Brightness* bright = nullptr;
    SpareDrive* spare = nullptr;
    juce::StringArray midiOutputList;                       // this computer's MIDI outputs, for the page turner's list
    juce::var effectsJson();
    juce::String doRecord (const juce::String& op, const juce::var& command, juce::var& answer);
    juce::String doRecordings (const juce::String& op, const juce::var& command, juce::var& answer);
    juce::String doMixer (const juce::String& op, const juce::var& c, juce::var& answer);
    juce::String doEffects (const juce::String& op, const juce::var& c, juce::var& answer);
    juce::String doSongs (const juce::String& op, const juce::var& c, juce::var& answer);

    AudioEngine& engine;
    PedalInput& pedalInput;
    SongBook& book;
    int done = 0;
    int adjustClicks = 0, adjustPushes = 0, knobCount = 0;
    juce::String knobText;
    const int adjustSession = juce::Random::getSystemRandom().nextInt (1000000);
    /** When the app started (live "start"): the board's screen opens the start-up check once for each start. */
    const juce::int64 startedAt = juce::Time::currentTimeMillis();
    void readLists();
    bool listsRead = false;
    juce::uint32 listsAt = 0;
    juce::StringArray presetList, actList, venueList, monitorList;
    std::vector<Mixer::VenueInfo> venueInfo;
    juce::StringArray drivePresets;                         // presets made only of drives (the Drive page swaps them)
    juce::StringArray ampModels;                            // the amp models (.nam) in the models folder, by name (the Amp page picks one)
    std::vector<gearnames::Logo> gearLogos;                 // the makers' logos, from his folder Gear logos (GearNames.h)
    std::vector<gearnames::Name> gearNames;                 // Tom's own names for the gear faces, from his file (GearNames.h)
    std::map<juce::String, fx::ChainModel> presetModels;    // every preset as read with the lists, so the state can trace chains to presets cheaply
    PresetLoader cachedLoader() const;
    std::vector<RecordingLibrary::Info> recordingList;
    std::vector<RecordingLibrary::Drive> driveList;
    std::vector<Backup::Place> backupPlaces;
    juce::int64 newestBackupMs = 0;
    juce::String restorePending;
    juce::String doBackup (const juce::String& op, const juce::var& c, juce::var& answer);
public:
    /** What the health list is worked out from (the Rig screen, and the report's HEALTH part). Message thread. */
    health::Inputs healthInputs();
private:
    /** The sockets in use (the mixer's channels that are on, or with the mixer off the effects chains that are on), each
        with the loudest it has been since the start or Check again: the start-up check's In line and meters. */
    std::vector<health::Socket> socketsInUse() const;
    double recordingsFreeGb = 0.0;
    juce::StringArray typesSeen;        // effect types the last state() used, so types are only described once each

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RemoteApi)
};

} // namespace gigrig
