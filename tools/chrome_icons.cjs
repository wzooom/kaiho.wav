#!/usr/bin/env node
// Films the website's chrome pieces, one for each plugin, as the pictures in core/plugin/chrome/.
// Run it again when a piece changes on the website. Needs Playwright.
//
// Usage: node tools/chrome_icons.cjs [website folder]
//
// Each picture holds 30 frames in rows of 6: one slow turn from left to right. The plugin's window
// plays it forwards and backwards. core/plugin/ChromeIcon.h has the same numbers.

const fs = require('node:fs');
const path = require('node:path');
const { chromium } = require('playwright');

const ROOT = path.resolve(__dirname, '..');
const WEBSITE = path.resolve(process.argv[2] ?? path.join(ROOT, 'website'));
const PICTURES = path.join(ROOT, 'core/plugin/chrome');
const ADDRESS = 'http://website.test/';

const FILM = { frames: 30, perRow: 6, size: 232 };

async function main() {
  const browser = await chromium.launch();
  const page = await browser.newPage();
  await page.route(`${ADDRESS}**`, serveWebsite);
  await page.goto(`${ADDRESS}blank`);
  for (const folder of fs.readdirSync(path.join(ROOT, 'plugins'))) {
    const meta = path.join(ROOT, 'plugins', folder, 'plugin.json');
    const { name } = JSON.parse(fs.readFileSync(meta, 'utf8'));
    const picture = await page.evaluate(filmPiece, { name, film: FILM });
    const bytes = Buffer.from(picture.split(',')[1], 'base64');
    fs.writeFileSync(path.join(PICTURES, `${folder}@2x.png`), bytes);
    console.log(`${name}: ${Math.round(bytes.length / 1024)} KB`);
  }
  await browser.close();
}

function serveWebsite(route) {
  const { pathname } = new URL(route.request().url());
  if (pathname === '/blank') return route.fulfill({ contentType: 'text/html', body: '' });
  const file = path.join(WEBSITE, pathname);
  return route.fulfill({ contentType: 'text/javascript', body: fs.readFileSync(file, 'utf8') });
}

/** Runs in the page. Returns the film as a PNG data address. */
async function filmPiece({ name, film }) {
  const { PALETTES } = await import('/js/palettes.js');
  const { CHROME_STAR_SHADER } = await import('/js/star/shaders/chrome-star.js');
  const { shapeFor } = await import('/js/star/shaders/shapes.js');
  const { createDrawingContext, createShader } = await import('/js/star/webgl.js');

  const SPACE_AROUND = 1.15; // the longest points reach this far, where 1 is the piece's radius
  const TURN = 0.42; // radians to each side, as on the website
  const PITCH = -0.12;
  const SECONDS = 3;
  const START = 2; // seconds, where every piece looks good
  const SMOOTHING = 2; // drawn this much larger, then shrunk

  const small = new OffscreenCanvas(film.size * SMOOTHING, film.size * SMOOTHING);
  const gl = createDrawingContext(small, { transparent: true });
  const shader = createShader(gl, CHROME_STAR_SHADER);
  const components = (hex) =>
    [1, 3, 5].map((start) => parseInt(hex.slice(start, start + 2), 16) / 255);
  const [pearl] = PALETTES;
  shader.setColors('uColors', pearl.on.flatMap(components));
  shader.setColors('uDarkColor', components(pearl.deep));
  shader.setPoint('uCenter', small.width / 2, small.height / 2);
  shader.setNumber('uRadius', small.width / 2 / SPACE_AROUND);
  shader.setNumber('uKick', 0);
  shader.setNumber('uGlitch', 0);
  shader.setNumber('uBrightness', 1);
  shader.setNumber('uFromShape', shapeFor(name));
  shader.setNumber('uToShape', shapeFor(name));
  shader.setNumber('uMorph', 0);
  shader.setNumber('uFlood', 1000); // solid, not hollow
  shader.setNumber('uScale', 1);
  shader.setNumber('uPixel', 1);
  shader.setPoint('uLight', 0.3, 0.5);

  const sheet = document.createElement('canvas');
  sheet.width = film.size * film.perRow;
  sheet.height = film.size * Math.ceil(film.frames / film.perRow);
  const context = sheet.getContext('2d');
  context.imageSmoothingQuality = 'high';
  for (let frame = 0; frame < film.frames; frame++) {
    const progress = frame / (film.frames - 1);
    const yaw = TURN * (2 * progress - 1);
    const [cosYaw, sinYaw] = [Math.cos(yaw), Math.sin(yaw)];
    const [cosPitch, sinPitch] = [Math.cos(PITCH), Math.sin(PITCH)];
    shader.setMatrix('uRotation', [
      ...[cosYaw, 0, -sinYaw],
      ...[sinYaw * sinPitch, cosPitch, cosYaw * sinPitch],
      ...[sinYaw * cosPitch, -sinPitch, cosYaw * cosPitch],
    ]);
    shader.setNumber('uTime', START + SECONDS * progress);
    shader.draw();
    const column = frame % film.perRow;
    const row = Math.floor(frame / film.perRow);
    context.drawImage(small, column * film.size, row * film.size, film.size, film.size);
  }
  return sheet.toDataURL('image/png');
}

main();
