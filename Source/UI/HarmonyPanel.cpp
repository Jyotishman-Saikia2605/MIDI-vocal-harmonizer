#include "UI/HarmonyPanel.h"
#include "UI/Theme.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>

namespace harmonizer::ui
{

HarmonyPanel::HarmonyPanel (audio::AudioEngine& engine)
    : SectionCard ("MIDI Harmony Engine (3 Voices)"),
      audioEngine (engine)
{
    enableButton.setClickingTogglesState (true);
    enableButton.setToggleState (audioEngine.isHarmonyEnabled(), juce::dontSendNotification);
    enableButton.onClick = [this]
    {
        audioEngine.setHarmonyEnabled (enableButton.getToggleState());
        updateGlobalButtonStyles();
    };
    addAndMakeVisible (enableButton);

    formantButton.setClickingTogglesState (true);
    formantButton.setToggleState (audioEngine.isHarmonyFormantPreserved(), juce::dontSendNotification);
    formantButton.onClick = [this]
    {
        audioEngine.setHarmonyFormantPreservation (formantButton.getToggleState());
        updateGlobalButtonStyles();
    };
    addAndMakeVisible (formantButton);

    maxVoicesLabel.setFont (theme::makeFont (11.5f));
    maxVoicesLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
    addAndMakeVisible (maxVoicesLabel);

    maxVoicesCombo.addItem ("1 Voice", 1);
    maxVoicesCombo.addItem ("2 Voices", 2);
    maxVoicesCombo.addItem ("3 Voices", 3);
    maxVoicesCombo.setSelectedId (audioEngine.getHarmonyMaxVoices(), juce::dontSendNotification);
    maxVoicesCombo.onChange = [this]
    {
        const int id = maxVoicesCombo.getSelectedId();
        if (id >= 1 && id <= dsp::kMaxHarmonyVoices)
            audioEngine.setHarmonyMaxVoices (id);
    };
    addAndMakeVisible (maxVoicesCombo);

    globalVolLabel.setFont (theme::makeFont (11.5f));
    globalVolLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
    addAndMakeVisible (globalVolLabel);

    globalVolSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    globalVolSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    globalVolSlider.setRange (-60.0, 6.0, 0.1);
    globalVolSlider.setValue (audioEngine.getHarmonyGlobalVolumeDb(), juce::dontSendNotification);
    globalVolSlider.setDoubleClickReturnValue (true, -3.0);
    globalVolSlider.onValueChange = [this]
    {
        audioEngine.setHarmonyGlobalVolumeDb (static_cast<float> (globalVolSlider.getValue()));
        updateGlobalVolumeLabel();
    };
    addAndMakeVisible (globalVolSlider);

    globalVolValueLabel.setFont (theme::makeMonoFont (11.5f, juce::Font::bold));
    globalVolValueLabel.setColour (juce::Label::textColourId, theme::kTextPrimary);
    globalVolValueLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (globalVolValueLabel);

    for (int i = 0; i < dsp::kMaxHarmonyVoices; ++i)
    {
        auto& row = voiceRows[static_cast<size_t> (i)];
        row.volumeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        row.volumeSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        row.volumeSlider.setRange (-60.0, 6.0, 0.1);
        row.volumeSlider.setValue (audioEngine.getHarmonyVoiceVolumeDb (i), juce::dontSendNotification);
        row.volumeSlider.setDoubleClickReturnValue (true, 0.0);
        row.volumeSlider.onValueChange = [this, i]
        {
            audioEngine.setHarmonyVoiceVolumeDb (i, static_cast<float> (voiceRows[static_cast<size_t> (i)].volumeSlider.getValue()));
            updateVoiceVolumeLabel (i);
        };
        addAndMakeVisible (row.volumeSlider);

        row.volumeLabel.setFont (theme::makeMonoFont (10.5f));
        row.volumeLabel.setColour (juce::Label::textColourId, theme::kTextSecondary);
        row.volumeLabel.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (row.volumeLabel);

        updateVoiceVolumeLabel (i);
    }

    updateGlobalButtonStyles();
    updateGlobalVolumeLabel();
    setHeaderBadge ("BYPASSED", theme::kAccentAmber);
}

void HarmonyPanel::updateTelemetry (const dsp::HarmonyEngineTelemetry& newTelemetry)
{
    bool changed = (newTelemetry.enabled != telemetry.enabled)
                || (newTelemetry.ready != telemetry.ready)
                || (newTelemetry.maxVoices != telemetry.maxVoices)
                || (newTelemetry.activeVoiceCount != telemetry.activeVoiceCount)
                || (newTelemetry.dryDelaySamples != telemetry.dryDelaySamples)
                || (newTelemetry.vocalVoiced != telemetry.vocalVoiced)
                || (std::abs (newTelemetry.detectedVocalHz - telemetry.detectedVocalHz) >= 0.1f);

    if (! changed)
    {
        for (int i = 0; i < dsp::kMaxHarmonyVoices; ++i)
        {
            const auto& a = newTelemetry.voices[static_cast<size_t> (i)];
            const auto& b = telemetry.voices[static_cast<size_t> (i)];
            if (a.status != b.status
                || a.midiNote != b.midiNote
                || a.velocity != b.velocity
                || std::abs (a.intervalSemis - b.intervalSemis) >= 0.05f)
            {
                changed = true;
                break;
            }
        }
    }

    if (! changed)
        return;

    telemetry = newTelemetry;

    if (! telemetry.ready)
    {
        setHeaderBadge ("INACTIVE", theme::kTextMuted);
    }
    else if (telemetry.enabled)
    {
        const auto badgeText = juce::String (telemetry.activeVoiceCount) + "/"
                             + juce::String (telemetry.maxVoices) + " VOX ACTIVE";
        setHeaderBadge (badgeText, theme::kAccentCyan);
    }
    else
    {
        setHeaderBadge ("BYPASSED", theme::kAccentAmber);
    }

    repaint();
}

void HarmonyPanel::refreshControlsFromEngine()
{
    enableButton.setToggleState (audioEngine.isHarmonyEnabled(), juce::dontSendNotification);
    formantButton.setToggleState (audioEngine.isHarmonyFormantPreserved(), juce::dontSendNotification);
    maxVoicesCombo.setSelectedId (audioEngine.getHarmonyMaxVoices(), juce::dontSendNotification);
    globalVolSlider.setValue (audioEngine.getHarmonyGlobalVolumeDb(), juce::dontSendNotification);
    updateGlobalButtonStyles();
    updateGlobalVolumeLabel();
}

void HarmonyPanel::paint (juce::Graphics& g)
{
    SectionCard::paint (g);

    if (! tableHeaderBounds.isEmpty())
    {
        g.setColour (theme::kTextMuted);
        g.setFont (theme::makeFont (9.5f, juce::Font::bold));

        auto hdr = tableHeaderBounds;
        g.drawText ("VOICE",  hdr.removeFromLeft (44),  juce::Justification::centredLeft, false);
        g.drawText ("STATUS", hdr.removeFromLeft (74),  juce::Justification::centredLeft, false);
        g.drawText ("MIDI",   hdr.removeFromLeft (72),  juce::Justification::centredLeft, false);
        g.drawText ("VEL",    hdr.removeFromLeft (42),  juce::Justification::centredLeft, false);
        g.drawText ("TARGET", hdr.removeFromLeft (72),  juce::Justification::centredLeft, false);
        g.drawText ("VOCAL",  hdr.removeFromLeft (72),  juce::Justification::centredLeft, false);
        g.drawText ("INT",    hdr.removeFromLeft (64),  juce::Justification::centredLeft, false);
        g.drawText ("LEVEL",  hdr,                      juce::Justification::centredLeft, false);
    }

    for (int i = 0; i < dsp::kMaxHarmonyVoices; ++i)
    {
        const auto& ui  = voiceRows[static_cast<size_t> (i)];
        const auto& v   = telemetry.voices[static_cast<size_t> (i)];
        const auto& box = ui.rowBounds;
        if (box.isEmpty())
            continue;

        const bool voiceDisabledByMax = (i >= telemetry.maxVoices);

        g.setColour (voiceDisabledByMax ? theme::kWindowBg.withAlpha (0.45f) : theme::kControlBg.withAlpha (0.85f));
        g.fillRoundedRectangle (box.toFloat(), 5.0f);
        g.setColour (v.status == dsp::HarmonyVoiceStatus::Active ? theme::kAccentCyan.withAlpha (0.5f) : theme::kBorder);
        g.drawRoundedRectangle (box.toFloat(), 5.0f, 1.0f);

        auto row = box.reduced (8, 3);

        // Voice #
        auto voiceCol = row.removeFromLeft (36);
        g.setColour (voiceDisabledByMax ? theme::kTextMuted : theme::kTextPrimary);
        g.setFont (theme::makeMonoFont (11.5f, juce::Font::bold));
        g.drawText ("V" + juce::String (i + 1), voiceCol, juce::Justification::centredLeft, false);

        // Status pill
        auto statusCol = row.removeFromLeft (74).reduced (2, 4);
        juce::Colour statusColr = theme::kTextMuted;
        if (v.status == dsp::HarmonyVoiceStatus::Active)
            statusColr = theme::kAccentGreen;
        else if (v.status == dsp::HarmonyVoiceStatus::Releasing)
            statusColr = theme::kAccentAmber;

        g.setColour (statusColr.withAlpha (0.16f));
        g.fillRoundedRectangle (statusCol.toFloat(), 3.0f);
        g.setColour (statusColr);
        g.setFont (theme::makeFont (9.5f, juce::Font::bold));
        g.drawText (statusToText (v.status), statusCol, juce::Justification::centred, false);

        // MIDI note, velocity, target Hz, vocal Hz, interval
        const bool hasNote = (v.status != dsp::HarmonyVoiceStatus::Off && v.midiNote >= 0);
        g.setFont (theme::makeMonoFont (11.0f));

        auto midiCol = row.removeFromLeft (72);
        g.setColour (hasNote ? theme::kAccentBlue : theme::kTextMuted);
        g.drawText (hasNote ? (formatMidiNote (v.midiNote) + " (" + juce::String (v.midiNote) + ")") : "--",
                    midiCol, juce::Justification::centredLeft, true);

        auto velCol = row.removeFromLeft (42);
        g.setColour (hasNote ? theme::kTextPrimary : theme::kTextMuted);
        g.drawText (hasNote ? juce::String (static_cast<int> (v.velocity)) : "--",
                    velCol, juce::Justification::centredLeft, false);

        auto targetCol = row.removeFromLeft (72);
        g.setColour (hasNote ? theme::kTextPrimary : theme::kTextMuted);
        g.drawText (hasNote ? (juce::String (v.targetPitchHz, 1) + "Hz") : "---.-",
                    targetCol, juce::Justification::centredLeft, true);

        auto vocalCol = row.removeFromLeft (72);
        g.setColour (telemetry.vocalVoiced ? theme::kAccentCyan : theme::kTextMuted);
        g.drawText (telemetry.vocalVoiced ? (juce::String (telemetry.detectedVocalHz, 1) + "Hz") : "---.-",
                    vocalCol, juce::Justification::centredLeft, true);

        auto intCol = row.removeFromLeft (64);
        if (hasNote && telemetry.vocalVoiced)
        {
            const auto sign = (v.intervalSemis > 0.05f) ? "+" : "";
            g.setColour (theme::kTextPrimary);
            g.drawText (sign + juce::String (v.intervalSemis, 1) + " st",
                        intCol, juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour (theme::kTextMuted);
            g.drawText ("--", intCol, juce::Justification::centredLeft, false);
        }
    }
}

void HarmonyPanel::resized()
{
    auto area = getContentBounds();

    // Row 1: Global Enable, Formant Preservation, Max Voices
    auto topRow = area.removeFromTop (26);
    enableButton.setBounds (topRow.removeFromLeft (156));
    topRow.removeFromLeft (8);
    formantButton.setBounds (topRow.removeFromLeft (148));
    topRow.removeFromLeft (12);
    maxVoicesLabel.setBounds (topRow.removeFromLeft (72));
    maxVoicesCombo.setBounds (topRow.removeFromLeft (92));

    area.removeFromTop (6);

    // Row 2: Global Harmony Volume
    auto volRow = area.removeFromTop (20);
    globalVolLabel.setBounds (volRow.removeFromLeft (84));
    globalVolValueLabel.setBounds (volRow.removeFromRight (64));
    volRow.removeFromRight (6);
    globalVolSlider.setBounds (volRow);

    area.removeFromTop (6);

    tableHeaderBounds = area.removeFromTop (13);
    area.removeFromTop (3);

    // 3 Voice Rows
    const int rowGap = 5;
    const int rowH   = juce::jlimit (26, 34, (area.getHeight() - rowGap * 2) / dsp::kMaxHarmonyVoices);

    for (int i = 0; i < dsp::kMaxHarmonyVoices; ++i)
    {
        auto& ui = voiceRows[static_cast<size_t> (i)];
        ui.rowBounds = area.removeFromTop (rowH);
        area.removeFromTop (rowGap);

        auto sliderArea = ui.rowBounds.reduced (8, 3);
        sliderArea.removeFromLeft (432);
        ui.volumeLabel.setBounds (sliderArea.removeFromRight (46));
        sliderArea.removeFromRight (4);
        ui.volumeSlider.setBounds (sliderArea);
    }
}

void HarmonyPanel::updateGlobalButtonStyles()
{
    const bool enabled = enableButton.getToggleState();
    if (enabled)
    {
        enableButton.setButtonText ("HARMONY: ACTIVE");
        enableButton.setColour (juce::TextButton::buttonOnColourId, theme::kAccentCyan.withAlpha (0.22f));
        enableButton.setColour (juce::TextButton::textColourOnId, theme::kAccentCyan);
    }
    else
    {
        enableButton.setButtonText ("HARMONY: BYPASSED");
        enableButton.setColour (juce::TextButton::buttonColourId, theme::kAccentAmber.withAlpha (0.14f));
        enableButton.setColour (juce::TextButton::textColourOffId, theme::kAccentAmber);
    }

    const bool formants = formantButton.getToggleState();
    formantButton.setButtonText (formants ? "Formants: Preserved" : "Formants: Shifted");
    if (formants)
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

void HarmonyPanel::updateGlobalVolumeLabel()
{
    const double db = globalVolSlider.getValue();
    if (db <= -59.95)
    {
        globalVolValueLabel.setText ("-inf dB", juce::dontSendNotification);
    }
    else
    {
        const auto sign = (db > 0.05) ? "+" : "";
        globalVolValueLabel.setText (sign + juce::String (db, 1) + " dB", juce::dontSendNotification);
    }
}

void HarmonyPanel::updateVoiceVolumeLabel (int index)
{
    auto& row = voiceRows[static_cast<size_t> (index)];
    const double db = row.volumeSlider.getValue();
    if (db <= -59.95)
    {
        row.volumeLabel.setText ("-inf", juce::dontSendNotification);
    }
    else
    {
        const auto sign = (db > 0.05) ? "+" : "";
        row.volumeLabel.setText (sign + juce::String (db, 1), juce::dontSendNotification);
    }
}

juce::String HarmonyPanel::formatMidiNote (int midiNote)
{
    if (midiNote < 0 || midiNote > 127)
        return "--";

    return juce::MidiMessage::getMidiNoteName (midiNote, true, true, 4);
}

juce::String HarmonyPanel::statusToText (dsp::HarmonyVoiceStatus status)
{
    switch (status)
    {
        case dsp::HarmonyVoiceStatus::Active:    return "ACTIVE";
        case dsp::HarmonyVoiceStatus::Releasing: return "RELEASING";
        case dsp::HarmonyVoiceStatus::Off:
        default:                                 return "OFF";
    }
}

} // namespace harmonizer::ui
