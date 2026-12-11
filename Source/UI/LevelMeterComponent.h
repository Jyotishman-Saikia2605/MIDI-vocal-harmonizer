#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "UI/SectionCard.h"
#include <array>

namespace harmonizer::ui
{

class LevelMeterComponent final : public SectionCard,
                                  public juce::SettableTooltipClient
{
public:
    enum class Mode
    {
        MonoInput,
        StereoOutput
    };

    LevelMeterComponent (juce::String title, Mode meterMode);
    ~LevelMeterComponent() override = default;

    void updateMonoLevel (float peakLinear, float rmsLinear, bool clipped);
    void updateStereoLevels (float leftPeakLinear,
                             float leftRmsLinear,
                             float rightPeakLinear,
                             float rightRmsLinear,
                             bool clipped);
    void resetPeakAndClip();

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& event) override;

private:
    struct ChannelState
    {
        float displayDb    = -60.0f;
        float rmsDb        = -60.0f;
        float peakHoldDb   = -60.0f;
        int   holdFrames   = 0;
        bool  clipped      = false;
    };

    void updateChannel (ChannelState& ch, float peakLinear, float rmsLinear, bool clipped);
    void drawMeterColumn (juce::Graphics& g,
                          juce::Rectangle<float> columnBounds,
                          const ChannelState& ch,
                          const juce::String& channelLabel) const;

    static float dbToNormalized (float db) noexcept;

    Mode mode;
    std::array<ChannelState, 2> channels {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LevelMeterComponent)
};

} // namespace harmonizer::ui
