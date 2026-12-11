#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Audio/AudioEngine.h"
#include "UI/SectionCard.h"

namespace harmonizer::ui
{

class MonitoringControlsPanel final : public SectionCard,
                                      private juce::ChangeListener
{
public:
    explicit MonitoringControlsPanel (audio::AudioEngine& engine);
    ~MonitoringControlsPanel() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void refreshFromEngine();

private:
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void updateVolumeLabel();
    void updateMonitoringButtonStyle();

    audio::AudioEngine& audioEngine;

    juce::TextButton monitoringButton;
    juce::Label volumeTitleLabel { {}, "Output Volume" };
    juce::Slider volumeSlider;
    juce::Label volumeValueLabel;
    juce::Label routingInfoLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MonitoringControlsPanel)
};

} // namespace harmonizer::ui
