// The "Take what you want" section: choose any plugins and get them in one installer.
// DOWNLOADS is a global from downloads.js, and joinPkgs from pkg.js.
import { byId, escapeHtml } from './dom.js';

const MESSAGES = {
  notReady: 'Downloads open once the plugins have been built and tested on a Mac.',
  noneChosen: 'Choose at least one plugin.',
  done: 'Your installer is in your downloads. The steps below show how to open it.',
  failed: "The download didn't finish. Check your connection and try again.",
};
/** Time for the browser to save the installer before its memory is freed. */
const KEEP_INSTALLER_MS = 60000;

const selectAll = byId('every');
const button = byId('take');
const message = byId('told');
const isReady = DEMOS.every((plugin) => DOWNLOADS[plugin.name]);

let checkboxes = [];
let addButtons = [];

const chosenPlugins = () => DEMOS.filter((_, index) => checkboxes[index].checked);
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
    addButton.addEventListener('click', () => checkboxes[index].click());
  });
  button.addEventListener('click', download);
  showChoice();
}

const rowMarkup = ({ name, tagline, version }, index) => `
  <label for="pick${index}">
    <input type="checkbox" id="pick${index}">
    <b>${escapeHtml(name)}</b>
    <span>${escapeHtml(tagline)}</span>
    <small>Version ${escapeHtml(version)}</small>
  </label>`;

export const pickedPlugins = () => checkboxes.map((checkbox) => checkbox.checked);

export function restorePickedPlugins(saved) {
  if (!Array.isArray(saved)) return;
  checkboxes.forEach((checkbox, index) => {
    checkbox.checked = Boolean(saved[index]);
  });
  showChoice();
}

function showChoice() {
  const chosen = chosenPlugins();
  selectAll.checked = chosen.length === DEMOS.length;
  selectAll.indeterminate = chosen.length > 0 && chosen.length < DEMOS.length;
  button.disabled = !chosen.length || !isReady;
  button.textContent = chosen.length ? `Download ${countText(chosen.length)}` : 'Download';
  message.textContent = choiceMessage(chosen);
  addButtons.forEach((addButton, index) => {
    const isAdded = checkboxes[index].checked;
    addButton.setAttribute('aria-pressed', isAdded);
    addButton.textContent = isAdded ? 'Added to download' : 'Add to download';
  });
}

function choiceMessage(chosen) {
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
  const chosen = chosenPlugins();
  button.disabled = true;
  button.textContent = 'Putting it together';
  let result;
  try {
    const parts = await Promise.all(chosen.map(fetchInstaller));
    const fileName =
      chosen.length === 1 ? `${chosen[0].name} (kaiho.wav).pkg` : 'kaiho.wav plugins.pkg';
    saveFile(await joinPkgs(parts), fileName);
    result = MESSAGES.done;
  } catch {
    result = MESSAGES.failed;
  }
  showChoice();
  message.textContent = result;
}

async function fetchInstaller({ name }) {
  const response = await fetch(`downloads/${DOWNLOADS[name].file}`);
  if (!response.ok) throw Error(response.status);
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
