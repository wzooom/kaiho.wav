// What the visitor has chosen. Everything may read it, but only controls.js and saved-choices.js
// change it.
// DEMOS is a global from demos.js, which mkdemos.py generates.
import { PALETTES } from './palettes.js';

export const state = {
  pluginIndex: 0,
  effectOn: false,
  /** The chosen demo of each plugin. */
  demoIndexes: DEMOS.map(() => 0),
  paletteIndex: 0,
};

export const currentPlugin = () => DEMOS[state.pluginIndex];
export const currentDemo = () => currentPlugin().demos[state.demoIndexes[state.pluginIndex]];
export const currentPalette = () => PALETTES[state.paletteIndex];

export const isInstrument = (plugin) => plugin.type === 'instrument';
export const isInstrumentChosen = () => isInstrument(currentPlugin());

/** An instrument has no switch: it is always heard. */
export const isEffectHeard = () => state.effectOn || isInstrumentChosen();
