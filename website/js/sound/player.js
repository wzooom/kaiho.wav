// The Play button: plays the chosen sound through an effect, or the chosen tune on an instrument.
import { byId } from '../dom.js';
import { calmMotion } from '../reduced-motion.js';
import { currentSound, isInstrumentChosen } from '../state.js';
import { audio, crossfadeEffect, startAudio } from './audio-engine.js';
import { prepareClip, stopClip } from './clip-player.js';
import { startExample, stopExample } from './example.js';
import { loadPluginNode } from './plugin-node.js';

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

  let start;
  try {
    start = await prepare();
  } catch (error) {
    console.warn(error);
    if (thisRequest === request) setStatus('failed');
    return;
  }
  if (thisRequest !== request) return;
  startTime = start();
  setStatus('playing');
}

/** Loads what is needed. Resolves to a function that starts it and returns the start time. */
async function prepare() {
  if (!isInstrumentChosen()) return prepareClip();
  const tune = currentSound();
  await loadPluginNode();
  return () => {
    crossfadeEffect(0);
    return startExample(tune);
  };
}

export function stopPlaying() {
  request += 1;
  silence();
  setStatus('stopped');
}

function silence() {
  stopClip();
  stopExample();
}

/** How many loops have been heard since Play was pressed. Goes up smoothly. */
export function loopsPlayed() {
  if (!isPlaying()) return 0;
  const heardTime = audio.context.currentTime - (audio.context.outputLatency || 0);
  return Math.max(0, heardTime - startTime) / loopSeconds(currentSound());
}

export const loopSeconds = ({ beats, bpm }) => (beats * 60) / bpm;

/** The position in the loop, from 0 to 1. When nothing plays it drifts along by itself. */
export function loopPosition() {
  if (isPlaying()) return loopsPlayed() % 1;
  const seconds = loopSeconds(currentSound());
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
