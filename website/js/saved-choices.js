// Remembers the visitor's choices.
//
// The colour scheme is kept in the browser. When the page runs as a preview on claude.ai,
// window.claude.hot also carries everything chosen over to the next version of the page.
import { clamp } from './math.js';
import { PALETTES } from './palettes.js';
import { pickedNames, restorePicks } from './picker.js';
import { shownPresets, soundsFor } from './plugin-setups.js';
import { restoreValues, valuesOf } from './settings.js';
import { state } from './state.js';

const PALETTE_KEY = 'hue';

/** Short names, because previews that are already open hold choices saved in this form. */
const describeChoices = () => ({
  p: state.pluginIndex,
  on: state.effectOn,
  s: state.soundIndexes,
  r: state.presetIndexes,
  c: state.paletteIndex,
  k: pickedNames(),
  v: PLUGINS.map(valuesOf),
  t: state.isPluginInTitle,
});

export function saveChoices() {
  window.claude?.hot?.snapshot?.(describeChoices);
}

export function savePalette() {
  try {
    localStorage.setItem(PALETTE_KEY, PALETTES[state.paletteIndex].name);
  } catch {
    // Storage can be turned off. The page then opens in its first palette next time.
  }
}

function loadPalette() {
  try {
    const name = localStorage.getItem(PALETTE_KEY);
    return Math.max(
      0,
      PALETTES.findIndex((palette) => palette.name === name),
    );
  } catch {
    return 0;
  }
}

/** Runs the callback with any saved choices, or with nothing on a normal visit. */
export function whenChoicesAreReady(callback) {
  const preview = window.claude?.hot;
  if (preview?.ready) preview.ready(callback);
  else callback();
}

export function restoreChoices(saved) {
  state.paletteIndex = loadPalette();
  restorePicks(saved?.k);
  // Choices saved before a plugin was added or removed no longer line up with the list.
  const isInStep = [saved?.s, saved?.r, saved?.v].every((list) => list?.length === PLUGINS.length);
  if (!isInStep) return;
  state.pluginIndex = toIndex(saved.p, PLUGINS);
  state.isPluginInTitle = Boolean(saved.t);
  state.effectOn = Boolean(saved.on);
  PLUGINS.forEach((plugin, index) => {
    state.soundIndexes[index] = toIndex(saved.s[index], soundsFor(plugin));
    if (!shownPresets(plugin).includes(saved.r[index])) return;
    state.presetIndexes[index] = saved.r[index];
    restoreValues(plugin, saved.v[index]);
  });
  if (saved.c != null) state.paletteIndex = toIndex(saved.c, PALETTES);
}

const toIndex = (value, list) => clamp(Math.trunc(value) || 0, 0, list.length - 1);
