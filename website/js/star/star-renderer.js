// The two WebGL canvases of the first screen: the background and the chrome star.
// Positions and sizes come in CSS pixels from the top left. WebGL counts from the bottom left.
import { byId } from '../dom.js';
import { BACKGROUND_SHADER } from './shaders/background.js';
import { CHROME_STAR_SHADER } from './shaders/chrome-star.js';
import { createShaderCanvas } from './webgl.js';

/** The size of one background pixel, in CSS pixels. */
const BACKGROUND_PIXEL = 4;
const HIGHEST_RESOLUTION = 1.5;
const LOWEST_RESOLUTION = 0.5;

const background = createShaderCanvas(byId('rings'), BACKGROUND_SHADER, { transparent: false });
const star = createShaderCanvas(byId('star'), CHROME_STAR_SHADER, { transparent: true });
/** Canvas pixels of the star for each CSS pixel. */
let starResolution = Math.min(devicePixelRatio || 1, HIGHEST_RESOLUTION);

export function resizeStarCanvases(width, height) {
  byId('rings').width = Math.ceil(width / BACKGROUND_PIXEL);
  byId('rings').height = Math.ceil(height / BACKGROUND_PIXEL);
  byId('star').width = width * starResolution;
  byId('star').height = height * starResolution;
}

/** For slow devices. Returns false if the resolution is already as low as it goes. */
export function lowerStarResolution() {
  if (starResolution <= LOWEST_RESOLUTION) return false;
  starResolution = Math.max(LOWEST_RESOLUTION, starResolution * 0.8);
  return true;
}

export function setStarColors(palette) {
  background?.setColors('uPaleColors', palette.off.flatMap(colorComponents));
  background?.setColors('uBrightColors', palette.on.flatMap(colorComponents));
  star?.setColors('uColors', palette.on.flatMap(colorComponents));
  star?.setColors('uDarkColor', colorComponents(palette.deep));
}

/** Turns "#rrggbb" into red, green and blue from 0 to 1. */
const colorComponents = (hex) =>
  [1, 3, 5].map((start) => parseInt(hex.slice(start, start + 2), 16) / 255);

export function drawBackground({ layout, time, beat, beatStrength, flood }) {
  if (!background) return;
  background.setPoint(
    'uCenter',
    layout.starX / BACKGROUND_PIXEL,
    (layout.height - layout.starY) / BACKGROUND_PIXEL,
  );
  background.setNumber('uRadius', layout.starRadius / BACKGROUND_PIXEL);
  background.setNumber('uHeight', background.canvas.height);
  background.setNumber('uTime', time);
  background.setNumber('uBeat', beat);
  background.setNumber('uBeatStrength', beatStrength);
  background.setNumber('uFlood', flood);
  background.draw();
}

export function drawStar({ layout, time, scale, turn, kick, brightness, morph, light }) {
  if (!star) return;
  star.setPoint(
    'uCenter',
    layout.starX * starResolution,
    (layout.height - layout.starY) * starResolution,
  );
  star.setNumber('uRadius', layout.starRadius * scale * starResolution);
  star.setNumber('uTime', time);
  star.setNumber('uKick', kick);
  star.setNumber('uBrightness', brightness);
  star.setNumber('uFromShape', morph.from);
  star.setNumber('uToShape', morph.to);
  star.setNumber('uMorph', morph.amount);
  star.setMatrix('uRotation', rotationMatrix(turn));
  star.setPoint('uLight', light.x, light.y);
  star.draw();
}

/** Column by column, as WebGL expects. Angles are in radians. */
function rotationMatrix({ yaw, pitch, roll }) {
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
