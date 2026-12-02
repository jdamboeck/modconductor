# Designer reply 01: effects editor ("Pedalboard")

Reply to [01-effects-editor.md](01-effects-editor.md). The chosen direction is **B: Pedalboard**. The
editor docks under the song map. The map shrinks to fit its rows and keeps playing, and it picks the
group target. Assets are in [01-effects-editor/](01-effects-editor/):

- `snapshots/{4ch,18ch}/<cols>x<rows>_<tier>_<state>.{txt,ans}`: 7 sizes × 9 states × 2 songs.
  States: `open`, `slider`, `reorder`, `bypass`, `group-target`, `master`, `empty`, `add`, `badges`.
  `badges` shows the dashboard with the editor closed, so the song-map and now-playing badges are
  visible.
- `reference/effects_editor.js`: `pEffectsEditor(g, E, hits, b, cmp)`, `adjustEffectsLayout(cmp, L)`,
  `effectsEditorKey(cmp, e)`, the song map with badges, and the effects model used in the snapshots.

Every snapshot shows the v6 moment: about 15 s into Cydonian Sky, order 07, row 0B. The 4ch
snapshots are a 4-channel cut of the song (channels 1, 4, 5 and 17). With no D-break in those
channels, the clock reads 1:19 instead of 1:06.

## Answers to the open questions

1. **A docked panel, not an overlay.** While you tweak, you keep seeing the song map: its playhead,
   the selected row (which *is* the target), and the badges updating as you add or bypass effects. The
   bottom panels (instruments, stage, harmony, pulse, log) step aside while the editor is open and come
   back when it closes. An overlay would either hide the map or need its own target list, and that
   list would then compete with the map selection.
2. **T5 and T6.** At T5 the editor takes the lower part of the main area. If the map then has room for
   its rows (4ch), they stay the target picker. If it collapses to the one-line summary (18ch), the
   editor's target tab cycles groups itself: click it, or use `‹ ›`. At T6 there is no main area, so
   the editor replaces the playlist's list. The now-playing card stays. The target tabs (`master` and
   a group with `‹ ›`) work without a map. Master is never the only option.
3. **Stem and CPU cost: shown, kept small.** The editor's last line shows the signal path, then
   `stems N` (group chains with at least one active effect = extra decoding instances) and an 8-cell
   load bar with a percentage. Below 70 % the bar is `acc`; at 70 % or more it turns `warn`. The
   number should come from the CPU check in issue 8.2. The snapshots use a placeholder estimate. Below
   70 columns the cost is hidden; the path stays.

## SPEC.md section: Effects editor

### Opening, closing, focus

- `e` opens the editor (it replaces the temporary preset cycler). Esc closes it. If the add picker is
  open, the first Esc cancels the picker.
- On open, focus moves to the editor. The panel that had focus before is remembered and gets focus
  back on close.
- While the editor is open, `Tab` / `Shift+Tab` cycle **Playlist → Song map → Effects**, or
  **Playlist → Effects** when the map is hidden. A click inside a box focuses it. The focused box has
  an `acc` border.
- The target follows the **song-map selection**. With the map focused, `↑↓` moves the target row
  and the editor follows live. `t` (or the tabs) switches between `master` and the row.
- `g` (switch between groups and single channels) keeps the target on the row that contains the
  first channel of the previously selected row. A group target `5-12` becomes `ch05` when expanded;
  `ch07` becomes `5-12` when grouped. The target can never point at a row that no longer exists.
- The editor can't open without a loaded song. `e` then shows `load a song first` in the hint row.
  It does open at T6.
- Keys the editor doesn't claim keep their global meaning: Space, `Shift+↑↓` volume, `Shift+←→` seek,
  `q`, `r`.

### Layout

A box titled `Effects`. Its border is `acc` when the editor has focus, `line` otherwise. At ≥70 columns
the right side of the border says `changes apply live`. That is the only persistence cue: no save
button, no dirty state.

1. **Target row:** `target  [ master ]  ██ [ 5-12 · 8 ch ]  < follows the song-map row (↑↓)`. The
   active tab is inverted (bg on `acc`). `██` is the group's instrument colour. When the map can't pick
   the target (T6, or the map as a summary), `‹ ›` follow the row tab to cycle groups.
2. **Pedalboard** (full mode: box ≥18 rows and ≥60 columns):
   `IN ──> [pedal] ──> [pedal] ──> ╎ add ╎ ──> MASTER` (`──> OUT` on the master chain).
   - Each pedal is a 6-row box, 16 to 22 columns wide.
     - Title: `n name`, using the effect's position in the chain.
     - Row 1: a live sparkline across the pedal in the target colour.
     - Rows 2 and 3: the first two parameters (`label … value unit`).
     - Row 4: the footswitch `[ ON  ]` (bg = target colour) and `x` to remove.
   - **Bypassed** pedals use dashed sides and bottom (`╎`, `╌`), put the name in parentheses
     `(echo)`, draw a flat sparkline in `faint` and show the footswitch as `[ BYP ]` in `dim` on `blk`.
     That's readable without colour.
   - The **selected** pedal gets an `acc` border (or `fg` when the editor isn't focused). While
     **moving**, the border is `move` and a `<>` sits on the footswitch row.
   - Pedals that don't fit scroll horizontally around the selection, with `‹` and `›` at the cut ends.
3. **Faders** for the selected pedal, under the board:
   - Header: `CHORUS · BUILTIN  detuned doubling`, plus `· bypassed` when it is.
   - One column per parameter, 12 wide, up to 9 rows tall: label on top, a 2-cell bar of `▁…█` in
     eighths over a `│` track, and `-` ticks either side at the **default**.
   - The value goes underneath, in `hi` when it differs from the default and `dim` when it matches. A
     `[0]` reset button appears only when it differs.
   - The selected parameter's column gets the `sel` background.
4. **Compact mode** (box under 18 rows or under 60 columns):
   - The chain is one line, ` 1 chorus on ─> 2 (echo) byp ─> + `, with the selected pedal inverted
     (bg `acc`, or `move` while moving).
   - Parameters become horizontal sliders, one per line: label (9 columns), then a track (`━` up to the
     value in the target colour, `─` after it), `┆` at the default, `█` for the knob, then the value
     and `[0]`.
5. **Signal line** (last line): `5-12 · 8 ch > chorus > (echo) > master`, then `stems 2  cpu ██░░░░░░ 24%`
   on the right. Hidden at T6.
6. **Empty state:** a dashed slot `╎ + add pedal ╎` between `IN ──>` and `──> OUT`, then two lines:
   `No pedals on 5-12 yet. Press a or click + add pedal.` and what the chain does.
7. **Add picker:** an `ADD A PEDAL` line of chips, one per registry entry, with the highlighted one on
   `acc`. Under it: the description and `←→ pick · enter add · esc cancel`. The new effect goes in
   after the selected pedal (or first, in an empty chain) and becomes selected.

### Values

- Fine step = max(ParamSpec step, 1 % of the range). Coarse = 10 % of the range.
- Printed digits: integers when the step is ≥ 1; otherwise 0 decimals for ranges ≥ 100, 1 for ranges
  ≥ 10, and 2 below that. The unit follows after a space (`0.80 Hz`, `375 ms`, `35 %`).
- Mouse: click on a fader or slider sets the value at that point, and dragging follows the pointer
  (vertical faders map top = max). The wheel adds or subtracts one fine step. Clicking `[0]` resets.

### Keys (editor focused)

| key | action |
|---|---|
| `←` `→` | select pedal |
| `↑` `↓` | select parameter |
| `+` / `-` | value up / down one fine step |
| `PgUp` / `PgDn` | value up / down one coarse step |
| `0` | reset to default |
| `b` | bypass / enable the selected pedal |
| `a` | add a pedal (picker: `←→`, `Enter`, `Esc`) |
| `Del` / `Backspace` | remove the selected pedal |
| `<` / `>` | move the selected pedal left / right |
| `t` | switch target: master / song-map row |
| `Tab` / `Shift+Tab` | focus Playlist → Song map → Effects |
| `Esc` | close (focus returns) |

`←→` / `↑↓` mean "pedal" and "parameter" only while the editor has focus. With the song map
focused they keep their song-map meaning, which retargets the editor.

### Hit areas

| element | area | action |
|---|---|---|
| `Effects` title | 9 cells on the top border | focus the editor |
| `[ master ]` tab | its text | target = master |
| row tab `[ 5-12 · 8 ch ]` | its text | target = row (cycles groups when there are no map rows) |
| `‹` `›` | 1 cell each | previous / next group (T6, summary map) |
| pedal sparkline row | the pedal's inside, row 1 | select it |
| pedal top border | the pedal's width | press and drag sideways to reorder |
| footswitch | 7 cells | bypass / enable |
| `x` on a pedal | 1 cell | remove |
| `╎ add ╎` slot | 7 cells | open the add picker |
| add-picker chip | each chip | add that effect |
| fader column | label row | select the parameter |
| fader bar | 4 × height | click / drag sets the value; wheel steps it |
| slider (compact) | track width × 1 | click / drag sets the value; wheel steps it |
| `[0]` | 3 cells | reset to default |
| song-map row label | 6 cells | select the row (= target) |
| now-playing badge `~ master fx 1` | its text | open the editor on master |

### Badges

- **Song map:** `~` in `acc` = this row has a group chain with at least one active effect. `_` in
  `dim` = it has a chain, but every effect is bypassed. Same glyph, different meaning per symbol, not
  per colour. Placement, so the layout never moves:
  - row height ≥ 2: on the second label line, column X+6 (after `8ch`);
  - row height 1 and a label of 4 characters or fewer: column X+6;
  - row height 1 and a 5-character label (`13-14`): the marker column X+7, unless `M` or `S` is
    there. Mute and solo win, and the badge is dropped on that row.
  - The selected-row inversion paints under the badge; the glyph stays.
  - The summary row has no badge.
- **Now playing:** `~ master fx N` (or `_ master off`) right-aligned on the `NOW PLAYING` line.
  Click it to open the editor on master.

## RESPONSIVE impact

While the editor is open, `adjustEffectsLayout` runs after `computeLayout`:

```
hh = rows - 3; rowsN = mapRows(E)
eh = clamp(hh - (3 + rowsN), 12, 22)            // editor height
mh = max(4, min(hh - eh, 3 + rowsN * 3))        // map keeps up to 3 lines per row
if (hh - mh > 22) mh = hh - 22                  // editor never taller than 22
map  = { x: map.x, y: 1, w: map.w, h: mh }; inst/stage/harm/pulse/log removed
editor = { x: map.x, y: 1 + mh, w: map.w, h: hh - mh }
T6: editor = { x: 0, y: 1, w: cols, h: rows - 3 - 7 }  (above the now-playing card)
```

| size | tier | 4ch map / editor | 18ch map / editor | mode |
|---|---|---|---|---|
| 180×54 | T0 | 29 / 22 | 29 / 22 | pedals + faders |
| 160×48 | T1 | 23 / 22 | 23 / 22 | pedals + faders |
| 140×44 | T2 | 19 / 22 | 19 / 22 | pedals + faders |
| 120×30 | T3 | 7 / 20 | 10 / 17 | pedals + faders (4ch), compact (18ch) |
| 96×32 | T4 | 7 / 22 | 10 / 19 | pedals + faders |
| 64×22 | T5 | 7 / 12 | summary / 12 | compact |
| 44×18 | T6 | — / 8 | — / 8 | compact, no signal line |

Minimums: compact mode needs 8 rows × 40 columns, which the 40×16 terminal minimum always leaves.
Full mode needs 18 rows × 60 columns.

## New palette tokens

| token | hex | use |
|---|---|---|
| `move` | `#B49CF0` | a pedal being moved (border, chip, `<>`). Same value as `ICOL[3]`. |
| `warn` | `#EE8A72` | CPU load ≥ 70 % (also used by the export dialog for errors). Same value as `ICOL[2]`. |
