// The pixel sparkles that trail behind the mouse and burst from a tap on the star.
import { byId, prepareCanvas } from './dom.js';
import { calmMotion } from './reduced-motion.js';
import { currentPalette } from './state.js';

const MOST_SPARKLES = 90;
const PIXEL_SIZE = 4;
const LIFE_LOST_PER_FRAME = 0.026;
/** How far the mouse moves, in CSS pixels, for each sparkle. */
const TRAIL_SPACING = 34;
const TRAIL_SPEED = 1.2;

const canvas = byId('trail');
/** Newest first, so that the oldest are drawn on top. */
let sparkles = [];
let needsClearing = false;

/** Speed is in CSS pixels per frame. */
export function addSparkle(x, y, speed) {
  if (calmMotion.matches || sparkles.length >= MOST_SPARKLES) return;
  sparkles.unshift({
    x,
    y,
    speedX: (Math.random() - 0.5) * speed,
    speedY: (Math.random() - 0.5) * speed - 0.3,
    size: 1 + Math.floor(Math.random() * 3),
    life: 1,
  });
}

export function drawSparkles() {
  if (!sparkles.length && !needsClearing) return;
  const context = prepareCanvas(canvas, 1);
  needsClearing = sparkles.length > 0;
  for (const sparkle of sparkles) {
    sparkle.x += sparkle.speedX;
    sparkle.y += sparkle.speedY;
    sparkle.life -= LIFE_LOST_PER_FRAME;
  }
  sparkles = sparkles.filter((sparkle) => sparkle.life > 0);
  for (const sparkle of sparkles) drawSparkle(context, sparkle);
}

/** A plus sign with a white middle, on a coarse grid. */
function drawSparkle(context, { x, y, size, life }) {
  const armLength = Math.ceil(size * life) * PIXEL_SIZE;
  const fullLength = 2 * armLength + PIXEL_SIZE;
  const left = Math.round(x / PIXEL_SIZE) * PIXEL_SIZE;
  const top = Math.round(y / PIXEL_SIZE) * PIXEL_SIZE;
  context.fillStyle = currentPalette().ink;
  context.fillRect(left - armLength, top, fullLength, PIXEL_SIZE);
  context.fillRect(left, top - armLength, PIXEL_SIZE, fullLength);
  context.fillStyle = '#fff';
  context.fillRect(left, top, PIXEL_SIZE, PIXEL_SIZE);
}

export function setUpMouseTrail() {
  let distance = 0;
  addEventListener('pointermove', (event) => {
    if (event.pointerType !== 'mouse') return;
    distance += Math.abs(event.movementX) + Math.abs(event.movementY);
    if (distance <= TRAIL_SPACING) return;
    distance = 0;
    addSparkle(event.clientX, event.clientY, TRAIL_SPEED);
  });
}
