#include "MixMoves.h"
#include <algorithm>

namespace gigrig
{

MixMoves::MixMoves()                { startTimerHz (30); }
MixMoves::~MixMoves()               { stopTimer(); save(); }

std::vector<MixMoves::Move> MixMoves::read (const juce::File& recordingFolder)
{
    std::vector<Move> found;

    for (const auto& line : juce::StringArray::fromLines (recordingFolder.getChildFile (fileName).loadFileAsString()))
    {
        const auto text = line.trim();

        if (text.isEmpty() || text.startsWithChar ('#') || ! text.containsChar ('='))
            continue;

        const auto left = text.upToLastOccurrenceOf ("=", false, false).trim();
        Move m;
        m.at = left.upToFirstOccurrenceOf (" ", false, false).getDoubleValue();
        m.control = left.fromFirstOccurrenceOf (" ", false, false).trim();
        m.value = text.fromLastOccurrenceOf ("=", false, false).trim().getFloatValue();

        if (m.control.isNotEmpty() && m.at >= 0.0)
            found.push_back (m);
    }

    std::stable_sort (found.begin(), found.end(), [] (const Move& a, const Move& b) { return a.at < b.at; });
    return found;
}

void MixMoves::open (const juce::File& recordingFolder)
{
    save();
    folder = recordingFolder;
    moves = folder == juce::File() ? std::vector<Move>() : read (folder);
    before.clear();
    touched.clear();
    undoable = snapped = dirty = false;
    wasPlaying = wasWriting = false;
}

void MixMoves::save()
{
    if (! dirty || folder == juce::File())
        return;

    dirty = false;
    const auto file = folder.getChildFile (fileName);

    if (moves.empty())
    {
        file.deleteFile();
        return;
    }

    juce::String text;
    text << "# Fader and send moves made while this recording was recorded again (the Remix window). Seconds, the control, its value.\n";

    for (const auto& m : moves)
        text << juce::String (m.at, 3) << " " << m.control << " = " << juce::String (m.value, 2) << "\n";

    file.replaceWithText (text);
}

void MixMoves::put (const Move& m)
{
    if (apply == nullptr)
        return;

    applying = true;
    apply (m.control, m.value);
    applying = false;
    ++made;
}

void MixMoves::beginPass (double at, bool writing)
{
    ++pass;
    passStart = last = at;
    touched.clear();
    snapped = false;

    if (! (writing || on))
        return;

    // Every remembered control stands where its last move before this point left it.
    std::vector<const Move*> standing;

    for (const auto& m : moves)
    {
        if (m.at > at)
            break;

        const auto it = std::find_if (standing.begin(), standing.end(), [&] (const Move* s) { return s->control == m.control; });

        if (it != standing.end()) *it = &m;
        else                      standing.push_back (&m);
    }

    for (const auto* m : standing)
        put (*m);
}

void MixMoves::poll()
{
    if (now == nullptr)
        return;

    const auto n = now();

    if (n.folder != folder)
        open (n.folder);

    if (folder == juce::File())
    {
        on = false;
        return;
    }

    if (! n.playing)
    {
        if (wasPlaying)
            save();

        wasPlaying = wasWriting = false;
        return;
    }

    // A pass begins at every start or jump (the soundcheck counts them), at Rec, and when a recording that plays round and
    // round comes back to its start.
    if (! wasPlaying || n.writing != wasWriting || n.start != startSeen || n.seconds < last - 0.05)
    {
        if (wasWriting && ! n.writing)
            save();

        beginPass (n.seconds, n.writing);
    }

    wasPlaying = true;
    wasWriting = n.writing;
    startSeen = n.start;

    if (n.writing || on)
    {
        // The moves this pass has reached: made again, or forgotten where the pass has touched their control.
        std::vector<Move> due;
        bool dropped = false;

        for (auto& m : moves)
            if (m.at > last && m.at <= n.seconds && m.pass != pass)
            {
                if (touched.count (m.control) > 0)  { m.pass = -1; dropped = true; }
                else                                due.push_back (m);
            }

        if (dropped)
        {
            moves.erase (std::remove_if (moves.begin(), moves.end(), [] (const Move& m) { return m.pass == -1; }), moves.end());
            dirty = true;
        }

        for (const auto& m : due)
            put (m);
    }

    last = n.seconds;
}

void MixMoves::note (const juce::String& control, float was, float is)
{
    if (applying || ! wasPlaying || ! wasWriting || folder == juce::File() || control.isEmpty())
        return;

    if (! snapped)
    {
        before = moves;
        snapped = undoable = true;
    }

    const double at = juce::jmax (passStart, last);

    if (touched.insert (control).second)
    {
        // The pass's from here on: its older moves up to this point go, and what it was holds from the pass's start.
        moves.erase (std::remove_if (moves.begin(), moves.end(), [&] (const Move& m) { return m.control == control && m.pass != pass && m.at >= passStart && m.at <= at; }), moves.end());
        moves.push_back ({ passStart, control, was, pass });
    }

    // A fader being dragged sends many orders: one move every 30 ms is plenty.
    const auto recent = std::find_if (moves.rbegin(), moves.rend(), [&] (const Move& m) { return m.control == control && m.pass == pass; });

    if (recent != moves.rend() && recent->at > passStart && at - recent->at < 0.03)
        recent->value = is;
    else
        moves.push_back ({ at, control, is, pass });

    std::stable_sort (moves.begin(), moves.end(), [] (const Move& a, const Move& b) { return a.at < b.at; });
    dirty = true;
}

juce::String MixMoves::undo()
{
    if (! undoable)
        return "There is no pass to take back.";

    if (wasWriting)
        return "A recording is running. Stop it first.";

    moves = before;
    before.clear();
    undoable = snapped = false;
    touched.clear();
    dirty = true;
    save();
    return {};
}

juce::String MixMoves::clear()
{
    if (wasWriting)
        return "A recording is running. Stop it first.";

    before = moves;
    undoable = ! moves.empty();
    snapped = false;
    moves.clear();
    touched.clear();
    dirty = true;
    save();
    return {};
}

juce::String MixMoves::reportText() const
{
    juce::String t;
    t << "Remix moves: " << (folder == juce::File() ? juce::String ("no soundcheck in hand") : juce::String (count()) + " remembered for this recording")
      << (on ? ", made again while it plays" : "") << ", " << made << " made again since the start\n";
    return t;
}

} // namespace gigrig
