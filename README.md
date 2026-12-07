# MIDI Vocal Harmonizer

Windows 11 app for microphone monitoring, YIN pitch detection, MIDI control, and up to three live harmony voices.

## Run

Requirements:
- Visual Studio 2026 Build Tools with MSVC x64 and CMake
- JUCE 9.0.6 at `D:\Development\JUCE`
- Rubber Band 4.0.0 at `D:\Development\rubberband-4.0.0`

```powershell
$cmake = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake -S "D:\Development\MIDI-Vocal-Harmonizer" -B "D:\Development\MIDI-Vocal-Harmonizer\build" -G "Visual Studio 18 2026" -A x64
& $cmake --build "D:\Development\MIDI-Vocal-Harmonizer\build" --config Release --parallel 4
& "D:\Development\MIDI-Vocal-Harmonizer\build\MidiVocalHarmonizer_artefacts\Release\MIDI Vocal Harmonizer.exe"
```

To use other dependency locations, configure with `-DJUCE_PATH=... -DRUBBERBAND_PATH=...`.

## Try it

1. Select an audio device, set 48 kHz, and enable monitoring.
2. Choose the microphone input and output.
3. Connect a USB MIDI keyboard and select its MIDI input.
4. Play notes while singing and adjust harmony voices in the Harmony panel.

The manual pitch-shifter controls are independent of the MIDI harmony voices.

## Test

```powershell
& "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe" --test-dir "D:\Development\MIDI-Vocal-Harmonizer\build" -C Release --output-on-failure
```

Software tests pass, but microphone and MIDI timing has not been validated with real hardware.
