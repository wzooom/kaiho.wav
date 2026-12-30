// Plays the before and after clips of an effect together, in a loop, so switching is instant.
import { loopSeconds } from '../demo-info.js';
import { audio, crossfadeEffect } from './audio-engine.js';

const START_DELAY_SECONDS = 0.05;
const FADE_IN_SECONDS = 0.12;
const FADE_OUT_SECONDS = 0.02;
/** Long enough for the fade out to finish before the clips stop. */
const STOP_DELAY_SECONDS = 0.15;
/** Lets the last clip fade out before the next one starts. */
const SHORTEST_LOAD_MS = 120;

const loadedClips = new Map();
let sources = [];

/** Resolves to the sound of a demo's clips, ready for startClips. Rejects if one can't load. */
export async function loadClips(demo) {
  const sides = [
    { clip: demo.off, destination: audio.withoutEffect },
    { clip: demo.on, destination: audio.withEffect },
  ].filter(({ clip }) => clip);
  const shortestLoad = new Promise((resolve) => setTimeout(resolve, SHORTEST_LOAD_MS));
  const buffers = await Promise.all([...sides.map(({ clip }) => loadClip(clip)), shortestLoad]);
  return sides.map((side, index) => ({ ...side, buffer: buffers[index] }));
}

function loadClip(clip) {
  if (!loadedClips.has(clip.f)) {
    const loading = fetchClip(clip.f);
    loading.catch(() => loadedClips.delete(clip.f));
    loadedClips.set(clip.f, loading);
  }
  return loadedClips.get(clip.f);
}

async function fetchClip(file) {
  const response = await fetch(`audio/${file}`);
  if (!response.ok) throw Error(response.status);
  return audio.context.decodeAudioData(await response.arrayBuffer());
}

/** Fades the clips in and returns the time their loop starts. */
export function startClips(demo, sides) {
  crossfadeEffect(0);
  const now = audio.context.currentTime;
  const startTime = now + START_DELAY_SECONDS;
  sources = sides.map((side) => startLoop(side, loopSeconds(demo), startTime));

  const fade = audio.clips.gain;
  fade.cancelScheduledValues(now);
  fade.setValueAtTime(0, now);
  fade.setTargetAtTime(1, startTime, FADE_IN_SECONDS);
  return startTime;
}

function startLoop({ clip, destination, buffer }, seconds, startTime) {
  const source = audio.context.createBufferSource();
  const matchedLevel = audio.context.createGain();
  source.buffer = buffer;
  source.loop = true;
  source.loopEnd = Math.min(seconds, buffer.duration);
  matchedLevel.gain.value = clip.g;
  source.connect(matchedLevel).connect(destination);
  source.start(startTime);
  return source;
}

export function stopClips() {
  const now = audio.context.currentTime;
  audio.clips.gain.cancelScheduledValues(now);
  audio.clips.gain.setTargetAtTime(0, now, FADE_OUT_SECONDS);
  for (const source of sources) source.stop(now + STOP_DELAY_SECONDS);
  sources = [];
}
