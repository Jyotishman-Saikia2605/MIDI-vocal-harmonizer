#include "MIDI/MidiEngine.h"

namespace harmonizer::midi
{

MidiEngine::MidiEngine()
{
    deviceListConnection = juce::MidiDeviceListConnection::make ([this]
    {
        triggerAsyncUpdate();
    });
}

MidiEngine::~MidiEngine()
{
    cancelPendingUpdate();
    deviceListConnection.reset();
    shutdown();
}

void MidiEngine::initialise()
{
    availableDevices = juce::MidiInput::getAvailableDevices();

    if (! availableDevices.isEmpty())
        selectDevice (availableDevices.getFirst().identifier);
    else
        sendChangeMessage();
}

void MidiEngine::shutdown()
{
    activeInput.reset();
    noteState.clearAllNotes();
}

void MidiEngine::refreshDevices()
{
    availableDevices = juce::MidiInput::getAvailableDevices();

    if (activeInput != nullptr)
    {
        bool stillPresent = false;
        for (const auto& info : availableDevices)
        {
            if (info.identifier == selectedIdentifier)
            {
                stillPresent = true;
                selectedName = info.name;
                break;
            }
        }

        if (! stillPresent)
        {
            activeInput.reset();
            noteState.clearAllNotes();
            lastError = "MIDI device disconnected";
        }
    }
    else if (! userExplicitlyDisconnected && ! availableDevices.isEmpty())
    {
        if (selectedIdentifier.isNotEmpty())
        {
            for (const auto& info : availableDevices)
            {
                if (info.identifier == selectedIdentifier)
                {
                    selectDevice (info.identifier);
                    return;
                }
            }
        }
        else
        {
            selectDevice (availableDevices.getFirst().identifier);
            return;
        }
    }

    sendChangeMessage();
}

bool MidiEngine::selectDevice (const juce::String& deviceIdentifier)
{
    availableDevices = juce::MidiInput::getAvailableDevices();

    if (deviceIdentifier.isEmpty())
    {
        disconnectDevice();
        return true;
    }

    userExplicitlyDisconnected = false;
    activeInput.reset();
    noteState.clearAllNotes();
    lastError.clear();

    juce::MidiDeviceInfo matchedInfo;
    bool found = false;

    for (const auto& info : availableDevices)
    {
        if (info.identifier == deviceIdentifier)
        {
            matchedInfo = info;
            found = true;
            break;
        }
    }

    if (! found)
    {
        selectedIdentifier = deviceIdentifier;
        selectedName.clear();
        lastError = "Selected MIDI input device is not currently available";
        sendChangeMessage();
        return false;
    }

    auto opened = juce::MidiInput::openDevice (matchedInfo.identifier, this);
    if (opened == nullptr)
    {
        selectedIdentifier = matchedInfo.identifier;
        selectedName = matchedInfo.name;
        lastError = "Failed to open MIDI input device: " + matchedInfo.name;
        sendChangeMessage();
        return false;
    }

    activeInput = std::move (opened);
    selectedIdentifier = matchedInfo.identifier;
    selectedName = matchedInfo.name;
    activeInput->start();

    sendChangeMessage();
    return true;
}

void MidiEngine::disconnectDevice()
{
    userExplicitlyDisconnected = true;
    activeInput.reset();
    noteState.clearAllNotes();
    selectedIdentifier.clear();
    selectedName.clear();
    lastError.clear();
    sendChangeMessage();
}

juce::Array<juce::MidiDeviceInfo> MidiEngine::getAvailableDevices() const
{
    return availableDevices;
}

juce::String MidiEngine::getSelectedDeviceIdentifier() const
{
    return selectedIdentifier;
}

juce::String MidiEngine::getSelectedDeviceName() const
{
    return selectedName;
}

bool MidiEngine::isDeviceConnected() const noexcept
{
    return activeInput != nullptr;
}

juce::String MidiEngine::getLastError() const
{
    return lastError;
}

void MidiEngine::handleIncomingMidiMessage (juce::MidiInput* source,
                                            const juce::MidiMessage& message)
{
    juce::ignoreUnused (source);

    const auto channel   = static_cast<std::uint8_t> (juce::jlimit (1, 16, message.getChannel()));
    const auto timestamp = message.getTimeStamp();

    if (message.isNoteOn (false))
    {
        const auto note = static_cast<std::uint8_t> (juce::jlimit (0, 127, message.getNoteNumber()));
        const auto vel  = static_cast<std::uint8_t> (juce::jlimit (0, 127, static_cast<int> (message.getVelocity())));
        noteState.recordNoteOn (note, vel, channel, timestamp);
    }
    else if (message.isNoteOff (true))
    {
        const auto note = static_cast<std::uint8_t> (juce::jlimit (0, 127, message.getNoteNumber()));
        const auto vel  = static_cast<std::uint8_t> (juce::jlimit (0, 127, static_cast<int> (message.getVelocity())));
        noteState.recordNoteOff (note, vel, channel, timestamp);
    }
    else if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        noteState.recordAllNotesOff (channel, timestamp);
    }
}

void MidiEngine::handleAsyncUpdate()
{
    refreshDevices();
}

} // namespace harmonizer::midi
