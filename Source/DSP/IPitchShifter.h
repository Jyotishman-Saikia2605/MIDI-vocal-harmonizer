#pragma once

namespace harmonizer::dsp
{

/**
 * Abstract interface for real-time vocal pitch shifters (e.g. Rubber Band).
 * Each harmony voice can own an instance configured with formant preservation.
 * Implementations must avoid memory allocation, file I/O, and locks inside processBlock().
 */
class IPitchShifter
{
public:
    virtual ~IPitchShifter() = default;

    /** Prepares internal processing state for the active sample rate and block size. */
    virtual void prepare (double sampleRate, int maxBlockSize) = 0;

    /** Resets internal delay lines and phase state without allocating. */
    virtual void reset() noexcept = 0;

    /** Enables or disables vocal formant preservation. */
    virtual void setFormantPreservation (bool enabled) noexcept = 0;

    /** Sets the target frequency ratio (targetHz / detectedHz). */
    virtual void setPitchRatio (double ratio) noexcept = 0;

    /** Pitch-shifts monoInput into monoOutput in real time. */
    virtual void processBlock (const float* monoInput, float* monoOutput, int numSamples) noexcept = 0;
};

} // namespace harmonizer::dsp
