#include "DSP/HarmonyEngine.h"
#include <algorithm>
#include <cmath>

namespace harmonizer::dsp
{

namespace
{
constexpr float kVoiceFadeTimeSeconds    = 0.022f;
constexpr float kWetBypassFadeSeconds    = 0.020f;
constexpr double kPitchSmoothTimeSeconds = 0.018;
constexpr double kMinRatioUpdateDelta    = 0.0005; // ~0.86 cents

float velocityToGain (std::uint8_t velocity) noexcept
{
    const float norm = static_cast<float> (std::clamp<int> (velocity, 0, 127)) / 127.0f;
    return 0.20f + 0.80f * norm;
}
} // namespace

HarmonyEngine::HarmonyEngine()
{
    for (int i = 0; i < kMaxHarmonyVoices; ++i)
    {
        voiceVolumesDb[static_cast<size_t> (i)].store (0.0f, std::memory_order_relaxed);
        voiceVolumesLinear[static_cast<size_t> (i)].store (1.0f, std::memory_order_relaxed);
    }

    prepare (48000.0, 512);
}

void HarmonyEngine::prepare (double sampleRate, int maxBlockSize)
{
    preparedSampleRate = (sampleRate > 8000.0) ? sampleRate : 48000.0;
    const int safeMaxBlock = std::max (64, maxBlockSize);
    const size_t bufSize   = static_cast<size_t> (std::max (4096, safeMaxBlock));

    const bool keepFormants = formantFlag.load (std::memory_order_relaxed);

    for (auto& voice : voices)
    {
        voice.shifter.setFormantPreservation (keepFormants);
        voice.shifter.setPitchRatio (1.0);
        voice.shifter.prepare (preparedSampleRate, safeMaxBlock);
        voice.outputBuffer.assign (bufSize, 0.0f);
        voice.gainSmoother.prepare (preparedSampleRate, kVoiceFadeTimeSeconds);
        voice.gainSmoother.reset (0.0f);
        voice.lastSentPitchRatio    = 1.0;
        voice.smoothedIntervalSemis = 0.0;
        voice.lastIntervalSemis     = 0.0f;
        voice.pitchNeedsSnap        = true;
        voice.status                = HarmonyVoiceStatus::Off;
        voice.midiNote              = -1;
        voice.velocity              = 0;
        voice.allocationOrder       = 0;
    }

    // Use one shared delay covering the entire supported pitch-ratio range.
    // Each wet path delays its output by the difference to this common latency.
    dryDelaySamples = 0;
    for (auto& voice : voices)
        dryDelaySamples = std::max (dryDelaySamples, voice.shifter.getMaximumTotalLatencySamples());

    for (auto& voice : voices)
        voice.shifter.setLatencyAlignmentSamples (dryDelaySamples);

    dryDelayLine.prepare (std::max (8192, dryDelaySamples + safeMaxBlock));
    dryDelayLine.setDelaySamples (dryDelaySamples);
    delayedDryBuffer.assign (bufSize, 0.0f);

    wetMasterSmoother.prepare (preparedSampleRate, kWetBypassFadeSeconds);
    wetMasterSmoother.reset (enabledFlag.load (std::memory_order_relaxed) ? 1.0f : 0.0f);

    prepared = voices[0].shifter.isPrepared();
    publishTelemetryLockFree ({},
                              enabledFlag.load (std::memory_order_relaxed),
                              keepFormants,
                              maxVoicesCount.load (std::memory_order_relaxed));
}

void HarmonyEngine::reset() noexcept
{
    for (auto& voice : voices)
    {
        voice.status          = HarmonyVoiceStatus::Off;
        voice.midiNote        = -1;
        voice.velocity        = 0;
        voice.allocationOrder = 0;
        voice.pitchNeedsSnap  = true;
        voice.gainSmoother.reset (0.0f);
        std::fill (voice.outputBuffer.begin(), voice.outputBuffer.end(), 0.0f);
    }

    dryDelayLine.reset();
    std::fill (delayedDryBuffer.begin(), delayedDryBuffer.end(), 0.0f);
    wetMasterSmoother.reset (enabledFlag.load (std::memory_order_relaxed) ? 1.0f : 0.0f);
    publishTelemetryLockFree ({},
                              enabledFlag.load (std::memory_order_relaxed),
                              formantFlag.load (std::memory_order_relaxed),
                              maxVoicesCount.load (std::memory_order_relaxed));
}

void HarmonyEngine::consumeMidiOnly (midi::MidiNoteState& noteState,
                                     const PitchDetectionResult& pitch) noexcept
{
    const int maxVoices = std::clamp (maxVoicesCount.load (std::memory_order_relaxed), 1, kMaxHarmonyVoices);
    consumeMidiEvents (noteState, maxVoices);

    for (auto& voice : voices)
    {
        if (voice.status == HarmonyVoiceStatus::Releasing)
        {
            voice.gainSmoother.reset (0.0f);
            voice.status            = HarmonyVoiceStatus::Off;
            voice.midiNote          = -1;
            voice.velocity          = 0;
            voice.pitchNeedsSnap    = true;
            voice.lastIntervalSemis = 0.0f;
        }
    }

    publishTelemetryLockFree (pitch,
                              enabledFlag.load (std::memory_order_relaxed),
                              formantFlag.load (std::memory_order_relaxed),
                              maxVoices);
}

bool HarmonyEngine::isWetActive() const noexcept
{
    return wetMasterSmoother.isSmoothing() || wetMasterSmoother.getCurrentValue() > 1.0e-5f;
}

void HarmonyEngine::processBlock (const float* dryInput,
                                  float* monoOut,
                                  int numSamples,
                                  const PitchDetectionResult& pitch,
                                  midi::MidiNoteState& noteState) noexcept
{
    if (monoOut == nullptr || numSamples <= 0)
        return;

    const bool enabled      = enabledFlag.load (std::memory_order_relaxed);
    const int  maxVoices    = std::clamp (maxVoicesCount.load (std::memory_order_relaxed), 1, kMaxHarmonyVoices);
    const bool formantsOn   = formantFlag.load (std::memory_order_relaxed);
    const float globalVol   = globalVolumeLinear.load (std::memory_order_relaxed);

    consumeMidiEvents (noteState, maxVoices);
    wetMasterSmoother.setTarget (enabled ? 1.0f : 0.0f);

    if (! prepared)
    {
        if (dryInput != nullptr && dryInput != monoOut)
            std::copy_n (dryInput, numSamples, monoOut);
        else
            std::fill_n (monoOut, numSamples, 0.0f);
        publishTelemetryLockFree (pitch, enabled, formantsOn, maxVoices);
        return;
    }

    const bool hasValidPitch = pitch.voiced
                            && std::isfinite (pitch.frequencyHz)
                            && pitch.frequencyHz > 0.0f
                            && std::isfinite (pitch.midiNoteFloat)
                            && pitch.midiNoteFloat >= 0.0f;

    const int maxChunk = static_cast<int> (delayedDryBuffer.size());
    int offset = 0;

    while (offset < numSamples)
    {
        const int chunk = std::min (numSamples - offset, maxChunk);
        const float* dryChunk = (dryInput != nullptr) ? (dryInput + offset) : nullptr;

        // 1. Time-align dry vocal signal to Rubber Band's fixed latency.
        for (int i = 0; i < chunk; ++i)
        {
            const float s = (dryChunk != nullptr) ? dryChunk[i] : 0.0f;
            delayedDryBuffer[static_cast<size_t> (i)] = dryDelayLine.processSample (s);
        }

        // 2. Update pitch ratios and process up to three independent Rubber Band instances.
        const double smoothAlpha = 1.0 - std::exp (-static_cast<double> (chunk) / (preparedSampleRate * kPitchSmoothTimeSeconds));

        for (int vIdx = 0; vIdx < kMaxHarmonyVoices; ++vIdx)
        {
            auto& voice = voices[static_cast<size_t> (vIdx)];
            const float voiceVol = voiceVolumesLinear[static_cast<size_t> (vIdx)].load (std::memory_order_relaxed);

            const bool voiceAudible = (voice.status == HarmonyVoiceStatus::Active) && hasValidPitch && enabled;
            const float targetGain  = voiceAudible
                                          ? (velocityToGain (voice.velocity) * voiceVol * globalVol)
                                          : 0.0f;
            voice.gainSmoother.setTarget (targetGain);

            // Only invoke Rubber Band when harmony is audible/fading and the voice is held or releasing.
            const bool harmonyWetActive = enabled || wetMasterSmoother.isSmoothing() || wetMasterSmoother.getCurrentValue() > 1.0e-5f;
            const bool shouldProcessVoice = harmonyWetActive
                                         && ((voice.status != HarmonyVoiceStatus::Off) || voice.gainSmoother.isSmoothing());

            if (shouldProcessVoice)
            {
                if (hasValidPitch && voice.midiNote >= 0)
                {
                    const double rawSemis = std::clamp (
                        static_cast<double> (voice.midiNote) - static_cast<double> (pitch.midiNoteFloat),
                        kMinHarmonySemitones,
                        kMaxHarmonySemitones);

                    if (voice.pitchNeedsSnap)
                    {
                        voice.smoothedIntervalSemis = rawSemis;
                        voice.pitchNeedsSnap = false;
                    }
                    else
                    {
                        voice.smoothedIntervalSemis += smoothAlpha * (rawSemis - voice.smoothedIntervalSemis);
                    }

                    voice.lastIntervalSemis = static_cast<float> (voice.smoothedIntervalSemis);
                    const double ratio = std::clamp (semitonesToPitchRatio (voice.smoothedIntervalSemis),
                                                     kMinHarmonyPitchRatio,
                                                     kMaxHarmonyPitchRatio);

                    if (std::abs (ratio - voice.lastSentPitchRatio) >= kMinRatioUpdateDelta)
                    {
                        voice.shifter.setPitchRatio (ratio);
                        voice.lastSentPitchRatio = ratio;
                    }
                }

                voice.shifter.setFormantPreservation (formantsOn);
                voice.shifter.processBlock (dryChunk, voice.outputBuffer.data(), chunk);
            }
            else
            {
                std::fill_n (voice.outputBuffer.data(), chunk, 0.0f);
            }
        }

        // 3. Mix time-aligned dry vocal with smoothed harmony voices and protect bus headroom.
        for (int i = 0; i < chunk; ++i)
        {
            const float dryAligned = delayedDryBuffer[static_cast<size_t> (i)];
            const float rawDry     = (dryChunk != nullptr) ? dryChunk[i] : 0.0f;
            const float wetCross   = wetMasterSmoother.getNextValue();

            float harmonySum = 0.0f;
            for (int vIdx = 0; vIdx < kMaxHarmonyVoices; ++vIdx)
            {
                auto& voice = voices[static_cast<size_t> (vIdx)];
                const float vGain = voice.gainSmoother.getNextValue();
                harmonySum += voice.outputBuffer[static_cast<size_t> (i)] * vGain;
            }

            // Soft-limit the combined harmony sum before adding to dry to prevent harsh clipping
            // when all three voices sing loudly at once.
            bool harmonyClipped = false;
            const float safeHarmony = softLimitAndClamp (harmonySum, harmonyClipped);
            (void) harmonyClipped;

            const float dryBase = (1.0f - wetCross) * rawDry + wetCross * dryAligned;
            monoOut[offset + i] = dryBase + wetCross * safeHarmony;
        }

        offset += chunk;
    }

    // Complete release lifecycle transitions once gain smoother reaches zero.
    for (auto& voice : voices)
    {
        if (voice.status == HarmonyVoiceStatus::Releasing
            && ! voice.gainSmoother.isSmoothing()
            && voice.gainSmoother.getCurrentValue() <= 1.0e-5f)
        {
            voice.status         = HarmonyVoiceStatus::Off;
            voice.midiNote       = -1;
            voice.velocity       = 0;
            voice.pitchNeedsSnap = true;
            voice.lastIntervalSemis = 0.0f;
        }
    }

    publishTelemetryLockFree (pitch, enabled, formantsOn, maxVoices);
}

void HarmonyEngine::setEnabled (bool enabled) noexcept
{
    enabledFlag.store (enabled, std::memory_order_relaxed);
}

bool HarmonyEngine::isEnabled() const noexcept
{
    return enabledFlag.load (std::memory_order_relaxed);
}

void HarmonyEngine::setGlobalVolumeDb (float volumeDb) noexcept
{
    const float clamped = std::clamp (volumeDb, -60.0f, 6.0f);
    globalVolumeDb.store (clamped, std::memory_order_relaxed);
    globalVolumeLinear.store (dbToLinear (clamped, -60.0f), std::memory_order_relaxed);
}

float HarmonyEngine::getGlobalVolumeDb() const noexcept
{
    return globalVolumeDb.load (std::memory_order_relaxed);
}

void HarmonyEngine::setVoiceVolumeDb (int voiceIndex, float volumeDb) noexcept
{
    if (voiceIndex < 0 || voiceIndex >= kMaxHarmonyVoices)
        return;

    const float clamped = std::clamp (volumeDb, -60.0f, 6.0f);
    voiceVolumesDb[static_cast<size_t> (voiceIndex)].store (clamped, std::memory_order_relaxed);
    voiceVolumesLinear[static_cast<size_t> (voiceIndex)].store (dbToLinear (clamped, -60.0f), std::memory_order_relaxed);
}

float HarmonyEngine::getVoiceVolumeDb (int voiceIndex) const noexcept
{
    if (voiceIndex < 0 || voiceIndex >= kMaxHarmonyVoices)
        return 0.0f;

    return voiceVolumesDb[static_cast<size_t> (voiceIndex)].load (std::memory_order_relaxed);
}

void HarmonyEngine::setMaxVoices (int count) noexcept
{
    maxVoicesCount.store (std::clamp (count, 1, kMaxHarmonyVoices), std::memory_order_relaxed);
}

int HarmonyEngine::getMaxVoices() const noexcept
{
    return maxVoicesCount.load (std::memory_order_relaxed);
}

void HarmonyEngine::setFormantPreservation (bool enabled) noexcept
{
    formantFlag.store (enabled, std::memory_order_relaxed);
}

bool HarmonyEngine::isFormantPreserved() const noexcept
{
    return formantFlag.load (std::memory_order_relaxed);
}

bool HarmonyEngine::isPrepared() const noexcept
{
    return prepared;
}

int HarmonyEngine::getDryCompensationDelaySamples() const noexcept
{
    return dryDelaySamples;
}

double HarmonyEngine::getDryCompensationLatencyMs() const noexcept
{
    if (preparedSampleRate <= 0.0 || dryDelaySamples <= 0)
        return 0.0;

    return (static_cast<double> (dryDelaySamples) / preparedSampleRate) * 1000.0;
}

HarmonyEngineTelemetry HarmonyEngine::getTelemetry() const noexcept
{
    HarmonyEngineTelemetry copy {};

    for (;;)
    {
        const auto seq1 = telemetrySeq.load (std::memory_order_acquire);
        if ((seq1 & 1u) != 0u)
            continue;

        copy = telemetrySnapshot;

        const auto seq2 = telemetrySeq.load (std::memory_order_acquire);
        if (seq1 == seq2)
            break;
    }

    return copy;
}

void HarmonyEngine::consumeMidiEvents (midi::MidiNoteState& noteState, int maxAllowedVoices) noexcept
{
    const auto currentEpoch = noteState.getPanicEpoch();
    if (currentEpoch != lastSeenPanicEpoch)
    {
        releaseAllVoices();
        lastSeenPanicEpoch = currentEpoch;
    }

    for (;;)
    {
        const int numRead = noteState.popAudioEvents (midiEventScratch.data(),
                                                      static_cast<int> (midiEventScratch.size()));
        if (numRead <= 0)
            break;

        for (int i = 0; i < numRead; ++i)
        {
            const auto& ev = midiEventScratch[static_cast<size_t> (i)];
            if (ev.epoch < lastSeenPanicEpoch)
                continue;

            switch (ev.type)
            {
                case midi::MidiEventType::NoteOn:
                    allocateVoice (static_cast<int> (ev.noteNumber), ev.velocity, maxAllowedVoices);
                    break;

                case midi::MidiEventType::NoteOff:
                    releaseVoice (static_cast<int> (ev.noteNumber));
                    break;

                case midi::MidiEventType::AllNotesOff:
                    releaseAllVoices();
                    break;
            }
        }
    }

    // If user lowered maxVoices, smoothly release any active voices above the limit.
    for (int i = maxAllowedVoices; i < kMaxHarmonyVoices; ++i)
    {
        if (voices[static_cast<size_t> (i)].status == HarmonyVoiceStatus::Active)
            voices[static_cast<size_t> (i)].status = HarmonyVoiceStatus::Releasing;
    }
}

void HarmonyEngine::allocateVoice (int midiNote, std::uint8_t velocity, int maxAllowedVoices) noexcept
{
    if (midiNote < 0 || midiNote > 127 || velocity == 0)
        return;

    const int limit = std::clamp (maxAllowedVoices, 1, kMaxHarmonyVoices);

    // 1. Reuse existing slot if the same MIDI note is already active or releasing within limit.
    for (int i = 0; i < limit; ++i)
    {
        auto& v = voices[static_cast<size_t> (i)];
        if (v.midiNote == midiNote && v.status != HarmonyVoiceStatus::Off)
        {
            const bool wasReleasing = (v.status == HarmonyVoiceStatus::Releasing);
            v.status          = HarmonyVoiceStatus::Active;
            v.velocity        = velocity;
            v.allocationOrder = ++nextAllocationOrder;
            if (wasReleasing)
                v.pitchNeedsSnap = false;
            return;
        }
    }

    // 2. First available Off slot.
    int chosenIndex = -1;
    for (int i = 0; i < limit; ++i)
    {
        if (voices[static_cast<size_t> (i)].status == HarmonyVoiceStatus::Off)
        {
            chosenIndex = i;
            break;
        }
    }

    // 3. Otherwise steal oldest Releasing slot.
    if (chosenIndex < 0)
    {
        std::uint64_t oldestOrder = UINT64_MAX;
        for (int i = 0; i < limit; ++i)
        {
            const auto& v = voices[static_cast<size_t> (i)];
            if (v.status == HarmonyVoiceStatus::Releasing && v.allocationOrder < oldestOrder)
            {
                oldestOrder = v.allocationOrder;
                chosenIndex = i;
            }
        }
    }

    // 4. Deterministic voice stealing: steal the oldest Active slot.
    if (chosenIndex < 0)
    {
        std::uint64_t oldestOrder = UINT64_MAX;
        for (int i = 0; i < limit; ++i)
        {
            const auto& v = voices[static_cast<size_t> (i)];
            if (v.allocationOrder < oldestOrder)
            {
                oldestOrder = v.allocationOrder;
                chosenIndex = i;
            }
        }
    }

    if (chosenIndex < 0)
        chosenIndex = 0;

    auto& slot = voices[static_cast<size_t> (chosenIndex)];
    slot.status          = HarmonyVoiceStatus::Active;
    slot.midiNote        = midiNote;
    slot.velocity        = velocity;
    slot.allocationOrder = ++nextAllocationOrder;
    slot.pitchNeedsSnap  = true;
}

void HarmonyEngine::releaseVoice (int midiNote) noexcept
{
    for (auto& voice : voices)
    {
        if (voice.midiNote == midiNote && voice.status == HarmonyVoiceStatus::Active)
            voice.status = HarmonyVoiceStatus::Releasing;
    }
}

void HarmonyEngine::releaseAllVoices() noexcept
{
    for (auto& voice : voices)
    {
        if (voice.status == HarmonyVoiceStatus::Active)
            voice.status = HarmonyVoiceStatus::Releasing;
    }
}

void HarmonyEngine::publishTelemetryLockFree (const PitchDetectionResult& pitch,
                                              bool enabled,
                                              bool formantsOn,
                                              int maxVoicesLimit) noexcept
{
    const auto seq = telemetrySeq.load (std::memory_order_relaxed);
    telemetrySeq.store (seq + 1u, std::memory_order_release);

    telemetrySnapshot.enabled           = enabled;
    telemetrySnapshot.ready             = prepared;
    telemetrySnapshot.formantsPreserved = formantsOn;
    telemetrySnapshot.maxVoices         = maxVoicesLimit;
    telemetrySnapshot.dryDelaySamples   = dryDelaySamples;
    telemetrySnapshot.detectedVocalHz   = pitch.voiced ? pitch.frequencyHz : 0.0f;
    telemetrySnapshot.detectedMidiFloat = pitch.voiced ? pitch.midiNoteFloat : -1.0f;
    telemetrySnapshot.vocalVoiced       = pitch.voiced;

    int activeCount = 0;
    for (int i = 0; i < kMaxHarmonyVoices; ++i)
    {
        const auto& src = voices[static_cast<size_t> (i)];
        auto& dst       = telemetrySnapshot.voices[static_cast<size_t> (i)];

        dst.status        = src.status;
        dst.midiNote      = src.midiNote;
        dst.velocity      = src.velocity;
        dst.targetPitchHz = (src.midiNote >= 0) ? midiNoteToHz (src.midiNote) : 0.0f;
        dst.intervalSemis = (src.status != HarmonyVoiceStatus::Off && pitch.voiced) ? src.lastIntervalSemis : 0.0f;
        dst.pitchRatio    = static_cast<float> (src.lastSentPitchRatio);
        dst.currentGain   = src.gainSmoother.getCurrentValue();

        if (src.status == HarmonyVoiceStatus::Active)
            ++activeCount;
    }
    telemetrySnapshot.activeVoiceCount = activeCount;

    telemetrySeq.store (seq + 2u, std::memory_order_release);
}

} // namespace harmonizer::dsp
