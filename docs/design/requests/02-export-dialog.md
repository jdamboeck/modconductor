# Designer brief 02: export dialog

Request to the designer of the v6 "Conductor" handoff. This is the brief for the
**export dialog** of modconductor, a terminal tracker-module player (MOD/XM/S3M/IT and
more). You have the v6 handoff but have not read the implementation plan, so the facts you
need are quoted here. The full plan is
[docs/plan/modconductor.md](../../plan/modconductor.md) (sections
[Designer briefs](../../plan/modconductor.md#designer-briefs-written-in-m0-implemented-last),
[Export](../../plan/modconductor.md#export),
[Decisions](../../plan/modconductor.md#decisions-agreed-interactively) and
[Input](../../plan/modconductor.md#input)).

Your reply unblocks implementation issue 9.2 (the dialog is built last, from your reply).

## Context

### The v6 handoff

- [docs/design/CLAUDE.md](../CLAUDE.md#constraints): constraints
- [SPEC.md: Palette](../SPEC.md#palette), [SPEC.md: Chrome](../SPEC.md#chrome),
  [SPEC.md: Playlist](../SPEC.md#playlist-left-full-height-never-removed) (selection,
  favourites)
- [RESPONSIVE.md: Algorithm](../RESPONSIVE.md#algorithm)
- The `Grid` API in `docs/design/reference/engine.js` (`set / text / rtext / fill /
  bgfill / box`, `PAL`, `mix`, `fade`) and the style of `docs/design/reference/panels.js`.

### What changed since v6

- **Conductor is the only view.** There is no pattern view, no Tab view switching and no
  simple mode.
- The brand in the header is now ` modconductor ` (it was ` cli-mod `).
- **Focus model:** Tab / Shift+Tab (or a click inside a box) cycle focus between the
  **Playlist** and the **Song map**. The focused border is drawn in `acc`. The key hints
  row follows the focus: global keys plus the focused panel's keys, dropped from the right,
  with the tier label always kept.
- The playlist has a search input on `/` (live filter, Enter keeps the filter, Esc clears
  it). The export filename field uses the same input style.

### Agreed keys

| Key | Action |
|---|---|
| Space | pause / resume |
| arrows | Playlist: up/down entry, left/right format group. Song map: up/down channel or group, left/right order |
| Shift+up/down | volume |
| Shift+left/right | seek by 5 s |
| Enter | Playlist: play. Song map: jump to order |
| `/` | playlist search |
| Esc | clear search (in the dialog: close or cancel; see Requirements) |
| `r` | toggle loop-song |
| `q` | quit |
| `f` `d` `u` | playlist: favourite, delete, undo |
| `g` `m` `s` | song map: group mode, mute, solo |

**The key that opens the export dialog is not decided. Please propose one** that does not
collide with the keys above.

### Palette tokens

| token | hex | use |
|---|---|---|
| `bg` | `#0B0C12` | background |
| `fg` | `#D6D8E4` | normal text |
| `hi` | `#F4F5FA` | emphasis, playhead, current item |
| `dim` | `#8A8FA6` | secondary text |
| `faint` | `#3A3F58` | decoration only, never text people must read |
| `line` | `#2A2E42` | box borders, empty bar cells |
| `acc` | `#7FD6C2` | titles, progress, selection, active beat |
| `sel` | `#1B1F2E` | selected-row background |
| `head` | `#12141D` | header strip background |
| `fav` | `#E9C65C` | a set favourite `*` |
| `key` | `#C9CCDA` | key caps |
| `blk` | `#232636` | block-font fill |

Instrument colours, cycling by `(n-1) % 8`:
`#7FD6C2 #EE8A72 #B49CF0 #67C6EE #E9C65C #9FD27A #F07A9A #F0A85C`.

### Constraints

- An **exact character grid**: layout depends only on cols x rows (and the number of map
  rows). Box drawing, block elements (`█▓▒░▀▄▁▂▃▄▅▆▇`) and ASCII only. **No emoji, no
  braille.** Colours only from the palette tokens above; any new token must be listed in
  your reply.
- **Full mouse support:** every control has a hit area (click, wheel where it applies).
- **7 tiers**, from the largest to the smallest size. Sizes and tier ids:

  | size (cols x rows) | tier |
  |---|---|
  | 180x54 | T0 |
  | 160x48 | T1 |
  | 140x44 | T2 |
  | 120x30 | T3 |
  | 96x32 | T4 |
  | 64x22 | T5 |
  | 44x18 | T6 |

  The smallest case is 44x18 at T6 (playlist only). The dialog must fit there too, or you
  state the minimum size and what is shown below it.
- Two song shapes: **4ch** (4 channels, 4 map rows) and **18ch** (18 channels, 7 grouped
  map rows). Every snapshot exists for both.
- **Playback continues while exporting.** Export runs in the background on separate
  libopenmpt instances, so the dashboard keeps updating (about 20 fps) and the audio
  never waits for the UI. The dialog must show live progress without blocking the
  dashboard behind it.

## Requirements

Behaviour and constraints only; the layout is yours.

### Format

- The list depends on the build: **WAV is always available**. **FLAC** needs libFLAC and
  **MP3** needs LAME at build time; each is compiled in only when found.
- Ask: **how does an unavailable format look** (hidden, shown dim and not selectable, with
  a reason)? Keep keyboard and mouse behaviour consistent for it.
- The previous exporter's defaults were 48 kHz, stereo, MP3 320 kbps, FLAC level 5.

### Filename

- A text field using the shared `TextInput` behaviour: UTF-8 line editing, Left/Right to
  move the cursor, Backspace, Ctrl+U to clear the line. Use the **same input style as the
  playlist search** (cursor, placeholder, focus colour).
- The extension follows the chosen format. Say whether the extension is shown inside the
  field or as a fixed suffix.

### Apply effects

- A toggle: render **through the song's effect chain** (master and channel-group effects
  as heard) or **dry**. Show the current state clearly, including when the song has no
  effects set.

### Scope

- **Current** (the playing song), **selected** (the playlist selection), or
  **favourites** (all songs with `fav` set).
- Show how many songs the scope contains. Disable and explain a scope that is empty.
- For multi-song scopes the filename field becomes a **name pattern or directory**, not a
  single name. Propose how the output name is derived per song (for example the source
  file's base name plus the format extension) and how a collision between two songs is
  shown.
- Jobs run **one after another**, in playlist order.

### Progress and cancel

- **Progress per job**: the current song name and a bar or percentage (a bar made from
  block elements, in `acc` on `line`).
- **Progress across the queue**, in the form `2/5`.
- **Cancel the current job** (skip to the next) and **cancel all jobs**. Cancelling must
  be reachable by key and by mouse, and must say what was kept (a cancelled file is
  deleted, finished ones stay).
- Export runs on its own thread; progress arrives through atomics, so the display may be
  updated at the normal frame rate.

### Error state

Design these distinct cases, with a message, what the user can do, and how they leave it:

- **write failure** (disk full, no permission, bad directory),
- **format unavailable** (for example a saved preference for MP3 in a build without LAME),
- **existing file** (see overwrite confirmation in the open questions).

For a multi-song queue, say whether an error stops the queue or skips to the next job, and
how failed jobs show in the summary.

### Done / summary

- A finished state: how many songs were written, how many failed or were cancelled, the
  destination, and the time taken. Keys to close it and, optionally, to start another
  export.

### Closing while jobs run

Decide and design whether the dialog **can be closed while jobs run**. If it can, say
**where progress then shows**: in the header, in the hint row, or on the now-playing card.
Say how the user reopens the dialog or cancels from outside it, and how a finished or
failed export is announced after the dialog was closed.

### Focus, keys and hit areas

- State which keys the dialog uses, the Tab order of its controls, and how it takes and
  gives back focus relative to Playlist / Song map. Esc behaviour must be unambiguous
  (close, cancel, or leave a text field).
- The key hints row in the dialog should show the dialog's own keys.
- List hit areas for every clickable element.

## Open questions

Please answer these in your reply and explain the choice:

1. **Expose sample rate, MP3 bitrate and FLAC level?** The old defaults were 48 kHz,
   stereo, MP3 320 kbps, FLAC level 5. Either fix them and show them as read-only text,
   or add controls. Smaller terminals may argue for fixing them.
2. **Default filename and directory.** What is proposed on open, and which directory is
   used (the current working directory, the song's directory, a configured one)? How is it
   shown when it is long (truncation rules)?
3. **Overwrite confirmation.** When the target exists, do we ask, overwrite, or pick a new
   name? Design the confirm state, and what happens to a multi-song queue.

## Expected reply

Your reply must contain, in this form:

1. **A SPEC.md section** in the same style as the existing ones: layout, glyphs, colours,
   interactions, keys, hit areas.
2. **RESPONSIVE impact**: overlay sizing per tier, and minimums (and what happens below
   them).
3. **`.txt` and `.ans` snapshots** at the 7 sizes (180x54, 160x48, 140x44, 120x30, 96x32,
   64x22, 44x18) for **4ch and 18ch**, in the **open** state and in interaction states, for
   example `filename`, `scope-favs`, `progress`, `error`, `done`. The `.txt` file is the
   plain character grid; the `.ans` file is the same grid with 24-bit colour escapes, as in
   `docs/design/snapshots/`.
4. **Reference JS** in the style of `panels.js`, on the same `Grid` API.
5. **A list of new palette tokens**, if any, with hex values and use. If none, say so.

## Delivery

- The reply goes to `docs/design/requests/02-export-dialog-reply.md`.
- Assets go under `docs/design/requests/02-export-dialog/`:
  - snapshots: `snapshots/{4ch,18ch}/<cols>x<rows>_<tier>_<state>.{txt,ans}`, for example
    `snapshots/4ch/120x30_T3_progress.txt` and `snapshots/18ch/44x18_T6_open.ans`;
  - reference JS: `reference/export_dialog.js`.
- Snapshots use the same moment as the v6 set: about **15 s into "Cydonian Sky" by
  dubmood (XM), order 07, row 0B**. Where the dialog covers the dashboard, show the
  dashboard behind it as in that moment.
- This brief is document-only. Do not edit `SPEC.md`, `RESPONSIVE.md`, `DATA.md`, the
  existing snapshots or the existing reference JS; put your proposals in the reply and the
  maintainer merges them.
