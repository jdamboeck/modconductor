# Designer brief 01: effects editor

You have the v6 "Conductor" handoff. This brief asks you to design one new piece, the
**effects editor**, in the same style: an exact character grid, drawn through the `Grid` API,
with snapshots and reference JS. The layout is your call. This page describes behaviour and
constraints, and quotes what you need from the project plan. You do not have to read the plan.

Your reply unblocks implementation issue 10.1, which builds the editor as `src/ui` panels on
`CellGrid` (the C++ twin of `Grid`).

## 1. Context

### 1.1 The v6 handoff you extend
- [docs/design/CLAUDE.md#constraints](https://github.com/jdamboeck/modconductor/blob/main/docs/design/CLAUDE.md#constraints):
  box drawing, block elements `█▓▒░▀▄▁▂▃▄▅▆▇` and ASCII only. No emoji, no braille. 24-bit
  colour, with a 256-colour fallback done by the terminal layer.
- [SPEC.md: Palette](https://github.com/jdamboeck/modconductor/blob/main/docs/design/SPEC.md#palette),
  [SPEC.md: Song map](https://github.com/jdamboeck/modconductor/blob/main/docs/design/SPEC.md#song-map),
  [SPEC.md: Playlist](https://github.com/jdamboeck/modconductor/blob/main/docs/design/SPEC.md#playlist-left-full-height-never-removed)
  (see the now-playing card, item 5).
- [RESPONSIVE.md: Algorithm](https://github.com/jdamboeck/modconductor/blob/main/docs/design/RESPONSIVE.md#algorithm).
- The `Grid` API in `docs/design/reference/engine.js`: `set(x,y,ch,fg,bg)`,
  `text(x,y,s,fg,bg,maxw)`, `rtext`, `fill`, `bgfill`, `box(x,y,w,h,title,col,tcol,right)`,
  plus `PAL`, `ICOL`, `mix`, `fade`.
- The panel style in `docs/design/reference/panels.js`: `pSongMap(g, E, hits, b, cmp)`.
  Each panel draws into the grid and pushes hit areas into `hits`.

### 1.2 What changed since v6
The project is now called **modconductor**. Compared with the handoff:
- Conductor is the **only view**. There is no pattern view, no `--simple`, and `Tab` no longer
  switches views.
- The header brand is ` modconductor ` (instead of ` cli-mod `).
- `Tab` and `Shift+Tab` cycle the **focus** between two panels: Playlist and Song map. A click
  inside either box also sets focus.
- The focused panel's border is drawn in `acc`.
- The key-hint row follows focus: global keys plus the focused panel's keys, dropped from the
  right when space runs out. The tier label stays.
- The loop marker `↻1` sits next to the play state (`[ || ]` / `[ >  ]`) when loop-song is on.
- Muted song-map rows are drawn faint with an `M` marker; soloed rows carry an `S`.

### 1.3 The agreed keys
| scope | keys |
|---|---|
| global | `Space` play/pause, `←` `→` `↑` `↓` navigate the focused panel, `Shift+↑` `Shift+↓` volume, `Shift+←` `Shift+→` seek -/+5 s, `Enter` activate, `/` search, `Esc` clear search or close an overlay, `r` toggle loop-song, `q` quit |
| playlist focus | `↑↓` entry, `←→` format group, `Enter` play, `f` favourite, `d` delete, `u` undo |
| song map focus | `↑↓` channel or group row, `←→` order, `Enter` jump, `g` toggle group/channel mode, `m` mute the selected row, `s` solo the selected row |
| temporary | `e` cycles a few built-in master presets (arrives with issue 7.2). The editor replaces it. |

Your editor needs one more key to open it, and keys inside it. Propose them (see section 2.6).
Do not reuse the keys above for a different meaning.

### 1.4 Palette tokens
From [SPEC.md: Palette](https://github.com/jdamboeck/modconductor/blob/main/docs/design/SPEC.md#palette)
and `engine.js`:

| token | hex | use |
|---|---|---|
| bg | `#0B0C12` | background |
| fg | `#D6D8E4` | normal text |
| hi | `#F4F5FA` | emphasis, playhead, current item |
| dim | `#8A8FA6` | secondary text |
| faint | `#3A3F58` | decoration only, never text people must read |
| line | `#2A2E42` | box borders, empty bar cells |
| acc | `#7FD6C2` | titles, progress, selection, active beat, focused border |
| sel | `#1B1F2E` | selected-row and current-column background |
| head | `#12141D` | header strip background |
| fav | `#E9C65C` | a set favourite `*` |
| key | `#C9CCDA` | key-cap text in hints (from engine.js) |
| blk | `#232636` | blocks and wells (from engine.js) |

Instrument colours, cycling by `(n-1) % 8` (`ICOL[0]` is `dim`, for "no instrument"):
`#7FD6C2 #EE8A72 #B49CF0 #67C6EE #E9C65C #9FD27A #F07A9A #F0A85C`.

If you need a token that is not here, add it and list it in your reply (section 4).

### 1.5 Constraints
- An **exact character grid**. Draw only with `Grid` calls. Colours come from palette tokens
  (and `mix`/`fade` of them).
- **Full mouse support:** click, double-click, wheel and drag. Every control needs a hit area.
  A slider supports click-to-set and drag.
- **Seven sizes**, one per layout tier:

  | size (cols x rows) | tier |
  |---|---|
  | 180x54 | T0 |
  | 160x48 | T1 |
  | 140x44 | T2 |
  | 120x30 | T3 |
  | 96x32 | T4 |
  | 64x22 | T5 |
  | 44x18 | T6 |

  Tier layout is in [RESPONSIVE.md](https://github.com/jdamboeck/modconductor/blob/main/docs/design/RESPONSIVE.md#algorithm).
  At T6 the song map is hidden. At T5 it may shrink to a 4-row summary.
- It must work for a **4-channel** song and an **18-channel** song. "Cydonian Sky" by dubmood
  (XM) is the 18-channel reference. It has 7 groups: `1-3 · 04 · 5-12 · 13-14 · 15-16 · 17 · 18`.
- **Playback and the live panels keep running while the editor is open.** The song does not
  pause, and meters, the song map playhead and the event log keep updating. Any key not claimed
  by the editor keeps its global meaning (`Space`, volume, seek, `q`).
- The render path is one snapshot per frame, about 20 fps. Draw nothing that needs more than the
  data described below.

### 1.6 The effects model (what the editor edits)
Background in the plan: [Effects](https://github.com/jdamboeck/modconductor/blob/main/docs/plan/modconductor.md#effects)
and the [Decisions](https://github.com/jdamboeck/modconductor/blob/main/docs/plan/modconductor.md#decisions-agreed-interactively)
rows *Effects*, *Navigation*, *Mute* and *Designer briefs*.

- An **effect** has an `EffectInfo { id, impl, name, params[] }`. Each parameter is a
  `ParamSpec { id, label, unit, min, max, def }`, with plain floats.
  `unit` is a short string such as `dB`, `ms`, `Hz`, `%` or empty.
- An **effect chain** is an ordered list of effects. Each entry has a **bypass** flag. Audio
  runs through the chain top to bottom. A bypassed entry stays in the list but does nothing.
- There is a **registry** of available effects. Its list is what the user picks from when adding
  an effect. A replacement implementation can register under the same id (`impl` says which
  one is active, for example `builtin`).
- Targets:
  - the **master chain**, one per song, applied to the whole mix;
  - a **group chain**, applied to one group of channels before they join the master chain.
- Signal flow: `out = MasterChain(master + sum of GroupChain_g(stem_g))`.

## 2. Requirements

### 2.1 Targets
- The editor edits one chain at a time. The user can pick:
  - **Master (per song)**.
  - **Per group:** the target is the **focused song-map row**: a single channel in channel mode,
    or a whole group in group mode. Labels follow SPEC.md (`ch01`, `5-12`).
- Make the current target obvious at all times (name, channel range, and the group's instrument
  colour). Show how the user switches target, by keyboard and by mouse.
- A target without a chain shows an empty state that explains how to add the first effect.
- Mode switches (`g`) and row changes on the song map must not leave the editor pointing at a
  row that no longer exists. Say what happens.

### 2.2 Chain operations
All four must be reachable by keyboard **and** mouse:
- **Add** an effect, chosen from the registry list (see 2.4 for the built-ins).
- **Remove** an effect.
- **Reorder** effects (move up and down; drag with the mouse).
- **Bypass** each effect individually. Make the bypassed state readable at a glance, without
  relying on colour alone.

### 2.3 Parameters
- Sliders are generated from the effect's `ParamSpec` list: `label`, `unit`, the range
  `min`..`max`, the current value, and the default `def`.
- Each slider needs a **reset to `def`** action (keyboard and mouse), and a visible mark of
  where `def` sits and whether the value differs from it.
- Values are plain floats. Say how fine and coarse adjustment work from the keyboard, and what
  a click and a drag do with the mouse. Say how many digits you print.
- An effect can have a handful of parameters, so a long list must still fit or scroll at the
  smaller sizes.

### 2.4 Built-in effects
Ported in milestone M7, impl `builtin`: **bass boost, echo, reverb, flanger, phaser, chorus**.
Use them in your snapshots. The parameters below are **illustrative only**. Issue 7.1 fixes the
real `ParamSpec`s, so do not design around exact counts or names.

| effect | example parameters |
|---|---|
| bass boost | gain (dB), frequency (Hz) |
| echo | delay (ms), feedback (%), mix (%) |
| reverb | size (%), damping (%), mix (%) |
| flanger | rate (Hz), depth (%), feedback (%), mix (%) |
| phaser | rate (Hz), depth (%), stages, mix (%) |
| chorus | rate (Hz), depth (%), mix (%) |

### 2.5 Badges
When a chain is active, show it where the user is already looking:
- On **song-map rows**: a small badge on the row (the label column is 6 wide, so space is
  tight). It must say "this row has a group chain" and, if you can afford it, whether all of its
  effects are bypassed.
- On the **now-playing card** in the playlist: a badge for the song's **master chain**.
- Show how a badge looks together with the `M` and `S` markers and with the selected-row
  inversion. Badges must not change layout (no row shifts) and must degrade at narrow sizes.
- You may also propose a badge for the editor's own target list.

### 2.6 Opening and closing
- Suggest a key to open the editor (and, if you wish, a mouse affordance such as a clickable
  badge). `Esc` closes it.
- Say how focus works: which panel is focused when the editor opens, how `Tab` behaves while it
  is open, and where focus goes back to on close (the panel that was focused before).
- Say whether the editor can open when the song map is hidden (T6) or when no song is loaded.

### 2.7 Persistence
Persistence is **automatic**, per file path, in `~/.config/modconductor/effects`. Group targets
are stored as **channel ranges**. There is no save button, no dirty state and no confirmation.
The design should not suggest otherwise. A subtle "changes apply live" cue is welcome if you
think it helps.

### 2.8 Keyboard and mouse parity
Every action in 2.1 to 2.6 must be reachable by both input methods. Include the key list and
the hit areas in your SPEC section.

## 3. Open questions for the designer
Please decide, and say why.
1. **Overlay, or a panel that replaces part of the dashboard?** Playback and the live panels
   keep running, so consider what the user needs to keep seeing (the song map playhead? the
   stage?) while they tweak.
2. **Behaviour at T6 and T5**, where the song map is hidden or reduced to a summary. How does
   the user choose a group target then? Is the master chain the only target at T6?
3. **Whether to show stem or CPU cost.** Each group chain adds one extra module instance
   (a "stem") that decodes in parallel, and milestone 8.2 includes a CPU check. If you show it,
   propose what (stem count, a load bar, a warning) and where. If you drop it, say so.

## 4. Expected reply
Please deliver all of the following:
1. A **SPEC.md section** in the same style as the existing ones: layout, glyphs, colours,
   interactions, keys, hit areas.
2. **RESPONSIVE impact:** overlay (or panel) sizing per tier, and the minimum sizes.
3. **Snapshots**, both `.txt` and `.ans`, at the 7 sizes (180x54, 160x48, 140x44, 120x30,
   96x32, 64x22, 44x18), for a **4-channel and an 18-channel** song, in the **open** state and
   in **interaction states**, for example `slider`, `reorder`, `bypass`, `group-target`
   (add others you need, such as `empty`, `add`, `master`).
4. **Reference JS** in the `panels.js` style, on the same `Grid` API (a function such as
   `pEffectsEditor(g, E, hits, b, cmp)`), with the hit areas it pushes.
5. A **list of new palette tokens**, if any, with hex values and uses.

## 5. Delivery
- The reply goes to `docs/design/requests/01-effects-editor-reply.md`.
- Assets go under `docs/design/requests/01-effects-editor/`:
  - `snapshots/4ch/<cols>x<rows>_<tier>_<state>.{txt,ans}`
  - `snapshots/18ch/<cols>x<rows>_<tier>_<state>.{txt,ans}`
  - `reference/effects_editor.js`

  For example `snapshots/18ch/120x30_T3_group-target.txt`. Use `open` for the plain open state.
- Take the snapshots at the **same moment as the v6 set**: about 15 s into "Cydonian Sky"
  (dubmood, XM), order 07, row 0B. The dashboard behind or beside the editor then matches the
  existing snapshots in `docs/design/snapshots/`.
- Do not edit the v6 `SPEC.md`, `RESPONSIVE.md`, `DATA.md`, snapshots or reference JS in
  place. Put your additions in the reply file and the assets directory. The maintainer merges
  them into the main docs.
