# MIDI Vocal Harmonizer

A native Windows 11 64-bit desktop application built with **C++20** and **JUCE 9.0.6**, designed for low-latency vocal monitoring and MIDI keyboard inspection with a Focusrite Scarlett 2i2 audio interface and USB MIDI controller.

## Features

- **Audio System (`Source/Audio/`)**
  - Driver selection supporting **ASIO** (`JUCE_ASIO=1`), **Windows Audio (WASAPI)**, and **DirectSound**
  - Audio input/output device selection, unified I/O support for ASIO, and ASIO Control Panel access
  - Mono microphone input channel selection (`Ch 1`, `Ch 2`, etc.) routed to stereo L/R output
  - Default **48,000 Hz** sample rate and configurable **64 / 128 / 256 / 512** sample buffer sizes
  - Real-time lock-free, allocation-free microphone passthrough with click-free gain smoothing
  - Soft-knee safety limiter (`[-1.0, 1.0]`) to prevent output clipping and NaN/Inf propagation
  - Safe audio device disconnection and error reporting
- **MIDI System (`Source/MIDI/`)**
  - MIDI input device selection with automatic USB hotplug detection
  - Real-time polyphonic Note On / Note Off tracking (128-note atomic table + lock-free SPSC queues)
  - Active pressed-notes pill display, incoming velocity bar (`0–127`), 4-octave visual piano strip (`C2–C6`), and recent MIDI event feed
- **Future DSP Scaffolding (`Source/DSP/`)**
  - Modular interfaces for future vocal pitch detection (`IPitchDetector` for YIN/MPM), pitch shifting (`IPitchShifter` for Rubber Band), and 3-voice harmony targets (`HarmonyTypes.h`)
- **Dark Studio UI (`Source/UI/`)**
  - Application status bar (audio state, driver/sample-rate/buffer/latency, CPU %, XRuns, MIDI status)
  - Audio & MIDI device settings panels, monitoring toggle & master output volume fader (`-60 dB` to `+6 dB`), mono mic input meter, and stereo master output meters

## Prerequisites

- Windows 11 (64-bit)
- Visual Studio 2022 or Visual Studio 2026 Build Tools with MSVC x64 C++20 toolchain and CMake
- JUCE framework source at `D:\Development\JUCE` (override with `-DJUCE_PATH=...` if located elsewhere)

## Build Instructions (MSVC x64)

From PowerShell (using CMake bundled with Visual Studio Build Tools, or a Developer PowerShell for VS):

```powershell
# Configure
cmake -S "D:\Development\MIDI-Vocal-Harmonizer" -B "D:\Development\MIDI-Vocal-Harmonizer\build" -G "Visual Studio 18 2026" -A x64

# Build standalone application & unit tests (Release)
cmake --build "D:\Development\MIDI-Vocal-Harmonizer\build" --config Release -j 4

# Run unit tests
ctest --test-dir "D:\Development\MIDI-Vocal-Harmonizer\build" -C Release --output-on-failure
```

> Note: If `cmake` is not on your global `PATH`, invoke it via Visual Studio Build Tools:
> `"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"`

## Running the Application

Launch the standalone Windows executable:

```powershell
& "D:\Development\MIDI-Vocal-Harmonizer\build\MidiVocalHarmonizer_artefacts\Release\MIDI Vocal Harmonizer.exe"
```

## Download

Download `MIDI-Vocal-Harmonizer-Windows-x64.zip` from the [latest release](https://github.com/Jyotishman-Saikia2605/MIDI-vocal-harmonizer/releases/latest), extract it, and run `MIDI Vocal Harmonizer.exe`.

The release package is built for 64-bit Windows 11. It does not require JUCE or Rubber Band to be installed. A release is created automatically when a version tag such as `v0.1.0` is pushed:

```powershell
git tag v0.1.0
git push origin v0.1.0
```

### Hardware Setup Tips (Focusrite Scarlett 2i2 + USB MIDI Keyboard)
1. Connect your Focusrite Scarlett 2i2 and USB MIDI keyboard before or after launching (click **Rescan** / **Refresh** if plugged in while running).
2. In **Audio Device Settings**, select **ASIO** and **Focusrite USB ASIO** for lowest latency, set **Sample Rate** to `48000 Hz`, and choose **128 samples** (or `64` / `256` / `512`).
3. Choose **Ch 1** or **Ch 2** under **Mic Input** matching the Scarlett preamp where your microphone is plugged in.
4. Use **Monitoring: ON / MUTED** and **Master Output Volume** in **Audio Monitoring & Output** to audition microphone passthrough on your Scarlett headphones.
