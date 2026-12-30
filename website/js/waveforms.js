// The drawings of loudness, all from the real peaks of the clips.
import { loudestPeak, loudnessAt } from './demo-info.js';
import { byId, prepareCanvas } from './dom.js';
import { clamp } from './math.js';
import { currentDemo, currentPalette, isEffectHeard } from './state.js';

const LIBRARY_BAR_SPACING = 7;
/** Room above the library waveforms for their labels. */
const LABEL_HEIGHT = 28;
const SCOPE_BAR_SPACING = 4;
const ORIGINAL_CLIP_COLOR = '#dcdce0';
const EFFECT_OFF_COLOR = '#b9b9c6';

export function drawLibraryWaveforms() {
  document.querySelectorAll('.wave').forEach((wave, index) => {
    drawLibraryWaveform(wave, DEMOS[index].demos[0]);
  });
}

/** Outlined bars are the sound without the effect, up to the slider. Solid bars are with it. */
function drawLibraryWaveform(wave, demo) {
  const canvas = wave.querySelector('canvas');
  const slider = wave.querySelector('input');
  const context = prepareCanvas(canvas);
  const { clientWidth: width, clientHeight: height } = canvas;
  const split = slider ? (slider.value / 100) * width : -1;
  const barCount = Math.floor(width / LIBRARY_BAR_SPACING);
  const tallestBar = height - LABEL_HEIGHT - 6;
  const middle = (height + LABEL_HEIGHT) / 2;

  context.fillStyle = currentPalette().ink;
  context.strokeStyle = currentPalette().ink;
  context.lineWidth = 1.5;
  for (let bar = 0; bar < barCount; bar++) {
    const x = bar * LIBRARY_BAR_SPACING;
    const withEffect = x > split;
    const loudness = loudnessAt(demo, withEffect, bar / barCount) / loudestPeak(demo);
    const barHeight = Math.max(4, loudness * tallestBar);
    const top = middle - barHeight / 2;
    if (withEffect) context.fillRect(x, top, 5, barHeight);
    else context.strokeRect(x + 0.75, top, 3.5, barHeight);
  }
  if (slider) drawSplit(context, split, width, height);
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

  const barHeight = (withEffect, x) =>
    (loudnessAt(demo, withEffect, x / width) / loudestPeak(demo)) * (height - 3);
  const drawBar = (x, tall, color) => {
    context.fillStyle = color;
    context.fillRect(x, height - tall, 3, tall);
  };

  const effectColor = context.createLinearGradient(0, 0, width, 0);
  effectColor.addColorStop(0, vivid[0]);
  effectColor.addColorStop(1, vivid[1]);
  const clipColor = effectHeard ? effectColor : EFFECT_OFF_COLOR;
  for (let x = 0; x < width; x += SCOPE_BAR_SPACING) {
    if (showOriginal) drawBar(x, barHeight(false, x), ORIGINAL_CLIP_COLOR);
    drawBar(x, Math.max(3, barHeight(effectHeard, x)), clipColor);
  }

  context.fillStyle = ink;
  context.fillRect(position * width - 1, 0, 3, height);
  context.fillRect(0, height - 2, width, 2);
}
