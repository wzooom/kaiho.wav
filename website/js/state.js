// What the visitor has chosen. Everything may read it, but only controls.js and saved-choices.js
// change it. The settings of the controls are in settings.js.
// PLUGINS is a global from plugins.js, which mkplugins.cjs generates.
import { PALETTES } from './palettes.js';
import { setupOf, shownPresets, soundsFor } from './plugin-setups.js';

export const state = {
  pluginIndex: 0,
  /** The title is the name of the site until the visitor picks a plugin. */
  isPluginInTitle: false,
  effectOn: false,
  /** The chosen sound of each plugin, by its place in soundsFor. */
  soundIndexes: PLUGINS.map(() => 0),
  /** The chosen preset of each plugin, by its place in the plugin's own list. */
  presetIndexes: PLUGINS.map((plugin) => shownPresets(plugin)[0]),
  paletteIndex: 0,
};

export const currentPlugin = () => PLUGINS[state.pluginIndex];
export const currentSound = () => soundsFor(currentPlugin())[state.soundIndexes[state.pluginIndex]];
export const currentPreset = () => currentPlugin().presets[state.presetIndexes[state.pluginIndex]];
export const currentPalette = () => PALETTES[state.paletteIndex];

export const isInstrumentChosen = () => currentPlugin().type === 'instrument';
/** Whether the plugin turns sound into notes, which the page draws. */
export const isCatcherChosen = () => Boolean(setupOf(currentPlugin()).catchesNotes);

/** An instrument has no switch: it is always heard. */
export const isEffectHeard = () => state.effectOn || isInstrumentChosen();
