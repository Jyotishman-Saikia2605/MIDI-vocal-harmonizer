#pragma once

#include "DSP/HarmonyTypes.h"

namespace harmonizer::dsp
{

/**
 * Abstract interface for real-time monophonic vocal pitch detectors (e.g. YIN or MPM).
 * Implementations must avoid memory allocation, file I/O, and locks inside processBlock().
 */
class IPitchDetector
{
public:
    virtual ~IPitchDetector() = default;

    /** Allocates any internal analysis buffers on a non-realtime thread. */
    virtual void prepare (double sampleRate, int maxBlockSize) = 0;

    /** Clears internal detector state without allocating. */
    virtual void reset() noexcept = 0;

    /** Analyses a block of mono vocal samples and returns the latest pitch estimate. */
    virtual PitchDetectionResult processBlock (const float* monoSamples, int numSamples) noexcept = 0;
};

} // namespace harmonizer::dsp
