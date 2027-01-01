// The drawings of loudness, all from the real peaks of the clips.
import { loudestPeak, loudnessAt } from './demo-info.js';
import { byId, prepareCanvas } from './dom.js';
import { drawLibraryName } from './library-names.js';
import { clamp } from './math.js';
import { currentDemo, currentPalette, effectAmount, isEffectHeard } from './state.js';

const LIBRARY_BAR_SPACING = 7;
/** Room above the library waveforms for their labels. */
const LABEL_HEIGHT = 28;
const SCOPE_BAR_SPACING = 4;
const ORIGINAL_CLIP_COLOR = '#dcdce0';
const EFFECT_OFF_COLOR = '#b9b9c6';

/** The entries of the library that have to be drawn again once they are in view. */
const outdatedFaces = new Set();
const visibleFaces = new Set();

export function watchLibraryFaces() {
  const visibility = new IntersectionObserver((entries) => {
    for (const { target, isIntersecting } of entries) {
      if (isIntersecting) visibleFaces.add(target);
      else visibleFaces.delete(target);
    }
  });
  for (const face of document.querySelectorAll('.face')) visibility.observe(face);
}

/** Call this when the colours or the sizes change. */
export function redrawLibraryFaces() {
  for (const face of document.querySelectorAll('.face')) outdatedFaces.add(face);
}

export function drawOutdatedFaces() {
  for (const face of visibleFaces) {
    if (outdatedFaces.delete(face)) drawLibraryFace(face);
  }
}

/** One slider works both: hollow before it, without the effect, and solid after it, with. */
export function drawLibraryFace(face) {
  const index = [...document.querySelectorAll('.face')].indexOf(face);
  const { name, demos } = DEMOS[index];
  const slider = face.querySelector('input');
  if (slider && !slider.dataset.moved) slider.value = middleOfName(face);
  const split = slider ? slider.value / 100 : null;
  drawLibraryName(face.querySelector('.name'), name, split ?? 0);
  drawLibraryWaveform(face.querySelector('.bars'), demos[0], split);
}

/** The slider starts there, so that every name is half hollow and half solid. */
function middleOfName(face) {
  const range = document.createRange();
  range.selectNodeContents(face.querySelector('h3'));
  return (range.getBoundingClientRect().width / face.clientWidth) * 50;
}

function drawLibraryWaveform(canvas, demo, position) {
  const context = prepareCanvas(canvas);
  const { clientWidth: width, clientHeight: height } = canvas;
  const split = position === null ? -1 : position * width;
  const barCount = Math.floor(width / LIBRARY_BAR_SPACING);
  const tallestBar = height - LABEL_HEIGHT - 6;
  const middle = (height + LABEL_HEIGHT) / 2;

  context.fillStyle = currentPalette().ink;
  context.strokeStyle = currentPalette().ink;
  context.lineWidth = 1.5;
  for (let bar = 0; bar < barCount; bar++) {
    const x = bar * LIBRARY_BAR_SPACING;
    const withEffect = x > split;
    const amount = withEffect ? (demo.depth ?? 1) : 0;
    const loudness = loudnessAt(demo, amount, bar / barCount) / loudestPeak(demo);
    const barHeight = Math.max(4, loudness * tallestBar);
    const top = middle - barHeight / 2;
    if (withEffect) context.fillRect(x, top, 5, barHeight);
    else context.strokeRect(x + 0.75, top, 3.5, barHeight);
  }
  if (position !== null) drawSplit(context, split, width, height);
}

/** A line with a diamond handle, where the visitor has dragged the slider. */
function drawSplit(context, x, width, height) {
  context.fillRect(x - 1.5, LABEL_HEIGHT, 3, height);
  context.save();
  context.translate(clamp(x, 12, width - 12), height / 2 + 10);
  context.rotate(Math.PI / 4);
  context.fillRect(-11, -11, 22, 22);
  context.fillStyle = '#fff';
  context.fillRect(-4, -4, 8, 8);
  context.restore();
}

/** Draws the clip in the player, with a line at the position in its loop from 0 to 1. */
export function drawScope(position) {
  const canvas = byId('scope');
  const context = prepareCanvas(canvas);
  const { clientWidth: width, clientHeight: height } = canvas;
  const demo = currentDemo();
  const effectHeard = isEffectHeard();
  const showOriginal = effectHeard && demo.off;
  const { ink, vivid } = currentPalette();

  const barHeight = (amount, x) =>
    (loudnessAt(demo, amount, x / width) / loudestPeak(demo)) * (height - 3);
  const drawBar = (x, tall, color) => {
    context.fillStyle = color;
    context.fillRect(x, height - tall, 3, tall);
  };

  const effectColor = context.createLinearGradient(0, 0, width, 0);
  effectColor.addColorStop(0, vivid[0]);
  effectColor.addColorStop(1, vivid[1]);
  const clipColor = effectHeard ? effectColor : EFFECT_OFF_COLOR;
  for (let x = 0; x < width; x += SCOPE_BAR_SPACING) {
    if (showOriginal) drawBar(x, barHeight(0, x), ORIGINAL_CLIP_COLOR);
    drawBar(x, Math.max(3, barHeight(effectAmount(), x)), clipColor);
  }

  context.fillStyle = ink;
  context.fillRect(position * width - 1, 0, 3, height);
  context.fillRect(0, height - 2, width, 2);
}
