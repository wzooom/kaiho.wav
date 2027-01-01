// Draws words into pictures for the shaders, in the place where the page has laid them out. The
// words stay on the page for layout, search and screen readers, but a drawn one is see-through.
import { fillTexture } from './webgl.js';

/** Outlines are this thick, as part of the size of the letters. */
const OUTLINE = 0.011;
const THINNEST_OUTLINE = 1.6;

const canvas = document.createElement('canvas');

/** Solid letters go in red and their outlines in green. The frame is the element that is drawn. */
export function drawWord(gl, texture, element, frame, resolution) {
  const context = canvas.getContext('2d');
  canvas.width = Math.max(1, Math.round(frame.clientWidth * resolution));
  canvas.height = Math.max(1, Math.round(frame.clientHeight * resolution));
  context.setTransform(resolution, 0, 0, resolution, 0, 0);
  context.fillStyle = '#000';
  context.fillRect(0, 0, frame.clientWidth, frame.clientHeight);

  const style = getComputedStyle(element);
  const word = element.textContent;
  const fontSize = parseFloat(style.fontSize);
  context.font = `${style.fontWeight} ${fontSize}px ${style.fontFamily}`;
  context.textBaseline = 'alphabetic';
  const { fontBoundingBoxAscent: above, fontBoundingBoxDescent: below } = context.measureText(word);
  const { left, top } = offsetWithin(element, frame);
  const baseline = top + (element.offsetHeight - above - below) / 2 + above;

  const outline = Math.max(THINNEST_OUTLINE, fontSize * OUTLINE);
  context.globalCompositeOperation = 'lighter';
  context.fillStyle = '#f00';
  context.fillText(word, left, baseline);
  context.strokeStyle = '#0f0';
  context.lineWidth = outline;
  context.lineJoin = 'miter';
  context.strokeText(word, left, baseline);
  fillTexture(gl, texture, canvas);
}

/** Unlike getBoundingClientRect, this ignores movement and scrolling. */
function offsetWithin(element, frame) {
  let [left, top] = [0, 0];
  for (let part = element; part && part !== frame; part = part.offsetParent) {
    left += part.offsetLeft;
    top += part.offsetTop;
  }
  return { left, top };
}
