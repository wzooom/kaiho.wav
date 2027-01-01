// Remembers the visitor's choices.
//
// The colour scheme is kept in the browser. When the page runs as a preview on claude.ai,
// window.claude.hot also carries everything chosen over to the next version of the page.
import { clamp } from './math.js';
import { PALETTES } from './palettes.js';
import { pickedNames, restorePicks } from './picker.js';
import { hasDepth, presetDepth, state } from './state.js';

const PALETTE_KEY = 'hue';

/** Short names, because previews that are already open hold choices saved in this form. */
const describeChoices = () => ({
  p: state.pluginIndex,
  on: state.effectOn,
  d: state.demoIndexes,
  c: state.paletteIndex,
  k: pickedNames(),
  a: state.depth,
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
  if (!Array.isArray(saved?.d) || saved.d.length !== DEMOS.length) return;
  state.pluginIndex = toIndex(saved.p, DEMOS);
  state.effectOn = Boolean(saved.on);
  state.demoIndexes = saved.d.map((index, plugin) => toIndex(index, DEMOS[plugin].demos));
  state.depth = hasDepth() ? (Number.isFinite(saved.a) ? clamp(saved.a, 0, 1) : presetDepth()) : 1;
  if (saved.c != null) state.paletteIndex = toIndex(saved.c, PALETTES);
}

const toIndex = (value, list) => clamp(Math.trunc(value) || 0, 0, list.length - 1);
