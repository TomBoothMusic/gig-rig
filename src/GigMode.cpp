#include "GigMode.h"

namespace gigrig
{

bool GigMode::changesSetUp (const juce::String& op, const juce::var& c)
{
    // Every order that keeps something on the disk, or changes what a saved set-up is made of, by name.
    static const juce::StringArray never {
        // the looper's layout (Build) and every switch's job (Switches)
        "layout.save", "layout.saveAs", "layout.forget", "layout.try", "feet.pick",
        "fx.switches", "fx.keepSwitches", "fx.forgetSwitches", "fx.bassSetup",
        // songs and effect presets: saving, deleting, renaming, what a song holds
        "song.new", "song.keep", "song.program", "song.looper",
        "fx.save", "fx.update", "fx.add", "fx.remove", "fx.move", "fx.swap", "fx.stack", "fx.text", "fx.enabled",
        // the mixer's saved set-ups, names, banks, order of blocks, the mixer on or off
        "mix.save", "mix.forget", "mix.name", "mix.keepFx", "mix.bank", "mix.order", "mix.on", "mix.direct",
        // the recordings: deleting
        "recs.delete", "recs.clear",
        // the rig's own settings
        "backup.restore", "wifi.password", "spare.mark", "recover.keep", "clock.shift", "clock.reset", "bright.set",
        "pages.set", "pages.mode", "pages.forget",
        // the expression pedal's learned set-up (18 Dec 2026); Shut down (rig.off) is never refused
        "exp.learn", "exp.done", "exp.swap", "exp.forget",
        // the songbook (19 Dec 2026): deleting, importing and a song's own rig song. Words, chords, key, zoom, folders and
        // setlists can still be changed at a gig: a request or a wrong chord cannot wait.
        "book.remove", "book.upload", "book.own",
        // the stomp's presets and a song's stomp line (21 Dec 2026); its knobs still turn
        "stomp.save", "stomp.song",
        // the studio work of 28 Dec 2026 (bug check): writing or deleting a master, a soundcheck's new recording, a tuned vocal,
        // and the two windows that put a recording in place of the live main mix on OUT 1 and 2 (the master player, Tune vocal's
        // player), so a stray tap at a gig can never swap the room's sound for a recording
        "master.open", "master.rec", "master.discard", "check.rec", "check.discard", "tune.play", "tune.keep", "tune.back", "tune.use", "recs.client",
    };

    if (op.startsWith ("audio."))       // the interface, its rate and buffer, its tests
        return true;

    if (never.contains (op))
        return true;

    // Which socket a channel or an output is on, and a channel made stereo: the wiring of a set-up.
    const auto key = c.getProperty ("key", {}).toString();

    if (op == "mix.ch" && (key == "socket" || key == "link" || key == "iem"))
        return true;

    if (op == "mix.out" && (key == "socket" || key == "mono"))
        return true;

    // The master chain's order is the act's (like mix.order), and Studio puts the recording mix on OUT 1 and 2 in place of the main mix.
    if (op == "rec.set" && (key == "order" || key == "studio"))
        return true;

    return false;
}

juce::String GigMode::refuses (const juce::String& op, const juce::var& c)
{
    if (! isOn() || ! changesSetUp (op, c))
        return {};

    ++away;
    return "Gig mode is on, so set-ups cannot be changed. Turn it off on the Rig screen first.";
}

juce::File GigMode::stateFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig").getChildFile ("gig-mode.txt");
}

void GigMode::saveTo (const juce::File& file) const
{
    file.getParentDirectory().createDirectory();
    file.replaceWithText (juce::String ("gig = ") + (isOn() ? "on" : "off") + "\n");
}

void GigMode::loadFrom (const juce::File& file)
{
    if (! file.existsAsFile())
        return;

    for (const auto& line : juce::StringArray::fromLines (file.loadFileAsString()))
        if (line.upToFirstOccurrenceOf ("=", false, false).trim() == "gig")
            on.store (line.fromFirstOccurrenceOf ("=", false, false).trim() == "on");
}

juce::String GigMode::reportText() const
{
    return "Gig mode (set-ups cannot be changed from the screens): " + juce::String (isOn() ? "ON" : "off") + ". Set-up changes turned away since the app started: "
           + juce::String (away) + ". Switched " + juce::String (times) + " time" + (times == 1 ? "" : "s") + " since the app started.\n";
}

} // namespace gigrig
