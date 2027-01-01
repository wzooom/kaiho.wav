// What happens when the visitor picks a plugin, a preset, a colour scheme, or flips the switch.
import { byId } from './dom.js';
import { showInstrument } from './instrument-controls.js';
import { showDepth, showPlayer } from './player-view.js';
import { savePalette, saveChoices } from './saved-choices.js';
import { audio, crossfadeEffect, setVolume } from './sound/audio-engine.js';
import { releaseAllNotes } from './sound/held-notes.js';
import { applyPreset, leaveInstrument, loadInstrument } from './sound/instrument.js';
import { isPlayWanted, startPlaying } from './sound/player.js';
import { nudgeStar } from './star/star-motion.js';
import { currentDemo, isInstrumentChosen, presetDepth, state } from './state.js';
import { applyPalette } from './theme.js';

/** Chooses a plugin and one of its demos. By default it plays if something was playing. */
export function chooseDemo(
  pluginIndex,
  demoIndex = state.demoIndexes[pluginIndex],
  shouldPlay = isPlayWanted(),
) {
  const isNewPlugin = pluginIndex !== state.pluginIndex;
  const isNewDemo = isNewPlugin || demoIndex !== state.demoIndexes[pluginIndex];
  if (isNewPlugin && isInstrumentChosen()) releaseAllNotes();

  state.pluginIndex = pluginIndex;
  state.demoIndexes[pluginIndex] = demoIndex;
  if (isNewPlugin) leaveInstrument();
  if (isNewDemo) state.depth = presetDepth();
  if (isInstrumentChosen() && isNewDemo) applyPreset(currentDemo());

  showPlayer();
  if (isNewPlugin || isInstrumentChosen()) showInstrument();
  // Load early so that the first key press is heard at once. A key press reports it if this fails.
  if (isInstrumentChosen() && audio) loadInstrument().catch(() => {});
  saveChoices();

  if (isNewDemo || shouldPlay !== isPlayWanted()) {
    crossfadeEffect();
    if (shouldPlay) startPlaying();
  }
}

export function toggleEffect() {
  state.effectOn = !state.effectOn;
  crossfadeEffect();
  showPlayer();
  nudgeStar(0.5);
  saveChoices();
}

/** Turning the depth also turns the effect on, because otherwise nothing would be heard to change. */
function changeDepth(depth) {
  state.depth = depth;
  if (state.effectOn) crossfadeEffect();
  else toggleEffect();
  showDepth();
  saveChoices();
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
    if (tab) chooseDemo(Number(tab.dataset.p));
  });
  byId('vol').addEventListener('input', (event) => setVolume(event.target.value / 100));
  byId('fx').addEventListener('click', toggleEffect);
  byId('depth').addEventListener('input', (event) => changeDepth(event.target.value / 100));
  byId('demos').addEventListener('change', (event) => {
    chooseDemo(state.pluginIndex, Number(event.target.value));
  });
  byId('hues').addEventListener('change', (event) => choosePalette(Number(event.target.value)));
}
