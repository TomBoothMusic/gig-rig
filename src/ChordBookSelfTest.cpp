#include "ChordBook.h"
#include "AudioEngine.h"
#include "GigMode.h"
#include "Launch.h"
#include "Pedal.h"
#include "RemoteApi.h"
#include "SongBook.h"

#include <functional>

// Checks for the songbook inside the rig (19 Dec 2026, docs/songbook.md), run by the automatic builds: chords and keys
// moved, a song file read and written, the chart as the screen draws it, folders and setlists, the auto scroll's clock,
// the PAGE switch's four jobs, a Songbook Pro backup brought in, and a web page's song read. Every word of every song
// in here is made up for the check.

namespace gigrig
{

namespace
{
    juce::String partsText (const juce::var& line)
    {
        juce::String t;

        if (const auto* parts = line["parts"].getArray())
            for (const auto& p : *parts)
                t << "<" << p[0].toString() << ">" << p[1].toString();

        return t;
    }

    /** As partsText, with what is no chord (a bar line, x4, a note) in {curly brackets}. */
    juce::String marksText (const juce::var& line)
    {
        juce::String t;

        if (const auto* parts = line["parts"].getArray())
            for (const auto& p : *parts)
            {
                const bool mark = p.size() > 2;
                t << (mark ? "{" : "<") << p[0].toString() << (mark ? "}" : ">") << p[1].toString();
            }

        return t;
    }

    juce::String kinds (const juce::var& lines)
    {
        juce::String t;

        if (const auto* rows = lines.getArray())
            for (const auto& r : *rows)
                t << r["k"].toString();

        return t;
    }

    juce::MemoryBlock pretendBackup()
    {
        // The layout of a real Songbook Pro backup: a zip holding dataFile.txt, a version line and then JSON.
        const juce::String data = juce::String ("1.0\n") + R"({"songs":[
            {"Id":1,"name":"Paddock Gate","author":"The Check Band","content":"{c: Verse 1}\nThe [G]gate swings [D/F#]wide at [Em]dawn\n","key":7,"KeyShift":2,"Capo":0,"Duration":215,"Zoom":1.21,"type":1,"Deleted":false,"_folders":"[5,6]","midiOnLoad":"wAo=","NotesText":"","TempoInt":0},
            {"Id":2,"name":"Gone Song","author":"Nobody","content":"[C]gone","key":0,"KeyShift":0,"Capo":0,"Duration":0,"Zoom":1.0,"type":1,"Deleted":true,"_folders":"[]","midiOnLoad":null},
            {"Id":3,"name":"Tin Roof Rain","author":"The Check Band","content":"{title: Wrong Title}\n[Am]Rain on the [F]tin\n","key":9,"KeyShift":0,"Capo":3,"Duration":0,"Zoom":1.0,"type":1,"Deleted":false,"_folders":"[5]","midiOnLoad":null,"NotesText":"Start soft"},
            {"Id":4,"name":"A Scanned Page","author":"","content":"","key":0,"KeyShift":0,"Capo":0,"Duration":0,"Zoom":1.0,"type":2,"Deleted":false,"_folders":"[]","midiOnLoad":null},
            {"Id":5,"name":"Paddock Gate","author":"The Check Band","content":"[A]another of the same name\n","key":9,"KeyShift":0,"Capo":0,"Duration":0,"Zoom":1.0,"type":1,"Deleted":false,"_folders":"[]","midiOnLoad":null}],
          "sets":[
            {"details":{"Id":10,"name":"Hall Friday","date":"2026-12-20T00:00:00.000","Deleted":0},
             "contents":[{"Id":1,"Order":1,"SongId":1,"Deleted":0,"ItemType":1,"keyOfset":2,"Capo":0},{"Id":2,"Order":0,"SongId":3,"Deleted":0,"ItemType":1,"keyOfset":4,"Capo":3},{"Id":3,"Order":2,"SongId":2,"Deleted":0,"ItemType":1}]},
            {"details":{"Id":11,"name":"Old One","date":"2026-01-01T00:00:00.000","Deleted":1},"contents":[]}],
          "folders":[{"Id":5,"Name":"Solo Songs","Order":0,"Deleted":0},{"Id":6,"Name":"Duo Songs","Order":0,"Deleted":0}]})";

        juce::MemoryOutputStream zipped;
        {
            juce::ZipFile::Builder builder;
            builder.addEntry (new juce::MemoryInputStream (data.toRawUTF8(), data.getNumBytesAsUTF8(), true), 6, "dataFile.txt", juce::Time::getCurrentTime());
            builder.writeToStream (zipped, nullptr);
        }

        return zipped.getMemoryBlock();
    }
}

void runChordBookSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    // ---- chords and keys ----
    check (chords::looksLikeChord ("G") && chords::looksLikeChord ("F#m7") && chords::looksLikeChord ("Bb/D") && chords::looksLikeChord ("Cmaj7")
           && chords::looksLikeChord ("Asus4") && chords::looksLikeChord ("Dadd9") && chords::looksLikeChord ("E7(#9)") && chords::looksLikeChord ("N.C.")
           && chords::looksLikeChord ("Bm7b5") && chords::looksLikeChord ("G/B"),
           "songbook: chords are known as chords");
    check (! chords::looksLikeChord ("Go") && ! chords::looksLikeChord ("Bad") && ! chords::looksLikeChord ("Chorus") && ! chords::looksLikeChord ("Verse 1")
           && ! chords::looksLikeChord ("the") && ! chords::looksLikeChord ("") && ! chords::looksLikeChord ("Dad") && ! chords::looksLikeChord ("Fade"),
           "songbook: words are not taken for chords");
    check (chords::isChordLine ("G     D/F#    Em   | C  x2") && ! chords::isChordLine ("A day goes by") && ! chords::isChordLine ("| . . |"),
           "songbook: a line of chords is told from a line of words");
    check (chords::transposeChord ("G", 2, false) == "A" && chords::transposeChord ("D/F#", 2, false) == "E/G#" && chords::transposeChord ("Em7", 1, true) == "Fm7"
           && chords::transposeChord ("A", 1, true) == "Bb" && chords::transposeChord ("A", 1, false) == "A#" && chords::transposeChord ("Bbmaj7/D", -3, false) == "Gmaj7/B"
           && chords::transposeChord ("C", 12, false) == "C" && chords::transposeChord ("N.C.", 3, false) == "N.C." && chords::transposeChord ("hello", 3, false) == "hello",
           "songbook: a chord moves by semitones, its bass note with it, and anything else is left as written");

    {
        bool round = true;

        for (const auto* chord : { "C", "F#m", "Bb7", "Eb/G", "Asus2", "Dmaj7" })
            for (int by = 1; by < 12; ++by)
            {
                const auto there = chords::transposeChord (chord, by, true);
                const auto back = chords::transposeChord (there, 12 - by, false);
                round = round && chords::looksLikeChord (there) && chords::keyNumber (back) == chords::keyNumber (chord)
                              && chords::keyNumber (there) == (chords::keyNumber (chord) + by) % 12;
            }

        check (round, "songbook: up some semitones and down the same lands on the same note");
    }

    check (chords::transposeKey ("G", 2) == "A" && chords::transposeKey ("A", 1) == "Bb" && chords::transposeKey ("Em", 3) == "Gm" && chords::transposeKey ("", 3).isEmpty()
           && chords::keyUsesFlats ("F") && chords::keyUsesFlats ("Gm") && ! chords::keyUsesFlats ("E") && ! chords::keyUsesFlats ("Em"),
           "songbook: a key moves with the chords and says whether flats suit it");
    check (chords::clockText (225) == "3:45" && chords::clockText (0).isEmpty() && chords::clockSeconds ("3:45") == 225 && chords::clockSeconds ("3.05") == 185
           && chords::clockSeconds ("200") == 200 && chords::clockSeconds ("soon") == 0,
           "songbook: a song's time reads and writes as minutes and seconds");

    // ---- a song file ----
    Chart c;
    c.title = "Paddock Gate";
    c.artist = "The Check Band";
    c.key = "G";
    c.transpose = 2;
    c.capo = 0;
    c.seconds = 215;
    c.zoom = 120;
    c.pause = 6;
    c.program = 11;
    c.song = "Wicked Game";
    c.folders = { "Solo Songs", "Duo Songs" };
    c.body = "{comment: Verse 1}\nThe [G]gate swings [D/F#]wide at [Em]dawn\n\n{soc}\n[C]Home, [G]home\n{eoc}\n{sot}\ne|--3--|\n{eot}";

    {
        const auto back = Chart::fromText (c.toText());
        check (back.title == c.title && back.artist == c.artist && back.key == c.key && back.transpose == 2 && back.seconds == 215 && back.zoom == 120
               && back.pause == 6 && back.program == 11 && back.song == c.song && back.folders == c.folders && back.body == c.body,
               "songbook: a song written to its file reads back the same");

        const auto plain = Chart::fromText ("{t: Plain}\n{st: Somebody}\n[C]word\n{title: Second}\n");
        check (plain.title == "Plain" && plain.artist == "Somebody" && plain.body == "[C]word" && plain.pause == -1 && plain.zoom == 100,
               "songbook: a plain ChordPro file reads, short directives too, and the first title wins");
        check (c.wantedId() == "Paddock Gate - The Check Band" && Chart().wantedId() == "Untitled",
               "songbook: a song's file is named by its title and artist");
    }

    // ---- the chart as the screen draws it ----
    {
        const auto lines = c.lines();       // transpose 2, no capo: G becomes A
        const auto* rows = lines.getArray();
        check (rows != nullptr && rows->size() == 5
               && (*rows)[0]["k"].toString() == "h" && (*rows)[0]["text"].toString() == "Verse 1"
               && partsText ((*rows)[1]) == "<>The <A>gate swings <E/G#>wide at <F#m>dawn"
               && (*rows)[2]["k"].toString() == "b"
               && partsText ((*rows)[3]) == "<D>Home, <A>home" && (bool) (*rows)[3]["c"] && ! (bool) (*rows)[1]["c"]
               && (*rows)[4]["k"].toString() == "t" && (*rows)[4]["text"].toString() == "e|--3--|",
               "songbook: headings, words with moved chords, the chorus mark and tab come out as the screen draws them");

        Chart capo = c;
        capo.transpose = 2;
        capo.capo = 2;
        check (partsText ((*capo.lines().getArray())[1]) == "<>The <G>gate swings <D/F#>wide at <Em>dawn",
               "songbook: a capo lowers the shapes by as much as the key was raised");

        Chart flat = c;
        flat.transpose = 1;     // G up one is Ab: flats
        check (partsText ((*flat.lines().getArray())[1]).contains ("<Ab>") && partsText ((*flat.lines().getArray())[1]).contains ("<Eb/G>"),
               "songbook: a flat key is written with flats");

        Chart over;
        over.title = "Over";
        over.body = "[Verse 1]\nG        D/F#     Em\nThe gate swings wide at dawn\nC  G\n\nChorus:\nAm       F\nRain on the tin";
        const auto overLines = over.lines();
        const auto* o = overLines.getArray();
        check (o != nullptr && o->size() == 6
               && (*o)[0]["k"].toString() == "h" && (*o)[0]["text"].toString() == "Verse 1"
               && partsText ((*o)[1]) == "<G>The gate <D/F#>swings wi<Em>de at dawn"
               && partsText ((*o)[2]) == "<C><G>"
               && (*o)[4]["text"].toString() == "Chorus"
               && partsText ((*o)[5]) == "<Am>Rain on t<F>he tin",
               "songbook: chords written on a line above the words are read too, and [Verse] and Chorus: are headings");

        Chart same = over;
        same.transpose = 5;
        same.capo = 5;
        check (juce::JSON::toString (same.lines()) == juce::JSON::toString (over.lines()), "songbook: no move leaves every chord exactly as written");
    }

    // ---- the book on a drive ----
    const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig songbook check " + juce::String (juce::Random::getSystemRandom().nextInt (1000000)));
    base.deleteRecursively();

    {
        ChordBook book (base.getChildFile ("Songbook"), base.getChildFile ("songbook.txt"));
        juce::int64 clock = 1000000;
        book.clockMs = [&clock] { return clock; };
        juce::StringArray picked;
        book.onPick = [&picked] (const Chart& ch, const juce::String&) { picked.add (ch.id + "/" + ch.song + "/" + juce::String (ch.program)); };

        check (book.numCharts() == 0 && book.current().isEmpty() && book.listIds().isEmpty() && ! book.step (1, "check") && ! book.scrolling(),
               "songbook: an empty book has nothing open and nothing to step to");

        Chart a = c, b, d;
        b.title = "Tin Roof Rain";  b.body = "[Am]Rain on the [F]tin";  b.folders = { "Solo Songs" };
        d.title = "Zinc Sky";       d.body = "[E]Sky";
        check (book.save (a).isEmpty() && book.save (b).isEmpty() && book.save (d).isEmpty() && book.numCharts() == 3
               && a.id == "Paddock Gate - The Check Band" && book.charts()[0].title == "Paddock Gate" && book.charts()[2].title == "Zinc Sky"
               && book.folders() == juce::StringArray ({ "Solo Songs", "Duo Songs" }),
               "songbook: songs are saved, listed by title, and their folders appear");

        Chart twin = c;
        check (book.save (twin).isEmpty() && twin.id == "Paddock Gate - The Check Band (2)" && book.numCharts() == 4 && book.remove (twin.id).isEmpty()
               && book.numCharts() == 3 && base.getChildFile ("Songbook/Deleted").getNumberOfChildFiles (juce::File::findFiles) == 1,
               "songbook: a second song of the same name gets its own file, and a deleted song goes to the Deleted folder");
        Chart blank;
        check (! book.save (blank).isEmpty(), "songbook: a song with no title is not saved");

        // folders
        book.openList ("folder", "Solo Songs");
        check (book.listIds().size() == 2 && book.listIds()[0] == a.id && book.listIds()[1] == b.id, "songbook: a folder lists its songs");
        check (book.putInFolder (d.id, "Solo Songs", true).isEmpty() && book.listIds().size() == 3 && book.putInFolder (d.id, "Solo Songs", false).isEmpty() && book.listIds().size() == 2
               && ! book.putInFolder (d.id, "Nowhere", true).isEmpty(),
               "songbook: a song goes into a folder and out again");
        check (book.addFolder ("Duo Bianca").isEmpty() && ! book.addFolder ("duo bianca").isEmpty() && book.renameFolder ("Solo Songs", "Solo").isEmpty()
               && book.listName() == "Solo" && book.listIds().size() == 2 && book.removeFolder ("Solo").isEmpty() && book.listKind() == "all" && book.numCharts() == 3,
               "songbook: folders are added, renamed and removed, and removing one keeps its songs");

        // setlists
        ChordBook::Setlist set;
        set.name = "Hall Friday";
        set.date = "2026-12-20";
        set.ids = { d.id, a.id, b.id };
        check (book.saveSetlist (set).isEmpty() && ! book.saveSetlist (set).isEmpty() && book.setlists().size() == 1, "songbook: a setlist is saved, and a second of the same name is refused");
        book.openList ("set", "Hall Friday");
        check (book.listIds().joinIntoString ("|") == d.id + "|" + a.id + "|" + b.id, "songbook: a setlist keeps its own order");

        // a song's own key in a setlist (Tom, 19 Dec 2026)
        {
            Chart own, shown, still;
            book.read (a.id, own);
            shown = own;
            const bool none = ! book.applySetKey (shown) && shown.transpose == own.transpose && shown.capo == own.capo;
            const int up = (own.transpose + 5) % 12;
            const bool put = book.setSetKey (a.id, up, -2).isEmpty();
            shown = own;
            const bool has = book.applySetKey (shown) && shown.transpose == up && shown.capo == own.capo;
            book.read (a.id, still);
            check (none && put && has && still.transpose == own.transpose,
                   "songbook: a song's key in a setlist is shown there, and the song's own key is left as it was");

            ChordBook::Setlist order;           // as the page sends a new order: songs only
            order.name = "Hall Friday";
            order.date = "2026-12-20";
            order.ids = { a.id, d.id, b.id };
            const bool saved = book.saveSetlist (order, "Hall Friday").isEmpty();
            shown = own;
            const bool kept = book.applySetKey (shown) && shown.transpose == up;
            Chart other;
            book.read (d.id, other);
            const int dWas = other.transpose;
            const bool otherOwn = ! book.applySetKey (other) && other.transpose == dWas;
            check (saved && kept && otherOwn, "songbook: a setlist put in another order keeps each song's key, and the other songs have none");

            ChordBook cold (base.getChildFile ("Songbook"), base.getChildFile ("songbook cold.txt"));
            cold.openList ("set", "Hall Friday");
            shown = own;
            const bool fromFile = cold.applySetKey (shown) && shown.transpose == up;
            book.openList ("all", {});
            shown = own;
            const bool elsewhere = ! book.applySetKey (shown) && ! book.setSetKey (a.id, 3, 3).isEmpty();
            book.openList ("set", "Hall Friday");
            const bool capo = book.setSetKey (a.id, -2, 4).isEmpty();
            shown = own;
            const bool both = book.applySetKey (shown) && shown.transpose == up && shown.capo == 4;
            const bool back = book.setSetKey (a.id, -1, -1).isEmpty();
            shown = own;
            const bool cleared = ! book.applySetKey (shown) && ! base.getChildFile ("Songbook/Setlists/Hall Friday.txt").loadFileAsString().contains ("transpose");
            check (fromFile && elsewhere && capo && both && back && cleared,
                   "songbook: a setlist's keys are in its file, are not shown in another list, and go back to the song's own");

            order.ids = { d.id, a.id, b.id };
            book.saveSetlist (order, "Hall Friday");
        }

        // picking and stepping
        check (book.pick (d.id, "check").isEmpty() && book.current() == d.id && picked.size() == 1 && picked[0] == d.id + "//0", "songbook: picking a song opens it and asks for its sounds");
        check (book.neighbour (1) == a.id && book.neighbour (-1).isEmpty() && book.step (1, "check") && book.current() == a.id && picked[1] == a.id + "/Wicked Game/11"
               && book.step (1, "check") && ! book.step (1, "check") && book.current() == b.id,
               "songbook: stepping follows the setlist and stops at its end");
        check (! book.pick ("Not there", "check").isEmpty() && ! book.pick ("../songbook", "check").isEmpty() && book.current() == b.id, "songbook: a song that is not there cannot be picked");

        // the PAGE switch
        const int v = book.version();
        check (book.foot (1).isNotEmpty() && book.foot (1).isNotEmpty() && book.foot (2).isNotEmpty() && book.pagesDown() == 2 && book.pagesUp() == 1 && book.current() == b.id,
               "songbook: the PAGE switch turns the page down and up");
        check (book.foot (4).isNotEmpty() && book.current() == a.id && book.foot (3).isNotEmpty() && book.current() == b.id && book.foot (3).contains ("last") && book.version() > v,
               "songbook: PAGE with FX D and FX E steps the list");

        // the scroll's clock
        check (book.options().startOnPick && book.scrolling(), "songbook: the scroll starts by itself when a song opens, until Tom chooses its button");
        {
            auto byButton = book.options();
            byButton.startOnPick = false;
            book.setOptions (byButton);
            book.stopScroll();
        }
        book.pick (a.id, "check");          // its own pause is 6 seconds
        check (! book.scrolling() && book.scrollSeconds() == 0.0, "songbook: the scroll waits for its button");
        book.startScroll();
        check (book.scrolling() && book.scrollSeconds() == -6.0, "songbook: the scroll starts with the song's own pause");
        clock += 9000;
        check (book.scrollSeconds() == 3.0, "songbook: after the pause the scroll's clock runs");
        book.pick (b.id, "check");
        check (book.scrolling() && book.scrollSeconds() == -10.0,
               "songbook: a scroll that is running stays on for the next song, from the top, waiting the book's ten seconds");
        clock += 15000;
        book.pick (a.id, "check");
        check (book.scrolling() && book.scrollSeconds() == -6.0, "songbook: and the song after starts afresh with its own pause");
        book.stopScroll();
        book.pick (b.id, "check");
        check (! book.scrolling() && book.scrollSeconds() == 0.0, "songbook: a scroll that was stopped stays stopped for the next song");

        auto o = book.options();
        o.startOnPick = true;
        o.loadSounds = false;
        o.pause = 4;
        book.setOptions (o);
        const int before = picked.size();
        book.pick (d.id, "check");
        check (book.scrolling() && book.scrollSeconds() == -4.0 && picked.size() == before, "songbook: set to start by itself the scroll does, and with sounds off no sounds are asked for");

        // a new title renames the file and the setlist follows
        Chart renamed;
        book.read (d.id, renamed);
        renamed.title = "Zinc Sky Tonight";
        check (book.save (renamed, d.id).isEmpty() && renamed.id == "Zinc Sky Tonight" && book.listIds()[0] == "Zinc Sky Tonight" && book.current() == "Zinc Sky Tonight" && book.numCharts() == 3,
               "songbook: a new title renames the song's file, and the setlist and the open song follow");
        check (book.remove (b.id).isEmpty() && book.listIds().size() == 2 && book.removeSetlist ("Hall Friday").isEmpty() && book.setlists().empty() && book.listKind() == "all",
               "songbook: a deleted song leaves its setlists, and a deleted setlist goes to the Deleted folder");
        check (book.reportText().contains ("SONGBOOK") && book.reportText().contains ("2 songs"), "songbook: the report has its part");
    }

    {
        // what was open comes back at the next start, and a file changed by hand is seen
        ChordBook again (base.getChildFile ("Songbook"), base.getChildFile ("songbook.txt"));
        check (again.numCharts() == 2 && again.current() == "Zinc Sky Tonight" && again.options().pause == 4 && again.options().startOnPick && ! again.options().loadSounds,
               "songbook: the open song and the book's choices are back after a restart");

        const int lists = again.listVersion();
        base.getChildFile ("Songbook/Songs/By Hand.txt").replaceWithText ("{title: By Hand}\n[C]made in a text editor\n");
        again.refresh();
        check (again.numCharts() == 3 && again.listVersion() > lists, "songbook: a song file made by hand is found");
    }

    // ---- a Songbook Pro backup ----
    {
        const auto zip = pretendBackup();
        std::vector<Chart> songs;
        std::vector<ChordBook::Setlist> lists;
        juce::StringArray folders;
        const auto read = ChordBook::readBackup (zip.getData(), zip.getSize(), songs, lists, folders);

        check (read.error.isEmpty() && songs.size() == 3 && read.skipped == 2 && folders == juce::StringArray ({ "Solo Songs", "Duo Songs" }),
               "songbook: a Songbook Pro backup's songs and folders are read, deleted and scanned ones skipped");
        check (songs.size() == 3 && songs[0].title == "Paddock Gate" && songs[0].key == "G" && songs[0].transpose == 2 && songs[0].seconds == 215 && songs[0].zoom == 121
               && songs[0].program == 11 && songs[0].folders.size() == 2 && songs[0].body.startsWith ("{c: Verse 1}")
               && songs[1].title == "Tin Roof Rain" && songs[1].capo == 3 && songs[1].key == "A" && songs[1].program == 0
               && songs[1].body == "{comment: Start soft}\n[Am]Rain on the [F]tin" && songs[2].id == "Paddock Gate - The Check Band (2)",
               "songbook: each song's key, transpose, capo, time, zoom, program number, folders and notes come across");
        check (lists.size() == 1 && lists[0].name == "Hall Friday" && lists[0].date == "2026-12-20"
               && lists[0].ids == juce::StringArray ({ "Tin Roof Rain - The Check Band", "Paddock Gate - The Check Band" }),
               "songbook: a setlist comes across in its order, without songs that were deleted");

        const auto fresh = base.getChildFile ("Imported");
        ChordBook book (fresh.getChildFile ("Songbook"), fresh.getChildFile ("songbook.txt"));

        // in pieces, as the page sends it
        const auto b64 = juce::Base64::toBase64 (zip.getData(), zip.getSize());
        const int cut = (b64.length() / 2 / 4) * 4;
        ChordBook::Imported result;
        bool finished = false;
        check (book.takeUpload (0, 2, b64.substring (0, cut), false, result, finished).isEmpty() && ! finished && book.numCharts() == 0
               && book.takeUpload (1, 2, b64.substring (cut), false, result, finished).isEmpty() && finished
               && result.added == 3 && result.sets == 1 && result.folders == 2 && book.numCharts() == 3 && book.setlists().size() == 1 && book.folders().size() == 2,
               "songbook: a backup sent in pieces is imported whole");

        {
            const auto& gig = book.setlists()[0];
            check (gig.ids.size() == 2 && gig.transposeAt (0) == 4 && gig.capoAt (0) == -1 && gig.transposeAt (1) == -1 && gig.capoAt (1) == -1,
                   "songbook: a backup's setlist keeps a song's own key for that gig only where it is not the song's usual one");
        }
        check (! book.takeUpload (1, 2, b64.substring (cut), false, result, finished).isEmpty() && ! book.takeUpload (0, 1, "not a zip at all", false, result, finished).isEmpty(),
               "songbook: a piece out of order, or a file that is no backup, is refused in words");

        // Tom changes a song on the rig; the same backup again leaves it alone, and replaces it only when asked
        Chart mine;
        book.read ("Tin Roof Rain - The Check Band", mine);
        mine.song = "Rain Sounds";
        mine.body = "[Am]changed on the rig";
        book.save (mine, mine.id);
        const auto second = book.importBackup (zip.getData(), zip.getSize(), false);
        book.read (mine.id, mine);
        check (second.added == 0 && second.same == 3 && mine.body == "[Am]changed on the rig", "songbook: importing again leaves the songs already here alone");
        const auto third = book.importBackup (zip.getData(), zip.getSize(), true);
        book.read (mine.id, mine);
        check (third.replaced == 1 && third.same == 2 && mine.body.endsWith ("[Am]Rain on the [F]tin") && mine.song == "Rain Sounds",
               "songbook: asked to replace, only the changed song is replaced, and it keeps its link to its sounds");
        check (book.reportText().contains ("Last backup import"), "songbook: the report says what the last import did");
    }

    // ---- a song from the web ----
    {
        check (ChordBook::webAddressAllowed ("https://tabs.ultimate-guitar.com/tab/the-check-band/paddock-gate-chords-123")
               && ChordBook::webAddressAllowed ("https://www.ultimate-guitar.com/x")
               && ! ChordBook::webAddressAllowed ("http://tabs.ultimate-guitar.com/tab/x") && ! ChordBook::webAddressAllowed ("https://example.com/ultimate-guitar.com")
               && ! ChordBook::webAddressAllowed ("https://evil-ultimate-guitar.com/x") && ! ChordBook::webAddressAllowed ("-o /tmp/x https://tabs.ultimate-guitar.com/")
               && ! ChordBook::webAddressAllowed ("file:///etc/passwd") && ! ChordBook::webAddressAllowed ("https://tabs.ultimate-guitar.com/a b"),
               "songbook: only a song's https address at ultimate-guitar.com is fetched");

        const juce::String json = R"({"store":{"page":{"data":{"tab":{"song_name":"Paddock Gate","artist_name":"The Check Band","tonality_name":"A","type":"Chords"},)"
                                  R"("tab_view":{"meta":{"capo":2},"wiki_tab":{"content":"[Verse 1]\r\n[tab][ch]G[/ch]        [ch]D/F#[/ch]\r\nThe gate swings wide[/tab]\r\n"}}}}}})";
        const auto html = "<html><body><div class=\"js-store\" data-content=\"" + json.replace ("&", "&amp;").replace ("\"", "&quot;") + "\"></div></body></html>";
        Chart got;
        juce::String error;
        check (ChordBook::chartFromWebPage (html, got, error) && got.title == "Paddock Gate" && got.artist == "The Check Band" && got.key == "G" && got.capo == 2
               && got.transpose == 2 && got.body == "[Verse 1]\nG        D/F#\nThe gate swings wide",
               "songbook: a song's page from the web gives its title, artist, capo and chart, and its key is the site's sounding key less the capo");

        const auto gotLines = got.lines();
        const auto* rows = gotLines.getArray();
        check (rows != nullptr && rows->size() == 2 && (*rows)[0]["text"].toString() == "Verse 1" && partsText ((*rows)[1]) == "<G>The gate <D/F#>swings wide",
               "songbook: with its capo on, a web song shows the shapes the site wrote");
        check (! ChordBook::chartFromWebPage ("<html>Checking you are a person</html>", got, error) && error.contains ("Paste"),
               "songbook: a page with no song in it says to use Paste");

        // ---- the awkward things real songs on the site hold (19 Dec 2026: twelve read on the W1), on a made-up song ----
        {
            check (chords::looksLikeChord ("(A)") && chords::looksLikeChord ("G*") && chords::looksLikeChord ("D#(b5)") && chords::looksLikeChord ("Ebaug")
                   && chords::looksLikeChord ("Bsus/F#") && chords::looksLikeChord ("C#/E#") && chords::looksLikeChord ("Dmadd4") && chords::looksLikeChord ("F#dim7")
                   && chords::looksLikeChord ("D9/F#") && chords::looksLikeChord ("E7sus") && chords::looksLikeChord ("Gm/Bb")
                   && ! chords::looksLikeChord ("(x4)") && ! chords::looksLikeChord ("(Go)") && ! chords::looksLikeChord ("x4") && ! chords::looksLikeChord ("320003"),
                   "songbook: the odd chord names the site's songs use are chords, a chord in round brackets too, and a repeat mark is not");
            check (chords::transposeChord ("(A)", 2, false) == "(B)" && chords::transposeChord ("G*", 2, false) == "A*" && chords::transposeChord ("C#/E#", 1, false) == "D/F#"
                   && chords::transposeChord ("x4", 2, false) == "x4",
                   "songbook: a chord in round brackets and a starred chord move with the key, a repeat mark never");
            check (chords::isChordLine ("(A)  E/G#  F#m   A/E") && chords::isChordLine ("| C G/B | Am7 G/B |") && chords::isChordLine ("Cmaj7 = F#m  / Dmaj7 / A")
                   && chords::isChordLine ("G*      G*      G* ...") && chords::isChordLine ("Em7  G  Dsus4  A7sus4  (x4)") && ! chords::isChordLine ("A7  B7 N.C.    Riff 1 x2"),
                   "songbook: bars, repeat marks, dots and an equals sign among chords still make a line of chords; a note in words does not");
            check (chords::isTabLine ("e|------------------3-3----------------3-3---------|") && chords::isTabLine ("D|---------0--2-----2-2---2-----2--0---0-0---------| x2")
                   && chords::isTabLine ("Bb|------------------------------------|--7---8---6---5---|") && chords::isTabLine ("|x---x---x---x---|    |x---x---x---x---|")
                   && chords::isTabLine ("e|-7-|-7-|--9--|--4--|-5-|--7--|--9--|--11-|") && chords::isTabLine ("A|-----0h2-----------------------------2-2---------|")
                   && ! chords::isTabLine ("Oh-oh-oh, the gate - it swings") && ! chords::isTabLine ("G - D - Em - C") && ! chords::isTabLine ("well-worn"),
                   "songbook: a string of tablature is told from words and from chords with dashes between them");
            check (chords::isShapeLine ("Em7     0-2-2-0-3-3") && chords::isShapeLine ("G     320003") && chords::isShapeLine ("D           x5x07x (Dadd4)")
                   && chords::isShapeLine ("F           x-8-x-0-10-x (Fadd9)") && ! chords::isShapeLine ("G  D  Em") && ! chords::isShapeLine ("A 1969 night") && ! chords::isShapeLine ("320003"),
                   "songbook: a chord with its fingering is known");

            // the flaw of build 606: x4 at the end of a line of chords was coloured as a chord
            Chart marks;
            marks.key = "G";
            marks.transpose = 2;
            marks.body = "Em7   G   Dsus4   x4\n\n| C G/B | Am7 |\n\n(G)   D\nThe gate swings\n\nThe [G]gate [*Riff 1 x2]swings [D]wide\n[*To coda]";
            const auto markLines = marks.lines();
            const auto* m = markLines.getArray();
            check (m != nullptr && m->size() == 8
                   && marksText ((*m)[0]) == "<F#m7><A><Esus4>{x4}"
                   && marksText ((*m)[2]) == "{|}<D><A/C#>{|}<Bm7>{|}"
                   && marksText ((*m)[4]) == "<(A)>The ga<E>te swings"
                   && marksText ((*m)[6]) == "<>The <A>gate {Riff 1 x2}swings <E>wide"
                   && (*m)[7]["k"].toString() == "l" && marksText ((*m)[7]) == "{To coda}",
                   "songbook: a repeat mark, a bar line and a [*note] among the chords are drawn as marks and never moved; the chords round them move");

            // a pasted riff: chords over tablature stay in the tab's columns, as written, and are not laid over the first string
            Chart riff;
            riff.key = "Em";
            riff.transpose = 3;
            riff.body = "[Intro]\n      Em7        G\ne|----3-3--------3-3--|\nB|----3-3--------3-3--| x2\n\nEm7     022033\n\nEm7   G\nThe gate swings";
            const auto riffLines = riff.lines();
            const auto* rf = riffLines.getArray();
            check (rf != nullptr && kinds (riffLines) == "htttbtbl" && (*rf)[1]["text"].toString() == "      Em7        G"
                   && (*rf)[2]["text"].toString() == "e|----3-3--------3-3--|" && (*rf)[5]["text"].toString() == "Em7     022033"
                   && marksText ((*rf)[7]) == "<Gm7>The ga<Bb>te swings",
                   "songbook: tablature with the chords over it and a chord's fingering keep their columns; the song's own chords still move");

            // the site's own text, made up: a riff block with its heading inside, chord shapes, bars, a bracketed chord,
            // notes among marked chords with and without words under them, a pair of lines, a table of chords
            const juce::String site = "Capo 2\r\n\r\n[ch]Em7[/ch]     022033\r\n\r\n"
                                      "[tab][Intro]\r\n    Riff 1          [ch]B7[/ch]  [ch]C7[/ch]\r\ne|--------------|--7---8---|\r\nB|--5---5-------|--8---9---| x2\r\n  (play it twice)[/tab]\r\n\r\n"
                                      "[Link]\r\n([ch]A[/ch])  [ch]E/G#[/ch]   x2\r\n| [ch]C[/ch] [ch]G/B[/ch] |\r\n\r\n"
                                      "[Verse 1]\r\n[tab]     [ch]A7[/ch]  [ch]B7[/ch] N.C.        Riff 1 x2\r\nThe gate swings wide at dawn[/tab]\r\n"
                                      "[tab][ch]G[/ch]        [ch]D/F#[/ch]\r\nThe gate swings wide[/tab]\r\n\r\n"
                                      "[Instrumental]\r\n[ch]B7[/ch]  [ch]C7[/ch]     Riff 1 x2\r\n\r\n[ch]G[/ch]     = [ch]A[/ch]\r\n";
            const auto body = ChordBook::bodyFromSiteText (site);
            check (body == "Capo 2\n\nEm7     022033\n\n"
                           "[Intro]\n{sot}\n    Riff 1          B7  C7\ne|--------------|--7---8---|\nB|--5---5-------|--8---9---| x2\n  (play it twice)\n{eot}\n\n"
                           "[Link]\n(A)  E/G#   x2\n| C G/B |\n\n"
                           "[Verse 1]\nThe g[A7]ate [B7]swi[*N.C.]ngs wide at [*Riff 1 x2]dawn\n"
                           "G        D/F#\nThe gate swings wide\n\n"
                           "[Instrumental]\n[B7]    [C7]       [*Riff 1 x2]\n\nG     = A\n",
                   "songbook: the site's text becomes a chart: riffs in {sot}, notes among marked chords as [*notes], the rest as the site wrote it");

            Chart from;
            from.key = "A";
            from.body = Chart::fromText (body).body;
            const auto fromLines = from.lines();
            const auto* f = fromLines.getArray();
            check (f != nullptr && kinds (fromLines) == "lbtbhttttbhllbhllbhlbl"
                   && marksText ((*f)[11]) == "<(A)><E/G#>{x2}" && marksText ((*f)[12]) == "{|}<C><G/B>{|}"
                   && marksText ((*f)[15]) == "<>The g<A7>ate <B7>swi{N.C.}ngs wide at {Riff 1 x2}dawn"
                   && marksText ((*f)[16]) == "<G>The gate <D/F#>swings wide"
                   && marksText ((*f)[19]) == "<B7>    <C7>       {Riff 1 x2}" && marksText ((*f)[21]) == "<G>{=}<A>",
                   "songbook: a song brought in from the site draws its riffs as tab, its notes and repeat marks as marks and its chords as chords");

            const juce::String plainSite = "[Verse]\r\n[tab][ch]C[/ch]   [ch]G[/ch]\r\nRain on the tin[/tab]\r\n[ch]Am[/ch]  [ch]F[/ch]  x4\r\n";
            check (ChordBook::bodyFromSiteText (plainSite) == "[Verse]\nC   G\nRain on the tin\nAm  F  x4\n",
                   "songbook: an ordinary song from the site is kept exactly as the site wrote it, column for column");

            // the flaw of build 611: a line of notes with no chord on it, over the words, lost its columns
            const juce::String noteSite = "[Verse 2]\r\n    Riff 1          Riff 1\r\nThe gate swings wide at dawn\r\n"
                                          "Rain on the tin\r\nAnd down the lane\r\n\r\nCapo 2\r\n";
            const auto noteBody = ChordBook::bodyFromSiteText (noteSite);
            check (noteBody == "[Verse 2]\nThe [*Riff 1]gate swings wide[*Riff 1] at dawn\nRain on the tin\nAnd down the lane\n\nCapo 2\n",
                   "songbook: notes alone over the words go into them at their columns as [*notes]; two lines of words stay as they were ("
                       + noteBody.replace ("\n", " / ") + ")");
        }

        // The real pages are far bigger than a script's few lines (19 Dec 2026, the rig computer's first real search: the
        // launcher kept 64 KB of a 160 KB page and nothing could be read). A page of the real size goes down the road
        // the fetch uses, a program's output through launch::run, and must come back whole.
        {
            juce::String padding;
            padding.preallocateBytes (260 * 1024);

            for (int i = 0; i < 5000; ++i)
                padding << "<div class=\"advert\">nothing to read here " << i << "</div>\n";

            const auto bigPage = "<html><body>" + padding + html.fromFirstOccurrenceOf ("<body>", false, false);
            const auto pageFile = base.getChildFile ("big-page.html");
            pageFile.replaceWithText (bigPage);

           #if JUCE_WINDOWS
            const juce::StringArray show { "cmd", "/c", "type", pageFile.getFullPathName() };
           #else
            const juce::StringArray show { "cat", pageFile.getFullPathName() };
           #endif

            const auto whole = launch::run (show, 20000, {}, ChordBook::webPageLimit);
            Chart big;
            juce::String bigError;
            check (bigPage.length() > 200000 && whole.started && whole.finished && whole.said.length() >= bigPage.length()
                   && ChordBook::chartFromWebPage (whole.said, big, bigError) && big.title == "Paddock Gate",
                   "songbook: a web page of the real size comes back whole from the fetch's road and is read ("
                       + juce::String (whole.said.length()) + " of " + juce::String (bigPage.length()) + ")");

            const auto cut = launch::run (show, 20000);
            check (cut.started && cut.finished && cut.said.length() >= 60000 && cut.said.length() < 80000,
                   "launch: without a bigger limit asked for, a program's output is kept to about 64 KB and it still ends ("
                       + juce::String (cut.said.length()) + ")");
            pageFile.deleteFile();
        }

        const auto fresh = base.getChildFile ("Web");
        ChordBook book (fresh.getChildFile ("Songbook"), fresh.getChildFile ("songbook.txt"));
        juce::String asked;
        book.webFetch = [&] (const juce::String& address, juce::String&) { asked = address; return html; };
        check (! book.fetchFromWeb ("https://example.com/song").isEmpty() && asked.isEmpty(), "songbook: another site's address is refused before anything is fetched");
        Chart shown;
        check (book.fetchFromWeb (" https://tabs.ultimate-guitar.com/tab/the-check-band/paddock-gate-chords-123 ").isEmpty() && asked.startsWith ("https://tabs.")
               && book.numCharts() == 0 && book.hasWaiting() && book.waitingChart (shown) && shown.title == "Paddock Gate" && shown.lines().size() > 0
               && book.fetchNote().startsWith ("Fetched") && ! book.fetching(),
               "songbook: a fetched song waits to be looked at and is not saved yet");
        check (book.fetchFromWeb ("https://tabs.ultimate-guitar.com/tab/the-check-band/paddock-gate-chords-123").isEmpty() && book.numCharts() == 0 && book.hasWaiting(),
               "songbook: fetching the same song twice still adds nothing until it is kept");
        book.dropWaiting();
        check (book.numCharts() == 0 && ! book.hasWaiting() && book.fetchNote().startsWith ("Not kept") && book.keepWaiting().isNotEmpty() && book.numCharts() == 0,
               "songbook: a fetched song thrown away is not saved, and Keep then has nothing to keep");
        book.fetchFromWeb ("https://tabs.ultimate-guitar.com/tab/the-check-band/paddock-gate-chords-123");
        check (book.keepWaiting().isEmpty() && book.numCharts() == 1 && ! book.hasWaiting() && book.current() == "Paddock Gate - The Check Band" && book.fetchNote().startsWith ("Added"),
               "songbook: a fetched song kept is saved once and opened");
        book.webFetch = [] (const juce::String&, juce::String& why) { why = "the site did not answer."; return juce::String(); };
        check (book.fetchFromWeb ("https://tabs.ultimate-guitar.com/tab/x").isEmpty() && book.numCharts() == 1 && book.fetchNote().startsWith ("Not imported"),
               "songbook: a fetch that fails adds nothing and says so");
    }

    // ---- the page's orders (docs/remote.md), against a pretend rig ----
    {
        const auto root = base.getChildFile ("Orders");
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();

        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 16);
        engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
        PedalInput pedal;
        SongBook songs (engine, songDir, presetDir);
        RemoteApi api (engine, pedal, songs);
        const auto cmd = [&api] (const juce::String& json) { return api.command (juce::JSON::parse (json)); };
        const auto fine = [] (const juce::var& r) { return (bool) r.getProperty ("ok", false); };

        check (! (bool) api.state()["book"]["can"] && api.live().hasProperty ("book")
               && ! fine (cmd (R"({"op":"book.pick","id":"x"})")),
               "remote: a rig with no songbook says so, and refuses its orders");

        ChordBook book (root.getChildFile ("Songbook"), root.getChildFile ("songbook.txt"));
        juce::String loaded;
        book.onPick = [&loaded] (const Chart& c, const juce::String&) { loaded = c.title; };
        api.setChordBook (&book);

        const auto made = cmd (R"({"op":"book.save","id":"","title":"Paddock Gate","artist":"The Check Band","key":"G","text":"[G]The gate swings [D]wide"})");
        const auto id = made["book"]["id"].toString();
        const bool second = fine (cmd (R"({"op":"book.save","id":"","title":"Tin Roof Rain","key":"A","text":"[A]Rain on the [D]tin"})"));
        auto st = api.state()["book"];
        check (fine (made) && second && id == "Paddock Gate - The Check Band" && (bool) st["can"] && st["songs"].size() == 2 && st["ids"].size() == 2
               && st["songs"][0]["t"].toString() == "Paddock Gate" && st["songs"][0]["k"].toString() == "G",
               "remote: a song written on the page is saved and listed");

        const bool picked = fine (cmd (R"({"op":"book.pick","id":"Paddock Gate - The Check Band"})"));
        const bool moved = fine (cmd (R"({"op":"book.save","id":"Paddock Gate - The Check Band","transpose":2,"seconds":"3:45","zoom":130})"));
        const auto got = cmd (R"({"op":"book.get","id":""})");
        const auto chart = got["chart"];
        check (picked && loaded == "Paddock Gate" && moved && fine (got) && chart["sounds"].toString() == "A" && (int) chart["seconds"] == 225 && (int) chart["zoom"] == 130
               && partsText (chart["lines"][0]) == "<A>The gate swings <E>wide" && api.live()["book"]["id"].toString() == id,
               "remote: a picked song loads its sounds, and comes back with its chords moved, its time and its text size");

        const bool folder = fine (cmd (R"({"op":"book.folder","do":"add","name":"Solo"})"))
                         && fine (cmd (R"({"op":"book.folder","do":"put","id":"Tin Roof Rain","name":"Solo","on":true})"))
                         && fine (cmd (R"({"op":"book.list","kind":"folder","name":"Solo"})"));
        st = api.state()["book"];
        const bool folderShown = st["list"].toString() == "folder" && st["ids"].size() == 1 && st["ids"][0].toString() == "Tin Roof Rain";
        const juce::var none0;
        const bool set = fine (cmd (R"({"op":"book.set","do":"save","name":"Hall Friday","date":"2026-12-20","ids":["Tin Roof Rain","Paddock Gate - The Check Band"],"was":""})"))
                      && fine (cmd (R"({"op":"book.list","kind":"set","name":"Hall Friday"})"))
                      && fine (cmd (R"({"op":"book.pick","id":"Tin Roof Rain"})")) && fine (cmd (R"({"op":"book.step","by":1})"));
        st = api.state()["book"];
        check (folder && folderShown && set && st["sets"].size() == 1 && st["ids"].size() == 2 && st["cur"].toString() == id && loaded == "Paddock Gate",
               "remote: folders and setlists are made from the page, and Next steps through the list showing");

        // the key for this setlist only
        const bool setKey = fine (cmd (R"({"op":"book.setKey","id":"Paddock Gate - The Check Band","transpose":5})"));
        const auto inSet = cmd (R"({"op":"book.get","id":""})")["chart"];
        const bool setShown = inSet["inSet"].toString() == "Hall Friday" && (bool) inSet["setKey"] && (int) inSet["transpose"] == 5 && (int) inSet["ownTranspose"] == 2
                           && inSet["sounds"].toString() == "C" && partsText (inSet["lines"][0]) == "<C>The gate swings <G>wide";
        const bool listAll = fine (cmd (R"({"op":"book.list","kind":"all","name":""})"));
        const auto outside = cmd (R"({"op":"book.get","id":""})")["chart"];
        const bool ownShown = outside["inSet"].toString().isEmpty() && ! (bool) outside["setKey"] && (int) outside["transpose"] == 2 && outside["sounds"].toString() == "A"
                           && ! fine (cmd (R"({"op":"book.setKey","id":"Paddock Gate - The Check Band","transpose":1})"));
        const bool ownAgain = fine (cmd (R"({"op":"book.list","kind":"set","name":"Hall Friday"})")) && fine (cmd (R"({"op":"book.setKey","id":"Paddock Gate - The Check Band","own":true})"))
                           && ! (bool) cmd (R"({"op":"book.get","id":""})")["chart"]["setKey"];
        check (setKey && setShown && listAll && ownShown && ownAgain && ! GigMode::changesSetUp ("book.setKey", none0),
               "remote: a key set in a setlist is shown in that setlist only, the song's own key elsewhere, and Song's own takes it back");

        const int downs = (int) api.live()["book"]["pd"];
        const bool scroll = fine (cmd (R"({"op":"book.scroll","do":"start"})")) && (bool) api.live()["book"]["run"] && (double) api.live()["book"]["t"] < 0.0
                         && fine (cmd (R"({"op":"book.scroll","do":"toggle"})")) && ! (bool) api.live()["book"]["run"]
                         && fine (cmd (R"({"op":"book.turn","by":1})")) && (int) api.live()["book"]["pd"] == downs + 1
                         && fine (cmd (R"({"op":"book.opt","key":"pause","value":4})")) && (int) api.state()["book"]["pause"] == 4
                         && ! fine (cmd (R"({"op":"book.opt","key":"colour","value":4})"));
        check (scroll, "remote: the auto scroll starts waiting and stops, a page turn is counted, and the book's choices are set");

        book.webFetch = [] (const juce::String&, juce::String& why) { why = "no network in a check."; return juce::String(); };
        check (! fine (cmd (R"({"op":"book.fetch","url":"https://example.com/x"})")) && ! fine (cmd (R"({"op":"book.search","words":"  "})"))
               && ! fine (cmd (R"({"op":"book.upload","part":0,"of":1,"data":"bm90IGEgemlw","replace":false})")),
               "remote: another site's address, an empty search and a file that is no backup are refused in words");
        // A fetched song is named in the state and the live data (24 Dec 2026: the page's Keep this song? look opens by it;
        // build 658 named it only in the live data while the page read the state, so the look never opened on the rig).
        {
            const juce::String json = R"({"store":{"page":{"data":{"tab":{"song_name":"Back Road","artist_name":"The Check Band","tonality_name":"D","type":"Chords"},)"
                                      R"("tab_view":{"meta":{},"wiki_tab":{"content":"[Verse 1]\r\n[tab][ch]D[/ch]        [ch]G[/ch]\r\nDown the back road[/tab]\r\n"}}}}}})";
            const auto page = "<html><body><div class=\"js-store\" data-content=\"" + json.replace ("&", "&amp;").replace ("\"", "&quot;") + "\"></div></body></html>";
            book.webFetch = [page] (const juce::String&, juce::String&) { return page; };
            const bool asked = fine (cmd (R"({"op":"book.fetch","url":"https://tabs.ultimate-guitar.com/tab/the-check-band/back-road-chords-9"})"));
            const bool named = api.state()["book"]["waiting"].toString() == "Back Road - The Check Band" && api.live()["book"]["waiting"].toString() == "Back Road - The Check Band";
            const bool shown = cmd (R"({"op":"book.get","waiting":true})")["chart"]["title"].toString() == "Back Road";
            // a second fetch lets the first go at once, so the page can never open the earlier song for the later press
            book.webFetch = [] (const juce::String&, juce::String& why) { why = "no network in a check."; return juce::String(); };
            const bool again = fine (cmd (R"({"op":"book.fetch","url":"https://tabs.ultimate-guitar.com/tab/the-check-band/back-road-chords-10"})"))
                            && api.live()["book"]["waiting"].isVoid() && api.state()["book"]["waiting"].isVoid();
            check (asked && named && shown && again, "remote: a fetched song waiting is named in the state and the live data, and a new fetch lets it go first");
        }

        book.webFetch = [] (const juce::String&, juce::String& why) { why = "no network in a check."; return juce::String(); };
        check (! fine (cmd (R"({"op":"book.keep"})")) && fine (cmd (R"({"op":"book.drop"})")) && api.state()["book"]["waiting"].isVoid()
               && ! fine (cmd (R"({"op":"book.get","waiting":true})")),
               "remote: with no fetched song waiting, Keep is refused in words, Throw away does nothing and the state names none");

        const juce::var none;
        check (GigMode::changesSetUp ("book.remove", none) && GigMode::changesSetUp ("book.upload", none) && GigMode::changesSetUp ("book.own", none),
               "gig mode: deleting a song, importing a backup and Its own sounds are refused");
        check (! GigMode::changesSetUp ("book.pick", none) && ! GigMode::changesSetUp ("book.scroll", none) && ! GigMode::changesSetUp ("book.save", none),
               "gig mode: picking a song, scrolling and changing a song's key are never refused");

        const bool gone = fine (cmd (R"({"op":"book.remove","id":"Tin Roof Rain"})"));
        check (gone && api.state()["book"]["songs"].size() == 1 && root.getChildFile ("Songbook/Deleted").findChildFiles (juce::File::findFiles, false, "*.txt").size() == 1,
               "remote: a deleted song is moved to the Deleted folder, never destroyed");

        api.setChordBook (nullptr);
    }

    base.deleteRecursively();
}

} // namespace gigrig
