#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "DSP/HarmonyTypes.h"
#include "UI/SectionCard.h"

namespace harmonizer::ui
{

class VocalPitchComponent final : public SectionCard
{
public:
    VocalPitchComponent();
    ~VocalPitchComponent() override = default;

    void updatePitch (const dsp::PitchDetectionResult& result);

    void paint (juce::Graphics& g) override;

private:
    static juce::String formatNoteWithCents (const dsp::PitchDetectionResult& result);

    dsp::PitchDetectionResult displayedPitch {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalPitchComponent)
};

} // namespace harmonizer::ui
