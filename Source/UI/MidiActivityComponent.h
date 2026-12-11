#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "MIDI/MidiNoteState.h"
#include "UI/SectionCard.h"
#include <array>
#include <vector>

namespace harmonizer::ui
{

class MidiActivityComponent final : public SectionCard
{
public:
    MidiActivityComponent();
    ~MidiActivityComponent() override = default;

    void updateFromMidiState (midi::MidiNoteState& noteState);

    void paint (juce::Graphics& g) override;

private:
    struct ActiveNoteDisplay
    {
        int noteNumber = 0;
        std::uint8_t velocity = 0;
    };

    static bool isBlackKey (int midiNote) noexcept;
    static juce::String formatNoteName (int midiNote);

    void drawSummaryRow (juce::Graphics& g, juce::Rectangle<int> bounds) const;
    void drawActiveNotesChips (juce::Graphics& g, juce::Rectangle<int> bounds) const;
    void drawPianoKeyboard (juce::Graphics& g, juce::Rectangle<int> bounds) const;
    void drawEventLog (juce::Graphics& g, juce::Rectangle<int> bounds) const;

    std::array<std::uint8_t, midi::MidiNoteState::kNumMidiNotes> noteVelocities {};
    std::array<std::uint64_t, midi::MidiNoteState::kNumMidiNotes> noteOrder {};
    std::vector<ActiveNoteDisplay> activeNotes;

    static constexpr int kMaxLogEntries = 6;
    std::array<midi::MidiNoteEvent, kMaxLogEntries> recentEvents {};
    int recentEventCount = 0;

    int lastNoteNumber = -1;
    int lastVelocity   = 0;
    bool lastWasNoteOn = false;
    std::uint64_t lastSeenTotalEvents = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiActivityComponent)
};

} // namespace harmonizer::ui
