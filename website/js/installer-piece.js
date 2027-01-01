// The chrome piece in the download section. Every plugin the visitor ticks flies in and melts into
// it, and once the installer is saved the pieces run together completely.
import { byId } from './dom.js';
import { pointer } from './star/star-input.js';
import { installerShader } from './star/shaders/installer.js';
import { SHAPES, installerShapeFor } from './star/shaders/shapes.js';
import { rotationMatrix, setCanvasSize, setChromeColors } from './star/star-renderer.js';
import { createDrawingContext, createShader } from './star/webgl.js';
import { currentPalette } from './state.js';

const HIGHEST_RESOLUTION = 1.25;
const LOWEST_RESOLUTION = 0.5;
/** Pieces are placed like the seeds of a sunflower, so any number of them fills a circle. */
const SEED_ANGLE = 2.39996;
const EASE_PER_SECOND = 5;
/** New pieces come in from the list, on the left. */
const ENTRANCE = -1.7;
const SAVED_SECONDS = 6;
/** How far pieces run into each other, for their size. */
const MELT = 0.29;

const canvas = byId('melt');
/** Made when the visitor first gets there, because it takes a moment. Null if it can't be. */
let shader;

/** One for each plugin, then the hollow star that shows when nothing is chosen. */
const pieces = [...PLUGINS.map(({ name }) => installerShapeFor(name)), SHAPES.star].map(
  (shape) => ({
    shape,
    x: ENTRANCE,
    y: 0,
    size: 0,
  }),
);
let resolution = Math.min(devicePixelRatio || 1, HIGHEST_RESOLUTION);
let isVisible = false;
let solid = 0;
let melt = MELT;
let savedUntil = 0;

function createInstallerShader() {
  const gl = createDrawingContext(canvas, { transparent: true });
  return gl && createShader(gl, installerShader(pieces.length));
}

/** Runs the pieces together for a while. */
export function meltCompletely() {
  savedUntil = performance.now() + SAVED_SECONDS * 1000;
}

export function watchInstallerPiece() {
  new IntersectionObserver(([entry]) => {
    isVisible = entry.isIntersecting;
  }).observe(canvas);
}

/** For slow devices. */
export function lowerInstallerResolution() {
  resolution = Math.max(LOWEST_RESOLUTION, resolution * 0.8);
}

/** Moves and draws the piece. Chosen has true or false for each plugin. */
export function drawInstallerPiece({ seconds, time, still, chosen }) {
  if (!isVisible || !canvas.clientWidth) return;
  if (shader === undefined) shader = createInstallerShader();
  if (!shader) return;
  movePieces(chosen, still ? 1 : Math.min(1, seconds * EASE_PER_SECOND));

  const width = Math.round(canvas.clientWidth * resolution);
  const height = Math.round(canvas.clientHeight * resolution);
  setCanvasSize(canvas, width, height);

  shader.setPoint('uCenter', width / 2, height / 2);
  shader.setNumber('uRadius', Math.min(width, height) * 0.42);
  shader.setNumber('uTime', time);
  shader.setNumber('uKick', 0);
  shader.setNumber('uBrightness', solid);
  shader.setNumber('uSolid', solid);
  shader.setNumber('uMelt', melt);
  shader.setQuads(
    'uPieces',
    pieces.flatMap(({ x, y, size, shape }) => [x, y, size, shape]),
  );
  const turn = {
    yaw: 0.45 * Math.sin(time * 0.45) + pointer.x * 0.2,
    pitch: -0.12 + 0.1 * Math.sin(time * 0.31),
    roll: 0,
  };
  shader.setMatrix('uRotation', rotationMatrix(turn));
  shader.setPoint('uLight', pointer.x, -pointer.y);
  setChromeColors(shader, currentPalette());
  shader.draw();
}

function movePieces(chosen, ease) {
  const count = chosen.filter(Boolean).length;
  const isSaved = performance.now() < savedUntil;
  const size = 1 / (1 + 0.68 * (Math.sqrt(Math.max(1, count)) - 1));
  const spread = (isSaved ? 0.3 : 1) * (count > 1 ? 1.16 - size * 0.62 : 0);

  let place = 0;
  pieces.forEach((piece, index) => {
    const isEmptyStar = index === PLUGINS.length;
    const isShown = isEmptyStar ? count === 0 : chosen[index];
    const wanted = { x: isEmptyStar ? 0 : piece.x, y: piece.y, size: 0 };
    if (isShown) {
      wanted.size = isEmptyStar ? 0.9 : size;
      if (!isEmptyStar) {
        const distance = spread * Math.sqrt((place + 0.5) / count);
        wanted.x = distance * Math.cos(place * SEED_ANGLE + 2.6);
        wanted.y = distance * Math.sin(place * SEED_ANGLE + 2.6);
        place += 1;
      }
    }
    for (const key of ['x', 'y', 'size']) piece[key] += (wanted[key] - piece[key]) * ease;
    // Once it has gone, it waits by the list again.
    if (!isShown && piece.size < 0.01) Object.assign(piece, { x: ENTRANCE, y: 0, size: 0 });
  });
  solid += ((count ? 1.01 : 0) - solid) * ease;
  melt += ((isSaved ? 0.9 : MELT * size) - melt) * ease;
}
