#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Audio/AudioEngine.h"
#include "DSP/HarmonyTypes.h"
#include "UI/SectionCard.h"
#include <array>

namespace harmonizer::ui
{

class HarmonyPanel final : public SectionCard
{
public:
    explicit HarmonyPanel (audio::AudioEngine& engine);
    ~HarmonyPanel() override = default;

    void updateTelemetry (const dsp::HarmonyEngineTelemetry& newTelemetry);
    void refreshControlsFromEngine();

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    struct VoiceRowUi
    {
        juce::Slider volumeSlider;
        juce::Label  volumeLabel;
        juce::Rectangle<int> rowBounds;
    };

    void updateGlobalButtonStyles();
    void updateGlobalVolumeLabel();
    void updateVoiceVolumeLabel (int index);

    static juce::String formatMidiNote (int midiNote);
    static juce::String statusToText (dsp::HarmonyVoiceStatus status);

    audio::AudioEngine& audioEngine;
    dsp::HarmonyEngineTelemetry telemetry {};

    juce::TextButton enableButton;
    juce::TextButton formantButton;
    juce::Label      maxVoicesLabel { {}, "Max Voices" };
    juce::ComboBox   maxVoicesCombo;
    juce::Label      globalVolLabel { {}, "Harmony Vol" };
    juce::Slider     globalVolSlider;
    juce::Label      globalVolValueLabel;

    std::array<VoiceRowUi, dsp::kMaxHarmonyVoices> voiceRows {};
    juce::Rectangle<int> tableHeaderBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HarmonyPanel)
};

} // namespace harmonizer::ui
