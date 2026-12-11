#include "UI/AudioSettingsPanel.h"
#include "UI/Theme.h"
#include <cmath>

namespace harmonizer::ui
{

AudioSettingsPanel::AudioSettingsPanel (audio::AudioEngine& engine)
    : SectionCard ("Audio Device Settings"),
      audioEngine (engine)
{
    audioEngine.addChangeListener (this);

    const auto configureLabel = [this] (juce::Label& label)
    {
        label.setColour (juce::Label::textColourId, theme::kTextSecondary);
        label.setFont (theme::makeFont (12.5f));
        label.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (label);
    };

    configureLabel (driverLabel);
    configureLabel (outputLabel);
    configureLabel (inputLabel);
    configureLabel (micChannelLabel);
    configureLabel (sampleRateLabel);
    configureLabel (bufferSizeLabel);

    addAndMakeVisible (driverCombo);
    addAndMakeVisible (outputDeviceCombo);
    addAndMakeVisible (inputDeviceCombo);
    addAndMakeVisible (micChannelCombo);
    addAndMakeVisible (sampleRateCombo);
    addAndMakeVisible (bufferSizeCombo);

    driverCombo.onChange = [this]
    {
        if (isRefreshing)
            return;

        const auto err = audioEngine.setDriverType (driverCombo.getText());
        updateStatusMessage (err);
    };

    outputDeviceCombo.onChange = [this]
    {
        if (isRefreshing)
            return;

        const auto outName = outputDeviceCombo.getSelectedId() > 0 ? outputDeviceCombo.getText() : juce::String();
        const auto inName  = audioEngine.currentDriverHasSeparateInputsAndOutputs()
                                 ? (inputDeviceCombo.getSelectedId() > 0 ? inputDeviceCombo.getText() : juce::String())
                                 : outName;

        const auto err = audioEngine.setAudioDevices (inName, outName);
        updateStatusMessage (err);
    };

    inputDeviceCombo.onChange = [this]
    {
        if (isRefreshing || ! audioEngine.currentDriverHasSeparateInputsAndOutputs())
            return;

        const auto outName = outputDeviceCombo.getSelectedId() > 0 ? outputDeviceCombo.getText() : juce::String();
        const auto inName  = inputDeviceCombo.getSelectedId() > 0 ? inputDeviceCombo.getText() : juce::String();

        const auto err = audioEngine.setAudioDevices (inName, outName);
        updateStatusMessage (err);
    };

    micChannelCombo.onChange = [this]
    {
        if (isRefreshing)
            return;

        const int selectedId = micChannelCombo.getSelectedId();
        if (selectedId > 0)
        {
            const auto err = audioEngine.setSelectedInputChannel (selectedId - 1);
            updateStatusMessage (err);
        }
    };

    sampleRateCombo.onChange = [this]
    {
        if (isRefreshing)
            return;

        const int selectedId = sampleRateCombo.getSelectedId();
        if (selectedId > 0)
        {
            const auto err = audioEngine.setSampleRate (static_cast<double> (selectedId));
            updateStatusMessage (err);
        }
    };

    bufferSizeCombo.onChange = [this]
    {
        if (isRefreshing)
            return;

        const int selectedId = bufferSizeCombo.getSelectedId();
        if (selectedId > 0)
        {
            const auto err = audioEngine.setBufferSize (selectedId);
            updateStatusMessage (err);
        }
    };

    rescanButton.onClick = [this]
    {
        audioEngine.rescanDevices();
        refreshFromEngine();
    };
    addAndMakeVisible (rescanButton);

    asioPanelButton.onClick = [this]
    {
        audioEngine.openAsioControlPanel();
        refreshFromEngine();
    };
    addAndMakeVisible (asioPanelButton);

    errorLabel.setFont (theme::makeFont (11.5f));
    errorLabel.setColour (juce::Label::textColourId, theme::kAccentAmber);
    errorLabel.setJustificationType (juce::Justification::topLeft);
    errorLabel.setMinimumHorizontalScale (0.85f);
    addAndMakeVisible (errorLabel);

    refreshFromEngine();
}

AudioSettingsPanel::~AudioSettingsPanel()
{
    audioEngine.removeChangeListener (this);
}

void AudioSettingsPanel::resized()
{
    auto area = getContentBounds();
    const int rowHeight = 26;
    const int rowGap = 8;
    const int labelWidth = 96;

    const auto layoutRow = [&] (juce::Label& label, juce::Component& control)
    {
        auto row = area.removeFromTop (rowHeight);
        label.setBounds (row.removeFromLeft (labelWidth));
        control.setBounds (row);
        area.removeFromTop (rowGap);
    };

    layoutRow (driverLabel, driverCombo);
    layoutRow (outputLabel, outputDeviceCombo);
    layoutRow (inputLabel, inputDeviceCombo);
    layoutRow (micChannelLabel, micChannelCombo);
    layoutRow (sampleRateLabel, sampleRateCombo);
    layoutRow (bufferSizeLabel, bufferSizeCombo);

    area.removeFromTop (2);
    auto buttonsRow = area.removeFromTop (28);
    const int halfWidth = (buttonsRow.getWidth() - 8) / 2;
    rescanButton.setBounds (buttonsRow.removeFromLeft (halfWidth));
    buttonsRow.removeFromLeft (8);
    asioPanelButton.setBounds (buttonsRow);

    if (area.getHeight() >= 18)
    {
        area.removeFromTop (6);
        errorLabel.setBounds (area.removeFromTop (34));
    }
}

void AudioSettingsPanel::refreshFromEngine()
{
    isRefreshing = true;

    rebuildDriverCombo();
    rebuildDeviceCombos();
    rebuildChannelCombo();
    rebuildSampleRateCombo();
    rebuildBufferSizeCombo();

    const bool hasAsioPanel = audioEngine.hasAsioControlPanel();
    asioPanelButton.setEnabled (hasAsioPanel);

    const auto status = audioEngine.getStatus();
    if (status == audio::AudioEngineStatus::Running)
    {
        setHeaderBadge (audioEngine.getCurrentDriverType().toUpperCase(), theme::kAccentGreen);
        updateStatusMessage ({});
    }
    else if (status == audio::AudioEngineStatus::Error)
    {
        setHeaderBadge ("ERROR", theme::kAccentRed);
        updateStatusMessage (audioEngine.getLastErrorMessage());
    }
    else if (status == audio::AudioEngineStatus::Disconnected)
    {
        setHeaderBadge ("DISCONNECTED", theme::kAccentAmber);
        updateStatusMessage ("Audio interface disconnected");
    }
    else
    {
        setHeaderBadge ("IDLE", theme::kTextMuted);
        updateStatusMessage (audioEngine.getLastErrorMessage());
    }

    isRefreshing = false;
}

void AudioSettingsPanel::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &audioEngine)
        refreshFromEngine();
}

void AudioSettingsPanel::rebuildDriverCombo()
{
    driverCombo.clear (juce::dontSendNotification);
    const auto drivers = audioEngine.getAvailableDriverTypes();
    const auto current = audioEngine.getCurrentDriverType();

    int id = 1;
    int selectedId = 0;
    for (const auto& driver : drivers)
    {
        driverCombo.addItem (driver, id);
        if (driver == current)
            selectedId = id;
        ++id;
    }

    if (selectedId > 0)
        driverCombo.setSelectedId (selectedId, juce::dontSendNotification);
}

void AudioSettingsPanel::rebuildDeviceCombos()
{
    const bool separateIo = audioEngine.currentDriverHasSeparateInputsAndOutputs();
    outputLabel.setText (separateIo ? "Output Device" : "Audio Device", juce::dontSendNotification);

    outputDeviceCombo.clear (juce::dontSendNotification);
    const auto outputDevices = audioEngine.getAvailableOutputDevices();
    const auto currentOut    = audioEngine.getCurrentOutputDeviceName();

    if (outputDevices.isEmpty())
    {
        outputDeviceCombo.addItem ("(No Output Devices)", -1);
        outputDeviceCombo.setSelectedId (-1, juce::dontSendNotification);
    }
    else
    {
        int id = 1;
        int selectedId = 0;
        for (const auto& name : outputDevices)
        {
            outputDeviceCombo.addItem (name, id);
            if (name == currentOut)
                selectedId = id;
            ++id;
        }
        if (selectedId > 0)
            outputDeviceCombo.setSelectedId (selectedId, juce::dontSendNotification);
    }

    inputDeviceCombo.clear (juce::dontSendNotification);
    if (! separateIo)
    {
        inputDeviceCombo.addItem (currentOut.isNotEmpty() ? ("Unified: " + currentOut) : "Unified I/O Device", 1);
        inputDeviceCombo.setSelectedId (1, juce::dontSendNotification);
        inputDeviceCombo.setEnabled (false);
    }
    else
    {
        inputDeviceCombo.setEnabled (true);
        const auto inputDevices = audioEngine.getAvailableInputDevices();
        const auto currentIn    = audioEngine.getCurrentInputDeviceName();

        if (inputDevices.isEmpty())
        {
            inputDeviceCombo.addItem ("(No Input Devices)", -1);
            inputDeviceCombo.setSelectedId (-1, juce::dontSendNotification);
        }
        else
        {
            int id = 1;
            int selectedId = 0;
            for (const auto& name : inputDevices)
            {
                inputDeviceCombo.addItem (name, id);
                if (name == currentIn)
                    selectedId = id;
                ++id;
            }
            if (selectedId > 0)
                inputDeviceCombo.setSelectedId (selectedId, juce::dontSendNotification);
        }
    }
}

void AudioSettingsPanel::rebuildChannelCombo()
{
    micChannelCombo.clear (juce::dontSendNotification);
    const auto channels = audioEngine.getAvailableInputChannels();
    const int selectedCh = audioEngine.getSelectedInputChannel();

    if (channels.isEmpty())
    {
        micChannelCombo.addItem ("(Unavailable)", -1);
        micChannelCombo.setSelectedId (-1, juce::dontSendNotification);
        micChannelCombo.setEnabled (false);
        return;
    }

    micChannelCombo.setEnabled (true);
    for (int i = 0; i < channels.size(); ++i)
    {
        const auto label = "Ch " + juce::String (i + 1) + ": " + channels[i];
        micChannelCombo.addItem (label, i + 1);
    }

    const int clampedId = juce::jlimit (1, channels.size(), selectedCh + 1);
    micChannelCombo.setSelectedId (clampedId, juce::dontSendNotification);
}

void AudioSettingsPanel::rebuildSampleRateCombo()
{
    sampleRateCombo.clear (juce::dontSendNotification);
    const auto rates = audioEngine.getAvailableSampleRates();
    const double currentRate = audioEngine.getCurrentSampleRate();

    if (rates.isEmpty())
    {
        sampleRateCombo.addItem ("48,000 Hz (Default)", 48000);
        sampleRateCombo.setSelectedId (48000, juce::dontSendNotification);
        sampleRateCombo.setEnabled (false);
        return;
    }

    sampleRateCombo.setEnabled (true);
    int selectedId = 0;
    for (double rate : rates)
    {
        const int intRate = static_cast<int> (std::lround (rate));
        if (intRate <= 0)
            continue;

        const auto label = juce::String (intRate) + " Hz"
                           + (intRate == 48000 ? " (Default)" : "");
        sampleRateCombo.addItem (label, intRate);

        if (std::abs (rate - currentRate) < 1.0)
            selectedId = intRate;
    }

    if (selectedId > 0)
        sampleRateCombo.setSelectedId (selectedId, juce::dontSendNotification);
}

void AudioSettingsPanel::rebuildBufferSizeCombo()
{
    bufferSizeCombo.clear (juce::dontSendNotification);
    const auto deviceSizes = audioEngine.getAvailableBufferSizes();
    const int currentSize  = audioEngine.getCurrentBufferSize();

    juce::Array<int> displaySizes;
    for (int sz : audio::AudioEngine::kConfigurableBufferSizes)
        displaySizes.add (sz);

    if (currentSize > 0 && ! displaySizes.contains (currentSize))
        displaySizes.add (currentSize);

    displaySizes.sort();

    if (audioEngine.getDeviceManager().getCurrentAudioDevice() == nullptr)
    {
        for (int sz : audio::AudioEngine::kConfigurableBufferSizes)
            bufferSizeCombo.addItem (juce::String (sz) + " samples", sz);

        bufferSizeCombo.setSelectedId (audio::AudioEngine::kDefaultBufferSize, juce::dontSendNotification);
        bufferSizeCombo.setEnabled (false);
        return;
    }

    bufferSizeCombo.setEnabled (true);
    int selectedId = 0;

    for (int sz : displaySizes)
    {
        const bool nativelyListed = deviceSizes.contains (sz);
        auto label = juce::String (sz) + " samples";
        if (! nativelyListed && sz != currentSize)
            label += " (Request)";

        bufferSizeCombo.addItem (label, sz);

        if (sz == currentSize)
            selectedId = sz;
    }

    if (selectedId > 0)
        bufferSizeCombo.setSelectedId (selectedId, juce::dontSendNotification);
}

void AudioSettingsPanel::updateStatusMessage (const juce::String& errorText)
{
    if (errorText.isNotEmpty())
    {
        errorLabel.setText (errorText, juce::dontSendNotification);
        errorLabel.setColour (juce::Label::textColourId, theme::kAccentRed);
    }
    else
    {
        errorLabel.setText ("", juce::dontSendNotification);
    }
}

} // namespace harmonizer::ui
