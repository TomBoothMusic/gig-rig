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

juce::String SoundcheckDeck::startAt (double seconds)
{
    if (current.isEmpty())
        return "No soundcheck is playing.";

    if (const auto error = starter (current, round, withLoops, seconds); error.isNotEmpty())
        return error;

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
    round = roundAndRound;
    withLoops = loops;
    repeat = false;
    paused = false;

    if (const auto error = startAt (0.0); error.isNotEmpty())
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
    const double songStart = marks[(size_t) m].seconds;
    const bool again = withLoops && LoopReplay::loopsBuiltBetween (tape, songStart, pausedAt);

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

    if (const auto error = startAt (marks[(size_t) m].seconds); error.isNotEmpty())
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
    return jumpTo (m > 0 && pos - marks[(size_t) m].seconds < 3.0 ? m - 1 : m);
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

        if (startAt (marks[(size_t) repeatMarker].seconds).isEmpty())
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
