#include "RigWifi.h"
#include "RemoteServer.h"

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

    Reading read (const juce::File& conf, const juce::File& state, int remotePort, juce::int64 nowMs)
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
        const auto joined = valueOf (s, "joined", ":");
        const auto why = valueOf (s, "why", ":");
        r.now = valueOf (s, "now", ":");

        const auto joinedText = [&joined]
        {
            const int n = joined.getIntValue();
            return joined.isEmpty() ? juce::String() : n == 0 ? juce::String (" Nothing has joined it yet.")
                                                     : " " + juce::String (n) + (n == 1 ? " device has joined it." : " devices have joined it.");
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
            r.text = "Hotspot \"" + name + "\" is on (" + valueOf (s, "band", ":") + "). The tablet opens " + page + "." + joinedText();
        }
        else if (r.now == "trying")
        {
            r.level = health::info;
            const auto until = valueOf (s, "until", ":").getLargeIntValue();
            const auto mins = until > 0 ? juce::jmax ((juce::int64) 0, (until * 1000 - nowMs) / 60000) : (juce::int64) -1;
            r.text = "Hotspot \"" + name + "\" is on for a test (" + valueOf (s, "band", ":") + ")"
                     + (mins >= 0 ? ", back to the home Wi-Fi in " + juce::String (mins) + (mins == 1 ? " minute." : " minutes.") : juce::String ("."))
                     + " The tablet opens " + page + "." + joinedText();
        }
        else if (r.now == "home")
        {
            r.level = health::good;
            const auto home = valueOf (s, "home", ":");
            r.text = "On the home Wi-Fi" + (home.isNotEmpty() ? " (" + home + ")" : juce::String())
                     + ". The tablet opens " + page + ". Away from home the rig makes its own hotspot \"" + name + "\".";
        }
        else if (r.now == "waiting")
        {
            r.level = health::info;
            r.text = "Looking for the home Wi-Fi; without it the hotspot \"" + name + "\" comes up within a minute.";
        }
        else if (r.now == "stopped")
        {
            r.level = health::check;
            r.text = "No Wi-Fi: the hotspot is off and the home Wi-Fi is not joined. The hotspot comes back by itself in two minutes.";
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
        return read (juce::File ("/etc/gigrig-wifi/wifi.conf"), juce::File ("/run/gigrig-wifi/state.txt"), remotePort, nowMs);
       #else
        juce::ignoreUnused (remotePort, nowMs);
        return {};
       #endif
    }

    juce::String reportText (const Reading& r)
    {
        return "RIG WI-FI: " + (r.setUp ? r.text : juce::String ("not set up on this computer (linux/rig-wifi.sh, docs/rig-wifi.md).")) + "\n";
    }
}

} // namespace gigrig
