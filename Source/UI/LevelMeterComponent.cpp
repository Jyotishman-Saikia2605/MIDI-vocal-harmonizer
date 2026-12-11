#include "UI/LevelMeterComponent.h"
#include "DSP/AudioSafety.h"
#include "UI/Theme.h"
#include <algorithm>
#include <cmath>

namespace harmonizer::ui
{

namespace
{
constexpr float kFloorDb = -60.0f;
constexpr float kCeilingDb = 0.0f;
constexpr float kDecayDbPerFrame = 0.45f;
constexpr int   kPeakHoldFrames = 75;
} // namespace

LevelMeterComponent::LevelMeterComponent (juce::String title, Mode meterMode)
    : SectionCard (std::move (title)),
      mode (meterMode)
{
    setHeaderBadge (mode == Mode::MonoInput ? "1CH" : "2CH",
                    mode == Mode::MonoInput ? theme::kAccentCyan : theme::kAccentGreen);
    setTooltip ("Click to reset peak hold and clip indicator");
}

void LevelMeterComponent::updateMonoLevel (float peakLinear, float rmsLinear, bool clipped)
{
    updateChannel (channels[0], peakLinear, rmsLinear, clipped);
    setHeaderBadge (channels[0].clipped ? "CLIP" : "1CH",
                    channels[0].clipped ? theme::kAccentRed : theme::kAccentCyan);
    repaint();
}

void LevelMeterComponent::updateStereoLevels (float leftPeakLinear,
                                              float leftRmsLinear,
                                              float rightPeakLinear,
                                              float rightRmsLinear,
                                              bool clipped)
{
    updateChannel (channels[0], leftPeakLinear, leftRmsLinear, clipped);
    updateChannel (channels[1], rightPeakLinear, rightRmsLinear, clipped);

    const bool anyClip = channels[0].clipped || channels[1].clipped;
    setHeaderBadge (anyClip ? "CLIP" : "2CH",
                    anyClip ? theme::kAccentRed : theme::kAccentGreen);
    repaint();
}

void LevelMeterComponent::resetPeakAndClip()
{
    for (auto& ch : channels)
    {
        ch.peakHoldDb = kFloorDb;
        ch.holdFrames = 0;
        ch.clipped = false;
    }
    repaint();
}

void LevelMeterComponent::paint (juce::Graphics& g)
{
    SectionCard::paint (g);

    auto area = getContentBounds();
    const int numChannels = (mode == Mode::MonoInput) ? 1 : 2;

    // Reserve space on the left for dB scale ticks
    auto scaleArea = area.removeFromLeft (28);
    scaleArea.removeFromTop (20);    // Align with clip LED bottom
    scaleArea.removeFromBottom (36); // Align above numeric readout

    const std::array<float, 6> tickDbs { 0.0f, -6.0f, -12.0f, -24.0f, -40.0f, -60.0f };
    g.setFont (theme::makeMonoFont (9.5f));
    g.setColour (theme::kTextMuted);

    for (float db : tickDbs)
    {
        const float norm = dbToNormalized (db);
        const float y = static_cast<float> (scaleArea.getBottom()) - norm * static_cast<float> (scaleArea.getHeight());
        g.drawText (juce::String (static_cast<int> (db)),
                    scaleArea.getX(),
                    static_cast<int> (y) - 6,
                    scaleArea.getWidth() - 4,
                    12,
                    juce::Justification::centredRight,
                    false);
    }

    if (numChannels == 1)
    {
        const int colWidth = juce::jmin (44, area.getWidth());
        auto col = area.withSizeKeepingCentre (colWidth, area.getHeight());
        drawMeterColumn (g, col.toFloat(), channels[0], "IN 1");
    }
    else
    {
        const int gap = 10;
        const int colWidth = juce::jmin (38, (area.getWidth() - gap) / 2);
        const int totalW = colWidth * 2 + gap;
        auto colsArea = area.withSizeKeepingCentre (totalW, area.getHeight());

        auto leftCol  = colsArea.removeFromLeft (colWidth);
        colsArea.removeFromLeft (gap);
        auto rightCol = colsArea;

        drawMeterColumn (g, leftCol.toFloat(), channels[0], "OUT L");
        drawMeterColumn (g, rightCol.toFloat(), channels[1], "OUT R");
    }
}

void LevelMeterComponent::mouseDown (const juce::MouseEvent& event)
{
    juce::ignoreUnused (event);
    resetPeakAndClip();
}

void LevelMeterComponent::updateChannel (ChannelState& ch, float peakLinear, float rmsLinear, bool clipped)
{
    const float incomingPeakDb = dsp::linearToDb (peakLinear, kFloorDb);
    const float incomingRmsDb  = dsp::linearToDb (rmsLinear, kFloorDb);

    if (incomingPeakDb >= ch.displayDb)
        ch.displayDb = incomingPeakDb;
    else
        ch.displayDb = std::max (kFloorDb, ch.displayDb - kDecayDbPerFrame);

    if (incomingRmsDb >= ch.rmsDb)
        ch.rmsDb = incomingRmsDb;
    else
        ch.rmsDb = std::max (kFloorDb, ch.rmsDb - kDecayDbPerFrame * 0.85f);

    if (ch.displayDb >= ch.peakHoldDb)
    {
        ch.peakHoldDb = ch.displayDb;
        ch.holdFrames = kPeakHoldFrames;
    }
    else if (ch.holdFrames > 0)
    {
        --ch.holdFrames;
    }
    else
    {
        ch.peakHoldDb = std::max (kFloorDb, ch.peakHoldDb - kDecayDbPerFrame * 0.7f);
    }

    if (clipped)
        ch.clipped = true;
}

void LevelMeterComponent::drawMeterColumn (juce::Graphics& g,
                                           juce::Rectangle<float> columnBounds,
                                           const ChannelState& ch,
                                           const juce::String& channelLabel) const
{
    auto clipBox = columnBounds.removeFromTop (14.0f);
    columnBounds.removeFromTop (6.0f);

    auto readoutBox = columnBounds.removeFromBottom (18.0f);
    auto labelBox   = columnBounds.removeFromBottom (16.0f);
    columnBounds.removeFromBottom (2.0f);

    // Clip LED
    g.setColour (ch.clipped ? theme::kAccentRed : theme::kControlBg);
    g.fillRoundedRectangle (clipBox, 3.0f);
    g.setColour (ch.clipped ? theme::kAccentRed.brighter (0.3f) : theme::kBorderStrong);
    g.drawRoundedRectangle (clipBox, 3.0f, 1.0f);

    g.setColour (ch.clipped ? juce::Colours::white : theme::kTextMuted);
    g.setFont (theme::makeFont (9.0f, juce::Font::bold));
    g.drawText ("CLIP", clipBox, juce::Justification::centred, false);

    // Meter bar trough
    g.setColour (theme::kWindowBg);
    g.fillRoundedRectangle (columnBounds, 4.0f);
    g.setColour (theme::kBorderStrong);
    g.drawRoundedRectangle (columnBounds, 4.0f, 1.0f);

    const auto inner = columnBounds.reduced (2.0f);
    const float levelNorm = dbToNormalized (ch.displayDb);
    const float rmsNorm   = dbToNormalized (ch.rmsDb);
    const float peakNorm  = dbToNormalized (ch.peakHoldDb);

    if (levelNorm > 0.001f)
    {
        const float fillHeight = inner.getHeight() * levelNorm;
        const auto fillBounds = inner.withTop (inner.getBottom() - fillHeight);

        juce::ColourGradient grad (theme::kAccentGreen,
                                   inner.getX(),
                                   inner.getBottom(),
                                   theme::kAccentRed,
                                   inner.getX(),
                                   inner.getY(),
                                   false);
        grad.addColour (0.72, theme::kAccentGreen);
        grad.addColour (0.86, theme::kAccentAmber);
        grad.addColour (0.97, theme::kAccentRed);

        g.setGradientFill (grad);
        g.fillRoundedRectangle (fillBounds, 2.5f);
    }

    if (rmsNorm > 0.001f)
    {
        const float rmsY = inner.getBottom() - inner.getHeight() * rmsNorm;
        g.setColour (juce::Colours::white.withAlpha (0.28f));
        g.fillRect (inner.getX(), rmsY, inner.getWidth(), 1.5f);
    }

    if (peakNorm > 0.005f)
    {
        const float peakY = inner.getBottom() - inner.getHeight() * peakNorm;
        const auto peakColour = (ch.peakHoldDb >= -3.0f) ? theme::kAccentRed
                              : (ch.peakHoldDb >= -12.0f ? theme::kAccentAmber : theme::kTextPrimary);
        g.setColour (peakColour);
        g.fillRect (inner.getX(), peakY - 1.0f, inner.getWidth(), 2.0f);
    }

    g.setColour (theme::kTextSecondary);
    g.setFont (theme::makeFont (10.5f, juce::Font::bold));
    g.drawText (channelLabel, labelBox, juce::Justification::centred, false);

    const auto dbText = (ch.peakHoldDb <= kFloorDb + 0.1f)
                            ? juce::String ("-inf")
                            : juce::String (ch.peakHoldDb, 1);
    g.setColour (ch.clipped ? theme::kAccentRed : theme::kTextPrimary);
    g.setFont (theme::makeMonoFont (10.0f));
    g.drawText (dbText, readoutBox, juce::Justification::centred, false);
}

float LevelMeterComponent::dbToNormalized (float db) noexcept
{
    const float clamped = juce::jlimit (kFloorDb, kCeilingDb, db);
    return (clamped - kFloorDb) / (kCeilingDb - kFloorDb);
}

} // namespace harmonizer::ui
