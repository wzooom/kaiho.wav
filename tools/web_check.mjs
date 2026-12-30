// Checks a browser build against the normal one, preset by preset. Run by tools/web.py.
import { readFileSync, writeFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
const [name, render] = process.argv.slice(2), low = name.toLowerCase(), sr = 44100, bpm = 120, N = sr * 4;
const bytes = readFileSync(`out/web/${low}.wasm`);
const module = new WebAssembly.Module(bytes), info = JSON.parse(String.fromCharCode(...new Uint8Array(WebAssembly.Module.customSections(module, 'kaiho')[0]))), imports = {};
for (const i of WebAssembly.Module.imports(module)) (imports[i.module] ||= {})[i.name] = () => 0;
const input = new Float32Array(N * 2);   // a chord with a beat to it, for effects
for (let i = 0; i < N; i++) { const t = i / sr, a = 0.12 * Math.exp(-3 * (t % 0.5)); input[2 * i] = a * (Math.sin(1382.3 * t) + Math.sin(1741.5 * t)); input[2 * i + 1] = a * (Math.sin(1382.3 * t) + Math.sin(2073.5 * t)); }
const inFile = `out/bin/web-${low}-in.f32`, outFile = `out/bin/web-${low}-out.f32`; writeFileSync(inFile, new Uint8Array(input.buffer));
let worst = -Infinity, loudest = 0, slowest = 0;
info.presets.forEach((p, k) => {
  const x = new WebAssembly.Instance(module, imports).exports; x._initialize?.(); x.init(sr);
  p.values.forEach((v, i) => x.setParam(i, v)); x.setTransport(bpm, 0, 1);
  const notes = [60, 69], got = new Float32Array(N * 2); let t0 = performance.now();
  for (let pos = 0; pos < N; pos += 128) {
    const n = Math.min(128, N - pos);
    // The 'onefinger' riff in tools/render.cpp: a note each bar of 2 s, held for 1.9 s.
    if (info.instrument) notes.forEach((m, b) => { const on = b * 2 * sr, off = Math.round((b * 2 + 1.9) * sr); if (on >= pos && on < pos + n) x.event(0, m, 0.8, on - pos); if (off >= pos && off < pos + n) x.event(1, m, 0, off - pos); });
    go(pos, n);
  }
  function go(pos, n) {
    for (let c = 0; c < 2; c++) { const f = new Float32Array(x.memory.buffer, x.input(c), n); for (let i = 0; i < n; i++) f[i] = input[2 * (pos + i) + c]; }
    x.process(n);
    for (let c = 0; c < 2; c++) { const f = new Float32Array(x.memory.buffer, x.output(c), n); for (let i = 0; i < n; i++) got[2 * (pos + i) + c] = f[i]; }
  }
  slowest = Math.max(slowest, (performance.now() - t0) / (N / sr * 10));
  execFileSync(render, [String(k), String(bpm), outFile, ...(info.instrument ? ['riff:onefinger', '8'] : [inFile])]);
  const b = readFileSync(outFile), want = new Float32Array(b.buffer.slice(b.byteOffset, b.byteOffset + b.length));
  let d = 0, s = 0, g = 0;
  for (let i = 2 * 0.03 * sr; i < N * 2; i++) { d += (got[i] - want[i]) ** 2; s += want[i] ** 2; g += got[i] ** 2; loudest = Math.max(loudest, Math.abs(got[i])); }   // skips the limiter's 20 ms fade in
  if (!(s > 0 && g > 0)) { console.error(`${name}, ${p.name}: silent`); process.exit(1); }
  worst = Math.max(worst, 10 * Math.log10(d / s + 1e-20));
});
const ok = worst < -60 && loudest <= 0.99;
console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}: browser build within ${worst.toFixed(0)} dB of the plugin, peak ${loudest.toFixed(2)}, ${slowest.toFixed(1)}% of one core, ${(bytes.length / 1024).toFixed(0)} KB`);
process.exit(ok ? 0 : 1);
