// Runs a plugin's real sound code over a whole loop at once, faster than it plays. The page uses
// it to draw what a plugin does to a sound, to match the loudness, and to get the notes that Note
// Catcher catches. It knows nothing about the page, so a worker can run it.
import { clamp } from '../math.js';

const FRAMES_PER_BLOCK = 1024;
const WAVEFORM_BARS = 200;
/** Ear safety: the loudest moment is a fifth of a second long. */
const LOUDEST_MOMENT_SECONDS = 0.2;
const LOWEST_TRIM = 0.05;

const SECONDS_PER_MINUTE = 60;

/** The plugin's code never uses the system functions its compiler lists. */
function stubImports(module) {
  const imports = {};
  for (const { module: group, name } of WebAssembly.Module.imports(module)) {
    imports[group] ??= {};
    imports[group][name] = () => 0;
  }
  return imports;
}

/** Resolves to a plugin's sound code, ready for renderLoop. */
export async function loadPlugin(wasm) {
  const module = await WebAssembly.compile(wasm);
  const { exports } = await WebAssembly.instantiate(module, stubImports(module));
  exports._initialize?.();
  return exports;
}

/**
 * Plays the loop through the plugin. The sound has channels (two arrays), sampleRate, bpm and
 * beats. It is played twice and the second time is kept, because a loop that goes round and round
 * is heard with the echoes of the time before.
 *
 * Returns the peaks to draw and the trim, which is the gain that makes the plugin as loud as the
 * original. It can turn down a lot, but up only to the highest trim.
 */
export function renderLoop(plugin, sound, values, highestTrim) {
  startPlugin(plugin, sound, values);
  playThrough(plugin, sound);
  return measured(sound, playThrough(plugin, sound), highestTrim);
}

/** Catches the notes in a loop. Also returns the sound with the notes playing along. */
export function catchNotes(plugin, sound, values, previewValues) {
  startPlugin(plugin, sound, values);
  playThrough(plugin, sound);
  const notes = Array.from({ length: plugin.catchNotes() }, (_, index) => ({
    start: plugin.caughtNote(index, 0),
    length: plugin.caughtNote(index, 1),
    note: plugin.caughtNote(index, 2),
    velocity: plugin.caughtNote(index, 3),
    isHarmony: plugin.caughtNote(index, 4) > 0,
  }));

  setValues(plugin, previewValues);
  plugin.setTransport(sound.bpm, 0, 1);
  const channels = playThrough(plugin, sound);
  return { ...measured(sound, channels, 1), notes, channels };
}

function startPlugin(plugin, { sampleRate, bpm }, values) {
  plugin.init(sampleRate);
  setValues(plugin, values);
  plugin.setTransport(bpm, 0, 1);
}

const setValues = (plugin, values) =>
  values.forEach((value, index) => plugin.setParam(index, value));

export const loopFrames = ({ bpm, beats, sampleRate }) =>
  Math.round(((beats * SECONDS_PER_MINUTE) / bpm) * sampleRate);

function playThrough(plugin, sound) {
  const frames = loopFrames(sound);
  const output = [new Float32Array(frames), new Float32Array(frames)];
  for (let start = 0; start < frames; start += FRAMES_PER_BLOCK) {
    const count = Math.min(FRAMES_PER_BLOCK, frames - start);
    for (let side = 0; side < 2; side++) {
      const input = samplesAt(plugin, plugin.input(side), count).fill(0);
      input.set(sound.channels[side].subarray(start, start + count));
    }
    plugin.process(count);
    for (let side = 0; side < 2; side++) {
      output[side].set(samplesAt(plugin, plugin.output(side), count), start);
    }
  }
  return output;
}

/** Made afresh each time, because growing the plugin's memory would leave an old view empty. */
const samplesAt = (plugin, address, count) =>
  new Float32Array(plugin.memory.buffer, address, count);

function measured(sound, channels, highestTrim) {
  const original = loudness(sound.channels, sound.sampleRate);
  const rendered = loudness(channels, sound.sampleRate);
  const trim = Math.min(original.average / rendered.average, original.most / rendered.most);
  return {
    peaks: waveformPeaks(channels),
    trim: Number.isFinite(trim) ? clamp(trim, LOWEST_TRIM, highestTrim) : 1,
  };
}

function loudness(channels, sampleRate) {
  const momentFrames = Math.round(LOUDEST_MOMENT_SECONDS * sampleRate);
  const frames = channels[0].length;
  let total = 0;
  let moment = 0;
  let most = 0;
  for (let start = 0; start < frames; start += momentFrames) {
    moment = 0;
    const end = Math.min(frames, start + momentFrames);
    for (const samples of channels) {
      for (let index = start; index < end; index++) moment += samples[index] * samples[index];
    }
    total += moment;
    most = Math.max(most, moment);
  }
  return {
    average: Math.sqrt(total / (2 * frames)),
    most: Math.sqrt(most / (2 * momentFrames)),
  };
}

function waveformPeaks(channels) {
  const frames = channels[0].length;
  return Array.from({ length: WAVEFORM_BARS }, (_, bar) => {
    const end = Math.round(((bar + 1) * frames) / WAVEFORM_BARS);
    let peak = 0;
    for (const samples of channels) {
      for (let index = Math.round((bar * frames) / WAVEFORM_BARS); index < end; index++) {
        peak = Math.max(peak, Math.abs(samples[index]));
      }
    }
    return peak;
  });
}
