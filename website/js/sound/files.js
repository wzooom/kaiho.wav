// Loads the files that sound is made from. Each is fetched once, and again only if it failed.
import { loopFrames } from './render-loop.js';

const SAMPLE_RATE = 44100;

const loading = new Map();

function once(key, load) {
  if (!loading.has(key)) {
    const result = load();
    result.catch(() => loading.delete(key));
    loading.set(key, result);
  }
  return loading.get(key);
}

async function fetchBytes(address) {
  const response = await fetch(address);
  if (!response.ok) throw Error(`${address} answered ${response.status}`);
  return response.arrayBuffer();
}

/** A plugin's .wasm. */
export const loadSoundCode = (file) => once(file, () => fetchBytes(`plugins/${file}`));

/** A clip from audio/, as an AudioBuffer that is exactly one loop long. Needs no startAudio(). */
export const loadClip = (sound) =>
  once(sound.file, async () => {
    const clip = await decode(sound.file);
    const loop = createBuffer(loopFrames({ ...sound, sampleRate: SAMPLE_RATE }));
    for (let side = 0; side < 2; side++) copyInto(loop, clip, side, 0);
    return loop;
  });

/** The kick on every beat of a sound, for as long as its loop. */
export const loadKicks = (sound) =>
  once(`kick for ${sound.file}`, async () => {
    const kick = await once('kick', () => decode('kick.mp3'));
    const loop = createBuffer(loopFrames({ ...sound, sampleRate: SAMPLE_RATE }));
    const beatSeconds = 60 / sound.bpm;
    for (let beat = 0; beat < sound.beats; beat++) {
      const start = Math.round(beat * beatSeconds * SAMPLE_RATE);
      for (let side = 0; side < 2; side++) copyInto(loop, kick, side, start);
    }
    return loop;
  });

async function decode(file) {
  const decoder = new (window.OfflineAudioContext || window.webkitOfflineAudioContext)(
    2,
    1,
    SAMPLE_RATE,
  );
  return decoder.decodeAudioData(await fetchBytes(`audio/${file}`));
}

const createBuffer = (frames) =>
  new AudioBuffer({ length: frames, numberOfChannels: 2, sampleRate: SAMPLE_RATE });

/** A buffer from samples, such as the ones a rendering holds. */
export function bufferFrom(channels) {
  const buffer = createBuffer(channels[0].length);
  channels.forEach((samples, side) => buffer.copyToChannel(samples, side));
  return buffer;
}

/** Leaves out what doesn't fit. A mono file goes to both sides. */
function copyInto(target, source, side, start) {
  const samples = source.getChannelData(Math.min(side, source.numberOfChannels - 1));
  target.getChannelData(side).set(samples.subarray(0, target.length - start), start);
}
