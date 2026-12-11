#include "DSP/RubberBandPitchShifter.h"
#include <rubberband/RubberBandLiveShifter.h>
#include <algorithm>
#include <cmath>

namespace harmonizer::dsp
{

namespace
{

class SilentRubberBandLogger final : public RubberBand::RubberBandLiveShifter::Logger
{
public:
    void log (const char*) override {}
    void log (const char*, double) override {}
    void log (const char*, double, double) override {}
};

} // namespace

void RubberBandPitchShifter::RingFifo::allocate (int newCapacity)
{
    capacity = std::max (1, newCapacity);
    buffer.assign (static_cast<size_t> (capacity), 0.0f);
    clear();
}

void RubberBandPitchShifter::RingFifo::clear() noexcept
{
    readPos  = 0;
    writePos = 0;
    count    = 0;
    std::fill (buffer.begin(), buffer.end(), 0.0f);
}

void RubberBandPitchShifter::RingFifo::pushZeros (int numZeros) noexcept
{
    const int toWrite = std::min (numZeros, freeSpace());
    for (int i = 0; i < toWrite; ++i)
    {
        buffer[static_cast<size_t> (writePos)] = 0.0f;
        writePos = (writePos + 1 < capacity) ? (writePos + 1) : 0;
    }
    count += toWrite;
}

int RubberBandPitchShifter::RingFifo::push (const float* src, int numSamples) noexcept
{
    if (src == nullptr || numSamples <= 0)
        return 0;

    const int toWrite = std::min (numSamples, freeSpace());
    for (int i = 0; i < toWrite; ++i)
    {
        const float s = src[i];
        buffer[static_cast<size_t> (writePos)] = std::isfinite (s) ? s : 0.0f;
        writePos = (writePos + 1 < capacity) ? (writePos + 1) : 0;
    }
    count += toWrite;
    return toWrite;
}

int RubberBandPitchShifter::RingFifo::pop (float* dst, int numSamples) noexcept
{
    if (dst == nullptr || numSamples <= 0)
        return 0;

    const int toRead = std::min (numSamples, count);
    for (int i = 0; i < toRead; ++i)
    {
        dst[i] = buffer[static_cast<size_t> (readPos)];
        readPos = (readPos + 1 < capacity) ? (readPos + 1) : 0;
    }
    count -= toRead;
    return toRead;
}

RubberBandPitchShifter::RubberBandPitchShifter() = default;
RubberBandPitchShifter::~RubberBandPitchShifter() = default;

void RubberBandPitchShifter::prepare (double sampleRate, int maxBlockSize)
{
    preparedSampleRate = (sampleRate > 8000.0) ? sampleRate : 48000.0;
    const int safeMaxBlock = std::max (64, maxBlockSize);

    const auto options = RubberBand::RubberBandLiveShifter::OptionWindowShort
                       | (targetFormantPreserved
                              ? RubberBand::RubberBandLiveShifter::OptionFormantPreserved
                              : RubberBand::RubberBandLiveShifter::OptionFormantShifted);

    auto logger = std::make_shared<SilentRubberBandLogger>();
    shifter = std::make_unique<RubberBand::RubberBandLiveShifter> (
        static_cast<size_t> (std::lround (preparedSampleRate)),
        size_t { 1 },
        logger,
        options);
    shifter->setDebugLevel (0);

    rbBlockSize = static_cast<int> (shifter->getBlockSize());
    hasProcessedFirstBlock = false;
    appliedPitchRatio = std::clamp (targetPitchRatio, 0.25, 4.0);
    if (appliedPitchRatio != 1.0)
        shifter->setPitchScale (appliedPitchRatio);

    appliedFormantPreserved = targetFormantPreserved;
    rbStartDelaySamples = static_cast<int> (shifter->getStartDelay());

    const int fifoCapacity = std::max (4096, rbBlockSize * 4 + safeMaxBlock * 2);
    inputFifo.allocate (fifoCapacity);
    outputFifo.allocate (fifoCapacity);
    outputLatencyFifo.assign (static_cast<size_t> (fifoCapacity), 0);
    outputLatencyReadPos = 0;
    outputLatencyWritePos = 0;
    outputLatencyCount = 0;

    rbInputBuffer.assign (static_cast<size_t> (rbBlockSize), 0.0f);
    rbOutputBuffer.assign (static_cast<size_t> (rbBlockSize), 0.0f);
    latencyScratchBuffer.assign (static_cast<size_t> (rbBlockSize), 0);

    // Pre-prime output FIFO with one fixed Rubber Band block of silence so any
    // callback size N (even smaller than rbBlockSize) never underruns.
    outputFifo.pushZeros (rbBlockSize);
    pushLatencySamples (rbStartDelaySamples + rbBlockSize);

    // getStartDelay() is piecewise monotonic around unity for a fixed pair of
    // startup resampler delays. Check both endpoints and the turning point.
    const double savedScale = appliedPitchRatio;
    shifter->setPitchScale (0.25);
    const int lowRatioStartDelay = static_cast<int> (shifter->getStartDelay());
    shifter->setPitchScale (1.0);
    const int unityStartDelay = static_cast<int> (shifter->getStartDelay());
    shifter->setPitchScale (4.0);
    const int highRatioStartDelay = static_cast<int> (shifter->getStartDelay());
    shifter->setPitchScale (savedScale);

    rbMinimumTotalLatencySamples = std::min ({ lowRatioStartDelay,
                                                unityStartDelay,
                                                highRatioStartDelay }) + rbBlockSize;
    rbMaximumTotalLatencySamples = std::max ({ lowRatioStartDelay,
                                                unityStartDelay,
                                                highRatioStartDelay }) + rbBlockSize;
    latencyAlignmentEnabled = false;
    commonAlignmentLatencySamples = 0;
    outputAlignmentDelay.reset();
}

void RubberBandPitchShifter::reset() noexcept
{
    std::fill (rbInputBuffer.begin(), rbInputBuffer.end(), 0.0f);
    std::fill (rbOutputBuffer.begin(), rbOutputBuffer.end(), 0.0f);

    if (shifter != nullptr)
    {
        shifter->reset();
        hasProcessedFirstBlock = false;
        if (shifter->getPitchScale() != targetPitchRatio)
            shifter->setPitchScale (targetPitchRatio);
        appliedPitchRatio = targetPitchRatio;
        rbStartDelaySamples = static_cast<int> (shifter->getStartDelay());
    }

    inputFifo.clear();
    outputFifo.clear();
    outputLatencyReadPos = 0;
    outputLatencyWritePos = 0;
    outputLatencyCount = 0;

    if (rbBlockSize > 0)
    {
        outputFifo.pushZeros (rbBlockSize);
        const int currentLatency = (shifter != nullptr)
                                     ? static_cast<int> (shifter->getStartDelay()) + rbBlockSize
                                     : rbStartDelaySamples + rbBlockSize;
        pushLatencySamples (currentLatency);
        if (latencyAlignmentEnabled)
            outputAlignmentDelay.reset (static_cast<float> (commonAlignmentLatencySamples - currentLatency));
    }
}

void RubberBandPitchShifter::setFormantPreservation (bool enabled) noexcept
{
    targetFormantPreserved = enabled;
}

void RubberBandPitchShifter::setPitchRatio (double ratio) noexcept
{
    if (! std::isfinite (ratio) || ratio <= 0.0)
        return;

    targetPitchRatio = std::clamp (ratio, 0.25, 4.0);
}

void RubberBandPitchShifter::setLatencyAlignmentSamples (int commonLatencySamples)
{
    commonAlignmentLatencySamples = std::max (rbMinimumTotalLatencySamples, commonLatencySamples);
    const int maximumCompensation = std::max (0,
                                               commonAlignmentLatencySamples
                                                   - rbMinimumTotalLatencySamples);
    const int initialLatency = (shifter != nullptr)
                                 ? static_cast<int> (shifter->getStartDelay()) + rbBlockSize
                                 : rbStartDelaySamples + rbBlockSize;

    outputAlignmentDelay.prepare (maximumCompensation);
    outputAlignmentDelay.reset (static_cast<float> (commonAlignmentLatencySamples - initialLatency));
    latencyAlignmentEnabled = true;
}

void RubberBandPitchShifter::processBlock (const float* monoInput, float* monoOutput, int numSamples) noexcept
{
    if (monoOutput == nullptr || numSamples <= 0)
        return;

    if (shifter == nullptr || rbBlockSize <= 0)
    {
        if (monoInput != nullptr && monoInput != monoOutput)
            std::copy_n (monoInput, numSamples, monoOutput);
        else
            std::fill_n (monoOutput, numSamples, 0.0f);
        return;
    }

    int offset = 0;
    while (offset < numSamples)
    {
        const int remaining = numSamples - offset;
        const int chunk = std::min (remaining, rbBlockSize);

        if (monoInput != nullptr)
        {
            inputFifo.push (monoInput + offset, chunk);
        }
        else
        {
            inputFifo.pushZeros (chunk);
        }

        while (inputFifo.size() >= rbBlockSize && outputFifo.freeSpace() >= rbBlockSize)
            runShifterBlock();

        const int popped = outputFifo.pop (monoOutput + offset, chunk);
        if (popped < chunk)
            std::fill (monoOutput + offset + popped, monoOutput + offset + chunk, 0.0f);

        const int latencyPopped = popLatencySamples (latencyScratchBuffer.data(), chunk);
        if (latencyPopped < chunk)
        {
            const int fallbackLatency = rbStartDelaySamples + rbBlockSize;
            std::fill (latencyScratchBuffer.begin() + latencyPopped,
                       latencyScratchBuffer.begin() + chunk,
                       fallbackLatency);
        }

        if (latencyAlignmentEnabled)
        {
            for (int i = 0; i < chunk; ++i)
            {
                const int requestedDelay = commonAlignmentLatencySamples
                                         - latencyScratchBuffer[static_cast<size_t> (i)];
                monoOutput[offset + i] = outputAlignmentDelay.processSample (
                    monoOutput[offset + i],
                    static_cast<float> (requestedDelay));
            }
        }

        offset += chunk;
    }
}

void RubberBandPitchShifter::runShifterBlock() noexcept
{
    const int popped = inputFifo.pop (rbInputBuffer.data(), rbBlockSize);
    if (popped < rbBlockSize)
        std::fill (rbInputBuffer.begin() + popped, rbInputBuffer.end(), 0.0f);

    if (targetPitchRatio != appliedPitchRatio)
    {
        shifter->setPitchScale (targetPitchRatio);
        appliedPitchRatio = targetPitchRatio;
    }

    if (targetFormantPreserved != appliedFormantPreserved)
    {
        shifter->setFormantOption (targetFormantPreserved
                                       ? RubberBand::RubberBandLiveShifter::OptionFormantPreserved
                                       : RubberBand::RubberBandLiveShifter::OptionFormantShifted);
        appliedFormantPreserved = targetFormantPreserved;
    }

    // Rubber Band's start delay describes stream startup, not a live ratio-change latency.
    if (! hasProcessedFirstBlock)
    {
        rbStartDelaySamples = static_cast<int> (shifter->getStartDelay());
        if (latencyAlignmentEnabled)
            outputAlignmentDelay.reset (static_cast<float> (
                commonAlignmentLatencySamples - rbStartDelaySamples - rbBlockSize));
    }

    const float* inPtr = rbInputBuffer.data();
    float* outPtr      = rbOutputBuffer.data();
    shifter->shift (&inPtr, &outPtr);
    hasProcessedFirstBlock = true;

    outputFifo.push (rbOutputBuffer.data(), rbBlockSize);
    pushLatencySamples (rbStartDelaySamples + rbBlockSize);
}

void RubberBandPitchShifter::pushLatencySamples (int latencySamples) noexcept
{
    const int capacity = static_cast<int> (outputLatencyFifo.size());
    const int toWrite = std::min (rbBlockSize, capacity - outputLatencyCount);

    for (int i = 0; i < toWrite; ++i)
    {
        outputLatencyFifo[static_cast<size_t> (outputLatencyWritePos)] = latencySamples;
        outputLatencyWritePos = (outputLatencyWritePos + 1 < capacity) ? outputLatencyWritePos + 1 : 0;
    }

    outputLatencyCount += toWrite;
}

int RubberBandPitchShifter::popLatencySamples (int* dest, int numSamples) noexcept
{
    if (dest == nullptr || numSamples <= 0)
        return 0;

    const int toRead = std::min (numSamples, outputLatencyCount);
    const int capacity = static_cast<int> (outputLatencyFifo.size());

    for (int i = 0; i < toRead; ++i)
    {
        dest[i] = outputLatencyFifo[static_cast<size_t> (outputLatencyReadPos)];
        outputLatencyReadPos = (outputLatencyReadPos + 1 < capacity) ? outputLatencyReadPos + 1 : 0;
    }

    outputLatencyCount -= toRead;
    return toRead;
}

} // namespace harmonizer::dsp
