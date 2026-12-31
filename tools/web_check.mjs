// Checks a browser build against the normal one, preset by preset. Run by tools/web.py.
// Usage: node tools/web_check.mjs <Name> <renderer built from tools/render.cpp>
import { readFileSync, writeFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';

const SAMPLE_RATE = 44100;
const BPM = 120;
const SECONDS = 4;
const FRAMES = SAMPLE_RATE * SECONDS;
const BROWSER_BLOCK = 128;
const SKIPPED_SECONDS = 0.03; // not compared: the browser build fades in over the first 20 ms

const MAX_DIFFERENCE_DB = -60;
const MAX_PEAK = 0.99;

const NOTE_ON = 0;
const NOTE_OFF = 1;
// The 'onefinger' riff in tools/render.cpp: a note each bar of 2 s, held for 1.9 s.
const RIFF_NOTES = [60, 69];
const RIFF_BEATS = 8;
const BAR_SECONDS = 2;
const NOTE_SECONDS = 1.9;

const [name, renderer] = process.argv.slice(2);
const lowName = name.toLowerCase();
const inFile = `out/bin/web-${lowName}-in.f32`;
const outFile = `out/bin/web-${lowName}-out.f32`;

const wasmBytes = readFileSync(`out/web/${lowName}.wasm`);
const wasmModule = new WebAssembly.Module(wasmBytes);

function readInfo() {
  const [section] = WebAssembly.Module.customSections(wasmModule, 'kaiho');
  return JSON.parse(String.fromCharCode(...new Uint8Array(section)));
}

// The build asks for a few system calls it never needs while playing.
function emptyImports() {
  const imports = {};
  for (const wanted of WebAssembly.Module.imports(wasmModule)) {
    imports[wanted.module] ||= {};
    imports[wanted.module][wanted.name] = () => 0;
  }
  return imports;
}

// A chord with a beat to it, for effects. Left and right take turns in the array, frame by frame.
function makeInput() {
  const input = new Float32Array(FRAMES * 2);
  for (let i = 0; i < FRAMES; i++) {
    const t = i / SAMPLE_RATE;
    const level = 0.12 * Math.exp(-3 * (t % 0.5));
    input[2 * i] = level * (Math.sin(1382.3 * t) + Math.sin(1741.5 * t));
    input[2 * i + 1] = level * (Math.sin(1382.3 * t) + Math.sin(2073.5 * t));
  }
  return input;
}

function startPlugin(preset) {
  const plugin = new WebAssembly.Instance(wasmModule, emptyImports()).exports;
  plugin._initialize?.();
  plugin.init(SAMPLE_RATE);
  preset.values.forEach((value, i) => plugin.setParam(i, value));
  plugin.setTransport(BPM, 0, 1);
  return plugin;
}

function sendNotes(plugin, start, frames) {
  const isInBlock = (frame) => frame >= start && frame < start + frames;
  RIFF_NOTES.forEach((note, bar) => {
    const on = bar * BAR_SECONDS * SAMPLE_RATE;
    const off = Math.round((bar * BAR_SECONDS + NOTE_SECONDS) * SAMPLE_RATE);
    if (isInBlock(on)) plugin.event(NOTE_ON, note, 0.8, on - start);
    if (isInBlock(off)) plugin.event(NOTE_OFF, note, 0, off - start);
  });
}

function processBlock(plugin, input, output, start, frames) {
  for (let c = 0; c < 2; c++) {
    const channel = new Float32Array(plugin.memory.buffer, plugin.input(c), frames);
    for (let i = 0; i < frames; i++) channel[i] = input[2 * (start + i) + c];
  }
  plugin.process(frames);
  for (let c = 0; c < 2; c++) {
    const channel = new Float32Array(plugin.memory.buffer, plugin.output(c), frames);
    for (let i = 0; i < frames; i++) output[2 * (start + i) + c] = channel[i];
  }
}

// Returns the sound, and the percentage of one core it took.
function playInBrowserBuild(preset, input, isInstrument) {
  const plugin = startPlugin(preset);
  const output = new Float32Array(FRAMES * 2);
  const startTime = performance.now();
  for (let start = 0; start < FRAMES; start += BROWSER_BLOCK) {
    const frames = Math.min(BROWSER_BLOCK, FRAMES - start);
    if (isInstrument) sendNotes(plugin, start, frames);
    processBlock(plugin, input, output, start, frames);
  }
  const load = (performance.now() - startTime) / (SECONDS * 10);
  return { output, load };
}

function playInNormalBuild(presetIndex, isInstrument) {
  const source = isInstrument ? ['riff:onefinger', String(RIFF_BEATS)] : [inFile];
  execFileSync(renderer, [String(presetIndex), String(BPM), outFile, ...source]);
  return new Float32Array(new Uint8Array(readFileSync(outFile)).buffer);
}

function compare(output, expected) {
  let differenceEnergy = 0;
  let expectedEnergy = 0;
  let outputEnergy = 0;
  let peak = 0;
  for (let i = 0; i < output.length; i++) {
    peak = Math.max(peak, Math.abs(output[i]));
    if (i < 2 * SKIPPED_SECONDS * SAMPLE_RATE) continue;
    differenceEnergy += (output[i] - expected[i]) ** 2;
    expectedEnergy += expected[i] ** 2;
    outputEnergy += output[i] ** 2;
  }
  const isHeard = expectedEnergy > 0 && outputEnergy > 0;
  const differenceDb = 10 * Math.log10(differenceEnergy / expectedEnergy + 1e-20);
  return { isHeard, differenceDb, peak };
}

const info = readInfo();
const input = makeInput();
writeFileSync(inFile, new Uint8Array(input.buffer));

let worstDb = -Infinity;
let loudest = 0;
let highestLoad = 0;
info.presets.forEach((preset, index) => {
  const { output, load } = playInBrowserBuild(preset, input, info.instrument);
  const { isHeard, differenceDb, peak } = compare(
    output,
    playInNormalBuild(index, info.instrument),
  );
  if (!isHeard) {
    console.error(`${name}, ${preset.name}: silent`);
    process.exit(1);
  }
  worstDb = Math.max(worstDb, differenceDb);
  loudest = Math.max(loudest, peak);
  highestLoad = Math.max(highestLoad, load);
});

const ok = worstDb < MAX_DIFFERENCE_DB && loudest <= MAX_PEAK;
const kilobytes = wasmBytes.length / 1024;
console.log(
  `${ok ? 'ok  ' : 'FAIL'} ${name}: browser build within ${worstDb.toFixed(0)} dB of the plugin, ` +
    `peak ${loudest.toFixed(2)}, ${highestLoad.toFixed(1)}% of one core, ` +
    `${kilobytes.toFixed(0)} KB`,
);
process.exit(ok ? 0 : 1);
