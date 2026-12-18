#include "BoardKnobs.h"

#include <cmath>

namespace gigrig
{

juce::String BoardKnobs::knob (const KnobEvent& event, double nowMs)
{
    if (event.enc < 0 || event.enc >= RigLock::numEncoders)
        return {};

    auto& lock = engine.rigLock();
    constexpr int venue = 4, adjust = 5, muteInputs = 1, record_ = 2, song = 3;
    const bool inPair = event.enc == RigLock::comboFirst || event.enc == RigLock::comboSecond;

    switch (event.kind)
    {
        case KnobEvent::Kind::down:
            lock.encoder (event.enc, true, nowMs);      // a press is the lock's to watch; the job waits for the push (the release)
            return {};

        case KnobEvent::Kind::up:
            lastUpTaken[(size_t) event.enc] = lock.encoder (event.enc, false, nowMs);
            return {};

        case KnobEvent::Kind::turn:
            lock.otherControl (nowMs);

            if (! lock.admit())
                return "turned away: the controls are locked";

            if (event.enc == venue)
                return engine.venueKnob().turn (event.clicks, nowMs);

            if (event.enc == adjust)
            {
                if (onAdjust != nullptr)
                    onAdjust (event.clicks, false);

                return "turns what is picked on the board's screen";
            }

            if (event.enc == song)
                return songTurn (event.clicks, nowMs);

            return level (event.enc, event.clicks);       // ENC 1 to 3: the FOH fader, monitor 1, monitor 2

        case KnobEvent::Kind::push:
            // The pair's release told the lock first: if the lock took it (the combination, or locked), it is not a push.
            if (inPair ? lastUpTaken[(size_t) event.enc] : ! lock.admit())
                return lock.isLocked() ? "turned away: the controls are locked" : juce::String();

            if (event.enc == venue)
                return engine.venueKnob().push (nowMs);

            if (event.enc == adjust)
            {
                if (onAdjust != nullptr)
                    onAdjust (0, true);

                return "fine and coarse steps swapped on the board's screen";
            }

            if (event.enc == song)
                return songPush (nowMs);

            return mute (event.enc);

        case KnobEvent::Kind::hold:
            // The pair have no hold of their own: held together they are the lock, and the lock times that itself.
            if (inPair)
                return {};

            if (! lock.admit())
                return "turned away: the controls are locked";

            if (event.enc == venue)
                return engine.venueKnob().hold (nowMs);

            // ENC 2 held: Mute inputs for a set break, and held again to bring them back (Tom, 5 Dec 2026).
            if (event.enc == muteInputs)
            {
                auto& mixer = engine.mixer();
                if (! mixer.isOn())
                    return "Mute inputs needs the mixer on";

                mixer.setInputsMuted (! mixer.inputsMuted());
                return mixer.inputsMuted() ? "inputs muted for a break" : "inputs live again";
            }

            if (event.enc == record_)
                return record();

            if (event.enc == song)
                return songHold();

            return {};
    }

    return {};
}

// ENC 1 is the FOH fader (Tom, 10 Dec 2026: the fader and above all the mute over everything that goes to the audience, so a
// speaker he has forgotten never plays in a set break; until that day it was the main output). ENC 2 and 3 are the two monitors,
// outputs 1 and 2 of the mixer, or (Tom, 11 Dec 2026) the in-ears of that monitor when it is set so: Mixer::knobOutput.
static juce::String outputWord (int output)
{
    return output == 0 ? juce::String ("FOH")
                       : isEarsOutput (output) ? "IEM " + juce::String (output - firstEarsOutput + 1) : "Mon " + juce::String (output);
}

static juce::String fohWords (float db, bool muted)
{
    return "FOH " + (db <= mixOffDb ? juce::String ("off") : (db > 0.0f ? "+" : "") + juce::String (juce::roundToInt (db)) + " dB") + (muted ? " (MUTED)" : "");
}

static juce::String levelWords (const MixOutputSetup& out, int output)
{
    const auto db = out.levelDb <= mixOffDb ? juce::String ("off")
                                            : (out.levelDb > 0.0f ? "+" : "") + juce::String (juce::roundToInt (out.levelDb)) + " dB";
    return outputWord (output) + " " + db + (out.mute ? " (MUTED)" : "");
}

juce::String BoardKnobs::level (int output, int clicks)
{
    auto& mixer = engine.mixer();
    if (! mixer.isOn())
        return outputWord (output) + " needs the mixer on";

    if (output == 0)
    {
        const float was = mixer.fohDb();
        const float start = was < levelFloorDb ? levelFloorDb - levelStepDb : was;
        const float next = std::round (start + levelStepDb * (float) clicks);
        mixer.setFoh (next < levelFloorDb ? mixOffDb : juce::jmin (levelTopDb, next));
        return fohWords (mixer.fohDb(), mixer.fohMuted());
    }

    output = mixer.knobOutput (output);
    auto out = mixer.setup().output[(size_t) output];
    // From off, the first click up starts at the floor; below the floor is off.
    const float from = out.levelDb < levelFloorDb ? levelFloorDb - levelStepDb : out.levelDb;
    const float to = std::round (from + levelStepDb * (float) clicks);
    out.levelDb = to < levelFloorDb ? mixOffDb : juce::jmin (levelTopDb, to);
    mixer.setOutput (output, out);
    return levelWords (out, output);
}

juce::String BoardKnobs::mute (int output)
{
    auto& mixer = engine.mixer();
    if (! mixer.isOn())
        return outputWord (output) + " needs the mixer on";

    if (output == 0)
    {
        mixer.setFohMute (! mixer.fohMuted());
        return mixer.fohMuted() ? juce::String ("FOH MUTED") : fohWords (mixer.fohDb(), false);
    }

    output = mixer.knobOutput (output);
    auto out = mixer.setup().output[(size_t) output];
    out.mute = ! out.mute;
    mixer.setOutput (output, out);
    return out.mute ? outputWord (output) + " MUTED" : levelWords (out, output);
}

juce::String BoardKnobs::record()
{
    auto& mixer = engine.mixer();

    if (mixer.recorder().isRecording())
    {
        mixer.stopRecording();
        return "Recording stopped: " + juce::String (mixer.recorder().fileNames().size()) + " files saved";
    }

    if (const auto error = mixer.startRecording (Mixer::recordingFolder()); error.isNotEmpty())
        return error;

    return "RECORDING " + juce::String (mixer.recorder().fileNames().size()) + " files";
}

juce::String BoardKnobs::songTurn (int clicks, double nowMs)
{
    // A harmony switch held: the knob is the harmony's key (Tom, 17 Dec 2026), and the song list is left alone.
    if (const auto key = engine.effects().turnHeldHarmonyKey (clicks); key.isNotEmpty())
        return key;

    // The songbook in charge: the knob walks the list that is open on the Book screen.
    if (chords != nullptr && chordsInCharge != nullptr && chordsInCharge())
    {
        const auto ids = chords->listIds();

        if (ids.isEmpty())
            return "The songbook's open list has no songs";

        int at = ids.indexOf (browsedChart);

        if (at < 0 || nowMs - browsedAtMs > songBrowseMs)
            at = juce::jmax (0, ids.indexOf (chords->current()));

        at = juce::jlimit (0, ids.size() - 1, at + clicks);
        browsedChart = ids[at];
        browsedAtMs = nowMs;
        browsed = -1;
        return "Song: " + chords->titleOf (browsedChart) + (browsedChart == chords->current() ? " (open)" : " (push to open)");
    }

    browsedChart.clear();

    if (songs == nullptr || songs->numEntries() == 0)
        return "There are no songs to browse";

    const int n = songs->numEntries();
    if (browsed < 0 || browsed >= n || nowMs - browsedAtMs > songBrowseMs)
        browsed = juce::jlimit (0, n - 1, songs->currentIndex());

    browsed = juce::jlimit (0, n - 1, browsed + clicks);
    browsedAtMs = nowMs;
    return "Song: " + songs->entry (browsed).shown() + (browsed == songs->currentIndex() ? " (loaded)" : " (push to load)");
}

juce::String BoardKnobs::songPush (double nowMs)
{
    if (browsedChart.isNotEmpty() && chords != nullptr)
    {
        const auto id = browsedChart;
        const bool fresh = nowMs - browsedAtMs <= songBrowseMs;
        browsedChart.clear();

        if (! fresh)
            return "Turn to pick a song, then push to load it";

        if (const auto why = chords->pick (id, "the SONG knob"); why.isNotEmpty())
            return why;

        return "Song: " + chords->titleOf (id);
    }

    if (songs == nullptr || browsed < 0 || browsed >= songs->numEntries() || nowMs - browsedAtMs > songBrowseMs)
    {
        browsed = -1;
        return "Turn to pick a song, then push to load it";
    }

    const int index = browsed;
    browsed = -1;
    songs->choose (index, "the SONG knob");
    return songs->waitingIndex() == index ? "Next song: " + songs->entry (index).shown() + " (when the longest loop ends)"
                                          : "Song loaded: " + songs->entry (index).shown();
}

juce::String BoardKnobs::songHold()
{
    if (songs == nullptr || songs->currentIndex() < 0 || songs->currentIndex() >= songs->numEntries())
        return "No song is loaded";

    browsed = -1;
    songs->applySounds ("the SONG knob was held");
    return "Sounds set afresh: " + songs->currentEntry().shown();
}

void BoardKnobs::otherSwitch (double nowMs)
{
    auto& lock = engine.rigLock();
    lock.otherControl (nowMs);

    if (lock.admit())
        engine.breakMusic().startedPlaying (BreakMusic::Started::footswitch);
}

} // namespace gigrig
