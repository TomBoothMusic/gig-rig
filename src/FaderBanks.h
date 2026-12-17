#pragma once

#include <juce_core/juce_core.h>
#include <vector>

/** Tom's own fader banks (5 Dec 2026, his ask, from how he uses the CQ's custom layers): a bank is a name and
    a short row of the faders he reaches for in a gig, in his order (his instruments, the main, his monitor,
    Bluetooth), so a solo night and a duo night each have everything on one page. A bank only says which
    faders a page draws: it changes no sound and holds no level of its own. They are saved with the act.

    No screen and no mixer in here: plain lists and their words, checked by the mixer's self-test.

    THE WORDS HERE ARE SAVED ON TOM'S DISK (act files and mixer.txt): the section "fader bank N", its keys
    "name" and "faders", and the fader words "channel N", "fx N", "main", "monitor N", "fill N", "bluetooth", and since 18 Dec 2026 "foh" (Tom: the FOH fader in his banks).
    Never rename one, only add. */
namespace faderbanks
{
    constexpr int maxBanks = 4;         // tabs beside Inputs, FX and Outputs: more would crowd the row
    constexpr int maxFaders = 8;        // what one page of the board's screen holds at a width a finger can use

    struct Fader
    {
        enum class Kind { channel, fx, output, bluetooth, foh };      // foh: the FOH fader (18 Dec 2026)
        Kind kind = Kind::channel;
        int index = 0;                  // from 0: the channel, the mixer effect, or the output (0 = main)

        bool operator== (const Fader& o) const noexcept   { return kind == o.kind && index == o.index; }
    };

    struct Bank
    {
        juce::String name;
        std::vector<Fader> faders;

        bool operator== (const Bank& o) const noexcept    { return name == o.name && faders == o.faders; }
    };

    /** How many channels, mixer effects and outputs there are, so a fader that does not exist is left out. */
    struct Limits { int channels = 0, fx = 0, monitors = 0, fills = 0; };

    /** A fader as the page names it ("ch3", "fx0", "out1", "bt", "foh"; from 0), and back. An unknown word gives false. */
    juce::String pageKey (const Fader&);
    bool fromPageKey (const juce::String& key, const Limits&, Fader& into);

    /** A fader as a file says it ("channel 4", "fx 1", "main", "monitor 1", "fill 2", "bluetooth", "foh"; from 1), and back. */
    juce::String fileWord (const Fader&, const Limits&);
    bool fromFileWord (const juce::String& word, const Limits&, Fader& into);

    /** A name as it may be kept: no characters a file would trip on, at most 16 letters (it is a tab's label). */
    juce::String cleanName (const juce::String&);

    /** Banks made safe to keep: at most maxBanks, each with a name ("Bank 2" if it has none), each fader once,
        at most maxFaders, none that does not exist. A bank left with no fader is dropped. */
    std::vector<Bank> tidy (const std::vector<Bank>&, const Limits&);

    /** The banks as sections of a text file, and read back from one (sections it does not know are skipped). */
    juce::String toText (const std::vector<Bank>&, const Limits&);
    std::vector<Bank> fromText (const juce::String& text, const Limits&);
}
