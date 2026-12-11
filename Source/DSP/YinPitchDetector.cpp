#include "DSP/YinPitchDetector.h"
#include <algorithm>
#include <cmath>

namespace harmonizer::dsp
{

YinPitchDetector::YinPitchDetector()
{
    prepare (48000.0, 512);
}

void YinPitchDetector::prepare (double sampleRate, int maxBlockSize)
{
    (void) maxBlockSize;

    sampleRateHz = (sampleRate > 8000.0) ? sampleRate : 48000.0;

    minLag = std::max (2, static_cast<int> (std::floor (sampleRateHz / static_cast<double> (kMaxFrequencyHz))));
    maxLag = std::max (minLag + 8, static_cast<int> (std::ceil (sampleRateHz / static_cast<double> (kMinFrequencyHz))));

    integrationSize = std::max (1024, maxLag);
    windowSize      = integrationSize + maxLag;
    hopSize         = std::max (128, static_cast<int> (std::round (sampleRateHz * 0.00533)));

    ringBuffer.assign (static_cast<size_t> (windowSize), 0.0f);
    analysisWindow.assign (static_cast<size_t> (windowSize), 0.0f);
    differenceBuffer.assign (static_cast<size_t> (maxLag + 1), 0.0f);
    cmndfBuffer.assign (static_cast<size_t> (maxLag + 1), 1.0f);

    reset();
}

void YinPitchDetector::reset() noexcept
{
    std::fill (ringBuffer.begin(), ringBuffer.end(), 0.0f);
    std::fill (analysisWindow.begin(), analysisWindow.end(), 0.0f);
    std::fill (differenceBuffer.begin(), differenceBuffer.end(), 0.0f);
    std::fill (cmndfBuffer.begin(), cmndfBuffer.end(), 1.0f);

    writePos                 = 0;
    samplesAccumulated       = 0;
    samplesSinceHop          = 0;
    medianHistory            = {};
    medianCount              = 0;
    medianWriteIndex         = 0;
    smoothedMidiNote         = -1.0f;
    lastStableFreqHz         = 0.0f;
    octaveJumpCandidateCount = 0;
    unvoicedHangoverCount    = 0;
    latestResult             = {};
}

PitchDetectionResult YinPitchDetector::processBlock (const float* monoSamples, int numSamples) noexcept
{
    if (monoSamples == nullptr || numSamples <= 0 || ringBuffer.empty())
        return latestResult;

    // Process in chunks bounded by hopSize so large blocks still trigger hops evenly.
    int offset = 0;
    while (offset < numSamples)
    {
        const int remaining = numSamples - offset;
        const int neededForHop = std::max (1, hopSize - samplesSinceHop);
        const int chunk = std::min (remaining, neededForHop);

        pushSamples (monoSamples + offset, chunk);
        offset += chunk;
        samplesSinceHop += chunk;

        if (samplesSinceHop >= hopSize)
        {
            samplesSinceHop = 0;
            if (samplesAccumulated >= windowSize)
                runYinAnalysis();
        }
    }

    return latestResult;
}

float YinPitchDetector::frequencyToMidiNoteFloat (float frequencyHz) noexcept
{
    if (! std::isfinite (frequencyHz) || frequencyHz <= 0.0f)
        return -1.0f;

    return 69.0f + 12.0f * std::log2 (frequencyHz / 440.0f);
}

int YinPitchDetector::midiFloatToNearestNote (float midiNoteFloat) noexcept
{
    if (! std::isfinite (midiNoteFloat) || midiNoteFloat < 0.0f)
        return -1;

    return std::clamp (static_cast<int> (std::lround (midiNoteFloat)), 0, 127);
}

void YinPitchDetector::pushSamples (const float* monoSamples, int numSamples) noexcept
{
    const int cap = windowSize;
    for (int i = 0; i < numSamples; ++i)
    {
        const float raw = monoSamples[i];
        ringBuffer[static_cast<size_t> (writePos)] = std::isfinite (raw) ? raw : 0.0f;
        writePos = (writePos + 1 < cap) ? (writePos + 1) : 0;
    }

    samplesAccumulated = std::min (windowSize, samplesAccumulated + numSamples);
}

float YinPitchDetector::computeWindowRms() const noexcept
{
    double sqSum = 0.0;
    const int start = maxLag; // Most recent `integrationSize` samples
    for (int i = start; i < windowSize; ++i)
    {
        const float s = analysisWindow[static_cast<size_t> (i)];
        sqSum += static_cast<double> (s) * static_cast<double> (s);
    }

    return static_cast<float> (std::sqrt (sqSum / static_cast<double> (integrationSize)));
}

float YinPitchDetector::applyMedianFilter (float candidateFreqHz) noexcept
{
    medianHistory[static_cast<size_t> (medianWriteIndex)] = candidateFreqHz;
    medianWriteIndex = (medianWriteIndex + 1) % static_cast<int> (medianHistory.size());
    medianCount = std::min (medianCount + 1, static_cast<int> (medianHistory.size()));

    if (medianCount < 3)
        return candidateFreqHz;

    std::array<float, 3> sorted = medianHistory;
    std::sort (sorted.begin(), sorted.end());
    return sorted[1];
}

void YinPitchDetector::runYinAnalysis() noexcept
{
    // Copy circular buffer into contiguous analysisWindow for cache-friendly inner loops.
    const int firstPart = windowSize - writePos;
    std::copy_n (ringBuffer.data() + writePos, firstPart, analysisWindow.data());
    if (writePos > 0)
        std::copy_n (ringBuffer.data(), writePos, analysisWindow.data() + firstPart);

    // Silence gate before running lag search.
    const float rms = computeWindowRms();
    if (rms < kSilenceRmsThreshold)
    {
        medianCount              = 0;
        medianWriteIndex         = 0;
        smoothedMidiNote         = -1.0f;
        lastStableFreqHz         = 0.0f;
        octaveJumpCandidateCount = 0;
        unvoicedHangoverCount    = 0;
        latestResult             = {};
        return;
    }

    // Step 1 & 2: Squared difference function & CMNDF.
    const float* x = analysisWindow.data();
    differenceBuffer[0] = 0.0f;
    cmndfBuffer[0]      = 1.0f;

    double runningSum = 0.0;
    for (int tau = 1; tau <= maxLag; ++tau)
    {
        double sum = 0.0;
        for (int j = 0; j < integrationSize; ++j)
        {
            const float diff = x[j] - x[j + tau];
            sum += static_cast<double> (diff) * static_cast<double> (diff);
        }

        differenceBuffer[static_cast<size_t> (tau)] = static_cast<float> (sum);
        runningSum += sum;

        cmndfBuffer[static_cast<size_t> (tau)] =
            (runningSum > 1.0e-12)
                ? static_cast<float> ((sum * static_cast<double> (tau)) / runningSum)
                : 1.0f;
    }

    // Step 3: Absolute threshold + local minimum search.
    int tauEstimate = -1;
    for (int tau = minLag; tau <= maxLag; ++tau)
    {
        if (cmndfBuffer[static_cast<size_t> (tau)] < kYinThreshold)
        {
            while (tau + 1 <= maxLag && cmndfBuffer[static_cast<size_t> (tau + 1)] < cmndfBuffer[static_cast<size_t> (tau)])
                ++tau;

            tauEstimate = tau;
            break;
        }
    }

    // Fallback global minimum inside vocal range if threshold was narrowly missed while tracking.
    if (tauEstimate < 0)
    {
        int bestTau = minLag;
        float bestVal = cmndfBuffer[static_cast<size_t> (minLag)];
        for (int tau = minLag + 1; tau <= maxLag; ++tau)
        {
            if (cmndfBuffer[static_cast<size_t> (tau)] < bestVal)
            {
                bestVal = cmndfBuffer[static_cast<size_t> (tau)];
                bestTau = tau;
            }
        }

        if (lastStableFreqHz > 0.0f && bestVal <= kHysteresisMaxCmndf)
            tauEstimate = bestTau;
    }

    if (tauEstimate < 0)
    {
        ++unvoicedHangoverCount;
        if (unvoicedHangoverCount >= 3 || lastStableFreqHz <= 0.0f)
        {
            medianCount              = 0;
            smoothedMidiNote         = -1.0f;
            lastStableFreqHz         = 0.0f;
            octaveJumpCandidateCount = 0;
            latestResult             = {};
        }
        else
        {
            latestResult.confidence *= 0.75f;
            if (latestResult.confidence < kMinVoicedConfidence)
                latestResult.voiced = false;
        }
        return;
    }

    const float cmndfMin   = cmndfBuffer[static_cast<size_t> (tauEstimate)];
    const float confidence = std::clamp (1.0f - cmndfMin, 0.0f, 1.0f);

    if (confidence < kMinVoicedConfidence)
    {
        ++unvoicedHangoverCount;
        if (unvoicedHangoverCount >= 2)
        {
            medianCount              = 0;
            smoothedMidiNote         = -1.0f;
            lastStableFreqHz         = 0.0f;
            octaveJumpCandidateCount = 0;
            latestResult             = { 0.0f, -1.0f, -1, confidence, false };
        }
        return;
    }

    unvoicedHangoverCount = 0;

    // Step 4: Parabolic interpolation around tauEstimate.
    float betterTau = static_cast<float> (tauEstimate);
    if (tauEstimate > 0 && tauEstimate < maxLag)
    {
        const float s0 = cmndfBuffer[static_cast<size_t> (tauEstimate - 1)];
        const float s1 = cmndfBuffer[static_cast<size_t> (tauEstimate)];
        const float s2 = cmndfBuffer[static_cast<size_t> (tauEstimate + 1)];
        const float denom = 2.0f * (s0 - 2.0f * s1 + s2);
        if (std::abs (denom) > 1.0e-12f)
        {
            const float shift = std::clamp ((s0 - s2) / denom, -0.5f, 0.5f);
            betterTau += shift;
        }
    }

    const float rawFreqHz = static_cast<float> (sampleRateHz / static_cast<double> (betterTau));
    if (! std::isfinite (rawFreqHz) || rawFreqHz < kMinFrequencyHz || rawFreqHz > kMaxFrequencyHz)
    {
        latestResult = {};
        return;
    }

    // Guard against isolated octave jumps when a voiced pitch is already established.
    float acceptedFreqHz = rawFreqHz;
    if (lastStableFreqHz > 0.0f)
    {
        const float semitoneDiff = std::abs (frequencyToMidiNoteFloat (rawFreqHz) - frequencyToMidiNoteFloat (lastStableFreqHz));
        if (semitoneDiff > 7.5f)
        {
            ++octaveJumpCandidateCount;
            if (octaveJumpCandidateCount < 3)
                acceptedFreqHz = lastStableFreqHz;
            else
                octaveJumpCandidateCount = 0;
        }
        else
        {
            octaveJumpCandidateCount = 0;
        }
    }

    const float medianFreqHz  = applyMedianFilter (acceptedFreqHz);
    const float candidateMidi = frequencyToMidiNoteFloat (medianFreqHz);

    if (smoothedMidiNote < 0.0f)
        smoothedMidiNote = candidateMidi;
    else
        smoothedMidiNote += 0.38f * (candidateMidi - smoothedMidiNote);

    const float smoothedFreqHz = 440.0f * std::pow (2.0f, (smoothedMidiNote - 69.0f) / 12.0f);
    lastStableFreqHz = smoothedFreqHz;

    latestResult.frequencyHz    = smoothedFreqHz;
    latestResult.midiNoteFloat  = smoothedMidiNote;
    latestResult.midiNoteNumber = midiFloatToNearestNote (smoothedMidiNote);
    latestResult.confidence     = confidence;
    latestResult.voiced         = true;
}

} // namespace harmonizer::dsp
