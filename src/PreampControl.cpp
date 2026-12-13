#include "PreampControl.h"
#include "ScarlettPreamps.h"
#include "InputPatch.h"

#include <algorithm>

namespace gigrig
{

std::unique_ptr<PreampBackend> makePreampBackend (const juce::String& deviceName)
{
    // One line per make of interface the rig can set, chosen by the device's name. Project memory "interface-linux-gain"
    // has what is known of others (the MOTU UltraLite mk5 through a WebSocket on its own USB network link, the RME UCX II).
    if (auto scarlett = makeScarlettPreamps (deviceName))
        return scarlett;

    return nullptr;
}

void PreampControl::setBackend (std::unique_ptr<PreampBackend> b)
{
    backend = std::move (b);
    sent = notSent();
    instSent = instNotSent();
    airSent = instNotSent();
    safeSent = instNotSent();
    declined = {};
    pending.clear();
    autoOn = {};
    autoSeen = {};
    for (auto& w : autoLast)        w.clear();
    for (auto& w : autoUnitWord)    w.clear();

    if (backend != nullptr)
        backend->poll();        // looks for the unit's preamps now, so the first screen already knows
}

int PreampControl::channelFor (const MixerSetup& setup, int socket) noexcept
{
    if (socket < 0)
        return -1;

    for (int c = 0; c < numMixChannels; ++c)
        if (const auto& ch = setup.channel[(size_t) c]; ch.on && ch.iem == 0 && ch.socket == socket)
            return c;

    return -1;
}

PreampBackend::Socket PreampControl::forChannel (const MixerSetup& setup, int c) const
{
    if (backend == nullptr || c < 0 || c >= numMixChannels)
        return {};

    const auto& ch = setup.channel[(size_t) c];
    if (ch.socket < 0 || ch.iem != 0)
        return {};

    auto s = backend->socket (inputs::unitOf (ch.socket));

    // A channel that is switched off may still be set up, unless a channel that is on already speaks for its socket.
    if (const int speaker = channelFor (setup, ch.socket); speaker >= 0 && speaker != c)
    {
        s.gain = s.phantom = s.safe = s.autoGain = false;
        s.air = 0;
    }

    s.minDb = juce::jlimit (minGainDb, maxGainDb, s.minDb);
    s.maxDb = juce::jlimit (s.minDb, maxGainDb, s.maxDb);
    return s;
}

juce::String PreampControl::refusal (const MixerSetup& setup, int c) const
{
    if (backend == nullptr)
        return "The rig cannot set this interface's Gain. Set it on the interface itself and use Trim here.";

    if (c < 0 || c >= numMixChannels)
        return "There is no channel with that number.";

    if (const auto why = backend->status(); why.isNotEmpty())
        return why;

    const auto& ch = setup.channel[(size_t) c];

    if (ch.iem != 0)
        return "An in-ear channel shares its socket with a voice: set the Gain on that voice's channel.";
    if (ch.socket < 0)
        return "This channel is on no socket, so it has no Gain. Choose its socket first (From).";
    if (! backend->socket (inputs::unitOf (ch.socket)).gain)
        return inputs::label (ch.socket) + " has no Gain the rig can set. Use Trim.";
    if (const int speaker = channelFor (setup, ch.socket); speaker >= 0 && speaker != c)
        return "Channel " + juce::String (speaker + 1) + " is on the same socket and sets its Gain.";

    return {};
}

juce::String PreampControl::phantomRefusal (const MixerSetup& setup, int c) const
{
    if (backend == nullptr)
        return "The rig cannot switch this interface's 48 V. Use the 48V button on the interface itself.";
    if (c < 0 || c >= numMixChannels)
        return "There is no channel with that number.";
    if (const auto why = backend->status(); why.isNotEmpty())
        return why;

    const auto& ch = setup.channel[(size_t) c];
    if (ch.iem != 0)
        return "An in-ear channel shares its socket with a voice: switch 48 V on that voice's channel.";
    if (ch.socket < 0)
        return "This channel is on no socket. Choose its socket first (From).";
    if (! backend->socket (inputs::unitOf (ch.socket)).phantom)
        return inputs::label (ch.socket) + " has no 48 V the rig can switch.";
    if (const int speaker = channelFor (setup, ch.socket); speaker >= 0 && speaker != c)
        return "Channel " + juce::String (speaker + 1) + " is on the same socket and switches its 48 V.";
    return {};
}

juce::String PreampControl::instRefusal (const MixerSetup& setup, int c) const
{
    if (backend == nullptr)
        return "The rig cannot switch this interface's Inst. Use the INST button on the interface itself.";
    if (c < 0 || c >= numMixChannels)
        return "There is no channel with that number.";
    if (const auto why = backend->status(); why.isNotEmpty())
        return why;

    const auto& ch = setup.channel[(size_t) c];
    if (ch.iem != 0)
        return "An in-ear channel shares its socket with a voice: set Inst on that voice's channel.";
    if (ch.socket < 0)
        return "This channel is on no socket. Choose its socket first (From).";
    if (! backend->socket (inputs::unitOf (ch.socket)).inst)
        return inputs::label (ch.socket) + " has no Inst setting the rig can switch.";
    if (const int speaker = channelFor (setup, ch.socket); speaker >= 0 && speaker != c)
        return "Channel " + juce::String (speaker + 1) + " is on the same socket and sets its Inst.";
    return {};
}

juce::String PreampControl::switchRefusal (const MixerSetup& setup, int c, bool socketHasIt, const juce::String& what, const juce::String& onUnit) const
{
    if (backend == nullptr)
        return "The rig cannot switch this interface's " + what + ". Use " + onUnit + " on the interface itself.";
    if (c < 0 || c >= numMixChannels)
        return "There is no channel with that number.";
    if (const auto why = backend->status(); why.isNotEmpty())
        return why;

    const auto& ch = setup.channel[(size_t) c];
    if (ch.iem != 0)
        return "An in-ear channel shares its socket with a voice: set " + what + " on that voice's channel.";
    if (ch.socket < 0)
        return "This channel is on no socket. Choose its socket first (From).";
    if (! socketHasIt)
        return inputs::label (ch.socket) + " has no " + what + " the rig can switch.";
    if (const int speaker = channelFor (setup, ch.socket); speaker >= 0 && speaker != c)
        return "Channel " + juce::String (speaker + 1) + " is on the same socket and sets its " + what + ".";
    return {};
}

juce::String PreampControl::airRefusal (const MixerSetup& setup, int c) const
{
    const bool has = backend != nullptr && c >= 0 && c < numMixChannels && setup.channel[(size_t) c].socket >= 0
                     && backend->socket (inputs::unitOf (setup.channel[(size_t) c].socket)).air > 0;
    return switchRefusal (setup, c, has, "Air", "the AIR button");
}

juce::String PreampControl::safeRefusal (const MixerSetup& setup, int c) const
{
    const bool has = backend != nullptr && c >= 0 && c < numMixChannels && setup.channel[(size_t) c].socket >= 0
                     && backend->socket (inputs::unitOf (setup.channel[(size_t) c].socket)).safe;
    return switchRefusal (setup, c, has, "Safe", "the SAFE button");
}

juce::String PreampControl::autoRefusal (const MixerSetup& setup, int c) const
{
    const bool has = backend != nullptr && c >= 0 && c < numMixChannels && setup.channel[(size_t) c].socket >= 0
                     && backend->socket (inputs::unitOf (setup.channel[(size_t) c].socket)).autoGain;
    return switchRefusal (setup, c, has, "Auto Gain", "the AUTO button");
}

juce::String PreampControl::autoWordFor (const juce::String& w)
{
    // fcp-server's words for the 4th gen's Auto Gain status (its data file, "auto-gain-exit-status").
    if (w.equalsIgnoreCase ("Success"))         return "Set";
    if (w.equalsIgnoreCase ("DRunder"))         return "Too quiet";
    if (w.equalsIgnoreCase ("DRover"))          return "Too loud";
    if (w.equalsIgnoreCase ("Clipped"))         return "Too loud";
    if (w.equalsIgnoreCase ("MaxGainLimit"))    return "At max";
    if (w.equalsIgnoreCase ("MinGainLimit"))    return "At min";
    if (w.equalsIgnoreCase ("Cancelled"))       return "Stopped";
    if (w.equalsIgnoreCase ("Root"))            return "Stopped";       // what the 18i16 says after a stop (Tom's tablet, 13 Dec 2026)
    return w.isEmpty() ? juce::String ("No answer") : w;
}

juce::String PreampControl::autoGain (Mixer& mixer, int c, bool run)
{
    const auto& setup = mixer.setup();
    if (const auto no = autoRefusal (setup, c); no.isNotEmpty())
        return no;

    if (! mixer.isOn())
        return "Switch the mixer on first: Auto Gain belongs to a mixer channel.";

    const int socket = setup.channel[(size_t) c].socket;
    const auto s = (size_t) socket;

    if (! run)
    {
        if (! autoOn[s])
            return "Auto Gain is not running on " + inputs::label (socket) + ".";

        backend->setAutoGain (inputs::unitOf (socket), false);
        autoSeen[s] = true;     // so the next read that says it is not running ends it
        autoByHand[s] = true;   // the button goes back to plain Auto (Tom, 13 Dec 2026), whatever word the unit gives
        return {};          // the unit says Cancelled or Root; watchAuto takes the Gain it left
    }

    if (autoOn[s])
        return "Auto Gain is already running on " + inputs::label (socket) + ".";

    ++autos;
    if (! backend->setAutoGain (inputs::unitOf (socket), true))
    {
        ++failures;
        return "The interface did not start Auto Gain on " + inputs::label (socket) + ".";
    }

    autoOn[s] = true;
    autoSeen[s] = false;
    autoByHand[s] = false;
    autoAt[s] = juce::Time::getMillisecondCounter();
    autoLast[s].clear();
    autoUnitWord[s].clear();
    return {};
}

bool PreampControl::autoRunning (const MixerSetup& setup, int c) const
{
    if (backend == nullptr || c < 0 || c >= numMixChannels)
        return false;
    const int socket = setup.channel[(size_t) c].socket;
    return socket >= 0 && setup.channel[(size_t) c].iem == 0 && autoOn[(size_t) socket];
}

juce::String PreampControl::autoWord (const MixerSetup& setup, int c) const
{
    if (backend == nullptr || c < 0 || c >= numMixChannels)
        return {};
    const int socket = setup.channel[(size_t) c].socket;
    // Stopped by a press: the button says plain Auto again (Tom, 13 Dec 2026: it said "Auto: Root" and stayed so).
    if (socket < 0 || setup.channel[(size_t) c].iem != 0 || autoLast[(size_t) socket] == "Stopped")
        return {};
    return autoLast[(size_t) socket];
}

void PreampControl::watchAuto (Mixer& mixer)
{
    for (int s = 0; s < numMixSockets; ++s)
    {
        if (! autoOn[(size_t) s])
            continue;

        const auto now = backend->read (inputs::unitOf (s));
        const auto waited = juce::Time::getMillisecondCounter() - autoAt[(size_t) s];

        if (now.known && now.autoRunning)
        {
            autoSeen[(size_t) s] = true;
            if (waited < autoLimitMs)
                continue;

            backend->setAutoGain (inputs::unitOf (s), false);      // far too long: stop it
            autoLast[(size_t) s] = "No answer";
            autoUnitWord[(size_t) s] = "(stopped by the rig after " + juce::String ((int) (autoLimitMs / 1000)) + " s)";
        }
        else if (! autoSeen[(size_t) s] && waited < autoStartMs)
        {
            continue;           // the unit has not said it started yet
        }
        else
        {
            autoUnitWord[(size_t) s] = autoSeen[(size_t) s] ? now.autoResult : juce::String ("(never seen running)");
            autoLast[(size_t) s] = autoByHand[(size_t) s] ? juce::String ("Stopped")
                                 : autoSeen[(size_t) s] ? autoWordFor (now.autoResult) : juce::String ("No answer");
        }

        autoOn[(size_t) s] = false;

        // The Gain the unit chose (or left) goes into the act, as if set on the page; follow then writes that same step back
        // once, which also lets the rig follow the unit's knob from here on.
        if (const int c = channelFor (mixer.setup(), s); c >= 0 && now.known && backend->socket (inputs::unitOf (s)).gain)
        {
            auto ch = mixer.setup().channel[(size_t) c];
            ch.gainDb = juce::jlimit (minGainDb, maxGainDb, now.gainDb);
            ch.preampLayout = (int) inputs::live();
            sent[(size_t) s] = notSent()[0];
            ++fromUnit;
            mixer.setChannel (c, ch);
        }
    }
}

juce::String PreampControl::setPhantom (Mixer& mixer, int c, bool on, bool sure)
{
    const auto& setup = mixer.setup();
    if (const auto no = phantomRefusal (setup, c); no.isNotEmpty())
        return no;

    const int socket = setup.channel[(size_t) c].socket;

    // Tom's rule: the app asks before 48 V switches on. The page asks; an order that does not say it asked is refused,
    // so nothing (a remote that forgot, a stray order) can switch it on by itself.
    if (on && ! sure)
        return "48 V on " + inputs::label (socket) + " is switched on only after the question is answered.";

    auto ch = setup.channel[(size_t) c];
    ch.phantom = on ? 1 : 0;            // saved with the act (Tom, 12 Dec 2026)
    ch.preampLayout = (int) inputs::live();
    mixer.setChannel (c, ch);
    declined[(size_t) socket] = false;
    pending.erase (std::remove (pending.begin(), pending.end(), socket), pending.end());

    if (! switchPhantom (mixer, socket, on))
        return "The interface did not take the 48 V switch on " + inputs::label (socket) + ".";

    return {};
}

bool PreampControl::switchPhantom (Mixer& mixer, int socket, bool on)
{
    // The channels on this socket fade out first (20 ms), so the thump of 48 V switching is never heard; they come back by
    // themselves a few seconds later (runPhantomSwitches, from follow).
    const auto now = juce::Time::getMillisecondCounter();
    hushUntil[(size_t) socket] = now + phantomWaitMs + phantomHushMs;
    hushBits |= 1u << socket;
    mixer.setSocketsHushed (hushBits);

    toSwitch.erase (std::remove_if (toSwitch.begin(), toSwitch.end(), [socket] (const PhantomSwitch& w) { return w.socket == socket; }), toSwitch.end());
    if (phantomWaitMs > 0)
    {
        toSwitch.push_back ({ socket, on, now + phantomWaitMs });
        return true;
    }

    ++phantoms;
    if (backend->setPhantom (inputs::unitOf (socket), on))
        return true;
    ++failures;
    return false;
}

bool PreampControl::switchWaiting (int socket) const
{
    return std::any_of (toSwitch.begin(), toSwitch.end(), [socket] (const PhantomSwitch& w) { return w.socket == socket; });
}

void PreampControl::runPhantomSwitches (Mixer& mixer)
{
    const auto now = juce::Time::getMillisecondCounter();

    for (auto it = toSwitch.begin(); it != toSwitch.end();)
    {
        if ((juce::int32) (now - it->at) < 0)
        {
            ++it;
            continue;
        }
        ++phantoms;
        if (! backend->setPhantom (inputs::unitOf (it->socket), it->on))
            ++failures;
        it = toSwitch.erase (it);
    }

    if (hushBits == 0)
        return;

    auto bits = hushBits;
    for (int s = 0; s < numMixSockets; ++s)
        if ((bits >> s & 1u) != 0 && ! switchWaiting (s) && (juce::int32) (now - hushUntil[(size_t) s]) >= 0)
            bits &= ~(1u << s);

    if (bits != hushBits)
    {
        hushBits = bits;
        mixer.setSocketsHushed (hushBits);
    }
}

juce::String PreampControl::answerPhantom (Mixer& mixer, bool go)
{
    if (backend == nullptr || pending.empty())
        return "No 48 V is waiting to be switched on.";

    juce::String done;
    for (const int s : pending)
    {
        if (go)
        {
            switchPhantom (mixer, s, true);
        }
        else
        {
            declined[(size_t) s] = true;
        }

        done << (done.isEmpty() ? "" : ", ") << inputs::label (s);
    }

    pending.clear();
    return go ? "48 V on: " + done + "." : "48 V left off: " + done + ". Press 48V on the channel when you want it.";
}

PreampBackend::Reading PreampControl::readingFor (const MixerSetup& setup, int c) const
{
    if (backend == nullptr || c < 0 || c >= numMixChannels)
        return {};

    const auto& ch = setup.channel[(size_t) c];
    if (ch.socket < 0 || ch.iem != 0)
        return {};

    return backend->read (inputs::unitOf (ch.socket));
}

bool PreampControl::belongsHere (const MixChannelSetup& ch) noexcept
{
    // Not said = an act from before 12 Dec 2026, set when there was no layout (straight).
    return (ch.preampLayout >= 0 ? (inputs::Layout) ch.preampLayout : inputs::Layout::straight) == inputs::live();
}

void PreampControl::follow (Mixer& mixer)
{
    if (backend == nullptr)
        return;

    runPhantomSwitches (mixer);         // also with the mixer off: a switch already asked for is made, and the channels let go

    if (! mixer.isOn())
        return;

    backend->poll();
    watchAuto (mixer);

    // First what the unit did by itself: a Gain or Inst turned on the unit, on a channel the rig has set, goes into the act.
    for (int s = 0; s < numMixSockets; ++s)
    {
        const int c = channelFor (mixer.setup(), s);
        if (c < 0)
            continue;

        const auto now = backend->read (inputs::unitOf (s));
        if (! now.known || ! (now.gainMoved || now.instMoved || now.phantomMoved || now.airMoved || now.safeMoved))
            continue;
        if (! belongsHere (mixer.setup().channel[(size_t) c]))
            continue;           // the act's preamp settings are another socket's: this one's knobs are not the act's

        auto ch = mixer.setup().channel[(size_t) c];
        bool took = false;

        if (now.gainMoved && ch.gainDb >= 0.0f && ! autoOn[(size_t) s])     // Auto Gain's own moves are taken when it ends
        {
            ch.gainDb = juce::jlimit (minGainDb, maxGainDb, now.gainDb);
            sent[(size_t) s] = ch.gainDb;
            took = true;
        }

        if (now.instMoved && ch.inst >= 0)
        {
            ch.inst = now.inst ? 1 : 0;
            instSent[(size_t) s] = ch.inst;
            took = true;
        }

        if (now.airMoved && ch.air >= 0)               // the AIR button on the unit itself (12 Dec 2026)
        {
            ch.air = juce::jlimit (0, 2, now.air);
            airSent[(size_t) s] = ch.air;
            took = true;
        }

        if (now.safeMoved && ch.safe >= 0)             // the SAFE button on the unit itself
        {
            ch.safe = now.safe ? 1 : 0;
            safeSent[(size_t) s] = ch.safe;
            took = true;
        }

        if (now.phantomMoved && ch.phantom >= 0)       // the 48V button on the unit itself
        {
            ch.phantom = now.phantom ? 1 : 0;
            took = true;
        }

        if (took)
        {
            ++fromUnit;
            mixer.setChannel (c, ch);
        }
    }

    // Then what the act wants and the unit was not yet told.
    const auto& setup = mixer.setup();
    std::vector<int> wanted;

    for (int s = 0; s < numMixSockets; ++s)
    {
        const int c = channelFor (setup, s);
        if (c < 0)
            continue;

        const auto can = backend->socket (inputs::unitOf (s));
        const auto& ch = setup.channel[(size_t) c];

        // Set for another of the unit's sockets (the layout switched on, or From changed since): leave this preamp alone.
        if (! belongsHere (ch))
            continue;

        if (const float wanted = ch.gainDb; wanted >= 0.0f && can.gain && ! autoOn[(size_t) s])     // a send would stop Auto Gain     // never set: the preamp is left as it is
        {
            const float db = juce::jlimit (can.minDb, can.maxDb, wanted);
            if (std::abs (db - sent[(size_t) s]) >= 0.01f)
            {
                sent[(size_t) s] = db;          // also when the unit refuses: asked once, not again and again
                ++sends;
                if (! backend->setGain (inputs::unitOf (s), db))
                    ++failures;
            }
        }

        if (ch.inst >= 0 && can.inst && ch.inst != instSent[(size_t) s])
        {
            instSent[(size_t) s] = ch.inst;
            ++sends;
            if (! backend->setInst (inputs::unitOf (s), ch.inst != 0))
                ++failures;
        }

        if (ch.air >= 0 && can.air > 0 && ch.air != airSent[(size_t) s])
        {
            airSent[(size_t) s] = ch.air;
            ++sends;
            if (! backend->setAir (inputs::unitOf (s), juce::jlimit (0, can.air - 1, ch.air)))
                ++failures;
        }

        if (ch.safe >= 0 && can.safe && ch.safe != safeSent[(size_t) s])
        {
            safeSent[(size_t) s] = ch.safe;
            ++sends;
            if (! backend->setSafe (inputs::unitOf (s), ch.safe != 0))
                ++failures;
        }

        // 48 V: the act's "off" is obeyed at once; its "on" only ever waits for Tom's Continue (never switched on here).
        if (const auto unit = backend->read (inputs::unitOf (s)); ch.phantom >= 0 && can.phantom && unit.known)
        {
            if (switchWaiting (s))
            {
                // a switch of the rig's own is waiting for its channels to fade: the unit has not been told yet
            }
            else if (ch.phantom == 0 && unit.phantom)
            {
                switchPhantom (mixer, s, false);
            }
            else if (ch.phantom == 1 && ! unit.phantom && ! declined[(size_t) s])
            {
                wanted.push_back (s);
            }
        }
    }

    if (wanted != pending)
    {
        const bool newOnes = std::any_of (wanted.begin(), wanted.end(), [this] (int s) { return std::find (pending.begin(), pending.end(), s) == pending.end(); });
        pending = wanted;
        if (newOnes)
            ++askNumber;            // a question the screens have not asked yet
    }
}

juce::String PreampControl::reportText (const MixerSetup& setup) const
{
    juce::String t;
    t << "PREAMP GAIN\n";

    if (backend == nullptr)
    {
        int set = 0;
        for (const auto& ch : setup.channel)
            set += ch.gainDb >= 0.0f ? 1 : 0;

        t << "Gain from the rig: no control (no interface the rig can set is connected; the Gain knob is dimmed and Trim does the job). "
          << set << " channel(s) of this act hold a saved Gain.\n";
        return t;
    }

    t << "Gain from the rig: " << backend->name() << ". Sent " << sends << " time(s), " << failures << " not taken, "
      << phantoms << " 48 V switch(es), " << fromUnit << " change(s) taken from the unit's own knobs, "
      << autos << " Auto Gain run(s).\n";
    if (const auto why = backend->status(); why.isNotEmpty())
        t << "  NOT READY: " << why << "\n";
    t << backend->detail();

    for (int s = 0; s < numMixSockets; ++s)
    {
        const auto can = backend->socket (inputs::unitOf (s));
        if (! can.gain && ! can.phantom && ! can.inst && can.air == 0 && ! can.safe && ! can.autoGain)
            continue;

        const int c = channelFor (setup, s);
        const auto now = backend->read (inputs::unitOf (s));
        t << "  " << inputs::label (s) << (c >= 0 ? " (channel " + juce::String (c + 1) + ")" : juce::String (" (no channel)")) << ":";

        if (c >= 0 && ! belongsHere (setup.channel[(size_t) c]))
        {
            const auto& ch = setup.channel[(size_t) c];
            t << " NOT SENT: the act's Gain, Inst and 48 V were set with the Scarlett inputs "
              << (ch.preampLayout == (int) inputs::Layout::scarlett ? "on" : "off") << ", when this channel came from another of the unit's sockets ("
              << "In " << (inputs::unitOf (ch.preampLayout >= 0 ? (inputs::Layout) ch.preampLayout : inputs::Layout::straight, s) + 1)
              << "); set them again here to use them on " << inputs::label (s);
            if (now.known)
                t << " (the unit has " << juce::String (now.gainDb, 1) << " dB)";
            t << "\n";
            continue;
        }

        if (can.gain)
        {
            const float g = c >= 0 ? setup.channel[(size_t) c].gainDb : gainNotSet;
            t << " Gain " << (g < 0.0f ? juce::String ("never set") : juce::String (juce::jlimit (can.minDb, can.maxDb, g), 1) + " dB")
              << " (range " << juce::String (can.minDb, 0) << " to " << juce::String (can.maxDb, 0) << " dB";
            if (now.known)
                t << ", the unit has " << juce::String (now.gainDb, 1) << " dB";
            t << ")";
        }

        if (can.inst)
        {
            const int i = c >= 0 ? setup.channel[(size_t) c].inst : instNotSet;
            t << ", " << (i < 0 ? juce::String ("Line/Inst never set") : juce::String (i != 0 ? "Inst" : "Line"));
            if (now.known)
                t << " (the unit has " << (now.inst ? "Inst" : "Line") << ")";
        }

        if (can.air > 0)
        {
            const int a = c >= 0 ? setup.channel[(size_t) c].air : instNotSet;
            t << ", Air " << (a < 0 ? juce::String ("never set") : juce::String (PreampBackend::airWord (a)));
            if (now.known)
                t << " (the unit has " << PreampBackend::airWord (now.air) << ")";
        }

        if (can.safe)
        {
            const int k = c >= 0 ? setup.channel[(size_t) c].safe : instNotSet;
            t << ", Safe " << (k < 0 ? juce::String ("never set") : juce::String (k != 0 ? "on" : "off"));
            if (now.known)
                t << " (the unit has " << (now.safe ? "on" : "off") << ")";
        }

        if (can.phantom)
        {
            const int p = c >= 0 ? setup.channel[(size_t) c].phantom : instNotSet;
            t << ", 48 V " << (now.known ? juce::String (now.phantom ? "ON" : "off") : juce::String ("unknown"))
              << (p < 0 ? " (act: never set)" : p != 0 ? " (act: on)" : " (act: off)");
            if (std::find (pending.begin(), pending.end(), s) != pending.end())
                t << ", WAITING for Continue";
            else if (declined[(size_t) s] && p == 1)
                t << ", left off (Not now)";
        }

        if (can.autoGain && (autoOn[(size_t) s] || autoLast[(size_t) s].isNotEmpty()))
        {
            t << ", Auto Gain " << (autoOn[(size_t) s] ? juce::String ("RUNNING")
                                                       : "last: " + autoLast[(size_t) s] + " (the unit said " + autoUnitWord[(size_t) s] + ")");
        }

        t << "\n";
    }

    return t;
}

} // namespace gigrig
