#include "SoundcheckDeck.h"

#include <cmath>

namespace gigrig
{

SoundcheckDeck::SoundcheckDeck (Soundcheck& c, Starter s) : check (c), starter (std::move (s)) {}

int SoundcheckDeck::markerAt (double seconds) const
{
    int at = 0;

    for (int i = 0; i < (int) marks.size(); ++i)
        if (marks[(size_t) i].seconds <= seconds + 0.01)
            at = i;

    return at;
}

double SoundcheckDeck::endOf (int m) const
{
    return m + 1 < (int) marks.size() ? marks[(size_t) (m + 1)].seconds : length;
}

double SoundcheckDeck::positionSeconds() const
{
    if (paused)
        return pausedAt;

    return check.isPlaying() && check.name() == current ? check.positionSeconds() : 0.0;
}

static juce::String songWords (const std::vector<LoopReplay::Marker>& marks, int m)
{
    if (marks.size() <= 1 && marks[0].song.isEmpty())
        return "the start";

    const auto& k = marks[(size_t) m];
    return "song " + juce::String (m + 1) + " of " + juce::String ((int) marks.size()) + (k.song.isNotEmpty() ? " (" + k.song + ")" : juce::String());
}

double SoundcheckDeck::startOf (int m) const
{
    if (m < 0 || m >= (int) marks.size())
        return 0.0;

    double lo, hi;
    startLimits (m, lo, hi);
    const double moved = m < (int) begins.size() ? begins[(size_t) m] : -1.0;
    return moved >= 0.0 ? juce::jlimit (lo, hi, moved) : lo;
}

void SoundcheckDeck::startLimits (int m, double& earliest, double& latest) const
{
    earliest = latest = 0.0;

    if (m < 0 || m >= (int) marks.size())
        return;

    earliest = marks[(size_t) m].seconds;
    const double end = m + 1 < (int) marks.size() ? marks[(size_t) (m + 1)].seconds : length > 0.0 ? juce::jmax (earliest, length) : 1.0e12;      // (the length is known once it has played)
    latest = juce::jmax (earliest, end - 1.0);

    // Never past the song's first looper press (a quarter of a second of room before it).
    if (tape.found && tape.rate > 0.0)
        for (const auto& s : tape.steps)
        {
            const double at = (double) s.at / tape.rate;

            if (s.what == LoopReplay::What::pedal && at >= earliest && at < end)
                latest = juce::jmin (latest, juce::jmax (earliest, at - 0.25));
        }
}

void SoundcheckDeck::readStarts()
{
    begins.assign (marks.size(), -1.0);

    for (const auto& line : juce::StringArray::fromLines (folder.getChildFile (startsFile).loadFileAsString()))
    {
        if (! line.containsChar ('=') || line.trimStart().startsWithChar ('#'))
            continue;

        const double opened = line.upToFirstOccurrenceOf ("=", false, false).trim().getDoubleValue();
        const double start = line.fromFirstOccurrenceOf ("=", false, false).trim().getDoubleValue();

        for (size_t i = 0; i < marks.size(); ++i)
            if (std::abs (marks[i].seconds - opened) < 0.05)
                begins[i] = start;
    }
}

void SoundcheckDeck::writeStarts() const
{
    juce::String text ("# Where each song starts when this recording is played back (seconds). The time before the = is where the song was opened.\n");
    bool any = false;

    for (size_t i = 0; i < marks.size() && i < begins.size(); ++i)
        if (begins[i] >= 0.0)
        {
            text << juce::String (marks[i].seconds, 3) << " = " << juce::String (begins[i], 3) << "\n";
            any = true;
        }

    const auto file = folder.getChildFile (startsFile);

    if (any)                file.replaceWithText (text);
    else if (file.exists()) file.deleteFile();
}

juce::String SoundcheckDeck::setStart (int m, double seconds)
{
    if (current.isEmpty() || m < 0 || m >= (int) marks.size())
        return "There is no song " + juce::String (m + 1) + " in this recording.";

    double lo, hi;
    startLimits (m, lo, hi);
    begins.resize (marks.size(), -1.0);
    const double to = juce::jlimit (lo, hi, seconds);
    begins[(size_t) m] = to - lo < 0.05 ? -1.0 : to;
    writeStarts();
    words = seconds > hi + 0.05 ? "The start can not go past this song's first looper press."
          : begins[(size_t) m] < 0.0 ? "The start is where the song was opened."
                                     : "The start is " + juce::String (to - lo, 1) + " s after the song was opened.";
    return {};
}

juce::String SoundcheckDeck::resetStart (int m)
{
    return setStart (m, -1.0);
}

juce::String SoundcheckDeck::listenAt (double seconds)
{
    if (current.isEmpty() || (! paused && ! check.isPlaying()))
        return "No soundcheck is playing.";

    if (const auto error = startAt (juce::jlimit (0.0, juce::jmax (0.0, length - 0.5), seconds), true); error.isNotEmpty())
        return error;

    words = "Listening from here with the loops left out. Go back to the song's start for the loops.";
    return {};
}

juce::String SoundcheckDeck::startAt (double seconds, bool listen)
{
    if (current.isEmpty())
        return "No soundcheck is playing.";

    if (const auto error = listen ? (listener != nullptr ? listener (current, seconds) : starter (current, false, false, seconds))
                                  : starter (current, round, withLoops, seconds); error.isNotEmpty())
        return error;

    listening = listen;
    paused = false;
    length = check.lengthSeconds();

    // A song noted after the files end (a recording stopped as a song was loaded) is no place to go.
    while (marks.size() > 1 && marks.back().seconds >= length - 0.5)
        marks.pop_back();

    if (repeat)
        armRepeat();

    ++jumps;
    return {};
}

juce::String SoundcheckDeck::play (const juce::String& name, const juce::File& recordingFolder, bool roundAndRound, bool loops)
{
    const auto before = current;
    current = name;
    folder = recordingFolder;
    tape = LoopReplay::read (recordingFolder);
    marks = LoopReplay::markers (tape);
    showNames();
    readStarts();
    round = roundAndRound;
    withLoops = loops;
    repeat = false;
    paused = false;

    if (const auto error = startAt (startOf (0)); error.isNotEmpty())
    {
        current = check.isPlaying() ? before : juce::String();
        return error;
    }

    words = "Playing " + name + " from the start.";
    return {};
}

void SoundcheckDeck::stop()
{
    check.stop();
    paused = false;
    repeat = false;
    listening = false;
    current = {};
    words = "Stopped. The sockets hear what is plugged in again.";
}

juce::String SoundcheckDeck::pause()
{
    if (paused)
        return "It is already paused.";

    if (! check.isPlaying() || current.isEmpty())
        return "No soundcheck is playing.";

    pausedAt = check.positionSeconds();
    check.stop();           // the loops it built go, and the switches go back, as at any stop
    paused = true;
    words = "Paused in " + songWords (marks, markerAt (pausedAt)) + ". The sockets hear what is plugged in until Play.";
    return {};
}

juce::String SoundcheckDeck::resume()
{
    if (! paused)
        return check.isPlaying() ? "It is already playing." : "No soundcheck is paused.";

    const int m = markerAt (pausedAt);
    const double songStart = juce::jmin (startOf (m), pausedAt);

    if (listening)      // the listening cursor picks up where it was, still without the loops
    {
        if (const auto error = startAt (pausedAt, true); error.isNotEmpty())
            return error;

        words = "Listening on from where it was paused, with the loops left out.";
        return {};
    }

    const bool again = withLoops && LoopReplay::loopsBuiltBetween (tape, marks[(size_t) m].seconds, pausedAt);

    if (const auto error = startAt (again ? songStart : pausedAt); error.isNotEmpty())
        return error;

    words = again ? "Playing " + songWords (marks, m) + " from its start, so its loops are built again."
                  : "Playing on from where it was paused.";
    return {};
}

juce::String SoundcheckDeck::jumpTo (int m)
{
    if (current.isEmpty() || (! paused && ! check.isPlaying()))
        return "No soundcheck is playing.";

    if (m < 0 || m >= (int) marks.size())
        return "There is no song " + juce::String (m + 1) + " in this recording.";

    if (const auto error = startAt (startOf (m)); error.isNotEmpty())
        return error;

    words = "Playing " + songWords (marks, m) + ".";
    return {};
}

juce::String SoundcheckDeck::next()
{
    if (current.isEmpty() || (! paused && ! check.isPlaying()))
        return "No soundcheck is playing.";

    const int m = markerAt (positionSeconds());

    if (m + 1 < (int) marks.size())
        return jumpTo (m + 1);

    if (round)
        return jumpTo (0);

    return "This is the last song of the recording.";
}

juce::String SoundcheckDeck::previous()
{
    if (current.isEmpty() || (! paused && ! check.isPlaying()))
        return "No soundcheck is playing.";

    const double pos = positionSeconds();
    const int m = markerAt (pos);
    return jumpTo (m > 0 && ! listening && pos - startOf (m) < 3.0 ? m - 1 : m);
}

void SoundcheckDeck::armRepeat()
{
    const auto pass = check.passFrames();
    const auto played = check.playedNow();

    if (! check.isPlaying() || pass <= 0 || played < 0 || length <= 0.0)
        return;

    repeatMarker = markerAt (check.positionSeconds());
    const double framesPerSecond = (double) pass / length;
    const auto end = juce::jmin (pass, (juce::int64) std::llround (endOf (repeatMarker) * framesPerSecond));
    check.setStopAt ((played / pass) * pass + end);
}

void SoundcheckDeck::setRepeat (bool on)
{
    repeat = on;
    repeats = 0;

    if (on)
        armRepeat();
    else
        check.setStopAt (-1);

    words = on ? "Repeat: " + songWords (marks, juce::jmax (0, markerAt (positionSeconds()))) + " starts again at its end." : "Repeat off: it plays on into the next song.";
}

void SoundcheckDeck::tick()
{
    // Started some other way (the laptop's Recordings tab): the controls take it over.
    if (check.isPlaying() && check.name() != current)
    {
        const auto f = folderFor != nullptr ? folderFor (check.name()) : folder.getParentDirectory().getChildFile (check.name());
        current = check.name();
        folder = f;
        tape = LoopReplay::read (f);
        marks = LoopReplay::markers (tape);
        showNames();
        round = check.isLooping();
        withLoops = true;
        paused = repeat = false;
        length = check.lengthSeconds();
        return;
    }

    if (current.isEmpty() || paused)
        return;

    // Stopped some other way, or a recording played once came to its end.
    if (! check.isPlaying())
    {
        current = {};
        repeat = false;
        return;
    }

    if (repeat && check.reachedStop() && repeatMarker >= 0 && repeatMarker < (int) marks.size())
    {
        const int keep = repeats + 1;

        if (startAt (startOf (repeatMarker)).isEmpty())
            repeats = keep;
    }
}

juce::String SoundcheckDeck::reportText() const
{
    juce::String t = "Soundcheck controls: ";

    if (current.isEmpty())
        return t + "nothing in hand. " + (words.isNotEmpty() ? "Last: " + words : juce::String()) + "\n";

    t << current << ", " << (paused ? "paused" : "playing") << " at " << juce::String (positionSeconds(), 1) << " s in "
      << songWords (marks, markerAt (positionSeconds())) << ". " << (int) marks.size() << (marks.size() == 1 ? " song" : " songs") << " marked";

    if (repeat)
        t << ", Repeat on (" << repeats << " times round so far)";

    t << ", " << jumps << " starts by the controls. Last: " << words << "\n";
    return t;
}

void SoundcheckDeck::showNames()
{
    if (shownName == nullptr)
        return;

    for (auto& m : marks)
        if (m.song.isNotEmpty() && ! m.book)
            if (const auto shown = shownName (m.song); shown.isNotEmpty())
                m.song = shown;
}

} // namespace gigrig
