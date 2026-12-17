#include "FaderBanks.h"

#include <algorithm>

namespace faderbanks
{
namespace
{
    bool exists (const Fader& f, const Limits& lim)
    {
        switch (f.kind)
        {
            case Fader::Kind::channel:      return f.index >= 0 && f.index < lim.channels;
            case Fader::Kind::fx:           return f.index >= 0 && f.index < lim.fx;
            case Fader::Kind::output:       return f.index >= 0 && f.index < 1 + lim.monitors + lim.fills;
            case Fader::Kind::bluetooth:    return true;
            case Fader::Kind::foh:          return true;
        }

        return false;
    }

    /** "channel 4" with the word "channel" gives 3; anything else gives -1. */
    int numbered (const juce::String& text, const juce::String& word)
    {
        if (! text.startsWith (word))
            return -1;

        const auto rest = text.substring (word.length()).trim();
        return rest.isNotEmpty() && rest.containsOnly ("0123456789") ? rest.getIntValue() - 1 : -1;
    }
}

juce::String pageKey (const Fader& f)
{
    switch (f.kind)
    {
        case Fader::Kind::channel:      return "ch" + juce::String (f.index);
        case Fader::Kind::fx:           return "fx" + juce::String (f.index);
        case Fader::Kind::output:       return "out" + juce::String (f.index);
        case Fader::Kind::bluetooth:    return "bt";
        case Fader::Kind::foh:          return "foh";
    }

    return {};
}

bool fromPageKey (const juce::String& key, const Limits& lim, Fader& into)
{
    Fader f;

    if (key == "bt")
        f.kind = Fader::Kind::bluetooth;
    else if (key == "foh")
        f.kind = Fader::Kind::foh;
    else
    {
        const auto word = key.initialSectionNotContaining ("0123456789");
        const auto digits = key.substring (word.length());

        if (digits.isEmpty() || ! digits.containsOnly ("0123456789") || digits.length() > 3)
            return false;

        if (word == "ch")       f.kind = Fader::Kind::channel;
        else if (word == "fx")  f.kind = Fader::Kind::fx;
        else if (word == "out") f.kind = Fader::Kind::output;
        else                    return false;

        f.index = digits.getIntValue();
    }

    if (! exists (f, lim))
        return false;

    into = f;
    return true;
}

juce::String fileWord (const Fader& f, const Limits& lim)
{
    switch (f.kind)
    {
        case Fader::Kind::channel:      return "channel " + juce::String (f.index + 1);
        case Fader::Kind::fx:           return "fx " + juce::String (f.index + 1);
        case Fader::Kind::bluetooth:    return "bluetooth";
        case Fader::Kind::foh:          return "foh";
        case Fader::Kind::output:
            if (f.index == 0)               return "main";
            if (f.index <= lim.monitors)    return "monitor " + juce::String (f.index);
            return "fill " + juce::String (f.index - lim.monitors);
    }

    return {};
}

bool fromFileWord (const juce::String& text, const Limits& lim, Fader& into)
{
    const auto word = text.trim().toLowerCase();
    Fader f;
    int n = -1;

    if (word == "bluetooth")                            f.kind = Fader::Kind::bluetooth;
    else if (word == "foh")                             f.kind = Fader::Kind::foh;
    else if (word == "main")                            { f.kind = Fader::Kind::output; f.index = 0; }
    else if ((n = numbered (word, "channel")) >= 0)     { f.kind = Fader::Kind::channel; f.index = n; }
    else if ((n = numbered (word, "fx")) >= 0)          { f.kind = Fader::Kind::fx; f.index = n; }
    else if ((n = numbered (word, "monitor")) >= 0)     { f.kind = Fader::Kind::output; f.index = n < lim.monitors ? 1 + n : -1; }
    else if ((n = numbered (word, "fill")) >= 0)        { f.kind = Fader::Kind::output; f.index = n < lim.fills ? 1 + lim.monitors + n : -1; }
    else                                                return false;

    if (! exists (f, lim))
        return false;

    into = f;
    return true;
}

juce::String cleanName (const juce::String& name)
{
    return name.replaceCharacters ("/=[]#,\r\n\t", "         ").trim().substring (0, 16).trim();
}

std::vector<Bank> tidy (const std::vector<Bank>& banks, const Limits& lim)
{
    std::vector<Bank> out;

    for (const auto& b : banks)
    {
        if ((int) out.size() >= maxBanks)
            break;

        Bank t;
        for (const auto& f : b.faders)
            if ((int) t.faders.size() < maxFaders && exists (f, lim) && std::find (t.faders.begin(), t.faders.end(), f) == t.faders.end())
                t.faders.push_back (f);

        if (t.faders.empty())
            continue;

        t.name = cleanName (b.name);
        if (t.name.isEmpty())
            t.name = "Bank " + juce::String ((int) out.size() + 1);

        out.push_back (t);
    }

    return out;
}

juce::String toText (const std::vector<Bank>& banks, const Limits& lim)
{
    juce::String t;
    int n = 0;

    for (const auto& b : tidy (banks, lim))
    {
        juce::StringArray words;
        for (const auto& f : b.faders)
            words.add (fileWord (f, lim));

        t << "[fader bank " << ++n << "]\n";
        t << "name=" << b.name << "\n";
        t << "faders=" << words.joinIntoString (", ") << "\n";
    }

    return t;
}

std::vector<Bank> fromText (const juce::String& text, const Limits& lim)
{
    std::vector<Bank> banks;
    bool inBank = false;

    for (const auto& raw : juce::StringArray::fromLines (text))
    {
        const auto line = raw.trim();

        if (line.startsWithChar ('[') && line.endsWithChar (']'))
        {
            inBank = numbered (line.substring (1, line.length() - 1).trim().toLowerCase(), "fader bank") >= 0;
            if (inBank)
                banks.push_back ({});
            continue;
        }

        if (! inBank || line.isEmpty() || line.startsWithChar ('#') || ! line.containsChar ('='))
            continue;

        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim().toLowerCase();
        const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();

        if (key == "name")
            banks.back().name = value;
        else if (key == "faders")
            for (const auto& word : juce::StringArray::fromTokens (value, ",", {}))
            {
                Fader f;
                if (fromFileWord (word, lim, f))
                    banks.back().faders.push_back (f);
            }
    }

    return tidy (banks, lim);
}
}
