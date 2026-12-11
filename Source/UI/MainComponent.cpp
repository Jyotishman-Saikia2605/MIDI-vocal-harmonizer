#include "UI/MainComponent.h"
#include "UI/Theme.h"

namespace harmonizer::ui
{

MainComponent::MainComponent()
    : audioSettingsPanel (audioEngine),
      midiSettingsPanel (midiEngine),
      pitchShifterPanel (audioEngine),
      monitoringControlsPanel (audioEngine),
      harmonyPanel (audioEngine),
      inputMeterPanel ("Mic In", LevelMeterComponent::Mode::MonoInput),
      outputMeterPanel ("Master Out", LevelMeterComponent::Mode::StereoOutput)
{
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    setLookAndFeel (&lookAndFeel);

    audioEngine.setMidiNoteState (&midiEngine.getNoteState());

    addAndMakeVisible (statusBar);
    addAndMakeVisible (audioSettingsPanel);
    addAndMakeVisible (midiSettingsPanel);
    addAndMakeVisible (pitchShifterPanel);
    addAndMakeVisible (monitoringControlsPanel);
    addAndMakeVisible (vocalPitchPanel);
    addAndMakeVisible (harmonyPanel);
    addAndMakeVisible (midiActivityPanel);
    addAndMakeVisible (inputMeterPanel);
    addAndMakeVisible (outputMeterPanel);

    setSize (1280, 784);

    juce::Component::SafePointer<MainComponent> safeThis (this);
    juce::MessageManager::callAsync ([safeThis]
    {
        if (safeThis == nullptr)
            return;

        safeThis->audioEngine.initialise();
        safeThis->midiEngine.initialise();
        safeThis->audioSettingsPanel.refreshFromEngine();
        safeThis->midiSettingsPanel.refreshFromEngine();
        safeThis->pitchShifterPanel.refreshFromEngine();
        safeThis->monitoringControlsPanel.refreshFromEngine();
        safeThis->harmonyPanel.refreshControlsFromEngine();
        safeThis->statusBar.updateStatus (safeThis->audioEngine, safeThis->midiEngine);
    });

    startTimerHz (60);
}

MainComponent::~MainComponent()
{
    stopTimer();
    audioEngine.shutdown();
    audioEngine.setMidiNoteState (nullptr);
    midiEngine.shutdown();

    setLookAndFeel (nullptr);
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (theme::kWindowBg);
}

void MainComponent::resized()
{
    constexpr int outerPad = 12;
    constexpr int gap = 10;

    auto bounds = getLocalBounds().reduced (outerPad);

    statusBar.setBounds (bounds.removeFromTop (56));
    bounds.removeFromTop (gap);

    const int leftWidth  = juce::jlimit (305, 336, bounds.getWidth() / 4 + 20);
    const int rightWidth = 276;

    auto leftCol = bounds.removeFromLeft (leftWidth);
    bounds.removeFromLeft (gap);

    auto rightCol = bounds.removeFromRight (rightWidth);
    bounds.removeFromRight (gap);

    auto centerCol = bounds;

    // Left column: Audio Device Settings + MIDI Device Settings + Diagnostic Shifter
    const int shifterCardH = 166;
    const int midiCardH    = 118;
    const int audioCardH   = juce::jmax (260, leftCol.getHeight() - midiCardH - shifterCardH - gap * 2);
    audioSettingsPanel.setBounds (leftCol.removeFromTop (audioCardH));
    leftCol.removeFromTop (gap);
    midiSettingsPanel.setBounds (leftCol.removeFromTop (midiCardH));
    leftCol.removeFromTop (gap);
    pitchShifterPanel.setBounds (leftCol);

    // Center column: Top row (Monitoring + YIN Pitch) -> MIDI Harmony (3 Voices) -> MIDI Activity
    auto centerTop = centerCol.removeFromTop (140);
    const int monitorW = juce::jlimit (225, 244, centerTop.getWidth() * 37 / 100);
    monitoringControlsPanel.setBounds (centerTop.removeFromLeft (monitorW));
    centerTop.removeFromLeft (gap);
    vocalPitchPanel.setBounds (centerTop);

    centerCol.removeFromTop (gap);
    const int harmonyCardH = 238;
    harmonyPanel.setBounds (centerCol.removeFromTop (harmonyCardH));

    centerCol.removeFromTop (gap);
    midiActivityPanel.setBounds (centerCol);

    // Right column: Mic Input Meter + Master Output Stereo Meter
    const int inMeterW = (rightCol.getWidth() - gap) * 44 / 100;
    inputMeterPanel.setBounds (rightCol.removeFromLeft (inMeterW));
    rightCol.removeFromLeft (gap);
    outputMeterPanel.setBounds (rightCol);
}

void MainComponent::timerCallback()
{
    const auto meters = audioEngine.consumeMeterSnapshot();
    inputMeterPanel.updateMonoLevel (meters.inputPeak, meters.inputRms, meters.inputClip);
    outputMeterPanel.updateStereoLevels (meters.outputLeftPeak,
                                         meters.outputLeftRms,
                                         meters.outputRightPeak,
                                         meters.outputRightRms,
                                         meters.outputClip);

    const auto harmonyTelemetry = audioEngine.getHarmonyTelemetry();
    harmonyPanel.updateTelemetry (harmonyTelemetry);
    pitchShifterPanel.setHarmonyOverrideActive (harmonyTelemetry.enabled);

    vocalPitchPanel.updatePitch (audioEngine.getLatestPitchDetection());
    midiActivityPanel.updateFromMidiState (midiEngine.getNoteState());
    statusBar.updateStatus (audioEngine, midiEngine);
}

} // namespace harmonizer::ui
