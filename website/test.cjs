// Opens the built site in a real browser and checks that it works and stays quiet and safe.
//   node test.cjs <address>
// Needs: npm install playwright && npx playwright install chromium
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright');
const { checkPicker } = require('./test-picker.cjs');
const { checkVisuals } = require('./test-visuals.cjs');

const url = process.argv[2] || 'http://localhost:8080/';

const BROWSER_OPTIONS = {
  args: [
    '--autoplay-policy=no-user-gesture-required',
    '--use-gl=angle',
    '--use-angle=swiftshader',
    '--enable-unsafe-swiftshader',
  ],
};
const SCREENS = [
  { width: 360, height: 740 },
  { width: 390, height: 844 },
  { width: 768, height: 1024 },
  { width: 1360, height: 820 },
];
const PIANO_KEYS = [...'AWSEDFTGYHUJKOLP'].map((letter) => `Key${letter}`);

/** Each cursor's hot spot, and the plain cursor to fall back to. */
const CURSOR_ENDINGS = {
  body: '0 0, default',
  '.hero': '15 15, grab',
  '#play': '15 15, pointer',
  '#vol': '15 15, ew-resize',
  '#pick0': '0 0, default',
};

// Ear safety: these are the promises the page makes. Never loosen them to get a pass.
const LOUDEST_PEAK = 0.6;
const SILENT_PEAK = 1e-4;
const LONGEST_HOLD_MS = 20000;
/** Quieter than this on average means that nothing is really playing. */
const AUDIBLE_AVERAGE = 0.01;
/** An effect may measure this much louder over a part of the loop. Over a whole one it isn't. */
const LOUDER_ALLOWED = 1.25;

const failures = [];

function check(passed, description) {
  console.log(passed ? 'ok   ' : 'FAIL ', description);
  if (!passed) failures.push(description);
}

async function openPage(browser, viewport) {
  const page = await browser.newPage({ viewport });
  page.on('pageerror', (error) => check(false, `page error: ${error.message}`));
  page.on('response', (response) => {
    const isOurs = new URL(response.url()).origin === new URL(url).origin;
    if (isOurs && response.status() >= 400) check(false, `${response.status()} ${response.url()}`);
  });
  await page.addInitScript(measureSpeakers);
  await page.goto(url);
  await page.waitForTimeout(600);
  return page;
}

/** Runs in the page. Listens to exactly what would reach the speakers. */
function measureSpeakers() {
  const heard = { peak: 0, sumOfSquares: 0, samples: 0 };
  window.heard = heard;
  const connect = AudioNode.prototype.connect;

  function measure({ inputBuffer }) {
    for (let channel = 0; channel < inputBuffer.numberOfChannels; channel++) {
      for (const sample of inputBuffer.getChannelData(channel)) {
        heard.peak = Math.max(heard.peak, Math.abs(sample));
        heard.sumOfSquares += sample * sample;
        heard.samples += 1;
      }
    }
  }

  AudioNode.prototype.connect = function (target, ...rest) {
    if (target === this.context.destination) {
      const meter = this.context.createScriptProcessor(4096, 2, 1);
      meter.onaudioprocess = measure;
      connect.call(this, meter);
      connect.call(meter, target);
    }
    return connect.call(this, target, ...rest);
  };
}

/** Listens for a while and returns the peak and the average level. */
async function listen(page, milliseconds) {
  await page.evaluate(() => Object.assign(window.heard, { peak: 0, sumOfSquares: 0, samples: 0 }));
  await page.waitForTimeout(milliseconds);
  const { peak, sumOfSquares, samples } = await page.evaluate(() => window.heard);
  return { peak, average: Math.sqrt(sumOfSquares / (samples || 1)) };
}

async function checkSilent(page, description) {
  const { peak } = await listen(page, 400);
  check(peak < SILENT_PEAK, description);
}

async function checkSafelyAudible(page, milliseconds, description) {
  const { peak, average } = await listen(page, milliseconds);
  const passed = average > AUDIBLE_AVERAGE && peak <= LOUDEST_PEAK;
  check(passed, `${description}, peak ${peak.toFixed(2)}`);
}

async function checkFits(browser, viewport) {
  const page = await openPage(browser, viewport);
  const tabs = await page.locator('.tabs [data-p]').all();
  for (const [index, tab] of tabs.entries()) {
    await tab.click();
    await page.waitForTimeout(150);
    const fits = await page.evaluate(
      () => document.documentElement.scrollWidth <= window.innerWidth,
    );
    check(fits, `fits a ${viewport.width} pixel wide screen, plugin ${index + 1}`);
  }
  await page.close();
}

async function checkSound(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  await checkSoundFilesLoad(page);
  check((await page.inputValue('#vol')) === '50', 'volume starts at half');
  check((await listen(page, 500)).peak === 0, 'silent until asked');

  await page.fill('#vol', '100');
  await page.click('#play');
  await page.waitForTimeout(900);
  await checkSafelyAudible(page, 2500, 'clip plays');
  await page.click('#play');
  await page.waitForTimeout(700);
  await checkSilent(page, 'stop is silent');

  await page.click('[data-p="1"]');
  await pressEveryKeyRepeatedly(page);
  await checkSafelyAudible(page, 1200, '16 keys at once');
  await page.evaluate(() => window.dispatchEvent(new Event('blur')));
  await page.waitForTimeout(500);
  await checkSilent(page, 'no stuck notes when the page loses focus');
  await page.close();
}

/** Each effect runs its real sound code, and is heard and safe with its controls at the extremes. */
async function checkEveryEffect(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  const effects = await page.evaluate(() =>
    PLUGINS.flatMap(({ name, type }, index) => (type === 'effect' ? [{ name, index }] : [])),
  );
  await page.fill('#vol', '100');
  for (const { name, index } of effects) {
    await page.click(`[data-p="${index}"]`);
    if (!(await isPlaying(page))) await page.click('#play');
    await page.waitForFunction(() => document.getElementById('play').innerText.includes('Stop'));
    await page.waitForTimeout(700);
    const off = await listen(page, 3000);
    await choosePresetNumber(page, 1);
    const isOn = await page.getAttribute('#fx', 'aria-checked');
    check(isOn === 'true', `choosing a preset turns ${name} on`);
    await page.waitForTimeout(900);
    const on = await listen(page, 3000);
    check(on.average > AUDIBLE_AVERAGE, `${name} is heard`);
    check(on.average < off.average * LOUDER_ALLOWED, `${name} is not louder than the clip`);
    await checkDraggingEveryControl(page, name);
    await page.click('#fx');
  }
  await page.close();
}

/** Runs every slider to both ends as quickly as a visitor could, and every list to its end. */
async function checkDraggingEveryControl(page, name) {
  if (await page.isVisible('#opener')) {
    const isOpen = (await page.getAttribute('#opener', 'aria-expanded')) === 'true';
    if (!isOpen) await page.click('#opener');
  }
  const dragging = page.evaluate(async () => {
    const pause = () => new Promise((resolve) => setTimeout(resolve, 30));
    for (const input of document.querySelectorAll('#set input, #set select')) {
      const change = () => input.dispatchEvent(new Event('input', { bubbles: true }));
      if (input.type === 'checkbox') {
        input.click();
      } else {
        const last = input.tagName === 'SELECT' ? input.options.length - 1 : 1000;
        for (const part of [0, 0.3, 0.7, 1, 0.5, 0, 1]) {
          input.value = Math.round(part * last);
          change();
          await pause();
        }
      }
      await new Promise((resolve) => setTimeout(resolve, 250));
    }
  });
  const count = await page.$$eval('#set input, #set select', (inputs) => inputs.length);
  const { peak } = await listen(page, count * 480 + 500);
  await dragging;
  check(peak <= LOUDEST_PEAK, `${name} is safe while its controls are dragged, ${peak.toFixed(2)}`);
}

/** Also while the sound is still loading. */
const isPlaying = async (page) => (await page.textContent('#play')).trim() !== 'Play';

const choosePresetNumber = (page, place) =>
  page
    .locator('#presets label')
    .nth(place)
    .click({ position: { x: 20, y: 10 } });

/** On every screen, the things to click are in the same places for every plugin. */
async function checkSamePlaces(browser, viewport) {
  const page = await openPage(browser, viewport);
  const places = [];
  for (const index of [0, 1, 3, 6]) {
    await page.click(`[data-p="${index}"]`);
    places.push(
      await page.evaluate(() =>
        ['#sound', '#play', '#fx', '#presets', '#controls']
          .map((control) =>
            Math.round(document.querySelector(control).getBoundingClientRect().left),
          )
          .join(),
      ),
    );
  }
  const isSame = new Set(places).size === 1;
  check(isSame, `every plugin has the same layout at ${viewport.width} pixels ${places}`);
  await page.close();
}

/** Ear safety: turning a control back must not leave the level meant for where it was. */
async function checkTurningBack(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  await page.click('[data-p="6"]');
  await page.selectOption('#sound', { label: 'Humming, a little off the beat' });
  await page.click('#play');
  await page.waitForTimeout(3000);
  const levels = await page.evaluate(async () => {
    const { loadPluginNode } = await import('./js/sound/plugin-node.js');
    const { level } = await loadPluginNode();
    const mix = [...document.querySelectorAll('#set label')]
      .find((label) => label.innerText.startsWith('Mix'))
      .querySelector('input');
    const before = level.gain.value;
    let highest = 0;
    for (const value of [0, 1000]) {
      mix.value = value;
      mix.dispatchEvent(new Event('input', { bubbles: true }));
      await new Promise((resolve) => setTimeout(resolve, 60));
    }
    for (let time = 0; time < 50; time++) {
      highest = Math.max(highest, level.gain.value);
      await new Promise((resolve) => setTimeout(resolve, 40));
    }
    return { before, highest };
  });
  const { before, highest } = levels;
  check(
    highest <= Math.max(1, before),
    `turning a knob back is never louder, ${highest.toFixed(2)}`,
  );
  await page.close();
}

/** Ear safety: the level must come down during a long drag, not only once it ends. */
async function checkLongDrag(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  await page.click('#tabs button:has-text("Robot Choir")');
  await page.selectOption('#sound', { label: 'Humming, a little off the beat' });
  await page.click('#play');
  await page.waitForTimeout(3000);
  const { level, trim } = await page.evaluate(async () => {
    // Like a slow computer, where every rendering is out of date by the time it is done.
    const { postMessage } = Worker.prototype;
    Worker.prototype.postMessage = function (job) {
      setTimeout(() => postMessage.call(this, job), 100);
    };
    const { loadPluginNode } = await import('./js/sound/plugin-node.js');
    const { currentRendering } = await import('./js/sound/renderings.js');
    const { level } = await loadPluginNode();
    const mix = [...document.querySelectorAll('#set label')]
      .find((label) => label.innerText.startsWith('Mix'))
      .querySelector('input');
    const turnTo = (part) => {
      mix.value = mix.max * part;
      mix.dispatchEvent(new Event('input', { bubbles: true }));
    };
    const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
    turnTo(0);
    await wait(1500);
    // To the top, then never the same twice, so that it never settles.
    for (let step = 0; step <= 200; step++) {
      turnTo(step < 100 ? step / 100 : 1 - (step - 100) / 1000);
      await wait(12);
    }
    return { level: level.gain.value, trim: currentRendering().trim };
  });
  const words = `the level follows during a long drag, ${level.toFixed(2)} for ${trim.toFixed(2)}`;
  check(trim < 0.95 && level < trim + 0.05, words);
  await page.close();
}

/** Every plugin has several controls and presets, and the preset can be put back after a change. */
async function checkControls(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  const plugins = await page.evaluate(() => PLUGINS.map(({ name }) => name));
  for (const [index, name] of plugins.entries()) {
    await page.click(`[data-p="${index}"]`);
    const shown = await page.locator('#set label:visible').count();
    const presets = await page.locator('#presets label').count();
    check(shown === 6 && presets >= 4, `${name} has ${shown} controls and ${presets} presets`);
  }

  await page.click('[data-p="0"]');
  const depth = () => page.locator('#set output').first().textContent();
  const before = await depth();
  await page.locator('#set input[type=range]').first().fill('1000');
  check((await depth()) === '100%', 'a control shows its value');
  const mark = () => page.locator('#presets label:has(:checked) i').textContent();
  check((await mark()) === 'changed', 'a changed preset says so');
  await choosePresetNumber(page, 0);
  check((await depth()) === before && (await mark()) === '', 'a preset can be put back');
  await page.close();
}

/** The notes show up as the clip plays, and the harmony doubles them. */
async function checkCatchingNotes(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  const caught = async () => parseInt(await page.textContent('#caught'), 10) || 0;
  await page.click('[data-p="8"]');
  check((await caught()) === 0, 'no notes are caught before playing');
  await page.click('#play');
  await page.waitForTimeout(3000);
  const early = await caught();
  await page.waitForTimeout(3000);
  const late = await caught();
  check(early > 0 && late > early, `notes appear as they are caught, ${early} then ${late}`);
  await page.locator('#set select').first().selectOption({ index: 1 });
  await page.waitForTimeout(1000);
  check((await caught()) >= late * 2, 'a harmony adds a note to each one');
  await page.close();
}

/** Without workers, the page works the effects out by itself. */
async function checkWithoutWorkers(browser) {
  const page = await browser.newPage({ viewport: { width: 1200, height: 800 } });
  await page.addInitScript(() => {
    delete window.Worker;
  });
  await page.goto(url);
  await page.click('#play');
  await page.waitForTimeout(2500);
  check(
    (await page.textContent('#play')).trim() === 'Stop',
    'an effect plays in a browser without workers',
  );
  await page.close();
}

/** Plays each instrument's first example, then all the keys at once, in its own page. */
async function checkEveryInstrument(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  const instruments = await page.evaluate(() =>
    PLUGINS.flatMap(({ name, type }, index) => (type === 'instrument' ? [{ name, index }] : [])),
  );
  await page.close();
  await Promise.all(instruments.map((instrument) => checkInstrument(browser, instrument)));
}

async function checkInstrument(browser, { name, index }) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  await page.fill('#vol', '100');
  await page.click(`[data-p="${index}"]`);
  await page.click('#play');
  await page.waitForTimeout(1500);
  await checkSafelyAudible(page, 3000, `${name} plays its example`);
  await page.click('#play');
  await page.waitForTimeout(1500);
  await checkSilent(page, `${name} is silent after its example`);

  // Some sounds are short, so this listens while the keys go down.
  await Promise.all([
    checkSafelyAudible(page, 2500, `${name} with 16 keys at once`),
    pressEveryKeyRepeatedly(page),
  ]);
  await page.evaluate(() => window.dispatchEvent(new Event('blur')));
  await page.waitForTimeout(1000);
  await checkSilent(page, `${name} is silent when the page loses focus`);
  await page.close();
}

async function checkComingBackToAnInstrument(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  for (const plugin of [1, 3, 1]) {
    await page.keyboard.up('KeyG');
    await page.click(`[data-p="${plugin}"]`);
    await page.keyboard.down('KeyG');
    await page.waitForTimeout(2000);
  }
  await checkSafelyAudible(page, 500, 'an instrument still plays after leaving it and coming back');
  await page.close();
}

/** Records each message to an instrument, with the time it was sent. Runs in the page. */
function recordMessages() {
  window.messages = [];
  const postMessage = MessagePort.prototype.postMessage;
  MessagePort.prototype.postMessage = function (message, ...rest) {
    window.messages.push({ ...message, sentAt: window.pageAudioTime?.() });
    return postMessage.call(this, message, ...rest);
  };
  const NativeContext = window.AudioContext;
  window.AudioContext = class extends NativeContext {
    constructor(...options) {
      super(...options);
      window.pageAudioTime = () => this.currentTime;
    }
  };
}

async function checkChangingPresetWhilePlaying(browser) {
  const page = await browser.newPage({ viewport: { width: 1200, height: 800 } });
  await page.addInitScript(recordMessages);
  await page.goto(url);
  await page.click('[data-p="3"]');
  await page.click('#play');
  await page.waitForTimeout(2000);
  await page.evaluate(() => {
    window.messages = [];
  });
  await choosePresetNumber(page, 2);
  await page.waitForTimeout(1000);
  const { messages, bpm } = await page.evaluate(() => ({
    messages: window.messages,
    bpm: PLUGINS[3].tunes.find(({ preset }) => preset === PLUGINS[3].presets[2].name).bpm,
  }));
  const tempo = messages.find((message) => message.type === 'transport');
  check(tempo?.bpm === bpm, "a preset sets the example's tempo");
  const silenced = messages.find((message) => message.type === 'panic');
  const firstNote = messages.find((message) => message.type === 'on');
  // Beat Keys only starts its bar again after a gap longer than this.
  check(firstNote.time - silenced.sentAt > 0.12, 'a new preset starts Beat Keys on the first beat');

  await page.evaluate(() => window.dispatchEvent(new Event('blur')));
  const label = await page.textContent('#play');
  check(label.trim() === 'Play', 'an example stops when the page loses focus');
  await page.close();
}

async function checkMovingTheKeyboard(browser) {
  const page = await openPage(browser, SCREENS[0]);
  const firstKey = () => page.getAttribute('#kb button', 'data-n');
  await page.click('[data-p="3"]');
  await page.click('#higher');
  const [first, label] = [await firstKey(), await page.textContent('#kb button span')];
  check(first === '72' && label === 'Fill', 'a phone can reach the higher keys');
  await page.click('[data-p="5"]');
  check((await firstKey()) === '48', 'the keyboard starts at the lowest notes of the tune');

  const playLabel = async () => (await page.textContent('#play')).trim();
  const playExample = async () => {
    await page.click('#play');
    await page.waitForFunction(() => document.getElementById('play').innerText.includes('Stop'));
  };
  await playExample();
  await page.click('#higher');
  check((await playLabel()) === 'Play', 'moving the keyboard stops the example');
  await playExample();
  await page.setViewportSize({ width: 844, height: 390 });
  await page.waitForTimeout(300);
  check((await playLabel()) === 'Play', 'turning a phone stops the example');
  await page.close();
}

/** Makes requests for matching files wait. Returns a function that lets them through. */
async function holdRequests(page, pattern) {
  let release;
  const released = new Promise((resolve) => {
    release = resolve;
  });
  await page.route(pattern, async (route) => {
    await released;
    await route.continue();
  });
  return release;
}

async function checkChangingPluginWhileLoading(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  const requested = [];
  page.on('request', (request) => requested.push(request.url()));
  const release = await holdRequests(page, '**/audio/supersaw.mp3');
  await page.click('#play');
  await page.click('[data-p="2"]');
  release();
  await page.waitForTimeout(2000);
  const isRightClip = requested.some((address) => address.includes('/audio/beat.mp3'));
  check(isRightClip, 'changing plugin while a clip loads plays the new clip');
  await page.close();
}

async function checkKeyWhilePlayLoads(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  await page.click('[data-p="1"]');
  const release = await holdRequests(page, '**/easychords.wasm');
  await page.click('#play');
  await page.keyboard.down('KeyG');
  release();
  await page.waitForTimeout(1500);
  const label = await page.textContent('#play');
  check(label.trim() === 'Play', 'pressing a key while Play loads cancels Play');
  await page.close();
}

async function checkNoLateNote(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  await page.click('[data-p="1"]');
  const release = await holdRequests(page, '**/easychords.wasm');
  const requested = page.waitForRequest('**/easychords.wasm');
  const loaded = page.waitForResponse('**/easychords.wasm');
  await page.keyboard.down('KeyG');
  await requested;
  await page.evaluate(() => window.dispatchEvent(new Event('blur')));
  release();
  await loaded;
  const { peak } = await listen(page, 3000);
  check(peak < SILENT_PEAK, 'a note still loading when the page loses focus is never played');
  await page.close();
}

async function checkSoundFilesLoad(page) {
  const { count, missing } = await page.evaluate(async () => {
    const files = [
      'audio/kick.mp3',
      ...SOUNDS.map(({ file }) => `audio/${file}`),
      ...PLUGINS.map(({ file }) => `plugins/${file}`),
    ];
    const isMissing = await Promise.all(files.map(async (file) => !(await fetch(file)).ok));
    return { count: files.length, missing: files.filter((_, index) => isMissing[index]) };
  });
  check(!missing.length, `${count} sound files load ${missing}`);
}

/** Leaves the keys held down after the last time. */
async function pressEveryKeyRepeatedly(page) {
  for (let time = 1; time <= 3; time++) {
    for (const key of PIANO_KEYS) await page.keyboard.down(key);
    await page.waitForTimeout(500);
    if (time === 3) return;
    for (const key of PIANO_KEYS) await page.keyboard.up(key);
  }
}

/** Every way for a held note to end. Releases can last as long as the preset's, so this waits. */
async function checkNotesEnd(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  const waitForRelease = () => page.waitForTimeout(1500);
  await page.fill('#vol', '100');
  await page.click('[data-p="1"]');

  await page.keyboard.down('KeyG');
  await page.waitForTimeout(1500);
  await checkSafelyAudible(page, 500, 'a held key plays');
  await page.keyboard.up('KeyG');
  await waitForRelease();
  await checkSilent(page, 'a note ends when its key is released');

  await page.keyboard.down('KeyG');
  await page.waitForTimeout(LONGEST_HOLD_MS);
  await waitForRelease();
  await checkSilent(page, 'a note held for 20 seconds ends by itself');
  await page.keyboard.up('KeyG');

  await page.keyboard.down('KeyG');
  await page.waitForTimeout(500);
  await page.click('[data-p="0"]');
  await waitForRelease();
  await checkSilent(page, 'a held note ends when the plugin changes');
  await page.close();
}

async function checkCursors(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  const cursorOn = (selector) =>
    page.$eval(selector, (element) => getComputedStyle(element).cursor);
  await checkEveryControlHasACursor(page, 'on an effect');
  for (const [selector, ending] of Object.entries(CURSOR_ENDINGS)) {
    const pointsRight = (await cursorOn(selector)).endsWith(ending);
    check(pointsRight, `the cursor on ${selector} points from the right spot`);
  }

  const cursorWhileOff = await cursorOn('body');
  await page.click('#fx');
  const changed = (await cursorOn('body')) !== cursorWhileOff;
  check(changed, 'the cursor fills with color when the effect is on');

  await page.click('[data-p="1"]');
  await checkEveryControlHasACursor(page, 'on an instrument');
  await page.close();
}

async function checkEveryControlHasACursor(page, where) {
  const controls = 'body, .hero, a, button, input, label, select, summary';
  const missing = await page.$$eval(controls, (elements) =>
    elements
      .filter((element) => !getComputedStyle(element).cursor.includes('url('))
      .map((element) => element.outerHTML.slice(0, 80)),
  );
  check(!missing.length, `every control has a pixel cursor ${where} ${missing}`);
}

async function main() {
  const browser = await chromium.launch(BROWSER_OPTIONS);
  // A few at a time, because drawing the page is slow without a graphics card.
  await Promise.all(SCREENS.map((screen) => checkFits(browser, screen)));
  await Promise.all(SCREENS.map((screen) => checkSamePlaces(browser, screen)));
  await Promise.all([
    checkComingBackToAnInstrument(browser),
    checkChangingPluginWhileLoading(browser),
    checkChangingPresetWhilePlaying(browser),
    checkMovingTheKeyboard(browser),
    checkControls(browser),
    checkWithoutWorkers(browser),
  ]);
  await Promise.all([
    checkNoLateNote(browser),
    checkKeyWhilePlayLoads(browser),
    checkCursors(browser),
    checkPicker(browser, url, check),
  ]);
  // Apart from the rest, because sound breaks up when the computer is too busy.
  await Promise.all([checkSound(browser), checkNotesEnd(browser)]);
  await checkTurningBack(browser);
  await checkLongDrag(browser);
  await checkEveryEffect(browser);
  await checkCatchingNotes(browser);
  await checkEveryInstrument(browser);
  await checkVisuals(browser, url, check);
  await browser.close();
  if (failures.length) {
    console.log(failures.length, 'problems');
    process.exit(1);
  }
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
