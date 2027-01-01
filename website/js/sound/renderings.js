// What the current effect does to the current sound with the controls as they are: the loudness to
// draw, the gain that keeps it no louder than the original, and the notes that Note Catcher hears.
// It is worked out again after every change, in the background.
import { setupOf } from '../plugin-setups.js';
import { currentValues } from '../settings.js';
import { currentPlugin, currentSound } from '../state.js';
import { loadClip, loadSoundCode } from './files.js';

/** With a kick, a duck should sound like one, so nothing makes up for it. */
const HIGHEST_TRIM_WITH_KICK = 1;
const HIGHEST_TRIM = 1.3;
/** Slow phones take a few seconds. */
const LONGEST_JOB_MS = 12000;
/** Note Catcher's own controls for playing its notes along with the clip, and their values. */
const PREVIEW_SETTINGS = { 'Hold notes': 1, Preview: 1, 'Preview level': -12 };

/** Undefined until the first rendering, and null if there can't be one. */
let worker;
/**
 * { plugin, sound, values, peaks, heardPeaks, trim, notes, channels } of the last rendering. The heard peaks
 * are the ones after the trim. Only Note Catcher has notes and channels.
 */
let latest = null;
/** { plugin, sound, values, done } of the last one asked for. Done is a promise. */
let newestJob = null;
/** Resolves when the computer is free for the next one. */
let computing = Promise.resolve();
let renderedListener = () => {};

/** Runs after every new rendering. */
export function onRendered(listener) {
  renderedListener = listener;
}

/** The last rendering of this plugin on this sound, even if the controls have moved on, or null. */
export function currentRendering() {
  const isCurrent = latest?.plugin === currentPlugin() && latest.sound === currentSound();
  return isCurrent ? latest : null;
}

/** Whether the last rendering was made with the controls as they are now. */
export const isRenderingCurrent = () => Boolean(currentRendering()) && isForNow(latest);

const isForNow = ({ plugin, sound, values }) =>
  plugin === currentPlugin() &&
  sound === currentSound() &&
  values.every((value, index) => value === currentValues()[index]);

/**
 * Renders the controls as they are now. Resolves when that is done, or when a newer change has made
 * it pointless. Rejects if it fails.
 */
export function renderEffect() {
  if (newestJob && isForNow(newestJob)) return newestJob.done;
  const job = { plugin: currentPlugin(), sound: currentSound(), values: [...currentValues()] };
  newestJob = job;
  job.done = render(job).catch((error) => {
    if (newestJob === job) newestJob = null;
    throw error;
  });
  return job.done;
}

async function render(job) {
  const [code, clip] = await Promise.all([loadSoundCode(job.plugin.file), loadClip(job.sound)]);
  // One at a time. Only the newest matters, so the ones a quick drag asked for before are skipped.
  const turn = computing.then(() => (job === newestJob ? compute(job, code, clip) : null));
  computing = turn.catch(() => {});
  const result = await turn;
  if (!result) return;
  const heardPeaks = result.peaks.map((peak) => peak * result.trim);
  latest = { ...job, ...result, heardPeaks };
  renderedListener();
}

function compute({ plugin, sound, values }, code, clip) {
  const { hasKick, catchesNotes } = setupOf(plugin);
  return runInBackground({
    file: plugin.file,
    code,
    values,
    previewValues: catchesNotes && previewValues(plugin, values),
    highestTrim: hasKick ? HIGHEST_TRIM_WITH_KICK : HIGHEST_TRIM,
    sound: {
      bpm: sound.bpm,
      beats: sound.beats,
      sampleRate: clip.sampleRate,
      channels: [clip.getChannelData(0), clip.getChannelData(1)],
    },
  });
}

const previewValues = ({ params }, values) =>
  params.map(({ name }, index) => PREVIEW_SETTINGS[name] ?? values[index]);

/** Some browsers and pages don't allow workers. Then the page does the work itself. */
async function runInBackground(job) {
  if (worker === undefined) worker = createWorker();
  if (worker) {
    try {
      return await askWorker(job);
    } catch (error) {
      console.warn('Rendering without a worker', error);
      worker.terminate();
      worker = null;
    }
  }
  const { runJob } = await import('./render-jobs.js');
  return runJob(job);
}

function createWorker() {
  try {
    return new Worker(new URL('./render-worker.js', import.meta.url), { type: 'module' });
  } catch {
    return null;
  }
}

function askWorker(job) {
  return new Promise((resolve, reject) => {
    const timeout = setTimeout(() => reject(Error('the worker is stuck')), LONGEST_JOB_MS);
    worker.onerror = () => {
      clearTimeout(timeout);
      reject(Error('the worker stopped'));
    };
    worker.onmessage = ({ data: { result, error } }) => {
      clearTimeout(timeout);
      if (error) reject(Error(error));
      else resolve(result);
    };
    worker.postMessage(job);
  });
}
