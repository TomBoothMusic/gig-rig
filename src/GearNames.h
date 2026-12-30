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

    The looks (remote/gear.js, AMP_LOOKS): combo (the usual), head, di, fliptop, topboost, dualreverb, fourchannel. The longest words found in a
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

    /** A maker's logo, drawn on an amp face in place of the maker's line in plain letters (30 Dec 2026, Tom: the logos
        on the amp faces must look exactly like the real ones). The repository holds no logo, so they too live only on
        Tom's disk: Documents/GigRig/Gear logos/<maker's line>.svg, the file's name the maker's line of his Gear names
        file (Maker.svg for "... | Maker"). Only the picture's shapes are taken: its viewBox and the d of each path,
        each checked to hold nothing but numbers and path letters, and a path's fill only when it is a plain colour
        (#rgb or #rrggbb: a badge of black and chrome), so a file can carry nothing else onto the page. A path with no
        fill takes the colour of the words around it. The folder's name: on Tom's disk, never rename. */
    inline const char* const logoFolder = "Gear logos";

    struct Logo
    {
        juce::String brand, box;
        juce::StringArray paths, fills;     // fills: each path's own colour (#rgb or #rrggbb), or empty for the colour of the words around it
    };

    /** The shapes of one logo file's text, or a logo with no paths when the file is not a plain picture of shapes. */
    inline Logo parseLogo (const juce::String& brand, const juce::String& text)
    {
        Logo logo;
        logo.brand = brand.substring (0, 40);

        if (text.length() > 128 * 1024)
            return logo;

        const auto plain = [] (const juce::String& s, const char* allowed)
        {
            return s.isNotEmpty() && s.containsOnly (allowed);
        };

        const auto attribute = [] (const juce::String& tag, const juce::String& name)
        {
            const auto at = tag.indexOf (" " + name + "=\"");
            if (at < 0)
                return juce::String();
            const auto from = at + name.length() + 3;
            const auto to = tag.indexOfChar (from, '"');
            return to > from ? tag.substring (from, to) : juce::String();
        };

        const auto svgAt = text.indexOf ("<svg");
        if (svgAt < 0)
            return logo;
        const auto svgTag = text.substring (svgAt, text.indexOfChar (svgAt, '>') + 1).replaceCharacters ("\n\r\t", "   ");
        const auto box = attribute (svgTag, "viewBox").trim();

        if (! plain (box, "0123456789.-+ ,eE") || juce::StringArray::fromTokens (box, " ,", "").size() != 4)
            return logo;

        logo.box = box;

        for (int at = text.indexOf ("<path"); at >= 0 && logo.paths.size() < 64; at = text.indexOf (at + 5, "<path"))
        {
            const auto end = text.indexOfChar (at, '>');
            if (end < 0)
                break;
            const auto d = attribute (text.substring (at, end).replaceCharacters ("\n\r\t", "   "), "d").replaceCharacters ("\n\r\t", "   ");

            if (d.length() <= 40000 && plain (d, "0123456789.,-+ eEMmLlHhVvCcSsQqTtAaZz"))
            {
                const auto fill = attribute (text.substring (at, end), "fill").trim();
                const bool colour = fill.startsWithChar ('#') && (fill.length() == 4 || fill.length() == 7)
                                    && fill.substring (1).containsOnly ("0123456789abcdefABCDEF");
                logo.paths.add (d);
                logo.fills.add (colour ? fill : juce::String());
            }
        }

        return logo;
    }

    /** Every logo in the folder beside the Gear names file (Documents/GigRig), up to 24. A folder that is not there gives none. */
    inline std::vector<Logo> readLogos (const juce::File& folder)
    {
        std::vector<Logo> all;
        auto files = folder.getChildFile (logoFolder).findChildFiles (juce::File::findFiles, false, "*.svg");
        files.sort();

        for (const auto& f : files)
        {
            if (all.size() >= 24)
                break;
            if (f.getSize() > 128 * 1024)
                continue;
            auto logo = parseLogo (f.getFileNameWithoutExtension(), f.loadFileAsString());
            if (! logo.paths.isEmpty())
                all.push_back (logo);
        }

        return all;
    }
}

}
