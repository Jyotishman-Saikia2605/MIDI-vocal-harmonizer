#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Audio/AudioEngine.h"
#include "UI/SectionCard.h"

namespace harmonizer::ui
{

class PitchShifterPanel final : public SectionCard,
                                private juce::ChangeListener
{
public:
    explicit PitchShifterPanel (audio::AudioEngine& engine);
    ~PitchShifterPanel() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void refreshFromEngine();
    void setHarmonyOverrideActive (bool harmonyActive);

private:
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void updateButtonStyles();
    void updateShiftReadout();

    audio::AudioEngine& audioEngine;
    bool harmonyOverride = false;

    juce::TextButton bypassButton;
    juce::TextButton formantButton;
    juce::Label semitoneTitleLabel { {}, "Semitone Shift" };
    juce::Label ratioValueLabel;
    juce::Slider semitoneSlider;
    juce::Label statusInfoLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PitchShifterPanel)
};

} // namespace harmonizer::ui
