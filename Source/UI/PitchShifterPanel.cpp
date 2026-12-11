#include "UI/PitchShifterPanel.h"
#include "DSP/HarmonyTypes.h"
#include "UI/Theme.h"
#include <cmath>

namespace harmonizer::ui
{

PitchShifterPanel::PitchShifterPanel (audio::AudioEngine& engine)
    : SectionCard ("Diagnostic Pitch Shifter (Manual)"),
      audioEngine (engine)
{
    audioEngine.addChangeListener (this);

    bypassButton.setClickingTogglesState (true);
    bypassButton.setToggleState (! audioEngine.isPitchShifterBypassed(), juce::dontSendNotification);
    bypassButton.onClick = [this]
    {
        const bool enabled = bypassButton.getToggleState();
        audioEngine.setPitchShifterBypassed (! enabled);
        updateButtonStyles();
        refreshFromEngine();
    };
    addAndMakeVisible (bypassButton);

    formantButton.setClickingTogglesState (true);
    formantButton.setToggleState (audioEngine.isFormantPreserved(), juce::dontSendNotification);
    formantButton.onClick = [this]
    {
        audioEngine.setFormantPreservation (formantButton.getToggleState());
        updateButtonStyles();
    };
    addAndMakeVisible (formantButton);

    semitoneTitleLabel.setFont (theme::makeFont (12.5f));
    semitoneTitleLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
    addAndMakeVisible (semitoneTitleLabel);

    ratioValueLabel.setFont (theme::makeMonoFont (12.0f, juce::Font::bold));
    ratioValueLabel.setColour (juce::Label::textColourId, theme::kAccentCyan);
    ratioValueLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (ratioValueLabel);

    semitoneSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    semitoneSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    semitoneSlider.setRange (-12.0, 12.0, 1.0);
    semitoneSlider.setValue (static_cast<double> (audioEngine.getSemitoneShift()), juce::dontSendNotification);
    semitoneSlider.setDoubleClickReturnValue (true, 0.0);
    semitoneSlider.onValueChange = [this]
    {
        audioEngine.setSemitoneShift (static_cast<int> (std::lround (semitoneSlider.getValue())));
        updateShiftReadout();
    };
    addAndMakeVisible (semitoneSlider);

    statusInfoLabel.setFont (theme::makeMonoFont (11.0f));
    statusInfoLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
    statusInfoLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (statusInfoLabel);

    updateButtonStyles();
    updateShiftReadout();
    refreshFromEngine();
}

PitchShifterPanel::~PitchShifterPanel()
{
    audioEngine.removeChangeListener (this);
}

void PitchShifterPanel::paint (juce::Graphics& g)
{
    SectionCard::paint (g);

    auto area = getContentBounds();
    auto strip = area.removeFromBottom (24);

    g.setColour (theme::kControlBg.withAlpha (0.7f));
    g.fillRoundedRectangle (strip.toFloat(), 5.0f);
    g.setColour (theme::kBorder);
    g.drawRoundedRectangle (strip.toFloat(), 5.0f, 1.0f);
}

void PitchShifterPanel::resized()
{
    auto area = getContentBounds();

    auto topRow = area.removeFromTop (28);
    const int halfW = (topRow.getWidth() - 8) / 2;
    bypassButton.setBounds (topRow.removeFromLeft (halfW));
    topRow.removeFromLeft (8);
    formantButton.setBounds (topRow);

    area.removeFromTop (8);

    auto labelRow = area.removeFromTop (18);
    ratioValueLabel.setBounds (labelRow.removeFromRight (145));
    semitoneTitleLabel.setBounds (labelRow);

    area.removeFromTop (3);
    semitoneSlider.setBounds (area.removeFromTop (20));

    auto stripBounds = getContentBounds().removeFromBottom (24).reduced (8, 0);
    statusInfoLabel.setBounds (stripBounds);
}

void PitchShifterPanel::setHarmonyOverrideActive (bool harmonyActive)
{
    if (harmonyOverride == harmonyActive)
        return;

    harmonyOverride = harmonyActive;
    bypassButton.setEnabled (! harmonyOverride);
    formantButton.setEnabled (! harmonyOverride);
    semitoneSlider.setEnabled (! harmonyOverride);
    refreshFromEngine();
}

void PitchShifterPanel::refreshFromEngine()
{
    const bool ready = audioEngine.isPitchShifterReady();
    const bool enabled = ! audioEngine.isPitchShifterBypassed();

    if (harmonyOverride)
    {
        setHeaderBadge ("HARMONY ACTIVE", theme::kTextMuted);
        statusInfoLabel.setText ("Diagnostic shifter paused while MIDI Harmony runs", juce::dontSendNotification);
        statusInfoLabel.setColour (juce::Label::textColourId, theme::kTextMuted);
    }
    else if (! ready)
    {
        setHeaderBadge ("INACTIVE", theme::kTextMuted);
        statusInfoLabel.setText ("Audio stream inactive - shifter standing by", juce::dontSendNotification);
        statusInfoLabel.setColour (juce::Label::textColourId, theme::kTextMuted);
    }
    else
    {
        setHeaderBadge (enabled ? "ACTIVE" : "BYPASSED",
                        enabled ? theme::kAccentCyan : theme::kAccentAmber);

        const int bs = audioEngine.getShifterBlockSize();
        const double latencyMs = audioEngine.getShifterLatencyMs();
        const auto text = "RB Live: " + juce::String (bs) + " smp  |  Latency: "
                          + juce::String (latencyMs, 1) + " ms";
        statusInfoLabel.setText (text, juce::dontSendNotification);
        statusInfoLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
    }

    updateButtonStyles();
    updateShiftReadout();
}

void PitchShifterPanel::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &audioEngine)
        refreshFromEngine();
}

void PitchShifterPanel::updateButtonStyles()
{
    const bool enabled = bypassButton.getToggleState();
    if (enabled)
    {
        bypassButton.setButtonText ("SHIFTER: ACTIVE");
        bypassButton.setColour (juce::TextButton::buttonOnColourId, theme::kAccentCyan.withAlpha (0.22f));
        bypassButton.setColour (juce::TextButton::textColourOnId, theme::kAccentCyan);
    }
    else
    {
        bypassButton.setButtonText ("SHIFTER: BYPASSED");
        bypassButton.setColour (juce::TextButton::buttonColourId, theme::kAccentAmber.withAlpha (0.14f));
        bypassButton.setColour (juce::TextButton::textColourOffId, theme::kAccentAmber);
    }

    const bool formantOn = formantButton.getToggleState();
    formantButton.setButtonText (formantOn ? "Formants: Preserved" : "Formants: Shifted");
    if (formantOn)
    {
        formantButton.setColour (juce::TextButton::buttonOnColourId, theme::kAccentGreen.withAlpha (0.18f));
        formantButton.setColour (juce::TextButton::textColourOnId, theme::kAccentGreen);
    }
    else
    {
        formantButton.setColour (juce::TextButton::buttonColourId, theme::kControlBg);
        formantButton.setColour (juce::TextButton::textColourOffId, theme::kTextSecondary);
    }
}

void PitchShifterPanel::updateShiftReadout()
{
    const int st = static_cast<int> (std::lround (semitoneSlider.getValue()));
    const double ratio = dsp::semitonesToPitchRatio (static_cast<double> (st));
    const auto sign = (st > 0) ? "+" : "";
    ratioValueLabel.setText (sign + juce::String (st) + " st  (" + juce::String (ratio, 4) + "x)",
                             juce::dontSendNotification);
}

} // namespace harmonizer::ui
