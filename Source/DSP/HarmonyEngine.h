#pragma once

#include "DSP/AudioSafety.h"
#include "DSP/HarmonyTypes.h"
#include "DSP/RubberBandPitchShifter.h"
#include "MIDI/MidiNoteState.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace harmonizer::dsp
{

/**
 * Real-time three-voice MIDI-controlled vocal harmonizer.
 *
 * Owns three independent RubberBandPitchShifter instances, deterministic
 * 3-voice MIDI allocation with voice stealing, YIN-tracked pitch ratios,
 * shared worst-case latency compensation, and lock-free UI telemetry.
 *
 * All buffers and Rubber Band instances are allocated in prepare().
 * Audio-thread calls perform zero allocations, locks, or file I/O.
 */
class HarmonyEngine final
{
public:
    HarmonyEngine();
    ~HarmonyEngine() = default;

    void prepare (double sampleRate, int maxBlockSize);
    void reset() noexcept;

    /**
     * Drains incoming MIDI events from MidiNoteState without running Rubber Band
     * audio processing (used when harmony is bypassed so active keys stay tracked
     * and the SPSC FIFO never overflows).
     */
    void consumeMidiOnly (midi::MidiNoteState& noteState,
                          const PitchDetectionResult& pitch = {}) noexcept;

    bool isWetActive() const noexcept;

    /**
     * Processes one audio block on the audio thread: consumes MIDI events,
     * updates voice pitch ratios from YIN, shifts active voices via independent
     * Rubber Band instances, time-aligns dry vocal, and mixes to monoOut.
     * dryInput and monoOut may alias only if not identical, though keeping them
     * separate is preferred.
     */
    void processBlock (const float* dryInput,
                       float* monoOut,
                       int numSamples,
                       const PitchDetectionResult& pitch,
                       midi::MidiNoteState& noteState) noexcept;

    // Thread-safe atomic controls (UI -> Audio)
    void setEnabled (bool enabled) noexcept;
    bool isEnabled() const noexcept;

    void setGlobalVolumeDb (float volumeDb) noexcept;
    float getGlobalVolumeDb() const noexcept;

    void setVoiceVolumeDb (int voiceIndex, float volumeDb) noexcept;
    float getVoiceVolumeDb (int voiceIndex) const noexcept;

    void setMaxVoices (int count) noexcept;
    int getMaxVoices() const noexcept;

    void setFormantPreservation (bool enabled) noexcept;
    bool isFormantPreserved() const noexcept;

    bool isPrepared() const noexcept;
    int getDryCompensationDelaySamples() const noexcept;
    double getDryCompensationLatencyMs() const noexcept;

    HarmonyEngineTelemetry getTelemetry() const noexcept;

private:
    struct VoiceSlot
    {
        HarmonyVoiceStatus status          = HarmonyVoiceStatus::Off;
        int                midiNote        = -1;
        std::uint8_t       velocity        = 0;
        std::uint64_t      allocationOrder = 0;

        LinearGainSmoother gainSmoother;
        double             smoothedIntervalSemis = 0.0;
        double             lastSentPitchRatio    = 1.0;
        float              lastIntervalSemis     = 0.0f;
        bool               pitchNeedsSnap        = true;

        RubberBandPitchShifter shifter;
        std::vector<float>     outputBuffer;
    };

    void consumeMidiEvents (midi::MidiNoteState& noteState, int maxAllowedVoices) noexcept;
    void allocateVoice (int midiNote, std::uint8_t velocity, int maxAllowedVoices) noexcept;
    void releaseVoice (int midiNote) noexcept;
    void releaseAllVoices() noexcept;
    void publishTelemetryLockFree (const PitchDetectionResult& pitch,
                                   bool enabled,
                                   bool formantsOn,
                                   int maxVoicesLimit) noexcept;

    std::array<VoiceSlot, kMaxHarmonyVoices> voices {};

    double preparedSampleRate   = 48000.0;
    int    dryDelaySamples      = 0;
    bool   prepared             = false;

    std::uint64_t nextAllocationOrder = 0;
    std::uint64_t lastSeenPanicEpoch  = 0;

    FixedDelayLine     dryDelayLine;
    LinearGainSmoother wetMasterSmoother;
    std::vector<float> delayedDryBuffer;

    std::array<midi::MidiNoteEvent, 64> midiEventScratch {};

    // UI -> Audio atomic parameters
    std::atomic<bool>  enabledFlag       { false };
    std::atomic<float> globalVolumeDb    { -3.0f };
    std::atomic<float> globalVolumeLinear { 0.70794578f }; // -3.0 dB
    std::atomic<int>   maxVoicesCount    { kMaxHarmonyVoices };
    std::atomic<bool>  formantFlag       { true };
    std::array<std::atomic<float>, kMaxHarmonyVoices> voiceVolumesDb {};
    std::array<std::atomic<float>, kMaxHarmonyVoices> voiceVolumesLinear {};

    // Audio -> UI tear-free seqlock telemetry
    std::atomic<std::uint32_t> telemetrySeq { 0 };
    HarmonyEngineTelemetry     telemetrySnapshot {};
};

} // namespace harmonizer::dsp
