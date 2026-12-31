// Checks choosing and downloading plugins in a real browser. test.cjs runs this.
const fs = require('fs');
const { makePackage, readInstaller } = require('./test-packages.cjs');

async function openPage(browser, url, routes = {}) {
  const page = await browser.newPage();
  for (const [pattern, handler] of Object.entries(routes)) await page.route(pattern, handler);
  await page.goto(url);
  return page;
}

const status = (page) => page.textContent('#told');
const isOff = async (page) => (await page.getAttribute('#take', 'aria-disabled')) === 'true';

async function checkChoosing(browser, url, want) {
  const page = await openPage(browser, url, {
    '**/downloads.js': (route) =>
      route.fulfill({ contentType: 'text/javascript', body: 'const DOWNLOADS = {};' }),
  });
  await page.click('#every');
  want(
    await page.$$eval('#picks input', (boxes) => boxes.every((box) => box.checked)),
    'select all chooses every plugin',
  );
  await page.click('[data-add="0"]');
  want(
    await page.$eval('#every', (box) => !box.checked && box.indeterminate),
    'leaving one out in the library shows in select all',
  );
  want(
    (await isOff(page)) && /Downloads open once/.test(await status(page)),
    'no downloads while there are no files',
  );

  await page.goto('about:blank');
  await page.goBack();
  const ticked = await page.$$eval('#picks input:checked', (boxes) => boxes.length);
  const label = await page.textContent('#take');
  want(
    label === (ticked ? `Download ${ticked} plugins` : 'Download'),
    'going back leaves ticks and button in step',
  );
  await page.close();
}

async function checkDownloading(browser, url, want) {
  const packages = {};
  let damaged = false;
  let release;
  let held = Promise.resolve();
  const page = await openPage(browser, url, {
    '**/downloads/*.pkg': async (route) => {
      const file = route.request().url().split('/').pop();
      await held;
      await route.fulfill({
        body: damaged ? packages[file].bytes.subarray(0, 40000) : packages[file].bytes,
      });
    },
    '**/downloads.js': async (route) => {
      const source = await (await fetch(new URL('demos.js', url))).text();
      const plugins = JSON.parse(source.match(/const DEMOS ?= ?(\[.*\]);?\s*$/s)[1]);
      const downloads = {};
      plugins.forEach((plugin, i) => {
        packages[`${i}.pkg`] = makePackage({ id: `wav.kaiho.test${i}` });
        downloads[plugin.name] = { file: `${i}.pkg`, mb: 2 };
      });
      await route.fulfill({
        contentType: 'text/javascript',
        body: `const DOWNLOADS = ${JSON.stringify(downloads)};`,
      });
    },
  });
  let downloadCount = 0;
  page.on('download', () => downloadCount++);
  want(
    (await isOff(page)) && /at least one/.test(await status(page)),
    'nothing chosen, nothing to download',
  );

  await page.click('#pick0');
  await page.click('#pick2');
  held = new Promise((resolve) => {
    release = resolve;
  });
  await page.focus('#take');
  await page.keyboard.press('Enter');
  await page.click('#pick2');
  want(
    (await isOff(page)) && /Putting/.test(await status(page)),
    'stays busy when a tick changes during a download',
  );
  await page.focus('#take');
  await page.keyboard.press('Enter');
  const arriving = page.waitForEvent('download');
  release();
  const files = readInstaller(fs.readFileSync(await (await arriving).path()));
  const matches = Object.entries({ p1: '0.pkg', p2: '2.pkg' }).every(([folder, file]) =>
    files[`${folder}.pkg/Payload`]?.equals(packages[file].contents.Payload),
  );
  want(
    matches && Object.keys(files).length === 7,
    'the installer holds exactly the chosen plugins',
  );
  await page.waitForFunction(() =>
    /in your downloads/.test(document.getElementById('told').textContent),
  );
  want(
    downloadCount === 1 && (await page.evaluate(() => document.activeElement.id === 'take')),
    'one download, and the keyboard stays on the button',
  );

  damaged = true;
  await page.click('#take');
  await page.waitForFunction(() =>
    /arrived damaged/.test(document.getElementById('told').textContent),
  );
  want(downloadCount === 1, 'a damaged file is not saved');
  await page.close();
}

async function checkPicker(browser, url, want) {
  await Promise.all([checkChoosing(browser, url, want), checkDownloading(browser, url, want)]);
}

module.exports = { checkPicker };
