#pragma once

#include "Health.h"

#include <juce_core/juce_core.h>

namespace gigrig
{

/** The rig's own Wi-Fi (13 Dec 2026, Tom's yes; docs/rig-wifi.md): at home the rig computer joins the home Wi-Fi, anywhere
    else it makes its own hotspot, so the tablet always reaches the remote screen. All of that is linux/rig-wifi.sh (as root,
    outside the app). This only READS the two small files the script leaves, for the health list, the start-up check and
    the report. No screen, no network, nothing started. Checked by src/SpareDriveSelfTest.cpp (part "spare").

    With no set-up file (never set up, Windows, a Mac) it says nothing at all: no health line, one report line.
    The words read here ("mode =", "now:", "band:", "joined:" ...) are written by the script: never rename them, only add.
    The password is never in either file (the script's rule 5), so nothing here can show it. */
namespace rigwifi
{
    struct Reading
    {
        bool setUp = false;                 // the script's set-up file is there
        health::Level level = health::info;
        juce::String now;                   // the script's word: home, hotspot, trying, waiting, stopped, failed, off
        juce::String text;                  // in a sentence, for the health list and the report
    };

    /** Reads the set-up file and the state file. remotePort 0: not known here (the address is given with :8080). */
    Reading read (const juce::File& conf, const juce::File& state, int remotePort, juce::int64 nowMs);

    /** The same from the places the script uses on the rig computer (/etc/gigrig-wifi/wifi.conf, /run/gigrig-wifi/state.txt). */
    Reading readHere (int remotePort, juce::int64 nowMs);

    /** The report's line. */
    juce::String reportText (const Reading&);
}

} // namespace gigrig
