#pragma once

#include "effects/Registry.h"

#include <juce_core/juce_core.h>

#include <vector>

namespace gigrig
{

/** Tom's own names for the gear on his screens (3 Dec 2026, docs/remote.md, "Real names on the faces").

    The effects are drawn like the gear they copy (remote/gear.js). The repository is public, so nothing in it prints
    a maker's name, a model number or a logo: each face carries generic words. Tom wants the real names on his own
    screens, so they live in a file of his own that is never committed: Documents/GigRig/Gear names.txt. One line per
    effect:

        comp = Name on the face | small line under it | maker's line

    Only the name is needed. The id on the left is the effect's id (the one presets and songs use). A line with nothing
    after the = is skipped, as is anything after a # and a line the app does not know. The file's name and this layout
    are on Tom's disk: never rename them, only add. No screen and no sound in here; checked by src/RemoteSelfTest.cpp.

    An amp capture (27 Dec 2026, Tom: each capture drawn like the gear it was captured from) has a line of its own,
    the effect's id, a colon and words found in the capture's name, and a fourth part, the look:

        amp: Gain 3 = Name on the face | small line | maker's line | head

    The looks (remote/gear.js, AMP_LOOKS): combo (the usual), head, di, fliptop, topboost. The longest words found in a
    capture's name win. The id goes into the state as "amp:<words>" with the look. */
namespace gearnames
{
    inline const char* const fileName = "Gear names.txt";

    struct Name
    {
        juce::String id, name, sub, brand, look;
    };

    /** Reads the file's text. A later line for the same effect wins. */
    inline std::vector<Name> parse (const juce::String& text)
    {
        std::vector<Name> all;

        for (auto line : juce::StringArray::fromLines (text))
        {
            line = line.upToFirstOccurrenceOf ("#", false, false).trim();

            if (! line.contains ("="))
                continue;

            Name n;
            n.id = line.upToFirstOccurrenceOf ("=", false, false).trim();
            const auto parts = juce::StringArray::fromTokens (line.fromFirstOccurrenceOf ("=", false, false), "|", "");
            n.name = parts[0].trim().substring (0, 40);
            n.sub = parts[1].trim().substring (0, 40);
            n.brand = parts[2].trim().substring (0, 40);
            n.look = parts[3].trim().toLowerCase().substring (0, 20);

            // "amp: Gain 3": one capture of the amp (the words found in its name), not the effect as a whole.
            auto type = n.id;
            if (n.id.contains (":"))
            {
                type = n.id.upToFirstOccurrenceOf (":", false, false).trim();
                const auto words = n.id.fromFirstOccurrenceOf (":", false, false).trim().substring (0, 40);
                if (words.isEmpty())
                    continue;
                n.id = type + ":" + words;
            }

            if (n.id.isEmpty() || n.name.isEmpty() || fx::findEffectType (type.toStdString()) == nullptr)
                continue;

            bool had = false;

            for (auto& old : all)
                if (old.id == n.id) { old = n; had = true; }

            if (! had)
                all.push_back (n);
        }

        return all;
    }

    /** The file as the app first writes it: how to fill it in, then every effect with nothing filled in. */
    inline juce::String starter()
    {
        juce::String t;
        t << "# Gear names: your own names for the gear drawn on the Effects and Mixer screens.\n"
          << "#\n"
          << "# One line per effect:   id = Name on the face | small line under it | maker's line\n"
          << "# Only the name is needed. Leave a line empty after the = to keep the plain words.\n"
          << "# Example:               comp = My Limiter | limiting amplifier | Studio Co.\n"
          << "# Save the file; the screens show the new names within a few seconds.\n"
          << "# The words to the right of each # only say which effect the line is for.\n"
          << "#\n"
          << "# An amp capture drawn like the gear it was captured from: amp, a colon, words in the capture's name,\n"
          << "# then a fourth part, the look (combo, head, di, fliptop or topboost):\n"
          << "#                        amp: Clean = My Amp | 1965 | Amp Co. | combo\n"
          << "#\n";

        const auto add = [&t] (const std::vector<fx::EffectType>& types)
        {
            for (const auto& type : types)
                t << juce::String (type.id).paddedRight (' ', 13) << "=                              # " << juce::String (type.name) << "\n";
        };

        add (fx::effectTypes());
        add (fx::mixerEffectTypes());
        return t;
    }

    /** Reads the names from a folder (Documents/GigRig). The first time, writes the file ready to fill in. */
    inline std::vector<Name> read (const juce::File& folder)
    {
        const auto file = folder.getChildFile (fileName);

        if (! file.existsAsFile())
        {
            if (folder.isDirectory())
                file.replaceWithText (starter());

            return {};
        }

        return parse (file.loadFileAsString());
    }
}

}
