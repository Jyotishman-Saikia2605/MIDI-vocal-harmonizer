#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include "MIDI/MidiNoteState.h"
#include <memory>

namespace harmonizer::midi
{

/**
 * Manages Windows MIDI input device discovery, selection, hotplug recovery,
 * and real-time forwarding of Note On / Note Off messages into MidiNoteState.
 */
class MidiEngine final : public juce::ChangeBroadcaster,
                         private juce::MidiInputCallback,
                         private juce::AsyncUpdater
{
public:
    MidiEngine();
    ~MidiEngine() override;

    void initialise();
    void shutdown();

    void refreshDevices();
    bool selectDevice (const juce::String& deviceIdentifier);
    void disconnectDevice();

    juce::Array<juce::MidiDeviceInfo> getAvailableDevices() const;
    juce::String getSelectedDeviceIdentifier() const;
    juce::String getSelectedDeviceName() const;
    bool isDeviceConnected() const noexcept;
    juce::String getLastError() const;

    MidiNoteState& getNoteState() noexcept             { return noteState; }
    const MidiNoteState& getNoteState() const noexcept { return noteState; }

private:
    void handleIncomingMidiMessage (juce::MidiInput* source,
                                    const juce::MidiMessage& message) override;
    void handleAsyncUpdate() override;

    MidiNoteState noteState;
    juce::MidiDeviceListConnection deviceListConnection;

    juce::Array<juce::MidiDeviceInfo> availableDevices;
    std::unique_ptr<juce::MidiInput> activeInput;
    juce::String selectedIdentifier;
    juce::String selectedName;
    juce::String lastError;
    bool userExplicitlyDisconnected = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiEngine)
};

} // namespace harmonizer::midi
