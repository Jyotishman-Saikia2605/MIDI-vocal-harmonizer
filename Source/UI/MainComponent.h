#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "Audio/AudioEngine.h"
#include "MIDI/MidiEngine.h"
#include "UI/AudioSettingsPanel.h"
#include "UI/HarmonizerLookAndFeel.h"
#include "UI/HarmonyPanel.h"
#include "UI/LevelMeterComponent.h"
#include "UI/MidiActivityComponent.h"
#include "UI/MidiSettingsPanel.h"
#include "UI/MonitoringControlsPanel.h"
#include "UI/PitchShifterPanel.h"
#include "UI/StatusBarComponent.h"
#include "UI/VocalPitchComponent.h"

namespace harmonizer::ui
{

class MainComponent final : public juce::Component,
                            private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;

    HarmonizerLookAndFeel lookAndFeel;

    audio::AudioEngine audioEngine;
    midi::MidiEngine midiEngine;

    StatusBarComponent statusBar;
    AudioSettingsPanel audioSettingsPanel;
    MidiSettingsPanel midiSettingsPanel;
    PitchShifterPanel pitchShifterPanel;
    MonitoringControlsPanel monitoringControlsPanel;
    VocalPitchComponent vocalPitchPanel;
    HarmonyPanel harmonyPanel;
    MidiActivityComponent midiActivityPanel;
    LevelMeterComponent inputMeterPanel;
    LevelMeterComponent outputMeterPanel;
    juce::TooltipWindow tooltipWindow { this, 500 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace harmonizer::ui
