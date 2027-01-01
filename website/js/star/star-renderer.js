// The two WebGL canvases: the background of the whole page, and the title with the chrome piece on
// the first screen. Positions and sizes come in CSS pixels from the top left. WebGL counts from the
// bottom left.
import { byId } from '../dom.js';
import { pageEffect } from '../page-effect.js';
import { drawWord } from './letters.js';
import { BACKGROUND_SHADER } from './shaders/background.js';
import { CHROME_STAR_SHADER } from './shaders/chrome-star.js';
import { TITLE_SHADER } from './shaders/title.js';
import { createDrawingContext, createShader, createTarget, createTexture } from './webgl.js';

/** The size of one background pixel, in CSS pixels. */
const BACKGROUND_PIXEL = 4;
const HIGHEST_RESOLUTION = 1.5;
const LOWEST_RESOLUTION = 0.5;

const hero = byId('top');
const words = hero.querySelectorAll('.word span');
const background = createBackground();
const title = createTitle();
/** Canvas pixels of the title for each CSS pixel. */
const titleResolution = Math.min(devicePixelRatio || 1, HIGHEST_RESOLUTION);
/** The star's own, which goes down on slow devices. */
let starResolution = titleResolution;

function createBackground() {
  const canvas = byId('rings');
  const gl = createDrawingContext(canvas, { transparent: false });
  return gl && { canvas, shader: createShader(gl, BACKGROUND_SHADER) };
}

function createTitle() {
  const canvas = byId('star');
  const gl = createDrawingContext(canvas, { transparent: true });
  if (!gl) return null;
  hero.classList.add('drawn');
  // If the browser takes the drawing away, the real words show again.
  canvas.addEventListener('webglcontextlost', () => hero.classList.remove('drawn'));
  return {
    canvas,
    gl,
    shader: createShader(gl, TITLE_SHADER),
    words: [createTexture(gl), createTexture(gl)],
    starShader: createShader(gl, CHROME_STAR_SHADER),
    star: createTarget(gl),
  };
}

/** Even the same size again would empty a canvas. */
export function setCanvasSize(canvas, width, height) {
  if (canvas.width !== width || canvas.height !== height) Object.assign(canvas, { width, height });
}

export function resizeBackground() {
  if (!background) return;
  setCanvasSize(
    background.canvas,
    Math.ceil(innerWidth / BACKGROUND_PIXEL),
    Math.ceil(innerHeight / BACKGROUND_PIXEL),
  );
}

export function resizeTitle(width, height) {
  if (!title) return;
  setCanvasSize(
    title.canvas,
    Math.round(width * titleResolution),
    Math.round(height * titleResolution),
  );
  title.star.resize(Math.round(width * starResolution), Math.round(height * starResolution));
  title.words.forEach((texture, index) => {
    drawWord(title.gl, texture, words[index], hero, titleResolution);
  });
}

/** For slow devices. Returns false if the resolution is already as low as it goes. */
export function lowerStarResolution() {
  if (starResolution <= LOWEST_RESOLUTION) return false;
  starResolution = Math.max(LOWEST_RESOLUTION, starResolution * 0.8);
  return true;
}

export function setStarColors(palette) {
  background?.shader.setColors('uPaleColors', palette.off.flatMap(colorComponents));
  background?.shader.setColors('uBrightColors', palette.on.flatMap(colorComponents));
  title?.shader.setColors('uInk', colorComponents(palette.ink));
  if (title) setChromeColors(title.starShader, palette);
}

export function setChromeColors(shader, palette) {
  shader.setColors('uColors', palette.on.flatMap(colorComponents));
  shader.setColors('uDarkColor', colorComponents(palette.deep));
}

/** Turns "#rrggbb" into red, green and blue from 0 to 1. */
export const colorComponents = (hex) =>
  [1, 3, 5].map((start) => parseInt(hex.slice(start, start + 2), 16) / 255);

/** Sends a shader what js/star/shaders/through-plugin.js needs. */
export function setEffect(shader, effect) {
  shader.setNumber('uEffect', effect.kind);
  shader.setNumber('uStrength', effect.strength);
  shader.setNumber('uEffectTime', effect.time);
  shader.setNumber('uDip', effect.dip);
  shader.setNumber('uLevel', effect.level);
  shader.setNumber('uStep', effect.step);
}

/** Scrolled is how far the first screen has moved up, so the ripples stay around the star. */
export function drawBackground({ layout, scrolled, time, beat, beatStrength, flood }) {
  if (!background) return;
  const { shader } = background;
  shader.setPoint('uSize', innerWidth, innerHeight);
  shader.setNumber('uPixel', BACKGROUND_PIXEL);
  shader.setPoint('uCenter', layout.starX, layout.starY - scrolled);
  shader.setNumber('uRadius', layout.starRadius);
  shader.setNumber('uTime', time);
  shader.setNumber('uBeat', beat);
  shader.setNumber('uBeatStrength', beatStrength);
  shader.setNumber('uFlood', flood);
  setEffect(shader, pageEffect);
  shader.draw();
}

export function drawTitle({ layout, time, flood, lean, swell }) {
  if (!title) return;
  const { shader } = title;
  shader.setPoint('uSize', layout.width, layout.height);
  shader.setNumber('uPixel', 1 / titleResolution);
  shader.setPoint('uCenter', layout.starX, layout.starY);
  shader.setNumber('uRadius', layout.starRadius);
  shader.setNumber('uTime', time);
  shader.setNumber('uFlood', flood);
  shader.setPoint('uLean', lean.x, lean.y);
  shader.setNumber('uSwell', swell);
  shader.setPoint('uTextStart', layout.text.left, layout.text.top);
  shader.setPoint('uTextEnd', layout.text.right, layout.text.bottom);
  shader.setNumber('uTop', layout.menuBottom);
  shader.setNumber('uBottom', layout.playerTop);
  shader.setPicture('uFirstWord', 0, title.words[0]);
  shader.setPicture('uSecondWord', 1, title.words[1]);
  shader.setPicture('uStar', 2, title.star.texture);
  setEffect(shader, pageEffect);
  shader.draw();
}

/** Draws the chrome piece where drawTitle can find it, so call this first. */
export function drawStar({
  layout,
  time,
  scale,
  turn,
  kick,
  glitch,
  brightness,
  flood,
  morph,
  light,
}) {
  if (!title) return;
  const { starShader: shader } = title;
  shader.setPoint(
    'uCenter',
    layout.starX * starResolution,
    (layout.height - layout.starY) * starResolution,
  );
  shader.setNumber('uRadius', layout.starRadius * scale * starResolution);
  shader.setNumber('uScale', scale);
  shader.setNumber('uPixel', 1 / starResolution);
  shader.setNumber('uTime', time);
  shader.setNumber('uKick', kick);
  shader.setNumber('uGlitch', glitch);
  shader.setNumber('uBrightness', brightness);
  shader.setNumber('uFlood', flood);
  shader.setNumber('uFromShape', morph.from);
  shader.setNumber('uToShape', morph.to);
  shader.setNumber('uMorph', morph.amount);
  shader.setMatrix('uRotation', rotationMatrix(turn));
  shader.setPoint('uLight', light.x, light.y);
  shader.draw(title.star);
}

/** Column by column, as WebGL expects. Angles are in radians. */
export function rotationMatrix({ yaw, pitch, roll }) {
  const cosYaw = Math.cos(yaw);
  const sinYaw = Math.sin(yaw);
  const cosPitch = Math.cos(pitch);
  const sinPitch = Math.sin(pitch);
  const cosRoll = Math.cos(roll);
  const sinRoll = Math.sin(roll);
  return [
    cosYaw * cosRoll + sinYaw * sinPitch * sinRoll,
    cosPitch * sinRoll,
    -sinYaw * cosRoll + cosYaw * sinPitch * sinRoll,
    -cosYaw * sinRoll + sinYaw * sinPitch * cosRoll,
    cosPitch * cosRoll,
    sinYaw * sinRoll + cosYaw * sinPitch * cosRoll,
    sinYaw * cosPitch,
    -sinPitch,
    cosYaw * cosPitch,
  ];
}
