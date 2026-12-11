#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace harmonizer::dsp
{

/** Converts decibels to linear gain, returning 0 at or below floorDb. */
inline float dbToLinear (float db, float floorDb = -60.0f) noexcept
{
    if (db <= floorDb)
        return 0.0f;

    return std::pow (10.0f, db * 0.05f);
}

/** Converts linear amplitude to decibels clamped to [floorDb, 6.0f]. */
inline float linearToDb (float linear, float floorDb = -60.0f) noexcept
{
    if (! std::isfinite (linear) || linear <= 0.0f)
        return floorDb;

    const float db = 20.0f * std::log10 (linear);
    return std::clamp (db, floorDb, 6.0f);
}

/**
 * Prevents NaN/Inf propagation and softly limits peaks above 0.90 linear
 * so the output stream never clips past [-1.0f, 1.0f].
 */
inline float softLimitAndClamp (float sample, bool& outClipped) noexcept
{
    if (! std::isfinite (sample))
    {
        outClipped = true;
        return 0.0f;
    }

    const float absSample = std::abs (sample);
    if (absSample >= 0.995f)
        outClipped = true;

    constexpr float kThreshold = 0.90f;
    constexpr float kHeadroom  = 0.095f;

    if (absSample <= kThreshold)
        return sample;

    const float limited = kThreshold + kHeadroom * std::tanh ((absSample - kThreshold) / kHeadroom);
    const float signedLimited = (sample >= 0.0f) ? limited : -limited;
    return std::clamp (signedLimited, -1.0f, 1.0f);
}

/** Lock-free, allocation-free linear gain smoother for click-free mute and fader changes. */
class LinearGainSmoother
{
public:
    void prepare (double sampleRate, float rampTimeSeconds = 0.015f) noexcept
    {
        const double safeRate = (sampleRate > 0.0) ? sampleRate : 48000.0;
        const int samples = static_cast<int> (std::max (1.0, std::round (safeRate * static_cast<double> (rampTimeSeconds))));
        stepIncrement = 1.0f / static_cast<float> (samples);
    }

    void reset (float initialValue) noexcept
    {
        current = initialValue;
        target  = initialValue;
    }

    void setTarget (float newTarget) noexcept
    {
        target = newTarget;
    }

    float getNextValue() noexcept
    {
        const float diff = target - current;
        if (std::abs (diff) <= stepIncrement)
        {
            current = target;
            return current;
        }

        current += (diff > 0.0f) ? stepIncrement : -stepIncrement;
        return current;
    }

    bool isSmoothing() const noexcept
    {
        return current != target;
    }

    float getCurrentValue() const noexcept
    {
        return current;
    }

private:
    float current       = 0.0f;
    float target        = 0.0f;
    float stepIncrement = 1.0f / 720.0f;
};

/**
 * Lock-free, allocation-free circular delay line for dry-path latency compensation.
 * Memory is allocated only in prepare().
 */
class FixedDelayLine
{
public:
    void prepare (int maxDelaySamples)
    {
        const int safeMax = std::max (1, maxDelaySamples);
        bufferSize = safeMax + 1;
        buffer.assign (static_cast<size_t> (bufferSize), 0.0f);
        delaySamples = std::clamp (delaySamples, 0, safeMax);
        reset();
    }

    void reset() noexcept
    {
        std::fill (buffer.begin(), buffer.end(), 0.0f);
        writeIndex = 0;
    }

    void setDelaySamples (int newDelaySamples) noexcept
    {
        const int maxAllowed = std::max (0, bufferSize - 1);
        delaySamples = std::clamp (newDelaySamples, 0, maxAllowed);
    }

    int getDelaySamples() const noexcept
    {
        return delaySamples;
    }

    float processSample (float inputSample) noexcept
    {
        if (buffer.empty())
            return inputSample;

        buffer[static_cast<size_t> (writeIndex)] = inputSample;

        int readIndex = writeIndex - delaySamples;
        if (readIndex < 0)
            readIndex += bufferSize;

        const float out = buffer[static_cast<size_t> (readIndex)];

        writeIndex = (writeIndex + 1 < bufferSize) ? (writeIndex + 1) : 0;
        return out;
    }

private:
    std::vector<float> buffer;
    int bufferSize   = 0;
    int writeIndex   = 0;
    int delaySamples = 0;
};

/**
 * Preallocated delay line that changes delay using a raised-cosine crossfade
 * between fixed taps. New targets arriving during a transition are coalesced
 * and applied after the current transition, so neither tap jumps mid-fade.
 */
class CrossfadedDelayLine
{
public:
    void prepare (int maxDelaySamples)
    {
        buffer.assign (static_cast<size_t> (std::max (2, maxDelaySamples + 2)), 0.0f);
        reset (0.0f);
    }

    void reset (float initialDelaySamples = 0.0f) noexcept
    {
        std::fill (buffer.begin(), buffer.end(), 0.0f);
        writeIndex = 0;
        currentDelay = clampDelay (initialDelaySamples);
        transitionFromDelay = currentDelay;
        transitionToDelay = currentDelay;
        pendingDelay = currentDelay;
        transitionPosition = 0;
        transitionLength = 0;
        hasPendingDelay = false;
        transitioning = false;
    }

    float processSample (float inputSample, float requestedDelaySamples) noexcept
    {
        if (buffer.empty())
            return inputSample;

        buffer[static_cast<size_t> (writeIndex)] = std::isfinite (inputSample) ? inputSample : 0.0f;
        const float requestedDelay = clampDelay (requestedDelaySamples);

        if (! transitioning)
        {
            if (std::abs (requestedDelay - currentDelay) >= 0.5f)
                beginTransition (requestedDelay);
        }
        else if (std::abs (requestedDelay - transitionToDelay) >= 0.5f)
        {
            pendingDelay = requestedDelay;
            hasPendingDelay = true;
        }
        else
        {
            hasPendingDelay = false;
        }

        float output = readAtDelay (currentDelay);
        if (transitioning)
        {
            const float progress = static_cast<float> (transitionPosition)
                                 / static_cast<float> (transitionLength);
            const float fade = 0.5f - 0.5f * std::cos (3.14159265358979323846f * progress);
            output = (1.0f - fade) * readAtDelay (transitionFromDelay)
                   + fade * readAtDelay (transitionToDelay);

            ++transitionPosition;
            if (transitionPosition >= transitionLength)
            {
                currentDelay = transitionToDelay;
                transitioning = false;

                if (hasPendingDelay && std::abs (pendingDelay - currentDelay) >= 0.5f)
                {
                    beginTransition (pendingDelay);
                }
                hasPendingDelay = false;
            }
        }

        writeIndex = (writeIndex + 1 < static_cast<int> (buffer.size())) ? writeIndex + 1 : 0;
        return output;
    }

    float getCurrentDelaySamples() const noexcept
    {
        if (! transitioning)
            return currentDelay;

        const float progress = static_cast<float> (transitionPosition)
                             / static_cast<float> (transitionLength);
        const float fade = 0.5f - 0.5f * std::cos (3.14159265358979323846f * progress);
        return transitionFromDelay + fade * (transitionToDelay - transitionFromDelay);
    }

    bool isTransitioning() const noexcept
    {
        return transitioning || hasPendingDelay;
    }

private:
    float clampDelay (float delaySamples) const noexcept
    {
        const float maxDelay = static_cast<float> (std::max (0, static_cast<int> (buffer.size()) - 2));
        return std::clamp (std::isfinite (delaySamples) ? delaySamples : 0.0f, 0.0f, maxDelay);
    }

    float readAtDelay (float delaySamples) const noexcept
    {
        const int bufferSize = static_cast<int> (buffer.size());
        float readPosition = static_cast<float> (writeIndex) - delaySamples;
        while (readPosition < 0.0f)
            readPosition += static_cast<float> (bufferSize);
        while (readPosition >= static_cast<float> (bufferSize))
            readPosition -= static_cast<float> (bufferSize);

        const int index0 = static_cast<int> (readPosition);
        const int index1 = (index0 + 1 < bufferSize) ? index0 + 1 : 0;
        const float fraction = readPosition - static_cast<float> (index0);
        const float a = buffer[static_cast<size_t> (index0)];
        const float b = buffer[static_cast<size_t> (index1)];
        return a + fraction * (b - a);
    }

    void beginTransition (float newDelay) noexcept
    {
        transitionFromDelay = currentDelay;
        transitionToDelay = newDelay;
        transitionPosition = 0;

        const float delta = std::abs (transitionToDelay - transitionFromDelay);
        transitionLength = std::clamp (static_cast<int> (std::ceil (delta * 2.0f)), 256, 4096);
        transitioning = true;
    }

    std::vector<float> buffer;
    int writeIndex = 0;
    float currentDelay = 0.0f;
    float transitionFromDelay = 0.0f;
    float transitionToDelay = 0.0f;
    float pendingDelay = 0.0f;
    int transitionPosition = 0;
    int transitionLength = 0;
    bool hasPendingDelay = false;
    bool transitioning = false;
};

} // namespace harmonizer::dsp
