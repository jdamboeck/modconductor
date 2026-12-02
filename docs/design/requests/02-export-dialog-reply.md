# Designer reply 02: export dialog ("Centred form")

Reply to [02-export-dialog.md](02-export-dialog.md). The chosen direction is **A: Centred form**. One
compact dialog holds the settings. Once the export starts, the same box shows its progress, and you
can hide it so that progress continues in the header. Assets are in [02-export-dialog/](02-export-dialog/):

- `snapshots/{4ch,18ch}/<cols>x<rows>_<tier>_<state>.{txt,ans}`: 7 sizes × 11 states × 2 songs.
  States: `open`, `filename`, `folder`, `folder-browse`, `scope-favs`, `progress`, `hidden`,
  `confirm`, `error`, `unavailable`, `done`.
- `reference/export_dialog.js`: `pExportDialog`, `exportDialogKey`, `exportHeaderChip(W)`, the export
  model (formats, scopes, a mock job queue) and a mock folder tree for the browser.

Every snapshot shows the v6 moment (order 07, row 0B). The modelled build has **WAV and FLAC, but no
MP3** (LAME not found), so the unavailable case is visible everywhere. The playlist's favourites are
Cydonian Sky, Elysium and Second Reality, so the favourites scope holds 3 songs.

## Answers to the open questions

1. **Sample rate, MP3 bitrate, FLAC level: fixed and shown read-only.** One dim line under the
   format: `48 kHz · 16-bit · stereo` (WAV), `48 kHz · stereo · level 5` (FLAC),
   `320 kbps` (MP3). These are the old exporter's defaults, they are right for nearly every use, and
   three more controls wouldn't fit at T5/T6. If they are ever needed, they belong in the config file,
   not in this dialog.
2. **Default filename and folder.**
   - Filename: the source file's base name, lower-case with `_` (`cydonian_sky`). It is the field's
     placeholder, so typing replaces it.
   - Folder: the **last-used** folder. With none yet, the **song's own folder** if it is writable,
     otherwise the directory modconductor was started from.
   - Long paths are cut **from the left** with `…`, so the end of the path, the part that tells
     folders apart, always shows.
3. **Overwrite.** Ask, with **keep both** as the highlighted choice (the new file gets `_2`). The
   other choices are **overwrite** and **skip**. A checkbox `same choice for the rest of the queue`
   lets a multi-song export ask only once. The queue never overwrites silently.

## SPEC.md section: Export dialog

### Opening, closing, focus

- `x` opens the dialog. `x` while it is hidden reopens it, and `X` (shift) cancels everything from
  anywhere while jobs run.
- The dialog takes focus. The panel focused before is remembered and gets focus back on close.
  Playlist / Song map focus doesn't change underneath.
- **Esc**, in order: leave the filename field, then leave the folder browser, then close the dialog
  (in the form), hide it (while running), or go back (confirm and error states).
- **Can be hidden while jobs run:** yes (`h`, `Esc` or `[ Hide ]`). Progress then shows as a header
  chip and on the now-playing card.
- Playback, meters, the song map and the log keep running behind it. The dashboard is dimmed by 50 %,
  not blanked.
- The key-hint row shows the dialog's own keys for each phase (see Keys).

### Layout

A centred box, `min(cols - 2, 66)` wide, titled `Export` / `Export · choose a folder` / `Exporting` /
`File exists` / `Export problem` / `Export finished`. The border is `acc`, or `warn` in the error state.
At ≥50 columns a 10-column label column runs down the left, and the focused row's label is `acc` with
a `>` before it. Narrower, each label sits on its own line. Rows of the form:

1. **format:** radios `(o) WAV   ( ) FLAC   ( ) MP3`. An unavailable format is drawn in `faint`,
   can't be clicked, and `←→` skips it. The info line below names the fixed settings and the reason,
   e.g. `MP3 not in this build (needs LAME)`.
2. **file:** the shared `TextInput` style: background `blk`, `sel` when focused, an inverted `acc`
   cursor, and a placeholder in `dim`. The extension is a **fixed suffix** outside the field (`.wav`)
   and follows the format. In a multi-song scope the field becomes a read-only `{source name}` chip
   with `.wav one file per song`. Two songs with the same base name get `_2`, `_3`, and a line in `fav`
   says so.
3. **folder:** the path (cut from the left) plus `[ change ]`. Under it, three quick choices:
   `( ) next to the song  (o) last used  ( ) ~/exports` (the last one is the folder set in the config),
   plus `(o) chosen` after using the browser. `←→` cycles them; Enter or `[ change ]` opens the
   browser.
4. **effects:** `[x] apply effects` plus a note: `as heard: master + 2 group chains`, `dry: no
   effects`, or, when the song has no chains, the whole row in `faint` with `this song has no effects`.
5. **songs:** `(o) current 1   ( ) selected 1   ( ) favourites 3`. An empty scope is `faint` and can't
   be clicked or reached with `←→`. Under it, the resulting file name, or
   `3 files, one after another: …`.
6. **buttons:** `[ Export ]  [ Close ]`, right-aligned, plus the hint `x export · runs in the
   background`.

**Tight mode** (dialog under 19 rows, i.e. T5/T6): no blank lines, no info lines and no quick folder
choices. The folder row keeps its path and `[ change ]`.

### Folder browser

It replaces the form's body:
- A path field (same input style, always active): typing filters the folders below by prefix.
- A hint line: `type to jump · tab completes · enter or → opens · ← up`.
- Then the list: `use ~/music/mods/` (acc), `..`, every folder with a right-aligned note
  (`12 modules`, `read-only` in `faint`, which can't be opened or used), and `+ new folder` (acc).
- `[ Use this folder ]  [ Back ]` at the bottom.
- `Tab` completes to the longest common prefix, or opens the folder when only one matches.
- `Backspace` on an empty filter, or `←`, goes up a folder.
- `Esc` clears the filter first, then goes back to the form.

### Running

- The current song's title, with its % on the right.
- A per-job bar: `█` plus left-eighth partials (`▏▎▍▌▋▊▉`) in `acc` on `blk`.
- `elysium.wav · WAV · with effects`.
- `queue 2/3` with a queue bar and %.
- The job list:

  | marker | meaning |
  |---|---|
  | `+` | written (acc) |
  | `>` | running (hi, %) |
  | `!` | failed (warn) |
  | `-` | cancelled, partial file deleted (fav) |
  | `·` | waiting (dim) |

- Buttons: `[ Cancel song ] [ Cancel all ]  finished files stay  [ Hide ]`.

### Hidden

- **Header chip**, left of the play state: ` export 2/3 48% ` inverted on `acc`, followed by a 6-cell
  bar. The header's ord/pat/row details give way to it. Click or `x` reopens the dialog.
- **When it ends while hidden:** the chip turns into ` export done 2/3 ` (acc) or
  ` export failed · x ` (warn) and stays until clicked or `x` is pressed.
- **Now-playing card:** shows `exporting 48%` in place of the master-effects badge.

### Confirm (file exists)

`elysium.wav already exists in` plus the folder, then an explanation and the checkbox. Buttons
`[ o Overwrite ] [ k Keep both ] [ s Skip ]`; keep both is highlighted. Esc goes back to the form.

### Errors

| case | message | what you can do | queue |
|---|---|---|---|
| write failure (disk full, no permission, folder gone) | `! No space left on device` + `wrote 31.2 of 37.9 MB to …` + which file was deleted and which are kept | `[ r Retry ]` `[ s Skip song ]` `[ Cancel all ]`, Esc back | **pauses**: the next job would most likely fail the same way. Skipped songs count as failed. |
| format unavailable (e.g. a saved MP3 preference) | `! MP3 is not available in this build` + the reason | `[ Use WAV ]` `[ Use FLAC ]`. The choice is saved. | doesn't start |
| existing file | see Confirm | o / k / s, optionally for the rest | waits for the answer |
| a song fails to render (decode error) | the row turns `!` with its reason | none | **skips** to the next job and shows up in the summary |

### Done

`2 written  1 failed  0 cancelled  14.8 s`, `to <folder>`, the job list with markers, and
`[ Close ]  [ New export ]`. Enter or Esc closes; `n` starts a new export.

### Keys

| phase | keys |
|---|---|
| form | `Tab` / `Shift+Tab` and `↑↓` move between rows (format → file → folder → effects → songs → Export); `←→` change the row's choice; `Enter`: file → edit, folder → browser, effects → toggle, otherwise start; `Esc` close |
| filename field | `←→` cursor, `Backspace`, `Ctrl+U` clear, `Enter` / `Esc` leave the field |
| folder browser | type to filter, `Tab` complete, `↑↓` move, `Enter` / `→` open or use, `←` / `Backspace` (empty filter) up, `+` new folder, `Esc` clear filter / back |
| running | `c` cancel song, `X` cancel all, `h` / `Esc` hide |
| confirm | `o` overwrite, `k` keep both, `s` skip, `Esc` back |
| error | write failure: `r` retry, `s` skip, `X` cancel all, `Esc` back; format unavailable: the two buttons, `Esc` back |
| done | `Enter` / `Esc` close, `n` new export |
| global (dialog closed) | `x` open / reopen, `X` cancel all while running |

`Space` stays play/pause everywhere. Checkboxes and radios use `Enter` and `←→` instead.

### Hit areas

| element | area | action |
|---|---|---|
| format radio | its label (available only) | choose the format |
| filename field | field width | focus and edit |
| folder `[ change ]` | button | open the browser |
| quick folder radio | its label | choose that folder |
| effects checkbox | its label | toggle |
| scope radio | its label (non-empty only) | choose the scope |
| `[ Export ]` `[ Close ]` | buttons | start / close |
| browser row | the whole row (except read-only) | use / up / open / new folder |
| `[ Use this folder ]` `[ Back ]` | buttons | use / back |
| `[ Cancel song ]` `[ Cancel all ]` `[ Hide ]` | buttons | as named |
| confirm and error buttons | buttons | as named |
| header chip | its width | reopen the dialog |

## RESPONSIVE impact

The dialog is an overlay, so the dashboard layout doesn't change.

| size | tier | dialog (form) | notes |
|---|---|---|---|
| 180×54 · 160×48 · 140×44 | T0–T2 | 66 × 23 | label column, info lines, quick folder choices |
| 120×30 · 96×32 | T3–T4 | 66 × 23 | full form |
| 64×22 | T5 | 62 × 18 | tight mode |
| 44×18 | T6 | 42 × 14 | tight mode, labels on their own lines, scope radios wrap |

Running: 12 + min(jobs, 6) rows. Done: 11 + min(jobs, 6). Browser: 20. All are capped at `rows - 4`.
The minimum is the app's own 40×16, which still shows every control in tight mode. There is no
"too small" state.

## New palette tokens

| token | hex | use |
|---|---|---|
| `warn` | `#EE8A72` | error border and messages, `!` failed jobs, ` export failed ` chip. Same value as `ICOL[2]`; shared with reply 01. |

Cancelled jobs and the same-name note reuse `fav` (`#E9C65C`).
