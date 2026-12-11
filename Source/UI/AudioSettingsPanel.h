#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Audio/AudioEngine.h"
#include "UI/SectionCard.h"

namespace harmonizer::ui
{

class AudioSettingsPanel final : public SectionCard,
                                 private juce::ChangeListener
{
public:
    explicit AudioSettingsPanel (audio::AudioEngine& engine);
    ~AudioSettingsPanel() override;

    void resized() override;
    void refreshFromEngine();

private:
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void rebuildDriverCombo();
    void rebuildDeviceCombos();
    void rebuildChannelCombo();
    void rebuildSampleRateCombo();
    void rebuildBufferSizeCombo();
    void updateStatusMessage (const juce::String& errorText);

    audio::AudioEngine& audioEngine;
    bool isRefreshing = false;

    juce::Label driverLabel      { {}, "Driver" };
    juce::Label outputLabel      { {}, "Output Device" };
    juce::Label inputLabel       { {}, "Input Device" };
    juce::Label micChannelLabel  { {}, "Mic Input" };
    juce::Label sampleRateLabel  { {}, "Sample Rate" };
    juce::Label bufferSizeLabel  { {}, "Buffer Size" };

    juce::ComboBox driverCombo;
    juce::ComboBox outputDeviceCombo;
    juce::ComboBox inputDeviceCombo;
    juce::ComboBox micChannelCombo;
    juce::ComboBox sampleRateCombo;
    juce::ComboBox bufferSizeCombo;

    juce::TextButton rescanButton     { "Rescan" };
    juce::TextButton asioPanelButton  { "ASIO Panel" };
    juce::Label errorLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioSettingsPanel)
};

} // namespace harmonizer::ui
