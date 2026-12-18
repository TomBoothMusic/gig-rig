#pragma once

#include <juce_core/juce_core.h>

#include <array>

namespace gigrig::bass
{

/** The BASS switch (Tom, 18 Dec 2026; docs/effects.md, "The BASS switch").

    One switch on the board, SW 7 in the middle row (the RC-600's CTL3, pedal switch 9, Pedal.h), is the bass in every song,
    so no song has to set it up. Pressed, the guitars go silent and the bass chain plays; pressed again, the guitars come back
    and the bass goes. While the bass plays, the expression pedal brings ONE guitar back in under it (heel = bass alone,
    toe = that guitar full; Livin' on a Prayer): which one is a setting, the electric unless Tom picks another.

    Before this a song did it with three "switch CTL3 = chain N / chain on off" rows, and a song with switches of its own
    lost them. Those rows are still read and kept (song files are never changed), but while the BASS switch is on they rest:
    the switch does the bass and nothing else. Off (a setting), CTL3 is an ordinary switch again and every sample is as it was.

    Which chain is which is worked out from the chains as they are, so nothing new has to be set up:
      - the bass chain: the one Tom picked, else the first chain named "Bass", else the first holding the Bass9 copy, else the
        first holding the chord bass;
      - the guitars: every other chain named Electric, Acoustic or Guitar, and any chain fed from the bass chain's own socket
        (the electric the bass is made from) unless it is named Vocal or Voice;
      - the blend: the chain Tom picked (or none), else the guitar named Electric, else the first guitar fed from the bass's socket.
    Pure logic with no JUCE audio in it, checked by src/EffectsSelfTest.cpp. */

constexpr int bassSwitch = 9;           // pedal switch 9 = CTL3 = the board's SW 7 (Pedal.h)
constexpr int numChains = 4;            // = EffectsRack::numChains
constexpr int automatic = -2;           // a choice left to the rig

struct Setup
{
    bool on = true;                     // SW 7 is the BASS switch in every song
    int bassChain = automatic;          // 0 to 3, or automatic
    int blendChain = automatic;         // 0 to 3, -1 = no blend, or automatic
};

struct ChainFacts
{
    juce::String name;
    int source = -1;                    // 0-based input socket
    bool bass9 = false, chordBass = false;
};

struct Roles
{
    int bass = -1;                      // -1 = no bass chain: the switch does nothing
    std::array<bool, numChains> guitar {};
    int blend = -1;
};

inline bool nameHas (const juce::String& name, const char* word)    { return name.containsIgnoreCase (word); }

inline bool looksLikeGuitar (const juce::String& name)
{
    return nameHas (name, "electric") || nameHas (name, "acoustic") || nameHas (name, "guitar");
}

inline bool looksLikeVoice (const juce::String& name)
{
    return nameHas (name, "vocal") || nameHas (name, "voice") || nameHas (name, "vox");
}

inline Roles rolesFor (const Setup& setup, const std::array<ChainFacts, numChains>& chains)
{
    Roles r;

    if (setup.bassChain >= 0 && setup.bassChain < numChains)
        r.bass = setup.bassChain;

    for (int c = 0; c < numChains && r.bass < 0; ++c)
        if (nameHas (chains[(size_t) c].name, "bass") && ! looksLikeGuitar (chains[(size_t) c].name))
            r.bass = c;
    for (int c = 0; c < numChains && r.bass < 0; ++c)
        if (chains[(size_t) c].bass9)
            r.bass = c;
    for (int c = 0; c < numChains && r.bass < 0; ++c)
        if (chains[(size_t) c].chordBass)
            r.bass = c;

    if (r.bass < 0)
        return r;

    const int bassSource = chains[(size_t) r.bass].source;

    for (int c = 0; c < numChains; ++c)
    {
        if (c == r.bass)
            continue;

        const auto& n = chains[(size_t) c].name;
        r.guitar[(size_t) c] = looksLikeGuitar (n) || (bassSource >= 0 && chains[(size_t) c].source == bassSource && ! looksLikeVoice (n));
    }

    if (setup.blendChain == -1)
        return r;

    if (setup.blendChain >= 0 && setup.blendChain < numChains && setup.blendChain != r.bass)
    {
        r.blend = setup.blendChain;
        return r;
    }

    for (int c = 0; c < numChains && r.blend < 0; ++c)
        if (r.guitar[(size_t) c] && nameHas (chains[(size_t) c].name, "electric"))
            r.blend = c;
    for (int c = 0; c < numChains && r.blend < 0; ++c)
        if (r.guitar[(size_t) c] && chains[(size_t) c].source == bassSource)
            r.blend = c;

    return r;
}

/** What a chain's own level is with the BASS switch as it stands (1 = untouched). 'blendLevel' is the blend guitar's level,
    0 to 1, from the pedal. Off, or no bass chain: every chain is untouched. On with the bass not playing: only the bass chain
    is silent. Playing: the bass full, the guitars silent but the blend, which is at the pedal's level.
    'bassOnByHand' (Tom, 19 Dec 2026): the bass chain's own on/off switch is on. A chain switched on by hand is heard, like any
    other chain, whether BASS is pressed or not, and it changes nothing for the guitars: his way to find a fault when the chains
    are not as a song should have left them. (Until then the bass chain was silent unless BASS was pressed, on or off.) */
inline float levelFor (int chain, const Setup& setup, const Roles& roles, bool playing, float blendLevel, bool bassOnByHand = false) noexcept
{
    if (! setup.on || roles.bass < 0 || chain < 0 || chain >= numChains)
        return 1.0f;

    if (chain == roles.bass)
        return playing || bassOnByHand ? 1.0f : 0.0f;

    if (! playing || ! roles.guitar[(size_t) chain])
        return 1.0f;

    return chain == roles.blend ? juce::jlimit (0.0f, 1.0f, blendLevel) : 0.0f;
}

/** The blend guitar's level for a pedal position (0 heel .. 100 toe): the volume pedal's own audio taper (VolumePedal::gainFor
    with the heel silent), so it swells in as a volume pedal does. */
inline float blendLevelFor (float pedal) noexcept
{
    const double p = juce::jlimit (0.0, 1.0, (double) pedal / 100.0);
    return (float) std::pow (p, 2.5);
}

/** "electric", "none", "auto" and the chain numbers: the words in effects-rack.txt (on Tom's disk: never rename). */
inline juce::String chainWord (int c)    { return c == automatic ? "auto" : c < 0 ? "none" : juce::String (c + 1); }
inline int chainFromWord (const juce::String& w, bool noneAllowed)
{
    if (w.trim() == "none")
        return noneAllowed ? -1 : automatic;
    const int c = w.getIntValue() - 1;
    return c >= 0 && c < numChains ? c : automatic;
}

} // namespace gigrig::bass
