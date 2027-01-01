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
  /** How far the effect is turned up, from 0 to 1. Always 1 if the plugin has no depth. */
  depth: DEMOS[0].demos[0].depth ?? 1,
};

export const currentPlugin = () => DEMOS[state.pluginIndex];
export const currentDemo = () => currentPlugin().demos[state.demoIndexes[state.pluginIndex]];
export const currentPalette = () => PALETTES[state.paletteIndex];

export const isInstrument = (plugin) => plugin.type === 'instrument';
export const isInstrumentChosen = () => isInstrument(currentPlugin());

/** An instrument has no switch: it is always heard. */
export const isEffectHeard = () => state.effectOn || isInstrumentChosen();

/** Only some effects can be turned up and down. Their demos hold the preset's own depth. */
export const hasDepth = () => currentDemo().depth !== undefined;
export const presetDepth = () => currentDemo().depth ?? 1;

/** How much of the effect is heard, from 0, the original, to 1, the clip with the effect. */
export const effectAmount = () => (isEffectHeard() ? state.depth : 0);
