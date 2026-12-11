#include <juce_gui_extra/juce_gui_extra.h>
#include "Audio/AudioEngine.h"
#include "DSP/AudioSafety.h"
#include "DSP/RubberBandPitchShifter.h"
#include "DSP/YinPitchDetector.h"
#include "MIDI/MidiEngine.h"
#include "MIDI/MidiNoteState.h"
#include <rubberband/RubberBandLiveShifter.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <thread>
#include <utility>
#include <vector>

namespace
{

int gFailures = 0;

void check (bool condition, const char* expr, int line)
{
    if (! condition)
    {
        std::cerr << "[FAIL] Line " << line << ": " << expr << '\n';
        ++gFailures;
    }
}

#define TEST_CHECK(cond) check ((cond), #cond, __LINE__)

void testAudioSafety()
{
    using namespace harmonizer::dsp;

    TEST_CHECK (dbToLinear (-60.0f) == 0.0f);
    TEST_CHECK (dbToLinear (-80.0f) == 0.0f);
    TEST_CHECK (std::abs (dbToLinear (0.0f) - 1.0f) < 1.0e-5f);
    TEST_CHECK (linearToDb (0.0f) == -60.0f);
    TEST_CHECK (std::abs (linearToDb (1.0f)) < 1.0e-5f);

    bool clipped = false;
    TEST_CHECK (std::abs (softLimitAndClamp (0.5f, clipped) - 0.5f) < 1.0e-6f);
    TEST_CHECK (! clipped);

    clipped = false;
    const float limitedPos = softLimitAndClamp (4.0f, clipped);
    TEST_CHECK (clipped);
    TEST_CHECK (limitedPos > 0.90f && limitedPos <= 1.0f);

    clipped = false;
    const float limitedNeg = softLimitAndClamp (-4.0f, clipped);
    TEST_CHECK (clipped);
    TEST_CHECK (limitedNeg < -0.90f && limitedNeg >= -1.0f);

    clipped = false;
    const float nanSafe = softLimitAndClamp (std::numeric_limits<float>::quiet_NaN(), clipped);
    TEST_CHECK (clipped);
    TEST_CHECK (nanSafe == 0.0f);

    clipped = false;
    const float infSafe = softLimitAndClamp (std::numeric_limits<float>::infinity(), clipped);
    TEST_CHECK (clipped);
    TEST_CHECK (infSafe == 0.0f);

    LinearGainSmoother smoother;
    smoother.prepare (48000.0, 0.010f); // 480 samples
    smoother.reset (0.0f);
    smoother.setTarget (1.0f);

    float prev = 0.0f;
    for (int i = 0; i < 480; ++i)
    {
        const float val = smoother.getNextValue();
        TEST_CHECK (val >= prev && val <= 1.0f);
        prev = val;
    }
    TEST_CHECK (std::abs (smoother.getNextValue() - 1.0f) < 1.0e-5f);
}

void testMidiNoteState()
{
    using namespace harmonizer::midi;

    MidiNoteState state;

    // Polyphonic chord: C4, E4, G4
    state.recordNoteOn (60, 90, 1, 0.01);
    state.recordNoteOn (64, 105, 1, 0.02);
    state.recordNoteOn (67, 118, 2, 0.03);

    std::array<std::uint8_t, 128> vels {};
    std::array<std::uint64_t, 128> order {};
    state.readActiveNotesSnapshot (vels, order);

    TEST_CHECK (vels[60] == 90);
    TEST_CHECK (vels[64] == 105);
    TEST_CHECK (vels[67] == 118);
    TEST_CHECK (order[60] < order[64] && order[64] < order[67]);
    TEST_CHECK (state.getLastNoteNumber() == 67);
    TEST_CHECK (state.getLastVelocity() == 118);
    TEST_CHECK (state.getLastIsNoteOn());

    // Note On with velocity 0 should act as Note Off
    state.recordNoteOn (64, 0, 1, 0.04);
    state.readActiveNotesSnapshot (vels, order);
    TEST_CHECK (vels[60] == 90);
    TEST_CHECK (vels[64] == 0);
    TEST_CHECK (vels[67] == 118);
    TEST_CHECK (! state.getLastIsNoteOn());

    // Check FIFO order on UI queue
    std::array<MidiNoteEvent, 16> events {};
    const int uiCount = state.popUiEvents (events.data(), 16);
    TEST_CHECK (uiCount == 4);
    TEST_CHECK (events[0].noteNumber == 60 && events[0].isNoteOn);
    TEST_CHECK (events[1].noteNumber == 64 && events[1].isNoteOn);
    TEST_CHECK (events[2].noteNumber == 67 && events[2].isNoteOn);
    TEST_CHECK (events[3].noteNumber == 64 && ! events[3].isNoteOn);

    // Clear active notes preserves last telemetry, clearAllNotes resets everything
    state.clearActiveNotes();
    state.readActiveNotesSnapshot (vels, order);
    TEST_CHECK (vels[60] == 0 && vels[67] == 0);
    TEST_CHECK (state.getLastNoteNumber() == 64);

    state.clearAllNotes();
    TEST_CHECK (state.getLastNoteNumber() == -1);

    // Concurrent SPSC producer/consumer verification
    std::atomic<bool> producerDone { false };
    int poppedCount = 0;

    std::thread producer ([&]
    {
        for (int i = 0; i < 2000; ++i)
        {
            const auto note = static_cast<std::uint8_t> (36 + (i % 48));
            state.recordNoteOn (note, 100, 1, static_cast<double> (i) * 0.001);
            state.recordNoteOff (note, 0, 1, static_cast<double> (i) * 0.001 + 0.0005);
        }
        producerDone.store (true, std::memory_order_release);
    });

    std::array<MidiNoteEvent, 64> batch {};
    while (! producerDone.load (std::memory_order_acquire))
        poppedCount += state.popUiEvents (batch.data(), static_cast<int> (batch.size()));

    while (const int rem = state.popUiEvents (batch.data(), static_cast<int> (batch.size())))
        poppedCount += rem;

    producer.join();
    TEST_CHECK (poppedCount > 0);
    TEST_CHECK (state.getTotalEvents() == 4004);
}

void testAudioAndMidiEngines()
{
    harmonizer::audio::AudioEngine audioEngine;
    harmonizer::midi::MidiEngine midiEngine;

    audioEngine.initialise();
    midiEngine.initialise();

    const auto drivers = audioEngine.getAvailableDriverTypes();
    TEST_CHECK (drivers.contains ("ASIO"));
    TEST_CHECK (drivers.contains ("Windows Audio"));

    // Verify AudioEngine callback passthrough, metering, mute, and clipping safety
    audioEngine.setMonitoringEnabled (true);
    audioEngine.setMasterVolumeDb (0.0f);
    audioEngine.setSelectedInputChannel (0);
    audioEngine.audioDeviceAboutToStart (nullptr);

    constexpr int kNumSamples = 128;
    std::array<float, kNumSamples> inCh0 {};
    std::array<float, kNumSamples> inCh1 {};
    std::array<float, kNumSamples> outL {};
    std::array<float, kNumSamples> outR {};

    for (int i = 0; i < kNumSamples; ++i)
    {
        inCh0[static_cast<size_t> (i)] = 0.5f * std::sin (2.0f * 3.14159265f * static_cast<float> (i) / 32.0f);
        inCh1[static_cast<size_t> (i)] = 0.0f;
    }

    const float* inputs[2] = { inCh0.data(), inCh1.data() };
    float* outputs[2]      = { outL.data(), outR.data() };
    juce::AudioIODeviceCallbackContext ctx {};

    audioEngine.audioDeviceIOCallbackWithContext (inputs, 2, outputs, 2, kNumSamples, ctx);

    float maxDiff = 0.0f;
    for (int i = 0; i < kNumSamples; ++i)
    {
        maxDiff = std::max (maxDiff, std::abs (outL[static_cast<size_t> (i)] - inCh0[static_cast<size_t> (i)]));
        TEST_CHECK (std::abs (outL[static_cast<size_t> (i)] - outR[static_cast<size_t> (i)]) < 1.0e-6f);
    }
    TEST_CHECK (maxDiff < 1.0e-5f);

    const auto snap1 = audioEngine.consumeMeterSnapshot();
    TEST_CHECK (snap1.inputPeak > 0.45f && snap1.inputPeak <= 0.51f);
    TEST_CHECK (snap1.outputLeftPeak > 0.45f && snap1.outputRightPeak > 0.45f);
    TEST_CHECK (! snap1.inputClip && ! snap1.outputClip);

    // Mute monitoring: output settles to 0 while input metering remains active
    audioEngine.setMonitoringEnabled (false);
    for (int block = 0; block < 10; ++block)
        audioEngine.audioDeviceIOCallbackWithContext (inputs, 2, outputs, 2, kNumSamples, ctx);

    const auto snapMuted = audioEngine.consumeMeterSnapshot();
    TEST_CHECK (snapMuted.inputPeak > 0.45f);
    TEST_CHECK (std::abs (outL.back()) < 1.0e-5f && std::abs (outR.back()) < 1.0e-5f);

    // Overdrive safety: +6 dB gain on 0.9f signal should stay bounded to [-1, 1] and trigger outputClip
    audioEngine.setMonitoringEnabled (true);
    audioEngine.setMasterVolumeDb (6.0f);
    std::fill (inCh0.begin(), inCh0.end(), 0.9f);
    for (int block = 0; block < 10; ++block)
        audioEngine.audioDeviceIOCallbackWithContext (inputs, 2, outputs, 2, kNumSamples, ctx);

    for (float s : outL)
        TEST_CHECK (s >= -1.0f && s <= 1.0f);

    const auto snapOver = audioEngine.consumeMeterSnapshot();
    TEST_CHECK (snapOver.outputClip);

    // Error propagation & device stopped state
    audioEngine.audioDeviceError ("Simulated Scarlett USB unplug");
    TEST_CHECK (audioEngine.getStatus() == harmonizer::audio::AudioEngineStatus::Error);
    TEST_CHECK (audioEngine.getLastErrorMessage() == "Simulated Scarlett USB unplug");

    audioEngine.audioDeviceStopped();
    TEST_CHECK (! audioEngine.getLatestPitchDetection().voiced);
    audioEngine.shutdown();
    midiEngine.shutdown();
}

void testYinPitchDetector()
{
    using namespace harmonizer::dsp;

    constexpr double kSampleRate = 48000.0;
    constexpr int kBlockSize     = 128;
    constexpr float kTwoPi       = 6.28318530718f;

    TEST_CHECK (std::abs (YinPitchDetector::frequencyToMidiNoteFloat (440.0f) - 69.0f) < 1.0e-4f);
    TEST_CHECK (YinPitchDetector::midiFloatToNearestNote (69.1f) == 69);
    TEST_CHECK (std::abs (YinPitchDetector::frequencyToMidiNoteFloat (261.6256f) - 60.0f) < 0.01f);

    YinPitchDetector detector;
    detector.prepare (kSampleRate, kBlockSize);

    // 1. Silence must report unvoiced / zero frequency
    std::array<float, kBlockSize> block {};
    PitchDetectionResult res {};
    for (int b = 0; b < 24; ++b)
        res = detector.processBlock (block.data(), kBlockSize);
    TEST_CHECK (! res.voiced);
    TEST_CHECK (res.frequencyHz == 0.0f);
    TEST_CHECK (res.midiNoteNumber == -1);

    // 2. Vocal-like harmonic tones across bass-to-soprano range
    struct ToneCase { float freqHz; int expectedMidi; };
    const std::array<ToneCase, 4> cases {{
        { 110.0f,   45 }, // A2
        { 261.63f,  60 }, // C4
        { 440.0f,   69 }, // A4
        { 587.33f,  74 }  // D5
    }};

    for (const auto& tc : cases)
    {
        detector.reset();
        double phase = 0.0;
        const double phaseInc = static_cast<double> (tc.freqHz) / kSampleRate;

        for (int b = 0; b < 32; ++b)
        {
            for (int i = 0; i < kBlockSize; ++i)
            {
                const float p = static_cast<float> (phase * kTwoPi);
                block[static_cast<size_t> (i)] = 0.25f * std::sin (p)
                                               + 0.12f * std::sin (2.0f * p)
                                               + 0.06f * std::sin (3.0f * p);
                phase += phaseInc;
                if (phase >= 1.0)
                    phase -= 1.0;
            }
            res = detector.processBlock (block.data(), kBlockSize);
        }

        TEST_CHECK (res.voiced);
        TEST_CHECK (res.midiNoteNumber == tc.expectedMidi);
        TEST_CHECK (std::abs (res.frequencyHz - tc.freqHz) < 1.5f);
        TEST_CHECK (res.confidence >= 0.85f);
    }

    // 3. Unpitched noise must not claim a reliable pitch
    detector.reset();
    std::uint32_t rng = 0x12345678u;
    for (int b = 0; b < 28; ++b)
    {
        for (int i = 0; i < kBlockSize; ++i)
        {
            rng = rng * 1664525u + 1013904223u;
            const float n = (static_cast<float> (rng & 0xFFFFu) / 32768.0f) - 1.0f;
            block[static_cast<size_t> (i)] = 0.15f * n;
        }
        res = detector.processBlock (block.data(), kBlockSize);
    }
    TEST_CHECK (! res.voiced);

    // 4. Silence following a voiced note clears pitch cleanly
    for (int b = 0; b < 20; ++b)
    {
        std::fill (block.begin(), block.end(), 0.0f);
        res = detector.processBlock (block.data(), kBlockSize);
    }
    TEST_CHECK (! res.voiced);
    TEST_CHECK (res.midiNoteNumber == -1);

    // 5. AudioEngine integration: 440 Hz tone detected even when monitoring is muted
    harmonizer::audio::AudioEngine audioEngine;
    audioEngine.setMonitoringEnabled (false);
    audioEngine.setSelectedInputChannel (0);
    audioEngine.audioDeviceAboutToStart (nullptr);

    std::array<float, kBlockSize> outL {};
    std::array<float, kBlockSize> outR {};
    const float* ins[1] = { block.data() };
    float* outs[2]      = { outL.data(), outR.data() };
    juce::AudioIODeviceCallbackContext ctx {};

    double phase = 0.0;
    const double inc = 440.0 / kSampleRate;
    for (int b = 0; b < 28; ++b)
    {
        for (int i = 0; i < kBlockSize; ++i)
        {
            block[static_cast<size_t> (i)] = 0.3f * std::sin (static_cast<float> (phase * kTwoPi));
            phase += inc;
            if (phase >= 1.0)
                phase -= 1.0;
        }
        audioEngine.audioDeviceIOCallbackWithContext (ins, 1, outs, 2, kBlockSize, ctx);
    }

    const auto enginePitch = audioEngine.getLatestPitchDetection();
    TEST_CHECK (enginePitch.voiced);
    TEST_CHECK (enginePitch.midiNoteNumber == 69);
    TEST_CHECK (std::abs (enginePitch.frequencyHz - 440.0f) < 1.5f);
    TEST_CHECK (std::abs (outL.back()) < 1.0e-6f);

    audioEngine.audioDeviceStopped();
    audioEngine.shutdown();
}

void testRubberBandPitchShifter()
{
    using namespace harmonizer::dsp;

    constexpr double kSampleRate = 48000.0;
    constexpr float kTwoPi       = 6.28318530718f;

    // 1. Pitch ratio calculations: pow(2.0, S / 12.0)
    TEST_CHECK (std::abs (semitonesToPitchRatio (0.0) - 1.0) < 1.0e-9);
    TEST_CHECK (std::abs (semitonesToPitchRatio (12.0) - 2.0) < 1.0e-9);
    TEST_CHECK (std::abs (semitonesToPitchRatio (-12.0) - 0.5) < 1.0e-9);
    TEST_CHECK (std::abs (semitonesToPitchRatio (7.0) - std::pow (2.0, 7.0 / 12.0)) < 1.0e-9);

    // 2. Configuration & latency telemetry at 48 kHz
    RubberBandPitchShifter shifter;
    shifter.setFormantPreservation (true);
    shifter.setPitchRatio (semitonesToPitchRatio (7.0));
    shifter.prepare (kSampleRate, 128);

    TEST_CHECK (shifter.isPrepared());
    TEST_CHECK (shifter.getConfiguredBlockSize() > 0);
    TEST_CHECK (shifter.getStartDelaySamples() > 0);
    TEST_CHECK (shifter.isFormantPreserved());

    std::cout << "[RubberBandLiveShifter @ 48kHz] blockSize=" << shifter.getConfiguredBlockSize()
              << " samples, startDelay=" << shifter.getStartDelaySamples()
              << " samples, adapterDelay=" << shifter.getAdapterDelaySamples()
              << " samples, totalLatency=" << shifter.getTotalLatencySamples()
              << " samples (" << (static_cast<double> (shifter.getTotalLatencySamples()) / kSampleRate * 1000.0)
              << " ms)\n";

    // 3. Block-size adapter test across 64, 128, and 256 sample blocks with +7 semitone shift
    for (int blockSize : { 64, 128, 256 })
    {
        shifter.prepare (kSampleRate, blockSize);
        shifter.setPitchRatio (semitonesToPitchRatio (7.0));

        std::vector<float> inBuf (static_cast<size_t> (blockSize), 0.0f);
        std::vector<float> outBuf (static_cast<size_t> (blockSize), 0.0f);

        double phase = 0.0;
        const double inc = 220.0 / kSampleRate;
        float maxOutAbs = 0.0f;

        // Feed ~120 ms so signal clears startDelay + adapter FIFO
        const int blocksNeeded = static_cast<int> ((kSampleRate * 0.14) / blockSize);
        for (int b = 0; b < blocksNeeded; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                inBuf[static_cast<size_t> (i)] = 0.35f * std::sin (static_cast<float> (phase * kTwoPi));
                phase += inc;
                if (phase >= 1.0)
                    phase -= 1.0;
            }

            shifter.processBlock (inBuf.data(), outBuf.data(), blockSize);

            for (float s : outBuf)
            {
                TEST_CHECK (std::isfinite (s));
                maxOutAbs = std::max (maxOutAbs, std::abs (s));
            }
        }

        TEST_CHECK (maxOutAbs > 0.05f);
    }

    // 4. Zero-semitone (unity ratio) shifting produces valid finite non-silent output
    {
        shifter.prepare (kSampleRate, 128);
        shifter.setPitchRatio (semitonesToPitchRatio (0.0));
        std::array<float, 128> inBuf {};
        std::array<float, 128> outBuf {};
        double phase = 0.0;
        const double inc = 330.0 / kSampleRate;
        float tailPeak = 0.0f;

        for (int b = 0; b < 50; ++b)
        {
            for (int i = 0; i < 128; ++i)
            {
                inBuf[static_cast<size_t> (i)] = 0.3f * std::sin (static_cast<float> (phase * kTwoPi));
                phase += inc;
                if (phase >= 1.0)
                    phase -= 1.0;
            }
            shifter.processBlock (inBuf.data(), outBuf.data(), 128);
            if (b >= 40)
            {
                for (float s : outBuf)
                    tailPeak = std::max (tailPeak, std::abs (s));
            }
        }
        TEST_CHECK (tailPeak > 0.1f);
    }

    // 5. AudioEngine integration: bypass preserves exact dry passthrough, active shifts + YIN stays alive
    harmonizer::audio::AudioEngine audioEngine;
    audioEngine.setMonitoringEnabled (true);
    audioEngine.setMasterVolumeDb (0.0f);
    audioEngine.setSelectedInputChannel (0);
    audioEngine.setFormantPreservation (true);
    audioEngine.setSemitoneShift (7);
    audioEngine.setPitchShifterBypassed (true);
    audioEngine.audioDeviceAboutToStart (nullptr);

    TEST_CHECK (audioEngine.isPitchShifterReady());
    TEST_CHECK (audioEngine.getShifterBlockSize() == shifter.getConfiguredBlockSize());

    std::array<float, 128> dryIn {};
    std::array<float, 128> outL {};
    std::array<float, 128> outR {};
    const float* ins[1] = { dryIn.data() };
    float* outs[2]      = { outL.data(), outR.data() };
    juce::AudioIODeviceCallbackContext ctx {};

    double phase = 0.0;
    const double inc = 220.0 / kSampleRate;
    for (int i = 0; i < 128; ++i)
    {
        dryIn[static_cast<size_t> (i)] = 0.35f * std::sin (static_cast<float> (phase * kTwoPi));
        phase += inc;
        if (phase >= 1.0)
            phase -= 1.0;
    }

    // Bypassed: output equals dry input
    audioEngine.audioDeviceIOCallbackWithContext (ins, 1, outs, 2, 128, ctx);
    for (int i = 0; i < 128; ++i)
        TEST_CHECK (std::abs (outL[static_cast<size_t> (i)] - dryIn[static_cast<size_t> (i)]) < 1.0e-5f);

    // Enable shifter (+7 semitones): YIN still tracks raw 220 Hz (A3, MIDI 57) and output produces shifted audio
    audioEngine.setPitchShifterBypassed (false);
    float shiftedOutPeak = 0.0f;
    for (int b = 0; b < 55; ++b)
    {
        for (int i = 0; i < 128; ++i)
        {
            dryIn[static_cast<size_t> (i)] = 0.35f * std::sin (static_cast<float> (phase * kTwoPi));
            phase += inc;
            if (phase >= 1.0)
                phase -= 1.0;
        }
        audioEngine.audioDeviceIOCallbackWithContext (ins, 1, outs, 2, 128, ctx);
    }

    for (float s : outL)
    {
        TEST_CHECK (std::isfinite (s));
        shiftedOutPeak = std::max (shiftedOutPeak, std::abs (s));
    }
    TEST_CHECK (shiftedOutPeak > 0.05f);

    const auto pitchWhileShifting = audioEngine.getLatestPitchDetection();
    TEST_CHECK (pitchWhileShifting.voiced);
    TEST_CHECK (pitchWhileShifting.midiNoteNumber == 57);

    audioEngine.audioDeviceStopped();
    audioEngine.shutdown();
}

void testThreeVoiceHarmonyEngine()
{
    using namespace harmonizer::dsp;
    using namespace harmonizer::midi;

    constexpr double kSampleRate = 48000.0;
    constexpr int kBlockSize     = 128;
    constexpr float kTwoPi       = 6.28318530718f;

    HarmonyEngine engine;
    MidiNoteState midiState;
    engine.prepare (kSampleRate, kBlockSize);
    engine.setEnabled (true);
    engine.setGlobalVolumeDb (0.0f);
    engine.setMaxVoices (3);
    engine.setFormantPreservation (true);

    TEST_CHECK (engine.isPrepared());
    TEST_CHECK (engine.getDryCompensationDelaySamples() > 0);

    std::array<float, kBlockSize> dryIn {};
    std::array<float, kBlockSize> outBuf {};
    double phase = 0.0;
    const double incA3 = 220.0 / kSampleRate;

    auto fillA3 = [&]
    {
        for (int i = 0; i < kBlockSize; ++i)
        {
            dryIn[static_cast<size_t> (i)] = 0.25f * std::sin (static_cast<float> (phase * kTwoPi));
            phase += incA3;
            if (phase >= 1.0)
                phase -= 1.0;
        }
    };

    PitchDetectionResult voicedA3 { 220.0f, 57.0f, 57, 0.95f, true };
    PitchDetectionResult unvoiced {};

    // 1. One MIDI note (C4 = 60, +3 st above A3=57) -> 1 active voice, correct pitch ratio
    midiState.recordNoteOn (60, 100, 1, 0.01);
    fillA3();
    engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, voicedA3, midiState);

    auto tel = engine.getTelemetry();
    TEST_CHECK (tel.activeVoiceCount == 1);
    TEST_CHECK (tel.voices[0].status == HarmonyVoiceStatus::Active);
    TEST_CHECK (tel.voices[0].midiNote == 60);
    TEST_CHECK (tel.voices[0].velocity == 100);
    TEST_CHECK (std::abs (tel.voices[0].intervalSemis - 3.0f) < 0.01f);
    TEST_CHECK (std::abs (tel.voices[0].pitchRatio - static_cast<float> (semitonesToPitchRatio (3.0))) < 0.002f);
    TEST_CHECK (tel.voices[1].status == HarmonyVoiceStatus::Off);
    TEST_CHECK (tel.voices[2].status == HarmonyVoiceStatus::Off);

    // Verify smooth gain ramp on voice 0 over several blocks
    float prevGain = tel.voices[0].currentGain;
    for (int b = 0; b < 6; ++b)
    {
        fillA3();
        engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, voicedA3, midiState);
        const float curGain = engine.getTelemetry().voices[0].currentGain;
        TEST_CHECK (curGain >= prevGain);
        prevGain = curGain;
    }
    TEST_CHECK (prevGain > 0.5f);

    // 2. Repeated Note On for same note (60) updates velocity without allocating a second voice
    midiState.recordNoteOn (60, 127, 1, 0.02);
    fillA3();
    engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, voicedA3, midiState);
    tel = engine.getTelemetry();
    TEST_CHECK (tel.activeVoiceCount == 1);
    TEST_CHECK (tel.voices[0].midiNote == 60);
    TEST_CHECK (tel.voices[0].velocity == 127);

    // 3. Three simultaneous MIDI notes -> 3 independent voices (60, 64, 67)
    midiState.recordNoteOn (64, 110, 1, 0.03); // E4 (+7 st)
    midiState.recordNoteOn (67, 90, 1, 0.04);  // G4 (+10 st)
    fillA3();
    engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, voicedA3, midiState);
    tel = engine.getTelemetry();
    TEST_CHECK (tel.activeVoiceCount == 3);
    TEST_CHECK (tel.voices[0].midiNote == 60 && tel.voices[0].status == HarmonyVoiceStatus::Active);
    TEST_CHECK (tel.voices[1].midiNote == 64 && tel.voices[1].status == HarmonyVoiceStatus::Active);
    TEST_CHECK (tel.voices[2].midiNote == 67 && tel.voices[2].status == HarmonyVoiceStatus::Active);
    TEST_CHECK (std::abs (tel.voices[1].pitchRatio - static_cast<float> (semitonesToPitchRatio (7.0))) < 0.002f);
    TEST_CHECK (std::abs (tel.voices[2].pitchRatio - static_cast<float> (semitonesToPitchRatio (10.0))) < 0.002f);

    // 4. Fourth simultaneous note (72 = C5) steals oldest active voice (note 60 in slot 0)
    midiState.recordNoteOn (72, 120, 1, 0.05);
    fillA3();
    engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, voicedA3, midiState);
    tel = engine.getTelemetry();
    TEST_CHECK (tel.activeVoiceCount == 3);
    TEST_CHECK (tel.voices[0].midiNote == 72);
    TEST_CHECK (tel.voices[1].midiNote == 64);
    TEST_CHECK (tel.voices[2].midiNote == 67);
    TEST_CHECK (std::abs (tel.voices[0].intervalSemis - 15.0f) < 0.01f);
    for (float sample : outBuf)
        TEST_CHECK (std::isfinite (sample));

    // 5. Sung pitch change updates pitch ratios smoothly (A3=57 -> C4=60)
    PitchDetectionResult voicedC4 { 261.63f, 60.0f, 60, 0.95f, true };
    float prevSemis = engine.getTelemetry().voices[1].intervalSemis;
    for (int b = 0; b < 45; ++b)
    {
        fillA3();
        engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, voicedC4, midiState);
        const float curSemis = engine.getTelemetry().voices[1].intervalSemis;
        TEST_CHECK (curSemis <= prevSemis + 0.001f); // Monotonic glide from +7 st down toward +4 st
        prevSemis = curSemis;
    }
    tel = engine.getTelemetry();
    TEST_CHECK (std::abs (tel.voices[1].intervalSemis - 4.0f) < 0.05f); // 64 - 60 = +4 st
    TEST_CHECK (std::abs (tel.voices[1].pitchRatio - static_cast<float> (semitonesToPitchRatio (4.0))) < 0.01f);

    // 6. Ratio clamping safety for extreme intervals (target 120 vs sung 36 -> clamped +24 st / 4.0x)
    midiState.recordNoteOff (64, 0, 1, 0.06);
    for (int b = 0; b < 15; ++b)
    {
        fillA3();
        engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, voicedC4, midiState);
    }
    tel = engine.getTelemetry();
    TEST_CHECK (tel.voices[1].status == HarmonyVoiceStatus::Off); // Note Off released slot 1 completely
    TEST_CHECK (tel.voices[0].status == HarmonyVoiceStatus::Active);
    TEST_CHECK (tel.voices[2].status == HarmonyVoiceStatus::Active);

    // 7. No harmony generated when YIN reports unvoiced / silence
    for (int b = 0; b < 20; ++b)
    {
        fillA3();
        engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, unvoiced, midiState);
    }
    tel = engine.getTelemetry();
    TEST_CHECK (tel.voices[0].currentGain < 1.0e-4f);
    TEST_CHECK (tel.voices[2].currentGain < 1.0e-4f);

    // 8. Re-voiced + All Notes Off releases all remaining voices
    fillA3();
    engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, voicedA3, midiState);
    midiState.recordAllNotesOff (1, 0.10);
    for (int b = 0; b < 20; ++b)
    {
        fillA3();
        engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, voicedA3, midiState);
    }
    tel = engine.getTelemetry();
    TEST_CHECK (tel.activeVoiceCount == 0);
    for (int i = 0; i < kMaxHarmonyVoices; ++i)
        TEST_CHECK (tel.voices[static_cast<size_t> (i)].status == HarmonyVoiceStatus::Off);

    // 9. MIDI device disconnect (clearAllNotes bumps panicEpoch) releases held voices cleanly
    midiState.recordNoteOn (64, 100, 1, 0.11);
    fillA3();
    engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, voicedA3, midiState);
    TEST_CHECK (engine.getTelemetry().activeVoiceCount == 1);

    midiState.clearAllNotes();
    for (int b = 0; b < 20; ++b)
    {
        fillA3();
        engine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, voicedA3, midiState);
    }
    TEST_CHECK (engine.getTelemetry().activeVoiceCount == 0);

    // 10. Latency alignment check: dry burst delayed to match 0-st harmony voice onset
    HarmonyEngine alignEngine;
    MidiNoteState alignMidi;
    alignEngine.prepare (kSampleRate, kBlockSize);
    alignEngine.setEnabled (true);
    alignEngine.setGlobalVolumeDb (0.0f);
    alignEngine.setVoiceVolumeDb (0, -60.0f); // Silence wet first to measure dry delay exact sample

    constexpr int kTotalProbeSamples = 16384;
    constexpr int kBurstStart        = 8192;
    std::vector<float> probeIn (kTotalProbeSamples, 0.0f);
    std::vector<float> probeDryOnly (kTotalProbeSamples, 0.0f);

    // Cosine burst starts immediately at full 0.4 amplitude at kBurstStart
    for (int i = kBurstStart; i < kTotalProbeSamples; ++i)
        probeIn[static_cast<size_t> (i)] = 0.4f * std::cos (kTwoPi * 220.0f * static_cast<float> (i - kBurstStart) / static_cast<float> (kSampleRate));

    for (int off = 0; off < kTotalProbeSamples; off += kBlockSize)
        alignEngine.processBlock (probeIn.data() + off, probeDryOnly.data() + off, kBlockSize, voicedA3, alignMidi);

    int dryOnset = -1;
    for (int i = kBurstStart; i < kTotalProbeSamples; ++i)
    {
        if (std::abs (probeDryOnly[static_cast<size_t> (i)]) > 0.05f)
        {
            dryOnset = i - kBurstStart;
            break;
        }
    }
    TEST_CHECK (dryOnset == alignEngine.getDryCompensationDelaySamples());

    // Measure unity-ratio RubberBandPitchShifter onset to verify alignment
    RubberBandPitchShifter refShifter;
    refShifter.setFormantPreservation (true);
    refShifter.setPitchRatio (1.0);
    refShifter.prepare (kSampleRate, kBlockSize);
    refShifter.setLatencyAlignmentSamples (alignEngine.getDryCompensationDelaySamples());
    std::vector<float> probeShiftOnly (kTotalProbeSamples, 0.0f);
    for (int off = 0; off < kTotalProbeSamples; off += kBlockSize)
        refShifter.processBlock (probeIn.data() + off, probeShiftOnly.data() + off, kBlockSize);

    int shiftOnset = -1;
    for (int i = kBurstStart; i < kTotalProbeSamples; ++i)
    {
        if (std::abs (probeShiftOnly[static_cast<size_t> (i)]) > 0.05f)
        {
            shiftOnset = i - kBurstStart;
            break;
        }
    }
    TEST_CHECK (shiftOnset >= 0 && std::abs (shiftOnset - dryOnset) <= 10);
    std::cout << "[HarmonyEngine @ 48kHz] dryDelaySamples=" << alignEngine.getDryCompensationDelaySamples()
              << " (" << alignEngine.getDryCompensationLatencyMs() << " ms), measuredDryOnset=" << dryOnset
              << " samples, measuredUnityShiftOnset=" << shiftOnset << " samples\n";

    // Compare the compensated adapter against the same Rubber Band signal with
    // only the calculated compensation delay added. This isolates FIFO and
    // delay-tap bookkeeping; it does not assert dry/wet alignment.
    auto verifyAdapterCompensation = [&] (double ratio)
    {
        constexpr int kSignalSamples = 32768;
        constexpr int kSignalCount = 4;
        RubberBandPitchShifter reference;
        RubberBandPitchShifter compensated;
        reference.setPitchRatio (ratio);
        compensated.setPitchRatio (ratio);
        reference.prepare (kSampleRate, kBlockSize);
        compensated.prepare (kSampleRate, kBlockSize);
        const int commonLatency = compensated.getMaximumTotalLatencySamples();
        const int compensation = commonLatency - compensated.getTotalLatencySamples();
        compensated.setLatencyAlignmentSamples (commonLatency);

        for (int signalType = 0; signalType < kSignalCount; ++signalType)
        {
            std::vector<float> input (kSignalSamples, 0.0f);
            std::vector<float> referenceOutput (kSignalSamples, 0.0f);
            std::vector<float> compensatedOutput (kSignalSamples, 0.0f);
            std::uint32_t randomState = 0x6d2b79f5u;
            double phase = 0.0;

            for (int i = 0; i < kSignalSamples; ++i)
            {
                switch (signalType)
                {
                    case 0:
                        if (i == kBurstStart)
                            input[static_cast<size_t> (i)] = 0.5f;
                        break;
                    case 1:
                        randomState ^= randomState << 13;
                        randomState ^= randomState >> 17;
                        randomState ^= randomState << 5;
                        input[static_cast<size_t> (i)] = 0.5f
                            * (2.0f * static_cast<float> (randomState & 0xffffu) / 65535.0f - 1.0f);
                        break;
                    case 2:
                    {
                        const double progress = static_cast<double> (i) / kSignalSamples;
                        const double frequency = 60.0 + progress * (6000.0 - 60.0);
                        input[static_cast<size_t> (i)] = 0.35f * std::sin (static_cast<float> (phase));
                        phase += kTwoPi * frequency / kSampleRate;
                        break;
                    }
                    default:
                        input[static_cast<size_t> (i)] = 0.2f * std::sin (static_cast<float> (phase))
                                                       + 0.1f * std::sin (static_cast<float> (2.0 * phase))
                                                       + 0.05f * std::sin (static_cast<float> (3.0 * phase));
                        phase += kTwoPi * 220.0 / kSampleRate;
                        break;
                }
            }

            for (int offset = 0; offset < kSignalSamples; offset += kBlockSize)
            {
                reference.processBlock (input.data() + offset,
                                        referenceOutput.data() + offset,
                                        kBlockSize);
                compensated.processBlock (input.data() + offset,
                                          compensatedOutput.data() + offset,
                                          kBlockSize);
            }

            CrossfadedDelayLine expectedCompensation;
            expectedCompensation.prepare (commonLatency);
            expectedCompensation.reset (static_cast<float> (compensation));
            float maximumDifference = 0.0f;
            float maximumOutput = 0.0f;
            for (int i = 0; i < kSignalSamples; ++i)
            {
                const float expected = expectedCompensation.processSample (
                    referenceOutput[static_cast<size_t> (i)],
                    static_cast<float> (compensation));
                TEST_CHECK (std::isfinite (compensatedOutput[static_cast<size_t> (i)]));
                maximumOutput = std::max (maximumOutput,
                    std::abs (compensatedOutput[static_cast<size_t> (i)]));
                maximumDifference = std::max (maximumDifference,
                    std::abs (compensatedOutput[static_cast<size_t> (i)] - expected));
            }

            std::cout << "[Adapter compensation equivalence @ 48kHz] ratio=" << ratio
                      << ", signal=" << signalType
                      << ", common=" << commonLatency
                      << ", compensation=" << compensation;
            if (signalType < 2)
            {
                std::cout << ", maxReferenceDifference=" << maximumDifference << '\n';
                TEST_CHECK (maximumDifference <= 1.0e-5f);
            }
            else
            {
                std::cout << ", maxOutput=" << maximumOutput
                          << " (waveform difference is phase-sensitive)\n";
                TEST_CHECK (maximumOutput > 0.01f);
            }

            if (signalType == 0)
            {
                int peakIndex = -1;
                float peak = 0.0f;
                for (int i = 0; i < kSignalSamples; ++i)
                {
                    const float magnitude = std::abs (compensatedOutput[static_cast<size_t> (i)]);
                    if (magnitude > peak)
                    {
                        peak = magnitude;
                        peakIndex = i;
                    }
                }

                int onsetIndex = -1;
                const float onsetThreshold = peak * 0.01f;
                for (int i = 0; i < kSignalSamples; ++i)
                {
                    if (std::abs (compensatedOutput[static_cast<size_t> (i)]) >= onsetThreshold)
                    {
                        onsetIndex = i;
                        break;
                    }
                }

                const int expectedDryIndex = kBurstStart + commonLatency;
                std::cout << "[Impulse response @ 48kHz] ratio=" << ratio
                          << ", expectedDryIndex=" << expectedDryIndex
                          << ", wetOnsetOffset=" << onsetIndex - expectedDryIndex
                          << ", wetPeakOffset=" << peakIndex - expectedDryIndex << '\n';
                TEST_CHECK (peak > 0.01f);
            }
        }
    };

    const std::array<double, 9> testedRatios {{
        0.25,
        semitonesToPitchRatio (-12.0), semitonesToPitchRatio (-7.0),
        semitonesToPitchRatio (-3.0), 1.0,
        semitonesToPitchRatio (3.0), semitonesToPitchRatio (7.0),
        semitonesToPitchRatio (12.0), 4.0
    }};
    for (double ratio : testedRatios)
        verifyAdapterCompensation (ratio);

    // Measure amplitude-envelope and burst-onset displacement separately.
    // These are diagnostics rather than scalar-latency assertions: pitch
    // shifting can reshape transients and the amplitude envelope.
    auto measureNoiseEnvelopeLag = [&] (double ratio, int profile)
    {
        constexpr int kSamples = 98304;
        constexpr int kSearchRange = 8000;
        constexpr int kSearchStep = 4;
        constexpr int kBurstStart = 16384;
        constexpr int kCorrelationStart = kBurstStart + 12288;
        const int envelopeWindow = (profile == 0) ? 120 : 480;
        const std::array<double, 3> modulationFrequencies {{ 3.1, 7.3, 13.7 }};
        const std::array<double, 3> modulationPhases {{ 0.0, 0.7, 1.9 }};

        RubberBandPitchShifter aligned;
        aligned.setPitchRatio (ratio);
        aligned.prepare (kSampleRate, kBlockSize);
        const int commonLatency = aligned.getMaximumTotalLatencySamples();
        aligned.setLatencyAlignmentSamples (commonLatency);
        RubberBand::RubberBandLiveShifter direct (
            static_cast<size_t> (kSampleRate),
            size_t { 1 },
            RubberBand::RubberBandLiveShifter::OptionWindowShort
                | RubberBand::RubberBandLiveShifter::OptionFormantPreserved);
        direct.setDebugLevel (0);
        direct.setPitchScale (ratio);
        const int directStartDelay = static_cast<int> (direct.getStartDelay());

        std::vector<float> input (kSamples, 0.0f);
        std::vector<float> wet (kSamples, 0.0f);
        std::vector<float> dry (kSamples, 0.0f);
        std::vector<float> directWet (kSamples, 0.0f);
        std::vector<double> dryPrefix (static_cast<size_t> (kSamples + 1), 0.0);
        std::vector<double> wetPrefix (static_cast<size_t> (kSamples + 1), 0.0);
        std::vector<double> inputPrefix (static_cast<size_t> (kSamples + 1), 0.0);
        std::vector<double> directPrefix (static_cast<size_t> (kSamples + 1), 0.0);
        std::vector<double> dryEnvelope (static_cast<size_t> (kSamples), 0.0);
        std::vector<double> wetEnvelope (static_cast<size_t> (kSamples), 0.0);
        std::vector<double> inputEnvelope (static_cast<size_t> (kSamples), 0.0);
        std::vector<double> directEnvelope (static_cast<size_t> (kSamples), 0.0);
        FixedDelayLine dryDelay;
        dryDelay.prepare (commonLatency + 1);
        dryDelay.setDelaySamples (commonLatency);

        std::uint32_t randomState = 0x9e3779b9u;
        for (int i = 0; i < kSamples; ++i)
        {
            randomState ^= randomState << 13;
            randomState ^= randomState >> 17;
            randomState ^= randomState << 5;
            const double time = static_cast<double> (i) / kSampleRate;
            const double envelope = 0.42
                + 0.14 * std::sin (kTwoPi * modulationFrequencies[0] * time + modulationPhases[0])
                + 0.11 * std::sin (kTwoPi * modulationFrequencies[1] * time + modulationPhases[1])
                + 0.08 * std::sin (kTwoPi * modulationFrequencies[2] * time + modulationPhases[2]);
            const double attackPosition = std::clamp (
                static_cast<double> (i - kBurstStart) / 512.0, 0.0, 1.0);
            const double gate = 0.5 - 0.5 * std::cos (3.14159265358979323846 * attackPosition);
            const float noise = 2.0f * static_cast<float> (randomState & 0xffffu) / 65535.0f - 1.0f;
            input[static_cast<size_t> (i)] = static_cast<float> (envelope * gate) * noise;
        }

        for (int offset = 0; offset < kSamples; offset += kBlockSize)
            aligned.processBlock (input.data() + offset, wet.data() + offset, kBlockSize);

        const int directBlockSize = static_cast<int> (direct.getBlockSize());
        TEST_CHECK (kSamples % directBlockSize == 0);
        for (int offset = 0; offset < kSamples; offset += directBlockSize)
        {
            const float* directInput = input.data() + offset;
            float* directOutput = directWet.data() + offset;
            direct.shift (&directInput, &directOutput);
        }

        for (int i = 0; i < kSamples; ++i)
        {
            dry[static_cast<size_t> (i)] = dryDelay.processSample (input[static_cast<size_t> (i)]);
            dryPrefix[static_cast<size_t> (i + 1)] =
                dryPrefix[static_cast<size_t> (i)]
                + static_cast<double> (dry[static_cast<size_t> (i)]) * dry[static_cast<size_t> (i)];
            wetPrefix[static_cast<size_t> (i + 1)] =
                wetPrefix[static_cast<size_t> (i)]
                + static_cast<double> (wet[static_cast<size_t> (i)]) * wet[static_cast<size_t> (i)];
            inputPrefix[static_cast<size_t> (i + 1)] =
                inputPrefix[static_cast<size_t> (i)]
                + static_cast<double> (input[static_cast<size_t> (i)]) * input[static_cast<size_t> (i)];
            directPrefix[static_cast<size_t> (i + 1)] =
                directPrefix[static_cast<size_t> (i)]
                + static_cast<double> (directWet[static_cast<size_t> (i)]) * directWet[static_cast<size_t> (i)];
        }

        for (int i = 0; i < kSamples; ++i)
        {
            const int first = std::max (0, i - envelopeWindow / 2);
            const int last = std::min (kSamples, first + envelopeWindow);
            const int count = std::max (1, last - first);
            dryEnvelope[static_cast<size_t> (i)] = std::sqrt (
                (dryPrefix[static_cast<size_t> (last)] - dryPrefix[static_cast<size_t> (first)]) / count);
            wetEnvelope[static_cast<size_t> (i)] = std::sqrt (
                (wetPrefix[static_cast<size_t> (last)] - wetPrefix[static_cast<size_t> (first)]) / count);
            inputEnvelope[static_cast<size_t> (i)] = std::sqrt (
                (inputPrefix[static_cast<size_t> (last)] - inputPrefix[static_cast<size_t> (first)]) / count);
            directEnvelope[static_cast<size_t> (i)] = std::sqrt (
                (directPrefix[static_cast<size_t> (last)] - directPrefix[static_cast<size_t> (first)]) / count);
        }

        const int correlationEnd = kSamples - kSearchRange - envelopeWindow;
        auto estimateLag = [&] (const std::vector<double>& reference,
                                const std::vector<double>& observed)
        {
            double referenceMean = 0.0;
            double observedMean = 0.0;
            int meanCount = 0;
            for (int i = kCorrelationStart; i < correlationEnd; i += kSearchStep)
            {
                referenceMean += reference[static_cast<size_t> (i)];
                observedMean += observed[static_cast<size_t> (i)];
                ++meanCount;
            }
            referenceMean /= meanCount;
            observedMean /= meanCount;

            auto correlationAtLag = [&] (int lag)
            {
                double xy = 0.0;
                double xx = 0.0;
                double yy = 0.0;
                for (int i = kCorrelationStart; i < correlationEnd; i += kSearchStep)
                {
                    const double x = reference[static_cast<size_t> (i)] - referenceMean;
                    const double y = observed[static_cast<size_t> (i + lag)] - observedMean;
                    xy += x * y;
                    xx += x * x;
                    yy += y * y;
                }
                return xy / std::sqrt (std::max (1.0e-24, xx * yy));
            };

            int bestLag = 0;
            double bestCorrelation = -1.0;
            for (int lag = -kSearchRange; lag <= kSearchRange; lag += kSearchStep)
            {
                const double correlation = correlationAtLag (lag);
                if (correlation > bestCorrelation)
                {
                    bestCorrelation = correlation;
                    bestLag = lag;
                }
            }

            int refinedLag = bestLag;
            for (int lag = bestLag - kSearchStep + 1; lag < bestLag + kSearchStep; ++lag)
            {
                const double correlation = correlationAtLag (lag);
                if (correlation > bestCorrelation)
                {
                    bestCorrelation = correlation;
                    refinedLag = lag;
                }
            }
            return std::make_pair (refinedLag, bestCorrelation);
        };

        const auto wrapperLag = estimateLag (dryEnvelope, wetEnvelope);
        const auto directLag = estimateLag (inputEnvelope, directEnvelope);
        const int expectedWrapperLag = directLag.first - directStartDelay;

        auto onsetIndex = [&] (const std::vector<double>& envelope)
        {
            double maximum = 0.0;
            for (int i = kBurstStart; i < kBurstStart + 8192; ++i)
                maximum = std::max (maximum, envelope[static_cast<size_t> (i)]);
            const double threshold = maximum * 0.05;
            for (int i = kBurstStart - envelopeWindow; i < kBurstStart + 8192; ++i)
            {
                if (envelope[static_cast<size_t> (i)] >= threshold)
                    return i;
            }
            return -1;
        };
        const int dryOnset = onsetIndex (dryEnvelope);
        const int wetOnset = onsetIndex (wetEnvelope);
        const int inputOnset = onsetIndex (inputEnvelope);
        const int directOnset = onsetIndex (directEnvelope);

        std::cout << "[Envelope timing diagnostic @ 48kHz] ratio=" << ratio
                  << ", profile=" << profile
                  << ", directLag=" << directLag.first
                  << ", apiStartDelay=" << directStartDelay
                  << ", apiResidual=" << directLag.first - directStartDelay
                  << ", wrapperLag=" << wrapperLag.first
                  << ", directOnsetOffset=" << directOnset - inputOnset
                  << ", wrapperOnsetOffset=" << wetOnset - dryOnset
                  << ", correlation=" << wrapperLag.second
                  << ", window=" << envelopeWindow << " samples\n";
        TEST_CHECK (std::abs (wrapperLag.first - expectedWrapperLag) <= 32);
    };

    for (double ratio : testedRatios)
        for (int profile = 0; profile < 2; ++profile)
            measureNoiseEnvelopeLag (ratio, profile);

    // A live ratio change must not retag already-running output as though
    // Rubber Band's startup delay were a continuously changing latency.
    {
        RubberBandPitchShifter reference;
        RubberBandPitchShifter compensated;
        reference.prepare (kSampleRate, 512);
        compensated.prepare (kSampleRate, 512);
        const int commonLatency = compensated.getMaximumTotalLatencySamples();
        const int compensation = commonLatency - compensated.getTotalLatencySamples();
        compensated.setLatencyAlignmentSamples (commonLatency);

        constexpr int kBlocks = 64;
        constexpr int kLiveSamples = kBlocks * 512;
        std::vector<float> input (kLiveSamples, 0.0f);
        std::vector<float> referenceOutput (kLiveSamples, 0.0f);
        std::vector<float> compensatedOutput (kLiveSamples, 0.0f);
        const std::array<double, 8> changingRatios {{
            1.0, semitonesToPitchRatio (7.0), semitonesToPitchRatio (-7.0),
            semitonesToPitchRatio (3.0), semitonesToPitchRatio (-3.0),
            semitonesToPitchRatio (12.0), semitonesToPitchRatio (-12.0), 1.0
        }};
        double livePhase = 0.0;
        for (int i = 0; i < kLiveSamples; ++i)
        {
            input[static_cast<size_t> (i)] = 0.2f * std::sin (static_cast<float> (livePhase));
            livePhase += kTwoPi * 220.0 / kSampleRate;
        }

        for (int block = 0; block < kBlocks; ++block)
        {
            const double ratio = changingRatios[static_cast<size_t> (block) % changingRatios.size()];
            reference.setPitchRatio (ratio);
            compensated.setPitchRatio (ratio);
            const int offset = block * 512;
            reference.processBlock (input.data() + offset, referenceOutput.data() + offset, 512);
            compensated.processBlock (input.data() + offset, compensatedOutput.data() + offset, 512);
        }

        CrossfadedDelayLine expectedCompensation;
        expectedCompensation.prepare (commonLatency);
        expectedCompensation.reset (static_cast<float> (compensation));
        float maximumDifference = 0.0f;
        for (int i = 0; i < kLiveSamples; ++i)
        {
            const float expected = expectedCompensation.processSample (
                referenceOutput[static_cast<size_t> (i)],
                static_cast<float> (compensation));
            maximumDifference = std::max (maximumDifference,
                std::abs (compensatedOutput[static_cast<size_t> (i)] - expected));
        }
        std::cout << "[Live ratio latency contract @ 48kHz] changes=" << kBlocks
                  << ", fixedCompensation=" << compensation
                  << ", maxReferenceDifference=" << maximumDifference << '\n';
        TEST_CHECK (maximumDifference <= 1.0e-5f);
    }

    // Repeated pitch-ratio changes exercise delay-tap crossfades and output
    // latency tagging while the shifter remains continuously active.
    RubberBandPitchShifter rapidRatioShifter;
    rapidRatioShifter.prepare (kSampleRate, kBlockSize);
    rapidRatioShifter.setLatencyAlignmentSamples (rapidRatioShifter.getMaximumTotalLatencySamples());
    std::array<float, kBlockSize> rapidInput {};
    std::array<float, kBlockSize> rapidOutput {};
    float previousSample = 0.0f;
    float largestStep = 0.0f;
    double rapidPhase = 0.0;
    const std::array<double, 8> changingRatios {{
        1.0, semitonesToPitchRatio (7.0), semitonesToPitchRatio (-7.0), 1.25,
        0.8, semitonesToPitchRatio (12.0), semitonesToPitchRatio (-12.0), 1.0
    }};

    for (int block = 0; block < 160; ++block)
    {
        rapidRatioShifter.setPitchRatio (changingRatios[static_cast<size_t> (block) % changingRatios.size()]);
        for (int i = 0; i < kBlockSize; ++i)
        {
            rapidInput[static_cast<size_t> (i)] = 0.2f * std::sin (static_cast<float> (rapidPhase));
            rapidPhase += 2.0 * 3.14159265358979323846 * 220.0 / kSampleRate;
        }
        rapidRatioShifter.processBlock (rapidInput.data(), rapidOutput.data(), kBlockSize);
        for (float sample : rapidOutput)
        {
            TEST_CHECK (std::isfinite (sample));
            largestStep = std::max (largestStep, std::abs (sample - previousSample));
            previousSample = sample;
        }
    }
    TEST_CHECK (largestStep < 1.0f);

    // 11. Ratio clamping verification for extreme interval (target 120 - sung 36 = +84 st -> clamped to +24 st / 4.0x)
    HarmonyEngine clampEngine;
    MidiNoteState clampMidi;
    clampEngine.prepare (kSampleRate, kBlockSize);
    clampEngine.setEnabled (true);
    clampMidi.recordNoteOn (120, 127, 1, 0.0);
    PitchDetectionResult lowSung { 65.41f, 36.0f, 36, 0.95f, true };
    for (int b = 0; b < 4; ++b)
    {
        fillA3();
        clampEngine.processBlock (dryIn.data(), outBuf.data(), kBlockSize, lowSung, clampMidi);
    }
    TEST_CHECK (clampEngine.getTelemetry().voices[0].pitchRatio <= 4.0001f);
}

} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    testAudioSafety();
    testMidiNoteState();
    testAudioAndMidiEngines();
    testYinPitchDetector();
    testRubberBandPitchShifter();
    testThreeVoiceHarmonyEngine();

    if (gFailures == 0)
    {
        std::cout << "All MIDI Vocal Harmonizer unit tests passed.\n";
        return 0;
    }

    std::cerr << gFailures << " test assertion(s) failed.\n";
    return 1;
}
