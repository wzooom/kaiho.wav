// Everything the page plays goes through here.
//
// Ear safety: nothing plays unasked, the volume opens at half, every start and switch fades, each
// before-and-after pair is matched in loudness when its clips are made, and a hard ceiling sits in
// front of the visitor's volume.
import { effectAmount } from '../state.js';

const PEAK_CEILING = 0.6;
/** Below this level the ceiling leaves the sound untouched. */
const CEILING_KNEE = 0.5;
const CEILING_CURVE_POINTS = 2049;
const STAR_NOTE_LEVEL = 0.3;

let volume = 0.5;

/** The audio context and the nodes to play into, or null until the visitor asks for sound. */
export let audio = null;

/** Browsers only allow sound after a tap, click or key press, so call this from one. */
export function startAudio() {
  if (!audio) {
    audio = createAudio();
    crossfadeEffect(0);
  }
  audio.context.resume();
}

function createAudio() {
  const context = new (window.AudioContext || window.webkitAudioContext)();
  const createGain = (level) => {
    const node = context.createGain();
    if (level !== undefined) node.gain.value = level;
    return node;
  };

  const clips = createGain(0);
  const starNotes = createGain(STAR_NOTE_LEVEL);
  const output = createGain(volumeToGain(volume));
  const withoutEffect = createGain();
  const withEffect = createGain();
  const starLimiter = context.createDynamicsCompressor();
  const ceiling = context.createWaveShaper();

  starLimiter.threshold.value = -14;
  starLimiter.ratio.value = 16;
  starLimiter.attack.value = 0.002;
  starLimiter.release.value = 0.15;
  ceiling.curve = createCeilingCurve();

  starNotes.connect(starLimiter).connect(ceiling);
  withoutEffect.connect(clips);
  withEffect.connect(clips);
  clips.connect(ceiling);
  ceiling.connect(output).connect(context.destination);

  return { context, clips, withoutEffect, withEffect, starNotes, ceiling, output };
}

/** Bends anything over the knee so that it can never pass the ceiling. */
function createCeilingCurve() {
  const headroom = PEAK_CEILING - CEILING_KNEE;
  const middle = (CEILING_CURVE_POINTS - 1) / 2;
  return Float32Array.from({ length: CEILING_CURVE_POINTS }, (_, index) => {
    const input = index / middle - 1;
    const level = Math.abs(input);
    if (level < CEILING_KNEE) return input;
    return (
      Math.sign(input) * (CEILING_KNEE + headroom * Math.tanh((level - CEILING_KNEE) / headroom))
    );
  });
}

/** Squared, because it makes the loudness change evenly along the slider. */
const volumeToGain = (sliderPosition) => sliderPosition * sliderPosition;

export function setVolume(sliderPosition) {
  volume = sliderPosition;
  if (!audio) return;
  audio.output.gain.setTargetAtTime(volumeToGain(volume), audio.context.currentTime, 0.03);
}

/**
 * Fades to the mix of the before-and-after pair that should be heard now. The two shares change together
 * and always add up to 1, so no mix is louder than the louder clip.
 */
export function crossfadeEffect(fadeSeconds = 0.03) {
  if (!audio) return;
  const amount = effectAmount();
  const now = audio.context.currentTime;
  fadeGain(audio.withoutEffect.gain, 1 - amount, now, fadeSeconds);
  fadeGain(audio.withEffect.gain, amount, now, fadeSeconds);
}

function fadeGain(gain, level, now, fadeSeconds) {
  gain.cancelScheduledValues(now);
  if (fadeSeconds > 0) gain.setTargetAtTime(level, now, fadeSeconds / 3);
  else gain.setValueAtTime(level, now);
}
