#include "UI/MonitoringControlsPanel.h"
#include "UI/Theme.h"

namespace harmonizer::ui
{

MonitoringControlsPanel::MonitoringControlsPanel (audio::AudioEngine& engine)
    : SectionCard ("Monitoring"),
      audioEngine (engine)
{
    audioEngine.addChangeListener (this);

    monitoringButton.setClickingTogglesState (true);
    monitoringButton.setToggleState (audioEngine.isMonitoringEnabled(), juce::dontSendNotification);
    monitoringButton.onClick = [this]
    {
        audioEngine.setMonitoringEnabled (monitoringButton.getToggleState());
        updateMonitoringButtonStyle();
    };
    addAndMakeVisible (monitoringButton);

    volumeTitleLabel.setFont (theme::makeFont (12.5f));
    volumeTitleLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
    addAndMakeVisible (volumeTitleLabel);

    volumeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    volumeSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    volumeSlider.setRange (-60.0, 6.0, 0.1);
    volumeSlider.setValue (audioEngine.getMasterVolumeDb(), juce::dontSendNotification);
    volumeSlider.setDoubleClickReturnValue (true, 0.0);
    volumeSlider.onValueChange = [this]
    {
        audioEngine.setMasterVolumeDb (static_cast<float> (volumeSlider.getValue()));
        updateVolumeLabel();
    };
    addAndMakeVisible (volumeSlider);

    volumeValueLabel.setFont (theme::makeMonoFont (12.5f, juce::Font::bold));
    volumeValueLabel.setColour (juce::Label::textColourId, theme::kTextPrimary);
    volumeValueLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (volumeValueLabel);

    routingInfoLabel.setFont (theme::makeFont (11.5f));
    routingInfoLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
    routingInfoLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (routingInfoLabel);

    updateMonitoringButtonStyle();
    updateVolumeLabel();
    refreshFromEngine();
}

MonitoringControlsPanel::~MonitoringControlsPanel()
{
    audioEngine.removeChangeListener (this);
}

void MonitoringControlsPanel::paint (juce::Graphics& g)
{
    SectionCard::paint (g);

    auto area = getContentBounds();
    auto strip = area.removeFromBottom (24);

    g.setColour (theme::kControlBg.withAlpha (0.7f));
    g.fillRoundedRectangle (strip.toFloat(), 5.0f);
    g.setColour (theme::kBorder);
    g.drawRoundedRectangle (strip.toFloat(), 5.0f, 1.0f);
}

void MonitoringControlsPanel::resized()
{
    auto area = getContentBounds();

    auto topRow = area.removeFromTop (28);
    monitoringButton.setBounds (topRow.removeFromLeft (juce::jmin (195, topRow.getWidth())));

    area.removeFromTop (6);

    auto volHeader = area.removeFromTop (16);
    volumeValueLabel.setBounds (volHeader.removeFromRight (96));
    volumeTitleLabel.setBounds (volHeader);

    area.removeFromTop (2);
    volumeSlider.setBounds (area.removeFromTop (18));

    auto routingBounds = getContentBounds().removeFromBottom (24).reduced (8, 0);
    routingInfoLabel.setBounds (routingBounds);
}

void MonitoringControlsPanel::refreshFromEngine()
{
    const int ch = audioEngine.getSelectedInputChannel() + 1;
    const auto status = audioEngine.getStatus();
    const bool running = (status == audio::AudioEngineStatus::Running);

    const auto text = "Ch " + juce::String (ch) + " -> Dry + Harmony -> Out L/R";
    routingInfoLabel.setText (text, juce::dontSendNotification);
    routingInfoLabel.setColour (juce::Label::textColourId,
                                running ? theme::kTextSecondary : theme::kTextMuted);

    updateMonitoringButtonStyle();
}

void MonitoringControlsPanel::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &audioEngine)
        refreshFromEngine();
}

void MonitoringControlsPanel::updateVolumeLabel()
{
    const double db = volumeSlider.getValue();
    if (db <= -59.95)
    {
        volumeValueLabel.setText ("-inf dB (0%)", juce::dontSendNotification);
    }
    else
    {
        const int pct = static_cast<int> (std::lround (dsp::dbToLinear (static_cast<float> (db), -60.0f) * 100.0f));
        const auto sign = (db > 0.05) ? "+" : "";
        volumeValueLabel.setText (sign + juce::String (db, 1) + " dB (" + juce::String (pct) + "%)",
                                  juce::dontSendNotification);
    }
}

void MonitoringControlsPanel::updateMonitoringButtonStyle()
{
    const bool on = monitoringButton.getToggleState();

    if (on)
    {
        monitoringButton.setButtonText ("MONITORING: ON");
        monitoringButton.setColour (juce::TextButton::buttonOnColourId, theme::kAccentGreen.withAlpha (0.22f));
        monitoringButton.setColour (juce::TextButton::textColourOnId, theme::kAccentGreen);
        setHeaderBadge ("LIVE", theme::kAccentGreen);
    }
    else
    {
        monitoringButton.setButtonText ("MONITORING: MUTED");
        monitoringButton.setColour (juce::TextButton::buttonColourId, theme::kAccentAmber.withAlpha (0.14f));
        monitoringButton.setColour (juce::TextButton::textColourOffId, theme::kAccentAmber);
        setHeaderBadge ("MUTED", theme::kAccentAmber);
    }
}

} // namespace harmonizer::ui
