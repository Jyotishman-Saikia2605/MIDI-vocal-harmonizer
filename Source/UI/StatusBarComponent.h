#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Audio/AudioEngine.h"
#include "MIDI/MidiEngine.h"

namespace harmonizer::ui
{

class StatusBarComponent final : public juce::Component
{
public:
    StatusBarComponent() = default;
    ~StatusBarComponent() override = default;

    void updateStatus (const audio::AudioEngine& audioEngine,
                       const midi::MidiEngine& midiEngine);

    void paint (juce::Graphics& g) override;

private:
    static void drawStatusPill (juce::Graphics& g,
                                juce::Rectangle<float> bounds,
                                const juce::String& text,
                                juce::Colour dotColour);

    audio::AudioEngineStatus audioStatus = audio::AudioEngineStatus::Stopped;
    juce::String audioFormatText { "No Audio Device" };
    juce::String perfText        { "CPU 0.0%  |  XRuns 0" };
    juce::String midiText        { "MIDI: No Device" };
    juce::String audioErrorText;
    bool midiConnected = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StatusBarComponent)
};

} // namespace harmonizer::ui
