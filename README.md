# Loom Studio

A free music studio for Windows 10 and 11. It works offline and needs no account.

**[Download Loom Studio](https://github.com/Danguhh/loom-studio/raw/main/LoomStudio-0.3.3-setup.exe)**

The app is not signed yet, so Windows may show a warning: choose "More info", then "Run anyway".
You only download it once. After that Loom tells you when there is a new version and installs it for you.

Licensed under the GNU AGPL v3.

## Build on Windows

Install Visual Studio 2022 (Desktop development with C++), CMake and Git, then run `build-windows.bat`.
It downloads JUCE 8.0.10 and the ASIO SDK, builds, runs the tests and leaves the app in `dist\Loom Studio`.

## Build for Windows from Linux

`tools/cross-build.sh` uses Zig's Clang and MinGW-w64 and also makes the portable zip and the installer.
Handy for a quick check. The published files are built with Visual Studio by `.github/workflows/build.yml`.

## Layout

| Folder | Contents |
| --- | --- |
| `src/model` | Project data, undo, files, note tools. No audio or UI code. |
| `src/engine` | Real-time engine, instruments, effects, offline renderer. No UI code. |
| `src/app` | Session, audio device, MIDI, recording, main window |
| `src/host` | VST3 scanning and hosting |
| `src/ui` | The four workspaces, transport, dialogs, theme |
| `tests` | `LoomTests [name filter]` |
| `tools` | Factory sound generator, cross-build and packaging |

The UI edits a `Project` through `Document`. Each change becomes an immutable engine state handed to the audio thread
by an atomic pointer swap, so the audio callback never locks, allocates or touches the disk.
