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
    The password is never in either file (the script's rule 5).

    THE PASSWORD (Tom, 13 Dec 2026: "there's no way I'm going to be able to remember that password"): showHere and setHere
    run the script's two app words through a one-line sudo rule its setup writes (app-show, app-password; the new password
    goes in on what the script reads, never as a word). The app asks only for the RIG'S OWN SCREEN: the board's page on
    this computer (RemoteServer says which requests come from this computer) and the window. A tablet or phone never gets
    the password or changes it: anyone on the home Wi-Fi can open the page, and changing it from the tablet would cut that
    very tablet off. The password is never kept by the app, never in the state, the report or a log. */
namespace rigwifi
{
    struct Reading
    {
        bool setUp = false;                 // the script's set-up file is there
        health::Level level = health::info;
        juce::String now;                   // the script's word: home, hotspot, trying, waiting, stopped, failed, off
        juce::String text;                  // in a sentence, for the health list and the report
    };

    /** Reads the set-up file and the state file. remotePort 0: not known here (the address is given with :8080).
        arpTable: the text of /proc/net/arp (anyone may read it), so devices on the hotspot are counted even when the
        script's own count is old. */
    Reading read (const juce::File& conf, const juce::File& state, int remotePort, juce::int64 nowMs, const juce::String& arpTable = {});

    /** How many devices on `device` the computer has heard from lately, from /proc/net/arp's text. */
    int countNeighbours (const juce::String& arpTable, const juce::String& device);

    /** The same from the places the script uses on the rig computer (/etc/gigrig-wifi/wifi.conf, /run/gigrig-wifi/state.txt). */
    Reading readHere (int remotePort, juce::int64 nowMs);

    /** The report's line. */
    juce::String reportText (const Reading&);

    /** What the script's "app-show" said: the hotspot's name, its password and a join code (an SVG picture, base64). */
    struct Secret
    {
        bool ok = false;
        juce::String name, password;
        juce::String codeBase64;            // empty without qrencode on the computer
        juce::String error;                 // in a sentence, when not ok
    };

    /** Reads what app-show printed (no program is run: checked by the self-test). */
    Secret parseShow (const juce::String& said, bool started, bool finished, int exitCode);

    /** Why a new password will not do (the script's own rules: 8 to 63 ordinary letters, numbers, spaces or signs, no
        space at either end), or empty when it will. The script checks again. */
    juce::String passwordProblem (const juce::String& password);

    /** On the rig computer only: runs "sudo -n /usr/local/sbin/gigrig-wifi app-show" (about a second). Elsewhere, not ok. */
    Secret showHere();

    /** On the rig computer only: gives the new password to "app-password". Empty when done, else why not. `restarting`
        says the hotspot was on and starts again with it in a few seconds (everything joined to it must join again). */
    juce::String setHere (const juce::String& password, bool& restarting);

    /** On the rig computer only (Tom's buttons, 13 Dec 2026): hotspot true = "Use rig Wi-Fi" now (the script's app-hotspot,
        a 4-hour test that comes back by itself), false = "Back to home Wi-Fi" now (app-home). Both are set going as the
        script's own job and answer at once. Empty when set going, else why not. */
    juce::String switchHere (bool hotspot);

    //==========================================================================
    /** Internet from the phone (29 Dec 2026, Tom: "just stick to phone usb tethering"; docs/rig-wifi.md, "Internet from
        the phone"). The rig's one Wi-Fi radio is the tablet's hotspot at a gig, so for the songbook's Ultimate Guitar search
        the phone goes on a USB lead into the board's USB socket with USB tethering on. linux/phone-internet.sh keeps it
        the LAST way out, so the home Wi-Fi always wins at home. This only READS what the computer already says about its
        network links (/sys/class/net and /proc/net/route, anyone may read them): no program run, nothing changed. */
    struct PhoneLink
    {
        juce::String name;                  // the computer's name for the link ("usb0", "enx...")
        juce::String driver;                // rndis_host, cdc_ncm, cdc_ether or ipheth
    };

    struct PhoneReading
    {
        bool setUp = false;                 // linux/phone-internet.sh setup has been run
        bool plugged = false;               // a phone is plugged in with USB tethering on
        bool carries = false;               // the internet goes through the phone now
        bool clash = false;                 // the phone's addresses overlap the rig's Wi-Fi (the tablet could lose the rig)
        health::Level level = health::info;
        juce::String text;                  // in a sentence; empty with no phone (no health line)
    };

    /** True for the drivers a phone's USB tethering shows up with (the script's own list). */
    bool isPhoneDriver (const juce::String& driver);

    /** links: the phone links plugged in now. routeTable: the text of /proc/net/route. */
    PhoneReading readPhone (const juce::Array<PhoneLink>& links, const juce::String& routeTable, bool setUp);

    /** The same from this computer (Linux only; elsewhere nothing). */
    PhoneReading readPhoneHere();

    /** The report's line ("PHONE INTERNET:", never rename). */
    juce::String phoneReportText (const PhoneReading&);
}

} // namespace gigrig
