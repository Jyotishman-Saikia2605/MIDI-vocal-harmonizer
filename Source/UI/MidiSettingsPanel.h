#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "MIDI/MidiEngine.h"
#include "UI/SectionCard.h"

namespace harmonizer::ui
{

class MidiSettingsPanel final : public SectionCard,
                                private juce::ChangeListener
{
public:
    explicit MidiSettingsPanel (midi::MidiEngine& engine);
    ~MidiSettingsPanel() override;

    void resized() override;
    void refreshFromEngine();

private:
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;

    midi::MidiEngine& midiEngine;
    bool isRefreshing = false;

    juce::Label midiInputLabel { {}, "MIDI Input" };
    juce::ComboBox midiInputCombo;
    juce::TextButton refreshButton { "Refresh" };
    juce::Label statusLabel;

    juce::Array<juce::MidiDeviceInfo> listedDevices;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiSettingsPanel)
};

} // namespace harmonizer::ui
