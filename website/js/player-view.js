// Draws the player: the tabs, what is playing, the switch and the list of presets.
import { creditMarkup } from './credits.js';
import { byId, escapeHtml } from './dom.js';
import { currentDemo, currentPlugin, isEffectHeard, isInstrumentChosen, state } from './state.js';
import { applyPalette } from './theme.js';

/** Keeps part of the preset above in view, to show that the list scrolls. */
const PRESET_SCROLL_MARGIN = 44;

export function drawTabs() {
  const tabs = DEMOS.map(
    ({ name }, index) => `<button data-p="${index}">${escapeHtml(name)}</button>`,
  );
  byId('tabs').innerHTML = `
    ${tabs.join('')}
    <div class="tools">
      <label for="vol">Volume<input type="range" id="vol" min="0" max="100" value="50"></label>
    </div>`;
}

export function showPlayer() {
  applyPalette();
  document.querySelectorAll('[data-p]').forEach((tab, index) => {
    tab.setAttribute('aria-pressed', index === state.pluginIndex);
  });
  showSwitch();
  showNowPlaying(currentDemo());
  showPresets();
}

function showSwitch() {
  const button = byId('fx');
  button.disabled = isInstrumentChosen();
  button.setAttribute('aria-checked', isEffectHeard());
  button.querySelector('span').textContent = isInstrumentChosen()
    ? 'Always on'
    : `${currentPlugin().name} is ${state.effectOn ? 'on' : 'off'}`;
}

function showNowPlaying(demo) {
  const inspiration = `<span>Inspired by ${escapeHtml(demo.preset)}, not endorsed by them</span>`;
  byId('now').innerHTML = `
    <b>${escapeHtml(demo.title)}</b>
    <span>${creditMarkup(demo)}</span>
    ${demo.about ? inspiration : ''}`;
}

function showPresets() {
  const list = byId('demos');
  if (list.dataset.p !== String(state.pluginIndex)) {
    list.dataset.p = state.pluginIndex;
    list.innerHTML = currentPlugin().demos.map(presetMarkup).join('');
    list.scrollTop = 0;
  }
  const chosen = byId(`d${state.demoIndexes[state.pluginIndex]}`);
  chosen.checked = true;
  scrollToPreset(list, chosen.closest('label'));
}

function presetMarkup(demo, index) {
  const description = isInstrumentChosen() ? demo.about : demoDescription(demo);
  return `
    <label for="d${index}">
      <input type="radio" name="demo" id="d${index}" value="${index}">
      <b>${escapeHtml(demo.preset)}</b>
      <span>${escapeHtml(description)}</span>
    </label>`;
}

const demoDescription = ({ about, title }) => (about ? `${about}, on ${title}` : title);

function scrollToPreset(list, preset) {
  const isAbove = preset.offsetTop < list.scrollTop;
  const isBelow = preset.offsetTop + preset.offsetHeight > list.scrollTop + list.clientHeight;
  if (isAbove || isBelow) list.scrollTop = preset.offsetTop - PRESET_SCROLL_MARGIN;
}
