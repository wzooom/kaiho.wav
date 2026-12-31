// The plugin names in the library: hollow up to the slider, then solid and through the plugin. One
// hidden WebGL canvas draws each of them, and the result is copied to the page.
import { prepareCanvas } from './dom.js';
import { stillEffect } from './page-effect.js';
import { drawWord } from './star/letters.js';
import { NAME_SHADER } from './star/shaders/title.js';
import { colorComponents, setEffect } from './star/star-renderer.js';
import { createDrawingContext, createShader, createTexture } from './star/webgl.js';
import { currentPalette } from './state.js';

const HIGHEST_RESOLUTION = 2;
const resolution = Math.min(devicePixelRatio || 1, HIGHEST_RESOLUTION);

const gl = createDrawingContext(document.createElement('canvas'), { transparent: true });
const shader = gl && createShader(gl, NAME_SHADER);
const texture = gl && createTexture(gl);

/** Draws one name. Split is where the slider is, from 0 to 1. */
export function drawLibraryName(face, pluginName, split) {
  if (!gl || gl.isContextLost()) return;
  const { clientWidth: width, clientHeight: height } = face;
  if (!width) return;
  gl.canvas.width = Math.round(width * resolution);
  gl.canvas.height = Math.round(height * resolution);
  drawWord(gl, texture, face.querySelector('h3'), face, resolution);

  shader.setPoint('uSize', width, height);
  shader.setNumber('uPixel', 1 / resolution);
  shader.setNumber('uSplit', split * width);
  shader.setColors('uInk', colorComponents(currentPalette().ink));
  shader.setPicture('uName', 0, texture);
  setEffect(shader, stillEffect(pluginName));
  shader.draw();

  const canvas = face.querySelector('canvas');
  prepareCanvas(canvas, resolution).drawImage(gl.canvas, 0, 0, width, height);
  face.classList.add('drawn');
}
