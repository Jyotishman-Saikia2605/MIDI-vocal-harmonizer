#include "UI/VocalPitchComponent.h"
#include "UI/Theme.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>

namespace harmonizer::ui
{

VocalPitchComponent::VocalPitchComponent()
    : SectionCard ("Vocal Pitch Detection (YIN)")
{
    setHeaderBadge ("NO PITCH", theme::kTextMuted);
}

void VocalPitchComponent::updatePitch (const dsp::PitchDetectionResult& result)
{
    const bool stateChanged = (result.voiced != displayedPitch.voiced)
                           || (result.midiNoteNumber != displayedPitch.midiNoteNumber)
                           || (std::abs (result.frequencyHz - displayedPitch.frequencyHz) >= 0.1f)
                           || (std::abs (result.confidence - displayedPitch.confidence) >= 0.01f);

    if (! stateChanged)
        return;

    displayedPitch = result;
    setHeaderBadge (displayedPitch.voiced ? "VOICED" : "NO PITCH",
                    displayedPitch.voiced ? theme::kAccentGreen : theme::kTextMuted);
    repaint();
}

void VocalPitchComponent::paint (juce::Graphics& g)
{
    SectionCard::paint (g);

    auto area = getContentBounds();

    const int gap = 10;
    const int boxW = (area.getWidth() - gap * 2) / 3;

    auto noteBox = area.removeFromLeft (boxW);
    area.removeFromLeft (gap);
    auto freqBox = area.removeFromLeft (boxW);
    area.removeFromLeft (gap);
    auto confBox = area;

    const auto drawBoxChrome = [&g] (juce::Rectangle<int> box, const juce::String& label)
    {
        g.setColour (theme::kControlBg);
        g.fillRoundedRectangle (box.toFloat(), 5.0f);
        g.setColour (theme::kBorder);
        g.drawRoundedRectangle (box.toFloat(), 5.0f, 1.0f);

        auto titleRect = box.reduced (10, 5).removeFromTop (14);
        g.setColour (theme::kTextMuted);
        g.setFont (theme::makeFont (10.0f, juce::Font::bold));
        g.drawText (label, titleRect, juce::Justification::centredLeft, false);
    };

    drawBoxChrome (noteBox, "MIDI NOTE");
    drawBoxChrome (freqBox, "VOCAL FREQ");
    drawBoxChrome (confBox, "CONFIDENCE");

    auto noteVal = noteBox.reduced (10, 5);
    noteVal.removeFromTop (16);

    auto freqVal = freqBox.reduced (10, 5);
    freqVal.removeFromTop (16);

    auto confVal = confBox.reduced (10, 5);
    confVal.removeFromTop (16);

    if (displayedPitch.voiced && displayedPitch.midiNoteNumber >= 0)
    {
        g.setColour (theme::kAccentCyan);
        g.setFont (theme::makeMonoFont (14.5f, juce::Font::bold));
        g.drawText (formatNoteWithCents (displayedPitch), noteVal, juce::Justification::centredLeft, true);

        g.setColour (theme::kTextPrimary);
        g.setFont (theme::makeMonoFont (14.5f, juce::Font::bold));
        g.drawText (juce::String (displayedPitch.frequencyHz, 1) + " Hz",
                    freqVal,
                    juce::Justification::centredLeft,
                    true);
    }
    else
    {
        g.setColour (theme::kTextMuted);
        g.setFont (theme::makeMonoFont (13.0f, juce::Font::bold));
        g.drawText ("-- No Pitch", noteVal, juce::Justification::centredLeft, true);

        g.setFont (theme::makeMonoFont (13.0f));
        g.drawText ("---.- Hz", freqVal, juce::Justification::centredLeft, true);
    }

    const int confPct = static_cast<int> (std::lround (juce::jlimit (0.0f, 1.0f, displayedPitch.confidence) * 100.0f));
    auto pctRect = confVal.removeFromRight (44);

    const auto confColour = ! displayedPitch.voiced ? theme::kTextMuted
                          : (confPct >= 85 ? theme::kAccentGreen : theme::kAccentAmber);

    g.setColour (displayedPitch.voiced ? theme::kTextPrimary : theme::kTextMuted);
    g.setFont (theme::makeMonoFont (13.0f, juce::Font::bold));
    g.drawText (juce::String (confPct) + "%", pctRect, juce::Justification::centredRight, false);

    confVal.removeFromRight (6);
    auto barBounds = confVal.withSizeKeepingCentre (confVal.getWidth(), 8).toFloat();
    g.setColour (theme::kWindowBg);
    g.fillRoundedRectangle (barBounds, 4.0f);

    if (confPct > 0)
    {
        const float ratio = juce::jlimit (0.0f, 1.0f, displayedPitch.confidence);
        g.setColour (confColour);
        g.fillRoundedRectangle (barBounds.withWidth (barBounds.getWidth() * ratio), 4.0f);
    }
}

juce::String VocalPitchComponent::formatNoteWithCents (const dsp::PitchDetectionResult& result)
{
    if (result.midiNoteNumber < 0 || result.midiNoteNumber > 127)
        return "--";

    const auto name = juce::MidiMessage::getMidiNoteName (result.midiNoteNumber, true, true, 4);
    const int cents = static_cast<int> (std::lround ((result.midiNoteFloat - static_cast<float> (result.midiNoteNumber)) * 100.0f));
    const auto sign = (cents > 0) ? "+" : "";

    return name + " (#" + juce::String (result.midiNoteNumber) + ") " + sign + juce::String (cents) + "c";
}

} // namespace harmonizer::ui
