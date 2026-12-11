#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <cstdint>

namespace harmonizer::midi
{

enum class MidiEventType : std::uint8_t
{
    NoteOn = 0,
    NoteOff,
    AllNotesOff
};

struct MidiNoteEvent
{
    std::uint8_t  noteNumber       = 0;
    std::uint8_t  velocity         = 0;
    std::uint8_t  channel          = 1;
    bool          isNoteOn         = false;
    double        timestampSeconds = 0.0;
    MidiEventType type             = MidiEventType::NoteOff;
    std::uint64_t epoch            = 0;
};

/**
 * Lock-free, allocation-free polyphonic MIDI note state and SPSC event queues.
 * Safe for concurrent access across the OS MIDI callback thread, audio callback
 * thread, and UI message thread.
 */
class MidiNoteState final
{
public:
    static constexpr int kNumMidiNotes   = 128;
    static constexpr int kEventQueueSize = 512;

    MidiNoteState() = default;

    void recordNoteOn (std::uint8_t noteNumber,
                       std::uint8_t velocity,
                       std::uint8_t channel,
                       double timestampSeconds) noexcept
    {
        if (noteNumber >= kNumMidiNotes)
            return;

        // MIDI Note On with velocity 0 is semantically Note Off.
        if (velocity == 0)
        {
            recordNoteOff (noteNumber, 0, channel, timestampSeconds);
            return;
        }

        const auto order = orderCounter.fetch_add (1, std::memory_order_relaxed) + 1;
        noteOnOrder[noteNumber].store (order, std::memory_order_relaxed);
        noteVelocities[noteNumber].store (velocity, std::memory_order_release);

        lastNoteNumber.store (static_cast<int> (noteNumber), std::memory_order_relaxed);
        lastVelocity.store (static_cast<int> (velocity), std::memory_order_relaxed);
        lastIsNoteOn.store (true, std::memory_order_relaxed);
        totalNoteEvents.fetch_add (1, std::memory_order_relaxed);

        const MidiNoteEvent event {
            noteNumber,
            velocity,
            channel,
            true,
            timestampSeconds,
            MidiEventType::NoteOn,
            panicEpoch.load (std::memory_order_acquire)
        };
        pushToFifo (uiEventFifo, uiEventsBuffer, event);
        pushToFifo (audioEventFifo, audioEventsBuffer, event);
    }

    void recordNoteOff (std::uint8_t noteNumber,
                        std::uint8_t velocity,
                        std::uint8_t channel,
                        double timestampSeconds) noexcept
    {
        if (noteNumber >= kNumMidiNotes)
            return;

        noteVelocities[noteNumber].store (0, std::memory_order_release);
        noteOnOrder[noteNumber].store (0, std::memory_order_relaxed);

        lastNoteNumber.store (static_cast<int> (noteNumber), std::memory_order_relaxed);
        lastVelocity.store (static_cast<int> (velocity), std::memory_order_relaxed);
        lastIsNoteOn.store (false, std::memory_order_relaxed);
        totalNoteEvents.fetch_add (1, std::memory_order_relaxed);

        const MidiNoteEvent event {
            noteNumber,
            velocity,
            channel,
            false,
            timestampSeconds,
            MidiEventType::NoteOff,
            panicEpoch.load (std::memory_order_acquire)
        };
        pushToFifo (uiEventFifo, uiEventsBuffer, event);
        pushToFifo (audioEventFifo, audioEventsBuffer, event);
    }

    /**
     * Handles MIDI CC 120 / CC 123 (All Sound Off / All Notes Off) from the MIDI callback thread
     * and notifies both UI and audio SPSC queues so held harmony voices release cleanly.
     */
    void recordAllNotesOff (std::uint8_t channel, double timestampSeconds) noexcept
    {
        clearActiveNotes();
        totalNoteEvents.fetch_add (1, std::memory_order_relaxed);

        const MidiNoteEvent event {
            0,
            0,
            channel,
            false,
            timestampSeconds,
            MidiEventType::AllNotesOff,
            panicEpoch.load (std::memory_order_acquire)
        };
        pushToFifo (uiEventFifo, uiEventsBuffer, event);
        pushToFifo (audioEventFifo, audioEventsBuffer, event);
    }

    /**
     * Clears currently held note slots without erasing last-event telemetry.
     */
    void clearActiveNotes() noexcept
    {
        for (int note = 0; note < kNumMidiNotes; ++note)
        {
            noteVelocities[static_cast<size_t> (note)].store (0, std::memory_order_release);
            noteOnOrder[static_cast<size_t> (note)].store (0, std::memory_order_relaxed);
        }
    }

    /**
     * Clears all active note slots, resets telemetry, and bumps panicEpoch so the audio
     * thread releases all harmony voices and discards stale pre-disconnect FIFO events.
     * Should only be called when no MIDI input callback is concurrently writing.
     */
    void clearAllNotes() noexcept
    {
        panicEpoch.fetch_add (1, std::memory_order_acq_rel);
        clearActiveNotes();
        lastNoteNumber.store (-1, std::memory_order_relaxed);
        lastVelocity.store (0, std::memory_order_relaxed);
        lastIsNoteOn.store (false, std::memory_order_relaxed);
    }

    int popUiEvents (MidiNoteEvent* dest, int maxCount) noexcept
    {
        return popFromFifo (uiEventFifo, uiEventsBuffer, dest, maxCount);
    }

    int popAudioEvents (MidiNoteEvent* dest, int maxCount) noexcept
    {
        return popFromFifo (audioEventFifo, audioEventsBuffer, dest, maxCount);
    }

    void readActiveNotesSnapshot (std::array<std::uint8_t, kNumMidiNotes>& velocitiesOut,
                                  std::array<std::uint64_t, kNumMidiNotes>& orderOut) const noexcept
    {
        for (size_t i = 0; i < kNumMidiNotes; ++i)
        {
            velocitiesOut[i] = noteVelocities[i].load (std::memory_order_acquire);
            orderOut[i]      = noteOnOrder[i].load (std::memory_order_relaxed);
        }
    }

    std::uint64_t getPanicEpoch() const noexcept  { return panicEpoch.load (std::memory_order_acquire); }
    int getLastNoteNumber() const noexcept        { return lastNoteNumber.load (std::memory_order_relaxed); }
    int getLastVelocity() const noexcept          { return lastVelocity.load (std::memory_order_relaxed); }
    bool getLastIsNoteOn() const noexcept         { return lastIsNoteOn.load (std::memory_order_relaxed); }
    std::uint64_t getTotalEvents() const noexcept { return totalNoteEvents.load (std::memory_order_relaxed); }

private:
    static void pushToFifo (juce::AbstractFifo& fifo,
                            std::array<MidiNoteEvent, kEventQueueSize>& buffer,
                            const MidiNoteEvent& event) noexcept
    {
        const auto scope = fifo.write (1);
        if (scope.blockSize1 > 0)
            buffer[static_cast<size_t> (scope.startIndex1)] = event;
        else if (scope.blockSize2 > 0)
            buffer[static_cast<size_t> (scope.startIndex2)] = event;
    }

    static int popFromFifo (juce::AbstractFifo& fifo,
                            const std::array<MidiNoteEvent, kEventQueueSize>& buffer,
                            MidiNoteEvent* dest,
                            int maxCount) noexcept
    {
        if (dest == nullptr || maxCount <= 0)
            return 0;

        const int ready = fifo.getNumReady();
        const int toRead = std::min (ready, maxCount);
        if (toRead <= 0)
            return 0;

        const auto scope = fifo.read (toRead);
        int outIndex = 0;

        for (int i = 0; i < scope.blockSize1; ++i)
            dest[outIndex++] = buffer[static_cast<size_t> (scope.startIndex1 + i)];

        for (int i = 0; i < scope.blockSize2; ++i)
            dest[outIndex++] = buffer[static_cast<size_t> (scope.startIndex2 + i)];

        return outIndex;
    }

    std::array<std::atomic<std::uint8_t>, kNumMidiNotes> noteVelocities {};
    std::array<std::atomic<std::uint64_t>, kNumMidiNotes> noteOnOrder {};

    std::atomic<std::uint64_t> panicEpoch { 0 };
    std::atomic<std::uint64_t> orderCounter { 0 };
    std::atomic<int> lastNoteNumber { -1 };
    std::atomic<int> lastVelocity { 0 };
    std::atomic<bool> lastIsNoteOn { false };
    std::atomic<std::uint64_t> totalNoteEvents { 0 };

    juce::AbstractFifo uiEventFifo { kEventQueueSize };
    std::array<MidiNoteEvent, kEventQueueSize> uiEventsBuffer {};

    juce::AbstractFifo audioEventFifo { kEventQueueSize };
    std::array<MidiNoteEvent, kEventQueueSize> audioEventsBuffer {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiNoteState)
};

} // namespace harmonizer::midi
