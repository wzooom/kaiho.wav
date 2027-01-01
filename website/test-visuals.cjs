// Checks that the page's drawings go through each plugin while everything to click or read stays
// still. test.cjs runs this.
const SCREEN = { width: 1200, height: 800 };
const FRAMES_WATCHED = 40;
/** The part of the first screen with the title and the chrome piece. */
const TITLE = { x: 0, y: 100, width: 1200, height: 230 };

async function openPage(browser, url, options = {}) {
  const page = await browser.newPage({ viewport: SCREEN, ...options });
  page.on('pageerror', (error) => console.log('page error', error.message));
  await page.goto(url);
  await page.waitForTimeout(800);
  return page;
}

/** Runs in the page. Returns what moved during a number of frames. */
async function findMovement(frames) {
  const everything =
    'a, button, input, label, select, summary, p, h2, h3, li, code, small, output, #scope, #lane';
  const watched = [...document.querySelectorAll(everything)].filter(
    (element) => element.getClientRects().length,
  );
  const placeOf = (element) => {
    const { x, y, width, height } = element.getBoundingClientRect();
    return [x, y, width, height].join();
  };
  const places = watched.map(placeOf);
  const moved = new Set();
  for (let frame = 0; frame < frames; frame++) {
    await new Promise(requestAnimationFrame);
    watched.forEach((element, index) => {
      if (placeOf(element) !== places[index]) moved.add(element.outerHTML.slice(0, 60));
    });
  }
  return [...moved];
}

const isSame = (one, other) => Buffer.compare(one, other) === 0;

async function checkEveryPlugin(browser, url, check) {
  const page = await openPage(browser, url);
  await page.click('#fx');
  const names = await page.evaluate(() => PLUGINS.map(({ name }) => name));
  for (const [index, name] of names.entries()) {
    await page.click(`[data-p="${index}"]`);
    await page.click('#play');
    await page.waitForFunction(() => document.getElementById('play').innerText.includes('Stop'));
    await page.mouse.move(5, 5);
    await page.waitForTimeout(600);
    const before = await page.screenshot({ clip: TITLE });
    const moved = await page.evaluate(findMovement, FRAMES_WATCHED);
    const after = await page.screenshot({ clip: TITLE });
    check(!moved.length, `nothing to click or read moves while ${name} plays ${moved}`);
    check(!isSame(before, after), `the drawings move while ${name} plays`);
    await page.click('#play');
  }
  await page.close();
}

/** Runs in the page. Counts frames that are shown after a canvas was emptied and not drawn again. */
async function countEmptyFrames() {
  const canvas = document.getElementById('rings');
  const gl = canvas.getContext('webgl');
  let isEmpty = false;
  let emptyFrames = 0;
  const { set, get } = Object.getOwnPropertyDescriptor(HTMLCanvasElement.prototype, 'height');
  Object.defineProperty(canvas, 'height', {
    get,
    set(value) {
      isEmpty = true;
      set.call(this, value);
    },
  });
  const drawArrays = gl.drawArrays;
  gl.drawArrays = (...drawing) => {
    isEmpty = false;
    drawArrays.apply(gl, drawing);
  };
  const watchFrame = () => {
    requestAnimationFrame(watchFrame);
    // A message arrives after the browser has shown the frame.
    const channel = new MessageChannel();
    channel.port1.onmessage = () => {
      if (isEmpty) emptyFrames += 1;
    };
    channel.port2.postMessage(null);
  };
  watchFrame();
  window.emptyFrames = () => emptyFrames;
}

async function checkNoEmptyFrames(browser, url, check) {
  const page = await openPage(browser, url);
  await page.evaluate(countEmptyFrames);
  for (const height of [700, 760, 800]) {
    await page.setViewportSize({ width: 1200, height });
    await page.waitForTimeout(300);
  }
  const emptyFrames = await page.evaluate(() => window.emptyFrames());
  check(emptyFrames === 0, `the background never blinks when the window changes size`);
  await page.close();
}

async function checkFocusOnPhones(browser, url, check) {
  const page = await openPage(browser, url, { viewport: { width: 390, height: 844 } });
  await page.focus('#every');
  const hidden = [];
  for (let index = 0; index < 9; index++) {
    await page.keyboard.press('Tab');
    await page.waitForTimeout(600);
    const isHidden = await page.evaluate(() => {
      const box = document.activeElement.getBoundingClientRect();
      const bar = document.querySelector('.result').getBoundingClientRect();
      return box.bottom > bar.top && box.top < bar.bottom;
    });
    if (isHidden) hidden.push(index);
  }
  check(!hidden.length, `the download bar never hides the focused tick box ${hidden}`);
  await page.close();
}

/** Every plugin in the list needs an effect and a chrome piece of its own. */
async function checkEveryPluginIsDrawn(browser, url, check) {
  const page = await openPage(browser, url);
  const { kinds, shapes } = await page.evaluate(async () => {
    const { effectFor } = await import('./js/page-effect.js');
    const { shapeFor } = await import('./js/star/shaders/shapes.js');
    return {
      kinds: PLUGINS.map(({ name }) => effectFor(name).kind),
      shapes: PLUGINS.map(({ name }) => shapeFor(name)),
    };
  });
  check(new Set(kinds).size === kinds.length && !kinds.includes(0), 'every plugin has an effect');
  check(new Set(shapes).size === shapes.length, 'every plugin has its own chrome piece');
  await page.close();
}

/** Fast dips of large shapes are flashing lights, so the drawings may only hint at them. */
async function checkNoFlashing(browser, url, check) {
  const page = await openPage(browser, url);
  const deepestDip = async (preset) => {
    await page.click(`#presets label:has(b:text-is("${preset}"))`, { position: { x: 20, y: 10 } });
    await page.waitForTimeout(800);
    return page.evaluate(async () => {
      const { pageEffect } = await import('./js/page-effect.js');
      let deepest = 0;
      for (let frame = 0; frame < 60; frame++) {
        await new Promise((resolve) => setTimeout(resolve, 40));
        deepest = Math.max(deepest, pageEffect.dip);
      }
      return deepest;
    });
  };
  await page.click('#play');
  for (const sound of ['Synth bass', 'Cherubs']) {
    await page.selectOption('#sound', { label: sound });
    await page.waitForTimeout(1000);
    const slow = await deepestDip('Classic pump');
    const fast = await deepestDip('Eighth-note bounce');
    check(slow > 0.2 && fast < 0.06, `fast dips on ${sound} don't flash, ${fast.toFixed(2)}`);
  }
  await page.close();
}

async function checkReducedMotion(browser, url, check) {
  const page = await openPage(browser, url, { reducedMotion: 'reduce' });
  await page.click('#fx');
  await page.mouse.move(5, 5);
  await page.waitForTimeout(500);
  const before = await page.screenshot({ clip: TITLE });
  await page.waitForTimeout(700);
  const after = await page.screenshot({ clip: TITLE });
  check(isSame(before, after), 'the drawings are still when the visitor asks for reduced motion');
  await page.close();
}

async function checkMelting(browser, url, check) {
  const page = await openPage(browser, url, { reducedMotion: 'reduce' });
  const piece = page.locator('#melt');
  await piece.scrollIntoViewIfNeeded();
  const looks = [];
  for (const box of [null, '#pick0', '#pick3']) {
    if (box) await page.click(box);
    await piece.scrollIntoViewIfNeeded();
    await page.waitForTimeout(500);
    looks.push(await piece.screenshot());
  }
  const changed = !isSame(looks[0], looks[1]) && !isSame(looks[1], looks[2]);
  check(changed, 'each plugin that is ticked changes the chrome installer');
  await page.close();
}

/** Runs in the page before anything else. */
function removeWebGL() {
  const getContext = HTMLCanvasElement.prototype.getContext;
  HTMLCanvasElement.prototype.getContext = function (kind, ...rest) {
    return kind === 'webgl' ? null : getContext.call(this, kind, ...rest);
  };
}

async function checkWithoutWebGL(browser, url, check) {
  const page = await browser.newPage({ viewport: SCREEN });
  const errors = [];
  page.on('pageerror', (error) => errors.push(error.message));
  await page.addInitScript(removeWebGL);
  await page.goto(url);
  await page.waitForTimeout(500);
  await page.click('#fx');
  const colors = await page.$$eval('.word', (elements) =>
    elements.map((element) => getComputedStyle(element).color),
  );
  const isReadable = colors.every((color) => color !== 'rgba(0, 0, 0, 0)');
  check(isReadable && !errors.length, `the title shows without WebGL ${errors}`);
  await page.close();
}

async function checkVisuals(browser, url, check) {
  await Promise.all([
    checkEveryPluginIsDrawn(browser, url, check),
    checkNoFlashing(browser, url, check),
    checkReducedMotion(browser, url, check),
    checkMelting(browser, url, check),
    checkWithoutWebGL(browser, url, check),
  ]);
  await Promise.all([
    checkNoEmptyFrames(browser, url, check),
    checkFocusOnPhones(browser, url, check),
  ]);
  await checkEveryPlugin(browser, url, check);
}

module.exports = { checkVisuals };
