#pragma once

#include "DSP/AudioSafety.h"
#include "DSP/IPitchShifter.h"
#include <memory>
#include <vector>

namespace RubberBand
{
class RubberBandLiveShifter;
}

namespace harmonizer::dsp
{

/**
 * Real-time mono vocal pitch shifter backed by RubberBand::RubberBandLiveShifter.
 *
 * Adapts arbitrary audio-callback block sizes (e.g. 64, 128, 256, 512) to
 * Rubber Band's fixed block size using preallocated circular FIFOs so
 * processBlock() performs zero allocations, zero locks, and zero logging.
 */
class RubberBandPitchShifter final : public IPitchShifter
{
public:
    RubberBandPitchShifter();
    ~RubberBandPitchShifter() override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;

    void setFormantPreservation (bool enabled) noexcept override;
    void setPitchRatio (double ratio) noexcept override;

    void processBlock (const float* monoInput, float* monoOutput, int numSamples) noexcept override;

    bool isPrepared() const noexcept { return shifter != nullptr; }
    int getConfiguredBlockSize() const noexcept { return rbBlockSize; }
    // Rubber Band's documented startup delay, captured for the stream's first processed block.
    int getStartDelaySamples() const noexcept { return rbStartDelaySamples; }
    int getAdapterDelaySamples() const noexcept { return rbBlockSize; }
    int getTotalLatencySamples() const noexcept { return rbStartDelaySamples + rbBlockSize; }
    int getMinimumTotalLatencySamples() const noexcept { return rbMinimumTotalLatencySamples; }
    int getMaximumTotalLatencySamples() const noexcept { return rbMaximumTotalLatencySamples; }
    double getPreparedSampleRate() const noexcept { return preparedSampleRate; }
    double getCurrentPitchRatio() const noexcept { return targetPitchRatio; }
    bool isFormantPreserved() const noexcept { return targetFormantPreserved; }
    void setLatencyAlignmentSamples (int commonLatencySamples);

private:
    struct RingFifo
    {
        std::vector<float> buffer;
        int capacity = 0;
        int readPos  = 0;
        int writePos = 0;
        int count    = 0;

        void allocate (int newCapacity);
        void clear() noexcept;
        void pushZeros (int numZeros) noexcept;
        int push (const float* src, int numSamples) noexcept;
        int pop (float* dst, int numSamples) noexcept;
        int size() const noexcept { return count; }
        int freeSpace() const noexcept { return capacity - count; }
    };

    void runShifterBlock() noexcept;
    void pushLatencySamples (int latencySamples) noexcept;
    int popLatencySamples (int* dest, int numSamples) noexcept;

    std::unique_ptr<RubberBand::RubberBandLiveShifter> shifter;

    double preparedSampleRate     = 48000.0;
    int    rbBlockSize            = 0;
    int    rbStartDelaySamples    = 0;
    int    rbMinimumTotalLatencySamples = 0;
    int    rbMaximumTotalLatencySamples = 0;
    bool   hasProcessedFirstBlock = false;

    double targetPitchRatio       = 1.0;
    double appliedPitchRatio      = 1.0;
    bool   targetFormantPreserved = true;
    bool   appliedFormantPreserved = true;

    RingFifo inputFifo;
    RingFifo outputFifo;
    std::vector<int> outputLatencyFifo;
    int outputLatencyReadPos  = 0;
    int outputLatencyWritePos = 0;
    int outputLatencyCount    = 0;

    int commonAlignmentLatencySamples = 0;
    bool latencyAlignmentEnabled = false;
    CrossfadedDelayLine outputAlignmentDelay;

    // Separate non-aliasing work buffers passed to RubberBandLiveShifter::shift()
    std::vector<float> rbInputBuffer;
    std::vector<float> rbOutputBuffer;
    std::vector<int> latencyScratchBuffer;
};

} // namespace harmonizer::dsp
