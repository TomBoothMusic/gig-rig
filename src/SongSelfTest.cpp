#include "AmpModels.h"
#include "ReconnectWatch.h"
#include "SongBook.h"
#include "effects/Registry.h"
#include "effects/amp/NamAmp.h"

#include <cmath>
#include <functional>
#include <map>

// Checks for the song-linking batch (25 Nov 2026), run by the automatic builds
// (GigRig --self-test): delays and reverbs ringing out when a chain changes, the song
// files (reading, writing, working out against presets and the default sounds), the song
// book (the Song box, program changes, keeping sounds), the amp-cycling switch and the
// watch that opens the mixer again after it goes away.

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;
    constexpr double rate = 96000.0;
    constexpr int block = 64;
    constexpr double twoPi = 6.283185307179586;

    fx::SlotModel slot (const char* type, std::vector<std::pair<std::string, float>> params = {}, bool on = true)
    {
        return { type, on, std::move (params), {} };
    }

    fx::ChainModel chainOf (std::vector<fx::SlotModel> slots)
    {
        fx::ChainModel m;
        m.slots = std::move (slots);
        return m;
    }

    /** Runs a chain for some blocks: a 330 Hz tone while 'playing', silence otherwise. */
    struct ChainBench
    {
        fx::Chain chain;
        juce::int64 t = 0;
        std::vector<float> buffer = std::vector<float> ((size_t) block, 0.0f);

        ChainBench()    { chain.prepare (rate, block); }

        std::vector<float> run (double seconds, bool playing)
        {
            std::vector<float> heard;
            const int blocks = (int) std::ceil (seconds * rate / block);
            heard.reserve ((size_t) (blocks * block));

            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < block; ++i, ++t)
                    buffer[(size_t) i] = playing ? (float) (0.2 * std::sin (twoPi * 330.0 * (double) t / rate)) : 0.0f;

                chain.process (buffer.data(), block);
                heard.insert (heard.end(), buffer.begin(), buffer.end());

                if (b % 16 == 15)
                    chain.collectGarbage();     // as the app's timer does
            }

            chain.collectGarbage();
            return heard;
        }
    };

    float peak (const std::vector<float>& x, double fromSeconds = 0.0, double toSeconds = 1.0e9)
    {
        float p = 0.0f;
        const auto from = (size_t) juce::jlimit (0.0, (double) x.size(), fromSeconds * rate);
        const auto to = (size_t) juce::jlimit (0.0, (double) x.size(), toSeconds * rate);
        for (size_t i = from; i < to; ++i)
            p = std::max (p, std::abs (x[i]));
        return p;
    }

    float biggestStep (const std::vector<float>& x)
    {
        float s = 0.0f;
        for (size_t i = 1; i < x.size(); ++i)
            s = std::max (s, std::abs (x[i] - x[i - 1]));
        return s;
    }

    juce::String db (float gain)    { return juce::String (juce::Decibels::gainToDecibels (gain, -200.0f), 1) + " dB"; }

    fx::ChainModel delayChain()
    {
        return chainOf ({ slot ("boost", { { "boost", 0.0f }, { "bright", 0.0f } }),
                          slot ("digitaldelay", { { "follow", 0.0f }, { "time", 250.0f }, { "feedback", 60.0f }, { "mix", 50.0f }, { "mod", 0.0f } }) });
    }

    fx::ChainModel plainChain (float boostDb = 0.0f)
    {
        return chainOf ({ slot ("boost", { { "boost", boostDb }, { "bright", 0.0f } }) });
    }
}

void runSongSelfTest (const Check& check)
{
    // The amp switch checks below step through the three built-in amp models. This part sets its own copy up, as the app does
    // on start, so it passes run alone too (until 18 Dec 2026 it leaned on the folder the effects part left behind).
    struct OwnModels
    {
        OwnModels()   { ampmodels::setUp (dir.getFile()); }
        ~OwnModels()  { fx::NamAmp::setModelFolder (before); }
        const std::string before = fx::NamAmp::modelFolder();
        const juce::TemporaryFile dir;
    };
    const OwnModels ownModels;

    // ---- FX switches by looper bank (Tom, 27 Dec 2026): "bank 2 switch" lines ----
    {
        // The amp's Vibrato as a switch's job (30 Dec 2026): the words "amp vibrato" (an effect called vibrato keeps "vibrato on off").
        {
            const auto vib = SongSounds::fromText ("switch 4 = Electric / amp vibrato\nswitch 5 = Electric / vibrato on off\n");
            fx::ChainModel withAmp;
            withAmp.slots.push_back ({ "amp", true, {}, {} });
            check (vib.switches.size() == 2 && vib.switches[0].action == "amp vibrato" && vib.switches[1].action == "vibrato on off"
                   && vib.toText ("x").contains ("switch 4 = Electric / amp vibrato")
                   && switchActionWords (EffectsRack::actionAmpVibrato, withAmp) == "amp vibrato",
                   "songs: 'amp vibrato' is a switch's job (the amp's own Vibrato on and off) and comes back from the file as written");
        }

        const auto song = SongSounds::fromText ("switch 5 = Electric / chorus on off\nbank 2 switch 5 = Electric / tremolo on off\nbank 2 switch 6 = free\nbank 2 switch 99 = free\n");
        const auto again = SongSounds::fromText (song.toText ("x"));
        check (song.switches.size() == 3 && song.notUnderstood.size() == 1
               && song.switches[0].bank == 0 && song.switches[1].bank == EffectsRack::bankOwn && song.switches[1].action == "tremolo on off"
               && song.switches[2].sw == 5 && song.switches[2].action == "free"
               && again.switches.size() == 3 && again.switches[1].bank == EffectsRack::bankOwn && again.switches[0].bank == 0
               && song.toText ("x").contains ("bank 2 switch 6 = free") && song.toText ("x").contains ("switch 5 = Electric / chorus on off"),
               "songs: a 'bank 2 switch' line is a switch's own job in looper Bank 2, 'free' gives it back to the looper there, and the lines come back from the file as written");
    }

    // ---- a song's sends to the mixer's reverbs and delays (26 Nov 2026) ----
    {
        const auto song = SongSounds::fromText ("send = Vocal / Vocal plate = -6\nsend = channel 2 / fx 3 = off\nsend = Nobody / Vocal plate = -3\nsend = Vocal / plate\nsend = Vocal / Vocal delay = loud\n");
        const auto fallback = SongSounds::fromText ("send = vocal / vocal plate = -20\nsend = Electric / Instrument room = -9.5\n");
        juce::StringArray problems;
        const auto sends = resolveSends (song, &fallback, defaultMixerSetup(), problems);
        const auto again = SongSounds::fromText (song.toText ("x"));
        check (song.sends.size() == 3 && song.notUnderstood.size() == 2 && sends.size() == 3 && problems.size() == 1
               && sends[0].channel == 0 && sends[0].fx == 0 && sends[0].db == -6.0f
               && sends[1].channel == 1 && sends[1].fx == 2 && sends[1].db == mixOffDb
               && sends[2].channel == 3 && sends[2].fx == 2 && sends[2].db == -9.5f
               && again.sends.size() == 3 && again.sends[1].db == mixOffDb && again.sends[0].effect == "Vocal plate",
               "songs: a 'send' line sets a mixer channel's send to a reverb or delay by name or by number; the song's line wins over the default's, a name the mixer does not have is reported, and the lines come back from the file as they were written");
    }

    // ---- channels with other names (4 Dec 2026): a song's own channel names, and send lines under a renamed channel ----
    {
        const auto song = SongSounds::fromText ("channel name = 6 / Keys\nchannel name = 7 / Old\nchannel name = 7 / Sax\nchannel name = 99 / Nobody\nchannel name = Vocal / Lead\nchannel name = 3 /\n"
                                                "send = Vocal / Vocal plate = -6\nsend = Damien vocal / Vocal plate = -2\n");
        const auto again = SongSounds::fromText (song.toText ("x"));
        auto mixer = defaultMixerSetup();
        mixer.channel[0].name = "Tom vocal";
        mixer.channel[5].name = "Damien vocal";
        juce::StringArray problems;
        const auto sends = resolveSends (song, nullptr, mixer, problems);
        check (song.channelNames.size() == 2 && song.channelNames[0].channel == 5 && song.channelNames[0].name == "Keys" && song.channelNames[1].name == "Sax" && song.notUnderstood.size() == 3
               && again.channelNames.size() == 2 && again.channelNames[1].channel == 6 && again.channelNames[1].name == "Sax" && song.toText ("x").contains ("channel name = 6 / Keys"),
               "songs: a 'channel name' line names a mixer channel for the song by its number, a later line for the same channel wins, a line that makes no sense is reported, and the lines come back from the file as written");
        check (problems.isEmpty() && sends.size() == 2 && sends[0].channel == 0 && sends[0].db == -6.0f && sends[1].channel == 5 && sends[1].db == -2.0f,
               "songs: a send line written under a channel's starting name still finds that channel in an act that calls it something else, and a line under the act's own name finds it too");
    }

    // ---- a song's own settings for the mixer's reverbs and delays (27 Nov 2026) ----
    {
        const auto song = SongSounds::fromText ("mixer effect = Vocal delay / tapedelay / time = 121 / feedback = 20\nmixer effect = fx 1 / plate / decay = 3.5\n"
                                                "mixer effect = Nobody / plate\nmixer effect = Vocal delay / klon\nmixer effect = Vocal delay / digitaldelay / time = long\n"
                                                "mixer effect = Instrument room / room / wobble = 3\n");
        const auto fallback = SongSounds::fromText ("mixer effect = Vocal delay / analogdelay / time = 52\nmixer effect = fx 4 / analogdelay / time = 52\n");
        juce::StringArray problems;
        const auto list = resolveMixerEffects (song, &fallback, defaultMixerSetup(), problems);
        const auto again = SongSounds::fromText (song.toText ("x"));
        const auto typeOf = [&list] (size_t i) { return i < list.size() && ! list[i].effect.slots.empty() ? juce::String (list[i].effect.slots[0].type) : juce::String(); };
        check (song.mixerEffects.size() == 5 && song.notUnderstood.size() == 1 && list.size() == 4 && problems.size() == 3
               && list[0].fx == 1 && typeOf (0) == "tapedelay" && list[0].effect.slots[0].param ("time", 0.0f) == 121.0f && list[0].effect.slots[0].param ("feedback", 0.0f) == 20.0f
               && list[1].fx == 0 && typeOf (1) == "plate" && list[1].effect.slots[0].param ("decay", 0.0f) == 3.5f
               && list[2].fx == 2 && typeOf (2) == "room" && list[2].effect.slots[0].params.empty()
               && list[3].fx == 3 && typeOf (3) == "analogdelay"
               && again.mixerEffects.size() == 5 && again.mixerEffects[0].type == "tapedelay" && again.mixerEffects[0].values.size() == 2 && again.mixerEffects[0].values[0].second == 121.0f,
               "songs: a 'mixer effect' line says which reverb or delay one of the mixer's effects is for this song and how it is set; the song's line wins over the default's, "
               "an effect the mixer does not have, a name it does not have and a setting the effect does not have are each reported, and the lines come back from the file as written ("
               + juce::String (list.size()) + " set, " + juce::String (problems.size()) + " reported)");
    }

    // ---- moving a song's vocal reverb and delay and the acoustic's room into the mixer ----
    {
        const PresetLoader load = [] (const juce::String& name, fx::ChainModel& m)
        {
            const char* text = name == "Vocal"    ? "slot=comp\non=1\nslot=digitaldelay\non=0\nthrow=1\nmix=30\nslot=tapedelay\non=0\ntime=124.5\nmix=27\nslot=analogdelay\non=1\ntime=52.8\nmix=31\nslot=plate\non=1\nreverb=1.05\ndecay=3.55\n"
                             : name == "Acoustic" ? "slot=comp\non=1\nslot=analogdelay\non=1\ntime=80\nslot=room\non=1\nreverb=1.65\ndecay=4\n"
                             : name == "Electric" ? "slot=amp\non=1\nslot=digitaldelay\non=1\ntime=300\nslot=spring\non=1\n"
                                                  : nullptr;
            if (text == nullptr)
                return false;

            m = fx::ChainModel::fromText (text);
            return true;
        };
        const juce::StringArray names { "Acoustic", "Electric", "Bass", "Vocal" };
        const std::array<int, EffectsRack::numChains> feeds { 1, 3, 4, 0 };       // the default mixer: Vocal, Acoustic, Stomp, Electric, Bass
        const auto mixer = defaultMixerSetup();
        const auto valueOf = [] (const SongSounds::MixerEffect& e, const char* id)
        {
            for (const auto& v : e.values)
                if (v.first == id)
                    return v.second;
            return -1.0f;
        };
        const auto offLine = [] (const SongSounds& s, const char* chain, const char* effect)
        {
            return std::count_if (s.settings.begin(), s.settings.end(), [&] (const auto& x) { return x.chain == chain && x.effect == effect && x.setting == "on" && x.value == "0"; }) == 1;
        };

        // A song with a tape echo of its own on the vocal (the slapback switched off), and the acoustic and electric as the presets have them.
        const auto song = SongSounds::fromText ("program = 7\nchain 1 = Acoustic\nchain 2 = Electric\nchain 4 = Vocal\nset = chain 4 / tapedelay / on\nset = chain 4 / tapedelay / time = 140\n"
                                                "set = chain 4 / analogdelay / off\nset = chain 4 / plate / reverb = 2.5\nswitch CTL4 = chain 4 / delay throw\n");
        const auto m = moveToMixer (song, names, feeds, mixer, load);
        const auto& fxs = m.song.mixerEffects;
        const bool three = m.changed && fxs.size() == 3 && m.song.sends.empty();
        check (three && fxs[0].effect == "fx 3" && fxs[0].type == "room" && valueOf (fxs[0], "reverb") == 1.65f && valueOf (fxs[0], "decay") == 4.0f
               && fxs[1].effect == "fx 1" && fxs[1].type == "plate" && valueOf (fxs[1], "reverb") == 2.5f && valueOf (fxs[1], "decay") == 3.55f
               && fxs[2].effect == "fx 2" && fxs[2].type == "tapedelay" && valueOf (fxs[2], "time") == 140.0f && valueOf (fxs[2], "mix") == 27.0f,
               "move to the mixer: the acoustic's room, the vocal's plate and the vocal's own tape echo each become a 'mixer effect' line with the settings the song had "
               "(the song's own changes on top of the preset's), and no send line is written: the send level is the venue's (" + juce::String (fxs.size()) + " lines)");
        check (three && offLine (m.song, "chain 1", "room") && offLine (m.song, "chain 4", "plate") && offLine (m.song, "chain 4", "tapedelay")
               && offLine (m.song, "chain 4", "analogdelay") && ! offLine (m.song, "chain 4", "digitaldelay") && ! offLine (m.song, "chain 1", "analogdelay"),
               "move to the mixer: the copies in the chains are switched off by the song's own lines, and the acoustic's delay and the delay throw are not touched");
        check (std::none_of (m.song.settings.begin(), m.song.settings.end(), [] (const auto& x) { return x.chain == "chain 2"; })
               && std::none_of (fxs.begin(), fxs.end(), [] (const auto& x) { return x.type == "spring" || x.type == "digitaldelay"; })
               && m.song.program == 7 && m.song.chains.size() == 3 && m.song.switches.size() == 1,
               "move to the mixer: a chain with an amp in it is left alone (electric delays and reverbs stay in the chain), and the song's program, presets and switches are as they were");
        check (m.sends.size() == 3 && m.sends[0] == std::pair<int, int> { 1, 2 } && m.sends[1] == std::pair<int, int> { 0, 0 } && m.sends[2] == std::pair<int, int> { 0, 1 },
               "move to the mixer: it says which sends must be open for the moved sounds to be heard (Acoustic to the room, Vocal to the plate and the delay)");

        // The moved song, resolved: the chains no longer have them on, the mixer has them.
        const std::array<fx::ChainModel, EffectsRack::numChains> nothing;
        const auto after = resolveSounds (m.song, nullptr, names, nothing, load);
        juce::StringArray problems;
        const auto inMixer = resolveMixerEffects (m.song, nullptr, mixer, problems);
        const auto onIn = [&after] (int chain, const char* type)
        {
            for (const auto& s : after.model[(size_t) chain].slots)
                if (s.type == type)
                    return s.on;
            return false;
        };
        check (after.problems.isEmpty() && problems.isEmpty() && inMixer.size() == 3 && ! onIn (3, "plate") && ! onIn (3, "tapedelay") && ! onIn (0, "room") && onIn (0, "analogdelay") && onIn (1, "spring"),
               "move to the mixer: the moved song loads without a problem, with those three off in the chains and set in the mixer");

        // A second go changes nothing, and neither does the file's round trip.
        const auto twice = moveToMixer (SongSounds::fromText (m.song.toText ("x", names)), names, feeds, mixer, load);
        check (! twice.changed && twice.song.toText ("x", names) == m.song.toText ("x", names), "move to the mixer: pressing it a second time changes nothing");

        // A song with the vocal's delays all off says so with the delay's level at nothing, so the venue's send does not give it one.
        const auto dry = moveToMixer (SongSounds::fromText ("chain 4 = Vocal\nset = chain 4 / analogdelay / off\n"), names, feeds, mixer, load);
        check (dry.changed && dry.song.mixerEffects.size() == 2 && dry.song.mixerEffects[1].effect == "fx 2" && valueOf (dry.song.mixerEffects[1], "mix") == 0.0f
               && valueOf (dry.song.mixerEffects[0], "reverb") == 1.05f,
               "move to the mixer: a song with no vocal delay switched on gets the mixer's delay with its level at nothing, so it stays dry whatever the venue's send is");

        // A song that names no chain follows the default sounds and is not written to; lines the app could not read stop the move.
        const auto follows = moveToMixer (SongSounds::fromText ("program = 9\nlooper = Dreams\n"), names, feeds, mixer, load);
        const auto odd = moveToMixer (SongSounds::fromText ("chain 4 = Vocal\nsend = Vocal\n"), names, feeds, mixer, load);
        check (! follows.changed && ! odd.changed && odd.notes.size() == 1, "move to the mixer: a song with no chains of its own is left to follow the default sounds, and a file with a line the app cannot read is left alone");

        // A venue whose reverbs and delays are switched off or renamed still gets the songs' effects, in the places the mixer starts with
        // (Tom, 27 Nov 2026: the button moved nothing, because his mixer reverbs were off while the chains still did the job).
        auto bare = defaultMixerSetup();
        for (auto& x : bare.fx)
            x.on = false;
        bare.fx[0].name = "Plate";
        bare.fx[1].name = "Echo";
        bare.fx[2].name = "Hall";
        const auto offVenue = moveToMixer (song, names, feeds, bare, load);
        check (offVenue.changed && offVenue.song.mixerEffects.size() == 3 && offVenue.song.mixerEffects[0].effect == "fx 3" && offVenue.song.mixerEffects[1].effect == "fx 1"
               && offVenue.song.mixerEffects[2].effect == "fx 2" && offVenue.sends.size() == 3,
               "move to the mixer: mixer reverbs and delays that are switched off or have been renamed are still used (" + juce::String (offVenue.song.mixerEffects.size()) + " lines)");

        // The slots are Tom's to name (28 Dec 2026): a song file that calls one by the name it had before that day still finds it
        // after a rename, a name a slot has now wins over an old one, and every line the rig writes names the slot by its number.
        {
            auto moved = bare;
            moved.fx[3].name = "Vocal delay";       // the fourth slot now has the name the second started with
            juce::StringArray problems;
            const auto old = SongSounds::fromText ("send = Vocal / Vocal plate = -6\nmixer effect = Vocal delay / tapedelay / time = 121\nmixer effect = Instrument room / room\n");
            const auto oldSends = resolveSends (old, nullptr, bare, problems);
            const auto oldFx = resolveMixerEffects (old, nullptr, bare, problems);
            check (mixerEffectFromWords ("Vocal plate", bare) == 0 && mixerEffectFromWords ("vocal delay", bare) == 1 && mixerEffectFromWords ("Instrument room", bare) == 2
                   && mixerEffectFromWords ("Spare (tape echo)", bare) == 3 && mixerEffectFromWords ("Echo", bare) == 1 && mixerEffectFromWords ("Vocal delay", moved) == 3
                   && mixerEffectFromWords ("Nobody", bare) == -1 && mixerEffectFromWords ("FX 2", defaultMixerSetup()) == 1
                   && oldSends.size() == 1 && oldSends[0].fx == 0 && oldFx.size() == 2 && problems.isEmpty()
                   && mixerEffectLine (1, {}, bare).effect == "fx 2"
                   // Slots 5 to 8 (28 Dec 2026) are named the same way, and no number past the last finds one.
                   && mixerEffectFromWords ("fx 8", bare) == 7 && mixerEffectFromWords ("FX 5", defaultMixerSetup()) == 4 && mixerEffectFromWords ("fx 9", bare) == -1
                   && mixerEffectLine (6, {}, bare).effect == "fx 7",
                   "mixer effect slots: a song that names a slot as it was called before the slots became plain ones (Vocal plate, Vocal delay, Instrument room) still finds it "
                   "after Tom renames it, a name a slot has now comes first, and the rig writes a slot by its number so a rename never loses a line");
        }

        // Saving one mixer effect into a song replaces the line for that effect only.
        auto kept = m.song;
        fx::ChainModel echo;
        echo.slots.resize (1);
        echo.slots[0].type = "analogdelay";
        echo.slots[0].setParam ("time", 99.0f);
        putMixerEffect (kept, mixerEffectLine (1, echo, mixer), mixer);
        check (kept.mixerEffects.size() == 3 && kept.mixerEffects[2].type == "analogdelay" && valueOf (kept.mixerEffects[2], "time") == 99.0f && kept.mixerEffects[1].type == "plate"
               && kept.settings.size() == m.song.settings.size() && mixerEffectFromWords ("fx 2", mixer) == 1 && mixerEffectFromWords ("vocal delay", mixer) == 1,
               "save to this song: one mixer reverb or delay saved into a song replaces that effect's line and nothing else in the file");

        // Back to default: the song's own line for one effect goes, the others and the rest of the file stay,
        // and the song then resolves to the default sounds' effect.
        auto back = kept;
        SongSounds defaults;
        fx::ChainModel slap;
        slap.slots.resize (1);
        slap.slots[0].type = "tapedelay";
        slap.slots[0].setParam ("time", 250.0f);
        putMixerEffect (defaults, mixerEffectLine (1, slap, mixer), mixer);
        juce::StringArray none;
        const auto resolvedFx = [&] (const SongSounds& song)
        {
            for (const auto& x : resolveMixerEffects (song, &defaults, mixer, none))
                if (x.fx == 1 && ! x.effect.slots.empty())
                    return juce::String (x.effect.slots[0].type) + " " + juce::String (x.effect.slots[0].param ("time", 0.0f), 0);

            return juce::String ("none");
        };
        const auto before = resolvedFx (back);
        const bool dropped = dropMixerEffect (back, 1, mixer);
        check (dropped && ! dropMixerEffect (back, 1, mixer) && back.mixerEffects.size() == 2 && back.settings.size() == kept.settings.size()
               && before == "analogdelay 99" && resolvedFx (back) == "tapedelay 250",
               "back to default: a song's own mixer reverb or delay is taken out of its file alone, and the song then follows the default sounds (" + before + " then " + resolvedFx (back) + ")");
    }

    // ---- delays and reverbs ring out when a chain's effects are changed ----
    {
        // Playing through a delay, then the chain changes to one without it and the playing stops.
        ChainBench b;
        b.chain.setModel (delayChain());
        b.run (0.1, true);                      // the first set-up's own change-over
        const auto before = b.run (1.0, true);
        b.chain.setModel (plainChain());
        const auto across = b.run (0.05, true);
        const bool ringingAtOnce = b.chain.tailRinging();
        const auto after = b.run (3.0, false);

        check (ringingAtOnce, "tails: a chain with a delay that is changed starts ringing out");
        check (peak (after, 0.2, 0.5) > 0.01f && peak (after, 0.45, 0.75) > 0.005f,
               "tails: the old delay's repeats carry on after the chain changes (" + db (peak (after, 0.2, 0.5)) + " a quarter of a second on, "
               + db (peak (after, 0.45, 0.75)) + " after half a second)");
        check (biggestStep (across) < biggestStep (before) * 1.5f + 0.002f,
               "tails: the change-over itself does not click (biggest step " + juce::String (biggestStep (across), 4) + " against " + juce::String (biggestStep (before), 4) + " before)");
        check (peak (across) < peak (before) * 1.6f, "tails: the change-over is no louder than the playing was (" + db (peak (across)) + " against " + db (peak (before)) + ")");

        const auto later = b.run (9.0, false);
        check (! b.chain.tailRinging() && peak (later, 8.5) == 0.0f, "tails: the old effects are let go once the repeats have died away, and then there is silence");

        // The new chain is what is heard from the first moment: +6 dB shows within 20 ms.
        ChainBench c;
        c.chain.setModel (delayChain());
        c.run (0.5, true);
        c.chain.setModel (plainChain (6.0f));
        const auto fresh = c.run (0.05, true);
        check (peak (fresh, 0.03, 0.05) > 0.2f * 1.6f, "tails: the new effects are in within 20 ms while the old ones ring (" + db (peak (fresh, 0.03, 0.05)) + ")");

        // Another change while ringing: the tail steps aside in 10 ms so the new change is not held up.
        c.chain.setModel (plainChain (12.0f));
        c.run (0.3, true);
        const auto third = c.run (0.05, true);
        check (! c.chain.tailRinging() && peak (third) > 0.2f * 3.5f,
               "tails: a second change while the first is still ringing takes over at once (" + db (peak (third)) + ", ringing " + juce::String ((int) c.chain.tailRinging()) + ")");

        // A chain with no delay or reverb changes over in 10 ms, as before.
        ChainBench d;
        d.chain.setModel (plainChain (6.0f));
        d.run (0.2, true);
        d.chain.setModel (plainChain (0.0f));
        d.run (0.002, true);
        const bool plain = ! d.chain.tailRinging();
        const auto settled = d.run (0.1, false);
        check (plain && peak (settled, 0.02) == 0.0f, "tails: a chain with no delay or reverb still changes over in 10 ms and nothing lingers");

        // A delay that is switched off in the old chain does not ring.
        ChainBench e;
        auto off = delayChain();
        off.slots[1].on = false;
        e.chain.setModel (off);
        e.run (0.5, true);
        e.chain.setModel (plainChain());
        e.run (0.02, true);
        check (! e.chain.tailRinging(), "tails: a delay that was switched off has nothing to ring out");

        // The rig setting: tails off cuts them in 10 ms.
        ChainBench f;
        f.chain.setTailsRingOut (false);
        f.chain.setModel (delayChain());
        f.run (1.0, true);
        f.chain.setModel (plainChain());
        f.run (0.02, true);
        const auto cut = f.run (1.0, false);
        check (! f.chain.tailRinging() && peak (cut, 0.05) == 0.0f, "tails: with ringing out switched off, a changed chain's delay stops within 10 ms");

        // A delay that never dies away is faded out and let go at the longest time.
        ChainBench g;
        auto endless = delayChain();
        endless.slots[1].setParam ("feedback", 95.0f);
        g.chain.setModel (endless);
        g.run (2.0, true);
        g.chain.setModel (plainChain());
        const auto ring = g.run (fx::Chain::maxTailSeconds - 2.0, false);
        const bool stillGoing = g.chain.tailRinging() && peak (ring, fx::Chain::maxTailSeconds - 3.0) > 0.001f;
        const auto end = g.run (2.5, false);
        check (stillGoing && ! g.chain.tailRinging() && peak (end, 2.2) == 0.0f && biggestStep (end) < 0.01f,
               "tails: repeats that will not die are faded away by " + juce::String (fx::Chain::maxTailSeconds, 0) + " seconds, without a click");

        // The reverbs and the other delays count as having tails; a drive does not. (The first, simple plate, room and hall ring
        // out too, but are no longer on the list of effects that can be added: 28 Dec 2026.)
        juce::StringArray withTails;
        for (const auto& type : fx::effectTypes())
            if (auto made = type.make(); made->hasTail())
                withTails.add (type.id);
        withTails.sort (true);
        check (withTails.joinIntoString (" ") == "analogdelay classicverb delayproc deluxedelay digitaldelay drumecho dyndelay spring steelplate studiodelay tapedelay tapeecho tubedelay",
               "tails: the delays and reverbs are the effects that ring out (" + withTails.joinIntoString (", ") + ")");
    }

    // ---- a song change that keeps the same effects only moves their settings ----
    {
        ChainBench b;
        b.chain.setModel (delayChain());
        b.run (0.3, true);
        auto* delayBefore = b.chain.effect (1);
        auto same = delayChain();
        same.slots[1].setParam ("mix", 20.0f);
        same.slots[0].on = false;
        const bool gentle = b.chain.setModelGently (same);
        b.run (0.01, true);
        check (gentle && b.chain.effect (1) == delayBefore && ! b.chain.tailRinging()
                 && std::abs (b.chain.effect (1)->getParam (b.chain.effect (1)->paramIndex ("mix")) - 20.0f) < 0.001f
                 && ! b.chain.model().slots[0].on && std::abs (b.chain.model().slots[1].param ("mix", 0.0f) - 20.0f) < 0.001f,
               "songs: a change to a chain with the same effects in the same order moves the settings and restarts nothing");
        check (! b.chain.setModelGently (plainChain()) && b.chain.model().slots.size() == 1,
               "songs: a change to different effects builds the new chain");
    }

    // ---- song files: reading and writing ----
    const juce::StringArray chainNames { "Electric", "Acoustic", "Vocal", "Chain 4" };

    {
        const juce::String text =
            "# a song written by hand\n"
            "program = 11\n"
            "looper = Wicked Game\n"
            "chain 1 = Comp & GE7 for Electric\n"
            "chain 1 = TubeScreamer + Klon Boost\n"
            "Vocal = Starter - Vocal\n"
            "chain 4 = (empty)\n"
            "set = chain 1 / ts / drive = 7.5\n"
            "set = Vocal / Vocal harmony / off\n"
            "switch 9 = chain 1 / next amp\n"
            "switch CTL3 = vocal / delay throw\n"
            "switch 8 = tap tempo\n"
            "amps = chain 1 / Dream 65 - Clean / Dream 65 - Driven\n"
            "this line means nothing\n";
        const auto s = SongSounds::fromText (text);

        check (s.program == 11 && s.looper == "Wicked Game", "song file: the program number and the looper layout are read");
        check (s.chains.size() == 3 && s.chains[0].presets.size() == 2 && s.chains[0].presets[1] == "TubeScreamer + Klon Boost" && s.chains[2].presets.isEmpty(),
               "song file: two lines for one chain stack its presets, a preset's name may hold a plus sign, and (empty) empties a chain");
        check (s.settings.size() == 2 && s.settings[0].setting == "drive" && s.settings[0].value == "7.5" && s.settings[1].setting == "on" && s.settings[1].value == "0",
               "song file: 'set' lines carry a value or on/off");
        check (s.hasSwitches && s.switches.size() == 3 && s.switches[1].sw == 9 && s.switches[1].action == "delay throw" && s.switches[2].chain.isEmpty(),
               "song file: switch lines are read, CTL3 by name, tap tempo without a chain");
        check (s.amps.size() == 1 && s.amps[0].models.size() == 2, "song file: the amp switch's list is read");
        check (s.notUnderstood.size() == 1, "song file: a line that means nothing is kept for the report, not dropped silently");

        const auto again = SongSounds::fromText (s.toText ("Wicked Game", chainNames));
        check (again.toText ("x") == s.toText ("x") && again.program == 11 && again.switches.size() == 3,
               "song file: what the app writes reads back the same");
        check (SongSounds::fromText ("switches = none\n").hasSwitches && ! SongSounds::fromText ("program = 3\n").saysAnything(),
               "song file: 'switches = none' takes every switch back for the looper; a file with only a program number names no sounds");

        check (chainFromWords ("chain 3", chainNames) == 2 && chainFromWords ("vocal", chainNames) == 2 && chainFromWords ("2", chainNames) == 1
                 && chainFromWords ("Chain 4", chainNames) == 3 && chainFromWords ("drums", chainNames) == -1 && chainFromWords ("chain 5", chainNames) == -1,
               "song file: a chain is found by its number or by its own name");
    }

    // ---- working a song out against presets and the default sounds ----
    std::map<juce::String, fx::ChainModel> presets;
    presets["Comp and EQ"]  = chainOf ({ slot ("comp"), slot ("eq") });
    presets["Screamer"]     = chainOf ({ slot ("ts", { { "drive", 4.0f } }), slot ("klon", {}, false) });
    presets["Clean amp"]    = chainOf ({ slot ("gate"), slot ("amp"), slot ("spring", { { "reverb", 2.4f } }), slot ("tremolo", {}, false) });
    presets["Vocal"]        = chainOf ({ slot ("peq"), slot ("harmony", { { "key", 0.0f } }, false), slot ("digitaldelay") });
    presets["Acoustic"]     = chainOf ({ slot ("body"), slot ("peq"), slot ("peq", {}, false) });
    const PresetLoader loadFake = [&presets] (const juce::String& name, fx::ChainModel& m)
    {
        const auto found = presets.find (name);
        if (found == presets.end())
            return false;
        m = found->second;
        return true;
    };
    std::array<fx::ChainModel, EffectsRack::numChains> now;
    now[3] = chainOf ({ slot ("bass9") });

    {
        const auto fallback = SongSounds::fromText ("chain 1 = Comp and EQ\nchain 1 = Clean amp\nacoustic = Acoustic\nvocal = Vocal\n"
                                                    "set = chain 1 / spring / reverb = 1\nset = vocal / digitaldelay / off\n"
                                                    "switch 9 = chain 1 / next amp\n");
        const auto song = SongSounds::fromText ("chain 1 = Comp and EQ\nchain 1 = Clean amp\nchain 1 = Screamer\n"
                                                "set = chain 1 / Spring reverb / Reverb = 3.5\nset = chain 1 / tremolo / on\n"
                                                "set = vocal / harmony / key = 5\nset = vocal / harmony / on\n"
                                                "set = acoustic / peq #2 / on\n"
                                                "switch 7 = chain 1 / klon on off\nswitch 8 = chain 1 / ts on off\nswitch CTL4 = vocal / delay throw\n"
                                                "amps = Electric / Dream 65 - Clean / Dream 65 - Driven\n");
        const auto r = resolveSounds (song, &fallback, chainNames, now, loadFake);
        juce::StringArray order;
        for (const auto& s : r.model[0].slots)
            order.add (s.type);

        check (order.joinIntoString (" ") == "comp eq gate ts klon amp spring tremolo",
               "songs: a song's presets stack in the order written, a drive preset landing in front of the amp (" + order.joinIntoString (" > ") + ")");
        {
            // The boost a drive swap keeps is the gold overdrive: the circuit one (horseman, Tom's pick of 30 Dec 2026) or, in an older preset, the first (klon);
            // with the Marshall box in the chain it is the Tube Screamer (Tom, 30 Nov 2026).
            const std::vector<fx::SlotModel> circuit { { "ts", true, {}, {} }, { "horseman", false, {}, {} } }, first { { "klon", false, {}, {} } },
                                             marshall { { "marshall", true, {}, {} }, { "horseman", false, {}, {} }, { "ts", false, {}, {} } };
            check (boostSlot (circuit) == 1 && boostSlot (first) == 0 && boostSlot (marshall) == 2,
                   "songs: the boost kept across a drive swap is the circuit gold overdrive or the first one, and the Tube Screamer beside the Marshall box");
        }
        check (r.problems.isEmpty(), "songs: a song that names real presets, effects and settings has no problems (" + r.problems.joinIntoString (" | ") + ")");
        check (r.from[0] == 1 && r.from[1] == 2 && r.from[2] == 2 && r.from[3] == 0 && ! r.has[3] && r.recipe[0].size() == 3,
               "songs: a chain the song names is its own, one it does not name takes the default sounds, one neither names is left alone");
        check (std::abs (r.model[0].slots[6].param ("reverb", 0.0f) - 3.5f) < 0.001f && r.model[0].slots[7].on,
               "songs: the song's own changes sit on top of its presets, by an effect's id or its name on screen");
        check (std::abs (r.model[2].slots[1].param ("key", 0.0f) - 5.0f) < 0.001f && r.model[2].slots[1].on && ! r.model[2].slots[2].on,
               "songs: a song can change one setting of a chain it takes from the default (the harmony's key), and the default's own changes stay");
        check (r.model[1].slots[2].on && ! presets["Acoustic"].slots[2].on, "songs: 'peq #2' means the second Channel EQ in the chain, and the preset itself is not touched");
        check (r.hasSwitches && r.switches.size() == 3 && r.switches[0].sw == 6 && r.switches[0].action == 14 && r.switches[1].action == 13
                 && r.switches[2].sw == 10 && r.switches[2].chain == 2 && r.switches[2].action == 5,
               "songs: a switch names an effect, and lands on the slot that effect ends up in once the presets are stacked");
        check (r.amps[0].size() == 2 && r.amps[0][1] == "Dream 65 - Driven", "songs: the amp switch's list goes to its chain");

        // The default alone, for a song with no file.
        const auto generic = resolveSounds ({}, &fallback, chainNames, now, loadFake);
        check (generic.from[0] == 2 && std::abs (generic.model[0].slots[4].param ("reverb", 0.0f) - 1.0f) < 0.001f
                 && generic.hasSwitches && generic.switches.size() == 1 && generic.switches[0].action == 7,
               "songs: a song with no file takes the default sounds, their own changes and their switches");

        // Edit a preset once and every song that names it follows.
        presets["Screamer"].slots[0].setParam ("drive", 8.0f);
        const auto afterEdit = resolveSounds (song, &fallback, chainNames, now, loadFake);
        check (std::abs (afterEdit.model[0].slots[3].param ("drive", 0.0f) - 8.0f) < 0.001f,
               "songs: a song names its presets rather than copying them, so an edited preset is what the song gets next time");

        // Problems are said, not swallowed.
        const auto bad = SongSounds::fromText ("chain 1 = No such preset\ndrums = Vocal\nset = vocal / flanger / mix = 3\nset = vocal / peq / sparkle = 3\n"
                                               "switch 3 = vocal / juggle\nswitch 4 = next amp\n");
        const auto br = resolveSounds (bad, &fallback, chainNames, now, loadFake);
        check (br.problems.size() == 6 && br.problems[0].contains ("No such preset") && br.problems[0].contains ("was not set by this song") && br.has[0] && br.from[0] == 2 && br.problems.joinIntoString (" ").contains ("no chain called \"drums\"")
                 && br.problems.joinIntoString (" ").contains ("juggle") && br.switches.empty(),
               "songs: a missing preset, an unknown chain, effect, setting or switch job each get a plain sentence (" + juce::String (br.problems.size()) + " problems)");
    }

    // ---- a chain as it stands, put back into words ----
    {
        auto built = presets["Comp and EQ"];
        built.addFrom (presets["Clean amp"], fx::Chain::maxSlots);
        const juce::StringArray recipe { "Comp and EQ", "Clean amp" };
        check (describeChain (built, recipe, "chain 1", loadFake).matches && describeChain (built, recipe, "chain 1", loadFake).changes.empty(),
               "songs: a chain just built from its presets is described as those presets with no changes");

        built.slots[4].setParam ("reverb", 6.25f);
        built.slots[5].on = true;
        built.slots[3].setText ("model", "Dream 65 - Driven");
        const auto d = describeChain (built, recipe, "chain 1", loadFake);
        check (d.matches && d.changes.size() == 3 && d.changes[0].effect == "amp" && d.changes[0].setting == "model"
                 && d.changes[1].effect == "spring" && d.changes[1].value == "6.25" && d.changes[2].setting == "on" && d.changes[2].value == "1",
               "songs: knobs turned since the presets were loaded come out as the song's own changes (" + juce::String (d.changes.size()) + ")");

        // The amp's tone knobs (kept per capture, 1 Jan 2027): the chain's model mirrors them, but they are never a song's
        // own change and never written into a preset's text.
        {
            auto mirrored = presets["Comp and EQ"];
            mirrored.addFrom (presets["Clean amp"], fx::Chain::maxSlots);
            bool hasAmp = false;
            for (auto& sm : mirrored.slots)
                if (sm.type == "amp")
                {
                    sm.setParam ("bass", 7.0f);
                    sm.setParam ("output", 3.5f);
                    hasAmp = true;
                }
            const auto dm = describeChain (mirrored, recipe, "chain 1", loadFake);
            const auto text = juce::String (mirrored.toText());
            check (hasAmp && dm.matches && dm.changes.size() == 1 && dm.changes[0].setting == "output" && ! text.contains ("\nbass=") && text.contains ("\noutput=3.5"),
                   "songs: the amp's tone knobs, kept per capture, are never a song's own change or a preset's line (" + juce::String (dm.changes.size()) + " changes)");
        }

        built.slots.erase (built.slots.begin());
        check (! describeChain (built, recipe, "chain 1", loadFake).matches && ! describeChain (built, {}, "chain 1", loadFake).matches,
               "songs: a chain rearranged by hand, or never built from presets, cannot be named by presets");
        check (slotWords (presets["Acoustic"], 2) == "peq #2" && slotFromWords (presets["Acoustic"], "Channel EQ #2") == 2 && slotFromWords (presets["Acoustic"], "wah") == -1,
               "songs: the second of two like effects is '#2', by id or by its name on screen");
    }

    // ---- the song book: the Song box, files in the songs folder, program changes, keeping sounds ----
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test songs");
        root.deleteRecursively();
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();

        for (const auto& [name, model] : presets)
            presetDir.getChildFile (name + ".txt").replaceWithText (juce::String (model.toText()));

        AudioEngine engine;
        engine.openSimulated (rate, block, 16, 16);
        auto& rack = engine.effects();

        for (int c = 0; c < 3; ++c)
        {
            auto r = rack.routing (c);
            r.on = true;
            r.name = chainNames[c];
            rack.setRouting (c, r);
        }

        SongBook book (engine, songDir, presetDir);
        int changes = 0;
        book.onChanged = [&changes] { ++changes; };
        const int builtIns = numBuiltInSongs();
        check (book.numEntries() == builtIns && ! book.hasDefault() && book.entryForProgram (11) == book.entryNamed ("Wicked Game") && book.entryForProgram (11) >= 0,
               "song book: with an empty songs folder the list is the built-in looper layouts, found by their RC-600 memory numbers");

        // No files at all: loading a song leaves the effects alone.
        const auto handBuilt = chainOf ({ slot ("fuzz") });
        rack.chain (0).setModel (handBuilt);
        book.load (book.entryNamed ("Dreams"), "test");
        check (book.song().title() == "Dreams" && rack.chain (0).model().slots.size() == 1 && rack.chain (0).model().slots[0].type == "fuzz" && changes > 0
                 && book.lastNote().contains ("stay as they were"),
               "song book: a song with no file and no default sounds sets the looper and leaves the effects as they were");

        // The default sounds and one song's own file, written as Claude would send them.
        songDir.getChildFile ("Default sounds.txt").replaceWithText ("chain 1 = Comp and EQ\nchain 1 = Clean amp\nacoustic = Acoustic\nvocal = Vocal\nswitch 9 = chain 1 / next amp\n");
        songDir.getChildFile ("Wicked Game.txt").replaceWithText ("chain 1 = Comp and EQ\nchain 1 = Clean amp\nchain 1 = Screamer\nset = chain 1 / spring / reverb = 5\n"
                                                                  "switch 7 = chain 1 / ts on off\nswitch CTL3 = vocal / delay throw\n");
        songDir.getChildFile ("Under The Bridge.txt").replaceWithText ("program = 3\nlooper = Dirty Slap\nset = vocal / harmony / key = 4\n");
        check (book.rescanIfChanged() && ! book.rescanIfChanged() && book.hasDefault() && book.numEntries() == builtIns + 1,
               "song book: files put in the songs folder are picked up by themselves, and a file that is not a built-in song becomes a new entry");
        check (rack.chain (0).model().slots.size() == 6 && rack.recipe (0).size() == 2 && rack.pedalAssign (0).sw == 8 && rack.pedalAssign (0).action == 7,
               "song book: when the default sounds change, the loaded song (which uses them) is set again (" + juce::String ((int) rack.chain (0).model().slots.size()) + " effects)");

        book.load (book.entryNamed ("Wicked Game"), "test");
        const auto& wg = rack.chain (0).model();
        check (wg.slots.size() == 8 && wg.slots[3].type == "ts" && std::abs (wg.slots[6].param ("reverb", 0.0f) - 5.0f) < 0.001f
                 && rack.recipe (0).size() == 3 && rack.chain (2).model().slots.size() == 3 && book.lastProblems().isEmpty(),
               "song book: loading a song builds its chains from its presets and its own changes, and the rest from the default (" + book.lastProblems().joinIntoString (" | ") + ")");
        check (rack.pedalAssign (0).sw == 6 && rack.pedalAssign (0).action == 13 && rack.pedalAssign (1).sw == 9 && rack.pedalAssign (1).chain == 2 && rack.pedalAssign (1).action == 5
                 && rack.pedalAssign (2).sw < 0 && rack.takePedal (6, false) == rack.isEnabled(),
               "song book: the song's switches replace the ones before, and the rest are handed back to the looper");
        check (book.statusLine().contains ("its own sounds on chain 1") && book.statusLine().contains ("default sounds on chain 2, 3") && book.statusLine().contains ("program 11"),
               "song book: the screen says where each chain's sound came from (" + book.statusLine() + ")");

        // Program changes, as Songbook Pro sends them.
        book.programChange (3, "test");
        check (book.currentEntry().name == "Under The Bridge" && book.song().title() == "Under The Bridge" && book.song().bank[0][0] == selfTestSong ("Dirty Slap").bank[0][0]
                 && std::abs (rack.chain (2).model().slots[1].param ("key", 0.0f) - 4.0f) < 0.001f && rack.chain (0).model().slots.size() == 6
                 && rack.pedalAssign (0).action == 7,
               "song book: program 3 loads the entry that carries it, with the general looper layout, the default sounds and the song's one change");
        book.programChange (11, "test");
        check (book.currentEntry().name == "Wicked Game" && book.song().rcMemory == 11, "song book: program 11 loads Wicked Game, as the RC-600's memory 11 does");

        // A program no entry carries: the general set-up with the default sounds. Loops are only cleared when the song really changes.
        book.programChange (4, "test");
        const auto general = book.currentEntry().name;
        const int changesBefore = changes;
        rack.chain (0).setSlotOn (0, false);
        book.programChange (8, "test");
        check (general == SongBook::generalLayout && book.currentEntry().name == general && rack.chain (0).model().slots[0].on && changes > changesBefore
                 && book.reportText().contains ("already loaded") && book.reportText().contains ("no entry has that number"),
               "song book: a program number with no entry of its own loads the general set-up, and the same set-up again only sets the sounds afresh");
        book.programChange (0, "test");
        book.programChange (129, "test");
        check (book.currentEntry().name == general, "song book: program numbers outside 1 to 128 are ignored");

        // Full titles (Tom, 3 Dec 2026): the screens show "Never Tear Us Apart", the entry, its file and its links keep "Never Tear U".
        {
            const int ntu = book.entryNamed ("Never Tear U");
            const bool shownFull = ntu >= 0 && book.entry (ntu).shown() == "Never Tear Us Apart" && book.entry (ntu).name == "Never Tear U"
                                && book.entryForProgram (20) == ntu && book.entry (book.entryNamed (SongBook::generalLayout)).shown() == "General set-up"
                                && book.entry (book.entryNamed ("Wicked Game")).shown() == "Wicked Game" && SongBook::fullTitleFor ("Not a memory").isEmpty();
            // The looper's name for a song (18 Dec 2026, W1 check of build 550): all 23 letters kept, so a ")" at the end is not lost;
            // a recording or crash come-back noted with the looper's name (22 letters before that day, or a built-in layout's) still finds its song.
            const auto longName = juce::String ("Claude test (delete me)");
            const bool looperNames = SongBook::looperNameOf (longName) == longName && SongBook::looperNameOf (longName + " and more").length() == 23
                                  && book.entryForLooperName (SongBook::generalLayout) == book.entryNamed (SongBook::generalLayout)
                                  && book.entryForLooperName ("Never Tear U") == ntu && book.entryForLooperName ("No such song") < 0;
            check (looperNames, "song book: the looper keeps a song's name to 23 letters (a name ending in \")\" keeps it), and a name noted by the looper finds its song");
            const int before = book.numEntries();
            songDir.getChildFile ("Never Tear U.txt").replaceWithText ("chain 1 = Comp and EQ\n");                       // Tom's own file, as on his laptop
            songDir.getChildFile ("Title test.txt").replaceWithText ("program = 77\ntitle = Under The Bridge (live)\nlooper = Never Tear Us Apart\n");
            book.rescanIfChanged();
            const int own = book.entryNamed ("Title test");
            const bool linked = book.numEntries() == before + 1 && book.entry (book.entryNamed ("Never Tear U")).hasFile
                             && book.entry (book.entryNamed ("Never Tear U")).shown() == "Never Tear Us Apart"
                             && own >= 0 && book.entry (own).shown() == "Under The Bridge (live)" && book.entry (own).layout == ntu
                             && book.entry (own).sounds.notUnderstood.isEmpty();
            book.programChange (77, "test");
            book.keepForCurrent();
            const auto kept = songDir.getChildFile ("Title test.txt").loadFileAsString().replace ("\r\n", "\n");
            const bool keptTitle = kept.contains ("title = Under The Bridge (live)") && kept.contains ("looper = Never Tear U\n") && book.statusLine().startsWith ("Under The Bridge (live) (program 77)")
                                && book.reportText().contains ("short name (its file, Songbook links and 'looper =' lines): Title test");
            const auto refused = book.addEntry ("Never Tear Us Apart", 0);
            songDir.getChildFile ("Never Tear U.txt").deleteFile();
            songDir.getChildFile ("Title test.txt").deleteFile();
            book.rescanIfChanged();
            book.programChange (4, "test");
            check (shownFull && linked && keptTitle && refused.contains ("already a song called") && book.numEntries() == before,
                   "song book: full titles are shown, while the short name stays the file's name and what 'looper =' writes (" + refused + ")");
        }

        // Keep: turn a knob, press Keep, and the file names the presets plus the one change.
        book.load (book.entryNamed ("Dreams"), "test");
        rack.chain (0).setParam (4, rack.chain (0).effect (4)->paramIndex ("reverb"), 7.0f);
        rack.setPedalAssign (1, { 4, 0, 10 + 4 });
        book.keepForCurrent();
        const auto dreams = songDir.getChildFile ("Dreams.txt").loadFileAsString().replace ("\r\n", "\n");
        check (dreams.contains ("chain 1 = Comp and EQ\nchain 1 = Clean amp\n") && dreams.contains ("set = chain 1 / spring / reverb = 7\n")
                 && dreams.contains ("switch 9 = chain 1 / next amp\n") && dreams.contains ("switch 5 = chain 1 / spring on off\n")
                 && ! dreams.contains ("\nchain 2 =") && ! dreams.contains ("\nchain 3 =") && ! dreams.contains ("\nchain 4 =") && ! dreams.contains ("program ="),
               "song book: Keep writes the presets a chain was built from plus what was changed since, and leaves out chains that match the default");
        book.load (book.entryNamed ("Wicked Game"), "test");
        book.load (book.entryNamed ("Dreams"), "test");
        check (std::abs (rack.chain (0).model().slots[4].param ("reverb", 0.0f) - 7.0f) < 0.001f && rack.pedalAssign (1).sw == 4 && rack.pedalAssign (1).action == 14
                 && book.currentEntry().hasFile && book.lastProblems().isEmpty(),
               "song book: a kept song comes back as it was kept");

        // Edit a preset once: the next load of every song that names it has the change.
        auto louder = presets["Comp and EQ"];
        louder.slots[0].setParam ("output", 3.0f);
        presetDir.getChildFile ("Comp and EQ.txt").replaceWithText (juce::String (louder.toText()));
        book.load (book.entryNamed ("Wicked Game"), "test");
        const float inWicked = rack.chain (0).model().slots[0].param ("output", 0.0f);
        book.load (book.entryNamed ("Dreams"), "test");
        check (std::abs (inWicked - 3.0f) < 0.001f && std::abs (rack.chain (0).model().slots[0].param ("output", 0.0f) - 3.0f) < 0.001f
                 && std::abs (rack.chain (0).model().slots[4].param ("reverb", 0.0f) - 7.0f) < 0.001f,
               "song book: a preset edited once is heard in every song that names it, and each song's own changes stay");

        // A chain rearranged by hand has no presets to name: Keep saves it as a preset of the song's own.
        auto byHand = rack.chain (1).model();
        byHand.slots.push_back (slot ("room"));
        rack.chain (1).setModel (byHand);
        const auto said = book.keepForCurrent();
        const auto ownPreset = presetDir.getChildFile ("Dreams - Acoustic.txt");
        check (ownPreset.existsAsFile() && songDir.getChildFile ("Dreams.txt").loadFileAsString().replace ("\r\n", "\n").contains ("chain 2 = Dreams - Acoustic\n") && said.contains ("new preset")
                 && rack.chain (1).model().slots.size() == 4 && rack.recipe (1).size() == 1,
               "song book: a chain that no longer matches its presets is kept as a new preset named after the song, and the screen says so");

        // Edit once for every song: turn a knob in a stacked chain and save it back into the preset it came from.
        book.load (book.entryNamed ("Wicked Game"), "test");
        rack.chain (0).setParam (3, rack.chain (0).effect (3)->paramIndex ("tone"), 9.0f);       // the Screamer's
        rack.chain (0).setParam (1, 0, rack.chain (0).effect (1)->getParam (0) + 2.0f);            // the EQ's first slider
        const auto owners = slotOwners (rack.recipe (0), book.loader());
        const auto saved = saveBackToPresets (rack, 0, presetDir);
        fx::ChainModel screamer, compEq, cleanAmp;
        book.loader() ("Screamer", screamer);
        book.loader() ("Comp and EQ", compEq);
        book.loader() ("Clean amp", cleanAmp);
        check (owners == std::vector<int> ({ 0, 0, 1, 2, 2, 1, 1, 1 }) && saved.contains ("\"Screamer\"") && saved.contains ("\"Comp and EQ\"") && ! saved.contains ("Clean amp")
                 && screamer.slots.size() == 2 && std::abs (screamer.slots[0].param ("tone", 0.0f) - 9.0f) < 0.001f && compEq.slots.size() == 2
                 && cleanAmp.slots.size() == 4 && std::abs (cleanAmp.slots[2].param ("reverb", 0.0f) - 2.4f) < 0.001f,
               "song book: Update its presets saves only the knobs turned since the song loaded, each into its own preset; the song's own change (reverb 5) stays out of the preset (" + saved + ")");
        check (saveBackToPresets (rack, 0, presetDir).contains ("nothing to save"), "song book: saving back again finds nothing new to save");

        // The amp's tone knobs are kept per capture (ParamInfo::kept), never in a preset (1 Jan 2027): a chain's model mirrors
        // them, so a baseline that holds another figure must not make Update its presets write the amp's preset again.
        {
            const auto asLoaded = rack.baseline (0);
            auto base = asLoaded;
            bool hasAmp = false;
            for (auto& sm : base.slots)
                if (sm.type == "amp")
                {
                    sm.setParam ("bass", 2.0f);
                    hasAmp = true;
                }
            rack.setBaseline (0, base);
            const auto said = saveBackToPresets (rack, 0, presetDir);
            rack.setBaseline (0, asLoaded);
            check (hasAmp && said.contains ("nothing to save") && ! presetDir.getChildFile ("Clean amp.txt").loadFileAsString().contains ("\nbass="),
                   "song book: the amp's tone knobs (kept per capture) are never a change Update its presets saves (" + said + ")");
        }

        // An effect added to a stacked chain: Update its presets puts it into the preset it belongs with,
        // and loading the presets again gives the same chain (Tom, 27 Nov 2026: a volume pedal in front of the amp).
        {
            const auto before = rack.chain (0).model();
            auto withPedal = before;
            size_t ampAt = 0;
            while (ampAt < withPedal.slots.size() && withPedal.slots[ampAt].type != "amp") ++ampAt;
            withPedal.slots.insert (withPedal.slots.begin() + (std::ptrdiff_t) ampAt, slot ("volume"));
            withPedal.slots[0].on = ! withPedal.slots[0].on;                 // and a change to an effect that was already there
            rack.chain (0).setModel (withPedal);
            const auto said = saveBackToPresets (rack, 0, presetDir);
            fx::ChainModel again, part;
            const auto recipe = rack.recipe (0);
            bool loaded = true;
            for (int i = 0; i < recipe.size(); ++i)
            {
                loaded = loaded && book.loader() (recipe[i], part);
                if (i == 0) again = part; else again.addFrom (part, fx::Chain::maxSlots);
            }
            bool same = loaded && again.slots.size() == withPedal.slots.size();
            for (size_t k = 0; same && k < again.slots.size(); ++k)
                same = again.slots[k].type == withPedal.slots[k].type;
            fx::ChainModel screamerNow, compEqNow;
            book.loader() ("Screamer", screamerNow);
            book.loader() ("Comp and EQ", compEqNow);
            const auto ownersNow = slotOwners (recipe, book.loader());
            check (said.contains ("new line-up") && same && ampAt < withPedal.slots.size() && screamerNow.slots.size() == 2
                     && compEqNow.slots[0].on == withPedal.slots[0].on && ownersNow.size() == withPedal.slots.size(),
                   "song book: a volume pedal added in front of the amp of a stacked chain is saved by Update its presets, the drives stay in their own preset, and the presets stack back into the same chain (" + said + ")");
            check (saveBackToPresets (rack, 0, presetDir).contains ("nothing to save"), "song book: after the new line-up is saved there is nothing more to save");

            // Taken out again: the preset loses it.
            auto without = withPedal;
            without.slots.erase (without.slots.begin() + (std::ptrdiff_t) ampAt);
            rack.chain (0).setModel (without);
            const auto saidOut = saveBackToPresets (rack, 0, presetDir);
            check (saidOut.contains ("new line-up") && slotOwners (recipe, book.loader()).size() == before.slots.size(),
                   "song book: an effect taken out of a stacked chain is taken out of its preset by Update its presets (" + saidOut + ")");
            without.slots[0].on = before.slots[0].on;
            rack.chain (0).setModel (without);
            saveBackToPresets (rack, 0, presetDir);
        }

        // A volume pedal's place is the pedal's, never the one a preset saved (Tom, 27 Nov 2026).
        {
            const auto file = presetDir.getChildFile ("Comp and EQ.txt");
            const auto original = file.loadFileAsString();
            file.replaceWithText (original.trimEnd() + "\nslot=volume\non=1\npedal=100\n");
            const auto pedalOf = [&rack]
            {
                for (const auto& sm : rack.chain (0).model().slots)
                    if (sm.type == "volume")
                        return sm.param ("pedal", -1.0f);
                return -2.0f;
            };
            book.load (book.entryNamed ("Dreams"), "test");
            rack.moveExpressionPedal (30.0f);
            book.load (book.entryNamed ("Wicked Game"), "test");
            const float loadedAt = pedalOf();
            const auto nothing = saveBackToPresets (rack, 0, presetDir);
            rack.moveExpressionPedal (0.0f);
            const auto stillNothing = saveBackToPresets (rack, 0, presetDir);
            book.load (book.entryNamed ("Dreams"), "test");
            book.load (book.entryNamed ("Wicked Game"), "test");
            check (std::abs (loadedAt - 30.0f) < 0.01f && nothing.contains ("nothing to save") && stillNothing.contains ("nothing to save") && std::abs (pedalOf()) < 0.01f,
                   "song book: a song loads its volume pedal where the pedal is now (30, then 0), not at the 100 its preset saved, and moving the pedal is not a change to save");
            file.replaceWithText (original);
            book.load (book.entryNamed ("Dreams"), "test");
            book.load (book.entryNamed ("Wicked Game"), "test");
        }

        // Tidy unused presets: list first, move on the second press, nothing a song names is touched, and one press puts them back.
        {
            presetDir.getChildFile ("Spare one.txt").replaceWithText ("slot=boost\non=1\n");
            presetDir.getChildFile ("Spare two.txt").replaceWithText ("slot=boost\non=1\n");
            const auto countHere = [&presetDir] { return presetDir.findChildFiles (juce::File::findFiles, false, "*.txt").size(); };
            const int before = countHere();
            const auto unused = book.unusedPresets();
            const auto listed = book.tidyPresets();
            const int afterFirst = countHere();
            const auto moved = book.tidyPresets();
            const int afterSecond = countHere();
            const auto asideFolders = presetDir.findChildFiles (juce::File::findDirectories, false, "Not used*");
            const bool inAside = asideFolders.size() == 1 && asideFolders[0].getChildFile ("Spare one.txt").existsAsFile();
            book.load (book.entryNamed ("Dreams"), "test");
            const bool dreamsFine = book.statusLine().isNotEmpty() && ! book.reportText().contains ("is not in the Effect presets folder");
            book.load (book.entryNamed ("Wicked Game"), "test");
            const bool wickedFine = ! book.reportText().contains ("is not in the Effect presets folder");
            const auto nothingLeft = book.tidyPresets();
            const auto back = book.restoreTidiedPresets();
            check (unused.contains ("Spare one") && unused.contains ("Spare two") && ! unused.contains ("Comp and EQ") && ! unused.contains ("Screamer") && ! unused.contains ("Clean amp")
                     && listed.contains ("Spare one") && listed.contains ("again") && afterFirst == before
                     && moved.startsWith ("Moved " + juce::String (unused.size())) && afterSecond == before - unused.size() && inAside && dreamsFine && wickedFine && nothingLeft.startsWith ("Nothing to tidy")
                     && back.startsWith ("Put " + juce::String (unused.size())) && countHere() == before
                     && presetDir.findChildFiles (juce::File::findDirectories, false, "Not used*").isEmpty(),
                   "song book: Tidy unused presets lists them first, moves them aside on the second press, leaves every preset a song names, and Put the presets back undoes it ("
                     + listed.upToFirstOccurrenceOf (".", true, false) + " / " + moved.upToFirstOccurrenceOf (".", true, false) + " / " + back + ")");
            presetDir.getChildFile ("Spare one.txt").deleteFile();
            presetDir.getChildFile ("Spare two.txt").deleteFile();
        }
        EffectsRack reopened;
        reopened.loadStateText (rack.stateText());
        check (reopened.baseline (0).toText() == rack.baseline (0).toText() && reopened.baseline (0).slots.size() == 8,
               "song book: the chain as it was loaded is remembered across a restart, so Update its presets still knows what was changed");
        book.load (book.entryNamed ("Dreams"), "test");

        // Forget, and a new entry copied from the loaded one.
        book.forgetCurrent();
        check (! songDir.getChildFile ("Dreams.txt").existsAsFile() && ! book.currentEntry().hasFile && rack.chain (1).model().slots.size() == 3
                 && std::abs (rack.chain (0).model().slots[4].param ("reverb", 0.0f) - 2.4f) < 0.001f,
               "song book: Forget removes a song's own sounds and it follows the default again");
        check (book.addEntry ("Wicked Game", 50).isNotEmpty() && book.addEntry ("New One", 11).contains ("Wicked Game") && book.addEntry ("", 0).isNotEmpty()
                 && book.addEntry ("New One", 200).isNotEmpty(),
               "song book: a new entry needs a name of its own and a program number nothing else has");
        rack.chain (2).setParam (1, rack.chain (2).effect (1)->paramIndex ("key"), 9.0f);
        const auto error = book.addEntry ("Hallelujah", 7);
        check (error.isEmpty() && book.currentEntry().name == "Hallelujah" && book.entryForProgram (7) == book.currentIndex()
                 && songDir.getChildFile ("Hallelujah.txt").loadFileAsString().replace ("\r\n", "\n").contains ("looper = Dreams\n")
                 && songDir.getChildFile ("Hallelujah.txt").loadFileAsString().replace ("\r\n", "\n").contains ("set = chain 3 / harmony / key = 9\n")
                 && book.song().bank[0][0] == selfTestSong ("Dreams").bank[0][0],
               "song book: a new entry takes the loaded song's looper layout and the sounds as they stand (" + error + ")");

        // Keep as the default.
        book.load (book.entryNamed ("Yellow"), "test");
        rack.chain (0).setParam (4, rack.chain (0).effect (4)->paramIndex ("decay"), 8.0f);
        book.keepAsDefault();
        book.load (book.entryNamed ("Cocaine"), "test");
        check (std::abs (rack.chain (0).model().slots[4].param ("decay", 0.0f) - 8.0f) < 0.001f
                 && songDir.getChildFile ("Default sounds.txt").loadFileAsString().replace ("\r\n", "\n").contains ("set = chain 1 / spring / decay = 8\n"),
               "song book: Keep as the default changes what every song without its own lines gets");

        // A song's own tempo line is the looper's guide for how many bars the first loop is.
        {
            const double yellowSaved = selfTestSong ("Yellow").savedBpm;
            songDir.getChildFile ("Yellow.txt").replaceWithText ("tempo = 92.5\n");
            songDir.getChildFile ("Under The Bridge.txt").replaceWithText ("program = 3\nlooper = Dirty Slap\ntempo = 84\nset = vocal / harmony / key = 4\n");
            book.rescanIfChanged();
            book.load (book.entryNamed ("Yellow"), "test");
            const bool builtInGuided = std::abs (book.song().savedBpm - 92.5) < 0.01 && book.song().tempoGuide
                                         && book.reportText().contains ("Tempo guide for the first loop: 92.5");
            book.keepForCurrent();
            const bool kept = songDir.getChildFile ("Yellow.txt").loadFileAsString().replace ("\r\n", "\n").contains ("tempo = 92.5\n");
            book.load (book.entryNamed ("Under The Bridge"), "test");
            const bool borrowedGuided = std::abs (book.song().savedBpm - 84.0) < 0.01 && book.song().tempoGuide;
            songDir.getChildFile ("Yellow.txt").deleteFile();
            book.rescanIfChanged();
            book.load (book.entryNamed ("Yellow"), "test");
            check (builtInGuided && kept && borrowedGuided && std::abs (book.song().savedBpm - yellowSaved) < 0.01 && yellowSaved < 120.0,
                   "song book: a song's \"tempo =\" line guides the first loop's bar count, is kept when the song is kept, and Yellow's own guide is no longer double time");
            book.load (book.entryNamed ("Cocaine"), "test");
        }

        // A song file with a mistake says so in the report.
        songDir.getChildFile ("Cocaine.txt").replaceWithText ("chain 1 = Not there\nwhat is this\n");
        book.rescanIfChanged();
        const auto report = book.reportText();
        check (report.contains ("PROBLEM: The preset \"Not there\"") && report.contains ("Line not understood") && report.contains ("Song loaded: Cocaine (program 14)")
                 && report.contains ("Program numbers:") && report.contains ("7 Hallelujah"),
               "song book: the report names the song, its program number, and each problem in its file");

        // The folder check (GigRig --check-songs) finds the same mistake without anyone loading the song.
        {
            const auto checked = book.checkEverySong();
            const auto listed = book.checkEverySong (true);
            check (checked.contains (" 1 with a problem.") && checked.contains ("PROBLEM  ") && checked.contains ("The preset \"Not there\"") && checked.contains ("Line not understood: what is this")
                     && listed.contains ("    chain 1 slot 1 "),
                   "song book: the check of a whole folder names the one song with a mistake and what is wrong with it, and can list every setting each song ends up with");
            book.load (book.entryNamed ("Cocaine"), "test");
        }

        // The app's start: the looper layout only, the effects as the rack remembers them.
        const auto effectsBefore = rack.chain (0).model().toText();
        songDir.getChildFile ("Cocaine.txt").deleteFile();
        book.rescan();
        book.load (book.entryNamed ("Wicked Game"), "the app started", false);
        check (rack.chain (0).model().toText() == effectsBefore && book.song().title() == "Wicked Game",
               "song book: at the app's start the first song sets the looper only; the effects come back from the app's own memory");

        // The rack remembers which presets a chain is made of.
        EffectsRack other;
        other.loadStateText (rack.stateText());
        check (other.recipe (0) == rack.recipe (0) && ! rack.recipe (0).isEmpty() && other.pedalAssign (0).action == rack.pedalAssign (0).action
                 && other.tailsRingOut() && rack.stateText().contains ("rack.tails=1"),
               "song book: the presets a chain was built from, all six switches and the ring-out setting are saved with the rack");

        root.deleteRecursively();
    }

    // ---- the amp-cycling switch ----
    {
        AudioEngine engine;
        engine.openSimulated (rate, block, 16, 16);
        auto& rack = engine.effects();
        rack.setEnabled (true);
        const auto installed = ampmodels::names (juce::File (juce::String (fx::NamAmp::modelFolder())));
        rack.chain (0).setModel (chainOf ({ slot ("ts"), slot ("amp") }));
        const auto modelNow = [&rack] { return juce::String (rack.chain (0).model().slots[1].text ("model")); };
        juce::StringArray round;
        rack.chain (0).setText (1, "model", installed[0].toStdString());

        for (int i = 0; i < installed.size(); ++i)
        {
            rack.nextAmp (0);
            round.add (modelNow());
        }

        check (installed.size() == 3 && round[0] == installed[1] && round[1] == installed[2] && round[2] == installed[0] && rack.ampNote.contains (installed[0]),
               "amp switch: each press moves to the next amp model and comes round to the first (" + round.joinIntoString (" > ") + ")");

        rack.setAmpCycle (0, { installed[0], installed[2] });
        rack.nextAmp (0);
        const auto first = modelNow();
        rack.nextAmp (0);
        check (first == installed[2] && modelNow() == installed[0], "amp switch: a song's own list of amps is the round it steps through");

        rack.setPedalAssign (0, { 8, 0, 7 });
        rack.doPedalAction (rack.pedalAssign (0));
        check (modelNow() == installed[2] && rack.pedalText().contains ("next amp sound") && rack.takePedal (8, false),
               "amp switch: it works from a pedal switch, and the report says which switch");
        check (rack.nextAmp (1).contains ("no amp"), "amp switch: a chain with no amp says so and changes nothing");

        // Stepping amps while playing does not click: the amp fades from one model to the other.
        auto r = rack.routing (0);
        r.on = true;
        r.source = 9;
        r.out = { 2, true };
        rack.setRouting (0, r);
        std::vector<std::vector<float>> ins (16, std::vector<float> ((size_t) block, 0.0f)), outs (16, std::vector<float> ((size_t) block, 0.0f));
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        for (auto& v : ins)  inPtrs.push_back (v.data());
        for (auto& v : outs) outPtrs.push_back (v.data());
        juce::int64 t = 0;
        const int o = returnToOutput (2, 16);
        const auto play = [&] (int blocks)
        {
            std::vector<float> heard;
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < block; ++i, ++t)
                    ins[9][(size_t) i] = (float) (0.1 * std::sin (twoPi * 220.0 * (double) t / rate));
                engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, block);
                heard.insert (heard.end(), outs[(size_t) o].begin(), outs[(size_t) o].end());
            }
            return heard;
        };

        play (1500);
        const auto steady = play (750);
        rack.nextAmp (0);
        const auto stepping = play (750);
        check (peak (stepping) > 0.001f && biggestStep (stepping) < biggestStep (steady) * 3.0f + 0.01f,
               "amp switch: stepping to the next amp while playing does not click (biggest step " + juce::String (biggestStep (stepping), 4)
               + " against " + juce::String (biggestStep (steady), 4) + ")");
    }

    // ---- a song change through the whole rack: the old chain's delay rings out on the return ----
    {
        AudioEngine engine;
        engine.openSimulated (rate, block, 16, 16);
        auto& rack = engine.effects();
        rack.setEnabled (true);
        auto r = rack.routing (0);
        r.on = true;
        r.source = 9;
        r.out = { 2, true };
        rack.setRouting (0, r);
        rack.chain (0).setModel (delayChain());
        std::vector<std::vector<float>> ins (16, std::vector<float> ((size_t) block, 0.0f)), outs (16, std::vector<float> ((size_t) block, 0.0f));
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        for (auto& v : ins)  inPtrs.push_back (v.data());
        for (auto& v : outs) outPtrs.push_back (v.data());
        juce::int64 t = 0;
        const int o = returnToOutput (2, 16);
        const auto play = [&] (double seconds, bool playing)
        {
            std::vector<float> heard;
            for (int b = 0; b < (int) (seconds * rate / block); ++b)
            {
                for (int i = 0; i < block; ++i, ++t)
                    ins[9][(size_t) i] = playing ? (float) (0.2 * std::sin (twoPi * 330.0 * (double) t / rate)) : 0.0f;
                engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, block);
                heard.insert (heard.end(), outs[(size_t) o].begin(), outs[(size_t) o].end());
                if (b % 150 == 149)
                    rack.chain (0).collectGarbage();    // not rack.tick(): that also saves the rack to the app's own memory file
            }
            return heard;
        };

        play (1.0, true);
        rack.chain (0).setModelGently (plainChain());
        play (0.05, true);
        const int ringing = rack.tailsRinging();
        const auto tail = play (1.0, false);
        check (ringing == 1 && peak (tail, 0.2, 0.5) > 0.01f && rack.reportText().contains ("delays and reverbs ring out"),
               "tails: through the whole rack, the last song's delay is still heard on the return after the song changes (" + db (peak (tail, 0.2, 0.5)) + ")");
    }

    // ---- the watch that opens the mixer again after it goes away ----
    {
        // What it opens it at. Lost while running: as it ran. Lost because an open failed (nothing open, the engine's figures 0):
        // as it last really ran, or as remembered; never "0", which is the driver's own buffer (512 on Linux).
        const auto running = ReconnectWatch::settingToOpenAt (64, 96000.0, 64, 96000.0, 128, 48000.0);
        const auto failedOpen = ReconnectWatch::settingToOpenAt (0, 0.0, 64, 96000.0, 128, 48000.0);
        const auto neverOpened = ReconnectWatch::settingToOpenAt (0, 0.0, 0, 0.0, 128, 48000.0);
        check (running.buffer == 64 && running.rate == 96000.0 && failedOpen.buffer == 64 && failedOpen.rate == 96000.0 && neverOpened.buffer == 128 && neverOpened.rate == 48000.0,
               "reconnect: an interface lost because an open failed (the Scarlett's start-up reopen) is opened again at the buffer and rate it last ran at, never at the driver's own (it would ask for "
                 + juce::String (failedOpen.buffer) + " at " + juce::String (failedOpen.rate / 1000.0, 0) + " kHz)");
    }

    {
        ReconnectWatch w;
        using Action = ReconnectWatch::Action;
        juce::int64 blocks = 0;
        bool quietSoFar = true;

        for (int i = 0; i < 200; ++i)
            quietSoFar = quietSoFar && w.tick (false, blocks, true, false) == Action::none;
        check (quietSoFar && ! w.isLost(), "reconnect: nothing is watched until a device has been started on purpose");

        w.arm (true);
        for (int i = 0; i < 400; ++i)
            quietSoFar = quietSoFar && w.tick (true, blocks += 75, false, false) == Action::none;
        check (quietSoFar && w.timesLost() == 0 && w.text().contains ("Not lost"), "reconnect: a device that keeps running is left alone");

        // The audio stops arriving (the mixer was switched off).
        int lostAt = -1;
        for (int i = 0; i < 60 && lostAt < 0; ++i)
            if (w.tick (true, blocks, false, false) == Action::lost)
                lostAt = i;
        check (lostAt == ReconnectWatch::stallTicks - 1 && w.isLost() && w.timesLost() == 1,
               "reconnect: no audio for a second and a half counts as the mixer gone (noticed after " + juce::String ((lostAt + 1) / 20.0, 2) + " s)");

        // Then one try a second later, and one every three seconds while it stays away.
        juce::Array<int> tries;
        for (int i = 1; i <= 200; ++i)
            if (w.tick (false, blocks, false, false) == Action::tryOpen)
            {
                tries.add (i);
                w.result (false);
            }
        check (tries.size() == 4 && tries[0] == 20 && tries[1] == 80 && tries[2] == 140 && w.isLost() && w.text().contains ("STILL GONE"),
               "reconnect: it tries again a second after the loss, then every three seconds, for as long as it takes");

        int more = 0;
        while (w.tick (false, blocks, false, false) != Action::tryOpen && more < 100)
            ++more;
        w.result (true);
        check (! w.isLost() && w.timesBack() == 1 && w.text().contains ("Back after") && w.text().contains ("opened again by the app"),
               "reconnect: once the mixer opens it stops trying, and the report says how long it was away (" + w.text() + ")");

        for (int i = 0; i < 100; ++i)
            quietSoFar = quietSoFar && w.tick (true, blocks += 75, false, false) == Action::none;
        check (quietSoFar && w.tick (true, blocks += 75, true, false) == Action::lost && w.timesLost() == 2, "reconnect: an error from the driver counts as gone at once");

        ReconnectWatch busy;
        busy.arm (true);
        bool calm = true;
        for (int i = 0; i < 100; ++i)
            calm = calm && busy.tick (false, 0, false, true) == Action::none;
        check (calm && busy.tick (true, 5, false, false) == Action::none, "reconnect: a latency measurement, which reopens the device itself, is not taken for a loss");

        ReconnectWatch closed;
        closed.arm (true);
        closed.tick (true, 10, false, false);
        closed.arm (false);
        for (int i = 0; i < 100; ++i)
            calm = calm && closed.tick (false, 10, false, false) == Action::none;
        check (calm, "reconnect: a device closed on purpose (the device check) is not taken for a loss");
    }
    // ---- looper off (Tom, 3 Dec 2026: a song for band gigs) and the drive- and amp-stepping switches ----
    {
        // The song file's words: read, written back, and a word that is neither yes nor no reported.
        const auto band = SongSounds::fromText ("use looper = no\ndrives = chain 1 / Drive A / Drive B\nswitch FX B = chain 1 / next drive\n"
                                                "switch 2 = chain 1 / previous drive\nswitch 3 = chain 1 / previous amp\n");
        const auto again = SongSounds::fromText (band.toText ("Band gig"));
        check (band.looperOff && band.drives.size() == 1 && band.drives[0].models == juce::StringArray ("Drive A", "Drive B") && band.switches.size() == 3
                 && band.notUnderstood.isEmpty() && band.saysAnything() && again.looperOff && again.drives.size() == 1 && again.switches.size() == 3
                 && band.toText ("x").contains ("use looper = no\n") && ! SongSounds::fromText ("use looper = yes\n").looperOff && ! SongSounds{}.toText ("x").contains ("use looper")
                 && SongSounds::fromText ("use looper = maybe\n").notUnderstood.size() == 1,
               "looper off: 'use looper = no' and 'drives =' lines are read and written back, and a song without the line keeps its looper");

        // The looper with its switches turned away: a press records nothing; turned back on, the same press records.
        {
            Looper looper;
            looper.prepare (rate, 10.0);
            looper.setSong (selfTestSong ("Dirty Slap"));
            std::vector<std::vector<float>> in (16, std::vector<float> ((size_t) block, 0.1f)), out ((size_t) numLoopOutputs, std::vector<float> ((size_t) block));
            std::vector<const float*> ins;
            std::vector<float*> outs;
            for (auto& c : in)  ins.push_back (c.data());
            for (auto& c : out) outs.push_back (c.data());
            const auto run = [&] (int blocks) { for (int b = 0; b < blocks; ++b) looper.process (ins.data(), 16, outs.data(), block); };
            PedalEvent press;
            press.sw = 0;
            press.seconds = 1.0;

            run (10);
            looper.setSwitchedOff (true);
            looper.pedal (press);
            run (200);
            const bool silent = looper.snapshot().track[0].state == TrackState::empty && ! looper.holdsAnything();
            looper.setSwitchedOff (false);
            looper.pedal (press);
            run (200);
            check (silent && looper.snapshot().track[0].state != TrackState::empty,
                   "looper off: a press reaches the looper only while it is on (switch 1 is T1 rec/play in Dirty Slap)");
        }

        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test looper off");
        root.deleteRecursively();
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();
        presetDir.getChildFile ("LO base.txt").replaceWithText ("slot=comp\non=1\nslot=amp\non=1\n");
        presetDir.getChildFile ("LO drive A.txt").replaceWithText ("slot=bd\non=1\n");
        presetDir.getChildFile ("LO drive B.txt").replaceWithText ("slot=klon\non=0\nslot=ts\non=1\n");
        presetDir.getChildFile ("LO drive C.txt").replaceWithText ("slot=fuzz\non=1\n");
        songDir.getChildFile ("Band gig.txt").replaceWithText ("chain 1 = LO base\nchain 1 = LO drive A\nuse looper = no\n"
                                                               "switch 1 = chain 1 / next drive\nswitch 2 = chain 1 / previous drive\nswitch 7 = chain 1 / previous amp\n");
        songDir.getChildFile ("Loop song.txt").replaceWithText ("chain 1 = LO base\nchain 1 = LO drive A\n");

        AudioEngine engine;
        engine.openSimulated (rate, block, 16, 16);
        auto& rack = engine.effects();
        rack.setEnabled (true);
        auto r = rack.routing (0);
        r.on = true;
        rack.setRouting (0, r);
        SongBook book (engine, songDir, presetDir);
        rack.onStepDrive = [&book] (int c, int step) { book.stepDrive (c, step); };
        const auto types = [&rack] { juce::StringArray t; for (const auto& x : rack.chain (0).model().slots) t.add (juce::String (x.type)); return t.joinIntoString (","); };
        const auto emptyLayout = [&engine]
        {
            const auto song = engine.looper().song();
            for (int b = 0; b < numLoopBanks; ++b)
                for (int sw = 0; sw < 9; ++sw)
                    if (song.bank[b][sw] != 0)
                        return false;
            for (const auto& a : song.assign)
                if (a.source != LoopAssign::Source::off)
                    return false;
            for (const auto& t : song.track)
                if (t.rcInputs != 0)
                    return false;
            return true;
        };

        book.load (book.entryNamed ("Band gig"), "test");
        check (book.looperIsOff() && engine.looper().isSwitchedOff() && emptyLayout() && engine.looper().song().title() == "Band gig"
                 && book.song().title() == "Band gig" && book.statusLine().contains ("looper off") && book.reportText().contains ("Looper: OFF")
                 && rack.pedalAssign (0).sw == 0 && rack.pedalAssign (0).action == EffectsRack::actionNextDrive
                 && rack.pedalAssign (2).sw == 6 && rack.pedalAssign (2).action == EffectsRack::actionPreviousAmp && book.lastProblems().isEmpty(),
               "looper off: a song with 'use looper = no' hands the looper an empty layout and turns every press away; its switches go to the effects ("
                 + book.lastProblems().joinIntoString (" | ") + ")");

        // Every drive preset in name order, going round, the boost kept as it was (Tom: by hand, the boost stays as set).
        const auto stepped = [&] (int sw) { rack.doPedalAction (rack.pedalAssign (sw == 0 ? 0 : 1)); return rack.recipe (0)[1]; };
        const auto b1 = stepped (0), c1 = stepped (0), a1 = stepped (0), c2 = stepped (1);
        check (b1 == "LO drive B" && c1 == "LO drive C" && a1 == "LO drive A" && c2 == "LO drive C" && types() == "comp,fuzz,amp"
                 && rack.recipe (0)[0] == "LO base" && rack.driveNote.contains ("LO drive C") && book.reportText().contains ("Drive switch: "),
               "drive switch: each press swaps in the next drive preset (previous goes back), in the Drive page's order, coming round ("
                 + b1 + " > " + c1 + " > " + a1 + " < " + c2 + ")");

        rack.setDriveCycle (0, { "LO drive A", "LO drive C" });
        const auto listed = stepped (0);
        check (listed == "LO drive A" && stepped (0) == "LO drive C", "drive switch: a song's own 'drives =' list is the round it steps through");
        rack.setDriveCycle (0, {});

        // A chain with no drive preset of its own says so and changes nothing.
        rack.setRecipe (1, juce::StringArray ("LO base"));
        check (book.stepDrive (1, 1).contains ("no drive preset") && rack.recipe (1).size() == 1, "drive switch: a chain without a drive preset of its own is left alone, and says why");

        // The switch words survive Save (keepSwitches) and a re-read; the looper stays off through it.
        book.keepSwitches (false);
        const auto saved = songDir.getChildFile ("Band gig.txt").loadFileAsString().replace ("\r\n", "\n");
        check (saved.contains ("use looper = no\n") && saved.contains ("switch 1 = chain 1 / next drive\n") && saved.contains ("switch 2 = chain 1 / previous drive\n")
                 && saved.contains ("switch 7 = chain 1 / previous amp\n") && book.looperIsOff(),
               "looper off: saving the switches keeps the looper off and writes the new switch words");
        book.keepForCurrent();
        check (songDir.getChildFile ("Band gig.txt").loadFileAsString().contains ("use looper = no") && book.looperIsOff(), "looper off: keeping the sounds never turns the looper back on");

        // On to a song that says nothing about switches: the looper gets every switch back, with its own layout.
        book.load (book.entryNamed ("Loop song"), "test");
        bool noRows = true;
        for (int i = 0; i < EffectsRack::numPedalAssigns; ++i)
            noRows = noRows && rack.pedalAssign (i).sw < 0;
        check (! book.looperIsOff() && ! engine.looper().isSwitchedOff() && ! emptyLayout() && noRows && book.reportText().contains ("Looper: on"),
               "looper off: the next song with the looper on gets its layout and every switch back (the band song's effect rows do not stay)");

        // Turned off and on from the screen, saved in the song's file each time.
        book.setLooperOff (true);
        const bool offNow = book.looperIsOff() && engine.looper().isSwitchedOff() && emptyLayout()
                         && songDir.getChildFile ("Loop song.txt").loadFileAsString().contains ("use looper = no");
        book.setLooperOff (false);
        check (offNow && ! book.looperIsOff() && ! emptyLayout() && ! songDir.getChildFile ("Loop song.txt").loadFileAsString().contains ("use looper")
                 && songDir.getChildFile ("Loop song.txt").loadFileAsString().contains ("chain 1 = LO drive A"),
               "looper off: the screen's Looper off and on change the song's file and nothing else in it");

        // A song file edited on disk is followed at once.
        songDir.getChildFile ("Loop song.txt").replaceWithText ("chain 1 = LO base\nchain 1 = LO drive A\nuse looper = no\n");
        book.rescanIfChanged();
        check (book.looperIsOff() && engine.looper().isSwitchedOff(), "looper off: a 'use looper = no' line written into the loaded song's file takes effect at once");

        // The previous amp switch steps the other way round the amp models.
        const auto installed = ampmodels::names (juce::File (juce::String (fx::NamAmp::modelFolder())));
        if (installed.size() >= 3)
        {
            rack.chain (0).setText (2, "model", installed[0].toStdString());
            rack.nextAmp (0, -1);
            const auto back1 = juce::String (rack.chain (0).model().slots[2].text ("model"));
            rack.setPedalAssign (0, { 6, 0, EffectsRack::actionPreviousAmp });
            rack.doPedalAction (rack.pedalAssign (0));
            check (back1 == installed[installed.size() - 1] && juce::String (rack.chain (0).model().slots[2].text ("model")) == installed[installed.size() - 2]
                     && rack.pedalUse (6).contains ("previous amp"),
                   "amp switch: the previous amp switch steps back round the amp models (" + back1 + ")");
        }

        rack.onStepDrive = nullptr;
        root.deleteRecursively();
    }
}

} // namespace gigrig
