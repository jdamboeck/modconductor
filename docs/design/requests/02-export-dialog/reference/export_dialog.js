/* modconductor · designer reply 02 · export dialog — reference JS (idea A "Centred form")
 *
 * Runs on the v6 Grid API (docs/design/reference/engine.js). How the parts map to the brief:
 *   pExportDialog(g, E, hits, b, cmp)   draws the dialog (centred; b is ignored, the dialog sizes itself) and its hit areas.
 *   exportDialogKey(cmp, e) -> bool     key handling; false = the key keeps its global meaning.
 *   exportHeaderChip / exportHeaderChipW  the header progress chip shown while the dialog is hidden.
 *   cmp.npBadge(g, hits, y, w)          now-playing hook: "exporting 48%" while hidden.
 * The job queue (exStart/exTick/exCancelJob/exCancelAll) is a mock of the export thread: the real one reports
 * progress through atomics, read once per frame. FS is a mock directory tree for the folder browser.
 * Phases: form → (browse) → confirm? → running ⇄ error → done.
 */

/* ---- shared helpers (button, dimRect, clearRect) ---- */
/* ---------- idea shell: resizable terminal + song switch + state picker ---------- */
var BRAND = ' modconductor ';
function dimRect(g, x, y, w, h, amt) {
  for (var j = y; j < y + h; j++) for (var i = x; i < x + w; i++) { if (i < 0 || j < 0 || i >= W || j >= H) continue; var k = j * W + i; g.fg[k] = mix(g.fg[k], PAL.bg, amt); g.bg[k] = mix(g.bg[k], PAL.bg, amt * 0.6); }
}
function clearRect(g, x, y, w, h, bg) { for (var j = y; j < y + h; j++) for (var i = x; i < x + w; i++) g.set(i, j, ' ', PAL.fg, bg || PAL.bg); }
function tintBox(g, b, col) {
  if (!b) return;
  for (var i = b.x; i < b.x + b.w; i++) [b.y, b.y + b.h - 1].forEach(function (y) { var c = g.get(i, y); if ('─┌┐└┘'.indexOf(c) >= 0) g.set(i, y, c, col); });
  for (var j = b.y; j < b.y + b.h; j++) [b.x, b.x + b.w - 1].forEach(function (x) { var c = g.get(x, j); if ('│┌┐└┘'.indexOf(c) >= 0) g.set(x, j, c, col); });
}
function keycap(g, x, y, k, label, hits, go) {
  var n = g.text(x, y, k, PAL.key, PAL.blk); n += g.text(x + n, y, ' ' + label, PAL.dim);
  if (hits && go) hit(hits, x, y, n, label, go);
  return n;
}
function button(g, hits, x, y, label, on, go, aria, disabled) {
  var t = '[ ' + label + ' ]', fg = disabled ? PAL.faint : on ? PAL.bg : PAL.fg, bg = disabled ? null : on ? PAL.acc : PAL.blk;
  g.text(x, y, t, fg, bg);
  if (!disabled && go) hit(hits, x, y, t.length, aria || label, go);
  return t.length;
}
/* a horizontal slider: filled ━ up to the value, ─ after, ┆ at the default, █ knob */
function slider(g, cmp, x, y, w, p, col, focused) {
  var t = (p.v - p.min) / (p.max - p.min), k = Math.round(t * (w - 1)), d = Math.round((p.def - p.min) / (p.max - p.min) * (w - 1));
  for (var i = 0; i < w; i++) g.set(x + i, y, i < k ? '━' : '─', i < k ? (focused ? col : mix(PAL.bg, col, 0.7)) : PAL.line);
  if (d !== k) g.set(x + d, y, '┆', PAL.dim);
  g.set(x + k, y, '█', focused ? PAL.hi : col);
  cmp.drags.push({ x: x, y: y, w: w, h: 1, set: function (fx) { p.v = p.min + clamp(fx, 0, 1) * (p.max - p.min); if (p.step) p.v = Math.round(p.v / p.step) * p.step; } });
}
function fmtVal(p) { var v = p.v, a = Math.abs(p.max - p.min); var s = p.step >= 1 ? String(Math.round(v)) : a >= 100 ? v.toFixed(0) : a >= 10 ? v.toFixed(1) : v.toFixed(2); return s + (p.unit ? ' ' + p.unit : ''); }


/* ---------- export model (mock): formats from the build, scopes from the playlist, a background job queue ---------- */
var FORMATS = [
  { id: 'wav', label: 'WAV', avail: true, info: '48 kHz · 16-bit · stereo' },
  { id: 'flac', label: 'FLAC', avail: true, info: '48 kHz · stereo · level 5' },
  { id: 'mp3', label: 'MP3', avail: false, info: '320 kbps', reason: 'not in this build (needs LAME)' }
];
var EXPORT_DIR = '~/music/mods/xm';
/* a small mock file system for the folder browser */
var FS = {
  '~': [['music', 'folder'], ['exports', '4 files'], ['Desktop', 'folder'], ['Downloads', 'folder']],
  '~/music': [['mods', 'folder'], ['wav', '9 files']],
  '~/music/mods': [['xm', '12 modules'], ['mod', '31 modules'], ['s3m', '7 modules'], ['archive', 'read-only', true]],
  '~/music/mods/xm': [], '~/music/mods/mod': [], '~/music/mods/s3m': [], '~/music/mods/archive': [], '~/music/wav': [],
  '~/exports': [], '~/Desktop': [], '~/Downloads': []
};
var DIR_CHOICES = [['song', 'next to the song', '~/music/mods/xm'], ['last', 'last used', '~/music/wav'], ['config', '~/exports', '~/exports']];
function exDir(X) { if (X.dirMode === 'custom') return X.dir; return DIR_CHOICES.find(function (d) { return d[0] === X.dirMode; })[2]; }
function fsList(p) { return (FS[p] || []).slice(); }
function fsUp(p) { var i = p.lastIndexOf('/'); return i > 0 ? p.slice(0, i) : p; }
function baseName(t) { return t.title.replace(/[^A-Za-z0-9]+/g, '_').replace(/^_|_$/g, '').toLowerCase(); }
function exScope(cmp, s) {
  var L = cmp.state.list;
  if (s === 'current') return L.filter(function (t) { return t.id === 1; });
  if (s === 'selected') return L[cmp.state.cur] ? [L[cmp.state.cur]] : [];
  return L.filter(function (t) { return t.fav; });
}
function exJobs(cmp) {
  var X = cmp.ex, songs = exScope(cmp, X.scope), fmt = FORMATS.find(function (f) { return f.id === X.fmt; }), seen = {};
  return songs.map(function (t, i) {
    var nm = songs.length === 1 && X.name ? X.name : baseName(t), n = nm, k = 2; while (seen[n]) n = nm + '_' + k++; seen[n] = 1;
    return { t: t, out: n + '.' + fmt.id, clash: n !== nm, exists: X.existing && i === 0, len: t.id === 1 ? 180 : 150 + (t.id * 37) % 120 };
  });
}
function exInit() { return { dirMode: 'last', dir: '~/music/wav', fmt: 'wav', name: '', fx: true, scope: 'current', phase: 'form', focusCtl: 0, jobs: [], ji: 0, p: 0, t0: 0, elapsed: 0, hidden: false, err: null, existing: false, cursor: 0, editing: false }; }
function exStart(cmp) { var X = cmp.ex, J = exJobs(cmp); X.jobs = J.map(function (j) { return Object.assign({ st: 'wait', p: 0 }, j); }); X.ji = 0; X.phase = 'running'; X.elapsed = 0; X.hidden = false; if (X.jobs[0]) X.jobs[0].st = 'run'; }
function exTick(cmp, dt) {
  var X = cmp.ex; if (!X || X.phase !== 'running' || X.freeze) return; X.elapsed += dt;
  var j = X.jobs[X.ji]; if (!j) { X.phase = 'done'; return; }
  j.p = Math.min(1, j.p + dt / 4.5);
  if (j.p >= 1) { j.st = 'ok'; X.ji++; if (X.jobs[X.ji]) X.jobs[X.ji].st = 'run'; else X.phase = 'done'; }
}
function exCancelJob(cmp) { var X = cmp.ex, j = X.jobs[X.ji]; if (!j) return; j.st = 'cancel'; X.ji++; if (X.jobs[X.ji]) X.jobs[X.ji].st = 'run'; else X.phase = 'done'; }
function exCancelAll(cmp) { var X = cmp.ex; X.jobs.forEach(function (j, i) { if (i >= X.ji) j.st = 'cancel'; }); X.ji = X.jobs.length; X.phase = 'done'; }
function exSummary(X) { var c = { ok: 0, fail: 0, cancel: 0 }; X.jobs.forEach(function (j) { if (j.st === 'ok') c.ok++; else if (j.st === 'fail') c.fail++; else if (j.st === 'cancel') c.cancel++; }); return c; }
function bar(g, x, y, w, p, col) { var f = clamp(p, 0, 1) * w, full = Math.floor(f), part = Math.min(7, Math.floor((f - full) * 8)); for (var i = 0; i < w; i++) g.set(x + i, y, i < full ? '█' : i === full && part ? ' ▏▎▍▌▋▊▉'[part] : ' ', col || PAL.acc, PAL.blk); }
function truncLeft(s, n) { return s.length <= n ? s : '…' + s.slice(s.length - n + 1); }
function textField(g, hits, x, y, w, val, ph, focused, cursor, go) {
  g.fill(x, y, w, 1, ' ', PAL.fg, focused ? PAL.sel : PAL.blk);
  if (val) g.text(x + 1, y, truncLeft(val, w - 2), PAL.hi, focused ? PAL.sel : PAL.blk); else g.text(x + 1, y, ph, PAL.dim, focused ? PAL.sel : PAL.blk, w - 2);
  if (focused) { var cx = x + 1 + Math.min(w - 2, (val || '').length); g.set(cx, y, (val || '')[cursor] || ' ', PAL.bg, PAL.acc); }
  if (go) hit(hits, x, y, w, 'Edit the filename', go);
}

var EX_CTLS = ['format', 'name', 'folder', 'fx', 'scope', 'go'];
var IDEA = {
  title: 'Export dialog · A · Centred form',
  sub: 'One compact dialog: format · name · effects · scope, then the same box turns into progress. Hide it and progress lives in the header.',
  states: ['open', 'filename', 'folder', 'folder-browse', 'scope-favs', 'progress', 'hidden', 'confirm', 'error', 'unavailable', 'done'],
  init: function () { return {}; },
  applyState: function (cmp, s) {
    cmp.ex = exInit(); var X = cmp.ex; cmp.fx = initialChains();
    if (s === 'filename') { X.focusCtl = 1; X.editing = true; X.name = 'cydonian_sky_master'; }
    if (s === 'scope-favs') { X.scope = 'favs'; X.focusCtl = 4; }
    if (s === 'folder') { X.focusCtl = 2; X.dirMode = 'song'; }
    if (s === 'folder-browse') { X.focusCtl = 2; X.phase = 'browse'; X.bpath = '~/music/mods'; X.bsel = 2; X.binput = 'x'; }
    if (s === 'progress' || s === 'hidden' || s === 'error' || s === 'done') { X.scope = 'favs'; exStart(cmp); X.jobs[0].st = 'ok'; X.jobs[0].p = 1; X.ji = 1; X.jobs[1].st = 'run'; X.jobs[1].p = 0.43; X.elapsed = 7.2; }
    if (s === 'hidden') X.hidden = true;
    if (s === 'error') { X.phase = 'error'; X.err = { kind: 'write', job: 1, msg: 'No space left on device', detail: 'wrote 31.2 of 37.9 MB to ' + exDir(X) }; X.freeze = true; }
    if (s === 'done') { X.jobs[1].st = 'cancel'; X.jobs[2].st = 'ok'; X.jobs[2].p = 1; X.ji = 3; X.phase = 'done'; X.elapsed = 14.8; }
    if (s === 'confirm') { X.existing = true; X.phase = 'confirm'; }
    if (s === 'unavailable') { X.fmt = 'mp3'; X.phase = 'error'; X.err = { kind: 'format', msg: 'MP3 is not available in this build', detail: 'your saved format was MP3; this build has no LAME' }; }
    if (s === 'progress') X.freeze = false;
    cmp.setState({ editor: false, exOpen: s !== 'hidden', focus: 'export' });
  },
  tick: function (cmp, dt) { exTick(cmp, dt); },
  badgeFor: function (cmp, G) { if (!cmp.fx) cmp.fx = initialChains(); return fxBadge(cmp.fx[cmp.state.song].groups[rowKey(G)]); },
  headerChipW: function (cmp) { var X = cmp.ex || (cmp.ex = exInit()); if (!X || X.phase === 'form' || (cmp.state.exOpen && X.phase !== 'done')) return 0; return X.phase === 'running' ? 26 : 22; },
  headerChip: function (cmp, g, hits, bx) {
    var X = cmp.ex; if (!X || X.phase === 'form' || (cmp.state.exOpen && X.phase !== 'done')) return;
    var t, col = PAL.acc;
    if (X.phase === 'running') { var j = X.jobs[X.ji], tot = (X.ji + (j ? j.p : 0)) / X.jobs.length; t = 'export ' + Math.min(X.ji + 1, X.jobs.length) + '/' + X.jobs.length + ' ' + Math.round(tot * 100) + '%'; var w = t.length + 8, x = bx - 2 - w; g.text(x, 0, ' ' + t + ' ', PAL.bg, PAL.acc); bar(g, x + t.length + 2, 0, 6, tot, PAL.acc); hit(hits, x, 0, w, 'Show export progress', function () { cmp.setState({ exOpen: true }); X.hidden = false; }); return; }
    if (X.phase === 'error') { t = ' export failed · x '; col = '#EE8A72'; }
    if (X.phase === 'done' && !cmp.state.exOpen) { var s = exSummary(X); t = ' export done ' + s.ok + '/' + X.jobs.length + ' '; }
    if (!t) return; g.text(bx - 2 - t.length, 0, t, PAL.bg, col); hit(hits, bx - 2 - t.length, 0, t.length, 'Show the export result', function () { cmp.setState({ exOpen: true }); });
  },
  keyHints: function (cmp) {
    var X = cmp.ex || (cmp.ex = exInit()), open = cmp.state.exOpen;
    if (!open) return [['space', 'play'], ['tab', 'focus'], ['x', 'export'], X && X.phase === 'running' ? ['X', 'cancel all'] : ['e', 'effects'], ['q', 'quit']];
    if (X.phase === 'running') return [['c', 'cancel job'], ['X', 'cancel all'], ['h', 'hide'], ['esc', 'hide']];
    if (X.phase === 'browse') return [['type', 'jump'], ['tab', 'complete'], ['↑↓', 'move'], ['enter/→', 'open'], ['←', 'up'], ['+', 'new folder'], ['esc', 'back']];
    if (X.phase === 'confirm') return [['o', 'overwrite'], ['k', 'keep both'], ['s', 'skip'], ['esc', 'back']];
    if (X.phase === 'error') return X.err && X.err.kind === 'write' ? [['r', 'retry'], ['s', 'skip'], ['X', 'cancel all'], ['esc', 'back']] : [['esc', 'back']];
    if (X.phase === 'done') return [['enter', 'close'], ['n', 'new export'], ['esc', 'close']];
    if (X.editing) return [['←→', 'cursor'], ['bksp', 'delete'], ['ctrl+u', 'clear'], ['enter/esc', 'done']];
    return [['tab', 'next field'], ['←→', 'choose'], ['enter', 'export'], ['esc', 'close']];
  },
  openBrowse: function (cmp) { var X = cmp.ex; X.phase = 'browse'; X.bpath = exDir(X); X.bsel = 0; X.binput = ''; },
  browseRows: function (X) {
    var items = fsList(X.bpath).filter(function (it) { return !X.binput || it[0].toLowerCase().indexOf(X.binput.toLowerCase()) === 0; });
    return [{ kind: 'use', label: 'use this folder' }, { kind: 'up', label: '..' }].concat(items.map(function (it) { return { kind: 'dir', label: it[0] + '/', info: it[1], ro: it[2] }; })).concat([{ kind: 'new', label: '+ new folder' }]);
  },
  browseDo: function (cmp, row) {
    var X = cmp.ex;
    if (row.kind === 'use') { X.dirMode = 'custom'; X.dir = X.bpath; X.phase = 'form'; return; }
    if (row.kind === 'up') { X.bpath = fsUp(X.bpath); X.bsel = 0; X.binput = ''; return; }
    if (row.kind === 'dir') { if (row.ro) return; X.bpath = X.bpath + '/' + row.label.replace('/', ''); X.bsel = 0; X.binput = ''; if (!FS[X.bpath]) FS[X.bpath] = []; return; }
    if (row.kind === 'new') { var n = 'new_folder', i = 2; while ((FS[X.bpath] || []).some(function (it) { return it[0] === n; })) n = 'new_folder_' + i++; FS[X.bpath].push([n, 'empty']); FS[X.bpath + '/' + n] = []; X.bpath = X.bpath + '/' + n; X.bsel = 0; }
  },
  browseKey: function (cmp, e) {
    var X = cmp.ex, k = e.key, R = IDEA.browseRows(X);
    if (k === 'Escape') { if (X.binput) X.binput = ''; else X.phase = 'form'; return true; }
    if (k === 'ArrowUp' || k === 'ArrowDown') { X.bsel = clamp(X.bsel + (k === 'ArrowUp' ? -1 : 1), 0, R.length - 1); return true; }
    if (k === 'Enter' || k === 'ArrowRight') { var r = R[X.bsel]; if (k === 'ArrowRight' && r.kind !== 'dir') return true; IDEA.browseDo(cmp, r); return true; }
    if (k === 'ArrowLeft' || (k === 'Backspace' && !X.binput)) { X.bpath = fsUp(X.bpath); X.bsel = 0; X.binput = ''; return true; }
    if (k === 'Backspace') { X.binput = X.binput.slice(0, -1); X.bsel = Math.min(X.bsel, 2); return true; }
    if (k === 'Tab') { var m2 = R.filter(function (r) { return r.kind === 'dir'; }); if (m2.length === 1) { IDEA.browseDo(cmp, m2[0]); } else if (m2.length) { var pre = m2[0].label.replace('/', ''); m2.forEach(function (r) { var l = r.label.replace('/', ''); while (l.toLowerCase().indexOf(pre.toLowerCase()) !== 0) pre = pre.slice(0, -1); }); X.binput = pre; X.bsel = 2; } return true; }
    if (k === '+') { IDEA.browseDo(cmp, { kind: 'new' }); return true; }
    if (k.length === 1 && !e.ctrlKey) { X.binput += k; X.bsel = IDEA.browseRows(X).length > 3 ? 2 : 0; return true; }
    return true;
  },
  key: function (cmp, e) {
    var X = cmp.ex, st = cmp.state, k = e.key;
    if (!st.exOpen) { if (k === 'x') { if (!X || X.phase === 'done' || X.phase === 'form') cmp.ex = exInit(); cmp.setState({ exOpen: true, prevFocus: st.focus }); return true; } if (k === 'X' && X && X.phase === 'running') { exCancelAll(cmp); return true; } return false; }
    if (X.phase === 'browse') return IDEA.browseKey(cmp, e);
    if (X.phase === 'running') { if (k === 'c') exCancelJob(cmp); else if (k === 'X') exCancelAll(cmp); else if (k === 'h' || k === 'Escape') cmp.setState({ exOpen: false }); else return false; return true; }
    if (X.phase === 'confirm') { if (k === 'o' || k === 'k' || k === 's') { exStart(cmp); X.jobs[0].out = k === 'k' ? X.jobs[0].out.replace('.', '_2.') : X.jobs[0].out; if (k === 's') { X.jobs[0].st = 'cancel'; X.ji = 1; if (X.jobs[1]) X.jobs[1].st = 'run'; else X.phase = 'done'; } } else if (k === 'Escape') X.phase = 'form'; else return false; return true; }
    if (X.phase === 'error') { if (k === 'X' && X.err.kind === 'write') { exCancelAll(cmp); } else if (k === 'Escape') { X.phase = 'form'; X.err = null; } else if (k === 'r' && X.err.kind === 'write') { X.phase = 'running'; X.freeze = false; } else if (k === 's' && X.err.kind === 'write') { X.jobs[X.ji].st = 'fail'; X.ji++; X.phase = X.jobs[X.ji] ? 'running' : 'done'; if (X.jobs[X.ji]) X.jobs[X.ji].st = 'run'; X.freeze = false; } else return false; return true; }
    if (X.phase === 'done') { if (k === 'Enter' || k === 'Escape') cmp.setState({ exOpen: false, focus: st.prevFocus || 'map' }); else if (k === 'n') cmp.ex = exInit(); else return false; return true; }
    if (X.editing) {
      if (k === 'Enter' || k === 'Escape') X.editing = false; else if (k === 'Backspace') X.name = X.name.slice(0, -1); else if (e.ctrlKey && k === 'u') X.name = ''; else if (k.length === 1) X.name += k; else if (k === 'ArrowLeft' || k === 'ArrowRight') {} else return false; return true; }
    if (k === 'Escape') { cmp.setState({ exOpen: false, focus: st.prevFocus || 'map' }); return true; }
    if (k === 'Tab') { X.focusCtl = (X.focusCtl + (e.shiftKey ? EX_CTLS.length - 1 : 1)) % EX_CTLS.length; return true; }
    if (k === 'ArrowUp' || k === 'ArrowDown') { X.focusCtl = clamp(X.focusCtl + (k === 'ArrowUp' ? -1 : 1), 0, EX_CTLS.length - 1); return true; }
    var c = EX_CTLS[X.focusCtl];
    if (k === 'ArrowLeft' || k === 'ArrowRight') { var d = k === 'ArrowLeft' ? -1 : 1;
      if (c === 'format') { var av = FORMATS.filter(function (f) { return f.avail; }), i = av.findIndex(function (f) { return f.id === X.fmt; }); X.fmt = av[clamp(i + d, 0, av.length - 1)].id; }
      if (c === 'scope') { var S = ['current', 'selected', 'favs'].filter(function (s) { return exScope(cmp, s).length; }), j = S.indexOf(X.scope); X.scope = S[clamp(j + d, 0, S.length - 1)]; }
      if (c === 'fx') X.fx = !X.fx;
      if (c === 'folder') { var D = DIR_CHOICES.map(function (d) { return d[0]; }), di = D.indexOf(X.dirMode); X.dirMode = D[clamp((di < 0 ? 0 : di) + d, 0, D.length - 1)]; }
      return true; }
    if (k === 'Enter' && c === 'folder') { IDEA.openBrowse(cmp); return true; }
    if (k === 'Enter') { if (c === 'name') X.editing = true; else if (c === 'fx') X.fx = !X.fx; else { if (X.existing) X.phase = 'confirm'; else exStart(cmp); } return true; }
    return false;
  },
  draw: function (g, E, hits, cmp, L) {
    if (!cmp.ex) cmp.ex = exInit(); if (!cmp.fx) cmp.fx = initialChains();
    var X = cmp.ex, st = cmp.state;
    cmp.npBadge = function (g2, h2, cy, w) { if (X.phase === 'running' && !st.exOpen) { var j = X.jobs[X.ji], tot = (X.ji + (j ? j.p : 0)) / X.jobs.length; g2.rtext(w - 3, cy, 'exporting ' + Math.round(tot * 100) + '%', PAL.acc); } else { var b = fxBadge(cmp.fx[st.song].master); if (b) g2.rtext(w - 3, cy, b.ch + ' master ' + b.txt, b.col); } };
    if (!st.exOpen) return;
    var dw = Math.min(W - 2, 66), multi = exScope(cmp, X.scope).length > 1, jobsN = Math.max(1, X.jobs.length);
    var dh = X.phase === 'form' ? 23 : X.phase === 'browse' ? 20 : X.phase === 'running' ? 12 + Math.min(jobsN, 6) : X.phase === 'done' ? 11 + Math.min(jobsN, 6) : 13;
    dh = Math.min(dh, H - 4); var dx = Math.floor((W - dw) / 2), dy = Math.max(1, Math.floor((H - 3 - dh) / 2) + 1);
    dimRect(g, 0, 1, W, H - 3, 0.5);
    hits.splice(0, hits.length, ...hits.filter(function (h) { var hx = (parseFloat(h.l) - PADX) / CW, hy = (h.t - PADY) / LH; return !(hx >= dx && hx < dx + dw && hy >= dy && hy < dy + dh); }));
    clearRect(g, dx, dy, dw, dh);
    var title = X.phase === 'browse' ? 'Export · choose a folder' : X.phase === 'running' ? 'Exporting' : X.phase === 'done' ? 'Export finished' : X.phase === 'confirm' ? 'File exists' : X.phase === 'error' ? 'Export problem' : 'Export';
    g.box(dx, dy, dw, dh, title, X.phase === 'error' ? '#EE8A72' : PAL.acc, X.phase === 'error' ? '#EE8A72' : PAL.acc, dw > 40 ? 'x' : '');
    var tight = dh < 19, gap = tight ? 1 : 2, ix = dx + 2, iw = dw - 4, y = dy + (tight ? 1 : 2), LBW = dw >= 50 ? 10 : 0, fmt = FORMATS.find(function (f) { return f.id === X.fmt; });
    function label(t, i) { if (!LBW) return ix; var on = X.focusCtl === i && X.phase === 'form'; g.text(ix, y, t, on ? PAL.acc : PAL.dim); if (on) g.set(ix - 1, y, '>', PAL.acc); return ix + LBW; }
    if (X.phase === 'form') {
      /* format */
      var x = label('format', 0); if (!LBW) { g.text(ix, y, 'format', PAL.dim); y++; }
      FORMATS.forEach(function (f) { var on = X.fmt === f.id, t = (on ? '(•) ' : '( ) ') + f.label; t = (on ? '(o) ' : '( ) ') + f.label;
        g.text(x, y, t, !f.avail ? PAL.faint : on ? PAL.hi : PAL.fg); if (f.avail) hit(hits, x, y, t.length, 'Export as ' + f.label, function () { X.fmt = f.id; X.focusCtl = 0; }); x += t.length + 3; });
      y++; var na = FORMATS.filter(function (f) { return !f.avail; }); if (!tight) { g.text(LBW ? ix + LBW : ix, y, fmt.info + (na.length ? '   ' + na.map(function (f) { return f.label + ' ' + f.reason; }).join(' · ') : ''), PAL.dim, null, iw - LBW); y += 2; }
      /* filename */
      x = label(multi ? 'names' : 'file', 1); if (!LBW) { g.text(ix, y, multi ? 'names' : 'file', PAL.dim); y++; }
      var fw = iw - LBW - (fmt.id.length + 2);
      if (multi) { g.text(x, y, '{source name}', PAL.fg, PAL.blk); g.text(x + 14, y, '.' + fmt.id + '   one file per song', PAL.dim, null, fw - 10); }
      else { textField(g, hits, x, y, fw, X.name, baseName(exScope(cmp, X.scope)[0] || { title: 'song' }), X.editing, X.name.length, function () { X.focusCtl = 1; X.editing = true; }); g.text(x + fw, y, '.' + fmt.id, PAL.dim); }
      y += gap;
      /* folder */
      x = label('folder', 2); if (!LBW) { g.text(ix, y, 'folder', PAL.dim); y++; }
      var dp = exDir(X) + '/', chW = 12, fpw = ix + iw - x - chW - 1;
      g.text(x, y, truncLeft(dp, fpw), X.focusCtl === 2 ? PAL.hi : PAL.fg, null);
      button(g, hits, ix + iw - chW, y, 'change', X.focusCtl === 2, function () { X.focusCtl = 2; IDEA.openBrowse(cmp); }, 'Choose an export folder');
      y++;
      if (!tight) { var qx = LBW ? ix + LBW : ix; DIR_CHOICES.forEach(function (d) { var on = X.dirMode === d[0], t = (on ? '(o) ' : '( ) ') + d[1]; if (qx + t.length > ix + iw) return; g.text(qx, y, t, on ? PAL.hi : PAL.fg); hit(hits, qx, y, t.length, 'Export ' + d[1] + ' (' + d[2] + ')', function () { X.dirMode = d[0]; X.focusCtl = 2; }); qx += t.length + 3; }); if (X.dirMode === 'custom' && qx + 12 < ix + iw) g.text(qx, y, '(o) chosen', PAL.hi); y++; }
      y += gap - 1;
      /* effects */
      x = label('effects', 3); var C = cmp.fx[st.song], ng = Object.keys(C.groups).filter(function (k) { return C.groups[k].some(function (f) { return !f.bypass; }); }).length, has = C.master.length + ng > 0;
      var tt = (X.fx ? '[x] ' : '[ ] ') + 'apply effects'; g.text(x, y, tt, has ? (X.fx ? PAL.hi : PAL.fg) : PAL.faint); hit(hits, x, y, tt.length, 'Toggle effects', function () { X.fx = !X.fx; X.focusCtl = 3; });
      g.text(x + tt.length + 2, y, has ? (X.fx ? 'as heard: master + ' + ng + ' group chains' : 'dry: no effects') : 'this song has no effects', PAL.dim, null, ix + iw - x - tt.length - 2); y += gap;
      /* scope */
      x = label('songs', 4); if (!LBW) { g.text(ix, y, 'songs', PAL.dim); y++; }
      [['current', 'current'], ['selected', 'selected'], ['favs', 'favourites']].forEach(function (s) { var n = exScope(cmp, s[0]).length, on = X.scope === s[0], t = (on ? '(o) ' : '( ) ') + s[1] + ' ' + n;
        if (x + t.length > ix + iw) { y++; x = LBW ? ix + LBW : ix; }
        g.text(x, y, t, !n ? PAL.faint : on ? PAL.hi : PAL.fg); if (n) hit(hits, x, y, t.length, 'Export ' + s[1], function () { X.scope = s[0]; X.focusCtl = 4; }); x += t.length + 3; });
      y++; var J = exJobs(cmp); if (!tight) g.text(LBW ? ix + LBW : ix, y, J.length === 1 ? J[0].out : J.length + ' files, one after another: ' + J.map(function (j) { return j.out; }).join(', '), PAL.dim, null, iw - LBW);
      if (J.some(function (j) { return j.clash; })) g.text(LBW ? ix + LBW : ix, y + 1, 'same name twice: later ones get _2, _3', '#E9C65C', null, iw - LBW);
      /* buttons */
      var by2 = dy + dh - 2, bx2 = ix + iw - 22;
      button(g, hits, bx2, by2, 'Export', X.focusCtl === 5, function () { if (X.existing) X.phase = 'confirm'; else exStart(cmp); }, 'Start the export');
      button(g, hits, bx2 + 13, by2, 'Close', false, function () { cmp.setState({ exOpen: false }); }, 'Close the export dialog');
      if (!tight) g.text(ix, by2, 'x export · runs in the background', PAL.faint, null, bx2 - ix - 1);
      return;
    }
    if (X.phase === 'browse') {
      var R = IDEA.browseRows(X), fw2 = iw;
      g.text(ix, y, 'folder', PAL.dim); y++;
      textField(g, hits, ix, y, fw2, X.bpath + '/' + X.binput, '', true, (X.bpath + '/' + X.binput).length);
      y++; if (!tight) { g.text(ix, y, 'type to jump · tab completes · enter or → opens · ← up', PAL.faint, null, iw); y++; }
      y++;
      var listH = dy + dh - 3 - y, first = clamp(X.bsel - listH + 1, 0, Math.max(0, R.length - listH));
      R.slice(first, first + listH).forEach(function (r, i) {
        var idx = first + i, yy = y + i, on = idx === X.bsel;
        if (on) g.bgfill(ix - 1, yy, iw + 1, 1, PAL.sel);
        g.text(ix, yy, on ? '>' : ' ', PAL.acc);
        var col = r.kind === 'use' ? PAL.acc : r.kind === 'new' ? PAL.acc : r.ro ? PAL.faint : on ? PAL.hi : PAL.fg;
        var lab = r.kind === 'use' ? 'use ' + truncLeft(X.bpath + '/', iw - 8) : r.label;
        g.text(ix + 2, yy, lab, col, null, iw - 16);
        if (r.info) g.rtext(ix + iw - 1, yy, r.info, r.ro ? PAL.faint : PAL.dim);
        if (!r.ro) hit(hits, ix, yy, iw, r.kind === 'use' ? 'Use ' + X.bpath : r.kind === 'up' ? 'Up one folder' : r.kind === 'new' ? 'New folder here' : 'Open ' + r.label, function () { X.bsel = idx; IDEA.browseDo(cmp, r); });
      });
      if (first + listH < R.length) g.set(ix + iw - 1, y + listH - 1, '▼', PAL.dim);
      var by7 = dy + dh - 2, bx7 = ix + iw - 32;
      button(g, hits, bx7, by7, 'Use this folder', true, function () { IDEA.browseDo(cmp, { kind: 'use' }); }, 'Use ' + X.bpath);
      button(g, hits, bx7 + 22, by7, 'Back', false, function () { X.phase = 'form'; }, 'Back to the form');
      return;
    }
    if (X.phase === 'running' || X.phase === 'done') {
      var j = X.jobs[Math.min(X.ji, X.jobs.length - 1)], tot = X.phase === 'done' ? 1 : (X.ji + (j ? j.p : 0)) / X.jobs.length;
      if (X.phase === 'running') {
        g.text(ix, y, j.t.title, PAL.hi, null, iw - 12); g.rtext(ix + iw - 1, y, Math.round(j.p * 100) + '%', PAL.hi); y++;
        bar(g, ix, y, iw, j.p, PAL.acc); y++;
        g.text(ix, y, j.out + ' · ' + FORMATS.find(function (f) { return f.id === X.fmt; }).label + (X.fx ? ' · with effects' : ' · dry'), PAL.dim, null, iw); y += 2;
        g.text(ix, y, 'queue ' + (X.ji + 1) + '/' + X.jobs.length, PAL.fg); bar(g, ix + 12, y, iw - 18, tot, mix(PAL.bg, PAL.acc, 0.6)); g.rtext(ix + iw - 1, y, Math.round(tot * 100) + '%', PAL.dim); y += 2;
      } else {
        var s = exSummary(X); g.text(ix, y, s.ok + ' written', PAL.acc); g.text(ix + 12, y, s.fail + ' failed', s.fail ? '#EE8A72' : PAL.dim); g.text(ix + 23, y, s.cancel + ' cancelled', s.cancel ? '#E9C65C' : PAL.dim); g.rtext(ix + iw - 1, y, X.elapsed.toFixed(1) + ' s', PAL.dim); y++;
        g.text(ix, y, 'to ' + truncLeft(exDir(X) + '/', iw - 3), PAL.dim); y += 2;
      }
      X.jobs.slice(0, Math.max(1, dy + dh - 3 - y)).forEach(function (jb, i) {
        var mk = jb.st === 'ok' ? ['+', PAL.acc] : jb.st === 'run' ? ['>', PAL.hi] : jb.st === 'fail' ? ['!', '#EE8A72'] : jb.st === 'cancel' ? ['-', '#E9C65C'] : ['·', PAL.dim];
        g.text(ix, y + i, mk[0], mk[1]); g.text(ix + 2, y + i, jb.out, jb.st === 'wait' ? PAL.dim : PAL.fg, null, iw - 16);
        g.rtext(ix + iw - 1, y + i, jb.st === 'ok' ? 'written' : jb.st === 'run' ? Math.round(jb.p * 100) + '%' : jb.st === 'fail' ? 'failed' : jb.st === 'cancel' ? 'cancelled, deleted' : 'waiting', mk[1]);
      });
      var by3 = dy + dh - 2;
      if (X.phase === 'running') { var bx = ix; bx += button(g, hits, bx, by3, 'Cancel song', false, function () { exCancelJob(cmp); }, 'Cancel this song, keep the queue') + 1; bx += button(g, hits, bx, by3, 'Cancel all', false, function () { exCancelAll(cmp); }, 'Cancel the rest of the queue') + 1; button(g, hits, ix + iw - 8, by3, 'Hide', false, function () { cmp.setState({ exOpen: false }); }, 'Hide, keep exporting'); if (ix + iw - 8 - bx > 22) g.text(bx + 1, by3, 'finished files stay', PAL.faint); }
      else { button(g, hits, ix, by3, 'Close', true, function () { cmp.setState({ exOpen: false }); }, 'Close'); button(g, hits, ix + 10, by3, 'New export', false, function () { cmp.ex = exInit(); }, 'Start another export'); }
      return;
    }
    if (X.phase === 'confirm') {
      var jj = exJobs(cmp)[0];
      g.text(ix, y, jj.out + ' already exists in', PAL.hi, null, iw); g.text(ix, y + 1, truncLeft(exDir(X) + '/', iw), PAL.dim); y += 3;
      g.text(ix, y, 'Overwrite it, keep both (new file gets _2), or skip', PAL.fg, null, iw); g.text(ix, y + 1, 'this song. In a queue the choice can apply to all.', PAL.fg, null, iw); y += 3;
      g.text(ix, y, '[ ] same choice for the rest of the queue', PAL.dim, null, iw);
      var bx4 = ix, by4 = dy + dh - 2; bx4 += button(g, hits, bx4, by4, 'o Overwrite', false, function () { exStart(cmp); }) + 1; bx4 += button(g, hits, bx4, by4, 'k Keep both', true, function () { exStart(cmp); X.jobs[0].out = X.jobs[0].out.replace('.', '_2.'); }) + 1; button(g, hits, bx4, by4, 's Skip', false, function () { X.phase = 'form'; });
      return;
    }
    if (X.phase === 'error') {
      var E1 = X.err;
      g.text(ix, y, '! ' + E1.msg, '#EE8A72', null, iw); y++; g.text(ix + 2, y, E1.detail, PAL.dim, null, iw - 2); y += 2;
      if (E1.kind === 'write') { g.text(ix, y, X.jobs[1].out + ' was deleted. ' + X.jobs[0].out + ' is kept.', PAL.fg, null, iw); y++; g.text(ix, y, 'Free some space and retry, or skip this song.', PAL.fg, null, iw); y++; g.text(ix, y, 'The queue waits (' + (X.jobs.length - X.ji - 1) + ' more) until you choose.', PAL.dim, null, iw);
        var b5 = ix, y5 = dy + dh - 2; b5 += button(g, hits, b5, y5, 'r Retry', true, function () { X.phase = 'running'; X.freeze = false; }) + 1; b5 += button(g, hits, b5, y5, 's Skip song', false, function () { X.jobs[X.ji].st = 'fail'; X.ji++; X.phase = 'running'; X.jobs[X.ji].st = 'run'; X.freeze = false; }) + 1; button(g, hits, b5, y5, 'Cancel all', false, function () { exCancelAll(cmp); }); }
      else { g.text(ix, y, 'Pick WAV or FLAC instead. Your choice is saved.', PAL.fg, null, iw); var b6 = ix, y6 = dy + dh - 2; b6 += button(g, hits, b6, y6, 'Use WAV', true, function () { X.fmt = 'wav'; X.phase = 'form'; }) + 1; button(g, hits, b6, y6, 'Use FLAC', false, function () { X.fmt = 'flac'; X.phase = 'form'; }); }
    }
  }
};

/* ---- names the brief asks for ---- */
function pExportDialog(g, E, hits, b, cmp) { return IDEA.draw(g, E, hits, cmp, cmp.layout); }
function exportDialogKey(cmp, e) { return IDEA.key(cmp, e); }
function exportHeaderChip(cmp, g, hits, bx) { return IDEA.headerChip(cmp, g, hits, bx); }
function exportHeaderChipW(cmp) { return IDEA.headerChipW(cmp); }
