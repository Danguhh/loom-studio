# Development status

## Updates (0.3.2)
- `app/Updater` reads latest.json from the public GitHub repository Danguhh/loom-studio (`LOOM_UPDATE_URL`), shows the change
  log, downloads the setup, checks its SHA-256 and runs it with `/S /UPDATE`. The setup waits for Loom to close and reopens it.
- After a release, push main to the branch `update-check`: `update.yml` installs older versions on real Windows, clicks
  Update now and checks that the new one opens. Wait 5 minutes first, GitHub caches latest.json that long.
- To release: raise the version in CMakeLists.txt, add it to CHANGELOG.md and push to main. `.github/workflows/build.yml`
  builds it with Visual Studio, runs the tests, scans and starts it, then commits the setup and latest.json.
  Never move or rename latest.json: installed copies look for it.
- `tools/package.sh` refuses an exe without its manifest or with a console window. Wine hides both faults.

## Added in 0.3
- VST3 instruments and effects (`src/host`): scanned in a separate process so a bad plugin cannot take Loom down, own
  windows, state saved in the project, side inputs, delay compensation on every path
- Automation lines for any knob, fader or plugin parameter: right-click a knob, or record the movement
- Audio recording: red dot on a track, input meter, monitoring, latency correction, loop takes on muted lanes
- Capture (Ctrl+Shift+R): keeps what was just played without record on
- FL Studio .flp import: channels, notes, patterns, playlist, tempo, mixer levels, with a list of what did not come across
- MIDI file import and export, FLAC and MP3 export, sidechain on the compressor, mixing on several CPU cores

## Added in 0.2
- Home screen: every beat in Documents/Loom Studio plus recent files elsewhere, drawn from its notes or arrangement, with
  preview, search, sort, rename, duplicate and Recycle Bin. First save only asks for a name.
- 8 style starters (Trap, Drill, Boom bap, Lo-fi, R&B, House, Afrobeats, Phonk), generated new each time
- Helper panel (`model/Coach`): rule-based suggestions from the actual notes, mix and arrangement. Listen, compare before
  and after, add, or ask for another idea. It is not a language model and never goes online.
- Instruments: Chop (sample slicer), Piano, FM, Guitar, Strings, Brass, Organ
- Effects: Time Bend (half-time, stutter, reverse) and Pump (tempo-synced ducking)
- Audio clips: match tempo without changing pitch, change pitch without changing length, likely tempo and key
- Compose tools: chord progressions by mood in the key of the beat, melody over the chords
- Cleaner interface: main knobs first with "All controls" behind a button, step detail on demand, rack and mixer show
  only what is active, instruments grouped by use

## Done in 0.1
- Beat: step sequencer with velocity, chance, repeat, timing and pan per step, swing, per-channel lengths, choke groups
- Compose: piano roll, chords, scales, ghost notes, slides, note tools (quantize, humanize, strum, arpeggiate, and more)
- Arrange: pattern and audio clips, sections, loop region, split, fades, gain
- Mix: volume, pan, mute, solo, sends, buses, detachable window, loudness and true peak
- Instruments: Sampler, 808, Electric Piano, Analog, Wavetable, Bass
- Effects: EQ, Compressor, Saturator, Chorus, Delay, Reverb, Limiter
- Browser with preview and drag and drop, own sample folders, 38 original factory sounds
- Note recording from MIDI or the typing keyboard, metronome
- Unlimited undo, versioned projects with sample collection, automatic backup and crash recovery
- WAV export: 16, 24 and 32-bit float, stems, loop region or pattern, loudness report
- ASIO, WASAPI and DirectSound; command search, themes, interface scaling

## How it was tested
- `LoomTests`: 3557 checks pass on Linux and as the Windows build under Wine 9. `LOOM_VST3` (folder with the built test
  plugins) and `LOOM_FLP` (folder with PyFLP's test projects) switch on the plugin and FL Studio tests.
- The app was driven with real mouse and keyboard input on Linux: start from a style, save, preview, rename, duplicate,
  chop a loop, write the slices, stretch a clip, listen to and add suggestions, arrange. Layout checked at 1100x640,
  1366x768, 1920x1080, 2560x1440 and 3840x2160 (200 %).
- Tempo and key detection on 8 generated loops: tempo right or half on 7, key right or relative on at least 5. The
  interface therefore says "likely" and offers alternatives.
- 0.3 under Wine: plugin scan with a broken plugin, plugin window, audio recording, MP3 export, MIDI and .flp opening,
  crash recovery. Only Loom's own two test plugins were hosted, no commercial ones. FL import was checked with
  projects from FL Studio 20, not with newer versions.
- The Windows exe under Wine: installs, plays through WASAPI, helper preview, save, rename, duplicate, Recycle Bin, menus.
- **Not tested on real Windows hardware yet**: Direct2D drawing, ASIO drivers, MIDI keyboards, low-latency stability,
  high-refresh monitors, SmartScreen. `build-windows.bat` has not been run either.

## Known issues
- 0.1 to 0.3.0 did not start on real Windows: the cross-build had no manifest, so TaskDialogIndirect was not found.
  0.3.1 fixes it. Every imported function was checked against Windows build 26100 system files.
- The exe is unsigned, so Windows shows a SmartScreen warning.
- Samples load fully into memory. No tempo changes inside a song.
- Projects saved by a newer version do not open in an older one. Older projects open in 0.3.
- A plugin that crashes while playing still takes Loom down (automatic backup recovers the work). Only 64-bit VST3.
- FL import skips FL's mixer effects, automation clips and plugin settings.

## Next
1. Fix whatever shows up on real PCs (audio driver, latency, display).
2. Tempo changes inside a song, count-in before recording, CLAP plugins.
3. FL import: automation clips and common mixer effects.
