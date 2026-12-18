#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace gigrig
{

/** Sound on its way to a file: the sound thread only copies it into a queue, a background thread writes the file.

    This stands where JUCE's AudioFormatWriter::ThreadedWriter stood until 18 Dec 2026, and does the same work with one
    thing left out. JUCE's own wakes the background thread at every write, and waking a thread takes a lock that the
    background thread also takes: so the sound thread, on every block of a recording and once for every file, took a lock
    that a thread of ordinary rank might be holding, and asked the system to wake it. The sound thread's watch
    (src/RtWatch.h) caught it. Here the sound thread takes no lock and makes no call into the system: the background thread
    comes round by itself every few milliseconds (a TimeSliceThread asks again after the time useTimeSlice gives back), and
    the queue holds more than a second.

    One thread may write and one thread reads (the TimeSliceThread). Taking the writer away (the destructor) writes out the
    rest and closes the file. */
class QueuedWriter final : private juce::TimeSliceClient
{
public:
    /** Takes the writer over. The thread must be running before the first write. */
    QueuedWriter (juce::AudioFormatWriter* writerToUse, juce::TimeSliceThread& backgroundThread, int samplesToQueue)
        : fifo (samplesToQueue),
          buffer ((int) writerToUse->getNumChannels(), samplesToQueue),
          thread (backgroundThread),
          writer (writerToUse)
    {
        thread.addTimeSliceClient (this);
    }

    ~QueuedWriter() override
    {
        thread.removeTimeSliceClient (this);

        while (writePending() == 0)
        {}
    }

    /** The sound thread. False if the queue is full (the drive cannot keep up): nothing of this block is kept then. */
    bool write (const float* const* data, int numSamples) noexcept
    {
        if (numSamples <= 0)
            return true;

        int start1, size1, start2, size2;
        fifo.prepareToWrite (numSamples, start1, size1, start2, size2);

        if (size1 + size2 < numSamples)
            return false;

        for (int i = buffer.getNumChannels(); --i >= 0;)
        {
            juce::FloatVectorOperations::copy (buffer.getWritePointer (i, start1), data[i], size1);

            if (size2 > 0)
                juce::FloatVectorOperations::copy (buffer.getWritePointer (i, start2), data[i] + size1, size2);
        }

        fifo.finishedWrite (size1 + size2);
        return true;
    }

private:
    int useTimeSlice() override     { return writePending(); }

    /** 0 = there may be more to write at once, otherwise the milliseconds until the next look. */
    int writePending()
    {
        int start1, size1, start2, size2;
        fifo.prepareToRead (fifo.getTotalSize() / 4, start1, size1, start2, size2);

        if (size1 <= 0)
            return 5;

        writer->writeFromAudioSampleBuffer (buffer, start1, size1);

        if (size2 > 0)
            writer->writeFromAudioSampleBuffer (buffer, start2, size2);

        fifo.finishedRead (size1 + size2);
        return 0;
    }

    juce::AbstractFifo fifo;
    juce::AudioBuffer<float> buffer;
    juce::TimeSliceThread& thread;
    std::unique_ptr<juce::AudioFormatWriter> writer;

    JUCE_DECLARE_NON_COPYABLE (QueuedWriter)
};

}
