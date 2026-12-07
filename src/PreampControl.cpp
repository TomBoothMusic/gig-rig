#include "PreampControl.h"

namespace gigrig
{

std::unique_ptr<PreampBackend> makePreampBackend (const juce::String& deviceName)
{
    // No interface's preamps can be set from the rig yet (7 Dec 2026): none is bought, and none is proven on Linux.
    // The first real backend goes here, chosen by the device's name. Tom's lean (7 Dec 2026) is the Focusrite Scarlett 18i16
    // 4th gen, whose preamps are ALSA mixer controls on Linux (kernel 6.14+, the FCP driver): a backend that reads the card's
    // controls for its sockets and ranges and writes them. The MOTU UltraLite mk5 (a WebSocket on its own USB network link)
    // is the fallback. Project memory "interface-linux-gain" has what is known of each.
    //     if (deviceName.containsIgnoreCase ("...")) return std::make_unique<...>();
    juce::ignoreUnused (deviceName);
    return nullptr;
}

void PreampControl::setBackend (std::unique_ptr<PreampBackend> b)
{
    backend = std::move (b);
    sent = notSent();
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

    auto s = backend->socket (ch.socket);

    // A channel that is switched off may still be set up, unless a channel that is on already speaks for its socket.
    if (const int speaker = channelFor (setup, ch.socket); speaker >= 0 && speaker != c)
        s.gain = s.phantom = false;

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

    const auto& ch = setup.channel[(size_t) c];

    if (ch.iem != 0)
        return "An in-ear channel shares its socket with a voice: set the Gain on that voice's channel.";
    if (ch.socket < 0)
        return "This channel is on no socket, so it has no Gain. Choose its socket first (From).";
    if (! backend->socket (ch.socket).gain)
        return "In " + juce::String (ch.socket + 1) + " has no Gain the rig can set. Use Trim.";
    if (const int speaker = channelFor (setup, ch.socket); speaker >= 0 && speaker != c)
        return "Channel " + juce::String (speaker + 1) + " is on the same socket and sets its Gain.";

    return {};
}

void PreampControl::follow (const MixerSetup& setup, bool mixerOn)
{
    if (backend == nullptr || ! mixerOn)
        return;

    for (int s = 0; s < numMixSockets; ++s)
    {
        const int c = channelFor (setup, s);
        if (c < 0)
            continue;

        const float wanted = setup.channel[(size_t) c].gainDb;
        if (wanted < 0.0f)
            continue;                       // never set: the preamp is left as it is

        const auto can = backend->socket (s);
        if (! can.gain)
            continue;

        const float db = juce::jlimit (can.minDb, can.maxDb, wanted);
        if (std::abs (db - sent[(size_t) s]) < 0.01f)
            continue;

        sent[(size_t) s] = db;              // also when the unit refuses: asked once, not again and again
        ++sends;
        if (! backend->setGain (s, db))
            ++failures;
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

    t << "Gain from the rig: " << backend->name() << ". Sent " << sends << " time(s), " << failures << " not taken.\n";

    for (int s = 0; s < numMixSockets; ++s)
    {
        const auto can = backend->socket (s);
        const int c = channelFor (setup, s);
        if (! can.gain || c < 0)
            continue;

        const float g = setup.channel[(size_t) c].gainDb;
        t << "  In " << (s + 1) << " (channel " << (c + 1) << "): "
          << (g < 0.0f ? juce::String ("never set, left as the interface has it") : juce::String (juce::jlimit (can.minDb, can.maxDb, g), 1) + " dB")
          << ", range " << juce::String (can.minDb, 0) << " to " << juce::String (can.maxDb, 0) << " dB\n";
    }

    return t;
}

} // namespace gigrig
