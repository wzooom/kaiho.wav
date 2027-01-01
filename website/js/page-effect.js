// Which plugin the page's drawings go through, and what the sound is doing to them right now.
// js/star/shaders/through-plugin.js draws it.
import { clamp, mix } from './math.js';
import { setupOf } from './plugin-setups.js';

/**
 * The kind is a number in through-plugin.js. A plugin that is not listed only adds colour. The
 * chrome piece breaks into rows for a moment on loud beats, unless the plugin is a smooth one.
 */
const PAGE_EFFECTS = {
  Dotto: { kind: 1, speed: 1 },
  'Half Speed': { kind: 2, speed: 0.5, isSmooth: true },
  Slowed: { kind: 3, speed: 0.8, isSmooth: true },
  'Robot Choir': { kind: 4, speed: 1 },
  'Note Catcher': { kind: 5, speed: 1 },
  'Easy Chords': { kind: 6, speed: 1 },
  'Beat Keys': { kind: 7, speed: 1 },
  'Vowel Chops': { kind: 8, speed: 1 },
  'Sample Keys': { kind: 9, speed: 1 },
};
const NO_EFFECT = { kind: 0, speed: 1 };
/** With nothing playing, the drawings still show what the plugin does, but gently. */
const STRENGTH_WITHOUT_SOUND = 0.55;
const CHANGE_PER_SECOND = 3;
/** How quickly the drawings follow the sound up, and how slowly they let go of it. */
const ATTACK_PER_SECOND = 18;
const RELEASE_PER_SECOND = 3;
const STEPS_PER_BEAT = 4;
/** Quieter than this part of the clip's peak, a duck can't be measured. */
const TOO_QUIET = 0.06;
/**
 * How far the drawings may duck. Large shapes that change more than three times a second count as
 * flashing lights, which can cause seizures, so fast ducks are only hinted at. Don't raise the
 * second number: at twice as much, the changing area is close to the limit.
 */
const DEEPEST_DIP = 0.58;
const DEEPEST_FAST_DIP = 0.05;
const MOST_DIPS_PER_SECOND = 3;

export const effectFor = (name) => PAGE_EFFECTS[name] ?? NO_EFFECT;

/** Only this file changes it. The names match the inputs in through-plugin.js. */
export const pageEffect = { kind: 0, strength: 0, time: 0, dip: 0, level: 0, step: 0 };

/** One plugin's effect, held at a moment that shows it well. */
const stillEffect = (name) => ({
  kind: effectFor(name).kind,
  strength: 1,
  time: 2,
  dip: 0.7,
  level: 0.8,
  step: 5.4,
});

/** Moves on by one frame. When still, only the changes that don't depend on time are shown. */
export function movePageEffect({
  seconds,
  still,
  pluginName,
  isBright,
  isPlaying,
  sound,
  rendering,
  position,
  loudness,
}) {
  const { kind, speed } = effectFor(pluginName);
  const isChanging = pageEffect.kind !== kind;
  let wanted = isPlaying ? 1 : STRENGTH_WITHOUT_SOUND;
  if (!isBright || isChanging) wanted = 0;

  if (still) {
    Object.assign(pageEffect, stillEffect(pluginName), { strength: isBright ? 0.6 : 0 });
    return;
  }
  const change = CHANGE_PER_SECOND * seconds;
  const difference = wanted - pageEffect.strength;
  pageEffect.strength += Math.max(-change, Math.min(change, difference));
  // One plugin lets go of the page before the next one takes it.
  if (isChanging && pageEffect.strength <= 0) pageEffect.kind = kind;

  pageEffect.time += seconds * mix(1, speed, pageEffect.strength);
  pageEffect.step = position * sound.beats * STEPS_PER_BEAT;
  const levelSpeed = loudness > pageEffect.level ? ATTACK_PER_SECOND : RELEASE_PER_SECOND;
  pageEffect.level += (loudness - pageEffect.level) * Math.min(1, seconds * levelSpeed);
  const dip = rendering ? dipAt(rendering, position) : 0;
  const dipChange = dip - pageEffect.dip;
  pageEffect.dip += dipChange * Math.min(1, seconds * ATTACK_PER_SECOND);
}

/** How far the drawings duck at a position in the loop, from 0 to 1. */
function dipAt(rendering, position) {
  const dips = dipsOf(rendering);
  return dips[Math.min(dips.length - 1, Math.floor(position * dips.length))];
}

const knownDips = new WeakMap();

/** Measured from the sound itself, by comparing it with and without the plugin. */
function dipsOf(rendering) {
  if (!knownDips.has(rendering)) {
    const original = rendering.sound.peaks;
    const quietest = Math.max(...original) * TOO_QUIET;
    let dip = 0;
    const dips = original.map((peak, index) => {
      // Where the clip is too quiet to tell, stay as before.
      if (peak > quietest) dip = clamp(1 - rendering.peaks[index] / peak, 0, 1);
      return dip;
    });
    const isFast = isTooFast(dips, rendering);
    const scale = isFast ? DEEPEST_FAST_DIP : DEEPEST_DIP;
    knownDips.set(
      rendering,
      dips.map((value) => value * scale),
    );
  }
  return knownDips.get(rendering);
}

/** Goes by the plugin's own rate too, because quiet parts of a clip hide some of its dips. */
function isTooFast(dips, { plugin, sound, values }) {
  const { beats, bpm } = sound;
  const { rateControl, timesPerBeat } = setupOf(plugin);
  if (rateControl) {
    const rate = plugin.params.findIndex(({ name }) => name === rateControl);
    if ((timesPerBeat[values[rate]] * bpm) / 60 > MOST_DIPS_PER_SECOND) return true;
  }
  const secondsPerPlace = (beats * 60) / bpm / dips.length;
  const middle = (Math.max(...dips) + Math.min(...dips)) / 2;
  const starts = dips.flatMap((dip, index) =>
    dip > middle && dips.at(index - 1) <= middle ? [index * secondsPerPlace] : [],
  );
  const loopSeconds = dips.length * secondsPerPlace;
  const startsOfTwoLoops = [...starts, ...starts.map((start) => start + loopSeconds)];
  return starts.some((start, index) => startsOfTwoLoops[index + MOST_DIPS_PER_SECOND] - start < 1);
}
