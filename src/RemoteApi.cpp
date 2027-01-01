#include "RemoteApi.h"
#include "Launch.h"
#include "RigWifi.h"
#include "Health.h"
#include "LooperLayout.h"
#include "effects/Registry.h"
#include "effects/amp/NamAmp.h"
#include "AmpModels.h"
#include "InputPatch.h"
#include "SwitchScreens.h"

#include <algorithm>
#include <vector>
#include <map>

namespace gigrig
{

namespace
{
    juce::DynamicObject* obj()                  { return new juce::DynamicObject(); }

    /** An effect type's settings, made once (making an amp loads a model, so not every time). */
    struct TypeFacts
    {
        std::vector<fx::ParamInfo> params;
        std::vector<std::string> textKeys;
    };

    const TypeFacts& factsFor (const std::string& type)
    {
        static std::map<std::string, TypeFacts> known;

        if (auto found = known.find (type); found != known.end())
            return found->second;

        TypeFacts f;

        if (auto e = fx::makeEffect (type))
        {
            f.params = e->params();
            f.textKeys = e->textKeys();
        }

        return known[type] = std::move (f);
    }

    double tidy (double v)                      { return std::round (v * 1000.0) / 1000.0; }

    juce::var floats (const float* values, int count)
    {
        juce::Array<juce::var> a;
        for (int i = 0; i < count; ++i)
            a.add (tidy ((double) values[i]));
        return a;
    }

    juce::var strings (const juce::StringArray& s)
    {
        juce::Array<juce::var> a;
        for (const auto& x : s)
            a.add (x);
        return a;
    }

    juce::var ok (const juce::String& note = {})
    {
        auto* o = obj();
        o->setProperty ("ok", true);
        o->setProperty ("note", note);
        return juce::var (o);
    }

    juce::var failed (const juce::String& error)
    {
        auto* o = obj();
        o->setProperty ("ok", false);
        o->setProperty ("error", error);
        return juce::var (o);
    }

    /** Sets one setting of one block in a chain, by the setting's id. Returns an error or nothing. */
    juce::String setInModel (fx::ChainModel& m, int slot, const juce::String& id, float value)
    {
        if (slot < 0 || slot >= (int) m.slots.size())
            return "That effect is not there any more.";

        auto& s = m.slots[(size_t) slot];

        if (id == "on")
        {
            s.on = value >= 0.5f;
            return {};
        }

        for (const auto& p : factsFor (s.type).params)
            if (id == juce::String (p.id))
            {
                s.setParam (p.id, juce::jlimit (p.min, p.max, value));
                return {};
            }

        return "That effect has no setting called \"" + id + "\".";
    }
}

RemoteApi::RemoteApi (AudioEngine& e, PedalInput& p, SongBook& b) : engine (e), pedalInput (p), book (b) {}

void RemoteApi::pedal (int sw, bool isDown)
{
    if (sw >= 0 && sw < numPedalSwitches)
        pedalInput.screenSwitch (sw, isDown);
}

juce::String RemoteApi::gearNamesReport()
{
    readLists();
    // Under a heading of its own (7 Dec 2026): Tom looked for this line and could not find it at the end of the Remote screen part.
    return juce::String ("\nGEAR NAMES (your own names on the effect faces)\n")
         + "Gear names: " + (gearNames.empty() ? juce::String ("none of your own yet")
                                                : juce::String ((int) gearNames.size()) + " of your own")
         + " (the file " + gearnames::fileName + " in Documents, GigRig; docs/remote.md).\n"
         + "Gear logos: " + (gearLogos.empty() ? juce::String ("none") : juce::String ((int) gearLogos.size())
                                                                          + " (the folder " + gearnames::logoFolder + " beside it)") + ".\n";
}

void RemoteApi::readLists()
{
    // Looking in folders is slow next to everything else here, so once every few seconds is enough.
    const auto now = juce::Time::getMillisecondCounter();

    if (listsRead && now - listsAt < 3000)
        return;

    listsRead = true;
    listsAt = now;
    midiOutputList = pages != nullptr ? pages->outputsAvailable() : juce::StringArray();
    presetList.clear();

    presetModels.clear();
    drivePresets.clear();

    for (const auto& f : book.presetsFolder().findChildFiles (juce::File::findFiles, false, "*.txt"))
    {
        presetList.add (f.getFileNameWithoutExtension());
        const auto m = fx::ChainModel::fromText (f.loadFileAsString().toStdString());
        presetModels[f.getFileNameWithoutExtension()] = m;

        if (isDrivePreset (m))
            drivePresets.add (f.getFileNameWithoutExtension());
    }

    presetList.sortNatural();
    drivePresets.sortNatural();
    ampModels = ampmodels::names (juce::File (juce::String (fx::NamAmp::modelFolder())));
    gearNames = gearnames::read (book.presetsFolder().getParentDirectory());    // Documents/GigRig/Gear names.txt
    gearLogos = gearnames::readLogos (book.presetsFolder().getParentDirectory());    // Documents/GigRig/Gear logos/*.svg
    actList = engine.mixer().presetNames (Mixer::Preset::act);
    venueList = engine.mixer().presetNames (Mixer::Preset::venue);
    venueInfo = engine.mixer().venueInfos();
    monitorList = engine.mixer().presetNames (Mixer::Preset::monitors);
    recordingList = engine.recordings().list();
    driveList = engine.recordings().drives();
    recordingsFreeGb = engine.recordings().freeGb();
    backupPlaces = engine.backup().places();
    restorePending = engine.backup().pendingName();
    newestBackupMs = 0;

    for (const auto& p : backupPlaces)
        for (const auto& b : p.backups)
            if (! b.name.startsWith ("Before restore"))
                newestBackupMs = juce::jmax (newestBackupMs, b.madeMs);
}

PresetLoader RemoteApi::cachedLoader() const
{
    return [this] (const juce::String& name, fx::ChainModel& m)
    {
        const auto it = presetModels.find (name);
        if (it == presetModels.end())
            return false;
        m = it->second;
        return true;
    };
}

//==============================================================================
// The songbook inside the rig (19 Dec 2026, docs/songbook.md): words and chords, folders, setlists, auto scroll.
juce::var RemoteApi::bookJson()
{
    auto* b = obj();
    b->setProperty ("can", chordBook != nullptr);

    if (chordBook == nullptr)
        return juce::var (b);

    chordBook->refresh();
    juce::Array<juce::var> songs, sets, ids, found;

    for (const auto& c : chordBook->charts())
    {
        auto* o = obj();
        o->setProperty ("id", c.id);
        o->setProperty ("t", c.title);
        o->setProperty ("a", c.artist);
        o->setProperty ("k", chords::transposeKey (c.key, c.transpose));
        o->setProperty ("d", c.seconds);
        o->setProperty ("f", strings (c.folders));
        songs.add (juce::var (o));
    }

    for (const auto& s : chordBook->setlists())
    {
        auto* o = obj();
        o->setProperty ("name", s.name);
        o->setProperty ("date", s.date);
        o->setProperty ("ids", strings (s.ids));
        sets.add (juce::var (o));
    }

    for (const auto& w : chordBook->webResults())
    {
        auto* o = obj();
        o->setProperty ("t", w.title);
        o->setProperty ("a", w.artist);
        o->setProperty ("v", w.version);
        o->setProperty ("n", w.votes);
        o->setProperty ("r", tidy (w.rating));
        o->setProperty ("u", w.address);
        found.add (juce::var (o));
    }

    const auto opts = chordBook->options();
    b->setProperty ("songs", songs);
    b->setProperty ("folders", strings (chordBook->folders()));
    b->setProperty ("sets", sets);
    b->setProperty ("list", chordBook->listKind());
    b->setProperty ("listName", chordBook->listName());
    b->setProperty ("ids", strings (chordBook->listIds()));
    b->setProperty ("cur", chordBook->current());
    b->setProperty ("pause", opts.pause);
    b->setProperty ("usual", opts.usual);
    b->setProperty ("start", opts.startOnPick ? "pick" : "button");
    b->setProperty ("sounds", opts.loadSounds);
    b->setProperty ("found", found);
    b->setProperty ("foundFor", chordBook->webSearchWords());
    {
        // The song fetched from the web and not kept yet (24 Dec 2026), as the live data names it too: the page opens its
        // Keep this song? look by it. In the state as well as the live data, so every screen sees it whichever it reads.
        Chart w;
        b->setProperty ("waiting", chordBook->waitingChart (w) ? juce::var (w.title + (w.artist.isNotEmpty() ? " - " + w.artist : juce::String())) : juce::var());
    }

    // the rig songs (sounds and looper layouts) a chart can be tied to
    juce::StringArray rigSongs;

    for (int i = 0; i < book.numEntries(); ++i)
        rigSongs.add (book.entry (i).name);

    b->setProperty ("rigSongs", strings (rigSongs));
    return juce::var (b);
}

juce::var RemoteApi::bookLive()
{
    auto* b = obj();

    if (chordBook == nullptr)
        return juce::var (b);

    b->setProperty ("id", chordBook->current());
    b->setProperty ("v", chordBook->version());
    b->setProperty ("run", chordBook->scrolling());
    b->setProperty ("t", tidy (chordBook->scrollSeconds()));
    b->setProperty ("pd", chordBook->pagesDown());
    b->setProperty ("pu", chordBook->pagesUp());
    b->setProperty ("busy", chordBook->fetching());
    b->setProperty ("note", chordBook->fetchNote());
    {
        Chart w;
        b->setProperty ("waiting", chordBook->waitingChart (w) ? juce::var (w.title + (w.artist.isNotEmpty() ? " - " + w.artist : juce::String())) : juce::var());
    }
    return juce::var (b);
}

juce::String RemoteApi::doBook (const juce::String& op, const juce::var& c, juce::var& answer)
{
    if (chordBook == nullptr)
        return "This rig has no songbook.";

    auto& cb = *chordBook;
    const auto id = c.getProperty ("id", {}).toString();
    const auto name = c.getProperty ("name", {}).toString();

    if (op == "book.pick")      return cb.pick (id, "the songbook screen");

    if (op == "book.step")
    {
        const int by = (int) c.getProperty ("by", 1) < 0 ? -1 : 1;
        return cb.step (by, "the songbook screen") ? juce::String() : juce::String (by > 0 ? "This is the last song of the list." : "This is the first song of the list.");
    }

    if (op == "book.list")
    {
        const auto kind = c.getProperty ("kind", "all").toString();

        if (kind == "folder" && ! cb.folders().contains (name, true))
            return "There is no folder called " + name + ".";

        cb.openList (kind, name);
        return {};
    }

    if (op == "book.get")
    {
        Chart chart;
        const bool waiting = (bool) c.getProperty ("waiting", false);      // the fetched song not kept yet

        if (waiting ? ! cb.waitingChart (chart) : ! cb.read (id.isEmpty() ? cb.current() : id, chart))
            return waiting ? "There is no fetched song waiting." : "That song is not in the songbook any more.";

        // In an open setlist the song is shown in its key for that gig (Tom, 19 Dec 2026).
        const int ownTranspose = chart.transpose, ownCapo = chart.capo;
        const auto* inSet = cb.openSetWith (chart.id);
        const bool setKey = cb.applySetKey (chart);

        auto* o = obj();
        o->setProperty ("inSet", inSet != nullptr ? inSet->name : juce::String());
        o->setProperty ("setKey", setKey);
        o->setProperty ("ownTranspose", ownTranspose);
        o->setProperty ("ownCapo", ownCapo);
        o->setProperty ("id", chart.id);
        o->setProperty ("title", chart.title);
        o->setProperty ("artist", chart.artist);
        o->setProperty ("key", chart.key);                                                  // as written
        o->setProperty ("sounds", chords::transposeKey (chart.key, chart.transpose));       // the key it sounds in
        o->setProperty ("shapes", chords::transposeKey (chart.key, chart.shift()));         // the key of the shapes shown
        o->setProperty ("transpose", chart.transpose);
        o->setProperty ("capo", chart.capo);
        o->setProperty ("seconds", chart.seconds);
        o->setProperty ("zoom", chart.zoom);
        o->setProperty ("pause", chart.pause);
        o->setProperty ("tempo", chart.tempo);
        o->setProperty ("program", chart.program);
        o->setProperty ("song", chart.song);
        o->setProperty ("folders", strings (chart.folders));
        o->setProperty ("text", chart.body);
        o->setProperty ("lines", chart.lines());
        o->setProperty ("v", cb.version());

        // which rig song picking it loads, in words
        const int entry = chart.song.isNotEmpty() ? book.entryNamed (chart.song) : chart.program > 0 ? book.entryForProgram (chart.program) : -1;
        o->setProperty ("loads", entry >= 0 ? book.entry (entry).name : juce::String());
        answer = juce::var (o);
        return {};
    }

    if (op == "book.save")
    {
        Chart chart;
        const bool had = id.isNotEmpty() && cb.read (id, chart);

        if (id.isNotEmpty() && ! had)
            return "That song is not in the songbook any more.";

        const auto has = [&c] (const char* key) { return ! c.getProperty (key, juce::var()).isVoid(); };

        if (has ("title"))      chart.title = c["title"].toString();
        if (has ("artist"))     chart.artist = c["artist"].toString();
        if (has ("key"))        chart.key = chords::keyNumber (c["key"].toString()) >= 0 ? c["key"].toString().trim() : juce::String();
        if (has ("text"))       chart.body = Chart::fromText (c["text"].toString().replace ("\r\n", "\n")).body;
        if (has ("transpose"))  chart.transpose = (int) c["transpose"];
        if (has ("capo"))       chart.capo = (int) c["capo"];
        if (has ("seconds"))    chart.seconds = c["seconds"].isString() ? chords::clockSeconds (c["seconds"].toString()) : (int) c["seconds"];
        if (has ("zoom"))       chart.zoom = (int) c["zoom"];
        if (has ("pause"))      chart.pause = (int) c["pause"];
        if (has ("program"))    chart.program = (int) c["program"];

        if (has ("song"))
        {
            chart.song = c["song"].toString().trim();

            if (chart.song.isNotEmpty() && book.entryNamed (chart.song) < 0)
                return "There is no rig song called " + chart.song + ".";
        }

        if (! had && cb.listKind() == "folder" && cb.listName().isNotEmpty())
            chart.folders.addIfNotAlreadyThere (cb.listName());

        if (const auto why = cb.save (chart, had ? id : juce::String()); why.isNotEmpty())
            return why;

        if (! had && (bool) c.getProperty ("open", true))
            cb.pick (chart.id, "a new song");

        auto* o = obj();
        o->setProperty ("id", chart.id);
        answer = juce::var (o);
        return {};
    }

    if (op == "book.setKey")
    {
        const auto has = [&c] (const char* key) { return ! c.getProperty (key, juce::var()).isVoid(); };

        if ((bool) c.getProperty ("own", false))
            return cb.setSetKey (id, -1, -1);

        return cb.setSetKey (id, has ("transpose") ? ((((int) c["transpose"]) % 12) + 12) % 12 : -2,
                                 has ("capo") ? juce::jlimit (0, 11, (int) c["capo"]) : -2);
    }

    if (op == "book.remove")        return cb.remove (id);

    if (op == "book.folder")
    {
        const auto what = c.getProperty ("do", {}).toString();

        if (what == "add")          return cb.addFolder (name);
        if (what == "rename")       return cb.renameFolder (name, c.getProperty ("to", {}).toString());
        if (what == "remove")       return cb.removeFolder (name);
        if (what == "put")          return cb.putInFolder (id, name, (bool) c.getProperty ("on", true));
        return "A folder can be added, renamed, removed, or a song put in it.";
    }

    if (op == "book.set")
    {
        const auto what = c.getProperty ("do", "save").toString();

        if (what == "remove")
            return cb.removeSetlist (name);

        if (what == "add")      // one song onto the end of a setlist
        {
            for (auto s : cb.setlists())
                if (s.name.equalsIgnoreCase (name))
                {
                    Chart chart;

                    if (! cb.read (id, chart))
                        return "That song is not in the songbook any more.";

                    s.ids.add (id);
                    return cb.saveSetlist (s, s.name);
                }

            return "There is no setlist called " + name + ".";
        }

        ChordBook::Setlist s;
        s.name = name;
        s.date = c.getProperty ("date", {}).toString();

        if (const auto* ids = c.getProperty ("ids", {}).getArray())
            for (const auto& i : *ids)
            {
                Chart chart;

                if (cb.read (i.toString(), chart))
                    s.ids.add (i.toString());
            }

        return cb.saveSetlist (s, c.getProperty ("was", {}).toString());
    }

    if (op == "book.scroll")
    {
        const auto what = c.getProperty ("do", "toggle").toString();
        const bool on = what == "start" || (what == "toggle" && ! cb.scrolling());

        if (on && cb.current().isEmpty())
            return "Open a song first.";

        if (on)     cb.startScroll();
        else        cb.stopScroll();
        return {};
    }

    if (op == "book.turn")
    {
        cb.turnPage ((int) c.getProperty ("by", 1) < 0 ? -1 : 1);
        return {};
    }

    if (op == "book.opt")
    {
        const auto key = c.getProperty ("key", {}).toString();
        const auto value = c.getProperty ("value", {});
        auto o = cb.options();

        if (key == "pause")             o.pause = (int) value;
        else if (key == "usual")        o.usual = value.isString() ? chords::clockSeconds (value.toString()) : (int) value;
        else if (key == "start")        o.startOnPick = value.toString() == "pick";
        else if (key == "sounds")       o.loadSounds = (bool) value;
        else                            return "The songbook has no \"" + key + "\".";

        cb.setOptions (o);
        return {};
    }

    if (op == "book.upload")        // a Songbook Pro backup, sent by the page in pieces
    {
        ChordBook::Imported result;
        bool finished = false;

        if (const auto why = cb.takeUpload ((int) c.getProperty ("part", 0), (int) c.getProperty ("of", 1), c.getProperty ("data", {}).toString(),
                                            (bool) c.getProperty ("replace", false), result, finished); why.isNotEmpty())
            return why;

        if (finished)
        {
            juce::String note = result.summary();

            for (int i = 0; i < juce::jmin (6, result.notes.size()); ++i)
                note << "\n" << result.notes[i];

            answer = note;
        }

        return {};
    }

    if (op == "book.fetch")         return cb.fetchFromWeb (c.getProperty ("url", {}).toString());
    if (op == "book.keep")          return cb.keepWaiting();
    if (op == "book.drop")          { cb.dropWaiting(); return {}; }
    if (op == "book.search")        return cb.searchWeb (c.getProperty ("words", {}).toString());

    if (op == "book.own")           // this song gets a rig song of its own: the sounds and looper layout as they stand now
    {
        Chart chart;

        if (! cb.read (id, chart))
            return "That song is not in the songbook any more.";

        auto wanted = chart.title.trim();

        if (book.entryNamed (wanted) < 0)
            if (const auto why = book.addEntry (wanted, 0); why.isNotEmpty())
                return why;

        chart.song = wanted;

        if (const auto why = cb.save (chart, id); why.isNotEmpty())
            return why;

        answer = "\"" + wanted + "\" now has its own rig song. Change the sounds or the looper layout, then Save sounds to song on the Songs screen.";
        return {};
    }

    return "unknown";
}

//==============================================================================
juce::var RemoteApi::chainJson (const fx::ChainModel& m)
{
    juce::Array<juce::var> slots;

    for (const auto& s : m.slots)
    {
        const auto& facts = factsFor (s.type);
        typesSeen.addIfNotAlreadyThere (s.type);

        auto* o = obj();
        o->setProperty ("type", juce::String (s.type));
        o->setProperty ("on", s.on);

        auto* values = obj();
        for (const auto& p : facts.params)
            values->setProperty (juce::Identifier (juce::String (p.id)), tidy ((double) s.param (p.id, p.def)));
        o->setProperty ("v", juce::var (values));

        if (! facts.textKeys.empty())
        {
            auto* texts = obj();
            for (const auto& k : facts.textKeys)
                texts->setProperty (juce::Identifier (juce::String (k)), juce::String (s.text (k)));
            o->setProperty ("t", juce::var (texts));
        }

        slots.add (juce::var (o));
    }

    return slots;
}

juce::var RemoteApi::typesJson()
{
    auto* all = obj();

    for (const auto& id : typesSeen)
    {
        const auto type = id.toStdString();
        const auto* info = fx::findEffectType (type);
        auto* t = obj();
        t->setProperty ("name", info != nullptr ? juce::String (info->name) : id);
        t->setProperty ("group", info != nullptr ? juce::String (info->group) : juce::String());

        juce::Array<juce::var> params;

        for (const auto& p : factsFor (type).params)
        {
            auto* o = obj();
            o->setProperty ("id", juce::String (p.id));
            o->setProperty ("label", juce::String (p.label));
            o->setProperty ("unit", juce::String (p.unit));
            o->setProperty ("min", (double) p.min);
            o->setProperty ("max", (double) p.max);
            o->setProperty ("def", (double) p.def);
            o->setProperty ("kind", p.kind == fx::ParamInfo::Kind::toggle ? "toggle" : p.kind == fx::ParamInfo::Kind::choice ? "choice" : "knob");

            if (! p.choices.empty())
            {
                juce::Array<juce::var> choices;
                for (const auto& c : p.choices)
                    choices.add (juce::String (c));
                o->setProperty ("choices", choices);
            }

            params.add (juce::var (o));
        }

        t->setProperty ("params", params);
        all->setProperty (juce::Identifier (id), juce::var (t));
    }

    return juce::var (all);
}

juce::var RemoteApi::effectsJson()
{
    auto& rack = engine.effects();
    auto* fxo = obj();
    fxo->setProperty ("enabled", rack.isEnabled());
    fxo->setProperty ("tempo", rack.tempoText());

    juce::Array<juce::var> chains;

    for (int c = 0; c < EffectsRack::numChains; ++c)
    {
        const auto route = rack.routing (c);
        auto* o = obj();
        o->setProperty ("on", route.on);
        o->setProperty ("name", route.name.isNotEmpty() ? route.name : "Chain " + juce::String (c + 1));
        o->setProperty ("socket", route.source + 1);
        o->setProperty ("recipe", strings (rack.recipe (c)));
        o->setProperty ("slots", chainJson (rack.chain (c).model()));
        chains.add (juce::var (o));
    }

    fxo->setProperty ("chains", chains);

    readLists();

    // Whether each chain still holds exactly what its presets give it (the Drive page swaps a preset in place only then).
    for (int c = 0; c < EffectsRack::numChains; ++c)
        if (auto* o = chains.getReference (c).getDynamicObject())
            o->setProperty ("matches", chainMatchesRecipe (rack.chain (c).model(), rack.recipe (c), cachedLoader()));

    fxo->setProperty ("presets", strings (presetList));

    return juce::var (fxo);
}

juce::var RemoteApi::mixerJson()
{
    auto& mixer = engine.mixer();
    const auto& now = mixer.setup();
    auto* m = obj();
    m->setProperty ("on", mixer.isOn());
    m->setProperty ("act", mixer.actName());
    m->setProperty ("venue", mixer.venueName());
    m->setProperty ("monitors", mixer.monitorsName());
    m->setProperty ("actChanged", mixer.actChanged());
    m->setProperty ("venueChanged", mixer.venueChanged());
    // The output sockets by name (7 Dec 2026): Out 1, Out 2, Out 3, Out 4 and the two in-ear sockets (IEM 1 L to IEM 2 R), or the
    // CQ's own while it is the interface.
    {
        juce::Array<juce::var> names;
        for (int r = 0; r < numReturns; ++r)
            names.add (mixer.mainLocked() ? outputSocketName (r) : "Ret " + juce::String (r + 1));
        m->setProperty ("outSockets", names);
        // The rig's own sockets are in use (every interface but the CQ): the main mix, the monitors and the fills each pick one
        // of the first four, and the choice is the venue's (Tom, 9 Dec 2026).
        m->setProperty ("rigSockets", mixer.mainLocked());
    }
    m->setProperty ("monitorsChanged", mixer.monitorsChanged());
    readLists();
    m->setProperty ("acts", strings (actList));
    m->setProperty ("inMute", mixer.inputsMuted());      // Mute inputs, for a set break (5 Dec 2026)
    {
        // The FOH fader (10 Dec 2026): one level and one mute over the main mix and both fills.
        juce::DynamicObject::Ptr foh = new juce::DynamicObject();
        foh->setProperty ("level", (double) mixer.fohDb());
        foh->setProperty ("mute", mixer.fohMuted());
        m->setProperty ("foh", foh.get());
    }
    // Tom's own fader banks (5 Dec 2026): each a name and the faders it shows, as the page names them ("ch3", "fx0", "out1", "bt").
    {
        juce::Array<juce::var> list;
        for (const auto& b : mixer.faderBanks())
        {
            auto* o = obj();
            juce::Array<juce::var> keys;
            for (const auto& f : b.faders)
                keys.add (faderbanks::pageKey (f));
            o->setProperty ("name", b.name);
            o->setProperty ("items", keys);
            list.add (juce::var (o));
        }
        m->setProperty ("banks", list);
        m->setProperty ("maxBanks", faderbanks::maxBanks);
        m->setProperty ("maxBankFaders", faderbanks::maxFaders);
    }
    m->setProperty ("venues", strings (venueList));
    // The Venue page (4 Dec 2026): each venue's day saved and, where the night ended with changes not saved, the day of its last-time copy.
    {
        juce::Array<juce::var> info;
        for (const auto& v : venueInfo)
        {
            auto* o = obj();
            o->setProperty ("name", v.name);
            o->setProperty ("saved", v.saved);
            o->setProperty ("last", v.lastTime);
            o->setProperty ("hasLast", v.hasLastTime);
            info.add (juce::var (o));
        }
        m->setProperty ("venueInfo", info);
    }
    m->setProperty ("monitorSets", strings (monitorList));
    m->setProperty ("offDb", (double) mixOffDb);
    {
        // The interface's preamp Gain (src/PreampControl.h): whether the rig can set it, and whether the knob is drawn while it cannot.
        auto* p = obj();
        p->setProperty ("control", engine.preamps().hasControl());
        p->setProperty ("name", engine.preamps().name());
        p->setProperty ("show", engine.preamps().hasControl() || PreampControl::showWithoutControl);
        p->setProperty ("status", engine.preamps().status());      // empty, or why the interface's controls cannot be reached yet (11 Dec 2026)
        p->setProperty ("ask48", ask48());
        m->setProperty ("preamp", juce::var (p));
    }
    m->setProperty ("warnings", strings (mixer.warnings()));

    juce::Array<juce::var> channels, effects, outputs;

    for (int c = 0; c < numMixChannels; ++c)
    {
        const auto& ch = now.channel[(size_t) c];
        auto* o = obj();
        // The name shown is the loaded song's where it has one (4 Dec 2026); the act's own is beside it for the Name page.
        o->setProperty ("name", mixer.channelName (c).isNotEmpty() ? mixer.channelName (c) : "Channel " + juce::String (c + 1));
        o->setProperty ("actName", ch.name);
        o->setProperty ("nameSong", mixer.hasSongName (c));
        o->setProperty ("on", ch.on);
        o->setProperty ("socket", ch.socket + 1);
        o->setProperty ("spare", c >= firstSpareChannel);   // channels 10 to 12 (4 Dec 2026): the faders page leaves one out until it is switched on
        o->setProperty ("trim", tidy (ch.trimDb));
        {
            // The interface's preamp Gain (7 Dec 2026, src/PreampControl.h). gainOk: the rig can set it for this channel;
            // gainSet false = never set, the preamp is as the interface has it.
            const auto can = engine.preamps().forChannel (now, c);
            o->setProperty ("gain", tidy (juce::jmax (0.0f, ch.gainDb)));
            o->setProperty ("gainSet", ch.gainDb >= 0.0f);
            o->setProperty ("gainOk", can.gain);
            o->setProperty ("gainMin", tidy (can.minDb));
            o->setProperty ("gainMax", tidy (can.maxDb));
            // What the unit says now (11 Dec 2026): its Gain, 48 V and Inst as read back. gainNow is absent while not known.
            const auto unit = engine.preamps().readingFor (now, c);
            if (unit.known && can.gain)
                o->setProperty ("gainNow", tidy (unit.gainDb));
            // 48 V: never saved, only the unit's own state (Tom's rule: the page asks before switching it on, every time).
            o->setProperty ("phantomOk", can.phantom);
            o->setProperty ("phantom", unit.known && unit.phantom);
            o->setProperty ("phantomAct", ch.phantom);         // what the act holds: -1 never set, 0 off, 1 on (12 Dec 2026)
            // Inst: saved with the act like Gain (-1 never set), and what the unit has now.
            o->setProperty ("instOk", can.inst);
            o->setProperty ("inst", ch.inst);
            o->setProperty ("instNow", unit.known && unit.inst);
            // Air and Safe (12 Dec 2026, the Scarlett's own buttons): saved with the act like Inst (-1 never set), and what the unit has now.
            // airOk is how many modes the rig can pick (0 none; 3 = Off, Presence, Presence + Drive).
            o->setProperty ("airOk", can.air);
            o->setProperty ("air", ch.air);
            o->setProperty ("airNow", unit.known ? unit.air : 0);
            o->setProperty ("safeOk", can.safe);
            o->setProperty ("safe", ch.safe);
            o->setProperty ("safeNow", unit.known && unit.safe);
            // Auto Gain (12 Dec 2026): the unit's own, started by a press, never saved. autoLast = how the last run ended ("" none).
            o->setProperty ("autoOk", can.autoGain);
            o->setProperty ("autoRun", engine.preamps().autoRunning (now, c));
            o->setProperty ("autoLast", engine.preamps().autoWord (now, c));
            // Set under the other input layout (12 Dec 2026, the Gain guard): kept in the act but NOT SENT to the socket this
            // channel now comes from, until it is set again here. The page says so under Gain, as the report does.
            o->setProperty ("gainHeld", (ch.gainDb >= 0.0f || ch.inst >= 0 || ch.phantom >= 0 || ch.air >= 0 || ch.safe >= 0) && ! PreampControl::belongsHere (ch));
        }
        o->setProperty ("mute", ch.mute);
        o->setProperty ("fader", tidy (ch.faderDb));
        o->setProperty ("pan", tidy (ch.pan));
        o->setProperty ("link", ch.link);
        o->setProperty ("compKey", ch.compKey + 1);        // the compressor's key: a channel number, 0 = none (4 Dec 2026)
        o->setProperty ("colour", ch.colour >= 0 && ch.colour < numChannelColours ? juce::String (channelColourWords[ch.colour]) : juce::String());   // the strip's own colour, "" = its sound's (23 Dec 2026)
        o->setProperty ("direct", mixer.directSocketOf (c) + 1);   // festival direct out (18 Dec 2026): 0 none, 1 to 8 = Out 1 .. IEM 2 R
        o->setProperty ("directOn", mixer.directHeardOn (mixer.directSocketOf (c)) == c);   // and whether it is heard there now
        o->setProperty ("linked", stereoLeftOf (now, c) >= 0);     // the right side of a stereo channel: it has no strip of its own
        o->setProperty ("right", stereoRightOf (now, c) + 1);      // a stereo channel's right side: the number of the channel that carries it, 0 = mono (7 Dec 2026)
        o->setProperty ("mon", floats (ch.monDb.data(), numMixMonitors));
        o->setProperty ("fill", floats (ch.fillDb.data(), numMixFills));
        {
            // Each send's Pre or Post, worked out (7 Dec 2026): 0 Post, 1 Pre. preTap: where the channel's Pre sends are taken (0 In, 1 after the EQ, 2 after the compressors).
            juce::Array<juce::var> monTap, fillTap;
            for (int m = 0; m < numMixMonitors; ++m)
                monTap.add (monSendTapOf (now, c, m));
            for (int m = 0; m < numMixFills; ++m)
                fillTap.add (ch.fillTap[(size_t) m] >= 0 ? ch.fillTap[(size_t) m] : now.output[(size_t) (firstFillOutput + m)].preFader ? sendPre : sendPost);
            o->setProperty ("monTap", monTap);
            o->setProperty ("fillTap", fillTap);
            o->setProperty ("preTap", (int) ch.preTap);
        }
        // In-ear channels (29 Nov 2026): iem is the monitor it feeds (1 or 2, 0 = an ordinary channel); live = it sounds and is shown.
        o->setProperty ("iem", ch.iem);
        o->setProperty ("iemLive", mixer.inEarLive (c));
        {
            // An in-ear channel's own reverb (30 Nov 2026): heard only in its in-ears. The steel plate since 28 Dec 2026:
            // amount is its Mix (0 to 100) and decay its Reverberation Time in seconds (0.5 to 5.5).
            const auto verb = ch.iemVerb.slots.empty() ? defaultIemVerbModel().slots[0] : ch.iemVerb.slots[0];
            auto* v = new juce::DynamicObject();
            v->setProperty ("on", verb.on);
            v->setProperty ("amount", tidy (verb.param ("reverb", 50.0f)));
            v->setProperty ("decay", tidy (verb.param ("timeb", 1.0f)));
            o->setProperty ("iemVerb", juce::var (v));
        }
        juce::Array<juce::var> taken;
        for (int m = 0; m < numMixMonitors; ++m)
            taken.add (mixer.sendTakenByInEars (c, m));
        o->setProperty ("monTaken", taken);

        juce::Array<juce::var> sends, own;
        for (int f = 0; f < numMixFx; ++f)
        {
            sends.add (tidy (mixer.sendDb (c, f)));
            own.add (mixer.hasSongSend (c, f));
        }
        o->setProperty ("fx", sends);
        o->setProperty ("fxSong", own);
        {
            // The seven blocks, as the page has always had them. The EQ's place holds whichever equaliser is in use
            // (28 Dec 2026): its type and settings, with the place's own switch. "eq" says which: curve, console, program.
            auto shown = ch.strip;
            if ((int) shown.slots.size() >= numStripSlots)
            {
                if (ch.eqKind != eqCurve)
                {
                    const bool on = shown.slots[(size_t) stripEq].on;
                    shown.slots[(size_t) stripEq] = shown.slots[(size_t) eqSlotFor (ch.eqKind)];
                    shown.slots[(size_t) stripEq].on = on;
                }
                shown.slots.resize ((size_t) numStripBlocks);
            }
            o->setProperty ("strip", chainJson (shown));
            o->setProperty ("eq", eqKindWords[juce::jlimit (0, numEqKinds - 1, ch.eqKind)]);
            // The de-esser (30 Dec 2026): a block of its own after the strip, never in the order; set with mix.param slot 9.
            if ((int) ch.strip.slots.size() > stripDeEsser)
            {
                fx::ChainModel one;
                one.slots.push_back (ch.strip.slots[(size_t) stripDeEsser]);
                const auto list = chainJson (one);
                if (list.isArray() && list.size() == 1)
                    o->setProperty ("deEsser", list[0]);
            }
        }
        {
            // The order the sound meets the strip's blocks (Rearrange, 3 Dec 2026): places in "strip", first to last.
            juce::Array<juce::var> order;
            for (const int k : ch.order)
                order.add (k);
            o->setProperty ("order", order);
        }
        o->setProperty ("rec", recordWord (ch.record));
        o->setProperty ("recLevel", tidy (ch.recDb));
        o->setProperty ("recPan", tidy (ch.recPan));
        channels.add (juce::var (o));
    }

    for (int f = 0; f < numMixFx; ++f)
    {
        const auto& e = now.fx[(size_t) f];
        auto* o = obj();
        o->setProperty ("name", e.name.isNotEmpty() ? e.name : "Effect " + juce::String (f + 1));
        o->setProperty ("on", e.on);
        // Its own level in each monitor's in-ears (1 Jan 2027); null = never set, the monitor's send feeds them.
        {
            juce::Array<juce::var> ears;
            for (int m = 0; m < numMixMonitors; ++m)
                ears.add (e.earDb[(size_t) m] < earsAsMonitor ? juce::var (tidy (e.earDb[(size_t) m])) : juce::var());
            o->setProperty ("ear", ears);
        }
        // Duck (1 Jan 2027): the key channel's number (0 = none), how far it dips, the key's threshold and the release.
        o->setProperty ("duckKey", e.duckKey + 1);
        o->setProperty ("duck", tidy (e.duckDb));
        o->setProperty ("duckThresh", tidy (e.duckThreshDb));
        o->setProperty ("duckRelease", tidy (e.duckReleaseMs));
        // Slots 5 to 8 (28 Dec 2026), and any slot Tom removed (1 Jan 2027): the screens leave one out until + FX switches it on.
        o->setProperty ("spare", f >= firstSpareFx || e.removed);
        o->setProperty ("ret", tidy (e.returnDb));
        o->setProperty ("mon", floats (e.monDb.data(), numMixMonitors));
        o->setProperty ("fill", floats (e.fillDb.data(), numMixFills));
        o->setProperty ("lowCut", tidy (e.lowCutHz));
        o->setProperty ("highCut", tidy (e.highCutHz));
        o->setProperty ("song", mixer.hasSongFx (f));
        o->setProperty ("effect", chainJson (mixer.effectNow (f)));
        o->setProperty ("eq", chainJson (e.eq));
        o->setProperty ("recLevel", tidy (e.recDb));
        o->setProperty ("colour", e.colour >= 0 && e.colour < numChannelColours ? juce::String (channelColourWords[e.colour]) : juce::String());   // the slot's own colour, "" = none picked (28 Dec 2026)
        effects.add (juce::var (o));
    }

    for (int i = 0; i < numMixOutputs; ++i)
    {
        const auto& out = now.output[(size_t) i];
        auto* o = obj();
        o->setProperty ("name", out.name.isNotEmpty() ? out.name : mixOutputName (i));
        o->setProperty ("kind", mixOutputName (i));
        o->setProperty ("level", tidy (out.levelDb));
        o->setProperty ("mute", out.mute);
        o->setProperty ("mono", mixer.outputMono (i));
        o->setProperty ("connected", mixer.outputSocket (i) >= 0);
        o->setProperty ("socket", mixer.outputSocket (i) + 1);          // 1 to 8, 0 = none (6 Dec 2026)
        o->setProperty ("pair", mixer.outputPair (i));
        o->setProperty ("locked", isEarsOutput (i) && mixer.mainLocked());      // its socket is the rig's, not a choice
        o->setProperty ("isFill", isFillOutput (i) && ! isEarsOutput (i));
        // In-ears 1 and 2 (7 Dec 2026): "ears" is the monitor (1 or 2) it is the in-ear side of. A monitor's own "inEars" is the old
        // switch, only there on the CQ; "hasEars" says its in-ears output is live, so it is the wedge.
        o->setProperty ("ears", isEarsOutput (i) ? i - firstEarsOutput + 1 : 0);
        o->setProperty ("hasEars", isMonitorOutput (i) && mixer.earsLive (i - 1));
        o->setProperty ("inEars", mixer.outputInEars (i));
        // The MON knob (11 Dec 2026): a monitor's knobEars says its board knob turns its in-ears, knobTo is the output it turns now.
        o->setProperty ("knobEars", isMonitorOutput (i) && out.knobEars);
        o->setProperty ("knobTo", isMonitorOutput (i) ? mixer.knobOutput (i) : -1);
        o->setProperty ("follow", out.follow);
        o->setProperty ("preFader", out.preFader);
        o->setProperty ("chain", chainJson (out.chain));
        outputs.add (juce::var (o));
    }

    m->setProperty ("channels", channels);
    m->setProperty ("fx", effects);
    m->setProperty ("outputs", outputs);

    // The Record screen (docs/recording.md): which mixes are written, the recording mix, and the files Record would make now.
    {
        auto* r = obj();
        r->setProperty ("main", now.rec.mainMix);
        r->setProperty ("mix", now.rec.mix);
        r->setProperty ("fx", now.rec.fxTracks);
        r->setProperty ("check", now.rec.checkCopy);
        r->setProperty ("level", tidy (now.rec.levelDb));
        r->setProperty ("chain", chainJson (now.rec.chain));
        // The master chain's working order (28 Dec 2026): the act's own or the standard one (recRunOrder); the page draws the blocks
        // in it, and "orderStd" says whether it is the standard. Each block keeps its own number in the chain above, which is what
        // mix.param's `slot` names. rec.set key "order" changes it.
        {
            juce::Array<juce::var> order;
            const auto run = recordRunOrder (now.rec);
            for (const int k : run)
                order.add (k);
            r->setProperty ("order", order);
            r->setProperty ("orderStd", run == std::vector<int> (recRunOrder.begin(), recRunOrder.end()));
        }
        // The phone feed (14 Dec 2026, docs/recording.md "The phone feed"): the recording mix to the USB OUT socket, its own level.
        r->setProperty ("phone", mixer.phoneOn());
        r->setProperty ("phoneDb", tidy (mixer.phoneDb()));
        r->setProperty ("hear", mixer.recordingHeard());        // the recording mix on the main speakers (27 Dec 2026, never saved)
        r->setProperty ("phoneOut", mixer.phoneOutput() >= 0);      // this interface has somewhere for it (the 18i16's S/PDIF)
        r->setProperty ("phoneMin", Mixer::phoneMinDb);
        r->setProperty ("phoneMax", Mixer::phoneMaxDb);

        juce::Array<juce::var> points, files;
        static const char* const labels[numRecordPoints] { "Off", "Raw input", "Post FX", "Post looper", "Post EQ/comp" };
        static const char* const more[numRecordPoints] {
            "No file.",
            "Pre everything.",
            "Post effects chain, pre looper.",
            "Live + loops, pre channel processing.",
            "Live + loops, post channel processing, pre-fader." };

        for (int p = 0; p < numRecordPoints; ++p)
        {
            auto* o = obj();
            o->setProperty ("id", recordWord ((RecordPoint) p));
            o->setProperty ("label", labels[p]);
            o->setProperty ("more", more[p]);
            points.add (juce::var (o));
        }

        for (const auto& t : mixer.recordTracks())
            files.add (t.name + (t.channels == 2 ? " (stereo)" : ""));

        r->setProperty ("points", points);
        r->setProperty ("files", files);
        m->setProperty ("rec", juce::var (r));
    }

    return juce::var (m);
}

juce::var RemoteApi::breakJson()
{
    auto& music = engine.breakMusic();
    const auto set = music.settings();
    auto* b = obj();
    auto list = music.mixes();

    if (BreakMusic::phoneSupported())
        list.add (BreakMusic::phoneName());

    b->setProperty ("mixes", strings (list));
    b->setProperty ("mix", music.mixName());
    b->setProperty ("level", tidy ((double) music.levelDb()));
    b->setProperty ("minLevel", (double) BreakMusic::minLevelDb);
    b->setProperty ("maxLevel", (double) BreakMusic::maxLevelDb);
    b->setProperty ("fadeDown", tidy (set.fadeDownSeconds));
    b->setProperty ("fadeUp", tidy (set.fadeUpSeconds));
    b->setProperty ("onSwitch", set.onSwitch);
    b->setProperty ("onSong", set.onSong);
    b->setProperty ("onSound", set.onSound);
    b->setProperty ("soundDb", tidy ((double) set.soundDb));
    return juce::var (b);
}

/** The stomp's sound for the Effects screen's Stomp page (docs/kick-pad.md, "The Stomp page"). Names only, never a path.
    With none (the self-test's pretend rigs without one) it reads as not there. */
juce::var RemoteApi::stompJson()
{
    auto* o = obj();
    o->setProperty ("there", stompSound != nullptr);

    if (stompSound == nullptr)
        return juce::var (o);

    auto& kick = engine.kick();
    juce::Array<juce::var> voices, knobs;

    for (int v = 0; v < KickPad::numVoices; ++v)
        voices.add (juce::String (KickPad::voiceName (v)));

    for (const auto& p : StompSound::params())
    {
        auto* k = obj();
        k->setProperty ("id", p.id);
        k->setProperty ("label", p.label);
        k->setProperty ("unit", p.unit);
        k->setProperty ("min", tidy ((double) p.min));
        k->setProperty ("max", tidy ((double) p.max));
        k->setProperty ("def", tidy ((double) p.def));
        k->setProperty ("value", tidy ((double) stompSound->valueOf (p.id)));
        knobs.add (juce::var (k));
    }

    o->setProperty ("on", kick.isOn());
    o->setProperty ("voices", voices);
    o->setProperty ("voice", kick.getVoice());
    o->setProperty ("rec", kick.sampleName());
    o->setProperty ("recs", strings (stompSound->recordings()));
    o->setProperty ("knobs", knobs);
    o->setProperty ("presets", strings (stompSound->presets()));
    o->setProperty ("preset", stompSound->presetInUse());
    o->setProperty ("edited", stompSound->edited());
    o->setProperty ("song", book.currentEntry().sounds.stomp);         // the loaded song's own line
    o->setProperty ("songDefault", book.hasDefault() ? book.stompForSongDefault() : juce::String());
    o->setProperty ("socket", kick.getSocket());
    return juce::var (o);
}

/** The Tune vocal page (28 Dec 2026, docs/vocal-tune.md): which vocal of which recording is open, its songs, the settings
    of the song in hand and what the tuning found. Names only, never a path. Closed, just { "open": false }. */
juce::var RemoteApi::tuneJson()
{
    auto* o = obj();
    const auto st = engine.vocalTune().status();
    o->setProperty ("open", st.open);

    juce::StringArray keys, scales;
    for (const auto& k : tune::keyNames())   keys.add (juce::String (k));
    for (const auto& k : tune::scaleNames()) scales.add (juce::String (k));
    o->setProperty ("keys", strings (keys));
    o->setProperty ("scales", strings (scales));

    if (! st.open)
        return juce::var (o);

    o->setProperty ("rec", st.recording);
    o->setProperty ("file", st.file);
    o->setProperty ("socket", st.socket + 1);
    o->setProperty ("song", st.song);
    o->setProperty ("use", st.useTuned ? "tuned" : "raw");
    o->setProperty ("hasTuned", st.hasTuned);
    o->setProperty ("busy", st.busy);
    o->setProperty ("ready", st.ready);
    o->setProperty ("error", st.error);
    o->setProperty ("len", tidy (st.songSeconds));
    o->setProperty ("keptNow", st.keptNow);
    o->setProperty ("notes", st.notes);
    o->setProperty ("held", st.held);
    o->setProperty ("gate", tidy (std::round (st.gateUsed)));
    o->setProperty ("offBefore", tidy (std::round (st.offBefore * 10.0) / 10.0));
    o->setProperty ("offAfter", tidy (std::round (st.offAfter * 10.0) / 10.0));
    o->setProperty ("why", engine.whyTuneCannotPlay());

    juce::Array<juce::var> songs;
    for (const auto& song : st.songs)
    {
        auto* so = obj();
        so->setProperty ("name", song.name);
        so->setProperty ("from", tidy (std::round (song.from * 10.0) / 10.0));
        so->setProperty ("to", tidy (std::round (song.to * 10.0) / 10.0));
        so->setProperty ("kept", song.kept);
        songs.add (juce::var (so));
    }
    o->setProperty ("songs", songs);

    const auto& t = st.settings;
    auto* so = obj();
    so->setProperty ("key", t.key);
    so->setProperty ("scale", t.scale);
    so->setProperty ("ref", tidy (t.refCents));
    so->setProperty ("amount", tidy (t.amount));
    so->setProperty ("speed", tidy (t.speed));
    so->setProperty ("tol", tidy (t.tolCents));
    so->setProperty ("reach", tidy (t.reachCents));
    so->setProperty ("gate", t.gateDb > 0.0 ? juce::var ("auto") : juce::var (tidy (t.gateDb)));
    juce::Array<juce::var> stages;
    for (const auto& stage : t.stages)
    {
        auto* g = obj();
        g->setProperty ("on", stage.on);
        g->setProperty ("ms", tidy (stage.speedMs));
        g->setProperty ("amt", tidy (stage.amount));
        stages.add (juce::var (g));
    }
    so->setProperty ("stages", stages);
    o->setProperty ("set", juce::var (so));

    auto* f = obj();
    f->setProperty ("key", st.found.key);
    f->setProperty ("scale", st.found.scale);
    f->setProperty ("ref", tidy (std::round (st.found.refCents)));
    f->setProperty ("sure", tidy (std::round (st.found.confidence * 100.0)));
    o->setProperty ("found", juce::var (f));
    return juce::var (o);
}

juce::String RemoteApi::doTune (const juce::String& op, const juce::var& c, juce::var& answer)
{
    auto& vt = engine.vocalTune();

    // A recording by its folder's name, straight inside the recordings folder: never a path.
    const auto recording = [] (const juce::String& name)
    {
        if (name.isEmpty() || name.containsAnyOf ("/\\:") || name == "." || name == "..")
            return juce::File();
        const auto f = Mixer::recordingFolder().getChildFile (name);
        return f.isDirectory() ? f : juce::File();
    };

    if (op == "tune.list")
    {
        // The raw files of one recording, for the page's pick, and which of them has a tuned copy in use.
        const auto folder = recording (c.getProperty ("name", {}).toString());
        if (folder == juce::File())
            return "There is no such recording.";

        juce::Array<juce::var> list;
        for (const auto& v : VocalTuning::vocalsIn (folder))
        {
            auto* o = obj();
            o->setProperty ("file", v.file);
            o->setProperty ("socket", v.socket + 1);
            o->setProperty ("tuned", VocalTuning::fileToPlay (folder, folder.getChildFile (v.file)).getFileName() != v.file);
            list.add (juce::var (o));
        }
        answer = list;
        return {};
    }

    if (op == "tune.open")
    {
        const auto folder = recording (c.getProperty ("name", {}).toString());
        if (folder == juce::File())
            return "There is no such recording.";
        return vt.open (folder, c.getProperty ("file", {}).toString());
    }

    if (op == "tune.here")
    {
        vt.lease();
        return {};
    }

    if (! vt.isOpen())
        return "No vocal is open on the Tune vocal page.";

    if (op == "tune.close")     { vt.close(); return {}; }
    if (op == "tune.song")      return vt.pickSong ((int) c.getProperty ("i", -1));
    if (op == "tune.find")      return vt.findKey();
    if (op == "tune.keep")      return vt.keep();
    if (op == "tune.back")      return vt.putBack();
    if (op == "tune.use")       return vt.setUse ((bool) c.getProperty ("tuned", true));
    if (op == "tune.stop")      { vt.stop(); return {}; }
    if (op == "tune.orig")      { vt.setOriginal ((bool) c.getProperty ("on", false)); return {}; }
    if (op == "tune.level")     { vt.setLevel ((float) (double) c.getProperty ("db", 0.0)); return {}; }
    if (op == "tune.loop")      { vt.setLoop ((double) c.getProperty ("from", 0.0), (double) c.getProperty ("to", 0.0)); return {}; }

    if (op == "tune.play")
    {
        if (const auto why = engine.whyTuneCannotPlay(); why.isNotEmpty())
            return why;
        return vt.play ((double) c.getProperty ("from", 0.0));
    }

    if (op == "tune.set")
    {
        auto t = vt.status().settings;
        const auto key = c.getProperty ("key", {}).toString();
        const auto& v = c.getProperty ("value", {});
        const double x = v.isString() ? v.toString().getDoubleValue() : (double) v;

        if (key == "key")            t.key = juce::jlimit (0, 11, (int) x);
        else if (key == "scale")     t.scale = juce::jlimit (0, 2, (int) x);
        else if (key == "ref")       t.refCents = x;
        else if (key == "amount")    t.amount = x;
        else if (key == "speed")     t.speed = x;
        else if (key == "tol")       t.tolCents = x;
        else if (key == "reach")     t.reachCents = x;
        else if (key == "gate")      t.gateDb = v.toString() == "auto" ? tune::Settings::autoGate : juce::jmin (0.0, x);
        else if (key.length() == 4 && key.startsWithChar ('s') && key[1] >= '1' && key[1] <= '3')
        {
            auto& stage = t.stages[(size_t) (key[1] - '1')];
            const auto what = key.substring (2);
            if (what == "on")        stage.on = (bool) v;
            else if (what == "ms")   stage.speedMs = juce::jlimit (20.0, 2000.0, x);
            else if (what == "am")   stage.amount = juce::jlimit (0.0, 100.0, x);
            else return "Unknown setting: " + key;
        }
        else
            return "Unknown setting: " + key;

        return vt.setSettings (t);
    }

    if (op == "tune.lines")
    {
        std::vector<float> sung, tuned;
        std::vector<bool> held;
        if (! vt.lines ((double) c.getProperty ("from", 0.0), (double) c.getProperty ("to", 0.0), (int) c.getProperty ("n", 400), sung, tuned, held))
            return "The song's pitch is still being worked out.";

        juce::Array<juce::var> a, b, h;
        for (size_t i = 0; i < sung.size(); ++i)
        {
            a.add (sung[i] > 0.0f ? juce::var (std::round (sung[i] * 100.0f) / 100.0) : juce::var (0));
            b.add (tuned[i] > 0.0f ? juce::var (std::round (tuned[i] * 100.0f) / 100.0) : juce::var (0));
            h.add (held[i] ? 1 : 0);
        }
        auto* o = obj();
        o->setProperty ("sung", a);
        o->setProperty ("tuned", b);
        o->setProperty ("held", h);
        answer = juce::var (o);
        return {};
    }

    return "Unknown order: " + op;
}

juce::String RemoteApi::doStomp (const juce::String& op, const juce::var& c, juce::var& answer)
{
    if (stompSound == nullptr)
        return "This rig has no stomp sound to set.";

    auto& st = *stompSound;
    const auto name = c.getProperty ("name", {}).toString();

    if (op == "stomp.set")      return st.set (c.getProperty ("key", {}).toString(), (float) (double) c.getProperty ("value", 0.0));
    if (op == "stomp.voice")    return st.pickVoice ((int) c.getProperty ("voice", -1));
    if (op == "stomp.rec")      return st.chooseRecording (name);
    if (op == "stomp.load")     { const auto why = st.loadPreset (name); if (why.isEmpty()) answer = "Stomp sound \"" + st.presetInUse() + "\"."; return why; }

    if (op == "stomp.hit")
    {
        engine.kick().screenHit (juce::jlimit (1, 127, (int) c.getProperty ("strength", 100)));
        return {};
    }

    if (op == "stomp.save")
    {
        const auto why = st.savePreset (name);
        if (why.isEmpty())
            answer = "Saved as \"" + st.presetInUse() + "\".";
        return why;
    }

    if (op == "stomp.song")
    {
        if (name.isNotEmpty() && ! st.presets().contains (name))
            return "There is no stomp preset called \"" + name + "\".";

        const auto why = book.setStomp (name, (bool) c.getProperty ("default", false));
        if (why.isEmpty())
            answer = book.lastNote();
        return why;
    }

    return "unknown";
}

/** The page turner's settings (docs/page-turner.md). With no page turner (the self-test's pretend rigs) it reads as off. */
juce::var RemoteApi::pagesJson()
{
    const auto set = pages != nullptr ? pages->settings() : PageTurner::Settings();
    auto* p = obj();
    p->setProperty ("on", set.on);
    p->setProperty ("output", set.output);
    p->setProperty ("outputs", strings (midiOutputList));
    p->setProperty ("kind", set.kind == PageTurner::Kind::note ? "note" : set.kind == PageTurner::Kind::programChange ? "program" : "cc");
    p->setProperty ("channel", set.channel);
    p->setProperty ("first", set.first);
    p->setProperty ("songs", set.songs == PageTurner::Songs::songbook ? "songbook" : set.songs == PageTurner::Songs::rig ? "rig" : "automatic");
    p->setProperty ("messages", PageTurner::describeMessages (set));
    return juce::var (p);
}

/** The expression pedal (docs/remote.md, "The expression pedal on the Tools screen"). With none (the self-test's pretend rigs)
    it reads as not there. The state says whether one is set up; the live part how it stands now. */
juce::var RemoteApi::expressionJson (bool liveToo)
{
    auto* e = obj();
    const auto set = expPedal != nullptr ? expPedal->setup() : ExpressionInput::Setup();
    e->setProperty ("there", expPedal != nullptr);
    e->setProperty ("set", set.cc >= 0);
    e->setProperty ("toeSwitch", set.toeCc >= 0);

    if (liveToo)
    {
        e->setProperty ("learning", expPedal != nullptr && expPedal->isLearning());
        e->setProperty ("line", expPedal != nullptr ? expPedal->statusLine() : juce::String());
        e->setProperty ("pos", expPedal != nullptr ? tidy ((double) expPedal->position()) : -1.0);
        e->setProperty ("toe", expPedal != nullptr && expPedal->toeIsDown());
    }

    return juce::var (e);
}

juce::String RemoteApi::doExpression (const juce::String& op, const juce::var& c, juce::var& answer)
{
    // Where the pedal stands, set from afar (18 Dec 2026, so Claude on the rig can test the BASS switch's blend with nobody's foot
    // on it): the same door as a move of the real pedal and the laptop's Pedal sliders. Works with no pedal learned.
    if (op == "exp.move")
    {
        const auto pos = c.getProperty ("pos", juce::var());

        if (! (pos.isDouble() || pos.isInt() || pos.isInt64()))
            return "exp.move needs \"pos\", 0 (heel) to 100 (toe).";

        engine.effects().moveExpressionPedal (juce::jlimit (0.0f, 100.0f, (float) (double) pos));
        answer = juce::var (new juce::DynamicObject());
        answer.getDynamicObject()->setProperty ("pos", tidy ((double) engine.effects().livePedal()));
        return {};
    }

    if (expPedal == nullptr)
        return "This rig has no expression pedal input.";

    if (op == "exp.learn")
    {
        if (! expPedal->isLearning())
            expPedal->startLearning();
        return {};
    }

    if (op == "exp.done")
    {
        if (! expPedal->isLearning())
            return "Learn is not running.";

        answer = expPedal->finishLearning();    // saves only a pedal it learned
        return {};
    }

    if (op == "exp.swap" || op == "exp.forget")
    {
        if (expPedal->isLearning())
            return "Press Done first.";

        if (! expPedal->isSetUp())
            return "No expression pedal is set up.";

        if (op == "exp.swap")
            expPedal->swapEnds();
        else
            expPedal->forget();

        return {};
    }

    return "unknown";
}

/** The Rig screen's Shut down (18 Dec 2026). Refused while recording (the files must be finished first) and on any computer
    but the Linux rig. The page has asked first; an order without "sure" does nothing. */
juce::String RemoteApi::doShutDown (const juce::var& c, juce::var& answer)
{
    if (! (bool) c.getProperty ("sure", false))
        return "Shutting down needs \"sure\": the page asks first.";

    if (bye->on.load())
        return {};      // already on its way

    if (engine.mixer().recorder().isRecording())
        return "A recording is running. Stop it first, then shut down.";

    auto run = powerOff;

    if (run == nullptr)
    {
       #if JUCE_LINUX
        run = []
        {
            const auto r = launch::run ({ "systemctl", "poweroff" }, 20000);
            return r.started && r.finished && r.exitCode == 0 ? juce::String()
                 : ! r.started ? juce::String ("The computer could not be asked to shut down (systemctl is not there).")
                               : "The computer would not shut down: " + r.said.trim().upToFirstOccurrenceOf ("\n", false, false);
        };
       #else
        return "Only the rig computer can be shut down from here. Close the app on this computer as usual.";
       #endif
    }

    {
        const juce::ScopedLock l (bye->lock);
        bye->failed = {};
    }
    bye->on.store (true);

    const auto ask = [state = bye, run]
    {
        if (const auto error = run(); error.isNotEmpty())
        {
            const juce::ScopedLock l (state->lock);
            state->failed = error;
            state->on.store (false);
        }
    };

    if (powerOff != nullptr)
        ask();              // the self-test's stand-in: at once, so it can look
    else
        juce::Thread::launch ([ask] { juce::Thread::sleep (byeDelayMs); ask(); });

    answer = "Shutting down. Switch off at the wall once the screen has gone dark.";
    return {};
}

/** The latency test and the glitch check without anyone at the window (11 Dec 2026, Tom: Claude on the rig computer runs them while
    he is away). The same engine calls as the Latency and audio test tab's buttons; nothing here is saved, and a buffer or rate
    chosen here is not remembered for the next start. `returns` (1 to 8) chooses where the ping and the tone go, on any interface. */
juce::String RemoteApi::doAudio (const juce::String& op, const juce::var& c, juce::var& answer)
{
    const auto chooseReturns = [this, &c]
    {
        const auto list = c.getProperty ("returns", {});
        int mask = 0;

        if (list.isArray())
            for (const auto& r : *list.getArray())
                if ((int) r >= 1 && (int) r <= numReturns)
                    mask |= 1 << ((int) r - 1);

        engine.setPingReturnsOnAnyDevice (mask != 0);

        if (mask != 0)
            engine.setPingReturns (mask);
    };

    if (op == "audio.open")
    {
        if (engine.isMeasuring() || engine.glitchCheckOn())
            return "Stop the test first.";

        const int buffer = (int) c.getProperty ("buffer", 0);
        const double rate = (double) c.getProperty ("rate", 0.0);
        const auto choice = engine.currentChoice();

        if (choice.typeName.isEmpty() || choice.typeName == "Simulated")
            return "No interface is open to open again.";

        const auto error = engine.open (choice, buffer > 0 ? buffer : engine.bufferSize(), rate > 0.0 ? rate : engine.sampleRate());

        if (error.isNotEmpty())
            return error;

        answer = "Open at " + juce::String (engine.sampleRate() / 1000.0, 1) + " kHz, " + juce::String (engine.bufferSize()) + " samples, "
               + juce::String (engine.numInputs()) + " in / " + juce::String (engine.numOutputs()) + " out (not remembered for the next start).";
        return {};
    }

    // The emergency rate switch (Tom's idea, 12 Dec 2026): 96 kHz / 64, his standard, or 48 kHz / 32, the fallback. Unlike
    // audio.open it is remembered for the next start, and it always takes the buffer that goes with the rate.
    if (op == "audio.rate")
    {
        const double rate = (double) c.getProperty ("rate", 0.0);

        if (! juce::approximatelyEqual (rate, 48000.0) && ! juce::approximatelyEqual (rate, 96000.0))
            return "The rate is 48000 or 96000.";

        if (const auto why = engine.rateSwitchRefusal(); why.isNotEmpty())
            return why;

        if (engine.switchRate == nullptr)
            return "The rate can only be switched while the rig's window is open.";

        if (const auto error = engine.switchRate (rate); error.isNotEmpty())
            return error;

        answer = "Open at " + juce::String (engine.sampleRate() / 1000.0, 0) + " kHz, " + juce::String (engine.bufferSize()) + " samples (remembered for the next start).";
        return {};
    }

    // The input layout (src/InputPatch.h): "scarlett" moves the Scarlett's sockets onto the rig's numbers, "straight" does not.
    if (op == "audio.inputs")
    {
        inputs::Layout l;
        if (! inputs::fromWord (c.getProperty ("layout", {}).toString(), l))
            return "The layout is \"scarlett\" or \"straight\".";

        engine.setScarlettLayout (l == inputs::Layout::scarlett);
        answer = engine.layoutApplies() ? inputs::reportLine()
                                        : juce::String ("Kept for when a Scarlett is open. The interface open now always has its sockets as numbered.");
        return {};
    }

    if (op == "audio.latency")
    {
        if ((bool) c.getProperty ("stop", false))
        {
            engine.stopMeasuring();
            return {};
        }

        if (! engine.isOpen())
            return "No audio device is open.";

        if (engine.isMeasuring())
            return "A measurement is already running.";

        if (engine.glitchCheckOn())
            return "Stop the glitch check first.";

        std::vector<int> sizes;
        const auto list = c.getProperty ("sizes", {});

        if (list.isArray())
            for (const auto& s : *list.getArray())
                if ((int) s >= 16 && (int) s <= 4096)
                    sizes.push_back ((int) s);

        chooseReturns();
        engine.measure (sizes);
        answer = "Measuring. Ask audio.tests for the result.";
        return {};
    }

    if (op == "audio.glitch")
    {
        const bool on = (bool) c.getProperty ("on", false);

        if (on && (! engine.isOpen() || engine.isMeasuring()))
            return engine.isOpen() ? "Wait for the measurement to finish." : "No audio device is open.";

        if (on)
        {
            chooseReturns();
            // "input": 1 to 16, the interface's own socket to watch (a lead from an output instead of the Scarlett's Loopback); left out = the best found.
            const int input = (int) c.getProperty ("input", 0);
            if (input < 0 || input > engine.numInputs())
                return "There is no input " + juce::String (input) + ".";
            engine.setGlitchInput (input - 1);
        }

        engine.setGlitchCheck (on);
        return {};
    }

    if (op == "audio.tests")
    {
        auto* o = obj();
        o->setProperty ("measuring", engine.isMeasuring());
        o->setProperty ("status", engine.measuringStatus());
        o->setProperty ("rate", engine.sampleRate());
        o->setProperty ("buffer", engine.bufferSize());
        o->setProperty ("ins", engine.numInputs());
        o->setProperty ("outs", engine.numOutputs());
        juce::Array<juce::var> rows;

        for (const auto& r : engine.latencyRows())
        {
            auto* row = obj();
            row->setProperty ("buffer", r.bufferSize);
            row->setProperty ("rate", r.sampleRate);
            row->setProperty ("pings", r.pingsSent);
            row->setProperty ("driverMs", r.ms (r.driverSamples));
            row->setProperty ("heard", r.best >= 0);

            if (r.best >= 0)
            {
                row->setProperty ("ms", r.ms (r.heard[(size_t) r.best].medianSamples));
                row->setProperty ("input", r.heard[(size_t) r.best].input + 1);
                row->setProperty ("analogue", r.bestIsAnalogue);
            }

            row->setProperty ("dropouts", r.dropouts);
            row->setProperty ("problem", r.problem);
            rows.add (juce::var (row));
        }

        o->setProperty ("latency", rows);
        const auto g = engine.glitchStats();
        auto* gl = obj();
        gl->setProperty ("on", engine.glitchCheckOn());
        gl->setProperty ("state", g.state == GlitchStats::State::off ? "off" : g.state == GlitchStats::State::listening ? "listening"
                                : g.state == GlitchStats::State::locked ? "locked" : "not heard");
        gl->setProperty ("input", g.input + 1);
        gl->setProperty ("analogue", g.analogue);
        gl->setProperty ("glitches", g.glitches);
        gl->setProperty ("breaks", g.breaks);
        gl->setProperty ("seconds", g.seconds);
        gl->setProperty ("lostSeconds", g.lostSeconds);
        gl->setProperty ("only", g.onlyInput + 1);
        gl->setProperty ("levelDb", g.levelDb);
        o->setProperty ("glitch", juce::var (gl));
        answer = juce::var (o);
        return {};
    }

    return "unknown";
}

juce::String RemoteApi::doPages (const juce::String& op, const juce::var& c, juce::var& answer)
{
    if (pages == nullptr)
        return "This rig has no page turner.";

    if (op == "pages.set")
    {
        const auto key = c.getProperty ("key", {}).toString();
        const auto value = c.getProperty ("value", {});
        const auto word = value.toString();
        auto s = pages->settings();

        if (key == "on")                s.on = (bool) value;
        else if (key == "output")       s.output = word;
        else if (key == "kind")         s.kind = word == "note" ? PageTurner::Kind::note : word == "program" ? PageTurner::Kind::programChange : PageTurner::Kind::controlChange;
        else if (key == "channel")      s.channel = (int) value;
        else if (key == "first")        s.first = (int) value;
        else if (key == "songs")        s.songs = word == "songbook" ? PageTurner::Songs::songbook : word == "rig" ? PageTurner::Songs::rig : PageTurner::Songs::automatic;
        else                            return "The page turner has no \"" + key + "\".";

        pages->setSettings (s);     // which limits every figure
        return {};
    }

    if (op == "pages.turn")
    {
        const int action = (int) c.getProperty ("action", 0);

        if (action < 1 || action > pagemsg::numActions)
            return "The page turner can do 1 (page down), 2 (page up), 3 (next song) or 4 (previous song).";

        answer = pages->turn (action);
        return {};
    }

    if (op == "pages.mode")
    {
        const int mode = (int) c.getProperty ("mode", 0);

        if (! pagemsg::isMode (mode))
            return "The page turner can be 1 (Bluetooth MIDI), 2 (Bluetooth keyboard) or 3 (both).";

        if (! pages->usesOwnBoard() || ! pages->canSend())
            return "The rig's own page turner is not connected, so there is nothing to set.";

        pages->setBoardMode (mode);
        return {};
    }

    if (op == "pages.forget")
    {
        if (! pages->usesOwnBoard() || ! pages->canSend())
            return "The rig's own page turner is not connected, so there is nothing to forget.";

        pages->forgetTablet();
        return {};
    }

    return "unknown";
}

juce::var RemoteApi::state()
{
    typesSeen.clear();
    auto* s = obj();
    s->setProperty ("build", juce::String (GIGRIG_BUILD_LABEL));
    s->setProperty ("demo", false);

    // ---- the rig itself ----
    {
        auto* r = obj();
        r->setProperty ("open", engine.isOpen());
        r->setProperty ("device", engine.isOpen() ? engine.currentChoice().label() : juce::String ("No audio device is open"));
        r->setProperty ("rate", engine.sampleRate());
        r->setProperty ("buffer", engine.bufferSize());
        r->setProperty ("pedal", pedalInput.rc600Connected());
        r->setProperty ("locked", engine.rigLock().isLocked());     // the carry lock (docs/carry-lock.md)
       #if JUCE_LINUX
        r->setProperty ("canOff", true);        // the Rig screen's Shut down (18 Dec 2026): only the Linux rig computer
       #else
        r->setProperty ("canOff", powerOff != nullptr);
       #endif
        r->setProperty ("gig", engine.gigMode().isOn());            // gig mode (docs/gig-mode.md)
        // What the screens call each of the rig's input sockets (src/InputPatch.h): ins[r] names rig socket r + 1 (the number in
        // every other part of the state), and inOrder lists the rig's sockets in the interface's own order, for any list to pick from.
        {
            juce::Array<juce::var> names, order;
            for (int k = 0; k < numMixSockets; ++k)
                names.add (inputs::label (k));
            for (const int k : inputs::inUnitOrder (numMixSockets))
                order.add (k + 1);
            r->setProperty ("ins", names);
            r->setProperty ("inOrder", order);
            r->setProperty ("layout", inputs::word (inputs::live()));
            r->setProperty ("layoutCan", engine.layoutApplies());          // the interface is a Scarlett, so the switch means something
            r->setProperty ("layoutWanted", engine.scarlettLayoutWanted());
            // The emergency rate switch (12 Dec 2026): what it can do now, and why not when it cannot.
            r->setProperty ("rateWhyNot", engine.rateSwitchRefusal());
            r->setProperty ("rateCan", engine.switchRate != nullptr);
        }
        juce::StringArray warnings;
        if (const auto slow = engine.slowBufferWarning(); slow.isNotEmpty())
            warnings.add (slow);
        if (! engine.isOpen())
            warnings.add ("No audio device is open, so nothing can be heard or looped. Open one on the rig's Latency and audio test tab.");
        if (engine.feedbackGuardTripped())
            warnings.add ("The feedback guard stopped the play-through.");
        if (const auto unit = engine.preamps().warning(); unit.isNotEmpty())
            warnings.add (unit);
        if (const auto bassWarn = engine.bassChannelWarning(); bassWarn.isNotEmpty())
            warnings.add (bassWarn);                                         // the BASS switch with its mixer channel off (18 Dec 2026)
        warnings.addArray (engine.loopbackWarnings());                       // a channel on the Scarlett's Loopback (12 Dec 2026)                                            // the Scarlett's routing changed on the unit and put back (12 Dec 2026)
        r->setProperty ("warnings", strings (warnings));
        s->setProperty ("rig", juce::var (r));
    }

    // ---- songs ----
    {
        juce::Array<juce::var> songs;

        for (int i = 0; i < book.numEntries(); ++i)
        {
            const auto& e = book.entry (i);
            auto* o = obj();
            o->setProperty ("name", e.shown());     // the full title (3 Dec 2026); the page loads a song by its place in the list
            o->setProperty ("program", e.program);
            o->setProperty ("sounds", e.sounds.saysAnything());
            o->setProperty ("ownLayout", ! e.sounds.layoutLines.isEmpty());
            o->setProperty ("noLooper", e.sounds.looperOff);
            o->setProperty ("builtIn", e.builtIn);
            songs.add (juce::var (o));
        }

        s->setProperty ("songs", songs);
        s->setProperty ("current", book.currentIndex());
        s->setProperty ("songNote", book.lastNote());
        s->setProperty ("songStatus", book.statusLine());
        s->setProperty ("songProblems", strings (book.lastProblems()));
        s->setProperty ("hasDefault", book.hasDefault());
        s->setProperty ("looperOff", book.looperIsOff());      // the loaded song has the looper off (band gigs, 3 Dec 2026)
        s->setProperty ("songWaiting", book.waitingIndex());    // a song picked while loops play, waiting for the longest to end (-1 = none)
    }

    // ---- the looper's layout for the loaded song, and what the builder may choose from ----
    {
        s->setProperty ("layout", layout::toJson (book.song()));
        s->setProperty ("layoutTried", book.layoutIsTried());
        s->setProperty ("layoutOwn", ! book.currentEntry().sounds.layoutLines.isEmpty());
        s->setProperty ("layoutWords", book.song().title().isEmpty() ? juce::String() : describeSong (book.song()));

        // The looper's safety check (LooperLayout.h): what is wrong with the loaded layout as the switches stand.
        juce::Array<juce::var> wrong;
        for (const auto& d : layout::dangers (book.song(), { engine.effects().switchesTakenIn (0), engine.effects().switchesTakenIn (1) }))
            wrong.add (d.words);
        s->setProperty ("looperDangers", wrong);

        juce::Array<juce::var> functions, sources, switches;

        for (const auto& c : layout::functionChoices())
        {
            auto* o = obj();
            o->setProperty ("words", c.words);
            o->setProperty ("label", c.label);
            o->setProperty ("index", c.index);
            o->setProperty ("code", c.code);
            functions.add (juce::var (o));
        }

        static const int bits[numLoopSources] = { rcMic1, rcInst1L, rcInst1R, rcInst2L, rcInst2R };
        const auto options = engine.looper().options();

        // Which channel of the act loaded now is on each socket (an ordinary one, and one that is on before one that is off).
        const auto& now = engine.mixer().setup();
        std::array<int, numLoopSocketBits> channelOf;
        channelOf.fill (-1);

        for (int c = 0; c < numMixChannels; ++c)
        {
            const auto& ch = now.channel[(size_t) c];
            if (ch.iem != 0 || ch.socket < 0 || ch.socket >= numLoopSocketBits || stereoLeftOf (now, c) >= 0)
                continue;

            auto& first = channelOf[(size_t) ch.socket];
            if (first < 0 || (ch.on && ! now.channel[(size_t) first].on))
                first = c;
        }

        const auto channelLabel = [this] (int c)
        {
            const auto shown = engine.mixer().channelName (c);
            return shown.isNotEmpty() ? shown : "Channel " + juce::String (c + 1);
        };

        for (int i = 0; i < numLoopSources; ++i)
        {
            const int k = options.inputFor[(size_t) i];
            auto* o = obj();
            o->setProperty ("bit", bits[i]);
            o->setProperty ("name", loopSourceName (i));
            o->setProperty ("socket", k + 1);
            o->setProperty ("own", true);       // one of Tom's own five (the RC-600's inputs)

            // Named as its channel strip is (14 Dec 2026), unless another of the five shares its socket (acoustic and stomp on the CQ).
            int sharing = 0;
            for (int j = 0; j < numLoopSources; ++j)
                sharing += options.inputFor[(size_t) j] == k ? 1 : 0;
            if (k >= 0 && k < numLoopSocketBits && channelOf[(size_t) k] >= 0 && sharing == 1)
                o->setProperty ("label", channelLabel (channelOf[(size_t) k]));

            sources.add (juce::var (o));
        }

        // Every other input the mixer has (Tom, 14 Dec 2026: the duo partner's vocal and instrument), one per socket, named as
        // its channel strip is now (the act's name, or the song's). Kept in a layout by its socket number, never by the name.
        // "off": the channel is there but switched off in this act. A socket a track holds that no channel is on is the page's
        // to show (greyed, by its In name): it stays in the layout and records silence.
        {
            for (int i = 0; i < numLoopSources; ++i)
                if (options.inputFor[(size_t) i] >= 0 && options.inputFor[(size_t) i] < numLoopSocketBits)
                    channelOf[(size_t) options.inputFor[(size_t) i]] = -1;      // already one of Tom's own five

            std::vector<std::pair<int, int>> extra;        // (channel, socket), in channel order
            for (int k = 0; k < numLoopSocketBits; ++k)
                if (channelOf[(size_t) k] >= 0)
                    extra.push_back ({ channelOf[(size_t) k], k });
            std::sort (extra.begin(), extra.end());

            for (const auto& [c, k] : extra)
            {
                auto* o = obj();
                o->setProperty ("bit", rcSocketBit (k));
                o->setProperty ("name", "socket " + juce::String (k + 1));
                o->setProperty ("label", channelLabel (c));
                o->setProperty ("socket", k + 1);
                o->setProperty ("channel", c + 1);
                o->setProperty ("off", ! now.channel[(size_t) c].on);
                sources.add (juce::var (o));
            }
        }

        for (int sw = 0; sw < numPedalSwitches; ++sw)
        {
            auto* o = obj();
            o->setProperty ("name", pedalSwitchName (sw));
            o->setProperty ("effects", engine.effects().pedalUse (sw));
            switches.add (juce::var (o));
        }

        s->setProperty ("functions", functions);
        s->setProperty ("sources", sources);
        s->setProperty ("switches", switches);
        s->setProperty ("maxLanes", maxLoopLanes);
        s->setProperty ("maxLinks", maxLoopAssigns);
        s->setProperty ("maxSwitchRows", EffectsRack::numPedalAssigns);
        s->setProperty ("board", boardControllerHeard.load());     // the board's controller has been heard: draw its three rows
    }

    s->setProperty ("effects", effectsJson());
    s->setProperty ("mixer", mixerJson());
    s->setProperty ("breakMusic", breakJson());

    // Bluetooth on its own fader (docs/break-music.md). "can" is false on a computer that cannot play the phone's sound.
    {
        auto& bt = engine.bluetooth();
        auto* b = obj();
        b->setProperty ("can", BluetoothChannel::supported());
        b->setProperty ("on", bt.isOn());
        b->setProperty ("level", tidy ((double) bt.levelDb()));
        b->setProperty ("minLevel", (double) BluetoothChannel::minLevelDb);
        b->setProperty ("maxLevel", (double) BluetoothChannel::maxLevelDb);
        s->setProperty ("bt", juce::var (b));
    }
    s->setProperty ("pages", pagesJson());
    s->setProperty ("stomp", stompJson());
    s->setProperty ("tune", tuneJson());
    s->setProperty ("book", bookJson());
    s->setProperty ("exp", expressionJson (false));

    // The recordings on the drive (the Record screen's Recordings page). Names only: never a path from the disk.
    {
        juce::Array<juce::var> list, drives;

        for (const auto& i : recordingList)
        {
            auto* o = obj();
            o->setProperty ("name", i.name);
            o->setProperty ("files", i.files);
            o->setProperty ("min", tidy (i.seconds / 60.0));
            o->setProperty ("gb", tidy ((double) i.bytes / 1.0e9));
            o->setProperty ("kept", i.kept);
            o->setProperty ("copied", i.copied);
            o->setProperty ("check", i.soundcheckSockets);
            o->setProperty ("pre", MasterPlayer::preMasterIn (i.folder).existsAsFile());     // it can be mastered again
            o->setProperty ("masters", MasterPlayer::mastersIn (i.folder).size());

            // Each master by its file's name, newest last, with the client copy made from it (names only, never a path).
            juce::Array<juce::var> ml;

            for (const auto& m : MasterPlayer::mastersIn (i.folder))
            {
                auto* mo = obj();
                mo->setProperty ("file", m.getFileName());
                mo->setProperty ("client", ClientCopy::madeFrom (i.folder, m.getFileName()));
                ml.add (juce::var (mo));
            }

            o->setProperty ("masterList", ml);
            // How many of its raw vocals the soundcheck plays tuned (29 Dec 2026: the list says where Tom got to with it).
            int tuned = 0;
            if (i.soundcheckSockets > 0 && VocalTuning::listFile (i.folder).existsAsFile())
                for (const auto& v : VocalTuning::vocalsIn (i.folder))
                    if (VocalTuning::fileToPlay (i.folder, i.folder.getChildFile (v.file)).getFileName() != v.file)
                        ++tuned;
            o->setProperty ("tuned", tuned);
            list.add (juce::var (o));
        }

        for (const auto& d : driveList)
        {
            auto* o = obj();
            o->setProperty ("name", d.name);
            o->setProperty ("free", tidy (d.freeGb));
            drives.add (juce::var (o));
        }

        auto* r = obj();
        r->setProperty ("list", list);
        r->setProperty ("drives", drives);
        r->setProperty ("free", tidy (recordingsFreeGb));
        s->setProperty ("recordings", juce::var (r));
    }

    // The safety net (the Rig screen's Backup card, docs/backup.md). Names only: never a path from the disk.
    {
        juce::Array<juce::var> places;

        for (const auto& p : backupPlaces)
        {
            juce::Array<juce::var> list;

            for (const auto& b : p.backups)
            {
                auto* o = obj();
                o->setProperty ("name", b.name);
                o->setProperty ("files", b.files);
                o->setProperty ("mb", tidy ((double) b.bytes / 1.0e6));
                o->setProperty ("made", b.made);
                o->setProperty ("build", b.build);
                list.add (juce::var (o));
            }

            auto* o = obj();
            o->setProperty ("name", p.name);
            o->setProperty ("free", tidy (p.freeGb));
            o->setProperty ("usb", p.name != Backup::thisComputer);
            o->setProperty ("list", list);
            places.add (juce::var (o));
        }

        auto* b = obj();
        b->setProperty ("places", places);
        b->setProperty ("pending", restorePending);
        b->setProperty ("atStart", Backup::atStart);
        s->setProperty ("backup", juce::var (b));
        s->setProperty ("notes", rignotes::load());
    }

    {
        // Top-level, not inside "effects": a song's sounds replace "effects" whole (in the demo too), and these never change.
        // What "Add an effect" offers, in the Effects tab's order.
        juce::Array<juce::var> catalogue;

        for (const auto& t : fx::effectTypes())
        {
            auto* o = obj();
            o->setProperty ("id", juce::String (t.id));
            o->setProperty ("name", juce::String (t.name));
            o->setProperty ("group", juce::String (t.group));
            if (t.mixerSlot == "Reverb" || t.mixerSlot == "Delay" || t.mixerSlot == "Mod")      // it may be picked for a mixer effect slot, under that heading (28 Dec 2026)
                o->setProperty ("slot", juce::String (t.mixerSlot));
            if (t.retired)      // still made and still loads, but the page's Add list leaves it out (the old digital delay pedal, 28 Dec 2026)
                o->setProperty ("retired", true);
            catalogue.add (juce::var (o));
        }

        s->setProperty ("fxCatalogue", catalogue);
        s->setProperty ("fxMaxSlots", fx::Chain::maxSlots);
        s->setProperty ("fxDrives", strings (drivePresets));     // effectsJson read the lists just now
        s->setProperty ("fxAmps", strings (ampModels));          // the amp models to pick from (names only, never a path: the demo data is public)

        // Tom's own names for the gear faces (GearNames.h). A list, not an object, so the demo's copy need not hold the
        // same effects; the repository's demo data holds none.
        juce::Array<juce::var> names;

        for (const auto& n : gearNames)
        {
            auto* o = obj();
            o->setProperty ("id", n.id);
            o->setProperty ("name", n.name);
            o->setProperty ("sub", n.sub);
            o->setProperty ("brand", n.brand);
            if (n.look.isNotEmpty())
                o->setProperty ("look", n.look);
            names.add (juce::var (o));
        }

        s->setProperty ("gearNames", names);

        // The makers' logos from Tom's own folder (GearNames.h): shapes only, never a path. Like the names, the
        // repository's demo data holds none (tools/remote_demo.py capture leaves both out).
        juce::Array<juce::var> logos;

        for (const auto& l : gearLogos)
        {
            auto* o = obj();
            o->setProperty ("brand", l.brand);
            o->setProperty ("box", l.box);
            o->setProperty ("d", strings (l.paths));
            o->setProperty ("fill", strings (l.fills));
            logos.add (juce::var (o));
        }

        s->setProperty ("gearLogos", logos);
    }

    // The effects' switch rows (the Switches page on the Effects screen, 1 Dec 2026): which switch, which chain, what it does.
    {
        auto& rack = engine.effects();
        juce::Array<juce::var> rows;

        for (int i = 0; i < EffectsRack::numPedalAssigns; ++i)
        {
            const auto a = rack.pedalAssign (i);
            auto* o = obj();
            o->setProperty ("sw", a.sw);
            o->setProperty ("chain", a.chain);
            o->setProperty ("action", a.action);
            o->setProperty ("bank", a.bank);        // 2 = looper Bank 2's own row (27 Dec 2026)
            rows.add (juce::var (o));
        }

        auto* sw = obj();
        sw->setProperty ("rows", rows);
        sw->setProperty ("from", book.switchesFrom());
        sw->setProperty ("loopBank", rack.loopBankNow());
        s->setProperty ("fxSwitches", juce::var (sw));

        // The BASS switch (BassSwitch.h): its set-up, and which chains it found.
        const auto setup = rack.bassSetup();
        const auto roles = rack.bassRoles();
        auto* b = obj();
        b->setProperty ("on", setup.on);
        b->setProperty ("chain", setup.bassChain);          // -2 = found by itself
        b->setProperty ("blend", setup.blendChain);         // -2 = found by itself, -1 = none
        b->setProperty ("bassAt", roles.bass);              // the chain it found (-1 = none)
        b->setProperty ("blendAt", roles.blend);
        juce::Array<juce::var> guitars;
        for (int c = 0; c < EffectsRack::numChains; ++c)
            if (roles.guitar[(size_t) c])
                guitars.add (c);
        b->setProperty ("guitars", guitars);
        s->setProperty ("bass", juce::var (b));
    }

    {
        auto& tuner = engine.tuner();
        auto* t = obj();
        t->setProperty ("socket", tuner.socket());              // 0-based, -1 = whichever input is being played
        t->setProperty ("reference", tidy (tuner.reference()));
        t->setProperty ("mutes", tuner.mutes());
        t->setProperty ("silence", Tuner::silenceWord (tuner.silence()));     // "guitars", "main" or "nothing"
        t->setProperty ("fullScreen", tuner.fillsScreen());
        t->setProperty ("monitors", tuner.monitorsKeepGuitars());       // under "guitars": the monitors still carry them

        // Every mixer channel that is switched on, and whether it goes silent while tuning.
        juce::Array<juce::var> channels;
        const auto silent = engine.tunerChannels (true);

        for (const auto& ch : engine.mixer().setup().channel)
            if (ch.on && ch.name.isNotEmpty())
            {
                auto* o = obj();
                o->setProperty ("name", ch.name);
                o->setProperty ("silent", silent.contains (ch.name));
                channels.add (juce::var (o));
            }

        t->setProperty ("channels", channels);
        t->setProperty ("minReference", Tuner::minReference);
        t->setProperty ("maxReference", Tuner::maxReference);
        s->setProperty ("tuner", juce::var (t));
    }
    s->setProperty ("types", typesJson());      // last: it describes every effect type the parts above used
    return juce::var (s);
}

/** The 48 V question as the screens draw it: n (ask once per number), the sockets and the sentence. Null when nothing waits. */
juce::var RemoteApi::ask48() const
{
    const auto& waiting = engine.preamps().pendingPhantom();
    if (waiting.empty())
        return {};

    // Not while the Scarlett's start-up reopen is still to come (Tom, 25 Dec 2026: the question showed at once on the board's
    // screen, and an answer given then did nothing). That reopen drops the interface's preamps and finds them again, which
    // forgets the question and any answer; the question is asked afresh once the interface is open for good.
    if (engine.startUpReopenDue())
        return {};

    const auto& now = engine.mixer().setup();
    juce::StringArray where;
    juce::Array<juce::var> sockets;
    for (const int s : waiting)
    {
        const int c = PreampControl::channelFor (now, s);
        where.add (inputs::label (s) + (c >= 0 ? " (" + engine.mixer().channelName (c) + ")" : juce::String()));
        sockets.add (s + 1);
    }

    auto* o = new juce::DynamicObject();
    o->setProperty ("n", engine.preamps().phantomAskNumber());
    o->setProperty ("s", sockets);
    // Short, as a desk asks (Tom, 13 Dec 2026): "48V on In 2 (Vocal). Are you sure?"
    o->setProperty ("text", "48V on " + where.joinIntoString (", ", 0, where.size() - 1)
                              + (where.size() > 1 ? " and " + where[where.size() - 1] : where[0]) + ". Are you sure?");
    return juce::var (o);
}

juce::var RemoteApi::live()
{
    auto* l = obj();

    const auto snap = engine.looper().snapshot();
    {
        auto* lo = obj();
        lo->setProperty ("running", snap.running);
        lo->setProperty ("bpm", snap.tempoKnown ? tidy (snap.bpm) : 0.0);
        lo->setProperty ("bank", snap.bank);
        lo->setProperty ("cur", snap.currentTrack);
        lo->setProperty ("beat", snap.beatInBar);
        lo->setProperty ("bar", (double) snap.bar);
        lo->setProperty ("ms", snap.msSinceBeat > 1.0e8 ? -1.0 : std::round (snap.msSinceBeat));

        juce::Array<juce::var> tracks;

        for (const auto& t : snap.track)
        {
            auto* o = obj();
            o->setProperty ("s", (int) t.state);
            o->setProperty ("a", t.hasAudio);
            o->setProperty ("d", t.hasOverdub);
            o->setProperty ("u", t.undone || t.overdubUndone);
            o->setProperty ("l", t.lanes);
            o->setProperty ("sec", tidy (t.seconds));
            o->setProperty ("bars", tidy (t.bars));
            o->setProperty ("pos", tidy ((double) t.position));
            o->setProperty ("pk", tidy ((double) t.peak));
            tracks.add (juce::var (o));
        }

        lo->setProperty ("tracks", tracks);
        l->setProperty ("looper", juce::var (lo));
    }

    // ---- the effects' own meters (a compressor's or gate's turning down, in dB), for the gear faces'
    //      VU needles. Only figures the effects already keep are read: nothing is asked of the audio thread.
    {
        auto& rack = engine.effects();
        juce::Array<juce::var> chains;

        for (int c = 0; c < EffectsRack::numChains; ++c)
        {
            juce::Array<juce::var> slots;
            const int n = (int) rack.chain (c).model().slots.size();

            for (int s = 0; s < n; ++s)
            {
                const auto* f = rack.chain (c).effect (s);
                slots.add (f != nullptr && f->hasMeter() ? juce::var (tidy ((double) f->meterValue())) : juce::var());
            }

            chains.add (slots);
        }

        l->setProperty ("fxm", chains);

        // The Match button (31 Dec 2026): only while a match listens, and for a few seconds after with its outcome.
        if (const auto m = rack.matchNow(); m.chain >= 0)
        {
            auto* mo = obj();
            mo->setProperty ("c", m.chain);
            mo->setProperty ("i", m.slot);
            mo->setProperty ("busy", m.busy ? 1 : 0);
            mo->setProperty ("failed", m.failed ? 1 : 0);
            mo->setProperty ("p", tidy (m.progress));
            mo->setProperty ("text", m.text);
            l->setProperty ("fxMatch", juce::var (mo));
        }

        // Each chain effect's lamp that the sound lights (the source enhancer's Active, 28 Dec 2026): listed only while some
        // chain holds an effect that has one, 1 or 0 for those, null for the rest.
        {
            juce::Array<juce::var> lamps;
            bool any = false;

            for (int c = 0; c < EffectsRack::numChains; ++c)
            {
                juce::Array<juce::var> slots;
                const int n = (int) rack.chain (c).model().slots.size();

                for (int s = 0; s < n; ++s)
                {
                    const auto* f = rack.chain (c).effect (s);
                    const bool has = f != nullptr && f->hasLamp();
                    any = any || has;
                    slots.add (has ? juce::var (f->lampLit() ? 1 : 0) : juce::var());
                }

                lamps.add (slots);
            }

            if (any)
                l->setProperty ("fxl", lamps);
        }
    }

    auto& mixer = engine.mixer();

    if (mixer.isOn())
    {
        auto* mo = obj();
        juce::Array<juce::var> ch, gr, grb, ogr, olim, out, fxp, act, dess;

        for (int c = 0; c < numMixChannels; ++c)
        {
            ch.add (tidy ((double) mixer.takeChannelPeak (c)));
            // How far each channel's compressors hold it down, as the page draws it: 0 or BELOW (Tom, 7 Dec 2026: these went
            // out above zero, so no meter on the page ever moved). "grb" is each compressor's own figure, for its own needle.
            gr.add (tidy (0.0 - (double) mixer.channelCompDb (c)));
            juce::Array<juce::var> own;
            for (int k : { stripComp, stripInsert, stripOpto })
                own.add (tidy (0.0 - (double) mixer.channelBlockDb (c, k)));
            grb.add (own);
            act.add (mixer.channelBlockLamp (c, stripEnhancer) ? 1 : 0);      // the source enhancer's Active lamp (28 Dec 2026)
            dess.add (tidy (0.0 - (double) mixer.channelDeEssDb (c)));            // each channel's de-esser, 0 or below (30 Dec 2026)
        }

        for (int o = 0; o < numMixOutputs; ++o)
        {
            juce::Array<juce::var> pair;
            pair.add (tidy ((double) mixer.takeOutputPeak (o, 0)));
            pair.add (tidy ((double) mixer.takeOutputPeak (o, 1)));
            out.add (pair);

            juce::Array<juce::var> own;
            own.add (tidy (0.0 - (double) mixer.outputBlockDb (o, outComp)));
            own.add (tidy (0.0 - (double) mixer.outputBlockDb (o, outBus)));
            ogr.add (own);
            olim.add (tidy (0.0 - (double) std::abs (mixer.outputLimiterDb (o))));     // each output's limiter, 0 or below (10 Dec 2026)
        }

        for (int f = 0; f < numMixFx; ++f)
            fxp.add (tidy ((double) mixer.takeFxPeak (f)));

        mo->setProperty ("ch", ch);
        mo->setProperty ("gr", gr);
        mo->setProperty ("grb", grb);
        mo->setProperty ("dess", dess);
        mo->setProperty ("lamp", act);
        mo->setProperty ("ogr", ogr);
        mo->setProperty ("olim", olim);
        mo->setProperty ("out", out);
        mo->setProperty ("fx", fxp);

        // A mixer effect's own meter (28 Dec 2026: the steel plate's VU needle, a studio delay's overload lamp): listed
        // only while some slot holds an effect that has one, null for the slots that do not.
        {
            juce::Array<juce::var> fxm;
            bool any = false;

            for (int f = 0; f < numMixFx; ++f)
            {
                float db = 0.0f;
                const bool has = mixer.fxMeterDb (f, db);
                any = any || has;
                fxm.add (has ? juce::var (tidy ((double) db)) : juce::var());
            }

            if (any)
                mo->setProperty ("fxm", fxm);

            // How far each ducked effect slot is turned down right now, in dB (1 Jan 2027): sent only while a slot has a key.
            juce::Array<juce::var> ducks;
            bool ducking = false;
            for (int f = 0; f < numMixFx; ++f)
            {
                ducking = ducking || mixer.setup().fx[(size_t) f].duckKey >= 0;
                ducks.add (tidy ((double) mixer.fxDuckDb (f)));
            }
            if (ducking)
                mo->setProperty ("duck", ducks);
        }

        mo->setProperty ("limit", tidy ((double) mixer.outputLimiterDb (0)));
        mo->setProperty ("guard", mixer.guardTripped());

        // Dynamic EQ (second round, 18 Dec 2026): how far each dynamic bell has moved just now, for the curve's moving line.
        // Only the EQs that have a dynamic band are listed, so a rig with none sends nothing more.
        {
            juce::Array<juce::var> dyn;
            const char* const words[3] { "ch", "out", "fx" };
            const int counts[3] { numMixChannels, numMixOutputs, numMixFx };

            for (int at = 0; at < 3; ++at)
                for (int i = 0; i < counts[at]; ++i)
                {
                    std::array<float, 6> moved {};
                    if (! mixer.eqDynamicDb (at, i, moved))
                        continue;

                    auto* d = obj();
                    juce::Array<juce::var> db;
                    for (const float v : moved)
                        db.add (std::round ((double) v * 10.0) / 10.0);
                    d->setProperty ("w", words[at]);
                    d->setProperty ("i", i);
                    d->setProperty ("db", db);
                    dyn.add (juce::var (d));
                }

            if (! dyn.isEmpty())
                mo->setProperty ("dyn", dyn);
        }

        l->setProperty ("mix", juce::var (mo));
    }

    // ---- the live picture behind the EQ curve (only while a screen is asking for it) ----
    if (mixer.lookingAt() != Mixer::Look::nothing)
    {
        auto* ro = obj();
        ro->setProperty ("where", mixer.lookingAt() == Mixer::Look::channel ? "ch" : "out");
        ro->setProperty ("i", mixer.lookingAtIndex());
        ro->setProperty ("before", mixer.lookingBefore());
        ro->setProperty ("fast", mixer.pictureIsFast());
        ro->setProperty ("lowHz", spectrumLowHz);
        ro->setProperty ("perOctave", spectrumBandsPerOctave);

        // Both pictures, to a tenth of a dB (16 Dec 2026): "db" is the slow one, the filled shape; "quick" the line over it.
        juce::Array<juce::var> db, quick;
        for (const float v : mixer.picture())
            db.add (std::round ((double) v * 10.0) / 10.0);
        for (const float v : mixer.pictureQuick())
            quick.add (std::round ((double) v * 10.0) / 10.0);
        ro->setProperty ("db", db);
        ro->setProperty ("quick", quick);
        l->setProperty ("rta", juce::var (ro));
    }

    // ---- the recorder ----
    {
        auto& rec = mixer.recorder();
        auto* ro = obj();
        const auto room = mixer.recordRoom (Mixer::recordingFolder());
        juce::Array<juce::var> pk;
        pk.add (tidy ((double) mixer.takeRecordPeak (0)));
        pk.add (tidy ((double) mixer.takeRecordPeak (1)));
        ro->setProperty ("on", rec.isRecording());
        ro->setProperty ("sec", std::round (rec.seconds()));
        ro->setProperty ("lost", (double) rec.lostSamples());
        ro->setProperty ("files", rec.fileNames().size());
        ro->setProperty ("folder", rec.folder().getFileName());        // its name only: never a path from the disk
        ro->setProperty ("free", tidy (room.freeGb));
        ro->setProperty ("hours", tidy (room.hours));
        ro->setProperty ("pk", pk);
        // The master chain's meters (each block's own figure: a compressor's or limiter's reduction, the inflator's lift, in dB)
        // and the loudness of the recording mix, LUFS: [Momentary, Short-term, Integrated], -100 = nothing yet (28 Dec 2026).
        {
            juce::Array<juce::var> gr, lufs;
            for (int k = 0; k < numRecBlocks; ++k)
            {
                const auto* e = mixer.recordEffect (k);
                gr.add (e != nullptr && e->hasMeter() ? tidy ((double) e->meterValue()) : 0.0);
            }
            const auto loud = mixer.recordLoudness();
            lufs.add (tidy ((double) loud.momentary)); lufs.add (tidy ((double) loud.shortTerm)); lufs.add (tidy ((double) loud.integrated));
            ro->setProperty ("gr", gr);
            ro->setProperty ("lufs", lufs);
            // Its VU, each side in dB against full scale (the page reads 0 VU at -18 dB), and whether a screen is watching it.
            juce::Array<juce::var> vu;
            vu.add (tidy ((double) mixer.recordVu (0)));
            vu.add (tidy ((double) mixer.recordVu (1)));
            ro->setProperty ("vu", vu);
        }
        ro->setProperty ("note", mixer.recordNote());
        l->setProperty ("rec", juce::var (ro));
    }

    // ---- the virtual soundcheck, and a copy to USB ----
    {
        auto& sc = engine.soundcheck();
        auto& deck = engine.soundcheckDeck();
        auto* co = obj();
        co->setProperty ("on", sc.isPlaying());
        co->setProperty ("name", deck.isPaused() ? deck.name() : sc.name());
        co->setProperty ("pos", std::round (deck.isPaused() ? deck.positionSeconds() : sc.positionSeconds()));
        co->setProperty ("len", std::round (deck.isPaused() ? deck.lengthSeconds() : sc.lengthSeconds()));
        co->setProperty ("missed", sc.missedBlocks());
        co->setProperty ("loops", engine.loopReplay().isArmed() ? engine.loopReplay().statusLine() : juce::String());
        // The soundcheck controls: paused, Repeat, the songs of the recording and the one it is in.
        co->setProperty ("paused", deck.isPaused());
        co->setProperty ("repeat", deck.isRepeating());
        co->setProperty ("said", deck.lastWords());

        if (sc.isPlaying() || deck.isPaused())
        {
            juce::Array<juce::var> songs;

            int n = 0;

            for (const auto& m : deck.markers())
            {
                // t: where the song was opened; b: where it starts (moved or not); hi: the latest its start may be.
                double lo = 0.0, hi = 0.0;
                deck.startLimits (n, lo, hi);
                auto* mo = obj();
                mo->setProperty ("t", std::round (m.seconds));
                mo->setProperty ("b", tidy (deck.startOf (n)));
                mo->setProperty ("lo", tidy (lo));
                mo->setProperty ("hi", tidy (hi));
                mo->setProperty ("song", m.song);
                songs.add (juce::var (mo));
                ++n;
            }

            co->setProperty ("songs", songs);
            co->setProperty ("at", deck.currentMarker());
        }

        co->setProperty ("listen", deck.isListening() && (sc.isPlaying() || deck.isPaused()));     // the listening cursor: no loops

        // Loop blocks (docs/recording.md, "Loop blocks"): the loops and overdubs noted for this recording, and what goes round.
        if (sc.isPlaying() || deck.isPaused())
        {
            juce::Array<juce::var> blocks;
            const auto& under = engine.loopBlocksUnder();
            const auto now = mixer.setup();

            for (const auto& b : engine.loopBlockList())
            {
                // Named by the channels it was played on ("Bass" for one played through the bass chain).
                juce::StringArray names;
                const auto sockets = engine.loopBlockSockets (b);

                if (b.bass)
                    names.add ("Bass");
                else
                    for (int s = 0; s < 32; ++s)
                        if ((sockets & (1u << s)) != 0)
                        {
                            const int ch = PreampControl::channelFor (now, s);
                            names.addIfNotAlreadyThere (ch >= 0 ? mixer.channelName (ch) : inputs::label (s));
                        }

                auto* bo = obj();
                bo->setProperty ("id", b.id);
                bo->setProperty ("tr", b.track + 1);
                bo->setProperty ("layer", b.layer);
                bo->setProperty ("bass", b.bass);
                bo->setProperty ("t", tidy ((double) b.from / b.rate));
                bo->setProperty ("len", tidy ((double) b.length / b.rate));
                bo->setProperty ("a", std::round ((double) b.anchor / b.rate * 1000.0) / 1000.0);       // where the loop starts (its turns are counted from here)
                if (b.bar > 0)
                    bo->setProperty ("bar", std::round ((double) b.bar / b.rate * 1000.0) / 1000.0);   // one bar of the song, in seconds
                bo->setProperty ("name", names.joinIntoString (" + "));
                bo->setProperty ("under", std::find (under.begin(), under.end(), b.id) != under.end());
                blocks.add (juce::var (bo));
            }

            co->setProperty ("blocks", blocks);

            if (auto& lb = engine.loopBlocks(); lb.isPlaying())
            {
                const double rate = juce::jmax (1.0, engine.sampleRate());
                auto* go = obj();
                go->setProperty ("id", engine.loopBlockTapped());
                go->setProperty ("from", std::round ((double) lb.sectionFrom() / rate * 1000.0) / 1000.0);
                go->setProperty ("len", std::round ((double) lb.sectionLength() / rate * 1000.0) / 1000.0);
                go->setProperty ("pos", tidy (lb.positionSeconds()));
                go->setProperty ("turns", engine.loopSectionTurns());
                go->setProperty ("said", engine.loopBlockWords());
                co->setProperty ("round", juce::var (go));
            }
        }
        {
            // Fader and send moves remembered between passes of a remix (docs/recording.md).
            const auto& moves = engine.mixMoves();
            auto* mo = new juce::DynamicObject();
            mo->setProperty ("n", moves.count());
            mo->setProperty ("on", moves.isOn());
            mo->setProperty ("undo", moves.canUndo() ? moves.lastPassCount() : -1);
            co->setProperty ("moves", juce::var (mo));
        }
        co->setProperty ("rec", engine.soundcheckRecordingOf().isNotEmpty());
        co->setProperty ("made", engine.soundcheckRecordingMade());      // a new recording waiting for Keep or Discard
        // Studio: the recording mix on OUT 1 and 2 at its own level (never saved).
        auto* so = obj();
        so->setProperty ("on", mixer.studio());
        so->setProperty ("db", tidy (mixer.studioDb()));
        l->setProperty ("studio", juce::var (so));
        l->setProperty ("check", juce::var (co));

        // The Tune vocal page (docs/vocal-tune.md): only while a vocal is open.
        if (auto& vt = engine.vocalTune(); vt.isOpen())
        {
            auto* to = obj();
            to->setProperty ("p", vt.isPlaying());
            to->setProperty ("pos", tidy (vt.positionSeconds()));
            to->setProperty ("orig", vt.isOriginal());
            to->setProperty ("la", tidy (vt.loopFrom()));
            to->setProperty ("lb", tidy (vt.loopTo()));
            to->setProperty ("lvl", tidy ((double) vt.level()));
            to->setProperty ("prog", tidy ((double) vt.progress()));
            l->setProperty ("tune", juce::var (to));
        }

        // The master player: where it is, its section, and a master being written.
        auto& mp = engine.masterPlayer();
        auto* mo = obj();
        mo->setProperty ("on", mp.isOpen());

        if (mp.isOpen())
        {
            mo->setProperty ("name", mp.name());
            mo->setProperty ("pos", tidy (mp.positionSeconds()));
            mo->setProperty ("len", tidy (mp.lengthSeconds()));
            mo->setProperty ("play", mp.isPlaying());
            mo->setProperty ("a", tidy (mp.sectionStart()));
            mo->setProperty ("b", tidy (mp.sectionEnd()));
            mo->setProperty ("loop", mp.isLooping());
            mo->setProperty ("rec", mp.isMastering());
            mo->setProperty ("done", tidy (mp.masterDone()));
            mo->setProperty ("peaks", mp.peaksReady());
            mo->setProperty ("missed", mp.missedBlocks());
        }

        mo->setProperty ("said", mp.lastWords());
        mo->setProperty ("file", mp.lastMaster() != juce::File() ? mp.lastMaster().getFileName() : juce::String());
        l->setProperty ("master", juce::var (mo));

        const auto p = engine.recordings().progress();
        auto* po = obj();
        po->setProperty ("on", p.running);
        po->setProperty ("done", tidy (p.done));
        po->setProperty ("now", p.now);
        po->setProperty ("result", p.result);
        po->setProperty ("failed", p.failed);
        l->setProperty ("copy", juce::var (po));

        // The client copy being made (29 Dec 2026, docs/recording.md "The client copy").
        const auto cp = engine.clientCopy().progress();
        auto* cco = obj();
        cco->setProperty ("on", cp.running);
        cco->setProperty ("done", tidy (cp.done));
        cco->setProperty ("now", cp.now);
        cco->setProperty ("result", cp.result);
        cco->setProperty ("file", cp.file);
        cco->setProperty ("failed", cp.failed);
        l->setProperty ("client", juce::var (cco));
    }

    // ---- the break music, and the knob that works it and the venue presets ----
    {
        auto& music = engine.breakMusic();
        auto* bo = obj();
        bo->setProperty ("playing", music.isPlaying());
        bo->setProperty ("up", music.isUp());
        bo->setProperty ("fade", tidy ((double) music.fadeNow()));
        bo->setProperty ("pos", std::round (music.positionSeconds()));
        bo->setProperty ("len", std::round (music.lengthSeconds()));
        bo->setProperty ("mix", music.mixName());
        bo->setProperty ("level", tidy ((double) music.levelDb()));
        bo->setProperty ("line", music.statusLine());
        bo->setProperty ("knobOnBreak", engine.venueKnob().onBreakMusic());
        bo->setProperty ("knob", engine.venueKnob().screen (juce::Time::getMillisecondCounterHiRes()));
        l->setProperty ("breakMusic", juce::var (bo));

        auto* bt = obj();
        bt->setProperty ("on", engine.bluetooth().isOn());
        bt->setProperty ("peak", tidy ((double) engine.bluetooth().takePeak()));
        l->setProperty ("bt", juce::var (bt));

        // The page turner: how it stands just now (docs/page-turner.md).
        auto* pg = obj();
        pg->setProperty ("line", pages != nullptr ? pages->statusLine() : juce::String ("Off"));
        pg->setProperty ("board", pages != nullptr && pages->usesOwnBoard() && pages->boardAnswering());
        pg->setProperty ("mode", pages != nullptr && pages->boardAnswering() ? pagemsg::modeOfStatus (pages->boardStatus()) : 0);
        pg->setProperty ("tablet", pages != nullptr && pages->songsGoToTablet());
        pg->setProperty ("last", pages != nullptr ? pages->lastResult() : juce::String());
        l->setProperty ("pages", juce::var (pg));
        l->setProperty ("book", bookLive());                // the songbook: the open song, the auto scroll's clock, pages turned by foot
        l->setProperty ("exp", expressionJson (true));      // the expression pedal: Learn's progress, where it stands

        auto& tuner = engine.tuner();
        const auto r = tuner.reading();
        auto* to = obj();
        to->setProperty ("on", tuner.isOn());
        to->setProperty ("heard", r.heard);
        to->setProperty ("name", r.name);
        to->setProperty ("cents", tidy (r.cents));
        to->setProperty ("hz", tidy (r.hz));
        to->setProperty ("socket", r.socket);
        to->setProperty ("strobing", r.strobing);
        to->setProperty ("strength", tidy ((double) r.strength));
        to->setProperty ("whole", r.whole);                 // the cents to show: whole, steadied
        to->setProperty ("inTune", r.inTune);
        to->setProperty ("rate", std::round (r.rate * 10000.0) / 10000.0);     // how fast the strobe's coarse row moves, periods a second
        l->setProperty ("tuner", juce::var (to));
    }

    // ---- the foot switches (the board's screen lights the switch a foot is on, and a switch page shows the one stepped on) ----
    {
        auto* fo = obj();
        juce::Array<juce::var> down, presses;
        const auto seen = pedalInput.seen();

        for (int sw = 0; sw < numPedalSwitches; ++sw)
        {
            if (seen[(size_t) sw].down)
                down.add (sw);
            presses.add (seen[(size_t) sw].presses);
        }

        fo->setProperty ("d", down);
        fo->setProperty ("p", presses);
        fo->setProperty ("pick", pedalInput.pickingSwitches());
        l->setProperty ("feet", juce::var (fo));
    }

    // ---- hold an effect switch: the board's screen opens that effect's page (EffectsRack::openAsk; docs/remote.md) ----
    {
        const auto ask = engine.effects().openAsk();
        auto* oo = obj();
        int slot = ask.slot;

        if (ask.chain >= 0 && ask.chain < EffectsRack::numChains)
        {
            const auto& slots = engine.effects().chain (ask.chain).model().slots;

            if (slot == EffectsRack::openTheAmp)
            {
                slot = -1;
                for (int k = 0; k < (int) slots.size() && slot < 0; ++k)
                    if (slots[(size_t) k].type == "amp")
                        slot = k;
            }

            if (slot >= (int) slots.size())
                slot = -1;
        }

        oo->setProperty ("n", ask.count);
        oo->setProperty ("c", juce::jmax (0, ask.chain));
        oo->setProperty ("i", slot);
        l->setProperty ("fxo", juce::var (oo));
        l->setProperty ("tap", tidy (engine.effects().tappedTempo()));
        l->setProperty ("bass", engine.effects().bassPlaying() ? 1 : 0);     // the BASS switch: 1 while the bass plays     // the tapped tempo while no loop has set one (0 = none): the top bar and the Tap pad show it
    }

    // ---- the board's Adjust knob (ENC 6): running counts, which the board's screen (?board) follows ----
    {
        auto* ao = obj();
        ao->setProperty ("t", adjustClicks);
        ao->setProperty ("p", adjustPushes);
        ao->setProperty ("kn", knobCount);         // the other knobs: how many things they have done, and the last in words
        ao->setProperty ("kt", knobText);
        ao->setProperty ("s", adjustSession);       // a new number each time the app starts, so the page never follows a count that started again
        l->setProperty ("adj", juce::var (ao));
    }

    const auto drops = engine.dropoutStats();
    l->setProperty ("load", tidy (drops.peakLoad));
    l->setProperty ("late", drops.lateCallbacks);
    l->setProperty ("open", engine.isOpen());

    // The clock on every screen and the health warning's chip (4 Dec 2026, docs/health-warning.md).
    {
        const auto now = juce::Time::currentTimeMillis();
        l->setProperty ("inMute", engine.mixer().isOn() && engine.mixer().inputsMuted());     // the INPUTS MUTED chip on every screen
        l->setProperty ("fohMute", engine.mixer().isOn() && engine.mixer().fohMuted());       // the FOH MUTED chip on every screen (10 Dec 2026)
        l->setProperty ("hear", engine.mixer().isOn() && engine.mixer().recordingHeard());   // the REC MIX ON MAIN chip on every screen (28 Dec 2026): Hear left on
        l->setProperty ("howl", engine.mixer().guardTripped());      // the MIXER SILENCED chip on every screen (8 Dec 2026): a tap is Reset
        l->setProperty ("clk", rigclock::text (rigclock::minutesNow (now)));
        l->setProperty ("clkShift", rigclock::shiftMinutes());
        const auto w = healthLog != nullptr ? healthLog->warning (now) : HealthLog::Warning();
        auto* wo = obj();
        wo->setProperty ("lv", w.level);
        wo->setProperty ("label", w.label);
        wo->setProperty ("text", w.text);
        l->setProperty ("warn", juce::var (wo));
    }

    // ---- how bright the board's screens are (5 Dec 2026, docs/brightness.md). "page" is how far the board's own page
    //      darkens itself; a tablet or phone never does (it has its own brightness). ----
    if (bright != nullptr)
    {
        const auto b = bright->settings();
        const auto out = bright->output();
        auto* d = obj();
        d->setProperty ("mode", Brightness::modeWord (b.mode));
        d->setProperty ("main", b.main[(size_t) b.mode]);
        d->setProperty ("sw", b.switches[(size_t) b.mode]);
        d->setProperty ("page", out.pagePercent);
        d->setProperty ("awake", bright->isAwake());
        d->setProperty ("mainHow", Brightness::mainHowWord (b.mainHow));
        d->setProperty ("swHow", Brightness::switchHowWord (b.switchHow));
        d->setProperty ("wake", b.wake);
        d->setProperty ("wakeSec", b.wakeSeconds);
        d->setProperty ("note", bright->note());
        // Night by the clock and Saver by the power sense wire (5 Dec 2026).
        d->setProperty ("auto", Brightness::nightByWord (b.nightBy));
        d->setProperty ("nightAt", b.nightMinutes);
        d->setProperty ("nightText", bright->nightText());
        d->setProperty ("saverAuto", b.saverByWire);
        d->setProperty ("power", bright->powerNow() == power::onMains ? "mains" : bright->powerNow() == power::onBank ? "bank" : "");
        l->setProperty ("dim", juce::var (d));

        // The battery (25 Dec 2026, PowerSense.h): only while the controller says there is one. pc = about how full,
        // v = volts, lv = 0 fine, 1 low, 2 very low. The BAT chip on every screen.
        if (const int mv = bright->batteryMillivolts(); mv > 0)
        {
            const int pc = power::batteryPercent (mv);
            auto* bt = obj();
            bt->setProperty ("pc", pc);
            bt->setProperty ("v", juce::String (mv / 1000.0, 1));
            bt->setProperty ("lv", pc <= power::batteryVeryLowPercent ? 2 : pc <= power::batteryLowPercent ? 1 : 0);
            l->setProperty ("bat", juce::var (bt));
        }
    }

    // ---- the safety net's copy, and the health list (the Rig screen) ----
    {
        const auto p = engine.backup().progress();
        auto* bo = obj();
        bo->setProperty ("on", p.running);
        bo->setProperty ("done", tidy (p.done));
        bo->setProperty ("now", p.now);
        bo->setProperty ("result", p.result);
        bo->setProperty ("failed", p.failed);
        l->setProperty ("backup", juce::var (bo));

        juce::Array<juce::var> list;
        const auto all = health::lines (healthInputs());

        for (const auto& h : all)
        {
            auto* o = obj();
            o->setProperty ("id", h.id);
            o->setProperty ("level", (int) h.level);
            o->setProperty ("label", h.label);
            o->setProperty ("text", h.text);
            list.add (juce::var (o));
        }

        l->setProperty ("health", list);
        l->setProperty ("worst", (int) health::worst (all));

        // The start-up check's meters (3 Dec 2026): each socket in use, its level now and the loudest since the start or Check again.
        juce::Array<juce::var> ins;

        for (const auto& k : socketsInUse())
        {
            auto* o = obj();
            o->setProperty ("s", k.socket + 1);
            o->setProperty ("n", k.name);
            o->setProperty ("pk", tidy ((double) engine.takeRemoteInputPeak (k.socket)));
            o->setProperty ("h", tidy ((double) k.held));
            o->setProperty ("heard", k.held >= health::heardLevel);
            o->setProperty ("hot", k.held >= health::hotLevel);
            o->setProperty ("c", engine.inputClips (k.socket));     // blocks at full scale since the start: the clip lamp beside Gain
            ins.add (juce::var (o));
        }

        l->setProperty ("ins", ins);
        l->setProperty ("start", (double) startedAt);
        l->setProperty ("bye", bye->on.load());         // shutting down: every screen shows the switch-off page
        {
            const juce::ScopedLock bl (bye->lock);
            if (bye->failed.isNotEmpty())
                l->setProperty ("byeFailed", bye->failed);
        }

        // Crash recovery (docs/crash-recovery.md): "back" true when this start followed a crash a short while ago
        // (the board's screen then leaves the start-up check closed and says what came back instead).
        auto* ro = obj();
        ro->setProperty ("back", recover != nullptr && recover->cameBack());
        ro->setProperty ("text", recover != nullptr ? recover->comeBackText() : juce::String());
        ro->setProperty ("keep", recover != nullptr && recover->keepsLoops());
        ro->setProperty ("kept", recover != nullptr ? recover->loopsOnDisk() : 0);
        ro->setProperty ("can", recover != nullptr);
        ro->setProperty ("done", recover == nullptr || recover->settled());
        l->setProperty ("recover", juce::var (ro));

        // The one 48 V question (12 Dec 2026, src/PreampControl.h): only there while sockets wait for Continue.
        if (! engine.preamps().pendingPhantom().empty())
            l->setProperty ("ask48", ask48());

        // The spare drive (docs/spare-drive.md): only there once one is set up on this computer. The rig decides every word.
        if (spare != nullptr)
            if (const auto sp = spare->status (juce::Time::currentTimeMillis()); sp.is != SpareDrive::Is::notSetUp)
            {
                static const char* names[] = { "off", "ready", "good", "copying", "unfinished", "missing", "onSpare", "onBadSpare" };
                auto* so = obj();
                so->setProperty ("is", names[(int) sp.is]);
                so->setProperty ("text", sp.text);
                so->setProperty ("can", sp.canMark);
                so->setProperty ("trouble", spare->trouble());
                so->setProperty ("remind", sp.remind);
                l->setProperty ("spare", juce::var (so));
            }
    }

    l->setProperty ("bring", boardCheckJson());     // the board check: a few numbers when its page is shut, every line while it is open

    if (switchTile != nullptr)
        l->setProperty ("tiles", liveTiles());

    return juce::var (l);
}

//==============================================================================
// The footswitch screens on the page (Tom, 26 Dec 2026; docs/remote.md, "The board look"): the tiles the controller is sent,
// as pictures. Only a changed tile is drawn again, so a steady board costs a comparison per switch.
juce::var RemoteApi::liveTiles()
{
    juce::Array<juce::var> words;

    for (int sw = 0; sw < numPedalSwitches; ++sw)
    {
        const auto* t = switchTile (sw);

        if (t == nullptr)
        {
            words.add ("");
            continue;
        }

        if (tileCount[(size_t) sw] == 0 || ! tile::sameTile (*t, tileSeen[(size_t) sw]))
        {
            std::array<juce::MemoryBlock, 2> made;

            for (int half = 0; half < (t->flashCentis > 0 ? 2 : 1); ++half)
            {
                juce::MemoryOutputStream out (made[(size_t) half], false);
                juce::PNGImageFormat().writeImageToStream (SwitchScreens::picture (*t, half == 1), out);
            }

            const std::lock_guard<std::mutex> lock (tileLock);
            tileSeen[(size_t) sw] = *t;
            tilePngs[(size_t) sw] = std::move (made);
            ++tileCount[(size_t) sw];
        }

        words.add (tileRun + "." + juce::String (tileCount[(size_t) sw]) + (t->flashCentis > 0 ? "~" + juce::String ((int) t->flashCentis) : juce::String()));
    }

    return juce::var (words);
}

bool RemoteApi::tilePicture (int sw, bool flashHalf, juce::MemoryBlock& png) const
{
    if (sw < 0 || sw >= numPedalSwitches)
        return false;

    const std::lock_guard<std::mutex> lock (tileLock);
    const auto& pair = tilePngs[(size_t) sw];
    const auto& pick = flashHalf && pair[1].getSize() > 0 ? pair[1] : pair[0];

    if (pick.getSize() == 0)
        return false;

    png = pick;
    return true;
}

//==============================================================================
// The board check (BoardCheck.h; docs/bench-test.md, "The board check"). The rig decides every state and word.
juce::var RemoteApi::boardCheckJson()
{
    auto* o = obj();
    o->setProperty ("can", bring != nullptr);

    if (bring == nullptr)
        return juce::var (o);

    const bool on = bring->isOn();
    const auto all = bring->lines();
    o->setProperty ("on", on);
    o->setProperty ("stage", bring->stageNow());

    // Each stage's score, for the door on the Rig screen and the stage buttons.
    juce::Array<juce::var> stages;
    int pass = 0, fail = 0, look = 0;

    for (int s = 0; s < BoardCheck::numStages; ++s)
    {
        BoardCheck::Sum sum;

        for (const auto& l : all)
            if (l.stage == s)
            {
                ++sum.of;
                sum.pass += l.state == BoardCheck::State::pass ? 1 : 0;
                sum.fail += l.state == BoardCheck::State::fail ? 1 : 0;
                sum.look += l.state == BoardCheck::State::look ? 1 : 0;
            }

        auto* so = obj();
        so->setProperty ("name", BoardCheck::stageName (s));
        so->setProperty ("pass", sum.pass);
        so->setProperty ("fail", sum.fail);
        so->setProperty ("look", sum.look);
        so->setProperty ("of", sum.of);
        stages.add (juce::var (so));
        pass += sum.pass;
        fail += sum.fail;
        look += sum.look;
    }

    o->setProperty ("stages", stages);
    o->setProperty ("pass", pass);
    o->setProperty ("fail", fail);
    o->setProperty ("look", look);
    o->setProperty ("of", (int) all.size());

    if (! on)
        return juce::var (o);

    const auto target = bring->target();
    o->setProperty ("aim", target.index);
    o->setProperty ("phase", target.phase);
    o->setProperty ("now", bring->doNow());
    o->setProperty ("hint", bring->hint (target.stage));
    o->setProperty ("guide", juce::String (BoardCheck::guideUrl));

    juce::Array<juce::var> lines;

    for (const auto& l : all)
    {
        if (l.stage != target.stage)
            continue;

        auto* lo = obj();
        lo->setProperty ("id", l.id);
        lo->setProperty ("i", l.index);
        lo->setProperty ("label", l.label);
        lo->setProperty ("st", (int) l.state);
        lo->setProperty ("text", l.text);
        lo->setProperty ("fix", l.fix);
        lo->setProperty ("step", l.step);
        lo->setProperty ("link", l.link);
        lo->setProperty ("seen", l.seen);
        lines.add (juce::var (lo));
    }

    o->setProperty ("lines", lines);
    return juce::var (o);
}

juce::String RemoteApi::doBoardCheck (const juce::String& op, const juce::var& c, juce::var& answer)
{
    if (bring == nullptr)
        return "The board check is not running in this window.";

    const int stage = (int) c.getProperty ("stage", -1);
    const int index = (int) c.getProperty ("i", -1);

    if (op == "bring.on")
    {
        if (stage < 0 || stage >= BoardCheck::numStages)
            return "There is no such stage.";

        bring->keepOn (stage);      // asked again every second; the board's controls come back by themselves when it stops
        return {};
    }

    if (op == "bring.off")
    {
        bring->stop();
        return {};
    }

    if (op == "bring.aim")
    {
        bring->aim (stage, index);
        return {};
    }

    if (op == "bring.volts")
        return bring->setVolts (c.getProperty ("id", {}).toString(), (double) c.getProperty ("v", -1.0));

    if (op == "bring.screen")
    {
        const int seen = (int) c.getProperty ("seen", -1);

        if (index < 0 || index >= tile::maxScreens || seen < 0 || seen >= BoardCheck::numSeen)
            return "There is no such screen, or no such answer.";

        bring->markScreen (index, seen);
        return {};
    }

    if (op == "bring.screens")
    {
        bring->markAllScreensGood();
        answer = "Every screen is marked as showing its own number.";
        return {};
    }

    if (op == "bring.fail")
    {
        if (stage != BoardCheck::stageSwitches && stage != BoardCheck::stageKnobs)
            return "Only a switch or a knob can be marked as not working.";

        bring->giveUp (stage, index);
        return {};
    }

    if (op == "bring.reset")
    {
        bring->reset (stage);
        answer = stage < 0 ? juce::String ("The whole board check starts again.") : BoardCheck::stageName (stage) + " starts again.";
        return {};
    }

    if (op == "bring.report")
    {
        answer = bring->reportText();
        return {};
    }

    return "unknown";
}

//==============================================================================
juce::String RemoteApi::doSongs (const juce::String& op, const juce::var& c, juce::var& answer)
{
    if (op == "song.load")
    {
        const int index = (int) c.getProperty ("index", -1);
        if (index < 0 || index >= book.numEntries())
            return "That song is not in the list any more.";
        book.choose (index, "the remote screen");
        return {};
    }

    if (op == "song.waiting")       // the song waiting for the loops to end: "now" loads it at once, "cancel" forgets it
    {
        const auto what = c.getProperty ("do", {}).toString();
        if (book.waitingIndex() < 0)
            return "No song is waiting.";
        if (what == "now")          book.loadWaitingNow();
        else if (what == "cancel")  book.cancelWaiting();
        else                        return "Say now or cancel.";
        return {};
    }

    if (op == "song.program")
    {
        const int program = (int) c.getProperty ("program", 0);
        if (program < 1 || program > 128)
            return "A program number is 1 to 128.";
        book.programChange (program, "the remote screen");
        return {};
    }

    if (op == "song.keep")          { answer = book.keepForCurrent(); return {}; }
    if (op == "song.again")         { book.applySounds ("the remote screen asked"); return {}; }

    if (op == "song.looper")        // the looper on or off for the loaded song (docs/songs.md, "Looper off")
    {
        if (! c.hasProperty ("on"))
            return "Say on or off.";
        answer = book.setLooperOff (! (bool) c.getProperty ("on", true));
        return {};
    }

    if (op == "song.new")
        return book.addEntry (c.getProperty ("name", {}).toString(), (int) c.getProperty ("program", 0));

    if (op == "layout.of")
    {
        const int index = (int) c.getProperty ("index", -1);
        if (index < 0 || index >= book.numEntries())
            return "That song is not in the list any more.";
        answer = layout::toJson (book.layoutOf (index));
        return {};
    }

    if (op == "layout.try" || op == "layout.save" || op == "layout.saveAs" || op == "layout.check")
    {
        auto song = book.song();
        const auto wanted = c.getProperty ("layout", {});

        if (const auto error = layout::fromJson (wanted, song); error.isNotEmpty())
            return error;

        // The looper's safety check: no change may add a way to leave the looper stuck (LooperLayout.h, dangers).
        const layout::Taken taken { engine.effects().switchesTakenIn (0), engine.effects().switchesTakenIn (1) };
        const auto fresh = layout::newDangers (book.song(), taken, song, taken);

        if (op == "layout.check")
        {
            juce::Array<juce::var> all, added;
            for (const auto& d : layout::dangers (song, taken))     all.add (d.words);
            for (const auto& d : fresh)                             added.add (d.words);
            auto* o = obj();
            o->setProperty ("dangers", all);
            o->setProperty ("fresh", added);
            answer = juce::var (o);
            return {};
        }

        if (! fresh.empty())
            return layout::refusal (fresh);

        const double tempo = (double) wanted.getProperty ("tempo", 0.0);
        const bool withTempo = (bool) c.getProperty ("withTempo", false) && tempo >= 30.0 && tempo <= 300.0;

        if (withTempo)
        {
            song.savedBpm = tempo;
            song.tempoGuide = true;
        }

        if (op == "layout.try")     { book.tryLayout (song); return {}; }
        const auto error = op == "layout.save" ? book.saveLayout (song, withTempo)
                                               : book.addEntryWithLayout (c.getProperty ("name", {}).toString(), (int) c.getProperty ("program", 0), song, withTempo);
        if (error.isEmpty())
            answer = book.lastNote();

        return error;
    }

    if (op == "layout.forget")
    {
        // Only trying a layout (nothing of its own in the file): dropping the try is the whole job, and not an error.
        const bool onlyTrying = book.layoutIsTried() && book.currentEntry().sounds.layoutLines.isEmpty();
        const auto result = book.forgetLayout();
        answer = onlyTrying ? juce::String ("The looper is back on the song's saved layout.") : book.lastNote();
        return onlyTrying ? juce::String() : result;
    }

    return "unknown";
}

juce::String RemoteApi::doEffects (const juce::String& op, const juce::var& c, juce::var& answer)
{
    auto& rack = engine.effects();

    if (op == "fx.enabled")
    {
        rack.setEnabled ((bool) c.getProperty ("on", false));
        rack.markChanged();
        return {};
    }

    // ---- the switch rows (the Switches page): set as a whole, live at once; kept in the song only on Save ----
    if (op == "fx.switches")
    {
        const auto* list = c.getProperty ("rows", {}).getArray();

        if (list == nullptr || list->size() > EffectsRack::numPedalAssigns)
            return "Send up to " + juce::String (EffectsRack::numPedalAssigns) + " switch rows.";

        std::vector<EffectsRack::PedalAssign> rows;

        for (const auto& r : *list)
        {
            EffectsRack::PedalAssign a { (int) r.getProperty ("sw", -1), (int) r.getProperty ("chain", 0), (int) r.getProperty ("action", 0),
                                         (int) r.getProperty ("bank", 0) == EffectsRack::bankOwn ? EffectsRack::bankOwn : 0 };

            if (a.sw < 0)
                continue;
            if (a.sw >= numPedalSwitches)
                return "There is no switch with that number.";
            if (a.chain < 0 || a.chain >= EffectsRack::numChains)
                return "There is no chain with that number.";

            if (a.action == EffectsRack::actionFree && a.bank != EffectsRack::bankOwn)
                return "Free is only for Bank 2.";

            const bool known = (a.action >= 0 && a.action <= 9) || a.action == EffectsRack::actionPedalToe || a.action == EffectsRack::actionFree
                            || a.action == EffectsRack::actionNextDrive || a.action == EffectsRack::actionPreviousDrive || a.action == EffectsRack::actionPreviousAmp
                            || a.action == EffectsRack::actionAmpVibrato
                            || (EffectsRack::isSlotAction (a.action) && a.action - 10 < (int) rack.chain (a.chain).model().slots.size());
            if (! known)
                return "A switch cannot do that (action " + juce::String (a.action) + ").";

            rows.push_back (a);
        }

        // The looper's safety check: an effect job that takes away the looper's only way out of something is refused.
        // Bank by bank (28 Dec 2026): the bank switch given an effect job in Bank 2 only is a way into Bank 2 with none back.
        const layout::Taken takenBefore { rack.switchesTakenIn (0), rack.switchesTakenIn (1) };
        layout::Taken takenAfter { EffectsRack::switchesTakenBy (rows, 0), EffectsRack::switchesTakenBy (rows, 1) };
        if (rack.bassTakesSwitch())
        {
            takenAfter.bank1 |= 1u << (unsigned) bass::bassSwitch;
            takenAfter.bank2 |= 1u << (unsigned) bass::bassSwitch;
        }
        if (! book.looperIsOff())
            if (const auto fresh = layout::newDangers (book.song(), takenBefore, book.song(), takenAfter); ! fresh.empty())
                return layout::refusal (fresh);

        for (int i = 0; i < EffectsRack::numPedalAssigns; ++i)
            rack.setPedalAssign (i, i < (int) rows.size() ? rows[(size_t) i] : EffectsRack::PedalAssign {});

        rack.markChanged();
        return {};
    }

    // ---- the BASS switch (BassSwitch.h) ----
    if (op == "fx.bass")            // the screen's own BASS button: the same as a foot on SW 7
    {
        if (! rack.bassSetup().on)
            return "The BASS switch is off. Turn it on first.";
        if (rack.bassRoles().bass < 0)
            return "No bass chain: name a chain Bass, or put the Bass9 copy in one.";
        rack.setBassPlaying (c.hasProperty ("on") ? (bool) c.getProperty ("on", false) : ! rack.bassPlaying());
        return {};
    }

    if (op == "fx.bassSetup")       // keys: on (true/false), chain (-2 found by itself, 0 to 3), blend (-2, -1 none, 0 to 3)
    {
        auto setup = rack.bassSetup();
        if (c.hasProperty ("on"))       setup.on = (bool) c.getProperty ("on", true);
        if (c.hasProperty ("chain"))    { const int v = (int) c.getProperty ("chain", -2); if (v != bass::automatic && (v < 0 || v >= EffectsRack::numChains)) return "There is no chain with that number."; setup.bassChain = v; }
        if (c.hasProperty ("blend"))    { const int v = (int) c.getProperty ("blend", -2); if (v != bass::automatic && (v < -1 || v >= EffectsRack::numChains)) return "There is no chain with that number."; setup.blendChain = v; }
        rack.setBassSetup (setup);
        return {};
    }

    if (op == "fx.keepSwitches")    { answer = book.keepSwitches ((bool) c.getProperty ("asDefault", false)); return {}; }
    if (op == "fx.forgetSwitches")  { answer = book.forgetSwitches(); return {}; }

    const int chain = (int) c.getProperty ("chain", -1);

    if (chain < 0 || chain >= EffectsRack::numChains)
        return "There is no chain with that number.";

    // ---- stacking a preset on a chain, or swapping one of its presets (the Drive page) ----
    if (op == "fx.stack" || op == "fx.swap")
    {
        listsRead = false;      // a preset saved a moment ago must be found
        readLists();
        const auto name = c.getProperty ("name", {}).toString();
        const auto edit = op == "fx.stack" ? stackPreset (rack.chain (chain).model(), rack.baseline (chain), rack.recipe (chain), name, cachedLoader())
                                           : swapPreset (rack.chain (chain).model(), rack.baseline (chain), rack.recipe (chain), (int) c.getProperty ("part", -1), name, cachedLoader(), true);
        if (! edit.ok)
            return edit.note;

        rack.chain (chain).setModelGently (edit.model);
        rack.setBaseline (chain, edit.baseline);
        rack.setRecipe (chain, edit.recipe);
        rack.markChanged();
        answer = edit.note;
        rack.panelNote = "Phone: " + edit.note;      // so the report says which drive went in
        return {};
    }

    if (op == "fx.chainOn")
    {
        auto r = rack.routing (chain);
        r.on = (bool) c.getProperty ("on", false);
        rack.setRouting (chain, r);
        rack.markChanged();
        return {};
    }

    if (op == "fx.preset")
    {
        const auto name = c.getProperty ("name", {}).toString();
        const auto file = book.presetsFolder().getChildFile (juce::File::createLegalFileName (name) + ".txt");

        if (name.isEmpty() || ! file.existsAsFile())
            return "There is no preset called \"" + name + "\".";

        const auto m = fx::ChainModel::fromText (file.loadFileAsString().toStdString());
        rack.chain (chain).setModel (m);
        rack.setRecipe (chain, juce::StringArray (name));
        rack.setBaseline (chain, m);
        rack.markChanged();
        return {};
    }

    // ---- the row itself: add, save. (Remove and move are further down, with the other orders that name a slot.) ----
    if (op == "fx.add")
    {
        const auto type = c.getProperty ("type", {}).toString().toStdString();
        auto m = rack.chain (chain).model();
        bool offered = false;

        for (const auto& t : fx::effectTypes())
            offered = offered || t.id == type;

        if (! offered)
            return "There is no effect called \"" + juce::String (type) + "\" to add.";

        if ((int) m.slots.size() >= fx::Chain::maxSlots)
            return "This chain is full: it holds " + juce::String (fx::Chain::maxSlots) + " effects. Remove one first.";

        // After the effect that is open on the page, or at the end. A new effect starts from its own defaults, switched on.
        const int at = juce::jlimit (0, (int) m.slots.size(), (int) c.getProperty ("at", (int) m.slots.size()));
        m.slots.insert (m.slots.begin() + at, fx::SlotModel::fresh (type));
        rack.chain (chain).setModel (m);
        rack.markChanged();
        answer = "Added at place " + juce::String (at + 1) + ".";
        return {};
    }

    if (op == "fx.save")
    {
        bool saved = false;
        const auto line = saveChainAsPreset (rack, chain, book.presetsFolder(), c.getProperty ("name", {}).toString(), saved);

        if (! saved)
            return line;

        answer = line;
        return {};
    }

    if (op == "fx.update")
    {
        answer = saveBackToPresets (rack, chain, book.presetsFolder());
        return {};
    }

    const int slot = (int) c.getProperty ("slot", -1);
    const auto& model = rack.chain (chain).model();

    if (slot < 0 || slot >= (int) model.slots.size())
        return "That effect is not there any more.";

    // Match (Tom, 31 Dec 2026): a drive's level set so it is as loud as bypass, judged on what is played now. The rack does the
    // listening over the next few seconds (live "fxMatch" shows it); "stop" gives it up with the level where it is.
    if (op == "fx.match")
    {
        if ((bool) c.getProperty ("stop", false))
        {
            rack.stopMatch();
            return {};
        }

        if (const auto error = rack.startMatch (chain, slot); error.isNotEmpty())
            return error;

        answer = "Match: play now...";
        return {};
    }

    if (op == "fx.slotOn")
    {
        rack.chain (chain).setSlotOn (slot, (bool) c.getProperty ("on", false));
        rack.markChanged();
        return {};
    }

    if (op == "fx.remove")
    {
        auto m = model;
        m.slots.erase (m.slots.begin() + slot);
        rack.chain (chain).setModel (m);
        rack.markChanged();
        return {};
    }

    if (op == "fx.move")
    {
        auto m = model;
        const int to = (int) c.getProperty ("to", -1);

        if (to < 0 || to >= (int) m.slots.size())
            return "It is already at that end of the chain.";

        // Its settings travel with it (the model always holds the live values).
        auto moving = m.slots[(size_t) slot];
        m.slots.erase (m.slots.begin() + slot);
        m.slots.insert (m.slots.begin() + to, std::move (moving));
        rack.chain (chain).setModel (m);
        rack.markChanged();
        return {};
    }

    if (op == "fx.text")
    {
        // The amp's model (a .nam file in the models folder) or a response file, by name. A name only: never a path from the phone.
        const auto key = c.getProperty ("key", {}).toString().toStdString();
        const auto value = c.getProperty ("value", {}).toString();
        const auto& keys = factsFor (model.slots[(size_t) slot].type).textKeys;

        if (std::find (keys.begin(), keys.end(), key) == keys.end())
            return "That effect has no setting called \"" + juce::String (key) + "\".";

        if (value.containsAnyOf ("/\\:") || value.contains (".."))
            return "Give the name of a file in its folder, not a path.";

        if (key == "model")
        {
            readLists();
            if (! ampModels.contains (value))
                return "There is no amp model called \"" + value + "\" in the models folder.";
        }

        rack.chain (chain).setText (slot, key, value.toStdString());
        rack.markChanged();
        answer = "Model: " + value;
        return {};
    }

    if (op == "fx.param")
    {
        const auto id = c.getProperty ("id", {}).toString().toStdString();
        const auto& params = factsFor (model.slots[(size_t) slot].type).params;

        for (size_t p = 0; p < params.size(); ++p)
            if (params[p].id == id)
            {
                rack.chain (chain).setParam (slot, (int) p, juce::jlimit (params[p].min, params[p].max, (float) (double) c.getProperty ("value", 0.0)));
                rack.markChanged();
                return {};
            }

        return "That effect has no setting called \"" + juce::String (id) + "\".";
    }

    return "unknown";
}

juce::String RemoteApi::doRecord (const juce::String& op, const juce::var& c, juce::var& answer)
{
    auto& mixer = engine.mixer();

    if (op == "rec.start")
    {
        if (mixer.recorder().isRecording())
            return "It is already recording.";

        if (const auto error = mixer.startRecording (Mixer::recordingFolder()); error.isNotEmpty())
            return error;

        answer = "Recording " + juce::String (mixer.recorder().fileNames().size()) + " files.";
        return {};
    }

    if (op == "rec.stop")
    {
        if (! mixer.recorder().isRecording())
            return "It is not recording.";

        mixer.stopRecording();
        answer = "Saved " + juce::String (mixer.recorder().fileNames().size()) + " files in the folder " + mixer.recorder().folder().getFileName() + ".";
        return {};
    }

    if (op == "rec.set")
    {
        const auto key = c.getProperty ("key", {}).toString();
        const auto value = c.getProperty ("value", 0.0);
        auto r = mixer.setup().rec;

        // A screen has the Rec mix page open (28 Dec 2026): asked once a second, it keeps the recording mix worked on for three
        // seconds, so the master chain's meters, the VU and the loudness meter move with nothing recorded. Changes nothing saved.
        if (key == "watch")
        {
            mixer.watchRecordMix (juce::Time::getMillisecondCounter());
            return {};
        }

        // The master chain's order (Tom, 28 Dec 2026): a list of every slot number once, in working order, or "standard" (saved
        // with the act). A change dips the recording mix out and back over 20 ms.
        if (key == "order")
        {
            std::vector<int> o;
            if (const auto* list = value.getArray())
                for (const auto& v : *list)
                    o.push_back ((int) v);
            if (value.toString() != "standard" && ! isRecordOrder (o))
                return "The order must name every block of the master chain once.";
            r.order = value.toString() == "standard" ? std::vector<int>() : o;
            mixer.setRecord (r);
            answer = r.order.empty() ? "The master chain works in the standard order again." : "The master chain works in your order.";
            return {};
        }

        // The phone feed is kept by the rig, not the act (Mixer::setPhone).
        if (key == "phone" || key == "phoneDb")
        {
            if (key == "phone")     mixer.setPhone ((bool) value, mixer.phoneDb());
            else                    mixer.setPhone (mixer.phoneOn(), (float) (double) value);
            return {};
        }

        // Studio (28 Dec 2026): the recording mix on OUT 1 and 2 at its own level, never saved (Mixer::setStudio).
        if (key == "studio" || key == "studioDb")
        {
            if (key == "studio")    mixer.setStudio ((bool) value);
            else                    mixer.setStudioDb ((float) (double) value);

            if (key == "studio")
                answer = (bool) value ? "Studio: OUT 1 and 2 play the recording mix at the Speakers level. Nothing of the venue is changed."
                                      : "Studio off: OUT 1 and 2 play what the venue puts there again.";
            return {};
        }

        // Hear (27 Dec 2026): the recording mix on the main speakers, never saved (Mixer::setRecordingHeard).
        if (key == "hear")
        {
            mixer.setRecordingHeard ((bool) value);
            answer = (bool) value ? "The main speakers play the recording mix, at the main's level." : "The main speakers play the main mix again.";
            return {};
        }

        // The loudness meter's Integrated figure, started afresh (28 Dec 2026; never saved, no value needed).
        if (key == "lufs")
        {
            mixer.resetRecordLoudness();
            answer = "The loudness meter starts afresh.";
            return {};
        }

        if (key == "main")          r.mainMix = (bool) value;
        else if (key == "mix")      r.mix = (bool) value;
        else if (key == "fx")       r.fxTracks = (bool) value;
        else if (key == "check")    r.checkCopy = (bool) value;
        else if (key == "level")    r.levelDb = juce::jlimit (mixOffDb, 10.0f, (float) (double) value);
        else                        return "The recorder has no \"" + key + "\".";

        mixer.setRecord (r);
        return {};
    }

    return "unknown";
}

juce::String RemoteApi::doRecordings (const juce::String& op, const juce::var& c, juce::var& answer)
{
    auto& lib = engine.recordings();
    const auto name = c.getProperty ("name", {}).toString();

    if (op == "check.start")
    {
        auto& deck = engine.soundcheckDeck();

        if (const auto error = deck.play (name, Mixer::recordingFolder().getChildFile (name), (bool) c.getProperty ("loop", true), (bool) c.getProperty ("loops", true)); error.isNotEmpty())
            return error;

        answer = "Playing " + name + " through the rig. Its sockets hear the recording until Stop. " + ((bool) c.getProperty ("loops", true) ? engine.loopReplay().statusLine() : juce::String ("Without its loops, kicks and switches."));
        return {};
    }

    // Loop blocks (29 Dec 2026; docs/recording.md, "Loop blocks"): a loop of the recording in the player, or any stretch
    // of it, goes round from the raw files through the sound as it is now, with other loops ticked to play under it.
    if (op == "check.block")
    {
        if (const auto error = engine.playLoopBlock ((int) c.getProperty ("id", -1)); error.isNotEmpty())
            return error;

        answer = engine.loopBlockWords();
        return {};
    }

    if (op == "check.under")
        return engine.setLoopBlockUnder ((int) c.getProperty ("id", -1), (bool) c.getProperty ("on", true));

    if (op == "check.section")
    {
        auto& deck = engine.soundcheckDeck();
        const double from = c.hasProperty ("t") ? (double) c.getProperty ("t", 0.0)
                              : engine.loopBlocks().isPlaying() ? (double) engine.loopBlocks().sectionFrom() / juce::jmax (1.0, engine.sampleRate())
                              : deck.positionSeconds();

        if (const auto error = engine.playLoopSection (from, (int) c.getProperty ("turns", 1), (double) c.getProperty ("secs", 8.0)); error.isNotEmpty())
            return error;

        answer = engine.loopBlockWords();
        return {};
    }

    if (op == "check.blockStop")
    {
        if (! engine.loopBlocks().isPlaying())
            return "Nothing is looping.";

        engine.stopLoopBlocks();
        answer = engine.loopBlockWords();
        return {};
    }

    if (op == "check.stop")
    {
        auto& deck = engine.soundcheckDeck();

        if (! engine.soundcheck().isPlaying() && ! deck.isPaused())
            return "No soundcheck is playing.";

        engine.stopLoopBlocks();
        deck.stop();
        engine.soundcheck().stop();
        answer = "Stopped. The sockets hear what is plugged in again.";
        return {};
    }

    // The soundcheck controls' Rec (28 Dec 2026): the soundcheck from its start, once, recorded as a new recording.
    if (op == "check.rec")
    {
        const auto which = name.isNotEmpty() ? name : engine.soundcheckDeck().name();

        // stems: true (a file per channel, its loops in it) or "layers" (the channel's live sound and a file for every
        // loop and overdub, 29 Dec 2026; docs/recording.md, "A stem for every loop").
        const auto stemsAsked = c.getProperty ("stems", false);
        const int stems = stemsAsked.isString() ? (stemsAsked.toString() == "layers" ? stemsLayers : stemsAsked.toString() == "raw" ? stemsRaw : stemsAsked.toString() == "ch" ? stemsChannels : stemsOff)
                                                : ((bool) stemsAsked ? stemsChannels : stemsOff);
        const int song = (int) c.getProperty ("song", -1);

        const bool now = (bool) c.getProperty ("now", false);

        if (const auto error = engine.recordSoundcheck (which, stems, song, now); error.isNotEmpty())
            return error;

        const juce::String stemWords (! engine.mixer().isOn() ? "" : stems == stemsRaw ? ", with raw stems" : stems == stemsLayers ? ", with a stem for every loop" : stems == stemsChannels ? ", with stems" : "");

        if (now)
        {
            answer = "Recording from here" + stemWords + ". It stops at the end of this song, or press Rec again.";
            return {};
        }

        answer = (song >= 0 ? "Recording song " + juce::String (song + 1) + " of " + which + " again through the mix as it is now"
                            : "Recording " + which + " again through the mix as it is now, from its start")
                 + stemWords + ". It stops at the end.";
        return {};
    }

    if (op == "check.recStop")      // Rec pressed again: the new recording ends here, the soundcheck plays on
    {
        if (const auto error = engine.stopSoundcheckRecording(); error.isNotEmpty())
            return error;

        answer = "Stopped. Keep it or discard it?";
        return {};
    }

    // Keep or Discard (Tom, 28 Dec 2026): the new recording a soundcheck's Rec made stays, or is deleted.
    if (op == "check.keep" || op == "check.discard")
    {
        const auto made = engine.soundcheckRecordingMade();

        if (const auto error = engine.answerSoundcheckRecording (op == "check.keep"); error.isNotEmpty())
            return error;

        answer = op == "check.keep" ? "Kept " + made + "." : "Discarded " + made + ".";
        return {};
    }

    // The master player (28 Dec 2026, Tom's ask; docs/recording.md, "Mastering a recording again").
    if (op.startsWith ("master."))
    {
        auto& mp = engine.masterPlayer();

        if (op == "master.discard")
        {
            if (const auto error = mp.discardLast(); error.isNotEmpty())
                return error;

            answer = mp.lastWords();
            return {};
        }

        if (op == "master.open")
        {
            if (const auto error = engine.openMaster (name); error.isNotEmpty())
                return error;

            answer = mp.lastWords() + " Heard on OUT 1 and 2 until Close.";
            return {};
        }

        if (op == "master.peaks")       // the timeline's picture and the songs of the recording (changes nothing)
        {
            auto* o = obj();
            juce::Array<juce::var> bins, songs;

            for (const float p : mp.peaks())
                bins.add (std::round (p * 1000.0f) / 1000.0f);

            if (mp.isOpen())
                for (const auto& m : LoopReplay::markers (LoopReplay::read (mp.folder())))
                {
                    auto* mo = obj();
                    mo->setProperty ("t", tidy (m.seconds));
                    const auto shown = ! m.book && engine.soundcheckDeck().shownName != nullptr ? engine.soundcheckDeck().shownName (m.song) : juce::String();
                    mo->setProperty ("song", shown.isNotEmpty() ? shown : m.song);
                    songs.add (juce::var (mo));
                }

            o->setProperty ("ready", mp.peaksReady());
            o->setProperty ("peaks", bins);
            o->setProperty ("songs", songs);
            answer = juce::var (o);
            return {};
        }

        if (! mp.isOpen())
            return "No recording is open in the master player.";

        if (op == "master.close")       { engine.closeMaster(); answer = "Closed. The recording mix is the live mix again."; return {}; }
        if (op == "master.play")        mp.play();
        else if (op == "master.pause")  mp.pause();
        else if (op == "master.seek")   mp.seek ((double) c.getProperty ("t", 0.0));
        else if (op == "master.section") mp.setSection ((double) c.getProperty ("a", 0.0), (double) c.getProperty ("b", 0.0));
        else if (op == "master.loop")   mp.setLoop ((bool) c.getProperty ("on", true));
        else if (op == "master.rec")
        {
            if (const auto error = engine.startMastering(); error.isNotEmpty())
                return error;
        }
        else if (op == "master.stop")   mp.stopMaster();
        else                            return "Unknown order " + op;

        answer = mp.lastWords();
        return {};
    }

    // The soundcheck controls (18 Dec 2026, Tom's ask; docs/recording.md, "The soundcheck controls"): the little floating panel.
    // Moves remembered between passes of a remix: made again while it only plays (the Remix window asks), the last pass
    // taken back, or all of them forgotten.
    if (op == "check.moves")
    {
        auto& moves = engine.mixMoves();
        juce::String error;

        if (c.hasProperty ("on"))
        {
            if ((bool) c.getProperty ("on", false) && engine.soundcheckDeck().name().isEmpty())
                return "No soundcheck is playing.";

            moves.setOn ((bool) c.getProperty ("on", false));
        }

        if ((bool) c.getProperty ("undo", false))        error = moves.undo();
        else if ((bool) c.getProperty ("clear", false))  error = moves.clear();

        if (error.isEmpty())
            answer = juce::String (moves.count()) + (moves.count() == 1 ? " move remembered." : " moves remembered.");

        return error;
    }

    if (op == "check.pause" || op == "check.play" || op == "check.next" || op == "check.prev" || op == "check.song" || op == "check.repeat"
        || op == "check.startAt" || op == "check.listen")
    {
        auto& deck = engine.soundcheckDeck();
        juce::String error;

        if (engine.soundcheckRecordingOf().isNotEmpty() && (op == "check.startAt" || op == "check.listen"))
            return "A recording of this soundcheck is running. Stop it first.";

        // A song's start, moved (never past its first looper press), and the listening cursor (docs/recording.md).
        if (op == "check.startAt")
        {
            const int n = (int) c.getProperty ("n", -1);
            error = c.hasProperty ("t") ? deck.setStart (n, (double) c.getProperty ("t", 0.0)) : deck.resetStart (n);

            if (error.isEmpty() && (bool) c.getProperty ("play", false))
            {
                const auto said = deck.lastWords();
                error = deck.jumpTo (n);

                if (error.isEmpty())
                {
                    answer = said;
                    return {};
                }
            }
        }
        else if (op == "check.listen")  error = deck.listenAt ((double) c.getProperty ("t", 0.0));
        else if (op == "check.pause" && engine.loopBlocks().isPlaying())    engine.stopLoopBlocks();     // a loop going round: Pause stops it
        else if (op == "check.pause")   error = deck.pause();
        else if (op == "check.play")    error = deck.resume();
        else if (op == "check.next")    error = deck.next();
        else if (op == "check.prev")    error = deck.previous();
        else if (op == "check.song")    error = deck.jumpTo ((int) c.getProperty ("n", -1));
        else                            deck.setRepeat ((bool) c.getProperty ("on", true));

        if (error.isNotEmpty())
            return error;

        answer = deck.lastWords();
        return {};
    }

    if (op == "recs.keep")      return lib.setKept (name, (bool) c.getProperty ("on", true));

    // The client copy (29 Dec 2026): a master as an MP3 named by song and date, in the same recording's folder.
    if (op == "recs.client")
    {
        if (const auto error = engine.makeClientCopy (name, c.getProperty ("file", {}).toString()); error.isNotEmpty())
            return error;

        answer = engine.clientCopy().progress().now + ". It takes a minute or two.";
        return {};
    }

    if (op == "recs.delete")
    {
        if (const auto error = lib.remove (name); error.isNotEmpty())
            return error;

        answer = "Deleted " + name + ".";
        return {};
    }

    if (op == "recs.clear")
    {
        answer = lib.clear ((bool) c.getProperty ("copied", true));
        return {};
    }

    if (op == "recs.copy")
    {
        juce::StringArray names;

        if (const auto* list = c.getProperty ("names", {}).getArray())
            for (const auto& n : *list)
                names.add (n.toString());

        if (const auto error = lib.copy (names, c.getProperty ("drive", {}).toString()); error.isNotEmpty())
            return error;

        answer = "Copying. Leave the drive in until it says it has finished.";
        return {};
    }

    if (op == "recs.cancel")
    {
        lib.cancelCopy();
        return {};
    }

    return "unknown";
}

health::Inputs RemoteApi::healthInputs()
{
    health::Inputs in;
    const auto drops = engine.dropoutStats();
    in.audioOpen = engine.isOpen();
    in.device = engine.isOpen() ? engine.currentChoice().label() : juce::String();
    in.rate = engine.sampleRate();
    in.buffer = engine.bufferSize();
    in.dspPeak = drops.peakLoad;
    if (healthLog != nullptr) { in.dspHotSeconds = healthLog->hotThisRun(); in.runSeconds = healthLog->secondsThisRun(); }
    if (healthLog != nullptr && in.audioOpen) in.soundLost = healthLog->soundLostPercent (juce::Time::currentTimeMillis());
    in.lateBlocks = drops.lateCallbacks;
    in.rc600 = pedalInput.rc600Connected();
    in.board = boardControllerHeard.load();
    readLists();
    in.freeGb = recordingsFreeGb;
    in.newestBackupMs = newestBackupMs;
    in.nowMs = juce::Time::currentTimeMillis();
    in.restoreAtStart = Backup::atStart;
    in.restorePending = restorePending;
    in.locked = engine.rigLock().isLocked();
    in.sockets = socketsInUse();

    if (healthLog != nullptr)
    {
        const auto t = healthLog->trend (in.nowMs);
        in.trend = t.text;
        in.trendRising = t.rising;
    }

    if (spare != nullptr)
    {
        using Is = SpareDrive::Is;
        const auto sp = spare->status (in.nowMs);

        if (sp.is != Is::notSetUp)
        {
            const auto trouble = spare->trouble();
            in.spare = trouble.isNotEmpty() && sp.is != Is::copying ? trouble + " " + sp.text : sp.remind.isNotEmpty() ? sp.remind : sp.text;
            in.spareLevel = sp.is == Is::onBadSpare ? health::bad
                          : sp.is == Is::unfinished || sp.is == Is::missing || sp.is == Is::onSpare || trouble.isNotEmpty() || sp.remind.isNotEmpty() ? health::check
                          : sp.is == Is::good ? health::good : health::info;
        }
    }

    // The rig's own Wi-Fi (docs/rig-wifi.md): two small files, read at most once every two seconds.
    {
        static juce::int64 readAt = 0;
        static rigwifi::Reading wifi;
        static rigwifi::PhoneReading phone;

        if (in.nowMs - readAt > 2000 || in.nowMs < readAt)
        {
            readAt = in.nowMs;
            wifi = rigwifi::readHere (0, in.nowMs);
            phone = rigwifi::readPhoneHere();
        }

        if (wifi.setUp)
        {
            in.wifi = wifi.text;
            in.wifiLevel = wifi.level;
        }

        // Internet from the phone over USB (docs/rig-wifi.md): a line only while a phone is plugged in.
        in.phone = phone.text;
        in.phoneLevel = phone.level;
    }

    if (recover != nullptr)
    {
        in.cameBack = recover->comeBackText();
        in.recoverTrouble = recover->keepsLoops() ? recover->trouble() : juce::String();
    }

    if (book.numEntries() > 0 && book.currentIndex() >= 0 && book.currentIndex() < book.numEntries())
    {
        in.song = book.currentEntry().shown();
        in.songProblems = book.lastProblems();
    }

    return in;
}

std::vector<health::Socket> RemoteApi::socketsInUse() const
{
    std::vector<health::Socket> all;
    // A socket whose sound the rig makes itself is no lead to check (Tom, 25 Dec 2026: "Bass not heard (in 9)" at every start, a
    // CQ-era warning): an effects chain playing into it (the Bass chain, heard only while BASS is pressed), the kick's socket (the
    // pad's kick joins after the sockets are measured) unless a piezo is plugged into it, or a socket past the interface's last input.
    const auto madeInside = [this] (int socket)
    {
        const auto& kick = engine.kick();
        if (kick.isOn() && kick.getSocket() == socket && kick.getPiezoSocket() != socket)
            return true;

        if (engine.numInputs() > 0 && socket >= engine.numInputs())
            return true;

        for (int c = 0; c < EffectsRack::numChains; ++c)
        {
            const auto r = engine.effects().routing (c);
            if (r.looperHears == socket && r.source != socket)
                return true;
        }

        return false;
    };

    const auto add = [&all, &madeInside, this] (int socket, const juce::String& name)
    {
        if (socket < 0 || socket >= numMeteredInputs || madeInside (socket))
            return;

        for (const auto& k : all)
            if (k.socket == socket)
                return;

        all.push_back ({ socket, name, engine.inputHeld (socket) });
    };

    if (engine.mixer().isOn())
    {
        for (const auto& ch : engine.mixer().setup().channel)
            if (ch.on && ch.iem == 0)           // an in-ear channel shares its socket with a voice
                add (ch.socket, ch.name);
    }
    else
    {
        for (int c = 0; c < EffectsRack::numChains; ++c)
        {
            const auto r = engine.effects().routing (c);

            if (r.on)
                add (r.source, r.name.isNotEmpty() ? r.name : "Chain " + juce::String (c + 1));
        }
    }

    std::sort (all.begin(), all.end(), [] (const health::Socket& a, const health::Socket& b) { return a.socket < b.socket; });
    return all;
}

juce::String RemoteApi::doBackup (const juce::String& op, const juce::var& c, juce::var& answer)
{
    auto& backup = engine.backup();
    const auto place = c.getProperty ("place", {}).toString();

    if (op == "backup.make")
    {
        if (const auto error = backup.make (place); error.isNotEmpty())
            return error;

        answer = "Backing up. Leave the drive in until it says it has finished.";
        return {};
    }

    if (op == "backup.restore")
    {
        if (const auto error = backup.restore (place, c.getProperty ("name", {}).toString()); error.isNotEmpty())
            return error;

        answer = "Reading the backup. Nothing changes until the app starts again.";
        return {};
    }

    if (op == "backup.cancelRestore")   return backup.cancelRestore();

    if (op == "backup.cancel")
    {
        backup.cancel();
        return {};
    }

    if (op == "backup.restart")
    {
        if (backup.progress().running)
            return "Wait for the copy to finish first.";

        if (engine.mixer().recorder().isRecording())
            return "Stop the recording first.";

        // Half a second first, so the page has its answer before the app goes (Tom, 8 Dec 2026, on the W1: the rig restarted
        // but the page said "That did not reach the rig", because the app had gone before the answer was sent).
        juce::Timer::callAfterDelay (500, [] { restartTheApp(); });
        answer = "Restarting. The screen comes back in a few seconds.";
        return {};
    }

    if (op == "notes.set")
    {
        if (! rignotes::save (c.getProperty ("text", {}).toString()))
            return "The notes could not be saved.";

        answer = "Notes saved.";
        return {};
    }

    return "unknown";
}

juce::String RemoteApi::doMixer (const juce::String& op, const juce::var& c, juce::var& answer)
{
    auto& mixer = engine.mixer();
    const auto& now = mixer.setup();
    const auto key = c.getProperty ("key", {}).toString();
    const auto value = c.getProperty ("value", 0.0);
    const auto db = [&value] (float low, float high) { return juce::jlimit (low, high, (float) (double) value); };

    if (op == "mix.on")
    {
        mixer.setOn ((bool) c.getProperty ("on", false));
        return {};
    }

    // The feedback guard's Reset, from any screen (8 Dec 2026: it was only on the laptop's Mixer tab, so on the tablet a
    // silenced mixer looked like a broken one). If the loop is still there the guard steps in again a quarter of a second later.
    if (op == "mix.guardReset")
    {
        if (! mixer.guardTripped())
            return "The mixer has not silenced itself, so there is nothing to reset.";

        mixer.clearGuard();
        answer = "The mixer is back on. If the loop is still there it will silence itself again.";
        return {};
    }

    // Mute inputs (5 Dec 2026): a set break. Every channel's live sound, and nothing else.
    if (op == "mix.muteIn")
    {
        const bool on = (bool) c.getProperty ("on", false);
        if (on && ! mixer.isOn())
            return "The mixer is off, so there is nothing to mute here.";

        mixer.setInputsMuted (on);
        answer = on ? "Inputs muted. Loops, break music and Bluetooth carry on." : "Inputs live again.";
        return {};
    }

    // The FOH fader (10 Dec 2026): the level and the mute over everything that goes to the audience.
    // The one 48 V question (Tom, 12 Dec 2026): an act, or the rig's memory at a start, wants 48 V on where the unit has it off.
    // value true = Continue (switches them on), false = Not now (left off). Nothing else ever switches 48 V on.
    if (op == "mix.phantomGo")
    {
        if (engine.preamps().pendingPhantom().empty())
            return "No 48 V is waiting to be switched on.";
        if (engine.startUpReopenDue())
            return "The interface is still starting. The 48V question comes back in a moment.";
        answer = engine.preamps().answerPhantom (engine.mixer(), (bool) c.getProperty ("value", false));
        return {};
    }

    if (op == "mix.direct")
    {
        // Festival direct outs (Tom, 18 Dec 2026; docs/mixer.md): channel c alone on one of the rig's eight output signals, kept
        // with the venue. socket 0 = none, 1 to 4 = Out 1 to Out 4, 5 to 8 = IEM 1 L, IEM 1 R, IEM 2 L, IEM 2 R.
        if (! mixer.mainLocked())
            return "Direct outs are set on the rig's own sockets. This interface is the test one: use the laptop's Mixer tab.";

        const int ch = (int) c.getProperty ("c", -1);
        const int socket = (int) c.getProperty ("socket", 0);
        if (const auto error = mixer.setDirectOut (ch, socket - 1); error.isNotEmpty())
            return error;

        answer = socket <= 0 ? "Direct out off." : "Direct out on " + outputSocketName (socket - 1) + "."
                 + (socket > numRigSockets ? " In-ears " + juce::String (socket <= numRigSockets + 2 ? 1 : 2) + " is off while it is there." : juce::String());
        return {};
    }

    if (op == "mix.foh")
    {
        const auto key = c.getProperty ("key", {}).toString();

        if (key == "level")
        {
            mixer.setFoh ((float) (double) c.getProperty ("value", 0.0));
            return {};
        }

        if (key == "mute")
        {
            const bool on = (bool) c.getProperty ("value", false);
            if (on && ! mixer.isOn())
                return "The mixer is off, so there is nothing to mute here.";

            mixer.setFohMute (on);
            answer = on ? "FOH muted: the main mix and the fills are silent, break music too. The monitors and in-ears stay live." : "FOH live again.";
            return {};
        }

        return "The FOH fader has no \"" + key + "\".";
    }

    if (op == "mix.ch")
    {
        const int i = (int) c.getProperty ("c", -1);
        if (i < 0 || i >= numMixChannels)
            return "There is no channel with that number.";

        auto ch = now.channel[(size_t) i];

        if (key == "fader")             ch.faderDb = db (mixOffDb, 10.0f);
        else if (key == "mute")         ch.mute = (bool) value;
        else if (key == "pan")          ch.pan = db (-1.0f, 1.0f);
        else if (key == "trim")         ch.trimDb = db (-24.0f, 24.0f);
        else if (key == "gain")
        {
            // The interface's own preamp Gain. Refused in a sentence while the rig cannot set it (today: always), so nothing is
            // saved that was never heard. The preamp itself is told by AudioEngine::tick, and at once just below.
            if (const auto no = engine.preamps().refusal (now, i); no.isNotEmpty())
                return no;

            const auto can = engine.preamps().forChannel (now, i);
            ch.gainDb = db (can.minDb, can.maxDb);
            ch.preampLayout = (int) inputs::live();        // set under the layout in use (12 Dec 2026)
        }
        else if (key == "inst")
        {
            // The socket's Line / Inst switch (11 Dec 2026): saved with the act like Gain, told to the unit by follow just below.
            if (const auto no = engine.preamps().instRefusal (now, i); no.isNotEmpty())
                return no;

            ch.inst = (bool) value ? 1 : 0;
            ch.preampLayout = (int) inputs::live();
        }
        else if (key == "air")
        {
            // The Scarlett's Air (12 Dec 2026): 0 Off, 1 Presence, 2 Presence + Drive, saved with the act like Inst.
            if (const auto no = engine.preamps().airRefusal (now, i); no.isNotEmpty())
                return no;

            const int modes = engine.preamps().forChannel (now, i).air;
            ch.air = juce::jlimit (0, juce::jmax (0, modes - 1), (int) value);
            ch.preampLayout = (int) inputs::live();
        }
        else if (key == "safe")
        {
            // The Scarlett's Safe (Clip Safe) (12 Dec 2026), saved with the act like Inst.
            if (const auto no = engine.preamps().safeRefusal (now, i); no.isNotEmpty())
                return no;

            ch.safe = (bool) value ? 1 : 0;
            ch.preampLayout = (int) inputs::live();
        }
        else if (key == "auto")
        {
            // The unit's own Auto Gain (12 Dec 2026, Tom: an optional button, he usually sets Gain by hand). true starts a run,
            // false stops it. Nothing is saved by the press; the Gain the unit picks goes into the act when the run ends.
            const bool run = (bool) value;
            if (const auto no = engine.preamps().autoGain (mixer, i, run); no.isNotEmpty())
                return no;

            answer = run ? "Auto Gain is listening: play or sing as loud as you will in the show for about ten seconds." : "Auto Gain stopped.";
            return {};
        }
        else if (key == "phantom")
        {
            // 48 V (11 Dec 2026; saved with the act since 12 Dec, Tom's change). Switching on needs "sure": true, which the page
            // sends only after Tom has answered its question (his rule: the app asks first).
            const bool on = (bool) value;
            if (const auto no = engine.preamps().setPhantom (mixer, i, on, (bool) c.getProperty ("sure", false)); no.isNotEmpty())
                return no;

            answer = on ? "48 V on." : "48 V off.";
            return {};
        }
        else if (key == "on")           ch.on = (bool) value;
        else if (key == "socket")
        {
            // The input socket the channel listens to (4 Dec 2026), counted from 1; 0 = none.
            const int s = (int) value;
            if (s < 0 || s > numMixSockets)
                return "A channel's socket is a number from 1 to " + juce::String (numMixSockets) + ", or 0 for none.";

            ch.socket = s - 1;
        }
        else if (key == "link")
        {
            // Stereo (7 Dec 2026, Tom: "I should just be able to pick what inputs I'm using"): any channel but an in-ear one becomes
            // one stereo channel, this one its left side. Its right side is carried inside the rig by a spare channel that is not
            // in use (the next channel along when that is one, else the last free spare), so no channel beside it is touched. That
            // one follows every setting but its name and socket (Mixer::followLinks) and takes the next socket along to start with.
            const bool on = (bool) value;

            if (on && (ch.iem != 0 || stereoLeftOf (now, i) >= 0))
                return "This channel cannot be made stereo: it is an in-ear channel, or the right side of a stereo channel already.";

            if (on != ch.link)
            {
                if (on)
                {
                    const auto isFree = [&now, i] (int c)
                    {
                        return c >= firstSpareChannel && c < numMixChannels && c != i && ! now.channel[(size_t) c].on && now.channel[(size_t) c].iem == 0
                                 && ! now.channel[(size_t) c].link && stereoLeftOf (now, c) < 0;
                    };

                    int carrier = isFree (i + 1) ? i + 1 : -1;
                    for (int c = numMixChannels - 1; carrier < 0 && c >= firstSpareChannel; --c)
                        if (isFree (c))
                            carrier = c;

                    if (carrier < 0)
                        return "Every spare channel is in use. A stereo channel uses one of the three spare channels inside the rig for its right side: switch a spare channel off first (or make another stereo channel mono).";

                    auto right = now.channel[(size_t) carrier];
                    right.socket = ch.socket >= 0 && ch.socket + 1 < numMixSockets ? ch.socket + 1 : -1;
                    mixer.setChannel (carrier, right);
                    ch.link = true;
                    ch.linkTo = carrier == i + 1 ? -1 : carrier;
                }
                else
                {
                    // Mono again: this strip goes back to the middle, and the channel that carried the right side is free again
                    // (a spare one is switched off, so it leaves the faders; any other is its own channel from here, in the middle).
                    const int carrier = stereoRightOf (now, i);
                    ch.link = false;
                    ch.linkTo = -1;
                    ch.pan = ch.recPan = 0.0f;
                    mixer.setChannel (i, ch);

                    if (carrier >= 0)
                    {
                        auto right = mixer.setup().channel[(size_t) carrier];
                        right.pan = right.recPan = 0.0f;
                        if (carrier >= firstSpareChannel) { right.on = false; right.socket = -1; }
                        mixer.setChannel (carrier, right);
                    }

                    return {};
                }
            }
        }
        else if (key == "compKey")
        {
            // The compressor's key: another channel's number, or 0 for none.
            const int k = (int) value;
            if (k < 0 || k > numMixChannels || k == i + 1)
                return "A compressor's key is another channel's number, or 0 for none.";

            ch.compKey = k - 1;
        }
        else if (key == "colour")
        {
            // The strip's own colour (Tom, 23 Dec 2026): one of channelColourWords, or "" for the colour of its sound. Looks only.
            const auto word = value.toString().trim();
            const int k = channelColourIndex (word);
            if (k < 0 && word.isNotEmpty())
                return "That is not one of the strip colours.";

            ch.colour = k;
        }
        else if (key == "eq")
        {
            // Which equaliser the EQ's place holds (Tom, 28 Dec 2026): "curve" (the mixer's EQ with the curve), "console" or "program".
            const int k = eqKindIndex (value.toString().trim());
            if (k < 0)
                return "A channel's EQ is curve, console or program.";

            if (k != eqCurve && k != ch.eqKind && (int) ch.strip.slots.size() >= numStripSlots)
            {
                // The first time a studio equaliser is put in, it takes the curve EQ's low cut as its own high-pass
                // filter, so a voice's or a guitar's low cut is not lost by the swap. After that its settings are its own.
                auto& into = ch.strip.slots[(size_t) eqSlotFor (k)];
                const float lowCut = ch.strip.slots[(size_t) stripEq].param ("lowcut", 20.0f);
                if (into.params.empty() && lowCut > 21.0f)
                {
                    if (k == eqProgram)
                        into.setParam ("hpf", juce::jlimit (20.0f, 400.0f, lowCut));
                    else
                        into.setParam ("hpf", lowCut < 38.0f ? 0.0f : lowCut < 64.0f ? 1.0f : lowCut < 115.0f ? 2.0f : lowCut < 220.0f ? 3.0f : 4.0f);
                }
            }

            ch.eqKind = k;
        }
        else if (key == "mon0")         ch.monDb[0] = db (mixOffDb, 10.0f);
        else if (key == "mon1")         ch.monDb[1] = db (mixOffDb, 10.0f);
        else if (key.startsWith ("fill") && key.length() == 5 && key[4] >= '0' && key[4] < '0' + numMixFills)
                                        ch.fillDb[(size_t) (key[4] - '0')] = db (mixOffDb, 10.0f);
        else if (key.startsWith ("monTap") && key.length() == 7 && key[6] >= '0' && key[6] < '0' + numMixMonitors)
                                        ch.monTap[(size_t) (key[6] - '0')] = juce::jlimit ((int) sendPost, (int) sendPre, (int) value);
        else if (key == "preTap")       ch.preTap = (TapPoint) juce::jlimit (0, 2, (int) value);
        else if (key.startsWith ("fillTap") && key.length() == 8 && key[7] >= '0' && key[7] < '0' + numMixFills)
                                        ch.fillTap[(size_t) (key[7] - '0')] = juce::jlimit ((int) sendPost, (int) sendPre, (int) value);
        else if (key == "iem")          ch.iem = juce::jlimit (0, numMixMonitors, (int) value);
        else if (key == "iemVerb" || key == "iemVerbAmount" || key == "iemVerbDecay")
        {
            if (ch.iemVerb.slots.empty())
                ch.iemVerb = defaultIemVerbModel();
            auto& v = ch.iemVerb.slots[0];
            if (key == "iemVerb")               v.on = (bool) value;
            else if (key == "iemVerbAmount")    v.setParam ("reverb", db (0.0f, 100.0f));
            else                                { v.setParam ("plate", 1.0f); v.setParam ("timeb", db (0.5f, 5.5f)); }
        }
        else if (key == "recLevel")     ch.recDb = db (mixOffDb, 12.0f);
        else if (key == "recPan")       ch.recPan = db (-1.0f, 1.0f);
        else if (key == "rec")
        {
            int point = -1;
            for (int p = 0; p < numRecordPoints; ++p)
                if (value.toString() == recordWord ((RecordPoint) p))
                    point = p;

            if (point < 0)
                return "A channel can record \"none\", \"raw\", \"effects\", \"looper\" or \"processed\".";

            ch.record = (RecordPoint) point;
        }
        else if (key.startsWith ("fx") && key.length() == 3)
        {
            const int f = key.getLastCharacter() - '0';
            if (f < 0 || f >= numMixFx)
                return "There is no mixer effect with that number.";

            // A send that belongs to the loaded song is changed in the song's copy, as on the Mixer tab.
            if (mixer.hasSongSend (i, f))
            {
                mixer.setSongSend (i, f, db (mixOffDb, 10.0f));
                return {};
            }

            ch.fxDb[(size_t) f] = db (mixOffDb, 10.0f);
        }
        else
            return "A channel has no \"" + key + "\".";

        mixer.setChannel (i, ch);
        engine.preamps().follow (mixer);     // a Gain, a socket or an On that changed reaches the interface now, not at the next tick
        return {};
    }

    // A channel's blocks in a new order (Rearrange, 3 Dec 2026): every block's place in "strip", first to last.
    // Input stays first and the sends last; a new order warms up unheard and fades in (Mixer::reorderWarmSeconds).
    if (op == "mix.order")
    {
        const int i = (int) c.getProperty ("c", -1);
        if (i < 0 || i >= numMixChannels)
            return "There is no channel with that number.";

        const auto list = c.getProperty ("order", {});
        if (! list.isArray() || list.size() != numStripBlocks)
            return "A channel's order needs all " + juce::String (numStripBlocks) + " of its blocks.";

        StripOrder order {};
        for (int k = 0; k < numStripBlocks; ++k)
            order[(size_t) k] = (int) list[k];

        if (! validStripOrder (order))
            return "That order leaves out a block or has one twice.";

        auto ch = now.channel[(size_t) i];
        ch.order = order;
        mixer.setChannel (i, ch);
        return {};
    }

    if (op == "mix.out")
    {
        const int i = (int) c.getProperty ("o", -1);
        if (i < 0 || i >= numMixOutputs)
            return "There is no output with that number.";

        auto out = now.output[(size_t) i];

        if (key == "level")             out.levelDb = db (mixOffDb, 10.0f);
        else if (key == "mute")         out.mute = (bool) value;
        else if (key == "inEars" && isMonitorOutput (i))
        {
            if (mixer.mainLocked())
                return "On this interface the in-ears are always on, on their own two sockets: there is nothing to switch.";
            setMonitorInEars (out, (bool) value);
        }
        else if (key == "knob" && isMonitorOutput (i))      out.knobEars = (bool) value;     // the MON knob: true = its in-ears
        else if (key == "follow" && (isFillOutput (i) || isMonitorOutput (i)) && ! isEarsOutput (i))   out.follow = (bool) value;     // a monitor too since 14 Dec 2026
        else if (key == "preFader" && i > 0)                out.preFader = (bool) value;
        else if (key == "mono")
        {
            // Mono (Tom, 9 Dec 2026): the main mix as one signal or as left and right, while it is on two sockets. (On one socket
            // of the rig it is one signal whatever this says: mix.out socket.)
            if (i != 0)
                return "Only the main mix has a Mono switch: every other output on the rig is one signal already.";
            out.mono = (bool) value;
        }
        else if (key == "socket")
        {
            // Which socket an output leaves on (6 Dec 2026): 0 none, 1 to 8.
            const int socket = (int) value;

            // The main mix on no socket (Tom, 18 Dec 2026: direct outs only at a festival): -1, the rig's own sockets only.
            if (socket == -1 && i == 0 && mixer.mainLocked())
                return mixer.setMainNoSocket();

            if (socket < 0 || socket > numReturns)
                return "There is no output socket with that number.";

            if (mixer.mainLocked())
            {
                // The rig's own sockets (Tom, 9 Dec 2026): the main mix, a monitor or a fill on any of the four XLR sockets, kept
                // with the venue. For the main mix 0 is "Out 1 and Out 2"; one socket makes it mono there.
                if (isEarsOutput (i))
                    return mixOutputName (i) + " always goes out on its own in-ear socket.";
                if (socket > numRigSockets)
                    return "The in-ear sockets belong to In-ears 1 and In-ears 2. Choose Out 1, Out 2, Out 3 or Out 4.";
                return mixer.setRigSocket (i, socket - 1);
            }

            out.firstReturn = socket - 1;
            mixer.setOutput (i, out);
            return {};
        }
        else                            return "An output has no \"" + key + "\".";

        mixer.setOutput (i, out);
        return {};
    }

    if (op == "mix.fx")
    {
        const int i = (int) c.getProperty ("f", -1);
        if (i < 0 || i >= numMixFx)
            return "There is no mixer effect with that number.";

        auto e = now.fx[(size_t) i];

        if (key == "ret")               e.returnDb = db (mixOffDb, 10.0f);
        else if (key == "on")           { e.on = (bool) value; if (e.on) e.removed = false; }
        else if (key == "remove")
        {
            // Remove the slot (Tom, 1 Jan 2027): it goes back to how a slot starts, switched off, with nothing sent to it from
            // any channel, and leaves every screen until + FX adds it again. Its level into the main mix is the venue's and stays.
            // A song's own lines for it are left in the song's file: they do nothing while the slot is off.
            const float level = e.returnDb;
            e = defaultMixerSetup().fx[(size_t) i];
            e.returnDb = level;
            e.on = false;
            e.removed = true;

            for (int ch = 0; ch < numMixChannels; ++ch)
                if (now.channel[(size_t) ch].fxDb[(size_t) i] > mixOffDb)
                {
                    auto strip = now.channel[(size_t) ch];
                    strip.fxDb[(size_t) i] = mixOffDb;
                    mixer.setChannel (ch, strip);
                }

            // A loaded song's own sends to it go too (its file is untouched): the mixer hears a song's send in place of the act's
            // while the song has one, so a slot added again with + FX was fed by them and the Feeds page showed them up.
            auto sends = mixer.songSends();
            const auto before = sends.size();
            sends.erase (std::remove_if (sends.begin(), sends.end(), [i] (const Mixer::SongSend& s) { return s.fx == i; }), sends.end());
            if (sends.size() != before)
                mixer.setSongSends (sends);

            mixer.clearSongFx (i);
            answer = "FX " + juce::String (i + 1) + " removed. Save the act to keep it that way.";
        }
        else if (key == "ear0" || key == "ear1")
        {
            // The effect's own level in that monitor's in-ears; the word "monitor" hands it back to the monitor's send.
            e.earDb[(size_t) (key[3] - '0')] = value.isString() ? earsAsMonitor : db (mixOffDb, 10.0f);
            if (value.isString() && value.toString() != "monitor")
                return "An effect's in-ear level is a number of dB, or \"monitor\" to follow the monitor's send.";
        }
        else if (key == "duckKey")
        {
            // Duck's key: a channel's number, or 0 for none.
            const int k = (int) value;
            if (k < 0 || k > numMixChannels)
                return "An effect's duck key is a channel's number, or 0 for none.";

            e.duckKey = k - 1;
        }
        else if (key == "duck")         e.duckDb = db (0.0f, duckMaxDb);
        else if (key == "duckThresh")   e.duckThreshDb = db (-60.0f, 0.0f);
        else if (key == "duckRelease")  e.duckReleaseMs = db (50.0f, 2000.0f);
        else if (key == "reset")
        {
            // Back to how a fresh slot starts (Tom, 1 Jan 2027: start each effect from scratch, then name it once it sounds right):
            // its name, colour, which effect it holds with every setting, and a flat EQ in front. Whether it is on, where it is
            // sent (main, monitors, fills, the recording mix, its in-ear levels), its Duck and every channel's send to it stay as
            // they are. A loaded song's own effect for the slot goes (as Remove FX does; the song's file is untouched), or the
            // effect heard would be the song's and not the fresh one.
            const auto was = e;
            e = defaultMixerSetup().fx[(size_t) i];
            e.on = was.on;
            e.removed = was.removed && ! was.on;
            e.returnDb = was.returnDb;
            e.monDb = was.monDb;
            e.earDb = was.earDb;
            e.fillDb = was.fillDb;
            e.recDb = was.recDb;
            e.duckKey = was.duckKey;
            e.duckDb = was.duckDb;
            e.duckThreshDb = was.duckThreshDb;
            e.duckReleaseMs = was.duckReleaseMs;
            mixer.clearSongFx (i);
            answer = "FX " + juce::String (i + 1) + " is as a fresh slot starts. Save the act to keep it that way.";
        }
        else if (key == "mon0")         e.monDb[0] = db (mixOffDb, 10.0f);
        else if (key == "mon1")         e.monDb[1] = db (mixOffDb, 10.0f);
        else if (key.startsWith ("fill") && key.length() == 5 && key[4] >= '0' && key[4] < '0' + numMixFills)
                                        e.fillDb[(size_t) (key[4] - '0')] = db (mixOffDb, 10.0f);
        // The wet cuts left the page on 7 Dec 2026: an older page that still sends them moves the HPF and LPF of the effect's EQ.
        else if (key == "lowCut")       { e.eq.slots[0].setParam ("lowcut", juce::jlimit (20.0f, 400.0f, db (20.0f, 2000.0f))); }
        else if (key == "highCut")      { e.eq.slots[0].setParam ("highcut", juce::jlimit (2000.0f, 20000.0f, db (1000.0f, 20000.0f))); }
        else if (key == "recLevel")     e.recDb = db (mixOffDb, 12.0f);
        else if (key == "colour")
        {
            // The slot's own colour (Tom, 28 Dec 2026, as a channel's): one of channelColourWords, or "" for none. Looks only.
            const auto word = value.toString().trim();
            const int k = channelColourIndex (word);
            if (k < 0 && word.isNotEmpty())
                return "That is not one of the strip colours.";

            e.colour = k;
        }
        else if (key == "type")
        {
            // Which reverb or delay it is (18 Dec 2026, so the hall and studio delay can be tried from the board's screen):
            // the same as the laptop's Type box. A song's own effect changes in the song's copy, the act's is left alone.
            const auto type = value.toString().toStdString();
            if (std::find (mixerFxChoices().begin(), mixerFxChoices().end(), type) == mixerFxChoices().end())
                return "A mixer effect cannot be \"" + value.toString() + "\".";

            if (! mixer.effectNow (i).slots.empty() && mixer.effectNow (i).slots[0].type == type)
                return {};

            fx::SlotModel slot;
            slot.type = type;

            if (mixer.hasSongFx (i))
            {
                fx::ChainModel m;
                m.slots = { slot };
                mixer.setSongFx (i, m);
                return {};
            }

            e.effect.slots = { slot };
        }
        else if (key == "spatial")
        {
            // Tom's front, middle, back and room reverbs (28 Dec 2026; docs/mixer.md, "Front, back and room reverbs"): the slot
            // becomes that one, a starting point. A song's own effect in this slot changes in the song's copy, as a Type does.
            const int role = spatialRoleOf (value.toString());
            if (role < 0)
                return "A reverb's place is front, mid, back or room.";

            const auto actEffect = e.effect;
            startSpatialReverb (e, i, role);
            if (mixer.hasSongFx (i))
            {
                mixer.setSongFx (i, e.effect);
                e.effect = actEffect;           // the EQ and name are the act's; the reverb is the song's
            }
        }
        else                            return "A mixer effect has no \"" + key + "\".";

        mixer.setFx (i, e);
        return {};
    }

    // One setting of one block: a channel's strip, an output's chain, a mixer effect or the EQ in front of it.
    if (op == "mix.param")
    {
        const auto where = c.getProperty ("where", {}).toString();
        const int i = (int) c.getProperty ("i", -1), slot = (int) c.getProperty ("slot", -1);
        const auto id = c.getProperty ("id", {}).toString();
        const float v = (float) (double) value;

        if (where == "ch" && i >= 0 && i < numMixChannels)
        {
            auto ch = now.channel[(size_t) i];
            if (slot >= numStripBlocks && slot != stripDeEsser)
                return "That effect is not there any more.";
            // The EQ's place: its switch is the place's own; every other setting is the equaliser's that is in use (28 Dec 2026).
            const int held = slot == stripEq && id != "on" ? eqSlotFor (ch.eqKind) : slot;
            if (const auto error = setInModel (ch.strip, held, id, v); error.isNotEmpty())
                return error;
            mixer.setChannel (i, ch);
            return {};
        }

        if (where == "rec")
        {
            auto r = now.rec;
            if (const auto error = setInModel (r.chain, slot, id, v); error.isNotEmpty())
                return error;
            mixer.setRecord (r);
            return {};
        }

        if (where == "out" && i >= 0 && i < numMixOutputs)
        {
            auto out = now.output[(size_t) i];
            if (const auto error = setInModel (out.chain, slot, id, v); error.isNotEmpty())
                return error;
            mixer.setOutput (i, out);
            return {};
        }

        if ((where == "fx" || where == "fxeq") && i >= 0 && i < numMixFx)
        {
            if (where == "fx")
            {
                // A song's own reverb or delay is edited in the song's copy; the venue's is left alone.
                auto m = mixer.effectNow (i);
                if (const auto error = setInModel (m, slot, id, v); error.isNotEmpty())
                    return error;

                if (mixer.hasSongFx (i))
                {
                    mixer.setSongFx (i, m);
                    return {};
                }

                auto e = now.fx[(size_t) i];
                e.effect = m;
                mixer.setFx (i, e);
                return {};
            }

            auto e = now.fx[(size_t) i];
            if (const auto error = setInModel (e.eq, slot, id, v); error.isNotEmpty())
                return error;
            mixer.setFx (i, e);
            return {};
        }

        return "That part of the mixer is not there.";
    }

    // The EQ curve's live picture: look at one channel or output (asked again every couple of seconds while the curve is on a screen).
    if (op == "mix.rta")
    {
        const auto where = c.getProperty ("where", {}).toString();
        const int i = (int) c.getProperty ("i", -1);
        const bool before = (bool) c.getProperty ("before", false);

        if (where == "off")
            mixer.lookAt (Mixer::Look::nothing, 0, false);
        else if (where == "ch" && i >= 0 && i < numMixChannels)
            mixer.lookAt (Mixer::Look::channel, i, before);
        else if (where == "out" && i >= 0 && i < numMixOutputs)
            mixer.lookAt (Mixer::Look::output, i, before);
        else
            return "The live picture can look at a channel (\"ch\") or an output (\"out\"), or be switched \"off\".";

        if (c.hasProperty ("fast"))             // Fast or Slow (8 Dec 2026). Since 16 Dec 2026 the page draws both and no longer says; the word is still taken
            mixer.setPictureFast ((bool) c.getProperty ("fast", false));

        return {};
    }

    // A channel's name (4 Dec 2026): the act's own, or what it is called while the loaded song is loaded.
    if (op == "mix.name")
    {
        const auto name = c.getProperty ("name", {}).toString().replaceCharacters ("/=[]\r\n", "      ").trim().substring (0, 40);

        // One of the mixer's effect slots (Tom, 28 Dec 2026: the slots are his to name): "f" in place of "c". Saved with the act.
        if (c.hasProperty ("f"))
        {
            const int f = (int) c.getProperty ("f", -1);
            if (f < 0 || f >= numMixFx)
                return "There is no mixer effect with that number.";
            if (name.isEmpty())
                return "Type a name first.";

            auto e = mixer.setup().fx[(size_t) f];
            e.name = name;
            mixer.setFx (f, e);
            answer = "Effect " + juce::String (f + 1) + " is now \"" + name + "\". Save the act to keep it.";
            return {};
        }

        const int i = (int) c.getProperty ("c", -1);
        if (i < 0 || i >= numMixChannels)
            return "There is no channel with that number.";

        if ((bool) c.getProperty ("song", false))
        {
            answer = book.keepChannelName (i, name);      // an empty name puts the act's name back for this song
            return {};
        }

        if (name.isEmpty())
            return "Type a name first.";

        auto ch = mixer.setup().channel[(size_t) i];
        ch.name = name;
        mixer.setChannel (i, ch);
        answer = "Channel " + juce::String (i + 1) + " is now \"" + name + "\". Save the act to keep it.";
        return {};
    }

    // Tom's own fader banks (5 Dec 2026): "i" is the bank (one past the last makes a new one), with its name and faders,
    // or "remove". A bank only says which faders the page draws together, so nothing that is heard changes.
    if (op == "mix.bank")
    {
        auto banks = mixer.faderBanks();
        const int i = (int) c.getProperty ("i", -1);

        if (i < 0 || i > (int) banks.size())
            return "There is no fader bank with that number.";

        if ((bool) c.getProperty ("remove", false))
        {
            if (i >= (int) banks.size())
                return "There is no fader bank with that number.";

            const auto name = banks[(size_t) i].name;
            banks.erase (banks.begin() + i);
            mixer.setFaderBanks (banks);
            answer = "Fader bank \"" + name + "\" removed. Save the act to keep it that way.";
            return {};
        }

        if (i >= faderbanks::maxBanks)
            return "There is room for " + juce::String (faderbanks::maxBanks) + " fader banks. Remove one first.";

        faderbanks::Bank bank;
        bank.name = faderbanks::cleanName (c.getProperty ("name", {}).toString());
        if (bank.name.isEmpty())
            return "Type a name first.";

        const auto items = c.getProperty ("items", {});
        if (! items.isArray() || items.size() == 0)
            return "Pick at least one fader for the bank.";
        if (items.size() > faderbanks::maxFaders)
            return "A bank holds up to " + juce::String (faderbanks::maxFaders) + " faders.";

        for (int k = 0; k < items.size(); ++k)
        {
            faderbanks::Fader f;
            if (! faderbanks::fromPageKey (items[k].toString(), Mixer::faderLimits(), f))
                return "There is no fader called '" + items[k].toString().substring (0, 12) + "'.";
            if (std::find (bank.faders.begin(), bank.faders.end(), f) != bank.faders.end())
                return "A fader can be in a bank once.";
            bank.faders.push_back (f);
        }

        const bool isNew = i == (int) banks.size();
        if (isNew) banks.push_back (bank); else banks[(size_t) i] = bank;
        mixer.setFaderBanks (banks);
        answer = "Fader bank \"" + bank.name + "\" " + (isNew ? "made" : "changed") + ". Save the act to keep it.";
        return {};
    }

    if (op == "mix.preset")
    {
        const auto kind = c.getProperty ("kind", {}).toString();
        const auto name = c.getProperty ("name", {}).toString();

        if (kind == "act")          return mixer.loadAct (name);
        if (kind == "monitors")     return mixer.loadMonitors (name);
        if (kind == "venue")        // the safe way: fades in, never jumps up; "last" = as it was left last time, not as saved
        {
            listsRead = false;
            const auto line = (bool) c.getProperty ("last", false) ? mixer.loadVenueLastTime (name) : mixer.loadVenue (name);
            if (! line.contains ("loaded"))
                return line;            // no such venue, or no last-time copy of it
            answer = line;
            return {};
        }

        return "There is no kind of preset called \"" + kind + "\".";
    }

    if (op == "mix.save")
    {
        const auto kind = c.getProperty ("kind", {}).toString();
        const auto name = juce::File::createLegalFileName (c.getProperty ("name", {}).toString().trim());

        if (name.isEmpty())
            return "Type a name to save it under first.";

        if (kind != "act" && kind != "venue" && kind != "monitors")
            return "There is no kind of preset called \"" + kind + "\".";

        const auto error = kind == "act" ? mixer.saveAct (name) : kind == "venue" ? mixer.saveVenue (name) : mixer.saveMonitors (name);

        if (error.isEmpty())
            answer = "Saved the " + juce::String (kind == "act" ? "act" : kind == "venue" ? "venue" : "monitor set-up") + " \"" + name + "\".";

        return error;
    }

    if (op == "mix.forget")     // delete a saved act, venue or monitor set-up: moved into "Deleted" beside it, never destroyed (Tom, 8 Dec 2026)
    {
        const auto kind = c.getProperty ("kind", {}).toString();
        const auto name = c.getProperty ("name", {}).toString();

        if (kind != "act" && kind != "venue" && kind != "monitors")
            return "There is no kind of preset called \"" + kind + "\".";

        const auto error = mixer.removePreset (kind == "act" ? Mixer::Preset::act : kind == "venue" ? Mixer::Preset::venue : Mixer::Preset::monitors, name);
        listsRead = false;

        if (error.isEmpty())
            answer = "Deleted the " + juce::String (kind == "act" ? "act" : kind == "venue" ? "venue" : "monitor set-up") + " \"" + name + "\". A copy is kept in the folder Deleted beside it.";

        return error;
    }

    if (op == "mix.keepFx")
    {
        // "default": true writes it into Default sounds, for every song with none of its own in that slot (the page's Save as default, 1 Jan 2027).
        answer = book.keepMixerEffect ((int) c.getProperty ("f", -1), (bool) c.getProperty ("default", false));
        return {};
    }

    return "unknown";
}

juce::String RemoteApi::doBreak (const juce::String& op, const juce::var& c, juce::var& answer)
{
    auto& music = engine.breakMusic();

    if (op == "break.play")
    {
        const auto name = c.getProperty ("name", {}).toString();
        return music.play (name.isNotEmpty() ? name : music.mixName(), (bool) c.getProperty ("fromStart", false));
    }

    // Bluetooth on its own fader.
    if (op == "bt.on")          return engine.bluetooth().setOn ((bool) c.getProperty ("on", false));

    if (op == "bt.level")
    {
        engine.bluetooth().setLevelDb ((float) (double) c.getProperty ("value", (double) engine.bluetooth().levelDb()));
        return {};
    }

    if (op == "break.stop")     { music.stop(); return {}; }
    if (op == "break.up")       { music.bringUp(); return {}; }
    if (op == "break.down")     { music.fadeDown(); return {}; }

    if (op == "break.level")
    {
        music.setLevelDb ((float) (double) c.getProperty ("value", (double) music.levelDb()));
        return {};
    }

    if (op == "break.set")
    {
        const auto key = c.getProperty ("key", {}).toString();
        const auto value = c.getProperty ("value", 0.0);
        auto s = music.settings();

        if (key == "fadeDown")          s.fadeDownSeconds = (double) value;
        else if (key == "fadeUp")       s.fadeUpSeconds = (double) value;
        else if (key == "onSwitch")     s.onSwitch = (bool) value;
        else if (key == "onSong")       s.onSong = (bool) value;
        else if (key == "onSound")      s.onSound = (bool) value;
        else if (key == "soundDb")      s.soundDb = (float) (double) value;
        else                            return "The break music has no \"" + key + "\".";

        music.setSettings (s);      // which limits every figure
        return {};
    }

    // The knob (ENC 5), as the buttons on the Mixer tab work it.
    if (op == "knob")
    {
        const auto what = c.getProperty ("do", {}).toString();
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        auto& knob = engine.venueKnob();

        if (what == "left")         answer = knob.turn (-1, nowMs);
        else if (what == "right")   answer = knob.turn (1, nowMs);
        else if (what == "push")    answer = knob.push (nowMs);
        else if (what == "hold")    answer = knob.hold (nowMs);
        else                        return "The knob can go left or right, be pushed or be held.";

        return {};
    }

    if (op == "tuner.on")
    {
        engine.tuner().setOn ((bool) c.getProperty ("on", false));
        return {};
    }

    if (op == "tuner.set")
    {
        const auto key = c.getProperty ("key", {}).toString();
        const auto value = c.getProperty ("value", 0.0);
        auto& tuner = engine.tuner();

        if (key == "socket")            tuner.setSocket ((int) value);
        else if (key == "reference")    tuner.setReference ((double) value);
        else if (key == "mutes")        tuner.setMutes ((bool) value);
        else if (key == "fullScreen")   tuner.setFillsScreen ((bool) value);
        else if (key == "monitors")     tuner.setMonitorsKeepGuitars ((bool) value);
        else if (key == "silence")
        {
            Tuner::Silence how;

            if (! Tuner::silenceFromWord (value.toString(), how))
                return juce::String ("The tuner can silence \"guitars\", \"main\" or \"nothing\".");

            tuner.setSilence (how);
        }
        else if (key == "channel")
        {
            const auto name = c.getProperty ("name", {}).toString();

            if (name.trim().isEmpty())
                return juce::String ("Which channel?");

            engine.setTunerChannelSilent (name, (bool) value);
        }
        else                            return "The tuner has no \"" + key + "\".";

        return {};
    }

    return "unknown";
}

juce::var RemoteApi::command (const juce::var& c)
{
    const auto op = c.getProperty ("op", {}).toString();
    juce::var answer, logAnswer;
    juce::String error = "unknown";

    // The carry lock: locked, the phone can read the rig and ask to unlock, and does nothing else.
    if (op == "lock.set")
    {
        auto& lock = engine.rigLock();
        const bool wantLocked = (bool) c.getProperty ("on", false);
        const auto why = wantLocked ? lock.lock ("the phone") : juce::String();

        if (! wantLocked)
            lock.unlock ("the phone");

        if (why.isNotEmpty())
            return failed (why);

        ++done;
        listsRead = false;

        if (onRigChanged != nullptr)
            onRigChanged();

        return ok();
    }

    if (engine.rigLock().isLocked() && op != "report")
    {
        engine.rigLock().noteTurnedAway();
        return failed ("The rig is locked. Hold Unlock to carry on.");
    }

    // Gig mode (docs/gig-mode.md): the Rig screen's switch, and every order that would change a saved set-up refused while it is on.
    if (op == "gig.set")
    {
        engine.gigMode().set ((bool) c.getProperty ("on", false));
        engine.gigMode().saveTo (gigModeFile);
        ++done;

        if (onRigChanged != nullptr)
            onRigChanged();

        return ok (engine.gigMode().isOn() ? "Gig mode on: set-ups cannot be changed. Everything you play and mix with works as normal."
                                           : "Gig mode off: set-ups can be changed again.");
    }

    if (const auto why = engine.gigMode().refuses (op, c); why.isNotEmpty())
        return failed (why);

    // The rig's own Wi-Fi password (Tom, 13 Dec 2026; docs/rig-wifi.md): shown and changed ONLY on the rig's own screen. The
    // server marks a request that came from this computer with "_here" (and takes the word away from any other), so a tablet
    // or phone, or anyone else on the home Wi-Fi, never sees it or changes it. Nothing here is kept, logged or put in the state.
    if (op == "wifi.show" || op == "wifi.password" || op == "wifi.hotspot" || op == "wifi.home")
    {
        if (! (bool) c.getProperty ("_here", false))
            return failed (op == "wifi.hotspot" || op == "wifi.home" ? "The rig's Wi-Fi is switched only on the rig's own screen."
                                                                    : "The Wi-Fi password is shown and changed only on the rig's own screen.");

        // Tom's buttons (13 Dec 2026): the hotspot now, home Wi-Fi now. The home Wi-Fi stays automatic otherwise; the hotspot
        // button is a test of up to 4 hours that comes back by itself (rule 3), and every start is automatic again.
        if (op == "wifi.hotspot" || op == "wifi.home")
        {
            const bool on = op == "wifi.hotspot";
            const auto why = wifiSwitch != nullptr ? wifiSwitch (on) : rigwifi::switchHere (on);

            if (why.isNotEmpty())
                return failed (why);

            return ok (on ? "The rig's own Wi-Fi comes on in a few seconds. Join GigRig on the tablet. Back to home Wi-Fi undoes it (and it goes back by itself after 4 hours, or at the next start)."
                          : "Looking for the home Wi-Fi (about 15 seconds). If it is not there, the rig's own Wi-Fi comes straight back.");
        }

        if (op == "wifi.show")
        {
            const auto secret = wifiShow != nullptr ? wifiShow() : rigwifi::showHere();

            if (! secret.ok)
                return failed (secret.error);

            auto result = ok();
            auto* o = result.getDynamicObject();
            o->setProperty ("name", secret.name);
            o->setProperty ("password", secret.password);
            o->setProperty ("code", secret.codeBase64);
            return result;
        }

        bool restarting = false;
        const auto pw = c.getProperty ("password", {}).toString();
        const auto problem = rigwifi::passwordProblem (pw);
        const auto why = problem.isNotEmpty() ? problem
                       : wifiSet != nullptr ? wifiSet (pw, restarting) : rigwifi::setHere (pw, restarting);

        if (why.isNotEmpty())
            return failed (why);

        return ok (restarting ? "Password changed. The hotspot starts again with it in a few seconds: join it again with the new password."
                              : "Password changed. The hotspot uses it from its next start.");
    }

    // A touch on the board's own screen: lights a dimmed main screen up for a while (docs/brightness.md). Nothing a window shows changes.
    if (op == "bright.wake")
    {
        if (bright != nullptr)
            bright->wake (juce::Time::currentTimeMillis());

        return ok();
    }

    // A Switches page is open on a screen: feet pick a switch to edit and play nothing (asked again every second).
    if (op == "feet.pick")
    {
        pedalInput.pickSwitches ((bool) c.getProperty ("on", false));
        return ok();
    }

    // The board check's page (asked again every second while it is open): nothing a window shows changes.
    if (op.startsWith ("bring."))
    {
        if (const auto e = doBoardCheck (op, c, answer); e != "unknown")
            return e.isNotEmpty() ? failed (e) : ok (answer.isString() ? answer.toString() : juce::String());
    }

    if (op == "pedal")
    {
        pedal ((int) c.getProperty ("sw", -1), (bool) c.getProperty ("down", false));
        return ok();
    }

    if (op == "looper.clearAll")
    {
        engine.looper().clearAll();
        error = {};
    }
    else if (op == "report")
    {
        answer = wholeReport != nullptr ? wholeReport() : juce::String();
        error = {};
    }
    else if (op.startsWith ("song.") || op.startsWith ("layout."))  error = doSongs (op, c, answer);
    else if (op.startsWith ("fx."))                                 error = doEffects (op, c, answer);
    else if (op.startsWith ("break.") || op.startsWith ("bt.") || op.startsWith ("tuner.") || op == "knob")              error = doBreak (op, c, answer);
    else if (op.startsWith ("pages."))                              error = doPages (op, c, answer);
    else if (op.startsWith ("book."))                               error = doBook (op, c, answer);
    else if (op.startsWith ("exp."))                                error = doExpression (op, c, answer);
    else if (op.startsWith ("stomp."))                              error = doStomp (op, c, answer);
    else if (op.startsWith ("tune."))                               error = doTune (op, c, answer);
    else if (op.startsWith ("audio."))                              error = doAudio (op, c, answer);
    else if (op.startsWith ("mix."))
    {
        // A fader, mute, pan or send moved while a soundcheck is recorded again is remembered for the next pass (MixMoves).
        juce::String control;
        float was = 0.0f, is = 0.0f;

        if (op == "mix.ch" || op == "mix.fx")
            control = (op == "mix.ch" ? "ch " + juce::String ((int) c.getProperty ("c", -1)) : "fx " + juce::String ((int) c.getProperty ("f", -1)))
                        + " " + c.getProperty ("key", {}).toString();

        const bool remembered = control.isNotEmpty() && engine.moveValue (control, was);
        error = doMixer (op, c, answer);

        if (error.isEmpty() && remembered && engine.moveValue (control, is) && is != was)
            engine.mixMoves().note (control, was, is);
    }
    else if (op.startsWith ("rec."))                                error = doRecord (op, c, answer);
    else if (op.startsWith ("recs.") || op.startsWith ("check.") || op.startsWith ("master."))   error = doRecordings (op, c, answer);
    else if (op.startsWith ("backup.") || op == "notes.set")        error = doBackup (op, c, answer);
    else if (op == "start.reset")       // the start-up check's Check again: every socket starts unheard
    {
        engine.resetInputHeld();
        error = {};
    }
    else if (op == "health.log")        // the Rig screen's History card: the last days the rig ran (docs/health-warning.md)
    {
        const auto now = juce::Time::currentTimeMillis();
        auto* o = obj();
        juce::Array<juce::var> rows;

        if (healthLog != nullptr)
        {
            const auto t = healthLog->trend (now);
            o->setProperty ("text", t.text);
            o->setProperty ("rising", t.rising);

            for (const auto& d : healthLog->days (14))
            {
                auto* r = obj();
                r->setProperty ("d", d.date);
                r->setProperty ("h", tidy (d.seconds / 3600.0));
                r->setProperty ("drop", d.trouble());
                r->setProperty ("hot", d.hot);
                r->setProperty ("peak", d.peak);
                r->setProperty ("starts", d.starts);
                r->setProperty ("crash", d.crashes);
                r->setProperty ("test", d.test);
                rows.add (juce::var (r));
            }
        }

        o->setProperty ("can", healthLog != nullptr);
        o->setProperty ("days", rows);
        logAnswer = juce::var (o);
        error = {};
    }
    else if (op == "screens.send")      // the Switch screens tab's tick, from afar (so the board's screens can be tested with nobody at the window)
    {
        if (screensSend == nullptr)
            error = "The switch screens are not running in this window.";
        else
        {
            answer = screensSend ((bool) c.getProperty ("on", false));
            error = {};
        }
    }
    else if (op == "health.testDay")    // a day of deliberate crashes and restarts is left out of the Trend (18 Dec 2026); its counts stay
    {
        const auto day = c.getProperty ("d", juce::var()).toString();
        const bool dated = day.isEmpty() || (day.length() == 10 && day.containsOnly ("0123456789-"));

        if (healthLog == nullptr)
            error = "The health history is not running in this window.";
        else if (! dated)
            error = "A day is written like 2026-12-18.";
        else if (! healthLog->markTest (juce::Time::currentTimeMillis(), day, (bool) c.getProperty ("on", true)))
            error = "The rig did not run on that day.";
        else
            error = {};
    }
    else if (op == "health.test")       // shows the warning chip for ten seconds with the word TEST; nothing is counted
    {
        if (healthLog == nullptr)
            error = "The health warning is not running in this window.";
        else
        {
            healthLog->showSample (juce::Time::currentTimeMillis());
            error = {};
        }
    }
    else if (op == "clock.shift" || op == "clock.reset")    // the screens' clock, shifted by hand; the computer's own clock is never touched
    {
        const int to = op == "clock.reset" ? 0 : juce::jlimit (-rigclock::maxShift, rigclock::maxShift, rigclock::shiftMinutes() + (int) c.getProperty ("min", 0));

        if (! rigclock::setShift (to))
            error = "The clock's setting could not be saved.";
        else
        {
            answer = "The clock shows " + rigclock::text (rigclock::minutesNow (juce::Time::currentTimeMillis()))
                   + (to == 0 ? juce::String (", the computer's own time.") : ", " + juce::String (std::abs (to)) + (std::abs (to) == 1 ? " minute " : " minutes ") + (to > 0 ? "ahead of" : "behind") + " the computer's own time.");
            error = {};
        }
    }
    else if (op == "bright.mode" || op == "bright.set")     // how bright the board's screens are (docs/brightness.md)
    {
        if (bright == nullptr)
            error = "The screens' brightness is not run from this window.";
        else if (op == "bright.mode")
        {
            const int mode = Brightness::modeFromWord (c.getProperty ("mode", "").toString());

            if (mode < 0)
                error = "That is not one of Day, Night and Saver.";
            else
            {
                bright->setMode (mode);
                const auto b = bright->settings();
                answer = Brightness::modeLabel (mode) + ": main screen " + juce::String (b.main[(size_t) mode]) + ", switch screens " + juce::String (b.switches[(size_t) mode]) + ".";
                error = {};
            }
        }
        else
        {
            const auto what = c.getProperty ("what", "").toString();
            const auto value = c.getProperty ("value", juce::var());
            auto b = bright->settings();
            error = {};

            if (what == "main" || what == "sw")
                bright->setLevel (what == "main", juce::roundToInt ((double) value));
            else if (what == "wake")        { b.wake = (bool) value; bright->setSettings (b); }
            else if (what == "wakeSec")     { b.wakeSeconds = juce::roundToInt ((double) value); bright->setSettings (b); }
            else if (what == "nightAt")     { b.nightMinutes = juce::roundToInt ((double) value); bright->setSettings (b); }
            else if (what == "saverAuto")   { b.saverByWire = (bool) value; bright->setSettings (b); }
            else if (what == "lat")         { b.latitude = (double) value; bright->setSettings (b); }
            else if (what == "lon")         { b.longitude = (double) value; bright->setSettings (b); }
            else if (what == "auto")
            {
                int found = -1;

                for (int i = 0; i < Brightness::numNightBys; ++i)
                    if (value.toString() == Brightness::nightByWord (i))
                        found = i;

                if (found < 0)
                    error = "Night by itself is one of off, sunset and time.";
                else
                {
                    b.nightBy = found;
                    bright->setSettings (b);
                }
            }
            else if (what == "mainHow" || what == "swHow")
            {
                // Only the three ways built in can be chosen from a screen: the page can never name a program to run.
                const bool mainScreen = what == "mainHow";
                int found = -1;

                for (int i = 0; i < (mainScreen ? (int) Brightness::numMainHows : (int) Brightness::numSwitchHows); ++i)
                    if (value.toString() == (mainScreen ? Brightness::mainHowWord (i) : Brightness::switchHowWord (i)))
                        found = i;

                if (found < 0)
                    error = "That is not a way of dimming this build knows.";
                else
                {
                    (mainScreen ? b.mainHow : b.switchHow) = found;
                    bright->setSettings (b);
                }
            }
            else
                error = "Nothing called \"" + what + "\" can be set for the screens' brightness.";
        }
    }
    else if (op == "recover.keep")      // crash recovery: keep finished loops on the drive, or not (docs/crash-recovery.md)
    {
        if (recover == nullptr)
            error = "Crash recovery is not running in this window.";
        else
        {
            const bool on = (bool) c.getProperty ("on", true);
            recover->setKeepLoops (on);
            answer = on ? "Finished loops are kept, ready to come back after a crash."
                        : "Loops are not kept: after a crash the song comes back, the loops do not.";
            error = {};
        }
    }

    else if (op == "rig.off")           // the Rig screen's Shut down (docs/remote.md, "Shut down")
        error = doShutDown (c, answer);
    else if (op == "spare.mark")        // the spare drive: copy the system as it is now to it (docs/spare-drive.md)
    {
        // Nothing in the order is read: there is one thing to start, and the rig knows what it is.
        error = spare == nullptr ? juce::String ("There is no spare drive on this computer.")
                                 : spare->markGood (juce::Time::currentTimeMillis(), engine.mixer().recorder().isRecording(), engine.soundcheck().isPlaying());

        if (error.isEmpty())
            answer = "Copying to the spare drive. It takes a few minutes; carry on, but not during a set.";
    }

    if (error == "unknown")
        return failed ("This build of the rig does not know \"" + op + "\". The page may be newer than the rig.");

    if (error.isNotEmpty())
        return failed (error);

    // The EQ curve's live picture asks again every couple of seconds and changes nothing a window shows.
    if (op == "mix.rta")
        return ok ({});

    ++done;
    listsRead = false;

    if (onRigChanged != nullptr && op != "report" && op != "stomp.hit" && op != "layout.of" && op != "layout.check" && op != "health.log" && op != "audio.tests" && op != "book.get" && op != "master.peaks"
        && ! op.startsWith ("tune."))      // the Tune vocal page changes nothing the laptop's tabs show
        onRigChanged();

    auto result = ok (answer.isString() ? answer.toString() : juce::String());

    if (op == "layout.of")
        result.getDynamicObject()->setProperty ("layout", answer);

    if (op == "layout.check")
    {
        result.getDynamicObject()->setProperty ("dangers", answer["dangers"]);
        result.getDynamicObject()->setProperty ("fresh", answer["fresh"]);
    }

    if (op == "health.log")
        result.getDynamicObject()->setProperty ("log", logAnswer);

    if (op == "audio.tests")
        result.getDynamicObject()->setProperty ("tests", answer);

    if (op == "book.get")
        result.getDynamicObject()->setProperty ("chart", answer);

    if (op == "master.peaks")
        result.getDynamicObject()->setProperty ("master", answer);

    if (op == "book.save")
        result.getDynamicObject()->setProperty ("book", answer);

    if (op == "tune.list" || op == "tune.lines")
        result.getDynamicObject()->setProperty ("answer", answer);

    return result;
}

} // namespace gigrig
