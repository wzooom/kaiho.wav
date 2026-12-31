// Touching the star: drag to spin it, tap it for a note.
import { byId } from '../dom.js';
import { clamp } from '../math.js';
import { startAudio } from '../sound/audio-engine.js';
import { playStarNote } from '../sound/star-note.js';
import { addSparkle } from '../sparkles.js';
import { heroLayout } from './hero-layout.js';
import { holdStar, nudgeStar, turnStar } from './star-motion.js';

const RADIANS_PER_PIXEL = 0.007;
/** A finger may move this many pixels and still count as a tap. */
const TAP_MOVEMENT = 8;
const TAP_SPARKLES = 14;
const TAP_SPARKLE_SPEED = 5;

/** Where the pointer is from the star, -1 to 1 each way. The star and title lean towards it. */
export const pointer = { x: 0, y: 0 };

const hero = byId('top');
let drag = null;

export function setUpStarInput() {
  hero.addEventListener('pointerdown', (event) => {
    if (event.target.closest('.dock, nav')) return;
    drag = { x: event.clientX, y: event.clientY, distance: 0 };
    holdStar(true);
    hero.setPointerCapture(event.pointerId);
  });
  hero.addEventListener('pointermove', (event) => {
    trackPointer(event);
    if (drag) dragStar(event);
  });
  hero.addEventListener('pointerup', (event) => {
    if (drag && drag.distance < TAP_MOVEMENT) tapStar(event);
    endDrag();
  });
  hero.addEventListener('pointercancel', endDrag);
}

function trackPointer({ clientX, clientY }) {
  const { left, top } = hero.getBoundingClientRect();
  const { width, height, starX, starY } = heroLayout;
  pointer.x = clamp(((clientX - left - starX) / width) * 2, -1, 1);
  pointer.y = clamp(((clientY - top - starY) / height) * 2, -1, 1);
}

function dragStar({ clientX, clientY }) {
  const movedX = clientX - drag.x;
  const movedY = clientY - drag.y;
  turnStar(movedX * RADIANS_PER_PIXEL, movedY * RADIANS_PER_PIXEL);
  drag.distance += Math.abs(movedX) + Math.abs(movedY);
  drag.x = clientX;
  drag.y = clientY;
}

function endDrag() {
  drag = null;
  holdStar(false);
}

function tapStar({ clientX, clientY }) {
  startAudio();
  playStarNote(clientX / innerWidth);
  nudgeStar(0.55);
  for (let i = 0; i < TAP_SPARKLES; i++) addSparkle(clientX, clientY, TAP_SPARKLE_SPEED);
}
