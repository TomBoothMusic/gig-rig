#include "ClientCopy.h"

#include "Launch.h"
#include "MasterPlayer.h"

#include <cmath>

namespace gigrig
{

ClientCopy::ClientCopy() : juce::Thread ("Client copy") {}

ClientCopy::~ClientCopy()
{
    stopThread (60000);
}

//==============================================================================
bool ClientCopy::sectionOf (const juce::String& fileName, double& from, double& to)
{
    // "Master 2026-12-29 10-00-00 (12 to 250 s).wav", maybe with " (cut short)" after (MasterPlayer::startMaster writes it so;
    // never reword it there).
    const auto end = fileName.lastIndexOf (" s)");
    const auto open = end > 0 ? fileName.substring (0, end).lastIndexOf ("(") : -1;
    const auto inner = open >= 0 ? fileName.substring (open + 1, end) : juce::String();

    if (! inner.contains (" to ") || ! inner.removeCharacters (" to.").containsOnly ("0123456789"))
        return false;

    from = inner.upToFirstOccurrenceOf (" to ", false, false).getDoubleValue();
    to = inner.fromFirstOccurrenceOf (" to ", false, false).getDoubleValue();
    return to > from;
}

juce::String ClientCopy::songFor (const std::vector<LoopReplay::Marker>& marks, double from, double to, double length,
                                  const std::function<juce::String (const juce::String&)>& shown)
{
    const bool whole = ! (to > from);

    if (whole)
    {
        from = 0.0;
        to = length;
    }

    if (marks.empty() || ! (to > from))
        return {};

    double best = 0.0;
    juce::String bestSong;

    for (size_t i = 0; i < marks.size(); ++i)
    {
        const double a = marks[i].seconds;
        const double b = i + 1 < marks.size() ? marks[i + 1].seconds : std::max (to, a);
        const double covered = std::min (b, to) - std::max (a, from);

        if (covered > best && marks[i].song.isNotEmpty())
        {
            best = covered;
            const auto named = ! marks[i].book && shown != nullptr ? shown (marks[i].song) : juce::String();
            bestSong = named.isNotEmpty() ? named : marks[i].song;
        }
    }

    // A section is named by the song it covers most of. A whole recording is one song only when that song is nearly all of it.
    if (whole && best < 0.9 * (to - from))
        return {};

    return bestSong;
}

juce::String ClientCopy::dateOf (const juce::String& recordingName)
{
    const auto d = recordingName.substring (0, 10);

    if (d.length() == 10 && d[4] == '-' && d[7] == '-' && d.removeCharacters ("-").containsOnly ("0123456789"))
        return d;

    return {};
}

juce::String ClientCopy::safeName (const juce::String& words)
{
    auto s = words.replaceCharacters ("/\\:*?\"<>|", "---  '()-").removeCharacters ("\r\n\t").trim();

    while (s.endsWithChar ('.') || s.startsWithChar ('.'))
        s = s.trimCharactersAtEnd (".").trimCharactersAtStart (".").trim();

    return s.substring (0, 120).trim();
}

juce::String ClientCopy::nameFor (const juce::File& folder, const juce::File& master, double lengthSeconds,
                                  const std::function<juce::String (const juce::String&)>& shown)
{
    double a = 0.0, b = 0.0;
    sectionOf (master.getFileName(), a, b);

    auto song = safeName (songFor (LoopReplay::markers (LoopReplay::read (folder)), a, b, lengthSeconds, shown));

    if (song.isEmpty())
        song = wholeName;

    auto date = dateOf (folder.getFileName());

    if (date.isEmpty())
        date = master.getLastModificationTime().formatted ("%Y-%m-%d");

    return song + " - " + date;
}

juce::String ClientCopy::madeFrom (const juce::File& folder, const juce::String& masterName)
{
    juce::StringArray lines;
    lines.addLines (folder.getChildFile (listFile).loadFileAsString());

    for (int i = lines.size(); --i >= 0;)      // the newest wins
    {
        const auto copy = lines[i].upToLastOccurrenceOf (" = ", false, false).trim();

        if (lines[i].fromLastOccurrenceOf (" = ", false, false).trim() == masterName && copy.isNotEmpty() && folder.getChildFile (copy).existsAsFile())
            return copy;
    }

    return {};
}

//==============================================================================
juce::String ClientCopy::start (const juce::File& recordingFolder, const juce::String& masterName,
                                const std::function<juce::String (const juce::String&)>& shown)
{
    if (running.load() || isThreadRunning())
        return "A client copy is already being made. Wait for it to finish.";

    // A name is a master straight inside the recording's folder and nothing else: never a path.
    if (masterName.isEmpty() || masterName.containsAnyOf ("/\\:") || ! masterName.startsWith (MasterPlayer::masterPrefix) || ! masterName.endsWithIgnoreCase (".wav"))
        return "That is not a master of this recording.";

    if (masterName.contains (MasterPlayer::beingWritten))
        return "That master was never finished (it was still being written when the rig stopped). Pick another, or make a new one.";

    const auto file = recordingFolder.getChildFile (masterName);

    if (! recordingFolder.isDirectory() || ! file.existsAsFile())
        return "That master is not on the drive any more.";

    double seconds = 0.0;
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (file));

        if (r == nullptr || r->sampleRate <= 0.0 || r->lengthInSamples <= 0)
            return "That master can not be read.";

        seconds = (double) r->lengthInSamples / r->sampleRate;
    }

    const auto name = nameFor (recordingFolder, file, seconds, shown);
    {
        const juce::ScopedLock sl (textLock);
        nowText = "Making " + name;
        working = recordingFolder.getFileName();
    }

    folder = recordingFolder;
    master = file;
    title = name.upToLastOccurrenceOf (" - ", false, false);
    year = name.fromLastOccurrenceOf (" - ", false, false).substring (0, 4);
    target = recordingFolder.getChildFile (name + ".mp3");
    done = 0.0;
    running = true;
    startThread (juce::Thread::Priority::background);
    return {};
}

ClientCopy::Progress ClientCopy::progress() const
{
    Progress p;
    p.running = running.load();
    p.done = done.load();
    const juce::ScopedLock sl (textLock);
    p.now = nowText;
    p.result = resultText;
    p.file = lastFile;
    p.failed = lastFailed;
    return p;
}

bool ClientCopy::isWorkingOn (const juce::String& recordingName) const
{
    const juce::ScopedLock sl (textLock);
    return running.load() && working == recordingName;
}

bool ClientCopy::waitForIt (int ms)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) ms;

    while (running.load() && juce::Time::getMillisecondCounter() < until)
        juce::Thread::sleep (5);

    return ! running.load();
}

void ClientCopy::finish (const juce::String& words, const juce::String& file, bool failed)
{
    {
        const juce::ScopedLock sl (textLock);
        resultText = words;
        lastFailed = failed;

        if (! failed)
        {
            lastFile = file;
            ++made;
        }
    }

    done = 1.0;
    running = false;
}

//==============================================================================
namespace
{
    /** Runs the MP3 maker. Returns empty when the MP3 was made, else why not (and 'missing' when no maker is there). */
    juce::String makeMp3 (const juce::File& wav, const juce::File& mp3, double rate, const juce::String& title, const juce::String& year,
                          bool& missing, juce::String& used)
    {
        missing = false;
        const bool tooFast = rate > 48000.0;    // MP3 goes to 48 kHz at most

        auto low = [] (juce::StringArray w)
        {
           #if JUCE_LINUX || JUCE_MAC
            w.insert (0, "19");
            w.insert (0, "-n");
            w.insert (0, "nice");       // the lowest priority there is: the sound thread is real-time and never waits for it
           #endif
            return w;
        };

        juce::StringArray lame { "lame", "--quiet", "--noreplaygain", "-b", juce::String (ClientCopy::kbps), "-q", "2" };

        if (tooFast)
            lame.addArray ({ "--resample", "48" });

        lame.addArray ({ "--tt", title, "--ty", year, "--tc", "Made on the rig", wav.getFullPathName(), mp3.getFullPathName() });

        juce::StringArray ffmpeg { "ffmpeg", "-nostdin", "-loglevel", "error", "-y", "-f", "wav", "-i", wav.getFullPathName(),
                                   "-codec:a", "libmp3lame", "-b:a", juce::String (ClientCopy::kbps) + "k" };

        if (tooFast)
            ffmpeg.addArray ({ "-ar", "48000" });

        ffmpeg.addArray ({ "-metadata", "title=" + title, "-metadata", "date=" + year, "-f", "mp3", mp3.getFullPathName() });

        constexpr int limit = 45 * 60 * 1000;   // a whole night at a few times faster than it plays, with room to spare
        juce::String said;

        for (auto* words : { &lame, &ffmpeg })
        {
            const auto r = launch::run (low (*words), limit);

            // On Linux the program started is "nice", which starts whether or not the maker is there: 126 or 127 from it
            // means the maker itself could not be started (bug check, 30 Dec 2026).
            if (! r.started || (r.finished && (r.exitCode == 126 || r.exitCode == 127)))
            {
                mp3.deleteFile();
                continue;
            }

            used = (*words)[0];

            if (r.finished && r.exitCode == 0 && mp3.getSize() > 1000)
                return {};

            mp3.deleteFile();
            said = used + (r.finished ? " stopped with " + juce::String (r.exitCode) : juce::String (" took too long")) + ": " + r.said.trim().substring (0, 200);
        }

        if (said.isEmpty())
        {
            missing = true;
            return "Neither lame nor ffmpeg is on this computer.";
        }

        return said;
    }
}

void ClientCopy::run()
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (master));

    if (reader == nullptr)
    {
        finish ("Could not read " + master.getFileName() + ".", {}, true);
        return;
    }

    const auto rate = reader->sampleRate;
    const auto total = reader->lengthInSamples;
    const int channels = (int) juce::jlimit (1u, 2u, reader->numChannels);

    // 1. The master at 16 bits with TPDF dither, beside it in the same folder while it is made (".part": no screen or list takes
    //    it for a sound file; a copy cut short by a crash leaves only that, and the next copy of the same master writes over it).
    const auto part = folder.getChildFile (target.getFileNameWithoutExtension() + ".wav.part");
    part.deleteFile();
    bool wrote = false;
    {
        std::unique_ptr<juce::OutputStream> out = part.createOutputStream();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer;

        if (out != nullptr)
            writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (channels).withBitsPerSample (16));

        if (writer != nullptr)
        {
            constexpr int chunk = 16384;
            juce::AudioBuffer<float> buf (channels, chunk);
            juce::Random dither (0x5eed);
            constexpr float lsb = 1.0f / 32768.0f;
            wrote = true;

            for (juce::int64 at = 0; at < total && wrote; at += chunk)
            {
                if (threadShouldExit())
                {
                    wrote = false;
                    break;
                }

                const int n = (int) std::min<juce::int64> (chunk, total - at);
                buf.clear();
                reader->read (&buf, 0, n, at, true, channels > 1);

                for (int c = 0; c < channels; ++c)
                {
                    auto* d = buf.getWritePointer (c);

                    for (int i = 0; i < n; ++i)
                        d[i] = juce::jlimit (-1.0f, 32767.0f / 32768.0f, d[i] + (dither.nextFloat() - dither.nextFloat()) * lsb);
                }

                wrote = writer->writeFromAudioSampleBuffer (buf, 0, n);
                done = 0.3 * (double) (at + n) / (double) total;
            }

            wrote = wrote && writer->flush();
        }
    }

    reader.reset();

    if (! wrote)
    {
        part.deleteFile();
        finish ("Could not write the client copy (is the drive full?).", {}, true);
        return;
    }

    // 2. The MP3. Without a maker the 16-bit WAV is the copy.
    bool missing = wavOnly;
    juce::String used, why = wavOnly ? juce::String ("Made as a WAV.") : juce::String();
    const auto mp3 = target.getNonexistentSibling (false);

    if (! wavOnly)
    {
        why = makeMp3 (part, mp3, rate, title, year, missing, used);

        if (why.isEmpty())
        {
            part.deleteFile();
            {
                const juce::ScopedLock sl (textLock);
                maker = used;
            }
            folder.getChildFile (listFile).appendText (mp3.getFileName() + " = " + master.getFileName() + "\n");
            finish ("Made " + mp3.getFileName() + " (" + juce::String ((double) mp3.getSize() / 1.0e6, 1) + " MB, MP3 " + juce::String (kbps) + " kbps).", mp3.getFileName(), false);
            return;
        }
    }

    const auto wavCopy = folder.getChildFile (target.getFileNameWithoutExtension() + " (CD quality).wav").getNonexistentSibling (false);

    if (! part.moveFileTo (wavCopy))
    {
        part.deleteFile();
        finish ("Could not make the client copy: " + why, {}, true);
        return;
    }

    {
        const juce::ScopedLock sl (textLock);
        maker = "none";
    }
    folder.getChildFile (listFile).appendText (wavCopy.getFileName() + " = " + master.getFileName() + "\n");
    finish ("Made " + wavCopy.getFileName() + " (" + juce::String ((double) wavCopy.getSize() / 1.0e6, 0) + " MB, 16-bit WAV). "
              + (missing ? juce::String ("No MP3 maker on this computer (lame or ffmpeg).") : "The MP3 maker failed: " + why),
            wavCopy.getFileName(), false);
}

juce::String ClientCopy::reportText() const
{
    const auto p = progress();
    const juce::ScopedLock sl (textLock);
    juce::String t;
    t << "CLIENT COPY:\n";
    t << "  Made this run: " << made << (maker.isNotEmpty() ? ", MP3 maker: " + maker : juce::String()) << "\n";

    if (p.running)
        t << "  Now: " << p.now << " (" << juce::roundToInt (p.done * 100.0) << "%)\n";

    if (p.result.isNotEmpty())
        t << "  Last: " << p.result << (p.failed ? " (FAILED)" : "") << "\n";

    return t;
}

} // namespace gigrig
