#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace harmonizer::dsp
{

/** Maximum number of independent harmony voices supported by the harmonizer stage. */
inline constexpr int kMaxHarmonyVoices = 3;

/** Safe pitch-ratio clamp bounds for RubberBandLiveShifter (two octaves down to two octaves up). */
inline constexpr double kMinHarmonyPitchRatio = 0.25;
inline constexpr double kMaxHarmonyPitchRatio = 4.0;
inline constexpr double kMinHarmonySemitones  = -24.0;
inline constexpr double kMaxHarmonySemitones  = 24.0;

/** Converts a semitone shift S into a linear pitch ratio 2^(S/12). */
inline double semitonesToPitchRatio (double semitones) noexcept
{
    return std::pow (2.0, semitones / 12.0);
}

/** Converts a MIDI note number (0..127) to frequency in Hz (A4 = 440 Hz). */
inline float midiNoteToHz (int midiNote) noexcept
{
    if (midiNote < 0 || midiNote > 127)
        return 0.0f;

    return 440.0f * std::pow (2.0f, (static_cast<float> (midiNote) - 69.0f) / 12.0f);
}

/** Output from a monophonic vocal pitch detector (YIN / MPM). */
struct PitchDetectionResult
{
    float frequencyHz    = 0.0f;
    float midiNoteFloat  = -1.0f;
    int   midiNoteNumber = -1;
    float confidence     = 0.0f;
    bool  voiced         = false;
};

enum class HarmonyVoiceStatus : std::uint8_t
{
    Off = 0,
    Active,
    Releasing
};

/** Thread-safe UI telemetry snapshot for one harmony voice slot. */
struct HarmonyVoiceTelemetry
{
    HarmonyVoiceStatus status        = HarmonyVoiceStatus::Off;
    int                midiNote      = -1;
    std::uint8_t       velocity      = 0;
    float              targetPitchHz = 0.0f;
    float              intervalSemis = 0.0f;
    float              pitchRatio    = 1.0f;
    float              currentGain   = 0.0f;
};

/** Thread-safe UI telemetry snapshot for the 3-voice MIDI harmony engine. */
struct HarmonyEngineTelemetry
{
    bool  enabled           = false;
    bool  ready             = false;
    bool  formantsPreserved = true;
    int   maxVoices         = kMaxHarmonyVoices;
    int   activeVoiceCount  = 0;
    int   dryDelaySamples   = 0;
    float detectedVocalHz   = 0.0f;
    float detectedMidiFloat = -1.0f;
    bool  vocalVoiced       = false;
    std::array<HarmonyVoiceTelemetry, kMaxHarmonyVoices> voices {};
};

} // namespace harmonizer::dsp
