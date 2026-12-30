// Opens the built site in a real browser and checks that it works and stays quiet and safe.
//   node test.cjs <address>
// Needs: npm install playwright && npx playwright install chromium
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright');
const { checkPicker } = require('./test-picker.cjs');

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

async function checkSoundFilesLoad(page) {
  const { count, missing } = await page.evaluate(async () => {
    const demos = DEMOS.flatMap((plugin) => plugin.demos);
    const clips = demos.flatMap((demo) => [demo.on, demo.off]).filter(Boolean);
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
  await Promise.all([
    ...SCREENS.map((screen) => checkFits(browser, screen)),
    checkSound(browser),
    checkNotesEnd(browser),
    checkCursors(browser),
    checkPicker(browser, url, check),
  ]);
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
