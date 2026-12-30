// The Play button: loads and plays the chosen demo, as clips for an effect or an example for an
// instrument.
import { loopSeconds } from '../demo-info.js';
import { byId } from '../dom.js';
import { calmMotion } from '../reduced-motion.js';
import { currentDemo, isInstrumentChosen } from '../state.js';
import { audio, crossfadeEffect, startAudio } from './audio-engine.js';
import { loadClips, startClips, stopClips } from './clip-player.js';
import { startExample, stopExample } from './example.js';
import { loadInstrument } from './instrument.js';

const PLAY_ICON = 'M7 3l24 15L7 33z';
const STOP_ICON = 'M5 5h26v26H5z';
const BUTTONS = {
  stopped: { label: 'Play', icon: PLAY_ICON, pressed: false },
  loading: { label: 'Loading', icon: STOP_ICON, pressed: true },
  playing: { label: 'Stop', icon: STOP_ICON, pressed: true },
  failed: { label: 'Try again', icon: PLAY_ICON, pressed: false },
};

let status = 'stopped';
let startTime = 0;
/** Counts starts and stops, so a slow load can tell that the visitor has moved on. */
let request = 0;

export const isPlaying = () => status === 'playing';
/** Also true while the sound is still loading. */
export const isPlayWanted = () => isPlaying() || status === 'loading';

function setStatus(newStatus) {
  status = newStatus;
  const { label, icon, pressed } = BUTTONS[status];
  const button = byId('play');
  button.setAttribute('aria-pressed', pressed);
  button.querySelector('span').textContent = label;
  button.querySelector('path').setAttribute('d', icon);
}

export async function startPlaying() {
  request += 1;
  const thisRequest = request;
  startAudio();
  silence();
  setStatus('loading');

  const demo = currentDemo();
  let start;
  try {
    start = await prepare(demo);
  } catch {
    if (thisRequest === request) setStatus('failed');
    return;
  }
  if (thisRequest !== request) return;
  startTime = start();
  setStatus('playing');
}

/** Loads what the demo needs. Resolves to a function that starts it and returns the start time. */
async function prepare(demo) {
  if (isInstrumentChosen()) {
    await loadInstrument();
    return () => {
      crossfadeEffect(0);
      return startExample(demo);
    };
  }
  const clips = await loadClips(demo);
  return () => startClips(demo, clips);
}

export function stopPlaying() {
  request += 1;
  silence();
  setStatus('stopped');
}

function silence() {
  if (isPlaying()) stopClips();
  stopExample();
}

/** The position in the loop, from 0 to 1. When nothing plays it drifts along by itself. */
export function loopPosition() {
  const seconds = loopSeconds(currentDemo());
  if (isPlaying()) {
    const heardTime = audio.context.currentTime - (audio.context.outputLatency || 0);
    return (Math.max(0, heardTime - startTime) / seconds) % 1;
  }
  if (calmMotion.matches) return 0.12;
  return (performance.now() / 1000 / seconds) % 1;
}

export function setUpPlayer() {
  byId('play').addEventListener('click', () => {
    if (isPlayWanted()) stopPlaying();
    else startPlaying();
  });
  document.addEventListener('visibilitychange', () => {
    const hasBeenUsed = request > 0;
    if (document.hidden && hasBeenUsed) stopPlaying();
  });
}
