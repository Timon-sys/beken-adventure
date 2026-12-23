// Lite cam long-term stream monitor.
// Open the STATUS page http://<cam-ip>:8080/ (not /stream: Firefox crashes when a script runs
// inside its MJPEG view), F12 > Console, paste this, Enter.
// It takes over the single stream slot itself (the browser's own view is closed),
// counts every real JPEG, and shows fps, hiccups (>0.5 s), hangs (>3 s), max gap,
// last-frame age and reconnects. Auto-reconnects if no frame for 10 s.
// In the console: sw.report() prints the summary, sw.events lists every hiccup/hang.
(() => {
  const HICCUP = 500, HANG = 3000, WATCHDOG = 10000;
  document.querySelectorAll('img').forEach(i => { i.src = ''; }); document.body.innerHTML = '';
  document.body.style.cssText = 'margin:0;background:#111;color:#eee;font:14px monospace';
  const img = document.createElement('img');
  img.style.cssText = 'display:block;max-width:100vw;max-height:80vh;margin:auto';
  const box = document.createElement('pre');
  box.style.cssText = 'position:fixed;top:8px;left:8px;background:#000c;padding:8px 10px;margin:0;line-height:1.4';
  document.body.append(img, box);

  const t0 = Date.now(), recent = [];
  const sw = window.sw = { frames: 0, hiccups: 0, hangs: 0, maxGap: 0, reconnects: 0, events: [], last: 0 };
  const fmt = ms => { const s = Math.floor(ms / 1000); return `${Math.floor(s / 3600)}h${String(Math.floor(s / 60) % 60).padStart(2, '0')}m${String(s % 60).padStart(2, '0')}s`; };
  const clock = t => new Date(t).toLocaleTimeString();

  function onFrame(jpg) {
    const now = Date.now();
    if (sw.last) {
      const gap = now - sw.last;
      if (gap > sw.maxGap) sw.maxGap = gap;
      if (gap > HANG) { sw.hangs++; sw.events.push(`${clock(now)} HANG ${(gap / 1000).toFixed(1)} s`); }
      else if (gap > HICCUP) { sw.hiccups++; sw.events.push(`${clock(now)} hiccup ${(gap / 1000).toFixed(2)} s`); }
    }
    sw.last = now; sw.frames++; recent.push(now);
    const old = img.src; img.src = URL.createObjectURL(new Blob([jpg], { type: 'image/jpeg' }));
    if (old.startsWith('blob:')) URL.revokeObjectURL(old);
  }

  function find(buf, a, b, from) {
    for (let i = from; i < buf.length - 1; i++) if (buf[i] === a && buf[i + 1] === b) return i;
    return -1;
  }

  async function run() {
    for (;;) {
      const ctl = new AbortController();
      let buf = new Uint8Array(0), scan = 0;
      const dog = setInterval(() => { if (Date.now() - sw.last > WATCHDOG) ctl.abort(); }, 1000);
      try {
        const r = await fetch('/stream',{ signal: ctl.signal, cache: 'no-store' });
        const rd = r.body.getReader();
        for (;;) {
          const { value, done } = await rd.read();
          if (done) break;
          const n = new Uint8Array(buf.length + value.length); n.set(buf); n.set(value, buf.length); buf = n;
          for (;;) {
            const s = find(buf, 0xff, 0xd8, 0); if (s < 0) { buf = buf.slice(-1); scan = 0; break; }
            const e = find(buf, 0xff, 0xd9, Math.max(s + 2, scan)); if (e < 0) { buf = buf.slice(s); scan = Math.max(0, buf.length - 1); break; }
            onFrame(buf.slice(s, e + 2)); buf = buf.slice(e + 2); scan = 0;
          }
        }
      } catch (e) { /* abort or network error */ }
      clearInterval(dog);
      sw.reconnects++; sw.events.push(`${clock(Date.now())} RECONNECT`);
      await new Promise(r => setTimeout(r, 1000));
    }
  }

  sw.report = () => {
    const up = Date.now() - t0, age = sw.last ? Date.now() - sw.last : 0;
    return `running ${fmt(up)}  (since ${clock(t0)})\n` +
      `fps (last 5 s): ${recent.length / 5}   avg: ${(sw.frames / (up / 1000)).toFixed(2)}\n` +
      `frames: ${sw.frames}\n` +
      `last frame: ${(age / 1000).toFixed(1)} s ago${age > HANG ? '  <<< HANGING' : ''}\n` +
      `hiccups >0.5 s: ${sw.hiccups}   hangs >3 s: ${sw.hangs}   max gap: ${(sw.maxGap / 1000).toFixed(2)} s\n` +
      `reconnects: ${sw.reconnects}\n` +
      (sw.events.length ? 'last events:\n  ' + sw.events.slice(-6).join('\n  ') : '');
  };
  setInterval(() => {
    const now = Date.now(); while (recent.length && recent[0] < now - 5000) recent.shift();
    box.textContent = sw.report();
    box.style.color = now - sw.last > HANG ? '#f66' : '#eee';
  }, 250);
  setInterval(() => console.log(sw.report()), 60000);
  run();
})();
