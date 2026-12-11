#pragma once

#include "DSP/IPitchDetector.h"
#include <array>
#include <vector>

namespace harmonizer::dsp
{

/**
 * Real-time YIN monophonic vocal pitch detector.
 *
 * Preallocates all working buffers in prepare() so processBlock() performs
 * zero heap allocations, zero locks, and zero file operations.
 */
class YinPitchDetector final : public IPitchDetector
{
public:
    static constexpr float kMinFrequencyHz         = 65.0f;   // ~C2
    static constexpr float kMaxFrequencyHz         = 1100.0f; // ~C#6
    static constexpr float kSilenceRmsThreshold    = 0.004f;  // ~ -48 dBFS
    static constexpr float kYinThreshold           = 0.16f;
    static constexpr float kHysteresisMaxCmndf     = 0.24f;
    static constexpr float kMinVoicedConfidence    = 0.76f;

    YinPitchDetector();
    ~YinPitchDetector() override = default;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;

    PitchDetectionResult processBlock (const float* monoSamples, int numSamples) noexcept override;

    static float frequencyToMidiNoteFloat (float frequencyHz) noexcept;
    static int midiFloatToNearestNote (float midiNoteFloat) noexcept;

private:
    void pushSamples (const float* monoSamples, int numSamples) noexcept;
    void runYinAnalysis() noexcept;
    float computeWindowRms() const noexcept;
    float applyMedianFilter (float candidateFreqHz) noexcept;

    double sampleRateHz    = 48000.0;
    int    minLag          = 43;
    int    maxLag          = 739;
    int    integrationSize = 1024;
    int    windowSize      = 1763;
    int    hopSize         = 256;

    int writePos           = 0;
    int samplesAccumulated = 0;
    int samplesSinceHop    = 0;

    std::vector<float> ringBuffer;
    std::vector<float> analysisWindow;
    std::vector<float> differenceBuffer;
    std::vector<float> cmndfBuffer;

    // Smoothing & octave-jump guard state
    std::array<float, 3> medianHistory {};
    int   medianCount          = 0;
    int   medianWriteIndex     = 0;
    float smoothedMidiNote     = -1.0f;
    float lastStableFreqHz     = 0.0f;
    int   octaveJumpCandidateCount = 0;
    int   unvoicedHangoverCount    = 0;

    PitchDetectionResult latestResult {};
};

} // namespace harmonizer::dsp
