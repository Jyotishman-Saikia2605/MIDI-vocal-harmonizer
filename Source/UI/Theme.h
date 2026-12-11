#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace harmonizer::ui::theme
{

inline const juce::Colour kWindowBg       { 0xff0d1017 };
inline const juce::Colour kCardBg         { 0xff151a24 };
inline const juce::Colour kCardHeaderBg   { 0xff19202c };
inline const juce::Colour kControlBg      { 0xff1d2432 };
inline const juce::Colour kControlHoverBg { 0xff242d3e };
inline const juce::Colour kBorder         { 0xff283142 };
inline const juce::Colour kBorderStrong   { 0xff36435a };

inline const juce::Colour kTextPrimary    { 0xffeef2f7 };
inline const juce::Colour kTextSecondary  { 0xff98a4b8 };
inline const juce::Colour kTextMuted      { 0xff677489 };

inline const juce::Colour kAccentCyan     { 0xff22d3ee };
inline const juce::Colour kAccentBlue     { 0xff38bdf8 };
inline const juce::Colour kAccentGreen    { 0xff22c55e };
inline const juce::Colour kAccentAmber    { 0xfff59e0b };
inline const juce::Colour kAccentRed      { 0xffef4444 };
inline const juce::Colour kAccentViolet   { 0xff818cf8 };

inline constexpr int kCardCornerRadius    = 8;
inline constexpr int kControlCornerRadius = 5;
inline constexpr int kHeaderHeight        = 32;
inline constexpr int kPanelPadding        = 12;

inline juce::Font makeFont (float height, int styleFlags = juce::Font::plain)
{
    return juce::Font (juce::FontOptions { height, styleFlags });
}

inline juce::Font makeMonoFont (float height, int styleFlags = juce::Font::plain)
{
    return juce::Font (juce::FontOptions { juce::Font::getDefaultMonospacedFontName(), height, styleFlags });
}

} // namespace harmonizer::ui::theme
