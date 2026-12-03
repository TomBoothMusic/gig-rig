#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>

#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <vector>

#include "BoardControls.h"
#include "BoardPins.h"
#include "../firmware/shared/SwitchTile.h"

namespace gigrig
{

/** The board check (4 Dec 2026): a guided test of the plywood test board, one part at a time, as Tom
    wires it. Guide: docs/bench-test.md, "The board check". The page is the Rig screen's Board check
    (remote/boardcheck.js); this class is all the thinking, with no screen and no MIDI device in it.

    Six stages, each on its own and in any order, because the parts arrive and are wired on different days:
      - Controller: the board's program answers, and so does the footswitch chip (MCP23017).
      - Power: the screens' own 3.3 V, read with a multimeter and typed in (the controller cannot measure it).
      - Screens: every small screen shows its own number; Tom says what he sees on each.
      - Switches: each footswitch pressed and let go, one at a time, in the order asked.
      - Knobs: each encoder turned clockwise, anticlockwise and pushed.
      - Kick pad: quiet at rest, three stomps heard, and no footswitch setting it off.

    Every line has a state, what was seen, what to check when it has not passed, and the step of Tom's
    plywood test board page that built it. The rig decides every state and word: the page only draws.

    While the page is open on a stage it asks again every second (keepOn). For as long as it asks:
      - the board's switches and knobs go nowhere but here (BoardInput holds them), so a press starts no loop;
      - the controller is asked once a second how the board stands (BoardControls.h, CC 80);
      - the small screens show their numbers (SwitchScreens is lent the tiles).
    If the page stops asking (closed, frozen, off the Wi-Fi) everything is handed back within three seconds.

    Off (nobody asking) it sends nothing, opens nothing and holds nothing: a gig never meets it.

    Results are kept in the settings folder's board-check.txt, so a check done over several evenings adds
    up to one report. The ids in that file are on Tom's disk: never rename them, only add.

    Checked by src/BoardCheckSelfTest.cpp (part "bringup"). NOT YET RUN ON HARDWARE. */
class BoardCheck final : private juce::Timer
{
public:
    enum class State { waiting = 0, pass = 1, fail = 2, look = 3 };     // look = it works, with something worth a look
    enum Stage { stageController = 0, stagePower, stageScreens, stageSwitches, stageKnobs, stagePad, numStages };

    /** What Tom says a small screen shows. The numbers go to the page and the words are saved: only add. */
    enum Seen { seenNothing = 0, seenGood = 1, seenDark = 2, seenBlank = 3, seenWrong = 4, seenBroken = 5, numSeen = 6 };

    static constexpr double leaseMs = 3000.0;           // how long one keepOn lasts
    static constexpr double askEveryMs = 1000.0;
    static constexpr double stuckMs = 8000.0;           // a contact closed this long without a let-go is stuck
    static constexpr double bounceMs = 60.0;            // a press this soon after a let-go is the contact bouncing
    static constexpr double crossMs = 80.0;             // a pad hit this soon after a footswitch went down was the footswitch
    static constexpr int turnClicks = 4;                // clicks one way that count as "turned"
    static constexpr int padHitsWanted = 3;
    static constexpr int padQuietLevel = 60;            // at rest the pad's pin stays under this (a hit counts from 80)
    static constexpr int padStuckLevel = 500;           // at rest it never sits this high unless something is wired wrong
    static constexpr int crossPressesWanted = 20;
    /** The multimeter's limits. Where they come from (looked up 4 Dec 2026): the screens' 3.3 V is made by a Pololu D24V22F3,
        which its maker gives as 3.3 V within 4% (3.17 to 3.43 V), and listings for this kind of 1.54 inch ST7789 screen give its
        supply as 3.3 V with about 45 mA for the backlight. So a healthy supply reads 3.15 to 3.45 V; under load a reading down to
        3.0 V still works but is worth a look. Tom's own screens' listing has not been read: change these if it says otherwise. */
    static constexpr double voltsLow = 3.15, voltsHigh = 3.45, voltsSag = 3.0;

    /** The sense wire (pins::screenSense, through two equal resistors). It is rougher than a multimeter (the Teensy measures
        against its own 3.3 V, and the two resistors are only nearly equal: about 0.15 V either way, an estimate), so its limits
        are wider and it never stands in for the multimeter's lines. A change between two of its own readings is far more exact,
        which is what the sag limit uses. */
    static constexpr double senseFitted = 1.0, senseLow = 3.0, senseHigh = 3.6, senseSag = 0.15, senseRough = 0.15;
    static double senseVolts (int reading) noexcept             { return reading / 4095.0 * 3.3 * 2.0; }

    struct Line
    {
        juce::String id;            // "sw4", "enc2", "scr17", "chip": saved, never renamed
        juce::String label;         // "SW 4 (track 4)"
        juce::String text;          // what was seen
        juce::String fix;           // what to check when it has not passed
        juce::String step;          // where it was built, on Tom's plywood test board page: "Step 3, Wiring"
        juce::String link;          // that place's anchor on the page: "wiring"
        State state = State::waiting;
        int stage = 0;
        int index = -1;             // the switch, knob or screen (0 = the first), or -1
        int seen = 0;               // screens only: what Tom marked
    };

    struct Sum { int pass = 0, fail = 0, look = 0, of = 0; };
    struct Target { int stage = -1, index = -1, phase = 0; };

    BoardCheck();
    ~BoardCheck() override;

    //==============================================================================
    // Set once by the window. Unset, nothing is sent or shown (the self-test sets its own).

    /** The time in milliseconds. Unset, the computer's own clock. */
    std::function<double()> clock;
    /** One MIDI message to the board's controller. */
    std::function<void (const juce::MidiMessage&)> sendToController;
    /** Lends the small screens these tiles, called twenty times a second while the check is on. */
    std::function<void (const std::array<tile::Tile, tile::maxScreens>&)> showTiles;
    /** Called once when the check lets go: the screens go back to what they showed. */
    std::function<void()> giveScreensBack;
    /** True when a MIDI output to the controller is open. */
    std::function<bool()> controllerFound;
    /** Called once per sitting when the controller is on USB but says nothing back: the window listens to the MIDI
        inputs again, which finds a controller plugged in after the app started. */
    std::function<void()> onNotHeard;

    /** Starts ticking by itself, twenty times a second. The self-test calls tick() instead. */
    void follow();
    void tick();

    //==============================================================================
    // The page (message thread).

    /** The page is open on this stage; asked again every second. */
    void keepOn (int stage);
    void stop();
    /** True while a page is asking. Any thread: BoardInput asks on the MIDI thread. */
    bool isOn() const;
    int stageNow() const;

    /** Which switch, knob or screen is asked for next (a tap on the page's picture). */
    void aim (int stage, int index);
    /** A multimeter reading, typed in: id "power" (no screen plugged in yet) or "powerload" (every screen lit). */
    juce::String setVolts (const juce::String& id, double volts);
    /** What Tom sees on a screen (0 = screen 1). The next unmarked screen is asked for. */
    void markScreen (int screen, int seen);
    void markAllScreensGood();
    /** "I did it and nothing happened": the switch or knob asked for is marked failed, and the next is asked for. */
    void giveUp (int stage, int index);
    /** Starts a stage again from nothing (-1 = every stage). */
    void reset (int stage);

    //==============================================================================
    /** Raw MIDI from any device, on whichever thread it arrives. Only the board's controller is listened to. */
    void handleMidi (const juce::String& deviceName, const juce::MidiMessage&);

    //==============================================================================
    std::vector<Line> lines() const;
    Sum sum (int stage) const;          // -1 = everything
    Target target() const;
    /** What to do right now, in one sentence. */
    juce::String doNow() const;
    /** What a pattern across a whole stage points at ("every screen on chip 2 is wrong: ..."), or empty. */
    juce::String hint (int stage) const;
    /** The tiles the small screens show for a stage. */
    std::array<tile::Tile, tile::maxScreens> tiles() const;

    static juce::String stageName (int stage);
    static juce::String seenName (int seen);
    /** Where a footswitch's own wire lands: "the MCP23017's A3" or "Teensy pin 33". */
    static juce::String switchPlace (int sw);
    /** The plug a footswitch's wire is in, as Tom's page names it: "Switches 4 to 6 (front right)". */
    static juce::String switchPlug (int sw);
    /** The 74HC595 chip and pin that picks a screen: "chip 2, QC (pin 2)". */
    static juce::String screenPlace (int screen);

    /** Tom's plywood test board page. */
    static const char* const guideUrl;

    juce::String reportText() const;

    juce::String stateText() const;
    void loadStateText (const juce::String&);
    static juce::File stateFile();
    void saveState() const;
    static inline std::atomic<bool> memoryOnDisk { true };

    int asksSent() const noexcept                       { return asks; }

private:
    void timerCallback() override                       { tick(); }
    double now() const;

    struct Sw
    {
        int presses = 0, bounces = 0, cameAs = -1;
        bool down = false, sawDown = false, stuck = false, gaveUp = false, passed = false;
        double lastUp = -1.0e12;
    };

    struct Enc
    {
        int clockwise = 0, anticlockwise = 0, pushes = 0, net = 0, phase = 0, cameAs = -1;
        bool down = false, sawDown = false, backwards = false, gaveUp = false, passed = false;
    };

    struct Kept { State state = State::waiting; juce::String text; };

    // All called with the lock held.
    void switchEvent (int sw, bool down, double t);
    void turnEvent (int enc, int clicks);
    void pushEvent (int enc, bool down);
    void padHit (int height, int strength, double t);
    void padKnock (int height, double t);
    void checkup (const board::Checkup&, double t);
    void nextTarget (int stage);
    std::vector<Line> linesAt (double t) const;
    Line withKept (Line) const;
    State effective (const juce::String& id, double t) const;
    void forget (int stage);
    bool controllerFresh (double t) const               { return everAnswered && t - lastAnswer < 3500.0; }

    mutable juce::CriticalSection lock;

    std::atomic<double> onUntil { -1.0 };
    int stage = stageController;
    bool wasOn = false, listenedAgain = false;
    double lastAsk = -1.0e12, lastSave = -1.0e12;
    int asks = 0, asksUnanswered = 0;

    // the controller
    board::CheckupReader reader;
    board::Checkup last;
    bool everAnswered = false, heardAnything = false;
    double lastAnswer = -1.0e12, statusAt = -1.0e12;
    int screensProgram = 0, screensCount = 0, chipDrops = 0;
    std::array<double, board::numContacts> closedSince;

    double volts[2] = { -1.0, -1.0 };
    double senseNow = -1.0, senseBefore = -1.0, senseLowest = -1.0, senseHighest = -1.0;     // volts; under 0 = nothing read
    std::array<int, tile::maxScreens> screenSeen {};
    std::array<Sw, board::numSwitches> switches {};
    std::array<Enc, board::numEncoders> knobs {};
    int targetScreen = 0, targetSwitch = 0, targetKnob = 0;

    // the kick pad
    struct Window { int low = 0, high = 0; };
    std::array<Window, 10> rest {};
    int restCount = 0, restNext = 0;
    int hits = 0, lastKnock = 0, partPeak = -1, partKnock = -1, nextPeak = -1;
    std::array<int, padHitsWanted> heights {}, strengths {};
    double lastPad = -1.0e12, lastSwitchDown = -1.0e12;
    int lastSwitchDownIndex = -1;
    int crossHits = 0, crossKnock = 0, crossHeight = 0, crossSwitch = -1, pressesWatched = 0;

    std::map<juce::String, Kept> kept;      // what an earlier sitting found, shown until this one finds its own
    bool changed = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BoardCheck)
};

} // namespace gigrig
