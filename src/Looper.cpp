#include "RtWatch.h"
#include "Looper.h"

#include <cmath>
#include <cstring>
#include <limits>

namespace gigrig
{

namespace
{
    constexpr juce::int64 never = std::numeric_limits<juce::int64>::max() / 4;
    // How much of an old overdub is folded into its loop per block. It only has to stay ahead of the new overdub's
    // writing, which moves one block a block, so this is still hundreds of times faster than it needs to be. It was
    // 65536 until 17 Dec 2026: measured, that was a quarter to a third of a 64-sample block at 96 kHz for every block of
    // the fold (memory traffic, not sums), on every overdub after a track's first, which is a spike exactly when Tom is
    // building a song. A quarter of it, on only the lanes in use, is a few hundredths of a block.
    constexpr juce::int64 foldPerBlock = 16384;

    juce::int64 wrap (juce::int64 value, juce::int64 length) noexcept
    {
        const auto r = value % length;
        return r < 0 ? r + length : r;
    }

    bool isRecordingState (TrackState s) noexcept
    {
        return s == TrackState::armed || s == TrackState::recording || s == TrackState::closing;
    }

    juce::String trackLabel (int track)     { return "T" + juce::String (track + 1); }
}

//==============================================================================
juce::String loopSourceName (int source)
{
    static const char* const names[numLoopSources] = { "vocal", "acoustic", "stomp", "bass", "electric" };
    return source >= 0 && source < numLoopSources ? names[source] : "";
}

juce::String describeRcInputs (int rcMask)
{
    if ((rcMask & 63) == 63)
        return "every input";

    juce::StringArray parts;

    if ((rcMask & rcInst1L) != 0)   parts.add ("acoustic");
    if ((rcMask & rcInst1R) != 0)   parts.add ("stomp");
    if ((rcMask & rcInst2L) != 0)   parts.add ("bass");
    if ((rcMask & rcInst2R) != 0)   parts.add ("electric");
    if ((rcMask & rcMic1) != 0)     parts.add ("vocal");
    if ((rcMask & rcMic2) != 0)     parts.add ("mic 2");
    if ((rcMask & rcRhythm) != 0)   parts.add ("rhythm");

    for (int k = 0; k < numLoopSocketBits; ++k)
        if ((rcMask & rcSocketBit (k)) != 0)
            parts.add ("socket " + juce::String (k + 1));

    return parts.isEmpty() ? "nothing" : parts.joinIntoString (" + ");
}

SwitchFunction decodeRcFunction (int code) noexcept
{
    using A = LoopAction;
    SwitchFunction f;
    f.rcCode = code;

    if (code <= 0)
        return f;

    if (code <= 182)
    {
        const bool current = code >= 157;
        const auto index = current ? code - 157 : (code - 1) % 26;
        f.track = current ? -1 : (code - 1) / 26;

        switch (index)
        {
            case 0:  f.push = A::recPlay; break;                                                    // REC/PLAY1
            case 1:  f.push = A::recPlay;  f.hold = A::undoRedo; break;                             // REC/PLAY2
            case 2:  f.push = A::recPlay;  f.hold = A::undoRedo;    f.click = A::stop; break;       // REC/PLAY3
            case 3:  f.push = A::recPlay;  f.hold = A::undoOrClear; f.click = A::stop; break;       // REC/PLAY4
            case 5:  f.push = A::playStop; f.hold = A::undoRedo; break;                             // PLAY/STOP1
            case 6:  f.push = A::playStop; f.hold = A::undoOrClear; break;                          // PLAY/STOP2
            case 7:  f.push = A::stop; break;                                                       // STOP1
            case 8:  f.push = A::stop; break;                                                       // STOP2 (double-press: tap tempo, not copied yet)
            case 9:  f.push = A::stop;     f.hold = A::clear; break;                                // STOP3
            case 10: f.push = A::stop;     f.hold = A::clear; break;                                // STOP4
            case 11: f.push = A::stop;     f.click = A::clear; break;                               // STOP5
            case 12: f.push = A::clear; break;                                                      // CLEAR
            case 14: f.push = A::undoRedo; break;                                                   // UNDO/REDO
            default: f.push = A::unsupported; break;
        }

        return f;
    }

    if (code >= 217 && code <= 222)
    {
        f.track = code - 217;       // TRK1 to TRK6 PLAY/STOP, from the list after the effect functions
        f.push = A::playStop;
        return f;
    }

    f.track = -2;

    switch (code)
    {
        case 186: f.push = A::allStartStop; break;
        case 187: f.push = A::allStartStop; f.hold = A::allClear; break;
        case 188: f.push = A::allStartStop; f.click = A::allClear; break;
        case 189: f.push = A::allClear; break;
        case 193: f.push = A::bankToggle; break;
        case 194: f.push = A::bankToggle; break;
        default:  f.push = A::unsupported; break;
    }

    return f;
}

juce::String describeFunction (const SwitchFunction& f)
{
    const auto who = f.track >= 0 ? trackLabel (f.track) + " " : f.track == -1 ? juce::String ("Current ") : juce::String();

    switch (f.push)
    {
        case LoopAction::none:          return "-";
        case LoopAction::recPlay:       return who + "rec/play";
        case LoopAction::playStop:      return who + "play/stop";
        case LoopAction::stop:          return who + "stop";
        case LoopAction::clear:         return who + "clear";
        case LoopAction::undoRedo:
        case LoopAction::undoOrClear:   return f.track == -1 ? juce::String ("Undo/redo") : who + "undo";
        case LoopAction::allStartStop:  return "All start/stop";
        case LoopAction::allClear:      return "All clear";
        case LoopAction::bankToggle:    return "Bank";
        case LoopAction::unsupported:   break;
    }

    if (f.rcCode >= 195 && f.rcCode <= 209)     return "Effect (later)";
    if (f.rcCode == 210 || f.rcCode == 211)     return "Song up/down (later)";
    if (f.rcCode >= 190 && f.rcCode <= 192)     return "Tempo (later)";

    return "RC-600 function " + juce::String (f.rcCode) + " (not copied yet)";
}

juce::String describeFunctionFully (const SwitchFunction& f)
{
    const auto extra = [] (LoopAction a) -> juce::String
    {
        switch (a)
        {
            case LoopAction::undoRedo:      return "undo, then redo";
            case LoopAction::undoOrClear:   return "undo, or clear if the track was stopped";
            case LoopAction::stop:          return "stop";
            case LoopAction::clear:         return "clear";
            case LoopAction::allClear:      return "clear every track";
            case LoopAction::none: case LoopAction::recPlay: case LoopAction::playStop: case LoopAction::allStartStop:
            case LoopAction::bankToggle: case LoopAction::unsupported: break;
        }

        return {};
    };

    auto text = describeFunction (f);

    if (extra (f.hold).isNotEmpty())    text << ". Hold: " << extra (f.hold);
    if (extra (f.click).isNotEmpty())   text << ". Double-press: " << extra (f.click);

    return text;
}

LoopAssign decodeRcAssign (int rcSource, int rcTarget) noexcept
{
    LoopAssign a;
    a.rcSource = rcSource;
    a.rcTarget = rcTarget;

    if (rcSource >= 0 && rcSource <= 5)             { a.source = LoopAssign::Source::trackRecDub;   a.sourceTrack = rcSource; }
    else if (rcSource >= 6 && rcSource <= 11)       { a.source = LoopAssign::Source::trackPlayStop; a.sourceTrack = rcSource - 6; }
    else if (rcSource >= 13 && rcSource <= 30)      { a.source = LoopAssign::Source::pedal; a.bank = (rcSource - 13) / 9; a.sw = (rcSource - 13) % 9; }
    else if (rcSource == 42 || rcSource == 43)      { a.source = LoopAssign::Source::pedal; a.bank = -1; a.sw = 9 + (rcSource - 42); }
    // Not the RC-600's: the board's own switches (Pedal.h, 11 to 16), any bank. Saved in song files: only add.
    else if (rcSource >= firstBoardOnlySource && rcSource < firstBoardOnlySource + numPedalSwitches - numRc600Switches)
                                                    { a.source = LoopAssign::Source::pedal; a.bank = -1; a.sw = numRc600Switches + (rcSource - firstBoardOnlySource); }

    const auto kind = [] (int k)
    {
        switch (k)
        {
            case 0:  return LoopAction::recPlay;
            case 1:  return LoopAction::playStop;
            case 2:  return LoopAction::stop;
            case 3:  return LoopAction::clear;
            case 5:  return LoopAction::undoRedo;
            default: return LoopAction::unsupported;
        }
    };

    if (rcTarget >= 0 && rcTarget < 66)             { a.targetTrack = rcTarget / 11; a.action = kind (rcTarget % 11); }
    else if (rcTarget >= 66 && rcTarget < 77)       { a.targetTrack = -1; a.action = kind (rcTarget - 66); }
    else if (rcTarget == 80)                        { a.targetTrack = -2; a.action = LoopAction::allStartStop; }
    else                                            { a.targetTrack = -2; a.action = LoopAction::unsupported; }

    return a;
}

juce::String describeAssign (const LoopAssign& a)
{
    juce::String from;

    switch (a.source)
    {
        case LoopAssign::Source::off:            return {};
        case LoopAssign::Source::pedal:          from = pedalSwitchName (a.sw) + (a.bank >= 0 ? " (bank " + juce::String (a.bank + 1) + ")" : juce::String()); break;
        case LoopAssign::Source::trackRecDub:    from = trackLabel (a.sourceTrack) + " starting to record or overdub"; break;
        case LoopAssign::Source::trackPlayStop:  from = trackLabel (a.sourceTrack) + " starting to play"; break;
    }

    SwitchFunction f;
    f.push = a.action;
    f.track = a.targetTrack;
    f.rcCode = 0;

    if (a.source == LoopAssign::Source::trackPlayStop && a.action == LoopAction::playStop)
        return from + " also starts " + trackLabel (a.targetTrack) + " (recording, if it is empty), and stopping it stops " + trackLabel (a.targetTrack);

    return from + " also does: " + (a.action == LoopAction::unsupported ? "an effect or setting change (RC-600 target " + juce::String (a.rcTarget) + ", not copied yet)"
                                                                         : describeFunction (f));
}

juce::String describeSong (const SongSetup& song)
{
    juce::StringArray lines;

    lines.add (song.title() + (song.rcMemory > 0 ? "  (RC-600 memory " + juce::String (song.rcMemory) + ", saved tempo " + juce::String (song.savedBpm, 1) + ")" : juce::String()));
    lines.add (juce::String ("Order: ") + (song.recThenPlay ? "record, play, overdub" : "record, overdub, play")
                 + (song.quantise ? ". A new track waits for the next bar." : ". A new track starts at once."));

    for (int t = 0; t < numLoopTracks; ++t)
    {
        const auto& tr = song.track[(size_t) t];
        lines.add ("  " + trackLabel (t) + ": " + describeRcInputs (tr.rcInputs).paddedRight (' ', 20)
                     + (tr.bars > 0 ? juce::String (tr.bars) + (tr.bars == 1 ? " bar preset" : " bars preset") : juce::String ("free length"))
                     + (tr.stopMode == StopMode::loopEnd ? ", stops at the end of its loop" : tr.stopMode == StopMode::fade ? ", fades out" : "")
                     + (tr.returnMode == ReturnMode::fromBarLine ? ", comes back from its first bar" : tr.returnMode == ReturnMode::atOnce ? ", comes back from its first note at once" : "")
                     + (tr.level != 100 ? ", level " + juce::String (tr.level) : juce::String()));
    }

    for (int b = 0; b < numLoopBanks; ++b)
    {
        lines.add ("  Bank " + juce::String (b + 1) + ":");

        for (int sw = 0; sw < 9; ++sw)
            lines.add ("    " + pedalSwitchName (sw) + ": " + describeFunctionFully (decodeRcFunction (song.bank[b][sw])));
    }

    juce::StringArray linked;

    for (const auto& a : song.assign)
        if (a.source != LoopAssign::Source::off)
            linked.add ("    " + describeAssign (a));

    if (! linked.isEmpty())
    {
        lines.add ("  Linked actions:");
        lines.addArray (linked);
    }

    return lines.joinIntoString ("\n") + "\n";
}

juce::String trackStateName (TrackState s)
{
    switch (s)
    {
        case TrackState::empty:        return "empty";
        case TrackState::armed:        return "waiting for the bar";
        case TrackState::recording:    return "RECORDING";
        case TrackState::closing:      return "recording to the bar";
        case TrackState::playing:      return "playing";
        case TrackState::overdubbing:  return "OVERDUBBING";
        case TrackState::stopping:     return "stopping";
        case TrackState::stopped:      return "stopped";
    }

    return {};
}

juce::String describeLogEntry (const LoopLogEntry& e, double sampleRate)
{
    using K = LoopLogEntry::Kind;
    const auto seconds = sampleRate > 0.0 ? (double) e.when / sampleRate : 0.0;
    const auto whole = (int) seconds;
    const auto stamp = juce::String (whole / 60) + ":" + juce::String (whole % 60).paddedLeft ('0', 2) + "."
                         + juce::String ((int) ((seconds - whole) * 1000.0)).paddedLeft ('0', 3) + "  ";
    const auto who = e.track >= 0 ? trackLabel (e.track) + " " : juce::String();
    const auto length = [&] { return juce::String (sampleRate > 0.0 ? (double) e.a / sampleRate : 0.0, 3) + " s"; };

    switch (e.kind)
    {
        case K::songLoaded:         return stamp + "Song loaded; every track cleared";
        case K::armed:              return stamp + who + "waiting for the next bar to record";
        case K::recording:          return stamp + who + "recording";
        case K::recordingLate:      return stamp + who + "recording from the bar line: the press came "
                                             + juce::String (sampleRate > 0.0 ? (double) e.a * 1000.0 / sampleRate : 0.0, 0) + " ms after it";
        case K::closePending:       return stamp + who + "will finish recording at " + juce::String (e.b, 0) + (e.b == 1.0 ? " bar" : " bars");
        case K::loopClosed:         return stamp + who + "loop closed: " + length() + " (" + juce::String (e.a) + " samples)"
                                             + (e.b > 0.0 ? ", " + juce::String (e.b, 0) + (e.b == 1.0 ? " bar" : " bars") : juce::String());
        case K::tempoSet:           return stamp + "Tempo set by " + who.trim() + ": " + juce::String (e.b, 1) + " BPM, one bar = " + length();
        case K::playing:            return stamp + who + "playing";
        case K::stopped:            return stamp + who + "stopped";
        case K::stopPending:        return stamp + who + (e.a == 1 ? "fading out" : "will stop at the end of its loop");
        case K::overdub:            return stamp + who + "overdubbing";
        case K::overdubEnd:         return stamp + who + "overdub finished; playing";
        case K::overdubCancelled:   return stamp + who + "overdub taken back (the press turned into a hold or double-press)";
        case K::undo:               return stamp + who + (e.a == 2 ? "undo: the recording is deleted; the track is empty" : e.a == 1 ? "undo: the whole recording is hidden" : "undo: the last overdub is hidden");
        case K::redo:               return stamp + who + (e.a == 1 ? "redo: the recording is back" : "redo: the last overdub is back");
        case K::cleared:            return stamp + who + "cleared";
        case K::allStart:           return stamp + "All start";
        case K::allStop:            return stamp + "All stop";
        case K::bank:               return stamp + "Bank " + juce::String (e.a + 1);
        case K::recordingCancelled: return stamp + who + "recording cancelled";
        case K::recordingTooLong:   return stamp + who + "reached the longest loop this build allows and was closed";
        case K::putBack:            return stamp + who + "loop put back after a crash, stopped: " + length();
        case K::unsupported:        return stamp + "That switch has an RC-600 function this build does not copy yet (number " + juce::String (e.a) + ")";
    }

    return stamp;
}

//==============================================================================
Looper::Looper()
{
    activeSong = shownSong = builtInSong (0);
    rebuildRouting();
}

void Looper::prepare (double sampleRate, double maxLoopSeconds)
{
    const juce::ScopedLock guard (bufferGuard);     // crash recovery's copier is not reading a buffer that is about to move

    rate = sampleRate;
    capacity = (juce::int64) (sampleRate * maxLoopSeconds);

    ringSize = 1;

    while (ringSize < (juce::int64) (sampleRate * 3.5))
        ringSize <<= 1;

    ringMask = ringSize - 1;
    fadeSamples = juce::jmax (1, (int) (sampleRate * 0.005));
    crossfade   = juce::jmax (1, (int) (sampleRate * 0.008));
    startRamp   = juce::jmax (1, (int) (sampleRate * 0.002));
    stopRamp    = juce::jmax (1, (int) (sampleRate * 0.005));

    for (auto& tr : tracks)
    {
        for (size_t l = 0; l < tr.lanes.size(); ++l)
        {
            auto& lane = tr.lanes[l];

            if ((juce::int64) lane.base.size() != capacity)
            {
                lane.base.assign ((size_t) capacity, 0.0f);
                lane.dub.assign ((size_t) capacity, 0.0f);
                tr.wide = 0;        // loops in stereo (setSides): no side lane holds anything
            }

            lane.ring.assign ((size_t) ringSize, 0.0f);
            lane.pre.assign ((size_t) crossfade, 0.0f);
            lane.tail.assign ((size_t) stopRamp, 0.0f);
            if (l < (size_t) maxLoopLanes)
                for (auto& t : lane.layerTail)
                    t.assign ((size_t) stopRamp, 0.0f);
            lane.side = l >= (size_t) maxLoopLanes;
            lane.sideUntil = std::numeric_limits<juce::int64>::min();
            lane.ringZeros = ringSize;
        }

        tr.tailWide = 0;
        for (auto& l : tr.layerOut)   l.fill (-1);      // a stem for every layer (setLayerStems): nothing kept, no output asked for
        for (auto& l : tr.tailOut)    l.fill (-1);
        for (auto& l : tr.kept)       l.fill (nullptr);
        tr.keptSlots = 0;

        // The buffers may just have moved: nothing of what was sounding fades away over them.
        tr.gain = tr.gainTarget = tr.dubGain = 0.0f;
        tr.tailLeft = 0;
    }

    now = 0;
    resetAll (false);

    // What is left in the buffers from before is never played, but an overdub must not start on top of it.
    for (auto& tr : tracks)
        tr.dubDirty = true;

    messageFifo.reset();
    publish();
    publishKept();
}

void Looper::setSong (const SongSetup& s)
{
    const juce::SpinLock::ScopedLockType sl (configLock);
    pendingSong = shownSong = s;
    songPending = true;
    asked.fetch_add (1);
    anyPending.store (true);
}

void Looper::setOptions (const LooperOptions& o)
{
    const juce::SpinLock::ScopedLockType sl (configLock);
    pendingOptions = shownOptions = o;
    optionsPending = true;
    anyPending.store (true);
}

SongSetup Looper::song() const
{
    const juce::SpinLock::ScopedLockType sl (configLock);
    return shownSong;
}

LooperOptions Looper::options() const
{
    const juce::SpinLock::ScopedLockType sl (configLock);
    return shownOptions;
}

void Looper::pedal (const PedalEvent& event)
{
    if (switchedOff.load())
        return;         // the song has the looper off: the switches belong to the effects

    const juce::SpinLock::ScopedLockType sl (producerLock);
    const auto scope = messageFifo.write (1);

    if (scope.blockSize1 > 0)
        messages[(size_t) scope.startIndex1] = { Message::Type::pedal, event };
    else if (scope.blockSize2 > 0)
        messages[(size_t) scope.startIndex2] = { Message::Type::pedal, event };
}

void Looper::clearAll()
{
    const juce::SpinLock::ScopedLockType sl (producerLock);
    const auto scope = messageFifo.write (1);

    if (scope.blockSize1 > 0)
        messages[(size_t) scope.startIndex1] = { Message::Type::clearAll, {} };
    else if (scope.blockSize2 > 0)
        messages[(size_t) scope.startIndex2] = { Message::Type::clearAll, {} };
}

LooperSnapshot Looper::snapshot() const
{
    const juce::SpinLock::ScopedLockType sl (snapshotLock);
    return shared;
}

int Looper::takeLog (LoopLogEntry* entries, int maxEntries)
{
    const auto scope = logFifo.read (juce::jmin (maxEntries, logFifo.getNumReady()));
    int count = 0;

    for (int i = 0; i < scope.blockSize1; ++i)  entries[count++] = logEntries[(size_t) (scope.startIndex1 + i)];
    for (int i = 0; i < scope.blockSize2; ++i)  entries[count++] = logEntries[(size_t) (scope.startIndex2 + i)];

    return count;
}

int Looper::takeSpans (SpanNote* notes, int maxNotes)
{
    const auto scope = spanFifo.read (juce::jmin (maxNotes, spanFifo.getNumReady()));

    for (int i = 0; i < scope.blockSize1; ++i)  notes[i] = spanNotes[(size_t) (scope.startIndex1 + i)];
    for (int i = 0; i < scope.blockSize2; ++i)  notes[scope.blockSize1 + i] = spanNotes[(size_t) (scope.startIndex2 + i)];

    return scope.blockSize1 + scope.blockSize2;
}

void Looper::noteSpan (const Track& tr, int track, bool overdub, juce::int64 from, juce::int64 to, juce::int64 anchor) noexcept
{
    if (spanShift == noSpanClock || tr.length <= 0 || to <= from)
        return;

    const auto scope = spanFifo.write (1);
    auto* n = scope.blockSize1 > 0 ? &spanNotes[(size_t) scope.startIndex1] : scope.blockSize2 > 0 ? &spanNotes[(size_t) scope.startIndex2] : nullptr;

    if (n == nullptr)
        return;

    if (! overdub)
    {
        // A new loop: where it plays from now is its own place, no move (noteMoves).
        playRef[(size_t) track] = origin + tr.phase;
        playRefLength[(size_t) track] = tr.length;
    }

    n->track = track;
    n->overdub = overdub;
    n->moved = false;
    n->before = 0;
    n->from = from + spanShift;
    n->to = to + spanShift;
    n->anchor = anchor + spanShift;
    n->length = tr.length;
    n->bar = bar;           // the looper's bar as it stands (set by the first loop): the screens count a section in bars
    n->sockets = 0;

    for (int l = 0; l < tr.numLanes; ++l)
        n->sockets |= tr.lanes[(size_t) l].inputMask;
}

void Looper::noteMoves() noexcept
{
    // Loop blocks (bug check, 30 Dec 2026): a loop put to play from another place since the last block (loops stopped
    // and started again, a return mode) is noted, so a loop played round later under a section stays in time.
    for (int t = 0; t < numLoopTracks; ++t)
    {
        const auto& tr = tracks[(size_t) t];
        const auto ref = origin + tr.phase;
        const auto before = playRef[(size_t) t];
        const bool moved = tr.length > 0 && playRefLength[(size_t) t] == tr.length && wrap (ref - before, tr.length) != 0;
        playRef[(size_t) t] = ref;
        playRefLength[(size_t) t] = tr.length;

        if (! moved || spanShift == noSpanClock)
            continue;

        const auto scope = spanFifo.write (1);
        auto* n = scope.blockSize1 > 0 ? &spanNotes[(size_t) scope.startIndex1] : scope.blockSize2 > 0 ? &spanNotes[(size_t) scope.startIndex2] : nullptr;

        if (n == nullptr)
            continue;

        *n = {};
        n->track = t;
        n->moved = true;
        n->from = n->to = now + spanShift;
        n->anchor = ref + spanShift;
        n->before = before + spanShift;
        n->length = tr.length;
        n->bar = bar;
    }
}

void Looper::log (LoopLogEntry::Kind kind, int track, juce::int64 a, double b) noexcept
{
    const auto scope = logFifo.write (1);
    const auto index = scope.blockSize1 > 0 ? scope.startIndex1 : scope.blockSize2 > 0 ? scope.startIndex2 : -1;

    if (index >= 0)
        logEntries[(size_t) index] = { kind, track, now, a, b };
}

//==============================================================================
void Looper::rebuildRouting() noexcept
{
    static const int sourceBits[numLoopSources] = { rcMic1, rcInst1L, rcInst1R, rcInst2L, rcInst2R };

    for (int t = 0; t < numLoopTracks; ++t)
    {
        auto& tr = tracks[(size_t) t];
        const auto& setup = activeSong.track[(size_t) t];

        // One lane for each input socket the track listens to, in the order vocal, acoustic,
        // stomp, bass, electric. Sources on the same socket (acoustic and stomp on the CQ) share
        // a lane, and anything past the last lane joins it.
        juce::uint32 laneInputs[maxLoopLanes] = {};
        bool laneIsVocal[maxLoopLanes] = {};
        int lanes = 0;

        const auto addSocket = [&] (int input, bool vocal) noexcept
        {
            const auto bit = 1u << input;
            int lane = -1;

            for (int l = 0; l < lanes; ++l)
                if ((laneInputs[l] & bit) != 0)
                    lane = l;

            if (lane < 0)
                lane = lanes < maxLoopLanes ? lanes++ : maxLoopLanes - 1;

            laneInputs[lane] |= bit;
            laneIsVocal[lane] = laneIsVocal[lane] || vocal;
        };

        for (int s = 0; s < numLoopSources; ++s)
        {
            const auto input = activeOptions.inputFor[(size_t) s];

            if ((setup.rcInputs & sourceBits[s]) == 0 || input < 0 || input >= 32)
                continue;

            addSocket (input, s == (int) LoopSource::vocal);
        }

        // Any other socket by its number (14 Dec 2026), after Tom's own five, so a layout without one is lane for lane as before.
        for (int k = 0; k < numLoopSocketBits; ++k)
            if ((setup.rcInputs & rcSocketBit (k)) != 0)
                addSocket (k, false);

        tr.numLanes = juce::jmax (1, lanes);

        for (int l = 0; l < maxLoopLanes; ++l)
        {
            auto& lane = tr.lanes[(size_t) l];
            lane.inputMask = l < tr.numLanes ? laneInputs[l] : 0u;

            switch (activeOptions.outputMode)
            {
                case 1:  lane.outputMask = laneIsVocal[l] ? 0b00001100u : 0b00110000u; break;
                case 2:  lane.outputMask = 1u << t; break;
                case 3:  lane.outputMask = tr.numLanes > 1 && l == 0 ? 0b00001100u : 0b00110000u; break;
                default: lane.outputMask = 0b00110000u; break;
            }

            // Its side lane (setSides) listens to the same sockets' side signals, and is only ever played to the mixer.
            auto& sideLane = tr.lanes[(size_t) (maxLoopLanes + l)];
            sideLane.inputMask = lane.inputMask;
            sideLane.outputMask = 0u;
        }

        tr.level = (float) juce::jlimit (0, 200, setup.level) * 0.01f;
    }

    for (int b = 0; b < numLoopBanks; ++b)
        for (int sw = 0; sw < 9; ++sw)
            functions[b][sw] = decodeRcFunction (activeSong.bank[b][sw]);
}

void Looper::resetAll (bool logIt) noexcept
{
    for (auto& tr : tracks)
    {
        const auto dirty = tr.dubDirty || tr.hasDub;

        fadeAway (tr);
        forgetLayers (tr);
        tr.state = TrackState::empty;
        tr.length = tr.phase = 0;
        tr.hasBase = tr.baseUndone = tr.hasDub = tr.dubUndone = false;
        tr.dubDirty = dirty;
        tr.gain = tr.gainTarget = tr.dubGain = 0.0f;
        tr.peak = 0.0f;
        tr.recActive = tr.dubActive = tr.tentative = tr.folding = tr.fadingOut = false;
        tr.recEndAt = tr.stopAt = -1;
    }

    for (auto& p : presses)
        p = {};

    running = false;
    origin = now;
    bank = 0;
    currentTrack = 0;
    lastRecTrack = recTrackBefore = -1;
    assignCount = 0;
    bar = 0;

    if (activeOptions.fixedTempo && rate > 0.0 && activeSong.savedBpm > 0.0)
        bar = juce::jmax<juce::int64> (1, juce::roundToInt (rate * 60.0 * activeSong.beatsPerBar / activeSong.savedBpm));

    rebuildRouting();

    if (logIt)
        log (LoopLogEntry::Kind::songLoaded, -1);
}

void Looper::applyPending() noexcept
{
    if (! anyPending.load (std::memory_order_relaxed))
        return;

    const juce::SpinLock::ScopedTryLockType sl (configLock);

    if (! sl.isLocked())
        return;

    const bool newSong = songPending;

    if (optionsPending)
        activeOptions = pendingOptions;

    if (newSong)
    {
        activeSong = pendingSong;
        tap (Timed::Kind::song, 0, nullptr, activeSong.name);
    }

    const auto askedNow = asked.load();

    songPending = optionsPending = false;
    anyPending.store (false);

    bool anything = false;

    for (const auto& tr : tracks)
        anything = anything || tr.hasBase || tr.state != TrackState::empty;

    // A change to how the tempo is found only makes sense on a clean slate.
    if (newSong || ! anything)
        resetAll (newSong);
    else
        rebuildRouting();

    if (newSong)
        taken.store (askedNow);     // crash recovery: the tracks now belong to this song
}

//==============================================================================
bool Looper::isActive (const Track& tr) const noexcept
{
    return tr.state != TrackState::empty && tr.state != TrackState::stopped;
}

juce::int64 Looper::positionOf (const Track& tr, juce::int64 time) const noexcept
{
    return tr.length > 0 ? wrap (time - origin - tr.phase, tr.length) : 0;
}

juce::int64 Looper::nextBar (juce::int64 atOrAfter) const noexcept
{
    if (bar <= 0)
        return atOrAfter;

    const auto into = wrap (atOrAfter - origin, bar);
    return into == 0 ? atOrAfter : atOrAfter + (bar - into);
}

void Looper::setBar (juce::int64 samples) noexcept
{
    bar = samples;
}

void Looper::updateGain (Track& tr) noexcept
{
    const bool sounding = (tr.state == TrackState::playing || tr.state == TrackState::overdubbing || tr.state == TrackState::stopping)
                            && tr.hasBase && ! tr.baseUndone && ! tr.fadingOut;
    tr.gainTarget = sounding ? 1.0f : 0.0f;
}

void Looper::updateTransport() noexcept
{
    bool active = false, anything = false;

    for (const auto& tr : tracks)
    {
        active = active || isActive (tr);
        anything = anything || tr.hasBase || tr.state != TrackState::empty;
    }

    running = active;

    // With every track cleared the next first loop sets a new tempo.
    if (! anything && ! activeOptions.fixedTempo)
        bar = 0;
}

//==============================================================================
void Looper::tap (Timed::Kind kind, int offset, const PedalEvent* event, const char* name) noexcept
{
    if (tapCount >= (int) taps.size())
        return;

    auto& t = taps[(size_t) tapCount++];
    t.kind = kind;
    t.offset = offset;
    t.event = event != nullptr ? *event : PedalEvent();
    std::memset (t.name, 0, sizeof (t.name));

    if (name != nullptr)
        std::memcpy (t.name, name, sizeof (t.name) - 1);
}

void Looper::handle (const Message& m) noexcept
{
    if (m.type == Message::Type::clearAll)
    {
        clearEverything();
        return;
    }

    const auto sw = m.event.sw;

    if (sw < 0 || sw >= numPedalSwitches)
        return;

    runningBefore = running;

    // A switch the effects took (MainComponent): its own looper action stays away, as it always has,
    // but the combo the builder put on it still fires, on the press only.
    if (m.event.linksOnly)
    {
        if (m.event.kind == PedalEvent::Kind::down)
        {
            fireAssigns (LoopAssign::Source::pedal, bank, sw);
            drainAssigns();
            placeReturningTracks();
        }
        return;
    }

    switch (m.event.kind)
    {
        case PedalEvent::Kind::down:  handleDown (sw, m.event.isDouble); break;
        case PedalEvent::Kind::hold:  handleHold (sw); break;
        case PedalEvent::Kind::up:    handleUp (sw); break;
    }

    drainAssigns();
    placeReturningTracks();
}

void Looper::handleDown (int sw, bool isDouble) noexcept
{
    auto& p = presses[(size_t) sw];
    const auto fn = sw < 9 ? functions[bank][sw] : SwitchFunction();
    // Undo/redo acts on the last thing recorded, whichever switch was pressed since.
    const bool isUndo = fn.push == LoopAction::undoRedo || fn.push == LoopAction::undoOrClear;
    const auto track = fn.track != -1 ? fn.track : isUndo && lastRecTrack >= 0 ? lastRecTrack : currentTrack;
    const auto bankBefore = bank;

    p.fn = fn;
    p.track = track;
    p.down = true;
    p.stateBefore = track >= 0 ? tracks[(size_t) track].state : TrackState::empty;

    const bool useClick = isDouble && fn.click != LoopAction::none;
    auto action = useClick ? fn.click : fn.push;

    if (useClick && track >= 0)
    {
        // The first press of the pair already acted. Take back what it should not have done.
        auto& tr = tracks[(size_t) track];

        if (tr.tentative && tr.tentativeSwitch == sw)
        {
            cancelTentative (track, true);
        }
        else if (isRecordingState (tr.state) && tr.recStartedBySwitch == sw && now - tr.recPressedAt < (juce::int64) (rate * 0.6))
        {
            cancelRecording (track, true);
            action = LoopAction::none;
        }
    }

    if (action == LoopAction::unsupported)
        log (LoopLogEntry::Kind::unsupported, -1, fn.rcCode);

    perform (action, track, sw, fn.hold != LoopAction::none || fn.click != LoopAction::none);
    fireAssigns (LoopAssign::Source::pedal, bankBefore, sw);
}

void Looper::handleHold (int sw) noexcept
{
    const auto& p = presses[(size_t) sw];
    const auto track = p.track;

    if (p.fn.hold == LoopAction::none)
        return;

    if (track >= 0 && tracks[(size_t) track].tentative && tracks[(size_t) track].tentativeSwitch == sw)
        cancelTentative (track, false);

    // Held on the very press that started a first recording (or set one waiting for the bar):
    // on the RC-600 a hold undoes the last recording, so the take is thrown away.
    if (track >= 0 && (p.fn.hold == LoopAction::undoRedo || p.fn.hold == LoopAction::undoOrClear))
    {
        auto& tr = tracks[(size_t) track];

        if (p.stateBefore == TrackState::empty && tr.recStartedBySwitch == sw
              && (tr.state == TrackState::armed || tr.state == TrackState::recording))
        {
            cancelRecording (track, true);
            return;
        }
    }

    const auto before = p.stateBefore;
    const bool wasRunning = before == TrackState::playing || before == TrackState::overdubbing || before == TrackState::recording
                              || before == TrackState::closing || before == TrackState::stopping;

    switch (p.fn.hold)
    {
        case LoopAction::undoRedo:
            if (track >= 0 && wasRunning)
                undo (track);
            break;

        case LoopAction::undoOrClear:
            if (track >= 0 && before == TrackState::stopped)
                clearTrack (track, true);
            else if (track >= 0 && wasRunning)
                undo (track);
            break;

        case LoopAction::clear:
            if (track >= 0)
                clearTrack (track, true);
            break;

        case LoopAction::allClear:
            clearEverything();
            break;

        case LoopAction::none: case LoopAction::recPlay: case LoopAction::playStop: case LoopAction::stop:
        case LoopAction::allStartStop: case LoopAction::bankToggle: case LoopAction::unsupported:
            break;
    }
}

void Looper::handleUp (int sw) noexcept
{
    presses[(size_t) sw].down = false;

    for (auto& tr : tracks)
        if (tr.tentative && tr.tentativeSwitch == sw)
            tr.tentativeReleased = true;    // fireTimed() confirms it once the double-press window has passed
}

void Looper::perform (LoopAction action, int track, int sw, bool allowTentative) noexcept
{
    const bool hasTrack = track >= 0 && track < numLoopTracks;

    if (hasTrack && tracks[(size_t) track].tentative && action != LoopAction::none)
        confirmTentative (track);

    switch (action)
    {
        case LoopAction::recPlay:
            if (hasTrack)
            {
                currentTrack = track;
                recPlay (track, sw, allowTentative);
            }
            break;

        case LoopAction::playStop:
            if (hasTrack)
            {
                currentTrack = track;
                auto& tr = tracks[(size_t) track];

                if (isActive (tr))
                    stopTrack (track, false);
                else if (tr.hasBase && ! tr.baseUndone)
                    startPlaying (track);
                else if (tr.state == TrackState::empty)
                    startRecording (track, sw);     // RC-600 rule: play on a track with nothing on it records
            }
            break;

        case LoopAction::stop:
            if (hasTrack)
            {
                currentTrack = track;
                stopTrack (track, false);
            }
            break;

        case LoopAction::clear:
            if (hasTrack)
                clearTrack (track, true);
            break;

        case LoopAction::undoRedo:
        case LoopAction::undoOrClear:
            if (hasTrack)
                undo (track);
            break;

        case LoopAction::allStartStop:  allStartStop(); break;
        case LoopAction::allClear:      clearEverything(); break;

        case LoopAction::bankToggle:
            bank = (bank + 1) % numLoopBanks;
            log (LoopLogEntry::Kind::bank, -1, bank);
            break;

        case LoopAction::none:
        case LoopAction::unsupported:
            break;
    }
}

void Looper::fireAssigns (LoopAssign::Source source, int bankOrZero, int key, int edge) noexcept
{
    for (const auto& a : activeSong.assign)
    {
        if (a.source != source || a.action == LoopAction::none || a.action == LoopAction::unsupported)
            continue;

        const bool match = source == LoopAssign::Source::pedal ? a.sw == key && (a.bank < 0 || a.bank == bankOrZero)
                                                               : a.sourceTrack == key;

        if (match && assignCount < (int) assignQueue.size())
            assignQueue[(size_t) assignCount++] = { a.action, a.targetTrack, edge };
    }
}

void Looper::placeReturningTracks() noexcept
{
    // Runs after a press and its linked actions, so it sees everything the press did (Dreams: switch 4
    // plays track 4 and stops tracks 1, 3, 5 and 6, while a one-bar loop on track 2 plays on).
    // Where a track that was started by this press comes in follows its ReturnMode.
    int started = 0;

    for (const auto& tr : tracks)
    {
        if (isActive (tr) && tr.length <= 0 && bar <= 0)
            return;     // the first loop is still being recorded: leave the count alone

        if (tr.state == TrackState::playing && tr.playStartedAt == now)
            ++started;
    }

    if (started == 0)
        return;

    for (int t = 0; t < numLoopTracks; ++t)
    {
        auto& tr = tracks[(size_t) t];

        if (tr.state != TrackState::playing || tr.playStartedAt != now || tr.length <= 0)
            continue;

        if (! runningBefore)
        {
            // Everything was stopped: one track alone starts from its first note, at once.
            // (All start has already put every track at its start.)
            if (started == 1)
                origin = now - tr.phase;

            return;
        }

        // Something was going until this press (even if the press also stopped it), so the count carries on.
        switch (activeSong.track[(size_t) t].returnMode)
        {
            case ReturnMode::inPlace:
                break;

            case ReturnMode::atOnce:
                tr.phase = wrap (now - origin, tr.length);
                break;

            case ReturnMode::fromBarLine:
                if (bar > 0)
                {
                    const auto into = wrap (now - origin, bar);
                    const auto top = now - into + (into > bar / 2 ? bar : 0);
                    tr.phase = wrap (top - origin, tr.length);
                }
                break;
        }
    }
}

void Looper::drainAssigns() noexcept
{
    if (drainingAssigns)
        return;

    drainingAssigns = true;

    // Linked actions can set off more linked actions; the queue's size is the limit.
    for (int i = 0; i < assignCount; ++i)
    {
        const auto item = assignQueue[(size_t) i];
        const bool isUndo = item.action == LoopAction::undoRedo || item.action == LoopAction::undoOrClear;
        const auto track = item.track != -1 ? item.track : isUndo && lastRecTrack >= 0 ? lastRecTrack : currentTrack;

        if (item.edge != 0 && item.action == LoopAction::playStop && track >= 0 && track < numLoopTracks)
        {
            // One track following another (Throw Your Arms: track 3 records each time track 1 plays).
            auto& tr = tracks[(size_t) track];

            if (item.edge == 1)
            {
                if (tr.state == TrackState::empty)
                    startRecording (track, -1);
                else if (tr.state == TrackState::stopped && tr.hasBase && ! tr.baseUndone)
                    startPlaying (track);
            }
            else if (isRecordingState (tr.state))
            {
                cancelRecording (track, true);
            }
            else if (isActive (tr))
            {
                stopTrack (track, false);
            }

            continue;
        }

        if (item.edge == 2)
            continue;

        perform (item.action, track, -1, false);
    }

    assignCount = 0;
    drainingAssigns = false;
}

//==============================================================================
void Looper::recPlay (int track, int sw, bool allowTentative) noexcept
{
    auto& tr = tracks[(size_t) track];
    const auto next = activeSong.recThenPlay ? TrackState::playing : TrackState::overdubbing;

    switch (tr.state)
    {
        case TrackState::empty:
            startRecording (track, sw);
            break;

        case TrackState::armed:
            cancelRecording (track, true);
            break;

        case TrackState::recording:
        case TrackState::closing:
            pressToClose (track, next);
            break;

        case TrackState::playing:
            if (! tr.hasBase || tr.baseUndone)
            {
                startRecording (track, sw);
            }
            else if (allowTentative)
            {
                // Sound like an overdub and look like one, but write nothing until the foot
                // has shown it is not the start of a hold or a double-press.
                tr.tentative = true;
                tr.tentativeReleased = false;
                tr.tentativeSwitch = sw;
                tr.tentativeAt = now;
                tr.state = TrackState::overdubbing;
                recTrackBefore = lastRecTrack;
                lastRecTrack = track;
                log (LoopLogEntry::Kind::overdub, track);
            }
            else
            {
                beginOverdub (track, now);
                log (LoopLogEntry::Kind::overdub, track);
            }
            break;

        case TrackState::overdubbing:
            endOverdub (track);
            break;

        case TrackState::stopping:
            tr.stopAt = -1;
            tr.fadingOut = false;
            tr.state = TrackState::playing;
            tr.gainUp = 1.0f / (float) startRamp;
            updateGain (tr);
            log (LoopLogEntry::Kind::playing, track);
            break;

        case TrackState::stopped:
            if (! tr.hasBase || tr.baseUndone)
                startRecording (track, sw);
            else
                startPlaying (track);
            break;
    }
}

void Looper::startRecording (int track, int sw) noexcept
{
    auto& tr = tracks[(size_t) track];
    const auto& setup = activeSong.track[(size_t) track];

    finishOtherRecordings (track);
    lastRecTrack = track;

    juce::int64 lateBy = 0;

    fadeAway (tr);
    forgetLayers (tr);
    tr.dubDirty = tr.dubDirty || tr.hasDub;
    tr.length = tr.phase = 0;
    tr.hasBase = tr.baseUndone = tr.hasDub = tr.dubUndone = false;
    tr.dubActive = tr.tentative = tr.folding = tr.fadingOut = false;
    tr.gain = tr.gainTarget = tr.dubGain = 0.0f;
    tr.stopAt = -1;

    tr.recLead = 0;

    if (! running)
    {
        // Start a little before the press, so a note struck together with the switch keeps its attack.
        tr.recLead = juce::jlimit<juce::int64> (0, ringSize / 4, (juce::int64) (rate * activeOptions.firstLoopLeadMs * 0.001));
        origin = now - tr.recLead;
        running = true;
        tr.recStart = origin;
    }
    else
    {
        tr.recStart = bar > 0 && activeSong.quantise ? nextBar (now) : now;

        if (tr.recStart > now)
        {
            // A foot that lands just after the bar line meant the bar line. The input ring still
            // holds what was played since, so the loop starts there, not a whole bar later.
            const auto into  = wrap (now - origin, bar);
            const auto grace = juce::jmin ((juce::int64) ((double) bar * activeOptions.lateStartBeats / juce::jmax (1, activeSong.beatsPerBar)), bar / 4, ringSize / 4);

            if (into > 0 && into <= grace)
            {
                tr.recStart = now - into;
                lateBy = into;
            }
        }
    }

    tr.recActive = true;
    tr.wide = 0;                // a new loop: what its side lanes hold is found as it is written (runWriters)
    tr.rawOk = rawPass;         // raw layers (setRawInputs): from its first sample on, its side lanes hold the raw sockets
    tr.sideStale = false;
    tr.preCaptured = false;
    tr.recLength = 0;
    tr.recWrittenTo = juce::jmin (now, tr.recStart);
    tr.recPressedAt = now;
    tr.recComp = juce::jmin (compensation.load (std::memory_order_relaxed), (int) (ringSize / 4));
    tr.recStartedBySwitch = sw;
    tr.afterClose = activeSong.recThenPlay ? TrackState::playing : TrackState::overdubbing;

    if (bar > 0 && setup.bars > 0 && setup.bars * bar <= capacity)
    {
        tr.recEndAt = tr.recStart + setup.bars * bar;
        tr.recForcedEnd = false;
    }
    else
    {
        tr.recEndAt = tr.recStart + capacity;
        tr.recForcedEnd = true;
    }

    if (tr.recStart > now)
    {
        tr.state = TrackState::armed;
        log (LoopLogEntry::Kind::armed, track);
    }
    else
    {
        tr.state = TrackState::recording;
        log (lateBy > 0 ? LoopLogEntry::Kind::recordingLate : LoopLogEntry::Kind::recording, track, lateBy);
        fireAssigns (LoopAssign::Source::trackRecDub, 0, track);
    }
}

void Looper::finishOtherRecordings (int track) noexcept
{
    // One recording at a time, as on the RC-600: starting to record a track finishes whatever
    // else was being recorded or overdubbed, and that goes straight to playing.
    for (int o = 0; o < numLoopTracks; ++o)
    {
        if (o == track)
            continue;

        switch (tracks[(size_t) o].state)
        {
            case TrackState::armed:        cancelRecording (o, true); break;

            case TrackState::recording:
                if (tracks[(size_t) o].recPressedAt == now)
                    cancelRecording (o, true);      // started by this very press: nothing to keep
                else
                    pressToClose (o, TrackState::playing);
                break;

            case TrackState::overdubbing:  endOverdub (o); break;

            case TrackState::empty: case TrackState::closing: case TrackState::playing:
            case TrackState::stopping: case TrackState::stopped:
                break;
        }
    }
}

void Looper::pressToClose (int track, TrackState next) noexcept
{
    auto& tr = tracks[(size_t) track];
    tr.afterClose = next;

    if (tr.state == TrackState::closing)
        return;

    if (tr.state == TrackState::armed)
    {
        cancelRecording (track, true);
        return;
    }

    // The first loop is as long as press to press; the lead-in before the first press is not added.
    const auto elapsed = now - tr.recStart - (bar <= 0 ? tr.recLead : 0);

    if (! tr.recForcedEnd)
    {
        // A preset number of bars: the track closes itself; the press only says what happens next.
        tr.state = TrackState::closing;
        log (LoopLogEntry::Kind::closePending, track, 0, (double) (tr.recEndAt - tr.recStart) / (double) bar);
        return;
    }

    if (bar <= 0)
    {
        // The first loop: its length, divided by its bars, is the length of a bar from now on.
        const auto& setup = activeSong.track[(size_t) track];
        juce::int64 bars = setup.bars;

        if (elapsed < (juce::int64) (rate * 0.25))
        {
            cancelRecording (track, true);
            return;
        }

        if (bars <= 0 && (activeSong.rcMemory > 0 || activeSong.tempoGuide) && activeSong.savedBpm > 0.0)
        {
            // The song's saved tempo is the guide: the loop is however many bars bring it closest.
            const auto barsAtSaved = (double) elapsed * activeSong.savedBpm / (activeSong.beatsPerBar * 60.0 * rate);
            bars = juce::jlimit<juce::int64> (1, 64, (juce::int64) std::llround (barsAtSaved));
        }
        else if (bars <= 0)
        {
            bars = 1;
            const auto tempoFor = [&] (juce::int64 n) { return (double) n * activeSong.beatsPerBar * 60.0 * rate / (double) elapsed; };

            while (bars < 64 && tempoFor (bars) < activeOptions.tempoLow)
                bars *= 2;
        }

        const auto oneBar = elapsed / bars;

        if (oneBar < 64)
        {
            cancelRecording (track, true);
            return;
        }

        setBar (oneBar);
        log (LoopLogEntry::Kind::tempoSet, track, oneBar, activeSong.beatsPerBar * 60.0 * rate / (double) oneBar);
        closeRecording (track, bars * oneBar);
        return;
    }

    auto bars = juce::jmax<juce::int64> (1, (elapsed + bar / 2) / bar);

    while (bars > 0 && bars * bar > capacity)
        --bars;

    if (bars <= 0)
    {
        cancelRecording (track, true);
        return;
    }

    const auto target = bars * bar;

    if (target <= elapsed)
    {
        closeRecording (track, target);     // pressed a little late: the loop ends on the bar just gone
    }
    else
    {
        tr.recEndAt = tr.recStart + target; // pressed a little early: keep recording to the bar
        tr.recForcedEnd = false;
        tr.state = TrackState::closing;
        log (LoopLogEntry::Kind::closePending, track, 0, (double) bars);
    }
}

void Looper::closeRecording (int track, juce::int64 length) noexcept
{
    auto& tr = tracks[(size_t) track];

    tr.length = tr.recLength = length;
    tr.hasBase = true;
    forgetLayers (tr);
    tr.layers = 1;
    tr.baseUndone = tr.hasDub = tr.dubUndone = false;
    tr.dubGain = 0.0f;
    tr.phase = wrap (tr.recStart - origin, length);
    tr.recEndAt = -1;

    log (LoopLogEntry::Kind::loopClosed, track, length, bar > 0 ? (double) length / (double) bar : 0.0);
    noteSpan (tr, track, false, tr.recStart + tr.recComp, tr.recStart + tr.recComp + length, tr.recStart + tr.recComp);    // loop blocks

    const auto next = tr.afterClose;
    tr.state = next == TrackState::stopped ? TrackState::stopped : TrackState::playing;
    tr.gainUp = 1.0f / (float) startRamp;
    tr.gainDown = 1.0f / (float) stopRamp;
    updateGain (tr);

    if (next == TrackState::stopped)
        log (LoopLogEntry::Kind::stopped, track);
    else
        log (LoopLogEntry::Kind::playing, track);

    fireAssigns (LoopAssign::Source::trackPlayStop, 0, track, next == TrackState::stopped ? 2 : 1);

    if (next == TrackState::overdubbing)
    {
        beginOverdub (track, now);
        log (LoopLogEntry::Kind::overdub, track);
    }

    updateTransport();
}

void Looper::cancelRecording (int track, bool logIt) noexcept
{
    auto& tr = tracks[(size_t) track];

    tr.recActive = false;
    tr.recEndAt = -1;
    tr.length = 0;
    tr.hasBase = false;
    tr.state = TrackState::empty;
    updateGain (tr);

    if (logIt)
        log (LoopLogEntry::Kind::recordingCancelled, track);

    updateTransport();
}

void Looper::startPlaying (int track) noexcept
{
    auto& tr = tracks[(size_t) track];

    if (! running)
    {
        origin = now;       // everything stopped: start again from the top
        running = true;
    }

    tr.state = TrackState::playing;
    tr.playStartedAt = now;
    tr.stopAt = -1;
    tr.fadingOut = false;
    tr.gainUp = 1.0f / (float) startRamp;
    updateGain (tr);
    log (LoopLogEntry::Kind::playing, track);
    fireAssigns (LoopAssign::Source::trackPlayStop, 0, track, 1);
}

void Looper::stopTrack (int track, bool immediately) noexcept
{
    auto& tr = tracks[(size_t) track];

    switch (tr.state)
    {
        case TrackState::empty:
        case TrackState::stopped:
            return;

        case TrackState::armed:
            cancelRecording (track, true);
            return;

        case TrackState::recording:
        case TrackState::closing:
            pressToClose (track, TrackState::stopped);
            return;

        case TrackState::stopping:
            finishStop (track);     // a second stop press does not wait
            return;

        case TrackState::playing:
        case TrackState::overdubbing:
            break;
    }

    if (tr.tentative)
        cancelTentative (track, false);

    if (tr.state == TrackState::overdubbing)
        endOverdub (track);

    const auto mode = immediately ? StopMode::immediate : activeSong.track[(size_t) track].stopMode;

    if (mode == StopMode::loopEnd && tr.length > 0)
    {
        const auto remaining = tr.length - positionOf (tr, now);
        tr.stopAt = now + juce::jmax<juce::int64> (0, remaining - stopRamp);
        tr.state = TrackState::stopping;
        log (LoopLogEntry::Kind::stopPending, track, 0);
    }
    else if (mode == StopMode::fade)
    {
        const auto fade = bar > 0 ? bar : (juce::int64) rate;
        tr.gainDown = 1.0f / (float) fade;
        tr.fadingOut = true;
        tr.stopAt = now + fade;
        tr.state = TrackState::stopping;
        updateGain (tr);
        log (LoopLogEntry::Kind::stopPending, track, 1);
    }
    else
    {
        tr.gainDown = 1.0f / (float) stopRamp;
        finishStop (track);
    }
}

void Looper::stopAllAtLongestEnd() noexcept
{
    // The end of the longest loop that is going: every going loop stops there, its fade ending on that sample.
    juce::int64 end = -1, longest = 0;

    for (const auto& tr : tracks)
        if ((tr.state == TrackState::playing || tr.state == TrackState::overdubbing) && tr.length > longest)
        {
            longest = tr.length;
            end = now + (tr.length - positionOf (tr, now));
        }

    if (end < 0)
        return;

    for (int t = 0; t < numLoopTracks; ++t)
    {
        auto& tr = tracks[(size_t) t];

        if (tr.state != TrackState::playing && tr.state != TrackState::overdubbing)
            continue;

        if (tr.tentative)
            cancelTentative (t, false);

        if (tr.state == TrackState::overdubbing)
            endOverdub (t);

        tr.stopAt = juce::jmax (now, end - stopRamp);
        tr.state = TrackState::stopping;
        log (LoopLogEntry::Kind::stopPending, t, 0);
    }
}

void Looper::finishStop (int track) noexcept
{
    auto& tr = tracks[(size_t) track];

    if (! tr.fadingOut)
        tr.gainDown = 1.0f / (float) stopRamp;

    tr.state = TrackState::stopped;
    tr.stopAt = -1;
    tr.fadingOut = false;
    updateGain (tr);
    log (LoopLogEntry::Kind::stopped, track);
    fireAssigns (LoopAssign::Source::trackPlayStop, 0, track, 2);
    updateTransport();
}

//==============================================================================
void Looper::beginOverdub (int track, juce::int64 pressedAt) noexcept
{
    auto& tr = tracks[(size_t) track];

    if (tr.length <= 0)
        return;

    finishFold (tr);

    tr.dubComp = juce::jmin (compensation.load (std::memory_order_relaxed), (int) (ringSize / 4));
    tr.gateOn = juce::jmax (pressedAt + tr.dubComp / 2, now - ringSize / 2);

    if (tr.hasDub || tr.dubDirty)
    {
        // The last overdub becomes part of the loop for good (or is dropped, if it was undone),
        // which empties the overdub layer for this one. Enough is done now to stay ahead of
        // both the playback and the writing; the rest follows over the next few blocks.
        tr.foldDiscard = ! tr.hasDub || tr.dubUndone;
        tr.folding = true;
        tr.foldNext = wrap (tr.gateOn - tr.dubComp - origin - tr.phase, tr.length);
        tr.foldRemaining = tr.length;

        // A stem for every layer (setLayerStems): the overdub about to become part of the loop is also kept by
        // itself, in memory from the store. The first time, the loop as it stands (the first recording alone) is
        // kept too. With the store full the layer joins the one before it; with no slot at all the loop stays one piece.
        tr.foldSlot = -1;
        tr.foldCopy = tr.foldKeepBase = false;

        if (! tr.foldDiscard)
        {
            if (layerStems != nullptr && layerStems->keeping() && tr.layers >= 1 && layerSource (tr, 0) != nullptr)
            {
                const int slot = juce::jmin (tr.layers, maxLoopLayers - 1);
                const bool first = tr.keptSlots == 0;
                const bool fresh = first || slot >= tr.keptSlots;

                if (! fresh)
                {
                    tr.foldSlot = slot;     // every slot is in use: this layer shares the last
                }
                else if (first && tr.layers > 1)
                {
                    // The loop already holds overdubs that were never kept apart (the store came later, or was full).
                    // What is in it stays one layer.
                }
                else if (auto* room = layerStems->take ((first ? 2 : 1) * (juce::int64) tr.numLanes * tr.length))
                {
                    for (int l = 0; l < tr.numLanes; ++l)
                    {
                        if (first)
                        {
                            tr.kept[(size_t) l][0] = room;
                            room += tr.length;
                        }

                        tr.kept[(size_t) l][(size_t) slot] = room;
                        room += tr.length;
                    }

                    tr.foldKeepBase = first;
                    tr.foldSlot = slot;
                    tr.foldCopy = true;
                    tr.keptSlots = slot + 1;
                }
                else if (! first)
                {
                    tr.foldSlot = tr.keptSlots - 1;     // no room: with the layer before it
                }
            }

            ++tr.layers;
        }
        fold (tr, juce::jmax<juce::int64> (32768, (now - tr.gateOn) + tr.dubComp + currentBlock + 8192));
    }

    tr.hasDub = true;
    tr.dubUndone = false;
    tr.dubDirty = true;
    tr.dubActive = true;
    tr.gateOff = never;
    tr.dubWrittenTo = tr.gateOn;
    tr.state = TrackState::overdubbing;
    lastRecTrack = track;
    updateGain (tr);

    // An overdub that began before now (one a press started and the foot has only now confirmed) is written up to
    // this very sample at once, not at the end of the block, and the overdub layer comes in from nothing over a few
    // milliseconds. Where the loop is playing the layer is empty (the old overdub has just been folded into the
    // loop there), so this glide changes no sample, unless the loop is shorter than the wait was: then what was
    // just written lies under the playing, and without the glide it would start in the middle of a wave, at a
    // sample that depended on the size of the audio block (found by the random feet check, 17 Dec 2026).
    writeDub (tr, now);
    tr.dubGain = 0.0f;
    fireAssigns (LoopAssign::Source::trackRecDub, 0, track);
}

void Looper::endOverdub (int track) noexcept
{
    auto& tr = tracks[(size_t) track];

    if (tr.tentative)
    {
        confirmTentative (track);
    }

    tr.gateOff = now + tr.dubComp / 2;
    tr.state = TrackState::playing;
    noteSpan (tr, track, true, tr.gateOn, tr.gateOff, origin + tr.phase + tr.dubComp);      // loop blocks
    log (LoopLogEntry::Kind::overdubEnd, track);
}

void Looper::confirmTentative (int track) noexcept
{
    auto& tr = tracks[(size_t) track];

    if (! tr.tentative)
        return;

    tr.tentative = false;
    beginOverdub (track, tr.tentativeAt);
}

void Looper::cancelTentative (int track, bool logIt) noexcept
{
    auto& tr = tracks[(size_t) track];

    if (! tr.tentative)
        return;

    tr.tentative = false;
    tr.state = TrackState::playing;

    if (lastRecTrack == track)
        lastRecTrack = recTrackBefore;

    if (logIt)
        log (LoopLogEntry::Kind::overdubCancelled, track);
}

void Looper::undo (int track) noexcept
{
    auto& tr = tracks[(size_t) track];

    if (tr.tentative)
        cancelTentative (track, false);

    if (isRecordingState (tr.state))
    {
        cancelRecording (track, true);
        return;
    }

    if (tr.state == TrackState::overdubbing)
        endOverdub (track);

    if (tr.hasDub)
    {
        tr.dubUndone = ! tr.dubUndone;
        log (tr.dubUndone ? LoopLogEntry::Kind::undo : LoopLogEntry::Kind::redo, track, 0);
    }
    else if (tr.hasBase)
    {
        // Nothing but the first recording on the track: undo throws it away and leaves the track
        // empty (Tom, 23 Nov 2026), so the next press records afresh, and a lone first loop can set a new tempo.
        log (LoopLogEntry::Kind::undo, track, 2);
        clearTrack (track, false);
    }
}

void Looper::fadeAway (Track& tr) noexcept
{
    // A loop that is thrown away while it is sounding (cleared, a first loop undone, a new song loaded) used to stop
    // dead, in the middle of a wave: a click. Its next few milliseconds are worked out here, fading to nothing, and
    // render() plays them out. They are a copy, so the track itself is empty at once, as it always was, and a new
    // recording can start in its buffers straight away. A track that is not sounding leaves nothing.
    if (tr.gain <= 0.0f || ! tr.hasBase || tr.length <= 0 || tr.lanes[0].tail.empty())
        return;

    const auto count = (int) tr.lanes[0].tail.size();
    const auto step = tr.gain / (float) count;
    const auto start = positionOf (tr, now);

    for (auto& outs : tr.tailOut)
        outs.fill (-1);

    for (int l = 0; l < maxLoopLanes; ++l)
    {
        auto& lane = tr.lanes[(size_t) l];
        auto* tail = lane.tail.data();

        // What was still left of an earlier fade (two loops thrown away within a few milliseconds) is let go.
        if (l >= tr.numLanes)
        {
            juce::FloatVectorOperations::clear (tail, count);
            continue;
        }

        const auto* base = lane.base.data();
        const auto* dub = lane.dub.data();
        auto index = start;
        auto gain = tr.gain;

        for (int i = 0; i < count; ++i)
        {
            gain = juce::jmax (0.0f, gain - step);
            tail[i] = (base[index] + dub[index] * tr.dubGain) * gain * tr.level;

            if (++index >= tr.length)
                index = 0;
        }

        lane.tailInputMask = lane.inputMask;
        lane.tailOutputMask = lane.outputMask;

        // Each layer fades away the same way into its own output (setLayerStems), so no stem stops in mid wave.
        if (const auto* source = layerStems != nullptr && layerStems->keeping() ? layerSource (tr, l) : nullptr)
        {
            const int track = (int) (&tr - tracks.data());
            const int baseSlots = juce::jmax (1, tr.keptSlots);
            const int dubSlot = juce::jmin (juce::jmax (1, tr.layers), maxLoopLayers - 1);

            for (int s = 0; s < maxLoopLayers; ++s)
            {
                const float* held = s >= baseSlots ? nullptr : tr.keptSlots > 0 ? tr.kept[(size_t) l][(size_t) s] : source->base.data();
                const float* over = s == dubSlot && tr.dubGain > 0.0f ? source->dub.data() : nullptr;

                if (held == nullptr && over == nullptr)
                    continue;

                if (layerOutput (tr, track, l, s) == nullptr)
                    continue;

                auto* layerTail = lane.layerTail[(size_t) s].data();
                index = start;
                gain = tr.gain;

                for (int i = 0; i < count; ++i)
                {
                    gain = juce::jmax (0.0f, gain - step);
                    layerTail[i] = ((held != nullptr ? held[index] : 0.0f) + (over != nullptr ? over[index] * tr.dubGain : 0.0f)) * gain * tr.level;

                    if (++index >= tr.length)
                        index = 0;
                }

                tr.tailOut[(size_t) l][(size_t) s] = tr.layerOut[(size_t) l][(size_t) s];
            }
        }

        // The loop's stereo part (setSides) fades away with it, on the same slope.
        if ((tr.wide >> l & 1u) != 0)
        {
            auto& sideLane = tr.lanes[(size_t) (maxLoopLanes + l)];
            auto* sideTail = sideLane.tail.data();
            const auto* sideBase = sideLane.base.data();
            const auto* sideDub = sideLane.dub.data();
            index = start;
            gain = tr.gain;

            for (int i = 0; i < count; ++i)
            {
                gain = juce::jmax (0.0f, gain - step);
                sideTail[i] = (sideBase[index] + sideDub[index] * tr.dubGain) * gain * tr.level;

                if (++index >= tr.length)
                    index = 0;
            }

            sideLane.tailInputMask = lane.inputMask;
        }
    }

    tr.tailLanes = tr.numLanes;
    tr.tailWide = tr.wide;
    tr.tailLeft = count;
}

void Looper::clearTrack (int track, bool logIt) noexcept
{
    auto& tr = tracks[(size_t) track];
    const bool hadSomething = tr.hasBase || tr.state != TrackState::empty;

    fadeAway (tr);
    forgetLayers (tr);
    tr.dubDirty = tr.dubDirty || tr.hasDub;
    tr.state = TrackState::empty;
    tr.length = tr.phase = 0;
    tr.hasBase = tr.baseUndone = tr.hasDub = tr.dubUndone = false;
    tr.recActive = tr.dubActive = tr.tentative = tr.folding = tr.fadingOut = false;
    tr.recEndAt = tr.stopAt = -1;
    tr.gain = tr.gainTarget = tr.dubGain = 0.0f;

    if (logIt && hadSomething)
        log (LoopLogEntry::Kind::cleared, track);

    updateTransport();
}

void Looper::clearEverything() noexcept
{
    for (int t = 0; t < numLoopTracks; ++t)
        clearTrack (t, true);
}

void Looper::allStartStop() noexcept
{
    if (running)
    {
        log (LoopLogEntry::Kind::allStop, -1);

        for (int t = 0; t < numLoopTracks; ++t)
            if (isActive (tracks[(size_t) t]))
                stopTrack (t, true);

        return;
    }

    bool any = false;

    for (const auto& tr : tracks)
        any = any || (tr.hasBase && ! tr.baseUndone);

    if (! any)
        return;

    log (LoopLogEntry::Kind::allStart, -1);

    for (int t = 0; t < numLoopTracks; ++t)
        if (tracks[(size_t) t].hasBase && ! tracks[(size_t) t].baseUndone)
        {
            startPlaying (t);
            tracks[(size_t) t].phase = 0;       // every track from its own first note
        }
}

//==============================================================================
void Looper::fireTimed() noexcept
{
    runningBefore = running;
    const auto window = (juce::int64) (rate * activeOptions.doubleWindowMs * 0.001);

    for (int t = 0; t < numLoopTracks; ++t)
    {
        auto& tr = tracks[(size_t) t];

        if (tr.state == TrackState::armed && tr.recStart <= now)
        {
            tr.state = TrackState::recording;
            log (LoopLogEntry::Kind::recording, t);
            fireAssigns (LoopAssign::Source::trackRecDub, 0, t);
        }

        if ((tr.state == TrackState::recording || tr.state == TrackState::closing) && tr.recEndAt >= 0 && tr.recEndAt <= now)
        {
            if (tr.recForcedEnd)
            {
                log (LoopLogEntry::Kind::recordingTooLong, t);
                pressToClose (t, tr.afterClose);
            }
            else
            {
                closeRecording (t, tr.recEndAt - tr.recStart);
            }
        }

        if (tr.state == TrackState::stopping && tr.stopAt >= 0 && tr.stopAt <= now)
            finishStop (t);

        if (tr.tentative && tr.tentativeReleased && now >= tr.tentativeAt + window)
            confirmTentative (t);
    }

    drainAssigns();
    placeReturningTracks();
}

juce::int64 Looper::nextTimed (juce::int64 after, juce::int64 limit) const noexcept
{
    const auto window = (juce::int64) (rate * activeOptions.doubleWindowMs * 0.001);
    auto next = limit;

    const auto consider = [&] (juce::int64 time)
    {
        if (time > after && time < next)
            next = time;
    };

    for (const auto& tr : tracks)
    {
        if (tr.state == TrackState::armed)
            consider (tr.recStart);

        if ((tr.state == TrackState::recording || tr.state == TrackState::closing) && tr.recEndAt >= 0)
            consider (tr.recEndAt);

        if (tr.state == TrackState::stopping && tr.stopAt >= 0)
            consider (tr.stopAt);

        if (tr.tentative && tr.tentativeReleased)
            consider (tr.tentativeAt + window);
    }

    return next;
}

void Looper::render (juce::int64 from, juce::int64 to, float* const* outputs, int offset) noexcept
{
    const auto count = (int) (to - from);
    const auto dubStep = 1.0f / (float) fadeSamples;

    // Where a lane is heard: with the mixer on, on the channel of the socket it was recorded from; otherwise on its returns.
    const auto findOuts = [&] (juce::uint32 inputMask, juce::uint32 outputMask, float** outs) noexcept
    {
        int numOuts = 0;

        if (laneBuses != nullptr)
        {
            float* bus = nullptr;

            for (int socket = 0; socket < numLaneBuses && bus == nullptr; ++socket)
                if ((inputMask & (1u << socket)) != 0)
                    bus = laneBuses[socket];

            if (bus == nullptr)
                bus = strayBus;

            if (bus != nullptr)
                outs[numOuts++] = bus + offset;
        }
        else
        {
            for (int r = 0; r < numLoopOutputs; ++r)
                if ((outputMask & (1u << r)) != 0 && outputs[r] != nullptr)
                    outs[numOuts++] = outputs[r] + offset;
        }

        return numOuts;
    };

    // Loops in stereo (setSides): where a lane's stereo part is heard, which is the side bus of the mixer channel the
    // lane itself is heard on, or nowhere (the mixer off, no channel on that socket). A bus is cleared the first time
    // a block plays into it, and its bit says so; one that nothing plays into is never touched.
    const auto findSideOut = [&] (juce::uint32 inputMask) noexcept -> float*
    {
        if (laneBuses == nullptr || laneSideBuses == nullptr || rawPass)       // a raw pass: the side lanes hold raw sockets, never played
            return nullptr;

        for (int socket = 0; socket < numLaneBuses; ++socket)
            if ((inputMask & (1u << socket)) != 0 && laneBuses[socket] != nullptr)
            {
                if (socket >= numLaneSideBuses || socket >= 32 || laneSideBuses[socket] == nullptr)
                    return nullptr;

                if ((sideBusUsed & (1u << socket)) == 0)
                {
                    juce::FloatVectorOperations::clear (laneSideBuses[socket], currentBlock);
                    sideBusUsed |= 1u << socket;
                }

                return laneSideBuses[socket] + offset;
            }

        return nullptr;
    };

    for (auto& tr : tracks)
    {
        // The last few milliseconds of a loop that was thrown away while it sounded (fadeAway).
        if (tr.tailLeft > 0)
        {
            const auto size = (int) tr.lanes[0].tail.size();
            const auto first = size - tr.tailLeft;
            const auto n = juce::jmin (count, tr.tailLeft);

            for (int l = 0; l < tr.tailLanes; ++l)
            {
                const auto& lane = tr.lanes[(size_t) l];
                float* outs[numLoopOutputs];
                const int numOuts = findOuts (lane.tailInputMask, lane.tailOutputMask, outs);

                for (int o = 0; o < numOuts; ++o)
                    juce::FloatVectorOperations::add (outs[o], lane.tail.data() + first, n);

                if ((tr.tailWide >> l & 1u) != 0)
                    if (auto* sideOut = findSideOut (tr.lanes[(size_t) (maxLoopLanes + l)].tailInputMask))
                        juce::FloatVectorOperations::add (sideOut, tr.lanes[(size_t) (maxLoopLanes + l)].tail.data() + first, n);

                // Each layer's own tail (setLayerStems), into the output its layer played into.
                if (layerStems != nullptr && layerStems->keeping())
                    for (int s = 0; s < maxLoopLayers; ++s)
                        if (const int out = tr.tailOut[(size_t) l][(size_t) s]; out >= 0)
                            juce::FloatVectorOperations::add (layerStems->play (out, currentBlock) + offset, lane.layerTail[(size_t) s].data() + first, n);
            }

            tr.tailLeft -= n;
        }

        const auto dubTarget = tr.hasDub && ! tr.dubUndone ? 1.0f : 0.0f;

        if (tr.length <= 0 || ! tr.hasBase || (tr.gain <= 0.0f && tr.gainTarget <= 0.0f))
        {
            tr.dubGain = dubTarget;     // nothing is heard: the overdub layer is simply there, or not, when the track next plays
            continue;
        }

        const auto startIndex = positionOf (tr, from);
        const auto startGain = tr.gain, startDub = tr.dubGain;
        const bool dubGliding = startDub != dubTarget;
        const bool withDub = dubTarget > 0.0f || dubGliding;
        auto endGain = startGain, endDub = startDub;
        auto peak = tr.peak;

        // Every lane is read from the same place with the same fade, so the lanes of a track stay locked together.
        for (int l = 0; l < tr.numLanes; ++l)
        {
            const auto& lane = tr.lanes[(size_t) l];
            const auto* base = lane.base.data();
            const auto* dub = lane.dub.data();
            auto index = startIndex;
            auto gain = startGain;
            auto dubGain = startDub;

            float* outs[numLoopOutputs];
            const int numOuts = findOuts (lane.inputMask, lane.outputMask, outs);

            for (int i = 0; i < count; ++i)
            {
                if (gain < tr.gainTarget)       gain = juce::jmin (tr.gainTarget, gain + tr.gainUp);
                else if (gain > tr.gainTarget)  gain = juce::jmax (tr.gainTarget, gain - tr.gainDown);

                float sample;

                if (dubGliding)
                {
                    if (dubGain < dubTarget)        dubGain = juce::jmin (dubTarget, dubGain + dubStep);
                    else if (dubGain > dubTarget)   dubGain = juce::jmax (dubTarget, dubGain - dubStep);

                    sample = (base[index] + dub[index] * dubGain) * gain * tr.level;
                }
                else
                {
                    sample = (withDub ? base[index] + dub[index] : base[index]) * gain * tr.level;
                }

                for (int o = 0; o < numOuts; ++o)
                    outs[o][i] += sample;

                peak = juce::jmax (peak, std::abs (sample));

                if (++index >= tr.length)
                    index = 0;
            }

            endGain = gain;
            endDub = dubGain;

            // A stem for every layer (setLayerStems): each layer of this lane beside the lane itself.
            if (layerStems != nullptr && layerStems->keeping())
                renderLayers (tr, (int) (&tr - tracks.data()), l, startIndex, startGain, startDub, dubTarget, dubGliding, withDub, dubStep, count, offset);

            // The lane's stereo part (setSides), where it holds one: read from the same place with the same fades.
            // It is no part of the loop's level on the screens.
            if ((tr.wide >> l & 1u) == 0)
                continue;

            auto* const sideOut = findSideOut (lane.inputMask);

            if (sideOut == nullptr)
                continue;

            const auto& sideLane = tr.lanes[(size_t) (maxLoopLanes + l)];
            const auto* sideBase = sideLane.base.data();
            const auto* sideDub = sideLane.dub.data();
            index = startIndex;
            gain = startGain;
            dubGain = startDub;

            for (int i = 0; i < count; ++i)
            {
                if (gain < tr.gainTarget)       gain = juce::jmin (tr.gainTarget, gain + tr.gainUp);
                else if (gain > tr.gainTarget)  gain = juce::jmax (tr.gainTarget, gain - tr.gainDown);

                if (dubGliding)
                {
                    if (dubGain < dubTarget)        dubGain = juce::jmin (dubTarget, dubGain + dubStep);
                    else if (dubGain > dubTarget)   dubGain = juce::jmax (dubTarget, dubGain - dubStep);

                    sideOut[i] += (sideBase[index] + sideDub[index] * dubGain) * gain * tr.level;
                }
                else
                {
                    sideOut[i] += (withDub ? sideBase[index] + sideDub[index] : sideBase[index]) * gain * tr.level;
                }

                if (++index >= tr.length)
                    index = 0;
            }
        }

        tr.gain = endGain;
        tr.dubGain = endDub;
        tr.peak = peak;
    }
}

//==============================================================================
// A stem for every loop and overdub (setLayerStems, src/LayerStems.h)

void Looper::forgetLayers (Track& tr) noexcept
{
    const bool held = tr.keptSlots > 0;

    tr.layers = 0;
    tr.keptSlots = 0;
    tr.foldSlot = -1;
    tr.foldCopy = tr.foldKeepBase = false;

    for (auto& lane : tr.kept)      lane.fill (nullptr);
    for (auto& lane : tr.layerOut)  lane.fill (-1);

    // With no loop holding a layer any more, the whole store is free for the next song.
    if (held && layerStems != nullptr)
    {
        bool any = false;

        for (const auto& other : tracks)
            any = any || other.keptSlots > 0;

        if (! any)
            layerStems->allFree();
    }
}

void Looper::forgetLayers() noexcept
{
    for (auto& tr : tracks)
    {
        tr.keptSlots = 0;       // the store is no longer ours: nothing to hand back
        forgetLayers (tr);
        tr.layers = tr.hasBase ? 1 : 0;     // whatever a loop holds by now is one layer

        for (auto& lane : tr.tailOut)
            lane.fill (-1);
    }
}

float* Looper::layerOutput (Track& tr, int track, int lane, int slot) noexcept
{
    auto& out = tr.layerOut[(size_t) lane][(size_t) slot];

    if (out == -1)
    {
        // The lane is known by the rig socket it listens to, as the mixer knows it.
        int socket = -1;
        const auto mask = tr.lanes[(size_t) lane].inputMask;

        for (int s = 0; s < numLaneBuses && s < 32 && socket < 0; ++s)
            if ((mask & (1u << s)) != 0)
                socket = s;

        const int found = layerStems->outputFor (track, socket, slot);
        out = (signed char) (found >= 0 ? found : -2);
    }

    return out >= 0 ? layerStems->play (out, currentBlock) : nullptr;
}

void Looper::renderLayers (Track& tr, int track, int l, juce::int64 startIndex, float startGain, float startDub, float dubTarget,
                           bool dubGliding, bool withDub, float dubStep, int count, int offset) noexcept
{
    const auto* source = layerSource (tr, l);       // the lane itself, or in a raw pass its side lane (the raw sockets)

    if (source == nullptr)
        return;

    const auto& lane = *source;
    const int baseSlots = juce::jmax (1, tr.keptSlots);

    // While an overdub is still being folded in, the part not yet folded is not in its kept slots yet: there the first
    // recording is still the lane's base and the overdub folded in is still the lane's dub. Linear play stays behind
    // the fold, but a restart from the top can land ahead of it (bug check, 30 Dec 2026).
    const bool mend = tr.folding && ! tr.foldDiscard && tr.foldSlot >= 0 && tr.keptSlots > 0;
    const auto unfolded = [&tr, mend] (juce::int64 index) noexcept
    {
        return mend && wrap (index - tr.foldNext, tr.length) < tr.foldRemaining;
    };

    // The layers the loop itself holds: the first recording and every overdub folded in since.
    for (int s = 0; s < baseSlots; ++s)
    {
        const float* from = tr.keptSlots > 0 ? tr.kept[(size_t) l][(size_t) s] : lane.base.data();
        auto* out = from != nullptr ? layerOutput (tr, track, l, s) : nullptr;

        if (out == nullptr)
            continue;

        out += offset;
        auto index = startIndex;
        auto gain = startGain;
        const bool isBase = s == 0 && tr.foldKeepBase, isFolding = s == tr.foldSlot && tr.foldCopy;

        for (int i = 0; i < count; ++i)
        {
            if (gain < tr.gainTarget)       gain = juce::jmin (tr.gainTarget, gain + tr.gainUp);
            else if (gain > tr.gainTarget)  gain = juce::jmax (tr.gainTarget, gain - tr.gainDown);

            const float v = ! unfolded (index) ? from[index] : isBase ? lane.base[(size_t) index] : isFolding ? 0.0f : from[index];
            out[i] += v * gain * tr.level;

            if (++index >= tr.length)
                index = 0;
        }
    }

    // The overdub layer, the newest, with its own glide in and out (undo, redo).
    if (! withDub)
        return;

    auto* out = layerOutput (tr, track, l, juce::jmin (juce::jmax (1, tr.layers), maxLoopLayers - 1));
    auto* outFold = mend ? layerOutput (tr, track, l, tr.foldSlot) : nullptr;     // the not yet folded dub's own layer

    if (out == nullptr && outFold == nullptr)
        return;

    if (out != nullptr)     out += offset;
    if (outFold != nullptr) outFold += offset;
    const auto* dub = lane.dub.data();
    auto index = startIndex;
    auto gain = startGain;
    auto dubGain = dubGliding ? startDub : 1.0f;

    for (int i = 0; i < count; ++i)
    {
        if (gain < tr.gainTarget)       gain = juce::jmin (tr.gainTarget, gain + tr.gainUp);
        else if (gain > tr.gainTarget)  gain = juce::jmax (tr.gainTarget, gain - tr.gainDown);

        if (dubGliding)
        {
            if (dubGain < dubTarget)        dubGain = juce::jmin (dubTarget, dubGain + dubStep);
            else if (dubGain > dubTarget)   dubGain = juce::jmax (dubTarget, dubGain - dubStep);
        }

        if (auto* to = unfolded (index) ? outFold : out)
            to[i] += dub[index] * dubGain * gain * tr.level;

        if (++index >= tr.length)
            index = 0;
    }
}

void Looper::fold (Track& tr, juce::int64 count) noexcept
{
    if (! tr.folding || tr.length <= 0)
    {
        tr.folding = false;
        return;
    }

    count = juce::jmin (count, tr.foldRemaining);
    tr.foldRemaining -= count;

    while (count > 0)
    {
        if (tr.foldNext >= tr.length)
            tr.foldNext = 0;

        const auto chunk = (int) juce::jmin (count, tr.length - tr.foldNext);

        // Only the lanes this track uses (17 Dec 2026): an unused lane is never played or kept, and before it is used
        // again (another song's layout) its first overdub clears it here, because a track that has ever held an overdub
        // stays "dirty" for good.
        // Each lane's side lane (setSides) is folded with it, always, so the two hold the same layers.
        for (int l = 0; l < tr.numLanes * 2; ++l)
        {
            auto& lane = tr.lanes[(size_t) (l < tr.numLanes ? l : maxLoopLanes + l - tr.numLanes)];
            auto* dub = lane.dub.data() + tr.foldNext;

            // A stem for every layer (setLayerStems): the layer is kept by itself as it goes into the loop, and the
            // first time the loop as it stood before it. Only copies: the loop gets what it always got.
            // In a raw pass the layer is the side lane's (it holds the raw sockets), kept under its lane's number.
            if ((l < tr.numLanes) != rawPass && ! tr.foldDiscard && tr.foldSlot >= 0)
            {
                const auto of = (size_t) (l < tr.numLanes ? l : l - tr.numLanes);

                if (tr.foldKeepBase && tr.kept[of][0] != nullptr)
                    juce::FloatVectorOperations::copy (tr.kept[of][0] + tr.foldNext, lane.base.data() + tr.foldNext, chunk);

                if (auto* keep = tr.kept[of][(size_t) tr.foldSlot])
                {
                    if (tr.foldCopy)    juce::FloatVectorOperations::copy (keep + tr.foldNext, dub, chunk);
                    else                juce::FloatVectorOperations::add (keep + tr.foldNext, dub, chunk);
                }
            }

            if (! tr.foldDiscard)
                juce::FloatVectorOperations::add (lane.base.data() + tr.foldNext, dub, chunk);

            juce::FloatVectorOperations::clear (dub, chunk);
        }

        tr.foldNext += chunk;
        count -= chunk;
        tr.touched = true;
    }

    if (tr.foldRemaining <= 0)
        tr.folding = false;
}

void Looper::finishFold (Track& tr) noexcept
{
    if (tr.folding)
        fold (tr, tr.foldRemaining);
}

void Looper::writeDub (Track& tr, juce::int64 upTo) noexcept
{
    if (! tr.dubActive || tr.length <= 0)
        return;

    tr.touched = true;
    const auto closed = tr.gateOff >= never ? never : tr.gateOff + fadeSamples;
    const auto to = juce::jmin (upTo, closed);
    const auto startIndex = wrap (tr.dubWrittenTo - tr.dubComp - origin - tr.phase, tr.length);
    const auto fadeStep = 1.0f / (float) fadeSamples;

    // Loops in stereo (setSides): a side lane that was handed a side signal in the stretch about to be written holds something.
    for (int l = 0; l < maxLoopLanes && ! tr.sideStale; ++l)
        if (tr.lanes[(size_t) (maxLoopLanes + l)].sideUntil > tr.dubWrittenTo)
            tr.wide |= 1u << l;

    for (auto& lane : tr.lanes)
    {
        auto* dub = lane.dub.data();
        const auto* ring = lane.ring.data();
        auto index = startIndex;

        for (auto time = tr.dubWrittenTo; time < to; ++time)
        {
            auto gate = juce::jmin (1.0f, (float) (time - tr.gateOn) * fadeStep);

            if (time >= tr.gateOff)
                gate *= juce::jmax (0.0f, 1.0f - (float) (time - tr.gateOff) * fadeStep);

            dub[index] += ring[time & ringMask] * gate;

            if (++index >= tr.length)
                index = 0;
        }
    }

    tr.dubWrittenTo = juce::jmax (tr.dubWrittenTo, to);

    if (upTo >= closed)
        tr.dubActive = false;
}

void Looper::runWriters (juce::int64 blockEnd) noexcept
{
    for (auto& tr : tracks)
    {
        // ---- a recording: linear, shifted earlier by the round trip ----
        if (tr.recActive)
        {
            tr.touched = true;
            const auto zero = tr.recStart + tr.recComp;     // when the sound for the loop's first sample arrives

            if (! tr.preCaptured && blockEnd >= zero)
            {
                // The moment just before the loop starts, kept for the crossfade at the loop point.
                for (auto& lane : tr.lanes)
                    for (int i = 0; i < crossfade; ++i)
                        lane.pre[(size_t) i] = lane.ring[(size_t) ((zero - crossfade + i) & ringMask)];

                tr.preCaptured = true;
            }

            const auto limit = tr.recLength > 0 ? tr.recLength : capacity;
            const auto from = juce::jmax (tr.recWrittenTo, zero);
            const auto to = juce::jmin (blockEnd, zero + limit);

            // Loops in stereo (setSides): a side lane handed a side signal since just before the loop's start holds something.
            for (int l = 0; l < maxLoopLanes && ! tr.sideStale; ++l)
                if (tr.lanes[(size_t) (maxLoopLanes + l)].sideUntil > zero - crossfade)
                    tr.wide |= 1u << l;

            for (auto& lane : tr.lanes)
            {
                auto* base = lane.base.data();
                const auto* ring = lane.ring.data();

                for (auto time = from; time < to; ++time)
                    base[time - zero] = ring[time & ringMask];
            }

            tr.recWrittenTo = juce::jmax (tr.recWrittenTo, to);

            if (tr.recLength > 0 && blockEnd >= zero + tr.recLength)
            {
                // The loop is complete. Blend its last few milliseconds into what was heard just
                // before it began, so the jump back to the start is seamless.
                if (tr.preCaptured && tr.recLength > crossfade * 4)
                {
                    for (auto& lane : tr.lanes)
                    {
                        for (int i = 0; i < crossfade; ++i)
                        {
                            const auto a = ((float) i + 0.5f) / (float) crossfade;
                            auto& sample = lane.base[(size_t) (tr.recLength - crossfade + i)];
                            sample = sample * (1.0f - a) + lane.pre[(size_t) i] * a;
                        }
                    }
                }

                tr.recActive = false;
            }
        }

        // ---- an overdub: added round the loop, with a short fade at each end ----
        writeDub (tr, blockEnd);

        if (tr.folding)
            fold (tr, foldPerBlock);
    }
}

void Looper::publish() noexcept
{
    const juce::SpinLock::ScopedTryLockType sl (snapshotLock);

    if (! sl.isLocked())
        return;

    auto& s = shared;
    s.running = running;
    s.tempoKnown = bar > 0;
    s.sampleRate = rate;
    s.now = now;
    s.bank = bank;
    s.currentTrack = currentTrack;
    s.compensationSamples = compensation.load (std::memory_order_relaxed);
    s.barSeconds = bar > 0 && rate > 0.0 ? (double) bar / rate : 0.0;
    s.bpm = bar > 0 ? activeSong.beatsPerBar * 60.0 * rate / (double) bar : 0.0;

    if (bar > 0)
    {
        const auto since = now - origin;
        const auto inBar = wrap (since, bar);
        const auto beat = (double) bar / activeSong.beatsPerBar;
        s.beatInBar = juce::jlimit (0, activeSong.beatsPerBar - 1, (int) ((double) inBar / beat));
        s.msSinceBeat = ((double) inBar - s.beatInBar * beat) * 1000.0 / rate;
        s.bar = since >= 0 ? since / bar : 0;
    }
    else
    {
        s.beatInBar = 0;
        s.bar = 0;
        s.msSinceBeat = 1.0e9;
    }

    for (int t = 0; t < numLoopTracks; ++t)
    {
        auto& tr = tracks[(size_t) t];
        auto& v = s.track[(size_t) t];

        v.state = tr.state;
        v.hasAudio = tr.hasBase;
        v.hasOverdub = tr.hasDub;
        v.undone = tr.baseUndone;
        v.overdubUndone = tr.hasDub && tr.dubUndone;
        v.tentative = tr.tentative;
        v.lanes = tr.numLanes;
        v.wide = tr.hasBase ? (int) (tr.wide & ((1u << tr.numLanes) - 1u)) : 0;
        v.peak = juce::jmax (tr.peak, v.peak * 0.85f);
        tr.peak = 0.0f;

        if (tr.state == TrackState::recording || tr.state == TrackState::closing)
        {
            v.seconds = (double) (now - tr.recStart) / rate;
            v.bars = bar > 0 ? (double) (now - tr.recStart) / (double) bar : 0.0;
            v.position = 0.0f;
        }
        else
        {
            v.seconds = (double) tr.length / rate;
            v.bars = bar > 0 ? (double) tr.length / (double) bar : 0.0;
            v.position = tr.length > 0 ? (float) ((double) positionOf (tr, now) / (double) tr.length) : 0.0f;
        }
    }
}

//==============================================================================
void Looper::process (const float* const* inputs, int numInputs, float* const* outputs, int numSamples) noexcept
{
    const rtwatch::Scope soundThreadWatch;

    if (rate <= 0.0 || capacity <= 0 || numSamples <= 0)
        return;

    inProcess.store (true);
    currentBlock = numSamples;
    tapCount = 0;
    applyPending();
    spanShift = spanPlace == noSpanClock ? noSpanClock : spanPlace - now;       // loop blocks: this block's place in the recording
    noteMoves();

    if (restoreWaiting.load (std::memory_order_relaxed))
        applyRestore();

    // A stem for every layer (setLayerStems): a pass that began or ended takes every kept layer with it.
    if (layerStems != nullptr ? layerStems->adopt() : hadLayerStems)
        forgetLayers();
    hadLayerStems = layerStems != nullptr;

    // Raw layers (setRawInputs): as a raw pass begins or ends, what the side lanes hold changes its meaning (a loop's
    // stereo part, or the raw sockets), so no loop has a stereo part or a raw layer until it is recorded afresh.
    if (const bool raw = layerStems != nullptr && layerStems->keeping() && layerStems->raw() && rawInputs != nullptr; raw != rawPass)
    {
        rawPass = raw;

        for (auto& tr : tracks)
        {
            tr.wide = tr.tailWide = 0;
            tr.rawOk = false;
            tr.sideStale = true;        // a later overdub must not make it wide again (bug check, 30 Dec 2026)

            for (size_t l = (size_t) maxLoopLanes; l < tr.lanes.size(); ++l)
                tr.lanes[l].sideUntil = std::numeric_limits<juce::int64>::min();
        }
    }

    // Every track keeps the last few seconds of its own inputs, mixed. Recordings and overdubs
    // are copied out of this, which is what lets them reach back in time.
    for (auto& tr : tracks)
    {
        for (auto& lane : tr.lanes)
        {
            // A side lane (setSides) keeps its sockets' side signals the same way. With none there, and its ring all
            // silence already, there is nothing to write.
            const auto* const* from = ! lane.side ? inputs : rawPass ? rawInputs : inputSides;
            const int fromCount = juce::jmin (! lane.side ? numInputs : rawPass ? numRawInputs : numInputSides, 32);

            if (lane.side)
            {
                bool any = false;

                for (int ch = 0; ch < fromCount && ! any; ++ch)
                    any = (lane.inputMask & (1u << ch)) != 0 && from[ch] != nullptr;

                if (any)
                {
                    if (! rawPass)
                        lane.sideUntil = now + numSamples;      // a raw pass: no loop gets a stereo part from the raw sockets
                    lane.ringZeros = 0;
                }
                else if (lane.ringZeros >= ringSize)
                    continue;
                else
                    lane.ringZeros += numSamples;
            }

            auto* ring = lane.ring.data();
            auto position = now & ringMask;

            for (int i = 0; i < numSamples; ++i)
            {
                ring[position] = 0.0f;
                position = (position + 1) & ringMask;
            }

            for (int ch = 0; ch < fromCount; ++ch)
            {
                if ((lane.inputMask & (1u << ch)) == 0 || from[ch] == nullptr)
                    continue;

                position = now & ringMask;

                for (int i = 0; i < numSamples; ++i)
                {
                    ring[position] += from[ch][i];
                    position = (position + 1) & ringMask;
                }
            }
        }
    }

    fireTimed();

    {
        const auto scope = messageFifo.read (messageFifo.getNumReady());

        const auto take = [this] (const Message& m)
        {
            tap (m.type == Message::Type::clearAll ? Timed::Kind::clearAll : Timed::Kind::pedal, 0, &m.event, nullptr);
            handle (m);
        };

        for (int i = 0; i < scope.blockSize1; ++i)  take (messages[(size_t) (scope.startIndex1 + i)]);
        for (int i = 0; i < scope.blockSize2; ++i)  take (messages[(size_t) (scope.startIndex2 + i)]);
    }

    if (endAsked.load (std::memory_order_relaxed) && endAsked.exchange (false))
        stopAllAtLongestEnd();

    const auto blockStart = now, end = now + numSamples;
    int offset = 0, nextPress = 0;

    // The virtual soundcheck's presses: each is acted on at its own sample, exactly as a press
    // that arrived at the start of a block is. With none (every block of a gig) nothing here runs.
    const auto timedAt = [&] (int i) { return blockStart + juce::jlimit (0, numSamples - 1, timedList[i].offset); };
    const auto runTimedPresses = [&]
    {
        while (nextPress < numTimed && timedAt (nextPress) <= now)
        {
            const auto& t = timedList[nextPress++];

            if (t.kind == Timed::Kind::song)
                continue;

            tap (t.kind, (int) (now - blockStart), &t.event, nullptr);
            handle ({ t.kind == Timed::Kind::clearAll ? Message::Type::clearAll : Message::Type::pedal, t.event });
        }
    };

    runTimedPresses();

    while (now < end)
    {
        fireTimed();
        auto next = nextTimed (now, end);

        if (nextPress < numTimed)
            next = juce::jmin (next, juce::jmax (now + 1, timedAt (nextPress)));

        render (now, next, outputs, offset);
        offset += (int) (next - now);
        now = next;

        if (nextPress < numTimed && now < end && timedAt (nextPress) <= now)
        {
            fireTimed();
            runTimedPresses();
        }
    }

    timedList = nullptr;
    numTimed = 0;

    runWriters (end);
    publish();
    publishKept();
    blocksDone.fetch_add (1);
    inProcess.store (false);
}

//==============================================================================
// Crash recovery (docs/crash-recovery.md).

namespace
{
    enum KeptBits { keptBase = 1, keptUndone = 2, keptDub = 4, keptDubUndone = 8, keptQuiet = 16, keptStopped = 32, keptLaneShift = 8 };
}

void Looper::publishKept() noexcept
{
    for (int t = 0; t < numLoopTracks; ++t)
    {
        auto& tr = tracks[(size_t) t];
        auto& k = said[(size_t) t];

        const bool quiet = tr.hasBase && tr.length > 0 && (tr.state == TrackState::playing || tr.state == TrackState::stopped)
                             && ! tr.recActive && ! tr.dubActive && ! tr.folding && ! tr.tentative;
        const int flags = (tr.hasBase ? keptBase : 0) | (tr.baseUndone ? keptUndone : 0) | (tr.hasDub ? keptDub : 0) | (tr.dubUndone ? keptDubUndone : 0)
                            | (quiet ? keptQuiet : 0) | (tr.state == TrackState::stopped ? keptStopped : 0) | (tr.numLanes << keptLaneShift);

        // The sound may have changed: a buffer was written, or the loop is another length, or it has (or has lost) a loop or an overdub.
        const bool sound = tr.touched || tr.length != tr.saidLength
                             || ((flags ^ tr.saidFlags) & (keptBase | keptDub | (0xff << keptLaneShift))) != 0 || tr.saidFlags < 0;
        tr.touched = false;

        if (! sound && flags == tr.saidFlags && tr.phase == tr.saidPhase)
            continue;

        tr.saidFlags = flags;
        tr.saidLength = tr.length;
        tr.saidPhase = tr.phase;

        k.meta.fetch_add (1);       // odd: being written
        k.length.store (tr.length);
        k.phase.store (tr.phase);
        k.flags.store (flags);

        if (sound)
            k.audio.fetch_add (1);

        k.meta.fetch_add (1);
    }

    saidBar.store (bar, std::memory_order_relaxed);
    saidTransport.store ((bank & 0xff) | ((currentTrack & 0xff) << 8) | (((lastRecTrack + 1) & 0xff) << 16), std::memory_order_relaxed);
}

Looper::KeptView Looper::keptView (int track) const noexcept
{
    const auto& k = said[(size_t) juce::jlimit (0, numLoopTracks - 1, track)];
    KeptView v;

    for (int tries = 0; tries < 1000; ++tries)
    {
        const auto before = k.meta.load();
        v.audio = k.audio.load();
        v.length = k.length.load();
        v.phase = k.phase.load();
        const int flags = k.flags.load();

        if ((before & 1u) == 0 && k.meta.load() == before)
        {
            v.meta = before;
            v.hasBase = (flags & keptBase) != 0;
            v.undone = (flags & keptUndone) != 0;
            v.hasDub = (flags & keptDub) != 0;
            v.dubUndone = (flags & keptDubUndone) != 0;
            v.quiet = (flags & keptQuiet) != 0;
            v.stopped = (flags & keptStopped) != 0;
            v.lanes = juce::jlimit (1, maxLoopLanes, (flags >> keptLaneShift) & 0xff);
            return v;
        }
    }

    return {};      // the audio thread was writing every time: not quiet, so nothing is copied this round
}

Looper::KeptTransport Looper::keptTransport() const noexcept
{
    const int packed = saidTransport.load (std::memory_order_relaxed);
    return { saidBar.load (std::memory_order_relaxed), packed & 0xff, (packed >> 8) & 0xff, ((packed >> 16) & 0xff) - 1 };
}

bool Looper::copyTrack (int track, KeptTrack& into, juce::uint32& audio)
{
    if (track < 0 || track >= numLoopTracks)
        return false;

    const juce::ScopedLock guard (bufferGuard);
    const auto before = keptView (track);

    if (! before.quiet || ! before.hasBase || before.length <= 0 || before.length > capacity)
        return false;

    const auto& tr = tracks[(size_t) track];
    into = {};
    into.length = before.length;
    into.phase = before.phase;
    into.lanes = before.lanes;
    into.hasDub = before.hasDub;
    into.dubUndone = before.dubUndone;
    into.undone = before.undone;

    for (int l = 0; l < before.lanes; ++l)
    {
        const auto& lane = tr.lanes[(size_t) l];

        if ((juce::int64) lane.base.size() < before.length || (juce::int64) lane.dub.size() < before.length)
            return false;

        into.base[(size_t) l].assign (lane.base.begin(), lane.base.begin() + (std::ptrdiff_t) before.length);

        if (before.hasDub)
            into.dub[(size_t) l].assign (lane.dub.begin(), lane.dub.begin() + (std::ptrdiff_t) before.length);
    }

    // The copy is good only if the audio thread wrote nothing into the track while it was made. Each block says
    // so as it ends, so wait until no block that was running during the copy is still running, then look again.
    bool settled = false;

    for (int tries = 0; tries < 500 && ! settled; ++tries)
    {
        const auto a = blocksDone.load();
        const bool busy = inProcess.load();
        settled = ! busy && blocksDone.load() == a;

        if (! settled)
            juce::Thread::sleep (1);
    }

    const auto after = keptView (track);
    audio = before.audio;
    return settled && after.audio == before.audio && after.quiet;
}

void Looper::restore (const RestoreSet& set)
{
    auto box = std::make_unique<RestoreBox>();
    box->set.rate = set.rate;
    box->set.bar = set.bar;
    box->set.bank = set.bank;
    box->set.currentTrack = set.currentTrack;
    box->set.lastRecTrack = set.lastRecTrack;
    std::memcpy (box->set.song, set.song, sizeof (set.song));

    {
        const juce::ScopedLock guard (bufferGuard);

        for (int t = 0; t < numLoopTracks; ++t)
        {
            const auto& from = set.track[(size_t) t];
            auto& to = box->set.track[(size_t) t];

            if (from.length <= 0 || from.length > capacity || from.lanes < 1 || from.lanes > maxLoopLanes)
                continue;

            bool whole = true;

            for (int l = 0; l < from.lanes; ++l)
                whole = whole && (juce::int64) from.base[(size_t) l].size() == from.length
                              && (! from.hasDub || (juce::int64) from.dub[(size_t) l].size() == from.length);

            if (! whole)
                continue;

            to.length = from.length;
            to.phase = from.phase;
            to.lanes = from.lanes;
            to.hasDub = from.hasDub;
            to.dubUndone = from.dubUndone;
            to.undone = from.undone;

            for (int l = 0; l < from.lanes; ++l)
            {
                to.base[(size_t) l].assign ((size_t) capacity, 0.0f);
                std::copy (from.base[(size_t) l].begin(), from.base[(size_t) l].end(), to.base[(size_t) l].begin());

                if (from.hasDub)
                {
                    to.dub[(size_t) l].assign ((size_t) capacity, 0.0f);
                    std::copy (from.dub[(size_t) l].begin(), from.dub[(size_t) l].end(), to.dub[(size_t) l].begin());
                }
            }
        }
    }

    std::unique_ptr<RestoreBox> old;

    {
        const juce::SpinLock::ScopedLockType sl (restoreLock);
        old = std::move (restoreBox);
        restoreBox = std::move (box);
        restoredMask.store (-1);
        restoreWaiting.store (true);
    }
}

int Looper::restoreResult()
{
    if (restoreWaiting.load())
        return -1;

    std::unique_ptr<RestoreBox> done;

    {
        const juce::SpinLock::ScopedLockType sl (restoreLock);
        done = std::move (restoreBox);
    }

    {
        const juce::ScopedLock guard (bufferGuard);     // the copier is not reading a buffer the swap handed back
        done.reset();
    }

    return juce::jmax (0, restoredMask.load());
}

void Looper::applyRestore() noexcept
{
    if (anyPending.load (std::memory_order_relaxed))
        return;         // a song is still waiting to be taken: it clears every loop, so it goes first

    const juce::SpinLock::ScopedTryLockType sl (restoreLock);

    if (! sl.isLocked())
        return;

    int mask = 0;

    if (auto* box = restoreBox.get(); box != nullptr && std::abs (box->set.rate - rate) < 0.5 && ! holdsAnything()
                                        && std::strncmp (box->set.song, activeSong.name, sizeof (activeSong.name)) == 0)
    {
        for (int t = 0; t < numLoopTracks; ++t)
        {
            auto& k = box->set.track[(size_t) t];
            auto& tr = tracks[(size_t) t];

            if (k.length <= 0 || k.length > capacity || k.lanes != tr.numLanes)
                continue;

            bool fits = true;

            for (int l = 0; l < k.lanes; ++l)
                fits = fits && k.base[(size_t) l].size() == tr.lanes[(size_t) l].base.size()
                            && (! k.hasDub || k.dub[(size_t) l].size() == tr.lanes[(size_t) l].dub.size());

            if (! fits)
                continue;

            // Swapping two vectors moves no sample and frees nothing: the looper's old buffers leave in the box.
            for (int l = 0; l < k.lanes; ++l)
            {
                tr.lanes[(size_t) l].base.swap (k.base[(size_t) l]);

                if (k.hasDub)
                    tr.lanes[(size_t) l].dub.swap (k.dub[(size_t) l]);
            }

            tr.length = k.length;
            tr.phase = wrap (k.phase, k.length);
            tr.hasBase = true;
            tr.baseUndone = k.undone;
            tr.hasDub = k.hasDub;
            tr.dubUndone = k.hasDub && k.dubUndone;
            tr.dubDirty = true;         // the next overdub clears or folds the overdub layer first, as after any restart
            tr.wide = 0;                // a loop comes back as the one signal: its stereo part is not kept (setSides)
            forgetLayers (tr);          // and as one layer (setLayerStems)
            tr.layers = 1;
            tr.state = TrackState::stopped;
            tr.gain = tr.gainTarget = 0.0f;
            tr.dubGain = tr.hasDub && ! tr.dubUndone ? 1.0f : 0.0f;
            tr.gainUp = 1.0f / (float) startRamp;
            tr.gainDown = 1.0f / (float) stopRamp;
            tr.recActive = tr.dubActive = tr.tentative = tr.folding = tr.fadingOut = false;
            tr.recEndAt = tr.stopAt = -1;
            tr.touched = true;
            mask |= 1 << t;
            log (LoopLogEntry::Kind::putBack, t, k.length);
        }

        if (mask != 0)
        {
            if (box->set.bar > 0)
                bar = box->set.bar;

            origin = now;
            running = false;
            bank = juce::jlimit (0, numLoopBanks - 1, box->set.bank);
            currentTrack = juce::jlimit (0, numLoopTracks - 1, box->set.currentTrack);
            lastRecTrack = box->set.lastRecTrack >= 0 && box->set.lastRecTrack < numLoopTracks && (mask & (1 << box->set.lastRecTrack)) != 0
                             ? box->set.lastRecTrack : -1;
        }
    }

    restoredMask.store (mask);
    restoreWaiting.store (false);
}

} // namespace gigrig
