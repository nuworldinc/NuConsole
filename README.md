# NuConsole

NuConsole by Nu Legacy — a mixer/console host app. The vocal goes into the
console; plug-ins live inside it as channel-strip inserts (ours and any
plug-ins you own). Six strips + stereo master, a full-screen plug-in library
with templates, and every take prints two copies in real time — treated (wet)
plus a clean dry safety — as plain WAV files any DAW can read.

Internal development build (Phase 1). Working title pending clearance.

## Windows build

GitHub Actions builds on every push (workflow: "Build NuConsole for
Windows"); the downloadable artifact is **NuConsole-Windows** and contains
three files that must stay together in one folder:

- `NuConsole.exe` — the console
- `NuConsoleScanner.exe` — the out-of-process plug-in scanner helper
- `vetted-plugins.txt` — the vetted plug-in list for this build

Unzip, keep the three files together, run `NuConsole.exe`.

Local build: Visual Studio 2022 + JUCE 8.0.4 cloned into `..\JUCE`, then run
`NuConsole\build-windows.ps1`.
