// Lite cam: control panel for the GC0329 image sensor.
// Open the camera page http://<cam-ip>:8080/ , F12 > Console, paste this, Enter.
// (Chrome wants you to type "allow pasting" the first time.) Paste again or press X to close.
// After every write the camera sends all changed registers to the sensor again, in one burst. Too much of
// that can jam the sensor bus until the power is cut, so the panel sends as little as possible:
// sliders on release, unchanged values never, and nothing more after an error.
// Everything is lost when the camera reboots. "Save" keeps the values in this browser only.
(() => {
  if (window.camPanel) { window.camPanel.close(); return; }
  const PACE = 700;                       // ms between requests, the sensor bus doesn't like it faster
  const HB_DEF = 0x22c, HB_MAX = 0xfff, LINES_MAX = 4095;
  const lineMs = hb => (57.8 + hb * 0.0831) / 1000;       // from two measured points: 104 and 398 us
  const DEF = { '0:05': 2, '0:06': 0x2c, '0:4f': 1, '0:42': 0xfa, '0:70': 0x48, '0:71': 0x40, '0:d1': 0x28, '0:d2': 0x28, '0:d3': 0x40, '0:d5': 0, '0:43': 0, '1:13': 0x50 };
  const AE_REGS = ['0:03', '0:04', '0:72'], WB_REGS = ['0:77', '0:78', '0:79'];
  const reg = { ...DEF };                 // what the camera has, as far as we know
  const hex = n => '0x' + n.toString(16).padStart(2, '0');
  const sleep = ms => new Promise(r => setTimeout(r, ms));
  let closed = false, jammed = false;
  const JAM = 'The sensor bus is stuck. The picture still works, but settings don\'t. Unplug USB and battery, then start again.';

  // ---------------------------------------------------------------- camera access, strictly one at a time
  const todo = new Map(); let busy = false, chain = Promise.resolve();
  const http = path => (chain = chain.catch(() => {}).then(async () => {
    if (closed) throw Error('closed');
    const r = await fetch(path, { cache: 'no-store', headers: { Accept: 'text/plain' } });
    const t = (await r.text()).trim();
    await sleep(PACE);
    if (!r.ok) throw Error(`HTTP ${r.status}`);
    return t;
  }));
  async function writeReg(key, val) {
    const [page, r] = key.split(':');
    if (page === '1') await http('/set?reg=0xfe&val=1');
    let t;
    try { t = await http(`/set?reg=0x${r}&val=${hex(val)}`); }
    finally { if (page === '1') await http('/set?reg=0xfe&val=0'); }
    // with long exposures the next frame can take longer than the camera waits; it still applies the value then
    if (/error/.test(t) && !/not applied within/.test(t)) throw Error(t);
  }
  async function readReg(key) {
    const [page, r] = key.split(':');
    for (let i = 0; ; i++) {
      const t = await http(`/get?reg=0x${r}&page=${page}`), m = t.match(/= 0x([0-9a-f]+).*ok/i);
      if (m) return reg[key] = parseInt(m[1], 16);
      if (i) throw Error(t);              // failed twice: stop, the bus may be stuck
      await sleep(3000);
    }
  }
  // Only the newest value of each register is sent, so dragging a slider doesn't flood the camera.
  function set(values) {
    if (jammed) { draw(); return say(JAM, true); }
    for (const [k, v] of Object.entries(values)) { if (reg[k] === v && !todo.has(k)) continue; reg[k] = v; todo.delete(k); todo.set(k, v); }
    draw(); pump();
  }
  async function pump() {
    if (busy) return; busy = true;
    try {
      while (todo.size && !closed) {
        const [k, v] = todo.entries().next().value; todo.delete(k);
        say(`writing ${k} = ${hex(v)}` + (todo.size ? `, ${todo.size} more` : ''));
        await writeReg(k, v);
      }
      say('ready');
    } catch (e) { todo.clear(); failed(e); }
    busy = false;
  }
  const failed = e => { if (/I2C/.test(e.message)) { jammed = true; say(JAM, true); } else say('stopped: ' + e.message, true); };
  const idle = async () => { while (busy && !closed) await sleep(50); };
  async function refresh(keys) {
    await idle(); if (closed || jammed) return; busy = true;
    try { let n = 0; for (const k of keys) { say(`reading ${++n} of ${keys.length}`); await readReg(k); } say('ready'); }
    catch (e) { failed(e); }
    busy = false; draw(); if (todo.size) pump();
  }

  // ---------------------------------------------------------------- values
  const auto = () => reg['0:4f'] === 1, awb = () => !!(reg['0:42'] & 2);
  const hb = () => reg['0:05'] << 8 | reg['0:06'], lines = () => (reg['0:03'] || 0) << 8 | (reg['0:04'] || 0);
  const hbRegs = h => ({ '0:05': h >> 8, '0:06': h & 255 });
  function expoRegs(ms) {                 // lines first, longer lines only when 4095 are not enough
    let h = HB_DEF, n = Math.round(ms / lineMs(HB_DEF));
    if (n > LINES_MAX) { n = LINES_MAX; h = Math.min(HB_MAX, Math.round((ms * 1000 / LINES_MAX - 57.8) / 0.0831)); }
    n = Math.max(1, n);
    return { ...hbRegs(h), '0:03': n >> 8, '0:04': n & 255 };
  }
  const EXP_MIN = lineMs(HB_DEF), EXP_MAX = LINES_MAX * lineMs(HB_MAX), LOG = Math.log(EXP_MAX / EXP_MIN);
  const ms2s = ms => ms >= 1000 ? (ms / 1000).toFixed(2) + ' s' : ms >= 10 ? ms.toFixed(0) + ' ms' : ms.toFixed(1) + ' ms';
  const one = k => ({ get: () => reg[k], put: v => ({ [k]: v }) });
  const signed = v => v > 127 ? v - 256 : v;

  // ---------------------------------------------------------------- window
  const css = `#cp{position:fixed;inset:0;z-index:99999;background:#111;color:#ddd;font:13px monospace;display:flex;flex-wrap:wrap;overflow:auto}
#cp .pic{flex:3 1 480px;padding:12px;box-sizing:border-box}#cp .pic img{width:100%;max-height:80vh;object-fit:contain;background:#000}
#cp .ctl{flex:1 1 340px;padding:12px;box-sizing:border-box;border-left:1px solid #333}#cp h4{color:#fc6;margin:14px 0 4px;font:bold 13px monospace}
#cp .row{display:grid;grid-template-columns:110px 1fr 70px;gap:8px;align-items:center;margin:3px 0}#cp .row.off{opacity:.35}
#cp input[type=range]{width:100%;margin:0}#cp button,#cp select{font:12px monospace;background:#222;color:#ddd;border:1px solid #555;padding:4px 8px;margin:2px 4px 2px 0;cursor:pointer}
#cp button.on{background:#7cf;color:#111}#cp small{color:#999}#cp .say{min-height:1.4em;color:#7cf}#cp .bad{color:#f66}`;
  const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
  const img = el('img', { alt: 'live picture' }), info = el('div'), sayBox = el('div', { className: 'say' });
  const say = (t, bad) => { sayBox.textContent = t; sayBox.className = bad ? 'say bad' : 'say'; };
  const drawers = [], draw = () => drawers.forEach(f => f());
  function slider(name, min, max, get, put, show, on = () => true) {
    const i = el('input', { type: 'range', min, max, step: 1 }), o = el('span'), row = el('label', { className: 'row' }, name, i, o);
    i.oninput = () => { o.textContent = '...'; };
    i.onchange = () => set(put(+i.value));      // only when you let go
    drawers.push(() => { const v = get(); i.disabled = !on(); row.classList.toggle('off', !on()); if (v === undefined || isNaN(v)) { o.textContent = '?'; return; } i.value = v; o.textContent = show ? show(v) : v; });
    return row;
  }
  const button = (t, f, lit) => { const b = el('button', { textContent: t, onclick: f }); if (lit) drawers.push(() => b.classList.toggle('on', lit())); return b; };
  const basic = (name, k, min = 0, max = 255) => slider(name, min, max, one(k).get, one(k).put);

  const setAuto = on => {
    if (on) set({ ...hbRegs(HB_DEF), '0:4f': 1 });
    else { set({ '0:4f': 0 }); refresh(AE_REGS); }
  };
  async function preset(n) {
    if (jammed) return say(JAM, true);
    await idle(); busy = true; say('switching preset');
    try { const t = await http('/set?fps=' + n); if (/error/.test(t)) throw Error(t); say('ready'); } catch (e) { say(e.message, true); }
    busy = false; if (todo.size) pump();
  }
  const KEY = 'litecam-panel';
  const saved = () => { try { return JSON.parse(localStorage.getItem(KEY)); } catch { return null; } };
  function save() {
    const o = {}; for (const k of [...Object.keys(DEF), ...(auto() ? [] : AE_REGS), ...(awb() ? [] : WB_REGS)]) if (reg[k] !== undefined) o[k] = reg[k];
    localStorage.setItem(KEY, JSON.stringify(o)); say('saved in this browser');
  }

  const effects = el('select'); ['normal', 'negative', 'black/white', 'b/w negative'].forEach((t, i) => effects.append(el('option', { value: i, textContent: t })));
  effects.onchange = () => set({ '0:43': +effects.value }); drawers.push(() => { effects.value = reg['0:43']; });

  const root = el('div', { id: 'cp' }, el('style', { textContent: css }),
    el('div', { className: 'pic' }, img, info, el('small', { textContent: 'The camera has one stream. If the picture stays empty, close other viewers and press "restart picture".' }), el('br'),
      button('restart picture', () => play()), button('open snapshot', () => window.open('/snapshot'))),
    el('div', { className: 'ctl' }, button('X close', () => close()), button('read all', () => refresh(ALL())), sayBox,
      el('h4', { textContent: 'quick settings' }),
      button('defaults', () => set(DEF)),
      button('darker sky', () => set({ ...hbRegs(HB_DEF), '0:4f': 1, '1:13': 0x30 })),
      button('night, 1.6 s', () => set({ '0:4f': 0, ...expoRegs(EXP_MAX), '0:72': 0x80 })),
      button('save', save), button('load', () => { const s = saved(); s ? set(s) : say('nothing saved yet', true); }),
      el('h4', { textContent: 'exposure' }),
      button('auto', () => setAuto(true), auto), button('manual', () => setAuto(false), () => !auto()),
      slider('auto target', 0x10, 0xa0, one('1:13').get, one('1:13').put, null, auto),
      slider('auto stretch', 0, 100, () => (hb() - HB_DEF) / (HB_MAX - HB_DEF) * 100, v => hbRegs(Math.round(HB_DEF + v / 100 * (HB_MAX - HB_DEF))), () => 'x' + (lineMs(hb()) / lineMs(HB_DEF)).toFixed(1), auto),
      el('small', { textContent: 'stretch: longer automatic exposures, fewer pictures per second' }), el('br'),
      'preset ', ...[0, 1, 2].map(n => button(['0 long', '1 default', '2 fast'][n], () => preset(n))),
      slider('time', 0, 1000, () => Math.log(Math.max(1, lines()) * lineMs(hb()) / EXP_MIN) / LOG * 1000, v => expoRegs(EXP_MIN * Math.exp(v / 1000 * LOG)), () => ms2s(lines() * lineMs(hb())), () => !auto()),
      slider('gain (72)', 0, 255, one('0:72').get, one('0:72').put, null, () => !auto()),
      basic('gain (71)', '0:71'), basic('global gain', '0:70'),
      el('h4', { textContent: 'white balance' }),
      button('auto', () => set({ '0:42': reg['0:42'] | 2 }), awb), button('manual', () => { set({ '0:42': reg['0:42'] & ~2 }); refresh(WB_REGS); }, () => !awb()),
      ...[['red', '0:77'], ['green', '0:78'], ['blue', '0:79']].map(([n, k]) => slider(n, 0, 255, one(k).get, one(k).put, null, () => !awb())),
      el('h4', { textContent: 'look' }),
      slider('saturation', 0, 0x80, one('0:d1').get, v => ({ '0:d1': v, '0:d2': v })), basic('contrast', '0:d3', 0, 0x80),
      slider('brightness', -128, 127, () => signed(reg['0:d5']), v => ({ '0:d5': v & 255 })),
      el('label', { className: 'row' }, 'effect', effects)));

  // ---------------------------------------------------------------- picture + how much of it is pure white or black
  const cv = el('canvas', { width: 160, height: 120 }), cx = cv.getContext('2d', { willReadFrequently: true });
  const play = () => { img.src = ''; setTimeout(() => { if (!closed) img.src = '/stream?t=' + Date.now(); }, 600); };
  const meter = setInterval(() => {
    if (!img.naturalWidth) return;
    try {
      cx.drawImage(img, 0, 0, 160, 120); const d = cx.getImageData(0, 0, 160, 120).data; let s = 0, w = 0, b = 0;
      for (let i = 0; i < d.length; i += 4) { const y = .299 * d[i] + .587 * d[i + 1] + .114 * d[i + 2]; s += y; if (y > 250) w++; if (y < 5) b++; }
      info.textContent = `brightness ${(s / 19200).toFixed(0)} of 255   white ${(w / 192).toFixed(1)} %   black ${(b / 192).toFixed(1)} %`;
    } catch {}
  }, 1000);
  function close() { closed = true; clearInterval(meter); img.src = ''; root.remove(); delete window.camPanel; }
  const ALL = () => [...Object.keys(DEF), ...AE_REGS, ...WB_REGS];

  document.body.append(root);
  window.camPanel = { close, reg, set, refresh };
  draw(); play();
  // right after a boot nothing is changed yet, so there is no need to read anything
  http('/status').then(t => /sensor regs stored=0(?! \(dropped)/.test(t) ? say('ready') : refresh(ALL())).catch(failed);
})();
