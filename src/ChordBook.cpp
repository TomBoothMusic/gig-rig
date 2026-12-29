#include "ChordBook.h"
#include "Launch.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <thread>

namespace gigrig
{

//==============================================================================
namespace chords
{

namespace
{
    const char* const sharpNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const char* const flatNames[]  = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    const int naturals[] = { 9, 11, 0, 2, 4, 5, 7 };       // A B C D E F G

    /** A note name at the start of text: its number, and how many letters it took. -1 = none. */
    int noteAt (const juce::String& text, int from, int& length)
    {
        length = 0;

        if (from >= text.length())
            return -1;

        const auto letter = text[from];

        if (letter < 'A' || letter > 'G')
            return -1;

        int n = naturals[letter - 'A'];
        length = 1;

        if (from + 1 < text.length())
        {
            const auto next = text[from + 1];

            if (next == '#' || next == 0x266f)          { n += 1; length = 2; }
            else if (next == 'b' || next == 0x266d)     { n -= 1; length = 2; }
        }

        return (n + 12) % 12;
    }

    /** What may follow a chord's root: m, maj7, sus4, add9, dim, aug, 7b5, (b9), +, and so on. */
    bool isQuality (const juce::String& q)
    {
        static const char* const words[] = { "maj", "min", "dim", "aug", "sus", "add", "alt", "omit", "no", "M", "m", "+", "-", "(", ")", "#", "b", ",", "^", "*" };
        int i = 0;

        while (i < q.length())
        {
            const auto ch = q[i];

            if (juce::CharacterFunctions::isDigit (ch) || ch == 0xb0 || ch == 0xf8 || ch == 0x394)
            {
                ++i;
                continue;
            }

            bool found = false;

            for (const auto* w : words)
            {
                const juce::String word (w);

                if (q.substring (i, i + word.length()) == word)
                {
                    i += word.length();
                    found = true;
                    break;
                }
            }

            if (! found)
                return false;
        }

        return true;
    }

    /** Bar lines, dots, repeat marks: part of a chord line, never chords. */
    bool isFiller (const juce::String& token)
    {
        if (token.containsOnly ("|.-:/%*~=,"))
            return true;

        const auto t = token.toLowerCase().removeCharacters ("()").replaceCharacter ((juce::juce_wchar) 0xd7, 'x');
        return (t.startsWithChar ('x') && t.substring (1).containsOnly ("0123456789") && t.length() > 1)
            || (t.endsWithChar ('x') && t.dropLastCharacters (1).containsOnly ("0123456789") && t.length() > 1);
    }
}

bool looksLikeChord (const juce::String& tokenIn)
{
    const auto token = tokenIn.trim();

    if (token.isEmpty() || token.length() > 14)
        return false;

    if (token == "N.C." || token == "N.C" || token == "NC")
        return true;

    // "(A)": a chord some play and some leave out
    if (token.startsWithChar ('(') && token.endsWithChar (')') && token.length() > 2 && ! token.substring (1).containsChar ('('))
        return looksLikeChord (token.substring (1, token.length() - 1));

    int used = 0;

    if (noteAt (token, 0, used) < 0)
        return false;

    auto rest = token.substring (used);
    const int slash = rest.lastIndexOfChar ('/');

    if (slash >= 0)
    {
        int bassUsed = 0;
        const auto bass = rest.substring (slash + 1);

        if (noteAt (bass, 0, bassUsed) >= 0 && bassUsed == bass.length())
            rest = rest.substring (0, slash);
    }

    return isQuality (rest.replace ("/", ""));
}

bool isChordLine (const juce::String& line)
{
    juce::StringArray tokens;
    tokens.addTokens (line, " \t", {});
    tokens.removeEmptyStrings();
    int chordCount = 0;

    for (const auto& t : tokens)
    {
        if (looksLikeChord (t))     ++chordCount;
        else if (! isFiller (t))    return false;
    }

    return chordCount > 0;
}

bool isTabLine (const juce::String& lineIn)
{
    // A string of tablature, "e|--3--5h7--|": mostly dashes, and no word in it. A string's name may lead it.
    const auto line = lineIn.removeCharacters (" \t");

    if (line.length() < 8 || ! line.containsChar ('-'))
        return false;

    int dashes = 0, letters = 0, run = 0, longest = 0;

    for (int i = 0; i < line.length(); ++i)
    {
        const auto ch = line[i];
        dashes += ch == '-' ? 1 : 0;

        if (juce::CharacterFunctions::isLetter (ch))    { ++letters; longest = juce::jmax (longest, ++run); }
        else                                            run = 0;
    }

    return dashes * 2 >= line.length() && longest <= 2 && letters * 4 <= line.length();
}

bool isShapeLine (const juce::String& line)
{
    // "Em7   022030" or "F   x-8-x-0-10-x": a chord and where the fingers go
    juce::StringArray tokens;
    tokens.addTokens (line, " \t", {});
    tokens.removeEmptyStrings();

    if (tokens.size() < 2 || ! looksLikeChord (tokens[0]))
        return false;

    const auto& shape = tokens[1];
    const bool dashed = shape.containsChar ('-');
    return shape.containsOnly ("xX0123456789-") && shape.containsAnyOf ("0123456789")
        && (dashed ? shape.length() >= 7 : (shape.length() == 6 || (shape.length() >= 4 && shape.length() <= 7 && shape.containsAnyOf ("xX"))));
}

juce::String transposeChord (const juce::String& chord, int semitones, bool flats)
{
    const int by = ((semitones % 12) + 12) % 12;

    if (by == 0 || ! looksLikeChord (chord) || chord.startsWith ("N"))
        return chord;

    if (chord.startsWithChar ('('))
        return "(" + transposeChord (chord.substring (1, chord.length() - 1), semitones, flats) + ")";

    const auto* names = flats ? flatNames : sharpNames;
    int used = 0;
    const int root = noteAt (chord, 0, used);
    auto rest = chord.substring (used);
    juce::String bassText;
    const int slash = rest.lastIndexOfChar ('/');

    if (slash >= 0)
    {
        int bassUsed = 0;
        const auto bass = rest.substring (slash + 1);
        const int b = noteAt (bass, 0, bassUsed);

        if (b >= 0 && bassUsed == bass.length())
        {
            bassText = juce::String ("/") + names[(b + by) % 12];
            rest = rest.substring (0, slash);
        }
    }

    return juce::String (names[(root + by) % 12]) + rest + bassText;
}

bool keyIsMinor (const juce::String& key)
{
    int used = 0;

    if (noteAt (key.trim(), 0, used) < 0)
        return false;

    const auto rest = key.trim().substring (used).trim();
    return rest.startsWith ("m") && ! rest.startsWith ("maj");
}

int keyNumber (const juce::String& key)
{
    int used = 0;
    return noteAt (key.trim(), 0, used);
}

juce::String keyName (int number, bool minor, bool)
{
    static const char* const majors[] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    static const char* const minors[] = { "Cm", "C#m", "Dm", "Ebm", "Em", "Fm", "F#m", "Gm", "G#m", "Am", "Bbm", "Bm" };
    const int n = ((number % 12) + 12) % 12;
    return minor ? minors[n] : majors[n];
}

juce::String transposeKey (const juce::String& key, int semitones)
{
    const int n = keyNumber (key);
    return n < 0 ? juce::String() : keyName (n + semitones, keyIsMinor (key), false);
}

bool keyUsesFlats (const juce::String& key)
{
    const int n = keyNumber (key);

    if (n < 0)
        return false;

    if (keyIsMinor (key))
        return n == 2 || n == 7 || n == 0 || n == 5 || n == 10 || n == 3;

    return n == 5 || n == 10 || n == 3 || n == 8 || n == 1;
}

juce::String clockText (int seconds)
{
    if (seconds <= 0)
        return {};

    return juce::String (seconds / 60) + ":" + juce::String (seconds % 60).paddedLeft ('0', 2);
}

int clockSeconds (const juce::String& textIn)
{
    const auto text = textIn.trim().replaceCharacter ('.', ':');

    if (text.isEmpty() || ! text.containsOnly ("0123456789:"))
        return 0;

    if (! text.containsChar (':'))
        return juce::jlimit (0, 3600, text.getIntValue());

    return juce::jlimit (0, 3600, text.upToFirstOccurrenceOf (":", false, false).getIntValue() * 60
                                  + text.fromFirstOccurrenceOf (":", false, false).getIntValue());
}

} // namespace chords

//==============================================================================
namespace
{
    /** "{name: value}" on a line of its own. */
    bool directiveOf (const juce::String& line, juce::String& name, juce::String& value)
    {
        const auto t = line.trim();

        if (! t.startsWithChar ('{') || ! t.endsWithChar ('}'))
            return false;

        const auto inner = t.substring (1, t.length() - 1).trim();
        const int colon = inner.indexOfChar (':');
        const int space = inner.indexOfChar (' ');
        const int cut = colon >= 0 ? colon : space;
        name = (cut >= 0 ? inner.substring (0, cut) : inner).trim().toLowerCase();
        value = cut >= 0 ? inner.substring (cut + 1).trim() : juce::String();
        return name.isNotEmpty() && name.containsOnly ("abcdefghijklmnopqrstuvwxyz_0123456789-");
    }

    juce::String legalName (const juce::String& wanted)
    {
        auto name = juce::File::createLegalFileName (wanted.replaceCharacter ('/', '-').replaceCharacter ('\\', '-')).trim();

        while (name.endsWithChar ('.'))
            name = name.dropLastCharacters (1).trim();

        if (name.length() > 100)
            name = name.substring (0, 100).trim();

        return name;
    }

    /** One piece of a line: what is written above, and the words under it. `mark` says the thing above is no chord
        (a bar line, a repeat mark such as x4), so the screen draws it quietly and it never moves with the key. */
    juce::var part (const juce::String& chord, const juce::String& words, bool mark = false)
    {
        juce::Array<juce::var> p;
        p.add (chord);
        p.add (words);

        if (mark)
            p.add (1);

        return p;
    }

    juce::String moveTokens (const juce::String& line, int shift, bool flats)
    {
        if (shift == 0)
            return line;

        juce::String out, token;

        const auto flush = [&]
        {
            if (token.isNotEmpty())
                out << chords::transposeChord (token, shift, flats);
            token.clear();
        };

        for (int i = 0; i < line.length(); ++i)
        {
            const auto ch = line[i];

            if (ch == ' ' || ch == '\t' || ch == '|')   { flush(); out << ch; }
            else                                        token << ch;
        }

        flush();
        return out;
    }

    /** A line that is only "[Verse 2]" or "Chorus:": a heading. Empty = it is not one. */
    juce::String headingOf (const juce::String& line)
    {
        const auto t = line.trim();

        if (t.startsWithChar ('[') && t.endsWithChar (']') && t.indexOfChar (1, '[') < 0 && t.length() > 2 && t.length() <= 42)
        {
            const auto inner = t.substring (1, t.length() - 1).trim();
            return chords::looksLikeChord (inner) || inner.startsWithChar ('*') ? juce::String() : inner;
        }

        if (t.endsWithChar (':') && t.length() <= 30 && t.length() > 1 && ! t.containsChar ('[') && ! chords::isChordLine (t.dropLastCharacters (1)))
            return t.dropLastCharacters (1).trim();

        return {};
    }
}

//==============================================================================
juce::String Chart::wantedId() const
{
    auto name = legalName (title.trim() + (artist.trim().isNotEmpty() ? " - " + artist.trim() : juce::String()));
    return name.isEmpty() ? juce::String ("Untitled") : name;
}

juce::String Chart::toText() const
{
    juce::String t;
    const auto line = [&t] (const char* name, const juce::String& value) { t << "{" << name << ": " << value.replaceCharacters ("{}\r\n", "()  ").trim() << "}\n"; };

    line ("title", title);
    if (artist.isNotEmpty())    line ("artist", artist);
    if (key.isNotEmpty())       line ("key", key);
    if (capo > 0)               line ("capo", juce::String (capo));
    if (seconds > 0)            line ("duration", chords::clockText (seconds));
    if (tempo > 0)              line ("tempo", juce::String (tempo));
    if (transpose != 0)         line ("x_rig_transpose", juce::String (transpose));
    if (zoom != 100)            line ("x_rig_zoom", juce::String (zoom));
    if (pause >= 0)             line ("x_rig_pause", juce::String (pause));
    if (! folders.isEmpty())    line ("x_rig_folders", folders.joinIntoString ("; "));
    if (song.isNotEmpty())      line ("x_rig_song", song);
    if (program > 0)            line ("x_rig_program", juce::String (program));

    t << "\n" << body.trimEnd() << "\n";
    return t;
}

Chart Chart::fromText (const juce::String& text)
{
    Chart c;
    juce::StringArray seen, bodyLines;

    for (const auto& line : juce::StringArray::fromLines (text))
    {
        juce::String name, value;

        if (directiveOf (line, name, value))
        {
            if (name == "t")    name = "title";

            // The first of each wins: the details at the top are the rig's own, and a second {title} further down
            // (a chart pasted in with its own) is left out of the words without changing them.
            const bool fresh = ! seen.contains (name);
            bool taken = true;

            if (name == "title" || name == "t")                             { if (fresh) c.title = value; }
            else if (name == "artist" || name == "subtitle" || name == "st")
            {
                if (c.artist.isEmpty() && ! seen.contains ("artist"))
                    c.artist = value;

                name = "artist";
            }
            else if (name == "key")                                         { if (fresh) c.key = value; }
            else if (name == "capo")                                        { if (fresh) c.capo = juce::jlimit (0, 11, value.getIntValue()); }
            else if (name == "duration")                                    { if (fresh) c.seconds = chords::clockSeconds (value); }
            else if (name == "tempo")                                       { if (fresh) c.tempo = juce::jlimit (0, 400, value.getIntValue()); }
            else if (name == "x_rig_transpose")                             { if (fresh) c.transpose = ((value.getIntValue() % 12) + 12) % 12; }
            else if (name == "x_rig_zoom")                                  { if (fresh) c.zoom = juce::jlimit (50, 300, value.getIntValue()); }
            else if (name == "x_rig_pause")                                 { if (fresh) c.pause = juce::jlimit (0, 120, value.getIntValue()); }
            else if (name == "x_rig_song")                                  { if (fresh) c.song = value; }
            else if (name == "x_rig_program")                               { if (fresh) c.program = juce::jlimit (0, 128, value.getIntValue()); }
            else if (name == "x_rig_folders")
            {
                if (fresh)
                {
                    c.folders.addTokens (value, ";", {});
                    c.folders.trim();
                    c.folders.removeEmptyStrings();
                    c.folders.removeDuplicates (true);
                }
            }
            else
                taken = false;

            if (taken)
            {
                seen.addIfNotAlreadyThere (name);
                continue;
            }
        }

        bodyLines.add (line.trimEnd());
    }

    while (! bodyLines.isEmpty() && bodyLines[0].trim().isEmpty())
        bodyLines.remove (0);

    while (! bodyLines.isEmpty() && bodyLines[bodyLines.size() - 1].trim().isEmpty())
        bodyLines.remove (bodyLines.size() - 1);

    c.body = bodyLines.joinIntoString ("\n");
    return c;
}

juce::var Chart::lines() const
{
    const int by = shift();
    const bool flats = chords::keyUsesFlats (chords::transposeKey (key, by));
    const auto moved = [by, flats] (const juce::String& chord) { return chords::transposeChord (chord, by, flats); };

    juce::Array<juce::var> out;
    const auto rows = juce::StringArray::fromLines (body);
    bool inTab = false, inGrid = false, inChorus = false, lastBlank = true;

    const auto add = [&out] (const char* kind, const juce::String& text)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("k", kind);
        o->setProperty ("text", text);
        out.add (juce::var (o));
    };

    const auto addParts = [&out, &inChorus] (const juce::Array<juce::var>& parts)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("k", "l");
        o->setProperty ("parts", parts);

        if (inChorus)
            o->setProperty ("c", true);

        out.add (juce::var (o));
    };

    for (int r = 0; r < rows.size(); ++r)
    {
        const auto raw = rows[r].replace ("\t", "    ").trimEnd();
        juce::String name, value;

        if (directiveOf (raw, name, value))
        {
            if (value.startsWith ("label="))
                value = value.fromFirstOccurrenceOf ("=", false, false).unquoted();

            if (name == "c" || name == "comment" || name == "ci" || name == "cb" || name == "comment_italic" || name == "comment_box")
                add ("h", value);
            else if (name == "soc" || name == "start_of_chorus")    { inChorus = true; if (value.isNotEmpty()) add ("h", value); }
            else if (name == "eoc" || name == "end_of_chorus")      inChorus = false;
            else if (name == "sot" || name == "start_of_tab")       { inTab = true; if (value.isNotEmpty()) add ("h", value); }
            else if (name == "eot" || name == "end_of_tab")         inTab = false;
            else if (name == "sog" || name == "start_of_grid")      { inGrid = true; if (value.isNotEmpty()) add ("h", value); }
            else if (name == "eog" || name == "end_of_grid")        inGrid = false;
            else if (name == "sov" || name == "start_of_verse" || name == "sob" || name == "start_of_bridge")
            {
                if (value.isNotEmpty())
                    add ("h", value);
            }
            // every other directive says nothing the screen draws
            lastBlank = false;
            continue;
        }

        if (raw.trimStart().startsWithChar ('#') && ! chords::isChordLine (raw))
            continue;       // ChordPro's own notes-to-self

        if (raw.trim().isEmpty())
        {
            if (! lastBlank)
                add ("b", {});

            lastBlank = true;
            continue;
        }

        lastBlank = false;

        if (inTab)      { add ("t", raw); continue; }
        if (inGrid)     { add ("t", moveTokens (raw, by, flats)); continue; }

        if (const auto heading = headingOf (raw); heading.isNotEmpty())
        {
            add ("h", heading);
            continue;
        }

        // tablature written without {start_of_tab} round it (how the web sites write a riff): kept in its columns
        // and a chord with its fingering ("Em7  022030"), which reads only in its columns
        if (chords::isTabLine (raw) || chords::isShapeLine (raw))
        {
            add ("t", raw);
            continue;
        }

        juce::Array<juce::var> parts;

        // chords on a line of their own, over the words below (how most web sites write a song)
        if (! raw.containsChar ('[') && chords::isChordLine (raw))
        {
            // chords over a string of tablature stay over their notes: as written, in the tab's columns
            if (r + 1 < rows.size() && chords::isTabLine (rows[r + 1]))
            {
                add ("t", raw);
                continue;
            }

            struct Placed { int column; juce::String chord; bool mark; };
            std::vector<Placed> placed;

            for (int i = 0; i < raw.length();)
            {
                if (raw[i] == ' ')  { ++i; continue; }

                int end = i;
                while (end < raw.length() && raw[end] != ' ')
                    ++end;

                const auto token = raw.substring (i, end);
                const bool chord = chords::looksLikeChord (token);
                placed.push_back ({ i, chord ? moved (token) : token, ! chord });
                i = end;
            }

            juce::String words;
            juce::String nm, vl;

            if (r + 1 < rows.size())
            {
                const auto next = rows[r + 1].replace ("\t", "    ").trimEnd();

                if (next.trim().isNotEmpty() && ! directiveOf (next, nm, vl) && ! chords::isChordLine (next) && headingOf (next).isEmpty() && ! next.containsChar ('['))
                {
                    words = next;
                    ++r;
                }
            }

            if (placed.front().column > 0 && words.substring (0, placed.front().column).trim().isNotEmpty())
                parts.add (part ({}, words.substring (0, placed.front().column)));

            for (size_t i = 0; i < placed.size(); ++i)
            {
                const int from = juce::jmin (placed[i].column, words.length());
                const int to = i + 1 < placed.size() ? juce::jmin (placed[i + 1].column, words.length()) : words.length();
                parts.add (part (placed[i].chord, words.substring (from, juce::jmax (from, to)), placed[i].mark));
            }

            addParts (parts);
            continue;
        }

        // chords in [brackets] inside the words
        juce::String words, chord;
        bool have = false, mark = false;

        for (int i = 0; i < raw.length(); ++i)
        {
            if (raw[i] == '[')
            {
                const int close = raw.indexOfChar (i + 1, ']');

                const auto inner = close > i ? raw.substring (i + 1, close).trim() : juce::String();

                // [G] is a chord; [*Riff 1] is ChordPro's note among the chords: written above, never moved
                if (chords::looksLikeChord (inner) || (inner.startsWithChar ('*') && inner.length() > 1))
                {
                    if (have || words.isNotEmpty())
                        parts.add (part (chord, words, mark));

                    mark = inner.startsWithChar ('*');
                    chord = mark ? inner.substring (1).trim() : moved (inner);
                    words.clear();
                    have = true;
                    i = close;
                    continue;
                }
            }

            words << raw[i];
        }

        if (have || words.isNotEmpty())
            parts.add (part (chord, words, mark));

        addParts (parts);
    }

    while (! out.isEmpty() && out.getLast()["k"].toString() == "b")
        out.removeLast();

    return out;
}

//==============================================================================
juce::String ChordBook::Imported::summary() const
{
    if (error.isNotEmpty())
        return error;

    juce::String s;
    s << added << (added == 1 ? " song added" : " songs added");
    if (replaced > 0)   s << ", " << replaced << " replaced";
    if (same > 0)       s << ", " << same << " already here and left alone";
    if (skipped > 0)    s << ", " << skipped << " skipped";
    s << "; " << sets << (sets == 1 ? " setlist" : " setlists") << ", " << folders << (folders == 1 ? " folder." : " folders.");
    return s;
}

ChordBook::ChordBook (const juce::File& bookFolder, const juce::File& settingsFile) : root (bookFolder), settings (settingsFile)
{
    loadOptions();
    scan();
    readFolders();
    readSets();
    stamp = stampNow();

    if (now.isNotEmpty() && ! songFile (now).existsAsFile())
        now.clear();
}

ChordBook::~ChordBook()
{
    alive->store (false);
}

juce::File ChordBook::defaultFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GigRig").getChildFile ("Songbook");
}

juce::File ChordBook::defaultSettingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig").getChildFile ("songbook.txt");
}

juce::File ChordBook::setFile (const juce::String& name) const
{
    return root.getChildFile ("Setlists").getChildFile (legalName (name) + ".txt");
}

juce::String ChordBook::stampNow() const
{
    juce::int64 newest = 0, sizes = 0;
    int count = 0;

    for (const auto* sub : { "Songs", "Setlists" })
        for (const auto& f : root.getChildFile (sub).findChildFiles (juce::File::findFiles, false, "*.txt"))
        {
            ++count;
            sizes += f.getSize();
            newest = juce::jmax (newest, f.getLastModificationTime().toMilliseconds());
        }

    const auto list = root.getChildFile ("Folders.txt");
    return juce::String (count) + "/" + juce::String (sizes) + "/" + juce::String (newest) + "/" + juce::String (list.getLastModificationTime().toMilliseconds());
}

void ChordBook::scan()
{
    all.clear();

    for (const auto& f : root.getChildFile ("Songs").findChildFiles (juce::File::findFiles, false, "*.txt"))
    {
        auto c = Chart::fromText (f.loadFileAsString());
        c.id = f.getFileNameWithoutExtension();
        c.body.clear();

        if (c.title.isEmpty())
            c.title = c.id;

        all.push_back (std::move (c));
    }

    std::sort (all.begin(), all.end(), [] (const Chart& a, const Chart& b)
    {
        const int t = a.title.compareIgnoreCase (b.title);
        return t != 0 ? t < 0 : a.id.compareIgnoreCase (b.id) < 0;
    });
}

void ChordBook::readFolders()
{
    folderNames = juce::StringArray::fromLines (root.getChildFile ("Folders.txt").loadFileAsString());
    folderNames.trim();
    folderNames.removeEmptyStrings();
    folderNames.removeDuplicates (true);

    for (const auto& c : all)
        for (const auto& f : c.folders)
            if (! folderNames.contains (f, true))
                folderNames.add (f);
}

void ChordBook::writeFolders() const
{
    root.createDirectory();
    root.getChildFile ("Folders.txt").replaceWithText (folderNames.joinIntoString ("\n") + "\n");
}

void ChordBook::Setlist::setKeyAt (int i, int transpose, int capo)
{
    if (! juce::isPositiveAndBelow (i, ids.size()))
        return;

    while (transposes.size() < ids.size())  transposes.add (-1);
    while (capos.size() < ids.size())       capos.add (-1);

    if (transpose >= -1)    transposes.set (i, juce::jmin (11, transpose));
    if (capo >= -1)         capos.set (i, juce::jmin (11, capo));
}

void ChordBook::Setlist::removeSong (const juce::String& id)
{
    for (int i = ids.size(); --i >= 0;)
        if (ids[i] == id)
        {
            ids.remove (i);

            if (i < transposes.size())  transposes.remove (i);
            if (i < capos.size())       capos.remove (i);
        }
}

void ChordBook::Setlist::keepKeysOf (const Setlist& old)
{
    if (! transposes.isEmpty() || ! capos.isEmpty())
        return;

    juce::Array<int> taken;

    for (int i = 0; i < ids.size(); ++i)
        for (int j = 0; j < old.ids.size(); ++j)
            if (old.ids[j] == ids[i] && ! taken.contains (j))
            {
                taken.add (j);
                setKeyAt (i, old.transposeAt (j), old.capoAt (j));
                break;
            }
}

const ChordBook::Setlist* ChordBook::openSetWith (const juce::String& id) const
{
    if (kind == "set")
        for (const auto& s : sets)
            if (s.name.equalsIgnoreCase (kindName))
                return s.ids.contains (id) ? &s : nullptr;

    return nullptr;
}

bool ChordBook::applySetKey (Chart& c) const
{
    const auto* s = openSetWith (c.id);

    if (s == nullptr)
        return false;

    const int i = s->ids.indexOf (c.id);
    const int t = s->transposeAt (i), cp = s->capoAt (i);

    if (t >= 0)     c.transpose = t;
    if (cp >= 0)    c.capo = cp;

    return t >= 0 || cp >= 0;
}

juce::String ChordBook::setSetKey (const juce::String& id, int transpose, int capo)
{
    const auto* open = openSetWith (id);

    if (open == nullptr)
        return "Open a setlist with this song in it first.";

    Setlist s = *open;
    s.setKeyAt (s.ids.indexOf (id), transpose < 0 ? juce::jmax (-2, transpose) : transpose % 12, capo < 0 ? juce::jmax (-2, capo) : juce::jmin (11, capo));
    writeSet (s);
    readSets();
    changed (false);
    return {};
}

void ChordBook::readSets()
{
    sets.clear();

    for (const auto& f : root.getChildFile ("Setlists").findChildFiles (juce::File::findFiles, false, "*.txt"))
    {
        Setlist s;
        s.name = f.getFileNameWithoutExtension();

        for (const auto& line : juce::StringArray::fromLines (f.loadFileAsString()))
        {
            const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim().toLowerCase();
            const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();

            if (key == "date")                              s.date = value;
            else if (key == "song" && value.isNotEmpty())   s.ids.add (value);
            // the song above's own key for this gig
            else if (key == "transpose" && ! s.ids.isEmpty())   s.setKeyAt (s.ids.size() - 1, juce::jlimit (0, 11, value.getIntValue()), -2);
            else if (key == "capo" && ! s.ids.isEmpty())        s.setKeyAt (s.ids.size() - 1, -2, juce::jlimit (0, 11, value.getIntValue()));
        }

        sets.push_back (std::move (s));
    }

    // newest gig first; undated ones after, by name
    std::sort (sets.begin(), sets.end(), [] (const Setlist& a, const Setlist& b)
    {
        if (a.date != b.date)
            return a.date > b.date;

        return a.name.compareIgnoreCase (b.name) < 0;
    });
}

void ChordBook::writeSet (const Setlist& s) const
{
    juce::String t;
    t << "date = " << s.date << "\n";

    for (int i = 0; i < s.ids.size(); ++i)
    {
        t << "song = " << s.ids[i] << "\n";

        if (s.transposeAt (i) >= 0)     t << "transpose = " << s.transposeAt (i) << "\n";
        if (s.capoAt (i) >= 0)          t << "capo = " << s.capoAt (i) << "\n";
    }

    const auto f = setFile (s.name);
    f.getParentDirectory().createDirectory();
    f.replaceWithText (t);
}

void ChordBook::refresh()
{
    const auto fresh = stampNow();

    if (fresh == stamp)
        return;

    stamp = fresh;
    scan();
    readFolders();
    readSets();

    if (now.isNotEmpty() && ! songFile (now).existsAsFile())
        now.clear();

    ++changes;
    ++listChanges;

    if (onChanged != nullptr)
        onChanged();
}

void ChordBook::changed (bool lists)
{
    stamp = stampNow();
    ++changes;

    if (lists)
        ++listChanges;

    if (onChanged != nullptr)
        onChanged();
}

juce::String ChordBook::titleOf (const juce::String& id) const
{
    for (const auto& c : all)
        if (c.id == id)
            return c.title.isNotEmpty() ? c.title : c.id;

    return {};
}

bool ChordBook::read (const juce::String& idAsked, Chart& c) const
{
    const auto id = idAsked;            // a copy: the caller may hand in the chart's own id
    const auto f = songFile (id);

    if (id.isEmpty() || id != legalName (id) || ! f.existsAsFile())
        return false;

    c = Chart::fromText (f.loadFileAsString());
    c.id = id;

    if (c.title.isEmpty())
        c.title = id;

    return true;
}

bool ChordBook::writeChart (const Chart& c) const
{
    const auto f = songFile (c.id);
    f.getParentDirectory().createDirectory();
    return f.replaceWithText (c.toText());
}

juce::String ChordBook::freeId (const juce::String& wanted, const juce::String& besides) const
{
    for (int n = 1; n < 1000; ++n)
    {
        const auto id = n == 1 ? wanted : wanted + " (" + juce::String (n) + ")";

        if (id.equalsIgnoreCase (besides) || ! songFile (id).existsAsFile())
            return id;
    }

    return wanted + " (" + juce::String (juce::Random::getSystemRandom().nextInt (1000000)) + ")";
}

juce::String ChordBook::save (Chart& c, const juce::String& was)
{
    c.title = c.title.trim();
    c.artist = c.artist.trim();

    if (c.title.isEmpty())
        return "Give the song a title first.";

    c.transpose = ((c.transpose % 12) + 12) % 12;
    c.capo = juce::jlimit (0, 11, c.capo);
    c.seconds = juce::jlimit (0, 3600, c.seconds);
    c.zoom = juce::jlimit (50, 300, c.zoom);
    c.pause = juce::jlimit (-1, 120, c.pause);
    c.program = juce::jlimit (0, 128, c.program);
    c.folders.trim();
    c.folders.removeEmptyStrings();
    c.folders.removeDuplicates (true);

    Chart old;
    const bool had = was.isNotEmpty() && read (was, old);
    const bool sameName = had && old.wantedId() == c.wantedId();
    c.id = sameName ? was : freeId (c.wantedId(), had ? was : juce::String());

    if (! writeChart (c))
        return "The song could not be written to the drive.";

    if (had && c.id != was)
    {
        // a new title: the old file goes, and every setlist that named it follows
        if (! c.id.equalsIgnoreCase (was))
            songFile (was).deleteFile();

        for (auto& s : sets)
            if (s.ids.contains (was))
            {
                for (auto& id : s.ids)
                    if (id == was)
                        id = c.id;

                writeSet (s);
            }

        if (now == was)
        {
            now = c.id;
            saveOptions();
        }
    }

    bool newFolder = false;

    for (const auto& f : c.folders)
        if (! folderNames.contains (f, true))
        {
            folderNames.add (f);
            newFolder = true;
        }

    if (newFolder)
        writeFolders();

    scan();
    changed (true);
    return {};
}

juce::String ChordBook::moveToDeleted (const juce::File& f) const
{
    const auto bin = root.getChildFile ("Deleted");
    bin.createDirectory();
    const auto when = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S");
    const auto to = bin.getNonexistentChildFile (f.getFileNameWithoutExtension() + " (deleted " + when + ")", ".txt", false);
    return f.moveFileTo (to) ? juce::String() : juce::String ("The file could not be moved to the Deleted folder.");
}

juce::String ChordBook::remove (const juce::String& id)
{
    Chart c;

    if (! read (id, c))
        return "That song is not in the songbook any more.";

    if (const auto why = moveToDeleted (songFile (id)); why.isNotEmpty())
        return why;

    for (auto& s : sets)
        if (s.ids.contains (id))
        {
            s.removeSong (id);
            writeSet (s);
        }

    if (now == id)
    {
        now.clear();
        stopScroll();
        saveOptions();
    }

    scan();
    changed (true);
    return {};
}

juce::String ChordBook::addFolder (const juce::String& nameIn)
{
    const auto name = nameIn.trim().removeCharacters (";{}");

    if (name.isEmpty())
        return "Name the folder first.";

    if (folderNames.contains (name, true))
        return "There is already a folder called " + name + ".";

    folderNames.add (name);
    writeFolders();
    changed (true);
    return {};
}

juce::String ChordBook::renameFolder (const juce::String& name, const juce::String& toIn)
{
    const auto to = toIn.trim().removeCharacters (";{}");
    const int at = folderNames.indexOf (name, true);

    if (at < 0)
        return "There is no folder called " + name + ".";

    if (to.isEmpty())
        return "Name the folder first.";

    if (! to.equalsIgnoreCase (name) && folderNames.contains (to, true))
        return "There is already a folder called " + to + ".";

    folderNames.set (at, to);
    writeFolders();

    for (const auto& meta : all)
        if (meta.folders.contains (name, true))
        {
            Chart c;

            if (read (meta.id, c))
            {
                for (auto& f : c.folders)
                    if (f.equalsIgnoreCase (name))
                        f = to;

                writeChart (c);
            }
        }

    if (kind == "folder" && kindName.equalsIgnoreCase (name))
        kindName = to;

    scan();
    changed (true);
    return {};
}

juce::String ChordBook::removeFolder (const juce::String& name)
{
    const int at = folderNames.indexOf (name, true);

    if (at < 0)
        return "There is no folder called " + name + ".";

    for (const auto& meta : all)
        if (meta.folders.contains (name, true))
        {
            Chart c;

            if (read (meta.id, c))
            {
                c.folders.removeString (name, true);
                writeChart (c);
            }
        }

    folderNames.remove (at);
    writeFolders();

    if (kind == "folder" && kindName.equalsIgnoreCase (name))
    {
        kind = "all";
        kindName.clear();
    }

    scan();
    changed (true);
    return {};
}

juce::String ChordBook::putInFolder (const juce::String& id, const juce::String& folder, bool in)
{
    Chart c;

    if (! read (id, c))
        return "That song is not in the songbook any more.";

    if (! folderNames.contains (folder, true))
        return "There is no folder called " + folder + ".";

    c.folders.removeString (folder, true);

    if (in)
        c.folders.add (folderNames[folderNames.indexOf (folder, true)]);

    if (! writeChart (c))
        return "The song could not be written to the drive.";

    scan();
    changed (true);
    return {};
}

juce::String ChordBook::saveSetlist (const Setlist& in, const juce::String& was)
{
    Setlist s = in;
    s.name = legalName (s.name);
    s.date = s.date.trim().substring (0, 10);

    if (s.name.isEmpty())
        return "Name the setlist first.";

    if (s.date.isNotEmpty() && ! (s.date.length() == 10 && s.date.containsOnly ("0123456789-")))
        return "Write the date like 2026-12-20, or leave it empty.";

    const bool renaming = was.isNotEmpty() && ! was.equalsIgnoreCase (s.name);

    if ((was.isEmpty() || renaming) && setFile (s.name).existsAsFile())
        return "There is already a setlist called " + s.name + ".";

    // a list from the page names only its songs: each keeps the key it had for this gig
    for (const auto& old : sets)
        if (old.name.equalsIgnoreCase (was.isNotEmpty() ? was : s.name))
            s.keepKeysOf (old);

    writeSet (s);

    if (renaming)
    {
        setFile (was).deleteFile();

        if (kind == "set" && kindName.equalsIgnoreCase (was))
            kindName = s.name;
    }

    readSets();
    changed (true);
    return {};
}

juce::String ChordBook::removeSetlist (const juce::String& name)
{
    const auto f = setFile (name);

    if (! f.existsAsFile())
        return "There is no setlist called " + name + ".";

    if (const auto why = moveToDeleted (f); why.isNotEmpty())
        return why;

    if (kind == "set" && kindName.equalsIgnoreCase (name))
    {
        kind = "all";
        kindName.clear();
    }

    readSets();
    changed (true);
    return {};
}

//==============================================================================
void ChordBook::openList (const juce::String& k, const juce::String& name)
{
    kind = k == "folder" || k == "set" ? k : juce::String ("all");
    kindName = kind == "all" ? juce::String() : name;
    saveOptions();
    changed (true);
}

juce::StringArray ChordBook::listIds() const
{
    juce::StringArray ids;

    if (kind == "set")
    {
        for (const auto& s : sets)
            if (s.name.equalsIgnoreCase (kindName))
            {
                for (const auto& id : s.ids)
                    if (songFile (id).existsAsFile())
                        ids.add (id);

                return ids;
            }

        return ids;
    }

    for (const auto& c : all)
        if (kind != "folder" || c.folders.contains (kindName, true))
            ids.add (c.id);

    return ids;
}

int ChordBook::pauseFor (const Chart& c) const
{
    return c.pause >= 0 ? c.pause : opts.pause;
}

juce::String ChordBook::pick (const juce::String& id, const juce::String& why)
{
    Chart c;

    if (! read (id, c))
        return "That song is not in the songbook any more.";

    // Tom, 19 Dec 2026: a scroll that is running stays on through a change of song (it starts the new song from
    // the top, with that song's pause), so one press of the button lasts the set.
    const bool wasScrolling = scrollOn;
    now = id;
    scrollOn = false;

    if (opts.startOnPick || wasScrolling)
        startScroll();

    saveOptions();

    if (opts.loadSounds && onPick != nullptr)
        onPick (c, why);

    changed (false);
    return {};
}

juce::String ChordBook::neighbour (int by) const
{
    const auto ids = listIds();

    if (ids.isEmpty())
        return {};

    const int at = ids.indexOf (now);
    const int to = at < 0 ? (by > 0 ? 0 : ids.size() - 1) : at + by;
    return to >= 0 && to < ids.size() ? ids[to] : juce::String();
}

bool ChordBook::step (int by, const juce::String& why)
{
    const auto to = neighbour (by);
    return to.isNotEmpty() && pick (to, why).isEmpty();
}

juce::String ChordBook::foot (int action)
{
    switch (action)
    {
        case 1:     ++pagesDownCount;   return "Page down: the songbook";
        case 2:     ++pagesUpCount;     return "Page up: the songbook";
        case 3:     return step (1, "the PAGE switch (next song)") ? "Next song: " + now : juce::String ("Next song: this is the last song of the list");
        case 4:     return step (-1, "the PAGE switch (previous song)") ? "Previous song: " + now : juce::String ("Previous song: this is the first song of the list");
        default:    break;
    }

    return {};
}

void ChordBook::startScroll()
{
    Chart c;
    scrollPause = read (now, c) ? pauseFor (c) : opts.pause;
    scrollFrom = clock();
    scrollOn = true;
}

void ChordBook::stopScroll()
{
    scrollOn = false;
}

double ChordBook::scrollSeconds() const
{
    return scrollOn ? (double) (clock() - scrollFrom) / 1000.0 - (double) scrollPause : 0.0;
}

void ChordBook::setOptions (const Options& o)
{
    opts = o;
    opts.pause = juce::jlimit (0, 120, opts.pause);
    opts.usual = juce::jlimit (30, 1200, opts.usual);
    saveOptions();
    changed (false);
}

void ChordBook::loadOptions()
{
    for (const auto& line : juce::StringArray::fromLines (settings.loadFileAsString()))
    {
        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim().toLowerCase();
        const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();

        if (key == "pause")             opts.pause = juce::jlimit (0, 120, value.getIntValue());
        else if (key == "usual")        opts.usual = juce::jlimit (30, 1200, value.getIntValue());
        else if (key == "start")        opts.startOnPick = value == "pick";
        else if (key == "sounds")       opts.loadSounds = value != "no";
        else if (key == "current")      now = value;
        else if (key == "list")         kind = value == "folder" || value == "set" ? value : juce::String ("all");
        else if (key == "list name")    kindName = value;
    }
}

void ChordBook::saveOptions() const
{
    if (settings == juce::File())
        return;

    juce::String t;
    t << "pause = " << opts.pause << "\n"
      << "usual = " << opts.usual << "\n"
      << "start = " << (opts.startOnPick ? "pick" : "button") << "\n"
      << "sounds = " << (opts.loadSounds ? "yes" : "no") << "\n"
      << "current = " << now << "\n"
      << "list = " << kind << "\n"
      << "list name = " << kindName << "\n";

    settings.getParentDirectory().createDirectory();
    settings.replaceWithText (t);
}

//==============================================================================
ChordBook::Imported ChordBook::readBackup (const void* data, size_t size, std::vector<Chart>& songs, std::vector<Setlist>& lists, juce::StringArray& folderList)
{
    Imported result;
    juce::MemoryInputStream in (data, size, false);
    juce::ZipFile zip (in);
    const auto* entry = zip.getEntry ("dataFile.txt", true);

    if (entry == nullptr)
    {
        result.error = "That is not a Songbook Pro backup: it has no dataFile.txt inside. Make it in Songbook Pro with Settings, Backup & Sync, Backup Library.";
        return result;
    }

    std::unique_ptr<juce::InputStream> stream (zip.createStreamForEntry (*entry));
    const auto text = stream != nullptr ? stream->readEntireStreamAsString() : juce::String();
    const int brace = text.indexOfChar ('{');
    const auto json = brace >= 0 ? juce::JSON::parse (text.substring (brace)) : juce::var();

    if (! json.isObject() || ! json["songs"].isArray())
    {
        result.error = "The backup's song list could not be read. It may be from a version of Songbook Pro this build does not know.";
        return result;
    }

    std::map<int, juce::String> folderOf, idOf;

    if (const auto* fs = json["folders"].getArray())
        for (const auto& f : *fs)
            if (! (bool) f["Deleted"] && f["Name"].toString().trim().isNotEmpty())
            {
                const auto name = f["Name"].toString().trim().removeCharacters (";{}");
                folderOf[(int) f["Id"]] = name;
                folderList.addIfNotAlreadyThere (name, true);
            }

    juce::StringArray taken;

    for (const auto& s : *json["songs"].getArray())
    {
        if ((bool) s["Deleted"])
        {
            ++result.skipped;
            continue;
        }

        Chart c;
        c.title = s["name"].toString().trim();
        c.artist = s["author"].toString().trim();

        if ((int) s["type"] != 1 || c.title.isEmpty())
        {
            ++result.skipped;
            result.notes.add ("Skipped (not a text song): " + (c.title.isEmpty() ? juce::String ("a song with no name") : c.title));
            continue;
        }

        if (s["key"].isInt() || s["key"].isDouble())
            c.key = chords::keyName ((int) s["key"], false, false);

        c.transpose = ((((int) s["KeyShift"]) % 12) + 12) % 12;
        c.capo = juce::jlimit (0, 11, (int) s["Capo"]);
        c.seconds = juce::jlimit (0, 3600, (int) s["Duration"]);
        c.tempo = juce::jlimit (0, 400, (int) s["TempoInt"]);

        const double zoom = s["Zoom"].isVoid() ? 1.0 : (double) s["Zoom"];
        c.zoom = juce::jlimit (50, 300, juce::roundToInt ((zoom > 0.1 ? zoom : 1.0) * 100.0));

        // "MIDI on load": the program change Songbook Pro sent to the RC-600 (C0 to CF, then the number, counted from 0)
        if (s["midiOnLoad"].isString())
        {
            juce::MemoryOutputStream bytes;

            if (juce::Base64::convertFromBase64 (bytes, s["midiOnLoad"].toString()))
            {
                const auto* b = static_cast<const juce::uint8*> (bytes.getData());

                for (size_t i = 0; i + 1 < bytes.getDataSize(); ++i)
                    if ((b[i] & 0xf0) == 0xc0 && b[i + 1] < 128)
                    {
                        c.program = b[i + 1] + 1;
                        break;
                    }
            }
        }

        if (const auto ids = juce::JSON::parse (s["_folders"].toString()); ids.isArray())
            for (const auto& id : *ids.getArray())
                if (const auto found = folderOf.find ((int) id); found != folderOf.end())
                    c.folders.addIfNotAlreadyThere (found->second, true);

        juce::String body;

        for (const auto& note : juce::StringArray::fromLines (s["NotesText"].toString()))
            if (note.trim().isNotEmpty())
                body << "{comment: " << note.trim().replaceCharacters ("{}", "()") << "}\n";

        body << s["content"].toString().replace ("\r\n", "\n").replaceCharacter ('\r', '\n');
        c.body = Chart::fromText (body).body;      // a {title} or {key} line inside the words is left out: the details above are the song's

        // two songs of one name in the backup: the second is "(2)"
        auto id = c.wantedId();

        for (int n = 2; taken.contains (id, true); ++n)
            id = c.wantedId() + " (" + juce::String (n) + ")";

        taken.add (id);
        c.id = id;
        idOf[(int) s["Id"]] = id;
        songs.push_back (std::move (c));
    }

    juce::StringArray setNames;

    if (const auto* ss = json["sets"].getArray())
        for (const auto& s : *ss)
        {
            const auto details = s["details"];

            if ((bool) details["Deleted"] || ! s["contents"].isArray())
                continue;

            Setlist list;
            list.date = details["date"].toString().substring (0, 10);

            if (! (list.date.length() == 10 && list.date.containsOnly ("0123456789-")))
                list.date.clear();

            list.name = legalName (details["name"].toString());

            if (list.name.isEmpty())
                list.name = list.date.isNotEmpty() ? "Setlist " + list.date : juce::String ("Setlist");

            const auto base = list.name;

            for (int n = 2; setNames.contains (list.name, true); ++n)
                list.name = base + " (" + juce::String (n) + ")";

            setNames.add (list.name);

            struct Row { int order; juce::String id; int transpose, capo; };
            std::vector<Row> rows;

            // Each entry has its own key shift ("keyOfset", Songbook Pro's spelling) and capo: kept only where they
            // are not the song's own, so a later change to the song still reaches the gigs that never changed it.
            for (const auto& item : *s["contents"].getArray())
                if (! (bool) item["Deleted"])
                    if (const auto found = idOf.find ((int) item["SongId"]); found != idOf.end())
                    {
                        Row row { (int) item["Order"], found->second, -1, -1 };

                        for (const auto& song : songs)
                            if (song.id == row.id)
                            {
                                const bool hasShift = item["keyOfset"].isInt() || item["keyOfset"].isDouble();
                                const bool hasCapo = item["Capo"].isInt() || item["Capo"].isDouble();
                                const int shift = ((((int) item["keyOfset"]) % 12) + 12) % 12;
                                const int capo = juce::jlimit (0, 11, (int) item["Capo"]);

                                if (hasShift && shift != song.transpose)    row.transpose = shift;
                                if (hasCapo && capo != song.capo)           row.capo = capo;
                                break;
                            }

                        rows.push_back (std::move (row));
                    }

            std::stable_sort (rows.begin(), rows.end(), [] (const auto& a, const auto& b) { return a.order < b.order; });

            for (const auto& r : rows)
            {
                list.ids.add (r.id);
                list.setKeyAt (list.ids.size() - 1, r.transpose, r.capo);
            }

            lists.push_back (std::move (list));
        }

    return result;
}

ChordBook::Imported ChordBook::importBackup (const void* data, size_t size, bool replace)
{
    std::vector<Chart> songs;
    std::vector<Setlist> lists;
    juce::StringArray newFolders;
    auto result = readBackup (data, size, songs, lists, newFolders);

    if (result.error.isNotEmpty())
    {
        lastImport = result.error;
        return result;
    }

    for (const auto& f : newFolders)
        if (! folderNames.contains (f, true))
        {
            folderNames.add (f);
            ++result.folders;
        }

    writeFolders();

    for (auto& c : songs)
    {
        Chart old;

        if (read (c.id, old))
        {
            if (! replace || old.toText() == c.toText())
            {
                ++result.same;
                continue;
            }

            // the rig's own link to its sounds is kept when the backup has none
            if (c.song.isEmpty())
                c.song = old.song;

            if (c.program == 0)
                c.program = old.program;

            ++result.replaced;
        }
        else
            ++result.added;

        if (! writeChart (c))
            result.notes.add ("Could not write: " + c.id);
    }

    for (const auto& s : lists)
    {
        if (setFile (s.name).existsAsFile() && ! replace)
            continue;

        writeSet (s);
        ++result.sets;
    }

    scan();
    readFolders();
    readSets();
    lastImport = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M") + "  " + result.summary();
    changed (true);
    return result;
}

juce::String ChordBook::takeUpload (int part, int of, const juce::String& base64, bool replace, Imported& result, bool& finished)
{
    finished = false;

    if (of < 1 || of > 4000 || part < 0 || part >= of)
        return "The file did not arrive whole. Try again.";

    if (part == 0)
    {
        upload.reset();
        uploadNext = 0;
    }

    if (part != uploadNext)
    {
        upload.reset();
        uploadNext = 0;
        return "The file's pieces arrived out of order. Try again.";
    }

    juce::MemoryOutputStream bytes;

    if (! juce::Base64::convertFromBase64 (bytes, base64))
        return "A piece of the file could not be read. Try again.";

    upload.append (bytes.getData(), bytes.getDataSize());
    ++uploadNext;

    if (upload.getSize() > (size_t) 64 * 1024 * 1024)
    {
        upload.reset();
        uploadNext = 0;
        return "That file is too big to be a songbook backup (over 64 MB). Make the backup without backing tracks.";
    }

    if (part == of - 1)
    {
        result = importBackup (upload.getData(), upload.getSize(), replace);
        upload.reset();
        uploadNext = 0;
        finished = true;
        return result.error;
    }

    return {};
}

//==============================================================================
bool ChordBook::webAddressAllowed (const juce::String& addressIn)
{
    const auto address = addressIn.trim();

    if (! address.startsWith ("https://") || address.length() > 400 || address.containsAnyOf (" \t\r\n\"'<>\\`$;|&{}"))
        return false;

    const auto host = address.substring (8).upToFirstOccurrenceOf ("/", false, false).toLowerCase();
    return host == "ultimate-guitar.com" || host.endsWith (".ultimate-guitar.com");
}

juce::var ChordBook::storeOf (const juce::String& html)
{
    // The site keeps a page's data as JSON in one attribute of one element.
    const int store = html.indexOf ("js-store");
    const int start = store >= 0 ? html.indexOf (store, "data-content=\"") : -1;

    if (start < 0)
        return {};

    const int from = start + 14;
    const int to = html.indexOfChar (from, '"');

    if (to <= from)
        return {};

    const auto raw = html.substring (from, to).replace ("&quot;", "\"").replace ("&#039;", "'").replace ("&#39;", "'")
                         .replace ("&lt;", "<").replace ("&gt;", ">").replace ("&amp;", "&");
    return juce::JSON::parse (raw)["store"]["page"]["data"];
}

bool ChordBook::resultsFromSearchPage (const juce::String& html, std::vector<WebResult>& results, juce::String& error)
{
    results.clear();
    const auto data = storeOf (html);
    const auto* rows = data["results"].getArray();

    if (rows == nullptr)
    {
        error = "The site's search could not be read. Search on your phone, then paste the song's address here, or copy its words and use Paste.";
        return false;
    }

    for (const auto& r : *rows)
    {
        WebResult w;
        w.address = r["tab_url"].toString();

        if (r["type"].toString() != "Chords" || ! webAddressAllowed (w.address))
            continue;

        w.title = r["song_name"].toString().trim();
        w.artist = r["artist_name"].toString().trim();
        w.version = (int) r["version"];
        w.votes = (int) r["votes"];
        w.rating = (double) r["rating"];
        results.push_back (std::move (w));
    }

    // the most trusted first: by votes within a title and artist would hide a good second song, so simply stars times votes
    std::stable_sort (results.begin(), results.end(), [] (const WebResult& a, const WebResult& b) { return a.rating * std::log (2.0 + a.votes) > b.rating * std::log (2.0 + b.votes); });

    if (results.size() > 40)
        results.resize (40);

    return true;
}

bool ChordBook::chartFromWebPage (const juce::String& html, Chart& c, juce::String& error)
{
    static const char* const noSong = "The page did not hold a song this build can read. Open the song on your phone or laptop, copy its words and chords, and use Paste instead.";
    const auto data = storeOf (html);
    const auto tab = data["tab"];
    const auto view = data["tab_view"];
    auto content = view["wiki_tab"]["content"].toString();

    if (content.trim().isEmpty())
    {
        error = noSong;
        return false;
    }

    c = {};
    c.title = tab["song_name"].toString().trim();
    c.artist = tab["artist_name"].toString().trim();
    c.capo = juce::jlimit (0, 11, (int) view["meta"]["capo"]);

    // The site writes the chords as the shapes played with the capo on, and its key is the key the song SOUNDS in
    // (seen on the real site, 19 Dec 2026: key F#m, capo 2, chords in E minor shapes). Here a chart's key is the key
    // its chords are written in, so the site's key is moved down by the capo; transpose = capo then makes the sounding
    // key the site's own and the shapes come out as the site wrote them.
    const auto sounds = tab["tonality_name"].toString().trim();
    c.key = chords::keyNumber (sounds) >= 0 ? chords::transposeKey (sounds, -c.capo) : juce::String();
    c.transpose = c.capo;

    if (c.title.isEmpty())
        c.title = "Imported song";

    c.body = Chart::fromText (bodyFromSiteText (content)).body;
    return true;
}

juce::String ChordBook::bodyFromSiteText (const juce::String& content)
{
    // The site marks every chord ([ch]G[/ch]) and wraps lines that belong together in [tab] ... [/tab]: a line of
    // chords with its line of words, or a riff written as tablature with whatever is written round it.
    const auto lines = juce::StringArray::fromLines (content.replace ("\r\n", "\n").replace ("[syllable]", "").replace ("[/syllable]", ""));
    const auto untabbed = [] (const juce::String& l) { return l.replace ("[tab]", "").replace ("[/tab]", ""); };
    const auto bare = [&untabbed] (const juce::String& l) { return untabbed (l).replace ("[ch]", "").replace ("[/ch]", "").trimEnd(); };

    // which lines are inside a block that holds tablature: those keep their columns, every one of them
    std::vector<bool> inRiff ((size_t) lines.size(), false);

    for (int i = 0, start = -1; i < lines.size(); ++i)
    {
        if (lines[i].contains ("[tab]"))
            start = i;

        if (start >= 0 && lines[i].contains ("[/tab]"))
        {
            bool riff = false;

            for (int k = start; k <= i; ++k)
                riff = riff || chords::isTabLine (bare (lines[k]));

            for (int k = start; riff && k <= i; ++k)
                inRiff[(size_t) k] = true;

            start = -1;
        }
    }

    juce::StringArray out;
    bool open = false;

    for (int i = 0; i < lines.size(); ++i)
    {
        const auto plain = bare (lines[i]);

        if (inRiff[(size_t) i])
        {
            if (headingOf (plain).isNotEmpty())
            {
                if (open)   out.add ("{eot}");
                open = false;
                out.add (plain);
            }
            else
            {
                if (! open) out.add ("{sot}");
                open = true;
                out.add (plain);
            }

            if (open && (i + 1 >= lines.size() || ! inRiff[(size_t) (i + 1)] || lines[i].contains ("[/tab]")))
            {
                out.add ("{eot}");
                open = false;
            }

            continue;
        }

        // A line of notes with no chord on it, over a line of words ("Riff 1          Riff 1" above the words): the
        // site marks nothing in it, so its columns tell. Told from words by a wide gap in it (or one note set in far),
        // and only with a line of words straight under it; it goes into those words as [*notes], as below.
        const auto noteLineOverWords = [&]
        {
            if (lines[i].contains ("[ch]") || i + 1 >= lines.size() || inRiff[(size_t) (i + 1)] || lines[i + 1].contains ("[ch]"))
                return false;

            const auto next = bare (lines[i + 1]);

            if (plain.trim().isEmpty() || plain.containsAnyOf ("[]{}") || headingOf (plain).isNotEmpty() || chords::isChordLine (plain)
                || chords::isTabLine (plain) || chords::isShapeLine (plain)
                || next.trim().isEmpty() || next.containsAnyOf ("[]{}") || headingOf (next).isNotEmpty() || chords::isTabLine (next))
                return false;

            juce::StringArray tokens;
            tokens.addTokens (plain, " \t", {});
            tokens.removeEmptyStrings();

            if (tokens.size() > 8)
                return false;

            const auto text = plain.replace ("\t", "    ");
            const int lead = text.length() - text.trimStart().length();
            const auto inner = text.trimStart();
            int run = 0, widest = 0;

            for (int k = 0; k < inner.length(); ++k)
            {
                run = inner[k] == ' ' ? run + 1 : 0;
                widest = juce::jmax (widest, run);
            }

            return widest >= 3 || (lead >= 4 && tokens.size() <= 3);
        };

        if ((! lines[i].contains ("[ch]") && ! noteLineOverWords()) || chords::isChordLine (plain) || chords::isShapeLine (plain))
        {
            out.add (plain);
            continue;
        }

        // Chords the site marked, with something else among them ("A7  B7     Riff 1 x2"), or notes alone over words.
        // The marks say which are the chords, so the line is written the ChordPro way, into the words under it:
        // [A7] and [*Riff 1 x2].
        struct Item { int column; juce::String text; };
        std::vector<Item> items;
        const auto marked = untabbed (lines[i]);
        juce::String note;
        int column = 0, noteAt = 0, gap = 2;

        const auto endNote = [&]
        {
            if (note.containsAnyOf ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"))
                items.push_back ({ noteAt, "[*" + note.removeCharacters ("[]{}").trim() + "]" });

            note.clear();
        };

        for (int at = 0; at < marked.length();)
        {
            if (marked.substring (at, at + 4) == "[ch]")
            {
                const int close = marked.indexOf (at, "[/ch]");
                const auto chord = (close < 0 ? marked.substring (at + 4) : marked.substring (at + 4, close)).removeCharacters ("[]{}").trim();
                endNote();

                if (chord.isNotEmpty())
                    items.push_back ({ column, "[" + chord + "]" });

                column += chord.length();
                at = close < 0 ? marked.length() : close + 5;
                gap = 0;
                continue;
            }

            const auto ch = marked[at++];

            if (ch == ' ' || ch == '\t')
            {
                if (++gap >= 2)
                    endNote();          // words a single space apart are one note
                else if (note.isNotEmpty())
                    note << ' ';
            }
            else
            {
                if (note.isEmpty())
                    noteAt = column;

                note << ch;
                gap = 0;
            }

            ++column;
        }

        endNote();
        juce::String words;

        if (i + 1 < lines.size() && ! inRiff[(size_t) (i + 1)] && ! lines[i + 1].contains ("[ch]"))
        {
            const auto next = bare (lines[i + 1]);

            if (next.trim().isNotEmpty() && headingOf (next).isEmpty() && ! chords::isTabLine (next) && ! next.containsChar ('['))
            {
                words = next;
                ++i;
            }
        }

        std::sort (items.begin(), items.end(), [] (const Item& a, const Item& b) { return a.column < b.column; });

        if (! items.empty() && words.length() < items.back().column)
            words = words.paddedRight (' ', items.back().column);

        for (auto it = items.rbegin(); it != items.rend(); ++it)
            words = words.substring (0, it->column) + it->text + words.substring (it->column);

        out.add (words.trimEnd());
    }

    return out.joinIntoString ("\n");
}

void ChordBook::finishFetch (const juce::String& page, const juce::String& errorIn)
{
    fetchBusy = false;
    juce::String error = errorIn;
    Chart c;

    if (error.isEmpty() && chartFromWebPage (page, c, error))
    {
        if (kind == "folder" && kindName.isNotEmpty())
            c.folders.add (kindName);

        waiting = c;
        waitingSet = true;
        fetchLine = "Fetched " + c.title + (c.artist.isNotEmpty() ? " by " + c.artist : juce::String()) + ": keep it or discard it.";
        changed (false);
        return;
    }

    fetchLine = "Not imported: " + error;
    changed (false);
}

juce::String ChordBook::keepWaiting()
{
    if (! waitingSet)
        return "There is no fetched song waiting.";

    Chart c = waiting;
    const auto error = save (c);

    if (error.isNotEmpty())
        return error;

    waitingSet = false;
    waiting = {};
    fetchLine = "Added " + c.title + (c.artist.isNotEmpty() ? " by " + c.artist : juce::String()) + ".";
    pick (c.id, "an import from the web");
    return {};
}

void ChordBook::dropWaiting()
{
    if (! waitingSet)
        return;

    fetchLine = "Not kept: " + waiting.title + ".";
    waitingSet = false;
    waiting = {};
    changed (false);
}

void ChordBook::finishSearch (const juce::String& words, const juce::String& page, const juce::String& errorIn)
{
    fetchBusy = false;
    juce::String error = errorIn;
    foundFor = words;
    found.clear();

    if (error.isEmpty() && resultsFromSearchPage (page, found, error))
        fetchLine = found.empty() ? "No chord versions found for \"" + words + "\"." : juce::String ((int) found.size()) + " versions found for \"" + words + "\".";
    else
        fetchLine = "Search failed: " + error;

    changed (false);
}

void ChordBook::fetchPage (const juce::String& address, std::function<void (const juce::String&, const juce::String&)> done)
{
    if (webFetch != nullptr)        // the self-test's stand-in for the web
    {
        juce::String error;
        const auto page = webFetch (address, error);
        done (page, error);
        return;
    }

    std::thread ([address, token = alive, done = std::move (done)]
    {
        // curl, started the way that does not disturb the sound (Launch.h). The address was checked by the caller and
        // is one word after "--", so nothing in it can be read as an option, and no shell sees it.
        const auto ran = launch::run ({ "curl", "-sSL", "--compressed", "--max-time", "20",
                                        "-A", "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36",
                                        "-H", "Accept: text/html", "--", address }, 30000, {}, webPageLimit);

        juce::String error;

        if (! ran.started)              error = "this computer has no curl program to fetch web pages with.";
        else if (! ran.finished)        error = "the site did not answer in time. Is the rig on the home Wi-Fi, or the phone plugged in with USB tethering on?";
        else if (ran.exitCode != 0)     error = "the page could not be fetched (is the rig on the home Wi-Fi, or the phone plugged in with USB tethering on?). " + ran.said.trim().substring (0, 160);

        juce::MessageManager::callAsync ([token, done, page = ran.said, error]
        {
            if (token->load())
                done (page, error);
        });
    }).detach();
}

juce::String ChordBook::fetchFromWeb (const juce::String& addressIn)
{
    const auto address = addressIn.trim();

    if (! webAddressAllowed (address))
        return "Paste the song's address from ultimate-guitar.com (it starts with https://). For any other site, copy the words and chords and use Paste.";

    if (fetchBusy.exchange (true))
        return "The last search or song is still being fetched. Wait for it.";

    // A song still waiting from an earlier fetch is let go now, not when this one comes back: the page opens its look as
    // soon as a song is waiting, and it must never open the earlier one in place of the one just asked for (24 Dec 2026).
    waitingSet = false;
    waiting = {};
    fetchLine = "Fetching the song...";
    fetchPage (address, [this] (const juce::String& page, const juce::String& error) { finishFetch (page, error); });
    return {};
}

juce::String ChordBook::searchWeb (const juce::String& wordsIn)
{
    const auto words = wordsIn.trim().substring (0, 80);

    if (words.length() < 2)
        return "Type a song's name to search for.";

    if (fetchBusy.exchange (true))
        return "The last search or song is still being fetched. Wait for it.";

    fetchLine = "Searching...";
    const auto address = "https://www.ultimate-guitar.com/search.php?search_type=title&value=" + juce::URL::addEscapeChars (words, true);
    fetchPage (address, [this, words] (const juce::String& page, const juce::String& error) { finishSearch (words, page, error); });
    return {};
}

//==============================================================================
juce::String ChordBook::reportText() const
{
    juce::String t;
    t << "SONGBOOK (words and chords inside the rig, docs/songbook.md): " << numCharts() << " songs, " << folderNames.size() << " folders, "
      << (int) sets.size() << " setlists.\n";
    t << "  Open: " << (now.isEmpty() ? juce::String ("no song") : now) << "; list: "
      << (kind == "all" ? juce::String ("all songs") : kind + " " + kindName) << " (" << listIds().size() << " songs)\n";
    t << "  Auto scroll: waits " << opts.pause << " s, a song with no time of its own takes " << chords::clockText (opts.usual)
      << ", starts " << (opts.startOnPick ? "by itself when a song is picked" : "by its button") << (scrollOn ? "; running now" : "") << "\n";
    t << "  Picking a song " << (opts.loadSounds ? "loads its sounds and looper layout" : "does not load sounds") << "\n";
    t << "  Pages turned by the PAGE switch since the start: " << pagesDownCount << " down, " << pagesUpCount << " up\n";

    if (lastImport.isNotEmpty())    t << "  Last backup import: " << lastImport << "\n";
    if (fetchLine.isNotEmpty())     t << "  Last web import: " << fetchLine << "\n";

    return t;
}

} // namespace gigrig
