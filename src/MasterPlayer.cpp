#include "MasterPlayer.h"
#include "RtWatch.h"

namespace gigrig
{

namespace
{
    constexpr int readChunk = 4096;         // frames read from the file at a time
    constexpr int spare = 64;               // frames the resampler may hold back
    constexpr double preRoll = 2.0;         // seconds a master starts early, unkept, so the compressors are working
}

//==============================================================================
/** Reads the whole file once, on its own thread, for the picture on the timeline. */
class MasterPlayer::PeakScan final : public juce::Thread
{
public:
    explicit PeakScan (MasterPlayer& p) : juce::Thread ("Master picture"), owner (p) {}
    ~PeakScan() override { stopThread (4000); }
    void run() override { owner.scanPeaks(); }

private:
    MasterPlayer& owner;
};

MasterPlayer::MasterPlayer() : juce::Thread ("Master player")
{
    formats.registerBasicFormats();
}

MasterPlayer::~MasterPlayer()
{
    close();
}

juce::File MasterPlayer::preMasterIn (const juce::File& folder)
{
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.wav"))
        if (f.getFileNameWithoutExtension().endsWith (preMasterTrack))
            return f;

    return folder.getChildFile (juce::String ("01 ") + preMasterTrack + ".wav");
}

juce::Array<juce::File> MasterPlayer::mastersIn (const juce::File& folder)
{
    juce::Array<juce::File> list;

    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.wav"))
        if (f.getFileName().startsWith (masterPrefix) && ! f.getFileName().contains (beingWritten))   // one a crash left half written is no master
            list.add (f);

    std::sort (list.begin(), list.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName() < b.getFileName(); });
    return list;
}

void MasterPlayer::prepare (double sampleRate, int maxBlock)
{
    close();
    rate = sampleRate;
    block = maxBlock;
}

//==============================================================================
juce::String MasterPlayer::open (const juce::File& folder, bool ownThreads)
{
    close();

    if (rate <= 0.0 || block <= 0)
        return "No audio device is open, so there is nothing to play the recording through.";

    const auto file = preMasterIn (folder);

    if (! file.existsAsFile())
        return "This recording has no \"" + juce::String (preMasterTrack) + "\" file, so it cannot be mastered again. Recordings made from build 830 on have one.";

    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (file));

    if (r == nullptr || r->lengthInSamples <= 0 || r->sampleRate <= 0.0 || r->numChannels < 1)
        return "The file \"" + file.getFileName() + "\" cannot be read.";

    const int ringFrames = (int) rate + block * 2;          // a second in hand
    const double step = r->sampleRate / rate;
    const int mostOut = (int) ((readChunk + spare) / step) + 8;

    {
        const juce::ScopedLock reading (readLock);
        const juce::SpinLock::ScopedLockType guard (lock);

        for (auto& c : ring) c.assign ((size_t) ringFrames, 0.0f);
        ringPos.assign ((size_t) ringFrames, 0.0);
        fifo.setTotalSize (ringFrames);
        fifo.reset();
        primed = false;
        gain = 0.0f;
        primeFrames = juce::jmin (ringFrames / 2, juce::jmax (block * 2, (int) (rate * 0.1)));

        fileRate = r->sampleRate;
        fileLength = r->lengthInSamples;
        lengthSecs = (double) fileLength / fileRate;

        for (auto& s : stage) s.assign ((size_t) (readChunk + spare * 2), 0.0f);
        for (auto& s : resampled) s.assign ((size_t) mostOut, 0.0f);
        stagePos.assign ((size_t) (readChunk + spare * 2), 0.0);
        resampledPos.assign ((size_t) mostOut, 0.0);
        readBuf.setSize (2, readChunk);
        for (auto& rs : resamplers) rs.reset();
        staged = 0;
        readPos = 0;
        readEnd = fileLength;
        loopFrom = 0;
        readLoops = false;
        readerDone = false;
        reader = std::move (r);
    }

    {
        const juce::SpinLock::ScopedLockType hold (peakLock);
        peakList.clear();
    }

    peaksDone.store (false);
    secA = secB = 0.0;
    loop = false;
    where = folder;
    current = folder.getFileName();
    threads = ownThreads;
    missed.store (0);
    posNow.store (0.0);
    running.store (false);
    fadeOut.store (false);
    faded.store (false);
    ended.store (false);
    atEnd.store (false);
    opened.store (true);
    words = "Opened " + current + " to master again. Paused at the start.";

    if (threads)
    {
        startThread();
        scanner = std::make_unique<PeakScan> (*this);
        scanner->startThread (juce::Thread::Priority::low);
    }

    return {};
}

void MasterPlayer::close()
{
    if (mastering.load())
        closeMaster (true);

    if (opened.load())
        fadeAndHold();

    scanner.reset();
    stopThread (4000);

    {
        const juce::ScopedLock reading (readLock);
        const juce::SpinLock::ScopedLockType guard (lock);
        opened.store (false);
        running.store (false);
        reader.reset();
    }

    writeThread.stopThread (4000);
}

//==============================================================================
void MasterPlayer::fadeAndHold()
{
    if (running.load())
    {
        fadeOut.store (true);
        faded.store (false);

        // The sound thread fades out over 10 ms (it may not be running at all: then this gives up and holds anyway).
        for (int i = 0; i < 10 && ! faded.load(); ++i)
            juce::Thread::sleep (5);
    }

    const juce::SpinLock::ScopedLockType guard (lock);
    running.store (false);
    fadeOut.store (false);
    gain = 0.0f;
}

void MasterPlayer::restartAt (double seconds)
{
    const bool was = running.load();
    fadeAndHold();

    {
        const juce::ScopedLock reading (readLock);
        const juce::SpinLock::ScopedLockType guard (lock);

        fifo.reset();
        primed = false;
        gain = 0.0f;

        const auto at = juce::jlimit<juce::int64> (0, juce::jmax<juce::int64> (0, fileLength - 1), (juce::int64) std::llround (juce::jmax (0.0, seconds) * fileRate));
        readPos = at;

        // A section that goes round: the reading turns back at its end. Otherwise it stops at the file's end
        // (or, writing a master, at the section's end).
        const bool section = secB > secA;
        readLoops = section && loop && ! mastering.load();
        loopFrom = section ? (juce::int64) std::llround (secA * fileRate) : 0;
        readEnd = section && (readLoops || mastering.load()) ? juce::jmin (fileLength, (juce::int64) std::llround (secB * fileRate)) : fileLength;

        if (readLoops && (readPos < loopFrom || readPos >= readEnd))
            readPos = loopFrom;

        for (auto& rs : resamplers) rs.reset();
        staged = 0;
        readerDone = false;
        ended.store (false);
        atEnd.store (false);
        posNow.store ((double) readPos / fileRate);
    }

    if (was)
        running.store (true);
}

void MasterPlayer::play()
{
    if (! opened.load())
        return;

    if (atEnd.load() || positionSeconds() >= lengthSecs - 0.05)
        restartAt (hasSection() ? secA : 0.0);

    running.store (true);
    words = "Playing from " + juce::String (positionSeconds(), 1) + " s.";
}

void MasterPlayer::pause()
{
    if (! opened.load())
        return;

    if (mastering.load())
        closeMaster (true);

    fadeAndHold();
    words = "Paused at " + juce::String (positionSeconds(), 1) + " s.";
}

void MasterPlayer::seek (double seconds)
{
    if (! opened.load() || mastering.load())
        return;

    restartAt (juce::jlimit (0.0, lengthSecs, seconds));
    words = "At " + juce::String (positionSeconds(), 1) + " s.";
}

void MasterPlayer::setSection (double a, double b)
{
    if (! opened.load() || mastering.load())
        return;

    a = juce::jlimit (0.0, lengthSecs, a);
    b = juce::jlimit (0.0, lengthSecs, b);

    if (b < a)
        std::swap (a, b);

    if (b - a < 0.25)
        a = b = 0.0;        // too short to be a section: cleared

    secA = a;
    secB = b;

    if (! hasSection())
        loop = false;

    // Reading ahead may already be past the new end: read again from where it is heard now.
    const double here = positionSeconds();
    restartAt (hasSection() && loop && (here < secA || here >= secB) ? secA : here);
    words = hasSection() ? "Section " + juce::String (secA, 1) + " to " + juce::String (secB, 1) + " s." : juce::String ("Section cleared.");
}

void MasterPlayer::setLoop (bool on)
{
    if (! opened.load() || mastering.load())
        return;

    loop = on && hasSection();
    const double here = positionSeconds();
    restartAt (loop && (here < secA || here >= secB) ? secA : here);
    words = loop ? "The section goes round and round." : "Plays on past the section.";
}

//==============================================================================
juce::String MasterPlayer::startMaster (int chainDelay)
{
    if (! opened.load())
        return "No recording is open in the player.";

    if (mastering.load())
        return "A master is being written already.";

    const double from = hasSection() ? secA : 0.0;
    const double to = hasSection() ? secB : lengthSecs;
    const double early = juce::jmin (preRoll, from);

    // The new file, at the recording's own rate: 48 kHz when the rig runs at 96.
    const int newFactor = rate >= 88000.0 ? 2 : 1;
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    auto file = where.getChildFile (juce::String (masterPrefix) + stamp + (hasSection() ? " (" + juce::String (from, 0) + " to " + juce::String (to, 0) + " s)" : juce::String()) + ".wav");
    file = file.getNonexistentSibling (false);

    // Written under a name that says so, and given its own name only when it is finished (closeMaster): a master cut
    // short by a crash is never taken for a finished one, by the Drive upload or anyone (Tom, 30 Dec 2026).
    finalFile = file;
    file = file.getSiblingFile (file.getFileNameWithoutExtension() + juce::String (beingWritten) + ".wav").getNonexistentSibling (false);

    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

    if (stream == nullptr)
        return "Could not write " + file.getFileName() + ".";

    juce::WavAudioFormat wav;
    auto made = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                 .withSampleRate (rate / newFactor)
                                                 .withNumChannels (2)
                                                 .withBitsPerSample (24));
    if (made == nullptr)
        return "Could not start a WAV file at " + juce::String (rate / newFactor) + " Hz.";

    if (! writeThread.isThreadRunning())
        writeThread.startThread();

    auto fresh = std::make_unique<QueuedWriter> (made.release(), writeThread, 1 << 17);
    const auto coefs = fx::HalfBand::design (0.04);

    fadeAndHold();

    {
        const juce::SpinLock::ScopedLockType guard (lock);
        writer = std::move (fresh);
        factor = newFactor;

        for (int c = 0; c < 2; ++c)
        {
            down[(size_t) c].setCoefs (coefs);
            down[(size_t) c].clear();
            half[(size_t) c].assign ((size_t) juce::jmax (16, block), 0.0f);
        }

        haveCarry = false;
        carry = {};
        masterFed = false;
        masterSkip = (juce::int64) std::llround (early * rate) + juce::jmax (0, chainDelay);
        masterTarget = (juce::int64) std::llround ((to - from) * rate);
        skipped = 0;
        masterWritten.store (0);
        masterLost.store (0);
        masterFull.store (false);
        mastering.store (true);
    }

    restartAt (from - early);

    {
        // Full from the first sample: with no early start (a master of the whole recording) a fade in would be in the file.
        const juce::SpinLock::ScopedLockType guard (lock);
        gain = 1.0f;
    }

    running.store (true);
    lastFile = file;
    words = "Writing " + file.getFileName() + ".";
    return {};
}

double MasterPlayer::masterDone() const noexcept
{
    return masterTarget > 0 ? juce::jlimit (0.0, 1.0, (double) masterWritten.load() / (double) masterTarget) : 0.0;
}

void MasterPlayer::stopMaster()
{
    if (mastering.load())
        closeMaster (true);
}

void MasterPlayer::closeMaster (bool cutShort)
{
    std::unique_ptr<QueuedWriter> old;

    {
        const juce::SpinLock::ScopedLockType guard (lock);
        mastering.store (false);
        old = std::move (writer);
    }

    old.reset();        // writes out the rest and closes the file

    if (lastFile.existsAsFile() && lastFile.getFileName().contains (beingWritten))
    {
        const auto done = cutShort ? finalFile.getSiblingFile (finalFile.getFileNameWithoutExtension() + " (cut short).wav").getNonexistentSibling (false)
                                   : finalFile.getNonexistentSibling (false);

        if (lastFile.moveFileTo (done))
            lastFile = done;
    }

    words = (cutShort ? "Stopped early: " : "Written: ") + lastFile.getFileName() + (masterLost.load() > 0 ? ". WARNING: the drive did not keep up, some sound is missing." : ".");
}

juce::String MasterPlayer::discardLast()
{
    if (mastering.load())
        return "It is still being written. Stop it first.";

    if (lastFile == juce::File() || ! lastFile.existsAsFile() || ! lastFile.getFileName().startsWith (masterPrefix))
        return "There is no master to discard.";

    const auto name = lastFile.getFileName();

    if (! lastFile.deleteFile())
        return "Could not delete " + name + ".";

    lastFile = juce::File();
    words = "Discarded " + name + ".";
    return {};
}

void MasterPlayer::tick()
{
    if (mastering.load() && masterFull.load())
    {
        closeMaster (false);
        fadeAndHold();
        restartAt (hasSection() ? secA : 0.0);
    }
    else if (opened.load() && running.load() && atEnd.load() && ! mastering.load())
    {
        running.store (false);
        words = "The end of the recording.";
    }
}

//==============================================================================
std::vector<float> MasterPlayer::peaks() const
{
    const juce::SpinLock::ScopedLockType hold (peakLock);
    return peakList;
}

void MasterPlayer::scanPeaks()
{
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (preMasterIn (where)));

    if (r == nullptr || r->lengthInSamples <= 0)
    {
        peaksDone.store (true);
        return;
    }

    std::vector<float> list ((size_t) peakBins, 0.0f);
    const auto total = r->lengthInSamples;
    juce::AudioBuffer<float> buf ((int) juce::jmax (1u, r->numChannels), 16384);

    for (juce::int64 at = 0; at < total;)
    {
        if (threads && scanner != nullptr && scanner->threadShouldExit())
            return;

        const int now = (int) juce::jmin<juce::int64> (buf.getNumSamples(), total - at);
        r->read (&buf, 0, now, at, true, true);

        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            const float* d = buf.getReadPointer (ch);

            for (int i = 0; i < now; ++i)
            {
                auto& bin = list[(size_t) juce::jmin<juce::int64> (peakBins - 1, (at + i) * peakBins / total)];
                bin = juce::jmax (bin, std::abs (d[i]));
            }
        }

        at += now;
    }

    {
        const juce::SpinLock::ScopedLockType hold (peakLock);
        peakList = std::move (list);
    }

    peaksDone.store (true);
}

juce::String MasterPlayer::reportText() const
{
    juce::String t;
    t << "MASTER PLAYER\n";

    if (! opened.load())
        t << "Closed." << (lastFile != juce::File() ? " Last master: " + lastFile.getFileName() + "." : juce::String()) << "\n";
    else
        t << "Open: " << current << ", " << (running.load() ? "playing" : "paused") << " at " << juce::String (positionSeconds(), 1) << " of "
          << juce::String (lengthSecs, 1) << " s" << (hasSection() ? ", section " + juce::String (secA, 1) + " to " + juce::String (secB, 1) + " s" + (loop ? " round and round" : "") : juce::String())
          << ". File at " << juce::String (fileRate / 1000.0, 1) << " kHz, played at " << juce::String (rate / 1000.0, 1) << " kHz."
          << (mastering.load() ? " Writing a master: " + juce::String (juce::roundToInt (masterDone() * 100.0)) + "%." : juce::String()) << "\n";

    if (missed.load() > 0)
        t << "MASTER PLAYER WARNING: the drive did not keep up " << missed.load() << " times (a moment of silence each time).\n";

    return t;
}

//==============================================================================
void MasterPlayer::run()
{
    while (! threadShouldExit())
        if (! pump())
            wait (4);
}

void MasterPlayer::fillNow()
{
    while (pump()) {}
}

bool MasterPlayer::pump()
{
    const juce::ScopedLock reading (readLock);

    if (readerDone || reader == nullptr || rate <= 0.0)
        return false;

    const double step = fileRate / rate;
    const bool same = std::abs (step - 1.0) < 1.0e-9;

    if (fifo.getFreeSpace() < (int) ((readChunk + spare) / step) + 8)
        return false;

    // ---- read: a section going round runs from its end straight into its start ----
    const int want = juce::jmin (readChunk, (int) stage[0].size() - staged);
    int got = 0;
    bool reachedEnd = false;

    while (got < want)
    {
        const auto left = readEnd - readPos;

        if (left <= 0)
        {
            if (! readLoops) { reachedEnd = true; break; }
            readPos = loopFrom;
            continue;
        }

        const int now = (int) juce::jmin ((juce::int64) (want - got), left);
        reader->read (&readBuf, 0, now, readPos, true, true);

        for (int c = 0; c < 2; ++c)
            juce::FloatVectorOperations::copy (stage[(size_t) c].data() + staged + got, readBuf.getReadPointer (juce::jmin (c, readBuf.getNumChannels() - 1)), now);

        for (int i = 0; i < now; ++i)
            stagePos[(size_t) (staged + got + i)] = (double) (readPos + i) / fileRate;

        got += now;
        readPos += now;
    }

    staged += got;

    // ---- bring it to the interface's rate ----
    int made = 0;

    if (same)
    {
        made = staged;

        for (int c = 0; c < 2; ++c)
            juce::FloatVectorOperations::copy (resampled[(size_t) c].data(), stage[(size_t) c].data(), made);

        std::copy (stagePos.begin(), stagePos.begin() + made, resampledPos.begin());
        staged = 0;
    }
    else
    {
        if (reachedEnd)
        {
            const int upTo = juce::jmin ((int) stage[0].size(), staged + spare);
            const double last = staged > 0 ? stagePos[(size_t) (staged - 1)] : (double) readPos / fileRate;

            for (int c = 0; c < 2; ++c)
                std::fill (stage[(size_t) c].begin() + staged, stage[(size_t) c].begin() + upTo, 0.0f);

            std::fill (stagePos.begin() + staged, stagePos.begin() + upTo, last);
            staged = upTo;
        }

        made = juce::jmin ((int) resampled[0].size(), juce::jmax (0, (int) ((double) (staged - spare) / step)));
        int used = 0;

        if (made > 0)
            for (int c = 0; c < 2; ++c)
                used = resamplers[(size_t) c].process (step, stage[(size_t) c].data(), resampled[(size_t) c].data(), made);

        used = juce::jlimit (0, staged, used);

        for (int i = 0; i < made; ++i)
            resampledPos[(size_t) i] = stagePos[(size_t) juce::jlimit (0, juce::jmax (0, staged - 1), (int) ((double) i * step))];

        for (int c = 0; c < 2; ++c)
            std::copy (stage[(size_t) c].begin() + used, stage[(size_t) c].begin() + staged, stage[(size_t) c].begin());

        std::copy (stagePos.begin() + used, stagePos.begin() + staged, stagePos.begin());
        staged -= used;
    }

    // ---- queue it ----
    if (made > 0)
    {
        int start1, size1, start2, size2;
        fifo.prepareToWrite (made, start1, size1, start2, size2);

        for (int c = 0; c < 2; ++c)
        {
            if (size1 > 0) juce::FloatVectorOperations::copy (ring[(size_t) c].data() + start1, resampled[(size_t) c].data(), size1);
            if (size2 > 0) juce::FloatVectorOperations::copy (ring[(size_t) c].data() + start2, resampled[(size_t) c].data() + size1, size2);
        }

        if (size1 > 0) std::copy (resampledPos.begin(), resampledPos.begin() + size1, ringPos.begin() + start1);
        if (size2 > 0) std::copy (resampledPos.begin() + size1, resampledPos.begin() + size1 + size2, ringPos.begin() + start2);
        fifo.finishedWrite (size1 + size2);
    }

    if (reachedEnd && (same || staged <= spare + 2))
    {
        readerDone = true;
        ended.store (true);
    }

    return made > 0 || got > 0;
}

//==============================================================================
bool MasterPlayer::replace (float* left, float* right, int n) noexcept
{
    const rtwatch::Scope soundThreadWatch;

    if (! opened.load (std::memory_order_relaxed))
        return false;

    const juce::SpinLock::ScopedTryLockType guard (lock);

    if (! guard.isLocked() || n <= 0 || n > block || ring[0].empty())
    {
        juce::FloatVectorOperations::clear (left, juce::jmax (0, n));
        juce::FloatVectorOperations::clear (right, juce::jmax (0, n));
        return true;
    }

    const bool go = running.load (std::memory_order_relaxed);
    const bool stopping = fadeOut.load (std::memory_order_relaxed);
    const bool over = ended.load (std::memory_order_relaxed);
    const int ready = fifo.getNumReady();

    if (! primed && (ready >= primeFrames || (over && ready > 0)))
        primed = true;

    int take = 0;

    if (go && primed)
    {
        if (ready >= n)     take = n;
        else if (over)      take = ready;       // the last block
        else                missed.fetch_add (1, std::memory_order_relaxed);
    }

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;

    if (take > 0)
        fifo.prepareToRead (take, start1, size1, start2, size2);

    // A master counts from the first block the recording really reaches the chain (bug check, 28 Dec 2026): until the reading
    // thread has the queue primed after Rec, the blocks are silence, and counted they ate into the early start and the chain's
    // delay, so the file began that much early and ended that much short.
    if (take > 0 && mastering.load (std::memory_order_relaxed))
        masterFed = true;

    float* outs[2] { left, right };
    const float step = 1.0f / (float) juce::jmax (1.0, rate * 0.01);       // a 10 ms fade in and out
    const float target = go && ! stopping ? 1.0f : 0.0f;
    float g = gain;

    for (int c = 0; c < 2; ++c)
    {
        auto* o = outs[c];

        if (size1 > 0) juce::FloatVectorOperations::copy (o, ring[(size_t) c].data() + start1, size1);
        if (size2 > 0) juce::FloatVectorOperations::copy (o + size1, ring[(size_t) c].data() + start2, size2);
        if (take < n)  juce::FloatVectorOperations::clear (o + take, n - take);

        g = gain;

        if (g < 1.0f || target < 1.0f)
            for (int k = 0; k < n; ++k)
            {
                g = target > g ? juce::jmin (target, g + step) : juce::jmax (target, g - step);
                o[k] *= g;
            }
    }

    gain = g;

    if (take > 0)
    {
        posNow.store (ringPos[(size_t) (size2 > 0 ? start2 + size2 - 1 : start1 + size1 - 1)] + 1.0 / fileRate, std::memory_order_relaxed);
        fifo.finishedRead (take);
    }

    if (stopping && gain <= 0.0f)
        faded.store (true, std::memory_order_relaxed);

    if (over && primed && fifo.getNumReady() == 0)
        atEnd.store (true, std::memory_order_relaxed);

    return true;
}

void MasterPlayer::take (const float* left, const float* right, int n) noexcept
{
    const rtwatch::Scope soundThreadWatch;

    if (! mastering.load (std::memory_order_relaxed) || masterFull.load (std::memory_order_relaxed))
        return;

    const juce::SpinLock::ScopedTryLockType guard (lock);

    if (! guard.isLocked() || writer == nullptr || n <= 0 || ! masterFed)
        return;

    // Leave out the early start and the chain's own delay, then keep exactly as much as is being mastered.
    int from = 0;

    if (skipped < masterSkip)
    {
        from = (int) juce::jmin<juce::int64> (n, masterSkip - skipped);
        skipped += from;
    }

    const auto written = masterWritten.load (std::memory_order_relaxed);
    const int count = (int) juce::jmin<juce::int64> (n - from, masterTarget - written);

    if (count <= 0)
    {
        if (written >= masterTarget)
            masterFull.store (true, std::memory_order_relaxed);
        return;
    }

    const float* src[2] { left + from, right + from };

    if (factor == 1)
    {
        if (! writer->write (src, count))
            masterLost.fetch_add (count, std::memory_order_relaxed);
    }
    else if (count <= (int) half[0].size() * 2)
    {
        // Two samples in, one out, through a half-band filter (as the recorder does), so nothing above the new top folds down.
        int made = 0;
        bool have = haveCarry;

        for (int c = 0; c < 2; ++c)
        {
            made = 0;
            have = haveCarry;
            float hold = carry[(size_t) c];

            for (int i = 0; i < count; ++i)
            {
                if (! have) { hold = src[c][i]; have = true; }
                else        { half[(size_t) c][(size_t) made++] = (float) down[(size_t) c].down (hold, src[c][i]); have = false; }
            }

            carry[(size_t) c] = hold;
        }

        haveCarry = have;
        const float* outs[2] { half[0].data(), half[1].data() };

        if (made > 0 && ! writer->write (outs, made))
            masterLost.fetch_add (made, std::memory_order_relaxed);
    }

    masterWritten.store (written + count, std::memory_order_relaxed);

    if (written + count >= masterTarget)
        masterFull.store (true, std::memory_order_relaxed);
}

} // namespace gigrig
