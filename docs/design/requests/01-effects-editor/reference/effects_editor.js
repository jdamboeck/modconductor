/* modconductor · designer reply 01 · effects editor — reference JS (idea B "Pedalboard")
 *
 * Runs on the v6 Grid API (docs/design/reference/engine.js): g.set/text/rtext/fill/bgfill/box, PAL, ICOL, mix, fade, hit().
 * How the parts map to the brief:
 *   pEffectsEditor(g, E, hits, b, cmp)   draws the editor into box b (= cmp.fxRegion) and pushes its hit areas.
 *   adjustEffectsLayout(cmp, L)          run right after computeLayout(): while the editor is open the song map keeps
 *                                        3 + mapRows lines (up to 3 lines per row), the bottom panels are removed and the
 *                                        rest of the main area becomes the editor (max 22 rows). At T6 the editor takes
 *                                        the playlist area above the now-playing card.
 *   effectsEditorKey(cmp, e) -> bool     key handling; return false = the key keeps its global meaning.
 *   pSongMap (below)                     v6 pSongMap plus row geometry (cmp.mapGeom), the selected-row inversion and the
 *                                        effect badge (~ chain active, _ all bypassed).
 *   cmp.npBadge(g, hits, y, w)           now-playing card hook: "~ master fx N" on the NOW PLAYING line.
 * cmp.drags / cmp.wheels collect slider drag and wheel regions; the host maps pointer cells to them
 * (vertical faders use { v: true }: value = 1 - (cellY - y) / (h - 1)).
 * The effect list and ParamSpecs here are the brief's illustrative ones; issue 7.1 replaces REGISTRY.
 */

/* ---- shared helpers (slider, button, dimRect, clearRect, tintBox, fmtVal) ---- */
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


/* ---------- effects model (illustrative built-ins; issue 7.1 fixes the real ParamSpecs) ---------- */
var REGISTRY = [
  { id: 'bassboost', name: 'bass boost', params: [['gain', 'gain', 'dB', 0, 18, 6, 0.5], ['freq', 'frequency', 'Hz', 40, 250, 100, 1]] },
  { id: 'echo', name: 'echo', params: [['delay', 'delay', 'ms', 20, 1000, 300, 1], ['fb', 'feedback', '%', 0, 95, 40, 1], ['mix', 'mix', '%', 0, 100, 30, 1]] },
  { id: 'reverb', name: 'reverb', params: [['size', 'size', '%', 0, 100, 50, 1], ['damp', 'damping', '%', 0, 100, 50, 1], ['mix', 'mix', '%', 0, 100, 25, 1]] },
  { id: 'flanger', name: 'flanger', params: [['rate', 'rate', 'Hz', 0.05, 5, 0.5, 0.01], ['depth', 'depth', '%', 0, 100, 50, 1], ['fb', 'feedback', '%', 0, 95, 30, 1], ['mix', 'mix', '%', 0, 100, 50, 1]] },
  { id: 'phaser', name: 'phaser', params: [['rate', 'rate', 'Hz', 0.05, 5, 0.4, 0.01], ['depth', 'depth', '%', 0, 100, 60, 1], ['stages', 'stages', '', 2, 12, 4, 2], ['mix', 'mix', '%', 0, 100, 50, 1]] },
  { id: 'chorus', name: 'chorus', params: [['rate', 'rate', 'Hz', 0.1, 5, 0.8, 0.01], ['depth', 'depth', '%', 0, 100, 40, 1], ['mix', 'mix', '%', 0, 100, 35, 1]] }
];
var FXDESC = { bassboost: 'lifts the low end', echo: 'repeats with feedback', reverb: 'room and tail', flanger: 'short swept delay', phaser: 'swept notches', chorus: 'detuned doubling' };
function makeFx(id, vals) {
  var R = REGISTRY.find(function (r) { return r.id === id; });
  return { id: id, impl: 'builtin', name: R.name, bypass: false, params: R.params.map(function (p) { return { id: p[0], label: p[1], unit: p[2], min: p[3], max: p[4], def: p[5], step: p[6], v: vals && vals[p[0]] != null ? vals[p[0]] : p[5] }; }) };
}
function initialChains() {
  return {
    '18ch': { master: [makeFx('reverb', { size: 62, mix: 18 })], groups: {
      '3-3': [makeFx('bassboost', { gain: 4.5 })],
      '4-11': [makeFx('chorus', { depth: 35 }), makeFx('echo', { delay: 375, fb: 30, mix: 22 })],
      '12-13': [Object.assign(makeFx('phaser'), { bypass: true })] } },
    '4ch': { master: [makeFx('reverb', { size: 62, mix: 18 })], groups: {
      '1-1': [makeFx('bassboost', { gain: 4.5 })],
      '2-2': [makeFx('chorus', { depth: 35 }), makeFx('echo', { delay: 375, fb: 30, mix: 22 })] } }
  };
}
function rowKey(G) { return G.from + '-' + G.to; }
function rowName(E, G) { var I = E.inst[G.ins - 1], n = I ? ((I.name || I.sname || '').trim()) : ''; return n && n.length < 14 ? n.toLowerCase() : 'ins ' + hex2(G.ins); }
function fxBadge(chain) { if (!chain || !chain.length) return null; var all = chain.every(function (f) { return f.bypass; }); return all ? { ch: '_', col: PAL.dim, txt: 'fx off' } : { ch: '~', col: PAL.acc, txt: 'fx ' + chain.filter(function (f) { return !f.bypass; }).length }; }
/* the editor's current target, resolved against the song map rows */
function fxTarget(cmp) {
  var E = cmp.E, C = cmp.fx[cmp.state.song];
  if (cmp.state.fxTarget === 'master' || !cmp.mapGeom || !cmp.mapGeom.rows.length) return { kind: 'master', label: 'master', name: 'whole mix', col: PAL.hi, chain: C.master, key: 'master' };
  var R = cmp.mapGeom.rows[clamp(cmp.state.mapSel || 0, 0, cmp.mapGeom.rows.length - 1)], G = R.G, k = rowKey(G);
  if (R.mode === 'summary') return { kind: 'master', label: 'master', name: 'whole mix', col: PAL.hi, chain: C.master, key: 'master' };
  if (!C.groups[k]) C.groups[k] = [];
  return { kind: 'group', label: R.lbl, name: (G.chs.length > 1 ? G.chs.length + ' ch · ' : '') + rowName(E, G), col: ICOL[G.ins] || PAL.dim, chain: C.groups[k], key: k, G: G };
}
function fxRows(cmp) { /* every possible target: master + groups (or channels), independent of the map being visible */
  var E = cmp.E, rows = (E.nch <= 8 || cmp.state.expand) ? E.channelsAsRows() : E.groups, C = cmp.fx[cmp.state.song];
  return [{ master: true, lbl: 'master', col: PAL.hi, chain: C.master }].concat(rows.map(function (G) { var lbl = (E.nch <= 8 || cmp.state.expand) ? 'ch' + pad2(G.from + 1) : G.label; return { G: G, lbl: lbl, col: ICOL[G.ins] || PAL.dim, chain: C.groups[rowKey(G)] || [] }; }));
}
function fxMiniWave(t, n, on, seed) { var s = ''; for (var i = 0; i < n; i++) { var v = on ? 0.5 + 0.45 * Math.sin(i * 0.9 + t * 4 + seed) * Math.sin(i * 0.31 + t * 1.3) : 0.12; s += SPARK[clamp(Math.round(v * 7), 0, 7)]; } return s; }

/* ---- song map with badges and row geometry (replaces v6 pSongMap) ---- */
/* map rows: single channels (small songs or when expanded), groups, or a 1-line summary */
function mapRows(E, cmp) { return (E.nch <= 8 || (cmp && cmp.state.expand)) ? E.nch : E.groups.length; }
function pSongMap(g, E, hits, b, cmp) {
  var cur = E.cur(), no = E.s.order.length, X = b.x, Y = b.y, avail = b.h - 3;
  var rowsAll = E.nch <= 8 || cmp.state.expand ? E.channelsAsRows() : E.groups, mode = rowsAll === E.groups ? 'groups' : 'channels';
  if (rowsAll.length > avail && mode === 'channels' && E.groups.length <= avail) { rowsAll = E.groups; mode = 'groups'; }
  if (rowsAll.length > avail) { rowsAll = [{ from: 0, to: E.nch - 1, ins: 0, label: 'all', chs: E.channelsAsRows().map(function (r) { return r.from; }) }]; mode = 'summary'; }
  var right = b.w > 70 ? (mode === 'groups' ? E.nch + ' ch in ' + E.groups.length + ' groups' : mode === 'summary' ? 'all ' + E.nch + ' ch combined' : E.nch + ' ch') + ' · ' + no + ' orders' : '';
  g.box(X, Y, b.w, b.h, 'Song map', PAL.line, PAL.acc, right);
  if (E.nch > 8) { var tg = mode === 'channels' ? '[g] group' : '[g] expand'; g.text(X + 13, Y, ' ' + tg + ' ', PAL.dim); hit(hits, X + 13, Y, tg.length + 2, mode === 'channels' ? 'Group channels' : 'Show every channel', function () { cmp.setState({ expand: !cmp.state.expand }); }); }
  var lx = X + 2, LW = 6, cx0 = X + 2 + LW, availW = b.w - LW - 4, cw = Math.min(9, Math.floor(availW / no)), o0 = 0, n = no;
  if (cw < 4) { cw = 4; n = Math.max(1, Math.floor(availW / cw)); o0 = clamp(cur.o - Math.floor(n / 2), 0, Math.max(0, no - n)); }
  var rowH = clamp(Math.floor(avail / rowsAll.length), 1, 6), GL4 = ' ▁▂▃▄▅▆▇█';
  /* aggregate fine density per row-group */
  var agg = rowsAll.map(function (G) { return E.fine.map(function (fo) { var s = new Array(16).fill(0); G.chs.forEach(function (c) { for (var k = 0; k < 16; k++) s[k] += fo[c][k]; }); return s; }); });
  var maxF = agg.map(function (A) { var m = 1; A.forEach(function (s) { s.forEach(function (v) { if (v > m) m = v; }); }); return m; });
  for (var o = o0; o < o0 + n; o++) { var Xo = cx0 + (o - o0) * cw, isCur = o === cur.o;
    g.text(Xo, Y + 1, cw >= 7 ? pad2(o + 1) + '·p' + hex2(E.s.order[o]) : pad2(o + 1), isCur ? PAL.hi : PAL.dim, isCur ? PAL.sel : null, cw - 1);
    hit(hits, Xo, Y + 1, cw - 1, 'Jump to order ' + (o + 1), (function (o) { return function () { E.seek(o); }; })(o)); }
  if (o0 > 0) g.text(cx0 - 2, Y + 1, '‹', PAL.dim); if (o0 + n < no) g.text(cx0 + n * cw - 1, Y + 1, '›', PAL.dim);
  cmp.mapGeom = { X: X, Y: Y, w: b.w, rowH: rowH, mode: mode, rows: [] };
  var selRow = clamp(cmp.state.mapSel || 0, 0, rowsAll.length - 1);
  rowsAll.forEach(function (G, gi) {
    var y0 = Y + 2 + gi * rowH, col = mode === 'summary' ? PAL.acc : ICOL[G.ins] || PAL.dim, lev = 0;
    G.chs.forEach(function (c) { lev = Math.max(lev, E.ch[c].lev); });
    var lbl = mode === 'channels' ? 'ch' + pad2(G.from + 1) : G.label;
    g.text(lx, y0 + Math.floor((rowH - 1) / 2), lbl, lev > 0.05 ? fade(col, 0.6 + lev * 0.4) : mix(PAL.bg, col, 0.75), null, LW - 1);
    if (mode === 'groups' && rowH >= 2 && G.chs.length > 1) g.text(lx, y0 + Math.floor((rowH - 1) / 2) + 1, G.chs.length + 'ch', PAL.faint);
    var ly = y0 + Math.floor((rowH - 1) / 2);
    cmp.mapGeom.rows.push({ G: G, y: y0, ly: ly, lbl: lbl, mode: mode });
    if (gi === selRow && cmp.showMapSel) { g.bgfill(lx - 1, ly, LW, 1, cmp.state.focus === 'map' ? PAL.acc : mix(PAL.bg, PAL.acc, 0.35)); g.text(lx, ly, lbl, PAL.bg, null, LW - 1); }
    (function (gi) { hit(hits, lx - 1, ly, LW, 'Select map row ' + lbl, function () { cmp.setState({ mapSel: gi, focus: cmp.state.editor ? cmp.state.focus : 'map' }); if (cmp.onMapSelect) cmp.onMapSelect(gi); }); })(gi);
    if (cmp.badgeFor) { var bd = cmp.badgeFor(G, mode); if (bd) {
      if (rowH >= 2) g.set(X + 6, ly + 1, bd.ch, bd.col);
      else if (lbl.length <= 4) g.set(X + 6, ly, bd.ch, bd.col, gi === selRow && cmp.showMapSel ? (cmp.state.focus === 'map' ? PAL.acc : mix(PAL.bg, PAL.acc, 0.35)) : null);
      else g.set(X + 7, ly, bd.ch, bd.col);
    } }
    for (var o = o0; o < o0 + n; o++) {
      var X2 = cx0 + (o - o0) * cw, isC = o === cur.o, past = o < cur.o, oc = mode === 'channels' ? ICOL[E.domIns[o][G.from]] || col : col;
      for (var k = 0; k < cw - 1; k++) {
        var sl = Math.floor(k * 16 / (cw - 1)), v = agg[gi][o][sl] / maxF[gi], here = isC && sl === Math.floor(cur.r / 4);
        var cc = v === 0 ? PAL.line : mix(PAL.bg, oc, here || isC ? 1 : past ? 0.7 : 0.88), bgc = here ? mix(PAL.bg, PAL.hi, 0.25) : isC ? PAL.sel : null;
        if (rowH === 1) { g.set(X2 + k, y0, v === 0 ? '·' : v < 0.25 ? '░' : v < 0.5 ? '▒' : v < 0.75 ? '▓' : '█', cc, bgc); continue; }
        var hpx = Math.max(1, Math.round(v * (rowH - 0.5) * 8));
        for (var r = 0; r < rowH; r++) { var fill = clamp(hpx - (rowH - 1 - r) * 8, 0, 8); g.set(X2 + k, y0 + r, v === 0 && r === rowH - 1 ? '·' : GL4[fill], cc, bgc); }
      }
    }
  });
  if (cur.o >= o0 && cur.o < o0 + n) g.set(cx0 + (cur.o - o0) * cw + Math.floor(cur.r / 64 * (cw - 1)), Y + b.h - 1, '▲', PAL.acc);
}

/* ============ Effects editor · idea B · "Pedalboard": docked under the song map ============ */
function fxTgtB(cmp) {
  var C = cmp.fx[cmp.state.song];
  if (cmp.state.fxTarget === 'master' || !cmp.mapGeom || !cmp.mapGeom.rows.length || cmp.mapGeom.mode === 'summary') {
    if (cmp.state.fxTarget !== 'master' && !cmp.mapGeom) { var R = fxRows(cmp), r = R[clamp(cmp.state.tgt || 0, 0, R.length - 1)]; if (!r.master) { var k0 = rowKey(r.G); if (!C.groups[k0]) C.groups[k0] = []; return { master: false, lbl: r.lbl, G: r.G, col: r.col, chain: C.groups[k0] }; } }
    return { master: true, lbl: 'master', col: PAL.hi, chain: C.master };
  }
  var Rw = cmp.mapGeom.rows[clamp(cmp.state.mapSel || 0, 0, cmp.mapGeom.rows.length - 1)], k = rowKey(Rw.G);
  if (!C.groups[k]) C.groups[k] = [];
  return { master: false, lbl: Rw.lbl, G: Rw.G, col: ICOL[Rw.G.ins] || PAL.dim, chain: C.groups[k] };
}
var IDEA = {
  title: 'Effects editor · B · Pedalboard',
  sub: 'Docked under the song map: the map shrinks, stays live and picks the target. Effects read as pedals, signal left to right.',
  states: ['open', 'slider', 'reorder', 'bypass', 'group-target', 'master', 'empty', 'add', 'badges'],
  init: function () { return { editor: true, fxTarget: 'row', fxSel: 0, parSel: 1, adding: false, addSel: 0, focus: 'editor', tgt: 3 }; },
  applyState: function (cmp, s) {
    cmp.fx = initialChains(); var four = cmp.state.song === '4ch', main = four ? 2 : 2;
    var o = { editor: true, fxTarget: 'row', mapSel: main, tgt: main + 1, fxSel: 0, parSel: 1, adding: false, moving: false, focus: 'editor', expand: false };
    if (s === 'slider') { cmp.fx[cmp.state.song].groups[four ? '2-2' : '4-11'][0].params[1].v = 62; o.dragging = true; }
    if (s === 'reorder') { o.fxSel = 1; o.moving = true; }
    if (s === 'bypass') { o.fxSel = 1; cmp.fx[cmp.state.song].groups[four ? '2-2' : '4-11'][1].bypass = true; }
    if (s === 'group-target') { o.mapSel = 1; o.tgt = 2; o.focus = 'map'; }
    o.tgt = s === 'group-target' ? 2 : s === 'empty' ? 1 : 3;
    if (s === 'master') { o.fxTarget = 'master'; o.parSel = 0; }
    if (s === 'empty') { o.mapSel = 0; o.tgt = 1; }
    if (s === 'add') { o.adding = true; o.addSel = 2; }
    if (s === 'badges') { o.editor = false; o.focus = 'map'; }
    cmp.setState(o);
  },
  badgeFor: function (cmp, G, mode) { if (!cmp.fx) cmp.fx = initialChains(); if (mode === 'summary') return null; return fxBadge(cmp.fx[cmp.state.song].groups[rowKey(G)]); },
  /* the map gives up its spare height and the bottom panels make room */
  adjustLayout: function (cmp, L) {
    if (!cmp.state.editor) return;
    var B = L.boxes;
    if (B.map) {
      var rowsN = mapRows(cmp.E, cmp), hh = L.rows - 3, eh = clamp(hh - (3 + rowsN), 12, 22), mh = Math.max(4, Math.min(hh - eh, 3 + rowsN * 3));
      if (hh - mh > 22) mh = hh - 22;
      B.map = { x: B.map.x, y: B.map.y, w: B.map.w, h: mh };
      ['inst', 'stage', 'harm', 'pulse', 'log'].forEach(function (k) { delete B[k]; });
      cmp.fxRegion = { x: B.map.x, y: B.map.y + mh, w: B.map.w, h: hh - mh };
    } else cmp.fxRegion = { x: 0, y: 1, w: L.cols, h: L.rows - 3 - 7, tiny: true };
  },
  keyHints: function (cmp) {
    var st = cmp.state;
    if (!st.editor) return [['space', 'play'], ['tab', 'focus'], ['↑↓', 'row'], ['e', 'effects'], ['g', 'groups'], ['m', 'mute'], ['s', 'solo'], ['q', 'quit']];
    if (st.adding) return [['←→', 'pick'], ['enter', 'add'], ['esc', 'cancel']];
    if (st.focus === 'map') return [['esc', 'close'], ['tab', 'focus'], ['↑↓', 'target row'], ['g', 'groups'], ['t', 'master'], ['m', 'mute'], ['s', 'solo']];
    return [['esc', 'close'], ['tab', 'focus'], ['←→', 'pedal'], ['↑↓', 'param'], ['+/-', 'adjust'], ['pgup/dn', 'coarse'], ['0', 'reset'], ['b', 'bypass'], ['a', 'add'], ['del', 'remove'], ['< >', 'move'], ['t', 'master']];
  },
  key: function (cmp, e) {
    var st = cmp.state, k = e.key;
    if (!st.editor) { if (k === 'e') { cmp.setState({ editor: true, focus: 'editor', prevFocus: st.focus, fxSel: 0, parSel: 0 }); return true; } return false; }
    var T = fxTgtB(cmp), ch = T.chain, fx = ch[st.fxSel], P = fx && fx.params[st.parSel];
    if (k === 'Escape') { if (st.adding) cmp.setState({ adding: false }); else cmp.setState({ editor: false, focus: st.prevFocus || 'map' }); return true; }
    if (k === 'Tab') { var order = cmp.layout.boxes.map ? ['playlist', 'map', 'editor'] : ['playlist', 'editor'], i = order.indexOf(st.focus); cmp.setState({ focus: order[(i + (e.shiftKey ? order.length - 1 : 1)) % order.length] }); return true; }
    if (k === 't') { cmp.setState({ fxTarget: st.fxTarget === 'master' ? 'row' : 'master', fxSel: 0, parSel: 0 }); return true; }
    if (st.focus !== 'editor') return false;
    if (st.adding) {
      if (k === 'ArrowLeft' || k === 'ArrowRight') { cmp.setState({ addSel: clamp(st.addSel + (k === 'ArrowLeft' ? -1 : 1), 0, REGISTRY.length - 1) }); return true; }
      if (k === 'Enter') { ch.splice(ch.length ? st.fxSel + 1 : 0, 0, makeFx(REGISTRY[st.addSel].id)); cmp.setState({ adding: false, fxSel: ch.length > 1 ? st.fxSel + 1 : 0, parSel: 0 }); return true; }
      return true;
    }
    if (k === 'a') { cmp.setState({ adding: true, addSel: 0 }); return true; }
    if (k === 'b' && fx) { fx.bypass = !fx.bypass; return true; }
    if ((k === 'Delete' || k === 'Backspace') && fx) { ch.splice(st.fxSel, 1); cmp.setState({ fxSel: clamp(st.fxSel, 0, Math.max(0, ch.length - 1)) }); return true; }
    if ((k === '<' || k === '>') && fx) { var j = st.fxSel + (k === '<' ? -1 : 1); if (j >= 0 && j < ch.length) { ch.splice(j, 0, ch.splice(st.fxSel, 1)[0]); cmp.setState({ fxSel: j }); } return true; }
    if (k === 'ArrowLeft' || k === 'ArrowRight') { cmp.setState({ fxSel: clamp(st.fxSel + (k === 'ArrowLeft' ? -1 : 1), 0, Math.max(0, ch.length - 1)), parSel: 0 }); return true; }
    if ((k === 'ArrowUp' || k === 'ArrowDown') && fx) { cmp.setState({ parSel: clamp(st.parSel + (k === 'ArrowUp' ? -1 : 1), 0, fx.params.length - 1) }); return true; }
    if (P && ('+=-_0'.indexOf(k) >= 0 || k === 'PageUp' || k === 'PageDown')) {
      var span = P.max - P.min, stp = Math.max(P.step || 0, span / 100);
      if (k === '+' || k === '=') P.v += stp; if (k === '-' || k === '_') P.v -= stp; if (k === 'PageUp') P.v += span / 10; if (k === 'PageDown') P.v -= span / 10; if (k === '0') P.v = P.def;
      P.v = clamp(P.step ? Math.round(P.v / P.step) * P.step : P.v, P.min, P.max); return true;
    }
    return false;
  },
  draw: function (g, E, hits, cmp, L) {
    if (!cmp.fx) cmp.fx = initialChains();
    var st = cmp.state, C = cmp.fx[st.song];
    cmp.onMapSelect = function () { if (cmp.state.editor) cmp.setState({ fxTarget: 'row', fxSel: 0, parSel: 0, focus: 'map' }); };
    cmp.npBadge = function (g2, h2, cy, w) { var b = fxBadge(C.master); if (!b) return; var t = b.ch + ' ' + (b.txt === 'fx off' ? 'master off' : 'master ' + b.txt); g2.rtext(w - 3, cy, t, b.col); hit(h2, w - 3 - t.length + 1, cy, t.length, 'Open the master effects', function () { cmp.setState({ editor: true, fxTarget: 'master', focus: 'editor' }); }); };
    if (!st.editor || !cmp.fxRegion) return;
    var R = cmp.fxRegion, T = fxTgtB(cmp), ch = T.chain, foc = st.focus === 'editor';
    clearRect(g, R.x, R.y, R.w, R.h);
    hits.splice(0, hits.length, ...hits.filter(function (h) { var hx = (parseFloat(h.l) - PADX) / CW, hy = (h.t - PADY) / LH; return !(hx >= R.x && hx < R.x + R.w && hy >= R.y && hy < R.y + R.h); }));
    g.box(R.x, R.y, R.w, R.h, 'Effects', foc ? PAL.acc : PAL.line, PAL.acc, R.w > 70 ? 'changes apply live' : '');
    hit(hits, R.x + 1, R.y, 9, 'Focus the effects editor', function () { cmp.setState({ focus: 'editor' }); });
    var ix = R.x + 2, iw = R.w - 4, y = R.y + 1;
    /* target tabs: master | the selected song-map row */
    var x = ix; x += g.text(x, y, 'target', PAL.dim) + 2;
    x += button(g, hits, x, y, 'master', T.master, function () { cmp.setState({ fxTarget: 'master', fxSel: 0, parSel: 0, focus: 'editor' }); }, 'Edit the master chain') + 1;
    var noRows = R.tiny || !cmp.mapGeom || cmp.mapGeom.mode === 'summary';
    var rowLbl = noRows ? fxRows(cmp)[clamp(st.tgt || 1, 1, fxRows(cmp).length - 1)].lbl : (cmp.mapGeom && cmp.mapGeom.rows.length ? cmp.mapGeom.rows[clamp(st.mapSel || 0, 0, cmp.mapGeom.rows.length - 1)].lbl : '—');
    var rowT = rowLbl + (T.master || !T.G || T.G.chs.length < 2 ? '' : ' · ' + T.G.chs.length + ' ch');
    if (!T.master) g.text(x, y, '██', T.col);
    x += 3; x += button(g, hits, x, y, rowT, !T.master, function () { var n = fxRows(cmp).length; cmp.setState({ fxTarget: 'row', fxSel: 0, parSel: 0, focus: 'editor', tgt: noRows && !T.master ? ((st.tgt || 1) % (n - 1)) + 1 : st.tgt }); }, noRows ? 'Next group' : 'Edit the selected song-map row') + 1;
    if (noRows && x + 3 <= ix + iw) { g.text(x, y, '‹ ›', PAL.dim); hit(hits, x, y, 1, 'Previous group', function () { cmp.setState({ fxTarget: 'row', tgt: Math.max(1, (st.tgt || 1) - 1) }); }); hit(hits, x + 2, y, 1, 'Next group', function () { cmp.setState({ fxTarget: 'row', tgt: Math.min(fxRows(cmp).length - 1, (st.tgt || 1) + 1) }); }); }
    else if (iw - (x - ix) > 30) g.text(x + 1, y, T.master ? 'whole mix, after the groups' : '< follows the song-map row (↑↓)', PAL.faint, null, ix + iw - x - 1);
    y += R.tiny ? 1 : 2;
    var compact = R.h < 18 || iw < 60, pw = compact ? 0 : Math.max(16, Math.min(22, Math.floor((iw - 14) / Math.max(3, ch.length + 1)) - 4));
    /* the pedalboard */
    if (st.adding) {
      g.text(ix, y, 'ADD A PEDAL', PAL.acc); var ax = ix + 13;
      REGISTRY.forEach(function (r, i) { var on = i === st.addSel; var t = ' ' + r.name + ' '; if (ax + t.length > ix + iw) return; g.text(ax, y, t, on ? PAL.bg : PAL.fg, on ? PAL.acc : PAL.blk); hit(hits, ax, y, t.length, 'Add ' + r.name, function () { ch.splice(ch.length ? st.fxSel + 1 : 0, 0, makeFx(r.id)); cmp.setState({ adding: false, fxSel: ch.length > 1 ? st.fxSel + 1 : 0, parSel: 0 }); }); ax += t.length + 1; });
      g.text(ix + 13, y + 1, FXDESC[REGISTRY[st.addSel].id] + ' · ←→ pick · enter add · esc cancel', PAL.dim, null, iw - 13);
      y += 3;
    }
    if (!ch.length) {
      g.text(ix, y, 'IN ──>', PAL.dim); var bx = ix + 7;
      g.text(bx, y, '┌╌╌╌╌╌╌╌╌╌╌╌╌╌╌┐', PAL.dim); g.text(bx, y + 1, '╎ + add pedal  ╎', PAL.acc); g.text(bx, y + 2, '└╌╌╌╌╌╌╌╌╌╌╌╌╌╌┘', PAL.dim);
      hit(hits, bx, y + 1, 16, 'Add the first effect', function () { cmp.setState({ adding: true, addSel: 0, focus: 'editor' }); });
      g.text(bx + 17, y + 1, '──> OUT', PAL.dim);
      g.text(ix, y + 4, 'No pedals on ' + (T.master ? 'the master' : T.lbl) + ' yet. Press a or click + add pedal.', PAL.fg, null, iw);
      g.text(ix, y + 5, T.master ? 'The master chain processes the whole mix.' : 'This chain processes ' + rowT + ' before the master chain.', PAL.dim, null, iw);
      return;
    }
    if (compact) {
      var cx = ix; cx += g.text(cx, y, 'in ', PAL.faint);
      ch.forEach(function (f, i) { var on = i === st.fxSel, t = (f.bypass ? '(' + f.name + ')' : f.name), lab = ' ' + (i + 1) + ' ' + t + (f.bypass ? ' byp ' : ' on ');
        if (cx + lab.length + 4 > ix + iw) { if (!ch.over) g.text(ix + iw - 1, y, '›', PAL.dim); return; } g.text(cx, y, lab, on ? PAL.bg : f.bypass ? PAL.dim : PAL.fg, on ? (st.moving ? '#B49CF0' : PAL.acc) : PAL.blk);
        hit(hits, cx, y, lab.length, 'Select ' + f.name, function () { cmp.setState({ fxSel: i, parSel: 0, focus: 'editor' }); }); cx += lab.length; cx += g.text(cx, y, '─>', PAL.faint); });
      g.text(cx, y, ' + ', PAL.acc); hit(hits, cx, y, 3, 'Add an effect', function () { cmp.setState({ adding: true, addSel: 0, focus: 'editor' }); });
      var f0 = ch[st.fxSel]; y += R.tiny ? 1 : 2;
      if (f0) f0.params.forEach(function (p, i) { if (y + i >= R.y + R.h - 2) return; var on = i === st.parSel && foc, sw = Math.max(6, iw - 26);
        g.text(ix, y + i, p.label, on ? PAL.hi : PAL.fg, null, 9); slider(g, cmp, ix + 10, y + i, sw, p, f0.bypass ? PAL.dim : T.col, on);
        g.rtext(ix + iw - 4, y + i, fmtVal(p), Math.abs(p.v - p.def) > 1e-9 ? PAL.hi : PAL.dim); if (Math.abs(p.v - p.def) > 1e-9) { g.text(ix + iw - 3, y + i, '[0]', PAL.dim); hit(hits, ix + iw - 3, y + i, 3, 'Reset ' + p.label, function () { p.v = p.def; }); }
        hit(hits, ix, y + i, 9, 'Select ' + p.label, function () { cmp.setState({ parSel: i, focus: 'editor' }); }); });
    } else {
      var px = ix; g.text(px, y + 2, 'IN', PAL.dim); px += 3;
      var first = clamp(st.fxSel - Math.floor((iw - 20) / (pw + 4)) + 1, 0, ch.length - 1), shown = 0;
      if (first > 0) { g.text(px, y + 2, '‹', PAL.dim); px += 1; }
      for (var i = first; i < ch.length; i++) {
        if (px + 4 + pw + 18 > ix + iw && i > st.fxSel) { g.text(px, y + 2, '›', PAL.dim); break; }
        (function (f, i) {
          var on = i === st.fxSel, mv = on && st.moving, bc = mv ? '#B49CF0' : on ? (foc ? PAL.acc : PAL.fg) : f.bypass ? PAL.faint : PAL.line;
          g.text(px, y + 2, '──>', PAL.dim); px += 4;
          var b = { x: px, y: y, w: pw, h: 6 };
          g.box(b.x, b.y, b.w, b.h, (i + 1) + ' ' + (f.bypass ? '(' + f.name + ')' : f.name), bc, on ? PAL.hi : f.bypass ? PAL.dim : PAL.fg);
          if (f.bypass) { for (var q = 1; q < pw - 1; q++) { g.set(b.x + q, b.y + b.h - 1, '╌', bc); } for (q = 1; q < 5; q++) { g.set(b.x, b.y + q, '╎', bc); g.set(b.x + pw - 1, b.y + q, '╎', bc); } }
          g.text(b.x + 2, b.y + 1, fxMiniWave(E.phase, pw - 4, !f.bypass, i), f.bypass ? PAL.faint : mix(PAL.bg, T.col, 0.85));
          f.params.slice(0, 2).forEach(function (p, j) { g.text(b.x + 2, b.y + 2 + j, p.label, PAL.dim, null, 8); g.rtext(b.x + pw - 3, b.y + 2 + j, fmtVal(p), f.bypass ? PAL.dim : PAL.fg); });
          var fs = f.bypass ? '[ BYP ]' : '[ ON  ]'; g.text(b.x + 2, b.y + 4, fs, f.bypass ? PAL.dim : PAL.bg, f.bypass ? PAL.blk : T.col);
          hit(hits, b.x + 2, b.y + 4, 7, (f.bypass ? 'Enable ' : 'Bypass ') + f.name, function () { f.bypass = !f.bypass; });
          g.text(b.x + pw - 3, b.y + 4, 'x', PAL.dim); hit(hits, b.x + pw - 3, b.y + 4, 1, 'Remove ' + f.name, function () { ch.splice(i, 1); cmp.setState({ fxSel: clamp(st.fxSel, 0, Math.max(0, ch.length - 1)) }); });
          if (mv) g.text(b.x + pw - 6, b.y + 4, '<>', '#B49CF0');
          hit(hits, b.x + 1, b.y + 1, pw - 2, 'Select ' + f.name + ' (drag to move)', function () { cmp.setState({ fxSel: i, parSel: 0, focus: 'editor' }); });
          cmp.pedals = (cmp.pedals || []).concat([{ x: b.x, y: b.y, w: pw, h: 6, i: i }]);
          px += pw;
        })(ch[i], i);
      }
      g.text(px, y + 2, '──>', PAL.dim); px += 4;
      if (px + 8 < ix + iw - 6) { g.text(px, y + 1, '┌╌╌╌╌╌┐', PAL.dim); g.text(px, y + 2, '╎ add ╎', PAL.acc); g.text(px, y + 3, '└╌╌╌╌╌┘', PAL.dim); hit(hits, px, y + 2, 7, 'Add an effect', function () { cmp.setState({ adding: true, addSel: 0, focus: 'editor' }); }); px += 8; g.text(px, y + 2, '──> ' + (T.master ? 'OUT' : 'MASTER'), PAL.dim); }
      /* faders for the selected pedal */
      var f = ch[st.fxSel], fy = y + 7, fh = Math.min(9, R.y + R.h - 2 - fy - 2);
      if (f && fh >= 4) {
        g.text(ix, fy, (f.name + ' · ' + f.impl).toUpperCase(), PAL.acc); g.text(ix + f.name.length + 12, fy, FXDESC[f.id] + (f.bypass ? ' · bypassed' : ''), PAL.dim, null, iw - 30);
        var fw = 12, top = fy + 2, h2 = fh - 1;
        f.params.forEach(function (p, i) {
          var cx2 = ix + i * (fw + 2); if (cx2 + fw > ix + iw) return;
          var on = i === st.parSel && foc, t = (p.v - p.min) / (p.max - p.min), filled = Math.round(t * h2 * 8), dpos = Math.round((p.def - p.min) / (p.max - p.min) * (h2 - 1)), col = f.bypass ? PAL.dim : T.col;
          if (i === st.parSel) g.bgfill(cx2 - 1, fy + 1, fw + 1, fh + 2, foc ? PAL.sel : mix(PAL.bg, PAL.sel, 0.5));
          for (var r = 0; r < h2; r++) { var fromBot = h2 - 1 - r, fill = clamp(filled - fromBot * 8, 0, 8), yy = top + r;
            g.set(cx2 + 4, yy, fill ? ' ▁▂▃▄▅▆▇█'[fill] : '│', fill ? (on ? PAL.hi : col) : PAL.line); g.set(cx2 + 5, yy, fill ? ' ▁▂▃▄▅▆▇█'[fill] : ' ', fill ? (on ? PAL.hi : col) : PAL.line);
            if (fromBot === dpos) { g.set(cx2 + 3, yy, '-', PAL.dim); g.set(cx2 + 6, yy, '-', PAL.dim); } }
          g.text(cx2 + Math.max(0, Math.floor((fw - p.label.length) / 2)), fy + 1, p.label, on ? PAL.hi : PAL.fg, null, fw);
          var vs = fmtVal(p), diff = Math.abs(p.v - p.def) > 1e-9; g.text(cx2 + Math.max(0, Math.floor((fw - vs.length) / 2)), top + h2, vs, diff ? PAL.hi : PAL.dim);
          if (diff) { g.text(cx2 + 4, top + h2 + 1, '[0]', PAL.dim); hit(hits, cx2 + 4, top + h2 + 1, 3, 'Reset ' + p.label + ' to ' + p.def, function () { p.v = p.def; }); }
          hit(hits, cx2, fy + 1, fw, 'Select ' + p.label, function () { cmp.setState({ parSel: i, focus: 'editor' }); });
          cmp.drags.push({ x: cx2 + 3, y: top, w: 4, h: h2, v: true, set: function (fy2) { p.v = p.min + clamp(fy2, 0, 1) * (p.max - p.min); if (p.step) p.v = Math.round(p.v / p.step) * p.step; } });
          cmp.wheels.push({ x: cx2, y: top, w: fw, h: h2, go: function (d) { p.v = clamp(p.v - d * Math.max(p.step || 0, (p.max - p.min) / 100), p.min, p.max); } });
        });
      }
    }
    /* signal summary + cost */
    if (R.tiny) return;
    var sy = R.y + R.h - 2, stems = Object.keys(C.groups).filter(function (k2) { return C.groups[k2].some(function (f) { return !f.bypass; }); }).length;
    var nfx = C.master.length + Object.keys(C.groups).reduce(function (a, k2) { return a + C.groups[k2].filter(function (f) { return !f.bypass; }).length; }, 0), load = Math.min(1, 0.04 + stems * 0.07 + nfx * 0.02);
    var path = (T.master ? 'groups + mix' : rowT) + ' > ' + ch.map(function (f) { return f.bypass ? '(' + f.name + ')' : f.name; }).join(' > ') + (T.master ? ' > out' : ' > master');
    g.text(ix, sy, path, PAL.dim, null, iw - (iw > 70 ? 28 : 0));
    if (iw > 70) { var s2 = 'stems ' + stems + '  cpu '; g.text(ix + iw - 26, sy, s2, PAL.dim); for (var k = 0; k < 8; k++) g.set(ix + iw - 26 + s2.length + k, sy, k < Math.round(load * 8) ? '█' : '░', k < Math.round(load * 8) ? (load >= 0.7 ? '#EE8A72' : PAL.acc) : PAL.line); g.rtext(ix + iw - 1, sy, Math.round(load * 100) + '%', PAL.dim); }
  },
  pointerDown: function (cmp, c) { var p = (cmp.pedals || []).find(function (r) { return c.x >= r.x && c.x < r.x + r.w && Math.floor(c.y) === r.y; }); if (p) { cmp.reorder = true; cmp.setState({ fxSel: p.i, moving: true, focus: 'editor' }); } },
  pointerMove: function (cmp, c) { if (!cmp.reorder) return; var p = (cmp.pedals || []).find(function (r) { return c.x >= r.x && c.x < r.x + r.w; }); if (p && p.i !== cmp.state.fxSel) { var ch = fxTgtB(cmp).chain; ch.splice(p.i, 0, ch.splice(cmp.state.fxSel, 1)[0]); cmp.setState({ fxSel: p.i }); } },
  pointerUp: function (cmp) { if (cmp.reorder) { cmp.reorder = false; cmp.setState({ moving: false }); } }
};

/* ---- names the brief asks for ---- */
function pEffectsEditor(g, E, hits, b, cmp) { cmp.fxRegion = b; return IDEA.draw(g, E, hits, cmp, cmp.layout); }
function adjustEffectsLayout(cmp, L) { return IDEA.adjustLayout(cmp, L); }
function effectsEditorKey(cmp, e) { return IDEA.key(cmp, e); }
