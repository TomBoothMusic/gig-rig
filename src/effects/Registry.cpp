#include "Registry.h"

#include "amp/NamAmp.h"
#include "analogdelay/AnalogDelay.h"
#include "chorus/Chorus.h"
#include "digitaldelay/DigitalDelay.h"
#include "spring/SpringReverb.h"
#include "tapedelay/TapeDelay.h"
#include "tremolo/Tremolo.h"
#include "wavetrem/WaveTrem.h"
#include "vibrato/Vibrato.h"
#include "wah/Wah.h"
#include "circuitwah/CircuitWah.h"
#include "volume/VolumePedal.h"
#include "la2a/OptoComp.h"
#include "enhancer/SourceEnhancer.h"
#include "deesser/DeEsser.h"
#include "warmth/Warmth.h"
#include "sat/Saturator.h"
#include "tape/TapeMachine.h"
#include "buscomp/BusComp.h"
#include "whammy/Whammy.h"
#include "bass9/Bass9.h"
#include "chordbass/ChordBass.h"
#include "noisesnare/NoiseSnare.h"
#include "body/AcousticBody.h"
#include "flanger/Flanger.h"
#include "harmony/Harmony.h"
#include "ir/ResponsePlayer.h"
#include "peq/ChannelEq.h"
#include "plate/PlateReverb.h"
#include "room/RoomReverb.h"
#include "hall/HallReverb.h"
#include "classicverb/ClassicReverb.h"
#include "steelplate/SteelPlate.h"
#include "studiodelay/StudioDelay.h"
#include "dyndelay/DynDelay.h"
#include "tapeecho/TapeEcho.h"
#include "delayproc/DelayProcessor.h"
#include "drumecho/DrumEcho.h"
#include "tubedelay/TubeDelay.h"
#include "programeq/ProgramEq.h"
#include "consoleeq/ConsoleEq.h"
#include "deluxedelay/DeluxeDelay.h"
#include "spatialchorus/SpatialChorus.h"
#include "univibe/UniVibe.h"
#include "lampvibe/LampVibe.h"
#include "bluesdriver/BluesDriver.h"
#include "boost/CleanBoost.h"
#include "comp/Comp1176.h"
#include "eq/GraphicEq.h"
#include "fuzz/Fuzz.h"
#include "facefuzz/FaceFuzz.h"
#include "gate/NoiseGate.h"
#include "klon/Klon.h"
#include "horseman/Horseman.h"
#include "bluescircuit/BluesCircuit.h"
#include "marshall/MarshallBox.h"
#include "mixer/MixerBlocks.h"
#include "tubescreamer/TubeScreamer.h"
#include "split/SplitBlocks.h"
#include "mseq/MidSideEq.h"
#include "inflate/Inflator.h"
#include "masterlimit/MasterLimiter.h"
#include "cleancomp/CleanComp.h"
#include "air/AirLift.h"
#include "clipper/Clipper.h"

namespace gigrig::fx
{

void tubeScreamerChecks (const Check&);
void driveChecks (const std::string& id, const Check&);
void horsemanChecks (const Check&);
void bluesCircuitChecks (const Check&);
void bass9Checks (const Check&);
void chordBassChecks (const Check&);
void noiseSnareChecks (const Check&);
void hallChecks (const Check&);
void classicReverbChecks (const Check&);
void steelPlateChecks (const Check&);
void dynDelayChecks (const Check&);
void studioDelayChecks (const Check&);
void fuzzChecks (const Check&);
void faceFuzzChecks (const Check&);
void ampChecks (const Check&);
void gateChecks (const Check&);
void compChecks (const Check&);
void compCircuitChecks (const Check&);
void eqChecks (const Check&);
void delayChecks (const std::string& id, const Check&);
void tapeEchoChecks (const Check&);
void delayProcessorChecks (const Check&);
void drumEchoChecks (const Check&);
void tubeDelayChecks (const Check&);
void programEqChecks (const Check&);
void consoleEqChecks (const Check&);
void deluxeDelayChecks (const Check&);
void spatialChorusChecks (const Check&);
void tremoloChecks (const Check&);
void waveTremChecks (const Check&);
void springChecks (const Check&);
void modulationChecks (const std::string& id, const Check&);
void reverbChecks (const std::string& id, const Check&);
void sweepChecks (const std::string& id, const Check&);
void lampVibeChecks (const Check&);
void channelEqChecks (const Check&);
void bodyChecks (const Check&);
void responseChecks (const Check&);
void harmonyChecks (const Check&);
void whammyChecks (const Check&);
void wahChecks (const Check&);
void circuitWahChecks (const Check&);
void volumeChecks (const Check&);
void optoCompChecks (const Check&);
void warmthChecks (const Check&);
void satChecks (const Check&);
void sourceEnhancerChecks (const Check&);
void deEsserChecks (const Check&);
void tapeChecks (const Check&);
void busCompChecks (const Check&);
void mixerBlockChecks (const Check&);
void splitChecks (const Check&);

const std::vector<EffectType>& effectTypes()
{
    // One line per effect. The order is the order on screen. A studio reverb or delay ends its line with "Reverb" or "Delay"
    // (EffectType::mixerSlot), which is what puts it on the list of a mixer effect slot ("Kept": once on it, still loads).
    static const std::vector<EffectType> list {
        { "ts",       "Tube Screamer style", "Drive", "Mid-hump overdrive with a tight low end (TS808 / TS9).",
          [] { return std::make_unique<TubeScreamer>(); }, tubeScreamerChecks },
        { "bd",       "Blues Driver style",  "Drive", "Open, amp-like overdrive that cleans up with the guitar's volume (BD-2).",
          [] { return std::make_unique<BluesDriver>(); }, [] (const Check& c) { driveChecks ("bd", c); } },
        { "bluescircuit", "Blue overdrive (circuit)", "Drive", "The blue overdrive of 1995 worked out from its circuit: two three-transistor gain stages solved every sample, lows held back before the clipping, a lift near 125 Hz after it.",
          [] { return std::make_unique<BluesCircuit>(); }, bluesCircuitChecks },
        { "klon",     "Klon style",          "Drive", "Clean plus driven blend: a fat boost at low gain, smooth drive higher up (Centaur).",
          [] { return std::make_unique<Klon>(); }, [] (const Check& c) { driveChecks ("klon", c); }, "", true },   // retired (Tom, 30 Dec 2026: the circuit one, horseman, is better "in every circumstance"); still loads
        { "horseman", "Gold overdrive (circuit)", "Drive", "The gold transparent overdrive worked out from its circuit: clean and germanium-clipped roads summed, the Gain knob two pots on one shaft.",
          [] { return std::make_unique<Horseman>(); }, horsemanChecks },
        { "marshall", "Marshall in a box",   "Drive", "Cranked Plexi / JCM800-style preamp with bass, middle, treble and presence.",
          [] { return std::make_unique<MarshallBox>(); }, [] (const Check& c) { driveChecks ("marshall", c); }, "", true },   // retired: off the Add list since the high gain amp captures (Tom, 30 Dec 2026); presets and songs with it still load
        { "fuzz",     "Fuzz Face style",     "Drive", "Round, woolly two-transistor fuzz, with a bias knob for the sputtery dying-battery sound.",
          [] { return std::make_unique<Fuzz>(); }, fuzzChecks, "", true },   // retired: Tom picked the circuit fuzz (30 Dec 2026); presets and songs with it still load
        { "facefuzz", "Round fuzz (circuit)", "Drive", "The round two-transistor fuzz of 1966 worked out from its circuit: two germanium transistors in a feedback loop, the guitar's pickup part of it. Fuzz and Volume, as on the pedal.",
          [] { return std::make_unique<FaceFuzz>(); }, faceFuzzChecks },
        { "boost",    "Clean boost",         "Drive", "Louder with a little colour, to push a drive or the amp.",
          [] { return std::make_unique<CleanBoost>(); }, {} },
        { "comp",     "1176 style compressor", "Utility", "Studio FET compressor (1176 Rev E blackface): Input pushes it harder, attack and release 1 to 7 (7 fastest), ratio 4 to All.",
          [] { return std::make_unique<Comp1176>(); }, [] (const Check& check) { compChecks (check); compCircuitChecks (check); } },
        { "eq",       "Graphic EQ (GE-7 style)", "Utility", "Seven sliders from 100 Hz to 6.4 kHz, up or down 15 dB, and a level: trim the lows or lift the top.",
          [] { return std::make_unique<GraphicEq>(); }, eqChecks },
        { "gate",     "Noise gate",          "Utility", "Turns the hiss and hum down when you stop playing; opens in a couple of milliseconds when you play.",
          [] { return std::make_unique<NoiseGate>(); }, gateChecks },
        { "amp",      "Amp model (NAM)",     "Amp",   "An amp and its cab from a capture: Tom's Dream '65 settings, or any .nam model in Documents\\GigRig\\Amp models.",
          [] { return std::make_unique<NamAmp>(); }, ampChecks },
        { "analogdelay",  "Analog delay",          "Time", "Short, warm bucket-brigade echo for slapback: each repeat darker and a little dirty. Not synced (DM-2 / Carbon Copy).",
          [] { return std::make_unique<AnalogDelay>(); }, [] (const Check& c) { delayChecks ("analogdelay", c); }, "Kept" },
        { "digitaldelay", "Digital delay",         "Time", "Clean echo with a touch of chorus on the repeats; follows the song's tempo in note values, or its own time.",
          [] { return std::make_unique<DigitalDelay>(); }, [] (const Check& c) { delayChecks ("digitaldelay", c); }, "Kept", true },   // retired: off the Add list too (Tom, 28 Dec 2026)      // off the mixer's list since the dynamic digital delay (Tom, 28 Dec 2026); older acts and songs with it in a slot still load
        { "tapedelay",    "Tape delay",            "Time", "Tape echo (Space Echo / Echoplex): wow, flutter and darkening, saturating repeats. Lovely on vocals.",
          [] { return std::make_unique<TapeDelay>(); }, [] (const Check& c) { delayChecks ("tapedelay", c); }, "Kept", true },   // retired: off the Add list too (Tom, 28 Dec 2026)         // off the mixer's list since the three-head tape echo (Tom, 28 Dec 2026); older acts and songs with it in a slot still load
        { "spring",       "Spring reverb",         "Time", "Two-spring tank like a Fender Deluxe Reverb's, with the drip. Put it after the amp.",
          [] { return std::make_unique<SpringReverb>(); }, springChecks, "Kept" },      // in the chains only (Tom, 28 Dec 2026); older acts and songs with it in a mixer slot still load
        { "tremolo",      "Tremolo",               "Modulation", "The amp's pulsing volume (the Dream calls it vibrato): speed, intensity and a smooth-to-choppy shape. After the amp.",
          [] { return std::make_unique<Tremolo>(); }, tremoloChecks, "", true },   // retired (30 Dec 2026: the amp's own Vibrato and the tremolo pedal from its circuit, wavetrem, take its place); still loads, its sound untouched
        { "wavetrem",     "Tremolo pedal (circuit)", "Modulation", "The 1997 compact tremolo pedal built from its circuit: a triangle that Wave turns into a square, a gain cell, and the pedal's own Rate, Wave and Depth. For the acoustic, or any chain.",
          [] { return std::make_unique<WaveTrem>(); }, waveTremChecks },
        { "vibrato",      "Vibrato",               "Modulation", "True pitch vibrato: only the wobbled sound comes out. With Circuit on it is the compact vibrato pedal of 1982, its delay chip run by a clock the LFO moves.",
          [] { return std::make_unique<Vibrato>(); }, [] (const Check& c) { modulationChecks ("vibrato", c); } },
        { "chorus",       "Chorus",                "Modulation", "Analog-style chorus (CE-2): two swept, slightly dark copies with the dry guitar.",
          [] { return std::make_unique<Chorus>(); }, [] (const Check& c) { modulationChecks ("chorus", c); }, "Kept" },     // a mixer slot's choice for one day (27 Dec 2026); the rack chorus took its place there (Tom, 28 Dec): still loaded, not offered
        { "flanger",      "Flanger",               "Modulation", "Jet-plane sweep (BF-2 style): a very short swept copy fed back on itself. For the vocal in Come As You Are, or a guitar.",
          [] { return std::make_unique<Flanger>(); }, [] (const Check& c) { sweepChecks ("flanger", c); } },
        { "univibe",      "Uni-Vibe",              "Modulation", "The swirling, throbbing phase sound of a Uni-Vibe (rotary-speaker style), with its lopsided lamp pulse. Chorus or Vibrato.",
          [] { return std::make_unique<UniVibe>(); }, [] (const Check& c) { sweepChecks ("univibe", c); }, "", true },   // retired (Tom, 30 Dec 2026: lampvibe is better "in every circumstance"); still loads
        { "lampvibe",     "Photocell vibe (circuit)", "Modulation", "The 1969 photocell vibe built from its circuit: a lamp that heats fast and cools slowly, four light cells that each move differently, and the unit's own Volume, Intensity, Chorus or Vibrato and foot pedal Speed.",
          [] { return std::make_unique<LampVibe>(); }, lampVibeChecks },
        { "peq",          "Channel EQ",            "Utility", "Mixer-style EQ: low cut, high cut, low and high shelves and two sweepable mid bands. For the acoustic's boost-and-EQ sounds and the voice.",
          [] { return std::make_unique<ChannelEq>(); }, channelEqChecks },
        { "body",         "Acoustic body",         "Acoustic", "Makes a pickup sound more like the guitar's wooden body and less like a quack (BodyRez style): one Body knob and a phase flip for feedback.",
          [] { return std::make_unique<AcousticBody>(); }, bodyChecks },
        { "ir",           "Response file",         "Acoustic", "Plays back the tone of a tone-only pedal measured on the Amp capture tab (the BodyRez at your setting), or any short response WAV in Documents\\GigRig\\Responses.",
          [] { return std::make_unique<ResponsePlayer>(); }, responseChecks },
        { "harmony",      "Vocal harmony",         "Vocal", "Sings a second voice with yours, in the song's key: a third above, a fifth, an octave and more. Your own voice passes through untouched.",
          [] { return std::make_unique<Harmony>(); }, harmonyChecks },
        { "whammy",       "Whammy style pedal", "Pitch", "Bends the guitar up or down as far as two octaves (or a dive bomb) with the Pedal slider or a held switch; harmony and detune modes too.",
          [] { return std::make_unique<Whammy>(); }, whammyChecks },
        { "wah",          "Wah pedal",             "Filter", "A Cry Baby style wah. Rock it with the Pedal slider or a held switch; set where the sweep starts and ends, how narrow the peak is (Q) and how deep.",
          [] { return std::make_unique<Wah>(); }, wahChecks, "", true },   // retired: Tom picked the circuit wah, Sixties (30 Dec 2026); presets and songs with it still load
        { "circuitwah",   "Wah (circuit)",         "Filter", "The classic inductor wah worked out from its circuit: the coil, the sweep capacitor and both transistors solved every sample. Classic or Sixties; Q and Range as the pedal's own parts; the feel under the foot set by Heel Stop, Toe Stop, Gear and Taper.",
          [] { return std::make_unique<CircuitWah>(); }, circuitWahChecks },
        { "volume",       "Volume pedal",          "Utility", "A volume pedal you can place anywhere: between the drives and the amp it cleans the amp up as it turns down. Slide Pedal position to work it (it moves the volume pedal in every chain at once). Quietest level sets how quiet it gets when backed right off.",
          [] { return std::make_unique<VolumePedal>(); }, volumeChecks },
        { "la2a",         "LA-2A style compressor", "Studio", "The slow, smooth optical compressor for voices and bass: Peak reduction and Gain, Compress or Limit. On every mixer channel, and here for a chain.",
          [] { return std::make_unique<OptoComp>(); }, optoCompChecks },
        { "enhancer",     "Source enhancer",        "Studio", "The gentle alternative to a gate on a microphone, made as the well-known live source enhancer rack unit: untouched while you sing, turned down a few dB between phrases, never shut. On every mixer channel, and here for a chain.",
          [] { return std::make_unique<SourceEnhancer>(); }, sourceEnhancerChecks },
        // Tom, 30 Dec 2026: a bright vocal on a condenser with less essing. On every mixer channel's strip (after its other
        // blocks, off to start) and offered in a chain too (a vocal chain, or the clicks of a close-miked guitar).
        { "deesser",      "De-esser",               "Studio", "The classic studio de-esser module with no threshold: it compares the highs with the whole voice, so a whisper and a belt are de-essed alike. Frequency, Range, Mode (Normal or HF Only), and ten gain reduction lamps.",
          [] { return std::make_unique<DeEsser>(); }, deEsserChecks },
        { "sat",          "Saturator",              "Studio", "Analog saturation of many kinds in one: Tape, Tube, Trans, Solid, Diode, Master and Fold, each with three flavours, on up to three bands. Drive, Tone, Low Cut, High Cut, Dyn and Mix per band. On the mixer's outputs, and here for a chain.",
          [] { return std::make_unique<Saturator>(); }, satChecks },
        { "programeq",    "Program EQ (passive, valve)", "Studio", "The passive valve program equaliser of the 1950s: Boost and Atten on one low switch (both at once is the well-known trick), a coil bell with Bandwidth for the top, a high shelf cut, and the valve amplifier's own colour.",
          [] { return std::make_unique<ProgramEq>(); }, programEqChecks },
        { "consoleeq",    "Console EQ (transistor)", "Studio", "The three-band channel equaliser of the British transistor console of 1970: a 12 kHz shelf, a coil bell from 0.36 to 7.2 kHz, a low shelf, a steep high-pass filter, and the red knob that drives its amplifiers and transformers.",
          [] { return std::make_unique<ConsoleEq>(); }, consoleEqChecks },
        { "buscomp",      "Bus compressor (SSL style)", "Studio", "The mix-bus glue compressor from the centre of a big desk: Threshold, Ratio, stepped Attack and Release. On the mixer's outputs, and here for a chain.",
          [] { return std::make_unique<BusComp>(); }, busCompChecks },
        { "bass9",    "Bass9 PRECISION copy", "Bass", "Guitar in, P-bass out: the app's copy of the EHX Bass9 PRECISION patch.",
          [] { return std::make_unique<Bass9>(); }, bass9Checks },
        { "chordbass", "Chord bass (lowest note)", "Bass", "One bass note under a strummed chord: the same bass as the Bass9 copy, made only from the lowest note you play. Low and High set which notes it follows.",
          [] { return std::make_unique<ChordBass>(); }, chordBassChecks },
        { "noisesnare", "Noise snare", "Acoustic", "A short, quiet burst of noise under muted-string hits, for a snare feel in percussive playing and loops. The burst starts at once and a strum keeps only a faint touch (Early off: none). Sens sets how dead a hit must be. Fast: every hit at once, for snare-drum bars.",
          [] { return std::make_unique<NoiseSnare>(); }, noiseSnareChecks },
        // The fuller reverb and delay (Tom's wanted-later list, 18 Dec 2026): made for the mixer's four effect slots.
        { "studiodelay", "Studio delay",  "Time", "A vocal delay the studio way: filters and drive inside the repeats, Diff to smear them, Duck to keep them out of the words. Best in the mixer.",
          [] { return std::make_unique<StudioDelay>(); }, studioDelayChecks, "Kept" },        // off the slots' list since the digital delay processor (28 Dec 2026); still loads
        // The classic digital reverb (Tom's idea, 27 Dec 2026): the 1978 studio unit's programs and split decay, for the mixer and any chain.
        { "classicverb", "Classic digital reverb", "Time", "The classic late-70s studio digital reverb: eight programs (halls, plates, chamber, room), Bass and Mid decay split at Xover, Treble decay, Depth, Diff, Mod. Vintage: the old machine's grit. Freeze holds the tail for big guitar washes.",
          [] { return std::make_unique<ClassicReverb>(); }, classicReverbChecks, "Reverb" },
        // The plate reverb rebuilt as a real plate (Tom, 28 Dec 2026): the studio steel plate of the late 1950s, its start worked out from the sheet's physics.
        { "steelplate",  "Steel plate reverb", "Time", "The studio reverb plate: a two-metre sheet of steel, a driver and two pickups, its start worked out from the sheet's own physics and its decay from a real plate's. Three plates, each with its own Reverberation Time; Input Filter, Width, Mod and a two-band Equalizer. Best in the mixer.",
          [] { return std::make_unique<SteelPlate>(); }, steelPlateChecks, "Reverb" },
        // The delays from Tom's table (28 Dec 2026): each a copy of one well-known unit, with that unit's own control names.
        { "dyndelay",    "Dynamic digital delay", "Time", "The studio rack delay of the 1980s: a clean echo that ducks under the playing and comes up in the gaps, pans from side to side, and sweeps into chorus and flanger. Mixer or guitar chain.",
          [] { return std::make_unique<DynDelay>(); }, dynDelayChecks, "Delay" },
        { "tapeecho",    "Tape echo, three heads", "Time", "The tape echo machine of the 1970s: three playback heads and a spring reverb picked by its twelve-way Mode Selector, a tape that bends in pitch when its speed is turned, and repeats that sing by themselves past Intensity 7. Lovely on vocals.",
          [] { return std::make_unique<TapeEcho>(); }, tapeEchoChecks, "Delay" },
        { "delayproc",   "Digital delay processor", "Time", "The studio digital delay of the early 1980s that players love for its character: every sweep changes the clock, so echoes bend in pitch like a slowed tape. Sine, envelope or square sweep, X2, Inf Rpt to hold a phrase. Mixer or guitar chain.",
          [] { return std::make_unique<DelayProcessor>(); }, delayProcessorChecks, "Delay" },
        { "drumecho",    "Drum echo", "Time", "The valve echo of the 1960s that records on a spinning steel drum: four playback heads a quarter turn apart, a twelve-place Switch that picks them, and Echo, Rep and Swell, where the echoes pile into something near a reverb.",
          [] { return std::make_unique<DrumEcho>(); }, drumEchoChecks, "Delay" },
        { "tubedelay",   "Tube doubler", "Time", "The acoustic delay of 1971: two coils of tube with a speaker at one end and a microphone at the other, 16 and 14 ms, one left and one right. It thickens and widens a voice or a guitar without a flam, and the tube gives it its nasal colour.",
          [] { return std::make_unique<TubeDelay>(); }, tubeDelayChecks, "Delay" },
        { "deluxedelay", "Analog delay, deluxe", "Time", "The big analog delay pedal of the late 1970s with its chorus and vibrato: warm repeats that get duller each time round, a preamp that can be pushed, and Feedback that runs away into oscillation when set very high. A stomp box: for the guitar chains.",
          [] { return std::make_unique<DeluxeDelay>(); }, deluxeDelayChecks },
        // The studio rack chorus (28 Dec 2026, Tom: a rack chorus for the mixer's slots, assigned song by song): under Mod, beside the pedal chorus.
        { "spatialchorus", "Spatial chorus", "Modulation", "The studio rack chorus of 1979 with four push buttons and no knobs: two short delays swept in opposite directions, one for each side, cross-mixed so the sound gets wide and deep without the wobble of an ordinary chorus. Mixer or guitar chain.",
          [] { return std::make_unique<SpatialChorus>(); }, spatialChorusChecks, "Mod" },
        // Split and Join (27 Dec 2026, Tom's DI and amp blend): three blocks that mark two sides of a chain.
        { "split",    "Split (DI side)", "Utility", "Starts two sides: the effects after it, up to Amp side, are the DI side. Join blends them back.",
          [] { return std::make_unique<SplitStart>(); }, {} },
        { "splitamp", "Amp side",        "Utility", "After a Split: the effects from here to Join are the amp side, fed the same sound the Split was.",
          [] { return std::make_unique<SplitAmpSide>(); }, {} },
        { "join",     "Join",            "Utility", "Blends the DI side and the amp side, each side's delay lined up: Blend 100 is the amp side alone. Align moves the DI side later.",
          [] { return std::make_unique<SplitJoin>(); }, splitChecks },
    };

    return list;
}

const std::vector<EffectType>& mixerEffectTypes()
{
    // The mixer's own blocks (docs/mixer.md). Kept apart from the list above so the Effects
    // tab does not offer them, but found by id like any other, so a Chain can hold them.
    static const std::vector<EffectType> list {
        { "mixeq",     "Mixer EQ",         "Mixer", "Low cut, low shelf, four sweepable bands, high shelf and high cut.",
          [] { return std::make_unique<MixEq>(); }, mixerBlockChecks },
        { "mixcomp",   "Mixer compressor", "Mixer", "Threshold, ratio, attack, release, knee and make-up gain.",
          [] { return std::make_unique<MixComp>(); }, {} },
        { "notches",   "Notch filters",    "Mixer", "Six narrow cuts for feedback notes and room booms.",
          [] { return std::make_unique<Notches>(); }, {} },
        { "limiter",   "Limiter",          "Mixer", "Nothing leaves louder than the ceiling. Adds no delay.",
          [] { return std::make_unique<Limiter>(); }, {} },
        { "linedelay", "Line delay",       "Mixer", "Holds an output back to line a far speaker up with the near ones.",
          [] { return std::make_unique<LineDelay>(); }, {} },
        { "wetfilter", "Wet filter",       "Mixer", "Low cut and high cut for the wet sound of a mixer reverb or delay.",
          [] { return std::make_unique<WetFilter>(); }, {} },
        { "tape",         "Tape machine",           "Studio", "A mix printed to reel-to-reel tape: soft squash on the peaks, the top tamed first, a bass bump set by the tape speed. Replaced by the Saturator's Tape type (28 Dec 2026); kept so an older chain or preset still loads it.",
          [] { return std::make_unique<TapeMachine>(); }, tapeChecks },
        // Warmth left the channel strip and every list the same day (Tom: "we dont think we need this one now we have the saturator").
        { "warmth",       "Warmth (valve preamp)",  "Studio", "A valve preamp's colour: clean when quiet, rounder and richer as Drive comes up. The Saturator took its place on every mixer channel (Tom, 28 Dec 2026); kept so an older chain or preset still loads it.",
          [] { return std::make_unique<Warmth>(); }, warmthChecks },
        // The first, simple plate (Tom, 28 Dec 2026: "New plate absolutely. The old plate can be removed"): offered nowhere now.
        // It is still made, because a guitar chain or a preset saved with it must load and sound as it did, and because it is
        // the in-ear channels' own small reverb. A mixer effect slot saved with it opens with the steel plate (Mixer.cpp).
        { "plate",        "Plate reverb (simple)", "Time", "The first, simple plate: bright and smooth, and light on the processor. The steel plate reverb took its place.",
          [] { return std::make_unique<PlateReverb>(); }, [] (const Check& c) { reverbChecks ("plate", c); } },
        // The simple room and hall reverbs (Tom, 28 Dec 2026: "These older reverbs can be removed now"): offered nowhere now,
        // like the simple plate. Still made, because a guitar chain or a preset saved with one must load and sound as it did.
        // A mixer effect slot saved with either opens with the classic digital reverb (classicFromRoom, classicFromHall in Mixer.cpp).
        { "room",         "Room reverb (simple)",  "Time", "The first, simple room reverb: small room, room or hall. The classic digital reverb took its place.",
          [] { return std::make_unique<RoomReverb>(); }, [] (const Check& c) { reverbChecks ("room", c); } },
        { "hall",         "Hall reverb (simple)",  "Time", "The first hall reverb: Hall, Chamber or Church, any size. The classic digital reverb took its place.",
          [] { return std::make_unique<HallReverb>(); }, hallChecks },
        // The recording mix's master chain (Tom, 28 Dec 2026: a mix good enough to hand a client): offered nowhere else yet.
        { "mseq",         "Mid-side EQ",           "Mixer", "Six bands, each Stereo, Left, Right, Mid or Side: keep the lows in the middle and open the top at the edges. Width and Out.",
          [] { return std::make_unique<MidSideEq>(); }, midSideEqChecks },
        { "inflate",      "Inflator",              "Mixer", "Lifts the body and the quiet detail of a mix without raising its peaks, so it sounds louder and more alive. Input, Effect, Curve, Clip 0 dB, Band Split, Output.",
          [] { return std::make_unique<Inflator>(); }, inflatorChecks },
        { "masterlimit",  "Mastering limiter",     "Mixer", "Pulls the mix up into a ceiling no sample passes, looking 1.5 ms ahead so it never clicks. Thresh, Ceiling, Release, Auto. On the recording mix only.",
          [] { return std::make_unique<MasterLimiter>(); }, masterLimiterChecks },
        // Tom's own mastering habits (28 Dec 2026): two clean compressors in series, a high lift now and then, a clipper before the limiter.
        { "cleancomp",    "Mastering compressor",  "Mixer", "A clean two-detector compressor (peak and RMS, each its own release), for a dB or two on a whole mix. Threshold, Peak Crest, Soft Knee, Ratio, Attack, Release Peak, Release RMS, Low Freq Relax, Stereo Diff, Makeup, Dry Mix, Output.",
          [] { return std::make_unique<CleanComp>(); }, cleanCompChecks },
        { "air",          "Air",                   "Mixer", "Lifts the high mids and the very top where they are quiet and leaves them where they are already loud. Mid Air, High Air, Link, Trim.",
          [] { return std::make_unique<AirLift>(); }, airLiftChecks },
        { "clipper",      "Clipper",               "Mixer", "Shaves the very tops of the loudest peaks before the limiter. Input, Ceiling, Knee, Output.",
          [] { return std::make_unique<Clipper>(); }, clipperChecks },
    };

    return list;
}

const EffectType* findEffectType (const std::string& id)
{
    for (const auto& t : effectTypes())
        if (t.id == id)
            return &t;

    for (const auto& t : mixerEffectTypes())
        if (t.id == id)
            return &t;

    return nullptr;
}

std::unique_ptr<Effect> makeEffect (const std::string& id)
{
    const auto* t = findEffectType (id);
    return t != nullptr ? t->make() : nullptr;
}

} // namespace gigrig::fx
