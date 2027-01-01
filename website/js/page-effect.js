// Which plugin the page's drawings go through, and what the sound is doing to them right now.
// js/star/shaders/through-plugin.js draws it.
import { loudestPeak } from './demo-info.js';
import { mix } from './math.js';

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

export const effectFor = (name) => PAGE_EFFECTS[name] ?? NO_EFFECT;

/** Only this file changes it. The names match the inputs in through-plugin.js. */
export const pageEffect = { kind: 0, strength: 0, time: 0, dip: 0, level: 0, step: 0 };

/** One plugin's name in the library, held at a moment that shows the effect well. */
export const stillEffect = (name) => ({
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
  demo,
  depth,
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
  pageEffect.step = position * demo.beats * STEPS_PER_BEAT;
  const levelSpeed = loudness > pageEffect.level ? ATTACK_PER_SECOND : RELEASE_PER_SECOND;
  pageEffect.level += (loudness - pageEffect.level) * Math.min(1, seconds * levelSpeed);
  const dipChange = dipAt(demo, position) * depth - pageEffect.dip;
  pageEffect.dip += dipChange * Math.min(1, seconds * ATTACK_PER_SECOND);
}

/** How far the plugin turns the clip down at a position in its loop, at full depth, 0 to 1. */
function dipAt(demo, position) {
  if (!demo.off) return 0;
  const depths = dipDepths(demo);
  return depths[Math.min(depths.length - 1, Math.floor(position * depths.length))];
}

const knownDepths = new Map();

/** Measured from the clip itself, by comparing it with and without the plugin. */
function dipDepths(demo) {
  if (!knownDepths.has(demo)) {
    const quietest = loudestPeak(demo) * TOO_QUIET;
    const ratios = demo.off.p.map((off, index) => (off > quietest ? demo.on.p[index] / off : null));
    const fullLevel = Math.max(...ratios) || 1;
    let depth = 0;
    const depths = ratios.map((ratio) => {
      // Where the clip is too quiet to tell, stay as before.
      if (ratio !== null) depth = 1 - ratio / fullLevel;
      return depth;
    });
    knownDepths.set(demo, depths);
  }
  return knownDepths.get(demo);
}
