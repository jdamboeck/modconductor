# modconductor

A terminal tracker-module player (`.mod`, `.xm`, `.s3m`, `.it` and everything else libopenmpt
plays) built around one interface, the **Conductor** dashboard: a full-height playlist next to
live panels (song map, instruments, stereo stage, harmony, pulse and an event log), drawn on an
exact character grid. Playback runs on libopenmpt and PortAudio; libxmp supplies the sample and
envelope art; FTXUI handles terminal input and output.

## Status

The project is in the **M0 rebuild**: the repository has been restructured into the
`modconductor_core`, `modconductor_audio` and `modconductor_ui` libraries, the legacy UIs are
gone, and the core is being rewritten. The Conductor UI skeleton (M1) is in place; its panels
are filled in M2-M5. See the milestones and the pinned "Roadmap" issue for progress.

## Run

```sh
modconductor [--no-recursive] [--no-mpris] [FILE|DIR]...
modconductor --export OUT [--overwrite] SONG
modconductor --help | --version
```

`--export song.flac song.xm` renders one module to `.wav`, `.flac` or `.mp3` without an audio
device (Ctrl+C cancels). An existing file is kept and the export goes to `song_2.flac`, unless
`--overwrite` is given.

Files and directories from the arguments (or the current directory) are scanned recursively
into the playlist before playback starts; `--no-recursive` scans only the top level. Ctrl+C
during the scan continues with what was found so far. Unreadable files are skipped and
counted. When the first argument is a file, that file plays first; otherwise the first track
of the playlist does. When a song ends, the next one starts, wrapping after the last.

The volume (`config`) and favourites (`favorites`) live in `$XDG_CONFIG_HOME/modconductor/`,
else `~/.config/modconductor/`.

Global keys of the Conductor (the focused panel adds its own, shown in the bottom row):

| Key                 | Action                                        |
| ------------------- | --------------------------------------------- |
| Space               | pause / resume (or click the play button)    |
| Tab / Shift+Tab     | focus playlist / song map                     |
| Shift+Up / Down     | volume (also `+` / `-`)                       |
| Shift+Left / Right  | seek -5 s / +5 s (also `<` / `>`)             |
| `/`                 | search the playlist (Enter keeps, Esc clears) |
| `r`                 | loop the current song                         |
| `q`                 | quit (Ctrl+C also quits)                      |

Click an order on the seek bar to jump to it, or drag along it to seek.

### Media controls (MPRIS)

On Linux, a build with libsystemd shows each running instance on the D-Bus session bus as
`org.mpris.MediaPlayer2.modconductor.instance<pid>`, so media keys, `playerctl` and desktop
media widgets can see the title, artist, length and position, pause, skip, seek, set the volume
and the loop mode, and quit it. `--no-mpris` turns this off for one run. Without a session bus
the player runs as usual.

Exit codes: 0 on a normal quit, 1 when no modules are found, the audio output cannot be
opened, no track can be loaded or an export fails, 2 for invalid options.

## Dependencies

Required: libopenmpt, PortAudio, libxmp, a C++20 compiler and CMake 3.18+.
Optional: libFLAC and LAME (audio export), libsystemd (MPRIS media controls; CMake option
`MODCONDUCTOR_MPRIS`, `AUTO` by default, `ON` requires it, `OFF` builds without it). FTXUI is fetched by CMake at a pinned tag.

Debian / Ubuntu:

```sh
sudo apt install cmake g++ pkg-config libopenmpt-dev portaudio19-dev libxmp-dev libflac-dev libmp3lame-dev libsystemd-dev
```

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/modconductor --version
```

Some tests need a specific module and read its path from `MODCONDUCTOR_TEST_SONG`; without it
they are reported as skipped.

## Credits

- Forked from [Master290/cli-modplayer](https://github.com/Master290/cli-modplayer) (MIT).
- Uses [libopenmpt](https://lib.openmpt.org/), [libxmp](https://github.com/libxmp/libxmp),
  [PortAudio](https://www.portaudio.com/) and [FTXUI](https://github.com/ArthurSonzogni/FTXUI).

## License

MIT, see [LICENSE](LICENSE).
