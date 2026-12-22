#include "BoardCheck.h"
#include "BoardInput.h"
#include "KickPad.h"
#include "PadMessages.h"

#include <cstdio>
#include <cstring>

namespace gigrig
{

namespace bc = gigrig::board;

const char* const BoardCheck::guideUrl = "https://claude.ai/artifact/SiEsH3aNLyHxDgHJxQWNkC";

namespace
{
    using State = BoardCheck::State;

    const char* stateWord (State s)
    {
        return s == State::pass ? "pass" : s == State::fail ? "fail" : s == State::look ? "look" : "waiting";
    }

    State stateFromWord (const juce::String& w)
    {
        return w == "pass" ? State::pass : w == "fail" ? State::fail : w == "look" ? State::look : State::waiting;
    }

    const char* const earlier = " (from an earlier sitting)";

    tile::Item words (const juce::String& text, int size, tile::Colour ink = tile::colours::ink, bool backing = true)
    {
        tile::Item item;
        item.kind = tile::itemWords;
        item.size = (uint8_t) size;
        item.backing = backing ? 1 : 0;
        item.ink = ink;
        std::snprintf (item.text, sizeof item.text, "%s", text.substring (0, tile::maxText).toRawUTF8());
        return item;
    }

    /** A screen's tile during the check: its number, big, and a word under it. */
    tile::Tile numberTile (int number, const char* under, tile::Colour background, bool flash)
    {
        tile::Tile t;
        t.background = background;

        if (flash)
        {
            t.flashTo = tile::colours::black;
            t.flashCentis = 40;
        }

        const bool dim = background == tile::colours::dim;
        t.items[t.numItems++] = words (juce::String (number), tile::textBig, dim ? tile::colours::dimInk : tile::colours::ink, ! dim);

        if (under != nullptr && under[0] != 0)
            t.items[t.numItems++] = words (under, tile::textSmall, dim ? tile::colours::dimInk : tile::colours::ink, ! dim);

        return t;
    }
}

//==============================================================================
BoardCheck::BoardCheck()
{
    closedSince.fill (-1.0);
}

BoardCheck::~BoardCheck()
{
    stopTimer();
}

double BoardCheck::now() const
{
    return clock != nullptr ? clock() : juce::Time::getMillisecondCounterHiRes();
}

void BoardCheck::follow()
{
    startTimer (50);
}

bool BoardCheck::isOn() const
{
    return now() < onUntil.load();
}

int BoardCheck::stageNow() const
{
    const juce::ScopedLock sl (lock);
    return stage;
}

//==============================================================================
juce::String BoardCheck::stageName (int s)
{
    static const char* const names[numStages] = { "Controller", "Power", "Screens", "Switches", "Knobs", "Kick pad" };
    return s >= 0 && s < numStages ? names[s] : "";
}

juce::String BoardCheck::seenName (int seen)
{
    static const char* const names[numSeen] = { "not looked at", "its own number", "dark", "lit, no picture", "another number", "broken picture" };
    return seen >= 0 && seen < numSeen ? names[seen] : "";
}

juce::String BoardCheck::switchPlace (int sw)
{
    if (sw < 0 || sw >= bc::numSwitches)
        return {};

    const int bit = pins::switchChipBit (sw);

    if (bit >= 0 && bit < 8)
        return "the MCP23017's A" + juce::String (bit) + " (GPA" + juce::String (bit) + ")";

    if (bit >= 8)
        return "the MCP23017's B" + juce::String (bit - 8) + " (GPB" + juce::String (bit - 8) + ")";

    return "Teensy pin " + juce::String (pins::switchTeensyPin (sw));
}

juce::String BoardCheck::switchPlug (int sw)
{
    // As the build steps page numbers the six switch plugs (P17 to P22, BoardPins.h). PAGE (SW 18) shares the back left plug.
    if (sw < 0 || sw >= bc::numSwitches)
        return {};

    static const char* const groups[6] = { "Front left: SW 1, SW 2, SW 3", "Front right: SW 4, SW 5, SW 6", "Middle left: SW 7, SW 8, SW 9",
                                           "Middle right: SW 10, SW 11, SW 12", "Back left: SW 18, SW 13, SW 14", "Back right: SW 15, SW 16, SW 17" };
    const int plug = pins::switchPlugs[sw].plug;
    return "P" + juce::String (plug) + " (" + groups[(plug - pins::firstSwitchPlug) % 6] + ")";
}

juce::String BoardCheck::screenPlace (int screen)
{
    if (screen < 0 || screen >= tile::maxScreens)
        return {};

    // Since 21 Dec 2026 each CS plug sits in three of a chip's leg strips (QB to QD or QF to QH), so screen 1 is QB.
    static const int outputPins[8] = { 15, 1, 2, 3, 4, 5, 6, 7 };       // a 74HC595's QA to QH
    const int bit = pins::screenChipBit (screen);
    const auto plug = pins::screenPlugs[screen];
    return "P" + juce::String (plug.plug) + " pin " + juce::String (plug.pin) + ", chip " + juce::String (bit / 8 + 1) + ", Q"
         + juce::String::charToString ((juce::juce_wchar) ('A' + bit % 8)) + " (pin " + juce::String (outputPins[bit % 8]) + ")";
}

//==============================================================================
void BoardCheck::keepOn (int newStage)
{
    const auto t = now();
    const juce::ScopedLock sl (lock);
    newStage = juce::jlimit (0, (int) numStages - 1, newStage);
    const bool starting = t >= onUntil.load();

    if (starting)
    {
        asksUnanswered = 0;
        closedSince.fill (-1.0);
        lastAsk = -1.0e12;
    }

    if (starting || newStage != stage)
    {
        stage = newStage;

        // Start on the first thing still to do, unless the one aimed at is still to do itself.
        const auto all = linesAt (t);
        const auto open = [&] (int index)
        {
            for (const auto& l : all)
                if (l.stage == stage && l.index == index)
                    return l.state == State::waiting || l.state == State::fail;
            return false;
        };

        int& aimed = stage == stageScreens ? targetScreen : stage == stageKnobs ? targetKnob : targetSwitch;

        // A new sitting starts at the first thing not yet passed, a fail from last time included (it may be mended now).
        if ((stage == stageScreens || stage == stageKnobs || stage == stageSwitches) && ! open (aimed))
        {
            const int count = stage == stageScreens ? (int) tile::maxScreens : stage == stageSwitches ? (int) bc::numSwitches : (int) bc::numEncoders;
            aimed = -1;

            for (int i = 0; i < count && aimed < 0; ++i)
                if (open (i) && (stage != stageScreens || screensCount <= 0 || i < screensCount))
                    aimed = i;

            if (aimed >= 0 && stage == stageKnobs)
                knobs[(size_t) aimed].net = 0;
        }
    }

    onUntil.store (t + leaseMs);
}

void BoardCheck::stop()
{
    onUntil.store (-1.0);
}

void BoardCheck::aim (int s, int index)
{
    const juce::ScopedLock sl (lock);

    if (s == stageScreens && index >= 0 && index < tile::maxScreens)
        targetScreen = index;
    else if (s == stageSwitches && index >= 0 && index < bc::numSwitches)
    {
        targetSwitch = index;
        switches[(size_t) index].sawDown = false;
    }
    else if (s == stageKnobs && index >= 0 && index < bc::numEncoders)
    {
        targetKnob = index;
        knobs[(size_t) index].net = 0;
        knobs[(size_t) index].sawDown = false;
    }
}

juce::String BoardCheck::setVolts (const juce::String& id, double v)
{
    if (id != "power" && id != "powerload")
        return "There is no reading called \"" + id + "\".";

    if (! (v >= 0.0 && v <= 30.0))
        return "Type the multimeter's reading in volts, for example 3.31.";

    const juce::ScopedLock sl (lock);
    volts[id == "power" ? 0 : 1] = v;
    changed = true;
    return {};
}

void BoardCheck::markScreen (int screen, int seen)
{
    const juce::ScopedLock sl (lock);

    if (screen < 0 || screen >= tile::maxScreens || seen < 0 || seen >= numSeen)
        return;

    screenSeen[(size_t) screen] = seen;
    changed = true;

    if (seen != seenNothing && screen == targetScreen)
        nextTarget (stageScreens);
}

void BoardCheck::markAllScreensGood()
{
    const juce::ScopedLock sl (lock);
    const int count = screensCount > 0 ? juce::jmin ((int) tile::maxScreens, screensCount) : (int) tile::maxScreens;

    for (int i = 0; i < count; ++i)
        screenSeen[(size_t) i] = seenGood;

    targetScreen = -1;
    changed = true;
}

void BoardCheck::giveUp (int s, int index)
{
    const juce::ScopedLock sl (lock);

    if (s == stageSwitches && index >= 0 && index < bc::numSwitches)
    {
        switches[(size_t) index].gaveUp = true;
        switches[(size_t) index].passed = false;
        kept.erase ("sw" + juce::String (index + 1));
    }
    else if (s == stageKnobs && index >= 0 && index < bc::numEncoders)
    {
        knobs[(size_t) index].gaveUp = true;
        knobs[(size_t) index].passed = false;
        kept.erase ("enc" + juce::String (index + 1));
    }
    else
    {
        return;
    }

    changed = true;
    nextTarget (s);
}

void BoardCheck::forget (int s)
{
    const auto drop = [this] (const juce::String& prefix)
    {
        for (auto it = kept.begin(); it != kept.end();)
            it = it->first.startsWith (prefix) ? kept.erase (it) : std::next (it);
    };

    switch (s)
    {
        case stageController:
            chipDrops = 0;
            break;
        case stagePower:
            volts[0] = volts[1] = -1.0;
            senseLowest = senseHighest = -1.0;
            break;
        case stageScreens:
            screenSeen.fill (seenNothing);
            targetScreen = 0;
            break;
        case stageSwitches:
            switches = {};
            targetSwitch = 0;
            drop ("sw");
            break;
        case stageKnobs:
            knobs = {};
            targetKnob = 0;
            drop ("enc");
            break;
        case stagePad:
            rest = {};
            restCount = restNext = 0;
            hits = lastKnock = 0;
            crossHits = crossKnock = crossHeight = pressesWatched = 0;
            crossSwitch = -1;
            drop ("pad");
            break;
        default:
            break;
    }
}

void BoardCheck::reset (int s)
{
    const juce::ScopedLock sl (lock);

    for (int i = 0; i < numStages; ++i)
        if (s < 0 || s == i)
            forget (i);

    changed = true;
}

//==============================================================================
void BoardCheck::tick()
{
    const auto t = now();
    const bool on = t < onUntil.load();
    bool ask = false, save = false;

    {
        const juce::ScopedLock sl (lock);

        if (on && t - lastAsk >= askEveryMs)
        {
            lastAsk = t;
            ++asks;
            ++asksUnanswered;
            ask = true;
        }

        // What was found is written down a couple of seconds after it changes, so a crash loses nothing.
        if (changed && t - lastSave >= 2000.0)
        {
            changed = false;
            lastSave = t;
            save = true;
        }
    }

    if (ask && asksUnanswered == 3 && ! listenedAgain && onNotHeard != nullptr)
    {
        listenedAgain = true;
        onNotHeard();
    }

    if (! on)
        listenedAgain = false;

    if (ask && sendToController != nullptr)
        sendToController (juce::MidiMessage::controllerEvent (bc::channel, bc::ccCheckAsk, 1));

    if (on && showTiles != nullptr)
        showTiles (tiles());

    if (! on && wasOn && giveScreensBack != nullptr)
        giveScreensBack();

    wasOn = on;

    if (save)
        saveState();
}

//==============================================================================
void BoardCheck::handleMidi (const juce::String& deviceName, const juce::MidiMessage& m)
{
    if (! looksLikeController (deviceName))
        return;

    const auto t = now();
    const juce::ScopedLock sl (lock);

    if (m.isSysEx())
    {
        tile::Message message;

        if (tile::decode (m.getSysExData(), m.getSysExDataSize(), message) && message.command == tile::commandStatus)
        {
            screensProgram = message.status.program;
            screensCount = message.status.screens;
            statusAt = t;
            heardAnything = true;
        }

        return;
    }

    // The check only counts what happens while its page is open: a gig's presses and kicks are none of its business.
    const bool on = t < onUntil.load();

    if (m.getChannel() == padmsg::channel)
    {
        if (! on)
            return;

        if (m.isNoteOn() && m.getNoteNumber() == padmsg::note)
        {
            padHit (nextPeak, m.getVelocity(), t);
            nextPeak = -1;
        }
        else if (m.isController())
        {
            const int number = m.getControllerNumber(), value = m.getControllerValue();

            if (number == padmsg::ccPeakHigh)           partPeak = value;
            else if (number == padmsg::ccPeakLow && partPeak >= 0)      { nextPeak = padmsg::padJoin (partPeak, value); partPeak = -1; }
            else if (number == padmsg::ccIgnoredHigh)   partKnock = value;
            else if (number == padmsg::ccIgnoredLow && partKnock >= 0)  { padKnock (padmsg::padJoin (partKnock, value), t); partKnock = -1; }
        }

        return;
    }

    if (! m.isController())
        return;

    const int number = m.getControllerNumber(), value = m.getControllerValue();
    bc::Checkup whole;

    // An answer only counts while the page is asking (none comes otherwise: the controller speaks when spoken to).
    if (! on && bc::isCheckMessage (m.getChannel(), number))
        return;

    if (reader.take (m.getChannel(), number, value, whole))
    {
        checkup (whole, t);
        return;
    }

    const auto e = bc::decode (m.getChannel(), number, value);

    if (e.kind == bc::Event::none)
        return;

    heardAnything = true;

    if (! on)
        return;

    switch (e.kind)
    {
        case bc::Event::switchDown:     switchEvent (e.index, true, t); break;
        case bc::Event::switchUp:       switchEvent (e.index, false, t); break;
        case bc::Event::turn:           turnEvent (e.index, e.clicks); break;
        case bc::Event::pushDown:       pushEvent (e.index, true); break;
        case bc::Event::pushUp:         pushEvent (e.index, false); break;
        case bc::Event::none:           break;
    }

    changed = true;
}

void BoardCheck::switchEvent (int sw, bool down, double t)
{
    auto& s = switches[(size_t) sw];
    const bool asked = stage == stageSwitches && targetSwitch == sw;

    if (down)
    {
        if (! s.down)
        {
            ++s.presses;
            s.bounces += t - s.lastUp < bounceMs ? 1 : 0;
        }

        s.down = true;
        s.sawDown = asked;
        lastSwitchDown = t;
        lastSwitchDownIndex = sw;
        pressesWatched += hits >= padHitsWanted ? 1 : 0;

        // A press that arrives as another switch while one is asked for: its wire is in the other's place
        // (or Tom pressed another switch, which the words allow for).
        if (stage == stageSwitches && targetSwitch >= 0 && ! asked)
            switches[(size_t) targetSwitch].cameAs = sw;

        return;
    }

    s.down = false;
    s.lastUp = t;
    s.stuck = false;
    closedSince[(size_t) sw] = -1.0;

    if (asked && s.sawDown)
    {
        s.passed = true;
        s.gaveUp = false;
        s.cameAs = -1;
        nextTarget (stageSwitches);
    }

    s.sawDown = false;
}

void BoardCheck::turnEvent (int enc, int clicks)
{
    auto& k = knobs[(size_t) enc];
    (clicks > 0 ? k.clockwise : k.anticlockwise) += std::abs (clicks);

    if (stage != stageKnobs || targetKnob < 0)
        return;

    if (targetKnob != enc)
    {
        knobs[(size_t) targetKnob].cameAs = enc;
        return;
    }

    k.cameAs = -1;
    k.net += clicks;

    if (k.phase == 0)
    {
        if (k.net >= turnClicks)
        {
            k.backwards = false;
            k.phase = 1;
            k.net = 0;
        }
        else if (k.net <= -turnClicks)
        {
            k.backwards = true;     // asked for clockwise, counted down
            k.net = 0;
        }
    }
    else if (k.phase == 1)
    {
        if (k.net <= -turnClicks)
        {
            k.phase = 2;
            k.net = 0;
        }
        else if (k.net > 0)
        {
            k.net = 0;              // still going clockwise: start counting from here
        }
    }

    if (k.phase == 2 && k.pushes > 0 && ! k.down)
    {
        k.passed = true;
        k.gaveUp = false;
        nextTarget (stageKnobs);
    }
}

void BoardCheck::pushEvent (int enc, bool down)
{
    auto& k = knobs[(size_t) enc];
    const bool asked = stage == stageKnobs && targetKnob == enc;

    if (down)
    {
        k.down = true;
        k.sawDown = asked;

        if (stage == stageKnobs && targetKnob >= 0 && ! asked)
            knobs[(size_t) targetKnob].cameAs = enc;

        return;
    }

    k.down = false;
    closedSince[(size_t) (bc::numSwitches + enc)] = -1.0;

    if (asked && k.sawDown)
    {
        ++k.pushes;
        k.cameAs = -1;

        if (k.phase == 2)
        {
            k.passed = true;
            k.gaveUp = false;
            nextTarget (stageKnobs);
        }
    }

    k.sawDown = false;
}

void BoardCheck::padHit (int height, int strength, double t)
{
    lastPad = t;
    changed = true;

    if (t - lastSwitchDown < crossMs)
    {
        ++crossHits;
        crossHeight = juce::jmax (crossHeight, height);
        crossSwitch = lastSwitchDownIndex;
        return;
    }

    if (t >= onUntil.load() || stage != stagePad)
        return;

    if (hits < padHitsWanted)
    {
        heights[(size_t) hits] = height;
        strengths[(size_t) hits] = strength;
    }

    ++hits;
}

void BoardCheck::padKnock (int height, double t)
{
    lastPad = t;

    if (t - lastSwitchDown < crossMs)
        crossKnock = juce::jmax (crossKnock, height);
    else
        lastKnock = height;
}

void BoardCheck::checkup (const bc::Checkup& c, double t)
{
    const double before = lastAnswer;
    last = c;
    lastAnswer = t;
    everAnswered = heardAnything = true;
    asksUnanswered = 0;
    chipDrops += c.chipDropped ? 1 : 0;

    // The sense wire. A reading counts once two answers in a row agree, so the moment the supply is switched on or off
    // (a reading caught half way) is never taken for a low supply.
    {
        const double v = senseVolts (c.sense);
        const double was = senseNow;
        senseBefore = senseNow;
        senseNow = v >= senseFitted ? v : -1.0;

        if (senseNow >= 0.0 && senseBefore >= 0.0 && std::abs (senseNow - senseBefore) < 0.05)
        {
            const double steady = juce::jmin (senseNow, senseBefore);
            senseLowest = senseLowest < 0.0 ? steady : juce::jmin (senseLowest, steady);
            senseHighest = juce::jmax (senseHighest, juce::jmax (senseNow, senseBefore));
        }

        if (std::abs (senseNow - was) >= 0.02)
            changed = true;
    }

    for (int i = 0; i < bc::numContacts; ++i)
    {
        auto& since = closedSince[(size_t) i];

        if (! c.isClosed (i))
        {
            since = -1.0;
            continue;
        }

        if (since < 0.0)
            since = t;

        if (t - since >= stuckMs)
        {
            if (i < bc::numSwitches)
                switches[(size_t) i].stuck = true;

            changed = true;
        }
    }

    // The pad's pin since the last answer counts as "at rest" only if that stretch was about a second long
    // and nothing touched the pad or a footswitch in it or just before it.
    const bool wholeStretch = t - before < 2.0 * askEveryMs;
    const bool untouched = before - lastPad > 500.0 && before - lastSwitchDown > 500.0;

    if (wholeStretch && untouched && c.padHighest >= c.padLowest)
    {
        rest[(size_t) restNext] = { c.padLowest, c.padHighest };
        restNext = (restNext + 1) % (int) rest.size();
        restCount = juce::jmin ((int) rest.size(), restCount + 1);
        changed = true;
    }
}

void BoardCheck::nextTarget (int s)
{
    const auto all = linesAt (now());
    const int count = s == stageScreens ? (int) tile::maxScreens : s == stageSwitches ? (int) bc::numSwitches : (int) bc::numEncoders;
    int& aimed = s == stageScreens ? targetScreen : s == stageKnobs ? targetKnob : targetSwitch;

    const auto open = [&] (int index)
    {
        for (const auto& l : all)
            if (l.stage == s && l.index == index)
                return l.state == State::waiting && (s != stageScreens || screensCount <= 0 || index < screensCount);
        return false;
    };

    for (int step = 1; step <= count; ++step)
    {
        const int index = (juce::jmax (-1, aimed) + step) % count;

        if (open (index))
        {
            aimed = index;

            if (s == stageKnobs)
                knobs[(size_t) index].net = 0;

            return;
        }
    }

    aimed = -1;     // nothing left to do in this stage
}

//==============================================================================
BoardCheck::Line BoardCheck::withKept (Line l) const
{
    if (l.state != State::waiting)
        return l;

    if (const auto found = kept.find (l.id); found != kept.end() && found->second.state != State::waiting)
    {
        l.state = found->second.state;
        l.text = found->second.text.endsWith (earlier) ? found->second.text : found->second.text + earlier;
    }

    return l;
}

std::vector<BoardCheck::Line> BoardCheck::linesAt (double t) const
{
    std::vector<Line> all;
    all.reserve (52);

    const bool on = t < onUntil.load();
    const bool fresh = controllerFresh (t);
    const bool found = controllerFound != nullptr && controllerFound();

    const auto add = [&] (int s, int index, const juce::String& id, const juce::String& label, State state, const juce::String& text,
                          const juce::String& fix, const juce::String& step, const juce::String& link) -> Line&
    {
        Line l;
        l.id = id;
        l.label = label;
        l.state = state;
        l.text = text;
        l.fix = fix;
        l.step = step;
        l.link = link;
        l.stage = s;
        l.index = index;
        all.push_back (withKept (l));
        return all.back();
    };

    //==============================================================================
    // The controller and the footswitch chip: live facts, asked once a second.
    {
        State state = State::waiting;
        juce::String text = "Open the Board check to ask the controller.";

        if (fresh)
        {
            state = State::pass;
            text = "The board's program is answering" + (t - statusAt < 6000.0 && screensCount > 0 ? ", and drives " + juce::String (screensCount) + " screens." : juce::String ("."));
        }
        else if (on && asksUnanswered >= 3)
        {
            state = State::fail;

            if (! found)
                text = "No controller found on USB.";
            else if (t - statusAt < 6000.0 && screensProgram > 0 && screensProgram < bc::program)
                text = "The controller is running the bench program (three screens), which has no switches or knobs to check.";
            else if (heardAnything)
                text = "The controller is there, but its program is older than this check and does not answer it.";
            else
                text = "A controller is on USB but nothing comes back from it.";
        }
        else if (on)
        {
            text = "Asking the controller...";
        }

        add (stageController, -1, "controller", "Controller", state, text,
             "Plug the Teensy's USB lead into this computer. If it was plugged in after the app started, close the app and open it again. "
             "Then load GigRig-Controller-Board.hex from the same release as this app (Teensy Loader, Open HEX File, press the Teensy's button): "
             "an older board program, or the bench one, cannot answer this check.",
             "Step 4, The program on the Teensy", "program");

        state = State::waiting;
        text = "Waits for the controller.";

        if (fresh)
        {
            state = ! last.chipAnswering ? State::fail : chipDrops > 0 ? State::look : State::pass;
            text = ! last.chipAnswering ? "The MCP23017 does not answer at address 0x20, so only switches 8, 16, 17 and 18 can be read."
                 : chipDrops > 0 ? "The MCP23017 answers, but has dropped out " + juce::String (chipDrops) + (chipDrops == 1 ? " time" : " times") + " while this page was open."
                                 : juce::String ("The MCP23017 answers.");
        }

        add (stageController, -1, "chip", "Switch chip", state, text,
             "On the MCP23017 board: SDA to Teensy pin " + juce::String (pins::switchChipData) + ", SCL to pin " + juce::String (pins::switchChipClock)
               + " (these two swapped is the usual slip), VIN to the Teensy's 3.3V, GND to ground, Rst joined to VIN, and its address pins (D0, D1, D2) left unwired. "
                 "If it answers but drops out, one of those wires is loose or a solder joint is dry.",
             "Step 3, Wiring: Teensy pins", "wiring");
    }

    //==============================================================================
    // The screens' own 3.3 V, read with a multimeter.
    for (int i = 0; i < 2; ++i)
    {
        const double v = volts[i];
        State state = State::waiting;
        juce::String text = i == 0 ? "Before any screen is plugged in: measure between the 3.3 V strip and the GND strip of a row, and type the reading in."
                                   : "With every screen plugged in and lit: measure at the screen furthest from the Pololu board, and type the reading in.";
        juce::String fix = "The Pololu board (D24V22F3) takes the charger's 5 V on VIN and gives 3.3 V on VOUT; its GND joins the Teensy's ground. "
                           "Nothing: the charger, the USB-C breakout, or VIN and GND swapped. About 5 V: VIN is on the strip in place of VOUT. "
                           "Never plug a screen into a strip that reads above " + juce::String (voltsHigh, 2) + " V.";

        if (v >= 0.0)
        {
            const auto reading = juce::String (v, 2) + " V";

            if (v > voltsHigh)
            {
                state = State::fail;
                text = reading + ": too high for the screens. Unplug the charger before a screen goes on.";
            }
            else if (v >= voltsLow)
            {
                state = State::pass;
                text = reading + ": good.";
            }
            else if (i == 1 && v >= voltsSag)
            {
                state = State::look;
                text = reading + ": the screens will work, but it sags under their load.";
                fix = "Run the 3.3 V in thicker wire, or feed each row strip with its own wire from the Pololu board's VOUT. "
                      "Measure at the Pololu's VOUT too: if it is low there, the charger is too weak (it should give 2 A).";
            }
            else
            {
                state = State::fail;
                text = reading + ": too low.";
            }
        }

        add (stagePower, -1, i == 0 ? "power" : "powerload", i == 0 ? "3.3 V, no screens" : "3.3 V, screens lit", state, text, fix,
             "Step 3, Wiring: The rest, one line each (Screen power)", "wiring");
    }

    // The same 3.3 V as the controller reads it through the sense wire: rougher, but it is there all the time.
    {
        State state = State::waiting;
        juce::String text = "Nothing on the sense wire yet. Once it is fitted and the screens' supply is on, the rig reads the 3.3 V by itself.";
        juce::String fix = "The sense wire: from the screens' 3.3 V strip through one 10 k resistor to Teensy pin " + juce::String (pins::screenSense)
                           + ", and a second 10 k resistor from pin " + juce::String (pins::screenSense) + " to ground. Never the strip straight to the pin. "
                             "Reads nothing: the screens' supply is off, the wire is on another pin, or the controller's program is older than this check. "
                             "Reads far off while the multimeter reads right: the two resistors are not the same value.";
        const auto about = [] (double v) { return "about " + juce::String (v, 2) + " V"; };
        const juce::String now = senseNow >= 0.0 ? about (senseNow) + " now" : juce::String ("nothing now (the supply is off)");

        if (senseHighest >= 0.0)
        {
            if (senseHighest > senseHigh)
            {
                state = State::fail;
                text = "Read " + about (senseHighest) + ", " + now + ": too high for the screens. Unplug the charger before a screen goes on.";
            }
            else if (senseLowest < senseLow)
            {
                state = State::fail;
                text = "Read " + about (senseLowest) + ", " + now + ": too low.";
            }
            else if (senseHighest - senseLowest > senseSag)
            {
                state = State::look;
                text = "Drops from " + about (senseHighest) + " to " + about (senseLowest) + " (" + now + "): it sags when the screens light.";
                fix = "Run the 3.3 V in thicker wire, or feed each row strip with its own wire from the Pololu board's VOUT. "
                      "Measure at the Pololu's VOUT too: if it is low there, the charger is too weak (it should give 2 A).";
            }
            else
            {
                state = State::pass;
                text = "Reads " + now + ", steady (between " + juce::String (senseLowest, 2) + " and " + juce::String (senseHighest, 2)
                         + " V this sitting). The sense wire is good to about " + juce::String (senseRough, 2) + " V: the multimeter's two lines are the exact ones.";
            }
        }

        add (stagePower, -1, "sense", "3.3 V, sense wire", state, text, fix, "Step 3, Wiring: The rest, one line each (Sense wire)", "wiring");
    }

    //==============================================================================
    // The screens: Tom says what each shows.
    for (int i = 0; i < tile::maxScreens; ++i)
    {
        const int seen = screenSeen[(size_t) i];
        const bool notDriven = screensCount > 0 && i >= screensCount && t - statusAt < 6000.0;
        State state = seen == seenGood ? State::pass : seen == seenNothing ? State::waiting : State::fail;
        juce::String text = seen == seenNothing ? (notDriven ? "The program on the controller drives screens 1 to " + juce::String (screensCount) + " only."
                                                             : juce::String ("Not looked at yet."))
                                                : "Tom saw: " + seenName (seen) + ".";
        juce::String fix;
        const auto place = screenPlace (i);

        switch (seen)
        {
            case seenDark:
                fix = "No light at all: this screen's VCC, BL or GND at its plug or on the row strip, or its plug is on the wrong way round. "
                      "If the whole row is dark, the row strip's 3.3 V or GND wire.";
                break;
            case seenBlank:
                fix = "Lit with no picture: its CS wire (" + place + "), or SCL, SDA, DC or RST at its plug. "
                      "If every screen in the row is the same, that shared wire on the row strip.";
                break;
            case seenWrong:
                fix = "Another screen's number: its CS wire is on the wrong chip output. This screen's is " + place + ".";
                break;
            case seenBroken:
                fix = "A torn or flickering picture: a loose clock (SCL) or data (SDA) wire at its plug, or its lead is too long for the speed the "
                      "controller sends at. Say so in the report: the speed is one number in the controller's program.";
                break;
            default:
                fix = "Its CS wire comes from " + place + "; the other seven are shared along its row strip.";
                break;
        }

        add (stageScreens, i, "scr" + juce::String (i + 1), "Screen " + juce::String (i + 1), state, text, fix,
             "Step 3, Wiring: Screens on plugs", "screen-plugs").seen = seen;
    }

    //==============================================================================
    // The footswitches.
    for (int i = 0; i < bc::numSwitches; ++i)
    {
        const auto& s = switches[(size_t) i];
        State state = State::waiting;
        juce::String text = s.presses > 0 ? "Seen " + juce::String (s.presses) + (s.presses == 1 ? " press" : " presses") + ", not yet as the switch asked for."
                                          : juce::String ("Not pressed yet.");

        if (s.stuck)
        {
            state = State::fail;
            text = "Reads pressed all the time.";
        }
        else if (s.passed)
        {
            state = s.bounces > 0 ? State::look : State::pass;
            text = "Pressed and let go (" + juce::String (s.presses) + (s.presses == 1 ? " press" : " presses") + ")."
                 + (s.bounces > 0 ? " " + juce::String (s.bounces) + " came within " + juce::String ((int) bounceMs) + " ms of a let-go: this switch's contact bounces for longer than most."
                                  : juce::String());
        }
        else if (s.cameAs >= 0)
        {
            state = State::fail;
            text = "A press arrived as " + boardSwitchName (s.cameAs) + " while this switch was asked for.";
        }
        else if (s.gaveUp)
        {
            state = State::fail;
            text = "Pressed, and nothing arrived.";
        }
        else if (pins::switchChipBit (i) >= 0 && fresh && ! last.chipAnswering)
        {
            text = "Waits for the switch chip (MCP23017), which is not answering.";
        }

        const auto place = switchPlace (i);
        juce::String fix = "Its wire goes to " + place + ", through plug " + switchPlug (i) + ", its pin " + juce::String (pins::switchPlugs[i].pin) + ". ";

        if (s.stuck)
            fix << "Pressed all the time means its wire touches ground somewhere, or it is on the switch's other pair of lugs (the pair that is joined until you press). "
                   "Let go of it, and it clears by itself once it reads open.";
        else if (s.cameAs >= 0)
            fix << "If you did press this one, its wire sits where " << boardSwitchName (s.cameAs) << "'s belongs (" << switchPlace (s.cameAs)
                << "): swap the two. If you pressed the other switch by mistake, press this one now.";
        else
            fix << "Nothing arriving: a crimp pulled out of the plug, the wire off the switch's lug, or the plug's ground (pin 4, shared by the three switches on that plug: "
                   "if all three are dead, it is the ground).";

        if (s.bounces > 0)
            fix << " A switch that bounces still works here, but note it: it may be one to swap for a spare.";

        add (stageSwitches, i, "sw" + juce::String (i + 1), boardSwitchName (i), state, text, fix,
             "Step 3, Wiring: Leads cut for the finished board", "wiring");
    }

    //==============================================================================
    // The knobs.
    for (int i = 0; i < bc::numEncoders; ++i)
    {
        const auto& k = knobs[(size_t) i];
        const bool stuck = closedSince[(size_t) (bc::numSwitches + i)] >= 0.0 && t - closedSince[(size_t) (bc::numSwitches + i)] >= stuckMs;
        const auto counts = juce::String (k.clockwise) + " clicks clockwise, " + juce::String (k.anticlockwise) + " anticlockwise, "
                          + juce::String (k.pushes) + (k.pushes == 1 ? " push" : " pushes") + ".";
        juce::StringArray todo;

        if (k.phase < 1)    todo.add ("turn clockwise");
        if (k.phase < 2)    todo.add ("turn anticlockwise");
        if (k.pushes == 0)  todo.add ("push");

        State state = State::waiting;
        juce::String text = "Still to do: " + todo.joinIntoString (", ") + ".";

        if (stuck)
        {
            state = State::fail;
            text = "Its push reads pressed all the time.";
        }
        else if (k.passed)
        {
            state = State::pass;
            text = counts;
        }
        else if (k.backwards)
        {
            state = State::fail;
            text = "Counts backwards: turned clockwise, it counted down.";
        }
        else if (k.cameAs >= 0)
        {
            state = State::fail;
            text = "A turn or push arrived as " + boardEncoderName (k.cameAs) + " while this knob was asked for.";
        }
        else if (k.gaveUp)
        {
            state = State::fail;
            text = "Nothing arrived for: " + todo.joinIntoString (", ") + ". (" + counts + ")";
        }

        const auto& p = pins::knobs[i];
        juce::String fix = "Plug P" + juce::String (pins::firstKnobPlug + i) + ": pin 1 A (Teensy pin " + juce::String (p.a) + "), pin 2 B (pin " + juce::String (p.b)
                         + "), pin 3 the push (pin " + juce::String (p.push) + "), pin 4 ground; the middle leg of the three and one push leg go to ground. ";

        if (k.backwards)
            fix << "Swap its A and B wires (pins " << p.a << " and " << p.b << "), then turn it clockwise again.";
        else if (k.cameAs >= 0)
            fix << "If you did turn this one, its plug is in " << boardEncoderName (k.cameAs) << "'s place: swap the two plugs. If you turned the other by mistake, turn this one now.";
        else
            fix << "No count when turned: A or B is not reaching its pin, or the ground is missing (one wire dead gives no count at all, not half). "
                   "Counts that jump or go both ways: a loose A or B. No push: the push wire, or the push legs not joined to ground at the encoder.";

        add (stageKnobs, i, "enc" + juce::String (i + 1), boardEncoderName (i), state, text, fix,
             "Step 3, Wiring: The rest, one line each (Encoders)", "wiring");
    }

    //==============================================================================
    // The kick pad.
    {
        int highest = 0, lowest = 0, restless = 0, sitsHigh = 0;

        for (int i = 0; i < restCount; ++i)
        {
            highest = juce::jmax (highest, rest[(size_t) i].high);
            lowest = juce::jmax (lowest, rest[(size_t) i].low);
            restless += rest[(size_t) i].high >= padQuietLevel ? 1 : 0;
            sitsHigh += rest[(size_t) i].low >= padStuckLevel ? 1 : 0;
        }

        State state = State::waiting;
        juce::String text = ! fresh ? juce::String ("Waits for the controller.")
                                    : "Leave the pad and the switches alone: listening (" + juce::String (restCount) + " of 3 seconds).";
        juce::String fix = "The pad's parts, as in bench Test D: red wire to point P, black to ground; at P a 1 M resistor to ground, a diode up to 3.3V (stripe at 3.3V), "
                           "a diode up from ground (stripe at P), and 10 k from P to Teensy pin " + juce::String (pins::pad) + ". ";

        if (restCount >= 3)
        {
            if (sitsHigh * 2 > restCount)
            {
                state = State::fail;
                text = "The pad's pin sits at " + juce::String (lowest) + " of 4095 with nobody touching it. It should rest near 0.";
                fix << "A pin that sits high: the diode to 3.3V is the wrong way round (its stripe must be at the 3.3V end), or point P touches 3.3V.";
            }
            else if (restless * 3 > restCount)
            {
                state = State::look;
                text = "The pad's pin jumps up to " + juce::String (highest) + " of 4095 with nobody touching it (a hit counts from 80 unless you moved it).";
                fix << "A restless pin: the 1 M resistor is missing or off ground, or the screens' wires are getting in (does it only jump while the screens redraw? the clock is pin " << pins::screenClock
                    << "). The cure for the second is moving the pad to pin "
                    << pins::padSecondChoice << ": say so in the report, it needs a new program too.";
            }
            else
            {
                state = State::pass;
                text = "Quiet at rest: never above " + juce::String (highest) + " of 4095.";
            }
        }

        add (stagePad, -1, "padrest", "Pad at rest", state, text, fix, "Step 3, Wiring: The rest, one line each (Kick pad)", "wiring");

        state = State::waiting;
        text = "Stomp the pad " + juce::String ((int) padHitsWanted) + " times: " + juce::String (juce::jmin (hits, (int) padHitsWanted)) + " heard."
             + (hits == 0 && lastKnock > 0 ? " A knock of " + juce::String (lastKnock) + " of 4095 arrived but was too small to count." : juce::String());

        if (hits >= padHitsWanted)
        {
            juce::StringArray tall;

            for (int i = 0; i < padHitsWanted; ++i)
                tall.add (heights[(size_t) i] >= 0 ? juce::String (heights[(size_t) i]) + " (strength " + juce::String (strengths[(size_t) i]) + ")" : "strength " + juce::String (strengths[(size_t) i]));

            state = State::pass;
            text = juce::String ((int) padHitsWanted) + " stomps heard, heights of 4095: " + tall.joinIntoString (", ") + ".";
        }

        add (stagePad, -1, "padhit", "Pad stomps", state, text,
             "No stomp heard: the pad's two wires at point P and ground, or the 10 k resistor to pin " + juce::String (pins::pad)
               + ". Knocks that are too small to count: stomp harder, or lower the board pad's Counts from on the Kick pad tab. "
                 "Every stomp at full height (near 4095) however soft: the 1 M resistor is missing.",
             "Step 3, Wiring: The rest, one line each (Kick pad)", "wiring");

        state = State::waiting;
        text = "Waits for the three stomps above.";
        const auto knock = crossKnock > 0 ? " The biggest knock a footswitch made on the pad was " + juce::String (crossKnock) + " of 4095." : juce::String();

        if (crossHits > 0)
        {
            state = State::fail;
            text = "A stomp on " + boardSwitchName (crossSwitch) + " set the pad off (" + juce::String (crossHits) + (crossHits == 1 ? " time" : " times")
                 + ", the tallest " + juce::String (crossHeight) + " of 4095).";
        }
        else if (hits >= padHitsWanted && pressesWatched >= crossPressesWanted)
        {
            state = State::pass;
            text = juce::String (pressesWatched) + " footswitch presses, and none set the pad off." + knock;
        }
        else if (hits >= padHitsWanted)
        {
            text = "Stomp the footswitches around the pad, hard: " + juce::String (pressesWatched) + " of " + juce::String ((int) crossPressesWanted) + " presses, none has set it off." + knock;
        }

        add (stagePad, -1, "padcross", "Pad and switches", state, text,
             "A footswitch that sets the pad off is shaking the board under it. On the Kick pad tab raise the board pad's Counts from to just above the height shown, "
             "then press Start again on this stage. If that makes soft stomps on the pad go missing, the pad needs softer mounting (foam under its plate), not a higher level.",
             "Step 5, Tests, in order (the kick pad on the board)", "tests");
    }

    return all;
}

std::vector<BoardCheck::Line> BoardCheck::lines() const
{
    const auto t = now();
    const juce::ScopedLock sl (lock);
    return linesAt (t);
}

BoardCheck::Sum BoardCheck::sum (int s) const
{
    Sum total;

    for (const auto& l : lines())
    {
        if (s >= 0 && l.stage != s)
            continue;

        ++total.of;
        total.pass += l.state == State::pass ? 1 : 0;
        total.fail += l.state == State::fail ? 1 : 0;
        total.look += l.state == State::look ? 1 : 0;
    }

    return total;
}

BoardCheck::Target BoardCheck::target() const
{
    const juce::ScopedLock sl (lock);
    Target t;
    t.stage = stage;
    t.index = stage == stageScreens ? targetScreen : stage == stageSwitches ? targetSwitch : stage == stageKnobs ? targetKnob : -1;
    t.phase = stage == stageKnobs && targetKnob >= 0 ? knobs[(size_t) targetKnob].phase : 0;
    return t;
}

juce::String BoardCheck::doNow() const
{
    const auto t = now();
    const juce::ScopedLock sl (lock);
    const auto all = linesAt (t);
    const auto stateOf = [&] (const char* id)
    {
        for (const auto& l : all)
            if (l.id == id)
                return l.state;
        return State::waiting;
    };

    switch (stage)
    {
        case stageController:
            return stateOf ("controller") == State::pass && stateOf ("chip") != State::fail && stateOf ("chip") != State::waiting
                     ? "Both answer. On to the next stage."
                     : stateOf ("controller") == State::pass ? "The controller answers. Now the switch chip: see below."
                                                             : "Plug the controller's USB lead into this computer.";
        case stagePower:
            return volts[0] < 0.0 ? "Before any screen is plugged in, measure the screens' 3.3 V with a multimeter and type it in."
                 : volts[1] < 0.0 ? "With every screen lit, measure at the furthest screen and type it in."
                                  : "Both readings are in. Measure again any time and type the new one over.";
        case stageScreens:
            return targetScreen < 0 ? "Every screen is marked. Tap one to mark it again."
                                    : "Look at screen " + juce::String (targetScreen + 1) + ". It should flash green with a big " + juce::String (targetScreen + 1) + ". What does it show?";
        case stageSwitches:
            return targetSwitch < 0 ? "Every switch is done. Tap one to try it again."
                                    : "Press and let go of " + boardSwitchName (targetSwitch) + ". Its own screen flashes yellow.";
        case stageKnobs:
        {
            if (targetKnob < 0)
                return "Every knob is done. Tap one to try it again.";

            const auto& k = knobs[(size_t) targetKnob];
            const auto name = boardEncoderName (targetKnob);
            return k.phase == 0 ? "Turn " + name + " clockwise, a quarter of a turn."
                 : k.phase == 1 ? "Now turn " + name + " anticlockwise, a quarter of a turn."
                                : "Now push " + name + " and let go.";
        }
        case stagePad:
            return stateOf ("padrest") == State::waiting ? "Hands and feet off the board for five seconds."
                 : hits < padHitsWanted ? "Stomp the kick pad " + juce::String ((int) padHitsWanted) + " times, a second apart."
                 : stateOf ("padcross") == State::waiting ? "Now stomp the footswitches around the pad, hard, " + juce::String ((int) crossPressesWanted) + " presses in all."
                                                          : juce::String ("The pad is done.");
        default:
            return {};
    }
}

juce::String BoardCheck::hint (int s) const
{
    const auto t = now();
    const juce::ScopedLock sl (lock);

    if (s == stageScreens)
    {
        int marked = 0, good = 0, dark = 0, wrong = 0;
        std::array<int, 3> chipMarked {}, chipBad {};

        for (int i = 0; i < tile::maxScreens; ++i)
        {
            const int seen = screenSeen[(size_t) i];

            if (seen == seenNothing)
                continue;

            ++marked;
            good += seen == seenGood ? 1 : 0;
            dark += seen == seenDark ? 1 : 0;
            wrong += seen == seenWrong ? 1 : 0;
            const auto chip = (size_t) (pins::screenChipBit (i) / 8);     // not i / 8: screens 7 and 8 are on chip 2 (BoardPins.h)
            ++chipMarked[chip];
            chipBad[chip] += seen != seenGood && seen != seenDark ? 1 : 0;
        }

        if (marked >= 3 && dark == marked)
            return "Every screen marked so far is dark. That is the screens' own 3.3 V (the Power stage), or the ground between the Pololu board and the row strips.";

        if (marked >= 3 && good == 0 && wrong == marked)
            return "Every screen shows another's number. If they all show the same picture, the latch wire is the one to check: Teensy pin "
                 + juce::String (pins::chipLatch) + " to pin 12 (RCLK) of all three chips.";

        if (marked >= 3 && good == 0 && dark == 0)
            return "No screen marked so far has a good picture. Look at what they share: clock (Teensy pin " + juce::String (pins::screenClock) + "), data (pin "
                 + juce::String (pins::screenData) + "), DC (pin " + juce::String (pins::screenDC) + "), RST (pin " + juce::String (pins::screenReset)
                 + "), and the three chips' power (pins 16 and 10 to the Teensy's 3.3V, pins 8 and 13 to ground).";

        for (int chip = 1; chip < 3; ++chip)
            if (chipMarked[(size_t) chip] >= 2 && chipBad[(size_t) chip] == chipMarked[(size_t) chip] && chipMarked[0] > 0 && chipBad[0] == 0)
                return "Chip 1's screens are right and chip " + juce::String (chip + 1) + "'s are not. The chips pass the data along a chain: check chip "
                     + juce::String (chip) + "'s pin 9 (QH') to chip " + juce::String (chip + 1) + "'s pin 14 (SER), and that chip " + juce::String (chip + 1)
                     + " has its power (pin 16 and pin 10 to 3.3V, pin 8 and pin 13 to ground), clock (pin 11) and latch (pin 12).";

        return {};
    }

    if (s == stageSwitches)
    {
        if (controllerFresh (t) && ! last.chipAnswering)
        {
            juce::StringArray onTeensy;

            for (int sw = 0; sw < bc::numSwitches; ++sw)
                if (pins::switchTeensyPin (sw) >= 0)
                    onTeensy.add ("SW " + juce::String (sw + 1));

            return "The switch chip (MCP23017) is not answering, so only " + onTeensy.joinIntoString (", ") + " can be read. See the Controller stage.";
        }

        // A whole plug dead while others work points at the plug's one ground wire.
        static const int plugs[6][3] = { { 0, 1, 2 }, { 3, 4, 5 }, { 6, 7, 8 }, { 9, 10, 11 }, { 17, 12, 13 }, { 14, 15, 16 } };
        int anyPassed = 0;

        for (const auto& sw : switches)
            anyPassed += sw.passed ? 1 : 0;

        for (const auto& plug : plugs)
        {
            int dead = 0;

            for (int sw : plug)
                dead += switches[(size_t) sw].gaveUp && ! switches[(size_t) sw].passed ? 1 : 0;

            if (dead == 3 && anyPassed > 0)
                return "All three switches on plug " + switchPlug (plug[0]) + " are dead while others work: that is the plug's ground wire (pin 4), "
                       "which runs lug to lug across the three.";
        }

        return {};
    }

    return {};
}

//==============================================================================
std::array<tile::Tile, tile::maxScreens> BoardCheck::tiles() const
{
    const auto t = now();
    const juce::ScopedLock sl (lock);
    const auto all = linesAt (t);
    std::array<tile::Tile, tile::maxScreens> out;

    for (int i = 0; i < tile::maxScreens; ++i)
    {
        auto& tileOut = out[(size_t) i];

        if (stage == stageSwitches)
        {
            State state = State::waiting;

            for (const auto& l : all)
                if (l.stage == stageSwitches && l.index == i)
                    state = l.state;

            tileOut = i == targetSwitch ? numberTile (i + 1, "PRESS", tile::colours::yellow, true)
                    : state == State::pass || state == State::look ? numberTile (i + 1, "OK", tile::colours::green, false)
                    : state == State::fail ? numberTile (i + 1, "CHECK", tile::colours::red, false)
                                           : numberTile (i + 1, "SW", tile::colours::dim, false);
        }
        else if (stage == stageScreens)
        {
            const int seen = screenSeen[(size_t) i];
            tileOut = i == targetScreen ? numberTile (i + 1, "SCREEN", tile::colours::green, true)
                    : seen == seenGood ? numberTile (i + 1, "OK", tile::colours::green, false)
                                       : numberTile (i + 1, "SCREEN", tile::colours::dim, false);
        }
        else
        {
            tileOut = numberTile (i + 1, "SCREEN", tile::colours::dim, false);
        }
    }

    return out;
}

//==============================================================================
juce::String BoardCheck::reportText() const
{
    const auto all = lines();
    juce::StringArray out;
    out.add ("THE BOARD CHECK (plywood test board)");
    out.add ("------------------------------------");

    Sum total;

    for (const auto& l : all)
    {
        ++total.of;
        total.pass += l.state == State::pass ? 1 : 0;
        total.fail += l.state == State::fail ? 1 : 0;
        total.look += l.state == State::look ? 1 : 0;
    }

    if (total.pass + total.fail + total.look == 0)
    {
        out.add ("Not started (the Rig screen's Board check; docs/bench-test.md, \"The board check\").");
        return out.joinIntoString ("\n") + "\n";
    }

    out.add (juce::String (total.pass) + " of " + juce::String (total.of) + " passed, " + juce::String (total.fail) + " failed, "
               + juce::String (total.look) + " to look at, " + juce::String (total.of - total.pass - total.fail - total.look) + " not done.");

    for (int s = 0; s < numStages; ++s)
    {
        out.add (stageName (s) + ":");

        for (const auto& l : all)
        {
            if (l.stage != s)
                continue;

            static const char* const marks[] = { "  ....  ", "  PASS  ", "  FAIL  ", "  LOOK  " };
            out.add (marks[(int) l.state] + l.label.paddedRight (' ', 24) + " " + l.text);

            if (l.state == State::fail || l.state == State::look)
                out.add ("          Check: " + l.fix + " (" + l.step + ")");
        }

        if (const auto h = hint (s); h.isNotEmpty())
            out.add ("  NOTE  " + h);
    }

    return out.joinIntoString ("\n") + "\n";
}

//==============================================================================
juce::File BoardCheck::stateFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("GigRig").getChildFile ("board-check.txt");
}

juce::String BoardCheck::stateText() const
{
    const auto all = lines();
    const juce::ScopedLock sl (lock);
    juce::StringArray out;

    // One line per thing found. The words before the "=" are saved on Tom's disk: never rename them, only add.
    for (int i = 0; i < 2; ++i)
        if (volts[i] >= 0.0)
            out.add (juce::String (i == 0 ? "volts.power=" : "volts.powerload=") + juce::String (volts[i], 3));

    for (int i = 0; i < tile::maxScreens; ++i)
        if (screenSeen[(size_t) i] != seenNothing)
            out.add ("seen.scr" + juce::String (i + 1) + "=" + juce::String (screenSeen[(size_t) i]));

    for (const auto& l : all)
        if ((l.stage == stageSwitches || l.stage == stageKnobs || l.stage == stagePad) && l.state != State::waiting)
            out.add ("found." + l.id + "=" + stateWord (l.state) + " " + l.text.replaceCharacters ("\r\n", "  "));

    return out.joinIntoString ("\n") + (out.isEmpty() ? "" : "\n");
}

void BoardCheck::loadStateText (const juce::String& text)
{
    const juce::ScopedLock sl (lock);
    kept.clear();

    for (const auto& line : juce::StringArray::fromLines (text))
    {
        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim();
        const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();

        if (key == "volts.power")           volts[0] = value.getDoubleValue();
        else if (key == "volts.powerload")  volts[1] = value.getDoubleValue();
        else if (key.startsWith ("seen.scr"))
        {
            const int screen = key.substring (8).getIntValue() - 1, seen = value.getIntValue();

            if (screen >= 0 && screen < tile::maxScreens && seen >= 0 && seen < numSeen)
                screenSeen[(size_t) screen] = seen;
        }
        else if (key.startsWith ("found."))
        {
            Kept k;
            k.state = stateFromWord (value.upToFirstOccurrenceOf (" ", false, false));
            k.text = value.fromFirstOccurrenceOf (" ", false, false);

            if (k.state != State::waiting)
                kept[key.substring (6)] = k;
        }
    }
}

void BoardCheck::saveState() const
{
    if (! memoryOnDisk.load())
        return;

    const auto file = stateFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithText (stateText());
}

} // namespace gigrig
