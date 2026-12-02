# Deviations from the handoff

## 1. Purpose

This file lists every intentional difference between modconductor and the design
handoff (`SPEC.md`, `RESPONSIVE.md`, `DATA.md`, `reference/*.js`, the snapshots in
`snapshots/`). The golden tests refer to it: at every snapshot size the panels must
match the `.txt` snapshots character for character, **except** live values and the
masked areas of section 3.

**The plan wins over the handoff** where they differ
(`docs/plan/modconductor.md`). A difference that is not listed here is a bug. A new
deviation is added here by the maintainer, or in a follow-up, never silently by the
issue that introduces it.

## 2. Intentional differences

"Golden impact" says what the golden tests do about it: *mask* (a rectangle of
section 3 is not compared), *none* (output identical in the frozen state), or
*live* (the value is live in the real app).

### 2.1 Chrome and keys

| Id | Handoff says | modconductor does | Why | Golden impact |
|----|--------------|-------------------|-----|---------------|
| D1 | Brand ` cli-mod ` (9 cells), title at column 10 | Brand ` modconductor ` (14 cells), title at column 15. The same truncation formula then gives different info strings: `maxw = max(0, W - x - (W >= 150 ? 76 : 12))` with `x` after the title plus one. For "Cydonian Sky" (18 ch): W=44 `· d…`, W=64 `· dubmood · FastTracker…`, W=96 and W=160 `· dubmood · FastTracker v2.00 · xm · 18 ch · 8 ins · 12…`, W=120/140/180 the full string | Plan decision *Binary / identity* | mask MD1 |
| D2 | Key hints are a fixed list (`space play`, `←/→ order`, `↑/↓ track`, `f fav`, `d delete`, `u undo`, `m mute ch`, `tab view`, `q quit`) | Hints follow focus: `space play`, `tab focus`, then the focused panel's keys (Playlist: `↑/↓ track`, `←/→ group`, `enter play`, `f fav`, `d delete`, `u undo`; Song map: `↑/↓ row`, `←/→ order`, `enter jump`, `m mute`, `s solo`, and `g group` / `g expand` only above 8 channels), then `/ search`, `r loop`, `shift+↑/↓ vol`, `shift+←/→ seek`, `q quit`. `esc clear` joins while a search filter is kept. The reference skip rule is unchanged: a pair that does not fit is skipped and the next one is tried, so `q quit` survives (at tiny widths, where `space play` does not fit but another pair does, that pair comes first). The tier label always wins: a label that does not fit is not drawn and then reserves no space | Plan decision *Key hints* | mask MD2 |
| D3 | No loop marker | `↻1` (acc) in the two cells after the `[ \|\| ]` button while loop-song is on. The button never moves | Loop-song (`r`) needs a visible state | none (loop is off in the frozen state) |
| D4 | Focused panel border in `line` like the others | The focused panel's border is drawn in `acc` | Plan decision *Navigation* | none: the golden snapshots are text only and the colour spot checks do not cover borders |
| D5 | Map rows show no mute/solo state | Muted and soloed map rows get an `M` / `S` marker; muted rows are drawn faint | Mute and solo exist from the start | none (nothing muted in the frozen state) |
| D6 | `Tab` switches between the Conductor view and a pattern view; `--simple` starts a simple UI | `Tab` and `Shift+Tab` cycle the panel focus. There is no pattern view and no `--simple`; the legacy UIs are removed | Plan decision *Navigation* | none |
| D7 | Playback keys as in the reference | `Shift+↑/↓` volume, `Shift+←/→` seek ±5 s, `Space` pause, `/` search, `r` loop-song, `q` quit, `s` solo; `←/→` mean *format group* in the Playlist and *order* in the Song map; `m` mutes the selected map row or group; `i` toggles the Instruments mode and `I` hides empty unnamed slots (D23, D25). `+`/`-` and `<`/`>` stay as hidden fallbacks for terminals that do not report Shift+arrows | Plan decisions *Navigation*, *Search* | none |
| D8 | Header: `· artist · tracker · fmt · N ch · N ins · N pat`, always with all separators | Empty fields are skipped, so the line never shows `·  ·`. Text that shows nothing (control characters, zero-width marks) counts as empty. The title itself is truncated with `…` so that title plus info never pass `W-12` (`W-76` from 150 columns); the button and the right-hand block are never overwritten | Robustness against odd metadata | none for the snapshot song; MD1 masks the area |
| D9 | No error display | While the player reports an error, a chip `! audio device error · retrying` (device failure) or `! playback error` (render failure) is drawn in the `warn` token. It sits right of the info text and left of the right-hand items, with one blank cell before them, and has priority over the title and the info text, which are truncated to make room | Player error state (#69) | none (no error in the frozen state) |
| D10 | Text width is not specified (the reference counts characters) | Header and hint text is measured in display cells, not bytes (`←/→` is 3 cells; East Asian wide glyphs take 2 cells; combining marks take none; control characters are drawn as spaces). See also 5 | Correct truncation of real metadata | none (ASCII and Latin output is unchanged) |

### 2.2 Playlist, search, favourites

| Id | Handoff says | modconductor does | Why | Golden impact |
|----|--------------|-------------------|-----|---------------|
| D11 | `/ search` is a static hint | Real search: while typing, the input replaces the tabs line; the match count shows in the tab; `Enter` keeps the filter, `Esc` clears it, `Ctrl+U` erases. The hints while typing are `type filter`, `enter keep`, `esc clear`, `ctrl+u erase`, `↑/↓ track` | Plan decision *Search* | none (no search in the frozen state) |
| D12 | Favourites are a UI-only list | Favourites live in `~/.config/modconductor/favorites` (one absolute path per line, XDG-aware). They are saved soon after each change and when the window closes, and merged across instances (#68, #75) | Plan *Library / Session / Settings* | none |
| D13 | The undo footer shows a fixed `removed 1` | `removed N` shows the depth of the undo stack | Several deletions can be undone | none (no deletions in the frozen state) |

### 2.3 Data

| Id | Handoff says | modconductor does | Why | Golden impact |
|----|--------------|-------------------|-----|---------------|
| D14 | Channel pan from the VU ratio (DATA.md) | Pan from libopenmpt `interactive2::get_channel_panning` (-1..1, `x = (p+1)/2`) | Real pan, not an estimate | live |
| D15 | Instrument sparklines come from a hand-written XM parser | Sparklines and envelopes come from libxmp for all formats | One path for every module format | none |
| D16 | Order start times from the reference's own simulation | Order start times from libopenmpt `get_time_at_position` | libopenmpt is the source of truth for timing | the transport row is a structural check, see L1 |
| D17 | The timeline stops at a speed-0 effect (`F00`) in MOD/XM | libopenmpt 0.8 ignores speed 0 in MOD and XM (as for S3M/IT `A00`), so the timeline only stops there when libopenmpt has no later position. For the test song the total is 3:12 (192.8 s), not the reference's 3:00 | Follows libopenmpt 0.8 (#49, #50) | the transport row is a structural check (L1); the analysis test allows 15 s |
| D18 | Tracker name `FastTracker v2.00` | libopenmpt 0.8 reports `FastTracker 2 or compatible` for the test song. `analysis_tests` checks only the prefix | Metadata comes from libopenmpt | the golden header text is under MD1 |
| D19 | Pulse bars use a fixed denominator | The bar denominator is `ceil(pattern_rows/16)`, at least 1 (#55) | Patterns with other lengths | none |
| D20 | Test modules are available as files | `tests/support/make_module` has no XM generator yet; song-dependent tests need `MODCONDUCTOR_TEST_SONG` | Tooling gap, not a behaviour difference | song tests skip without the variable |

### 2.4 Layout documentation

| Id | Handoff says | modconductor does | Why | Golden impact |
|----|--------------|-------------------|-----|---------------|
| D21 | RESPONSIVE.md: cols 110-111 at 60 rows give tier T2 | `computeLayout` is a verbatim port of `layoutcore.js`: those sizes give **T4** | The reference code differs from the prose; `layout_tests` pins the code | none |
| D22 | RESPONSIVE.md: T5 below a given height | Tier **T5** also covers rows 7-15, as in `layoutcore.js` | Same | none |

### 2.5 Instruments panel (#58, #60, #62, #64)

| Id | Handoff says | modconductor does | Why | Golden impact |
|----|--------------|-------------------|-----|---------------|
| D23 | No Instruments mode toggle | Right-label click or `i` switches between full and compact, per song | Dense modules | none (default output unchanged) |
| D24 | No scrolling on overflow | A scrollbar and the mouse wheel scroll the list on overflow; the footer is hidden while the scrollbar shows | Modules with many instruments | none |
| D25 | Every slot is listed | `I` hides empty unnamed slots (saved as `instruments.hide_empty`) | Same | none |
| D26 | A named sample-less row has a blank wave placeholder | In card mode **every** sample-less row (named or unnamed) is drawn as a card's line 1: the number, then the name aligned with the card names (no wave column), then the card meter. Compact mode keeps `······` | Less noise | none |
| D27 | `(unnamed)` is drawn in `dim` | Every `(unnamed)` text in the Instruments panel is drawn in `mix(pal::dim, pal::faint, 0.65)`. The layout is unchanged | Unnamed slots recede (this replaces the 0.5 of #63) | changes that text colour on cards 02-08 of the test song; characters unchanged |

The hint row does not mention `i` and `I`: they are global, not tied to a focused
panel, and the row is crowded. They are listed in D7.

### 2.6 Audio thread

| Id | Handoff says | modconductor does | Why | Golden impact |
|----|--------------|-------------------|-----|---------------|
| D28 | (not covered) | **Audio-thread allocation at the loop point, loop-song only.** With loop-song on (`r`), libopenmpt allocates once inside `read_interleaved_stereo` each time the song wraps to its restart position (it rebuilds its played-rows table). The Player cannot avoid this. Player code itself adds no allocation at the wrap or anywhere else in steady state, and `player_tests` checks that the audio thread allocates exactly as often as a bare libopenmpt read loop. In the default next-song mode no wrap happens, because the next song is loaded off the audio thread | Accepted by the maintainer (#2, PR #35) | none |

### 2.7 Metadata

| Id | Handoff says | modconductor does | Why | Golden impact |
|----|--------------|-------------------|-----|---------------|
| D29 | The now-playing card reads `dubmood · xm · 18 ch · 125 bpm` | The artist comes only from the module's metadata (`get_metadata("artist")`). XM and MOD have no artist field, so for them the card shows `xm · 18 ch · 125 bpm`, and the playlist line 2 and the header show no artist either. No fallback is guessed (maintainer decision, #77) | Formats without an artist field | mask LA1: the card meta line is masked and checked structurally (`checkCardMetaLine`) instead of injecting an artist (#77); the seed playlist keeps its fixture artists |

## 3. Golden masks

The golden harness (`tests/golden/masks.cpp`, table `masks()`) compares every region
at all 7 sizes for 4ch and 18ch, except these rectangles. This section is the same
table. Coordinates are in cells, relative to the region's bounds (the whole screen for
chrome); `W` and `H` are the screen size; `len(tierLabel)` is the display width of e.g.
`T4 · no stereo stage`. A negative `x` or `y` counts from the right or bottom edge; a
negative `w` or `h` stops that many cells before the right or bottom edge.

### 3.1 Chrome

| Id | Region | Where | Sizes | Why |
|----|--------|-------|-------|-----|
| MD1 | chrome | row 0, columns `[0, W-12)` for W < 150, `[0, W-76)` for W >= 150. Covers the brand, the title and the truncated info. The right-hand block and `[ \|\| ]` are compared, because they are deterministic in the frozen golden state | all 7 | D1 (brand shift) |
| MD2 | chrome | row H-1, columns `[0, W-1-len(tierLabel))`. The tier label is compared | all 7 | D2 (hints follow focus) |
| L1 | chrome | row H-2 (transport), replaced by a structural check: 16 order ticks, `m:ss` at x=1 and the total at x=W-6, the playhead at the frozen position, one `┃` for the current order unless covered | all 7 | live transport (D16, D17) |

The MD2 widths are `16, 44, 75, 106, 124, 142, 170` for T6 to T0:

| Size | Tier | W | MD1 columns | MD2 columns |
|------|------|---|-------------|-------------|
| 44x18 | T6 | 44 | `[0, 32)` | `[0, 16)` |
| 64x22 | T5 | 64 | `[0, 52)` | `[0, 44)` |
| 96x32 | T4 | 96 | `[0, 84)` | `[0, 75)` |
| 120x30 | T3 | 120 | `[0, 108)` | `[0, 106)` |
| 140x44 | T2 | 140 | `[0, 128)` | `[0, 124)` |
| 160x48 | T1 | 160 | `[0, 84)` | `[0, 142)` |
| 180x54 | T0 | 180 | `[0, 104)` | `[0, 170)` |

### 3.2 Panels (live values and D29)

| Id | Region | Where | Variant, sizes | Why |
|----|--------|-------|----------------|-----|
| LP1 | playlist | `{x: W_box-8, y: 5, w: 4, h: 1}`: the playing entry's length | both, all 7 | the seed says `3:00`, the real song is longer (live) |
| LA1 | now_playing | `{x: 2, y: 3, w: -2, h: 1}`: the card meta line | both, all 7 | D29: no artist for XM, so the text shifts left and a prefix mask cannot keep the rest aligned. `checkCardMetaLine` compares the line instead: the snapshot line without `dubmood · ` must equal the render (a prefix match when the snapshot is cut with `…`) |
| LC1 | now_playing | `{x: 1, y: 4, w: -1, h: 1}`: progress bar fill | both, all 7 | live position, real length |
| LC2 | now_playing | `{x: 2, y: 5, w: 11, h: 1}`: elapsed / total time | both, all 7 | live |
| LC3 | now_playing | 4ch: `{x: 7, y: 6, w: 20, h: 4}` meter bars and `{x: 29, y: 6, w: 3, h: 4}` meter notes; 18ch: `{x: 1, y: 6, w: -1, h: 2}` strip peaks and bars | T2, T1, T0 (meters exist from 32 playlist rows) | live levels and notes |
| LI1 | instruments | the meter fill column `{x: -8, w: 6}`, clamped to the box interior. Compact: `y: 1, h: 8` (the 8 instrument rows). Card mode: one row per card, `y: 1 + 3n` for n = 0..7, `h: 1` (the name row) | both, all 7. Card mode at 180x54 (both) and 160x48 (18ch) | live meters; the other lines of a card (sparkline, `N smp`, channels, hits) are compared |
| LS1 | stage | `{x: 1, y: 1, w: -1, h: -4}` (4ch) or `h: -5` (18ch): the bars | both, all 7 | live pan and level |
| LS2 | stage | `{x: 1, y: -3, w: -1, h: 2}` (4ch) or `{y: -4, h: 3}` (18ch): the labels below the axis | both, all 7 | live pan; the axis row (`L`, `┼`, `R`) is compared |
| LH2 | harmony | `{x: 1, y: -5, w: -1, h: 3}`: the pitch-class bars | both, all 7 | live notes; the `C  C# D ...` row, the chord glyph and the chord line are compared (the timeline replay makes them deterministic) |
| LP3 | pulse | the drum cells `{x: 5 + 8d, y: 10, w: 2, h: 1}`, d = 0..2 (4ch) or 0..3 (18ch) | both, T1 and T0 (the drum label row exists from T1) | live `instLevel`; the labels `05 06 07 08` are compared |
| LL1 | log | `{x: 1, y: 1, w: -1, h: -1}`: the entries | both, all 7 | the harness replays the timeline, which differs from the reference simulation in times and in which effects fire; the title and the right label are compared |

The golden render also uses a LiveTracker that has heard every row of the timeline up
to order 07 row 0B, so Harmony, Stage and the log have real content.

### 3.3 Colour checks

The static colour spot checks use palette tokens, never the `.ans` files: box borders
`line` (the focused Playlist box `acc`), panel titles `acc`, top-border right labels
`dim`, header row background `head`. The header check skips the brand chip: the
leading run of `acc` background on row 0 (the 14 cells of ` modconductor `, D1). The
chip has the `acc` background by design, and its width differs from the reference
brand. `(unnamed)` in the Instruments box must be `mix(pal::dim, pal::faint, 0.65)`
(D27).

`chrome_tests` checks the chrome rows independently of the song: with the reference
brand ` cli-mod ` and the reference hint list it reproduces row 0 and row H-1 of all
14 snapshots exactly, and with ` modconductor ` it checks the info strings of D1.

## 4. Colour fallback

Colours come from the palette tokens. With truecolor they are drawn as is. When
FTXUI reports a 256-colour terminal (`COLORTERM` unset and `TERM=xterm-256color`, or
tmux without RGB), `GridNode` maps every colour to an xterm-256 index:

- a palette token uses its own fixed index (table below);
- any other colour (the results of `mix` and `fade`, which quantise to 1/20, so
  few distinct values occur) uses the nearest of indices 16-255 by a "redmean"
  distance, through a small per-thread cache.

A plain nearest match merges `bg` and `head` (both on 233) and can merge `sel` into
its neighbours; the strip would disappear. The dark tokens are therefore pinned to
distinct, ordered greys.

| Token | Hex | xterm-256 index | Index colour |
|-------|-----|-----------------|--------------|
| `bg` | `#0B0C12` | 232 | `#080808` |
| `head` | `#12141D` | 233 | `#121212` |
| `sel` | `#1B1F2E` | 234 | `#1c1c1c` |
| `blk` | `#232636` | 235 | `#262626` |
| `line` | `#2A2E42` | 236 | `#303030` |
| `faint` | `#3A3F58` | 238 | `#444444` |
| `dim` | `#8A8FA6` | 245 | `#8a8a8a` |
| `key` | `#C9CCDA` | 251 | `#c6c6c6` |
| `fg` | `#D6D8E4` | 188 | `#d7d7d7` |
| `hi` | `#F4F5FA` | 255 | `#eeeeee` |
| `acc` | `#7FD6C2` | 115 | `#87d7af` |
| `fav` | `#E9C65C` | 185 | `#d7d75f` |
| `warn` | `#EE8A72` | 209 (nearest) | `#ff875f` |
| instrument 1 (= `acc`) | `#7FD6C2` | 115 | `#87d7af` |
| instrument 2 | `#EE8A72` | 209 | `#ff875f` |
| instrument 3 | `#B49CF0` | 147 | `#afafff` |
| instrument 4 | `#67C6EE` | 81 | `#5fd7ff` |
| instrument 5 (= `fav`) | `#E9C65C` | 185 | `#d7d75f` |
| instrument 6 | `#9FD27A` | 150 | `#afd787` |
| instrument 7 | `#F07A9A` | 210 | `#ff8787` |
| instrument 8 | `#F0A85C` | 215 | `#ffaf5f` |

`palette_tests` checks that `bg`/`head`, `bg`/`sel`, `head`/`sel`, `bg`/`line`,
`line`/`faint`, `faint`/`dim` and `sel`/`mix(bg, hi, .25)` map to different indices,
that the eight instrument colours map to eight different indices, and that
the grey tokens keep their luminance order.

16-colour and monochrome terminals are **best effort**: FTXUI's own downgrade is
used and nothing is designed or tested for them.

## 5. Glyphs outside box drawing, block elements and ASCII

All of these are single-width (one cell) in a truecolor terminal and in tmux.

| Glyph | Use | Source |
|-------|-----|--------|
| `·` | separators in the header, tier labels, empty note cells | handoff |
| `×` | delete marker | handoff |
| `…` | truncation | handoff |
| `‹` `›` | scroll and nav arrows | handoff |
| `▲` `▼` | scrollbar arrows | handoff |
| `←` `→` `↑` `↓` | key hints (`←/→`, `↑/↓`, `shift+↑/↓`) | handoff |
| `↻` | loop marker `↻1` | plan |

No emoji and no braille are used. Text from module metadata is the exception: it
can contain any character. `CellGrid::text` therefore treats East Asian Wide and
Fullwidth glyphs as two cells (the second cell is a continuation cell that
`GridNode` writes as an empty string, FTXUI's own convention), drops zero-width
combining marks, and draws control characters (U+0000-001F, U+007F-009F) as spaces.
Truncation with `…` never splits a wide glyph.

## 6. Scope notes and declined follow-ups (#23)

Edits outside the issue's file list: `src/ui/panels/playlist.cpp` (the code-point
count uses `displayWidth`; the search-slot ellipsis loop is wide-glyph aware) and
`src/ui/text_input.cpp` (wide-glyph aware `draw`). Both follow directly from the
two-cell wide-glyph model in `CellGrid::text`; leaving them would draw wide
characters wrongly in the search slot. They are minimal and flagged here for the
maintainer.

Hint row, two deliberate readings of the issue text:
- "space play is the first pair whenever any pair fits" holds in list order. The row
  uses the reference skip-and-continue rule, so at a width where only `q quit` fits
  (for example 12 columns) `q quit` is shown instead of dropping it (see D2).
- A tier label that does not fit (label length >= width - 2) is not drawn and
  reserves no space, so the hints can use the room. The reference loop reserves it
  and would show no hints.

Folded-in follow-up notes, declined in this issue:
- Mouse drag capture that stays active when the Release event is lost (#11): needs
  changes in the app event loop, outside this issue's files. Follow-up.
- GCC `-Wmismatched-new-delete` pragma in `tests/live_tracker_tests.cpp`: unrelated test
  file, outside scope.
- Missing test for `resetCursorOnNewSong` in `App::tick` and the mis-indented
  `kMapCursor` line in `song_map.cpp` (#48): `app` and the song-map panel are not in
  this issue's files. Follow-up.
- CPU check under heavy mouse movement (FTXUI rewrites the whole frame per event,
  #11), the Shift-arrow result in VTE and xterm, and the manual 256-colour and tmux
  checks: need an interactive terminal session and are left to the maintainer's manual
  pass.
