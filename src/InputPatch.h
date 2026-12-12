#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <vector>

namespace gigrig
{

/** The input layout: which of the interface's own input sockets feeds which of the rig's input sockets (Tom, 12 Dec 2026:
    "I'll be using the Scarlett from now on"; docs/linux-setup.md, "The Scarlett's inputs").

    WHY IT EXISTS. Everything the rig saves names its input sockets by number: an act's channels (`socket=`), the effects
    chains' sources, the looper's inputs, the tuner, the kick, a recording's `soundcheck:` lines. Those numbers were all
    chosen on the CQ12T, wired Tom's way (vocal on 6, acoustic and stomp on 7, electric on 8, the bass made from the
    electric heard as 9, the stomp on 10). The Scarlett 18i16 is wired another way (1 electric, 2 Tom's vocal, 3 the
    duo partner's vocal, 4 spare mic, 5 to 8 line). Rather than rewrite every file on Tom's disk, the engine moves the
    Scarlett's sockets onto the rig's numbers AT ITS DOOR (AudioEngine::processInner, first thing), so every file keeps
    its numbers, the CQ still works with them unchanged, and nothing on disk is touched.

    TWO KINDS OF NUMBER, kept apart everywhere:
      - a RIG socket (0-based) is the number saved in files and used inside the engine: the CQ12T's wiring;
      - a UNIT socket (0-based) is the interface's own input, as engraved on it ("In 1" is unit socket 0).
    With the straight layout they are the same (the CQ, every other interface, the self-test's simulated devices).
    With the Scarlett layout the first eight are moved (the table below) and the rest stay where they are.

    WHAT TOM SEES is always the unit's socket: every screen names a rig socket by label(), so "In 1" is the socket he
    plugs into. A socket he picks on a screen is turned back into a rig socket before it is saved (rigOf). The interface's
    preamps (Gain, 48 V, Inst) are the unit's, so PreampControl asks the unit for unitOf (rig socket).

    THE WAY BACK. The layout is one switch (Audio tab, and the Rig screen's Audio card, order `audio.inputs`), kept in
    input-patch.txt (on Tom's disk: never rename the file or its words). Off, the Scarlett's sockets land on the numbers
    as they are, which is what every build before this one did.

    Threads: the live table is a set of atomics, written on the message thread by setLive and read by the audio thread
    once a block (no lock, no allocation) and by the screens. */
namespace inputs
{
    constexpr int maxSockets = 32;      // as many input sockets as the engine opens

    enum class Layout { straight, scarlett };

    /** The Scarlett layout: unit socket u (0-based, In u + 1) feeds rig socket scarlettRig[u] (0-based). A permutation of 0
        to 7. Below, rig sockets are counted from 1, as the files write them (`socket=8`). Tom's own layout (12 Dec 2026),
        with the electric on In 1 because only In 1 and In 2 of the 18i16 have Inst (Hi-Z), and the acoustic on In 5 right
        under it on the side panel, for his dual lead:
          In 1 electric (Inst) -> rig 8  (the CQ's electric socket)
          In 2 Tom's vocal     -> rig 6  (the CQ's vocal socket)
          In 3 duo vocal       -> rig 1  (the duo partner's vocal on the CQ)
          In 4 spare mic       -> rig 5
          In 5 line (acoustic) -> rig 7  (the CQ's acoustic socket)
          In 6 line (spare acoustic or other) -> rig 4
          In 7 line (keys L)   -> rig 2  (the duo partner's instrument on the CQ)
          In 8 line (keys R)   -> rig 3
        Rig sockets 9 and 10 (the bass made from the electric, the stomp made inside) stay on 9 and 10, as do all the rest.
        Change it here, in one place, if Tom's wiring changes (and docs/linux-setup.md's table with it). */
    constexpr std::array<int, 8> scarlettRig { 7, 5, 0, 4, 6, 3, 1, 2 };

    /** The words for each layout in input-patch.txt and the remote orders. Never rename. */
    juce::String word (Layout);
    bool fromWord (const juce::String&, Layout&);

    /** The layout an interface of that name gets: the Scarlett layout for a Focusrite (by name: "Scarlett" or "Focusrite") when Tom wants it (as he does
        unless he switched it off), else straight. The CQ12T and every other interface are always straight. */
    Layout layoutFor (const juce::String& deviceName, bool scarlettWanted);
    bool isScarlett (const juce::String& deviceName);

    /** The live layout, which every screen and the engine follow. Message thread. */
    void setLive (Layout);
    Layout live() noexcept;

    /** The unit socket that feeds rig socket r (0-based; any number outside the table comes back as it went in). */
    int unitOf (int rigSocket) noexcept;
    /** The rig socket that unit socket u feeds. */
    int rigOf (int unitSocket) noexcept;
    /** The same two, for a given layout rather than the live one (the checks, and the report). */
    int unitOf (Layout, int rigSocket) noexcept;
    int rigOf (Layout, int unitSocket) noexcept;

    /** THE SCARLETT'S LOOPBACK (12 Dec 2026, found on the W1). A 4th gen Scarlett hands the computer two more inputs after its
        own: Loopback 1 and 2, a copy of what the computer sends to its first two outputs (on the 18i16 and 18i20 its inputs 9 and
        10 at every rate, on the 16i16 7 and 8: fcp-server's own data files, "Loopback 1" = "PCM 9"). Tom's CQ-era act still had
        the Bass channel on rig socket 9 and the Stomp on 10, so the main mix came back into itself in a steady loop that only the
        limiters held. So the engine HEARS THOSE TWO AS SILENCE, always (AudioEngine::processInner, at the door with the layout):
        nothing in the rig can take the main mix back in through them, whatever an act says. The tests of the interface (ping,
        glitch check, play-through) still see them as they are.
        The unit socket of Loopback 1 for an interface of that name, or -1 (every other interface, and Windows, whose driver
        names no model). */
    int loopbackFirst (const juce::String& deviceName);
    /** The live one (set when the engine opens a device; -1 none), and whether unit socket u or rig socket r is a loopback. */
    void setLiveLoopback (int firstUnitSocket);
    int liveLoopback() noexcept;
    bool isLoopbackUnit (int unitSocket) noexcept;
    bool isLoopback (int rigSocket) noexcept;

    /** What the screens call rig socket r: "In 1" for the unit's first input ("Loop 1" and "Loop 2" for the Scarlett's Loopback). `word` replaces "In" ("Input", "Socket"). */
    juce::String label (int rigSocket, const juce::String& word = "In");
    /** The first `count` rig sockets in the unit's order (In 1, In 2, ...): for every list Tom picks a socket from. */
    std::vector<int> inUnitOrder (int count);

    /** Tom's choice: true (as at a fresh start) = a Scarlett gets the Scarlett layout. Kept in input-patch.txt. */
    juce::File settingsFile();
    bool loadScarlettWanted (const juce::File& = settingsFile());
    void saveScarlettWanted (bool, const juce::File& = settingsFile());

    /** For the report, where the rig's own number matters too: "socket 8", or "socket 8 (In 1)" while the layout moves it. */
    juce::String reportName (int rigSocket);

    /** For the report: "Inputs: Scarlett layout (In 1 -> rig socket 8, ...)". */
    juce::String reportLine();
}

} // namespace gigrig
