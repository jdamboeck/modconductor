# Golden tests

Compares one fixed-state frame of the Conductor with the reference screens in
`docs/design/snapshots/{4ch,18ch}/*.txt`, region by region, at the 7 snapshot
sizes (44x18 T6 ... 180x54 T0) for both variants: 14 ctest cases
`golden_<4ch|18ch>_<WxH>` from one executable, `golden_tests`.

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
prints the size, variant, region, row and column of each mismatch (the first
five per region) with the expected and the actual line and a caret, and writes
the render to `<build>/golden_out/<variant>/<WxH>.txt`.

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
  undo, no hover. `live = nullptr` until the LiveTracker (1.4) is wired.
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

This harness sets `chrome` to ready and every panel region to stub. Stage C
issues do **not** edit the table: they check their own region locally and in
their unit tests. **Issue 6.2 flips every panel region to ready** and adds or
narrows the live masks.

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

Characters only: colour spot checks come with 6.2.
