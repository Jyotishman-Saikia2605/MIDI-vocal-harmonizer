#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include "DSP/AudioSafety.h"
#include "DSP/HarmonyEngine.h"
#include "DSP/RubberBandPitchShifter.h"
#include "DSP/YinPitchDetector.h"
#include "MIDI/MidiNoteState.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace harmonizer::audio
{

enum class AudioEngineStatus : int
{
    Stopped = 0,
    Running,
    Disconnected,
    Error
};

struct MeterSnapshot
{
    float inputPeak       = 0.0f;
    float inputRms        = 0.0f;
    bool  inputClip       = false;
    float outputLeftPeak  = 0.0f;
    float outputLeftRms   = 0.0f;
    float outputRightPeak = 0.0f;
    float outputRightRms  = 0.0f;
    bool  outputClip      = false;
};

/**
 * Real-time audio device manager and mono-to-stereo passthrough processor.
 * Designed for ASIO and Windows Audio (WASAPI) interfaces such as the Focusrite Scarlett 2i2.
 * All audio-callback paths are lock-free and allocation-free.
 */
class AudioEngine final : public juce::ChangeBroadcaster,
                          private juce::AudioIODeviceCallback,
                          private juce::ChangeListener
{
public:
    static constexpr double kDefaultSampleRate = 48000.0;
    static constexpr int    kDefaultBufferSize = 128;
    static constexpr std::array<int, 4> kConfigurableBufferSizes { 64, 128, 256, 512 };

    AudioEngine();
    ~AudioEngine() override;

    void initialise();
    void shutdown();

    // Device & format controls (message thread only)
    juce::StringArray getAvailableDriverTypes();
    juce::String getCurrentDriverType() const;
    juce::String setDriverType (const juce::String& driverTypeName);

    bool currentDriverHasSeparateInputsAndOutputs() const;
    juce::StringArray getAvailableInputDevices();
    juce::StringArray getAvailableOutputDevices();
    juce::String getCurrentInputDeviceName() const;
    juce::String getCurrentOutputDeviceName() const;
    juce::String setAudioDevices (const juce::String& inputDeviceName,
                                  const juce::String& outputDeviceName);

    juce::StringArray getAvailableInputChannels() const;
    int getSelectedInputChannel() const noexcept;
    juce::String setSelectedInputChannel (int channelIndex);

    juce::Array<double> getAvailableSampleRates() const;
    double getCurrentSampleRate() const noexcept;
    juce::String setSampleRate (double sampleRate);

    juce::Array<int> getAvailableBufferSizes() const;
    int getCurrentBufferSize() const noexcept;
    juce::String setBufferSize (int bufferSizeSamples);

    bool hasAsioControlPanel() const;
    void openAsioControlPanel();
    void rescanDevices();

    // Real-time monitoring & volume controls (lock-free atomic updates)
    void setMonitoringEnabled (bool enabled) noexcept;
    bool isMonitoringEnabled() const noexcept;

    void setMasterVolumeDb (float volumeDb) noexcept;
    float getMasterVolumeDb() const noexcept;
    float getMasterVolumeLinear() const noexcept;

    // Pitch shifter controls (lock-free atomic updates)
    void setPitchShifterBypassed (bool bypassed) noexcept;
    bool isPitchShifterBypassed() const noexcept;

    void setSemitoneShift (int semitones) noexcept;
    int getSemitoneShift() const noexcept;
    double getPitchRatio() const noexcept;

    void setFormantPreservation (bool enabled) noexcept;
    bool isFormantPreserved() const noexcept;

    bool isPitchShifterReady() const noexcept;
    int getShifterBlockSize() const noexcept;
    int getShifterStartDelaySamples() const noexcept;
    int getShifterTotalLatencySamples() const noexcept;
    double getShifterLatencyMs() const noexcept;

    // 3-Voice MIDI Harmony Engine controls & telemetry
    void setMidiNoteState (midi::MidiNoteState* noteState) noexcept;

    void setHarmonyEnabled (bool enabled) noexcept;
    bool isHarmonyEnabled() const noexcept;

    void setHarmonyGlobalVolumeDb (float volumeDb) noexcept;
    float getHarmonyGlobalVolumeDb() const noexcept;

    void setHarmonyVoiceVolumeDb (int voiceIndex, float volumeDb) noexcept;
    float getHarmonyVoiceVolumeDb (int voiceIndex) const noexcept;

    void setHarmonyMaxVoices (int maxVoices) noexcept;
    int getHarmonyMaxVoices() const noexcept;

    void setHarmonyFormantPreservation (bool enabled) noexcept;
    bool isHarmonyFormantPreserved() const noexcept;

    dsp::HarmonyEngineTelemetry getHarmonyTelemetry() const noexcept;
    dsp::HarmonyEngine& getHarmonyEngine() noexcept { return harmonyEngine; }

    // Status & metering (thread-safe reads for UI timer)
    AudioEngineStatus getStatus() const noexcept;
    juce::String getLastErrorMessage() const;
    double getCpuUsagePercent() const noexcept;
    int getXRunCount() const noexcept;
    double getRoundTripLatencyMs() const noexcept;

    MeterSnapshot consumeMeterSnapshot() noexcept;
    dsp::PitchDetectionResult getLatestPitchDetection() const noexcept;

    juce::AudioDeviceManager& getDeviceManager() noexcept { return deviceManager; }

    // AudioIODeviceCallback (public so unit tests can invoke callbacks directly)
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void audioDeviceError (const juce::String& errorMessage) override;

private:
    // ChangeListener
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;

    juce::String applySetupWithFallback (juce::AudioDeviceManager::AudioDeviceSetup setup);
    void finalizeConfigurationChange();
    void updateErrorMessageLockFree (const juce::String& message) noexcept;
    void clearErrorMessageLockFree() noexcept;
    void publishPitchResultLockFree (const dsp::PitchDetectionResult& result) noexcept;
    void syncDeviceMetadata();

    static void atomicUpdateMax (std::atomic<float>& target, float candidate) noexcept;

    juce::AudioDeviceManager deviceManager;

    dsp::LinearGainSmoother outputGainSmoother;
    dsp::LinearGainSmoother shifterMixSmoother;
    dsp::YinPitchDetector pitchDetector;
    dsp::RubberBandPitchShifter pitchShifter;
    dsp::HarmonyEngine harmonyEngine;

    std::atomic<midi::MidiNoteState*> midiNoteStatePtr { nullptr };
    midi::MidiNoteState fallbackMidiState;

    std::vector<float> dryScratchBuffer;
    std::vector<float> shiftedScratchBuffer;

    std::atomic<std::uint32_t> pitchSeq { 0 };
    dsp::PitchDetectionResult latestPitch {};

    std::atomic<bool> monitoringEnabled { true };
    std::atomic<float> masterVolumeDb { 0.0f };
    std::atomic<float> masterVolumeLinear { 1.0f };
    std::atomic<int> selectedInputChannel { 0 };

    std::atomic<bool> pitchShifterBypassed { true };
    std::atomic<int>  semitoneShift        { 0 };
    std::atomic<bool> formantPreserved     { true };
    std::atomic<bool> pitchShifterReady    { false };
    std::atomic<int>  shifterBlockSize     { 0 };
    std::atomic<int>  shifterStartDelay    { 0 };
    std::atomic<int>  shifterTotalLatency  { 0 };

    std::atomic<int> engineStatus { static_cast<int> (AudioEngineStatus::Stopped) };
    std::atomic<double> activeSampleRate { 0.0 };
    std::atomic<int> activeBufferSize { 0 };
    std::atomic<bool> deviceWasEverRunning { false };

    // Lock-free meter accumulators
    std::atomic<float> inputPeakAccum { 0.0f };
    std::atomic<float> inputRmsLatest { 0.0f };
    std::atomic<bool>  inputClipFlag  { false };

    std::atomic<float> outLeftPeakAccum  { 0.0f };
    std::atomic<float> outLeftRmsLatest  { 0.0f };
    std::atomic<float> outRightPeakAccum { 0.0f };
    std::atomic<float> outRightRmsLatest { 0.0f };
    std::atomic<bool>  outputClipFlag    { false };

    // Lock-free seqlock error buffer (safe to write from any thread in audioDeviceError)
    std::atomic_flag errorWriterLock = ATOMIC_FLAG_INIT;
    std::atomic<std::uint32_t> errorSeq { 0 };
    std::array<char, 256> errorBuffer {};

    juce::String lastConfigError;
    juce::String requestedInputDeviceName;
    juce::String requestedOutputDeviceName;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};

} // namespace harmonizer::audio
