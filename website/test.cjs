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

/** Dotto's depth: a visitor can turn the dip up and down while it plays, and never gets it louder. */
async function checkDepth(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  const depth = () => page.inputValue('#depth').then(Number);
  const presets = await page.evaluate(() => DEMOS[0].demos.map((demo) => demo.depth * 100));
  check((await depth()) === Math.round(presets[0]), "the depth starts at the preset's own");

  await page.fill('#vol', '100');
  await page.click('#play');
  await page.waitForTimeout(900);
  const averages = [];
  for (const wanted of ['0', '50', '100']) {
    await page.fill('#depth', wanted);
    await page.waitForTimeout(300);
    // Exactly one loop, so that every depth is heard over the same part of the clip.
    const { peak, average } = await listen(page, await page.evaluate(loopMilliseconds));
    check(
      peak <= LOUDEST_PEAK,
      `the clip is safe at a depth of ${wanted}%, peak ${peak.toFixed(2)}`,
    );
    averages.push(average);
  }
  const [none, half, full] = averages;
  const isQuieter = none > half && none > full && full > AUDIBLE_AVERAGE;
  check(isQuieter, 'the clip gets quieter with a dip');
  const isOn = await page.getAttribute('#fx', 'aria-checked');
  check(isOn === 'true', 'turning the depth turns the effect on');

  const other = presets.findIndex((preset) => preset !== presets[0]);
  await page.click(`label[for="d${other}"]`);
  check((await depth()) === Math.round(presets[other]), 'another preset brings its own depth');
  await page.click('[data-p="2"]');
  check(!(await page.isVisible('#depth')), 'a plugin without a depth does not show one');
  await page.close();
}

/** Runs in the page. */
function loopMilliseconds() {
  const { beats, bpm } = DEMOS[0].demos[0];
  return (beats * 60000) / bpm;
}

/** Plays each instrument's first example, then all the keys at once, in its own page. */
async function checkEveryInstrument(browser) {
  const page = await openPage(browser, { width: 1200, height: 800 });
  const instruments = await page.evaluate(() =>
    DEMOS.flatMap(({ name, type }, index) => (type === 'instrument' ? [{ name, index }] : [])),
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
  await page.click('label[for="d2"]');
  await page.waitForTimeout(1000);
  const { messages, bpm } = await page.evaluate(() => ({
    messages: window.messages,
    bpm: DEMOS[3].demos[2].bpm,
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
  check((await firstKey()) === '48', 'the keyboard starts at the lowest notes of the preset');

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
  const release = await holdRequests(page, '**/audio/dotto-*.mp3');
  await page.click('#play');
  await page.click('[data-p="2"]');
  release();
  await page.waitForTimeout(2000);
  const isRightClip = requested.some((address) => address.includes('/audio/halfspeed-'));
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
    const demos = DEMOS.flatMap((plugin) => plugin.demos);
    const clips = demos.flatMap((demo) => [demo.on, demo.off]).filter((clip) => clip?.f);
    const instruments = Object.values(INSTRUMENTS);
    const files = [
      ...new Set(clips.map((clip) => `audio/${clip.f}`)),
      ...instruments.map((instrument) => `instruments/${instrument.file}.wasm`),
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
  await Promise.all([
    checkComingBackToAnInstrument(browser),
    checkChangingPluginWhileLoading(browser),
    checkChangingPresetWhilePlaying(browser),
    checkMovingTheKeyboard(browser),
  ]);
  await Promise.all([
    checkNoLateNote(browser),
    checkKeyWhilePlayLoads(browser),
    checkCursors(browser),
    checkPicker(browser, url, check),
  ]);
  // Apart from the rest, because sound breaks up when the computer is too busy.
  await Promise.all([checkSound(browser), checkNotesEnd(browser)]);
  await checkDepth(browser);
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
