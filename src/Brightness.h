#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include "../firmware/shared/ScreenDimmer.h"
#include "../firmware/shared/PowerSense.h"

#include <array>
#include <atomic>
#include <functional>

namespace gigrig
{

/** How bright the board's screens are (5 Dec 2026, Tom's ask: a way to dim them when playing at night; the guide is
    docs/brightness.md).

    Three set-ups, each with a brightness for the main screen and one for the 18 small switch screens: Day, Night and
    Saver (for running from a USB bank). A brightness is "how bright it looks", 10 to 100 (firmware/shared/ScreenDimmer.h
    has the sums). One tap on any screen's top bar goes between Day and Night.

    Wake (Tom, 5 Dec 2026): while the main screen is dimmed, a touch on it or any knob of the board lights it back up
    to its Day brightness, and it dims again by itself after about ten seconds with nothing touched. Footswitches never
    wake it (he is on them all song), and the small screens stay as they are.

    The screens are not bought or wired yet, so HOW each is dimmed is a choice here, not something built in:

      main screen     picture   the board's page darkens itself (live "dim"); works on any screen, saves no power
                      ddc       the screen's own backlight over its HDMI lead (Linux, the ddcutil program)
                      wire      a PWM wire from the board's controller (pin 7) to the screen's driver board
      switch screens  picture   the controller darkens every dot it sends; no extra part
                      backlight a transistor on the controller's pin 6 switches their shared backlight feed

    Night by the clock (Tom, 5 Dec 2026): Day goes to Night by itself when it gets dark and back to Day at sunrise.
    "Dark" starts at sunset, worked out here from the date and the place with no internet (Hobart unless the file says
    otherwise), or at a set time (7 pm); or the clock is left out of it. Only the moment of crossing changes anything, so
    a set-up picked by hand afterwards stays until the next crossing.

    Saver by the wire (Tom, 5 Dec 2026): with the power sense wire fitted (firmware/shared/PowerSense.h) the controller
    says whether the mains supply is on. Switched on here, the rig goes to Saver when the mains goes and back when it
    returns; again only the change does anything, so Tom can still pick Day on a bank in the sun. In Saver after dark
    each screen takes the dimmer of its Saver and Night levels.

    This class works the levels out and hands them on (onOutput); it opens no MIDI output itself. The levels for the
    controller ride on the lead the switch screens already use (SwitchScreens::setDimLevels), so with their sending off
    nothing is opened or sent, as before. Nothing here is near the audio thread.

    No screen in here. Checked by src/BrightnessSelfTest.cpp (part "bright"). The words in brightness.txt are on Tom's
    disk: never rename them, only add. */
class Brightness final : private juce::Timer
{
public:
    enum Mode { day = 0, night = 1, saver = 2, numModes = 3 };
    enum MainHow { mainByPicture = 0, mainByDdc = 1, mainByWire = 2, numMainHows = 3 };
    enum SwitchHow { switchByPicture = 0, switchByBacklight = 1, numSwitchHows = 2 };
    enum NightBy { nightByHand = 0, nightBySunset = 1, nightByTime = 2, numNightBys = 3 };

    struct Settings
    {
        int mode = day;
        std::array<int, numModes> main { 100, 30, 50 };         // how bright the main screen looks in each set-up
        std::array<int, numModes> switches { 100, 30, 50 };     // and the small screens
        int mainHow = mainByPicture, switchHow = switchByPicture;
        bool wake = true;
        int wakeSeconds = 10;
        int nightBy = nightBySunset;                            // Night by itself: never, at sunset, or at nightMinutes
        int nightMinutes = 19 * 60;                             // minutes after midnight, for nightByTime (7 pm)
        double latitude = -42.88, longitude = 147.33;           // where sunset is worked out for: Hobart
        bool saverByWire = false;                               // Saver by itself from the power sense wire
        bool operator== (const Settings&) const = default;
    };

    /** What goes out to the screens for some settings. */
    struct Output
    {
        int pagePercent = 100;                      // the board's page darkens itself to this (100 = not at all)
        int mainWireLevel = dimmer::full;           // CC 101, the main screen's PWM wire
        int backlightLevel = dimmer::full;          // CC 100, the small screens' backlight transistor
        int pictureLevel = dimmer::full;            // CC 102, the small screens' picture
        int ddc = -1;                               // the main screen's own brightness setting, 1 to 100, or -1: leave it alone
        bool operator== (const Output&) const = default;
    };

    /** dark: the clock says it is night (only looked at in Saver, where each screen then takes the dimmer of Saver and Night). */
    static Output outputFor (const Settings&, bool awake, bool dark = false);
    /** How bright a screen looks in the set-up in use, the rule for Saver after dark included. */
    static int levelInUse (const Settings&, bool mainScreen, bool dark);

    //==============================================================================
    // The clock's part. All plain sums, so the self-test can ask about any day and place.

    /** Sunrise and sunset as minutes after midnight, UTC (0 to 1439). ok is false where the sun does not rise or set that day. */
    struct SunTimes { bool ok = false; int riseUtc = 0, setUtc = 0; };
    /** dayOfYear: 0 for 1 January. Good to a couple of minutes. */
    static SunTimes sunTimes (int dayOfYear, double latitude, double longitude);

    /** When Night begins and ends, as minutes after midnight by the rig's clock. */
    struct NightTimes { int begins = 19 * 60, ends = 6 * 60; bool bySun = false; };
    /** utcOffsetMinutes: how far the rig's clock is ahead of UTC (660 for Hobart in summer). With no sunset to be had
        (or nightByTime) Night begins at the set time; with no sunrise it ends at 6 am. */
    static NightTimes nightTimes (const Settings&, int dayOfYear, int utcOffsetMinutes);
    static bool isDarkAt (int minutesAfterMidnight, const NightTimes&);

    /** The clock's turn: called once a second by the app's own timer, and by the self-test with made-up times.
        Changes the set-up only when dark begins or ends (and the first time it is called after a start or a change of
        the Night setting). */
    void clockTick (int minutesAfterMidnight, int dayOfYear, int utcOffsetMinutes);
    /** 1 dark, 0 light, -1 not known (the clock is not asked, or has not been yet). */
    int darkNow() const noexcept                        { return dark; }
    /** "Night at 8:36 pm, Day at 5:28 am." Empty when the clock is not asked or not yet known. */
    juce::String nightText() const;

    /** What the controller said down the power sense wire: power::onMains or power::onBank. Message thread. */
    void powerHeard (int value);
    /** power::onMains, power::onBank, or 0 while the controller has said nothing. */
    int powerNow() const noexcept                       { return heardPower; }

    /** The battery wire (25 Dec 2026; PowerSense.h, "The battery wire"): CC 104 from the controller, 0 = no battery. Only
        shown and reported; nothing changes by itself. nowMs is the message thread's millisecond counter (the checks hand
        in made-up times). Message thread. */
    void batteryHeard (int value, juce::uint32 nowMs);
    void batteryHeard (int value)                       { batteryHeard (value, juce::Time::getMillisecondCounter()); }
    /** The pack's voltage in millivolts, or 0: no battery, or nothing heard for batteryStaleMs (the controller unplugged). */
    int batteryMillivoltsAt (juce::uint32 nowMs) const noexcept;
    int batteryMillivolts() const noexcept              { return batteryMillivoltsAt (juce::Time::getMillisecondCounter()); }
    static constexpr juce::uint32 batteryStaleMs = 12000;   // the controller says it every five seconds
    static juce::String nightByWord (int by);           // "off", "sunset", "time"

    Brightness();
    ~Brightness() override;

    Settings settings() const                           { return now; }
    /** Out-of-range numbers are brought into range. Saves, and hands the new levels on. */
    void setSettings (const Settings&);
    void setMode (int mode);
    /** The brightness of the set-up in use: the main screen's, or the small screens'. */
    void setLevel (bool mainScreen, int percent);

    /** A touch on the board's screen or a knob of the board: lights the main screen up for a while, if it is dimmed
        and Wake is on. Message thread. */
    void wake (juce::int64 nowMs);
    /** Dims again when the time is up. The app's own timer calls it; the self-test calls it with made-up times. */
    void tick (juce::int64 nowMs);
    bool isAwake() const noexcept                       { return awakeUntil != 0; }
    /** True when a wake would change anything: Wake is on and the main screen is dimmer than its Day brightness. */
    bool canWake() const noexcept;
    int timesWoken() const noexcept                     { return woken; }

    Output output() const                               { return outputFor (now, isAwake(), dark == 1); }
    /** Called whenever the levels change, and once when set. Message thread. */
    std::function<void (const Output&)> onOutput;
    /** True when the lead to the board's controller is open (the switch screens' sending). Unset: not known. */
    std::function<bool()> controllerOpen;

    /** Sets the main screen's own brightness over its video lead: value 1 to 100. Returns an empty string, or what went
        wrong in a sentence. Unset, it runs "ddcutil setvcp 10 <value>" (Linux only). Called on a background thread. */
    std::function<juce::String (int value)> runDdc;
    /** False in the self-test: no timer and no background thread; it calls tick() and serviceDdc() itself. */
    void setUseRealThreads (bool b) noexcept            { realThreads = b; }
    /** Does one piece of owed ddc work, if there is any. Returns true if it ran the command. */
    bool serviceDdc();
    /** What the last try said: empty until one is made. */
    juce::String ddcResult() const;

    /** One line for the Rig screen's card, when there is something to say; empty when all is plain. */
    juce::String note() const;
    juce::String reportText() const;

    juce::String stateText() const;
    void loadStateText (const juce::String&);
    static juce::File stateFile();
    void saveState() const;
    static inline std::atomic<bool> memoryOnDisk { true };
    static constexpr const char* fileName = "brightness.txt";

    static juce::String modeWord (int mode);            // "day", "night", "saver": the file's and the page's words
    static juce::String modeLabel (int mode);           // "Day", "Night", "Saver"
    static int modeFromWord (const juce::String&);      // -1 for a word it does not know
    static juce::String mainHowWord (int how);          // "picture", "ddc", "wire"
    static juce::String switchHowWord (int how);        // "picture", "backlight"

private:
    void timerCallback() override;
    void push();
    static Settings tidy (Settings);

    class DdcThread;

    Settings now;
    void changeModeByItself (int mode);
    void actOnPower (int was);

    int dark = -1;
    NightTimes times;
    bool timesKnown = false;
    int heardPower = 0, powerHeardTimes = 0;
    int heardBattery = 0, batteryHeardTimes = 0;
    juce::uint32 batteryHeardAt = 0;
    int beforeSaver = day;
    juce::String lastByItself;
    juce::int64 awakeUntil = 0;
    int woken = 0;
    bool realThreads = true;
    Output lastOut;
    bool everPushed = false;

    std::atomic<int> ddcWanted { -1 };
    int ddcDone = -1;
    int ddcTries = 0;
    mutable juce::CriticalSection ddcLock;
    juce::String ddcSaid;
    std::unique_ptr<DdcThread> ddcThread;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Brightness)
};

} // namespace gigrig
