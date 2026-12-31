// How the star moves: it turns, jumps when kicked, floods the page with colour, and changes shape.
// Speeds are in radians per frame, and the ease of each change was tuned by eye.
import { clamp, mix } from '../math.js';

const RESTING_PITCH = -0.12;
const SWAY = 0.42;
const FURTHEST_FLOOD = 4;

/** Only this file changes it. Angles are in radians. */
export const starMotion = {
  yaw: 0.35,
  pitch: -0.15,
  /** The sudden movement on a beat, a note or a tap, 0 to 1. */
  kick: 0,
  /** How far the bright colours reach from the star, in star radii. */
  flood: 0,
  /** The loudness being heard, smoothed, 0 to 1. */
  loudness: 0.5,
  fromShape: 0,
  toShape: 0,
  /** How far along the change of shape is, 0 to 1. */
  morph: 1,
};

let yawSpeed = 0;
let pitchSpeed = 0;
let isHeld = false;
/** What nudges have added up to. The kick follows it, so that it never starts with a jump. */
let kickStrength = 0;
let smoothedKick = 0;

export function nudgeStar(strength) {
  kickStrength += strength;
}

/** While it is held, the star turns only when dragged. */
export function holdStar(held) {
  isHeld = held;
}

export function turnStar(yaw, pitch) {
  yawSpeed = yaw;
  pitchSpeed = pitch;
  starMotion.yaw += yaw;
  starMotion.pitch += pitch;
}

/** Shows a shape at once, without the change from the one before. */
export function setStarShape(shape) {
  starMotion.fromShape = shape;
  starMotion.toShape = shape;
}

/** Moves everything on by one frame. When still, changes happen at once instead of gradually. */
export function moveStar({ seconds, time, still, shape, isBright, isPlaying, loudness }) {
  updateKick(seconds, time, still, isPlaying);
  if (!isHeld) driftToRest(seconds, time);
  updateFlood(seconds, still, isBright);
  updateShape(seconds, still, shape);
  starMotion.loudness += (loudness - starMotion.loudness) * Math.min(1, seconds * 22);
}

function updateKick(seconds, time, still, isPlaying) {
  smoothedKick += (kickStrength - smoothedKick) * Math.min(1, seconds * 38);
  kickStrength *= Math.exp(-seconds * 8.5);
  const breathing = isPlaying ? 0 : 0.035 * Math.sin(time * 1.7) + 0.035;
  starMotion.kick = still ? 0 : Math.min(1, smoothedKick + breathing);
}

/** Carries on turning after a drag, then settles facing the front, swaying a little. */
function driftToRest(seconds, time) {
  starMotion.yaw += yawSpeed;
  starMotion.pitch += pitchSpeed;
  yawSpeed *= 0.95;
  pitchSpeed *= 0.95;
  // The star looks the same from the back, so the nearest half turn is the shortest way to rest.
  const nearestFront = Math.round(starMotion.yaw / Math.PI) * Math.PI;
  const restingYaw = nearestFront + SWAY * Math.sin(time * 0.5);
  starMotion.yaw += (restingYaw - starMotion.yaw) * seconds * 0.9;
  starMotion.pitch += (RESTING_PITCH - starMotion.pitch) * seconds * 0.9;
}

function updateFlood(seconds, still, isBright) {
  if (still) {
    starMotion.flood = isBright ? FURTHEST_FLOOD : 0;
    return;
  }
  const speed = (isBright ? 1.2 : -2) + starMotion.flood * (isBright ? 4 : -4);
  starMotion.flood = clamp(starMotion.flood + speed * seconds, 0, FURTHEST_FLOOD);
}

function updateShape(seconds, still, shape) {
  const isSettled = starMotion.morph >= 1;
  if (shape !== starMotion.toShape && isSettled) {
    starMotion.fromShape = starMotion.toShape;
    starMotion.toShape = shape;
    starMotion.morph = 0;
  }
  const amount = still ? 1 : seconds * 2.4;
  starMotion.morph = Math.min(1, starMotion.morph + amount);
}

/** The change of shape starts and ends gently. */
export function easedMorph() {
  const { morph } = starMotion;
  return morph * morph * (3 - 2 * morph);
}

/** How large to draw the star for the loudness being heard, where 1 is full size. */
export const starScale = (isSounding) =>
  mix(isSounding ? 0.74 : 0.94, isSounding ? 1.02 : 1, starMotion.loudness);
