#include "UI/HarmonizerLookAndFeel.h"
#include "UI/Theme.h"

namespace harmonizer::ui
{

HarmonizerLookAndFeel::HarmonizerLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, theme::kWindowBg);
    setColour (juce::Label::textColourId, theme::kTextPrimary);
    setColour (juce::ComboBox::backgroundColourId, theme::kControlBg);
    setColour (juce::ComboBox::textColourId, theme::kTextPrimary);
    setColour (juce::ComboBox::outlineColourId, theme::kBorderStrong);
    setColour (juce::ComboBox::arrowColourId, theme::kTextSecondary);
    setColour (juce::PopupMenu::backgroundColourId, theme::kCardBg);
    setColour (juce::PopupMenu::textColourId, theme::kTextPrimary);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, theme::kAccentCyan.withAlpha (0.20f));
    setColour (juce::PopupMenu::highlightedTextColourId, theme::kAccentCyan);
    setColour (juce::TextButton::buttonColourId, theme::kControlBg);
    setColour (juce::TextButton::buttonOnColourId, theme::kAccentCyan.withAlpha (0.25f));
    setColour (juce::TextButton::textColourOffId, theme::kTextPrimary);
    setColour (juce::TextButton::textColourOnId, theme::kAccentCyan);
    setColour (juce::Slider::thumbColourId, theme::kAccentCyan);
    setColour (juce::Slider::trackColourId, theme::kAccentCyan);
    setColour (juce::Slider::backgroundColourId, theme::kControlBg);
}

void HarmonizerLookAndFeel::drawComboBox (juce::Graphics& g,
                                          int width,
                                          int height,
                                          bool isButtonDown,
                                          int buttonX,
                                          int buttonY,
                                          int buttonW,
                                          int buttonH,
                                          juce::ComboBox& box)
{
    juce::ignoreUnused (isButtonDown);

    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));
    const float radius = static_cast<float> (theme::kControlCornerRadius);

    const bool enabled = box.isEnabled();
    g.setColour (enabled ? theme::kControlBg : theme::kControlBg.withAlpha (0.45f));
    g.fillRoundedRectangle (bounds, radius);

    g.setColour (box.hasKeyboardFocus (true) ? theme::kAccentCyan : theme::kBorderStrong);
    g.drawRoundedRectangle (bounds.reduced (0.5f), radius, 1.0f);

    const auto arrowZone = juce::Rectangle<float> (static_cast<float> (buttonX),
                                                   static_cast<float> (buttonY),
                                                   static_cast<float> (buttonW),
                                                   static_cast<float> (buttonH)).reduced (6.0f);

    juce::Path arrow;
    const float cx = arrowZone.getCentreX();
    const float cy = arrowZone.getCentreY();
    arrow.startNewSubPath (cx - 4.0f, cy - 2.0f);
    arrow.lineTo (cx, cy + 2.5f);
    arrow.lineTo (cx + 4.0f, cy - 2.0f);

    g.setColour (enabled ? theme::kTextSecondary : theme::kTextMuted);
    g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void HarmonizerLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));
    g.setColour (theme::kCardBg);
    g.fillRoundedRectangle (bounds, 4.0f);
    g.setColour (theme::kBorderStrong);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 4.0f, 1.0f);
}

void HarmonizerLookAndFeel::drawButtonBackground (juce::Graphics& g,
                                                  juce::Button& button,
                                                  const juce::Colour& backgroundColour,
                                                  bool shouldDrawButtonAsHighlighted,
                                                  bool shouldDrawButtonAsDown)
{
    const auto bounds = button.getLocalBounds().toFloat();
    const float radius = static_cast<float> (theme::kControlCornerRadius);

    auto base = button.getToggleState()
                    ? button.findColour (juce::TextButton::buttonOnColourId)
                    : backgroundColour;

    if (! button.isEnabled())
        base = base.withAlpha (0.4f);
    else if (shouldDrawButtonAsDown)
        base = base.brighter (0.18f);
    else if (shouldDrawButtonAsHighlighted)
        base = base.brighter (0.08f);

    g.setColour (base);
    g.fillRoundedRectangle (bounds, radius);

    const auto borderColour = button.getToggleState()
                                  ? theme::kAccentCyan.withAlpha (0.75f)
                                  : (shouldDrawButtonAsHighlighted ? theme::kBorderStrong.brighter (0.25f) : theme::kBorderStrong);
    g.setColour (button.isEnabled() ? borderColour : theme::kBorder.withAlpha (0.5f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), radius, 1.0f);
}

void HarmonizerLookAndFeel::drawLinearSlider (juce::Graphics& g,
                                              int x,
                                              int y,
                                              int width,
                                              int height,
                                              float sliderPos,
                                              float minSliderPos,
                                              float maxSliderPos,
                                              juce::Slider::SliderStyle style,
                                              juce::Slider& slider)
{
    juce::ignoreUnused (minSliderPos, maxSliderPos);

    if (style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
        return;
    }

    const float trackHeight = 6.0f;
    const float trackY = static_cast<float> (y) + (static_cast<float> (height) - trackHeight) * 0.5f;
    const auto trackBounds = juce::Rectangle<float> (static_cast<float> (x), trackY, static_cast<float> (width), trackHeight);

    g.setColour (theme::kControlBg);
    g.fillRoundedRectangle (trackBounds, trackHeight * 0.5f);
    g.setColour (theme::kBorderStrong);
    g.drawRoundedRectangle (trackBounds, trackHeight * 0.5f, 1.0f);

    const float clampedPos = juce::jlimit (trackBounds.getX(), trackBounds.getRight(), sliderPos);
    const auto filledBounds = trackBounds.withRight (clampedPos);
    g.setColour (slider.findColour (juce::Slider::trackColourId));
    g.fillRoundedRectangle (filledBounds, trackHeight * 0.5f);

    const float thumbW = 14.0f;
    const float thumbH = 18.0f;
    const auto thumbBounds = juce::Rectangle<float> (clampedPos - thumbW * 0.5f,
                                                   trackBounds.getCentreY() - thumbH * 0.5f,
                                                   thumbW,
                                                   thumbH);

    g.setColour (theme::kTextPrimary);
    g.fillRoundedRectangle (thumbBounds, 4.0f);
    g.setColour (theme::kWindowBg);
    g.drawRoundedRectangle (thumbBounds, 4.0f, 1.2f);
}

juce::Font HarmonizerLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    juce::ignoreUnused (box);
    return theme::makeFont (13.0f);
}

juce::Font HarmonizerLookAndFeel::getLabelFont (juce::Label& label)
{
    juce::ignoreUnused (label);
    return theme::makeFont (13.0f);
}

juce::Font HarmonizerLookAndFeel::getTextButtonFont (juce::TextButton& button, int buttonHeight)
{
    juce::ignoreUnused (button, buttonHeight);
    return theme::makeFont (12.5f, juce::Font::bold);
}

juce::Font HarmonizerLookAndFeel::getPopupMenuFont()
{
    return theme::makeFont (13.0f);
}

} // namespace harmonizer::ui
