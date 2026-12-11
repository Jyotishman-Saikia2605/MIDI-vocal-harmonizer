#include "UI/StatusBarComponent.h"
#include "UI/Theme.h"
#include <cmath>

namespace harmonizer::ui
{

void StatusBarComponent::updateStatus (const audio::AudioEngine& audioEngine,
                                       const midi::MidiEngine& midiEngine)
{
    const auto nextAudioStatus = audioEngine.getStatus();
    const double sr = audioEngine.getCurrentSampleRate();
    const int bs    = audioEngine.getCurrentBufferSize();
    const double latMs = audioEngine.getRoundTripLatencyMs();

    juce::String nextFormat;
    if (nextAudioStatus == audio::AudioEngineStatus::Running && sr > 0.0)
    {
        nextFormat = audioEngine.getCurrentDriverType() + "  |  "
                     + juce::String (sr / 1000.0, 1) + " kHz  |  "
                     + juce::String (bs) + " smp  |  "
                     + juce::String (latMs, 1) + " ms";
    }
    else
    {
        nextFormat = "Audio Stream Inactive";
    }

    const double cpuPct = audioEngine.getCpuUsagePercent();
    const int xruns = audioEngine.getXRunCount();
    const auto nextPerf = "CPU " + juce::String (cpuPct, 1) + "%  |  XRuns "
                          + (xruns >= 0 ? juce::String (xruns) : juce::String ("--"));

    const bool nextMidiConn = midiEngine.isDeviceConnected();
    const auto nextMidiText = nextMidiConn
                                  ? ("MIDI: " + midiEngine.getSelectedDeviceName())
                                  : "MIDI: Disconnected";

    const auto nextErr = audioEngine.getLastErrorMessage();

    if (nextAudioStatus != audioStatus
        || nextFormat != audioFormatText
        || nextPerf != perfText
        || nextMidiConn != midiConnected
        || nextMidiText != midiText
        || nextErr != audioErrorText)
    {
        audioStatus     = nextAudioStatus;
        audioFormatText = nextFormat;
        perfText        = nextPerf;
        midiConnected   = nextMidiConn;
        midiText        = nextMidiText;
        audioErrorText  = nextErr;
        repaint();
    }
}

void StatusBarComponent::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    g.setColour (theme::kCardHeaderBg);
    g.fillRoundedRectangle (bounds, static_cast<float> (theme::kCardCornerRadius));
    g.setColour (theme::kBorder);
    g.drawRoundedRectangle (bounds.reduced (0.5f), static_cast<float> (theme::kCardCornerRadius), 1.0f);

    auto area = getLocalBounds().reduced (14, 6);

    // Left: App branding
    auto leftArea = area.removeFromLeft (256);
    g.setColour (theme::kTextPrimary);
    g.setFont (theme::makeFont (16.0f, juce::Font::bold));
    g.drawText ("MIDI VOCAL HARMONIZER", leftArea.removeFromTop (22), juce::Justification::centredLeft, false);

    g.setColour (theme::kTextMuted);
    g.setFont (theme::makeFont (10.5f, juce::Font::bold));
    g.drawText ("SCARLETT 2i2 PASSTHROUGH & MIDI MONITOR", leftArea, juce::Justification::centredLeft, true);

    // Right: Status pills & telemetry
    juce::String audioBadgeText = "STOPPED";
    juce::Colour audioBadgeCol  = theme::kTextMuted;
    switch (audioStatus)
    {
        case audio::AudioEngineStatus::Running:
            audioBadgeText = "AUDIO ACTIVE";
            audioBadgeCol  = theme::kAccentGreen;
            break;
        case audio::AudioEngineStatus::Disconnected:
            audioBadgeText = "DISCONNECTED";
            audioBadgeCol  = theme::kAccentAmber;
            break;
        case audio::AudioEngineStatus::Error:
            audioBadgeText = "AUDIO ERROR";
            audioBadgeCol  = theme::kAccentRed;
            break;
        case audio::AudioEngineStatus::Stopped:
        default:
            break;
    }

    auto midiPillBounds = area.removeFromRight (184).withSizeKeepingCentre (184, 26).toFloat();
    drawStatusPill (g, midiPillBounds, midiText, midiConnected ? theme::kAccentCyan : theme::kTextMuted);

    area.removeFromRight (8);
    auto audioPillBounds = area.removeFromRight (124).withSizeKeepingCentre (124, 26).toFloat();
    drawStatusPill (g, audioPillBounds, audioBadgeText, audioBadgeCol);

    area.removeFromRight (12);
    auto telemetryArea = area;
    g.setColour (theme::kTextPrimary);
    g.setFont (theme::makeMonoFont (11.5f, juce::Font::bold));
    g.drawText (audioFormatText, telemetryArea.removeFromTop (19), juce::Justification::centredRight, true);

    const auto subText = (audioStatus == audio::AudioEngineStatus::Error && audioErrorText.isNotEmpty())
                             ? audioErrorText
                             : perfText;
    g.setColour (audioStatus == audio::AudioEngineStatus::Error ? theme::kAccentRed : theme::kTextSecondary);
    g.setFont (theme::makeMonoFont (11.0f));
    g.drawText (subText, telemetryArea, juce::Justification::centredRight, true);
}

void StatusBarComponent::drawStatusPill (juce::Graphics& g,
                                         juce::Rectangle<float> bounds,
                                         const juce::String& text,
                                         juce::Colour dotColour)
{
    g.setColour (dotColour.withAlpha (0.12f));
    g.fillRoundedRectangle (bounds, 5.0f);
    g.setColour (dotColour.withAlpha (0.45f));
    g.drawRoundedRectangle (bounds, 5.0f, 1.0f);

    auto inner = bounds.reduced (10.0f, 0.0f);
    const auto dotBounds = juce::Rectangle<float> (inner.getX(), inner.getCentreY() - 4.0f, 8.0f, 8.0f);
    g.setColour (dotColour);
    g.fillEllipse (dotBounds);

    inner.removeFromLeft (14.0f);
    g.setColour (theme::kTextPrimary);
    g.setFont (theme::makeFont (11.5f, juce::Font::bold));
    g.drawText (text, inner, juce::Justification::centredLeft, true);
}

} // namespace harmonizer::ui
