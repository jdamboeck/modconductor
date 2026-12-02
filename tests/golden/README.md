# Golden tests

Compares one fixed-state frame of the Conductor with the reference screens in
`docs/design/snapshots/{4ch,18ch}/*.txt`, region by region, at the 7 snapshot
sizes (44x18 T6 ... 180x54 T0) for both variants: 14 ctest cases
`golden_<4ch|18ch>_<WxH>_<tier>` (for example `golden_18ch_96x32_T4`) from one executable, `golden_tests`.

The song is "Cydonian Sky" by dubmood (XM), read from `MODCONDUCTOR_TEST_SONG`.
Without the variable every case exits 77 and ctest reports it as skipped. Never
commit the song. `golden_selftest` tests the harness itself, never needs the
song and runs on CI.

```sh
MODCONDUCTOR_TEST_SONG=/path/to/song.xm ctest --test-dir build -R golden
build/tests/golden_tests 18ch 120x30      # one case, with the full report
build/tests/golden_tests                  # all 14
```

There is **no update mode**: the snapshots are never written. A failing case
prints one line per mismatching cell, `<set>/<size> row R col C: expected 'x' got 'y'`, and
every case writes its render to `<build>/golden_out/<variant>/<WxH>.txt` with the masked cells
shown as `?`. After the character diff each case runs the static colour spot checks (box
borders `line`, the focused Playlist box `acc`, titles `acc`, top-border right labels `dim`,
header bg `head` after the brand chip) and renders twice to check determinism.

## Fixture (`fixture.{hpp,cpp}`)

- `SongInfo` is built from the song bytes with libopenmpt, as `LoadedSong`
  does; `InstrumentArt` with `extract_instrument_art`. No Player, no PortAudio,
  no terminal. The render path never calls libopenmpt.
- 18ch: the normal build (groups `1-3 | 04 | 5-12 | 13-14 | 15-16 | 17 | 18`).
  4ch: `build_song_info(mod, art, SongInfoOptions{channel_pick = {0,3,4,16}})`,
  the `CHANNEL_PICK` block of the reference engine (channels 1, 4, 5, 17,
  applied after the pattern copy and before timeline, notes and analysis).
  `SongInfoOptions` is test-only.
- Frozen `Snapshot`: order index 6 (`ord 07/16`), its pattern, row 0x0B; speed,
  tempo, `pos_s` and `row_start_pos_s` from the timeline; VU 0, pan centred,
  playing, loop off, nothing muted.
- `Session` over the 18 `PLAYLIST_SEED` tracks (title, line 2 as the artist,
  format, length, favourites 1, 4 and 12), entry 1 playing and selected.
- UI state: focus Playlist, tab all, scroll 0, map not expanded, no search, no
  undo, no hover.
- `LiveTracker`: it hears every timeline row up to the frozen one in one update, with constant
  levels. The event log, notes, chord and hits are therefore the ones the rows give; only the
  cells listed as live masks below are not compared.
- XM has no artist field, and the product shows none (DEVIATIONS.md D29: the card reads
  `xm · 18 ch · 125 bpm`). The fixture builds `SongInfo` exactly as the product does and injects
  nothing. The snapshot's `dubmood · xm · 18 ch · 125 bpm` shifts left without the artist, so a
  prefix mask cannot keep the rest aligned: the whole card meta line is masked (LA1) and
  `checkCardMetaLine` compares it instead (the snapshot line without `dubmood · `; a prefix match
  when the snapshot is cut with `…`, as at 64x22).
- Renderer seam: `renderGolden(fx, cols, rows)` calls `drawFrame`
  (`src/ui/frame.hpp`).

## Regions (`masks.{hpp,cpp}`)

Located through `computeLayout`:

| Region        | Cells                                                                  |
|---------------|------------------------------------------------------------------------|
| `chrome`      | rows 0, H-2 and H-1                                                    |
| `playlist`    | the playlist rect minus the card rows                                  |
| `now_playing` | the card rect `{pl.x, pl.y+3+vis, pl.w, 6+meterRows}`                  |
| `song_map`, `instruments`, `stage`, `harmony`, `pulse`, `log` | the box rect |

`meterRows = nowPlayingMeterRows(pl.h, nch)` and
`vis = pl.h - 4 - nowPlayingCardHeight(pl.h, nch)` (0 if < 3). The card rect
starts on the separator row of the playlist box. A box the tier does not show
is reported `skipped (not in this tier)`.

## Status model

Every region has a status in `regionStatus()` (masks.cpp):

- `stub`: only the frame is compared; the interior is reported as skipped. The
  frame is the border cells of the region whose snapshot glyph is a plain
  border (`┌ ┐ └ ┘ ─ │`) plus the left title (from x+2 to the first border run
  after it). A right-aligned title or a scroll marker on the border is panel
  content and counts as interior. For `now_playing` the frame is the card's
  left and right columns.
- `ready`: every cell not covered by a mask is compared.

Since 6.2 every region is `ready`: all cells not covered by a mask are compared.

Each case prints `region -> pass / FAIL / skipped` with the number of cells
compared, masked and (for stub regions) skipped.

## Mask table (`masks()` in masks.cpp)

Each entry is `{id, region, variant|*, WxH|*, x, y, w, h, reason}` relative to
the region's bounds. A negative x or y counts from the right or bottom edge;
w or h = 0 means up to the edge. For `chrome` the bounds are the whole screen.
This table is the single source that `docs/design/DEVIATIONS.md` (6.1)
documents.

| Id  | Where                                                                   | Why                            |
|-----|-------------------------------------------------------------------------|--------------------------------|
| MD1 | row 0, columns `[0, W-12)` for W < 150, `[0, W-76)` for W >= 150        | brand shift (` modconductor `) |
| MD2 | row H-1, columns `[0, W-1-len(tierLabel))`; the tier label is compared  | focus-dependent key hints      |
| L1  | row H-2                                                                 | live transport                 |

MD1 and MD2 have one entry per size. L1 is replaced by a structural check
(`checkTransportRow`): the song has 16 orders, so 16 ticks; the elapsed time
`m:ss` at x=1 and the total at x=W-6; the playhead block at the column of the
frozen position; a `╵` on every tick column (the playhead covers its column,
later orders overwrite earlier ones sharing a column); exactly one heavy `┃`
for the current order unless it is covered. The tick columns are also cross-checked against the
snapshot's own row (`checkTransportTicksAgainstSnapshot`): the snapshot's timeline is the handoff's
simulation (3:00 total), so only the first tick and a tolerance of 10% of the bar are compared.

Live masks (6.2), each a named rectangle in `masks()` that covers only live values:

| Id  | Region      | Cells                                                                    |
|-----|-------------|--------------------------------------------------------------------------|
| LP1 | playlist    | the playing entry's length (seed 3:00, real song length)                 |
| LA1 | now_playing | the meta line (no artist for XM, D29); checked by `checkCardMetaLine`         |
| LC1 | now_playing | progress bar fill                                                        |
| LC2 | now_playing | elapsed / total time                                                     |
| LC3 | now_playing | meter bars and notes (4ch), strip peaks and bars (18ch); T2-T0 only       |
| LI1 | instruments | the meter fill column, on the instrument rows only (8 compact rows or one per card), clamped to the box interior |
| LS1 | stage       | bars (rows between the title and the axis)                               |
| LS2 | stage       | labels below the axis                                                    |
| LH2 | harmony     | pitch-class bars (the `C  C# D ...` row stays compared)                  |
| LP3 | pulse       | the drum cells `..`/`██` (labels `05 06 07 08` stay compared)             |
| LL1 | log         | the entries (the title and right label stay compared)                    |

The chord glyph and chord line of the Harmony box have no mask: the timeline replay makes them
deterministic, so they are compared.

Colour check for `(unnamed)` (follow-up from #63/#64): every `(unnamed)` in the Instruments box of
the snapshot must be drawn in `mix(pal::dim, pal::faint, 0.65)` (`checkColours`); it is not masked.

A negative `w` or `h` stops that many cells before the right or bottom edge. The colour checks
are characters-independent and use palette tokens, never the `.ans` files.
