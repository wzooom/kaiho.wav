// The "Take what you want" section: choose any plugins and get them in one installer.
// DOWNLOADS is a global from downloads.js, and joinPkgs from pkg.js.
import { byId, escapeHtml } from './dom.js';
import { meltCompletely } from './installer-piece.js';

const MESSAGES = {
  notReady: 'Downloads open once the plugins have been built and tested on a Mac.',
  noneChosen: 'Choose at least one plugin.',
  working: 'Putting your installer together.',
  done: 'Your installer is in your downloads. The steps below show how to open it.',
  oldBrowser:
    'This browser is too old to put the installer together. Please update it, or use another one.',
  failed: "The download didn't finish. Check your connection and try again.",
  damaged: 'One of the plugin files arrived damaged, so nothing was saved. Please try again.',
};
/** Time for the browser to save the installer before its memory is freed. */
const KEEP_INSTALLER_MS = 60000;

const selectAll = byId('every');
const button = byId('take');
const message = byId('told');
const isReady = DEMOS.every((plugin) => DOWNLOADS[plugin.name]);

let checkboxes = [];
let addButtons = [];
let isDownloading = false;

const chosenPlugins = () => DEMOS.filter((_, index) => checkboxes[index].checked);
/** True or false for each plugin. */
export const chosenFlags = () => checkboxes.map((checkbox) => checkbox.checked);
const countText = (count) => (count === 1 ? '1 plugin' : `${count} plugins`);

/** The library must be drawn first, because its "Add to download" buttons work these checkboxes. */
export function setUpPicker(onChange) {
  const list = byId('picks');
  list.innerHTML = DEMOS.map(rowMarkup).join('');
  checkboxes = [...list.querySelectorAll('input')];
  addButtons = [...document.querySelectorAll('[data-add]')];

  const update = () => {
    showChoice();
    onChange();
  };
  list.addEventListener('change', update);
  selectAll.addEventListener('change', () => {
    for (const checkbox of checkboxes) checkbox.checked = selectAll.checked;
    update();
  });
  addButtons.forEach((addButton, index) => {
    addButton.setAttribute('aria-label', `Add to download: ${DEMOS[index].name}`);
    addButton.addEventListener('click', () => checkboxes[index].click());
  });
  button.addEventListener('click', download);
  showChoice();
}

// Without autocomplete="off", some browsers tick boxes again on going back, unknown to the page.
const rowMarkup = ({ name, tagline, version }, index) => `
  <label for="pick${index}">
    <input type="checkbox" autocomplete="off" id="pick${index}">
    <b>${escapeHtml(name)}</b>
    <span>${escapeHtml(tagline)}</span>
    <small>Version ${escapeHtml(version)}</small>
  </label>`;

export const pickedNames = () => chosenPlugins().map((plugin) => plugin.name);

export function restorePicks(names) {
  if (!Array.isArray(names)) return;
  checkboxes.forEach((checkbox, index) => {
    checkbox.checked = names.includes(DEMOS[index].name);
  });
  showChoice();
}

function showChoice() {
  const chosen = chosenPlugins();
  selectAll.checked = chosen.length === DEMOS.length;
  selectAll.indeterminate = chosen.length > 0 && chosen.length < DEMOS.length;
  // aria-disabled, not disabled, so keyboard users keep their place while it works.
  button.setAttribute('aria-disabled', isDownloading || !isReady || !chosen.length);
  button.textContent = chosen.length ? `Download ${countText(chosen.length)}` : 'Download';
  message.textContent = choiceMessage(chosen);
  addButtons.forEach((addButton, index) => {
    const isAdded = checkboxes[index].checked;
    addButton.setAttribute('aria-pressed', isAdded);
    addButton.textContent = isAdded ? 'Added to download' : 'Add to download';
  });
}

function choiceMessage(chosen) {
  if (isDownloading) return MESSAGES.working;
  if (!isReady) {
    return chosen.length
      ? `${countText(chosen.length)} chosen. ${MESSAGES.notReady}`
      : MESSAGES.notReady;
  }
  if (!chosen.length) return MESSAGES.noneChosen;
  const megabytes = chosen.reduce((total, plugin) => total + DOWNLOADS[plugin.name].mb, 0);
  return `One installer, about ${Math.max(1, Math.round(megabytes))} MB.`;
}

async function download() {
  if (button.getAttribute('aria-disabled') === 'true') return;
  isDownloading = true;
  showChoice();
  const result = await saveInstaller(chosenPlugins());
  isDownloading = false;
  showChoice();
  message.textContent = result;
}

/** Returns what to tell the visitor. */
async function saveInstaller(chosen) {
  if (!('DecompressionStream' in window)) return MESSAGES.oldBrowser;
  let parts;
  try {
    parts = await Promise.all(chosen.map(fetchPart));
  } catch (error) {
    console.error(error);
    return MESSAGES.failed;
  }
  try {
    const fileName =
      chosen.length === 1 ? `${chosen[0].name} (kaiho.wav).pkg` : 'kaiho.wav plugins.pkg';
    saveFile(await joinPkgs(parts), fileName);
    meltCompletely();
    return MESSAGES.done;
  } catch (error) {
    console.error(error);
    return MESSAGES.damaged;
  }
}

async function fetchPart({ name }) {
  const response = await fetch(`downloads/${DOWNLOADS[name].file}`);
  if (!response.ok) throw Error(`${response.url} answered ${response.status}`);
  return { name, buf: await response.arrayBuffer() };
}

function saveFile(blob, fileName) {
  const link = document.createElement('a');
  link.href = URL.createObjectURL(blob);
  link.download = fileName;
  document.body.append(link);
  link.click();
  link.remove();
  setTimeout(() => URL.revokeObjectURL(link.href), KEEP_INSTALLER_MS);
}
