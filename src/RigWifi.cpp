#include "RigWifi.h"
#include "RemoteServer.h"
#include "Launch.h"

namespace gigrig
{

namespace rigwifi
{
    namespace
    {
        juce::String valueOf (const juce::StringArray& lines, const juce::String& key, const char* mark)
        {
            for (const auto& l : lines)
                if (l.trimStart().startsWith (key))
                {
                    const auto rest = l.trimStart().substring (key.length()).trimStart();

                    if (rest.startsWith (mark))
                        return rest.substring (juce::String (mark).length()).trim();
                }

            return {};
        }

        juce::StringArray linesOf (const juce::File& f)
        {
            juce::StringArray a;

            if (f.existsAsFile())
                a.addLines (f.loadFileAsString());

            return a;
        }
    }

    int countNeighbours (const juce::String& arpTable, const juce::String& device)
    {
        // /proc/net/arp: "IP address  HW type  Flags  HW address  Mask  Device", one line each; flags 0x2 = answered lately.
        int n = 0;

        if (device.isEmpty())
            return 0;

        for (const auto& l : juce::StringArray::fromLines (arpTable))
        {
            const auto w = juce::StringArray::fromTokens (l, " \t", "");
            juce::StringArray words;

            for (const auto& x : w)
                if (x.isNotEmpty())
                    words.add (x);

            if (words.size() >= 6 && words[2] == "0x2" && words[5] == device)
                ++n;
        }

        return n;
    }

    Reading read (const juce::File& conf, const juce::File& state, int remotePort, juce::int64 nowMs, const juce::String& arpTable)
    {
        Reading r;

        if (! conf.existsAsFile())
            return r;

        r.setUp = true;
        const auto c = linesOf (conf), s = linesOf (state);
        const auto mode = valueOf (c, "mode", "=");
        const auto name = valueOf (c, "name", "=");
        auto address = valueOf (s, "address", ":");

        if (address.isEmpty())
            address = valueOf (c, "address", "=");

        const auto page = "http://" + address + ":" + juce::String (remotePort > 0 ? remotePort : RemoteServer::defaultPort);
        r.now = valueOf (s, "now", ":");
        auto joined = valueOf (s, "joined", ":");

        // The script writes its count only now and then (and not at all while a test runs without its service, 13 Dec 2026:
        // Tom's tablet was on the hotspot and the line said nothing had joined). The computer's own list of devices it has
        // heard from on the Wi-Fi lately is read here too, and the larger count wins.
        if (r.now == "hotspot" || r.now == "trying")
        {
            const int seen = countNeighbours (arpTable, valueOf (s, "device", ":"));

            if (seen > joined.getIntValue())
                joined = juce::String (seen);
        }
        const auto why = valueOf (s, "why", ":");

        const auto joinedText = [&joined]
        {
            const int n = joined.getIntValue();
            return joined.isEmpty() ? juce::String() : n == 0 ? juce::String (" Joined: 0.")
                                                     : " Joined: " + juce::String (n) + ".";
        };

        if (mode == "never" || r.now == "off")
        {
            r.level = health::info;
            r.text = "The rig's own hotspot is switched off (sudo linux/rig-wifi.sh auto switches it on).";
        }
        else if (r.now.isEmpty())
        {
            r.level = health::check;
            r.text = "The rig's Wi-Fi service has not said anything since this start. Run linux/rig-wifi.sh status.";
        }
        else if (r.now == "hotspot")
        {
            r.level = health::good;
            r.text = "Hotspot \"" + name + "\" on (" + valueOf (s, "band", ":") + "). Tablet: " + page + "." + joinedText();

            if (why.isNotEmpty())
                r.text << " " << why;
        }
        else if (r.now == "trying")
        {
            r.level = health::info;
            const auto until = valueOf (s, "until", ":").getLargeIntValue();
            const auto mins = until > 0 ? juce::jmax ((juce::int64) 0, (until * 1000 - nowMs) / 60000) : (juce::int64) -1;
            r.text = "Hotspot \"" + name + "\" is on for a test (" + valueOf (s, "band", ":") + ")"
                     + (mins >= 0 ? ", back to the home Wi-Fi in " + juce::String (mins) + (mins == 1 ? " minute." : " minutes.") : juce::String ("."))
                     + " Tablet: " + page + "." + joinedText();
        }
        else if (r.now == "home")
        {
            r.level = health::good;
            const auto home = valueOf (s, "home", ":");
            r.text = "Home Wi-Fi" + (home.isNotEmpty() ? " (" + home + ")" : juce::String())
                     + ". Tablet: " + page + ". Away: hotspot \"" + name + "\".";
        }
        else if (r.now == "waiting")
        {
            r.level = health::info;
            r.text = "Looking for home Wi-Fi; else hotspot \"" + name + "\" within a minute.";
        }
        else if (r.now == "stopped")
        {
            r.level = health::check;
            r.text = "No Wi-Fi. Hotspot back by itself in 2 min.";
        }
        else    // failed, or a word from a later script
        {
            r.level = health::check;
            r.text = "The rig's hotspot is not on" + (why.isNotEmpty() ? ": " + why : juce::String (".")) + " The board's screen still works.";
        }

        return r;
    }

    Reading readHere (int remotePort, juce::int64 nowMs)
    {
       #if JUCE_LINUX
        const juce::File conf ("/etc/gigrig-wifi/wifi.conf");

        if (! conf.existsAsFile())
            return {};

        return read (conf, juce::File ("/run/gigrig-wifi/state.txt"), remotePort, nowMs, juce::File ("/proc/net/arp").loadFileAsString());
       #else
        juce::ignoreUnused (remotePort, nowMs);
        return {};
       #endif
    }

    juce::String reportText (const Reading& r)
    {
        return "RIG WI-FI: " + (r.setUp ? r.text : juce::String ("not set up on this computer (linux/rig-wifi.sh, docs/rig-wifi.md).")) + "\n";
    }

    namespace
    {
        const char* const helper = "/usr/local/sbin/gigrig-wifi";

        juce::String whyNotRun (bool started, bool finished, const juce::String& said)
        {
            if (! started)
                return "The Wi-Fi helper could not be started.";

            if (! finished)
                return "The Wi-Fi helper did not answer in time.";

            if (said.containsIgnoreCase ("password is required") || said.containsIgnoreCase ("not allowed")
                || said.containsIgnoreCase ("may not run"))
                return "The app is not allowed to do this yet. In a Terminal: sudo ~/gig-rig-code/linux/rig-wifi.sh setup";

            if (said.containsIgnoreCase ("command not found") || said.containsIgnoreCase ("No such file"))
                return "The rig's own Wi-Fi is not set up on this computer (docs/rig-wifi.md).";

            return {};
        }

        juce::String errorLine (const juce::String& said)
        {
            for (const auto& l : juce::StringArray::fromLines (said))
                if (l.startsWith ("error:"))
                    return l.substring (6).trim();

            return {};
        }
    }

    Secret parseShow (const juce::String& said, bool started, bool finished, int exitCode)
    {
        Secret s;
        s.error = whyNotRun (started, finished, said);

        if (s.error.isNotEmpty())
            return s;

        for (const auto& l : juce::StringArray::fromLines (said))
        {
            if (l.startsWith ("name: "))            s.name = l.substring (6);
            else if (l.startsWith ("password: "))   s.password = l.substring (10);
            else if (l.startsWith ("code: "))       s.codeBase64 = l.substring (6).trim();
        }

        s.ok = exitCode == 0 && s.password.isNotEmpty();

        if (! s.ok)
        {
            s.password = {};
            s.codeBase64 = {};
            s.error = errorLine (said);

            if (s.error.isEmpty())
                s.error = "The Wi-Fi helper did not give the password.";
        }

        return s;
    }

    juce::String passwordProblem (const juce::String& pw)
    {
        if (pw.length() < 8)    return "The password needs at least 8 letters.";
        if (pw.length() > 63)   return "The password can be at most 63 letters.";

        for (auto ch : pw)
            if (ch < 0x20 || ch > 0x7e)
                return "Only ordinary letters, numbers and signs (no accents or emoji).";

        if (pw.startsWithChar (' ') || pw.endsWithChar (' '))
            return "The password cannot start or end with a space.";

        return {};
    }

    Secret showHere()
    {
       #if JUCE_LINUX
        const auto r = launch::run ({ "sudo", "-n", helper, "app-show" }, 8000);
        return parseShow (r.said, r.started, r.finished, r.exitCode);
       #else
        Secret s;
        s.error = "The rig's own Wi-Fi is only on the rig computer.";
        return s;
       #endif
    }

    juce::String setHere (const juce::String& password, bool& restarting)
    {
        restarting = false;
        const auto problem = passwordProblem (password);

        if (problem.isNotEmpty())
            return problem;

       #if JUCE_LINUX
        const auto r = launch::run ({ "sudo", "-n", helper, "app-password" }, 15000, password + "\n");
        const auto why = whyNotRun (r.started, r.finished, r.said);

        if (why.isNotEmpty())
            return why;

        if (r.exitCode == 0 && r.said.contains ("ok"))
        {
            restarting = r.said.contains ("restarting");
            return {};
        }

        const auto e = errorLine (r.said);
        return e.isNotEmpty() ? e : juce::String ("The password was not changed.");
       #else
        return "The rig's own Wi-Fi is only on the rig computer.";
       #endif
    }

    juce::String switchHere (bool hotspot)
    {
       #if JUCE_LINUX
        const auto r = launch::run ({ "sudo", "-n", helper, hotspot ? "app-hotspot" : "app-home" }, 8000);
        const auto why = whyNotRun (r.started, r.finished, r.said);

        if (why.isNotEmpty())
            return why;

        if (r.exitCode == 0 && r.said.contains ("ok"))
            return {};

        const auto e = errorLine (r.said);
        return e.isNotEmpty() ? e : juce::String ("The Wi-Fi did not change.");
       #else
        juce::ignoreUnused (hotspot);
        return "The rig's own Wi-Fi is only on the rig computer.";
       #endif
    }

    //==========================================================================
    bool isPhoneDriver (const juce::String& d)
    {
        return d == "rndis_host" || d == "cdc_ncm" || d == "cdc_ether" || d == "ipheth";
    }

    namespace
    {
        struct Route { juce::String dev; juce::uint32 dest = 0, mask = 0; int metric = 0; };

        std::vector<Route> routesOf (const juce::String& table)
        {
            // /proc/net/route: "Iface Destination Gateway Flags RefCnt Use Metric Mask MTU Window IRTT", numbers in hex.
            std::vector<Route> all;

            for (const auto& l : juce::StringArray::fromLines (table))
            {
                juce::StringArray w;
                w.addTokens (l, " \t", "");
                w.removeEmptyStrings();

                if (w.size() < 8 || w[0] == "Iface" || (w[3].getHexValue32() & 1) == 0)     // flag 1: the route is up
                    continue;

                all.push_back ({ w[0], (juce::uint32) w[1].getHexValue32(), (juce::uint32) w[7].getHexValue32(), w[6].getIntValue() });
            }

            return all;
        }

        juce::String wayName (const juce::String& dev)
        {
            return dev.startsWith ("wl") ? juce::String ("the Wi-Fi") : dev.startsWith ("en") || dev.startsWith ("eth") ? juce::String ("the network cable") : dev;
        }
    }

    PhoneReading readPhone (const juce::Array<PhoneLink>& links, const juce::String& routeTable, bool setUp)
    {
        PhoneReading r;
        r.setUp = setUp;
        r.plugged = ! links.isEmpty();

        if (! r.plugged)
            return r;

        const auto isPhone = [&links] (const juce::String& dev)
        {
            for (const auto& l : links)
                if (l.name == dev)
                    return true;

            return false;
        };

        const auto routes = routesOf (routeTable);
        const Route* best = nullptr;           // the way out the computer uses: the lowest metric among the defaults
        bool phoneAddress = false, otherDefault = false;

        for (const auto& a : routes)
        {
            if (a.dest == 0 && a.mask == 0)
            {
                if (best == nullptr || a.metric < best->metric)
                    best = &a;

                otherDefault = otherDefault || ! isPhone (a.dev);
                continue;
            }

            if (! isPhone (a.dev))
                continue;

            phoneAddress = true;

            // The phone picks its own addresses (Android picks afresh among many). If they overlap the rig's own network
            // (the hotspot takes the home address), the tablet's answers could go to the phone.
            for (const auto& b : routes)
                if (b.mask != 0 && ! isPhone (b.dev) && (a.dest & a.mask & b.mask) == (b.dest & a.mask & b.mask))
                    r.clash = true;
        }

        r.carries = best != nullptr && isPhone (best->dev);
        const auto& first = links.getReference (0);

        if (r.clash)
        {
            r.level = health::check;
            r.text = "The phone's addresses clash with the rig's Wi-Fi: the tablet may lose the rig. Switch the phone's USB tethering off and on.";
        }
        else if (! phoneAddress)
        {
            r.level = health::check;
            r.text = "Phone on USB (" + first.name + "), no internet from it yet. Is the phone's own data on?";
        }
        else if (r.carries)
        {
            r.level = setUp || ! otherDefault ? health::good : health::check;
            r.text = "Phone internet on (" + first.name + "): song searches use the phone's data.";

            if (! setUp && otherDefault)
                r.text << " It won over the Wi-Fi: run sudo linux/phone-internet.sh setup.";
        }
        else
        {
            r.level = health::info;
            r.text = "Phone plugged in; the internet goes through " + (best != nullptr ? wayName (best->dev) : juce::String ("nothing")) + " (the phone waits).";
        }

        return r;
    }

    PhoneReading readPhoneHere()
    {
       #if JUCE_LINUX
        juce::Array<PhoneLink> links;

        for (const auto& dir : juce::File ("/sys/class/net").findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false))
        {
            const auto driver = dir.getChildFile ("device").getChildFile ("driver").getLinkedTarget().getFileName();

            if (isPhoneDriver (driver))
                links.add ({ dir.getFileName(), driver });
        }

        return readPhone (links, juce::File ("/proc/net/route").loadFileAsString(),
                          juce::File ("/etc/NetworkManager/conf.d/90-gigrig-phone.conf").existsAsFile());
       #else
        return {};
       #endif
    }

    juce::String phoneReportText (const PhoneReading& r)
    {
        return "PHONE INTERNET (USB tethering, docs/rig-wifi.md): "
               + (r.plugged ? r.text : juce::String ("no phone plugged in with USB tethering on."))
               + (r.setUp ? juce::String() : juce::String (" Not set up on this computer (sudo linux/phone-internet.sh setup)."))
               + "\n";
    }
}

} // namespace gigrig
