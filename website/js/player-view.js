// Draws the player: the names of the plugins, the sound, the switch, the presets and the words.
import { creditMarkup } from './credits.js';
import { byId, escapeHtml } from './dom.js';
import { showIfAdded } from './picker.js';
import { shownPresets, soundsFor } from './plugin-setups.js';
import { isPresetChanged } from './settings.js';
import {
  currentPlugin,
  currentSound,
  isCatcherChosen,
  isEffectHeard,
  isInstrumentChosen,
  state,
} from './state.js';
import { applyPalette } from './theme.js';

/** Keeps part of the preset above in view, to show that the list scrolls. */
const PRESET_SCROLL_MARGIN = 30;
const TAB_SCROLL_MARGIN = 40;

export function drawTabs() {
  byId('tabs').innerHTML = PLUGINS.map(
    ({ name }, index) => `<button data-p="${index}">${escapeHtml(name)}</button>`,
  ).join('');
}

export function showPlayer() {
  const player = byId('library');
  player.classList.toggle('plays', isInstrumentChosen());
  player.classList.toggle('catches', isCatcherChosen());
  applyPalette();
  showChosenTab();
  showSwitch();
  showSounds();
  showPresets();
  showWords();
  showIfAdded();
}

function showChosenTab() {
  const tabs = [...byId('tabs').children];
  tabs.forEach((tab, index) => tab.setAttribute('aria-pressed', index === state.pluginIndex));
  // On a narrow screen the names scroll sideways. Keep part of the one before in view.
  const chosen = tabs[state.pluginIndex];
  chosen.parentElement.scrollLeft = chosen.offsetLeft - TAB_SCROLL_MARGIN;
}

export function showSwitch() {
  const button = byId('fx');
  button.disabled = isInstrumentChosen();
  button.setAttribute('aria-checked', isEffectHeard());
  button.querySelector('span').textContent = isInstrumentChosen()
    ? 'Always on'
    : `${currentPlugin().name} is ${state.effectOn ? 'on' : 'off'}`;
}

function showSounds() {
  const chosen = state.soundIndexes[state.pluginIndex];
  byId('sound').innerHTML = soundsFor(currentPlugin())
    .map(
      ({ title }, index) =>
        `<option value="${index}" ${index === chosen ? 'selected' : ''}>${escapeHtml(title)}</option>`,
    )
    .join('');
  document.querySelector('.try span').textContent = isInstrumentChosen() ? 'Tune' : 'Try it on';
  byId('credit').innerHTML = isInstrumentChosen() ? '' : creditMarkup(currentSound());
}

function showPresets() {
  const list = byId('presets');
  if (list.dataset.p !== String(state.pluginIndex)) {
    list.dataset.p = state.pluginIndex;
    list.innerHTML = shownPresets(currentPlugin()).map(presetMarkup).join('');
    list.scrollTop = 0;
  }
  showPresetMark();
  scrollToPreset(list, list.querySelector(':checked').closest('label'));
}

/** Marks the chosen preset, and whether the visitor has changed it since. */
export function showPresetMark() {
  const chosen = byId(`d${state.presetIndexes[state.pluginIndex]}`);
  chosen.checked = true;
  const mark = chosen.closest('label').querySelector('i');
  for (const other of document.querySelectorAll('#presets i')) other.hidden = other !== mark;
  mark.textContent = isPresetChanged() ? 'changed' : '';
}

/** A preset inspired by an artist has the artist's name, and the plugin's own name for it. */
function presetMarkup(index) {
  const { name, artist } = currentPlugin().presets[index];
  const inspiration = artist
    ? `<span title="Inspired by ${escapeHtml(artist)}, not endorsed by them">${escapeHtml(name)}</span>`
    : '';
  return `
    <label for="d${index}">
      <input type="radio" name="preset" id="d${index}" value="${index}">
      <b>${escapeHtml(artist ?? name)}</b>${inspiration}<i hidden></i>
    </label>`;
}

function scrollToPreset(list, preset) {
  const isAbove = preset.offsetTop < list.scrollTop;
  const isBelow = preset.offsetTop + preset.offsetHeight > list.scrollTop + list.clientHeight;
  if (isAbove || isBelow) list.scrollTop = preset.offsetTop - PRESET_SCROLL_MARGIN;
}

function showWords() {
  const { description, version } = currentPlugin();
  byId('about').textContent = description;
  byId('version').textContent = `Version ${version}, not out yet`;
}
