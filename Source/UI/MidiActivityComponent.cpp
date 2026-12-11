#include "UI/MidiActivityComponent.h"
#include "UI/Theme.h"
#include <algorithm>

namespace harmonizer::ui
{

namespace
{
constexpr int kKeyboardFirstNote = 36; // C2
constexpr int kKeyboardLastNote  = 84; // C6
} // namespace

MidiActivityComponent::MidiActivityComponent()
    : SectionCard ("MIDI Keyboard Activity")
{
    activeNotes.reserve (16);
    setHeaderBadge ("0 ACTIVE", theme::kTextMuted);
}

void MidiActivityComponent::updateFromMidiState (midi::MidiNoteState& noteState)
{
    std::array<midi::MidiNoteEvent, 32> popped {};
    const int numPopped = noteState.popUiEvents (popped.data(), static_cast<int> (popped.size()));

    for (int i = 0; i < numPopped; ++i)
    {
        for (int shift = kMaxLogEntries - 1; shift > 0; --shift)
            recentEvents[static_cast<size_t> (shift)] = recentEvents[static_cast<size_t> (shift - 1)];

        recentEvents[0] = popped[static_cast<size_t> (i)];
        recentEventCount = std::min (kMaxLogEntries, recentEventCount + 1);
    }

    const auto totalEvents = noteState.getTotalEvents();
    std::array<std::uint8_t, midi::MidiNoteState::kNumMidiNotes> newVelocities {};
    std::array<std::uint64_t, midi::MidiNoteState::kNumMidiNotes> newOrder {};
    noteState.readActiveNotesSnapshot (newVelocities, newOrder);

    const bool notesChanged = (newVelocities != noteVelocities);
    if (! notesChanged && numPopped == 0 && totalEvents == lastSeenTotalEvents)
        return;

    lastSeenTotalEvents = totalEvents;
    noteVelocities = newVelocities;
    noteOrder      = newOrder;
    lastNoteNumber = noteState.getLastNoteNumber();
    lastVelocity   = noteState.getLastVelocity();
    lastWasNoteOn  = noteState.getLastIsNoteOn();

    activeNotes.clear();
    for (int note = 0; note < midi::MidiNoteState::kNumMidiNotes; ++note)
    {
        const auto vel = noteVelocities[static_cast<size_t> (note)];
        if (vel > 0)
            activeNotes.push_back ({ note, vel });
    }

    const int count = static_cast<int> (activeNotes.size());
    setHeaderBadge (juce::String (count) + (count == 1 ? " NOTE" : " NOTES"),
                    count > 0 ? theme::kAccentBlue : theme::kTextMuted);

    repaint();
}

void MidiActivityComponent::paint (juce::Graphics& g)
{
    SectionCard::paint (g);

    auto area = getContentBounds();

    auto summaryBounds = area.removeFromTop (44);
    drawSummaryRow (g, summaryBounds);
    area.removeFromTop (8);

    auto chipsBounds = area.removeFromTop (54);
    drawActiveNotesChips (g, chipsBounds);
    area.removeFromTop (8);

    const int pianoHeight = juce::jlimit (64, 92, area.getHeight() / 2);
    auto pianoBounds = area.removeFromTop (pianoHeight);
    drawPianoKeyboard (g, pianoBounds);
    area.removeFromTop (8);

    if (area.getHeight() > 24)
        drawEventLog (g, area);
}

bool MidiActivityComponent::isBlackKey (int midiNote) noexcept
{
    const int pc = midiNote % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

juce::String MidiActivityComponent::formatNoteName (int midiNote)
{
    if (midiNote < 0 || midiNote > 127)
        return "--";

    return juce::MidiMessage::getMidiNoteName (midiNote, true, true, 4);
}

void MidiActivityComponent::drawSummaryRow (juce::Graphics& g, juce::Rectangle<int> bounds) const
{
    const int gap = 10;
    const int colW = (bounds.getWidth() - gap) / 2;

    auto leftBox  = bounds.removeFromLeft (colW);
    bounds.removeFromLeft (gap);
    auto rightBox = bounds;

    const auto drawMetricBox = [&g] (juce::Rectangle<int> box, const juce::String& label)
    {
        g.setColour (theme::kControlBg);
        g.fillRoundedRectangle (box.toFloat(), 5.0f);
        g.setColour (theme::kBorder);
        g.drawRoundedRectangle (box.toFloat(), 5.0f, 1.0f);

        auto labelRect = box.reduced (10, 4).removeFromTop (14);
        g.setColour (theme::kTextMuted);
        g.setFont (theme::makeFont (10.5f, juce::Font::bold));
        g.drawText (label, labelRect, juce::Justification::centredLeft, false);
    };

    drawMetricBox (leftBox, "LAST MIDI EVENT");
    drawMetricBox (rightBox, "INCOMING VELOCITY");

    auto leftVal = leftBox.reduced (10, 4);
    leftVal.removeFromTop (16);
    if (lastNoteNumber >= 0)
    {
        const auto kindStr = lastWasNoteOn ? "NOTE ON  " : "NOTE OFF ";
        const auto text = kindStr + formatNoteName (lastNoteNumber)
                          + "  (#" + juce::String (lastNoteNumber) + ")";
        g.setColour (lastWasNoteOn ? theme::kAccentCyan : theme::kTextSecondary);
        g.setFont (theme::makeMonoFont (13.0f, juce::Font::bold));
        g.drawText (text, leftVal, juce::Justification::centredLeft, true);
    }
    else
    {
        g.setColour (theme::kTextMuted);
        g.setFont (theme::makeMonoFont (12.5f));
        g.drawText ("Waiting for MIDI input...", leftVal, juce::Justification::centredLeft, true);
    }

    auto rightVal = rightBox.reduced (10, 4);
    rightVal.removeFromTop (16);
    auto velNumRect = rightVal.removeFromRight (64);

    g.setColour (theme::kTextPrimary);
    g.setFont (theme::makeMonoFont (13.0f, juce::Font::bold));
    g.drawText (juce::String (lastVelocity) + "/127", velNumRect, juce::Justification::centredRight, false);

    rightVal.removeFromRight (8);
    auto barBounds = rightVal.withSizeKeepingCentre (rightVal.getWidth(), 8).toFloat();
    g.setColour (theme::kWindowBg);
    g.fillRoundedRectangle (barBounds, 4.0f);

    if (lastVelocity > 0)
    {
        const float ratio = juce::jlimit (0.0f, 1.0f, static_cast<float> (lastVelocity) / 127.0f);
        auto fill = barBounds.withWidth (barBounds.getWidth() * ratio);
        g.setColour (theme::kAccentCyan.interpolatedWith (theme::kAccentViolet, ratio));
        g.fillRoundedRectangle (fill, 4.0f);
    }
}

void MidiActivityComponent::drawActiveNotesChips (juce::Graphics& g, juce::Rectangle<int> bounds) const
{
    g.setColour (theme::kWindowBg.withAlpha (0.75f));
    g.fillRoundedRectangle (bounds.toFloat(), 5.0f);
    g.setColour (theme::kBorder);
    g.drawRoundedRectangle (bounds.toFloat(), 5.0f, 1.0f);

    auto inner = bounds.reduced (8, 5);
    auto header = inner.removeFromTop (14);
    g.setColour (theme::kTextMuted);
    g.setFont (theme::makeFont (10.0f, juce::Font::bold));
    g.drawText ("HELD NOTES (POLYPHONIC)", header, juce::Justification::centredLeft, false);

    inner.removeFromTop (3);

    if (activeNotes.empty())
    {
        g.setColour (theme::kTextMuted);
        g.setFont (theme::makeFont (12.0f));
        g.drawText ("No keys currently pressed", inner, juce::Justification::centredLeft, false);
        return;
    }

    int cursorX = inner.getX();
    int cursorY = inner.getY();
    const int chipHeight = 22;
    const int chipGap = 6;

    const auto chipFont = theme::makeMonoFont (11.5f, juce::Font::bold);
    g.setFont (chipFont);

    for (size_t i = 0; i < activeNotes.size(); ++i)
    {
        const auto& note = activeNotes[i];
        const auto label = formatNoteName (note.noteNumber)
                           + " (" + juce::String (note.noteNumber) + ") v"
                           + juce::String (static_cast<int> (note.velocity));

        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText (chipFont, label, 0.0f, 0.0f);
        const int chipW = static_cast<int> (std::ceil (glyphs.getBoundingBox (0, -1, false).getWidth())) + 14;

        if (cursorX + chipW > inner.getRight())
        {
            cursorX = inner.getX();
            cursorY += chipHeight + 4;
            if (cursorY + chipHeight > inner.getBottom() + 2)
                break;
        }

        const auto chipRect = juce::Rectangle<float> (static_cast<float> (cursorX),
                                                      static_cast<float> (cursorY),
                                                      static_cast<float> (chipW),
                                                      static_cast<float> (chipHeight));
        const float velNorm = static_cast<float> (note.velocity) / 127.0f;
        const auto chipAccent = theme::kAccentBlue.interpolatedWith (theme::kAccentViolet, velNorm);

        g.setColour (chipAccent.withAlpha (0.20f));
        g.fillRoundedRectangle (chipRect, 4.0f);
        g.setColour (chipAccent.withAlpha (0.75f));
        g.drawRoundedRectangle (chipRect, 4.0f, 1.0f);
        g.setColour (theme::kTextPrimary);
        g.drawText (label, chipRect, juce::Justification::centred, false);

        cursorX += chipW + chipGap;
    }
}

void MidiActivityComponent::drawPianoKeyboard (juce::Graphics& g, juce::Rectangle<int> bounds) const
{
    g.setColour (theme::kWindowBg);
    g.fillRoundedRectangle (bounds.toFloat(), 5.0f);

    const auto inner = bounds.reduced (4).toFloat();

    int numWhiteKeys = 0;
    for (int note = kKeyboardFirstNote; note <= kKeyboardLastNote; ++note)
    {
        if (! isBlackKey (note))
            ++numWhiteKeys;
    }

    const float whiteKeyWidth = inner.getWidth() / static_cast<float> (numWhiteKeys);
    const float blackKeyWidth = whiteKeyWidth * 0.62f;
    const float blackKeyHeight = inner.getHeight() * 0.62f;

    // Draw white keys first
    int whiteIndex = 0;
    for (int note = kKeyboardFirstNote; note <= kKeyboardLastNote; ++note)
    {
        if (isBlackKey (note))
            continue;

        const float x = inner.getX() + static_cast<float> (whiteIndex) * whiteKeyWidth;
        const auto keyRect = juce::Rectangle<float> (x, inner.getY(), whiteKeyWidth - 1.0f, inner.getHeight());
        const auto vel = noteVelocities[static_cast<size_t> (note)];

        if (vel > 0)
        {
            const float velNorm = 0.45f + 0.55f * (static_cast<float> (vel) / 127.0f);
            g.setColour (theme::kAccentCyan.withMultipliedBrightness (velNorm));
        }
        else
        {
            g.setColour (juce::Colour (0xffd5dce6));
        }

        g.fillRoundedRectangle (keyRect, 2.0f);
        g.setColour (theme::kWindowBg);
        g.drawRoundedRectangle (keyRect, 2.0f, 1.0f);

        if (note % 12 == 0 || vel > 0)
        {
            g.setColour (vel > 0 ? theme::kWindowBg : theme::kTextMuted);
            g.setFont (theme::makeFont (9.0f, vel > 0 ? juce::Font::bold : juce::Font::plain));
            g.drawText (formatNoteName (note),
                        keyRect.withTop (keyRect.getBottom() - 16.0f),
                        juce::Justification::centred,
                        false);
        }

        ++whiteIndex;
    }

    // Draw black keys layered on top
    whiteIndex = 0;
    for (int note = kKeyboardFirstNote; note <= kKeyboardLastNote; ++note)
    {
        if (! isBlackKey (note))
        {
            ++whiteIndex;
            continue;
        }

        const float boundaryX = inner.getX() + static_cast<float> (whiteIndex) * whiteKeyWidth;
        const auto keyRect = juce::Rectangle<float> (boundaryX - blackKeyWidth * 0.5f,
                                                     inner.getY(),
                                                     blackKeyWidth,
                                                     blackKeyHeight);
        const auto vel = noteVelocities[static_cast<size_t> (note)];

        if (vel > 0)
        {
            const float velNorm = 0.55f + 0.45f * (static_cast<float> (vel) / 127.0f);
            g.setColour (theme::kAccentViolet.withMultipliedBrightness (velNorm));
        }
        else
        {
            g.setColour (juce::Colour (0xff151922));
        }

        g.fillRoundedRectangle (keyRect, 2.0f);
        g.setColour (vel > 0 ? theme::kAccentBlue : theme::kBorderStrong);
        g.drawRoundedRectangle (keyRect, 2.0f, 1.0f);
    }

    // Out-of-range indicators if user plays notes outside C2..C6
    bool hasLow = false;
    bool hasHigh = false;
    for (const auto& n : activeNotes)
    {
        if (n.noteNumber < kKeyboardFirstNote)
            hasLow = true;
        else if (n.noteNumber > kKeyboardLastNote)
            hasHigh = true;
    }

    if (hasLow)
    {
        g.setColour (theme::kAccentAmber);
        g.setFont (theme::makeFont (10.0f, juce::Font::bold));
        g.drawText ("< LOW", inner.reduced (4), juce::Justification::topLeft, false);
    }
    if (hasHigh)
    {
        g.setColour (theme::kAccentAmber);
        g.setFont (theme::makeFont (10.0f, juce::Font::bold));
        g.drawText ("HIGH >", inner.reduced (4), juce::Justification::topRight, false);
    }
}

void MidiActivityComponent::drawEventLog (juce::Graphics& g, juce::Rectangle<int> bounds) const
{
    g.setColour (theme::kWindowBg.withAlpha (0.7f));
    g.fillRoundedRectangle (bounds.toFloat(), 5.0f);
    g.setColour (theme::kBorder);
    g.drawRoundedRectangle (bounds.toFloat(), 5.0f, 1.0f);

    auto inner = bounds.reduced (8, 5);
    auto header = inner.removeFromTop (14);
    g.setColour (theme::kTextMuted);
    g.setFont (theme::makeFont (10.0f, juce::Font::bold));
    g.drawText ("RECENT MIDI EVENTS", header, juce::Justification::centredLeft, false);

    inner.removeFromTop (3);

    if (recentEventCount == 0)
    {
        g.setColour (theme::kTextMuted);
        g.setFont (theme::makeMonoFont (11.5f));
        g.drawFittedText ("Waiting for Note On / Note Off MIDI events...",
                          inner,
                          juce::Justification::topLeft,
                          2);
        return;
    }

    const int rowHeight = 17;
    g.setFont (theme::makeMonoFont (11.5f));

    for (int i = 0; i < recentEventCount; ++i)
    {
        if (inner.getHeight() < rowHeight)
            break;

        auto row = inner.removeFromTop (rowHeight);
        const auto& ev = recentEvents[static_cast<size_t> (i)];

        auto badgeRect = row.removeFromLeft (46).reduced (0, 1);
        if (ev.type == midi::MidiEventType::AllNotesOff)
        {
            g.setColour (theme::kAccentAmber.withAlpha (0.18f));
            g.fillRoundedRectangle (badgeRect.toFloat(), 3.0f);
            g.setColour (theme::kAccentAmber);
            g.drawText ("PANIC", badgeRect, juce::Justification::centred, false);

            row.removeFromLeft (8);
            g.setColour (i == 0 ? theme::kTextPrimary : theme::kTextSecondary);
            g.drawText ("All Notes Off   Ch: " + juce::String (static_cast<int> (ev.channel)),
                        row,
                        juce::Justification::centredLeft,
                        true);
            continue;
        }

        const auto badgeCol = ev.isNoteOn ? theme::kAccentGreen : theme::kTextMuted;
        g.setColour (badgeCol.withAlpha (0.18f));
        g.fillRoundedRectangle (badgeRect.toFloat(), 3.0f);
        g.setColour (badgeCol);
        g.drawText (ev.isNoteOn ? "ON" : "OFF", badgeRect, juce::Justification::centred, false);

        row.removeFromLeft (8);
        const auto noteText = formatNoteName (ev.noteNumber).paddedRight (' ', 4)
                              + " (#" + juce::String (static_cast<int> (ev.noteNumber)).paddedLeft (' ', 3) + ")"
                              + "   Vel: " + juce::String (static_cast<int> (ev.velocity)).paddedLeft (' ', 3)
                              + "   Ch: " + juce::String (static_cast<int> (ev.channel));

        g.setColour (i == 0 ? theme::kTextPrimary : theme::kTextSecondary);
        g.drawText (noteText, row, juce::Justification::centredLeft, true);
    }
}

} // namespace harmonizer::ui
