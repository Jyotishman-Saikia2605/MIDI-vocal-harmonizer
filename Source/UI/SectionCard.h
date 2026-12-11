#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "UI/Theme.h"
#include <cmath>

namespace harmonizer::ui
{

/**
 * Shared studio card container that draws a dark rounded panel, hairline border,
 * header bar, and section title, and returns the remaining content area.
 */
class SectionCard : public juce::Component
{
public:
    explicit SectionCard (juce::String sectionTitle)
        : title (std::move (sectionTitle))
    {
    }

    void setSectionTitle (const juce::String& newTitle)
    {
        if (title != newTitle)
        {
            title = newTitle;
            repaint();
        }
    }

    void setHeaderBadge (const juce::String& badgeText, juce::Colour badgeColour)
    {
        if (badge != badgeText || badgeAccent != badgeColour)
        {
            badge = badgeText;
            badgeAccent = badgeColour;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        const float r = static_cast<float> (theme::kCardCornerRadius);

        g.setColour (theme::kCardBg);
        g.fillRoundedRectangle (bounds, r);

        // Header fill clipped to top rounded area
        {
            juce::Graphics::ScopedSaveState state (g);
            juce::Path cardPath;
            cardPath.addRoundedRectangle (bounds, r);
            g.reduceClipRegion (cardPath);

            auto headerBounds = bounds.withHeight (static_cast<float> (theme::kHeaderHeight));
            g.setColour (theme::kCardHeaderBg);
            g.fillRect (headerBounds);

            g.setColour (theme::kBorder);
            g.fillRect (headerBounds.getX(), headerBounds.getBottom() - 1.0f, headerBounds.getWidth(), 1.0f);
        }

        g.setColour (theme::kBorder);
        g.drawRoundedRectangle (bounds.reduced (0.5f), r, 1.0f);

        auto textArea = getLocalBounds().removeFromTop (theme::kHeaderHeight).reduced (theme::kPanelPadding, 0);

        if (badge.isNotEmpty())
        {
            const auto badgeFont = theme::makeFont (11.0f, juce::Font::bold);
            juce::GlyphArrangement glyphs;
            glyphs.addLineOfText (badgeFont, badge, 0.0f, 0.0f);
            const int badgeWidth = static_cast<int> (std::ceil (glyphs.getBoundingBox (0, -1, false).getWidth())) + 16;

            auto badgeBounds = textArea.removeFromRight (badgeWidth).withSizeKeepingCentre (badgeWidth, 18);
            g.setColour (badgeAccent.withAlpha (0.16f));
            g.fillRoundedRectangle (badgeBounds.toFloat(), 4.0f);
            g.setColour (badgeAccent.withAlpha (0.55f));
            g.drawRoundedRectangle (badgeBounds.toFloat(), 4.0f, 1.0f);
            g.setColour (badgeAccent);
            g.setFont (badgeFont);
            g.drawText (badge, badgeBounds, juce::Justification::centred, false);
            textArea.removeFromRight (8);
        }

        g.setColour (theme::kTextSecondary);
        g.setFont (theme::makeFont (12.0f, juce::Font::bold));
        g.drawText (title.toUpperCase(), textArea, juce::Justification::centredLeft, true);
    }

protected:
    juce::Rectangle<int> getContentBounds() const noexcept
    {
        auto b = getLocalBounds();
        b.removeFromTop (theme::kHeaderHeight);
        return b.reduced (theme::kPanelPadding);
    }

private:
    juce::String title;
    juce::String badge;
    juce::Colour badgeAccent { theme::kAccentCyan };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SectionCard)
};

} // namespace harmonizer::ui
