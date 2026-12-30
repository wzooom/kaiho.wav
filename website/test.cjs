// Opens the built site in a real browser and checks that it works and stays quiet and safe.
//   node test.cjs <address>      needs: npm install playwright && npx playwright install chromium
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright');
const url = process.argv[2] || 'http://localhost:8080/', bad = [];
const want = (ok, what) => { console.log(ok ? 'ok   ' : 'FAIL ', what); if (!ok) bad.push(what); };
(async () => {
  const b = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required', '--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'] });
  const open = async (width, height) => {
    const p = await b.newPage({ viewport: { width, height } });
    p.on('pageerror', e => want(false, 'page error: ' + e.message));
    p.on('response', r => r.status() >= 400 && new URL(r.url()).origin === new URL(url).origin && want(false, r.status() + ' ' + r.url()));
    // Listen to exactly what would reach the speakers.
    await p.addInitScript(() => {
      const connect = AudioNode.prototype.connect; window.__loud = { peak: 0, sum: 0, n: 0 };
      AudioNode.prototype.connect = function (to, ...a) {
        if (to === this.context.destination) {
          const s = this.context.createScriptProcessor(4096, 2, 1); connect.call(this, s); connect.call(s, to);
          s.onaudioprocess = e => { for (let c = 0; c < 2; c++) for (const x of e.inputBuffer.getChannelData(c)) { __loud.peak = Math.max(__loud.peak, Math.abs(x)); __loud.sum += x * x; __loud.n++; } };
        }
        return connect.call(this, to, ...a);
      };
    });
    await p.goto(url); await p.waitForTimeout(600); return p;
  };
  const loud = async (p, ms) => { await p.evaluate(() => { __loud.peak = __loud.sum = __loud.n = 0; }); await p.waitForTimeout(ms); return p.evaluate(() => ({ peak: __loud.peak, avg: Math.sqrt(__loud.sum / (__loud.n || 1)) })); };
  await Promise.all([
    ...[[360, 740], [390, 844], [768, 1024], [1360, 820]].map(async ([w, h]) => {
      const p = await open(w, h);
      for (const i of [0, 1, 2]) { await p.click(`[data-p="${i}"]`); await p.waitForTimeout(150); want(await p.evaluate(() => document.documentElement.scrollWidth <= innerWidth), `fits a ${w} pixel wide screen, plugin ${i + 1}`); }
      await p.close();
    }),
    (async () => {
      const p = await open(1200, 800);
      const files = await p.evaluate(() => [...new Set(DEMOS.flatMap(q => q.demos).flatMap(d => [d.on, d.off]).filter(Boolean).map(c => 'audio/' + c.f))].concat(Object.values(INSTRUMENTS).map(i => `instruments/${i.file}.wasm`)));
      const missing = await p.evaluate(async f => (await Promise.all(f.map(async x => (await fetch(x)).ok ? '' : x))).filter(Boolean), files);
      want(!missing.length, `${files.length} sound files load ${missing}`);
      want((await loud(p, 500)).peak === 0, 'silent until asked');
      await p.fill('#vol', '100'); await p.click('#play'); await p.waitForTimeout(900);
      let m = await loud(p, 2500); want(m.avg > .01 && m.peak <= .6, `clip plays, peak ${m.peak.toFixed(2)}`);
      await p.click('#play'); await p.waitForTimeout(700); want((await loud(p, 400)).peak < 1e-4, 'stop is silent');
      await p.click('[data-p="1"]');
      const keys = [...'AWSEDFTGYHUJKOLP'].map(k => 'Key' + k);
      for (let i = 0; i < 3; i++) { for (const k of keys) await p.keyboard.down(k); await p.waitForTimeout(500); if (i < 2) for (const k of keys) await p.keyboard.up(k); }
      m = await loud(p, 1200); want(m.avg > .01 && m.peak <= .6, `16 keys at once, peak ${m.peak.toFixed(2)}`);
      await p.evaluate(() => dispatchEvent(new Event('blur'))); await p.waitForTimeout(500); want((await loud(p, 400)).peak < 1e-4, 'no stuck notes when the page loses focus');
      await p.click('#every'); want((await p.$$eval('#picks input', x => x.every(e => e.checked))) && /Download \d plugins/.test(await p.textContent('#take')), 'select all chooses every plugin');
      await p.click('#pick0'); want(await p.$eval('#every', e => !e.checked && e.indeterminate), 'leaving one out is shown');
      await p.close();
    })()]);
  await b.close(); if (bad.length) { console.log(bad.length, 'problems'); process.exit(1); }
})().catch(e => { console.error(e); process.exit(1); });
