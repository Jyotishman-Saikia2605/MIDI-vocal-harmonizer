#include "Audio/AudioEngine.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace harmonizer::audio
{

namespace
{

int scoreDeviceName (const juce::String& name)
{
    int score = 0;
    if (name.containsIgnoreCase ("Scarlett"))
        score += 100;
    if (name.containsIgnoreCase ("Focusrite") && name.containsIgnoreCase ("USB"))
        score += 80;
    else if (name.containsIgnoreCase ("Focusrite"))
        score += 30;
    if (name.containsIgnoreCase ("Thunderbolt"))
        score -= 40;
    return score;
}

juce::StringArray sortPreferredDevices (juce::StringArray names)
{
    std::stable_sort (names.begin(), names.end(), [] (const juce::String& a, const juce::String& b)
    {
        return scoreDeviceName (a) > scoreDeviceName (b);
    });
    return names;
}

juce::String findPreferredInterfaceName (const juce::StringArray& names)
{
    const auto sorted = sortPreferredDevices (names);
    return sorted.isEmpty() ? juce::String() : sorted[0];
}

double pickPreferredSampleRate (const juce::Array<double>& rates, double desiredRate)
{
    if (rates.contains (desiredRate))
        return desiredRate;

    if (rates.contains (44100.0))
        return 44100.0;

    return rates.isEmpty() ? desiredRate : rates.getFirst();
}

int pickPreferredBufferSize (const juce::Array<int>& sizes, int desiredSize)
{
    if (sizes.contains (desiredSize))
        return desiredSize;

    for (int candidate : AudioEngine::kConfigurableBufferSizes)
    {
        if (sizes.contains (candidate))
            return candidate;
    }

    return sizes.isEmpty() ? desiredSize : sizes.getFirst();
}

} // namespace

AudioEngine::AudioEngine()
{
    outputGainSmoother.prepare (kDefaultSampleRate, 0.015f);
    outputGainSmoother.reset (1.0f);

    shifterMixSmoother.prepare (kDefaultSampleRate, 0.015f);
    shifterMixSmoother.reset (0.0f);

    dryScratchBuffer.assign (4096, 0.0f);
    shiftedScratchBuffer.assign (4096, 0.0f);
}

AudioEngine::~AudioEngine()
{
    shutdown();
}

void AudioEngine::initialise()
{
    deviceManager.addChangeListener (this);
    deviceManager.addAudioCallback (this);

    const auto& types = deviceManager.getAvailableDeviceTypes();
    bool openedSuccessfully = false;

    auto tryOpenType = [&] (const juce::String& typeName) -> bool
    {
        juce::AudioIODeviceType* matchingType = nullptr;
        for (auto* type : types)
        {
            if (type != nullptr && type->getTypeName().equalsIgnoreCase (typeName))
            {
                matchingType = type;
                break;
            }
        }

        if (matchingType == nullptr)
            return false;

        matchingType->scanForDevices();
        const auto outputCandidates = sortPreferredDevices (matchingType->getDeviceNames (false));
        const auto inputCandidates  = sortPreferredDevices (matchingType->getDeviceNames (true));

        if (outputCandidates.isEmpty() && inputCandidates.isEmpty())
            return false;

        deviceManager.setCurrentAudioDeviceType (matchingType->getTypeName(), true);

        const int attempts = matchingType->hasSeparateInputsAndOutputs()
                                 ? 1
                                 : outputCandidates.size();

        for (int i = 0; i < attempts; ++i)
        {
            juce::AudioDeviceManager::AudioDeviceSetup setup;
            if (matchingType->hasSeparateInputsAndOutputs())
            {
                setup.outputDeviceName = outputCandidates.isEmpty() ? juce::String() : outputCandidates[0];
                setup.inputDeviceName  = inputCandidates.isEmpty()  ? juce::String() : inputCandidates[0];
            }
            else
            {
                setup.outputDeviceName = outputCandidates[i];
                setup.inputDeviceName  = outputCandidates[i];
            }

            requestedOutputDeviceName = setup.outputDeviceName;
            requestedInputDeviceName  = setup.inputDeviceName;

            setup.sampleRate = kDefaultSampleRate;
            setup.bufferSize = kDefaultBufferSize;
            setup.useDefaultInputChannels  = false;
            setup.useDefaultOutputChannels = false;
            setup.inputChannels.clear();
            setup.inputChannels.setBit (0);
            setup.outputChannels.clear();
            setup.outputChannels.setBit (0);
            setup.outputChannels.setBit (1);

            lastConfigError = applySetupWithFallback (setup);
            if (lastConfigError.isEmpty() && deviceManager.getCurrentAudioDevice() != nullptr)
                return true;
        }

        return false;
    };

    // Prefer ASIO when a connected ASIO interface (e.g. Focusrite USB ASIO) opens cleanly.
    openedSuccessfully = tryOpenType ("ASIO");

    // Fall back to Windows Audio (WASAPI) if no ASIO device is currently connected.
    if (! openedSuccessfully)
        openedSuccessfully = tryOpenType ("Windows Audio");

    if (! openedSuccessfully)
        tryOpenType ("DirectSound");

    // Adjust to exact preferred 48 kHz / {64,128,256,512} once device capabilities are known.
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        auto currentSetup = deviceManager.getAudioDeviceSetup();
        const auto rates  = device->getAvailableSampleRates();
        const auto sizes  = device->getAvailableBufferSizes();

        const double targetRate = pickPreferredSampleRate (rates, kDefaultSampleRate);
        const int targetSize    = pickPreferredBufferSize (sizes, kDefaultBufferSize);

        if (std::abs (currentSetup.sampleRate - targetRate) > 1.0 || currentSetup.bufferSize != targetSize)
        {
            currentSetup.sampleRate = targetRate;
            currentSetup.bufferSize = targetSize;
            const auto refineError = applySetupWithFallback (currentSetup);
            if (refineError.isNotEmpty())
                lastConfigError = refineError;
        }
    }

    finalizeConfigurationChange();
}

void AudioEngine::shutdown()
{
    deviceManager.removeAudioCallback (this);
    deviceManager.removeChangeListener (this);
    deviceManager.closeAudioDevice();
}

juce::StringArray AudioEngine::getAvailableDriverTypes()
{
    juce::StringArray result;
    for (auto* type : deviceManager.getAvailableDeviceTypes())
    {
        if (type != nullptr)
            result.add (type->getTypeName());
    }
    return result;
}

juce::String AudioEngine::getCurrentDriverType() const
{
    return deviceManager.getCurrentAudioDeviceType();
}

juce::String AudioEngine::setDriverType (const juce::String& driverTypeName)
{
    if (driverTypeName.isEmpty())
        return "Invalid driver type";

    clearErrorMessageLockFree();
    lastConfigError.clear();

    deviceManager.setCurrentAudioDeviceType (driverTypeName, true);

    if (auto* type = deviceManager.getCurrentDeviceTypeObject())
    {
        type->scanForDevices();
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        const auto outputNames = type->getDeviceNames (false);
        const auto inputNames  = type->getDeviceNames (true);

        if (type->hasSeparateInputsAndOutputs())
        {
            setup.outputDeviceName = findPreferredInterfaceName (outputNames);
            setup.inputDeviceName  = findPreferredInterfaceName (inputNames);
        }
        else
        {
            const auto unified = findPreferredInterfaceName (outputNames);
            setup.outputDeviceName = unified;
            setup.inputDeviceName  = unified;
        }

        setup.sampleRate = kDefaultSampleRate;
        setup.bufferSize = kDefaultBufferSize;
        setup.useDefaultInputChannels = false;
        setup.useDefaultOutputChannels = false;
        setup.inputChannels.clear();
        setup.inputChannels.setBit (juce::jmax (0, selectedInputChannel.load (std::memory_order_relaxed)));
        setup.outputChannels.clear();
        setup.outputChannels.setBit (0);
        setup.outputChannels.setBit (1);

        requestedOutputDeviceName = setup.outputDeviceName;
        requestedInputDeviceName  = setup.inputDeviceName;

        lastConfigError = applySetupWithFallback (setup);

        if (auto* device = deviceManager.getCurrentAudioDevice())
        {
            auto current = deviceManager.getAudioDeviceSetup();
            const double targetRate = pickPreferredSampleRate (device->getAvailableSampleRates(), kDefaultSampleRate);
            const int targetSize    = pickPreferredBufferSize (device->getAvailableBufferSizes(), kDefaultBufferSize);

            if (std::abs (current.sampleRate - targetRate) > 1.0 || current.bufferSize != targetSize)
            {
                current.sampleRate = targetRate;
                current.bufferSize = targetSize;
                applySetupWithFallback (current);
            }
        }
    }

    finalizeConfigurationChange();
    return lastConfigError;
}

bool AudioEngine::currentDriverHasSeparateInputsAndOutputs() const
{
    if (auto* type = deviceManager.getCurrentDeviceTypeObject())
        return type->hasSeparateInputsAndOutputs();

    return false;
}

juce::StringArray AudioEngine::getAvailableInputDevices()
{
    if (auto* type = deviceManager.getCurrentDeviceTypeObject())
    {
        type->scanForDevices();
        return type->getDeviceNames (true);
    }
    return {};
}

juce::StringArray AudioEngine::getAvailableOutputDevices()
{
    if (auto* type = deviceManager.getCurrentDeviceTypeObject())
    {
        type->scanForDevices();
        return type->getDeviceNames (false);
    }
    return {};
}

juce::String AudioEngine::getCurrentInputDeviceName() const
{
    const auto activeName = deviceManager.getAudioDeviceSetup().inputDeviceName;
    return activeName.isNotEmpty() ? activeName : requestedInputDeviceName;
}

juce::String AudioEngine::getCurrentOutputDeviceName() const
{
    const auto activeName = deviceManager.getAudioDeviceSetup().outputDeviceName;
    return activeName.isNotEmpty() ? activeName : requestedOutputDeviceName;
}

juce::String AudioEngine::setAudioDevices (const juce::String& inputDeviceName,
                                           const juce::String& outputDeviceName)
{
    clearErrorMessageLockFree();

    auto setup = deviceManager.getAudioDeviceSetup();
    setup.outputDeviceName = outputDeviceName;
    setup.inputDeviceName  = currentDriverHasSeparateInputsAndOutputs() ? inputDeviceName : outputDeviceName;

    requestedOutputDeviceName = setup.outputDeviceName;
    requestedInputDeviceName  = setup.inputDeviceName;

    if (setup.sampleRate <= 0.0)
        setup.sampleRate = kDefaultSampleRate;
    if (setup.bufferSize <= 0)
        setup.bufferSize = kDefaultBufferSize;

    setup.useDefaultInputChannels = false;
    setup.useDefaultOutputChannels = false;
    setup.inputChannels.clear();
    setup.inputChannels.setBit (juce::jmax (0, selectedInputChannel.load (std::memory_order_relaxed)));
    setup.outputChannels.clear();
    setup.outputChannels.setBit (0);
    setup.outputChannels.setBit (1);

    lastConfigError = applySetupWithFallback (setup);

    finalizeConfigurationChange();
    return lastConfigError;
}

juce::StringArray AudioEngine::getAvailableInputChannels() const
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
        return device->getInputChannelNames();

    return {};
}

int AudioEngine::getSelectedInputChannel() const noexcept
{
    return selectedInputChannel.load (std::memory_order_relaxed);
}

juce::String AudioEngine::setSelectedInputChannel (int channelIndex)
{
    const int safeChannel = juce::jmax (0, channelIndex);
    selectedInputChannel.store (safeChannel, std::memory_order_relaxed);

    auto setup = deviceManager.getAudioDeviceSetup();
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();
    setup.inputChannels.setBit (safeChannel);

    lastConfigError = applySetupWithFallback (setup);
    finalizeConfigurationChange();
    return lastConfigError;
}

juce::Array<double> AudioEngine::getAvailableSampleRates() const
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
        return device->getAvailableSampleRates();

    return {};
}

double AudioEngine::getCurrentSampleRate() const noexcept
{
    return activeSampleRate.load (std::memory_order_relaxed);
}

juce::String AudioEngine::setSampleRate (double sampleRate)
{
    if (sampleRate <= 0.0)
        return "Invalid sample rate";

    clearErrorMessageLockFree();
    auto setup = deviceManager.getAudioDeviceSetup();
    setup.sampleRate = sampleRate;

    lastConfigError = applySetupWithFallback (setup);
    finalizeConfigurationChange();
    return lastConfigError;
}

juce::Array<int> AudioEngine::getAvailableBufferSizes() const
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
        return device->getAvailableBufferSizes();

    return {};
}

int AudioEngine::getCurrentBufferSize() const noexcept
{
    return activeBufferSize.load (std::memory_order_relaxed);
}

juce::String AudioEngine::setBufferSize (int bufferSizeSamples)
{
    if (bufferSizeSamples <= 0)
        return "Invalid buffer size";

    clearErrorMessageLockFree();
    auto setup = deviceManager.getAudioDeviceSetup();
    setup.bufferSize = bufferSizeSamples;

    lastConfigError = applySetupWithFallback (setup);
    finalizeConfigurationChange();
    return lastConfigError;
}

bool AudioEngine::hasAsioControlPanel() const
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
        return device->hasControlPanel();

    return false;
}

void AudioEngine::openAsioControlPanel()
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        if (device->hasControlPanel())
            device->showControlPanel();
    }
}

void AudioEngine::rescanDevices()
{
    if (auto* type = deviceManager.getCurrentDeviceTypeObject())
        type->scanForDevices();

    if (deviceManager.getCurrentAudioDevice() == nullptr)
        setDriverType (deviceManager.getCurrentAudioDeviceType());
    else
        sendChangeMessage();
}

void AudioEngine::setMonitoringEnabled (bool enabled) noexcept
{
    monitoringEnabled.store (enabled, std::memory_order_relaxed);
}

bool AudioEngine::isMonitoringEnabled() const noexcept
{
    return monitoringEnabled.load (std::memory_order_relaxed);
}

void AudioEngine::setMasterVolumeDb (float volumeDb) noexcept
{
    const float clampedDb = juce::jlimit (-60.0f, 6.0f, volumeDb);
    masterVolumeDb.store (clampedDb, std::memory_order_relaxed);
    masterVolumeLinear.store (dsp::dbToLinear (clampedDb, -60.0f), std::memory_order_relaxed);
}

float AudioEngine::getMasterVolumeDb() const noexcept
{
    return masterVolumeDb.load (std::memory_order_relaxed);
}

float AudioEngine::getMasterVolumeLinear() const noexcept
{
    return masterVolumeLinear.load (std::memory_order_relaxed);
}

void AudioEngine::setPitchShifterBypassed (bool bypassed) noexcept
{
    pitchShifterBypassed.store (bypassed, std::memory_order_relaxed);
}

bool AudioEngine::isPitchShifterBypassed() const noexcept
{
    return pitchShifterBypassed.load (std::memory_order_relaxed);
}

void AudioEngine::setSemitoneShift (int semitones) noexcept
{
    semitoneShift.store (juce::jlimit (-12, 12, semitones), std::memory_order_relaxed);
}

int AudioEngine::getSemitoneShift() const noexcept
{
    return semitoneShift.load (std::memory_order_relaxed);
}

double AudioEngine::getPitchRatio() const noexcept
{
    return dsp::semitonesToPitchRatio (static_cast<double> (getSemitoneShift()));
}

void AudioEngine::setFormantPreservation (bool enabled) noexcept
{
    formantPreserved.store (enabled, std::memory_order_relaxed);
}

bool AudioEngine::isFormantPreserved() const noexcept
{
    return formantPreserved.load (std::memory_order_relaxed);
}

bool AudioEngine::isPitchShifterReady() const noexcept
{
    return pitchShifterReady.load (std::memory_order_acquire);
}

int AudioEngine::getShifterBlockSize() const noexcept
{
    return shifterBlockSize.load (std::memory_order_relaxed);
}

int AudioEngine::getShifterStartDelaySamples() const noexcept
{
    return shifterStartDelay.load (std::memory_order_relaxed);
}

int AudioEngine::getShifterTotalLatencySamples() const noexcept
{
    return shifterTotalLatency.load (std::memory_order_relaxed);
}

double AudioEngine::getShifterLatencyMs() const noexcept
{
    const double sr = activeSampleRate.load (std::memory_order_relaxed);
    const int samples = shifterTotalLatency.load (std::memory_order_relaxed);
    if (sr <= 0.0 || samples <= 0)
        return 0.0;

    return (static_cast<double> (samples) / sr) * 1000.0;
}

void AudioEngine::setMidiNoteState (midi::MidiNoteState* noteState) noexcept
{
    midiNoteStatePtr.store (noteState, std::memory_order_release);
}

void AudioEngine::setHarmonyEnabled (bool enabled) noexcept
{
    harmonyEngine.setEnabled (enabled);
}

bool AudioEngine::isHarmonyEnabled() const noexcept
{
    return harmonyEngine.isEnabled();
}

void AudioEngine::setHarmonyGlobalVolumeDb (float volumeDb) noexcept
{
    harmonyEngine.setGlobalVolumeDb (volumeDb);
}

float AudioEngine::getHarmonyGlobalVolumeDb() const noexcept
{
    return harmonyEngine.getGlobalVolumeDb();
}

void AudioEngine::setHarmonyVoiceVolumeDb (int voiceIndex, float volumeDb) noexcept
{
    harmonyEngine.setVoiceVolumeDb (voiceIndex, volumeDb);
}

float AudioEngine::getHarmonyVoiceVolumeDb (int voiceIndex) const noexcept
{
    return harmonyEngine.getVoiceVolumeDb (voiceIndex);
}

void AudioEngine::setHarmonyMaxVoices (int maxVoices) noexcept
{
    harmonyEngine.setMaxVoices (maxVoices);
}

int AudioEngine::getHarmonyMaxVoices() const noexcept
{
    return harmonyEngine.getMaxVoices();
}

void AudioEngine::setHarmonyFormantPreservation (bool enabled) noexcept
{
    harmonyEngine.setFormantPreservation (enabled);
}

bool AudioEngine::isHarmonyFormantPreserved() const noexcept
{
    return harmonyEngine.isFormantPreserved();
}

dsp::HarmonyEngineTelemetry AudioEngine::getHarmonyTelemetry() const noexcept
{
    return harmonyEngine.getTelemetry();
}

AudioEngineStatus AudioEngine::getStatus() const noexcept
{
    return static_cast<AudioEngineStatus> (engineStatus.load (std::memory_order_acquire));
}

juce::String AudioEngine::getLastErrorMessage() const
{
    std::array<char, 256> copy {};

    for (;;)
    {
        const auto seq1 = errorSeq.load (std::memory_order_acquire);
        if ((seq1 & 1u) != 0u)
            continue;

        copy = errorBuffer;

        const auto seq2 = errorSeq.load (std::memory_order_acquire);
        if (seq1 == seq2)
            break;
    }

    copy.back() = '\0';
    return juce::String::fromUTF8 (copy.data());
}

double AudioEngine::getCpuUsagePercent() const noexcept
{
    return deviceManager.getCpuUsage() * 100.0;
}

int AudioEngine::getXRunCount() const noexcept
{
    return deviceManager.getXRunCount();
}

double AudioEngine::getRoundTripLatencyMs() const noexcept
{
    auto* device = deviceManager.getCurrentAudioDevice();
    if (device == nullptr)
        return 0.0;

    const double sr = device->getCurrentSampleRate();
    if (sr <= 0.0)
        return 0.0;

    const int totalSamples = device->getInputLatencyInSamples()
                           + device->getOutputLatencyInSamples()
                           + device->getCurrentBufferSizeSamples();
    return (static_cast<double> (totalSamples) / sr) * 1000.0;
}

MeterSnapshot AudioEngine::consumeMeterSnapshot() noexcept
{
    MeterSnapshot snap;
    snap.inputPeak       = inputPeakAccum.exchange (0.0f, std::memory_order_relaxed);
    snap.inputRms        = inputRmsLatest.load (std::memory_order_relaxed);
    snap.inputClip       = inputClipFlag.exchange (false, std::memory_order_relaxed);

    snap.outputLeftPeak  = outLeftPeakAccum.exchange (0.0f, std::memory_order_relaxed);
    snap.outputLeftRms   = outLeftRmsLatest.load (std::memory_order_relaxed);
    snap.outputRightPeak = outRightPeakAccum.exchange (0.0f, std::memory_order_relaxed);
    snap.outputRightRms  = outRightRmsLatest.load (std::memory_order_relaxed);
    snap.outputClip      = outputClipFlag.exchange (false, std::memory_order_relaxed);
    return snap;
}

dsp::PitchDetectionResult AudioEngine::getLatestPitchDetection() const noexcept
{
    dsp::PitchDetectionResult copy {};

    for (;;)
    {
        const auto seq1 = pitchSeq.load (std::memory_order_acquire);
        if ((seq1 & 1u) != 0u)
            continue;

        copy = latestPitch;

        const auto seq2 = pitchSeq.load (std::memory_order_acquire);
        if (seq1 == seq2)
            break;
    }

    return copy;
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                                   int numInputChannels,
                                                   float* const* outputChannelData,
                                                   int numOutputChannels,
                                                   int numSamples,
                                                   const juce::AudioIODeviceCallbackContext& context)
{
    juce::ignoreUnused (context);

    if (numSamples <= 0)
        return;

    // Clear all output channels first to guarantee silence on unused channels.
    for (int ch = 0; ch < numOutputChannels; ++ch)
    {
        if (outputChannelData != nullptr && outputChannelData[ch] != nullptr)
            std::fill_n (outputChannelData[ch], numSamples, 0.0f);
    }

    // Resolve active mono microphone input channel safely.
    const float* monoInput = nullptr;
    if (inputChannelData != nullptr && numInputChannels > 0)
    {
        const int desiredCh = selectedInputChannel.load (std::memory_order_relaxed);
        if (desiredCh >= 0 && desiredCh < numInputChannels && inputChannelData[desiredCh] != nullptr)
        {
            monoInput = inputChannelData[desiredCh];
        }
        else
        {
            for (int ch = 0; ch < numInputChannels; ++ch)
            {
                if (inputChannelData[ch] != nullptr)
                {
                    monoInput = inputChannelData[ch];
                    break;
                }
            }
        }
    }

    float* outLeft  = (outputChannelData != nullptr && numOutputChannels > 0) ? outputChannelData[0] : nullptr;
    float* outRight = (outputChannelData != nullptr && numOutputChannels > 1) ? outputChannelData[1] : nullptr;

    const bool monEnabled   = monitoringEnabled.load (std::memory_order_relaxed);
    const float targetVol   = masterVolumeLinear.load (std::memory_order_relaxed);
    outputGainSmoother.setTarget (monEnabled ? targetVol : 0.0f);

    const bool shifterBypassed = pitchShifterBypassed.load (std::memory_order_relaxed);
    const int  targetSemitones = semitoneShift.load (std::memory_order_relaxed);
    const bool keepFormants    = formantPreserved.load (std::memory_order_relaxed);
    const bool shifterReadyNow = pitchShifterReady.load (std::memory_order_acquire);

    shifterMixSmoother.setTarget ((shifterBypassed || ! shifterReadyNow) ? 0.0f : 1.0f);

    float inPeak  = 0.0f;
    float inSqSum = 0.0f;
    bool  inClip  = false;

    float outLPeak  = 0.0f;
    float outLSqSum = 0.0f;
    float outRPeak  = 0.0f;
    float outRSqSum = 0.0f;
    bool  outClip   = false;

    const int maxChunk = static_cast<int> (dryScratchBuffer.size());
    int offset = 0;

    while (offset < numSamples)
    {
        const int chunk = std::min (numSamples - offset, maxChunk);

        for (int i = 0; i < chunk; ++i)
        {
            float inSample = (monoInput != nullptr) ? monoInput[offset + i] : 0.0f;
            if (! std::isfinite (inSample))
            {
                inSample = 0.0f;
                inClip = true;
            }

            const float absIn = std::abs (inSample);
            if (absIn > inPeak)
                inPeak = absIn;
            if (absIn >= 0.995f)
                inClip = true;
            inSqSum += inSample * inSample;

            dryScratchBuffer[static_cast<size_t> (i)] = inSample;
        }

        // Always keep YIN vocal pitch detection running on the raw dry microphone signal.
        dsp::PitchDetectionResult pitchResult {};
        if (monoInput != nullptr)
        {
            pitchResult = pitchDetector.processBlock (dryScratchBuffer.data(), chunk);
            publishPitchResultLockFree (pitchResult);
        }
        else
        {
            pitchDetector.reset();
            publishPitchResultLockFree ({});
        }

        auto* activeMidiState = midiNoteStatePtr.load (std::memory_order_acquire);
        auto& midiStateRef    = (activeMidiState != nullptr) ? *activeMidiState : fallbackMidiState;

        const bool useHarmony = harmonyEngine.isPrepared()
                             && (harmonyEngine.isEnabled() || harmonyEngine.isWetActive());

        if (useHarmony)
        {
            // Keep diagnostic manual shifter muted/idle while MIDI Harmony is active.
            shifterMixSmoother.reset (0.0f);
            harmonyEngine.processBlock (dryScratchBuffer.data(),
                                        shiftedScratchBuffer.data(),
                                        chunk,
                                        pitchResult,
                                        midiStateRef);
        }
        else
        {
            harmonyEngine.consumeMidiOnly (midiStateRef, pitchResult);

            // Diagnostic single-voice manual shifter path (dry vs shifted).
            const bool runShifter = shifterReadyNow && (! shifterBypassed || shifterMixSmoother.isSmoothing());
            if (runShifter)
            {
                pitchShifter.setPitchRatio (dsp::semitonesToPitchRatio (static_cast<double> (targetSemitones)));
                pitchShifter.setFormantPreservation (keepFormants);
                pitchShifter.processBlock (dryScratchBuffer.data(), shiftedScratchBuffer.data(), chunk);
            }
            else
            {
                std::fill_n (shiftedScratchBuffer.data(), chunk, 0.0f);
            }
        }

        for (int i = 0; i < chunk; ++i)
        {
            float mixedMono = 0.0f;
            if (useHarmony)
            {
                mixedMono = shiftedScratchBuffer[static_cast<size_t> (i)];
            }
            else
            {
                const float drySample     = dryScratchBuffer[static_cast<size_t> (i)];
                const float shiftedSample = shiftedScratchBuffer[static_cast<size_t> (i)];
                const float wetMix        = shifterMixSmoother.getNextValue();
                mixedMono = (1.0f - wetMix) * drySample + wetMix * shiftedSample;
            }

            const float smoothedGain = outputGainSmoother.getNextValue();
            const float processed    = mixedMono * smoothedGain;

            bool sampleClipped = false;
            const float safeOut = dsp::softLimitAndClamp (processed, sampleClipped);
            outClip = outClip || sampleClipped;

            if (outLeft != nullptr)
            {
                outLeft[offset + i] = safeOut;
                const float absL = std::abs (safeOut);
                if (absL > outLPeak)
                    outLPeak = absL;
                outLSqSum += safeOut * safeOut;
            }

            if (outRight != nullptr)
            {
                outRight[offset + i] = safeOut;
                const float absR = std::abs (safeOut);
                if (absR > outRPeak)
                    outRPeak = absR;
                outRSqSum += safeOut * safeOut;
            }
        }

        offset += chunk;
    }

    const float invSamples = 1.0f / static_cast<float> (numSamples);
    const float inRms  = std::sqrt (inSqSum * invSamples);
    const float outLRms = (outLeft  != nullptr) ? std::sqrt (outLSqSum * invSamples) : 0.0f;
    const float outRRms = (outRight != nullptr) ? std::sqrt (outRSqSum * invSamples) : 0.0f;

    atomicUpdateMax (inputPeakAccum, inPeak);
    inputRmsLatest.store (inRms, std::memory_order_relaxed);
    if (inClip)
        inputClipFlag.store (true, std::memory_order_relaxed);

    atomicUpdateMax (outLeftPeakAccum, outLPeak);
    outLeftRmsLatest.store (outLRms, std::memory_order_relaxed);
    atomicUpdateMax (outRightPeakAccum, outRPeak);
    outRightRmsLatest.store (outRRms, std::memory_order_relaxed);
    if (outClip)
        outputClipFlag.store (true, std::memory_order_relaxed);
}

void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    const double sr = (device != nullptr && device->getCurrentSampleRate() > 0.0)
                        ? device->getCurrentSampleRate()
                        : kDefaultSampleRate;
    const int bs = (device != nullptr) ? device->getCurrentBufferSizeSamples() : kDefaultBufferSize;

    const size_t scratchCap = static_cast<size_t> (std::max (4096, bs));
    if (dryScratchBuffer.size() < scratchCap)
        dryScratchBuffer.assign (scratchCap, 0.0f);
    if (shiftedScratchBuffer.size() < scratchCap)
        shiftedScratchBuffer.assign (scratchCap, 0.0f);

    outputGainSmoother.prepare (sr, 0.015f);
    const float initialGain = monitoringEnabled.load (std::memory_order_relaxed)
                                ? masterVolumeLinear.load (std::memory_order_relaxed)
                                : 0.0f;
    outputGainSmoother.reset (initialGain);

    shifterMixSmoother.prepare (sr, 0.015f);
    shifterMixSmoother.reset (pitchShifterBypassed.load (std::memory_order_relaxed) ? 0.0f : 1.0f);

    pitchDetector.prepare (sr, bs);
    publishPitchResultLockFree ({});

    pitchShifter.setFormantPreservation (formantPreserved.load (std::memory_order_relaxed));
    pitchShifter.setPitchRatio (dsp::semitonesToPitchRatio (static_cast<double> (semitoneShift.load (std::memory_order_relaxed))));
    pitchShifter.prepare (sr, bs);

    harmonyEngine.prepare (sr, bs);

    shifterBlockSize.store (pitchShifter.getConfiguredBlockSize(), std::memory_order_relaxed);
    shifterStartDelay.store (pitchShifter.getStartDelaySamples(), std::memory_order_relaxed);
    shifterTotalLatency.store (pitchShifter.getTotalLatencySamples(), std::memory_order_relaxed);
    pitchShifterReady.store (pitchShifter.isPrepared(), std::memory_order_release);

    activeSampleRate.store (sr, std::memory_order_relaxed);
    activeBufferSize.store (bs, std::memory_order_relaxed);
    deviceWasEverRunning.store (true, std::memory_order_relaxed);

    clearErrorMessageLockFree();
    engineStatus.store (static_cast<int> (AudioEngineStatus::Running), std::memory_order_release);
}

void AudioEngine::audioDeviceStopped()
{
    inputPeakAccum.store (0.0f, std::memory_order_relaxed);
    inputRmsLatest.store (0.0f, std::memory_order_relaxed);
    outLeftPeakAccum.store (0.0f, std::memory_order_relaxed);
    outLeftRmsLatest.store (0.0f, std::memory_order_relaxed);
    outRightPeakAccum.store (0.0f, std::memory_order_relaxed);
    outRightRmsLatest.store (0.0f, std::memory_order_relaxed);
    pitchDetector.reset();
    pitchShifter.reset();
    harmonyEngine.reset();
    pitchShifterReady.store (false, std::memory_order_release);
    publishPitchResultLockFree ({});

    const auto currentStatus = getStatus();
    if (currentStatus != AudioEngineStatus::Error)
    {
        const auto nextStatus = deviceWasEverRunning.load (std::memory_order_relaxed)
                                    ? AudioEngineStatus::Disconnected
                                    : AudioEngineStatus::Stopped;
        engineStatus.store (static_cast<int> (nextStatus), std::memory_order_release);
    }
}

void AudioEngine::audioDeviceError (const juce::String& errorMessage)
{
    updateErrorMessageLockFree (errorMessage);
    engineStatus.store (static_cast<int> (AudioEngineStatus::Error), std::memory_order_release);
}

void AudioEngine::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &deviceManager)
    {
        syncDeviceMetadata();
        sendChangeMessage();
    }
}

juce::String AudioEngine::applySetupWithFallback (juce::AudioDeviceManager::AudioDeviceSetup setup)
{
    juce::String error = deviceManager.setAudioDeviceSetup (setup, true);

    if (error.isNotEmpty() && (! setup.useDefaultInputChannels || ! setup.useDefaultOutputChannels))
    {
        // Some drivers reject explicit mono bitmasks on open; retry using driver default channel layout.
        setup.useDefaultInputChannels = true;
        setup.useDefaultOutputChannels = true;
        error = deviceManager.setAudioDeviceSetup (setup, true);
    }

    return error;
}

void AudioEngine::finalizeConfigurationChange()
{
    if (lastConfigError.isNotEmpty())
    {
        updateErrorMessageLockFree (lastConfigError);
        engineStatus.store (static_cast<int> (AudioEngineStatus::Error), std::memory_order_release);
    }
    else
    {
        clearErrorMessageLockFree();
        if (getStatus() == AudioEngineStatus::Error)
            engineStatus.store (static_cast<int> (AudioEngineStatus::Stopped), std::memory_order_release);
    }

    syncDeviceMetadata();
    sendChangeMessage();
}

void AudioEngine::updateErrorMessageLockFree (const juce::String& message) noexcept
{
    if (errorWriterLock.test_and_set (std::memory_order_acquire))
        return;

    const auto seq = errorSeq.load (std::memory_order_relaxed);
    errorSeq.store (seq + 1u, std::memory_order_release);

    const char* utf8 = message.toRawUTF8();
    const size_t maxCopy = errorBuffer.size() - 1;
    size_t len = 0;
    while (len < maxCopy && utf8[len] != '\0')
    {
        errorBuffer[len] = utf8[len];
        ++len;
    }
    errorBuffer[len] = '\0';

    errorSeq.store (seq + 2u, std::memory_order_release);
    errorWriterLock.clear (std::memory_order_release);
}

void AudioEngine::clearErrorMessageLockFree() noexcept
{
    updateErrorMessageLockFree (juce::String());
}

void AudioEngine::publishPitchResultLockFree (const dsp::PitchDetectionResult& result) noexcept
{
    const auto seq = pitchSeq.load (std::memory_order_relaxed);
    pitchSeq.store (seq + 1u, std::memory_order_release);
    latestPitch = result;
    pitchSeq.store (seq + 2u, std::memory_order_release);
}

void AudioEngine::syncDeviceMetadata()
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        activeSampleRate.store (device->getCurrentSampleRate(), std::memory_order_relaxed);
        activeBufferSize.store (device->getCurrentBufferSizeSamples(), std::memory_order_relaxed);

        const auto activeIns = device->getActiveInputChannels();
        const int currentSel = selectedInputChannel.load (std::memory_order_relaxed);
        if (currentSel < 0 || ! activeIns[currentSel])
        {
            const int firstBit = activeIns.findNextSetBit (0);
            if (firstBit >= 0)
                selectedInputChannel.store (firstBit, std::memory_order_relaxed);
        }

        if (device->isOpen() && device->isPlaying())
        {
            engineStatus.store (static_cast<int> (AudioEngineStatus::Running), std::memory_order_release);
        }
        else if (getStatus() != AudioEngineStatus::Error)
        {
            engineStatus.store (static_cast<int> (AudioEngineStatus::Disconnected), std::memory_order_release);
        }
    }
    else
    {
        activeSampleRate.store (0.0, std::memory_order_relaxed);
        activeBufferSize.store (0, std::memory_order_relaxed);

        if (getStatus() != AudioEngineStatus::Error)
        {
            const auto nextStatus = deviceWasEverRunning.load (std::memory_order_relaxed)
                                        ? AudioEngineStatus::Disconnected
                                        : AudioEngineStatus::Stopped;
            engineStatus.store (static_cast<int> (nextStatus), std::memory_order_release);
        }
    }
}

void AudioEngine::atomicUpdateMax (std::atomic<float>& target, float candidate) noexcept
{
    float prev = target.load (std::memory_order_relaxed);
    while (candidate > prev
           && ! target.compare_exchange_weak (prev, candidate, std::memory_order_relaxed, std::memory_order_relaxed))
    {
    }
}

} // namespace harmonizer::audio
