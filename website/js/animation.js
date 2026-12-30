// Draws the first screen, one frame at a time.
import { loudestPeak, loudnessAt } from './demo-info.js';
import { showNotes } from './keyboard.js';
import { clamp, mix } from './math.js';
import { calmMotion } from './reduced-motion.js';
import { isExamplePlaying } from './sound/example.js';
import { isAnyNoteHeld } from './sound/held-notes.js';
import { instrumentLoudness } from './sound/instrument.js';
import { isPlaying, loopPosition } from './sound/player.js';
import { drawSparkles } from './sparkles.js';
import { heroLayout, layOutHero } from './star/hero-layout.js';
import { SHAPES } from './star/shaders/chrome-star.js';
import { pointer } from './star/star-input.js';
import {
  easedMorph,
  moveStar,
  nudgeStar,
  setStarShape,
  starMotion,
  starScale,
} from './star/star-motion.js';
import { drawBackground, drawStar, lowerStarResolution } from './star/star-renderer.js';
import { currentDemo, currentPlugin, isEffectHeard, isInstrumentChosen } from './state.js';
import { applyPalette, isBright } from './theme.js';
import { drawScope } from './waveforms.js';

/** A plugin that is not listed gets the star. */
const PLUGIN_SHAPES = {
  'Easy Chords': SHAPES.rings,
  'Half Speed': SHAPES.slices,
};
const LONGEST_FRAME_SECONDS = 0.05;
const SLOW_FRAME_SECONDS = 0.028;
/** How many more slow frames than good ones it takes to lower the resolution. */
const SLOW_FRAMES_ALLOWED = 40;
/** With reduced motion, everything is drawn as it looks at this time. */
const STILL_TIME = 2;

const [firstWord, secondWord] = document.querySelectorAll('.word span');
let previousTime = 0;
let previousBeat = 0;
let wasBright = false;
let slowFrames = 0;

const currentShape = () => PLUGIN_SHAPES[currentPlugin().name] ?? SHAPES.star;

export function startAnimation() {
  setStarShape(currentShape());
  requestAnimationFrame(drawFrame);
}

function drawFrame(now) {
  requestAnimationFrame(drawFrame);
  const seconds = Math.min(LONGEST_FRAME_SECONDS, (now - previousTime) / 1000);
  previousTime = now;
  drawSparkles();
  if (!heroLayout.isVisible || !heroLayout.width) return;

  const still = calmMotion.matches;
  const time = still ? STILL_TIME : now / 1000;
  const position = loopPosition();
  const beat = position * currentDemo().beats;
  const loudness = currentLoudness(position);

  if (isExamplePlaying()) showNotes();
  updateBrightness();
  nudgeOnBeat(beat, loudness);
  moveStar({
    seconds,
    time,
    still,
    shape: currentShape(),
    isBright: isBright(),
    isPlaying: isPlaying(),
    loudness,
  });
  drawScene(time, still, beat % 1);
  if (!still) moveTitle();
  drawScope(position);
  keepUpWithSlowDevices(seconds);
}

function currentLoudness(position) {
  if (isInstrumentChosen()) return instrumentLoudness();
  const demo = currentDemo();
  return loudnessAt(demo, isEffectHeard(), position) / loudestPeak(demo);
}

function updateBrightness() {
  if (isBright() === wasBright) return;
  wasBright = isBright();
  applyPalette();
}

function nudgeOnBeat(beat, loudness) {
  const wholeBeat = Math.floor(beat);
  if (wholeBeat === previousBeat) return;
  previousBeat = wholeBeat;
  if (isPlaying()) nudgeStar(0.55 * loudness);
}

function drawScene(time, still, beat) {
  drawBackground({
    layout: heroLayout,
    time,
    beat,
    beatStrength: beatRingStrength(still),
    flood: starMotion.flood,
  });
  drawStar({
    layout: heroLayout,
    time,
    scale: still ? 1 : starScale(isPlaying() || isAnyNoteHeld()),
    turn: {
      yaw: starMotion.yaw + pointer.x * 0.3,
      pitch: starMotion.pitch + pointer.y * 0.25,
      roll: 0.12 * Math.sin(time * 0.4),
    },
    kick: starMotion.kick,
    brightness: clamp(starMotion.flood, 0, 1),
    morph: { from: starMotion.fromShape, to: starMotion.toShape, amount: easedMorph() },
    light: { x: pointer.x, y: -pointer.y },
  });
}

function beatRingStrength(still) {
  if (still) return 0;
  return isPlaying() ? 1 : 0.35;
}

/** The two halves of the title lean apart as the pointer moves, and pulse with the sound. */
function moveTitle() {
  const isPulsing = isPlaying() && isEffectHeard();
  const scale = isPulsing ? mix(0.92, 1.01, starMotion.loudness) : 1 + starMotion.kick * 0.03;
  const { x, y } = pointer;
  firstWord.style.transform = `translate(${-x * 10}px,${-y * 8}px) scale(${scale})`;
  secondWord.style.transform = `translate(${x * 14}px,${y * 8}px) scale(${scale})`;
}

/** Draws the star with fewer pixels if frames keep coming late. */
function keepUpWithSlowDevices(seconds) {
  if (seconds <= SLOW_FRAME_SECONDS || document.hidden) {
    slowFrames = Math.max(0, slowFrames - 1);
    return;
  }
  slowFrames += 1;
  if (slowFrames <= SLOW_FRAMES_ALLOWED || !lowerStarResolution()) return;
  slowFrames = 0;
  layOutHero();
}
