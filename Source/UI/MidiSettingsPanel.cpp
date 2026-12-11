#include "UI/MidiSettingsPanel.h"
#include "UI/Theme.h"

namespace harmonizer::ui
{

MidiSettingsPanel::MidiSettingsPanel (midi::MidiEngine& engine)
    : SectionCard ("MIDI Device Settings"),
      midiEngine (engine)
{
    midiEngine.addChangeListener (this);

    midiInputLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
    midiInputLabel.setFont (theme::makeFont (12.5f));
    addAndMakeVisible (midiInputLabel);

    addAndMakeVisible (midiInputCombo);
    midiInputCombo.onChange = [this]
    {
        if (isRefreshing)
            return;

        const int id = midiInputCombo.getSelectedId();
        if (id == 1)
        {
            midiEngine.disconnectDevice();
        }
        else if (id >= 2)
        {
            const int index = id - 2;
            if (index >= 0 && index < listedDevices.size())
                midiEngine.selectDevice (listedDevices[index].identifier);
        }
    };

    refreshButton.onClick = [this]
    {
        midiEngine.refreshDevices();
        refreshFromEngine();
    };
    addAndMakeVisible (refreshButton);

    statusLabel.setFont (theme::makeFont (12.0f));
    statusLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
    addAndMakeVisible (statusLabel);

    refreshFromEngine();
}

MidiSettingsPanel::~MidiSettingsPanel()
{
    midiEngine.removeChangeListener (this);
}

void MidiSettingsPanel::resized()
{
    auto area = getContentBounds();
    auto row = area.removeFromTop (26);
    midiInputLabel.setBounds (row.removeFromLeft (96));
    refreshButton.setBounds (row.removeFromRight (72));
    row.removeFromRight (6);
    midiInputCombo.setBounds (row);

    area.removeFromTop (10);
    statusLabel.setBounds (area.removeFromTop (22));
}

void MidiSettingsPanel::refreshFromEngine()
{
    isRefreshing = true;

    listedDevices = midiEngine.getAvailableDevices();
    const auto selectedId = midiEngine.getSelectedDeviceIdentifier();

    midiInputCombo.clear (juce::dontSendNotification);
    midiInputCombo.addItem ("(None / Disconnected)", 1);

    int comboIdToSelect = 1;
    for (int i = 0; i < listedDevices.size(); ++i)
    {
        const int itemId = i + 2;
        midiInputCombo.addItem (listedDevices[i].name, itemId);
        if (listedDevices[i].identifier == selectedId)
            comboIdToSelect = itemId;
    }

    midiInputCombo.setSelectedId (comboIdToSelect, juce::dontSendNotification);

    if (midiEngine.isDeviceConnected())
    {
        setHeaderBadge ("CONNECTED", theme::kAccentCyan);
        statusLabel.setText ("Listening on: " + midiEngine.getSelectedDeviceName(), juce::dontSendNotification);
        statusLabel.setColour (juce::Label::textColourId, theme::kAccentCyan);
    }
    else if (midiEngine.getLastError().isNotEmpty())
    {
        setHeaderBadge ("ERROR", theme::kAccentRed);
        statusLabel.setText (midiEngine.getLastError(), juce::dontSendNotification);
        statusLabel.setColour (juce::Label::textColourId, theme::kAccentRed);
    }
    else if (listedDevices.isEmpty())
    {
        setHeaderBadge ("NO DEVICE", theme::kAccentAmber);
        statusLabel.setText ("No USB MIDI keyboards detected. Plug in a device and click Refresh.", juce::dontSendNotification);
        statusLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
    }
    else
    {
        setHeaderBadge ("DISABLED", theme::kTextMuted);
        statusLabel.setText ("Select a MIDI input device to monitor note events.", juce::dontSendNotification);
        statusLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
    }

    isRefreshing = false;
}

void MidiSettingsPanel::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &midiEngine)
        refreshFromEngine();
}

} // namespace harmonizer::ui
