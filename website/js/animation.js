// Draws everything that moves, one frame at a time. It only ever draws on canvases behind the page,
// so nothing the visitor clicks or reads can move.
import { loudestPeak, loudnessAt } from './demo-info.js';
import { drawInstallerPiece, lowerInstallerResolution } from './installer-piece.js';
import { showNotes } from './keyboard.js';
import { clamp, mix } from './math.js';
import { effectFor, movePageEffect, pageEffect } from './page-effect.js';
import { chosenFlags } from './picker.js';
import { calmMotion } from './reduced-motion.js';
import { isExamplePlaying } from './sound/example.js';
import { isAnyNoteHeld } from './sound/held-notes.js';
import { instrumentLoudness } from './sound/instrument.js';
import { isPlaying, loopPosition } from './sound/player.js';
import { drawSparkles } from './sparkles.js';
import { heroLayout, layOutHero, resizeCanvases } from './star/hero-layout.js';
import { shapeFor } from './star/shaders/shapes.js';
import { pointer } from './star/star-input.js';
import {
  easedMorph,
  moveStar,
  nudgeStar,
  setStarShape,
  starMotion,
  starScale,
} from './star/star-motion.js';
import { drawBackground, drawStar, drawTitle, lowerStarResolution } from './star/star-renderer.js';
import {
  currentDemo,
  currentPlugin,
  effectAmount,
  isEffectHeard,
  isInstrumentChosen,
  state,
} from './state.js';
import { applyPalette, isBright } from './theme.js';
import { drawOutdatedFaces, drawScope } from './waveforms.js';

const LONGEST_FRAME_SECONDS = 0.05;
const SLOW_FRAME_SECONDS = 0.028;
/** How many more slow frames than good ones it takes to lower the resolution. */
const SLOW_FRAMES_ALLOWED = 40;
/** With reduced motion, everything is drawn as it looks at this time. */
const STILL_TIME = 2;

let previousTime = 0;
let previousBeat = 0;
let wasBright = false;
let slowFrames = 0;

const currentShape = () => shapeFor(currentPlugin().name);

export function startAnimation() {
  setStarShape(currentShape());
  requestAnimationFrame(drawFrame);
}

function drawFrame(now) {
  requestAnimationFrame(drawFrame);
  const seconds = Math.min(LONGEST_FRAME_SECONDS, (now - previousTime) / 1000);
  previousTime = now;
  drawSparkles();
  if (!heroLayout.width) return;

  resizeCanvases();
  const still = calmMotion.matches;
  const position = loopPosition();
  const loudness = currentLoudness(position);
  updateBrightness();
  movePageEffect({
    seconds,
    still,
    pluginName: currentPlugin().name,
    isBright: isBright(),
    isPlaying: isPlaying() || isAnyNoteHeld(),
    demo: currentDemo(),
    depth: state.depth,
    position,
    loudness,
  });
  // Under a plugin that slows things down, everything drawn slows down.
  const time = still ? STILL_TIME : pageEffect.time;
  const beat = position * currentDemo().beats;

  if (isExamplePlaying()) showNotes();
  nudgeOnBeat(beat, loudness);
  moveStar({
    seconds,
    time,
    still,
    shape: currentShape(),
    isBright: isBright(),
    isPlaying: isPlaying(),
    loudness,
    reach: floodReach(),
  });
  drawBackground({
    layout: heroLayout,
    scrolled: scrollY,
    time,
    beat: beat % 1,
    beatStrength: beatRingStrength(still),
    flood: starMotion.flood,
  });
  if (heroLayout.isVisible) {
    drawFirstScreen(time, still);
    drawScope(position);
  }
  drawOutdatedFaces();
  drawInstallerPiece({ seconds, time, still, chosen: chosenFlags() });
  keepUpWithSlowDevices(seconds);
}

function currentLoudness(position) {
  if (isInstrumentChosen()) return instrumentLoudness();
  const demo = currentDemo();
  return loudnessAt(demo, effectAmount(), position) / loudestPeak(demo);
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

/** The corner of the window furthest from the star, in star radii, with some to spare. */
function floodReach() {
  const { starX, starY, starRadius } = heroLayout;
  const down = Math.abs(scrollY - starY) + innerHeight;
  return Math.hypot(Math.max(starX, innerWidth - starX), down) / starRadius + 2;
}

function drawFirstScreen(time, still) {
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
    glitch: effectFor(currentPlugin().name).isSmooth ? 0 : starMotion.kick,
    brightness: clamp(starMotion.flood, 0, 1),
    flood: starMotion.flood,
    morph: { from: starMotion.fromShape, to: starMotion.toShape, amount: easedMorph() },
    light: { x: pointer.x, y: -pointer.y },
  });
  drawTitle({
    layout: heroLayout,
    time,
    flood: starMotion.flood,
    lean: still ? { x: 0, y: 0 } : { x: pointer.x * 10, y: pointer.y * 10 },
    swell: still ? 1 : titleSwell(),
  });
}

/** The title pulses with the sound. */
function titleSwell() {
  const isPulsing = isPlaying() && isEffectHeard();
  return isPulsing ? mix(0.95, 1.01, starMotion.swell) : 1 + starMotion.kick * 0.03;
}

function beatRingStrength(still) {
  if (still) return 0;
  return isPlaying() ? 1 : 0.35;
}

/** Draws the star with fewer pixels if frames keep coming late. */
function keepUpWithSlowDevices(seconds) {
  if (seconds <= SLOW_FRAME_SECONDS || document.hidden) {
    slowFrames = Math.max(0, slowFrames - 1);
    return;
  }
  slowFrames += 1;
  if (slowFrames <= SLOW_FRAMES_ALLOWED) return;
  slowFrames = 0;
  lowerInstallerResolution();
  if (!lowerStarResolution()) return;
  layOutHero();
}
