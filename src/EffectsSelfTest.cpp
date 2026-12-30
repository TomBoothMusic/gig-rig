#include "AmpModels.h"
#include "AudioEngine.h"
#include "Responses.h"
#include "SongBook.h"
#include "effects/EffectChecks.h"
#include "effects/ir/IrTools.h"

#include <random>

#include <cmath>
#include <functional>

// Checks for the effects stage, run by the automatic builds (GigRig --self-test).
// The effects themselves are checked in src/effects/EffectChecks.cpp; this file checks
// the rack inside the engine: routing, listening, the looper's feed, saving, the
// feedback guard, pedal switches, the amp capture, the test take, the response maker and the
// starter presets.

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;
    constexpr double rate = 96000.0;
    constexpr int block = 64;
    constexpr double twoPi = 6.283185307179586;

    struct Bench
    {
        AudioEngine engine;
        std::vector<std::vector<float>> ins, outs;
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        juce::int64 t = 0;

        Bench()
        {
            engine.openSimulated (rate, block, 16, 16);
            ins.assign (16, std::vector<float> (block, 0.0f));
            outs.assign (16, std::vector<float> (block, 0.0f));
            for (auto& v : ins)  inPtrs.push_back (v.data());
            for (auto& v : outs) outPtrs.push_back (v.data());
        }

        /** Plays blocks; fill(i, t) writes the inputs for sample i at time t. Returns what return r carried. */
        std::vector<float> play (int blocks, int returnIndex, const std::function<void (int, juce::int64)>& fill)
        {
            std::vector<float> heard;
            const auto o = returnToOutput (returnIndex, 16);

            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < block; ++i)
                    fill (i, t++);

                engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, block);
                heard.insert (heard.end(), outs[(size_t) o].begin(), outs[(size_t) o].end());
            }

            return heard;
        }
    };

    double rms (const std::vector<float>& x, size_t from = 0)
    {
        double s = 0.0;
        for (size_t i = from; i < x.size(); ++i) s += (double) x[i] * x[i];
        return x.size() > from ? std::sqrt (s / (double) (x.size() - from)) : 0.0;
    }

    fx::ChainModel boostOnly (float db)
    {
        fx::ChainModel m;
        m.slots.push_back ({ "boost", true, { { "boost", db }, { "bright", 0.0f } }, {} });
        return m;
    }
}

void runEffectsSelfTest (const Check& check)
{
    // ---- the amp models built into the app: installed into a folder of their own ----
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test amp models");
        dir.deleteRecursively();
        const int wrote = ampmodels::setUp (dir);
        const auto list = ampmodels::names (dir);
        check (wrote == 3 && list.size() == 3 && list.contains (ampmodels::defaultName()),
               "amp models: the three built-in Dream '65 models are copied into the models folder (" + list.joinIntoString (", ") + ")");
        check (ampmodels::setUp (dir) == 0, "amp models: starting again leaves models that are already there alone");
    }

    // ---- every effect, the chain and the oversampler ----
    for (const auto& [name, text] : starterpresets::all())
        if (name == "Starter - Acoustic")
            check (! text.contains ("slot=chorus"), "starter: the acoustic starter has no chorus in it (Tom, 30 Nov 2026)");

    fx::runEffectChecks ([&check] (bool ok, const std::string& what) { check (ok, "effects: " + juce::String (what)); });

    // ---- the rack inside the engine ----
    {
        Bench b;
        auto& rack = b.engine.effects();
        const auto sine = [&b] (int i, juce::int64 t)
        {
            b.ins[9][(size_t) i] = (float) (0.1 * std::sin (twoPi * 220.0 * (double) t / rate));
            b.ins[8][(size_t) i] = (float) (0.05 * std::sin (twoPi * 330.0 * (double) t / rate));
        };

        rack.setEnabled (false);
        const auto off = b.play (300, 2, sine);
        check (rms (off) == 0.0, "effects: switched off, nothing comes out on the returns");
        check (rack.looperInputs (b.inPtrs.data(), 16)[9] == b.inPtrs[9], "effects: switched off, the looper hears the socket itself");

        rack.setEnabled (true);
        check (rack.routing (1).reference == 7, "effects: a new chain compares with socket 8 (where the board and the Dream come back)");

        // Tap tempo: four taps half a second apart give 120 bpm; a loop's tempo wins over taps.
        for (double ms : { 10000.0, 10500.0, 11000.0, 11500.0 })
            rack.tap (ms);
        // With no audio device running nothing calls setTempo: the tap must show all the same (Tom, 7 Dec 2026, no interface on the laptop).
        check (std::abs (rack.effectsTempo() - 120.0) < 0.01 && std::abs (rack.tappedTempo() - 120.0) < 0.01 && rack.tempoText().contains ("tapped"),
               "effects: a tapped tempo shows at once, with no audio running (" + rack.tempoText() + ")");
        rack.setTempo (0.0);
        check (std::abs (rack.effectsTempo() - 120.0) < 0.01 && rack.tempoText().contains ("tapped"),
               "effects: tapping every half second sets 120 bpm for synced delays (" + rack.tempoText() + ")");
        rack.tap (11520.0);     // a switch bounce is ignored
        rack.setTempo (0.0);
        check (std::abs (rack.effectsTempo() - 120.0) < 0.01, "effects: a bounce 20 ms after a tap is ignored");
        rack.setTempo (96.0);
        check (std::abs (rack.effectsTempo() - 96.0) < 0.01 && rack.tempoText().contains ("looper"),
               "effects: once a loop sets the tempo, the delays follow the loop (" + rack.tempoText() + ")");
        rack.tap (20000.0); rack.tap (20750.0);      // after a long gap: two fresh taps, 80 bpm
        check (std::abs (rack.effectsTempo() - 96.0) < 0.01 && rack.tappedTempo() == 0.0, "effects: while a loop sets the tempo a tap does not take it over, and the screens are told of no tapped tempo");
        rack.setTempo (0.0);
        check (std::abs (rack.effectsTempo() - 80.0) < 0.01, "effects: after a pause, two fresh taps start a new tempo (" + rack.tempoText() + ")");
        rack.chain (0).setModel (boostOnly (6.0f));
        auto r = rack.routing (0);
        r.on = true;
        r.source = 9;
        r.out = { 2, true };
        r.looperHears = -2;
        r.reference = -1;
        r.listen = EffectsRack::Listen::effects;
        r.trimDb = 0.0f;
        rack.setRouting (0, r);

        const auto onA = b.play (600, 2, sine);
        const auto onB = b.play (300, 3, sine);
        const double gainDb = 20.0 * std::log10 (rms (onA, onA.size() / 2) / (0.1 / std::sqrt (2.0)));
        check (std::abs (gainDb - 6.0) < 0.3, "effects: a 6 dB boost on socket 10 comes out 6 dB louder on return 3 (" + juce::String (gainDb, 2) + " dB)");
        check (rms (onB) > 0.1, "effects: and on return 4, the other half of the pair");

        const float* fed = rack.looperInputs (b.inPtrs.data(), 16)[9];
        double worst = 0.0;
        for (int i = 0; i < block; ++i)
            worst = juce::jmax (worst, (double) std::abs (fed[i] - b.outs[(size_t) returnToOutput (3, 16)][(size_t) i]));
        check (fed != b.inPtrs[9] && worst < 1.0e-6, "effects: the looper hears the effected sound in place of socket 10");

        rack.setListen (0, EffectsRack::Listen::dry);
        b.play (40, 2, sine);
        const auto dry = b.play (100, 2, sine);
        double dryErr = 0.0;
        for (size_t i = 0; i < dry.size(); ++i)
        {
            const auto tt = b.t - (juce::int64) dry.size() + (juce::int64) i;
            dryErr = juce::jmax (dryErr, std::abs ((double) dry[i] - 0.1 * std::sin (twoPi * 220.0 * (double) tt / rate)));
        }
        check (dryErr < 1.0e-5, "effects: Listen to Dry passes the socket straight through");

        r = rack.routing (0);
        r.reference = 8;
        r.listen = EffectsRack::Listen::reference;
        rack.setRouting (0, r);
        b.play (40, 2, sine);
        const auto refHeard = b.play (100, 2, sine);
        check (std::abs (rms (refHeard) - 0.05 / std::sqrt (2.0)) < 1.0e-3, "effects: Listen to Reference plays the real pedal on socket 9");

        rack.toggleListen (0);
        check (rack.routing (0).listen == EffectsRack::Listen::effects, "effects: A/B goes from the reference back to the effects");
        rack.toggleListen (0);
        check (rack.routing (0).listen == EffectsRack::Listen::reference, "effects: and back to the reference");

        rack.setListen (0, EffectsRack::Listen::effects);
        rack.takeLevels (0);
        b.play (1500, 2, sine);
        const auto lv = rack.takeLevels (0);
        check (lv.playedSeconds > 0.8 && std::abs ((lv.effectsDb - lv.compareDb) - (20.0 * std::log10 (2.0 * 0.1 / 0.05))) < 0.5,
               "effects: the level match hears the effects " + juce::String (lv.effectsDb - lv.compareDb, 1) + " dB above the reference");

        // Saved and loaded again, everything the same.
        rack.setPedalAssign (0, { 10, 0, 11 });
        const auto text = rack.stateText();
        EffectsRack other;
        other.loadStateText (text);
        check (other.stateText() == text, "effects: the rack's memory reads back exactly as it was saved");

        // Pedal switches.
        rack.setPedalAssign (0, { 10, 0, 0 });
        check (rack.takePedal (10, true) && ! rack.takePedal (3, true), "effects: CTL4 goes to the effects when chosen, other switches stay with the looper");
        check (rack.pedalUse (10) == "chain 1 A/B" && rack.pedalUse (3).isEmpty(),
               "effects: the Looper tab is told what the effects do with CTL4 (\"" + rack.pedalUse (10) + "\"), and nothing for a switch the looper still has");
        rack.setPedalAssign (1, { 8, 2, 6 });
        check (rack.pedalUse (8) == "chain 3 wah sweep while held" && rack.takePedal (8, true) && rack.takePedal (8, false),
               "effects: a switch on a second row is named too, and it is the same switch the effects really take");
        // Two rows on one switch both act: one press swaps two chains (Tom, 27 Nov 2026: bass on, electric off).
        rack.setPedalAssign (1, { 10, 2, 1 });
        rack.setPedalAssign (2, { 10, 1, 1 });
        check (rack.pedalUse (10) == "chain 1 A/B + chain 3 chain on/off + chain 2 chain on/off" && rack.takePedal (10, true) && rack.takePedal (10, false),
               "effects: three rows on one switch are all named on its tile, so all three act on one press (\"" + rack.pedalUse (10) + "\")");
        rack.setPedalAssign (2, { -1, 0, 0 });
        rack.setPedalAssign (1, { -1, 0, 0 });
        // FX switches by looper bank (Tom, 27 Dec 2026): Bank 2 is Bank 1 unless a switch has rows of its own for Bank 2.
        {
            rack.setLoopBank (1);
            check (rack.pedalUse (10) == "chain 1 A/B" && rack.takePedal (10, true) && rack.takePedal (10, false),
                   "effects: in Bank 2 a switch with no Bank 2 rows does what it does in Bank 1");
            rack.setPedalAssign (1, { 10, 2, 1, EffectsRack::bankOwn });
            rack.setPedalAssign (2, { 4, 0, EffectsRack::actionFree, EffectsRack::bankOwn });
            rack.setPedalAssign (3, { 4, 1, 1 });
            check (rack.pedalUse (10) == "chain 3 chain on/off" && rack.pedalUseIn (10, 0) == "chain 1 A/B",
                   "effects: a switch with its own Bank 2 row does only that in Bank 2 and Bank 1's job in Bank 1 (\"" + rack.pedalUse (10) + "\")");
            check (! rack.takePedal (4, true) && ! rack.takePedal (4, false) && rack.pedalUse (4).isEmpty() && rack.pedalUseIn (4, 0) == "chain 2 chain on/off",
                   "effects: \"free\" in Bank 2 gives the switch back to the looper there, and Bank 1 keeps its effect");
            check ((rack.switchesTaken() & (1u << 4)) != 0, "effects: the looper's safety check sees a switch the effects hold in either bank");
            {
                // Bank by bank (28 Dec 2026), and the same answer for rows judged before they are set (fx.switches).
                std::vector<EffectsRack::PedalAssign> all;
                for (int i = 0; i < EffectsRack::numPedalAssigns; ++i)
                    if (const auto a = rack.pedalAssign (i); a.sw >= 0)
                        all.push_back (a);
                const auto notBass = ~(1u << (unsigned) bass::bassSwitch);
                check ((rack.switchesTakenIn (0) & (1u << 4)) != 0 && (rack.switchesTakenIn (1) & (1u << 4)) == 0
                         && (rack.switchesTakenIn (0) & (1u << 10)) != 0 && (rack.switchesTakenIn (1) & (1u << 10)) != 0
                         && (rack.switchesTakenIn (0) & notBass) == (EffectsRack::switchesTakenBy (all, 0) & notBass)
                         && (rack.switchesTakenIn (1) & notBass) == (EffectsRack::switchesTakenBy (all, 1) & notBass),
                       "effects: the safety check is told which switches the effects hold bank by bank: one that is free in Bank 2 is the looper's there");
            }
            const auto text = rack.stateText();
            EffectsRack other;
            other.loadStateText (text);
            check (other.stateText() == text && other.pedalAssign (1).bank == EffectsRack::bankOwn && other.pedalAssign (0).bank == 0,
                   "effects: Bank 2 rows read back from the rack's memory as Bank 2 rows, the others as before");
            rack.setLoopBank (0);
            check (rack.pedalUse (10) == "chain 1 A/B" && rack.takePedal (4, true) && rack.takePedal (4, false),
                   "effects: back in Bank 1, every switch does its Bank 1 job again");
            for (int i = 1; i <= 3; ++i)
                rack.setPedalAssign (i, { -1, 0, 0 });
        }
        rack.setEnabled (false);
        check (! rack.takePedal (10, true) && rack.pedalUse (10).isEmpty(), "effects: with the effects off, CTL4 goes back to the looper and its tile says so");
        rack.setEnabled (true);
        rack.setPedalAssign (0, { -1, 0, 0 });

        // The amp's Vibrato on a switch (30 Dec 2026): the amp's own footswitch. The amp stays on and only its Vibrato
        // setting flips; a chain with no amp is left alone.
        {
            const auto before = rack.chain (0).model();
            fx::ChainModel am;
            am.slots.push_back ({ "boost", true, {}, {} });
            am.slots.push_back ({ "amp", true, {}, {} });
            rack.chain (0).setModel (am);
            rack.setPedalAssign (0, { 5, 0, EffectsRack::actionAmpVibrato });
            const auto slot = [&rack] { return rack.chain (0).model().slots[1]; };
            const bool startsOff = rack.ampVibratoOn (0) == 0 && rack.pedalToggleState (rack.pedalAssign (0)) == 0;
            // A press is the effects' and its work is posted to the message thread: the work itself is made here.
            const bool taken = rack.takePedal (5, true) && rack.takePedal (5, false);
            rack.doPedalAction (rack.pedalAssign (0));
            const bool nowOn = rack.ampVibratoOn (0) == 1 && slot().param ("vibrato", 0.0f) == 1.0f && slot().on && rack.chain (0).model().slots[0].on
                             && rack.pedalToggleState (rack.pedalAssign (0)) == 1 && rack.ampNote.contains ("Vibrato on");
            rack.doPedalAction (rack.pedalAssign (0));
            const bool offAgain = rack.ampVibratoOn (0) == 0 && rack.ampNote.contains ("Vibrato off") && slot().on && rack.pedalUse (5) == "chain 1 amp vibrato on/off";
            fx::ChainModel none;
            none.slots.push_back ({ "boost", true, {}, {} });
            rack.chain (0).setModel (none);
            rack.doPedalAction (rack.pedalAssign (0));
            const bool noAmp = rack.ampVibratoOn (0) == -1 && rack.chain (0).model().slots.size() == 1 && rack.chain (0).model().slots[0].on
                             && rack.pedalToggleState (rack.pedalAssign (0)) == -1;
            check (startsOff && taken && nowOn && offAgain && noAmp,
                   "effects: a switch given the amp's Vibrato flips that one setting of the chain's amp, as the amp's own footswitch does: the amp and the rest of the chain stay on, and a chain with no amp is left alone");
            rack.setPedalAssign (0, { -1, 0, 0 });
            rack.chain (0).setModel (before);
            rack.ampNote.clear();
        }

        // A held switch bends the whammy: toe on the press, heel on the release.
        {
            const auto before = rack.chain (0).model();
            fx::ChainModel wm;
            wm.slots.push_back ({ "boost", true, {}, {} });
            wm.slots.push_back ({ "whammy", true, {}, {} });
            rack.chain (0).setModel (wm);
            const bool down = rack.bendWhammy (0, true);
            const float toe = rack.chain (0).model().slots[1].param ("pedal", -1.0f);
            rack.bendWhammy (0, false);
            const float heel = rack.chain (0).model().slots[1].param ("pedal", -1.0f);
            rack.setPedalAssign (0, { 10, 0, 3 });
            const bool taken = rack.takePedal (10, true) && rack.takePedal (10, false);
            rack.setPedalAssign (0, { -1, 0, 0 });
            rack.chain (0).setModel (before);
            check (down && toe > 99.9f && std::abs (heel) < 0.1f && taken && ! rack.bendWhammy (0, true),
                   "effects: a held switch puts the whammy's pedal at the toe and letting go brings it back to the heel");
        }

        // One pedal position moves the volume pedal in every chain (the electric's, and the acoustic's reversed one).
        {
            const auto before0 = rack.chain (0).model(), before1 = rack.chain (1).model();
            fx::ChainModel electric, acoustic;
            electric.slots.push_back ({ "boost", true, {}, {} });
            electric.slots.push_back ({ "volume", true, {}, {} });
            acoustic.slots.push_back ({ "volume", true, { { "reverse", 1.0f } }, {} });
            rack.chain (0).setModel (electric);
            rack.chain (1).setModel (acoustic);
            const int moved = rack.moveVolumePedals (30.0f);
            const float e = rack.chain (0).model().slots[1].param ("pedal", -1.0f), a = rack.chain (1).model().slots[0].param ("pedal", -1.0f);
            const bool stillReversed = rack.chain (1).model().slots[0].param ("reverse", 0.0f) > 0.5f;
            rack.chain (0).setModel (before0);
            rack.chain (1).setModel (before1);
            check (moved == 2 && std::abs (e - 30.0f) < 0.01f && std::abs (a - 30.0f) < 0.01f && stillReversed && rack.moveVolumePedals (50.0f) == 0,
                   "effects: one pedal position moves the volume pedal in every chain, so the electric's and the acoustic's reversed one work as a blend");
        }

        // A held switch stands in for the expression pedal until there is one (Tom, 27 Nov 2026): toe down while held.
        {
            const auto before0 = rack.chain (0).model(), before1 = rack.chain (1).model();
            fx::ChainModel electric, acoustic;
            electric.slots.push_back ({ "volume", true, {}, {} });
            acoustic.slots.push_back ({ "volume", true, { { "reverse", 1.0f } }, {} });
            rack.chain (0).setModel (electric);
            rack.chain (1).setModel (acoustic);
            rack.setPedalAssign (0, { 10, 0, EffectsRack::actionPedalToe });
            const bool taken = rack.takePedal (10, true) && rack.takePedal (10, false, true) && rack.takePedal (10, false);
            const auto tile = rack.pedalUse (10);
            rack.moveExpressionPedal (100.0f);       // what the press does once the screen's thread gets to it
            const float toeE = rack.chain (0).model().slots[0].param ("pedal", -1.0f), toeA = rack.chain (1).model().slots[0].param ("pedal", -1.0f);
            rack.moveExpressionPedal (0.0f);         // and the release
            const float heelE = rack.chain (0).model().slots[0].param ("pedal", -1.0f);
            rack.setPedalAssign (0, { 10, 0, 0 });
            rack.chain (0).setModel (before0);
            rack.chain (1).setModel (before1);
            check (taken && tile == "pedal toe down while held" && toeE > 99.9f && toeA > 99.9f && std::abs (heelE) < 0.1f,
                   "effects: a switch can stand in for the expression pedal: toe down while held (electric full, the reversed acoustic off), heel down when let go");
        }

        // The toe switch: electric to full, acoustic off, the chain's wah on and worked by the pedal; again, and the blend is back.
        {
            const auto before0 = rack.chain (0).model(), before1 = rack.chain (1).model();
            fx::ChainModel electric, acoustic;
            electric.slots.push_back ({ "wah", false, {}, {} });
            electric.slots.push_back ({ "volume", true, { { "curve", 1.0f } }, {} });
            acoustic.slots.push_back ({ "volume", true, { { "reverse", 1.0f }, { "curve", 1.0f } }, {} });
            rack.chain (0).setModel (electric);
            rack.chain (1).setModel (acoustic);
            const auto pedalOf = [&rack] (int c, int k) { return rack.chain (c).model().slots[(size_t) k].param ("pedal", -1.0f); };

            rack.moveExpressionPedal (40.0f);
            const bool blended = std::abs (pedalOf (0, 1) - 40.0f) < 0.01f && std::abs (pedalOf (1, 0) - 40.0f) < 0.01f;

            rack.setPedalAssign (0, { 10, 0, 9 });
            const bool taken = rack.takePedal (10, true);
            rack.doPedalAction ({ 10, 0, 9 });
            const bool full = rack.toeSwitchOn() && pedalOf (0, 1) > 99.9f && pedalOf (1, 0) > 99.9f && rack.chain (0).model().slots[0].on;
            rack.moveExpressionPedal (70.0f);
            const bool wahMoves = std::abs (pedalOf (0, 0) - 70.0f) < 0.01f && pedalOf (0, 1) > 99.9f;
            const bool says = rack.pedalText().contains ("toe switch (ON");

            rack.doPedalAction ({ 10, 0, 9 });
            const bool back = ! rack.toeSwitchOn() && ! rack.chain (0).model().slots[0].on && std::abs (pedalOf (0, 1) - 40.0f) < 0.01f && std::abs (pedalOf (1, 0) - 40.0f) < 0.01f;
            rack.setPedalAssign (0, { -1, 0, 0 });
            rack.chain (0).setModel (before0);
            rack.chain (1).setModel (before1);
            check (blended && taken && full && wahMoves && says && back,
                   "effects: the toe switch puts the electric at full and the acoustic off, switches the chain's wah on and gives it the pedal; pressed again the wah goes off and the blend is back where it was");
        }

        // A held switch rocks the wah: toe on the press, heel on the release.
        {
            const auto before = rack.chain (0).model();
            fx::ChainModel wm;
            wm.slots.push_back ({ "wah", true, {}, {} });
            wm.slots.push_back ({ "boost", true, {}, {} });
            rack.chain (0).setModel (wm);
            const bool down = rack.sweepWah (0, true);
            const float toe = rack.chain (0).model().slots[0].param ("pedal", -1.0f);
            rack.sweepWah (0, false);
            const float heel = rack.chain (0).model().slots[0].param ("pedal", -1.0f);
            rack.setPedalAssign (0, { 10, 0, 6 });
            const bool taken = rack.takePedal (10, true) && rack.takePedal (10, false);
            const bool says = rack.pedalText().contains ("wah sweep while held");
            rack.setPedalAssign (0, { -1, 0, 0 });
            const bool notTheWhammy = ! rack.bendWhammy (0, true);
            rack.chain (0).setModel (before);
            check (down && toe > 99.9f && std::abs (heel) < 0.1f && taken && says && notTheWhammy && ! rack.sweepWah (0, true),
                   "effects: a held switch puts the wah's pedal at the toe and letting go brings it back to the heel");
        }

        // The same switch rocks the circuit wah (30 Dec 2026): it has the first wah's "pedal".
        {
            const auto before = rack.chain (0).model();
            fx::ChainModel wm;
            wm.slots.push_back ({ "boost", true, {}, {} });
            wm.slots.push_back ({ "circuitwah", true, {}, {} });
            rack.chain (0).setModel (wm);
            const bool down = rack.sweepWah (0, true);
            const float toe = rack.chain (0).model().slots[1].param ("pedal", -1.0f);
            rack.sweepWah (0, false);
            const float heel = rack.chain (0).model().slots[1].param ("pedal", -1.0f);
            rack.chain (0).setModel (before);
            check (down && toe > 99.9f && std::abs (heel) < 0.1f,
                   "effects: a held switch rocks the circuit wah as it rocks the first wah (toe on the press, heel on letting go)");
        }

        // A held switch works a delay throw: Catching on the press, Ready on the release.
        {
            const auto before = rack.chain (0).model();
            fx::ChainModel tm;
            tm.slots.push_back ({ "boost", true, {}, {} });
            tm.slots.push_back ({ "digitaldelay", true, {}, {} });
            rack.chain (0).setModel (tm);
            const float off = rack.chain (0).model().slots[1].param ("throw", 0.0f);
            const bool held = rack.holdThrow (0, true);
            const float catching = rack.chain (0).model().slots[1].param ("throw", -1.0f);
            rack.holdThrow (0, false);
            const float ready = rack.chain (0).model().slots[1].param ("throw", -1.0f);
            rack.setPedalAssign (0, { 10, 0, 5 });
            const bool taken = rack.takePedal (10, true) && rack.takePedal (10, false);
            const bool says = rack.pedalText().contains ("delay throw while held");
            rack.setPedalAssign (0, { -1, 0, 0 });
            rack.chain (0).setModel (before);
            check (std::abs (off) < 0.1f && held && std::abs (catching - 2.0f) < 0.1f && std::abs (ready - 1.0f) < 0.1f && taken && says && ! rack.holdThrow (0, true),
                   "effects: a held switch makes the chain's delay catch what is sung (a throw), and letting go leaves it ringing out and clean");
        }

        // A held switch works the harmony: Singing on the press, Ready on the release, and a
        // harmony that the song left switched off is switched on by the first press.
        {
            const auto before = rack.chain (0).model();
            fx::ChainModel hm;
            hm.slots.push_back ({ "boost", true, {}, {} });
            hm.slots.push_back ({ "harmony", false, {}, {} });
            rack.chain (0).setModel (hm);
            const bool held = rack.holdHarmony (0, true);
            const bool nowOn = rack.chain (0).model().slots[1].on;
            const float singing = rack.chain (0).model().slots[1].param ("hold", -1.0f);
            rack.holdHarmony (0, false);
            const float ready = rack.chain (0).model().slots[1].param ("hold", -1.0f);
            const bool stillOn = rack.chain (0).model().slots[1].on;
            rack.setPedalAssign (0, { 10, 0, 8 });
            // Held past 2 seconds: the pedal's "hold" news goes to the effects as "still down",
            // not as a release (build 88 cut the harmony, and swept the wah back, at 2 seconds).
            rack.holdHarmony (0, true);
            const bool holdTaken = rack.takePedal (10, false, true);
            const bool keepsSinging = std::abs (rack.chain (0).model().slots[1].param ("hold", -1.0f) - 2.0f) < 0.1f;
            rack.holdHarmony (0, false);
            check (holdTaken && keepsSinging && ! rack.takePedal (3, false, true),
                   "effects: a switch held for longer than 2 seconds keeps the harmony singing (the looper's 'held' signal is not a release)");
            const bool taken = rack.takePedal (10, true) && rack.takePedal (10, false);
            const bool says = rack.pedalText().contains ("harmony while held");
            rack.setPedalAssign (0, { -1, 0, 0 });
            rack.chain (0).setModel (before);
            check (held && nowOn && stillOn && std::abs (singing - 2.0f) < 0.1f && std::abs (ready - 1.0f) < 0.1f && taken && says && ! rack.holdHarmony (0, true),
                   "effects: a held switch makes the chain's harmony sing, letting go silences it, and a harmony left switched off is switched on by the first press");
        }

        // The SONG knob turned while a harmony switch is held changes the key (Tom, 17 Dec 2026), round from B to C;
        // an on/off switch held to change the key is put back as it was when let go; with no harmony switch down nothing changes.
        {
            const auto before = rack.chain (0).model();
            fx::ChainModel hm;
            hm.slots.push_back ({ "boost", true, {}, {} });
            hm.slots.push_back ({ "harmony", true, { { "key", 7.0f } }, {} });       // G
            rack.chain (0).setModel (hm);
            const auto keyNow = [&rack] { return (int) std::lround (rack.chain (0).model().slots[1].param ("key", -1.0f)); };

            rack.setPedalAssign (0, { 10, 0, 11 });     // the harmony slot's on/off
            const bool upNothing = rack.turnHeldHarmonyKey (2).isEmpty() && keyNow() == 7;
            rack.takePedalNow (10, true, 0.0);          // press: switched off
            const bool pressedOff = ! rack.chain (0).model().slots[1].on;
            const auto line = rack.turnHeldHarmonyKey (2);
            const bool toA = keyNow() == 9 && line.contains ("A / F#m");
            rack.turnHeldHarmonyKey (3);                // A, Bb, B, then round to C
            const bool wraps = keyNow() == 0;
            rack.turnHeldHarmonyKey (-1);
            const bool back = keyNow() == 11;
            rack.takePedalNow (10, false, 0.0);
            const bool putBack = rack.chain (0).model().slots[1].on;
            const bool releasedNothing = rack.turnHeldHarmonyKey (1).isEmpty() && keyNow() == 11;
            rack.takePedalNow (10, true, 0.0);          // an ordinary press with no turn still switches it
            rack.takePedalNow (10, false, 0.0);
            const bool ordinary = ! rack.chain (0).model().slots[1].on;

            rack.setPedalAssign (0, { 10, 0, 8 });      // the harmony while held
            rack.takePedalNow (10, true, 0.0);
            rack.turnHeldHarmonyKey (1);
            const bool heldKey = keyNow() == 0;
            rack.takePedalNow (10, false, 0.0);
            const bool heldOn = rack.chain (0).model().slots[1].on;

            rack.setPedalAssign (0, { 10, 0, 10 });     // the boost's switch is no harmony switch
            rack.takePedalNow (10, true, 0.0);
            const bool otherNothing = rack.turnHeldHarmonyKey (1).isEmpty() && keyNow() == 0;
            rack.takePedalNow (10, false, 0.0);

            rack.setPedalAssign (0, { -1, 0, 0 });
            rack.chain (0).setModel (before);
            check (upNothing && pressedOff && toA && wraps && back && putBack && releasedNothing && ordinary && heldKey && heldOn && otherNothing,
                   "effects: the SONG knob turned while a harmony switch is held changes its key round the twelve, an on/off switch held for it is put back on release, and with no harmony switch down nothing changes");
        }

        // The feedback guard.
        rack.chain (0).setModel (boostOnly (24.0f));
        r = rack.routing (0);
        r.listen = EffectsRack::Listen::effects;
        r.trimDb = 24.0f;
        rack.setRouting (0, r);
        b.play (600, 2, [&b] (int i, juce::int64 t) { b.ins[9][(size_t) i] = (t / 100) % 2 == 0 ? 0.9f : -0.9f; });
        check (rack.guardTripped (0), "effects: a howl (output stuck at full level) trips the feedback guard");
        const auto after = b.play (50, 2, sine);
        check (rms (after) == 0.0, "effects: and the chain goes quiet");
        rack.clearGuard (0);
    }

    // ---- processor use of a busy chain ----
    {
        Bench b;
        auto& rack = b.engine.effects();
        rack.setEnabled (true);
        fx::ChainModel m;
        for (const auto* id : { "boost", "ts", "bd", "klon", "marshall" })
            m.slots.push_back ({ id, true, {}, {} });
        rack.chain (0).setModel (m);
        auto r = rack.routing (0);
        r.on = true;
        rack.setRouting (0, r);
        fx::ChainModel bass;
        bass.slots.push_back ({ "bass9", true, {}, {} });
        rack.chain (1).setModel (bass);
        auto r1 = rack.routing (1);
        r1.on = true;
        r1.source = 8;
        r1.out = { 4, true };
        rack.setRouting (1, r1);

        const auto fill = [&b] (int i, juce::int64 t)
        {
            b.ins[9][(size_t) i] = (float) (0.2 * std::sin (twoPi * 196.0 * (double) t / rate));
            b.ins[8][(size_t) i] = (float) (0.2 * std::sin (twoPi * 110.0 * (double) t / rate));
        };
        b.play (200, 2, fill);
        const auto start = juce::Time::getMillisecondCounterHiRes();
        b.play (1500, 2, fill);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - start;
        const auto percent = ms / 1000.0 * 100.0;   // 1500 blocks of 64 at 96 kHz = 1 second
        check (percent < 40.0, "effects: five drives in a row plus the Bass9 copy, with the looper, use "
                               + juce::String (percent, 1) + "% of the time available (under 40%)");
    }

    // ---- the test take: record once, then hear it round and round through the chains ----
    {
        Bench b;
        auto& rack = b.engine.effects();
        check (rack.startTake().isNotEmpty(), "test take: will not start while the effects are off (it says why)");
        rack.setEnabled (true);
        check (rack.startTake().isNotEmpty() && rack.takeState() == EffectsRack::TakeState::none, "test take: will not start with no chain switched on (it says why)");

        rack.chain (0).setModel (boostOnly (6.0f));
        rack.chain (1).setModel (boostOnly (0.0f));
        rack.chain (2).setModel (boostOnly (0.0f));
        for (int c = 0; c < 3; ++c)
        {
            auto r = rack.routing (c);
            r.on = c < 2;                   // chain 3 is off while recording, so it stays live later
            r.source = 9 - c;               // sockets 10, 9 and 8
            r.out = { 2 + c * 2, false };   // returns 3, 5 and 7
            r.reference = -1;
            r.looperHears = -2;
            r.listen = EffectsRack::Listen::effects;
            r.trimDb = 0.0f;
            rack.setRouting (c, r);
        }

        const auto silent = [&b] (int i, juce::int64) { b.ins[9][(size_t) i] = b.ins[8][(size_t) i] = b.ins[7][(size_t) i] = 0.0f; };
        const auto playing = [&b] (int i, juce::int64 t)
        {
            b.ins[9][(size_t) i] = (float) (0.1 * std::sin (twoPi * 220.0 * (double) t / rate));
            b.ins[8][(size_t) i] = (float) (0.05 * std::sin (twoPi * 330.0 * (double) t / rate));
            b.ins[7][(size_t) i] = 0.0f;
        };

        check (rack.startTake().isEmpty() && rack.takeState() == EffectsRack::TakeState::recording, "test take: starts recording");
        b.play (450, 2, silent);        // 0.3 s before the first note
        b.play (1500, 2, playing);      // 1 s of playing
        b.play (1500, 2, silent);       // 1 s after the last
        check (std::abs (rack.takeSeconds() - 2.3) < 0.01, "test take: counts up while recording (" + juce::String (rack.takeSeconds(), 2) + " s)");
        rack.stopTake();
        check (rack.takeState() == EffectsRack::TakeState::ready && rack.takeHolds (0) && rack.takeHolds (1) && ! rack.takeHolds (2),
               "test take: holds the two chains that were on, and not the one that was off");
        check (std::abs (rack.takeSeconds() - 1.7) < 0.02, "test take: the silence before the first note and after the last is trimmed to a breath ("
                                                           + juce::String (rack.takeSeconds(), 2) + " s kept of 2.8)");

        // Played back with nothing plugged in: chain 1 gets its guitar back, 6 dB up, and chain 2 its own part.
        check (rack.playTake().isEmpty() && rack.takeState() == EffectsRack::TakeState::playing, "test take: plays");
        b.play (200, 2, silent);
        const auto one = b.play (1100, 2, silent);
        b.t -= 1100 * block;
        const double want = 0.1 * 2.0 / std::sqrt (2.0);
        std::vector<float> middle (one.begin() + 2000, one.begin() + 60000);
        check (std::abs (rms (middle) / want - 1.0) < 0.05, "test take: chain 1 hears its guitar from the take in place of its socket, through its effects (6 dB up: "
                                                           + juce::String (20.0 * std::log10 (rms (middle) / (0.1 / std::sqrt (2.0))), 2) + " dB)");
        b.engine.effects().takeInputPeak (1);
        const auto two = b.play (800, 4, silent);
        check (rms (two) > 0.01 && rack.takeInputPeak (1) > 0.04f, "test take: chain 2 hears its own part at the same time, and its In meter shows it");
        const float* fed = rack.looperInputs (b.inPtrs.data(), 16)[9];
        check (fed != b.inPtrs[9], "test take: the looper hears the take through the effects too, as if it were played live");

        // Round and round: the whole take comes by again and again, with no click where it joins.
        const auto loops = b.play (6000, 2, silent);        // 4 seconds: more than two trips round
        float biggest = 0.0f;
        for (size_t i = 1; i < loops.size(); ++i) biggest = juce::jmax (biggest, std::abs (loops[i] - loops[i - 1]));
        const double steady = 0.2 * twoPi * 220.0 / rate;   // the biggest step the note itself makes
        std::vector<float> lateOn (loops.end() - 96000, loops.end());
        check (rms (lateOn) > 0.03 && biggest < steady * 2.0, "test take: it goes round and round without a click at the join (biggest step "
                                                              + juce::String (biggest, 4) + ", the note's own " + juce::String (steady, 4) + ")");

        // A chain that was off when the take was made stays live, to play or sing along.
        auto r3 = rack.routing (2);
        r3.on = true;
        rack.setRouting (2, r3);
        const auto live = b.play (600, 6, [&b] (int i, juce::int64 t) { b.ins[7][(size_t) i] = (float) (0.2 * std::sin (twoPi * 440.0 * (double) t / rate)); });
        check (std::abs (rms (live, live.size() / 2) - 0.2 / std::sqrt (2.0)) < 0.005, "test take: a chain that is not in the take stays live, to play along with it");

        rack.stopTake();
        b.play (40, 2, silent);
        check (rms (b.play (100, 2, silent)) == 0.0 && rack.takeState() == EffectsRack::TakeState::ready, "test take: stopped, the chains hear their sockets again and the take is kept");

        // Saved, loaded again, the same.
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test takes");
        folder.deleteRecursively();
        const auto file = folder.getChildFile ("A take.wav");
        const auto saveError = rack.saveTake (file);
        const double before = rack.takeSeconds();
        const auto loadError = rack.loadTake (file);
        check (saveError.isEmpty() && loadError.isEmpty() && std::abs (rack.takeSeconds() - before) < 0.001 && rack.takeHolds (0) && rack.takeHolds (1) && ! rack.takeHolds (2)
               && rack.takeName() == "A take",
               "test take: saved to a WAV and loaded again, it is the same take (" + rack.takeText() + ")" + saveError + loadError);
        rack.playTake();
        b.play (200, 2, silent);
        const auto again = b.play (1100, 2, silent);
        std::vector<float> middleAgain (again.begin() + 2000, again.begin() + 60000);
        check (std::abs (rms (middleAgain) / want - 1.0) < 0.05, "test take: and plays the same after loading");
        rack.stopTake();

        // One switch does it all: record, then keep it and play it round, then stop.
        const auto first = rack.takeStep();
        const bool recording = rack.takeState() == EffectsRack::TakeState::recording;
        b.play (1500, 2, playing);
        juce::File saved;
        const auto second = rack.takeStep();
        for (const auto& f : EffectsRack::takeFolder().findChildFiles (juce::File::findFiles, false, "*.wav"))
            if (f.getFileNameWithoutExtension() == rack.takeName())
                saved = f;
        const bool nowPlaying = rack.takeState() == EffectsRack::TakeState::playing;
        rack.takeStep();
        check (recording && nowPlaying && rack.takeState() == EffectsRack::TakeState::ready && saved.existsAsFile(),
               "test take: one pedal switch records, then keeps it and plays it round, then stops (\"" + first + "\" / \"" + second + "\")");
        saved.deleteFile();     // the self-test tidies up after itself

        rack.setPedalAssign (1, { 9, 0, 4 });
        check (rack.pedalText().contains ("test take") && rack.reportText().contains ("Test take \""), "test take: the report says which switch works it and what the take holds");
        folder.deleteRecursively();
    }

    // ---- the Bass9 copy beside the acoustic chain: two chains on one socket ----
    {
        Bench b;
        auto& rack = b.engine.effects();
        rack.setEnabled (true);
        rack.chain (0).setModel (boostOnly (0.0f));
        fx::ChainModel bass;
        bass.slots.push_back ({ "bass9", true, {}, {} });
        rack.chain (1).setModel (bass);

        auto r0 = rack.routing (0), r1 = rack.routing (1);
        r0.on = r1.on = true;
        r0.source = r1.source = 9;          // the acoustic's socket, for both
        r0.reference = r1.reference = -1;
        r0.out = { 2, false };
        r1.out = { 4, false };
        r0.looperHears = -2;
        r1.looperHears = 8;                 // the looper hears the bass where the real Bass9 is plugged in
        rack.setRouting (0, r0);
        rack.setRouting (1, r1);

        const auto guitar = [&b] (int i, juce::int64 t) { b.ins[9][(size_t) i] = (float) (0.2 * std::sin (twoPi * 110.0 * (double) t / rate)); };
        b.play (1500, 2, guitar);
        const auto acoustic = b.play (300, 2, guitar);
        const auto low = b.play (300, 4, guitar);
        const auto feed = rack.looperInputs (b.inPtrs.data(), 16);
        check (rms (acoustic) > 0.1 && rms (low) > 0.01 && feed[9] != b.inPtrs[9] && feed[8] != b.inPtrs[8] && feed[8] != feed[9],
               "effects: the acoustic chain and the Bass9 copy share the guitar's socket; the looper hears the guitar on socket 10 and the bass as socket 9");
    }

    // ---- the whole rig at once: electric, acoustic, vocal and bass chains, all full ----
    {
        // The longest response file the "ir" effect will play, so the acoustic chain is at its heaviest.
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test whole rig");
        folder.deleteRecursively();
        folder.createDirectory();
        const auto irFile = folder.getChildFile ("long.wav");
        {
            std::mt19937 gen (3);
            std::uniform_real_distribution<float> dist (-1.0f, 1.0f);
            fx::ir::Wav wav;
            wav.rate = 48000.0;
            wav.channels.emplace_back (5000);
            for (size_t i = 0; i < wav.channels[0].size(); ++i)
                wav.channels[0][i] = 0.05f * dist (gen) * (float) std::exp (-(double) i / 3000.0) + (i == 0 ? 0.5f : 0.0f);
            std::string error;
            fx::ir::writeWav (irFile.getFullPathName().toStdString(), wav, error);
        }

        Bench b;
        auto& rack = b.engine.effects();
        rack.setEnabled (true);

        const auto build = [&] (int c, int socket, std::initializer_list<const char*> ids)
        {
            fx::ChainModel m;
            for (const auto* id : ids)
            {
                fx::SlotModel slot { id, true, {}, {} };
                if (juce::String (id) == "ir")
                    slot.texts.push_back ({ "file", irFile.getFullPathName().toStdString() });
                m.slots.push_back (slot);
            }
            rack.chain (c).setModel (m);
            auto r = rack.routing (c);
            r.on = true;
            r.source = socket;
            r.reference = -1;
            r.out = { c * 2, true };
            rack.setRouting (c, r);
            return (int) m.slots.size();
        };

        int count = 0;
        count += build (0, 7, { "comp", "eq", "ts", "klon", "gate", "amp", "spring", "tremolo", "analogdelay", "digitaldelay", "chorus", "vibrato" });
        count += build (1, 9, { "ir", "body", "peq", "comp", "analogdelay", "chorus", "tremolo", "univibe", "room" });
        count += build (2, 5, { "peq", "comp", "harmony", "flanger", "digitaldelay", "tapedelay", "plate" });
        count += build (3, 9, { "bass9", "comp", "peq" });

        const auto fill = [&b] (int i, juce::int64 t)
        {
            b.ins[7][(size_t) i] = (float) (0.2 * std::sin (twoPi * 196.0 * (double) t / rate));
            b.ins[9][(size_t) i] = (float) (0.2 * std::sin (twoPi * 110.0 * (double) t / rate));
            b.ins[5][(size_t) i] = (float) (0.2 * std::sin (twoPi * 220.0 * (double) t / rate) + 0.05 * std::sin (twoPi * 440.0 * (double) t / rate));
        };
        b.play (300, 2, fill);
        // Best of five: one slow second on a shared build machine does not count against the rig.
        double best = 1.0e9, slowest = 0.0;
        for (int attempt = 0; attempt < 5; ++attempt)
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            b.play (1500, 2, fill);
            const auto took = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0 * 100.0;   // 1500 blocks of 64 at 96 kHz = 1 second
            best = juce::jmin (best, took);
            slowest = juce::jmax (slowest, took);
        }

        juce::String each;
        double sum = 0.0;
        bool allReport = true;
        for (int c = 0; c < 4; ++c)
        {
            const auto load = rack.chainLoad (c);
            sum += load.average;
            allReport = allReport && load.average > 0.0;
            each << (c == 0 ? "" : ", ") << juce::String (load.average * 100.0, 1) << "%";
        }

        // The build machines are slower than the rig will be and shared with other work, so this only
        // fails when the rig could not keep up at all. Tom's laptop and the rig PC are the real test:
        // the report there shows each chain's share while he plays.
        check (best < 100.0, "effects: the whole rig at once (" + juce::String (count) + " effects in an electric, an acoustic, a vocal and a bass chain, with the looper) uses "
                             + juce::String (best, 1) + "% of the time available on this build machine (it must keep up: under 100%)");
        // The chains' shares are running averages over about the last second, slow moments
        // included, so they are held against the slowest of the timed seconds and not the best
        // (comparing with the best failed on a busy build machine by under 1%). The chains are
        // part of the whole, so together they can never truly be more than the whole; the
        // allowance is for the average leaning on the most recent blocks.
        check (allReport && sum > 0.0 && sum * 100.0 < slowest * 1.5 + 5.0 && rack.reportText().contains ("Processor: this chain uses"),
               "effects: each chain reports its own share of the processor (" + each + "; together no more than the whole, "
               + juce::String (slowest, 1) + "% in its slowest second)");
        folder.deleteRecursively();
    }

    // ---- a response file made from a capture, as the Amp capture tab does it ----
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test responses");
        folder.deleteRecursively();
        folder.createDirectory();
        const auto capture = folder.getChildFile ("Pedal 2026-11-25 01-02-03.wav"), target = folder.getChildFile ("Pedal.wav");

        // A pretend tone pedal: half as loud, 100 samples late, the top rolled off.
        std::mt19937 gen (11);
        std::uniform_real_distribution<float> dist (-1.0f, 1.0f);
        fx::ir::Wav wav;
        wav.rate = 48000.0;
        wav.channels.assign (2, std::vector<float> (48000 * 6, 0.0f));
        float smooth = 0.0f;
        for (size_t i = 0; i < wav.channels[0].size(); ++i)
        {
            wav.channels[0][i] = 0.3f * dist (gen);
            smooth += 0.4f * (wav.channels[0][i] - smooth);
            if (i + 100 < wav.channels[1].size())
                wav.channels[1][i + 100] = 0.5f * smooth;
        }
        std::string error;
        fx::ir::writeWav (capture.getFullPathName().toStdString(), wav, error);

        const auto made = responses::makeFromCapture (capture, target);
        fx::ir::Wav back;
        const bool read = made.ok && fx::ir::readWav (target.getFullPathName().toStdString(), back, error);
        const double top = read ? fx::ir::responseDb (back.channels[0], back.rate, 8000.0) - fx::ir::responseDb (back.channels[0], back.rate, 500.0) : 0.0;
        check (read && made.text.contains ("2.08 ms late") && made.text.contains ("quieter") && top < -4.0 && top > -9.0
               && target.withFileExtension ("txt").loadFileAsString().contains ("What the file does to the tone"),
               "response file: made from a capture of a pretend tone pedal, with a note beside it (" + made.text.upToFirstOccurrenceOf (" To use it", false, false) + ")");

        const auto notCapture = responses::makeFromCapture (folder.getChildFile ("nothing.wav"), target);
        check (! notCapture.ok && notCapture.text.isNotEmpty(), "response file: a missing capture gives a plain reason (" + notCapture.text + ")");
        folder.deleteRecursively();
    }

    // ---- the starter presets built into the app ----
    {
        const auto presets = starterpresets::all();
        bool sound = presets.size() == 11;
        juce::String detail;

        for (const auto& [name, text] : presets)
        {
            std::vector<std::string> skipped;
            const auto m = fx::ChainModel::fromText (text.toStdString(), &skipped);
            sound = sound && skipped.empty() && ! m.slots.empty() && (int) m.slots.size() <= fx::Chain::maxSlots;
            // Every setting named in the file is one the effect really has.
            for (const auto& slot : m.slots)
            {
                const auto fx = fx::makeEffect (slot.type);
                for (const auto& [id, value] : slot.params)
                    if (fx == nullptr || fx->paramIndex (id) < 0)
                    {
                        sound = false;
                        detail << " [" << name << ": " << slot.type << " has no setting '" << id << "']";
                    }
            }
            detail << (detail.isEmpty() ? "" : ", ") << name << " (" << (int) m.slots.size() << " effects)";
        }

        check (sound, "starter presets: all eleven load, and every effect and setting in them exists: " + detail);

        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test presets");
        folder.deleteRecursively();
        const int wrote = starterpresets::setUp (folder);
        const auto mine = folder.getChildFile ("Starter - Vocal.txt");
        mine.replaceWithText ("slot=peq\non=1\n");
        const int wroteAgain = starterpresets::setUp (folder);
        const auto kept = mine.loadFileAsString();
        check (wrote == 11 && wroteAgain == 0 && kept.contains ("slot=peq") && ! kept.contains ("slot=harmony"),
               "starter presets: copied into the presets folder once; a starter preset Tom has changed is never overwritten");
        const auto aside = folder.getChildFile ("Not used (moved 2026-11-27 120000)");
        aside.createDirectory();
        const bool movedAside = mine.moveFileTo (aside.getChildFile (mine.getFileName()));
        check (movedAside && starterpresets::setUp (folder) == 0 && ! mine.existsAsFile(),
               "starter presets: a starter that was tidied away into a Not used folder is not copied in again at the next start");
        folder.deleteRecursively();

        // Tom's electric (30 Nov 2026): the main drive starts on and the boost starts off; a fresh
        // install's Default sounds is Electric Base 1 + Blues Driver Baseline 1 on chain 2.
        {
            const auto load = [&presets] (const juce::String& name)
            {
                for (const auto& [n, t] : presets)
                    if (n == name)
                        return fx::ChainModel::fromText (t.toStdString());
                return fx::ChainModel();
            };
            const auto slotOn = [] (const fx::ChainModel& m, const char* type, int& found)
            {
                for (const auto& sl : m.slots)
                    if (sl.type == type)
                    {
                        ++found;
                        return sl.on;
                    }
                return false;
            };
            int found = 0;
            const bool rule = slotOn (load ("Blues Driver Baseline 1"), "bd", found) && ! slotOn (load ("Blues Driver Baseline 1"), "horseman", found)
                           && slotOn (load ("Tube Screamer Baseline 1"), "ts", found) && ! slotOn (load ("Tube Screamer Baseline 1"), "horseman", found)
                           && slotOn (load ("Marshall Baseline 1"), "marshall", found) && ! slotOn (load ("Marshall Baseline 1"), "ts", found)
                           && slotOn (load ("Fuzz Baseline 1"), "facefuzz", found) && ! slotOn (load ("Fuzz Baseline 1"), "horseman", found);
            const auto bd = load ("Blues Driver Baseline 1");
            const bool values = bd.slots.size() == 2 && std::abs (bd.slots[0].param ("gain", 0.0f) - 6.55f) < 0.001f
                             && std::abs (bd.slots[0].param ("tone", 0.0f) - 5.9f) < 0.001f
                             && std::abs (bd.slots[0].param ("level", 0.0f) + 11.3f) < 0.001f
                             && std::abs (bd.slots[1].param ("gain", 0.0f) - 8.35f) < 0.001f
                             && std::abs (bd.slots[1].param ("treble", 0.0f) - 5.0f) < 0.001f        // the circuit gold overdrive since 30 Dec 2026 (tools/pedals_to_circuit.py:
                             && std::abs (bd.slots[1].param ("output", 0.0f) - 0.66f) < 0.001f;      // treble at noon, Output as loud as the first copy's -17.5 dB)
            check (found == 8 && rule && values, "starter presets: in every drive preset the boost (the Klon; the Tube Screamer in the Marshall one) starts off and the main drive on, at Tom's Blues Driver values");

            auto chain = load ("Electric Base 1");
            chain.addFrom (load ("Blues Driver Baseline 1"), fx::Chain::maxSlots);
            juce::StringArray order;
            for (const auto& sl : chain.slots)
                order.add (sl.type);
            int f2 = 0;
            check (order.joinIntoString (" ").contains ("gate bd horseman amp") && slotOn (chain, "bd", f2) && ! slotOn (chain, "horseman", f2),
                   "starter presets: Electric Base 1 with Blues Driver Baseline 1 stacked in front of the amp is Tom's electric (" + order.joinIntoString (" > ") + ")");

            const auto songs = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test songs");
            songs.deleteRecursively();
            const bool wroteDefault = starterpresets::setUpDefaultSounds (songs);
            const auto text = songs.getChildFile ("Default sounds.txt").loadFileAsString();
            songs.getChildFile ("Default sounds.txt").replaceWithText ("chain 2 = Mine\n");
            const bool leaves = ! starterpresets::setUpDefaultSounds (songs) && songs.getChildFile ("Default sounds.txt").loadFileAsString().contains ("Mine");
            const auto other = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test songs 2");
            other.deleteRecursively();
            other.createDirectory();
            other.getChildFile ("A song.txt").replaceWithText ("chain 1 = Mine\n");
            const bool notIntoSongs = ! starterpresets::setUpDefaultSounds (other) && ! other.getChildFile ("Default sounds.txt").existsAsFile();
            check (text.contains ("switch CTL3 = chain 2 / wah") && text.contains ("switch CTL4 = chain 4 / delay throw"),
                   "starter presets: the starter Default sounds carries the CTL3 and CTL4 footswitch lines");
            {
                // It loads with no problem: the lines name real presets, and the switches real effects.
                const auto def = SongSounds::fromText (text);
                const auto vocal = fx::ChainModel::fromText (presets[2].second.toStdString());
                std::array<fx::ChainModel, EffectsRack::numChains> now;
                now[3] = vocal;
                const juce::StringArray names { "Acoustic", "Electric", "Bass", "Vocal" };
                const auto r = resolveSounds ({}, &def, names, now, [&load] (const juce::String& n, fx::ChainModel& out) { out = load (n); return ! out.slots.empty(); });
                check (r.problems.isEmpty() && r.hasSwitches && r.switches.size() == 2,
                       "starter presets: the starter Default sounds resolves with no problem (" + r.problems.joinIntoString (" | ") + ")");
            }
            check (wroteDefault && text.contains ("chain 2 = Electric Base 1") && text.contains ("chain 2 = Blues Driver Baseline 1") && leaves && notIntoSongs,
                   "starter presets: a fresh install's Default sounds is Electric Base 1 + Blues Driver Baseline 1, and a songs folder that already has anything in it is left alone");
            songs.deleteRecursively();
            other.deleteRecursively();
        }
    }

    // ---- the amp capture ----
    {
        const auto a = EffectsRack::makeTestSound (rate), again = EffectsRack::makeTestSound (rate);
        float top = 0.0f;
        for (auto v : a) top = juce::jmax (top, std::abs (v));
        const double seconds = (double) a.size() / rate;
        check (a == again && seconds > 150.0 && seconds < 220.0 && top <= 1.0f && top > 0.9f,
               "amp capture: the app's test sound is the same every time, " + juce::String (seconds, 0) + " s long, peak " + juce::String (top, 2));

        // A short 48 kHz test file through a pretend amp (a cable straight back, one block late).
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test amp capture");
        folder.deleteRecursively();
        folder.createDirectory();
        const auto soundFile = folder.getChildFile ("sound.wav");

        {
            juce::AudioBuffer<float> buf (1, 48000);
            for (int i = 0; i < buf.getNumSamples(); ++i)
                buf.setSample (0, i, (float) (0.5 * std::sin (twoPi * 440.0 * i / 48000.0)));

            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (soundFile);
            juce::WavAudioFormat wav;
            auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
            if (w != nullptr)
                w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
        }

        Bench b;
        auto& rack = b.engine.effects();
        EffectsRack::AmpCaptureSetup setup;
        setup.out = { 2, true };
        setup.input = 7;
        setup.levelDb = -6.0f;
        setup.name = "Self test";
        setup.soundFile = soundFile;
        setup.mic = true;
        setup.roomNoiseDb = -63.0f;
        setup.levelFrom = "matched";
        const auto error = rack.startAmpCapture (setup, folder, 9.3, "a test");
        check (error.isEmpty(), "amp capture: starts (" + (error.isEmpty() ? juce::String ("no error") : error) + ")");

        std::vector<float> lastOut (block, 0.0f);
        int guard = 0;
        while (! rack.ampCaptureFinished() && ++guard < 5000)
        {
            b.play (1, 2, [&] (int i, juce::int64) { b.ins[7][(size_t) i] = lastOut[(size_t) i]; });
            lastOut = b.outs[(size_t) returnToOutput (2, 16)];
        }
        rack.stopAmpCapture();

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (rack.lastAmpCaptureFile()));
        bool shapeOk = false, alignedOk = false, peakOk = false;
        juce::String detail = "no file";

        if (reader != nullptr)
        {
            juce::AudioBuffer<float> got (2, (int) reader->lengthInSamples);
            reader->read (&got, 0, got.getNumSamples(), 0, true, true);
            const auto expected = 96000 + (int) (0.5 * rate);
            shapeOk = reader->numChannels == 2 && std::abs ((int) reader->lengthInSamples - expected) <= block && reader->sampleRate == rate;
            peakOk = std::abs (juce::Decibels::gainToDecibels (got.getMagnitude (0, 0, got.getNumSamples())) + 6.0f) < 0.1f;

            double err = 0.0;
            for (int i = 1000; i < 90000; ++i)
                err = juce::jmax (err, (double) std::abs (got.getSample (1, i + block) - got.getSample (0, i)));
            alignedOk = err < 1.0e-4;
            detail = juce::String ((int) reader->lengthInSamples) + " samples, " + juce::String ((int) reader->numChannels) + " channels";
        }

        check (shapeOk, "amp capture: a 48 kHz test file plays at 96 kHz and the WAV holds the sound plus half a second (" + detail + ")");
        check (peakOk, "amp capture: the test sound peaks at the level chosen (-6 dBFS)");
        check (alignedOk, "amp capture: channel 2 is what came back, channel 1 what was sent, sample for sample");
        check (rack.lastAmpCaptureFile().withFileExtension ("txt").loadFileAsString().contains ("name=Self test"), "amp capture: a .txt beside it says what was captured");
        {
            const auto txt = rack.lastAmpCaptureFile().withFileExtension ("txt").loadFileAsString();
            check (txt.contains ("mode=mic") && txt.contains ("room_noise_dbfs=-63.0") && txt.contains ("peak_from=matched"),
                   "amp capture: the .txt says mic or direct, the room noise and how the peak was set (the training script reads them)");
        }

        // ---- Mic on a cab and Match level (13 Dec 2026) ----
        check (std::abs (EffectsRack::matchedLevel (-40.0f, -20.0f, -12.0f) + 32.0f) < 1.0e-4f
                 && EffectsRack::matchedLevel (-40.0f, 0.0f, -70.0f) == -60.0f && EffectsRack::matchedLevel (-40.0f, -90.0f, -3.0f) == -1.0f,
               "amp capture: Match level puts the test sound where the guitar peaked, by how much hotter the output arrived (held to -60 .. -1 dBFS)");

        {
            // The mixer on (how the Scarlett rig runs), a voice on socket 6 in the main mix.
            Bench m;
            auto& mrack = m.engine.effects();
            m.engine.mixer().setOn (true);
            const auto voice = [&m] (int i, juce::int64 t) { m.ins[5][(size_t) i] = (float) (0.2 * std::sin (twoPi * 300.0 * (double) t / rate)); };
            const int capOut = returnToOutput (3, 16);

            const auto othersPeak = [&m, capOut]
            {
                float top = 0.0f;
                for (int o = 0; o < 16; ++o)
                    if (o != capOut)
                        for (auto v : m.outs[(size_t) o]) top = juce::jmax (top, std::abs (v));
                return top;
            };

            for (int k = 0; k < 400; ++k) m.play (1, 0, voice);
            float before = 0.0f;
            for (int k = 0; k < 50; ++k) { m.play (1, 0, voice); before = juce::jmax (before, othersPeak()); }

            // The lead from the output into socket 8, 20 dB down on the way (a hotter or quieter output: any gap will do).
            const auto toneError = mrack.startLevelTone ({ 3, false }, 7);
            std::vector<float> last (block, 0.0f);
            float othersDuring = 0.0f, capTop = 0.0f;
            int guard = 0;

            while (! mrack.levelToneFinished() && ++guard < 5000)
            {
                m.play (1, 0, [&] (int i, juce::int64 t) { voice (i, t); m.ins[7][(size_t) i] = 0.1f * last[(size_t) i]; });
                last = m.outs[(size_t) capOut];
                othersDuring = juce::jmax (othersDuring, othersPeak());
                for (auto v : last) capTop = juce::jmax (capTop, std::abs (v));
            }

            const auto heard = mrack.levelToneHeardDb();
            check (toneError.isEmpty() && mrack.levelToneFinished() && before > 0.01f && othersDuring == 0.0f
                     && std::abs (juce::Decibels::gainToDecibels (capTop) - EffectsRack::levelToneDb) < 0.1f,
                   "amp capture: with the mixer on, the level tone reaches its output at " + juce::String (juce::Decibels::gainToDecibels (capTop), 1)
                     + " dBFS and every other output is silent while it plays (others " + juce::String (othersDuring) + ", main before " + juce::String (before, 3) + ")");
            check (std::abs (heard - (EffectsRack::levelToneDb - 20.0f)) < 0.2f && std::abs (EffectsRack::matchedLevel (EffectsRack::levelToneDb, heard, -30.0f) + 10.0f) < 0.2f,
                   "amp capture: Match level hears the tone 20 dB down (" + juce::String (heard, 2) + " dBFS) and so sets the peak 20 dB up");

            float after = 0.0f;
            for (int k = 0; k < 400; ++k) m.play (1, 0, voice);
            for (int k = 0; k < 50; ++k) { m.play (1, 0, voice); after = juce::jmax (after, othersPeak()); }
            check (after > 0.5f * before, "amp capture: once the tone ends the mixer plays again by itself");

            // A capture with the mixer on: the test sound on its own output, alone (chains, loops and the mixer used to carry on).
            EffectsRack::AmpCaptureSetup cs;
            cs.out = { 3, false };
            cs.input = 7;
            cs.levelDb = -6.0f;
            cs.name = "Self test mixer on";
            cs.soundFile = soundFile;
            const auto capError = mrack.startAmpCapture (cs, folder, 9.3, "a test");
            othersDuring = 0.0f;
            capTop = 0.0f;
            guard = 0;

            while (! mrack.ampCaptureFinished() && ++guard < 5000)
            {
                m.play (1, 0, voice);
                othersDuring = juce::jmax (othersDuring, othersPeak());
                for (auto v : m.outs[(size_t) capOut]) capTop = juce::jmax (capTop, std::abs (v));
            }
            mrack.stopAmpCapture();
            check (capError.isEmpty() && othersDuring == 0.0f && std::abs (juce::Decibels::gainToDecibels (capTop) + 6.0f) < 0.1f,
                   "amp capture: with the mixer on, the test sound leaves on its output at the peak chosen and nothing else plays");
        }
        folder.deleteRecursively();
    }
}

} // namespace gigrig
