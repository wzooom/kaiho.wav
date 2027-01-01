// What happens when the visitor picks a plugin, a sound, a preset or a colour scheme, turns a
// control, or flips the switch.
import { showChangedSettings, showControls } from './controls-view.js';
import { byId } from './dom.js';
import { drawKeyboard, resetKeyboard } from './keyboard.js';
import { soundsFor } from './plugin-setups.js';
import { showPlayer, showPresetMark, showSwitch } from './player-view.js';
import { savePalette, saveChoices } from './saved-choices.js';
import { currentValues, setValue, usePresetValues } from './settings.js';
import { audio, crossfadeEffect, setVolume } from './sound/audio-engine.js';
import { changeEffect, followRendering } from './sound/clip-player.js';
import { releaseAllNotes } from './sound/held-notes.js';
import { isPlayWanted, isPlaying, startPlaying, stopPlaying } from './sound/player.js';
import { leavePlugin, loadPluginNode, sendTempo, sendToPlugin } from './sound/plugin-node.js';
import { onRendered, renderEffect } from './sound/renderings.js';
import { layOutHero } from './star/hero-layout.js';
import { nudgeStar } from './star/star-motion.js';
import {
  currentPlugin,
  currentPreset,
  isCatcherChosen,
  isInstrumentChosen,
  state,
} from './state.js';
import { applyPalette } from './theme.js';

/** Plugins whose sound the visitor picked. On the others, a preset brings the tune made for it. */
const pluginsWithPickedSound = new Set();

/** Chooses a plugin. It plays at once if something was playing. */
function choosePlugin(index) {
  const isNewName = !state.isPluginInTitle || index !== state.pluginIndex;
  state.isPluginInTitle = true;
  if (index !== state.pluginIndex) {
    const shouldPlay = isPlayWanted();
    if (isInstrumentChosen()) releaseAllNotes();
    stopPlaying();
    leavePlugin();
    state.pluginIndex = index;
    showEverything();
    crossfadeEffect();
    // Load early so that the first key press is heard at once. A key press reports it if this fails.
    if (isInstrumentChosen() && audio) loadPluginNode().catch(() => {});
    if (shouldPlay) startPlaying();
    renderIfShown();
  }
  if (isNewName) showTitle();
  saveChoices();
}

/** Draws everything about the current plugin. */
export function showEverything() {
  showPlayer();
  showControls();
  if (isInstrumentChosen()) resetKeyboard();
}

export function showTitle() {
  const [first, second = '.wav'] = state.isPluginInTitle
    ? currentPlugin().name.split(' ')
    : ['kaiho'];
  const words = document.querySelectorAll('.word span');
  words[0].textContent = first;
  words[1].textContent = second;
  document.querySelector('.pitch').textContent = state.isPluginInTitle
    ? currentPlugin().tagline
    : "Free plugins for the things GarageBand can't do. Press play, then flip the switch.";
  layOutHero();
}

function showSiteInTitle() {
  state.isPluginInTitle = false;
  showTitle();
  saveChoices();
}

function chooseSound(index) {
  state.soundIndexes[state.pluginIndex] = index;
  showPlayer();
  if (isInstrumentChosen()) {
    resetKeyboard();
    sendTempo();
  }
  if (isPlayWanted()) startPlaying();
  renderIfShown();
  saveChoices();
}

function pickSound(index) {
  pluginsWithPickedSound.add(state.pluginIndex);
  chooseSound(index);
}

/** Also works on the chosen preset, to undo changes. It turns the effect on, so it can be heard. */
function choosePreset(index) {
  state.presetIndexes[state.pluginIndex] = index;
  usePresetValues();
  currentValues().forEach(sendSetting);
  const matchingSound = soundsFor(currentPlugin()).findIndex(
    ({ preset }) => preset && preset === currentPreset().name,
  );
  showControls();
  showPresetMark();
  if (!pluginsWithPickedSound.has(state.pluginIndex) && matchingSound >= 0) {
    if (matchingSound !== state.soundIndexes[state.pluginIndex]) chooseSound(matchingSound);
  }
  settingsChanged();
}

/** Turning a control also turns the effect on, because otherwise nothing would seem to change. */
export function changeSetting(index, value) {
  setValue(index, value);
  sendSetting(value, index);
  showPresetMark();
  showChangedSettings(index);
  const { mine, kind } = currentPlugin().params[index];
  // Choices such as key, scale and style change what the keys play.
  if (isInstrumentChosen() && (mine || kind === 'choice')) drawKeyboard();
  settingsChanged();
}

function sendSetting(value, index) {
  if (isInstrumentChosen()) sendToPlugin({ type: 'param', index, value });
  else changeEffect(index, value);
}

function settingsChanged() {
  if (!isInstrumentChosen() && !state.effectOn) toggleEffect();
  renderIfShown();
  saveChoices();
}

function toggleEffect() {
  state.effectOn = !state.effectOn;
  crossfadeEffect();
  showSwitch();
  applyPalette();
  nudgeStar(0.5);
  renderIfShown();
  saveChoices();
}

/** Works out what the effect does, unless nobody would see or hear it. */
function renderIfShown() {
  if (isInstrumentChosen()) return;
  if (!state.effectOn && !isPlayWanted() && !isCatcherChosen()) return;
  renderEffect().catch((error) => console.warn(error));
}

function choosePalette(index) {
  state.paletteIndex = index;
  applyPalette();
  saveChoices();
  savePalette();
}

export function setUpControls() {
  byId('tabs').addEventListener('click', (event) => {
    const tab = event.target.closest('[data-p]');
    if (tab) choosePlugin(Number(tab.dataset.p));
  });
  byId('vol').addEventListener('input', (event) => setVolume(event.target.value / 100));
  byId('fx').addEventListener('click', toggleEffect);
  byId('sound').addEventListener('change', (event) => {
    pickSound(Number(event.target.value));
    // Give the computer keys back to the keyboard.
    event.target.blur();
  });
  // A click, not a change, so that the chosen preset can be clicked again.
  byId('presets').addEventListener('click', (event) => {
    if (event.target.matches('input')) choosePreset(Number(event.target.value));
  });
  byId('hues').addEventListener('change', (event) => choosePalette(Number(event.target.value)));
  document.querySelector('nav a').addEventListener('click', showSiteInTitle);
  onRendered(() => {
    if (isPlaying()) followRendering();
  });
}
